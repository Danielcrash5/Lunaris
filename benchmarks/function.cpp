// Aufrufe einer Luau-Funktion aus C++: call() und safeCall(), mit und ohne
// Argumente und Rueckgabewerte. Die Funktion bleibt ueber alle Iterationen als
// Handle erhalten, so wie es ein Host haelt. Die vier Ecken (0 oder 2 Argumente,
// 0 oder 1 Ergebnis) trennen die Kosten pro Argument von denen pro Ergebnis.
// Die Referenz haelt die Funktion wie ein Handle als Registry-Referenz und holt
// sie mit lua_getref, statt sie vom Stack zu kopieren.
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

void functionCallNoArgsOneResult(benchmark::State &st) {
    lunaris::State state;
    const auto fn = loadFunction(state, "return function() return 1 end");
    for (auto _ : st) {
        auto result = fn.call();
        benchmark::DoNotOptimize(result);
    }
}
BENCHMARK(functionCallNoArgsOneResult);

void functionCallTwoIntsNoResult(benchmark::State &st) {
    lunaris::State state;
    const auto fn = loadFunction(state, "return function(a, b) end");
    for (auto _ : st) {
        auto result = fn.call(20, 22);
        benchmark::DoNotOptimize(result);
    }
}
BENCHMARK(functionCallTwoIntsNoResult);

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

// Legt die Funktion, die der Chunk liefert, als Registry-Referenz ab.
int referenceFunction(const lunaris_bench::RawState &raw, const char *source) {
    lua_State *L = raw.get();
    raw.run(source, 1);
    const int reference = lua_ref(L, -1);
    lua_pop(L, 1);
    return reference;
}

void rawFunctionCallNoArgs(benchmark::State &st) {
    lunaris_bench::RawState raw;
    lua_State *L = raw.get();
    const int fn = referenceFunction(raw, "return function() end");
    for (auto _ : st) {
        lua_getref(L, fn);
        lua_call(L, 0, 0);
    }
}
BENCHMARK(rawFunctionCallNoArgs);

void rawFunctionCallTwoInts(benchmark::State &st) {
    lunaris_bench::RawState raw;
    lua_State *L = raw.get();
    const int fn =
        referenceFunction(raw, "return function(a, b) return a + b end");
    lua_getref(L, fn);
    lua_pushinteger(L, 20);
    lua_pushinteger(L, 22);
    lua_call(L, 2, 1);
    if (lua_tointeger(L, -1) != 42) {
        st.SkipWithError("Referenz liefert nicht 42");
        return;
    }
    lua_pop(L, 1);
    for (auto _ : st) {
        lua_getref(L, fn);
        lua_pushinteger(L, 20);
        lua_pushinteger(L, 22);
        lua_call(L, 2, 1);
        auto sum = lua_tointeger(L, -1);
        lua_pop(L, 1);
        benchmark::DoNotOptimize(sum);
    }
}
BENCHMARK(rawFunctionCallTwoInts);

void rawFunctionCallNoArgsOneResult(benchmark::State &st) {
    lunaris_bench::RawState raw;
    lua_State *L = raw.get();
    const int fn = referenceFunction(raw, "return function() return 1 end");
    for (auto _ : st) {
        lua_getref(L, fn);
        lua_call(L, 0, 1);
        auto result = lua_tointeger(L, -1);
        lua_pop(L, 1);
        benchmark::DoNotOptimize(result);
    }
}
BENCHMARK(rawFunctionCallNoArgsOneResult);

void rawFunctionCallTwoIntsNoResult(benchmark::State &st) {
    lunaris_bench::RawState raw;
    lua_State *L = raw.get();
    const int fn = referenceFunction(raw, "return function(a, b) end");
    for (auto _ : st) {
        lua_getref(L, fn);
        lua_pushinteger(L, 20);
        lua_pushinteger(L, 22);
        lua_call(L, 2, 0);
    }
}
BENCHMARK(rawFunctionCallTwoIntsNoResult);

} // namespace
