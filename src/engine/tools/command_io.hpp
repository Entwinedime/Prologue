#pragma once

#include <filesystem>
#include <iostream>
#include <utility>

#include "adapters/sglang/contract.hpp"
#include "core/contracts/json.hpp"
#include "core/templates/selection.hpp"

namespace prologue {

[[nodiscard]] inline Result<TemplateLibrary> read_template_library(const std::filesystem::path & path) {
    const auto document = JsonDocument::read(path);
    if (!document) return std::unexpected(document.error());
    return selection_value(sglang::read_library(root_view(*document)));
}

inline int report_cli_error(const Diagnostic & error) {
    if (error.code() == ErrorCode::template_gap) {
        std::cerr << error.detail() << '\n';
    } else {
        const auto encoded = wire_json(diagnostic_document(error));
        std::cerr << encoded.value_or(R"({"code":"internal","pointer":"","detail":"cannot encode diagnostic"})") << '\n';
    }
    return 1;
}

} // namespace prologue
