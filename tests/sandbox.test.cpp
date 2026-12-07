#include <gtest/gtest.h>
#include <lunaris/state.h>

#include <chrono>
#include <cstddef>
#include <stdexcept>

namespace {
using lunaris::Error;
using lunaris::ErrorKind;
using lunaris::SandboxOptions;
using lunaris::State;
using lunaris::Type;
using namespace std::chrono_literals;

SandboxOptions sandboxOptions(std::chrono::milliseconds cpuTimeLimit = 100ms,
                              std::size_t memoryLimitBytes = 2'000'000'000) {
    return {.cpuTimeLimit = cpuTimeLimit,
            .stateOptions = {.memoryLimitBytes = memoryLimitBytes}};
}
} // namespace

TEST(SandboxTest, UsesSeparateEnvironmentsWithinOneState) {
    State state(sandboxOptions());

    const auto first = state.script("answer = 42; return answer");
    const auto second = state.script("return answer");

    ASSERT_EQ(first.size(), 1U);
    EXPECT_EQ(first.get<int>(0), 42);
    ASSERT_EQ(second.size(), 1U);
    EXPECT_EQ(second.type(0), Type::nil);
}

TEST(SandboxTest, ProtectsLibrariesAndAllowsHostFunctions) {
    State state(sandboxOptions());
    state.setFunction("hostValue", [] { return 73; });

    const auto result = state.script(
        "local ok = pcall(function() math.pi = 0 end); "
        "return ok, math.pi, os == nil, debug == nil, hostValue()");

    ASSERT_EQ(result.size(), 5U);
    EXPECT_FALSE(result.get<bool>(0));
    EXPECT_NE(result.get<double>(1), 0.0);
    EXPECT_TRUE(result.get<bool>(2));
    EXPECT_TRUE(result.get<bool>(3));
    EXPECT_EQ(result.get<int>(4), 73);
}

TEST(SandboxTest, RejectsLibraryChangesAfterConstruction) {
    State state(sandboxOptions());

    EXPECT_THROW(state.openLibraries(lunaris::Library::base),
                 std::invalid_argument);
    EXPECT_THROW(state.openAllLibraries(), std::invalid_argument);
}

TEST(SandboxTest, RejectsInvalidLimits) {
    EXPECT_THROW(
        State(sandboxOptions(std::chrono::milliseconds::zero())),
        std::invalid_argument);
    EXPECT_THROW(State(sandboxOptions(100ms, 0)), std::invalid_argument);
}

TEST(SandboxTest, ReportsMemoryErrorWhenStateCannotFitLimit) {
    try {
        State state(sandboxOptions(100ms, 1));
        FAIL() << "State construction did not report its memory limit";
    } catch (const Error &error) {
        EXPECT_EQ(error.kind(), ErrorKind::memory);
    }
}

TEST(SandboxTest, StopsEndlessScriptsWithTimeoutError) {
    State state(sandboxOptions(10ms));

    const auto result =
        state.safeScript("pcall(function() while true do end end)");

    ASSERT_FALSE(result.has_value());
    EXPECT_EQ(result.error().kind(), ErrorKind::timeout);
}

TEST(SandboxTest, CoroutinesShareTheirScriptsSandboxEnvironment) {
    State state(sandboxOptions());
    const auto result = state.script(
        "local thread = coroutine.create(function() "
        "coroutineValue = 11; return coroutineValue end); "
        "local ok, value = coroutine.resume(thread); "
        "return ok, value, coroutineValue");

    ASSERT_EQ(result.size(), 3U);
    EXPECT_TRUE(result.get<bool>(0));
    EXPECT_EQ(result.get<int>(1), 11);
    EXPECT_EQ(result.get<int>(2), 11);
}

TEST(SandboxTest, EnforcesMemoryLimit) {
    State state(sandboxOptions(1s, 4'000'000));

    const auto result =
        state.safeScript("local value = buffer.create(8000000); return value");

    ASSERT_FALSE(result.has_value());
    EXPECT_EQ(result.error().kind(), ErrorKind::memory);
}

TEST(SandboxTest, AppliesTimeoutToFunctionCalls) {
    State state(sandboxOptions(10ms));
    const auto result =
        state.script("return function() while true do end end");
    const auto function = result.get<lunaris::Function>(0);

    const auto call = function.safeCall();

    ASSERT_FALSE(call.has_value());
    EXPECT_EQ(call.error().kind(), ErrorKind::timeout);
}

TEST(SandboxTest, AppliesTimeoutToCoroutineResume) {
    State state(sandboxOptions(10ms));
    const auto result =
        state.script("return function() while true do end end");
    const auto function = result.get<lunaris::Function>(0);
    auto coroutine = state.createCoroutine(function);

    try {
        (void)coroutine.resume();
        FAIL() << "Coroutine::resume() did not report its timeout";
    } catch (const Error &error) {
        EXPECT_EQ(error.kind(), ErrorKind::timeout);
    }
}

TEST(SandboxTest, AppliesTimeoutToTableMetamethods) {
    State state(sandboxOptions(10ms));
    const auto result = state.script(
        "local value = setmetatable({}, {"
        "__index = function() while true do end end"
        "}); return value");
    const auto table = result.get<lunaris::Table>(0);

    try {
        (void)table["missing"].get<int>();
        FAIL() << "TableField::get() did not report its timeout";
    } catch (const Error &error) {
        EXPECT_EQ(error.kind(), ErrorKind::timeout);
    }
}
