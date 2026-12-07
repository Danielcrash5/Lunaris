#include <gtest/gtest.h>
#include <lunaris/state.h>

#include <lua.h>

#include <cstddef>
#include <expected>
#include <memory>
#include <stdexcept>
#include <string>
#include <utility>

namespace {
using lunaris::Error;
using lunaris::ErrorKind;
using lunaris::State;

struct Counter {
    int value;
    int *destructions;

    Counter(int initialValue, int *destructionCount) noexcept
        : value(initialValue), destructions(destructionCount) {
    }

    Counter(Counter &&other) noexcept
        : value(other.value),
          destructions(std::exchange(other.destructions, nullptr)) {
    }

    Counter(const Counter &) = delete;
    Counter &operator=(const Counter &) = delete;
    Counter &operator=(Counter &&) = delete;

    ~Counter() noexcept {
        if (destructions != nullptr) {
            ++*destructions;
        }
    }
};

struct FirstType {
    int value;

    explicit FirstType(int initialValue) : value(initialValue) {
    }

    [[nodiscard]] int getValue() const {
        return value;
    }
};

struct SecondType {
    int value;

    explicit SecondType(int initialValue) : value(initialValue) {
    }

    [[nodiscard]] int getValue() const {
        return value;
    }
};

struct CustomProperties {
    int value;

    [[nodiscard]] int getValue() const {
        return value;
    }

    void setValue(int newValue) {
        if (newValue < 0) {
            throw std::out_of_range("value must not be negative");
        }
        value = newValue;
    }

    [[nodiscard]] int readOnlyValue() const {
        return value + 1;
    }
};

struct Constructible {
    std::string kind;
    int value;

    explicit Constructible(int input) : kind("integer"), value(input) {
    }

    explicit Constructible(std::string input)
        : kind("string"),
          value(static_cast<int>(
              std::exchange(input, std::string{}).size())) {
    }
};

struct OverloadCounter {
    int value;

    [[nodiscard]] int add(int amount) {
        value += amount;
        return value;
    }

    [[nodiscard]] std::string add(std::string text) {
        return text;
    }
};

struct ThrowingMove {
    int *moveCount;

    explicit ThrowingMove(int *count) noexcept : moveCount(count) {
    }

    // This intentionally throwing move exercises Luau error conversion.
    // NOLINTNEXTLINE
    ThrowingMove(ThrowingMove &&other) : moveCount(other.moveCount) {
        if (++*moveCount == 2) {
            throw std::runtime_error("UserType move failed");
        }
    }

    ThrowingMove(const ThrowingMove &) = delete;
    ThrowingMove &operator=(const ThrowingMove &) = delete;
    ThrowingMove &operator=(ThrowingMove &&) = delete;

    ~ThrowingMove() noexcept = default;
};

template <std::size_t Index> struct LimitedType {};

template <std::size_t... Indices>
void registerLimitedTypes(State &state, std::index_sequence<Indices...>) {
    (state.registerUserType<LimitedType<Indices>>(std::to_string(Indices)),
     ...);
}
} // namespace

TEST(UserTypeTest, CallbacksBorrowAndReturnOwnedUserdata) {
    int destructions = 0;
    State state;
    state.registerUserType<Counter>("Counter");
    state.setFunction("makeCounter", [&destructions](int value) {
        return Counter(value, &destructions);
    });
    state.setFunction("increment", [](Counter &counter) { ++counter.value; });
    state.setFunction("read",
                      [](const Counter &counter) { return counter.value; });

    const auto result = state.script("local counter = makeCounter(41)\n"
                                     "increment(counter)\n"
                                     "return read(counter)");

    ASSERT_EQ(result.size(), 1U);
    EXPECT_EQ(result.get<int>(0), 42);
    EXPECT_EQ(destructions, 0);

    (void)lua_gc(state.luaState(), LUA_GCCOLLECT, 0);
    EXPECT_EQ(destructions, 1);
}

