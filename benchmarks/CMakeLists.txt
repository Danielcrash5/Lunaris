# Jeder Benchmark ist eine Quelldatei mit dem Namen des Benchmarks. Er wird
# gebaut, aber nicht als Test registriert: Messungen sind keine
# Bestanden/Nicht-bestanden-Pruefung, und sie laufen nicht in der CI (Rauschen
# auf geteilten Runnern). benchmark_main liefert main().
function(lunaris_add_benchmark name)
    add_executable(benchmark_${name} ${name}.cpp)
    target_link_libraries(benchmark_${name} PRIVATE
        Lunaris::Lunaris
        benchmark::benchmark_main
    )
    set_target_properties(benchmark_${name} PROPERTIES CXX_EXTENSIONS OFF)
    target_compile_options(benchmark_${name} PRIVATE
        $<$<CXX_COMPILER_ID:MSVC>:/W4>
        $<$<NOT:$<CXX_COMPILER_ID:MSVC>>:-Wall -Wextra -Wpedantic>
    )
endfunction()

lunaris_add_benchmark(variable)
lunaris_add_benchmark(function)
lunaris_add_benchmark(script_result)
lunaris_add_benchmark(callback)
lunaris_add_benchmark(table)
lunaris_add_benchmark(handle_script)
