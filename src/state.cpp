#include "lunaris/state.h"
#include "lunaris/detail/stack_guard.h"
#include "lunaris/detail/state_context.h"
#include "runtime_error.h"

#include <array>
#include <charconv>
#include <cstddef>
#include <cstdint>
#include <filesystem>
#include <fstream>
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
void openLibrary(lua_State *state, const LibraryEntry &entry,
                 bool reportMemoryError) {
    lua_pushcfunction(state, entry.open, nullptr);
    lua_pushstring(state, entry.name);
    if (lua_pcall(state, 1, 0, 0) != LUA_OK) {
        // Opening a library only fails when memory runs out.
        lua_pop(state, 1); // the error value
        if (reportMemoryError) {
            throw Error(ErrorDetails{
                .kind = ErrorKind::memory,
                .message = "lunaris: not enough memory to open a library"});
        }
        throw std::bad_alloc();
    }
}

void openByMask(lua_State *state, std::uint16_t mask, bool reportMemoryError) {
    const int top = lua_gettop(state);
    try {
        for (std::size_t i = 0; i < libraryTable.size(); ++i) {
            if ((mask & (1U << i)) != 0U) {
                openLibrary(state, libraryTable[i], reportMemoryError);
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

int applySandbox(lua_State *state) {
    luaL_sandbox(state);
    return 0;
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

int rawSetUserTypeConstructorGlobal(lua_State *state) {
    const auto *name =
        static_cast<const std::string *>(lua_touserdata(state, 1));
    const auto *callback =
        static_cast<const detail::CallbackHandle *>(lua_touserdata(state, 2));
    const bool updateExisting = lua_toboolean(state, 3) != 0;
    lua_pushlstring(state, name->data(), name->size());
    lua_rawget(state, LUA_GLOBALSINDEX);
    if (!lua_isnil(state, -1)) {
        if (!updateExisting) {
            lua_pushboolean(state, true);
            return 1;
        }
        if (lua_istable(state, -1)) {
            lua_pushstring(state, "new");
            detail::pushCallbackClosure(state, *callback);
            lua_rawset(state, -3);
            lua_pushboolean(state, false);
            return 1;
        }
    }
    lua_pop(state, 1);
    lua_pushlstring(state, name->data(), name->size());
    lua_createtable(state, 0, 1);
    lua_pushstring(state, "new");
    detail::pushCallbackClosure(state, *callback);
    lua_rawset(state, -3);
    lua_rawset(state, LUA_GLOBALSINDEX);
    lua_pushboolean(state, false);
    return 1;
}

void pushUserTypeMemberTable(lua_State *state, int root,
                             std::string_view typeName, bool create) {
    root = lua_absindex(state, root);
    lua_pushlstring(state, typeName.data(), typeName.size());
    lua_rawget(state, root);
    if (!lua_isnil(state, -1) || !create) {
        return;
    }

    lua_pop(state, 1);
    lua_newtable(state);
    lua_pushlstring(state, typeName.data(), typeName.size());
    lua_pushvalue(state, -2);
    lua_rawset(state, root);
}

bool userTypeMemberExists(lua_State *state, int tag, std::string_view typeName,
                          const std::string &name) {
    const int top = lua_gettop(state);
    lua_getuserdatametatable(state, tag);
    const int metatable = lua_gettop(state);

    lua_rawgetfield(state, metatable, detail::userTypeMethodsKey);
    pushUserTypeMemberTable(state, -1, typeName, false);
    if (lua_isnil(state, -1)) {
        lua_settop(state, top);
    } else {
        lua_pushlstring(state, name.data(), name.size());
        lua_rawget(state, -2);
        const bool isMethod = !lua_isnil(state, -1);
        lua_settop(state, top);
        if (isMethod) {
            return true;
        }
    }

    lua_getuserdatametatable(state, tag);
    lua_rawgetfield(state, -1, detail::userTypePropertiesKey);
    pushUserTypeMemberTable(state, -1, typeName, false);
    if (lua_isnil(state, -1)) {
        lua_settop(state, top);
        return false;
    }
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
    const auto *typeName =
        static_cast<const std::string *>(lua_touserdata(state, 4));
    if (userTypeMemberExists(state, tag, *typeName, *name)) {
        lua_pushboolean(state, true);
        return 1;
    }

    lua_getuserdatametatable(state, tag);
    lua_rawgetfield(state, -1, detail::userTypeMethodsKey);
    pushUserTypeMemberTable(state, -1, *typeName, true);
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
    const auto *typeName =
        static_cast<const std::string *>(lua_touserdata(state, 5));
    if (userTypeMemberExists(state, tag, *typeName, *name)) {
        lua_pushboolean(state, true);
        return 1;
    }

    lua_getuserdatametatable(state, tag);
    lua_rawgetfield(state, -1, detail::userTypePropertiesKey);
    pushUserTypeMemberTable(state, -1, *typeName, true);
    lua_pushlstring(state, name->data(), name->size());
    lua_createtable(state, 0, 2);
    detail::pushCallbackClosure(state, *getter);
    lua_rawseti(state, -2, detail::userTypePropertyGetterIndex);
    if (*setter) {
        detail::pushCallbackClosure(state, *setter);
    } else {
        lua_pushnil(state);
    }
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

std::string pathToUtf8(const std::filesystem::path &path) {
    const std::u8string utf8Path = path.generic_u8string();
    return {reinterpret_cast<const char *>(utf8Path.data()), utf8Path.size()};
}

[[noreturn]] void throwFileError(std::string_view operation,
                                 std::string_view path) {
    throw Error(ErrorDetails{
        .kind = ErrorKind::io,
        .message = "lunaris: could not " + std::string(operation) +
                   " script file '" + std::string(path) + "'",
        .chunkName = std::string(path)});
}

std::string readScriptFile(const std::filesystem::path &path,
                           std::string_view pathText) {
    std::ifstream file(path, std::ios::binary);
    if (!file.is_open()) {
        throwFileError("open", pathText);
    }

    std::string contents;
    std::array<char, 4096> buffer{};
    while (file) {
        file.read(buffer.data(), static_cast<std::streamsize>(buffer.size()));
        contents.append(buffer.data(),
                        static_cast<std::size_t>(file.gcount()));
    }
    if (file.bad()) {
        throwFileError("read", pathText);
    }
    return contents;
}

std::shared_ptr<detail::StateContext>
makeStateContext(const StateOptions &options,
                 std::chrono::milliseconds cpuTimeLimit = {},
                 bool sandboxed = false) {
    constexpr std::size_t defaultSandboxMemoryLimitBytes = 2'000'000'000;
    if (options.allocator == nullptr && options.allocatorUserdata != nullptr) {
        throw std::invalid_argument(
            "lunaris: allocator userdata requires an allocator callback");
    }

    std::size_t memoryLimitBytes = 0;
    if (options.memoryLimitBytes.has_value()) {
        memoryLimitBytes = *options.memoryLimitBytes;
        if (memoryLimitBytes == 0) {
            throw std::invalid_argument(
                "lunaris: memory limit must be greater than zero");
        }
    } else if (sandboxed) {
        memoryLimitBytes = defaultSandboxMemoryLimitBytes;
    }

    if (sandboxed && cpuTimeLimit <= std::chrono::milliseconds::zero()) {
        throw std::invalid_argument(
            "lunaris: sandbox CPU time limit must be greater than zero");
    }

    if (options.allocator == nullptr && memoryLimitBytes == 0 &&
        cpuTimeLimit == std::chrono::milliseconds::zero()) {
        return std::make_shared<detail::StateContext>();
    }

    return std::make_shared<detail::StateContext>(
        options.allocator, options.allocatorUserdata, memoryLimitBytes,
        cpuTimeLimit);
}
} // namespace

State::State() : m_context(std::make_shared<detail::StateContext>()) {
}

State::State(StateOptions options) : m_context(makeStateContext(options)) {
}

State::State(SandboxOptions options)
    : m_context(
          makeStateContext(options.stateOptions, options.cpuTimeLimit, true)) {
    try {
        openLibraries(Library::base, Library::coroutine, Library::table,
                      Library::string, Library::math, Library::utf8,
                      Library::bit32, Library::buffer, Library::vector);
    } catch (const std::bad_alloc &) {
        throw Error(ErrorDetails{
            .kind = ErrorKind::memory,
            .message = "lunaris: sandbox memory limit was exceeded while "
                       "opening libraries"});
    }
    lua_State *state = m_context->luaState();
    if (lua_checkstack(state, 1) == 0) {
        throw Error(ErrorDetails{
            .kind = ErrorKind::memory,
            .message = "lunaris: not enough memory to initialize the sandbox"});
    }
    lua_pushcfunction(state, applySandbox, "lunaris initialize sandbox");
    const int sandboxStatus = lua_pcall(state, 0, 0, 0);
    if (sandboxStatus != LUA_OK) {
        const std::string message = detail::errorValueMessage(state, -1);
        const ErrorKind kind =
            sandboxStatus == LUA_ERRMEM || message == outOfMemoryMessage
                ? ErrorKind::memory
                : ErrorKind::runtime;
        throw Error(ErrorDetails{.kind = kind, .message = message});
    }
    m_context->activateSandbox();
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
    m_context->checkAllocatorFailure();
    if (m_context->isSandboxed()) {
        throw std::invalid_argument(
            "lunaris: libraries are fixed for a sandboxed State");
    }
    // Validate everything first, so that nothing is opened for bad input.
    std::uint16_t mask = 0;
    for (const Library library : libraries) {
        const auto index = std::to_underlying(library);
        if (index >= libraryTable.size()) {
            throw std::invalid_argument("lunaris: invalid Library value");
        }
        mask = static_cast<std::uint16_t>(mask | (1U << index));
    }
    const bool reportMemoryError =
        m_context->m_allocator != nullptr || m_context->m_memoryLimitBytes != 0;
    openByMask(m_context->luaState(), mask, reportMemoryError);
}

void State::openAllLibraries() {
    m_context->checkAllocatorFailure();
    if (m_context->isSandboxed()) {
        throw std::invalid_argument(
            "lunaris: libraries are fixed for a sandboxed State");
    }
    const bool reportMemoryError =
        m_context->m_allocator != nullptr || m_context->m_memoryLimitBytes != 0;
    openByMask(m_context->luaState(), allLibrariesMask, reportMemoryError);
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
    m_context->checkAllocatorFailure();

    if (lua_checkstack(state, 3) == 0) {
        throw Error(ErrorDetails{.kind = ErrorKind::memory,
                                 .message = "lunaris: not enough memory"});
    }
    const std::string globalName(name);
    [[maybe_unused]] const detail::StackGuard stackGuard(state);

    lua_pushcfunction(state, rawSetFunctionGlobal,
                      "lunaris set function global");
    lua_pushlightuserdata(state, const_cast<std::string *>(&globalName));
    lua_pushlightuserdata(state, &callback);
    const bool sandboxed = m_context->isSandboxed();
    if (sandboxed) {
        lua_setreadonly(state, LUA_GLOBALSINDEX, false);
    }
    const int status = lua_pcall(state, 2, 0, 0);
    if (sandboxed) {
        lua_setreadonly(state, LUA_GLOBALSINDEX, true);
    }
    if (status != LUA_OK) {
        const std::string message = detail::errorValueMessage(state, -1);
        const ErrorKind kind =
            status == LUA_ERRMEM || message == "not enough memory"
                ? ErrorKind::memory
                : ErrorKind::runtime;
        throw Error(ErrorDetails{.kind = kind, .message = message});
    }
}

void State::setUserTypeMethodImpl(int tag, std::string_view typeName,
                                  std::string_view name,
                                  std::shared_ptr<detail::Callback> callback) {
    lua_State *state = luaState();
    if (state == nullptr) {
        throw Error(ErrorDetails{.kind = ErrorKind::state,
                                 .message = "lunaris: the State is closed"});
    }
    m_context->checkAllocatorFailure();
    if (lua_checkstack(state, 6) == 0) {
        throw Error(ErrorDetails{.kind = ErrorKind::memory,
                                 .message = "lunaris: not enough memory"});
    }
    const std::string memberName(name);
    const std::string memberType(typeName);
    [[maybe_unused]] const detail::StackGuard stackGuard(state);

    lua_pushcfunction(state, rawSetUserTypeMethod,
                      "lunaris set UserType method");
    lua_pushinteger(state, tag);
    lua_pushlightuserdata(state, const_cast<std::string *>(&memberName));
    lua_pushlightuserdata(state, &callback);
    lua_pushlightuserdata(state, const_cast<std::string *>(&memberType));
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

void State::setUserTypeConstructorImpl(
    const std::type_info &type, std::string_view name,
    std::shared_ptr<detail::Callback> callback) {
    lua_State *state = luaState();
    if (state == nullptr) {
        throw Error(ErrorDetails{.kind = ErrorKind::state,
                                 .message = "lunaris: the State is closed"});
    }
    m_context->checkAllocatorFailure();
    if (lua_checkstack(state, 4) == 0) {
        throw Error(ErrorDetails{.kind = ErrorKind::memory,
                                 .message = "lunaris: not enough memory"});
    }
    std::vector<std::shared_ptr<detail::Callback>> callbacks;
    const auto current = m_context->userTypeConstructor(type);
    if (current) {
        const auto *overload =
            dynamic_cast<const detail::OverloadCallback *>(current.get());
        if (overload == nullptr) {
            throw std::logic_error(
                "lunaris: invalid UserType constructor registration");
        }
        callbacks = overload->callbacks();
    }
    callbacks.push_back(std::move(callback));
    auto overload = std::make_shared<detail::OverloadCallback>(
        std::move(callbacks), m_context);

    const std::string typeName(name);
    [[maybe_unused]] const detail::StackGuard stackGuard(state);
    lua_pushcfunction(state, rawSetUserTypeConstructorGlobal,
                      "lunaris set UserType constructor");
    lua_pushlightuserdata(state, const_cast<std::string *>(&typeName));
    lua_pushlightuserdata(state, &overload);
    lua_pushboolean(state, current != nullptr);
    const bool sandboxed = m_context->isSandboxed();
    if (sandboxed) {
        lua_setreadonly(state, LUA_GLOBALSINDEX, false);
    }
    const int status = lua_pcall(state, 3, 1, 0);
    if (sandboxed) {
        lua_setreadonly(state, LUA_GLOBALSINDEX, true);
    }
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
            "lunaris: UserType constructor name conflicts with a global");
    }
    m_context->setUserTypeConstructor(type, std::move(overload));
}

void State::setUserTypePropertyImpl(int tag, std::string_view typeName,
                                    std::string_view name,
                                    std::shared_ptr<detail::Callback> getter,
                                    std::shared_ptr<detail::Callback> setter) {
    lua_State *state = luaState();
    if (state == nullptr) {
        throw Error(ErrorDetails{.kind = ErrorKind::state,
                                 .message = "lunaris: the State is closed"});
    }
    m_context->checkAllocatorFailure();
    if (lua_checkstack(state, 7) == 0) {
        throw Error(ErrorDetails{.kind = ErrorKind::memory,
                                 .message = "lunaris: not enough memory"});
    }
    const std::string memberName(name);
    const std::string memberType(typeName);
    [[maybe_unused]] const detail::StackGuard stackGuard(state);

    lua_pushcfunction(state, rawSetUserTypeProperty,
                      "lunaris set UserType property");
    lua_pushinteger(state, tag);
    lua_pushlightuserdata(state, const_cast<std::string *>(&memberName));
    lua_pushlightuserdata(state, &getter);
    lua_pushlightuserdata(state, &setter);
    lua_pushlightuserdata(state, const_cast<std::string *>(&memberType));
    const int status = lua_pcall(state, 5, 1, 0);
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
    m_context->checkAllocatorFailure();
    function.ensureOpen();
    if (function.m_stateContext != m_context) {
        throw Error(ErrorDetails{
            .kind = ErrorKind::state,
            .message = "lunaris: the Function belongs to another State"});
    }
    if (lua_checkstack(state, 2) == 0) {
        throw Error(ErrorDetails{.kind = ErrorKind::memory,
                                 .message = "lunaris: not enough memory"});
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
        throw Error(ErrorDetails{.kind = ErrorKind::memory,
                                 .message = "lunaris: not enough memory"});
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
    m_context->checkAllocatorFailure();

    if (chunkName.find('\0') != std::string_view::npos) {
        throw std::invalid_argument("chunkName must not contain a null byte");
    }

    std::string bytecode = Luau::compile(
        std::string(source), Luau::CompileOptions{}, Luau::ParseOptions{});

    return runBytecode(state, bytecode, chunkName);
}

ScriptResult State::runBytecode(lua_State *state, std::string_view bytecode,
                                std::string_view chunkName) {
    std::string luauChunkName = "=";
    luauChunkName.append(chunkName);

    [[maybe_unused]] const detail::StackGuard parentStackGuard{state};
    lua_State *executionState = state;
    if (m_context->isSandboxed()) {
        if (lua_checkstack(state, 2) == 0) {
            throw Error(ErrorDetails{.kind = ErrorKind::memory,
                                     .message = "lunaris: not enough memory"});
        }
        lua_pushcfunction(state, createCoroutineThread,
                          "lunaris create sandbox thread");
        const int status = lua_pcall(state, 0, 1, 0);
        if (status != LUA_OK) {
            const std::string message = errorValueMessage(state, -1);
            const ErrorKind kind =
                status == LUA_ERRMEM || message == outOfMemoryMessage
                    ? ErrorKind::memory
                    : ErrorKind::runtime;
            throw Error(ErrorDetails{.kind = kind, .message = message});
        }
        executionState = lua_tothread(state, -1);
        if (executionState == nullptr) {
            throw std::logic_error(
                "lunaris: failed to create a sandbox execution thread");
        }
    }

    [[maybe_unused]] const detail::StackGuard stackGuard{executionState};
    const int stackTopBefore = stackGuard.getTop();

    RuntimeErrorCapture runtimeError;
    runtimeError.details.kind = ErrorKind::runtime;
    runtimeError.details.chunkName = chunkName;
    lua_pushlightuserdata(executionState, &runtimeError);
    lua_pushcclosure(executionState, runtimeErrorHandler,
                     "lunaris runtime error", 1);
    const int errorHandlerIndex = lua_absindex(executionState, -1);

    if (luau_load(executionState, luauChunkName.c_str(), bytecode.data(),
                  bytecode.size(), LUA_GLOBALSINDEX) != 0) {
        const std::string message = errorValueMessage(executionState, -1);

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

    detail::ExecutionScope executionScope(*m_context);
    const int callStatus =
        lua_pcall(executionState, 0, LUA_MULTRET, errorHandlerIndex);
    if (executionScope.timedOut()) {
        ErrorDetails details;
        details.kind = ErrorKind::timeout;
        details.message = runtimeError.captured
                              ? runtimeError.details.message
                              : "lunaris: CPU time limit exceeded";
        details.chunkName = chunkName;
        details.traceback = runtimeError.details.traceback;
        details.lineNumber = runtimeError.details.lineNumber;
        throw Error(details);
    }
    if (callStatus == LUA_ERRMEM) {
        // Luau does not call the message handler when it is out of memory.
        ErrorDetails details;
        details.kind = ErrorKind::memory;
        details.message = errorValueMessage(executionState, -1);
        details.chunkName = chunkName;
        throw Error(details);
    }
    if (callStatus != LUA_OK) {
        if (!runtimeError.captured) {
            runtimeError.details.message = errorValueMessage(executionState, -1);
        }
        throw Error(runtimeError.details);
    }

    lua_remove(executionState, errorHandlerIndex);

    const int stackTopAfter = lua_gettop(executionState);
    const int newValuesCount = stackTopAfter - stackTopBefore;

    // The result owns each reference as soon as it exists. If lua_ref fails
    // half way, its destructor releases the ones that were made.
    ScriptResult result{m_context, {}};
    result.m_references.reserve(static_cast<std::size_t>(newValuesCount));
    for (int i = 1; i <= newValuesCount; ++i) {
        result.m_references.push_back(
            lua_ref(executionState, stackTopBefore + i));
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

ScriptResult State::scriptFile(const std::filesystem::path &path,
                               BytecodeTrust bytecodeTrust) {
    lua_State *state = luaState();
    if (state == nullptr) {
        throw Error(ErrorDetails{.kind = ErrorKind::state,
                                 .message = "lunaris: the State is closed"});
    }
    m_context->checkAllocatorFailure();

    if (bytecodeTrust != BytecodeTrust::untrusted &&
        bytecodeTrust != BytecodeTrust::trusted) {
        throw std::invalid_argument("lunaris: invalid BytecodeTrust value");
    }

    const std::string pathText = pathToUtf8(path);
    if (pathText.find('\0') != std::string::npos) {
        throw std::invalid_argument("lunaris: script file path has a null byte");
    }

    const std::filesystem::path extension = path.extension();
    const bool isSource = extension == ".lua" || extension == ".luau";
    const bool isBytecode = extension == ".luac";
    if (!isSource && !isBytecode) {
        throw std::invalid_argument(
            "lunaris: script files must use .lua, .luau, or .luac");
    }
    if (isBytecode && bytecodeTrust != BytecodeTrust::trusted) {
        throw std::invalid_argument(
            "lunaris: loading .luac bytecode requires BytecodeTrust::trusted");
    }

    const std::string contents = readScriptFile(path, pathText);
    if (isSource) {
        return script(contents, pathText);
    }
    return runBytecode(state, contents, pathText);
}

std::expected<ScriptResult, Error>
State::safeScriptFile(const std::filesystem::path &path,
                      BytecodeTrust bytecodeTrust) {
    try {
        return scriptFile(path, bytecodeTrust);
    } catch (const Error &error) {
        return std::unexpected(error);
    }
}
} // namespace lunaris
