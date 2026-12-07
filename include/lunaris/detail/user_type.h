#pragma once

#include <lua.h>

#include <memory>
#include <optional>
#include <string_view>
#include <stdexcept>
#include <typeinfo>

namespace lunaris::detail {

inline constexpr const char *userTypeMethodsKey = "__lunaris_methods";
inline constexpr const char *userTypePropertiesKey = "__lunaris_properties";
inline constexpr int userTypePropertyGetterIndex = 1;
inline constexpr int userTypePropertySetterIndex = 2;

using UserTypeDestroyer = void (*)(lua_State *, void *);

struct UserTypeStorageHeader {
    const std::type_info *type;
    UserTypeDestroyer destroy;
    std::string_view typeName;
};

template <typename T> struct UserTypeStorage;

template <typename T>
void destroyUserType(lua_State *, void *userdata) noexcept {
    std::destroy_at(static_cast<UserTypeStorage<T> *>(userdata));
}

template <typename T> struct UserTypeStorage {
    UserTypeStorageHeader header{&typeid(T), &destroyUserType<T>, {}};
    std::optional<T> value;
    std::shared_ptr<T> sharedValue;

    [[nodiscard]] T &get() {
        if (sharedValue) {
            return *sharedValue;
        }
        if (!value) {
            throw std::logic_error(
                "lunaris: UserType userdata is not initialized");
        }
        return *value;
    }
};

inline void destroyUserTypeStorage(lua_State *state, void *userdata) noexcept {
    auto *header = static_cast<UserTypeStorageHeader *>(userdata);
    if (header->destroy != nullptr) {
        header->destroy(state, userdata);
    }
}

} // namespace lunaris::detail