TEST(UserTypeTest, SharedOwnershipOutlivesCollectedLuauUserdata) {
    int destructions = 0;
    State state;
    state.registerUserType<Counter>("Counter");
    std::shared_ptr<Counter> source =
        std::make_shared<Counter>(41, &destructions);
    std::shared_ptr<Counter> retained;
    state.setFunction("make", [&source] {
        return std::exchange(source, std::shared_ptr<Counter>{});
    });
    state.setFunction("retain", [&retained](std::shared_ptr<Counter> value) {
        retained = std::move(value);
    });
    state.setFunction("read", [](const Counter &value) { return value.value; });
    state.setFunction("readShared", [](const std::shared_ptr<Counter> &value) {
        return value->value;
    });

    const auto result = state.script("local item = make()\n"
                                     "local value = read(item) + readShared(item)\n"
                                     "retain(item)\n"
                                     "item = nil\n"
                                     "return value");
    ASSERT_EQ(result.get<int>(0), 82);
    (void)lua_gc(state.luaState(), LUA_GCCOLLECT, 0);
    ASSERT_NE(retained, nullptr);
    EXPECT_EQ(retained->value, 41);
    EXPECT_EQ(destructions, 0);
    retained.reset();
    EXPECT_EQ(destructions, 1);
}

TEST(UserTypeTest, RejectsEmptySharedPointerReturn) {
    State state;
    state.registerUserType<FirstType>("FirstType");
    state.setFunction("make", [] { return std::shared_ptr<FirstType>{}; });

    const auto result = state.safeScript("make()", "empty_shared_ptr");

    ASSERT_FALSE(result.has_value());
    EXPECT_EQ(result.error().kind(), ErrorKind::runtime);
    EXPECT_EQ(result.error().what(),
              std::string("lunaris: callback returned an empty shared_ptr"));
}

TEST(UserTypeTest, ExposesOverloadedConstructorsAsTypeNew) {
    State state;
    state.registerUserType<Constructible>("Constructible")
        .property("kind", &Constructible::kind)
        .property("value", &Constructible::value)
        .constructor<int>()
        .constructor<std::string>();

    const auto result = state.script(
        "local integer = Constructible.new(42)\n"
        "local string = Constructible.new('hello')\n"
        "return integer.kind, integer.value, string.kind, string.value");

    ASSERT_EQ(result.size(), 4U);
    EXPECT_EQ(result.get<std::string>(0), "integer");
    EXPECT_EQ(result.get<int>(1), 42);
    EXPECT_EQ(result.get<std::string>(2), "string");
    EXPECT_EQ(result.get<int>(3), 5);
}

TEST(UserTypeTest, RejectsDuplicateConstructorSignaturesAndGlobalNames) {
    State state;
    auto userType = state.registerUserType<Constructible>("Constructible");
    EXPECT_THROW(userType.constructor<int>().constructor<double>(),
                 std::invalid_argument);

    state.setFunction("Occupied", [] {});
    auto occupied = state.registerUserType<OverloadCounter>("Occupied");
    EXPECT_THROW(occupied.constructor<int>(), std::invalid_argument);
}

TEST(UserTypeTest, RequiresRegistrationBeforeBindingCallback) {
    State state;

    EXPECT_THROW(state.setFunction("read", [](const FirstType &) { return 1; }),
                 Error);
}

TEST(UserTypeTest, ReportsMismatchedUserdataTypes) {
    State state;
    state.registerUserType<FirstType>("FirstType");
    state.registerUserType<SecondType>("SecondType");
    state.setFunction("makeSecond", [] { return SecondType{2}; });
    state.setFunction("readFirst",
                      [](const FirstType &value) { return value.value; });

    const auto result =
        state.safeScript("return readFirst(makeSecond())", "wrong_usertype");

    ASSERT_FALSE(result.has_value());
    EXPECT_EQ(result.error().kind(), ErrorKind::runtime);
    EXPECT_NE(
        std::string(result.error().what())
            .find("expected usertype 'FirstType', got usertype 'SecondType'"),
        std::string::npos);
}

