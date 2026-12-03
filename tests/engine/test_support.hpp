#pragma once

#include <iostream>
#include <stdexcept>
#include <string>
#include <string_view>

namespace prologue::test {

inline void require(bool ok, std::string_view message) {
    if (!ok) throw std::runtime_error(std::string(message));
}

template <class Exception = std::invalid_argument, class Run> void expect_throw(Run && run, std::string_view expected = {}) {
    try {
        static_cast<void>(run());
    }
    catch (const Exception & error) {
        require(expected.empty() || std::string_view(error.what()).contains(expected), error.what());
        return;
    }
    throw std::runtime_error("expected exception was not thrown");
}

template <class Run> int run_tests(Run && run) {
    try {
        run();
        return 0;
    }
    catch (const std::exception & error) {
        std::cerr << error.what() << '\n';
        return 1;
    }
}

} // namespace prologue::test
