#include <lunaris/container.h>

#include <gtest/gtest.h>

#include <array>
#include <map>
#include <string>
#include <unordered_map>
#include <vector>

namespace {
TEST(Container, CopiesSequencesAndMaps) {
    lunaris::State state;
    const std::vector<int> numbers{2, 4, 6};
    auto sequence = lunaris::toObject(state, numbers);
    EXPECT_EQ(lunaris::fromObject<std::vector<int>>(sequence), numbers);
    EXPECT_EQ((lunaris::fromObject<std::array<int, 3>>(sequence)),
              (std::array<int, 3>{2, 4, 6}));
    const std::map<std::string, int> names{{"one", 1}, {"two", 2}};
    auto mapping = lunaris::toObject(state, names);
    EXPECT_EQ((lunaris::fromObject<std::map<std::string, int>>(mapping)),
              names);
    const std::unordered_map<int, std::string> indexed{{3, "three"}};
    auto numeric = lunaris::toObject(state, indexed);
    EXPECT_EQ(
        (lunaris::fromObject<std::unordered_map<int, std::string>>(numeric)),
        indexed);
}

TEST(Container, RejectsInvalidTables) {
    lunaris::State state;
    auto sparse = state.script("return { [1] = 3, [3] = 5 }").object(0);
    auto wrong = state.script("return { 'a' }").object(0);
    EXPECT_THROW((void)lunaris::fromObject<std::vector<int>>(sparse),
                 lunaris::Error);
    EXPECT_THROW((void)lunaris::fromObject<std::vector<int>>(wrong),
                 lunaris::Error);
    EXPECT_THROW(((void)lunaris::fromObject<std::array<int, 2>>(wrong)),
                 lunaris::Error);
}

} // namespace
