include(GoogleTest)

add_executable(LunarisTests
    state.test.cpp
    state_context.test.cpp
    allocator.test.cpp
    libraries.test.cpp
    error.test.cpp
    size.test.cpp
    script.test.cpp
    script_file.test.cpp
    sandbox.test.cpp
    script_details.test.cpp
    script_traceback.test.cpp
    script_get.test.cpp
    object.test.cpp
    container.test.cpp
    declarations.test.cpp
    exact_integer.test.cpp
    views.test.cpp
    variable_contract.test.cpp
    variable.test.cpp
    type.test.cpp
    function.test.cpp
    set_function.test.cpp
    table.test.cpp
    coroutine.test.cpp
    user_type.test.cpp
)

target_link_libraries(LunarisTests PRIVATE Lunaris::Lunaris GTest::gtest_main)

gtest_discover_tests(LunarisTests)
