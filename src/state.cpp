#include "lunaris/state.h"
#include "lunaris/detail/stack_guard.h"
#include "lunaris/detail/state_context.h"
#include "runtime_error.h"

#include <array>
#include <charconv>
#include <cstddef>
#include <cstdint>
#include <memory>
#include <new>
#include <optional>
#include <stdexcept>
#include <string>
#include <utility>

#include <Luau/Compiler.h>
#include <lua.h>
#include <lualib.h>

namespace lunaris {
namespace {
using detail::errorValueMessage;
using detail::RuntimeErrorCapture;
using detail::runtimeErrorHandler;

struct LibraryEntry {
    Library library;
    const char *name; // Name passed to the open function, "" for base.
    lua_CFunction open;
};

// The position of an entry must match the value of its Library, because the
// position is used as the bit in the selection mask.
constexpr std::array libraryTable{
    LibraryEntry{Library::base, "", luaopen_base},
    LibraryEntry{Library::coroutine, LUA_COLIBNAME, luaopen_coroutine},
    LibraryEntry{Library::table, LUA_TABLIBNAME, luaopen_table},
    LibraryEntry{Library::os, LUA_OSLIBNAME, luaopen_os},
    LibraryEntry{Library::string, LUA_STRLIBNAME, luaopen_string},
    LibraryEntry{Library::math, LUA_MATHLIBNAME, luaopen_math},
    LibraryEntry{Library::debug, LUA_DBLIBNAME, luaopen_debug},
    LibraryEntry{Library::utf8, LUA_UTF8LIBNAME, luaopen_utf8},
    LibraryEntry{Library::bit32, LUA_BITLIBNAME, luaopen_bit32},
    LibraryEntry{Library::buffer, LUA_BUFFERLIBNAME, luaopen_buffer},
    LibraryEntry{Library::vector, LUA_VECLIBNAME, luaopen_vector},
};

constexpr bool tableMatchesEnumeration() {
    for (std::size_t i = 0; i < libraryTable.size(); ++i) {
        if (std::to_underlying(libraryTable[i].library) != i) {
            return false;
        }
    }
    return true;
}
static_assert(tableMatchesEnumeration(),
              "libraryTable must list the libraries in enumeration order");

constexpr std::uint16_t allLibrariesMask =
    static_cast<std::uint16_t>((1U << libraryTable.size()) - 1U);

// Opens one library the same way luaL_openlibs does: the open function is
// called with the name of the library as its argument.
void openLibrary(lua_State *state, const LibraryEntry &entry) {
    lua_pushcfunction(state, entry.open, nullptr);
    lua_pushstring(state, entry.name);
    if (lua_pcall(state, 1, 0, 0) != LUA_OK) {
        // Opening a library only fails when memory runs out.
        lua_pop(state, 1); // the error value
        throw std::bad_alloc();
    }
}

void openByMask(lua_State *state, std::uint16_t mask) {
    const int top = lua_gettop(state);
    try {
        for (std::size_t i = 0; i < libraryTable.size(); ++i) {
            if ((mask & (1U << i)) != 0U) {
                openLibrary(state, libraryTable[i]);
            }
        }
    } catch (...) {
        lua_settop(state, top);
        throw;
    }
}

int createCoroutineThread(lua_State *state) {
    lua_newthread(state);
    return 1;
}

int rawSetFunctionGlobal(lua_State *state) {
    const auto *name =
        static_cast<const std::string *>(lua_touserdata(state, 1));
    const auto *callback =
        static_cast<const detail::CallbackHandle *>(lua_touserdata(state, 2));
    lua_pushlstring(state, name->data(), name->size());
    detail::pushCallbackClosure(state, *callback);
    lua_rawset(state, LUA_GLOBALSINDEX);
    return 0;
}

bool userTypeMemberExists(lua_State *state, int tag, const std::string &name) {
    const int top = lua_gettop(state);
    lua_getuserdatametatable(state, tag);
    const int metatable = lua_gettop(state);

    lua_rawgetfield(state, metatable, detail::userTypeMethodsKey);
    lua_pushlstring(state, name.data(), name.size());
    lua_rawget(state, -2);
    const bool isMethod = !lua_isnil(state, -1);
    lua_settop(state, top);
    if (isMethod) {
        return true;
    }

    lua_getuserdatametatable(state, tag);
    lua_rawgetfield(state, -1, detail::userTypePropertiesKey);
    lua_pushlstring(state, name.data(), name.size());
    lua_rawget(state, -2);
    const bool isProperty = !lua_isnil(state, -1);
    lua_settop(state, top);
    return isProperty;
}

int rawSetUserTypeMethod(lua_State *state) {
    const int tag = static_cast<int>(lua_tointeger(state, 1));
    const auto *name =
        static_cast<const std::string *>(lua_touserdata(state, 2));
    const auto *callback =
        static_cast<const detail::CallbackHandle *>(lua_touserdata(state, 3));
    if (userTypeMemberExists(state, tag, *name)) {
        lua_pushboolean(state, true);
        return 1;
    }

    lua_getuserdatametatable(state, tag);
    lua_rawgetfield(state, -1, detail::userTypeMethodsKey);
    lua_pushlstring(state, name->data(), name->size());
    detail::pushCallbackClosure(state, *callback);
    lua_rawset(state, -3);
    lua_pushboolean(state, false);
    return 1;
}

int rawSetUserTypeProperty(lua_State *state) {
    const int tag = static_cast<int>(lua_tointeger(state, 1));
    const auto *name =
        static_cast<const std::string *>(lua_touserdata(state, 2));
    const auto *getter =
        static_cast<const detail::CallbackHandle *>(lua_touserdata(state, 3));
    const auto *setter =
        static_cast<const detail::CallbackHandle *>(lua_touserdata(state, 4));
    if (userTypeMemberExists(state, tag, *name)) {
        lua_pushboolean(state, true);
        return 1;
    }

    lua_getuserdatametatable(state, tag);
    lua_rawgetfield(state, -1, detail::userTypePropertiesKey);
    lua_pushlstring(state, name->data(), name->size());
    lua_createtable(state, 0, 2);
    detail::pushCallbackClosure(state, *getter);
    lua_rawseti(state, -2, detail::userTypePropertyGetterIndex);
    detail::pushCallbackClosure(state, *setter);
    lua_rawseti(state, -2, detail::userTypePropertySetterIndex);
    lua_rawset(state, -3);
    lua_pushboolean(state, false);
    return 1;
}

std::optional<std::uint32_t> compileLineNumber(std::string_view message,
                                               std::string_view chunkName) {
    // Luau truncates displayed chunk names to LUA_IDSIZE - 1 characters.
    const std::string_view displayedName =
        chunkName.size() < LUA_IDSIZE ? chunkName
                                      : chunkName.substr(0, LUA_IDSIZE - 1);
    if (!message.starts_with(displayedName) ||
        message.size() <= displayedName.size() ||
        message[displayedName.size()] != ':') {
        return std::nullopt;
    }

    const std::size_t lineStart = displayedName.size() + 1;
    std::size_t lineEnd = lineStart;
    while (lineEnd < message.size() && message[lineEnd] >= '0' &&
           message[lineEnd] <= '9') {
        ++lineEnd;
    }
    if (lineEnd == lineStart || lineEnd >= message.size() ||
        message[lineEnd] != ':') {
        return std::nullopt;
    }

    std::uint32_t line = 0;
    const auto [parsedEnd, error] = std::from_chars(
        message.data() + lineStart, message.data() + lineEnd, line);
    if (error != std::errc{} || parsedEnd != message.data() + lineEnd) {
        return std::nullopt;
    }
    return line;
}

// The message Luau gives when it runs out of memory.
constexpr std::string_view outOfMemoryMessage = "not enough memory";
} // namespace

State::State() : m_context(std::make_shared<detail::StateContext>()) {
}

State::~State() {
    if (m_context) {
        m_context->close();
    }
}

State &State::operator=(State &&other) noexcept {
    if (this != &other) {
        // Close the state this object owned until now, then take over the
        // other.
        if (m_context) {
            m_context->close();
        }
        m_context = std::move(other.m_context);
    }
    return *this;
}

lua_State *State::luaState() const noexcept {
    if (!m_context || !m_context->isOpen()) {
        return nullptr;
    }
    return m_context->luaState();
}

std::shared_ptr<detail::StateContext> State::context() const noexcept {
    return m_context;
}

void State::openLibrariesImpl(std::span<const Library> libraries) {
    // Validate everything first, so that nothing is opened for bad input.
    std::uint16_t mask = 0;
    for (const Library library : libraries) {
        const auto index = std::to_underlying(library);
        if (index >= libraryTable.size()) {
            throw std::invalid_argument("lunaris: invalid Library value");
        }
        mask = static_cast<std::uint16_t>(mask | (1U << index));
    }
    openByMask(m_context->luaState(), mask);
}

void State::openAllLibraries() {
    openByMask(m_context->luaState(), allLibrariesMask);
}

Variable State::operator[](std::string_view name) {
    return {m_context, std::string(name)};
}

void State::setFunctionImpl(std::string_view name,
                            std::shared_ptr<detail::Callback> callback) {
    lua_State *state = this->luaState();
    if (state == nullptr) {
        throw Error(ErrorDetails{.kind = ErrorKind::state,
                                 .message = "lunaris: the State is closed"});
    }

    if (lua_checkstack(state, 3) == 0) {
        throw std::bad_alloc();
    }
    const std::string globalName(name);
    [[maybe_unused]] const detail::StackGuard stackGuard(state);

    lua_pushcfunction(state, rawSetFunctionGlobal,
                      "lunaris set function global");
    lua_pushlightuserdata(state, const_cast<std::string *>(&globalName));
    lua_pushlightuserdata(state, &callback);
    const int status = lua_pcall(state, 2, 0, 0);
    if (status != LUA_OK) {
        const std::string message = detail::errorValueMessage(state, -1);
        const ErrorKind kind =
            status == LUA_ERRMEM || message == "not enough memory"
                ? ErrorKind::memory
                : ErrorKind::runtime;
        throw Error(ErrorDetails{.kind = kind, .message = message});
    }
}

void State::setUserTypeMethodImpl(int tag, std::string_view name,
                                  std::shared_ptr<detail::Callback> callback) {
    lua_State *state = luaState();
    if (state == nullptr) {
        throw Error(ErrorDetails{.kind = ErrorKind::state,
                                 .message = "lunaris: the State is closed"});
    }
    if (lua_checkstack(state, 5) == 0) {
        throw std::bad_alloc();
    }
    const std::string memberName(name);
    [[maybe_unused]] const detail::StackGuard stackGuard(state);

    lua_pushcfunction(state, rawSetUserTypeMethod,
                      "lunaris set UserType method");
    lua_pushinteger(state, tag);
    lua_pushlightuserdata(state, const_cast<std::string *>(&memberName));
    lua_pushlightuserdata(state, &callback);
    const int status = lua_pcall(state, 3, 1, 0);
    if (status != LUA_OK) {
        const std::string message = detail::errorValueMessage(state, -1);
        const ErrorKind kind =
            status == LUA_ERRMEM || message == outOfMemoryMessage
                ? ErrorKind::memory
                : ErrorKind::runtime;
        throw Error(ErrorDetails{.kind = kind, .message = message});
    }
    if (lua_toboolean(state, -1) != 0) {
        throw std::invalid_argument(
            "lunaris: this UserType member name is already bound");
    }
}

void State::setUserTypePropertyImpl(int tag, std::string_view name,
                                    std::shared_ptr<detail::Callback> getter,
                                    std::shared_ptr<detail::Callback> setter) {
    lua_State *state = luaState();
    if (state == nullptr) {
        throw Error(ErrorDetails{.kind = ErrorKind::state,
                                 .message = "lunaris: the State is closed"});
    }
    if (lua_checkstack(state, 6) == 0) {
        throw std::bad_alloc();
    }
    const std::string memberName(name);
    [[maybe_unused]] const detail::StackGuard stackGuard(state);

    lua_pushcfunction(state, rawSetUserTypeProperty,
                      "lunaris set UserType property");
    lua_pushinteger(state, tag);
    lua_pushlightuserdata(state, const_cast<std::string *>(&memberName));
    lua_pushlightuserdata(state, &getter);
    lua_pushlightuserdata(state, &setter);
    const int status = lua_pcall(state, 4, 1, 0);
    if (status != LUA_OK) {
        const std::string message = detail::errorValueMessage(state, -1);
        const ErrorKind kind =
            status == LUA_ERRMEM || message == outOfMemoryMessage
                ? ErrorKind::memory
                : ErrorKind::runtime;
        throw Error(ErrorDetails{.kind = kind, .message = message});
    }
    if (lua_toboolean(state, -1) != 0) {
        throw std::invalid_argument(
            "lunaris: this UserType member name is already bound");
    }
}

Coroutine State::createCoroutine(const Function &function) {
    lua_State *state = luaState();
    if (state == nullptr) {
        throw Error(ErrorDetails{.kind = ErrorKind::state,
                                 .message = "lunaris: the State is closed"});
    }
    function.ensureOpen();
    if (function.m_stateContext != m_context) {
        throw Error(ErrorDetails{
            .kind = ErrorKind::state,
            .message = "lunaris: the Function belongs to another State"});
    }
    if (lua_checkstack(state, 2) == 0) {
        throw std::bad_alloc();
    }
    [[maybe_unused]] const detail::StackGuard stackGuard(state);

    lua_pushcfunction(state, createCoroutineThread, "lunaris create coroutine");
    const int status = lua_pcall(state, 0, 1, 0);
    if (status != LUA_OK) {
        const std::string message = detail::errorValueMessage(state, -1);
        const ErrorKind kind =
            status == LUA_ERRMEM || message == outOfMemoryMessage
                ? ErrorKind::memory
                : ErrorKind::runtime;
        throw Error(ErrorDetails{.kind = kind, .message = message});
    }

    lua_State *thread = lua_tothread(state, -1);
    if (thread == nullptr) {
        throw std::logic_error("lunaris: failed to create a coroutine thread");
    }
    const int reference = lua_ref(state, -1);
    if (lua_checkstack(thread, 1) == 0) {
        lua_unref(state, reference);
        throw std::bad_alloc();
    }
    lua_getref(thread, function.m_reference);
    return {m_context, thread, reference};
}

ScriptResult State::script(std::string_view source,
                           std::string_view chunkName) {
    lua_State *state = this->luaState();
    if (state == nullptr) {
        throw Error(ErrorDetails(ErrorKind::state, "State is closed",
                                 std::string(chunkName), std::nullopt, ""));
    }

    if (chunkName.find('\0') != std::string_view::npos) {
        throw std::invalid_argument("chunkName must not contain a null byte");
    }

    std::string bytecode = Luau::compile(
        std::string(source), Luau::CompileOptions{}, Luau::ParseOptions{});

    std::string luauChunkName = "=";
    luauChunkName.append(chunkName);

    [[maybe_unused]] const detail::StackGuard stackGuard{state};
    const int stackTopBefore = stackGuard.getTop();

    RuntimeErrorCapture runtimeError;
    runtimeError.details.kind = ErrorKind::runtime;
    runtimeError.details.chunkName = chunkName;
    lua_pushlightuserdata(state, &runtimeError);
    lua_pushcclosure(state, runtimeErrorHandler, "lunaris runtime error", 1);
    const int errorHandlerIndex = lua_absindex(state, -1);

    if (luau_load(state, luauChunkName.c_str(), bytecode.data(),
                  bytecode.size(), LUA_GLOBALSINDEX) != 0) {
        const std::string message = errorValueMessage(state, -1);

        ErrorDetails details;
        details.message = message;
        details.chunkName = chunkName;
        if (message == outOfMemoryMessage) {
            details.kind = ErrorKind::memory;
        } else {
            details.kind = ErrorKind::compile;
            details.lineNumber = compileLineNumber(message, chunkName);
        }
        throw Error(details);
    }

    const int callStatus = lua_pcall(state, 0, LUA_MULTRET, errorHandlerIndex);
    if (callStatus == LUA_ERRMEM) {
        // Luau does not call the message handler when it is out of memory.
        ErrorDetails details;
        details.kind = ErrorKind::memory;
        details.message = errorValueMessage(state, -1);
        details.chunkName = chunkName;
        throw Error(details);
    }
    if (callStatus != LUA_OK) {
        if (!runtimeError.captured) {
            runtimeError.details.message = errorValueMessage(state, -1);
        }
        throw Error(runtimeError.details);
    }

    lua_remove(state, errorHandlerIndex);

    const int stackTopAfter = lua_gettop(state);
    const int newValuesCount = stackTopAfter - stackTopBefore;

    // The result owns each reference as soon as it exists. If lua_ref fails
    // half way, its destructor releases the ones that were made.
    ScriptResult result{m_context, {}};
    result.m_references.reserve(static_cast<std::size_t>(newValuesCount));
    for (int i = 1; i <= newValuesCount; ++i) {
        result.m_references.push_back(lua_ref(state, stackTopBefore + i));
    }

    return result;
}

std::expected<ScriptResult, Error>
State::safeScript(std::string_view source, std::string_view chunkName) {
    try {
        return script(source, chunkName);
    } catch (const Error &error) {
        return std::unexpected(error);
    }
}
} // namespace lunaris
