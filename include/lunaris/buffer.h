#pragma once

#include <cstddef>
#include <span>
#include <utility>
#include <vector>

namespace lunaris {

/// @brief A copy of the bytes of a Luau `buffer`.
///
/// ScriptResult::get<Buffer>() returns one. It owns its bytes, so it stays
/// valid after the ScriptResult and the State are gone. It is a separate type,
/// not a `std::vector<std::byte>`, so that a vector can mean a Luau table
/// later without any ambiguity.
class Buffer {
  public:
    /// @brief Creates an empty Buffer.
    Buffer() = default;

    /// @brief Creates a Buffer that owns the given bytes.
    /// @param bytes The bytes. They are moved into the Buffer.
    explicit Buffer(std::vector<std::byte> bytes) noexcept
        : m_bytes(std::move(bytes)) {
    }

    /// @brief Gets a pointer to the first byte.
    /// @return The pointer. It may be null if the Buffer is empty.
    [[nodiscard]] const std::byte *data() const noexcept {
        return m_bytes.data();
    }

    /// @brief Gets the number of bytes.
    /// @return The number of bytes. 0 if the Buffer is empty.
    [[nodiscard]] std::size_t size() const noexcept {
        return m_bytes.size();
    }

    /// @brief Gets a read-only view of the bytes.
    /// @return A view that is valid as long as this Buffer is alive and not
    /// modified.
    [[nodiscard]] std::span<const std::byte> span() const noexcept {
        return m_bytes;
    }

  private:
    std::vector<std::byte> m_bytes; ///< The bytes.
};

} // namespace lunaris
