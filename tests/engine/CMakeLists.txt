foreach(suite performance graph templates serving)
    set(target prologue_${suite}_tests)
    add_executable(${target} ${suite}_test.cpp)
    target_link_libraries(${target} PRIVATE prologue_core)
    target_compile_options(${target} PRIVATE -Wall -Wextra -Wpedantic -Wconversion -Wshadow)
    add_test(NAME ${target} COMMAND ${target})
endforeach()

target_link_libraries(prologue_serving_tests PRIVATE prologue_sglang)
