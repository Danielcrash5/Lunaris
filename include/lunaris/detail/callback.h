#pragma once

#include "lunaris/detail/gettable.h"
#include "lunaris/detail/state_context.h"
#include "lunaris/detail/user_type.h"
#include "lunaris/error.h"
#include "lunaris/object.h"

#include <lua.h>
#include <lualib.h>

#include <array>
#include <cfloat>
#include <cmath>
#include <cstddef>
#include <cstdint>
#include <cstring>
#include <expected>
#include <functional>
#include <memory>
#include <optional>
#include <span>
#include <string>
#include <string_view>
#include <stdexcept>
#include <tuple>
#include <type_traits>
#include <typeinfo>
#include <utility>
#include <variant>
#include <vector>

namespace lunaris::detail {

enum class CallbackParameterKind : std::uint8_t {
    object,
    boolean,
    number,
    string,
    buffer,
    userType,
    variant,
};

struct CallbackParameter {
    CallbackParameter(CallbackParameterKind parameterKind,
                      const std::type_info *registeredUserType = nullptr,
                      bool isOptional = false,
                      std::shared_ptr<
                          const std::vector<CallbackParameter>>
                          variantAlternatives = nullptr)
        : kind(parameterKind), userType(registeredUserType),
          optional(isOptional), alternatives(std::move(variantAlternatives)) {
    }

    CallbackParameterKind kind;
    const std::type_info *userType = nullptr;
    bool optional = false;
    std::shared_ptr<const std::vector<CallbackParameter>> alternatives;
};

class Callback {
  public:
    Callback() = default;
    virtual ~Callback() = default;

    Callback(const Callback &) = delete;
    Callback &operator=(const Callback &) = delete;
    Callback(Callback &&) = delete;
    Callback &operator=(Callback &&) = delete;

    virtual int invoke(lua_State *state) = 0;
    [[nodiscard]] virtual std::span<const CallbackParameter>
    parameters() const noexcept = 0;
};

using CallbackHandle = std::shared_ptr<Callback>;

inline void destroyCallbackHandle(lua_State *, void *userdata) noexcept {
    std::destroy_at(static_cast<CallbackHandle *>(userdata));
}

inline int callCallback(lua_State *state) {
    const auto *callback = static_cast<const CallbackHandle *>(
        lua_touserdata(state, lua_upvalueindex(1)));
    return (*callback)->invoke(state);
}

inline void pushCallbackClosure(lua_State *state,
                                const CallbackHandle &callback) {
    void *userdata = lua_newuserdatadtor(state, sizeof(CallbackHandle),
                                         destroyCallbackHandle);
    std::construct_at(static_cast<CallbackHandle *>(userdata), callback);
    lua_pushcclosure(state, callCallback, "lunaris callback", 1);
}

class CallbackReader {
  public:
    CallbackReader(lua_State *state, int index,
                   const StateContext *stateContext = nullptr) noexcept
        : m_state(state), m_index(index), m_stateContext(stateContext) {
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
                .message =
                    "lunaris: the number is outside the range of float"});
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

