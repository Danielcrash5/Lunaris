// Lesen und Schreiben globaler Variablen ueber state["name"]. Jede Operation
// legt pro Aufruf einen Variable-Proxy an; der Namensvergleich zwischen kurzem
// und langem Namen zeigt, ob der Name pro Zugriff Speicher anfordert.
#include "raw_state.h"

#include <benchmark/benchmark.h>
#include <lunaris/state.h>

#include <string>
#include <string_view>

namespace {

void variableReadInt(benchmark::State &st) {
    lunaris::State state;
    state["x"] = 42;
    for (auto _ : st) {
        auto value = state["x"].get<int>();
        benchmark::DoNotOptimize(value);
    }
}
BENCHMARK(variableReadInt);

void variableReadIntLongName(benchmark::State &st) {
    lunaris::State state;
    state["a_rather_long_global_variable_name_for_benchmarks"] = 42;
    for (auto _ : st) {
        auto value =
            state["a_rather_long_global_variable_name_for_benchmarks"]
                .get<int>();
        benchmark::DoNotOptimize(value);
    }
}
BENCHMARK(variableReadIntLongName);

void variableReadString(benchmark::State &st) {
    lunaris::State state;
    state["s"] = std::string_view("text");
    for (auto _ : st) {
        auto value = state["s"].get<std::string>();
        benchmark::DoNotOptimize(value);
    }
}
BENCHMARK(variableReadString);

void variableWriteInt(benchmark::State &st) {
    lunaris::State state;
    int next = 0;
    for (auto _ : st) {
        state["x"] = next;
        benchmark::DoNotOptimize(next);
        next = (next + 1) & 0xFFFF;
    }
}
BENCHMARK(variableWriteInt);

void variableWriteIntLongName(benchmark::State &st) {
    lunaris::State state;
    int next = 0;
    for (auto _ : st) {
        state["a_rather_long_global_variable_name_for_benchmarks"] = next;
        benchmark::DoNotOptimize(next);
        next = (next + 1) & 0xFFFF;
    }
}
BENCHMARK(variableWriteIntLongName);

void variableWriteString(benchmark::State &st) {
    lunaris::State state;
    for (auto _ : st) {
        state["s"] = std::string_view("text");
    }
}
BENCHMARK(variableWriteString);

// --- Referenz: dieselben Operationen ueber die Luau-C-API --------------------

void rawVariableReadInt(benchmark::State &st) {
    lunaris_bench::RawState raw;
    lua_State *L = raw.get();
    lua_pushinteger(L, 42);
    lua_setglobal(L, "x");
    for (auto _ : st) {
        lua_getglobal(L, "x");
        auto value = lua_tointeger(L, -1);
        lua_pop(L, 1);
        benchmark::DoNotOptimize(value);
    }
}
BENCHMARK(rawVariableReadInt);

void rawVariableReadString(benchmark::State &st) {
    lunaris_bench::RawState raw;
    lua_State *L = raw.get();
    lua_pushlstring(L, "text", 4);
    lua_setglobal(L, "s");
    for (auto _ : st) {
        lua_getglobal(L, "s");
        std::size_t length = 0;
        const char *text = lua_tolstring(L, -1, &length);
        std::string value(text, length);
        lua_pop(L, 1);
        benchmark::DoNotOptimize(value);
    }
}
BENCHMARK(rawVariableReadString);

void rawVariableWriteInt(benchmark::State &st) {
    lunaris_bench::RawState raw;
    lua_State *L = raw.get();
    int next = 0;
    for (auto _ : st) {
        lua_pushinteger(L, next);
        lua_setglobal(L, "x");
        benchmark::DoNotOptimize(next);
        next = (next + 1) & 0xFFFF;
    }
}
BENCHMARK(rawVariableWriteInt);

void rawVariableWriteString(benchmark::State &st) {
    lunaris_bench::RawState raw;
    lua_State *L = raw.get();
    for (auto _ : st) {
        lua_pushlstring(L, "text", 4);
        lua_setglobal(L, "s");
    }
}
BENCHMARK(rawVariableWriteString);

} // namespace
