#pragma once

#include <cstddef>
#include <limits>
#include <stdexcept>

namespace lunaris {
namespace detail {

template <std::size_t BytesPerUnit>
[[nodiscard]] constexpr std::size_t toBytes(std::size_t amount) {
    if (amount > std::numeric_limits<std::size_t>::max() / BytesPerUnit) {
        throw std::overflow_error(
            "lunaris: size conversion exceeds std::size_t");
    }
    return amount * BytesPerUnit;
}

} // namespace detail

/// @brief Converts binary kilobytes (multiples of 1024) to bytes.
/// @throws std::overflow_error if the result exceeds std::size_t.
[[nodiscard]] constexpr std::size_t kb(std::size_t amount) {
    return detail::toBytes<1024>(amount);
}

/// @brief Converts binary megabytes (multiples of 1024) to bytes.
/// @throws std::overflow_error if the result exceeds std::size_t.
[[nodiscard]] constexpr std::size_t mb(std::size_t amount) {
    return detail::toBytes<1024 * 1024>(amount);
}

/// @brief Converts binary gigabytes (multiples of 1024) to bytes.
/// @throws std::overflow_error if the result exceeds std::size_t.
[[nodiscard]] constexpr std::size_t gb(std::size_t amount) {
    return detail::toBytes<1024 * 1024 * 1024>(amount);
}

} // namespace lunaris
