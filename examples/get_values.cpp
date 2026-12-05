// Shows how to read the values of a ScriptResult with get<T>() and how it
// reports a value that does not fit. The program checks its results and exits
// with a non-zero value if they do not match the documented behavior, so CI
// notices.
#include <lunaris/state.h>

#include <cstdint>
#include <iostream>
#include <string>

int main() {
    lunaris::State state;
    state.openLibraries(lunaris::Library::buffer);

    //! [get values]
    const lunaris::ScriptResult result = state.script(
        "return 42, 0.5, 'text', true, buffer.create(3)", "get_values");

    const auto count = result.get<std::int32_t>(0);
    const auto ratio = result.get<float>(1);
    const auto text = result.get<std::string>(2);
    const auto flag = result.get<bool>(3);
    const auto bytes = result.get<lunaris::Buffer>(4);
    //! [get values]

    if (count != 42 || ratio != 0.5F || text != "text" || !flag ||
        bytes.size() != 3) {
        std::cerr << "Unexpected values\n";
        return 1;
    }

    //! [get range error]
    const lunaris::ScriptResult big = state.script("return 300", "too_big");
    try {
        (void)big.get<std::uint8_t>(0);
        std::cerr << "Expected get<std::uint8_t>() to throw\n";
        return 1;
    } catch (const lunaris::Error &error) {
        if (error.kind() != lunaris::ErrorKind::range) {
            std::cerr << "Expected ErrorKind::range\n";
            return 1;
        }
    }
    //! [get range error]

    std::cout << "get<T>() read five values and rejected 300 as uint8_t.\n";
    return 0;
}
