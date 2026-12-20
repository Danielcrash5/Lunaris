file(MAKE_DIRECTORY "${WORK}")
execute_process(COMMAND "${GENERATOR}" "${WORK}/bindings.luau"
    RESULT_VARIABLE generated)
if(NOT generated EQUAL 0)
    message(FATAL_ERROR "Declaration generation failed")
endif()
file(COPY "${SOURCES}/good.luau" "${SOURCES}/bad.luau" DESTINATION "${WORK}")
execute_process(COMMAND "${ANALYZER}" --mode=strict "${WORK}/good.luau"
    RESULT_VARIABLE good OUTPUT_VARIABLE goodOut ERROR_VARIABLE goodErr)
if(NOT good EQUAL 0)
    message(FATAL_ERROR "Valid script rejected: ${goodOut} ${goodErr}")
endif()
execute_process(COMMAND "${ANALYZER}" --mode=strict "${WORK}/bad.luau"
    RESULT_VARIABLE bad OUTPUT_VARIABLE badOut ERROR_VARIABLE badErr)
if(bad EQUAL 0 OR NOT "${badOut}${badErr}" MATCHES "TypeError"
   OR NOT "${badOut}${badErr}" MATCHES "read-only"
   OR NOT "${badOut}${badErr}" MATCHES "overloads")
    message(FATAL_ERROR "Expected a type error: ${badOut} ${badErr}")
endif()