    template <typename Enum> [[nodiscard]] Enum getEnum() const {
        using Underlying = std::underlying_type_t<Enum>;
        constexpr double maxSafeInteger = 9007199254740991.0;
        const double lower =
            std::max(static_cast<double>(std::numeric_limits<Underlying>::min()),
                     -maxSafeInteger);
        const double upper =
            std::min(static_cast<double>(std::numeric_limits<Underlying>::max()),
                     maxSafeInteger);
        const auto value = static_cast<std::int64_t>(getIntegral(lower, upper));
        if (m_stateContext == nullptr ||
            !m_stateContext->isEnumRegistered(typeid(Enum))) {
            throw Error(ErrorDetails{
                .kind = ErrorKind::type,
                .message = "lunaris: this enum is not registered"});
        }
        if (!m_stateContext->isEnumValue(typeid(Enum), value)) {
            throw Error(ErrorDetails{
                .kind = ErrorKind::type,
                .message = "lunaris: invalid value for registered enum"});
        }
        return static_cast<Enum>(static_cast<Underlying>(value));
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

    [[nodiscard]] bool isNil() const noexcept {
        return lua_type(m_state, m_index) == LUA_TNIL;
    }

    [[nodiscard]] Object getObject() const {
        if (m_stateContext == nullptr) {
            throw Error(ErrorDetails{.kind = ErrorKind::state,
                                    .message = "lunaris: callback State is closed"});
        }
        return ObjectAccess::retain(
            std::const_pointer_cast<StateContext>(m_stateContext->shared_from_this()),
            m_state, m_index);
    }

    [[nodiscard]] bool matches(const CallbackParameter &parameter) const {
        const int actualType = lua_type(m_state, m_index);
        if (parameter.optional && actualType == LUA_TNIL) {
            return true;
        }
        if (parameter.kind == CallbackParameterKind::variant) {
            if (!parameter.alternatives) {
                return false;
            }
            for (const CallbackParameter &alternative :
                 *parameter.alternatives) {
                if (matches(alternative)) {
                    return true;
                }
            }
            return false;
        }
        switch (parameter.kind) {
        case CallbackParameterKind::object:
            return actualType != LUA_TNONE;
        case CallbackParameterKind::boolean:
            return actualType == LUA_TBOOLEAN;
        case CallbackParameterKind::number:
            return actualType == LUA_TNUMBER;
        case CallbackParameterKind::string:
            return actualType == LUA_TSTRING;
        case CallbackParameterKind::buffer:
            return actualType == LUA_TBUFFER;
        case CallbackParameterKind::userType:
            if (m_stateContext == nullptr || parameter.userType == nullptr) {
                return false;
            }
            {
                const int tag =
                    m_stateContext->userTypeTag(*parameter.userType);
                void *userdata =
                    tag < 0 ? nullptr : lua_touserdatatagged(m_state, m_index, tag);
                if (userdata == nullptr) {
                    return false;
                }
                const auto *header =
                    static_cast<const UserTypeStorageHeader *>(userdata);
                return header->type != nullptr &&
                       *header->type == *parameter.userType;
            }
        case CallbackParameterKind::variant:
            return false;
        }
        return false;
    }

    template <typename T> [[nodiscard]] T &getUserType() const {
        if (m_stateContext == nullptr) {
            throw Error(ErrorDetails{
                .kind = ErrorKind::state,
                .message = "lunaris: the State of this callback is closed"});
        }
        const int expectedTag = m_stateContext->userTypeTag(typeid(T));
        if (expectedTag < 0) {
            throw Error(ErrorDetails{
                .kind = ErrorKind::type,
                .message = "lunaris: this UserType is not registered"});
        }
        void *userdata = lua_touserdatatagged(m_state, m_index, expectedTag);
        if (userdata != nullptr) {
            const auto *header =
                static_cast<const UserTypeStorageHeader *>(userdata);
            if (header->type == nullptr || *header->type != typeid(T)) {
                userdata = nullptr;
            }
        }
        if (userdata == nullptr) {
            const int actualTag = lua_userdatatag(m_state, m_index);
            std::string actualName = luaL_typename(m_state, m_index);
            if (m_stateContext->isUserTypeTag(actualTag)) {
                const auto *header = static_cast<const UserTypeStorageHeader *>(
                    lua_touserdata(m_state, m_index));
                const std::string_view registeredName =
                    header == nullptr || header->type == nullptr
                        ? m_stateContext->userTypeName(actualTag)
                        : m_stateContext->userTypeName(*header->type);
                if (!registeredName.empty()) {
                    actualName =
                        "usertype '" + std::string(registeredName) + "'";
                }
            }
            throw Error(ErrorDetails{
                .kind = ErrorKind::type,
                .message =
                    "lunaris: expected usertype '" +
                    std::string(m_stateContext->userTypeName(typeid(T))) +
                    "', got " + actualName});
        }
        auto *storage = static_cast<UserTypeStorage<T> *>(userdata);
        if (!storage->sharedValue && !storage->value.has_value()) {
            throw Error(ErrorDetails{
                .kind = ErrorKind::type,
                .message =
                    "lunaris: the UserType userdata is not initialized"});
        }
        return storage->get();
    }

    template <typename T> [[nodiscard]] std::shared_ptr<T> getSharedUserType() const {
        if (m_stateContext == nullptr) {
            throw Error(ErrorDetails{
                .kind = ErrorKind::state,
                .message = "lunaris: the State of this callback is closed"});
        }
        const int expectedTag = m_stateContext->userTypeTag(typeid(T));
        if (expectedTag < 0) {
            throw Error(ErrorDetails{
                .kind = ErrorKind::type,
                .message = "lunaris: this UserType is not registered"});
        }
        void *userdata = lua_touserdatatagged(m_state, m_index, expectedTag);
        if (userdata == nullptr) {
            throw Error(ErrorDetails{
                .kind = ErrorKind::type,
                .message = "lunaris: expected shared-owned UserType"});
        }
        const auto *header =
            static_cast<const UserTypeStorageHeader *>(userdata);
        if (header->type == nullptr || *header->type != typeid(T)) {
            throw Error(ErrorDetails{
                .kind = ErrorKind::type,
                .message = "lunaris: expected shared-owned UserType"});
        }
        auto *storage = static_cast<UserTypeStorage<T> *>(userdata);
        if (!storage->sharedValue) {
            throw Error(ErrorDetails{
                .kind = ErrorKind::type,
                .message =
                    "lunaris: expected shared-owned UserType userdata"});
        }
        return storage->sharedValue;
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
    const StateContext *m_stateContext;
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
struct CallableTraits<Callable, std::void_t<decltype(&Callable::operator())>>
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

template <typename Value> struct SharedUserTypeTraits {
    static constexpr bool value = false;
};

template <typename T> struct SharedUserTypeTraits<std::shared_ptr<T>> {
    static constexpr bool value = true;
    using type = T;
};

template <typename Value> struct CallbackOptionalTraits {
    static constexpr bool value = false;
};

template <typename T>
struct CallbackOptionalTraits<std::optional<T>> {
    static constexpr bool value = true;
    using type = T;
};

template <typename Value> struct CallbackVariantTraits {
    static constexpr bool value = false;
};

template <typename... Values>
struct CallbackVariantTraits<std::variant<Values...>> {
    static constexpr bool value = true;
    using types = std::tuple<Values...>;
};

template <typename Value>
concept CallbackUserType = std::is_class_v<Value> && !GettableValue<Value> &&
                           !std::same_as<Value, Object> &&
                           std::same_as<Value, std::remove_cvref_t<Value>> &&
                           !SharedUserTypeTraits<Value>::value &&
                           !CallbackOptionalTraits<Value>::value &&
                           !CallbackVariantTraits<Value>::value;

template <typename Value>
concept CallbackSharedUserType =
    requires { typename SharedUserTypeTraits<
                   std::remove_cvref_t<Value>>::type; } &&
    CallbackUserType<typename SharedUserTypeTraits<
        std::remove_cvref_t<Value>>::type>;

template <typename Argument>
concept CallbackUserTypeArgument =
    std::is_lvalue_reference_v<Argument> &&
    !std::is_volatile_v<std::remove_reference_t<Argument>> &&
    CallbackUserType<std::remove_cvref_t<Argument>>;

template <typename Value>
concept CallbackEnumValue =
    std::is_enum_v<Value> &&
    std::same_as<Value, std::remove_cvref_t<Value>>;

template <typename Argument>
concept CallbackSharedUserTypeArgument =
    CallbackSharedUserType<Argument> &&
    (!std::is_lvalue_reference_v<Argument> ||
     std::is_const_v<std::remove_reference_t<Argument>>);

template <typename Value>
concept CallbackReturnLeafValue =
    std::same_as<Value, Object> ||
    (SettableValue<Value> && std::same_as<Value, std::remove_cvref_t<Value>>) ||
    (CallbackUserType<Value> && std::is_move_constructible_v<Value>) ||
    (CallbackSharedUserType<Value> && std::is_move_constructible_v<Value>) ||
    CallbackEnumValue<Value>;

template <typename Value>
concept CallbackArgumentLeafValue =
    std::same_as<Value, Object> ||
    (GettableValue<Value> && !std::same_as<Value, Function> &&
     !std::same_as<Value, Table> &&
     std::same_as<Value, std::remove_cvref_t<Value>>) ||
    CallbackUserTypeArgument<Value> ||
    CallbackSharedUserTypeArgument<Value> || CallbackEnumValue<Value>;

template <typename Value>
struct CallbackVariantReturnTraits : std::false_type {};

template <typename... Alternatives>
struct CallbackVariantReturnTraits<std::variant<Alternatives...>>
    : std::bool_constant<(CallbackReturnLeafValue<Alternatives> && ...)> {};

template <typename Value>
struct CallbackVariantArgumentTraits : std::false_type {};

template <typename... Alternatives>
struct CallbackVariantArgumentTraits<std::variant<Alternatives...>>
    : std::bool_constant<(CallbackArgumentLeafValue<Alternatives> && ...)> {};

template <typename Value>
concept CallbackReturnValue =
    CallbackReturnLeafValue<Value> ||
    (CallbackOptionalTraits<std::remove_cvref_t<Value>>::value &&
     CallbackReturnLeafValue<typename CallbackOptionalTraits<
         std::remove_cvref_t<Value>>::type>) ||
    CallbackVariantReturnTraits<std::remove_cvref_t<Value>>::value;

template <typename Value>
concept CallbackArgumentValue =
    CallbackArgumentLeafValue<Value> ||
    (CallbackOptionalTraits<std::remove_cvref_t<Value>>::value &&
     CallbackArgumentLeafValue<typename CallbackOptionalTraits<
         std::remove_cvref_t<Value>>::type>) ||
    CallbackVariantArgumentTraits<std::remove_cvref_t<Value>>::value;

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
    Callable, std::void_t<typename CallableTraits<Callable>::return_type,
                          typename CallableTraits<Callable>::arguments>>
    : CallbackSignatureSupported<typename CallableTraits<Callable>::return_type,
                                 typename CallableTraits<Callable>::arguments> {
};

template <typename Callable>
concept CallbackCallable = IsCallbackCallable<Callable>::value;

bool callbackParameterTypesOverlap(const CallbackParameter &left,
                                   const CallbackParameter &right);

template <typename T, typename MemberFunction> struct UserTypeMethodAdapter;

template <typename T, typename Owner, typename Return, typename... Args>
    requires std::derived_from<T, Owner>
struct UserTypeMethodAdapter<T, Return (Owner::*)(Args...)> {
    Return operator()(T &object, Args... args) const {
        return std::invoke(method, object, std::forward<Args>(args)...);
    }

    Return (Owner::*method)(Args...);
};

template <typename T, typename Owner, typename Return, typename... Args>
    requires std::derived_from<T, Owner>
struct UserTypeMethodAdapter<T, Return (Owner::*)(Args...) const> {
    Return operator()(T &object, Args... args) const {
        return std::invoke(method, object, std::forward<Args>(args)...);
    }

    Return (Owner::*method)(Args...) const;
};

template <typename T, typename Owner, typename Return, typename... Args>
    requires std::derived_from<T, Owner>
struct UserTypeMethodAdapter<T, Return (Owner::*)(Args...) noexcept> {
    Return operator()(T &object, Args... args) const {
        return std::invoke(method, object, std::forward<Args>(args)...);
    }

    Return (Owner::*method)(Args...) noexcept;
};

template <typename T, typename Owner, typename Return, typename... Args>
    requires std::derived_from<T, Owner>
struct UserTypeMethodAdapter<T, Return (Owner::*)(Args...) const noexcept> {
    Return operator()(T &object, Args... args) const {
        return std::invoke(method, object, std::forward<Args>(args)...);
    }

    Return (Owner::*method)(Args...) const noexcept;
};

template <typename T, typename Owner, typename Return, typename... Args>
    requires std::derived_from<T, Owner>
struct UserTypeMethodAdapter<T, Return (Owner::*)(Args...) &> {
    Return operator()(T &object, Args... args) const {
        return std::invoke(method, object, std::forward<Args>(args)...);
    }

    Return (Owner::*method)(Args...) &;
};

template <typename T, typename Owner, typename Return, typename... Args>
    requires std::derived_from<T, Owner>
struct UserTypeMethodAdapter<T, Return (Owner::*)(Args...) const &> {
    Return operator()(T &object, Args... args) const {
        return std::invoke(method, object, std::forward<Args>(args)...);
    }

    Return (Owner::*method)(Args...) const &;
};

template <typename T, typename Owner, typename Return, typename... Args>
    requires std::derived_from<T, Owner>
struct UserTypeMethodAdapter<T, Return (Owner::*)(Args...) & noexcept> {
    Return operator()(T &object, Args... args) const {
        return std::invoke(method, object, std::forward<Args>(args)...);
    }

    Return (Owner::*method)(Args...) & noexcept;
};

template <typename T, typename Owner, typename Return, typename... Args>
    requires std::derived_from<T, Owner>
struct UserTypeMethodAdapter<T, Return (Owner::*)(Args...) const & noexcept> {
    Return operator()(T &object, Args... args) const {
        return std::invoke(method, object, std::forward<Args>(args)...);
    }

    Return (Owner::*method)(Args...) const & noexcept;
};

template <typename T, typename... Args> struct UserTypeConstructorAdapter {
    T operator()(Args... args) const
        requires std::constructible_from<T, Args...>
    {
        return T(std::move(args)...);
    }
};

template <typename T, typename Getter, typename = void>
struct IsUserTypePropertyGetter : std::false_type {};

template <typename T, typename Getter>
struct IsUserTypePropertyGetter<
    T, Getter,
    std::void_t<
        typename CallableTraits<UserTypeMethodAdapter<T, Getter>>::return_type,
        typename CallableTraits<UserTypeMethodAdapter<T, Getter>>::arguments>>
    : std::bool_constant<
          CallbackCallable<UserTypeMethodAdapter<T, Getter>> &&
          std::tuple_size_v<typename CallableTraits<
              UserTypeMethodAdapter<T, Getter>>::arguments> == 1 &&
          !std::same_as<
              typename CallbackResultTraits<typename CallableTraits<
                  UserTypeMethodAdapter<T, Getter>>::return_type>::value_type,
              void> &&
          !CallbackResultTraits<typename CallableTraits<
              UserTypeMethodAdapter<T, Getter>>::return_type>::isExpected> {};

template <typename GetterReturn, typename SetterArguments,
          bool = (std::tuple_size_v<SetterArguments> == 2)>
struct UserTypePropertySetterMatches : std::false_type {};

template <typename GetterReturn, typename SetterArguments>
struct UserTypePropertySetterMatches<GetterReturn, SetterArguments, true>
    : std::bool_constant<std::same_as<
          typename CallbackResultTraits<GetterReturn>::value_type,
          std::remove_cvref_t<std::tuple_element_t<1, SetterArguments>>>> {};

template <typename T, typename Getter, typename Setter, typename = void>
struct IsUserTypePropertyBinding : std::false_type {};

template <typename T, typename Getter, typename Setter>
struct IsUserTypePropertyBinding<
    T, Getter, Setter,
    std::void_t<
        typename CallableTraits<UserTypeMethodAdapter<T, Getter>>::return_type,
        typename CallableTraits<UserTypeMethodAdapter<T, Getter>>::arguments,
        typename CallableTraits<UserTypeMethodAdapter<T, Setter>>::return_type,
        typename CallableTraits<UserTypeMethodAdapter<T, Setter>>::arguments>>
    : std::bool_constant<
          IsUserTypePropertyGetter<T, Getter>::value &&
          CallbackCallable<UserTypeMethodAdapter<T, Setter>> &&
          std::tuple_size_v<typename CallableTraits<
              UserTypeMethodAdapter<T, Setter>>::arguments> == 2 &&
          std::same_as<typename CallableTraits<
                           UserTypeMethodAdapter<T, Setter>>::return_type,
                       void> &&
          UserTypePropertySetterMatches<
              typename CallableTraits<
                  UserTypeMethodAdapter<T, Getter>>::return_type,
              typename CallableTraits<
                  UserTypeMethodAdapter<T, Setter>>::arguments>::value> {};

template <typename T, typename Member> struct UserTypePropertyGetter {
    Member operator()(T &object) const {
        return object.*member;
    }

    Member T::*member;
};

template <typename T, typename Member> struct UserTypePropertySetter {
    void operator()(T &object, Member value) const {
        object.*member = std::move(value);
    }

    Member T::*member;
};

template <typename T, typename Member>
concept UserTypePropertyValue =
    std::is_class_v<T> && CallbackReturnValue<Member> &&
    CallbackArgumentValue<Member> && std::is_copy_constructible_v<Member> &&
    std::is_assignable_v<Member &, Member>;

template <typename Value> void validateCallbackReturn(const Value &value) {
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
    } else if constexpr (CallbackSharedUserType<T>) {
        if (!value) {
            throw Error(ErrorDetails{
                .kind = ErrorKind::type,
                .message = "lunaris: callback returned an empty shared_ptr"});
        }
    }
}

template <typename Value>
void validateCallbackReturn(const Value &value,
                            const StateContext &stateContext) {
    using T = std::remove_cvref_t<Value>;
    if constexpr (std::same_as<T, Object>) {
        ObjectAccess::validate(value, stateContext);
    } else if constexpr (CallbackEnumValue<T>) {
        const auto integer =
            static_cast<long double>(std::to_underlying(value));
        constexpr long double maxSafeInteger = 9007199254740991.0L;
        if (integer < -maxSafeInteger || integer > maxSafeInteger) {
            throw Error(ErrorDetails{
                .kind = ErrorKind::range,
                .message = "lunaris: enum value is outside the exact Luau "
                           "integer range"});
        }
        if (!stateContext.isEnumRegistered(typeid(T))) {
            throw Error(ErrorDetails{
                .kind = ErrorKind::type,
                .message = "lunaris: this enum is not registered"});
        }
        if (!stateContext.isEnumValue(
                typeid(T), static_cast<std::int64_t>(integer))) {
            throw Error(ErrorDetails{
                .kind = ErrorKind::type,
                .message = "lunaris: callback returned an invalid enum value"});
        }
    } else if constexpr (CallbackOptionalTraits<T>::value) {
        if (value) {
            validateCallbackReturn(*value, stateContext);
        }
    } else if constexpr (CallbackVariantTraits<T>::value) {
        std::visit(
            [&stateContext](const auto &alternative) {
                validateCallbackReturn(alternative, stateContext);
            },
            value);
    } else {
        validateCallbackReturn(value);
    }
}

template <typename Value>
    requires CallbackReturnValue<std::remove_cvref_t<Value>>
int pushCallbackReturn(lua_State *state, Value &&value,
                       const StateContext &stateContext) {
    using T = std::remove_cvref_t<Value>;
    if constexpr (std::same_as<T, Object>) {
        ObjectAccess::push(value, state, stateContext);
    } else if constexpr (std::same_as<T, bool>) {
        lua_pushboolean(state, value);
    } else if constexpr (std::same_as<T, double>) {
        lua_pushnumber(state, value);
    } else if constexpr (CallbackEnumValue<T>) {
        lua_pushnumber(state, static_cast<double>(std::to_underlying(value)));
    } else if constexpr (std::same_as<T, float> || GettableInteger<T>) {
        lua_pushnumber(state, static_cast<double>(value));
    } else if constexpr (std::same_as<T, std::string> ||
                         std::same_as<T, std::string_view>) {
        const char *data = value.empty() ? "" : value.data();
        lua_pushlstring(state, data, value.size());
    } else if constexpr (ExactIntegerValue<T>) {
        const auto bytes = value.bytes();
        void *destination = lua_newbuffer(state, bytes.size());
        std::memcpy(destination, bytes.data(), bytes.size());
    } else if constexpr (std::same_as<T, Buffer>) {
        void *destination = lua_newbuffer(state, value.size());
        if (value.size() > 0) {
            std::memcpy(destination, value.data(), value.size());
        }
    } else if constexpr (CallbackOptionalTraits<T>::value) {
        if (!value) {
            lua_pushnil(state);
            return 1;
        }
        return pushCallbackReturn(state, *std::forward<Value>(value),
                                  stateContext);
    } else if constexpr (CallbackVariantTraits<T>::value) {
        return std::visit(
            [&state, &stateContext](auto &&alternative) {
                return pushCallbackReturn(
                    state,
                    std::forward<decltype(alternative)>(alternative),
                    stateContext);
            },
            std::forward<Value>(value));
    } else if constexpr (CallbackSharedUserType<T>) {
        using UserType = typename SharedUserTypeTraits<T>::type;
        const int tag = stateContext.userTypeTag(typeid(UserType));
        if (tag < 0) {
            throw Error(ErrorDetails{
                .kind = ErrorKind::type,
                .message = "lunaris: this UserType is not registered"});
        }
        void *userdata = lua_newuserdatataggedwithmetatable(
            state, sizeof(UserTypeStorage<UserType>), tag);
        auto *storage =
            std::construct_at(static_cast<UserTypeStorage<UserType> *>(userdata));
        storage->header.typeName =
            stateContext.userTypeName(typeid(UserType));
        storage->sharedValue = std::forward<Value>(value);
    } else if constexpr (CallbackUserType<T>) {
        const int tag = stateContext.userTypeTag(typeid(T));
        if (tag < 0) {
            throw Error(ErrorDetails{
                .kind = ErrorKind::type,
                .message = "lunaris: this UserType is not registered"});
        }
        void *userdata = lua_newuserdatataggedwithmetatable(
            state, sizeof(UserTypeStorage<T>), tag);
        auto *storage =
            std::construct_at(static_cast<UserTypeStorage<T> *>(userdata));
        storage->header.typeName = stateContext.userTypeName(typeid(T));
        bool failed = false;
        try {
            storage->value.emplace(std::forward<Value>(value));
        } catch (const std::exception &error) {
            lua_pushstring(state, error.what());
            failed = true;
        } catch (...) {
            lua_pushstring(state, "lunaris: UserType move constructor threw a "
                                  "non-standard exception");
            failed = true;
        }
        if (failed) {
            lua_error(state);
        }
    } else if constexpr (std::is_pointer_v<T> || std::is_array_v<T>) {
        lua_pushstring(state, value);
    }
    return 1;
}

template <typename Callable> class CallbackModel final : public Callback {
    using Traits = CallableTraits<Callable>;
    using Return = typename Traits::return_type;
    using ResultTraits = CallbackResultTraits<Return>;
    using Value = typename ResultTraits::value_type;
    using Arguments = typename Traits::arguments;

  public:
    CallbackModel(std::shared_ptr<StateContext> stateContext, Callable callable)
        : m_stateContext(std::move(stateContext)),
          m_callable(std::move(callable)) {
        m_parameters = makeParameters(
            std::make_index_sequence<std::tuple_size_v<Arguments>>{});
        validateBoundType<Value>();
        validateBoundVariant<Value>();
        validateArgumentTypes(
            std::make_index_sequence<std::tuple_size_v<Arguments>>{});
        validateArgumentVariants(
            std::make_index_sequence<std::tuple_size_v<Arguments>>{});
    }

    [[nodiscard]] std::span<const CallbackParameter>
    parameters() const noexcept override {
        return m_parameters;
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
                    invokeCallable(state, std::make_index_sequence<
                                              std::tuple_size_v<Arguments>>{});
                }
            } catch (const std::exception &error) {
                lua_pushstring(state, error.what());
                failed = true;
            } catch (...) {
                lua_pushstring(state, "lunaris: callback threw a non-standard "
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
                    validateCallbackReturn(*result, *m_stateContext);
                }
            } catch (const std::exception &error) {
                lua_pushstring(state, error.what());
                failed = true;
            } catch (...) {
                lua_pushstring(state, "lunaris: callback threw a non-standard "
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
            return pushCallbackReturn(state, std::move(*result),
                                      *m_stateContext);
        }
    }

  private:
    template <typename Argument>
    static CallbackParameter makeParameter() {
        using T = std::remove_cvref_t<Argument>;
        if constexpr (CallbackOptionalTraits<T>::value) {
            auto parameter =
                makeParameter<typename CallbackOptionalTraits<T>::type>();
            parameter.optional = true;
            return parameter;
        } else if constexpr (CallbackVariantTraits<T>::value) {
            using Types = typename CallbackVariantTraits<T>::types;
            return makeVariantParameter<T>(
                std::make_index_sequence<std::tuple_size_v<Types>>{});
        } else if constexpr (std::same_as<T, Object>) {
            return {CallbackParameterKind::object};
        } else if constexpr (std::same_as<T, bool>) {
            return {CallbackParameterKind::boolean};
        } else if constexpr (std::same_as<T, std::string> ||
                             std::same_as<T, std::string_view> ||
                             std::same_as<T, const char *> ||
                             std::same_as<T, char *>) {
            return {CallbackParameterKind::string};
        } else if constexpr (std::same_as<T, Buffer> || ExactIntegerValue<T>) {
            return {CallbackParameterKind::buffer};
        } else if constexpr (CallbackUserType<T>) {
            return {CallbackParameterKind::userType, &typeid(T)};
        } else if constexpr (CallbackSharedUserType<T>) {
            using UserType = typename SharedUserTypeTraits<T>::type;
            return {CallbackParameterKind::userType, &typeid(UserType)};
        } else {
            return {CallbackParameterKind::number};
        }
    }

    template <typename Variant, std::size_t... Indices>
    static CallbackParameter
    makeVariantParameter(std::index_sequence<Indices...>) {
        auto alternatives =
            std::make_shared<std::vector<CallbackParameter>>();
        alternatives->reserve(sizeof...(Indices));
        (alternatives->push_back(
             makeParameter<std::variant_alternative_t<Indices, Variant>>()),
         ...);
        return {CallbackParameterKind::variant, nullptr, false,
                std::move(alternatives)};
    }

    template <std::size_t... Indices>
    [[nodiscard]] std::vector<CallbackParameter>
    makeParameters(std::index_sequence<Indices...>) const {
        std::vector<CallbackParameter> parameters;
        parameters.reserve(sizeof...(Indices));
        (parameters.push_back(
             makeParameter<std::tuple_element_t<Indices, Arguments>>()),
         ...);
        return parameters;
    }

    template <typename T> void requireRegisteredUserType() const {
        if (!m_stateContext || !m_stateContext->isOpen()) {
            throw Error(
                ErrorDetails{.kind = ErrorKind::state,
                             .message = "lunaris: the State is closed"});
        }
        if (m_stateContext->userTypeTag(typeid(T)) < 0) {
            throw Error(ErrorDetails{
                .kind = ErrorKind::type,
                .message = "lunaris: register this UserType before binding "
                           "the callback"});
        }
    }

    template <typename T> void requireRegisteredEnum() const {
        if (!m_stateContext || !m_stateContext->isOpen()) {
            throw Error(
                ErrorDetails{.kind = ErrorKind::state,
                             .message = "lunaris: the State is closed"});
        }
        if (!m_stateContext->isEnumRegistered(typeid(T))) {
            throw Error(ErrorDetails{
                .kind = ErrorKind::type,
                .message = "lunaris: register this enum before binding the "
                           "callback"});
        }
    }

    template <typename T> void validateBoundType() const {
        using ValueType = std::remove_cvref_t<T>;
        if constexpr (CallbackEnumValue<ValueType>) {
            requireRegisteredEnum<ValueType>();
        } else if constexpr (CallbackUserType<ValueType>) {
            requireRegisteredUserType<ValueType>();
        } else if constexpr (CallbackSharedUserType<ValueType>) {
            requireRegisteredUserType<
                typename SharedUserTypeTraits<ValueType>::type>();
        } else if constexpr (CallbackOptionalTraits<ValueType>::value) {
            validateBoundType<typename CallbackOptionalTraits<ValueType>::type>();
        } else if constexpr (CallbackVariantTraits<ValueType>::value) {
            using Types = typename CallbackVariantTraits<ValueType>::types;
            validateBoundTypes<Types>(
                std::make_index_sequence<std::tuple_size_v<Types>>{});
        }
    }

    template <typename Tuple, std::size_t... Indices>
    void validateBoundTypes(std::index_sequence<Indices...>) const {
        (validateBoundType<std::tuple_element_t<Indices, Tuple>>(), ...);
    }

    template <typename T> void validateBoundVariant() const {
        using ValueType = std::remove_cvref_t<T>;
        if constexpr (CallbackVariantTraits<ValueType>::value) {
            using Types = typename CallbackVariantTraits<ValueType>::types;
            validateVariantAlternatives<ValueType>(
                std::make_index_sequence<std::tuple_size_v<Types>>{});
        }
    }

    template <typename Variant, std::size_t... Indices>
    void validateVariantAlternatives(std::index_sequence<Indices...>) const {
        const std::array parameters{
            makeParameter<std::variant_alternative_t<Indices, Variant>>()...};
        for (std::size_t left = 0; left < parameters.size(); ++left) {
            for (std::size_t right = left + 1; right < parameters.size();
                 ++right) {
                if (callbackParameterTypesOverlap(parameters[left],
                                                  parameters[right])) {
                    throw std::invalid_argument(
                        "lunaris: variant alternatives have ambiguous Luau "
                        "types");
                }
            }
        }
    }

    template <std::size_t... Indices>
    void validateArgumentTypes(std::index_sequence<Indices...>) const {
        (validateBoundType<
             std::tuple_element_t<Indices, Arguments>>(),
         ...);
    }

    template <std::size_t... Indices>
    void validateArgumentVariants(std::index_sequence<Indices...>) const {
        (validateBoundVariant<
             std::tuple_element_t<Indices, Arguments>>(),
         ...);
    }

    template <std::size_t... Indices>
    decltype(auto) invokeCallable(lua_State *state,
                                  std::index_sequence<Indices...>) {
        (void)state;
        return std::invoke(
            m_callable,
            readCallbackArgument<std::tuple_element_t<Indices, Arguments>>(
                CallbackReader{state, static_cast<int>(Indices + 1),
                               m_stateContext.get()})...);
    }

    template <typename Argument>
    static decltype(auto) readCallbackArgument(const CallbackReader &reader) {
        if constexpr (std::same_as<Argument, Object>) {
            return reader.getObject();
        } else if constexpr (GettableValue<Argument>) {
            return readValue<Argument>(reader);
        } else if constexpr (CallbackEnumValue<Argument>) {
            return reader.template getEnum<Argument>();
        } else if constexpr (CallbackOptionalTraits<
                                 std::remove_cvref_t<Argument>>::value) {
            using Optional = std::remove_cvref_t<Argument>;
            using ValueType = typename CallbackOptionalTraits<Optional>::type;
            if (reader.isNil()) {
                return Optional{};
            }
            return Optional(std::in_place,
                            readCallbackArgument<ValueType>(reader));
        } else if constexpr (CallbackVariantTraits<
                                 std::remove_cvref_t<Argument>>::value) {
            using Variant = std::remove_cvref_t<Argument>;
            return readVariantArgument<Variant>(
                reader, std::make_index_sequence<
                            std::variant_size_v<Variant>>{});
        } else if constexpr (CallbackSharedUserTypeArgument<Argument>) {
            using UserType = typename SharedUserTypeTraits<
                std::remove_cvref_t<Argument>>::type;
            return reader.template getSharedUserType<UserType>();
        } else {
            return reader.template getUserType<std::remove_cvref_t<Argument>>();
        }
    }

    template <typename Variant, std::size_t... Indices>
    static Variant readVariantArgument(
        const CallbackReader &reader,
        std::index_sequence<Indices...>) {
        std::optional<Variant> value;
        ([&] {
            if (!value) {
                using Alternative =
                    std::variant_alternative_t<Indices, Variant>;
                if (reader.matches(makeParameter<Alternative>())) {
                    value.emplace(
                        std::in_place_index<Indices>,
                        readCallbackArgument<Alternative>(reader));
                }
            }
        }(),
         ...);
        if (!value) {
            throw Error(ErrorDetails{
                .kind = ErrorKind::type,
                .message =
                    "lunaris: no variant alternative matches the Luau value"});
        }
        return std::move(*value);
    }

    std::shared_ptr<StateContext> m_stateContext;
    Callable m_callable;
    std::vector<CallbackParameter> m_parameters;
};

inline bool callbackParameterTypesOverlap(const CallbackParameter &left,
                                          const CallbackParameter &right) {
    if (left.kind == CallbackParameterKind::object ||
        right.kind == CallbackParameterKind::object) {
        return true;
    }
    if (left.kind == CallbackParameterKind::variant && left.alternatives) {
        for (const CallbackParameter &alternative : *left.alternatives) {
            if (callbackParameterTypesOverlap(alternative, right)) {
                return true;
            }
        }
        return false;
    }
    if (right.kind == CallbackParameterKind::variant && right.alternatives) {
        for (const CallbackParameter &alternative : *right.alternatives) {
            if (callbackParameterTypesOverlap(left, alternative)) {
                return true;
            }
        }
        return false;
    }
    if (left.optional && right.optional) {
        return true;
    }
    if (left.kind != right.kind) {
        return false;
    }
    return left.kind != CallbackParameterKind::userType ||
           left.userType == right.userType;
}

inline bool callbackSignaturesOverlap(
    std::span<const CallbackParameter> left,
    std::span<const CallbackParameter> right) {
    if (left.size() != right.size()) {
        return false;
    }
    for (std::size_t i = 0; i < left.size(); ++i) {
        if (!callbackParameterTypesOverlap(left[i], right[i])) {
            return false;
        }
    }
    return true;
}

class OverloadCallback final : public Callback {
  public:
    OverloadCallback(std::vector<CallbackHandle> callbacks,
                     std::shared_ptr<StateContext> stateContext)
        : m_callbacks(std::move(callbacks)),
          m_stateContext(std::move(stateContext)) {
        for (const CallbackHandle &callback : m_callbacks) {
            const auto parameters = callback->parameters();
            for (const CallbackHandle &other : m_callbacks) {
                if (other.get() == callback.get()) {
                    continue;
                }
                if (callbackSignaturesOverlap(parameters,
                                               other->parameters())) {
                    throw std::invalid_argument(
                        "lunaris: duplicate callback overload signature");
                }
            }
        }
    }

