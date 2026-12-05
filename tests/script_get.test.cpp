#include <gtest/gtest.h>
#include <lunaris/buffer.h>
#include <lunaris/error.h>
#include <lunaris/script_result.h>
#include <lunaris/state.h>

#include <algorithm>
#include <array>
#include <cfloat>
#include <climits>
#include <cmath>
#include <cstddef>
#include <cstdint>
#include <cstdio>
#include <limits>
#include <stdexcept>
#include <string>
#include <string_view>
#include <type_traits>
#include <vector>

// Tests for ScriptResult::get<T>(): which C++ types exist, which Luau values
// convert to them and which Errors the rest produces. The basic cases for
// bool, double and std::string are also in script.test.cpp.

namespace {
using lunaris::Buffer;
using lunaris::Error;
using lunaris::ErrorKind;
using lunaris::Library;
using lunaris::ScriptResult;
using lunaris::State;
using lunaris::Type;

// 2^53 - 1, the largest integer every get<integer>() accepts.
constexpr long long maxSafe = 9007199254740991LL;

template <typename T>
concept CanGet = requires(const ScriptResult &result) { result.get<T>(0); };

// --- Which types exist -------------------------------------------------------
static_assert(CanGet<bool>);
static_assert(CanGet<float>);
static_assert(CanGet<double>);
static_assert(CanGet<std::string>);
static_assert(CanGet<Buffer>);

static_assert(CanGet<std::int8_t>);
static_assert(CanGet<std::int16_t>);
static_assert(CanGet<std::int32_t>);
static_assert(CanGet<std::int64_t>);
static_assert(CanGet<std::uint8_t>);
static_assert(CanGet<std::uint16_t>);
static_assert(CanGet<std::uint32_t>);
static_assert(CanGet<std::uint64_t>);
static_assert(CanGet<int>);
static_assert(CanGet<long>);
static_assert(CanGet<long long>);
static_assert(CanGet<unsigned long>);
static_assert(CanGet<unsigned long long>);
static_assert(CanGet<std::size_t>);
static_assert(CanGet<std::ptrdiff_t>);

static_assert(!CanGet<char>);
static_assert(!CanGet<wchar_t>);
static_assert(!CanGet<char8_t>);
static_assert(!CanGet<char16_t>);
static_assert(!CanGet<char32_t>);
static_assert(!CanGet<long double>);
static_assert(!CanGet<std::string_view>);
static_assert(!CanGet<const char *>);
static_assert(!CanGet<std::vector<std::byte>>);
static_assert(!CanGet<const int>);
static_assert(!CanGet<volatile int>);
static_assert(!CanGet<int &>);
static_assert(!CanGet<const std::string>);
static_assert(!CanGet<void>);

static_assert(lunaris::GettableValue<int>);
static_assert(!lunaris::GettableValue<char>);

// Checks that the getter throws an Error of the given kind with a message.
void expectKind(const ScriptResult &result, std::uint32_t index, ErrorKind kind,
                auto getter) {
    SCOPED_TRACE(index);
    try {
        (void)getter(result, index);
        ADD_FAILURE() << "get<T>() did not throw";
    } catch (const Error &error) {
        EXPECT_EQ(error.kind(), kind) << error.what();
        EXPECT_FALSE(std::string_view(error.what()).empty());
    }
}

template <typename T>
void expectKind(const ScriptResult &result, std::uint32_t index,
                ErrorKind kind) {
    expectKind(result, index, kind, [](const ScriptResult &r, std::uint32_t i) {
        return r.get<T>(i);
    });
}

std::string messageOf(const ScriptResult &result, std::uint32_t index,
                      auto getter) {
    try {
        (void)getter(result, index);
    } catch (const Error &error) {
        return error.what();
    }
    return {};
}

// A decimal number that Luau reads back as exactly this double.
std::string literal(double value) {
    std::array<char, 64> text{};
    (void)std::snprintf(text.data(), text.size(), "%.17g", value);
    return text.data();
}

std::string returning(double value) {
    return "return " + literal(value);
}

constexpr bool isNan(double value) {
    return value != value;
}
} // namespace

