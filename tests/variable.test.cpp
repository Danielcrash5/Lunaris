#include <gtest/gtest.h>
#include <lunaris/buffer.h>
#include <lunaris/error.h>
#include <lunaris/state.h>
#include <lunaris/variable.h>

#include <algorithm>
#include <array>
#include <cmath>
#include <cstddef>
#include <cstdint>
#include <cstdio>
#include <limits>
#include <string>
#include <string_view>
#include <type_traits>
#include <utility>
#include <vector>

// Tests for Variable and State::operator[]: reading and writing globals, the
// Errors they report, and the lifetime rules. The conversion rules of get<T>()
// are the same as for ScriptResult, see script_get.test.cpp, so the cases here
// check that Variable applies them too.

namespace {
using lunaris::Buffer;
using lunaris::Error;
using lunaris::ErrorKind;
using lunaris::Library;
using lunaris::State;
using lunaris::Type;
using lunaris::Variable;

// 2^53 - 1, the largest integer every get<integer>() and set accepts.
constexpr long long maxSafe = 9007199254740991LL;

// Runs fn and checks that it throws an Error of the given kind.
template <typename Fn> void expectError(Fn &&fn, ErrorKind kind) {
    try {
        fn();
        ADD_FAILURE() << "no Error was thrown";
    } catch (const Error &error) {
        EXPECT_EQ(error.kind(), kind) << error.what();
        EXPECT_FALSE(std::string_view(error.what()).empty());
    }
}

template <typename T>
void expectGetError(State &state, const char *name, ErrorKind kind) {
    SCOPED_TRACE(name);
    expectError([&] { (void)state[name].get<T>(); }, kind);
}

// A decimal number that Luau reads back as exactly this double.
std::string literal(double value) {
    std::array<char, 64> text{};
    (void)std::snprintf(text.data(), text.size(), "%.17g", value);
    return text.data();
}

constexpr bool isNan(double value) {
    return value != value;
}

// Runs "return <expression>" and returns its first value as a double.
double evaluate(State &state, const std::string &expression) {
    return state.script("return " + expression).get<double>(0);
}
} // namespace

// --- Reading: type() ---------------------------------------------------------

TEST(VariableTest, AGlobalThatIsNotSetHasTypeNil) {
    State state;

    EXPECT_EQ(state["missing"].type(), Type::nil);
}

TEST(VariableTest, TypeFollowsTheValueOfTheGlobal) {
    State state;
    state.openLibraries(Library::buffer);
    (void)state.script("n = 1 s = 'a' b = true t = {} f = function() end "
                       "u = buffer.create(1)");

    EXPECT_EQ(state["n"].type(), Type::number);
    EXPECT_EQ(state["s"].type(), Type::string);
    EXPECT_EQ(state["b"].type(), Type::boolean);
    EXPECT_EQ(state["t"].type(), Type::table);
    EXPECT_EQ(state["f"].type(), Type::function);
    EXPECT_EQ(state["u"].type(), Type::buffer);
}

TEST(VariableTest, AVariableLooksTheValueUpEveryTime) {
    State state;
    const Variable variable = state["x"];

    EXPECT_EQ(variable.type(), Type::nil);
    (void)state.script("x = 1");
    EXPECT_EQ(variable.type(), Type::number);
    EXPECT_EQ(variable.get<int>(), 1);
    (void)state.script("x = 'text'");
    EXPECT_EQ(variable.type(), Type::string);
    EXPECT_EQ(variable.get<std::string>(), "text");
    (void)state.script("x = nil");
    EXPECT_EQ(variable.type(), Type::nil);
}

// --- Reading: get<T>() -------------------------------------------------------

TEST(VariableTest, ReadsEveryKindOfValue) {
    State state;
    state.openLibraries(Library::buffer);
    (void)state.script("b = true n = 42 d = 0.25 s = 'text' "
                       "u = buffer.create(2) buffer.writeu8(u, 1, 7)");

    EXPECT_TRUE(state["b"].get<bool>());
    EXPECT_EQ(state["n"].get<int>(), 42);
    EXPECT_EQ(state["n"].get<std::uint8_t>(), 42U);
    EXPECT_EQ(state["d"].get<double>(), 0.25);
    EXPECT_EQ(state["d"].get<float>(), 0.25F);
    EXPECT_EQ(state["s"].get<std::string>(), "text");
    const auto bytes = state["u"].get<Buffer>();
    ASSERT_EQ(bytes.size(), 2U);
    EXPECT_EQ(bytes.span()[0], std::byte{0});
    EXPECT_EQ(bytes.span()[1], std::byte{7});
}

