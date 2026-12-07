#include <lunaris/state.h>

#include <exception>
#include <iostream>

int main() {
    try {
        lunaris::State state(lunaris::SandboxOptions{});
        state.setFunction("hostAnswer", [] { return 42; });

        const auto first = state.script("answer = hostAnswer(); return answer");
        const auto second = state.script("return answer");
        const auto timeout = state.safeScript("while true do end");

        if (first.get<int>(0) != 42 || second.type(0) != lunaris::Type::nil ||
            timeout ||
            timeout.error().kind() != lunaris::ErrorKind::timeout) {
            std::cerr << "Sandbox behavior did not match expectations\n";
            return 1;
        }

        std::cout << "Sandbox isolated globals and stopped an endless script\n";
    } catch (const std::exception &error) {
        std::cerr << error.what() << '\n';
        return 1;
    }
    return 0;
}
