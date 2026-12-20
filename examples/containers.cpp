#include <lunaris/container.h>

#include <iostream>
#include <vector>

int main() {
    try {
        lunaris::State state;
        auto values = lunaris::toObject(state, std::vector<int>{10, 20, 30});
        state["values"] = values;
        auto result =
            lunaris::fromObject<std::vector<int>>(state["values"].object());
        for (int value : result) {
            std::cout << value << '\n';
        }
    } catch (...) {
        return 1;
    }
}
