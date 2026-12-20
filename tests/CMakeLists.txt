include(GoogleTest)

add_executable(LunarisTests
    api_contract.test.cpp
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

# Each public header must compile as the first include in a translation unit.
set(lunaris_public_headers
    buffer container coroutine declarations error exact_integer function object
    script_result size state table type variable
)
set(lunaris_header_sources)
foreach(header IN LISTS lunaris_public_headers)
    set(source "${CMAKE_CURRENT_BINARY_DIR}/headers/${header}.cpp")
    file(GENERATE OUTPUT "${source}" CONTENT "#include <lunaris/${header}.h>\n")
    list(APPEND lunaris_header_sources "${source}")
endforeach()
add_library(LunarisHeaderChecks OBJECT ${lunaris_header_sources})
target_link_libraries(LunarisHeaderChecks PRIVATE Lunaris::Lunaris)
