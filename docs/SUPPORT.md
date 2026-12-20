# Supported builds

Lunaris requires CMake 3.25 or newer and a C++23 standard library with
`std::expected`. The repository vendors Luau 0.745 and uses its default
build options for the public API.

| Platform | Compiler | Continuous integration |
| --- | --- | --- |
| Linux, Ubuntu 24.04 | GCC 13 | Build, tests, examples, benchmarks build, ASan and UBSan |
| Windows | MSVC from `windows-latest` | Build, tests, examples and benchmarks build |

CI also runs clang-tidy, Doxygen and the vendored Luau analyzer. Other
compiler and platform combinations may work, including MinGW, but are outside
the supported matrix. The compiler and standard library must use compatible
ABIs with the host application.

The supported Luau version is the vendored version recorded in
[`thirdparty/luau/VERSION.md`](../thirdparty/luau/VERSION.md). Updating Luau
requires rebuilding and running the test suite.
