cmake_minimum_required(VERSION 3.20)
if(CMAKE_CURRENT_SOURCE_DIR STREQUAL CMAKE_SOURCE_DIR)
    project(prologue LANGUAGES C CXX)
    set(CMAKE_CXX_STANDARD 23)
    set(CMAKE_CXX_STANDARD_REQUIRED ON)
    set(CMAKE_CXX_EXTENSIONS OFF)
    set(CMAKE_EXPORT_COMPILE_COMMANDS ON)
    set(CMAKE_RUNTIME_OUTPUT_DIRECTORY "${CMAKE_BINARY_DIR}")
    include(CTest)
endif()
get_filename_component(prologue_root "${CMAKE_CURRENT_SOURCE_DIR}/../.." ABSOLUTE)

option(PROLOGUE_SANITIZE "Use dynamic executables for ASan and UBSan verification" OFF)

add_compile_options(-fstack-protector-strong -ftrivial-auto-var-init=zero -fstack-clash-protection
    "$<$<CONFIG:Release>:-U_FORTIFY_SOURCE;-D_FORTIFY_SOURCE=3>")
set(dynamic_hardening -Wl,-z,relro,-z,now,-z,noexecstack)

find_package(nlohmann_json 3.11 REQUIRED)

add_library(yyjson STATIC "${prologue_root}/third_party/yyjson/yyjson.c")
target_include_directories(yyjson PUBLIC "${prologue_root}/third_party/yyjson")

set(service_catalog "${CMAKE_CURRENT_SOURCE_DIR}/../shared/cost_families.json")
set_property(DIRECTORY APPEND PROPERTY CMAKE_CONFIGURE_DEPENDS "${service_catalog}")
file(READ "${service_catalog}" PROLOGUE_SERVICE_FAMILIES)
file(SHA256 "${service_catalog}" service_catalog_digest)
configure_file(core/performance/families.hpp.in generated/core/performance/families.hpp @ONLY)

set(sglang_catalog "${CMAKE_CURRENT_SOURCE_DIR}/../shared/sglang_contract.json")
set(sglang_embedding "${CMAKE_CURRENT_SOURCE_DIR}/adapters/sglang/contract_bytes.hpp.in")
set_property(DIRECTORY APPEND PROPERTY CMAKE_CONFIGURE_DEPENDS "${sglang_catalog}" "${sglang_embedding}")
file(READ "${sglang_catalog}" sglang_catalog_hex HEX)
string(REGEX REPLACE "(..)" "0x\\1," sglang_contract_hex "${sglang_catalog_hex}")
configure_file("${sglang_embedding}" generated/adapters/sglang/contract_bytes.hpp @ONLY)

add_library(prologue_contracts STATIC
    core/contracts/diagnostic.cpp
    core/contracts/json.cpp
    core/contracts/sha256.cpp
    core/contracts/expression.cpp
    core/contracts/serving.cpp
)
target_include_directories(prologue_contracts PUBLIC "${CMAKE_CURRENT_SOURCE_DIR}")
target_link_libraries(prologue_contracts PRIVATE yyjson)

add_library(prologue_graph STATIC
    core/graph/reachability.cpp
    core/graph/types.cpp
    core/graph/state.cpp
    core/graph/observation.cpp
    core/graph/graph.cpp
    core/graph/projection.cpp
)
target_link_libraries(prologue_graph PUBLIC prologue_contracts)

add_library(prologue_templates STATIC
    core/templates/evidence_gaps.cpp
    core/templates/expand_action.cpp
    core/templates/production.cpp
    core/templates/entries.cpp
    core/templates/library.cpp
    core/templates/bindings.cpp
    core/templates/interface.cpp
    core/templates/identity.cpp
    core/templates/guard.cpp
    core/templates/member_map.cpp
    core/templates/local.cpp
    core/templates/selection.cpp
    core/templates/validation.cpp
    core/templates/instance.cpp
)
target_link_libraries(prologue_templates PUBLIC prologue_graph)

add_library(prologue_execution STATIC
    core/serving/execution/fixed_graph.cpp
    core/serving/execution/timeline.cpp
    core/serving/execution/timing.cpp
    core/serving/execution/poll_margins.cpp
    core/serving/resources/kv_pool.cpp
    core/serving/resources/service.cpp
    core/serving/resources/slot_pool.cpp
    core/serving/resources/prefix_index.cpp
    core/serving/execution/dependencies.cpp
)
target_link_libraries(prologue_execution PUBLIC prologue_graph)

add_library(prologue_output STATIC
    tools/publication.cpp
    tools/execution_trace.cpp
)
target_link_libraries(prologue_output PUBLIC prologue_execution)

