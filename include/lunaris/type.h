#pragma once

#include <cstdint>

namespace lunaris {
/// @brief The type of a value in a Luau state.
enum class Type : std::uint8_t {
    nil,           ///< Nil type.
    boolean,       ///< Boolean type.
    lightuserdata, ///< Light userdata type.
    number,        ///< Number type.
    string,        ///< String type.
    table,         ///< Table type.
    function,      ///< Function type.
    userdata,      ///< Userdata type.
    thread,        ///< Thread type.
    buffer,        ///< Buffer type.
    vector,        ///< Vector type.
};

/// @brief Converts a Luau type tag, as returned by `lua_type`, to Type.
/// @param luauType The Luau type tag.
/// @return The corresponding Lunaris type.
/// @throws std::logic_error if the tag is not supported.
[[nodiscard]] Type toType(int luauType);

/// @brief Converts a Lunaris Type to its Luau type tag (the corresponding
/// `LUA_T...` value).
/// @param type The Lunaris type.
/// @return The corresponding Luau type tag.
/// @throws std::invalid_argument if type is not a valid Type value.
[[nodiscard]] int toLuauType(Type type);
} // namespace lunaris
