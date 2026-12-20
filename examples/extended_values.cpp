#include <lunaris/state.h>

#include <iostream>
#include <limits>

int main() {
    try {
        lunaris::State state;
        const lunaris::UInt64 maximum{
            std::numeric_limits<std::uint64_t>::max()};
        state["maximum"] = maximum;
        const auto result = state.script("return 'hello', maximum");
        const auto text = result.stringView(0);
        const auto bytes = result.bufferView(1);
        const auto decoded = result.get<lunaris::UInt64>(1);
        std::cout << text << " (" << bytes.size()
                  << " bytes): " << decoded.value() << '\n';
        return decoded == maximum ? 0 : 1;
    } catch (...) {
        return 1;
    }
}
