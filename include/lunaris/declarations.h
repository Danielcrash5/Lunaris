#pragma once

#include "lunaris/detail/callback.h"

#include <array>
#include <map>
#include <optional>
#include <string>
#include <string_view>
#include <typeindex>
#include <unordered_map>
#include <variant>
#include <vector>

namespace lunaris {
namespace detail {
template <typename T> struct DeclarationSequence {
    static constexpr bool value = false;
};
template <typename T, typename A>
struct DeclarationSequence<std::vector<T, A>> {
    static constexpr bool value = true;
    using element = T;
};
template <typename T, std::size_t N>
struct DeclarationSequence<std::array<T, N>> {
    static constexpr bool value = true;
    using element = T;
};
template <typename T> struct DeclarationMap {
    static constexpr bool value = false;
};
template <typename K, typename V, typename C, typename A>
struct DeclarationMap<std::map<K, V, C, A>> {
    static constexpr bool value = true;
    using key = K;
    using element = V;
};
template <typename K, typename V, typename H, typename E, typename A>
struct DeclarationMap<std::unordered_map<K, V, H, E, A>> {
    static constexpr bool value = true;
    using key = K;
    using element = V;
};
} // namespace detail

/// @brief Builds a Luau type-checking module for a set of C++ bindings.
///
/// Register types before using them in signatures. The generated module is
/// intended for analysis and is not the runtime implementation of the bindings.
class TypeDeclarations {
  public:
    /// @brief Declares a registered C++ UserType.
    /// @tparam T The C++ type.
    /// @param name The Luau type and constructor table name.
    /// @throws std::invalid_argument if the name or registration is invalid.
    template <typename T> void userType(std::string_view name) {
        addType(typeid(T), name, false);
    }

    /// @brief Declares an enum as a numeric Luau type alias.
    /// @tparam T The C++ enum type.
    /// @param name The Luau type name.
    /// @throws std::invalid_argument if the name or registration is invalid.
    template <typename T>
        requires std::is_enum_v<T>
    void enumType(std::string_view name) {
        addType(typeid(T), name, true);
    }

    /// @brief Declares a global function or overload set.
    /// @tparam Signatures Function types, pointers or callable types.
    /// @param name The bound global name.
    /// @throws std::invalid_argument for duplicate or invalid names.
    template <typename... Signatures>
        requires(sizeof...(Signatures) > 0)
    void function(std::string_view name) {
        addFunction(name, {signature<Signatures>()...});
    }

    /// @brief Declares one constructor overload for a UserType.
    /// @tparam T The registered UserType.
    /// @tparam Args The constructor argument types.
    /// @throws std::invalid_argument if T has not been declared.
    template <typename T, typename... Args> void constructor() {
        addConstructor(typeid(T), makeSignature<T, std::tuple<Args...>>({}));
    }

    /// @brief Declares a UserType method or overload set.
    /// @tparam T The registered UserType.
    /// @tparam Signatures Member function pointer types.
    /// @param name The bound method name.
    /// @throws std::invalid_argument for unknown types or duplicate names.
    template <typename T, typename... Signatures>
        requires(sizeof...(Signatures) > 0)
    void method(std::string_view name) {
        const auto self = typeName(typeid(T));
        addMember(typeid(T), name, combine({signature<Signatures>(self)...}));
    }

    /// @brief Declares a UserType property.
    /// @tparam T The registered UserType.
    /// @tparam Value The property's C++ type.
    /// @param name The bound property name.
    /// @param writable Whether the property can be assigned.
    /// @throws std::invalid_argument for unknown types or duplicate names.
    template <typename T, typename Value>
    void property(std::string_view name, bool writable = true) {
        addMember(typeid(T), name, type<Value>(), !writable);
    }

    /// @brief Generates a Luau module containing the declared API types.
    /// @return Source suitable for a .luau module consumed by luau-analyze.
    /// @throws std::bad_alloc if allocation fails.
    [[nodiscard]] std::string render() const;

  private:
    struct Member {
        std::string type;
        bool readOnly;
    };
    struct Definition {
        bool isEnum = false;
        std::map<std::string, Member> members;
        std::vector<std::string> constructors;
    };

