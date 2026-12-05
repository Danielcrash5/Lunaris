#pragma once

#include "lunaris/buffer.h"
#include "lunaris/type.h"

#include <algorithm>
#include <concepts>
#include <cstdint>
#include <limits>
#include <memory>
#include <string>
#include <type_traits>
#include <utility>
#include <vector>

namespace lunaris {

class State;

namespace detail {
class StateContext;

/// The largest integer a Luau number (a double) holds without losing
/// information: 2^53 - 1. 2^53 is excluded because 2^53 + 1 rounds to it.
inline constexpr double maxSafeInteger = 9007199254740991.0;

/// The integer types ScriptResult::get<T>() accepts: no bool, no character
/// types, at most 64 bits wide.
template <typename T>
concept GettableInteger =
    std::integral<T> && !std::same_as<T, bool> && !std::same_as<T, char> &&
    !std::same_as<T, wchar_t> && !std::same_as<T, char8_t> &&
    !std::same_as<T, char16_t> && !std::same_as<T, char32_t> &&
    sizeof(T) <= 8;

/// The inclusive range of values of an integer type T that get<T>() accepts.
struct IntegerBounds {
    double lower; ///< Smallest accepted value.
    double upper; ///< Largest accepted value.
};

/// Computes the bounds for T: the range of T, narrowed to +-(2^53 - 1).
template <GettableInteger T>
constexpr IntegerBounds integerBounds() noexcept {
    return {
        .lower = std::max(static_cast<double>(std::numeric_limits<T>::min()),
                          -maxSafeInteger),
        .upper = std::min(static_cast<double>(std::numeric_limits<T>::max()),
                          maxSafeInteger),
    };
}
} // namespace detail

/// @brief The C++ types ScriptResult::get<T>() can return: `bool`, `float`,
/// `double`, `std::string`, Buffer and the integer types of up to 64 bits
/// (not `bool` and not the character types such as `char` or `char8_t`).
/// Types with `const`, `volatile` or a reference are not accepted.
template <typename T>
concept GettableValue =
    std::same_as<T, std::remove_cv_t<T>> &&
    (std::same_as<T, bool> || std::same_as<T, float> ||
     std::same_as<T, double> || std::same_as<T, std::string> ||
     std::same_as<T, Buffer> || detail::GettableInteger<T>);

/// @brief The values a script returned.
///
/// A script can return any number of values (`return 1, "a"`). A ScriptResult
/// keeps them alive in the Luau state until it is destroyed, so that they can
/// be inspected afterwards. Indices start at 0.
///
/// A ScriptResult shares the context of the State it comes from. It becomes
/// invalid when that State is closed: size() still reports the number of
/// values, but type() and get<T>() throw. Destroying it afterwards is safe.
///
/// A ScriptResult cannot be copied, only moved. A moved-from object is empty
/// and may only be destroyed or assigned to.
class ScriptResult {
  public:
    /// @brief Releases the values this object holds. Does nothing if the State
    /// is already closed. Never throws.
    ~ScriptResult();

    /// @brief Moves the values of another ScriptResult into this one. The other
    /// object is empty afterwards.
    /// @param other The ScriptResult to move from.
    ScriptResult(ScriptResult &&other) noexcept = default;

    /// @brief Releases the values this object holds and takes over those of
    /// another ScriptResult. The other object is empty afterwards. Assigning an
    /// object to itself has no effect.
    /// @param other The ScriptResult to move from.
    /// @return A reference to this ScriptResult.
    ScriptResult &operator=(ScriptResult &&other) noexcept;

    /// @brief Deleted copy constructor. A ScriptResult cannot be copied.
    ScriptResult(const ScriptResult &other) = delete;

    /// @brief Deleted copy assignment operator. A ScriptResult cannot be
    /// copied.
    /// @return Not applicable, the operator is deleted.
    ScriptResult &operator=(const ScriptResult &other) = delete;

    /// @brief Gets the number of values the script returned.
    /// @return The number of values. 0 if the script returned nothing.
    [[nodiscard]] std::uint32_t size() const noexcept;

