cmake_minimum_required(VERSION 3.20)

if(CMAKE_SOURCE_DIR STREQUAL CMAKE_CURRENT_SOURCE_DIR)
    project(prologue_probe_tests LANGUAGES CXX)

    set(CMAKE_CXX_STANDARD 23)
    set(CMAKE_CXX_STANDARD_REQUIRED ON)
    set(CMAKE_CXX_EXTENSIONS OFF)

    set(PROLOGUE_SANITIZER "none" CACHE STRING "Sanitizer preset: none, asan_ubsan, tsan")
    set_property(CACHE PROLOGUE_SANITIZER PROPERTY STRINGS none asan_ubsan tsan)
    set(PROLOGUE_ASCEND_INCLUDE_DIR "" CACHE PATH "Optional Ascend CANN include directory for observer probe")

    if(PROLOGUE_SANITIZER STREQUAL "asan_ubsan")
        add_compile_options(-fsanitize=address,undefined -fno-omit-frame-pointer)
        add_link_options(-fsanitize=address,undefined)
    elseif(PROLOGUE_SANITIZER STREQUAL "tsan")
        add_compile_options(-fsanitize=thread -fno-omit-frame-pointer)
        add_link_options(-fsanitize=thread)
    elseif(NOT PROLOGUE_SANITIZER STREQUAL "none")
        message(FATAL_ERROR "Unsupported PROLOGUE_SANITIZER: ${PROLOGUE_SANITIZER}")
    endif()

    enable_testing()
endif()

find_package(Threads REQUIRED)
set(probe_warnings -Wall -Wextra -Wpedantic -Wconversion -Wshadow)
get_filename_component(PROLOGUE_ASCEND_PROBE_DIR "${CMAKE_CURRENT_SOURCE_DIR}/../../src/probes/ascend" ABSOLUTE)

add_executable(runtime_timing_test runtime_timing_test.cpp "${PROLOGUE_ASCEND_PROBE_DIR}/runtime_timing.cpp")
target_include_directories(runtime_timing_test PRIVATE "${PROLOGUE_ASCEND_PROBE_DIR}")
target_compile_definitions(runtime_timing_test PRIVATE PROLOGUE_TIMING_TEST)
target_compile_options(runtime_timing_test PRIVATE ${probe_warnings})
target_link_libraries(runtime_timing_test PRIVATE Threads::Threads)
add_test(NAME runtime_timing_test COMMAND "${CMAKE_COMMAND}" -E env "LD_PRELOAD=" "$<TARGET_FILE:runtime_timing_test>")

add_executable(timing_op_mark_store_test timing_op_mark_store_test.cpp)
target_include_directories(timing_op_mark_store_test PRIVATE "${PROLOGUE_ASCEND_PROBE_DIR}")
target_compile_definitions(timing_op_mark_store_test PRIVATE PROLOGUE_OP_MARK_TEST)
target_compile_options(timing_op_mark_store_test PRIVATE ${probe_warnings})
target_link_libraries(timing_op_mark_store_test PRIVATE Threads::Threads)
add_test(NAME timing_op_mark_store_test COMMAND "${CMAKE_COMMAND}" -E env "LD_PRELOAD=" "$<TARGET_FILE:timing_op_mark_store_test>")

if(PROLOGUE_ASCEND_INCLUDE_DIR)
    # Sanitizers need their own dlsym during initialization, before the tested hooks run.
    file(GENERATE OUTPUT "${CMAKE_CURRENT_BINARY_DIR}/test-observer.map" CONTENT "{ local: dlsym; };\n")
    add_library(test_ascend_observer SHARED
        "${PROLOGUE_ASCEND_PROBE_DIR}/native_calls.cpp"
        "${PROLOGUE_ASCEND_PROBE_DIR}/runtime_timing.cpp"
        "${PROLOGUE_ASCEND_PROBE_DIR}/thread_activity.cpp")
    target_include_directories(test_ascend_observer PRIVATE "${PROLOGUE_ASCEND_PROBE_DIR}")
    target_include_directories(test_ascend_observer SYSTEM PRIVATE "${PROLOGUE_ASCEND_INCLUDE_DIR}")
    target_link_libraries(test_ascend_observer PRIVATE ${CMAKE_DL_LIBS} Threads::Threads)
    target_compile_options(test_ascend_observer PRIVATE ${probe_warnings})
    target_link_options(test_ascend_observer PRIVATE
        "LINKER:--version-script=${CMAKE_CURRENT_BINARY_DIR}/test-observer.map")

    add_library(test_ascend_hal SHARED ascend_hal_stub.cpp)
    set_target_properties(test_ascend_hal PROPERTIES OUTPUT_NAME ascend_hal)
    add_executable(native_calls_test native_calls_test.cpp)
    add_dependencies(native_calls_test test_ascend_hal)
    foreach(target test_ascend_hal native_calls_test)
        target_include_directories(${target} SYSTEM PRIVATE "${PROLOGUE_ASCEND_INCLUDE_DIR}")
        target_compile_options(${target} PRIVATE ${probe_warnings})
    endforeach()
    target_link_libraries(native_calls_test PRIVATE test_ascend_observer test_ascend_hal Threads::Threads)
    target_link_options(native_calls_test PRIVATE "LINKER:--no-as-needed")
    add_test(NAME native_calls_test COMMAND "${CMAKE_COMMAND}" -E env
        "LD_PRELOAD=" "LD_LIBRARY_PATH=$<TARGET_FILE_DIR:test_ascend_hal>" "$<TARGET_FILE:native_calls_test>")
endif()