add_library(prologue_performance_legacy STATIC
    core/legacy/json_io.cpp
    core/performance/service_model.cpp
    core/performance/work_costs.cpp
    core/performance/work_features.cpp
    core/performance/legacy_cost_bridge.cpp
)
target_include_directories(prologue_performance_legacy PRIVATE "${CMAKE_CURRENT_BINARY_DIR}/generated")
# Both evaluators use separate binary64 multiplication and addition before rounding nanoseconds.
set_source_files_properties(core/performance/service_model.cpp PROPERTIES COMPILE_OPTIONS "-ffp-contract=off")
target_link_libraries(prologue_performance_legacy PRIVATE nlohmann_json::nlohmann_json prologue_templates prologue_execution)

find_package(Threads REQUIRED)

add_library(prologue_core STATIC
    core/serving/controller/control_peer.cpp
    core/serving/controller/worker_protocol.cpp
    tools/job_protocol.cpp
    core/serving/controller/native.cpp
    core/serving/controller/cpu_messages.cpp
    core/serving/controller/delivery.cpp
    core/serving/execution/communication.cpp
    core/serving/session.cpp
    core/serving/service_times.cpp
    core/serving/execution_inputs.cpp
    core/serving/sglang_session.cpp
    tools/serving.cpp
)
target_link_libraries(prologue_core PRIVATE Threads::Threads prologue_sglang prologue_performance_legacy prologue_output)

add_library(prologue_sglang STATIC
    adapters/registry.cpp
    adapters/sglang/contract.cpp
    adapters/sglang/templates.cpp
    adapters/sglang/workers.cpp
    adapters/sglang/actions.cpp
)
target_link_libraries(prologue_sglang PUBLIC prologue_templates)
target_include_directories(prologue_sglang PRIVATE "${CMAKE_CURRENT_BINARY_DIR}/generated")

add_library(prologue_cli OBJECT tools/main.cpp tools/commands.cpp)
target_link_libraries(prologue_cli PUBLIC prologue_core prologue_sglang prologue_output prologue_performance_legacy)

# Local verification expands supplied native actions without running the serving controller.
add_library(prologue_local_cli OBJECT tools/local_graphs.cpp)
target_link_libraries(prologue_local_cli PUBLIC prologue_sglang prologue_output)

foreach(executable prologue prologue_local_graphs)
    if(executable STREQUAL "prologue")
        set(objects prologue_cli)
    else()
        set(objects prologue_local_cli)
    endif()
    add_executable(${executable})
    target_link_libraries(${executable} PRIVATE ${objects})
    target_link_options(${executable} PRIVATE ${dynamic_hardening})
    set_target_properties(${executable} PROPERTIES RUNTIME_OUTPUT_DIRECTORY "${CMAKE_BINARY_DIR}/engine-linked/dynamic")

    add_executable(${executable}_static)
    target_link_libraries(${executable}_static PRIVATE ${objects})
    if(PROLOGUE_SANITIZE)
        target_link_options(${executable}_static PRIVATE ${dynamic_hardening})
    else()
        target_link_options(${executable}_static PRIVATE -static -pthread)
    endif()
    set_target_properties(${executable}_static PROPERTIES RUNTIME_OUTPUT_DIRECTORY "${CMAKE_BINARY_DIR}/engine-linked")
    add_dependencies(${executable} ${executable}_static)
endforeach()

foreach(target prologue_contracts prologue_graph prologue_templates prologue_execution prologue_output
               prologue_core prologue_sglang prologue_cli prologue_local_cli prologue_performance_legacy)
    target_compile_options(${target} PRIVATE -Wall -Wextra -Wpedantic -Wconversion -Wshadow -Werror)
endforeach()

file(GLOB_RECURSE engine_inputs CONFIGURE_DEPENDS
    "${CMAKE_CURRENT_SOURCE_DIR}/core/*.cpp" "${CMAKE_CURRENT_SOURCE_DIR}/core/*.hpp"
    "${CMAKE_CURRENT_SOURCE_DIR}/adapters/*.cpp" "${CMAKE_CURRENT_SOURCE_DIR}/adapters/*.hpp"
    "${CMAKE_CURRENT_SOURCE_DIR}/tools/*.cpp" "${CMAKE_CURRENT_SOURCE_DIR}/tools/*.hpp")
list(APPEND engine_inputs "${prologue_root}/CMakeLists.txt" "${CMAKE_CURRENT_SOURCE_DIR}/CMakeLists.txt"
    "${prologue_root}/third_party/yyjson/yyjson.c"
    "${prologue_root}/third_party/yyjson/yyjson.h" "${service_catalog}" "${sglang_catalog}" "${sglang_embedding}")
