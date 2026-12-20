#include <lunaris/object.h>
#include <lunaris/state.h>

#include <gtest/gtest.h>

#include <memory>
#include <utility>

namespace {
struct Point {
    int x;
};

TEST(Object, VisitsRegisteredUserType) {
    lunaris::State state;
    state.registerUserType<Point>("Point");
    state.setFunction("make", [] { return Point{3}; });
    auto object = state.script("return make()").object(0);
    object.visitUserType<Point>([](Point &point) { point.x = 8; });
    int value = 0;
    object.visitUserType<Point>(
        [&value](const Point &point) { value = point.x; });
    EXPECT_EQ(value, 8);
    EXPECT_THROW(object.visitUserType<int>([](int &) {}), lunaris::Error);
}
TEST(Object, AssignsGlobalsAndFields) {
    lunaris::State state;
    auto value = state.script("return { x = 4 }").object(0);
    state["a"] = value;
    auto copy = state["a"].object();
    auto table = copy.get<lunaris::Table>();
    auto number = table["x"].object();
    table["y"] = number;
    EXPECT_EQ(table["y"].get<int>(), 4);
    EXPECT_TRUE(copy == value);
    lunaris::State other;
    EXPECT_THROW(other["a"] = value, lunaris::Error);
}
TEST(Object, RetainsCopiesAndNil) {
    lunaris::State state;
    auto result = state.script("return { x = 7 }, nil, 12");
    auto table = result.object(0);
    auto copy = table;
    auto nil = result.object(1);
    EXPECT_EQ(table.type(), lunaris::Type::table);
    EXPECT_EQ(nil.type(), lunaris::Type::nil);
    EXPECT_TRUE(copy == table);
    EXPECT_FALSE(table == nil);
    EXPECT_EQ(copy.get<lunaris::Table>()["x"].get<int>(), 7);
    copy = nil;
    EXPECT_EQ(copy.type(), lunaris::Type::nil);
    EXPECT_EQ(table.type(), lunaris::Type::table);
    EXPECT_THROW((void)nil.get<int>(), lunaris::Error);
    EXPECT_THROW((void)result.object(3), std::out_of_range);
}

TEST(Object, CallbackRoundTrip) {
    lunaris::State state;
    state.setFunction("identity", [](lunaris::Object value) { return value; });
    auto result =
        state.script("local t = {}; return identity(t), t, identity(nil)");
    EXPECT_TRUE(result.object(0) == result.object(1));
    EXPECT_EQ(result.object(2).type(), lunaris::Type::nil);
}

TEST(Object, ClosedStateRejectsAccess) {
    auto state = std::make_unique<lunaris::State>();
    auto object = state->script("return 42").object(0);
    state.reset();
    EXPECT_THROW((void)object.type(), lunaris::Error);
    EXPECT_THROW((void)object.get<int>(), lunaris::Error);
    EXPECT_THROW((void)lunaris::Object(object), lunaris::Error);
}
} // namespace
