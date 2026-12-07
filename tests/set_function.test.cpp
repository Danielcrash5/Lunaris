#include <gtest/gtest.h>
#include <lunaris/buffer.h>
#include <lunaris/state.h>

#include <cstddef>
#include <cstdint>
#include <expected>
#include <optional>
#include <stdexcept>
#include <string>
#include <string_view>
#include <utility>
#include <variant>

namespace {
using lunaris::Error;
using lunaris::ErrorDetails;
using lunaris::ErrorKind;
using lunaris::Buffer;
using lunaris::Library;
using lunaris::State;

struct NonStandardException {};

enum class Color : std::uint8_t {
    red = 1,
    blue = 4,
};
} // namespace

TEST(SetFunctionTest, RegistersCallableAndReturnsItsValue) {
    State state;
    state.setFunction("add", [](int left, int right) { return left + right; });

    const auto result = state.script("return add(19, 23)");

    ASSERT_EQ(result.size(), 1U);
    EXPECT_EQ(result.get<int>(0), 42);
}

TEST(SetFunctionTest, VoidCallbackReturnsNoValues) {
    int calls = 0;
    State state;
    state.setFunction("tick", [&calls] { ++calls; });

    const auto result = state.script("return tick()");

    EXPECT_EQ(calls, 1);
    EXPECT_EQ(result.size(), 0U);
}

TEST(SetFunctionTest, SupportsStringBooleanAndBufferValues) {
    State state;
    state.openLibraries(Library::buffer, Library::string);
    state.setFunction("echo", [](std::string value) { return value; });
    // The callback API intentionally requires value arguments.
    // NOLINTNEXTLINE(performance-unnecessary-value-param)
    state.setFunction("check", [](bool enabled, Buffer value) {
        return enabled && value.size() == 2;
    });
    state.setFunction("bufferEcho", [](Buffer value) { return value; });

    const auto result = state.script(
        "return echo('a' .. string.char(0) .. 'b'), "
        "check(true, buffer.create(2)), bufferEcho(buffer.create(3))");

    ASSERT_EQ(result.size(), 3U);
    EXPECT_EQ(result.get<std::string>(0), std::string("a\0b", 3));
    EXPECT_TRUE(result.get<bool>(1));
    EXPECT_EQ(result.get<Buffer>(2).size(), 3U);
}

TEST(SetFunctionTest, ConvertsArgumentTypeErrorsToLuauErrors) {
    State state;
    state.setFunction("increment", [](int value) { return value + 1; });

    const auto result = state.safeScript("increment('1')", "bad_argument");

    ASSERT_FALSE(result.has_value());
    EXPECT_EQ(result.error().kind(), ErrorKind::runtime);
    EXPECT_NE(std::string_view(result.error().what()).find(
                  "expected number, got string"),
              std::string_view::npos);
    EXPECT_EQ(result.error().chunkName(), "bad_argument");
}

TEST(SetFunctionTest, ExpectedErrorBecomesLuauError) {
    State state;
    state.setFunction("divide", [](int numerator, int denominator)
                                      -> std::expected<double, Error> {
        if (denominator == 0) {
            return std::unexpected(Error(ErrorDetails{
                .kind = ErrorKind::range,
                .message = "division by zero"}));
        }
        return static_cast<double>(numerator) / denominator;
    });

    auto function = state["divide"].get<lunaris::Function>();
    auto success = function.safeCall(9, 3);
    auto failure = function.safeCall(9, 0);

    ASSERT_TRUE(success.has_value());
    EXPECT_EQ(success->get<double>(0), 3.0);
    ASSERT_FALSE(failure.has_value());
    EXPECT_EQ(failure.error().kind(), ErrorKind::runtime);
    EXPECT_EQ(failure.error().what(), std::string("division by zero"));
}

TEST(SetFunctionTest, CppExceptionCrossesLuaFrameAsRuntimeError) {
    State state;
    state.setFunction("explode", []() -> int {
        throw std::runtime_error("callback failed");
    });

    const auto result = state.safeScript(
        "local function throughLua()\n"
        "  return explode()\n"
        "end\n"
        "return throughLua()",
        "callback_trace");

    ASSERT_FALSE(result.has_value());
    EXPECT_EQ(result.error().kind(), ErrorKind::runtime);
    EXPECT_EQ(result.error().what(), std::string("callback failed"));
    EXPECT_EQ(result.error().chunkName(), "callback_trace");
    EXPECT_EQ(result.error().lineNumber(), 2U);
    EXPECT_NE(result.error().traceback().find("throughLua"), std::string::npos);
}

TEST(SetFunctionTest, NonStandardExceptionBecomesLuauError) {
    State state;
    state.setFunction("explode", []() -> int {
        // NOLINTNEXTLINE(bugprone-std-exception-baseclass): test catch-all.
        throw NonStandardException{};
    });

    const auto result = state.safeScript("explode()", "non_standard");

    ASSERT_FALSE(result.has_value());
    EXPECT_EQ(result.error().kind(), ErrorKind::runtime);
    EXPECT_EQ(result.error().what(),
              std::string("lunaris: callback threw a non-standard exception"));
    EXPECT_EQ(result.error().chunkName(), "non_standard");
}

