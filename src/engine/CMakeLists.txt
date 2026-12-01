find_package(nlohmann_json 3.11 REQUIRED)

add_library(yyjson STATIC "${PROJECT_SOURCE_DIR}/third_party/yyjson/yyjson.c")
target_include_directories(yyjson PUBLIC "${PROJECT_SOURCE_DIR}/third_party/yyjson")

set(service_catalog "${CMAKE_CURRENT_SOURCE_DIR}/../shared/cost_families.json")
set_property(DIRECTORY APPEND PROPERTY CMAKE_CONFIGURE_DEPENDS "${service_catalog}")
file(READ "${service_catalog}" PROLOGUE_SERVICE_FAMILIES)
configure_file(core/performance/families.hpp.in generated/core/performance/families.hpp @ONLY)

add_library(prologue_contracts STATIC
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
    core/templates/production.cpp
    core/templates/entries.cpp
    core/templates/library.cpp
    core/templates/bindings.cpp
    core/templates/interface.cpp
    core/templates/local.cpp
    core/templates/families.cpp
    core/templates/selection.cpp
    core/templates/supplement.cpp
    core/templates/validation.cpp
    core/templates/instance.cpp
)
target_include_directories(prologue_core PUBLIC "${CMAKE_CURRENT_SOURCE_DIR}" PRIVATE "${CMAKE_CURRENT_BINARY_DIR}/generated")
# Both evaluators use separate binary64 multiplication and addition before rounding nanoseconds.
set_source_files_properties(core/performance/service_model.cpp PROPERTIES COMPILE_OPTIONS "-ffp-contract=off")
target_link_libraries(prologue_core PUBLIC nlohmann_json::nlohmann_json prologue_graph)

add_library(prologue_sglang
    adapters/registry.cpp
    adapters/sglang/templates.cpp
    adapters/sglang/workers.cpp
    adapters/sglang/actions.cpp
    adapters/sglang/serving.cpp
)
target_link_libraries(prologue_sglang PUBLIC prologue_core)

add_executable(prologue tools/main.cpp tools/commands.cpp tools/execution_trace.cpp tools/serving.cpp)
target_link_libraries(prologue PRIVATE prologue_sglang)

# Local verification expands supplied native actions without running the serving controller.
add_executable(prologue_local_graphs tools/local_graphs.cpp)
target_link_libraries(prologue_local_graphs PRIVATE prologue_sglang)
foreach(executable prologue prologue_local_graphs)
    target_link_options(${executable} PRIVATE -static -pthread)
endforeach()
foreach(target prologue_contracts prologue_graph prologue_core prologue_sglang prologue prologue_local_graphs)
    target_compile_options(${target} PRIVATE -Wall -Wextra -Wpedantic -Wconversion -Wshadow)
endforeach()

file(GLOB_RECURSE engine_inputs CONFIGURE_DEPENDS
    "${CMAKE_CURRENT_SOURCE_DIR}/core/*.cpp" "${CMAKE_CURRENT_SOURCE_DIR}/core/*.hpp"
    "${CMAKE_CURRENT_SOURCE_DIR}/adapters/*.cpp" "${CMAKE_CURRENT_SOURCE_DIR}/adapters/*.hpp"
    "${CMAKE_CURRENT_SOURCE_DIR}/tools/*.cpp" "${CMAKE_CURRENT_SOURCE_DIR}/tools/*.hpp")
list(APPEND engine_inputs "${PROJECT_SOURCE_DIR}/CMakeLists.txt" "${CMAKE_CURRENT_SOURCE_DIR}/CMakeLists.txt"
    "${PROJECT_SOURCE_DIR}/third_party/yyjson/yyjson.c"
    "${PROJECT_SOURCE_DIR}/third_party/yyjson/yyjson.h" "${service_catalog}")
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
    find_package(Python3 3.10 REQUIRED COMPONENTS Interpreter)
    set(audit_header "${CMAKE_BINARY_DIR}/stage1_headers.hpp")
    configure_file(tests/stage1_headers.hpp "${audit_header}" COPYONLY)
    file(GLOB_RECURSE contract_headers CONFIGURE_DEPENDS core/contracts/*.hpp core/graph/*.hpp)
    add_custom_command(OUTPUT "${audit_header}.gch" "${audit_header}.includes"
        COMMAND "${CMAKE_COMMAND}" "-Dcompiler=${CMAKE_CXX_COMPILER}" "-Dsource=${CMAKE_CURRENT_SOURCE_DIR}"
            "-Dheader=${audit_header}" "-Dheaders=${contract_headers}" -P "${CMAKE_CURRENT_SOURCE_DIR}/tests/header_audit.cmake"
        DEPENDS "${audit_header}" ${contract_headers} tests/header_audit.cmake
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
endif()
