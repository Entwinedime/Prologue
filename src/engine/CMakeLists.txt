find_package(nlohmann_json 3.11 REQUIRED)

add_library(yyjson STATIC "${PROJECT_SOURCE_DIR}/third_party/yyjson/yyjson.c")
target_include_directories(yyjson PUBLIC "${PROJECT_SOURCE_DIR}/third_party/yyjson")

set(service_catalog "${CMAKE_CURRENT_SOURCE_DIR}/../shared/cost_families.json")
set_property(DIRECTORY APPEND PROPERTY CMAKE_CONFIGURE_DEPENDS "${service_catalog}")
file(READ "${service_catalog}" PROLOGUE_SERVICE_FAMILIES)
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

add_library(prologue_core STATIC
    core/legacy/json_io.cpp
    core/legacy/serving_io.cpp
    core/serving/controller/native.cpp
    core/serving/controller/cpu_messages.cpp
    core/serving/controller/delivery.cpp
    core/serving/resources/kv_pool.cpp
    core/serving/resources/service.cpp
    core/serving/resources/slot_pool.cpp
    core/serving/resources/prefix_index.cpp
    core/serving/execution/timeline.cpp
    core/serving/execution/timing.cpp
    core/serving/execution/dependencies.cpp
    core/serving/execution/communication.cpp
    core/serving/session.cpp
    core/serving/service_times.cpp
    core/serving/execution_inputs.cpp
    core/performance/service_model.cpp
    core/performance/work_costs.cpp
    core/performance/work_features.cpp
    core/serving/sglang_session.cpp
)
target_include_directories(prologue_core PUBLIC "${CMAKE_CURRENT_SOURCE_DIR}" PRIVATE "${CMAKE_CURRENT_BINARY_DIR}/generated")
# Both evaluators use separate binary64 multiplication and addition before rounding nanoseconds.
set_source_files_properties(core/performance/service_model.cpp PROPERTIES COMPILE_OPTIONS "-ffp-contract=off")
target_link_libraries(prologue_core PUBLIC nlohmann_json::nlohmann_json prologue_templates PRIVATE prologue_sglang)

add_library(prologue_sglang STATIC
    adapters/registry.cpp
    adapters/sglang/contract.cpp
    adapters/sglang/templates.cpp
    adapters/sglang/workers.cpp
    adapters/sglang/actions.cpp
)
target_link_libraries(prologue_sglang PUBLIC prologue_templates)
target_include_directories(prologue_sglang PRIVATE "${CMAKE_CURRENT_BINARY_DIR}/generated")

add_executable(prologue tools/main.cpp tools/commands.cpp tools/execution_trace.cpp tools/serving.cpp)
target_link_libraries(prologue PRIVATE prologue_core)

# Local verification expands supplied native actions without running the serving controller.
add_executable(prologue_local_graphs tools/local_graphs.cpp)
target_link_libraries(prologue_local_graphs PRIVATE prologue_sglang prologue_core)
foreach(executable prologue prologue_local_graphs)
    target_link_options(${executable} PRIVATE -static -pthread)
endforeach()
foreach(target prologue_contracts prologue_graph prologue_templates prologue_core prologue_sglang prologue prologue_local_graphs)
    target_compile_options(${target} PRIVATE -Wall -Wextra -Wpedantic -Wconversion -Wshadow)
endforeach()

file(GLOB_RECURSE engine_inputs CONFIGURE_DEPENDS
    "${CMAKE_CURRENT_SOURCE_DIR}/core/*.cpp" "${CMAKE_CURRENT_SOURCE_DIR}/core/*.hpp"
    "${CMAKE_CURRENT_SOURCE_DIR}/adapters/*.cpp" "${CMAKE_CURRENT_SOURCE_DIR}/adapters/*.hpp"
    "${CMAKE_CURRENT_SOURCE_DIR}/tools/*.cpp" "${CMAKE_CURRENT_SOURCE_DIR}/tools/*.hpp")
list(APPEND engine_inputs "${PROJECT_SOURCE_DIR}/CMakeLists.txt" "${CMAKE_CURRENT_SOURCE_DIR}/CMakeLists.txt"
    "${PROJECT_SOURCE_DIR}/third_party/yyjson/yyjson.c"
    "${PROJECT_SOURCE_DIR}/third_party/yyjson/yyjson.h" "${service_catalog}" "${sglang_catalog}" "${sglang_embedding}")
set_property(DIRECTORY APPEND PROPERTY CMAKE_CONFIGURE_DEPENDS "${engine_inputs}")
set(build_hashes "")
foreach(source IN LISTS engine_inputs)
    file(SHA256 "${source}" source_hash)
    string(APPEND build_hashes "${source_hash}")
endforeach()
string(SHA256 prologue_source_hash "${build_hashes}")
set(prologue_build_id
    "${CMAKE_SYSTEM_NAME}-${CMAKE_SYSTEM_PROCESSOR}-${CMAKE_CXX_COMPILER_ID}-${CMAKE_CXX_COMPILER_VERSION}-${CMAKE_BUILD_TYPE}-${prologue_source_hash}")
