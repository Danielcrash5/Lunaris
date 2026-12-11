// Lesen von Rueckgabewerten mit ScriptResult::get<T>(). Das Ergebnis wird
// einmal erzeugt und in der Schleife nur gelesen, damit die Messung nicht den
// Kosten von script() oder call() gehoert.
#include "raw_state.h"

#include <benchmark/benchmark.h>
#include <lunaris/state.h>

#include <string>

namespace {

constexpr const char *kChunk =
    "return 42, 0.5, 'text', true, "
    "'a string that is clearly longer than any small string buffer would hold'";

void scriptResultGetInt(benchmark::State &st) {
    lunaris::State state;
    const auto result = state.script(kChunk);
    for (auto _ : st) {
        auto value = result.get<int>(0);
        benchmark::DoNotOptimize(value);
    }
}
BENCHMARK(scriptResultGetInt);

void scriptResultGetDouble(benchmark::State &st) {
    lunaris::State state;
    const auto result = state.script(kChunk);
    for (auto _ : st) {
        auto value = result.get<double>(1);
        benchmark::DoNotOptimize(value);
    }
}
BENCHMARK(scriptResultGetDouble);

void scriptResultGetShortString(benchmark::State &st) {
    lunaris::State state;
    const auto result = state.script(kChunk);
    for (auto _ : st) {
        auto value = result.get<std::string>(2);
        benchmark::DoNotOptimize(value);
    }
}
BENCHMARK(scriptResultGetShortString);

void scriptResultGetBool(benchmark::State &st) {
    lunaris::State state;
    const auto result = state.script(kChunk);
    for (auto _ : st) {
        auto value = result.get<bool>(3);
        benchmark::DoNotOptimize(value);
    }
}
BENCHMARK(scriptResultGetBool);

void scriptResultGetLongString(benchmark::State &st) {
    lunaris::State state;
    const auto result = state.script(kChunk);
    for (auto _ : st) {
        auto value = result.get<std::string>(4);
        benchmark::DoNotOptimize(value);
    }
}
BENCHMARK(scriptResultGetLongString);

// --- Referenz: dieselben Lesezugriffe ueber die Luau-C-API -------------------

void rawScriptResultGetInt(benchmark::State &st) {
    lunaris_bench::RawState raw;
    lua_State *L = raw.get();
    raw.run(kChunk, 5);
    for (auto _ : st) {
        auto value = lua_tointeger(L, 1);
        benchmark::DoNotOptimize(value);
    }
}
BENCHMARK(rawScriptResultGetInt);

void rawScriptResultGetShortString(benchmark::State &st) {
    lunaris_bench::RawState raw;
    lua_State *L = raw.get();
    raw.run(kChunk, 5);
    for (auto _ : st) {
        std::size_t length = 0;
        const char *text = lua_tolstring(L, 3, &length);
        std::string value(text, length);
        benchmark::DoNotOptimize(value);
    }
}
BENCHMARK(rawScriptResultGetShortString);

void rawScriptResultGetLongString(benchmark::State &st) {
    lunaris_bench::RawState raw;
    lua_State *L = raw.get();
    raw.run(kChunk, 5);
    for (auto _ : st) {
        std::size_t length = 0;
        const char *text = lua_tolstring(L, 5, &length);
        std::string value(text, length);
        benchmark::DoNotOptimize(value);
    }
}
BENCHMARK(rawScriptResultGetLongString);

} // namespace
