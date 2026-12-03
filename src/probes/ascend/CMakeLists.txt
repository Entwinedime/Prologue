cmake_minimum_required(VERSION 3.20)
project(prologue_ascend LANGUAGES CXX)

set(CMAKE_CXX_STANDARD 23)
set(CMAKE_CXX_STANDARD_REQUIRED ON)
set(CMAKE_CXX_EXTENSIONS OFF)

find_package(Threads REQUIRED)
set(probe_warnings -Wall -Wextra -Wpedantic -Wconversion -Wshadow)

option(PROLOGUE_PROBE_TESTS_ONLY "Build runtime timing tests without the Ascend SDK" OFF)
if(NOT PROLOGUE_PROBE_TESTS_ONLY OR PROLOGUE_ASCEND_INCLUDE_DIR)
    # The bridge consumes only the SDK C ABI; model-selection and Torch workspace code are not part of observation.
    add_library(prologue_ascend_observer SHARED native_calls.cpp runtime_timing.cpp thread_activity.cpp)
    target_include_directories(prologue_ascend_observer SYSTEM PRIVATE "${PROLOGUE_ASCEND_INCLUDE_DIR}")
    target_link_libraries(prologue_ascend_observer PRIVATE ${CMAKE_DL_LIBS} Threads::Threads)
    target_compile_options(prologue_ascend_observer PRIVATE ${probe_warnings})
endif()

if(PROLOGUE_PROBE_TESTS_ONLY)
    enable_testing()
    add_executable(runtime_timing_test tests/runtime_timing_test.cpp runtime_timing.cpp)
    target_include_directories(runtime_timing_test PRIVATE "${CMAKE_CURRENT_SOURCE_DIR}")
    target_compile_definitions(runtime_timing_test PRIVATE PROLOGUE_TIMING_TEST)
    target_compile_options(runtime_timing_test PRIVATE ${probe_warnings})
    target_link_libraries(runtime_timing_test PRIVATE Threads::Threads)
    add_test(NAME runtime_timing_test COMMAND "${CMAKE_COMMAND}" -E env "LD_PRELOAD=" "$<TARGET_FILE:runtime_timing_test>")
    if(TARGET prologue_ascend_observer)
        # Sanitizers need their own dlsym during initialization, before the tested hooks run.
        file(GENERATE OUTPUT "${CMAKE_CURRENT_BINARY_DIR}/test-observer.map" CONTENT "{ local: dlsym; };\n")
        target_link_options(prologue_ascend_observer PRIVATE
            "LINKER:--version-script=${CMAKE_CURRENT_BINARY_DIR}/test-observer.map")
        add_library(test_ascend_hal SHARED tests/ascend_hal_stub.cpp)
        set_target_properties(test_ascend_hal PROPERTIES OUTPUT_NAME ascend_hal)
        add_executable(native_calls_test tests/native_calls_test.cpp)
        add_dependencies(native_calls_test test_ascend_hal)
        foreach(target test_ascend_hal native_calls_test)
            target_include_directories(${target} SYSTEM PRIVATE "${PROLOGUE_ASCEND_INCLUDE_DIR}")
            target_compile_options(${target} PRIVATE ${probe_warnings})
        endforeach()
        target_link_libraries(native_calls_test PRIVATE prologue_ascend_observer Threads::Threads)
        add_test(NAME native_calls_test COMMAND "${CMAKE_COMMAND}" -E env
            "LD_PRELOAD=" "LD_LIBRARY_PATH=$<TARGET_FILE_DIR:test_ascend_hal>" "$<TARGET_FILE:native_calls_test>")
    endif()
    return()
endif()

# Weight residency is loaded only by single-device workers whose native model exceeds their memory share.
execute_process(
    COMMAND python3 -c "import importlib.util, pathlib; print(pathlib.Path(importlib.util.find_spec('torch').origin).parent / 'share/cmake/Torch')"
    OUTPUT_VARIABLE torch_config OUTPUT_STRIP_TRAILING_WHITESPACE COMMAND_ERROR_IS_FATAL ANY)
find_package(Torch REQUIRED PATHS "${torch_config}")
find_library(ascend_runtime ascendcl REQUIRED PATHS "${PROLOGUE_ASCEND_INCLUDE_DIR}/../lib64")
add_library(prologue_ascend_weights SHARED weight_storage.cpp)
target_include_directories(prologue_ascend_weights SYSTEM PRIVATE "${PROLOGUE_ASCEND_INCLUDE_DIR}")
target_link_libraries(prologue_ascend_weights PRIVATE ${TORCH_LIBRARIES} ${ascend_runtime})
target_compile_options(prologue_ascend_weights PRIVATE ${probe_warnings})
