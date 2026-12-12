// Lesen von Rueckgabewerten mit ScriptResult::get<T>(). Das Ergebnis wird
// einmal erzeugt und in der Schleife nur gelesen, damit die Messung nicht den
// Kosten von script() oder call() gehoert. ScriptResult haelt jeden Wert als
// Registry-Referenz; die Referenz holt ihn deshalb mit lua_getref statt direkt
// vom Stack.
#include "raw_state.h"

#include <benchmark/benchmark.h>
#include <lunaris/state.h>

#include <array>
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

// Legt die fuenf Werte des Chunks als Registry-Referenzen ab (Index 0 bis 4).
std::array<int, 5> referenceResults(const lunaris_bench::RawState &raw) {
    lua_State *L = raw.get();
    raw.run(kChunk, 5);
    std::array<int, 5> references{};
    for (int i = 0; i < 5; ++i) {
        references[static_cast<std::size_t>(i)] = lua_ref(L, i + 1);
    }
    lua_settop(L, 0);
    return references;
}

void rawScriptResultGetInt(benchmark::State &st) {
    lunaris_bench::RawState raw;
    lua_State *L = raw.get();
    const auto references = referenceResults(raw);
    lua_getref(L, references[0]);
    if (lua_tointeger(L, -1) != 42) {
        st.SkipWithError("Referenz liest nicht 42");
        return;
    }
    lua_pop(L, 1);
    for (auto _ : st) {
        lua_getref(L, references[0]);
        auto value = lua_tointeger(L, -1);
        lua_pop(L, 1);
        benchmark::DoNotOptimize(value);
    }
}
BENCHMARK(rawScriptResultGetInt);

void rawScriptResultGetShortString(benchmark::State &st) {
    lunaris_bench::RawState raw;
    lua_State *L = raw.get();
    const auto references = referenceResults(raw);
    for (auto _ : st) {
        lua_getref(L, references[2]);
        std::size_t length = 0;
        const char *text = lua_tolstring(L, -1, &length);
        std::string value(text, length);
        lua_pop(L, 1);
        benchmark::DoNotOptimize(value);
    }
}
BENCHMARK(rawScriptResultGetShortString);

void rawScriptResultGetLongString(benchmark::State &st) {
    lunaris_bench::RawState raw;
    lua_State *L = raw.get();
    const auto references = referenceResults(raw);
    for (auto _ : st) {
        lua_getref(L, references[4]);
        std::size_t length = 0;
        const char *text = lua_tolstring(L, -1, &length);
        std::string value(text, length);
        lua_pop(L, 1);
        benchmark::DoNotOptimize(value);
    }
}
BENCHMARK(rawScriptResultGetLongString);

} // namespace
