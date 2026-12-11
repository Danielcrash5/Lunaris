// Aufrufe einer Luau-Funktion aus C++: call() und safeCall(), mit und ohne
// Argumente und Rueckgabewerte. Die Funktion bleibt ueber alle Iterationen als
// Handle erhalten, so wie es ein Host haelt.
#include "raw_state.h"

#include <benchmark/benchmark.h>
#include <lunaris/state.h>

namespace {

lunaris::Function loadFunction(lunaris::State &state, const char *source) {
    return state.script(source).get<lunaris::Function>(0);
}

void functionCallNoArgs(benchmark::State &st) {
    lunaris::State state;
    const auto fn = loadFunction(state, "return function() end");
    for (auto _ : st) {
        auto result = fn.call();
        benchmark::DoNotOptimize(result);
    }
}
BENCHMARK(functionCallNoArgs);

void functionCallTwoInts(benchmark::State &st) {
    lunaris::State state;
    const auto fn =
        loadFunction(state, "return function(a, b) return a + b end");
    for (auto _ : st) {
        auto result = fn.call(20, 22);
        benchmark::DoNotOptimize(result);
    }
}
BENCHMARK(functionCallTwoInts);

void functionCallTwoIntsAndGet(benchmark::State &st) {
    lunaris::State state;
    const auto fn =
        loadFunction(state, "return function(a, b) return a + b end");
    for (auto _ : st) {
        auto sum = fn.call(20, 22).get<int>(0);
        benchmark::DoNotOptimize(sum);
    }
}
BENCHMARK(functionCallTwoIntsAndGet);

void functionSafeCallTwoInts(benchmark::State &st) {
    lunaris::State state;
    const auto fn =
        loadFunction(state, "return function(a, b) return a + b end");
    if (!fn.safeCall(20, 22)) {
        st.SkipWithError("safeCall() unexpectedly failed");
        return;
    }
    for (auto _ : st) {
        auto result = fn.safeCall(20, 22);
        benchmark::DoNotOptimize(result);
    }
}
BENCHMARK(functionSafeCallTwoInts);

// --- Referenz: derselbe Aufruf ueber die Luau-C-API --------------------------

void rawFunctionCallNoArgs(benchmark::State &st) {
    lunaris_bench::RawState raw;
    lua_State *L = raw.get();
    raw.run("return function() end", 1); // Funktion liegt auf Stackindex 1
    for (auto _ : st) {
        lua_pushvalue(L, 1);
        lua_call(L, 0, 0);
    }
}
BENCHMARK(rawFunctionCallNoArgs);

void rawFunctionCallTwoInts(benchmark::State &st) {
    lunaris_bench::RawState raw;
    lua_State *L = raw.get();
    raw.run("return function(a, b) return a + b end", 1);
    for (auto _ : st) {
        lua_pushvalue(L, 1);
        lua_pushinteger(L, 20);
        lua_pushinteger(L, 22);
        lua_call(L, 2, 1);
        auto sum = lua_tointeger(L, -1);
        lua_pop(L, 1);
        benchmark::DoNotOptimize(sum);
    }
}
BENCHMARK(rawFunctionCallTwoInts);

} // namespace
