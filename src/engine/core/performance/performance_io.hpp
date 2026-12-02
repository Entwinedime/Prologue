#pragma once

#include <filesystem>
#include <memory>
#include <span>
#include <stdexcept>

#include <nlohmann/json.hpp>

#include "core/performance/work_costs.hpp"

namespace prologue {

class TemplateDefinition;

class CostGap final : public std::runtime_error {
public:
    explicit CostGap(nlohmann::json details);
    const nlohmann::json & details() const { return details_; }

private:
    nlohmann::json details_;
};

CostLibrary read_cost_library(const std::filesystem::path & path);
CostLibrary decode_cost_library(const nlohmann::json & asset);
WorkCosts bind_costs(const CostLibrary & library, const nlohmann::json & domain, std::span<const std::shared_ptr<const TemplateDefinition>> definitions);
DomainContext read_domain_context(const std::filesystem::path & path);
ExtrapolationPolicy extrapolation_policy(std::string_view mode, std::string_view ratio, ExtrapolationMode default_mode);

nlohmann::json feature_document(const WorkFeatures & features, const std::optional<WorkDescriptor> & descriptor = {});
nlohmann::json bindings_document(const ModelBindings & bindings);
nlohmann::json ledger_document(const CostLibrary & library, const ExtrapolationLedger & ledger);
nlohmann::json gap_document(const CostLibrary & library, const WorkCosts & costs, const CostGapInfo & gap);
CostGap external_gap(const CostLibrary & library, const WorkCosts & costs, const nlohmann::json & identity, WorkKind kind, const WorkFeatures & features,
                     const StepGap & gap);
nlohmann::json evaluate_points(const nlohmann::json & points, const CostLibrary & library, ExtrapolationPolicy policy, bool bindings);

} // namespace prologue
