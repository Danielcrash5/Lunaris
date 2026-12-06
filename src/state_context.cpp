#include "lunaris/detail/state_context.h"

#include "lunaris/error.h"

#include <lua.h>
#include <lualib.h>

#include <memory>
#include <new>
#include <stdexcept>
#include <string>
#include <typeindex>

namespace lunaris::detail {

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
