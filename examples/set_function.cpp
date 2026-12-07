// Shows how to expose C++ callbacks to Luau, including an expected error.
#include <lunaris/state.h>

#include <cstdint>
#include <iostream>
#include <optional>
#include <stdexcept>
#include <string>
#include <variant>

namespace {
enum class Color : std::uint8_t {
    red = 1,
    blue = 4,
};
} // namespace

int main() {
    try {
        lunaris::State state;

        //! [register callback]
        state.setFunction("add", [](int left, int right) {
            return left + right;
        });
        //! [register callback]

        //! [register callback overloads]
        state.setFunction(
            "describe",
            [](int value) {
                return std::string("integer:") + std::to_string(value);
            },
            [](std::string value) {
                value.insert(0, "string:");
                return value;
            });
        //! [register callback overloads]

        state.registerEnum<Color>(Color::red, Color::blue);
        state.setFunction("isBlue",
                          [](Color color) { return color == Color::blue; });
        state.setFunction("incrementIfSet", [](std::optional<int> value)
                                                 -> std::optional<int> {
            if (!value) {
                return std::nullopt;
            }
            return *value + 1;
        });
        using Value = std::variant<bool, std::string>;
        state.setFunction("echo", [](Value value) { return value; });

        const auto result = state.script("return add(19, 23)");
        if (result.get<int>(0) != 42) {
            std::cerr << "Unexpected callback result\n";
            return 1;
        }

        state.setFunction("positive", [](int value)
                                           -> std::expected<int, lunaris::Error> {
            if (value < 0) {
                return std::unexpected(lunaris::Error(lunaris::ErrorDetails{
                    .kind = lunaris::ErrorKind::range,
                    .message = "value must not be negative"}));
            }
            return value;
        });

        //! [safe callback]
        const auto failure =
            state["positive"].get<lunaris::Function>().safeCall(-1);
        //! [safe callback]
        if (failure ||
            failure.error().kind() != lunaris::ErrorKind::runtime) {
            std::cerr << "Expected the callback error to reach Luau\n";
            return 1;
        }

        const auto boundValues = state.script(
            "return isBlue(4), incrementIfSet(nil) == nil, "
            "incrementIfSet(4), echo(true), echo('text')");
        if (boundValues.size() != 5 || !boundValues.get<bool>(0) ||
            !boundValues.get<bool>(1) || boundValues.get<int>(2) != 5 ||
            !boundValues.get<bool>(3) ||
            boundValues.get<std::string>(4) != "text") {
            std::cerr << "Enum, optional, or variant binding failed\n";
            return 1;
        }

        std::cout << "Luau called the C++ callback; its error became a "
                     "runtime Error.\n";
        return 0;
    } catch (const std::exception &error) {
        std::cerr << "Unexpected exception: " << error.what() << '\n';
        return 1;
    }
}
