#include <lunaris/state.h>

#include <gtest/gtest.h>

#include <cstddef>
#include <memory>
#include <string_view>
#include <type_traits>
#include <vector>

namespace {
template <typename Result>
concept CanBorrowString =
    requires(Result &&result) { std::forward<Result>(result).stringView(0); };
template <typename Result>
concept CanBorrowBuffer =
    requires(Result &&result) { std::forward<Result>(result).bufferView(0); };
static_assert(CanBorrowString<const lunaris::ScriptResult &>);
static_assert(!CanBorrowString<lunaris::ScriptResult>);
static_assert(!CanBorrowBuffer<lunaris::ScriptResult>);

TEST(ResultViews, BorrowBytesAndCheckTypes) {
    lunaris::State state;
    state["bytes"] =
        lunaris::Buffer(std::vector<std::byte>{std::byte{1}, std::byte{2}});
    const auto result = state.script("return 'a\\0b', bytes, ''");
    EXPECT_EQ(result.stringView(0), std::string_view("a\0b", 3));
    const auto bytes = result.bufferView(1);
    ASSERT_EQ(bytes.size(), 2);
    EXPECT_EQ(bytes[1], std::byte{2});
    EXPECT_TRUE(result.stringView(2).empty());
    EXPECT_THROW((void)result.stringView(1), lunaris::Error);
    EXPECT_THROW((void)result.bufferView(0), lunaris::Error);
    EXPECT_THROW((void)result.bufferView(3), std::out_of_range);
}

TEST(ResultViews, ClosedStateRejectsNewViews) {
    auto state = std::make_unique<lunaris::State>();
    auto result = state->script("return 'text'");
    state.reset();
    EXPECT_THROW((void)result.stringView(0), lunaris::Error);
}
} // namespace
