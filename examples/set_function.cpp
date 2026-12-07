// Shows how to expose C++ callbacks to Luau, including an expected error.
#include <lunaris/state.h>

#include <iostream>
#include <stdexcept>
#include <string>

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
            [](int value) { return std::string("integer:") + std::to_string(value); },
            [](std::string value) { return std::string("string:") + value; });
        //! [register callback overloads]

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

        std::cout << "Luau called the C++ callback; its error became a "
                     "runtime Error.\n";
        return 0;
    } catch (const std::exception &error) {
        std::cerr << "Unexpected exception: " << error.what() << '\n';
        return 1;
    }
}
