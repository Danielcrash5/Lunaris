#include <lunaris/declarations.h>

#include <gtest/gtest.h>

#include <cstdint>
#include <map>
#include <optional>
#include <string>
#include <variant>
#include <vector>

namespace {
enum class Color : std::uint8_t { red, blue };

TEST(TypeDeclarations, MapsValueTypes) {
    lunaris::TypeDeclarations declarations;
    declarations.enumType<Color>("Color");
    declarations.function<std::optional<int>(
        std::vector<int>, std::map<std::string, double>,
        std::variant<bool, std::string>, lunaris::Object, Color)>("convert");
    const auto source = declarations.render();
    EXPECT_NE(source.find("export type Color = number"), std::string::npos);
    EXPECT_NE(source.find("{ number }"), std::string::npos);
    EXPECT_NE(source.find("{ [string]: number }"), std::string::npos);
    EXPECT_NE(source.find("(boolean | string)"), std::string::npos);
    EXPECT_NE(source.find("unknown"), std::string::npos);
    EXPECT_NE(source.find("(number | nil)"), std::string::npos);
}

TEST(TypeDeclarations, RejectsInvalidDeclarations) {
    lunaris::TypeDeclarations declarations;
    EXPECT_THROW(declarations.enumType<Color>("while"), std::invalid_argument);
    declarations.enumType<Color>("Color");
    EXPECT_THROW(declarations.enumType<Color>("Other"), std::invalid_argument);
    EXPECT_THROW(declarations.constructor<Color>(), std::invalid_argument);
}
} // namespace
