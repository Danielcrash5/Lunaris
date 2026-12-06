#pragma once

#include <lua.h>

#include <memory>
#include <optional>

namespace lunaris::detail {

template <typename T> struct UserTypeStorage {
    std::optional<T> value;
};

template <typename T>
void destroyUserType(lua_State *, void *userdata) noexcept {
    std::destroy_at(static_cast<UserTypeStorage<T> *>(userdata));
}

} // namespace lunaris::detail