TEST(UserTypeTest, TypeRegistrationIsPerStateAndIdempotent) {
    State first;
    State second;

    first.registerUserType<FirstType>("FirstType");
    first.registerUserType<FirstType>("FirstType");

    first.setFunction("make", [] { return FirstType{7}; });
    first.setFunction("read",
                      [](const FirstType &value) { return value.value; });

    EXPECT_EQ(first.script("return read(make())").get<int>(0), 7);
    EXPECT_THROW(
        second.setFunction("read",
                           [](const FirstType &value) { return value.value; }),
        Error);
    second.registerUserType<FirstType>("FirstType");
    second.setFunction("read",
                       [](const FirstType &value) { return value.value; });
}

TEST(UserTypeTest, RejectsConflictingNames) {
    State state;
    EXPECT_THROW(state.registerUserType<FirstType>(""), std::invalid_argument);
    state.registerUserType<FirstType>("FirstType");

    EXPECT_THROW(state.registerUserType<FirstType>("Alias"),
                 std::invalid_argument);
    EXPECT_THROW(state.registerUserType<SecondType>("FirstType"),
                 std::invalid_argument);
}

TEST(UserTypeTest, SelectsOverloadedMethodsByArgumentCountAndType) {
    State state;
    auto userType = state.registerUserType<OverloadCounter>("OverloadCounter");
    state.setFunction("makeCounter", [] { return OverloadCounter{10}; });
    userType.method(
        "add",
        static_cast<int (OverloadCounter::*)(int)>(&OverloadCounter::add),
        static_cast<std::string (OverloadCounter::*)(std::string)>(
            &OverloadCounter::add));

    const auto result =
        state.script("local item = makeCounter()\n"
                     "item:add(5)\n"
                     "return item:add('text')");

    ASSERT_EQ(result.size(), 1U);
    EXPECT_EQ(result.get<std::string>(0), "text");

    const auto mismatch =
        state.safeScript("local item = makeCounter()\nitem:add(true)",
                         "bad_method_overload");
    ASSERT_FALSE(mismatch.has_value());
    EXPECT_EQ(mismatch.error().kind(), ErrorKind::runtime);
}

TEST(UserTypeTest, BindsMemberFunctionsAndProperties) {
    State state;
    auto userType = state.registerUserType<FirstType>("FirstType");
    state.setFunction("make", [] { return FirstType{2}; });
    userType.method("getValue", &FirstType::getValue)
        .property("value", &FirstType::value);

    const auto result = state.script("local item = make()\n"
                                     "item.value = 20\n"
                                     "return item.value, item:getValue()");

    ASSERT_EQ(result.size(), 2U);
    EXPECT_EQ(result.get<int>(0), 20);
    EXPECT_EQ(result.get<int>(1), 20);

    EXPECT_THROW(userType.method("value", &FirstType::getValue),
                 std::invalid_argument);
    EXPECT_THROW(userType.property("getValue", &FirstType::value),
                 std::invalid_argument);
}

TEST(UserTypeTest, BindsCustomAndGetterOnlyProperties) {
    State state;
    auto userType =
        state.registerUserType<CustomProperties>("CustomProperties");
    state.setFunction("make", [] { return CustomProperties{2}; });
    userType.property("value", &CustomProperties::getValue,
                      &CustomProperties::setValue)
        .property("readOnly", &CustomProperties::readOnlyValue);

    const auto result = state.script("local item = make()\n"
                                     "item.value = 20\n"
                                     "return item.value, item.readOnly");
    ASSERT_EQ(result.size(), 2U);
    EXPECT_EQ(result.get<int>(0), 20);
    EXPECT_EQ(result.get<int>(1), 21);

    const auto setterFailure = state.safeScript(
        "local item = make()\nitem.value = -1", "invalid_custom_property");
    ASSERT_FALSE(setterFailure.has_value());
    EXPECT_EQ(setterFailure.error().kind(), ErrorKind::runtime);
    EXPECT_EQ(setterFailure.error().what(),
              std::string("value must not be negative"));

    const auto readOnlyFailure =
        state.safeScript("local item = make()\nitem.readOnly = 5",
                         "write_getter_only");
    ASSERT_FALSE(readOnlyFailure.has_value());
    EXPECT_EQ(readOnlyFailure.error().kind(), ErrorKind::runtime);
    EXPECT_NE(std::string(readOnlyFailure.error().what())
                  .find("unknown or read-only UserType property"),
              std::string::npos);
}

