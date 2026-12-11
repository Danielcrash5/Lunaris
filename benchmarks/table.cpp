// Feldzugriff auf Luau-Tabellen ueber Table und seinen Feld-Proxy. Die Tabelle
// bleibt als Handle erhalten; gemessen wird der Zugriff auf ein Feld.
#include "raw_state.h"

#include <benchmark/benchmark.h>
#include <lunaris/state.h>

namespace {

lunaris::Table loadSettings(lunaris::State &state) {
    (void)state.script("settings = {width = 1280, display = {width = 1280}}");
    return state["settings"].get<lunaris::Table>();
}

void tableReadInt(benchmark::State &st) {
    lunaris::State state;
    const auto settings = loadSettings(state);
    for (auto _ : st) {
        auto value = settings["width"].get<int>();
        benchmark::DoNotOptimize(value);
    }
}
BENCHMARK(tableReadInt);

void tableWriteInt(benchmark::State &st) {
    lunaris::State state;
    const auto settings = loadSettings(state);
    int next = 0;
    for (auto _ : st) {
        settings["width"] = next;
        benchmark::DoNotOptimize(next);
        next = (next + 1) & 0xFFFF;
    }
}
BENCHMARK(tableWriteInt);

// Verschachtelt: der innere Table-Handle entsteht (und verschwindet) pro Zugriff.
void tableReadNestedInt(benchmark::State &st) {
    lunaris::State state;
    const auto settings = loadSettings(state);
    for (auto _ : st) {
        auto value = settings["display"].get<lunaris::Table>()["width"].get<int>();
        benchmark::DoNotOptimize(value);
    }
}
BENCHMARK(tableReadNestedInt);

// --- Referenz: dieselben Zugriffe ueber die Luau-C-API -----------------------

void rawTableReadInt(benchmark::State &st) {
    lunaris_bench::RawState raw;
    lua_State *L = raw.get();
    raw.run("return {width = 1280, display = {width = 1280}}", 1);
    for (auto _ : st) {
        lua_getfield(L, 1, "width");
        auto value = lua_tointeger(L, -1);
        lua_pop(L, 1);
        benchmark::DoNotOptimize(value);
    }
}
BENCHMARK(rawTableReadInt);

void rawTableWriteInt(benchmark::State &st) {
    lunaris_bench::RawState raw;
    lua_State *L = raw.get();
    raw.run("return {width = 1280, display = {width = 1280}}", 1);
    int next = 0;
    for (auto _ : st) {
        lua_pushinteger(L, next);
        lua_setfield(L, 1, "width");
        benchmark::DoNotOptimize(next);
        next = (next + 1) & 0xFFFF;
    }
}
BENCHMARK(rawTableWriteInt);

// Das Gegenstueck zum Handle: lua_ref/lua_unref statt Stackzugriff.
void rawTableReadNestedInt(benchmark::State &st) {
    lunaris_bench::RawState raw;
    lua_State *L = raw.get();
    raw.run("return {width = 1280, display = {width = 1280}}", 1);
    for (auto _ : st) {
        lua_getfield(L, 1, "display");
        const int reference = lua_ref(L, -1);
        lua_pop(L, 1);
        lua_getref(L, reference);
        lua_getfield(L, -1, "width");
        auto value = lua_tointeger(L, -1);
        lua_pop(L, 2);
        lua_unref(L, reference);
        benchmark::DoNotOptimize(value);
    }
}
BENCHMARK(rawTableReadNestedInt);

} // namespace
