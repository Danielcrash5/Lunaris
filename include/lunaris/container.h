#pragma once

#include "lunaris/object.h"
#include "lunaris/state.h"

#include <array>
#include <cstddef>
#include <cstdint>
#include <map>
#include <optional>
#include <type_traits>
#include <unordered_map>
#include <vector>

namespace lunaris {
namespace detail {
template <typename T>
concept ContainerValue = GettableValue<T> && SettableValue<T>;

template <typename T>
concept ContainerKey = std::same_as<T, std::string> || GettableInteger<T> ||
                       std::same_as<T, double> || std::same_as<T, float>;

template <typename T> struct ContainerTraits;

template <ContainerValue T, typename Allocator>
struct ContainerTraits<std::vector<T, Allocator>> {
    using value_type = T;
    static constexpr bool sequence = true;
    static constexpr bool fixed = false;
};

template <ContainerValue T, std::size_t N>
struct ContainerTraits<std::array<T, N>> {
    using value_type = T;
    static constexpr bool sequence = true;
    static constexpr bool fixed = true;
    static constexpr std::size_t extent = N;
};

template <ContainerKey K, ContainerValue V, typename Compare,
          typename Allocator>
struct ContainerTraits<std::map<K, V, Compare, Allocator>> {
    using key_type = K;
    using value_type = V;
    static constexpr bool sequence = false;
};

template <ContainerKey K, ContainerValue V, typename Hash, typename Equal,
          typename Allocator>
struct ContainerTraits<std::unordered_map<K, V, Hash, Equal, Allocator>> {
    using key_type = K;
    using value_type = V;
    static constexpr bool sequence = false;
};
} // namespace detail

/// @brief Copies a supported C++ container into a new Luau table.
///
/// Vectors and arrays use indices starting at 1. Maps use their string or
/// numeric keys. Elements use the same conversions as Variable assignment.
/// @tparam Container A vector, array, map or unordered_map of supported values.
/// @param state The State that will own the table.
/// @param container The values to copy.
/// @return A retained table Object.
/// @throws Error if the State is closed or a value cannot be represented.
/// @throws std::bad_alloc if allocation fails outside the Luau state.
template <typename Container>
[[nodiscard]] Object toObject(State &state, const Container &container) {
    using Traits = detail::ContainerTraits<Container>;
    using Value = typename Traits::value_type;
    auto table = state.createTable(Traits::sequence ? container.size() : 0,
                                   Traits::sequence ? 0 : container.size());
    if constexpr (Traits::sequence) {
        std::uint64_t index = 1;
        for (const auto &value : container) {
            table[index++] = static_cast<Value>(value);
        }
    } else {
        for (const auto &[key, value] : container) {
            table[key] = value;
        }
    }
    return table.object();
}

/// @brief Copies a Luau table into a supported C++ container.
///
/// Sequences require consecutive integer keys starting at 1. Arrays require
/// exactly their declared number of elements. Map keys and values are checked
/// using the same rules as Object::get().
/// @tparam Container The destination container type.
/// @param object The table to copy.
/// @return An independent C++ container.
/// @throws Error if the State is closed, the table is malformed, or a key or
/// value has the wrong type or range.
/// @throws std::bad_alloc if allocation fails outside the Luau state.
template <typename Container>
[[nodiscard]] Container fromObject(const Object &object) {
    using Traits = detail::ContainerTraits<Container>;
    using Value = typename Traits::value_type;
    auto entries = detail::ObjectAccess::entries(object);
    Container result{};
    if constexpr (Traits::sequence) {
        if constexpr (Traits::fixed) {
            if (entries.size() != Traits::extent) {
                throw Error(
                    ErrorDetails{.kind = ErrorKind::range,
                                 .message = "lunaris: array size mismatch"});
            }
        } else {
            result.resize(entries.size());
        }
        std::vector<bool> seen(entries.size(), false);
        for (const auto &[key, value] : entries) {
            const auto index = key.get<std::uint64_t>();
            if (index == 0 || index > entries.size() || seen[index - 1]) {
                throw Error(
                    ErrorDetails{.kind = ErrorKind::range,
                                 .message = "lunaris: invalid sequence index"});
            }
            seen[index - 1] = true;
            result[index - 1] = value.template get<Value>();
        }
    } else {
        using Key = typename Traits::key_type;
        for (const auto &[key, value] : entries) {
            const auto [iterator, inserted] = result.emplace(
                key.template get<Key>(), value.template get<Value>());
            (void)iterator;
            if (!inserted) {
                throw Error(ErrorDetails{
                    .kind = ErrorKind::type,
                    .message = "lunaris: duplicate converted key"});
            }
        }
    }
    return result;
}
} // namespace lunaris