TEST(VariableTest, GetReadsBuffersOfEverySmallSize) {
    State state;
    state.openLibraries(Library::buffer);
    (void)state.script("zero = buffer.create(0) "
                       "one = buffer.create(1) buffer.writeu8(one, 0, 200)");

    EXPECT_EQ(state["zero"].get<Buffer>().size(), 0U);
    const auto one = state["one"].get<Buffer>();
    ASSERT_EQ(one.size(), 1U);
    EXPECT_EQ(one.span()[0], std::byte{200});
}

TEST(VariableTest, GetOnAGlobalThatIsNotSetIsATypeErrorForEveryType) {
    State state;

    expectGetError<bool>(state, "missing", ErrorKind::type);
    expectGetError<double>(state, "missing", ErrorKind::type);
    expectGetError<float>(state, "missing", ErrorKind::type);
    expectGetError<int>(state, "missing", ErrorKind::type);
    expectGetError<std::uint64_t>(state, "missing", ErrorKind::type);
    expectGetError<std::string>(state, "missing", ErrorKind::type);
    expectGetError<Buffer>(state, "missing", ErrorKind::type);
}

TEST(VariableTest, TypeErrorMessageNamesExpectedAndActualType) {
    State state;
    (void)state.script("s = 'text'");

    try {
        (void)state["s"].get<double>();
        FAIL() << "no Error was thrown";
    } catch (const Error &error) {
        const std::string message = error.what();
        EXPECT_NE(message.find("number"), std::string::npos) << message;
        EXPECT_NE(message.find("string"), std::string::npos) << message;
    }
    try {
        (void)state["missing"].get<double>();
        FAIL() << "no Error was thrown";
    } catch (const Error &error) {
        EXPECT_NE(std::string(error.what()).find("nil"), std::string::npos)
            << error.what();
    }
}

TEST(VariableTest, GetDoesNotConvertBetweenLuauTypes) {
    State state;
    (void)state.script("numeric = '10' zero = 0 one = 1 num = 5 empty = ''");

    expectGetError<double>(state, "numeric", ErrorKind::type);
    expectGetError<int>(state, "numeric", ErrorKind::type);
    expectGetError<float>(state, "numeric", ErrorKind::type);
    expectGetError<bool>(state, "zero", ErrorKind::type);
    expectGetError<bool>(state, "one", ErrorKind::type);
    expectGetError<bool>(state, "empty", ErrorKind::type);
    expectGetError<std::string>(state, "num", ErrorKind::type);

    // A failed get must not change the value inside the State.
    EXPECT_EQ(state["num"].type(), Type::number);
    EXPECT_EQ(state["numeric"].type(), Type::string);
}

TEST(VariableTest, GetKeepsEmbeddedNulBytesOfAString) {
    State state;
    (void)state.script("s = 'a\\0b'");

    EXPECT_EQ(state["s"].get<std::string>(), std::string("a\0b", 3));
}

TEST(VariableTest, GetPassesSpecialDoublesThrough) {
    State state;
    (void)state.script("inf = 1/0 ninf = -1/0 nan = 0/0 nz = -0.0");

    EXPECT_EQ(state["inf"].get<double>(),
              std::numeric_limits<double>::infinity());
    EXPECT_EQ(state["ninf"].get<double>(),
              -std::numeric_limits<double>::infinity());
    EXPECT_TRUE(isNan(state["nan"].get<double>()));
    EXPECT_TRUE(std::signbit(state["nz"].get<double>()));
    EXPECT_EQ(state["inf"].get<float>(),
              std::numeric_limits<float>::infinity());
    EXPECT_EQ(state["nz"].get<int>(), 0);
}

TEST(VariableTest, GetFloatRejectsFiniteValuesBeyondFloatRange) {
    State state;
    (void)state.script("big = 1e300 nbig = -1e300 small = 1e-300");

    expectGetError<float>(state, "big", ErrorKind::range);
    expectGetError<float>(state, "nbig", ErrorKind::range);
    EXPECT_EQ(state["small"].get<float>(), 0.0F);
}

