#pragma once

#include "lunaris/detail/gettable.h"
#include "lunaris/error.h"

#include <lua.h>
#include <lualib.h>

#include <cfloat>
#include <cmath>
#include <cstddef>
#include <cstdint>
#include <cstring>
#include <expected>
#include <functional>
#include <optional>
#include <string>
#include <string_view>
#include <tuple>
#include <type_traits>
#include <utility>
#include <vector>

namespace lunaris::detail {

class Callback {
  public:
    Callback() = default;
    virtual ~Callback() = default;

    Callback(const Callback &) = delete;
    Callback &operator=(const Callback &) = delete;
    Callback(Callback &&) = delete;
    Callback &operator=(Callback &&) = delete;

    virtual int invoke(lua_State *state) = 0;
};

class CallbackReader {
  public:
    CallbackReader(lua_State *state, int index) noexcept
        : m_state(state), m_index(index) {
    }

    [[nodiscard]] bool getBool() const {
        requireType(LUA_TBOOLEAN, "boolean");
        return lua_toboolean(m_state, m_index) != 0;
    }

    [[nodiscard]] double getDouble() const {
        requireType(LUA_TNUMBER, "number");
        return lua_tonumber(m_state, m_index);
    }

    [[nodiscard]] float getFloat() const {
        const double value = getDouble();
        if (std::isfinite(value) &&
            std::fabs(value) > static_cast<double>(FLT_MAX)) {
            throw Error(ErrorDetails{
                .kind = ErrorKind::range,
                .message = "lunaris: the number is outside the range of float"});
        }
        return static_cast<float>(value);
    }

    [[nodiscard]] double getIntegral(double lower, double upper) const {
        const double value = getDouble();
        if (!std::isfinite(value) || value != std::trunc(value)) {
            throw Error(ErrorDetails{
                .kind = ErrorKind::type,
                .message = "lunaris: expected an integer, got a number that is "
                           "not a whole number"});
        }
        if (value < lower || value > upper) {
            throw Error(ErrorDetails{
                .kind = ErrorKind::range,
                .message = "lunaris: the integer is outside the range of the "
                           "requested type"});
        }
        return value;
    }

    [[nodiscard]] std::string getString() const {
        requireType(LUA_TSTRING, "string");
        std::size_t length = 0;
        const char *value = lua_tolstring(m_state, m_index, &length);
        return value == nullptr ? std::string{} : std::string(value, length);
    }

    [[nodiscard]] Buffer getBuffer() const {
        requireType(LUA_TBUFFER, "buffer");
        std::size_t length = 0;
        const void *data = lua_tobuffer(m_state, m_index, &length);
        if (data == nullptr || length == 0) {
            return {};
        }
        const auto *first = static_cast<const std::byte *>(data);
        return Buffer(std::vector<std::byte>(first, first + length));
    }

  private:
    void requireType(int expectedType, const char *expectedName) const {
        const int actualType = lua_type(m_state, m_index);
        if (actualType != expectedType) {
            throw Error(ErrorDetails{
                .kind = ErrorKind::type,
                .message = std::string("lunaris: expected ") + expectedName +
                           ", got " + luaL_typename(m_state, m_index)});
        }
    }

