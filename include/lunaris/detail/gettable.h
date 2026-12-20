#pragma once

#include "lunaris/buffer.h"
#include "lunaris/exact_integer.h"

#include <algorithm>
#include <concepts>
#include <cstdint>
#include <limits>
#include <string>
#include <string_view>
#include <type_traits>

namespace lunaris {

class Function;
class Table;

namespace detail {

/// The largest integer a Luau number (a double) holds without losing
/// information: 2^53 - 1. 2^53 is excluded because 2^53 + 1 rounds to it.
inline constexpr double maxSafeInteger = 9007199254740991.0;

/// The integer types that can be read and written: no bool, no character
/// types, at most 64 bits wide.
template <typename T>
concept GettableInteger =
    std::integral<T> && !std::same_as<T, bool> && !std::same_as<T, char> &&
    !std::same_as<T, wchar_t> && !std::same_as<T, char8_t> &&
    !std::same_as<T, char16_t> && !std::same_as<T, char32_t> && sizeof(T) <= 8;

/// The inclusive range of values of an integer type T that is accepted.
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

/// @brief The C++ types that get<T>() of ScriptResult and Variable can return:
/// `bool`, `float`, `double`, `std::string`, Buffer, Int64, UInt64,
/// Function, Table and the
/// integer types of up to 64 bits (not `bool` and not the character types such
/// as `char` or `char8_t`). Types with `const`, `volatile` or a reference are
/// not accepted.
template <typename T>
concept GettableValue =
    std::same_as<T, std::remove_cv_t<T>> &&
    (std::same_as<T, bool> || std::same_as<T, float> ||
     std::same_as<T, double> || std::same_as<T, std::string> ||
     std::same_as<T, Buffer> || std::same_as<T, Function> ||
     std::same_as<T, Table> || ExactIntegerValue<T> ||
     detail::GettableInteger<T>);

/// @brief The C++ types that can be assigned to a Variable or table field: all
/// GettableValue types except Function and Table, plus `std::string_view` and
/// `const char *` (also a string literal or `char *`).
template <typename T>
concept SettableValue =
    (GettableValue<T> && !std::same_as<T, Function> &&
     !std::same_as<T, Table>) ||
    std::same_as<T, std::string_view> ||
    std::same_as<std::decay_t<T>, const char *> ||
    std::same_as<std::decay_t<T>, char *>;

namespace detail {

/// Reads a value of type T from a source. The source has the member functions
/// getBool(), getDouble(), getFloat(), getString(), getBuffer() and
/// getIntegral(lower, upper), each without further arguments. This is the one
/// place that decides which function reads which C++ type.
template <GettableValue T, typename Source>
[[nodiscard]] T readValue(const Source &source) {
    if constexpr (std::same_as<T, bool>) {
        return source.getBool();
    } else if constexpr (std::same_as<T, double>) {
        return source.getDouble();
    } else if constexpr (std::same_as<T, float>) {
        return source.getFloat();
    } else if constexpr (std::same_as<T, std::string>) {
        return source.getString();
    } else if constexpr (std::same_as<T, Buffer>) {
        return source.getBuffer();
    } else if constexpr (ExactIntegerValue<T>) {
        return T::fromBuffer(source.getBuffer());
    } else if constexpr (std::same_as<T, Function>) {
        return source.getFunction();
    } else if constexpr (std::same_as<T, Table>) {
        return source.getTable();
    } else {
        constexpr IntegerBounds bounds = integerBounds<T>();
        return static_cast<T>(source.getIntegral(bounds.lower, bounds.upper));
    }
}

} // namespace detail
} // namespace lunaris
