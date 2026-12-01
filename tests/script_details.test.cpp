#include <gtest/gtest.h>
#include <lunaris/error.h>
#include <lunaris/state.h>

#include <lua.h>

#include <cstdint>
#include <optional>
#include <stdexcept>
#include <string>
#include <utility>

// Tests for the details of State::script() and State::safeScript(): which
// values come back, what the errors contain and what the State looks like
// afterwards. The basic cases are in script.test.cpp.

namespace {
using lunaris::Error;
using lunaris::ErrorKind;
using lunaris::Library;
using lunaris::ScriptResult;
using lunaris::State;
using lunaris::Type;

// The Error a script raises, or an empty optional if it ran without an error.
std::optional<Error> errorOf(State &state, const std::string &source,
                             const std::string &chunkName = "chunk") {
    try {
        (void)state.script(source, chunkName);
    } catch (const Error &error) {
        return error;
    }
    return std::nullopt;
}

// A State with the libraries that most scripts need.
State stateWithBase() {
    State state;
    state.openLibraries(Library::base);
    return state;
}
} // namespace

// --- Returned values
// ----------------------------------------------------------

TEST(ScriptDetailsTest, ScriptWithoutReturnReturnsNothing) {
    State state;

    const ScriptResult result = state.script("local x = 1");

    EXPECT_EQ(result.size(), 0U);
}

TEST(ScriptDetailsTest, EmptySourceIsAValidScript) {
    State state;

    const ScriptResult result = state.script("");

    EXPECT_EQ(result.size(), 0U);
}

TEST(ScriptDetailsTest, NilValuesAreReturnedLikeAnyOtherValue) {
    State state;

    const ScriptResult result = state.script("return nil, 1, nil");

    ASSERT_EQ(result.size(), 3U);
    EXPECT_EQ(result.type(0), Type::nil);
    EXPECT_EQ(result.type(1), Type::number);
    EXPECT_EQ(result.type(2), Type::nil);
}

TEST(ScriptDetailsTest, ManyReturnValuesAreAllKept) {
    State state;
    std::string source = "return ";
    for (int i = 0; i < 199; ++i) {
        source += "1,";
    }
    source += "'last'";

    const ScriptResult result = state.script(source);

    ASSERT_EQ(result.size(), 200U);
    EXPECT_EQ(result.type(0), Type::number);
    EXPECT_EQ(result.type(199), Type::string);
}

// --- The State between scripts
// -------------------------------------------------

TEST(ScriptDetailsTest, GlobalsSurviveBetweenScripts) {
    State state;
    (void)state.script("counter = 41");

    const ScriptResult result =
        state.script("counter = counter + 1\nreturn counter");

    ASSERT_EQ(result.size(), 1U);
    EXPECT_EQ(result.type(0), Type::number);
}

TEST(ScriptDetailsTest, StackIsUnchangedAfterASuccessfulScript) {
    State state;
    lua_pushnumber(state.luaState(), 7.0);

    {
        const ScriptResult result = state.script("return 1, 2, 3");
        EXPECT_EQ(lua_gettop(state.luaState()), 1);
    }

    EXPECT_EQ(lua_gettop(state.luaState()), 1);
    EXPECT_EQ(lua_tonumber(state.luaState(), 1), 7.0);
}

TEST(ScriptDetailsTest, StackIsUnchangedAfterACompileError) {
    State state;
    lua_pushnumber(state.luaState(), 7.0);

    EXPECT_TRUE(errorOf(state, "x = = 1").has_value());

    EXPECT_EQ(lua_gettop(state.luaState()), 1);
}

TEST(ScriptDetailsTest, StackIsUnchangedAfterARuntimeError) {
    State state = stateWithBase();
    lua_pushnumber(state.luaState(), 7.0);

    EXPECT_TRUE(errorOf(state, "error('boom')").has_value());

    EXPECT_EQ(lua_gettop(state.luaState()), 1);
}

TEST(ScriptDetailsTest, StateIsUsableAfterErrors) {
    State state = stateWithBase();

    EXPECT_TRUE(errorOf(state, "x = = 1").has_value());
    EXPECT_TRUE(errorOf(state, "error('boom')").has_value());
    const ScriptResult result = state.script("return 'still works'");

    ASSERT_EQ(result.size(), 1U);
    EXPECT_EQ(result.type(0), Type::string);
}

// Results hold registry references. They must be given back, otherwise the
// registry grows with every script.
TEST(ScriptDetailsTest, ResultsDoNotLeakRegistryEntries) {
    State state;
    lua_State *luaState = state.luaState();
    (void)state.script("return {}");
    const int before = lua_objlen(luaState, LUA_REGISTRYINDEX);

    for (int i = 0; i < 1000; ++i) {
        const ScriptResult result = state.script("return {}, {}, {}");
        ASSERT_EQ(result.size(), 3U);
    }

    EXPECT_LE(lua_objlen(luaState, LUA_REGISTRYINDEX), before + 8);
}

