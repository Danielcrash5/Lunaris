#pragma once

#include "lunaris/detail/gettable.h"
#include "lunaris/error.h"
#include "lunaris/script_result.h"

#include <array>
#include <cstdint>
#include <expected>
#include <memory>
#include <span>
#include <string_view>
#include <utility>

#include <lua.h>

namespace lunaris {
class Object;

class TableField;
class State;
class Coroutine;

namespace detail {
class StateContext;
} // namespace detail

/// @brief A Luau function retained by a registry reference.
///
/// A Function can be obtained from a Variable or ScriptResult with
/// get<Function>(). It shares the State context and becomes invalid when the
/// State is closed.
class Function {
  public:
    /// @brief Retains this function as an untyped handle.
    /// @return The handle.
    /// @throws Error with ErrorKind::state if the State is closed.
    [[nodiscard]] Object object() const;

    /// @brief Releases the function reference. Does nothing if its State is
    /// already closed.
    ~Function();

    /// @brief Moves another Function into this one.
    /// @param other The Function to move from.
    Function(Function &&other) noexcept;

    /// @brief Releases this reference and takes over another Function.
    /// @param other The Function to move from.
    /// @return A reference to this Function.
    Function &operator=(Function &&other) noexcept;

    Function(const Function &) = delete;
    Function &operator=(const Function &) = delete;

    /// @brief Calls the function and returns its values.
    ///
    /// Arguments use the same value types as Variable assignment. Returned
    /// values are retained in a ScriptResult.
    ///
    /// @tparam Args Argument types, see SettableValue.
    /// @param args The values passed to the Luau function.
    /// @return The values returned by the function.
    /// @throws Error with ErrorKind::runtime if the function raises an error.
    /// @throws Error with ErrorKind::timeout if this State's sandbox execution
    /// limit is exceeded.
    /// @throws Error with ErrorKind::memory if the Luau state runs out of
    /// memory.
    /// @throws Error with ErrorKind::state if the State is closed.
    /// @throws Error with ErrorKind::range if an integer argument is outside
    /// the exact integer range of Luau numbers.
    /// @throws Error with ErrorKind::type if a C string argument is null.
    /// @throws std::bad_alloc if Lunaris runs out of memory outside the Luau
    /// state.
    template <typename... Args>
        requires((SettableValue<std::remove_cvref_t<Args>> && ...))
    [[nodiscard]] ScriptResult call(Args &&...args) const {
        ensureOpen();
        const auto arguments = makeArguments(std::forward<Args>(args)...);
        return callImpl(arguments);
    }

    /// @brief Calls the function like call(), returning an Error instead of
    /// throwing it.
    ///
    /// Errors while converting the C++ arguments are still thrown before the
    /// call begins.
    /// @tparam Args Argument types, see SettableValue.
    /// @param args The values passed to the Luau function.
    /// @return The function's values, or the Error that prevented the call.
    /// @throws Error with ErrorKind::range if an integer argument is outside
    /// the exact integer range of Luau numbers.
    /// @throws Error with ErrorKind::type if a C string argument is null.
    /// @throws std::bad_alloc if Lunaris runs out of memory outside the Luau
    /// state.
    template <typename... Args>
        requires((SettableValue<std::remove_cvref_t<Args>> && ...))
    [[nodiscard]] std::expected<ScriptResult, Error>
    safeCall(Args &&...args) const {
        try {
            ensureOpen();
        } catch (const Error &error) {
            return std::unexpected(error);
        }
        const auto arguments = makeArguments(std::forward<Args>(args)...);
        try {
            return callImpl(arguments);
        } catch (const Error &error) {
            return std::unexpected(error);
        }
    }

  private:
    friend class ScriptResult;
    friend class Variable;
    friend class TableField;
    friend class State;
    friend class Coroutine;

    enum class ArgumentKind : std::uint8_t {
        boolean,
        number,
        string,
        buffer,
        exactInteger,
    };

    struct Argument {
        ArgumentKind kind;
        bool booleanValue = false;
        double numberValue = 0.0;
        std::string_view stringValue{};
        const Buffer *bufferValue = nullptr;
        std::array<std::byte, 8> integerBytes{};
    };

    template <typename T>
    [[nodiscard]] static Argument makeArgument(T &&value) {
        using Value = std::remove_cvref_t<T>;
        if constexpr (std::same_as<Value, bool>) {
            return {ArgumentKind::boolean, value};
        } else if constexpr (std::same_as<Value, double>) {
            Argument argument{ArgumentKind::number};
            argument.numberValue = value;
            return argument;
        } else if constexpr (std::same_as<Value, float>) {
            Argument argument{ArgumentKind::number};
            argument.numberValue = static_cast<double>(value);
            return argument;
        } else if constexpr (std::same_as<Value, std::string> ||
                             std::same_as<Value, std::string_view>) {
            Argument argument{ArgumentKind::string};
            argument.stringValue = std::string_view(value);
            return argument;
        } else if constexpr (std::same_as<Value, Buffer>) {
            Argument argument{ArgumentKind::buffer};
            argument.bufferValue = &value;
            return argument;
        } else if constexpr (ExactIntegerValue<Value>) {
            Argument argument{ArgumentKind::exactInteger};
            argument.integerBytes = value.bytes();
            return argument;
        } else if constexpr (std::is_pointer_v<Value> ||
                             std::is_array_v<Value>) {
            const char *text = value;
            if (text == nullptr) {
                throw Error(ErrorDetails{
                    .kind = ErrorKind::type,
                    .message = "lunaris: cannot pass a null string pointer"});
            }
            Argument argument{ArgumentKind::string};
            argument.stringValue = std::string_view(text);
            return argument;
        } else {
            constexpr detail::IntegerBounds bounds =
                detail::integerBounds<Value>();
            const auto number = static_cast<double>(value);
            if (number < bounds.lower || number > bounds.upper) {
                throw Error(ErrorDetails{
                    .kind = ErrorKind::range,
                    .message = "lunaris: the integer is outside the range of "
                               "a Luau number"});
            }
            Argument argument{ArgumentKind::number};
            argument.numberValue = number;
            return argument;
        }
    }

    template <typename... Args>
    [[nodiscard]] static auto makeArguments(Args &&...args) {
        return std::array<Argument, sizeof...(Args)>{
            makeArgument(std::forward<Args>(args))...};
    }

    [[nodiscard]] ScriptResult callImpl(std::span<const Argument> arguments)
        const;
    static int pushArgument(lua_State *state);
    void ensureOpen() const;
    void release() noexcept;

    Function(std::shared_ptr<detail::StateContext> stateContext,
             int reference) noexcept;

    std::shared_ptr<detail::StateContext> m_stateContext;
    int m_reference;
};

} // namespace lunaris