set_property(DIRECTORY APPEND PROPERTY CMAKE_CONFIGURE_DEPENDS "${engine_inputs}")
set(build_hashes "")
foreach(source IN LISTS engine_inputs)
    file(SHA256 "${source}" source_hash)
    string(APPEND build_hashes "${source_hash}")
endforeach()
string(SHA256 prologue_source_hash "${build_hashes}")
set(prologue_build_id
    "${CMAKE_SYSTEM_NAME}-${CMAKE_SYSTEM_PROCESSOR}-${CMAKE_CXX_COMPILER_ID}-${CMAKE_CXX_COMPILER_VERSION}-${CMAKE_BUILD_TYPE}-${prologue_source_hash}")
foreach(target prologue_cli prologue_local_cli)
    target_compile_definitions(${target} PRIVATE PROLOGUE_BUILD_ID="${prologue_build_id}"
        PROLOGUE_COST_FAMILIES_DIGEST="${service_catalog_digest}")
endforeach()
foreach(executable prologue prologue_local_graphs)
    set(published "${CMAKE_BINARY_DIR}/${executable}")
    add_custom_command(TARGET ${executable}_static POST_BUILD
        BYPRODUCTS "${published}"
        COMMAND "${CMAKE_COMMAND}" -E rm -f "${published}.new"
        COMMAND "${CMAKE_COMMAND}" -E copy "$<TARGET_FILE:${executable}_static>" "${published}.new"
        COMMAND chmod 0555 "${published}.new"
        COMMAND "${CMAKE_COMMAND}" -E rename "${published}.new" "${published}"
        VERBATIM
    )
endforeach()