    [[nodiscard]] std::span<const CallbackParameter>
    parameters() const noexcept override {
        return {};
    }

    [[nodiscard]] const std::vector<CallbackHandle> &
    callbacks() const noexcept {
        return m_callbacks;
    }

    int invoke(lua_State *state) override {
        const int argumentCount = lua_gettop(state);
        for (const CallbackHandle &callback : m_callbacks) {
            const auto parameters = callback->parameters();
            if (parameters.size() != static_cast<std::size_t>(argumentCount)) {
                continue;
            }
            if (matches(state, parameters)) {
                return callback->invoke(state);
            }
        }
        throw Error(ErrorDetails{
            .kind = ErrorKind::runtime,
            .message = "lunaris: no matching callback overload"});
    }

  private:
    bool matches(lua_State *state,
                 std::span<const CallbackParameter> parameters) const {
        for (std::size_t i = 0; i < parameters.size(); ++i) {
            if (!CallbackReader{state, static_cast<int>(i + 1),
                                m_stateContext.get()}
                     .matches(parameters[i])) {
                return false;
            }
        }
        return true;
    }

    std::vector<CallbackHandle> m_callbacks;
    std::shared_ptr<StateContext> m_stateContext;
};

class MethodOverloadCallback final : public Callback {
  public:
    MethodOverloadCallback(std::vector<CallbackHandle> callbacks,
                           std::shared_ptr<StateContext> stateContext)
        : m_callbacks(std::move(callbacks)),
          m_stateContext(std::move(stateContext)) {
        for (const CallbackHandle &callback : m_callbacks) {
            const auto parameters = externalParameters(callback);
            for (const CallbackHandle &other : m_callbacks) {
                if (other.get() == callback.get()) {
                    continue;
                }
                if (callbackSignaturesOverlap(parameters,
                                              externalParameters(other))) {
                    throw std::invalid_argument(
                        "lunaris: duplicate UserType method overload "
                        "signature");
                }
            }
        }
    }

