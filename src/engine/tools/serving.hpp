#pragma once

#include <filesystem>

#include <nlohmann/json_fwd.hpp>

namespace prologue {

struct ServingOptions {
    std::filesystem::path timing;
    std::filesystem::path costs;
    std::filesystem::path trace;
    std::filesystem::path socket;
};

nlohmann::json serve_one(const std::filesystem::path & templates, const std::filesystem::path & task,
                         const std::filesystem::path & output, const ServingOptions & options);
void serve_batch(const std::filesystem::path & templates, const std::filesystem::path & setup,
                 const std::filesystem::path & jobs, const std::filesystem::path & costs, const std::filesystem::path & socket);

} // namespace prologue
