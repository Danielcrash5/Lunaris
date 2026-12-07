#include <gtest/gtest.h>
#include <lunaris/state.h>

#include <lua.h>

#include <cstddef>
#include <cstdlib>
#include <limits>
#include <optional>
#include <stdexcept>

namespace {
using lunaris::Error;
using lunaris::ErrorKind;
using lunaris::SandboxOptions;
using lunaris::State;
using lunaris::StateOptions;

struct AllocatorData {
    std::size_t allocationCalls = 0;
    std::size_t freeCalls = 0;
    std::size_t failAbove = std::numeric_limits<std::size_t>::max();
    bool throwOnFree = false;
};

void *testAllocator(void *userdata, void *pointer, std::size_t oldSize,
                    std::size_t newSize) {
    auto &data = *static_cast<AllocatorData *>(userdata);
    static_cast<void>(oldSize);
    if (newSize == 0) {
        ++data.freeCalls;
        std::free(pointer);
        if (data.throwOnFree) {
            data.throwOnFree = false;
            throw std::runtime_error("free failure");
        }
        return nullptr;
    }

    ++data.allocationCalls;
    if (newSize > data.failAbove) {
        throw std::runtime_error("allocation failure");
    }
    return std::realloc(pointer, newSize);
}

StateOptions optionsFor(AllocatorData &data,
                        std::optional<std::size_t> memoryLimit = std::nullopt) {
    return {.allocator = testAllocator,
            .allocatorUserdata = &data,
            .memoryLimitBytes = memoryLimit};
}
} // namespace

TEST(AllocatorTest, UsesCustomAllocatorForNormalAndSandboxStates) {
    AllocatorData normalData;
    State normal(optionsFor(normalData));
    ASSERT_GT(normalData.allocationCalls, 0U);

    AllocatorData sandboxData;
    State sandbox(SandboxOptions{.stateOptions = optionsFor(sandboxData)});
    EXPECT_GT(sandboxData.allocationCalls, 0U);
}

TEST(AllocatorTest, EnforcesMemoryLimitWithCustomAllocator) {
    AllocatorData data;
    State state(optionsFor(data, 2'000'000));
    state.openLibraries(lunaris::Library::buffer);

    const auto result = state.safeScript("return buffer.create(4000000)");

    ASSERT_FALSE(result.has_value());
    EXPECT_EQ(result.error().kind(), ErrorKind::memory);
}

TEST(AllocatorTest, ConvertsAllocationExceptionsToMemoryErrors) {
    AllocatorData data;
    State state(optionsFor(data));
    state.openLibraries(lunaris::Library::buffer);
    data.failAbove = 512'000;

    const auto result = state.safeScript("return buffer.create(1000000)");

    ASSERT_FALSE(result.has_value());
    EXPECT_EQ(result.error().kind(), ErrorKind::memory);
}

TEST(AllocatorTest, ReportsLibraryAllocationFailuresAsMemoryErrors) {
    AllocatorData data;
    State state(optionsFor(data));
    data.failAbove = 1;

    try {
        state.openLibraries(lunaris::Library::base);
        FAIL() << "openLibraries() did not report the allocation failure";
    } catch (const Error &error) {
        EXPECT_EQ(error.kind(), ErrorKind::memory);
    }
}

TEST(AllocatorTest, ReportsFreeExceptionsOnTheNextLunarisOperation) {
    AllocatorData data;
    State state(optionsFor(data));
    state.openLibraries(lunaris::Library::buffer);
    {
        const auto result = state.script("return buffer.create(1000000)");
        ASSERT_EQ(result.size(), 1U);
    }

    data.throwOnFree = true;
    lua_gc(state.luaState(), LUA_GCCOLLECT, 0);
    ASSERT_GT(data.freeCalls, 0U);

    try {
        (void)state.script("return 1");
        FAIL() << "script() did not report the deferred allocator failure";
    } catch (const Error &error) {
        EXPECT_EQ(error.kind(), ErrorKind::memory);
    }
}