    [[nodiscard]] std::span<const CallbackParameter>
    parameters() const noexcept override {
        return {};
    }

    int invoke(lua_State *state) override {
        const int argumentCount = lua_gettop(state) - 1;
        for (const CallbackHandle &callback : m_callbacks) {
            const auto parameters = externalParameters(callback);
            if (parameters.size() !=
                static_cast<std::size_t>(argumentCount)) {
                continue;
            }
            if (matches(state, parameters)) {
                return callback->invoke(state);
            }
        }
        throw Error(ErrorDetails{
            .kind = ErrorKind::runtime,
            .message = "lunaris: no matching UserType method overload"});
    }

  private:
    static std::span<const CallbackParameter>
    externalParameters(const CallbackHandle &callback) {
        const auto parameters = callback->parameters();
        if (parameters.empty()) {
            return {};
        }
        return parameters.subspan(1);
    }

    bool matches(lua_State *state,
                 std::span<const CallbackParameter> parameters) const {
        for (std::size_t i = 0; i < parameters.size(); ++i) {
            if (!CallbackReader{state, static_cast<int>(i + 2),
                                m_stateContext.get()}
                     .matches(parameters[i])) {
                return false;
            }
        }
        return true;
    }

    std::vector<CallbackHandle> m_callbacks;
    std::shared_ptr<StateContext> m_stateContext;
};

} // namespace lunaris::detail
