// Aufrufe von C++-Callbacks aus Luau. Ein Luau-Aufruf kostet nur Nanosekunden,
// deshalb ruft jede Benchmark-Iteration eine Luau-Funktion auf, die kInner Mal
// den Callback aufruft. "perCall" ist die Zeit pro Callback-Aufruf; die
// Schleife selbst kostet callbackLoopOnly und gehoert abgezogen. Die Methode
// des UserTypes rechnet bewusst nichts, damit der Aufwand der Aufloesung und
// des Aufrufs gemessen wird und nicht der des Rumpfs.
#include "raw_state.h"

#include <benchmark/benchmark.h>
#include <lunaris/state.h>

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
    [[nodiscard]] double sum() const {
        return x + y;
    }
};

lunaris::Function loadPointLoop(lunaris::State &state, const char *body) {
    state.registerUserType<Point>("Point")
        .constructor<double, double>()
        .method("sum", &Point::sum)
        .property("x", &Point::x);
    const std::string source =
        std::string("local point = Point.new(3, 4)\n"
                    "return function(n) for i = 1, n do ") +
        body + " end end";
    return state.script(source).get<lunaris::Function>(0);
}

void userTypeMethod(benchmark::State &st) {
    lunaris::State state;
    const auto loop = loadPointLoop(state, "point:sum()");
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

// Legt die Schleifenfunktion als Registry-Referenz ab, wie es der Function-Handle
// der Lunaris-Varianten tut.
int referenceLoop(const lunaris_bench::RawState &raw, const char *source) {
    lua_State *L = raw.get();
    raw.run(source, 1);
    const int reference = lua_ref(L, -1);
    lua_pop(L, 1);
    return reference;
}

void rawCallbackLoopOnly(benchmark::State &st) {
    lunaris_bench::RawState raw;
    lua_State *L = raw.get();
    const int loop =
        referenceLoop(raw, "return function(n) for i = 1, n do end end");
    for (auto _ : st) {
        lua_getref(L, loop);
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
    const int loop = referenceLoop(
        raw, "return function(n) for i = 1, n do add(i, 2) end end");
    for (auto _ : st) {
        lua_getref(L, loop);
        lua_pushinteger(L, kInner);
        lua_call(L, 1, 0);
    }
    report(st);
}
BENCHMARK(rawCallbackAdd);

} // namespace
