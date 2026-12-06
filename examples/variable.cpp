// Shows how C++ and Luau read and update the same global variables.
#include <lunaris/state.h>

#include <iostream>
#include <string>
#include <string_view>

int main() {
    try {
        lunaris::State state;

        //! [set variables]
        state["score"] = 40;
        state["player"] = std::string_view("Lunaris");
        //! [set variables]

        //! [read variables]
        const auto initialScore = state["score"].get<int>();
        const auto player = state["player"].get<std::string>();
        //! [read variables]

        //! [update variable in Luau]
        (void)state.script("score += 2");
        //! [update variable in Luau]

        const auto result = state.script("return player, score");
        if (initialScore != 40 || player != "Lunaris" ||
            result.get<std::string>(0) != "Lunaris" ||
            result.get<int>(1) != 42) {
            std::cerr << "Unexpected global variable values\n";
            return 1;
        }

        std::cout << player << "'s score is " << state["score"].get<int>()
                  << ".\n";
        return 0;
    } catch (const std::exception &error) {
        std::cerr << "Unexpected exception: " << error.what() << '\n';
        return 1;
    }
}
