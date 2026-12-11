// Aufrufe von C++-Callbacks aus Luau. Ein Luau-Aufruf kostet nur Nanosekunden,
// deshalb ruft jede Benchmark-Iteration eine Luau-Funktion auf, die kInner Mal
// den Callback aufruft. "perCall" ist die Zeit pro Callback-Aufruf; die
// Schleife selbst kostet callbackLoopOnly und gehoert abgezogen.
#include "raw_state.h"

#include <benchmark/benchmark.h>
#include <lunaris/state.h>

#include <cmath>
#include <memory>
#include <string>

namespace {

constexpr int kInner = 1000;

void report(benchmark::State &st) {
    st.counters["perCall"] = benchmark::Counter(
        kInner, benchmark::Counter::kIsIterationInvariantRate |
                    benchmark::Counter::kInvert);
}

lunaris::Function loadLoop(lunaris::State &state, const char *body) {
    const std::string source =
        std::string("return function(n) for i = 1, n do ") + body + " end end";
    return state.script(source).get<lunaris::Function>(0);
}

void callbackLoopOnly(benchmark::State &st) {
    lunaris::State state;
    const auto loop = loadLoop(state, "");
    for (auto _ : st) {
        auto result = loop.call(kInner);
        benchmark::DoNotOptimize(result);
    }
    report(st);
}
BENCHMARK(callbackLoopOnly);

void callbackAdd(benchmark::State &st) {
    lunaris::State state;
    state.setFunction("add", [](int left, int right) { return left + right; });
    const auto loop = loadLoop(state, "add(i, 2)");
    for (auto _ : st) {
        auto result = loop.call(kInner);
        benchmark::DoNotOptimize(result);
    }
    report(st);
}
BENCHMARK(callbackAdd);

// Overloads werden nach Argumentanzahl und Luau-Typen gewaehlt. Der getroffene
// Overload steht einmal vorn und einmal hinten in der Registrierung.
void callbackOverloadFirst(benchmark::State &st) {
    lunaris::State state;
    state.setFunction(
        "pick", [](int left, int right) { return left + right; },
        [](std::string text) { return static_cast<int>(text.size()); });
    const auto loop = loadLoop(state, "pick(i, 2)");
    for (auto _ : st) {
        auto result = loop.call(kInner);
        benchmark::DoNotOptimize(result);
    }
    report(st);
}
BENCHMARK(callbackOverloadFirst);

void callbackOverloadLast(benchmark::State &st) {
    lunaris::State state;
    state.setFunction(
        "pick", [](std::string text) { return static_cast<int>(text.size()); },
        [](int left, int right) { return left + right; });
    const auto loop = loadLoop(state, "pick(i, 2)");
    for (auto _ : st) {
        auto result = loop.call(kInner);
        benchmark::DoNotOptimize(result);
    }
    report(st);
}
BENCHMARK(callbackOverloadLast);

struct Point {
    double x;
    double y;
    Point(double xValue, double yValue) : x(xValue), y(yValue) {
    }
    [[nodiscard]] double distanceFromOrigin() const {
        return std::hypot(x, y);
    }
};

lunaris::Function loadPointLoop(lunaris::State &state, const char *body) {
    state.registerUserType<Point>("Point")
        .constructor<double, double>()
        .method("distanceFromOrigin", &Point::distanceFromOrigin)
        .property("x", &Point::x);
    const std::string source =
        std::string("local point = Point.new(3, 4)\n"
                    "return function(n) for i = 1, n do ") +
        body + " end end";
    return state.script(source).get<lunaris::Function>(0);
}

void userTypeMethod(benchmark::State &st) {
    lunaris::State state;
    const auto loop = loadPointLoop(state, "point:distanceFromOrigin()");
    for (auto _ : st) {
        auto result = loop.call(kInner);
        benchmark::DoNotOptimize(result);
    }
    report(st);
}
BENCHMARK(userTypeMethod);

void userTypePropertyRead(benchmark::State &st) {
    lunaris::State state;
    const auto loop = loadPointLoop(state, "local value = point.x");
    for (auto _ : st) {
        auto result = loop.call(kInner);
        benchmark::DoNotOptimize(result);
    }
    report(st);
}
BENCHMARK(userTypePropertyRead);

void userTypePropertyWrite(benchmark::State &st) {
    lunaris::State state;
    const auto loop = loadPointLoop(state, "point.x = i");
    for (auto _ : st) {
        auto result = loop.call(kInner);
        benchmark::DoNotOptimize(result);
    }
    report(st);
}
BENCHMARK(userTypePropertyWrite);

// --- Referenz: dieselbe Schleife mit einer C-Funktion der Luau-C-API ---------

int rawAdd(lua_State *L) {
    lua_pushinteger(L, lua_tointeger(L, 1) + lua_tointeger(L, 2));
    return 1;
}

void rawCallbackLoopOnly(benchmark::State &st) {
    lunaris_bench::RawState raw;
    lua_State *L = raw.get();
    raw.run("return function(n) for i = 1, n do end end", 1);
    for (auto _ : st) {
        lua_pushvalue(L, 1);
        lua_pushinteger(L, kInner);
        lua_call(L, 1, 0);
    }
    report(st);
}
BENCHMARK(rawCallbackLoopOnly);

void rawCallbackAdd(benchmark::State &st) {
    lunaris_bench::RawState raw;
    lua_State *L = raw.get();
    lua_pushcfunction(L, rawAdd, "add");
    lua_setglobal(L, "add");
    raw.run("return function(n) for i = 1, n do add(i, 2) end end", 1);
    for (auto _ : st) {
        lua_pushvalue(L, 1);
        lua_pushinteger(L, kInner);
        lua_call(L, 1, 0);
    }
    report(st);
}
BENCHMARK(rawCallbackAdd);

} // namespace
