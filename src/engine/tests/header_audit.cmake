execute_process(
    COMMAND "${compiler}" -std=c++23 -Wall -Wextra -Wpedantic -Wconversion -Wshadow
        -H -I "${source}" -x c++-header "${header}" -o "${header}.gch"
    RESULT_VARIABLE status ERROR_VARIABLE includes
)
file(WRITE "${header}.includes" "${includes}")
if(NOT status EQUAL 0 OR includes MATCHES "nlohmann/|warning:")
    message(FATAL_ERROR "Standalone Stage 1 header audit failed:\n${includes}")
endif()

foreach(public_header IN LISTS headers)
    file(RELATIVE_PATH include_name "${source}" "${public_header}")
    file(WRITE "${header}.cpp" "#include \"${include_name}\"\n")
    execute_process(
        COMMAND "${compiler}" -std=c++23 -Wall -Wextra -Wpedantic -Wconversion -Wshadow
            -fsyntax-only -H -I "${source}" "${header}.cpp"
        RESULT_VARIABLE status ERROR_VARIABLE standalone
    )
    file(APPEND "${header}.includes" "\n${include_name} (-fsyntax-only -H)\n${standalone}")
    if(NOT status EQUAL 0 OR standalone MATCHES "nlohmann/|warning:")
        message(FATAL_ERROR "Standalone Stage 1 header audit failed for ${include_name}:\n${standalone}")
    endif()
endforeach()
