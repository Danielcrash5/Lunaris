#pragma once

#include "lunaris/buffer.h"
#include "lunaris/error.h"

#include <array>
#include <bit>
#include <concepts>
#include <cstddef>
#include <cstdint>
#include <vector>

namespace lunaris {

/// @brief An explicitly encoded 64-bit integer.
///
/// The Luau representation is an eight-byte buffer in little-endian order.
/// Signed values use their two's-complement bit representation.
/// @tparam Rep Either std::int64_t or std::uint64_t.
template <typename Rep>
    requires std::same_as<Rep, std::int64_t> || std::same_as<Rep, std::uint64_t>
class ExactInteger {
  public:
    /// @brief Creates a zero value.
    ExactInteger() = default;

    /// @brief Creates an exact integer.
    /// @param value The integer to store.
    explicit constexpr ExactInteger(Rep value) noexcept : m_value(value) {
    }

    /// @brief Gets the stored integer.
    /// @return The original value.
    [[nodiscard]] constexpr Rep value() const noexcept {
        return m_value;
    }

    /// @brief Encodes the value as eight little-endian bytes.
    /// @return The encoded bytes.
    [[nodiscard]] constexpr std::array<std::byte, 8> bytes() const noexcept {
        const auto bits = std::bit_cast<std::uint64_t>(m_value);
        std::array<std::byte, 8> result{};
        for (std::size_t index = 0; index < result.size(); ++index) {
            result[index] =
                static_cast<std::byte>((bits >> (index * 8)) & 0xffU);
        }
        return result;
    }

    /// @brief Copies the encoded bytes into a Buffer.
    /// @return The encoded value.
    /// @throws std::bad_alloc if allocation fails.
    [[nodiscard]] Buffer toBuffer() const {
        const auto encoded = bytes();
        return Buffer(std::vector<std::byte>(encoded.begin(), encoded.end()));
    }

    /// @brief Decodes an eight-byte little-endian buffer.
    /// @param buffer The encoded bytes.
    /// @return The exact integer.
    /// @throws Error with ErrorKind::type if the buffer is not eight bytes.
    [[nodiscard]] static ExactInteger fromBuffer(const Buffer &buffer) {
        if (buffer.size() != 8) {
            throw Error(ErrorDetails{
                .kind = ErrorKind::type,
                .message = "lunaris: expected an eight-byte buffer"});
        }
        std::uint64_t bits = 0;
        for (std::size_t index = 0; index < 8; ++index) {
            bits |= std::to_integer<std::uint64_t>(buffer.data()[index])
                    << (index * 8);
        }
        return ExactInteger(std::bit_cast<Rep>(bits));
    }

    /// @brief Compares the stored integers.
    /// @param other The value to compare.
    /// @return True when the values are equal.
    [[nodiscard]] constexpr bool
    operator==(const ExactInteger &other) const noexcept = default;

  private:
    Rep m_value = 0;
};

/// @brief A signed 64-bit integer encoded as a Luau buffer.
using Int64 = ExactInteger<std::int64_t>;

/// @brief An unsigned 64-bit integer encoded as a Luau buffer.
using UInt64 = ExactInteger<std::uint64_t>;

/// @brief True for the explicit 64-bit buffer representations.
template <typename T>
concept ExactIntegerValue = std::same_as<T, Int64> || std::same_as<T, UInt64>;
} // namespace lunaris
