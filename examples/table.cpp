// Shows how C++ reads and updates fields in Luau tables.
#include <lunaris/state.h>

#include <iostream>

int main() {
    try {
        lunaris::State state;
        (void)state.script(
            "settings = {display = {width = 1280, height = 720}}");

        //! [read nested table]
        auto settings = state["settings"].get<lunaris::Table>();
        auto display = settings["display"].get<lunaris::Table>();
        const auto initialWidth = display["width"].get<int>();
        //! [read nested table]

        //! [write table field]
        display["width"] = 1920;
        //! [write table field]

        const auto result = state.script(
            "return settings.display.width, settings.display.height");
        if (initialWidth != 1280 || result.get<int>(0) != 1920 ||
            result.get<int>(1) != 720) {
            std::cerr << "Unexpected table values\n";
            return 1;
        }

        std::cout << "Display width changed from " << initialWidth << " to "
                  << result.get<int>(0) << ".\n";
        return 0;
    } catch (const std::exception &error) {
        std::cerr << "Unexpected exception: " << error.what() << '\n';
        return 1;
    }
}