    lua_State *m_state;
    int m_index;
};

template <typename Callable, typename = void> struct CallableTraits {};

template <typename Return, typename... Args>
struct CallableTraits<Return(Args...), void> {
    using return_type = Return;
    using arguments = std::tuple<Args...>;
};

template <typename Return, typename... Args>
struct CallableTraits<Return (*)(Args...), void>
    : CallableTraits<Return(Args...)> {};

template <typename Return, typename... Args>
struct CallableTraits<Return (*)(Args...) noexcept, void>
    : CallableTraits<Return(Args...)> {};

template <typename Return, typename... Args>
struct CallableTraits<std::function<Return(Args...)>, void>
    : CallableTraits<Return(Args...)> {};

template <typename Class, typename Return, typename... Args>
struct CallableTraits<Return (Class::*)(Args...) const, void>
    : CallableTraits<Return(Args...)> {};

template <typename Class, typename Return, typename... Args>
struct CallableTraits<Return (Class::*)(Args...), void>
    : CallableTraits<Return(Args...)> {};

template <typename Class, typename Return, typename... Args>
struct CallableTraits<Return (Class::*)(Args...) const noexcept, void>
    : CallableTraits<Return(Args...)> {};

template <typename Class, typename Return, typename... Args>
struct CallableTraits<Return (Class::*)(Args...) noexcept, void>
    : CallableTraits<Return(Args...)> {};

template <typename Callable>
struct CallableTraits<
    Callable, std::void_t<decltype(&Callable::operator())>>
    : CallableTraits<decltype(&Callable::operator())> {};

template <typename Return> struct CallbackResultTraits {
    using value_type = Return;
    static constexpr bool isExpected = false;
};

template <typename Value>
struct CallbackResultTraits<std::expected<Value, Error>> {
    using value_type = Value;
    static constexpr bool isExpected = true;
};

template <typename Value>
concept CallbackReturnValue =
    SettableValue<Value> &&
    std::same_as<Value, std::remove_cvref_t<Value>>;

template <typename Value>
concept CallbackArgumentValue =
    GettableValue<Value> && !std::same_as<Value, Function> &&
    !std::same_as<Value, Table> &&
    std::same_as<Value, std::remove_cvref_t<Value>>;

template <typename Return, typename Arguments>
struct CallbackSignatureSupported : std::false_type {};

template <typename Return, typename... Args>
struct CallbackSignatureSupported<Return, std::tuple<Args...>> {
    using Result = CallbackResultTraits<Return>;
    using Value = typename Result::value_type;
    static constexpr bool value =
        (CallbackArgumentValue<Args> && ...) &&
        (std::same_as<Value, void> || CallbackReturnValue<Value>);
};

template <typename Callable, typename = void>
struct IsCallbackCallable : std::false_type {};

template <typename Callable>
struct IsCallbackCallable<
    Callable,
    std::void_t<typename CallableTraits<Callable>::return_type,
                typename CallableTraits<Callable>::arguments>>
    : CallbackSignatureSupported<
          typename CallableTraits<Callable>::return_type,
          typename CallableTraits<Callable>::arguments> {};

template <typename Callable>
concept CallbackCallable = IsCallbackCallable<Callable>::value;

template <typename Value>
void validateCallbackReturn(const Value &value) {
    using T = std::remove_cvref_t<Value>;
    if constexpr (std::is_pointer_v<T> || std::is_array_v<T>) {
        if (value == nullptr) {
            throw Error(ErrorDetails{
                .kind = ErrorKind::type,
                .message = "lunaris: callback returned a null string pointer"});
        }
    } else if constexpr (GettableInteger<T>) {
        constexpr IntegerBounds bounds = integerBounds<T>();
        const auto number = static_cast<double>(value);
        if (number < bounds.lower || number > bounds.upper) {
            throw Error(ErrorDetails{
                .kind = ErrorKind::range,
                .message = "lunaris: the integer is outside the range of "
                           "a Luau number"});
        }
    }
}

template <typename Value>
    requires CallbackReturnValue<std::remove_cvref_t<Value>>
int pushCallbackReturn(lua_State *state, const Value &value) {
    using T = std::remove_cvref_t<Value>;
    if constexpr (std::same_as<T, bool>) {
        lua_pushboolean(state, value);
    } else if constexpr (std::same_as<T, double>) {
        lua_pushnumber(state, value);
    } else if constexpr (std::same_as<T, float> || GettableInteger<T>) {
        lua_pushnumber(state, static_cast<double>(value));
    } else if constexpr (std::same_as<T, std::string> ||
                         std::same_as<T, std::string_view>) {
        const char *data = value.empty() ? "" : value.data();
        lua_pushlstring(state, data, value.size());
    } else if constexpr (std::same_as<T, Buffer>) {
        void *destination = lua_newbuffer(state, value.size());
        if (value.size() > 0) {
            std::memcpy(destination, value.data(), value.size());
        }
    } else if constexpr (std::is_pointer_v<T> || std::is_array_v<T>) {
        lua_pushstring(state, value);
    }
    return 1;
}

template <typename Callable>
class CallbackModel final : public Callback {
    using Traits = CallableTraits<Callable>;
    using Return = typename Traits::return_type;
    using ResultTraits = CallbackResultTraits<Return>;
    using Value = typename ResultTraits::value_type;
    using Arguments = typename Traits::arguments;

  public:
    explicit CallbackModel(Callable callable)
        : m_callable(std::move(callable)) {
    }

    int invoke(lua_State *state) override {
        if constexpr (std::same_as<Value, void>) {
            std::optional<Error> callbackError;
            bool failed = false;
            try {
                if constexpr (ResultTraits::isExpected) {
                    auto result = invokeCallable(
                        state, std::make_index_sequence<
                                   std::tuple_size_v<Arguments>>{});
                    if (!result) {
                        callbackError.emplace(std::move(result.error()));
                    }
                } else {
                    invokeCallable(
                        state, std::make_index_sequence<
                                   std::tuple_size_v<Arguments>>{});
                }
            } catch (const std::exception &error) {
                lua_pushstring(state, error.what());
                failed = true;
            } catch (...) {
                lua_pushstring(state,
                               "lunaris: callback threw a non-standard "
                               "exception");
                failed = true;
            }
            if (callbackError) {
                lua_pushstring(state, callbackError->what());
                failed = true;
            }
            if (failed) {
                lua_error(state);
            }
            return 0;
        } else {
            std::optional<Value> result;
            std::optional<Error> callbackError;
            bool failed = false;
            try {
                if constexpr (ResultTraits::isExpected) {
                    auto expected = invokeCallable(
                        state, std::make_index_sequence<
                                   std::tuple_size_v<Arguments>>{});
                    if (!expected) {
                        callbackError.emplace(std::move(expected.error()));
                    } else {
                        result.emplace(std::move(expected).value());
                    }
                } else {
                    result.emplace(invokeCallable(
                        state, std::make_index_sequence<
                                   std::tuple_size_v<Arguments>>{}));
                }
                if (result) {
                    validateCallbackReturn(*result);
                }
            } catch (const std::exception &error) {
                lua_pushstring(state, error.what());
                failed = true;
            } catch (...) {
                lua_pushstring(state,
                               "lunaris: callback threw a non-standard "
                               "exception");
                failed = true;
            }
            if (callbackError) {
                lua_pushstring(state, callbackError->what());
                failed = true;
            }
            if (failed) {
                lua_error(state);
            }
            return pushCallbackReturn(state, *result);
        }
    }

  private:
    template <std::size_t... Indices>
    decltype(auto) invokeCallable(lua_State *state,
                                  std::index_sequence<Indices...>) {
        return std::invoke(
            m_callable,
            readValue<std::tuple_element_t<Indices, Arguments>>(
                CallbackReader{state, static_cast<int>(Indices + 1)})...);
    }

    Callable m_callable;
};

} // namespace lunaris::detail
