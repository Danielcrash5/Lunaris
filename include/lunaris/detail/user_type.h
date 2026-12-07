#pragma once

#include <lua.h>

#include <memory>
#include <optional>

namespace lunaris::detail {

inline constexpr const char *userTypeMethodsKey = "__lunaris_methods";
inline constexpr const char *userTypePropertiesKey = "__lunaris_properties";
inline constexpr int userTypePropertyGetterIndex = 1;
inline constexpr int userTypePropertySetterIndex = 2;

template <typename T> struct UserTypeStorage {
    std::optional<T> value;
    std::shared_ptr<T> sharedValue;

    [[nodiscard]] T &get() {
        return sharedValue ? *sharedValue : *value;
    }
};

template <typename T>
void destroyUserType(lua_State *, void *userdata) noexcept {
    std::destroy_at(static_cast<UserTypeStorage<T> *>(userdata));
}

} // namespace lunaris::detail