// --- Compile errors
// --------------------------------------------------------------

TEST(ScriptDetailsTest, CompileErrorNamesTheLineOfTheMistake) {
    State state;

    const std::optional<Error> error =
        errorOf(state, "x = 1\ny = 2\nz = = 3", "mychunk");

    ASSERT_TRUE(error.has_value());
    EXPECT_EQ(error->kind(), ErrorKind::compile);
    EXPECT_EQ(error->chunkName(), "mychunk");
    ASSERT_TRUE(error->lineNumber().has_value());
    EXPECT_EQ(*error->lineNumber(), 3U);
    EXPECT_TRUE(error->traceback().empty());
    EXPECT_EQ(std::string(error->what()).rfind("mychunk:3:", 0), 0U);
}

TEST(ScriptDetailsTest, ChunkNameMayContainAColon) {
    State state;

    const std::optional<Error> error = errorOf(state, "x = = 1", "a:b");

    ASSERT_TRUE(error.has_value());
    EXPECT_EQ(error->chunkName(), "a:b");
    ASSERT_TRUE(error->lineNumber().has_value());
    EXPECT_EQ(*error->lineNumber(), 1U);
    EXPECT_EQ(std::string(error->what()).rfind("a:b:1:", 0), 0U);
}

// Luau shortens very long chunk names in its messages. The line is still found
// and the Error keeps the full name.
TEST(ScriptDetailsTest, VeryLongChunkNameStillGivesTheLine) {
    State state;
    const std::string name(300, 'n');

    const std::optional<Error> error = errorOf(state, "x = = 1", name);

    ASSERT_TRUE(error.has_value());
    EXPECT_EQ(error->chunkName(), name);
    ASSERT_TRUE(error->lineNumber().has_value());
    EXPECT_EQ(*error->lineNumber(), 1U);
}

// --- Runtime errors
// ---------------------------------------------------------------

TEST(ScriptDetailsTest, RuntimeErrorNamesTheFunctionThatRaisedIt) {
    State state = stateWithBase();
    const std::string source = "local function a() error('deep') end\n"
                               "local function b() a() end\n"
                               "b()";

    const std::optional<Error> error = errorOf(state, source, "nested");

    ASSERT_TRUE(error.has_value());
    EXPECT_EQ(error->kind(), ErrorKind::runtime);
    EXPECT_STREQ(error->what(), "nested:1: deep");
    EXPECT_EQ(error->chunkName(), "nested");
    ASSERT_TRUE(error->lineNumber().has_value());
    EXPECT_EQ(*error->lineNumber(), 1U);
}

TEST(ScriptDetailsTest, TracebackListsTheCallersAndNoLunarisInternals) {
    State state = stateWithBase();
    const std::string source = "local function a() error('deep') end\n"
                               "local function b() a() end\n"
                               "b()";

    const std::optional<Error> error = errorOf(state, source, "nested");

    ASSERT_TRUE(error.has_value());
    const std::string &traceback = error->traceback();
    const std::size_t inA = traceback.find("nested:1 function a");
    const std::size_t inB = traceback.find("nested:2 function b");
    const std::size_t inMain = traceback.find("nested:3");
    ASSERT_NE(inA, std::string::npos) << traceback;
    ASSERT_NE(inB, std::string::npos) << traceback;
    ASSERT_NE(inMain, std::string::npos) << traceback;
    EXPECT_LT(inA, inB);
    EXPECT_LT(inB, inMain);
    // It starts at the script, not at the C function error() or at Lunaris.
    EXPECT_EQ(traceback.rfind("nested:", 0), 0U) << traceback;
    EXPECT_EQ(traceback.find("[C]"), std::string::npos) << traceback;
}

TEST(ScriptDetailsTest, ErrorRaisedByTheVirtualMachineHasAPosition) {
    State state;

    const std::optional<Error> error =
        errorOf(state, "local t = nil\nreturn t.x", "vm");

    ASSERT_TRUE(error.has_value());
    EXPECT_EQ(error->kind(), ErrorKind::runtime);
    EXPECT_NE(std::string(error->what()).find("attempt to index nil"),
              std::string::npos);
    EXPECT_EQ(error->chunkName(), "vm");
    ASSERT_TRUE(error->lineNumber().has_value());
    EXPECT_EQ(*error->lineNumber(), 2U);
}

