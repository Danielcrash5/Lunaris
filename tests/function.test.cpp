#include <gtest/gtest.h>
#include <lunaris/function.h>
#include <lunaris/state.h>

#include <cstdint>
#include <limits>
#include <stdexcept>
#include <string>
#include <string_view>
#include <utility>
#include <vector>

namespace {
using lunaris::Buffer;
using lunaris::Error;
using lunaris::ErrorKind;
using lunaris::State;
} // namespace

TEST(FunctionTest, GetsFunctionFromScriptResultAndCallsIt) {
    State state;
    const auto source = state.script(
        "return function(a, b, text, bytes, flag) "
        "return a + b, text, bytes, flag end",
        "function_source");
    auto function = source.get<lunaris::Function>(0);
    const std::string text("a\0b", 3);
    const Buffer bytes{std::vector<std::byte>{std::byte{1}, std::byte{2}}};

    const auto result = function.call(12, 3.5, text, bytes, true);

    ASSERT_EQ(result.size(), 4U);
    EXPECT_EQ(result.get<double>(0), 15.5);
    EXPECT_EQ(result.get<std::string>(1), text);
    EXPECT_EQ(result.get<Buffer>(2).size(), bytes.size());
    EXPECT_EQ(result.get<Buffer>(2).data()[0], std::byte{1});
    EXPECT_TRUE(result.get<bool>(3));
}

TEST(FunctionTest, GetsFunctionFromGlobalVariable) {
    State state;
    state.script("function add(a, b) return a + b end");
    auto function = state["add"].get<lunaris::Function>();

    const auto result = function.call(2, 5);

    ASSERT_EQ(result.size(), 1U);
    EXPECT_EQ(result.get<int>(0), 7);
}

TEST(FunctionTest, GetRejectsNonFunctions) {
    State state;
    state["notFunction"] = "value";
    const auto values = state.script("return 3");

    try {
        (void)state["notFunction"].get<lunaris::Function>();
        FAIL() << "Variable::get<Function>() accepted a string";
    } catch (const Error &error) {
        EXPECT_EQ(error.kind(), ErrorKind::type);
    }

    try {
        (void)values.get<lunaris::Function>(0);
        FAIL() << "ScriptResult::get<Function>() accepted a number";
    } catch (const Error &error) {
        EXPECT_EQ(error.kind(), ErrorKind::type);
    }
}

TEST(FunctionTest, CallReturnsNoValuesWhenFunctionReturnsNothing) {
    State state;
    auto function =
        state.script("return function() end").get<lunaris::Function>(0);

    EXPECT_EQ(function.call().size(), 0U);
}

TEST(FunctionTest, CallReportsRuntimeErrorValueAndTraceback) {
    State state;
    state.openLibraries(lunaris::Library::base);
    auto function =
        state.script("return function() error({}) end", "function_chunk")
            .get<lunaris::Function>(0);

    try {
        (void)function.call();
        FAIL() << "Function::call() did not report the runtime error";
    } catch (const Error &error) {
        EXPECT_EQ(error.kind(), ErrorKind::runtime);
        EXPECT_EQ(error.what(), std::string("error object of type table"));
        EXPECT_EQ(error.chunkName(), "function_chunk");
        ASSERT_TRUE(error.lineNumber().has_value());
        EXPECT_EQ(*error.lineNumber(), 1U);
        EXPECT_NE(error.traceback().find("function_chunk"), std::string::npos);
    }
}

TEST(FunctionTest, SafeCallReturnsRuntimeError) {
    State state;
    state.openLibraries(lunaris::Library::base);
    auto function =
        state.script("return function() error('failure') end", "safe_function")
            .get<lunaris::Function>(0);

    auto result = function.safeCall();

    ASSERT_FALSE(result.has_value());
    EXPECT_EQ(result.error().kind(), ErrorKind::runtime);
    EXPECT_EQ(result.error().chunkName(), "safe_function");
    EXPECT_FALSE(result.error().traceback().empty());
}

TEST(FunctionTest, SafeCallReturnsResultsOnSuccess) {
    State state;
    auto function =
        state.script("return function(value) return value end")
            .get<lunaris::Function>(0);

    auto result = function.safeCall("hello");

    ASSERT_TRUE(result.has_value());
    ASSERT_EQ(result->size(), 1U);
    EXPECT_EQ(result->get<std::string>(0), "hello");
}

TEST(FunctionTest, RejectsOutOfRangeIntegerArguments) {
    State state;
    auto function =
        state.script("return function(value) return value end")
            .get<lunaris::Function>(0);

    try {
        (void)function.call(std::numeric_limits<std::uint64_t>::max());
        FAIL() << "Function::call() accepted an inexact integer";
    } catch (const Error &error) {
        EXPECT_EQ(error.kind(), ErrorKind::range);
    }
}

TEST(FunctionTest, ClosedStateAndMovedFromHandlesAreReported) {
    auto closed = [] {
        State state;
        return state.script("return function() end").get<lunaris::Function>(0);
    }();
    EXPECT_THROW((void)closed.call(), Error);
    const char *nullString = nullptr;
    try {
        (void)closed.call(nullString);
        FAIL() << "Function::call() did not report the closed State first";
    } catch (const Error &error) {
        EXPECT_EQ(error.kind(), ErrorKind::state);
    }
    const auto closedCall = closed.safeCall(nullString);
    ASSERT_FALSE(closedCall.has_value());
    EXPECT_EQ(closedCall.error().kind(), ErrorKind::state);

    State state;
    auto first =
        state.script("return function() return 1 end")
            .get<lunaris::Function>(0);
    auto second = std::move(first);

    // NOLINTBEGIN(bugprone-use-after-move): moved-from handles are invalid by contract.
    EXPECT_THROW((void)first.call(), Error);
    // NOLINTEND(bugprone-use-after-move)
    EXPECT_EQ(second.call().get<int>(0), 1);
}

TEST(FunctionTest, NullStringArgumentIsRejected) {
    State state;
    auto function =
        state.script("return function() end").get<lunaris::Function>(0);
    const char *nullString = nullptr;

    try {
        (void)function.call(nullString);
        FAIL() << "Function::call() accepted a null C string";
    } catch (const Error &error) {
        EXPECT_EQ(error.kind(), ErrorKind::type);
    }
}
