// Feldzugriff auf Luau-Tabellen ueber Table und seinen Feld-Proxy. Die Tabelle
// bleibt als Handle erhalten; gemessen wird der Zugriff auf ein Feld. Die
// Referenz haelt die Tabelle wie ein Handle als Registry-Referenz und holt sie
// mit lua_getref, statt sie vom Stack zu lesen.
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

// Legt die Tabelle, die der Chunk liefert, als Registry-Referenz ab.
int referenceSettings(const lunaris_bench::RawState &raw) {
    lua_State *L = raw.get();
    raw.run("return {width = 1280, display = {width = 1280}}", 1);
    const int reference = lua_ref(L, -1);
    lua_pop(L, 1);
    return reference;
}

void rawTableReadInt(benchmark::State &st) {
    lunaris_bench::RawState raw;
    lua_State *L = raw.get();
    const int settings = referenceSettings(raw);
    lua_getref(L, settings);
    lua_getfield(L, -1, "width");
    if (lua_tointeger(L, -1) != 1280) {
        st.SkipWithError("Referenz liest nicht 1280");
        return;
    }
    lua_pop(L, 2);
    for (auto _ : st) {
        lua_getref(L, settings);
        lua_getfield(L, -1, "width");
        auto value = lua_tointeger(L, -1);
        lua_pop(L, 2);
        benchmark::DoNotOptimize(value);
    }
}
BENCHMARK(rawTableReadInt);

void rawTableWriteInt(benchmark::State &st) {
    lunaris_bench::RawState raw;
    lua_State *L = raw.get();
    const int settings = referenceSettings(raw);
    int next = 0;
    for (auto _ : st) {
        lua_getref(L, settings);
        lua_pushinteger(L, next);
        lua_setfield(L, -2, "width");
        lua_pop(L, 1);
        benchmark::DoNotOptimize(next);
        next = (next + 1) & 0xFFFF;
    }
}
BENCHMARK(rawTableWriteInt);

// Das Gegenstueck zum Handle: lua_ref/lua_unref statt Stackzugriff.
void rawTableReadNestedInt(benchmark::State &st) {
    lunaris_bench::RawState raw;
    lua_State *L = raw.get();
    const int settings = referenceSettings(raw);
    for (auto _ : st) {
        lua_getref(L, settings);
        lua_getfield(L, -1, "display");
        const int display = lua_ref(L, -1);
        lua_pop(L, 2);
        lua_getref(L, display);
        lua_getfield(L, -1, "width");
        auto value = lua_tointeger(L, -1);
        lua_pop(L, 2);
        lua_unref(L, display);
        benchmark::DoNotOptimize(value);
    }
}
BENCHMARK(rawTableReadNestedInt);

} // namespace
