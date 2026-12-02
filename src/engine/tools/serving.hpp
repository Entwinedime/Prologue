#pragma once

#include <filesystem>
#include <stop_token>

#include "core/templates/library.hpp"

namespace prologue {

[[nodiscard]] Result<void> serve_resident(const std::filesystem::path & socket);
[[nodiscard]] Result<CoarseGraph> instantiate_graph(const TemplateLibrary & library, const StructuredValue & invocation,
    std::stop_token stop = {});

} // namespace prologue
