function(audit_includes trace context)
    string(REPLACE "\n" ";" lines "${trace}")
    foreach(line IN LISTS lines)
        if(line MATCHES "nlohmann/|core/legacy/|warning:" OR line MATCHES "^\\.+ .*/(format|print)$")
            message(FATAL_ERROR "${context}:\n${line}")
        endif()
    endforeach()
endfunction()

execute_process(
    COMMAND "${compiler}" -std=c++23 -Wall -Wextra -Wpedantic -Wconversion -Wshadow -Werror
        -H -I "${source}" -x c++-header "${header}" -o "${header}.gch"
    RESULT_VARIABLE status ERROR_VARIABLE includes
)
file(WRITE "${header}.includes" "${includes}")
if(NOT status EQUAL 0)
    message(FATAL_ERROR "Standalone header audit failed:\n${includes}")
endif()
audit_includes("${includes}" "Standalone header audit failed")

foreach(public_header IN LISTS headers)
    file(RELATIVE_PATH include_name "${source}" "${public_header}")
    file(WRITE "${header}.cpp" "#include \"${include_name}\"\n")
    execute_process(
        COMMAND "${compiler}" -std=c++23 -Wall -Wextra -Wpedantic -Wconversion -Wshadow -Werror
            -fsyntax-only -H -I "${source}" "${header}.cpp"
        RESULT_VARIABLE status ERROR_VARIABLE standalone
    )
    file(APPEND "${header}.includes" "\n${include_name} (-fsyntax-only -H)\n${standalone}")
    if(NOT status EQUAL 0)
        message(FATAL_ERROR "Standalone header audit failed for ${include_name}:\n${standalone}")
    endif()
    audit_includes("${standalone}" "Standalone header audit failed for ${include_name}")
endforeach()

foreach(clean_source IN LISTS sources)
    file(RELATIVE_PATH source_name "${source}" "${clean_source}")
    execute_process(
        COMMAND "${compiler}" -std=c++23 -Wall -Wextra -Wpedantic -Wconversion -Wshadow -Werror
            -fsyntax-only -H -I "${source}" -I "${generated}" -I "${codec_include}" "${clean_source}"
        RESULT_VARIABLE status ERROR_VARIABLE standalone
    )
    file(APPEND "${header}.includes" "\n${source_name} (clean-room source -fsyntax-only -H)\n${standalone}")
    if(NOT status EQUAL 0)
        message(FATAL_ERROR "Clean-room source audit failed for ${source_name}:\n${standalone}")
    endif()
    audit_includes("${standalone}" "Clean-room source audit failed for ${source_name}")
endforeach()
