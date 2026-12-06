// Shows how to retain a Luau function, call it, and handle a runtime failure.
#include <lunaris/state.h>

#include <iostream>
#include <stdexcept>
#include <string>

int main() {
    try {
        lunaris::State state;

        //! [get function]
        auto add =
            state.script("return function(a, b) return a + b end")
                .get<lunaris::Function>(0);
        //! [get function]

        //! [call function]
        const lunaris::ScriptResult sum = add.call(20, 22);
        //! [call function]
        if (sum.get<int>(0) != 42) {
            std::cerr << "Unexpected function result\n";
            return 1;
        }

        auto fail =
            state.script("return function() error('failure') end")
                .get<lunaris::Function>(0);
        //! [safe call]
        const auto result = fail.safeCall();
        //! [safe call]
        if (result || result.error().kind() != lunaris::ErrorKind::runtime ||
            result.error().traceback().empty()) {
            std::cerr << "Expected safeCall() to capture a runtime error\n";
            return 1;
        }

        std::cout
            << "Function returned 42; safeCall captured a runtime error.\n";
        return 0;
    } catch (const std::exception &error) {
        std::cerr << "Unexpected exception: " << error.what() << '\n';
        return 1;
    }
}
