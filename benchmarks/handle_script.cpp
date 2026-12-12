// Handle-Erzeugung und -Zerstoerung sowie kleine Scripts. Jeder Handle haelt
// eine Registry-Referenz (lua_ref beim Anlegen, lua_unref beim Zerstoeren); ein
// Script kompiliert den Quelltext bei jedem Aufruf neu.
#include "raw_state.h"

#include <benchmark/benchmark.h>
#include <lunaris/state.h>

namespace {

void handleGetTable(benchmark::State &st) {
    lunaris::State state;
    (void)state.script("settings = {width = 1280}");
    for (auto _ : st) {
        auto table = state["settings"].get<lunaris::Table>();
        benchmark::DoNotOptimize(table);
    }
}
BENCHMARK(handleGetTable);

void handleGetFunction(benchmark::State &st) {
    lunaris::State state;
    (void)state.script("callback = function() end");
    for (auto _ : st) {
        auto function = state["callback"].get<lunaris::Function>();
        benchmark::DoNotOptimize(function);
    }
}
BENCHMARK(handleGetFunction);

void scriptReturnOne(benchmark::State &st) {
    lunaris::State state;
    for (auto _ : st) {
        auto result = state.script("return 1");
        benchmark::DoNotOptimize(result);
    }
}
BENCHMARK(scriptReturnOne);

void scriptAssignGlobal(benchmark::State &st) {
    lunaris::State state;
    for (auto _ : st) {
        auto result = state.script("score = 1");
        benchmark::DoNotOptimize(result);
    }
}
BENCHMARK(scriptAssignGlobal);

// --- Referenz: dieselben Vorgaenge ueber die Luau-C-API ----------------------

void rawHandleGetTable(benchmark::State &st) {
    lunaris_bench::RawState raw;
    lua_State *L = raw.get();
    raw.run("settings = {width = 1280}", 0);
    for (auto _ : st) {
        lua_getglobal(L, "settings");
        int reference = lua_ref(L, -1);
        lua_pop(L, 1);
        lua_unref(L, reference);
        benchmark::DoNotOptimize(reference);
    }
}
BENCHMARK(rawHandleGetTable);

void rawScriptReturnOne(benchmark::State &st) {
    lunaris_bench::RawState raw;
    lua_State *L = raw.get();
    for (auto _ : st) {
        raw.run("return 1", 1);
        lua_settop(L, 0);
    }
}
BENCHMARK(rawScriptReturnOne);

void rawScriptAssignGlobal(benchmark::State &st) {
    lunaris_bench::RawState raw;
    for (auto _ : st) {
        raw.run("score = 1", 0);
    }
}
BENCHMARK(rawScriptAssignGlobal);

} // namespace
