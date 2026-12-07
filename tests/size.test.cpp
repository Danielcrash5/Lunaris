#include <gtest/gtest.h>
#include <lunaris/size.h>

#include <cstddef>
#include <limits>
#include <stdexcept>

TEST(SizeTest, ConvertsBinaryUnitsToBytes) {
    EXPECT_EQ(lunaris::kb(2), std::size_t{2} * 1024);
    EXPECT_EQ(lunaris::mb(2), std::size_t{2} * 1024 * 1024);
    EXPECT_EQ(lunaris::gb(2), std::size_t{2} * 1024 * 1024 * 1024);
}

TEST(SizeTest, RejectsValuesThatWouldOverflow) {
    EXPECT_THROW((void)lunaris::gb(std::numeric_limits<std::size_t>::max()),
                 std::overflow_error);
}