    /// @brief Gets the type of a returned value.
    /// @param index The index of the value, starting at 0.
    /// @return The type of the value at the given index.
    /// @throws std::out_of_range if the index is not smaller than size().
    /// @throws Error with ErrorKind::state if the State is closed.
    [[nodiscard]] Type type(std::uint32_t index) const;

    /// @brief Gets the value at the given index as the requested C++ type.
    ///
    /// Luau types are never converted into each other. The string `"10"` is
    /// not a number, a number is not a string and `0` is not `false`. Only the
    /// following pairs work, everything else is an Error with
    /// ErrorKind::type:
    ///
    /// | T                          | Luau type | Rule                        |
    /// |----------------------------|-----------|-----------------------------|
    /// | `bool`                     | boolean   | exact value                 |
    /// | `double`                   | number    | exact value, including NaN and +-inf |
    /// | `float`                    | number    | rounded; NaN and +-inf unchanged; a finite value beyond the range of `float` is ErrorKind::range |
    /// | integer types (see below)  | number    | must be a whole number and in range |
    /// | `std::string`              | string    | all bytes, including NUL    |
    /// | Buffer                     | buffer    | a copy of the bytes         |
    ///
    /// Integers: Luau numbers are doubles, so a whole number above 2^53 may
    /// already have lost information. Every integer type is therefore limited
    /// to +-(2^53 - 1), even `std::int64_t` and `std::uint64_t`. A number that
    /// is not finite or has a fractional part is an Error with
    /// ErrorKind::type. A whole number outside the range of T, or outside
    /// +-(2^53 - 1), is an Error with ErrorKind::range. `-0.0` gives 0.
    /// `bool` and the character types are not integers here. There is no
    /// `std::string_view`, because it would point into memory of the State.
    ///
    /// @tparam T The type to return, see GettableValue.
    /// @param index The index of the value, starting at 0.
    /// @return The value at the given index.
    /// @throws std::out_of_range if the index is not smaller than size().
    /// @throws Error with ErrorKind::state if the State is closed.
    /// @throws Error with ErrorKind::type if the value has the wrong Luau type
    /// or, for an integer type, is not a whole number. The message names the
    /// expected and the actual type.
    /// @throws Error with ErrorKind::range if the value is out of range for T.
    /// @throws std::bad_alloc if copying a string or a Buffer runs out of
    /// memory.
    template <GettableValue T>
    [[nodiscard]] T get(std::uint32_t index) const {
        if constexpr (std::same_as<T, bool>) {
            return getBool(index);
        } else if constexpr (std::same_as<T, double>) {
            return getDouble(index);
        } else if constexpr (std::same_as<T, float>) {
            return getFloat(index);
        } else if constexpr (std::same_as<T, std::string>) {
            return getString(index);
        } else if constexpr (std::same_as<T, Buffer>) {
            return getBuffer(index);
        } else {
            constexpr detail::IntegerBounds bounds =
                detail::integerBounds<T>();
            return static_cast<T>(
                getIntegral(index, bounds.lower, bounds.upper));
        }
    }

  private:
    friend class ::lunaris::State;

    [[nodiscard]] bool getBool(std::uint32_t index) const;
    [[nodiscard]] double getDouble(std::uint32_t index) const;
    [[nodiscard]] float getFloat(std::uint32_t index) const;
    /// Returns a whole number between lower and upper (inclusive) as a double.
    [[nodiscard]] double getIntegral(std::uint32_t index, double lower,
                                     double upper) const;
    [[nodiscard]] std::string getString(std::uint32_t index) const;
    [[nodiscard]] Buffer getBuffer(std::uint32_t index) const;

    /// @brief Creates a ScriptResult. Only a State creates them.
    /// @param stateContext The context of the State the values live in.
    /// @param references Registry references to the values, in order.
    ScriptResult(std::shared_ptr<detail::StateContext> stateContext,
                 std::vector<int> references) noexcept
        : m_stateContext(std::move(stateContext)),
          m_references(std::move(references)) {
    }

    /// @brief Releases all references, if the State is still open.
    void release() noexcept;

    /// @brief The context of the State the values live in.
    std::shared_ptr<detail::StateContext> m_stateContext;

    /// @brief Registry references to the returned values, in order.
    std::vector<int> m_references;
};

} // namespace lunaris