if(BUILD_TESTING)
    find_package(Python3 3.11 REQUIRED COMPONENTS Interpreter)
    if(PROLOGUE_SANITIZE)
        execute_process(COMMAND "${CMAKE_C_COMPILER}" -print-file-name=libasan.so
            OUTPUT_VARIABLE asan_preload OUTPUT_STRIP_TRAILING_WHITESPACE COMMAND_ERROR_IS_FATAL ANY)
        set(sanitizer_env "PROLOGUE_TEST_ASAN_PRELOAD=${asan_preload}")
    endif()
    set(audit_header "${CMAKE_BINARY_DIR}/stage1_headers.hpp")
    configure_file(tests/stage1_headers.hpp "${audit_header}" COPYONLY)
    file(GLOB_RECURSE contract_headers CONFIGURE_DEPENDS
        core/contracts/*.hpp core/graph/*.hpp core/templates/*.hpp adapters/*.hpp
        core/serving/*.hpp tools/*.hpp)
    file(GLOB_RECURSE clean_sources CONFIGURE_DEPENDS
        core/contracts/*.cpp core/graph/*.cpp core/templates/*.cpp adapters/*.cpp
        core/serving/*.cpp tools/*.cpp)
    list(APPEND contract_headers "${CMAKE_CURRENT_SOURCE_DIR}/core/performance/legacy_cost_bridge.hpp")
    list(APPEND clean_sources "${CMAKE_CURRENT_SOURCE_DIR}/tests/stage3_timeline.cpp")
    set(audit_script "${CMAKE_CURRENT_SOURCE_DIR}/tests/header_audit.cmake")
    set(audit_command "${CMAKE_COMMAND}" "-Dcompiler=${CMAKE_CXX_COMPILER}"
        "-Dsource=${CMAKE_CURRENT_SOURCE_DIR}" "-Dgenerated=${CMAKE_CURRENT_BINARY_DIR}/generated"
        "-Dcodec_include=${prologue_root}/third_party/yyjson")
    file(MAKE_DIRECTORY "${CMAKE_CURRENT_BINARY_DIR}/audit")
    set(audit_traces)
    foreach(input IN LISTS contract_headers clean_sources)
        file(RELATIVE_PATH name "${CMAKE_CURRENT_SOURCE_DIR}" "${input}")
        string(REPLACE "/" "_" stem "${name}")
        set(audit_trace "${CMAKE_CURRENT_BINARY_DIR}/audit/${stem}.includes")
        list(APPEND audit_traces "${audit_trace}")
        add_custom_command(OUTPUT "${audit_trace}"
            COMMAND ${audit_command} "-Dinput=${input}" "-Doutput=${audit_trace}" -P "${audit_script}"
            DEPENDS "${input}" ${contract_headers} "${audit_script}"
                "${prologue_root}/third_party/yyjson/yyjson.h"
                "${CMAKE_CURRENT_BINARY_DIR}/generated/adapters/sglang/contract_bytes.hpp"
            COMMENT "Audit ${name}" VERBATIM)
    endforeach()
    list(LENGTH contract_headers audit_headers)
    list(LENGTH clean_sources audit_sources)
    add_custom_command(OUTPUT "${audit_header}.gch" "${audit_header}.includes"
        COMMAND ${audit_command} "-Dheader=${audit_header}" "-Dtraces=${audit_traces}"
            "-Dheader_count=${audit_headers}" "-Dsource_count=${audit_sources}" -P "${audit_script}"
        DEPENDS "${audit_header}" ${audit_traces} "${audit_script}" VERBATIM)
    add_custom_target(stage1_header_check DEPENDS "${audit_header}.gch" "${audit_header}.includes")
    add_executable(stage3_timeline tests/stage3_timeline.cpp)
    set_target_properties(stage3_timeline PROPERTIES RUNTIME_OUTPUT_DIRECTORY "${CMAKE_BINARY_DIR}")
    target_link_libraries(stage3_timeline PRIVATE prologue_core prologue_execution prologue_output)

    add_executable(stage1_contracts_test tests/stage1_contracts.cpp)
    add_dependencies(stage1_contracts_test stage1_header_check)
    target_link_libraries(stage1_contracts_test PRIVATE prologue_output)
    foreach(suite codec_digest graph_trace native_runner)
        add_test(NAME stage1_${suite}
            COMMAND "${CMAKE_COMMAND}" -E env
                "PYTHONPATH=${prologue_root}/src/python"
                "PYTHONDONTWRITEBYTECODE=1"
                ${sanitizer_env}
                "TMPDIR=${CMAKE_BINARY_DIR}"
                "${Python3_EXECUTABLE}" "${CMAKE_CURRENT_SOURCE_DIR}/tests/stage1.py"
                "${suite}" "${CMAKE_BINARY_DIR}" "${CMAKE_CXX_COMPILER}")
    endforeach()

    add_executable(stage2_templates_consumer tests/stage2_templates.cpp)
    target_link_libraries(stage2_templates_consumer PRIVATE prologue_templates)
    add_executable(stage2_sglang_consumer tests/stage2_sglang.cpp)
    target_link_libraries(stage2_sglang_consumer PRIVATE prologue_sglang)
    foreach(target stage1_contracts_test stage2_templates_consumer stage2_sglang_consumer stage3_timeline)
        set_target_properties(${target} PROPERTIES RUNTIME_OUTPUT_DIRECTORY "${CMAKE_BINARY_DIR}")
        if(PROLOGUE_SANITIZE)
            target_link_options(${target} PRIVATE ${dynamic_hardening})
        else()
            target_link_options(${target} PRIVATE -static)
        endif()
        target_compile_options(${target} PRIVATE -Wall -Wextra -Wpedantic -Wconversion -Wshadow -Werror)
    endforeach()
    foreach(suite template_closure sglang_contract)
        add_test(NAME stage2_${suite}
            COMMAND "${CMAKE_COMMAND}" -E env
                "PYTHONPATH=${prologue_root}/src/python"
                "PYTHONDONTWRITEBYTECODE=1"
                ${sanitizer_env}
                "TMPDIR=${CMAKE_BINARY_DIR}"
                "${Python3_EXECUTABLE}" "${CMAKE_CURRENT_SOURCE_DIR}/tests/stage2.py" "${suite}" "${CMAKE_BINARY_DIR}")
    endforeach()
    add_library(stage3_io_barrier SHARED tests/stage3_io_barrier.c)
    target_link_libraries(stage3_io_barrier PRIVATE ${CMAKE_DL_LIBS})
    target_link_options(stage3_io_barrier PRIVATE ${dynamic_hardening})
    add_dependencies(stage3_timeline stage3_io_barrier prologue)
    target_compile_options(stage3_io_barrier PRIVATE -Wall -Wextra -Werror)
    foreach(suite resident_jobs timeline_and_gaps)
        add_test(NAME stage3_${suite}
            COMMAND "${CMAKE_COMMAND}" -E env
                "PYTHONPATH=${prologue_root}/src/python"
                "PYTHONDONTWRITEBYTECODE=1"
                ${sanitizer_env}
                "${Python3_EXECUTABLE}" "${CMAKE_CURRENT_SOURCE_DIR}/tests/stage3.py" "${suite}" "${CMAKE_BINARY_DIR}")
    endforeach()
endif()