foreach(executable prologue prologue_local_graphs)
    target_compile_definitions(${executable} PRIVATE PROLOGUE_BUILD_ID="${prologue_build_id}")
    set_target_properties(${executable} PROPERTIES RUNTIME_OUTPUT_DIRECTORY "${CMAKE_BINARY_DIR}/engine-linked")
    set(published "${CMAKE_BINARY_DIR}/${executable}")
    add_custom_command(TARGET ${executable} POST_BUILD
        BYPRODUCTS "${published}"
        COMMAND "${CMAKE_COMMAND}" -E rm -f "${published}.new"
        COMMAND "${CMAKE_COMMAND}" -E copy "$<TARGET_FILE:${executable}>" "${published}.new"
        COMMAND chmod 0555 "${published}.new"
        COMMAND "${CMAKE_COMMAND}" -E rename "${published}.new" "${published}"
        VERBATIM
    )
endforeach()

if(BUILD_TESTING)
    find_package(Python3 3.11 REQUIRED COMPONENTS Interpreter)
    set(audit_header "${CMAKE_BINARY_DIR}/stage1_headers.hpp")
    configure_file(tests/stage1_headers.hpp "${audit_header}" COPYONLY)
    file(GLOB_RECURSE contract_headers CONFIGURE_DEPENDS
        core/contracts/*.hpp core/graph/*.hpp core/templates/*.hpp adapters/*.hpp)
    file(GLOB_RECURSE clean_sources CONFIGURE_DEPENDS
        core/contracts/*.cpp core/graph/*.cpp core/templates/*.cpp adapters/*.cpp)
    add_custom_command(OUTPUT "${audit_header}.gch" "${audit_header}.includes"
        COMMAND "${CMAKE_COMMAND}" "-Dcompiler=${CMAKE_CXX_COMPILER}" "-Dsource=${CMAKE_CURRENT_SOURCE_DIR}"
            "-Dheader=${audit_header}" "-Dheaders=${contract_headers}" "-Dsources=${clean_sources}"
            "-Dgenerated=${CMAKE_CURRENT_BINARY_DIR}/generated"
            "-Dcodec_include=${PROJECT_SOURCE_DIR}/third_party/yyjson"
            -P "${CMAKE_CURRENT_SOURCE_DIR}/tests/header_audit.cmake"
        DEPENDS "${audit_header}" ${contract_headers} ${clean_sources}
            "${PROJECT_SOURCE_DIR}/third_party/yyjson/yyjson.h"
            "${CMAKE_CURRENT_BINARY_DIR}/generated/adapters/sglang/contract_bytes.hpp" tests/header_audit.cmake
        VERBATIM
    )
    add_custom_target(stage1_header_check DEPENDS "${audit_header}.gch" "${audit_header}.includes")
    add_executable(stage1_contracts_test tests/stage1_contracts.cpp)
    add_dependencies(stage1_contracts_test stage1_header_check)
    target_link_libraries(stage1_contracts_test PRIVATE prologue_graph)
    target_compile_options(stage1_contracts_test PRIVATE -Wall -Wextra -Wpedantic -Wconversion -Wshadow)
    foreach(suite codec_digest graph_trace native_runner)
        add_test(NAME stage1_${suite}
            COMMAND "${CMAKE_COMMAND}" -E env
                "PYTHONPATH=${PROJECT_SOURCE_DIR}/src/python"
                "PYTHONDONTWRITEBYTECODE=1"
                "TMPDIR=${CMAKE_BINARY_DIR}"
                "${Python3_EXECUTABLE}" "${CMAKE_CURRENT_SOURCE_DIR}/tests/stage1.py"
                "${suite}" "${CMAKE_BINARY_DIR}" "${CMAKE_CXX_COMPILER}")
    endforeach()

    add_executable(stage2_templates_consumer tests/stage2_templates.cpp)
    target_link_libraries(stage2_templates_consumer PRIVATE prologue_sglang)
    add_executable(stage2_sglang_consumer tests/stage2_sglang.cpp)
    target_link_libraries(stage2_sglang_consumer PRIVATE prologue_sglang)
    foreach(target stage2_templates_consumer stage2_sglang_consumer)
        set_target_properties(${target} PROPERTIES RUNTIME_OUTPUT_DIRECTORY "${CMAKE_BINARY_DIR}")
        target_compile_options(${target} PRIVATE -Wall -Wextra -Wpedantic -Wconversion -Wshadow)
    endforeach()
    foreach(suite template_closure sglang_contract)
        add_test(NAME stage2_${suite}
            COMMAND "${CMAKE_COMMAND}" -E env
                "PYTHONPATH=${PROJECT_SOURCE_DIR}/src/python"
                "PYTHONDONTWRITEBYTECODE=1"
                "TMPDIR=${CMAKE_BINARY_DIR}"
                "${Python3_EXECUTABLE}" "${CMAKE_CURRENT_SOURCE_DIR}/tests/stage2.py" "${suite}" "${CMAKE_BINARY_DIR}")
    endforeach()
endif()
