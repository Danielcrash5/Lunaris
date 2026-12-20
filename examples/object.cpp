#include <lunaris/object.h>
#include <lunaris/state.h>

#include <iostream>

int main() {
    try {
        lunaris::State state;
        state.setFunction("identity",
                          [](lunaris::Object value) { return value; });
        auto result = state.script("local value = { answer = 42 }; "
                                   "return identity(value), value");
        auto value = result.object(0);
        if (!(value == result.object(1))) {
            return 1;
        }
        std::cout << value.get<lunaris::Table>()["answer"].get<int>() << '\n';
    } catch (...) {
        return 1;
    }
}
