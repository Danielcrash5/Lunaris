# Lunaris

A C++23 library for embedding [Luau](https://github.com/luau-lang/luau), with an
API in the spirit of [sol3](https://github.com/ThePhD/sol2). Lunaris reports
errors with exceptions and optionally supports sandboxed script execution.

> **Status: 0.9.0.** The API is still under development and may change.
> Exact 64-bit values, borrowed result views and Luau type declarations
> are available. See [docs/PLAN.md](docs/PLAN.md)
> for the remaining roadmap.

## Requirements

- CMake 3.25 or newer
- A C++23 compiler and standard library with `std::expected`.
  See the [supported builds](docs/SUPPORT.md) for the CI matrix.

Luau and GoogleTest are vendored in `thirdparty/`. Nothing else needs to be
installed.

## Build and test

```
cmake --preset default
cmake --build --preset default
ctest --preset default
```

The preset uses Ninja and a Debug build.

## Benchmarks

Benchmarks only make sense in a Release build and are off by default
(`LUNARIS_BUILD_BENCHMARKS`). The `bench` preset enables them:

```
cmake --preset bench
python benchmarks/run_benchmarks.py
```

The script builds, runs all benchmarks and writes the results to
`docs/BENCHMARKS.md`. That file also describes how results are compared.

## GitHub release source archive

Pushing a `v*` tag creates a GitHub Release with a
`Lunaris-<tag>-Source.zip` asset. The asset excludes vendored GoogleTest.
Consequently, `LUNARIS_BUILD_TESTS` defaults to `OFF` when GoogleTest is not
present; the library and examples can still be configured and built.

## Use in your project

Add Lunaris as a subdirectory and link the target:

```cmake
add_subdirectory(path/to/Lunaris)
target_link_libraries(your_target PRIVATE Lunaris::Lunaris)
```

Tests and examples are only built when Lunaris is the top-level project.

```cpp
#include <lunaris/state.h>

lunaris::State state; // owns a Luau state and closes it on destruction
```

Use `<lunaris/container.h>` to copy supported C++ containers into Luau
tables and back. A retained `Object` can also be passed through callbacks.

```cpp
auto values = lunaris::toObject(state, std::vector<int>{1, 2, 3});
state["values"] = values;
auto copy = lunaris::fromObject<std::vector<int>>(state["values"].object());
```

Generate Luau type-checking modules with `<lunaris/declarations.h>`.
See [type declarations](docs/TYPE_DECLARATIONS.md) for the format and analyzer
setup.

See [extended values](docs/EXTENDED_VALUES.md) for exact integer encoding and
the lifetime rules for borrowed result views.

The [API guide](docs/API_GUIDE.md) covers embedding, bindings and errors.
See the [changelog](CHANGELOG.md) for release history.

`scriptFile()` and `safeScriptFile()` run `.lua` and `.luau` source files.
Loading `.luac` bytecode requires explicitly passing
`lunaris::BytecodeTrust::trusted`; only load bytecode from a trusted source.

Use `lunaris::State(lunaris::SandboxOptions{})` for an isolated State with
default CPU and Luau-heap limits. The default `State()` remains unsandboxed.
`lunaris::kb(n)`, `lunaris::mb(n)`, and `lunaris::gb(n)` convert binary
sizes to bytes for values such as `memoryLimitBytes`.

Normal states can use a Luau-compatible allocator callback and an optional heap
limit. The callback's `userdata` is borrowed and must outlive the State:

```cpp
lunaris::StateOptions options{
    .allocator = myAllocator,
    .allocatorUserdata = &allocatorContext,
    .memoryLimitBytes = lunaris::mb(64),
};
lunaris::State state(options);
```

The sandbox also accepts `StateOptions` through `SandboxOptions::stateOptions`;
its 2 GB heap limit remains the default. The `allocator` example demonstrates
the callback contract.

## Third-party code

- Luau, MIT license, version in `thirdparty/luau/VERSION.md`
- GoogleTest, BSD 3-Clause license, in `thirdparty/googletest`

## License

MIT, see [LICENSE](LICENSE).
