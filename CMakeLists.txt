cmake_minimum_required(VERSION 3.20)
project(prologue LANGUAGES C CXX)

set(CMAKE_CXX_STANDARD 23)
set(CMAKE_CXX_STANDARD_REQUIRED ON)
set(CMAKE_CXX_EXTENSIONS OFF)
set(CMAKE_EXPORT_COMPILE_COMMANDS ON)

set(CMAKE_RUNTIME_OUTPUT_DIRECTORY "${PROJECT_BINARY_DIR}")

set(PROLOGUE_SANITIZER "none" CACHE STRING "Sanitizer preset: none, asan_ubsan, tsan")
set_property(CACHE PROLOGUE_SANITIZER PROPERTY STRINGS none asan_ubsan tsan)
option(PROLOGUE_BUILD_PROBES "Build native probes and CPU probe tests" ON)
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
add_subdirectory(src/engine)

if(PROLOGUE_BUILD_PROBES)
    add_subdirectory(src/probes/pytorch)
    set(PROLOGUE_PROBE_TESTS_ONLY ON)
    add_subdirectory(src/probes/ascend)
endif()