TEST(VariableTest, GetIntegerRejectsFractionsAndNonFiniteNumbers) {
    State state;
    (void)state.script("frac = 1.5 neg = -0.5 inf = 1/0 ninf = -1/0 nan = 0/0");

    for (const char *name : {"frac", "neg", "inf", "ninf", "nan"}) {
        expectGetError<int>(state, name, ErrorKind::type);
        expectGetError<std::uint64_t>(state, name, ErrorKind::type);
    }
}

TEST(VariableTest, GetIntegerChecksTheRangeOfTheType) {
    State state;
    (void)state.script("a = 127 b = 128 c = -128 d = -129 e = 255 f = 256 "
                       "g = -1");

    EXPECT_EQ(state["a"].get<std::int8_t>(), 127);
    expectGetError<std::int8_t>(state, "b", ErrorKind::range);
    EXPECT_EQ(state["c"].get<std::int8_t>(), -128);
    expectGetError<std::int8_t>(state, "d", ErrorKind::range);
    EXPECT_EQ(state["e"].get<std::uint8_t>(), 255U);
    expectGetError<std::uint8_t>(state, "f", ErrorKind::range);
    expectGetError<std::uint32_t>(state, "g", ErrorKind::range);
}

TEST(VariableTest, GetSixtyFourBitIntegersStopAtTwoToThe53MinusOne) {
    State state;
    (void)state.script("a = 9007199254740991 b = 9007199254740992 "
                       "c = -9007199254740991 d = -9007199254740992 "
                       "e = 18446744073709551615");

    EXPECT_EQ(state["a"].get<std::int64_t>(), maxSafe);
    expectGetError<std::int64_t>(state, "b", ErrorKind::range);
    EXPECT_EQ(state["c"].get<std::int64_t>(), -maxSafe);
    expectGetError<std::int64_t>(state, "d", ErrorKind::range);
    EXPECT_EQ(state["a"].get<std::uint64_t>(),
              static_cast<std::uint64_t>(maxSafe));
    expectGetError<std::uint64_t>(state, "e", ErrorKind::range);
}

// --- Writing -----------------------------------------------------------------

TEST(VariableTest, SetCreatesAGlobalThatScriptsSee) {
    State state;

    state["x"] = 5;

    EXPECT_EQ(state["x"].type(), Type::number);
    EXPECT_EQ(evaluate(state, "x + 1"), 6.0);
}

TEST(VariableTest, SetOverwritesAndMayChangeTheType) {
    State state;
    state["x"] = 1;
    state["x"] = "now a string";

    EXPECT_EQ(state["x"].type(), Type::string);
    EXPECT_EQ(state["x"].get<std::string>(), "now a string");
}

TEST(VariableTest, SetTouchesOnlyTheNamedGlobal) {
    State state;
    state["a"] = 1;
    state["b"] = 2;
    state["a"] = 3;

    EXPECT_EQ(state["a"].get<int>(), 3);
    EXPECT_EQ(state["b"].get<int>(), 2);
    EXPECT_EQ(state["c"].type(), Type::nil);
}

TEST(VariableTest, SetBool) {
    State state;
    state["t"] = true;
    state["f"] = false;

    EXPECT_TRUE(state["t"].get<bool>());
    EXPECT_FALSE(state["f"].get<bool>());
    EXPECT_EQ(state["t"].type(), Type::boolean);
}

TEST(VariableTest, SetADoublePassesSpecialValuesThrough) {
    State state;
    state["inf"] = std::numeric_limits<double>::infinity();
    state["ninf"] = -std::numeric_limits<double>::infinity();
    state["nan"] = std::numeric_limits<double>::quiet_NaN();
    state["nz"] = -0.0;
    state["pi"] = 1.2345678901234567;

    EXPECT_EQ(state["inf"].get<double>(),
              std::numeric_limits<double>::infinity());
    EXPECT_EQ(state["ninf"].get<double>(),
              -std::numeric_limits<double>::infinity());
    EXPECT_TRUE(isNan(state["nan"].get<double>()));
    EXPECT_TRUE(std::signbit(state["nz"].get<double>()));
    EXPECT_EQ(state["pi"].get<double>(), 1.2345678901234567);
}

