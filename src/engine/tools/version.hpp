#pragma once

#include <iostream>
#include <string_view>

namespace prologue {

inline bool version_requested(int argc, char ** argv, std::string_view binary) {
    if (argc != 2 || std::string_view(argv[1]) != "--version-json") return false;
    std::cout << "{\"binary\":\"" << binary
              << "\",\"abi_revision\":1,\"contract_revision\":2,\"build\":\""
              << PROLOGUE_BUILD_ID << "\"}\n";
    return true;
}

} // namespace prologue
