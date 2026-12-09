# Jedes Example ist eine Quelldatei mit dem Namen des Examples. Es wird gebaut
# und als Test registriert, damit ctest (und die CI) es ausfuehrt. Es gilt als
# bestanden, wenn das Programm mit 0 endet.
function(lunaris_add_benchmark name)
    add_executable(benchmark_${name} ${name}.cpp)
    target_link_libraries(benchmark_${name} PRIVATE Lunaris::Lunaris)
    set_target_properties(benchmark_${name} PROPERTIES CXX_EXTENSIONS OFF)
    target_compile_options(benchmark_${name} PRIVATE
        $<$<CXX_COMPILER_ID:MSVC>:/W4>
        $<$<NOT:$<CXX_COMPILER_ID:MSVC>>:-Wall -Wextra -Wpedantic>
    )
endfunction()