TEST(VariableTest, SetAFloatBecomesTheSameDouble) {
    State state;
    state["f"] = 0.1F;
    state["inf"] = std::numeric_limits<float>::infinity();
    state["nan"] = std::numeric_limits<float>::quiet_NaN();

    EXPECT_EQ(state["f"].get<double>(), static_cast<double>(0.1F));
    EXPECT_EQ(state["f"].get<float>(), 0.1F);
    EXPECT_EQ(state["inf"].get<double>(),
              std::numeric_limits<double>::infinity());
    EXPECT_TRUE(isNan(state["nan"].get<double>()));
}

TEST(VariableTest, SetAStringKeepsAllBytes) {
    State state;
    state["s"] = std::string("a\0b", 3);
    state["empty"] = std::string();

    EXPECT_EQ(state["s"].get<std::string>(), std::string("a\0b", 3));
    EXPECT_EQ(state["empty"].get<std::string>(), "");
    EXPECT_EQ(evaluate(state, "#s"), 3.0);
}

TEST(VariableTest, SetEveryKindOfStringArgument) {
    State state;
    const std::string owned = "owned";
    const std::string_view view = "view";
    const char *pointer = "pointer";
    std::array<char, 8> writable{'w', 'r', 'i', 't', 'e', '\0', 'x', 'x'};
    char *mutablePointer = writable.data();

    state["literal"] = "literal";
    state["owned"] = owned;
    state["view"] = view;
    state["pointer"] = pointer;
    state["mutable"] = mutablePointer;
    state["partial"] = std::string_view("abcdef", 3);

    EXPECT_EQ(state["literal"].get<std::string>(), "literal");
    EXPECT_EQ(state["owned"].get<std::string>(), "owned");
    EXPECT_EQ(state["view"].get<std::string>(), "view");
    EXPECT_EQ(state["pointer"].get<std::string>(), "pointer");
    EXPECT_EQ(state["mutable"].get<std::string>(), "write");
    EXPECT_EQ(state["partial"].get<std::string>(), "abc");
}

TEST(VariableTest, ALiteralBecomesAStringAndNotABool) {
    State state;
    state["x"] = "text";

    EXPECT_EQ(state["x"].type(), Type::string);
}

TEST(VariableTest, SetANullPointerIsATypeError) {
    State state;
    state["x"] = 1;
    const char *nothing = nullptr;
    char *mutableNothing = nullptr;

    expectError([&] { state["x"] = nothing; }, ErrorKind::type);
    expectError([&] { state["x"] = mutableNothing; }, ErrorKind::type);
    // The old value stays.
    EXPECT_EQ(state["x"].get<int>(), 1);
}

TEST(VariableTest, SetABufferCopiesTheBytes) {
    State state;
    state.openLibraries(Library::buffer);
    Buffer original(
        std::vector<std::byte>{std::byte{1}, std::byte{2}, std::byte{3}});

    state["b"] = original;

    EXPECT_EQ(state["b"].type(), Type::buffer);
    EXPECT_EQ(evaluate(state, "buffer.len(b)"), 3.0);
    EXPECT_EQ(evaluate(state, "buffer.readu8(b, 1)"), 2.0);

    // The Luau buffer is a copy: changing it must not change the C++ Buffer.
    (void)state.script("buffer.writeu8(b, 0, 99)");
    EXPECT_EQ(original.span()[0], std::byte{1});
    EXPECT_EQ(state["b"].get<Buffer>().span()[0], std::byte{99});
}

TEST(VariableTest, SetAnEmptyBuffer) {
    State state;
    state.openLibraries(Library::buffer);

    state["b"] = Buffer{};

    EXPECT_EQ(state["b"].type(), Type::buffer);
    EXPECT_EQ(state["b"].get<Buffer>().size(), 0U);
    EXPECT_EQ(evaluate(state, "buffer.len(b)"), 0.0);
}

// --- Writing integers --------------------------------------------------------

