#include <gtest/gtest.h>
#include <lunaris/error.h>
#include <lunaris/state.h>

#include <algorithm>
#include <cstddef>
#include <optional>
#include <string>
#include <string_view>

// The traceback of an Error is limited, so that a script that recurses without
// end does not make Lunaris build a huge string while it is short of memory.
//
// Contract checked here: a short traceback is complete and has no marker. A
// traceback with more than 21 levels keeps the first 10 and the last 10 levels
// and has one line with "..." in between.

namespace {
using lunaris::Error;
using lunaris::ErrorKind;
using lunaris::State;

std::optional<Error> errorOf(State &state, const std::string &source,
                             const std::string &chunkName = "chunk") {
    try {
        (void)state.script(source, chunkName);
    } catch (const Error &error) {
        return error;
    }
    return std::nullopt;
}

std::size_t lineCount(const std::string &text) {
    return static_cast<std::size_t>(std::count(text.begin(), text.end(), '\n'));
}

// A script that calls itself 'depth' levels deep and then raises an error.
std::string recursion(int depth) {
    return "local function f(n)\n"
           "  if n == 0 then error('bottom') end\n"
           "  local r = f(n - 1)\n"
           "  return r\n"
           "end\n"
           "f(" +
           std::to_string(depth) + ")";
}

constexpr std::string_view marker = "...";
} // namespace

TEST(ScriptTracebackTest, ShortTracebackIsCompleteAndHasNoMarker) {
    State state;
    state.openAllLibraries();

    const std::optional<Error> error = errorOf(state, recursion(5));

    ASSERT_TRUE(error.has_value());
    EXPECT_EQ(error->traceback().find(marker), std::string::npos)
        << error->traceback();
    // f() five times, plus the call of f(5) from the script itself.
    EXPECT_GE(lineCount(error->traceback()), 6U);
}

TEST(ScriptTracebackTest, TracebackAtTheLimitIsStillComplete) {
    State state;
    state.openAllLibraries();

    // recursion(19) calls f 20 times (n = 19 down to 0) and the script itself
    // is one more level: 21 levels, the most that is kept completely.
    const std::optional<Error> error = errorOf(state, recursion(19));

    ASSERT_TRUE(error.has_value());
    EXPECT_EQ(error->traceback().find(marker), std::string::npos)
        << error->traceback();
    EXPECT_EQ(lineCount(error->traceback()), 21U) << error->traceback();
}

TEST(ScriptTracebackTest, TracebackOneLevelOverTheLimitIsShortened) {
    State state;
    state.openAllLibraries();

    // recursion(20) has 22 levels: the first 10, the marker, the last 10.
    const std::optional<Error> error = errorOf(state, recursion(20));

    ASSERT_TRUE(error.has_value());
    EXPECT_NE(error->traceback().find(marker), std::string::npos)
        << error->traceback();
    EXPECT_EQ(lineCount(error->traceback()), 21U) << error->traceback();
}

TEST(ScriptTracebackTest, DeepTracebackIsShortenedWithAMarker) {
    State state;
    state.openAllLibraries();

    const std::optional<Error> error = errorOf(state, recursion(500));

    ASSERT_TRUE(error.has_value());
    const std::string &traceback = error->traceback();
    EXPECT_NE(traceback.find(marker), std::string::npos) << traceback;
    // 10 levels, the marker line and 10 levels. A little room for the format.
    EXPECT_LE(lineCount(traceback), 24U) << traceback;
    EXPECT_LT(traceback.size(), 4096U);
}

TEST(ScriptTracebackTest, ShortenedTracebackKeepsBothEnds) {
    State state;
    state.openAllLibraries();

    const std::optional<Error> error = errorOf(state, recursion(500));

    ASSERT_TRUE(error.has_value());
    const std::string &traceback = error->traceback();
    // The innermost level (the function that raised the error) comes first.
    EXPECT_EQ(traceback.rfind("chunk:2", 0), 0U) << traceback;
    // The outermost level (the script itself, which calls f(500) in line 6)
    // comes last.
    const std::size_t lastCall = traceback.rfind("chunk:6");
    EXPECT_NE(lastCall, std::string::npos) << traceback;
    EXPECT_GT(lastCall, traceback.find(marker)) << traceback;
}

// Without any limit this traceback has about 100000 lines, which is the case
// the limit is for.
TEST(ScriptTracebackTest, StackOverflowGivesAShortTraceback) {
    State state;

    const std::optional<Error> error =
        errorOf(state, "local function f() return f() + 1 end\nreturn f()");

    ASSERT_TRUE(error.has_value());
    EXPECT_EQ(error->kind(), ErrorKind::runtime);
    EXPECT_LE(lineCount(error->traceback()), 24U);
    EXPECT_LT(error->traceback().size(), 4096U);
    EXPECT_NE(error->traceback().find(marker), std::string::npos);
}
