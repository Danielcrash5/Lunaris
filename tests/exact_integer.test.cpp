#include <lunaris/state.h>

#include <gtest/gtest.h>

#include <cstdint>
#include <limits>
#include <vector>

namespace {
TEST(ExactInteger, RoundTripsFullRange) {
    lunaris::State state;
    const lunaris::Int64 minimum{std::numeric_limits<std::int64_t>::min()};
    const lunaris::UInt64 maximum{std::numeric_limits<std::uint64_t>::max()};
    state["minimum"] = minimum;
    state["maximum"] = maximum;
    EXPECT_EQ(state["minimum"].get<lunaris::Int64>(), minimum);
    EXPECT_EQ(state["maximum"].get<lunaris::UInt64>(), maximum);
    const auto bytes = minimum.bytes();
    EXPECT_EQ(bytes.front(), std::byte{0});
    EXPECT_EQ(bytes.back(), std::byte{0x80});

    auto table = state.script("return {}").get<lunaris::Table>(0);
    table["value"] = maximum;
    EXPECT_EQ(table["value"].get<lunaris::UInt64>(), maximum);
}

TEST(ExactInteger, SupportsCallsAndRejectsInvalidBuffers) {
    lunaris::State state;
    state.setFunction("echo", [](lunaris::Int64 value) { return value; });
    auto function = state.script("return function(x) return echo(x) end")
                        .get<lunaris::Function>(0);
    const lunaris::Int64 value{-9007199254740993LL};
    EXPECT_EQ(function.call(value).get<lunaris::Int64>(0), value);
    state["bad"] = lunaris::Buffer(std::vector<std::byte>(7));
    EXPECT_THROW((void)state["bad"].get<lunaris::Int64>(), lunaris::Error);
    EXPECT_THROW((void)lunaris::UInt64::fromBuffer(lunaris::Buffer{}),
                 lunaris::Error);
}
} // namespace