template <typename T> class VariableIntegerTest : public ::testing::Test {
  public:
    // The accepted range of T: its own range, narrowed to +-(2^53 - 1).
    static constexpr long long lowest() {
        if constexpr (std::is_unsigned_v<T>) {
            return 0;
        } else {
            return std::max<long long>(std::numeric_limits<T>::min(), -maxSafe);
        }
    }

    static constexpr long long highest() {
        return static_cast<long long>(std::min<unsigned long long>(
            std::numeric_limits<T>::max(),
            static_cast<unsigned long long>(maxSafe)));
    }
};

using IntegerTypes =
    ::testing::Types<signed char, unsigned char, short, unsigned short, int,
                     unsigned int, long, unsigned long, long long,
                     unsigned long long>;
TYPED_TEST_SUITE(VariableIntegerTest, IntegerTypes);

TYPED_TEST(VariableIntegerTest, SetAcceptsTheBoundariesOfItsRange) {
    using T = TypeParam;
    State state;

    state["low"] = static_cast<T>(TestFixture::lowest());
    state["high"] = static_cast<T>(TestFixture::highest());
    state["zero"] = static_cast<T>(0);

    EXPECT_EQ(state["low"].template get<double>(),
              static_cast<double>(TestFixture::lowest()));
    EXPECT_EQ(state["high"].template get<double>(),
              static_cast<double>(TestFixture::highest()));
    EXPECT_EQ(state["low"].template get<T>(),
              static_cast<T>(TestFixture::lowest()));
    EXPECT_EQ(state["high"].template get<T>(),
              static_cast<T>(TestFixture::highest()));
    EXPECT_EQ(state["zero"].template get<T>(), static_cast<T>(0));
}

TYPED_TEST(VariableIntegerTest, SetRejectsTheLimitsOfTypesWiderThan53Bits) {
    using T = TypeParam;
    if constexpr (sizeof(T) < 8) {
        GTEST_SKIP() << "every value of this type is in range";
    } else {
        State state;
        state["x"] = 1;

        expectError([&] { state["x"] = std::numeric_limits<T>::max(); },
                    ErrorKind::range);
        if constexpr (std::is_signed_v<T>) {
            expectError([&] { state["x"] = std::numeric_limits<T>::min(); },
                        ErrorKind::range);
        }
        // 2^53 is already ambiguous, so it is rejected, 2^53 - 1 is not.
        expectError([&] { state["x"] = static_cast<T>(maxSafe + 1); },
                    ErrorKind::range);
        // A failed set must not change the old value.
        EXPECT_EQ(state["x"].template get<int>(), 1);

        state["x"] = static_cast<T>(maxSafe);
        EXPECT_EQ(state["x"].template get<long long>(), maxSafe);
    }
}

TEST(VariableTest, SetNegativeBoundariesOfSignedSixtyFourBitTypes) {
    State state;
    state["x"] = 1;

    state["x"] = -maxSafe;
    EXPECT_EQ(state["x"].get<std::int64_t>(), -maxSafe);
    expectError([&] { state["x"] = -maxSafe - 1; }, ErrorKind::range);
    EXPECT_EQ(state["x"].get<std::int64_t>(), -maxSafe);
}

// --- Keys and raw access -----------------------------------------------------

TEST(VariableTest, KeysWithNulBytesAreDistinct) {
    State state;
    state.openLibraries(Library::base);

    state[std::string_view("a\0b", 3)] = 1;
    state["a"] = 2;

    EXPECT_EQ(state[std::string_view("a\0b", 3)].get<int>(), 1);
    EXPECT_EQ(state["a"].get<int>(), 2);
    EXPECT_EQ(evaluate(state, "_G['a\\0b']"), 1.0);
    EXPECT_EQ(state[std::string_view("a\0c", 3)].type(), Type::nil);
}

TEST(VariableTest, AnEmptyKeyIsAKey) {
    State state;
    state.openLibraries(Library::base);

    state[""] = 7;

    EXPECT_EQ(state[""].get<int>(), 7);
    EXPECT_EQ(evaluate(state, "_G['']"), 7.0);
}

TEST(VariableTest, AccessIgnoresMetatablesOfTheGlobals) {
    State state;
    state.openLibraries(Library::base);
    (void)state.script("setmetatable(_G, {"
                       " __index = function() error('index ran') end,"
                       " __newindex = function() error('newindex ran') end })");

    // Neither reading nor writing may run script code.
    EXPECT_EQ(state["undefined"].type(), Type::nil);
    state["written"] = 5;
    EXPECT_EQ(state["written"].get<int>(), 5);
    EXPECT_EQ(evaluate(state, "rawget(_G, 'written')"), 5.0);
}

