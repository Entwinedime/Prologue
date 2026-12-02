#pragma once

#include <iostream>
#include <string_view>

#include "adapters/sglang/contract.hpp"
#include "core/contracts/json.hpp"
#include "core/contracts/sha256.hpp"

#ifndef PROLOGUE_BUILD_ID
#define PROLOGUE_BUILD_ID "audit"
#endif

#ifndef PROLOGUE_COST_FAMILIES_DIGEST
#define PROLOGUE_COST_FAMILIES_DIGEST "audit"
#endif

namespace prologue {

[[nodiscard]] inline Result<bool> version_requested(int argc, char ** argv, std::string_view binary) {
    if (argc != 2 || std::string_view(argv[1]) != "--version-json") return false;
    const auto executable = sha256_file("/proc/self/exe");
    if (!executable) return std::unexpected(executable.error());
    const auto contract = JsonCursor(sglang::contract_identity()).read<std::string>("shared_digest");
    if (!contract) return std::unexpected(contract.error());
    const auto encoded = wire_json({{"binary", binary}, {"abi_revision", 1}, {"contract_revision", 2},
        {"build", PROLOGUE_BUILD_ID}, {"engine_sha256", *executable}, {"sglang_contract_digest", *contract},
        {"cost_families_digest", PROLOGUE_COST_FAMILIES_DIGEST}});
    if (!encoded) return std::unexpected(encoded.error());
    if (!(std::cout << *encoded << '\n'))
        return std::unexpected(Diagnostic{ErrorCode::io, "", "cannot write version identity"});
    return true;
}

} // namespace prologue