// --- Rules for all types -----------------------------------------------------

TEST(ScriptGetTest, ReadsSeveralValuesOfOneResult) {
    State state;
    const ScriptResult result = state.script("return 7, 'seven', true, 2.5");

    ASSERT_EQ(result.size(), 4U);
    EXPECT_EQ(result.get<int>(0), 7);
    EXPECT_EQ(result.get<std::string>(1), "seven");
    EXPECT_TRUE(result.get<bool>(2));
    EXPECT_FLOAT_EQ(result.get<float>(3), 2.5F);
}

TEST(ScriptGetTest, GetDoesNotChangeTheStoredValue) {
    State state;
    const ScriptResult result = state.script("return 10, '10'");

    EXPECT_EQ(result.get<int>(0), 10);
    EXPECT_EQ(result.get<int>(0), 10);
    expectKind<std::string>(result, 0, ErrorKind::type);
    expectKind<int>(result, 1, ErrorKind::type);

    // A failed get must not convert the value in place.
    EXPECT_EQ(result.type(0), Type::number);
    EXPECT_EQ(result.type(1), Type::string);
    EXPECT_EQ(result.get<std::string>(1), "10");
}

TEST(ScriptGetTest, EveryTypeRejectsAnIndexOutsideTheResult) {
    State state;
    const ScriptResult result = state.script("return 1");

    EXPECT_THROW((void)result.get<bool>(1), std::out_of_range);
    EXPECT_THROW((void)result.get<float>(1), std::out_of_range);
    EXPECT_THROW((void)result.get<double>(1), std::out_of_range);
    EXPECT_THROW((void)result.get<int>(1), std::out_of_range);
    EXPECT_THROW((void)result.get<std::uint64_t>(1), std::out_of_range);
    EXPECT_THROW((void)result.get<std::string>(1), std::out_of_range);
    EXPECT_THROW((void)result.get<Buffer>(1), std::out_of_range);
    EXPECT_THROW((void)result.get<int>(0xFFFFFFFFU), std::out_of_range);
}

TEST(ScriptGetTest, EmptyResultRejectsEveryIndex) {
    State state;
    const ScriptResult result = state.script("return");

    EXPECT_THROW((void)result.get<int>(0), std::out_of_range);
    EXPECT_THROW((void)result.get<Buffer>(0), std::out_of_range);
}

TEST(ScriptGetTest, EveryTypeReportsAClosedState) {
    ScriptResult result = [] {
        State state;
        state.openLibraries(Library::buffer);
        return state.script("return 1, 1, 1, 1, 1, buffer.create(1)");
    }();

    expectKind<bool>(result, 0, ErrorKind::state);
    expectKind<float>(result, 1, ErrorKind::state);
    expectKind<double>(result, 2, ErrorKind::state);
    expectKind<int>(result, 3, ErrorKind::state);
    expectKind<std::string>(result, 4, ErrorKind::state);
    expectKind<Buffer>(result, 5, ErrorKind::state);
}

TEST(ScriptGetTest, ClosedStateIsReportedAfterTheIndexCheck) {
    ScriptResult result = [] {
        State state;
        return state.script("return 1");
    }();

    EXPECT_THROW((void)result.get<int>(1), std::out_of_range);
}

TEST(ScriptGetTest, TypeErrorMessageNamesExpectedAndActualType) {
    State state;
    state.openLibraries(Library::buffer);
    const ScriptResult result = state.script("return 'text', 1, true");

    const std::string number = messageOf(
        result, 0, [](const auto &r, auto i) { return r.template get<double>(i); });
    EXPECT_NE(number.find("number"), std::string::npos) << number;
    EXPECT_NE(number.find("string"), std::string::npos) << number;

    const std::string string = messageOf(
        result, 1,
        [](const auto &r, auto i) { return r.template get<std::string>(i); });
    EXPECT_NE(string.find("string"), std::string::npos) << string;
    EXPECT_NE(string.find("number"), std::string::npos) << string;

    const std::string buffer = messageOf(
        result, 2, [](const auto &r, auto i) { return r.template get<Buffer>(i); });
    EXPECT_NE(buffer.find("buffer"), std::string::npos) << buffer;
    EXPECT_NE(buffer.find("boolean"), std::string::npos) << buffer;
}