TEST(VariableTest, SetOnReadOnlyGlobalsIsARuntimeError) {
    State state;
    state.openLibraries(Library::base, Library::table);
    state["old"] = 1;
    (void)state.script("table.freeze(_G)");

    expectError([&] { state["fresh"] = 1; }, ErrorKind::runtime);
    expectError([&] { state["old"] = 2; }, ErrorKind::runtime);
    // Reading still works, and the old value is unchanged.
    EXPECT_EQ(state["old"].get<int>(), 1);
    EXPECT_EQ(state["fresh"].type(), Type::nil);
}

// --- Lifetime ----------------------------------------------------------------

TEST(VariableTest, EveryOperationReportsAClosedState) {
    Variable variable = [] {
        State state;
        return state["x"];
    }();

    expectError([&] { (void)variable.type(); }, ErrorKind::state);
    expectError([&] { (void)variable.get<int>(); }, ErrorKind::state);
    expectError([&] { (void)variable.get<std::string>(); }, ErrorKind::state);
    expectError([&] { (void)variable.get<Buffer>(); }, ErrorKind::state);
    expectError([&] { variable = 1; }, ErrorKind::state);
    expectError([&] { variable = "text"; }, ErrorKind::state);
    expectError([&] { variable = true; }, ErrorKind::state);
    expectError([&] { variable = Buffer{}; }, ErrorKind::state);
    expectError([&] { variable = 1.5; }, ErrorKind::state);
}

TEST(VariableTest, ClosedStateIsReportedBeforeANullPointerOrARangeError) {
    Variable variable = [] {
        State state;
        return state["x"];
    }();
    const char *nothing = nullptr;

    expectError([&] { variable = nothing; }, ErrorKind::state);
    expectError([&] { variable = std::numeric_limits<std::uint64_t>::max(); },
                ErrorKind::state);
}

TEST(VariableTest, AVariableOfAMovedFromStateIsInvalid) {
    State source;
    State target(std::move(source));
    target["x"] = 1;

    Variable fromMovedFrom = source["x"]; // NOLINT(bugprone-use-after-move)

    expectError([&] { (void)fromMovedFrom.type(); }, ErrorKind::state);
    expectError([&] { fromMovedFrom = 1; }, ErrorKind::state);
    EXPECT_EQ(target["x"].get<int>(), 1);
}

TEST(VariableTest, AVariableSurvivesMovingItsState) {
    State source;
    source["x"] = 3;
    Variable variable = source["x"];

    State target(std::move(source));

    EXPECT_EQ(variable.get<int>(), 3);
    EXPECT_EQ(target["x"].get<int>(), 3);
}

TEST(VariableTest, AMovedFromVariableIsInvalid) {
    State state;
    state["x"] = 1;
    Variable first = state["x"];

    Variable second = std::move(first);

    EXPECT_EQ(second.get<int>(), 1);
    // NOLINTBEGIN(bugprone-use-after-move): the moved-from state is tested.
    expectError([&] { (void)first.type(); }, ErrorKind::state);
    expectError([&] { first = 2; }, ErrorKind::state);
    // NOLINTEND(bugprone-use-after-move)
    EXPECT_EQ(state["x"].get<int>(), 1);
}

TEST(VariableTest, DestroyingAVariableAfterItsStateIsSafe) {
    std::vector<Variable> variables;
    {
        State state;
        variables.push_back(state["a"]);
        variables.push_back(state["b"]);
    }
    variables.clear();
    SUCCEED();
}

TEST(VariableTest, AssignmentReturnsTheVariable) {
    State state;
    Variable variable = state["x"];

    Variable &result = (variable = 5);

    EXPECT_EQ(&result, &variable);
    EXPECT_EQ(state["x"].get<int>(), 5);
}

TEST(VariableTest, OperatorBracketDoesNotCreateTheGlobal) {
    State state;

    (void)state["never"];

    EXPECT_EQ(state["never"].type(), Type::nil);
    state.openLibraries(Library::base);
    EXPECT_EQ(evaluate(state, "rawget(_G, 'never') == nil and 1 or 0"), 1.0);
}
