#include "lunaris/detail/state_context.h"

#include "lunaris/detail/stack_guard.h"
#include "lunaris/detail/user_type.h"
#include "lunaris/error.h"

#include <lua.h>
#include <lualib.h>

#include <algorithm>
#include <cstdlib>
#include <memory>
#include <new>
#include <ranges>
#include <stdexcept>
#include <string>
#include <typeindex>
#include <utility>

namespace lunaris::detail {
namespace {

int userTypeIndex(lua_State *state) {
    if (lua_getmetatable(state, 1) == 0) {
        return 0;
    }
    const int metatable = lua_gettop(state);
    const auto *header =
        static_cast<const UserTypeStorageHeader *>(lua_touserdata(state, 1));
    if (header == nullptr || header->type == nullptr ||
        header->typeName.empty()) {
        luaL_error(state, "lunaris: invalid UserType userdata");
        return 0;
    }

    lua_rawgetfield(state, metatable, userTypeMethodsKey);
    lua_pushlstring(state, header->typeName.data(), header->typeName.size());
    lua_rawget(state, -2);
    if (lua_istable(state, -1)) {
        lua_pushvalue(state, 2);
        lua_rawget(state, -2);
        if (!lua_isnil(state, -1)) {
            return 1;
        }
        lua_pop(state, 1);
    }
    lua_pop(state, 1);

    lua_rawgetfield(state, metatable, userTypePropertiesKey);
    lua_pushlstring(state, header->typeName.data(), header->typeName.size());
    lua_rawget(state, -2);
    if (!lua_istable(state, -1)) {
        return 0;
    }
    lua_pushvalue(state, 2);
    lua_rawget(state, -2);
    if (lua_isnil(state, -1)) {
        return 0;
    }
    lua_rawgeti(state, -1, userTypePropertyGetterIndex);
    lua_pushvalue(state, 1);
    lua_call(state, 1, 1);
    return 1;
}

int userTypeNewIndex(lua_State *state) {
    if (lua_getmetatable(state, 1) == 0) {
        luaL_error(state, "lunaris: UserType has no writable properties");
        return 0;
    }
    const int metatable = lua_gettop(state);
    const auto *header =
        static_cast<const UserTypeStorageHeader *>(lua_touserdata(state, 1));
    if (header == nullptr || header->type == nullptr ||
        header->typeName.empty()) {
        luaL_error(state, "lunaris: invalid UserType userdata");
        return 0;
    }

    lua_rawgetfield(state, metatable, userTypePropertiesKey);
    lua_pushlstring(state, header->typeName.data(), header->typeName.size());
    lua_rawget(state, -2);
    if (!lua_istable(state, -1)) {
        luaL_error(state, "lunaris: unknown or read-only UserType property");
        return 0;
    }
    lua_pushvalue(state, 2);
    lua_rawget(state, -2);
    if (lua_isnil(state, -1)) {
        luaL_error(state, "lunaris: unknown or read-only UserType property");
        return 0;
    }
    lua_rawgeti(state, -1, userTypePropertySetterIndex);
    if (lua_isnil(state, -1)) {
        luaL_error(state, "lunaris: unknown or read-only UserType property");
        return 0;
    }
    lua_pushvalue(state, 1);
    lua_pushvalue(state, 3);
    lua_call(state, 2, 0);
    return 0;
}

int createUserTypeMetatable(lua_State *state) {
    const int tag = static_cast<int>(lua_tointeger(state, 1));
    lua_newtable(state);
    lua_pushcfunction(state, userTypeIndex, "lunaris UserType __index");
    lua_setfield(state, -2, "__index");
    lua_pushcfunction(state, userTypeNewIndex, "lunaris UserType __newindex");
    lua_setfield(state, -2, "__newindex");
    lua_newtable(state);
    lua_rawsetfield(state, -2, userTypeMethodsKey);
    lua_newtable(state);
    lua_rawsetfield(state, -2, userTypePropertiesKey);
    lua_setuserdatametatable(state, tag);
    return 0;
}

void initializeUserTypeMetatable(lua_State *state, int tag) {
    if (lua_checkstack(state, 2) == 0) {
        throw Error(ErrorDetails{.kind = ErrorKind::memory,
                                 .message = "lunaris: not enough memory"});
    }
    [[maybe_unused]] const StackGuard stackGuard(state);
    lua_pushcfunction(state, createUserTypeMetatable,
                      "lunaris initialize UserType");
    lua_pushinteger(state, tag);
    const int status = lua_pcall(state, 1, 0, 0);
    if (status == LUA_OK) {
        return;
    }

    const char *error = lua_tostring(state, -1);
    const std::string message =
        error == nullptr ? "lunaris: could not initialize UserType metatable"
                         : error;
    lua_pop(state, 1);
    if (status == LUA_ERRMEM) {
        throw Error(
            ErrorDetails{.kind = ErrorKind::memory, .message = message});
    }
    throw Error(ErrorDetails{.kind = ErrorKind::runtime, .message = message});
}

} // namespace

StateContext::StateContext() {
    m_luaState.reset(lua_newstate(&StateContext::allocate, this));
    if (!m_luaState) {
        throw std::bad_alloc();
    }
}

StateContext::StateContext(lua_Alloc allocator, void *allocatorUserdata,
                           std::size_t memoryLimitBytes,
                           std::chrono::milliseconds cpuTimeLimit)
    : m_memoryLimitBytes(memoryLimitBytes), m_allocator(allocator),
      m_allocatorUserdata(allocatorUserdata), m_cpuTimeLimit(cpuTimeLimit) {
    if (cpuTimeLimit < std::chrono::milliseconds::zero() ||
        (cpuTimeLimit > std::chrono::milliseconds::zero() &&
         memoryLimitBytes == 0)) {
        throw std::invalid_argument("lunaris: invalid State limits");
    }
    if (allocator == nullptr && allocatorUserdata != nullptr) {
        throw std::invalid_argument(
            "lunaris: allocator userdata requires an allocator callback");
    }

    m_luaState.reset(lua_newstate(&StateContext::allocate, this));
    if (!m_luaState) {
        throw Error(ErrorDetails{
            .kind = ErrorKind::memory,
            .message = "lunaris: could not create the Luau State with the "
                       "configured allocator"});
    }
}

StateContext::~StateContext() {
    close();
}

lua_State *StateContext::luaState() const noexcept {
    return m_luaState.get();
}

bool StateContext::isOpen() const noexcept {
    return m_luaState != nullptr;
}

bool StateContext::isSandboxed() const noexcept {
    return m_sandboxed;
}

void StateContext::activateSandbox() noexcept {
    m_sandboxed = true;
    lua_Callbacks *callbacks = lua_callbacks(m_luaState.get());
    callbacks->userdata = this;
    callbacks->interrupt = &StateContext::interrupt;
    callbacks->userthread = &StateContext::sandboxThread;
}

bool StateContext::checkExecutionDeadline() noexcept {
    if (!m_deadline || std::chrono::steady_clock::now() < *m_deadline) {
        return false;
    }
    m_timedOut = true;
    return true;
}

bool StateContext::executionTimedOut() const noexcept {
    return m_timedOut;
}

void StateContext::checkAllocatorFailure() {
    if (!m_allocatorFailure) {
        return;
    }
    m_allocatorFailure = false;
    throw Error(ErrorDetails{
        .kind = ErrorKind::memory,
        .message = "lunaris: custom allocator threw while freeing memory"});
}

void *StateContext::allocate(void *userData, void *pointer, std::size_t oldSize,
                             std::size_t newSize) noexcept {
    auto &context = *static_cast<StateContext *>(userData);
    if (newSize == 0) {
        bool released = true;
        if (context.m_allocator == nullptr) {
            std::free(pointer);
        } else {
            try {
                if (context.m_allocator(context.m_allocatorUserdata, pointer,
                                        oldSize, 0) != nullptr) {
                    context.m_allocatorFailure = true;
                    released = false;
                }
            } catch (...) {
                context.m_allocatorFailure = true;
                released = false;
            }
        }
        if (released && context.m_memoryLimitBytes != 0 && pointer != nullptr) {
            context.m_allocatedBytes = oldSize <= context.m_allocatedBytes
                                           ? context.m_allocatedBytes - oldSize
                                           : 0;
        }
        return nullptr;
    }

    std::size_t retainedBytes = context.m_allocatedBytes;
    if (context.m_memoryLimitBytes != 0) {
        if (pointer != nullptr) {
            if (oldSize > retainedBytes) {
                return nullptr;
            }
            retainedBytes -= oldSize;
        }
        if (retainedBytes > context.m_memoryLimitBytes ||
            newSize > context.m_memoryLimitBytes - retainedBytes) {
            return nullptr;
        }
    }

    void *result = nullptr;
    try {
        result = context.m_allocator == nullptr
                     ? std::realloc(pointer, newSize)
                     : context.m_allocator(context.m_allocatorUserdata, pointer,
                                           oldSize, newSize);
    } catch (...) {
        return nullptr;
    }
    if (result != nullptr && context.m_memoryLimitBytes != 0) {
        context.m_allocatedBytes = retainedBytes + newSize;
    }
    return result;
}

void StateContext::interrupt(lua_State *state, int) {
    auto *context = static_cast<StateContext *>(lua_callbacks(state)->userdata);
    if (context != nullptr && context->checkExecutionDeadline()) {
        luaL_error(state, "%s", "lunaris: CPU time limit exceeded");
    }
}

void StateContext::sandboxThread(lua_State *parent, lua_State *thread) {
    if (parent != nullptr) {
        luaL_sandboxthread(thread);
    }
}

int StateContext::registerUserType(const std::type_info &type,
                                   std::string_view name,
                                   lua_Destructor destructor) {
    if (!m_luaState) {
        throw Error(ErrorDetails{.kind = ErrorKind::state,
                                 .message = "lunaris: the State is closed"});
    }
    checkAllocatorFailure();
    if (name.empty()) {
        throw std::invalid_argument("lunaris: UserType name cannot be empty");
    }

    const std::type_index typeIndex(type);
    if (const auto registered = m_userTypeTags.find(typeIndex);
        registered != m_userTypeTags.end()) {
        if (m_userTypeNamesByType.at(typeIndex) != name) {
            throw std::invalid_argument(
                "lunaris: this C++ type is already registered with another "
                "name");
        }
        return registered->second;
    }

    for (const auto &[registeredType, registeredName] :
         m_userTypeNamesByType) {
        (void)registeredType;
        if (registeredName == name) {
            throw std::invalid_argument(
                "lunaris: this UserType name is already registered");
        }
    }

    const bool allocateTag = m_userTypeNames.size() < LUA_UTAG_LIMIT;
    const int tag = allocateTag
                        ? static_cast<int>(m_userTypeNames.size())
                        : (m_fallbackUserTypeTag >= 0
                               ? m_fallbackUserTypeTag
                               : LUA_UTAG_LIMIT - 1);
    if (allocateTag) {
        m_userTypeNames.emplace_back(name);
    }

    bool insertedType = false;
    bool insertedName = false;
    try {
        const auto [entry, inserted] = m_userTypeTags.emplace(typeIndex, tag);
        if (!inserted) {
            if (allocateTag) {
                m_userTypeNames.pop_back();
            }
            return entry->second;
        }
        insertedType = true;
        insertedName =
            m_userTypeNamesByType.emplace(typeIndex, std::string(name)).second;
    } catch (...) {
        if (insertedType) {
            m_userTypeTags.erase(typeIndex);
        }
        if (allocateTag) {
            m_userTypeNames.pop_back();
        }
        throw;
    }
    if (!insertedName) {
        m_userTypeTags.erase(typeIndex);
        if (allocateTag) {
            m_userTypeNames.pop_back();
        }
        throw std::logic_error("lunaris: duplicate UserType registration");
    }

    if (allocateTag) {
        try {
            initializeUserTypeMetatable(m_luaState.get(), tag);
        } catch (...) {
            m_userTypeTags.erase(typeIndex);
            m_userTypeNamesByType.erase(typeIndex);
            m_userTypeNames.pop_back();
            throw;
        }
        lua_setuserdatadtor(m_luaState.get(), tag, destructor);
    } else if (m_fallbackUserTypeTag < 0) {
        m_fallbackUserTypeTag = tag;
    }

    return tag;
}

int StateContext::userTypeTag(const std::type_info &type) const {
    const auto registered = m_userTypeTags.find(std::type_index(type));
    return registered == m_userTypeTags.end() ? -1 : registered->second;
}

std::string_view StateContext::userTypeName(int tag) const noexcept {
    if (tag < 0 || static_cast<std::size_t>(tag) >= m_userTypeNames.size()) {
        return {};
    }
    return m_userTypeNames[static_cast<std::size_t>(tag)];
}

std::string_view
StateContext::userTypeName(const std::type_info &type) const noexcept {
    const auto registered = m_userTypeNamesByType.find(std::type_index(type));
    return registered == m_userTypeNamesByType.end()
               ? std::string_view{}
               : std::string_view(registered->second);
}

bool StateContext::isUserTypeTag(int tag) const noexcept {
    return tag >= 0 && static_cast<std::size_t>(tag) < m_userTypeNames.size();
}

void StateContext::registerEnum(const std::type_info &type,
                                std::span<const std::int64_t> values) {
    std::vector<std::int64_t> registeredValues(values.begin(), values.end());
    std::ranges::sort(registeredValues);
    if (std::ranges::adjacent_find(registeredValues) != registeredValues.end()) {
        throw std::invalid_argument(
            "lunaris: enum values must not contain duplicates");
    }

    const auto [entry, inserted] =
        m_enumValues.emplace(std::type_index(type), registeredValues);
    if (!inserted && entry->second != registeredValues) {
        throw std::invalid_argument(
            "lunaris: this enum is already registered with different values");
    }
}

bool StateContext::isEnumValue(const std::type_info &type,
                               std::int64_t value) const noexcept {
    const auto registered = m_enumValues.find(std::type_index(type));
    return registered != m_enumValues.end() &&
           std::binary_search(registered->second.begin(),
                              registered->second.end(), value);
}

bool StateContext::isEnumRegistered(const std::type_info &type) const noexcept {
    return m_enumValues.contains(std::type_index(type));
}

std::shared_ptr<Callback>
StateContext::userTypeConstructor(const std::type_info &type) const {
    const auto constructor =
        m_userTypeConstructors.find(std::type_index(type));
    return constructor == m_userTypeConstructors.end() ? nullptr
                                                        : constructor->second;
}

void StateContext::setUserTypeConstructor(const std::type_info &type,
                                          std::shared_ptr<Callback> callback) {
    m_userTypeConstructors.insert_or_assign(std::type_index(type),
                                            std::move(callback));
}

void StateContext::close() noexcept {
    m_userTypeConstructors.clear();
    m_luaState.reset();
}

ExecutionScope::ExecutionScope(StateContext &context) noexcept
    : m_context(context), m_previousDeadline(context.m_deadline),
      m_previousTimedOut(context.m_timedOut),
      m_active(context.m_sandboxed) {
    if (!m_active) {
        return;
    }

    using Clock = std::chrono::steady_clock;
    const Clock::time_point now = Clock::now();
    const auto remaining =
        std::chrono::duration_cast<std::chrono::milliseconds>(
            Clock::time_point::max() - now);
    if (context.m_cpuTimeLimit >= remaining) {
        context.m_deadline = Clock::time_point::max();
    } else {
        context.m_deadline =
            now + std::chrono::duration_cast<Clock::duration>(
                      context.m_cpuTimeLimit);
    }
    context.m_timedOut = false;
}

ExecutionScope::~ExecutionScope() {
    if (m_active) {
        m_context.m_deadline = m_previousDeadline;
        m_context.m_timedOut = m_previousTimedOut;
    }
}

bool ExecutionScope::timedOut() const noexcept {
    return m_active && m_context.m_timedOut;
}

} // namespace lunaris::detail