TEST(SetFunctionTest, LuauErrorAfterCallbackKeepsItsErrorObject) {
    State state;
    state.openLibraries(Library::base);
    state.setFunction("finish", [] { return 7; });

    const auto result =
        state.safeScript("finish()\nerror({})", "error_after_callback");

    ASSERT_FALSE(result.has_value());
    EXPECT_EQ(result.error().kind(), ErrorKind::runtime);
    EXPECT_EQ(result.error().what(), std::string("error object of type table"));
    EXPECT_EQ(result.error().chunkName(), "error_after_callback");
    EXPECT_EQ(result.error().lineNumber(), 2U);
}

TEST(SetFunctionTest, RetainedFunctionKeepsCallbackAliveAfterGlobalChanges) {
    State state;
    state.setFunction("value", [] { return 1; });
    auto retained = state["value"].get<lunaris::Function>();
    state.script("value = nil");

    EXPECT_EQ(retained.call().get<int>(0), 1);
}

TEST(SetFunctionTest, SelectsOverloadsByArgumentCountAndExactType) {
    State state;
    state.setFunction(
        "describe",
        [] { return std::string("zero"); },
        [](int value) { return std::string("integer:") + std::to_string(value); },
        [](std::string value) {
            value.insert(0, "string:");
            return value;
        });

    const auto result = state.script(
        "return describe(), describe(7), describe('hello')");

    ASSERT_EQ(result.size(), 3U);
    EXPECT_EQ(result.get<std::string>(0), "zero");
    EXPECT_EQ(result.get<std::string>(1), "integer:7");
    EXPECT_EQ(result.get<std::string>(2), "string:hello");
}

TEST(SetFunctionTest, RejectsNoMatchingOverloadAndDuplicateSignatures) {
    State state;
    state.setFunction("ping",
                      [](int value) { return value; },
                      [](std::string value) {
                          return std::move(value);
                      });

    const auto failure = state.safeScript("ping(true)", "bad_overload");
    ASSERT_FALSE(failure.has_value());
    EXPECT_EQ(failure.error().kind(), ErrorKind::runtime);

    EXPECT_THROW(
        state.setFunction("duplicate",
                          [](int value) { return value; },
                          [](double value) { return value; }),
        std::invalid_argument);
}

TEST(SetFunctionTest, EnumCallbacksValidateRegisteredIntegerValues) {
    State state;
    state.registerEnum<Color>(Color::red, Color::blue);
    state.setFunction("isBlue", [](Color color) {
        return color == Color::blue;
    });
    state.setFunction("invalidColor", [] { return static_cast<Color>(7); });

    EXPECT_TRUE(state.script("return isBlue(4)").get<bool>(0));

    const auto invalidArgument = state.safeScript("isBlue(5)");
    ASSERT_FALSE(invalidArgument.has_value());
    EXPECT_EQ(invalidArgument.error().kind(), ErrorKind::runtime);

    const auto invalidReturn = state.safeScript("invalidColor()");
    ASSERT_FALSE(invalidReturn.has_value());
    EXPECT_EQ(invalidReturn.error().kind(), ErrorKind::runtime);
    EXPECT_EQ(invalidReturn.error().what(),
              std::string("lunaris: callback returned an invalid enum value"));
}

TEST(SetFunctionTest, OptionalCallbacksMapNilToNoValue) {
    State state;
    state.setFunction("increment", [](std::optional<int> value)
                                         -> std::optional<int> {
        if (!value) {
            return std::nullopt;
        }
        return *value + 1;
    });

    const auto result =
        state.script("return increment(nil) == nil, increment(9)");

    ASSERT_EQ(result.size(), 2U);
    EXPECT_TRUE(result.get<bool>(0));
    EXPECT_EQ(result.get<int>(1), 10);

    EXPECT_THROW(
        state.setFunction("ambiguousOptional",
                          [](std::optional<int>) { return 1; },
                          [](std::optional<std::string> value) {
                              return std::move(value).value_or("fallback");
                          }),
        std::invalid_argument);
}

TEST(SetFunctionTest, VariantCallbacksSelectExactLuauTypes) {
    using Value = std::variant<bool, std::string>;
    State state;
    state.setFunction("echo", [](Value value) { return value; });

    const auto result = state.script("return echo(true), echo('text')");

    ASSERT_EQ(result.size(), 2U);
    EXPECT_TRUE(result.get<bool>(0));
    EXPECT_EQ(result.get<std::string>(1), "text");

    const auto mismatch = state.safeScript("echo(5)");
    ASSERT_FALSE(mismatch.has_value());
    EXPECT_EQ(mismatch.error().kind(), ErrorKind::runtime);
}

TEST(SetFunctionTest, RejectsAmbiguousVariantAlternatives) {
    State state;
    using Ambiguous = std::variant<int, double>;

    EXPECT_THROW(state.setFunction("ambiguous", [](Ambiguous) { return 0; }),
                 std::invalid_argument);
}

TEST(SetFunctionTest, ClosedStateIsReportedBeforeCallbackRegistration) {
    State state;
    State moved(std::move(state));

    // NOLINTBEGIN(bugprone-use-after-move): moved-from State use is tested.
    EXPECT_THROW(state.setFunction("value", [] { return 1; }), Error);
    // NOLINTEND(bugprone-use-after-move)
    moved.setFunction("value", [] { return 2; });
    EXPECT_EQ(moved["value"].get<lunaris::Function>().call().get<int>(0), 2);
}
