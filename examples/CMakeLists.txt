# Jedes Example ist eine Quelldatei mit dem Namen des Examples. Es wird gebaut
# und als Test registriert, damit ctest (und die CI) es ausfuehrt. Es gilt als
# bestanden, wenn das Programm mit 0 endet.
function(lunaris_add_example name)
    add_executable(example_${name} ${name}.cpp)
    target_link_libraries(example_${name} PRIVATE Lunaris::Lunaris)
    set_target_properties(example_${name} PROPERTIES CXX_EXTENSIONS OFF)
    target_compile_options(example_${name} PRIVATE
        $<$<CXX_COMPILER_ID:MSVC>:/W4>
        $<$<NOT:$<CXX_COMPILER_ID:MSVC>>:-Wall -Wextra -Wpedantic>
    )
    add_test(NAME Example.${name} COMMAND example_${name})
endfunction()

lunaris_add_example(open_libraries)
lunaris_add_example(script)
lunaris_add_example(script_file)
lunaris_add_example(sandbox)
lunaris_add_example(get_values)
lunaris_add_example(call_function)
lunaris_add_example(variable)
lunaris_add_example(set_function)
lunaris_add_example(table)
lunaris_add_example(coroutine)
lunaris_add_example(user_type)
lunaris_add_example(allocator)
lunaris_add_example(containers)
lunaris_add_example(object)
lunaris_add_example(declarations)
lunaris_add_example(extended_values)
