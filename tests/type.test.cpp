#include <gtest/gtest.h>
#include <lunaris/type.h>

#include <lua.h>

#include <array>
#include <stdexcept>
#include <utility>

TEST(TypeTest, ConvertsToAndFromLuauTypeTags) {
    constexpr std::array types{
        std::pair{lunaris::Type::nil, LUA_TNIL},
        std::pair{lunaris::Type::boolean, LUA_TBOOLEAN},
        std::pair{lunaris::Type::lightuserdata, LUA_TLIGHTUSERDATA},
        std::pair{lunaris::Type::number, LUA_TNUMBER},
        std::pair{lunaris::Type::string, LUA_TSTRING},
        std::pair{lunaris::Type::table, LUA_TTABLE},
        std::pair{lunaris::Type::function, LUA_TFUNCTION},
        std::pair{lunaris::Type::userdata, LUA_TUSERDATA},
        std::pair{lunaris::Type::thread, LUA_TTHREAD},
        std::pair{lunaris::Type::buffer, LUA_TBUFFER},
        std::pair{lunaris::Type::vector, LUA_TVECTOR},
    };

    for (const auto &[type, luauType] : types) {
        EXPECT_EQ(lunaris::toType(luauType), type);
        EXPECT_EQ(lunaris::toLuauType(type), luauType);
    }
}

TEST(TypeTest, RejectsUnsupportedTypes) {
    EXPECT_THROW((void)lunaris::toType(-1), std::logic_error);
    EXPECT_THROW((void)lunaris::toLuauType(static_cast<lunaris::Type>(255)),
                 std::invalid_argument);
}