TEST(ScriptDetailsTest, ErrorLevelZeroLeavesTheMessageAlone) {
    State state = stateWithBase();

    const std::optional<Error> error = errorOf(state, "error('plain', 0)");

    ASSERT_TRUE(error.has_value());
    EXPECT_STREQ(error->what(), "plain");
}

TEST(ScriptDetailsTest, ErrorValuesThatAreNotStringsBecomeText) {
    State state = stateWithBase();

    const auto messageOf = [&state](const char *source) {
        const std::optional<Error> error = errorOf(state, source);
        return error.has_value() ? std::string(error->what())
                                 : std::string("<no error>");
    };

    EXPECT_EQ(messageOf("error({code = 1})"), "error object of type table");
    EXPECT_EQ(messageOf("error(nil)"), "error object of type nil");
    EXPECT_EQ(messageOf("error(print)"), "error object of type function");
    // A number is converted to text. Like a string it gets the position
    // in front of it, unless the level is 0.
    EXPECT_EQ(messageOf("error(42)"), "chunk:1: 42");
    EXPECT_EQ(messageOf("error(42, 0)"), "42");
    EXPECT_EQ(messageOf("error(true)"), "true");
    EXPECT_EQ(messageOf("error(false)"), "false");
}

TEST(ScriptDetailsTest, ErrorCaughtInsideTheScriptIsNotAnErrorOfTheCall) {
    State state = stateWithBase();

    const ScriptResult result = state.script("return pcall(error, 'inner')");

    ASSERT_EQ(result.size(), 2U);
    EXPECT_EQ(result.type(0), Type::boolean);
    EXPECT_EQ(result.type(1), Type::string);
}

TEST(ScriptDetailsTest, StackOverflowIsARuntimeErrorAndTheStateSurvives) {
    State state;

    const std::optional<Error> error =
        errorOf(state, "local function f() return f() + 1 end\nreturn f()");

    ASSERT_TRUE(error.has_value());
    EXPECT_EQ(error->kind(), ErrorKind::runtime);
    EXPECT_NE(std::string(error->what()).find("stack overflow"),
              std::string::npos);
    const ScriptResult result = state.script("return 1");
    EXPECT_EQ(result.size(), 1U);
}

// --- safeScript reports the same errors
// -------------------------------------------

TEST(ScriptDetailsTest, SafeScriptReportsTheSameCompileErrorAsScript) {
    State state;
    const std::optional<Error> thrown = errorOf(state, "x = = 1", "same");

    const std::expected<ScriptResult, Error> result =
        state.safeScript("x = = 1", "same");

    ASSERT_TRUE(thrown.has_value());
    ASSERT_FALSE(result.has_value());
    EXPECT_EQ(result.error().kind(), thrown->kind());
    EXPECT_STREQ(result.error().what(), thrown->what());
    EXPECT_EQ(result.error().chunkName(), thrown->chunkName());
    EXPECT_EQ(result.error().lineNumber(), thrown->lineNumber());
}

TEST(ScriptDetailsTest, SafeScriptReportsTheSameRuntimeErrorAsScript) {
    State state = stateWithBase();
    const std::string source = "local function f() error('x') end\nf()";
    const std::optional<Error> thrown = errorOf(state, source, "same");

    const std::expected<ScriptResult, Error> result =
        state.safeScript(source, "same");

    ASSERT_TRUE(thrown.has_value());
    ASSERT_FALSE(result.has_value());
    EXPECT_EQ(result.error().kind(), ErrorKind::runtime);
    EXPECT_STREQ(result.error().what(), thrown->what());
    EXPECT_EQ(result.error().traceback(), thrown->traceback());
    EXPECT_EQ(result.error().lineNumber(), thrown->lineNumber());
}

// --- Misuse
// ---------------------------------------------------------------------------

TEST(ScriptDetailsTest, ChunkNameWithANulByteIsRejected) {
    State state;

    EXPECT_THROW((void)state.script("return 1", std::string("na\0me", 5)),
                 std::invalid_argument);
    EXPECT_EQ(lua_gettop(state.luaState()), 0);
}

TEST(ScriptDetailsTest, ScriptOnAMovedFromStateReportsAClosedState) {
    State source;
    const State target(std::move(source));

    try {
        (void)source.script("return 1"); // NOLINT(bugprone-use-after-move)
        FAIL() << "script() did not throw";
    } catch (const Error &error) {
        EXPECT_EQ(error.kind(), ErrorKind::state);
    }
}

TEST(ScriptDetailsTest, SafeScriptOnAMovedFromStateReportsAClosedState) {
    State source;
    const State target(std::move(source));

    const std::expected<ScriptResult, Error> result =
        source.safeScript("return 1"); // NOLINT(bugprone-use-after-move)

    ASSERT_FALSE(result.has_value());
    EXPECT_EQ(result.error().kind(), ErrorKind::state);
}