    void addType(const std::type_info &type, std::string_view name,
                 bool isEnum);
    void addFunction(std::string_view name,
                     const std::vector<std::string> &signatures);
    void addConstructor(const std::type_info &type, std::string signature);
    void addMember(const std::type_info &type, std::string_view name,
                   std::string value, bool readOnly = false);
    [[nodiscard]] std::string typeName(const std::type_info &type) const;
    [[nodiscard]] static std::string
    combine(const std::vector<std::string> &items);

    template <typename T> [[nodiscard]] std::string type() const {
        using Value = std::remove_cvref_t<T>;
        if constexpr (std::same_as<Value, void>) {
            return "()";
        } else if constexpr (std::same_as<Value, bool>) {
            return "boolean";
        } else if constexpr (std::is_arithmetic_v<Value>) {
            return "number";
        } else if constexpr (std::same_as<Value, std::string> ||
                             std::same_as<Value, std::string_view> ||
                             std::same_as<Value, const char *> ||
                             std::same_as<Value, char *>) {
            return "string";
        } else if constexpr (std::same_as<Value, Buffer> ||
                             ExactIntegerValue<Value>) {
            return "buffer";
        } else if constexpr (std::same_as<Value, Object>) {
            return "unknown";
        } else if constexpr (std::same_as<Value, Table>) {
            return "{ [any]: any }";
        } else if constexpr (std::same_as<Value, Function>) {
            return "(...any) -> ...any";
        } else if constexpr (detail::CallbackOptionalTraits<Value>::value) {
            return "(" +
                   type<
                       typename detail::CallbackOptionalTraits<Value>::type>() +
                   " | nil)";
        } else if constexpr (detail::CallbackVariantTraits<Value>::value) {
            using Types = typename detail::CallbackVariantTraits<Value>::types;
            return variantType<Types>(
                std::make_index_sequence<std::tuple_size_v<Types>>{});
        } else if constexpr (detail::DeclarationSequence<Value>::value) {
            return "{ " +
                   type<
                       typename detail::DeclarationSequence<Value>::element>() +
                   " }";
        } else if constexpr (detail::DeclarationMap<Value>::value) {
            using Traits = detail::DeclarationMap<Value>;
            return "{ [" + type<typename Traits::key>() +
                   "]: " + type<typename Traits::element>() + " }";
        } else if constexpr (detail::SharedUserTypeTraits<Value>::value) {
            return type<typename detail::SharedUserTypeTraits<Value>::type>();
        } else {
            return typeName(typeid(Value));
        }
    }

    template <typename Tuple, std::size_t... I>
    [[nodiscard]] std::string variantType(std::index_sequence<I...>) const {
        std::string result = "(";
        std::size_t count = 0;
        ((result +=
          (count++ == 0 ? "" : " | ") + type<std::tuple_element_t<I, Tuple>>()),
         ...);
        return result + ")";
    }

    template <typename Return, typename Tuple, std::size_t... I>
    [[nodiscard]] std::string
    makeSignatureImpl(std::string_view self, std::index_sequence<I...>) const {
        std::string result = "(";
        std::size_t count = 0;
        if (!self.empty()) {
            result += "self: " + std::string(self);
            ++count;
        }
        ((result += (count++ == 0 ? "" : ", ") +
                    ("arg" + std::to_string(I + 1) + ": " +
                     type<std::tuple_element_t<I, Tuple>>())),
         ...);
        using Value = typename detail::CallbackResultTraits<Return>::value_type;
        return result + ") -> " + type<Value>();
    }

    template <typename Return, typename Tuple>
    [[nodiscard]] std::string makeSignature(std::string_view self) const {
        return makeSignatureImpl<Return, Tuple>(
            self, std::make_index_sequence<std::tuple_size_v<Tuple>>{});
    }

    template <typename Signature>
    [[nodiscard]] std::string signature(std::string_view self = {}) const {
        using Traits = detail::CallableTraits<Signature>;
        return makeSignature<typename Traits::return_type,
                             typename Traits::arguments>(self);
    }

    std::unordered_map<std::type_index, std::string> m_names;
    std::map<std::string, Definition> m_types;
    std::map<std::string, std::string> m_functions;
};
} // namespace lunaris
