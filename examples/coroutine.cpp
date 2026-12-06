// Shows how C++ starts, resumes, and reads values from a Luau coroutine.
#include <lunaris/state.h>

#include <iostream>

int main() {
    try {
        lunaris::State state;
        state.openLibraries(lunaris::Library::coroutine);
        auto function =
            state
                .script("return function(value) "
                        "local resumed = coroutine.yield(value * 2); "
                        "return resumed + 1 end")
                .get<lunaris::Function>(0);
        auto coroutine = state.createCoroutine(function);

        //! [resume coroutine]
        auto yielded = coroutine.resume(21);
        auto returned = coroutine.resume(yielded.values.get<int>(0));
        //! [resume coroutine]

        if (yielded.status != lunaris::CoroutineStatus::suspended ||
            yielded.values.get<int>(0) != 42 ||
            returned.status != lunaris::CoroutineStatus::finished ||
            returned.values.get<int>(0) != 43) {
            std::cerr << "Unexpected coroutine results\n";
            return 1;
        }

        std::cout << "Coroutine yielded 42 and returned 43.\n";
        return 0;
    } catch (const std::exception &error) {
        std::cerr << "Unexpected exception: " << error.what() << '\n';
        return 1;
    }
}