// --- bool --------------------------------------------------------------------

TEST(ScriptGetTest, BoolReadsBothValues) {
    State state;
    const ScriptResult result = state.script("return true, false");

    EXPECT_TRUE(result.get<bool>(0));
    EXPECT_FALSE(result.get<bool>(1));
}

TEST(ScriptGetTest, BoolDoesNotUseTruthiness) {
    State state;
    const ScriptResult result =
        state.script("return nil, 0, 1, '', 'true', {}");

    for (std::uint32_t i = 0; i < result.size(); ++i) {
        SCOPED_TRACE(i);
        expectKind<bool>(result, i, ErrorKind::type);
    }
}

// --- double ------------------------------------------------------------------

TEST(ScriptGetTest, DoublePassesSpecialValuesThrough) {
    State state;
    const ScriptResult result = state.script("return 1/0, -1/0, 0/0, -0.0");

    EXPECT_EQ(result.get<double>(0), std::numeric_limits<double>::infinity());
    EXPECT_EQ(result.get<double>(1), -std::numeric_limits<double>::infinity());
    EXPECT_TRUE(isNan(result.get<double>(2)));
    EXPECT_TRUE(std::signbit(result.get<double>(3)));
}

TEST(ScriptGetTest, DoubleDoesNotConvertStringsOrOtherTypes) {
    State state;
    const ScriptResult result =
        state.script("return '10', '0x10', ' 5 ', true, nil, {}");

    for (std::uint32_t i = 0; i < result.size(); ++i) {
        SCOPED_TRACE(i);
        expectKind<double>(result, i, ErrorKind::type);
    }
}

// --- float -------------------------------------------------------------------

TEST(ScriptGetTest, FloatRoundsLikeADoubleToFloatConversion) {
    State state;
    const ScriptResult result = state.script("return 0.1, 1.5, -2.25, 16777217");

    EXPECT_EQ(result.get<float>(0), 0.1F);
    EXPECT_EQ(result.get<float>(1), 1.5F);
    EXPECT_EQ(result.get<float>(2), -2.25F);
    EXPECT_EQ(result.get<float>(3), 16777216.0F);
}

TEST(ScriptGetTest, FloatAcceptsTheLargestFiniteFloat) {
    State state;
    const ScriptResult result =
        state.script(returning(static_cast<double>(FLT_MAX)) + ", " +
                     literal(-static_cast<double>(FLT_MAX)));

    EXPECT_EQ(result.get<float>(0), FLT_MAX);
    EXPECT_EQ(result.get<float>(1), -FLT_MAX);
}

TEST(ScriptGetTest, FloatRejectsFiniteValuesBeyondFloatRange) {
    const double justAbove =
        std::nextafter(static_cast<double>(FLT_MAX),
                       std::numeric_limits<double>::infinity());
    State state;
    const ScriptResult result = state.script(
        returning(justAbove) + ", " + literal(-justAbove) + ", 1e300, -1e300");

    for (std::uint32_t i = 0; i < result.size(); ++i) {
        SCOPED_TRACE(i);
        expectKind<float>(result, i, ErrorKind::range);
    }
}

TEST(ScriptGetTest, FloatPassesSpecialValuesThrough) {
    State state;
    const ScriptResult result = state.script("return 1/0, -1/0, 0/0, -0.0");

    EXPECT_EQ(result.get<float>(0), std::numeric_limits<float>::infinity());
    EXPECT_EQ(result.get<float>(1), -std::numeric_limits<float>::infinity());
    EXPECT_TRUE(isNan(static_cast<double>(result.get<float>(2))));
    EXPECT_TRUE(std::signbit(result.get<float>(3)));
}

