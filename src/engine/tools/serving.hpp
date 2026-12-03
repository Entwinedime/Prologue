#pragma once

#include <expected>
#include <filesystem>
#include <optional>

#include <nlohmann/json.hpp>

#include "core/performance/work_costs.hpp"

namespace prologue {

struct ServingOptions {
    std::filesystem::path timing{};
    std::filesystem::path costs;
    std::filesystem::path trace{};
    std::filesystem::path socket;
    ExtrapolationPolicy policy{};
    std::filesystem::path topology_context{};
    std::filesystem::path collect_gaps{};
    std::optional<GapCollectionConfig> collection{};
};

std::expected<std::optional<nlohmann::json>, nlohmann::json> serve_one(const std::filesystem::path & templates, const std::filesystem::path & task,
                                                                       const std::filesystem::path & output, const ServingOptions & options);
void serve_batch(const std::filesystem::path & templates, const std::filesystem::path & setup, const std::filesystem::path & jobs,
                 const ServingOptions & options);

} // namespace prologue
