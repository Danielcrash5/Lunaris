#include "lunaris/detail/state_context.h"

#include "lunaris/detail/stack_guard.h"
#include "lunaris/detail/user_type.h"
#include "lunaris/error.h"

#include <lua.h>
#include <lualib.h>

#include <memory>
#include <new>
#include <stdexcept>
#include <string>
#include <typeindex>

namespace lunaris::detail {
namespace {

int userTypeIndex(lua_State *state) {
    if (lua_getmetatable(state, 1) == 0) {
        return 0;
    }
    const int metatable = lua_gettop(state);

    lua_rawgetfield(state, metatable, userTypeMethodsKey);
    lua_pushvalue(state, 2);
    lua_rawget(state, -2);
    if (!lua_isnil(state, -1)) {
        return 1;
    }
    lua_pop(state, 1);

    lua_rawgetfield(state, metatable, userTypePropertiesKey);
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

    lua_rawgetfield(state, metatable, userTypePropertiesKey);
    lua_pushvalue(state, 2);
    lua_rawget(state, -2);
    if (lua_isnil(state, -1)) {
        luaL_error(state, "lunaris: unknown or read-only UserType property");
        return 0;
    }
    lua_rawgeti(state, -1, userTypePropertySetterIndex);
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
        throw std::bad_alloc();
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

StateContext::StateContext() : m_luaState(luaL_newstate()) {
    if (!m_luaState) {
        throw std::bad_alloc();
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

int StateContext::registerUserType(const std::type_info &type,
                                   std::string_view name,
                                   lua_Destructor destructor) {
    if (!m_luaState) {
        throw Error(ErrorDetails{.kind = ErrorKind::state,
                                 .message = "lunaris: the State is closed"});
    }
    if (name.empty()) {
        throw std::invalid_argument("lunaris: UserType name cannot be empty");
    }

    const std::type_index typeIndex(type);
    if (const auto registered = m_userTypeTags.find(typeIndex);
        registered != m_userTypeTags.end()) {
        if (m_userTypeNames[static_cast<std::size_t>(registered->second)] !=
            name) {
            throw std::invalid_argument(
                "lunaris: this C++ type is already registered with another "
                "name");
        }
        return registered->second;
    }

    for (const std::string &registeredName : m_userTypeNames) {
        if (registeredName == name) {
            throw std::invalid_argument(
                "lunaris: this UserType name is already registered");
        }
    }
    if (m_userTypeNames.size() >= LUA_UTAG_LIMIT) {
        throw Error(ErrorDetails{
            .kind = ErrorKind::range,
            .message = "lunaris: the Luau userdata tag limit was reached"});
    }

    const int tag = static_cast<int>(m_userTypeNames.size());
    m_userTypeNames.emplace_back(name);
    try {
        const auto [entry, inserted] = m_userTypeTags.emplace(typeIndex, tag);
        if (!inserted) {
            m_userTypeNames.pop_back();
            return entry->second;
        }
    } catch (...) {
        m_userTypeNames.pop_back();
        throw;
    }

    try {
        initializeUserTypeMetatable(m_luaState.get(), tag);
    } catch (...) {
        m_userTypeTags.erase(typeIndex);
        m_userTypeNames.pop_back();
        throw;
    }

    lua_setuserdatadtor(m_luaState.get(), tag, destructor);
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

void StateContext::close() noexcept {
    m_luaState.reset();
}

} // namespace lunaris::detail