TEST(UserTypeTest, RejectsWritesToUnknownProperties) {
    State state;
    state.registerUserType<FirstType>("FirstType");
    state.setFunction("make", [] { return FirstType{2}; });

    const auto result = state.safeScript("local item = make()\n"
                                         "item.unknown = 3");

    ASSERT_FALSE(result.has_value());
    EXPECT_EQ(result.error().kind(), ErrorKind::runtime);
    EXPECT_NE(std::string(result.error().what())
                  .find("unknown or read-only UserType property"),
              std::string::npos);
}

TEST(UserTypeTest, ConvertsThrowingMoveConstructionIntoLuauError) {
    int moveCount = 0;
    State state;
    state.registerUserType<ThrowingMove>("ThrowingMove");
    state.setFunction("make",
                      [&moveCount]() -> std::expected<ThrowingMove, Error> {
                          return std::expected<ThrowingMove, Error>(
                              std::in_place, &moveCount);
                      });

    const auto result = state.safeScript("make()");

    ASSERT_FALSE(result.has_value());
    EXPECT_EQ(result.error().kind(), ErrorKind::runtime);
    EXPECT_EQ(std::string(result.error().what()), "UserType move failed");
    EXPECT_EQ(moveCount, 2);
    (void)lua_gc(state.luaState(), LUA_GCCOLLECT, 0);
}

TEST(UserTypeTest, FallsBackWhenUserdataTagsAreExhausted) {
    int destructions = 0;
    State state;
    registerLimitedTypes(state, std::make_index_sequence<LUA_UTAG_LIMIT>{});

    state.registerUserType<FirstType>("FirstType")
        .method("getValue", &FirstType::getValue)
        .property("value", &FirstType::value)
        .constructor<int>();
    state.registerUserType<SecondType>("SecondType")
        .method("getValue", &SecondType::getValue)
        .property("value", &SecondType::value)
        .constructor<int>();
    state.registerUserType<Counter>("Counter");
    state.setFunction("makeCounter", [&] { return Counter(5, &destructions); });
    state.setFunction("readFirst",
                      [](const FirstType &value) { return value.value; });

    const auto result = state.script(
        "local first = FirstType.new(4)\n"
        "local second = SecondType.new(9)\n"
        "first.value += 1\n"
        "second.value += 2\n"
        "return first.value, first:getValue(), "
        "second.value, second:getValue()");
    ASSERT_EQ(result.size(), 4U);
    EXPECT_EQ(result.get<int>(0), 5);
    EXPECT_EQ(result.get<int>(1), 5);
    EXPECT_EQ(result.get<int>(2), 11);
    EXPECT_EQ(result.get<int>(3), 11);

    const auto mismatch = state.safeScript(
        "return readFirst(SecondType.new(7))", "fallback_wrong_type");
    ASSERT_FALSE(mismatch.has_value());
    EXPECT_EQ(mismatch.error().kind(), ErrorKind::runtime);
    EXPECT_NE(std::string(mismatch.error().what())
                  .find("expected usertype 'FirstType', got usertype "
                        "'SecondType'"),
              std::string::npos);

    state.script("local item = makeCounter()");
    (void)lua_gc(state.luaState(), LUA_GCCOLLECT, 0);
    EXPECT_EQ(destructions, 1);
}
