#pragma once

#include <filesystem>

#include <nlohmann/json_fwd.hpp>

#include "core/performance/service_model.hpp"

namespace prologue {

struct ServingOptions {
    std::filesystem::path timing{};
    std::filesystem::path costs;
    std::filesystem::path trace{};
    std::filesystem::path socket;
    ExtrapolationPolicy policy{};
    std::filesystem::path topology_context{};
};

nlohmann::json serve_one(const std::filesystem::path & templates, const std::filesystem::path & task,
                         const std::filesystem::path & output, const ServingOptions & options);
void serve_batch(const std::filesystem::path & templates, const std::filesystem::path & setup,
                 const std::filesystem::path & jobs, const ServingOptions & options);

} // namespace prologue
