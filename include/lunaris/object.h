#pragma once

#include "lunaris/detail/user_type.h"
#include "lunaris/script_result.h"

#include <lua.h>

#include <functional>
#include <memory>
#include <typeinfo>
#include <utility>
#include <vector>

namespace lunaris {
class Variable;
class TableField;

namespace detail {
class StateContext;
struct ObjectAccess;
} // namespace detail

/// @brief A retained handle to any Luau value, including nil.
///
/// Copies retain the same value independently. The handle becomes invalid
/// when its State closes. Destroying an invalid handle is safe.
class Object {
  public:
    /// @brief Copies the registry reference.
    /// @param other The handle to copy.
    /// @throws Error with ErrorKind::state if the State is closed.
    /// @throws std::bad_alloc if allocation fails.
    Object(const Object &other);

    /// @brief Replaces this handle with a copy of another handle.
    /// @param other The handle to copy.
    /// @return This handle.
    /// @throws Error with ErrorKind::state if the source State is closed.
    /// @throws std::bad_alloc if allocation fails.
    Object &operator=(const Object &other);

    /// @brief Moves the handle.
    /// @param other The handle to move from.
    Object(Object &&other) noexcept = default;

    /// @brief Moves the handle.
    /// @param other The handle to move from.
    /// @return This handle.
    Object &operator=(Object &&other) noexcept = default;

    /// @brief Releases the reference if the State is open.
    ~Object() = default;

    /// @brief Gets the Luau type of the retained value.
    /// @return The value's type.
    /// @throws Error with ErrorKind::state if the State is closed.
    [[nodiscard]] Type type() const;

    /// @brief Reads the value using the same rules as ScriptResult::get().
    /// @tparam T The requested C++ type.
    /// @return The converted value or retained handle.
    /// @throws Error if the State is closed or the value has the wrong type
    /// or is outside the requested range.
    /// @throws std::bad_alloc if copying a value fails.
    template <GettableValue T> [[nodiscard]] T get() const {
        return m_value.get<T>(0);
    }

    /// @brief Borrows a registered UserType for the duration of a call.
    /// @tparam T The registered C++ type.
    /// @param visitor A callable taking T&. It must not retain the reference.
    /// @throws Error if the State is closed or the value has another type.
    template <typename T, typename Visitor>
        requires std::invocable<Visitor, T &> &&
                 std::same_as<std::invoke_result_t<Visitor, T &>, void>
    void visitUserType(Visitor &&visitor) const;

    /// @brief Compares values using Luau raw equality.
    /// @param other The value to compare.
    /// @return True when both values are equal. Values from different States
    /// compare unequal.
    /// @throws Error with ErrorKind::state if either State is closed.
    [[nodiscard]] bool operator==(const Object &other) const;

  private:
    friend class ScriptResult;
    friend struct detail::ObjectAccess;

    explicit Object(ScriptResult value) noexcept : m_value(std::move(value)) {
    }
    ScriptResult m_value;
};

namespace detail {
/// Internal bridge for retaining and pushing values across the API.
struct ObjectAccess {
    static Object retain(const std::shared_ptr<StateContext> &context,
                         lua_State *state, int index);
    static void validate(const Object &object, const StateContext &context);
    static void push(const Object &object, lua_State *state,
                     const StateContext &context);
    static std::vector<std::pair<Object, Object>> entries(const Object &object);
    static void *userdata(const Object &object, const std::type_info &type);
};
} // namespace detail

template <typename T, typename Visitor>
    requires std::invocable<Visitor, T &> &&
             std::same_as<std::invoke_result_t<Visitor, T &>, void>
void Object::visitUserType(Visitor &&visitor) const {
    auto *storage = static_cast<detail::UserTypeStorage<T> *>(
        detail::ObjectAccess::userdata(*this, typeid(T)));
    std::invoke(std::forward<Visitor>(visitor), storage->get());
}
} // namespace lunaris