TEST(ScriptGetTest, FloatUnderflowsToZeroWithoutAnError) {
    State state;
    const ScriptResult result = state.script("return 1e-300");

    EXPECT_EQ(result.get<float>(0), 0.0F);
}

TEST(ScriptGetTest, FloatDoesNotConvertStrings) {
    State state;
    const ScriptResult result = state.script("return '1.5'");

    expectKind<float>(result, 0, ErrorKind::type);
}

// --- integers ----------------------------------------------------------------

template <typename T>
class ScriptGetIntegerTest : public ::testing::Test {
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
TYPED_TEST_SUITE(ScriptGetIntegerTest, IntegerTypes);

TYPED_TEST(ScriptGetIntegerTest, AcceptsTheBoundariesOfItsRange) {
    using T = TypeParam;
    State state;
    const ScriptResult result = state.script(
        returning(static_cast<double>(TestFixture::lowest())) + ", " +
        literal(static_cast<double>(TestFixture::highest())) + ", 0");

    EXPECT_EQ(result.template get<T>(0), static_cast<T>(TestFixture::lowest()));
    EXPECT_EQ(result.template get<T>(1),
              static_cast<T>(TestFixture::highest()));
    EXPECT_EQ(result.template get<T>(2), static_cast<T>(0));
}

TYPED_TEST(ScriptGetIntegerTest, RejectsOneBelowAndOneAboveItsRange) {
    using T = TypeParam;
    State state;
    const ScriptResult result = state.script(
        returning(static_cast<double>(TestFixture::lowest() - 1)) + ", " +
        literal(static_cast<double>(TestFixture::highest() + 1)));

    expectKind<T>(result, 0, ErrorKind::range);
    expectKind<T>(result, 1, ErrorKind::range);
}

TYPED_TEST(ScriptGetIntegerTest, RejectsNumbersThatAreNotWholeNumbers) {
    using T = TypeParam;
    State state;
    const ScriptResult result =
        state.script("return 1.5, 0.5, -0.5, 0/0, 1/0, -1/0");

    for (std::uint32_t i = 0; i < result.size(); ++i) {
        SCOPED_TRACE(i);
        expectKind<T>(result, i, ErrorKind::type);
    }
}

TYPED_TEST(ScriptGetIntegerTest, RejectsOtherLuauTypes) {
    using T = TypeParam;
    State state;
    const ScriptResult result =
        state.script("return '10', true, nil, {}, 'abc', ''");

    for (std::uint32_t i = 0; i < result.size(); ++i) {
        SCOPED_TRACE(i);
        expectKind<T>(result, i, ErrorKind::type);
    }
}

TYPED_TEST(ScriptGetIntegerTest, NegativeZeroIsZero) {
    using T = TypeParam;
    State state;
    const ScriptResult result = state.script("return -0.0");

    EXPECT_EQ(result.template get<T>(0), static_cast<T>(0));
}

TEST(ScriptGetTest, UnsignedTypesRejectNegativeNumbers) {
    State state;
    const ScriptResult result = state.script("return -1");

    expectKind<std::uint8_t>(result, 0, ErrorKind::range);
    expectKind<std::uint16_t>(result, 0, ErrorKind::range);
    expectKind<std::uint32_t>(result, 0, ErrorKind::range);
    expectKind<std::uint64_t>(result, 0, ErrorKind::range);
    expectKind<std::size_t>(result, 0, ErrorKind::range);
    EXPECT_EQ(result.get<std::int8_t>(0), -1);
}

TEST(ScriptGetTest, FixedWidthIntegersHaveTheirOwnRange) {
    State state;
    const ScriptResult result =
        state.script("return 127, 128, -128, -129, 255, 256, 65535, 65536, "
                     "2147483647, 2147483648, -2147483648, -2147483649, "
                     "4294967295, 4294967296");

    EXPECT_EQ(result.get<std::int8_t>(0), 127);
    expectKind<std::int8_t>(result, 1, ErrorKind::range);
    EXPECT_EQ(result.get<std::int8_t>(2), -128);
    expectKind<std::int8_t>(result, 3, ErrorKind::range);
    EXPECT_EQ(result.get<std::uint8_t>(4), 255U);
    expectKind<std::uint8_t>(result, 5, ErrorKind::range);
    EXPECT_EQ(result.get<std::uint16_t>(6), 65535U);
    expectKind<std::uint16_t>(result, 7, ErrorKind::range);
    EXPECT_EQ(result.get<std::int32_t>(8), 2147483647);
    expectKind<std::int32_t>(result, 9, ErrorKind::range);
    EXPECT_EQ(result.get<std::int32_t>(10), INT32_MIN);
    expectKind<std::int32_t>(result, 11, ErrorKind::range);
    EXPECT_EQ(result.get<std::uint32_t>(12), 4294967295U);
    expectKind<std::uint32_t>(result, 13, ErrorKind::range);
}

TEST(ScriptGetTest, SixtyFourBitIntegersStopAtTwoToThe53MinusOne) {
    State state;
    const ScriptResult result = state.script(
        "return 9007199254740991, 9007199254740992, 9007199254740993, "
        "-9007199254740991, -9007199254740992, -9007199254740993, "
        "18446744073709551615, 9223372036854775807");

    EXPECT_EQ(result.get<std::int64_t>(0), maxSafe);
    expectKind<std::int64_t>(result, 1, ErrorKind::range);
    expectKind<std::int64_t>(result, 2, ErrorKind::range);
    EXPECT_EQ(result.get<std::int64_t>(3), -maxSafe);
    expectKind<std::int64_t>(result, 4, ErrorKind::range);
    expectKind<std::int64_t>(result, 5, ErrorKind::range);

    EXPECT_EQ(result.get<std::uint64_t>(0),
              static_cast<std::uint64_t>(maxSafe));
    expectKind<std::uint64_t>(result, 1, ErrorKind::range);
    expectKind<std::uint64_t>(result, 6, ErrorKind::range);
    expectKind<std::int64_t>(result, 7, ErrorKind::range);
}

TEST(ScriptGetTest, IntegerAcceptsAWholeNumberWrittenAsAFloat) {
    State state;
    const ScriptResult result = state.script("return 3.0, 1e3, 2^10");

    EXPECT_EQ(result.get<int>(0), 3);
    EXPECT_EQ(result.get<int>(1), 1000);
    EXPECT_EQ(result.get<int>(2), 1024);
}

// --- std::string -------------------------------------------------------------

TEST(ScriptGetTest, StringKeepsEmbeddedNulBytes) {
    State state;
    const ScriptResult result = state.script("return 'a\\0b', '\\0', ''");

    EXPECT_EQ(result.get<std::string>(0), std::string("a\0b", 3));
    EXPECT_EQ(result.get<std::string>(1), std::string("\0", 1));
    EXPECT_EQ(result.get<std::string>(2), "");
}

TEST(ScriptGetTest, StringDoesNotConvertOtherTypes) {
    State state;
    state.openLibraries(Library::buffer);
    const ScriptResult result =
        state.script("return 1, true, nil, {}, buffer.create(2)");

    for (std::uint32_t i = 0; i < result.size(); ++i) {
        SCOPED_TRACE(i);
        expectKind<std::string>(result, i, ErrorKind::type);
    }
    // A number must not turn into a string inside the State.
    EXPECT_EQ(result.type(0), Type::number);
}

TEST(ScriptGetTest, StringKeepsAllBytesOfALongString) {
    State state;
    state.openLibraries(Library::string);
    const ScriptResult result = state.script("return string.rep('xy\\0', 5000)");

    const auto value = result.get<std::string>(0);
    ASSERT_EQ(value.size(), 15000U);
    EXPECT_EQ(value.substr(0, 6), std::string("xy\0xy\0", 6));
}

// --- Buffer ------------------------------------------------------------------

TEST(ScriptGetTest, BufferIsACopyOfTheBytes) {
    State state;
    state.openLibraries(Library::buffer);
    const ScriptResult result = state.script(
        "local b = buffer.create(4)\n"
        "buffer.writeu8(b, 0, 1)\n"
        "buffer.writeu8(b, 1, 2)\n"
        "buffer.writeu8(b, 2, 0)\n"
        "buffer.writeu8(b, 3, 255)\n"
        "return b");

    const auto buffer = result.get<Buffer>(0);

    ASSERT_EQ(buffer.size(), 4U);
    ASSERT_EQ(buffer.span().size(), 4U);
    EXPECT_EQ(buffer.data(), buffer.span().data());
    EXPECT_EQ(buffer.span()[0], std::byte{1});
    EXPECT_EQ(buffer.span()[1], std::byte{2});
    EXPECT_EQ(buffer.span()[2], std::byte{0});
    EXPECT_EQ(buffer.span()[3], std::byte{255});
}

TEST(ScriptGetTest, EmptyBufferIsEmpty) {
    State state;
    state.openLibraries(Library::buffer);
    const ScriptResult result = state.script("return buffer.create(0)");

    const auto buffer = result.get<Buffer>(0);

    EXPECT_EQ(buffer.size(), 0U);
    EXPECT_TRUE(buffer.span().empty());
}

TEST(ScriptGetTest, BufferSurvivesTheResultAndTheState) {
    const auto buffer = [] {
        State state;
        state.openLibraries(Library::buffer);
        const ScriptResult result = state.script(
            "local b = buffer.create(3)\n"
            "buffer.writeu8(b, 0, 9)\n"
            "buffer.writeu8(b, 1, 8)\n"
            "buffer.writeu8(b, 2, 7)\n"
            "return b");
        return result.get<Buffer>(0);
    }();

    ASSERT_EQ(buffer.size(), 3U);
    EXPECT_EQ(buffer.span()[0], std::byte{9});
    EXPECT_EQ(buffer.span()[1], std::byte{8});
    EXPECT_EQ(buffer.span()[2], std::byte{7});
}

TEST(ScriptGetTest, BufferDoesNotChangeWhenTheScriptBufferChanges) {
    State state;
    state.openLibraries(Library::buffer);
    const ScriptResult result = state.script(
        "b = buffer.create(1)\n"
        "buffer.writeu8(b, 0, 1)\n"
        "return b");
    const auto copy = result.get<Buffer>(0);

    (void)state.script("buffer.writeu8(b, 0, 2)");

    ASSERT_EQ(copy.size(), 1U);
    EXPECT_EQ(copy.span()[0], std::byte{1});
    EXPECT_EQ(result.get<Buffer>(0).span()[0], std::byte{2});
}

TEST(ScriptGetTest, BufferAcceptsNoStringAndStringAcceptsNoBuffer) {
    State state;
    state.openLibraries(Library::buffer);
    const ScriptResult result =
        state.script("return 'bytes', buffer.create(2), 5, nil, {}");

    expectKind<Buffer>(result, 0, ErrorKind::type);
    expectKind<std::string>(result, 1, ErrorKind::type);
    expectKind<Buffer>(result, 2, ErrorKind::type);
    expectKind<Buffer>(result, 3, ErrorKind::type);
    expectKind<Buffer>(result, 4, ErrorKind::type);
}

TEST(ScriptGetTest, DefaultBufferIsEmpty) {
    const Buffer buffer;

    EXPECT_EQ(buffer.size(), 0U);
    EXPECT_TRUE(buffer.span().empty());
}

TEST(ScriptGetTest, BufferTakesOverTheBytesOfAVector) {
    const Buffer buffer(std::vector<std::byte>{std::byte{4}, std::byte{5}});

    ASSERT_EQ(buffer.size(), 2U);
    EXPECT_EQ(buffer.span()[0], std::byte{4});
    EXPECT_EQ(buffer.span()[1], std::byte{5});
}
