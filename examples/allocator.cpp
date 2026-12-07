#include <lunaris/state.h>

#include <cstddef>
#include <cstdlib>
#include <exception>
#include <iostream>

namespace {
struct AllocatorStats {
    std::size_t allocations = 0;
};

void *countingAllocator(void *userdata, void *pointer, std::size_t,
                        std::size_t newSize) {
    auto &stats = *static_cast<AllocatorStats *>(userdata);
    if (newSize == 0) {
        std::free(pointer);
        return nullptr;
    }

    void *result = std::realloc(pointer, newSize);
    if (result != nullptr) {
        ++stats.allocations;
    }
    return result;
}
} // namespace

int main() {
    try {
        AllocatorStats stats;
        lunaris::State state(
            lunaris::StateOptions{.allocator = countingAllocator,
                                  .allocatorUserdata = &stats,
                                  .memoryLimitBytes = lunaris::mb(64)});
        state.openLibraries(lunaris::Library::buffer);

        const auto result =
            state.script("return buffer.len(buffer.create(128))");
        if (result.get<int>(0) != 128 || stats.allocations == 0) {
            std::cerr << "Custom allocator was not used as expected\n";
            return 1;
        }

        std::cout << "Custom allocator handled " << stats.allocations
                  << " Luau allocations\n";
    } catch (const std::exception &error) {
        std::cerr << error.what() << '\n';
        return 1;
    }
    return 0;
}
