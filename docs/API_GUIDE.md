# Lunaris API guide

## Embed Lunaris

Add the repository to a CMake project and link the public target.

```cmake
add_subdirectory(path/to/Lunaris)
target_link_libraries(my_app PRIVATE Lunaris::Lunaris)
```

```cpp
#include <lunaris/state.h>

lunaris::State state;
const auto result = state.script("return 2 + 3");
const int answer = result.get<int>(0);
```

The State owns the Luau VM. Handles and result views become invalid when the
State closes. A State and its handles belong to one thread. Separate States
can be used on separate threads.

## Create tables

```cpp
auto config = state.createTable(0, 2);
config["width"] = 1280;
config["size"] = state.createTable(2); // nested
state["config"] = config; // a reference, not a copy
```

## Bind C++ values

```cpp
state.setFunction("add", [](int a, int b) { return a + b; });
state["startingValue"] = 10;
const auto result = state.script("return add(startingValue, 5)");
const int value = result.get<int>(0);
```

Callbacks accept the types described by the binding API. Registered UserTypes
can expose constructors, methods and properties through
`State::registerUserType`. See [user_type.cpp](../examples/user_type.cpp) for
a complete example. [Type declarations](TYPE_DECLARATIONS.md) describe the
same API to the Luau analyzer.

Use [Object and container conversions](../examples/containers.cpp) for values
whose type is determined at runtime. The [extended value guide](EXTENDED_VALUES.md)
documents exact integers and borrowed views.

## Handle errors

```cpp
auto result = state.safeScript("return )", "example");
if (!result) {
    const lunaris::Error &error = result.error();
    // Inspect error.kind(), error.what(), and error.lineNumber().
}
```

The throwing APIs report Luau failures as `lunaris::Error`. Its
`ErrorKind` distinguishes compilation, runtime, I/O, memory, timeout, state,
type and range errors. Invalid C++ arguments and allocation failures outside
the VM can still throw standard exceptions. `safeScript` and `safeCall`
return `std::expected` for Luau errors.

## State modes

The default State uses the global environment. The API reference documents
`State(SandboxOptions)`, its limits and execution behavior. A running C++
callback cannot be interrupted by a Luau execution limit.

## API reference

Build the Doxygen reference with `doxygen docs/Doxyfile`. Public headers
are under `include/lunaris`. Headers under `lunaris/detail` are internal.
