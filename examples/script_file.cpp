#include <lunaris/state.h>

#include <exception>
#include <filesystem>
#include <fstream>
#include <iostream>
#include <string>

int main() {
    std::filesystem::path path;
    try {
        path =
            std::filesystem::temp_directory_path() / "lunaris_example.luau";
        {
            std::ofstream file(path, std::ios::binary | std::ios::trunc);
            if (!file) {
                std::cerr << "Could not create example script file\n";
                return 1;
            }
            file << "return 40 + 2";
            if (!file) {
                std::cerr << "Could not write example script file\n";
                return 1;
            }
        }

        lunaris::State state;
        const auto result = state.safeScriptFile(path);
        std::error_code cleanupError;
        std::filesystem::remove(path, cleanupError);

        if (!result || result->size() != 1 || result->get<int>(0) != 42) {
            std::cerr << "Could not run the script file\n";
            return 1;
        }
        if (cleanupError) {
            std::cerr << "Could not remove the example script file\n";
            return 1;
        }

        std::cout << "Script file returned 42\n";
        return 0;
    } catch (const std::exception &error) {
        if (!path.empty()) {
            std::error_code ignored;
            std::filesystem::remove(path, ignored);
        }
        std::cerr << "Could not run the script-file example: " << error.what()
                  << '\n';
        return 1;
    }
}
