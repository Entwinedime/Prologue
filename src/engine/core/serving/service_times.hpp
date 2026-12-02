#pragma once

#include <chrono>
#include <cstddef>
#include <filesystem>
#include <map>
#include <optional>
#include <span>
#include <string>

#include <nlohmann/json.hpp>

#include "core/contracts/json_io.hpp"
#include "core/performance/performance_io.hpp"
#include "core/serving/execution/timing.hpp"
#include "core/serving/execution_inputs.hpp"

namespace prologue {

class ServiceCosts {
public:
    explicit ServiceCosts(const std::filesystem::path & path, ExtrapolationPolicy policy = {}, DomainContext context = {});
    const CostLibrary & library() const { return *asset_; }
    ExtrapolationPolicy policy() const { return policy_; }
    const DomainContext & context() const { return context_; }
    bool available() const { return asset_.has_value(); }
    const WorkCosts & bind(std::size_t source, const nlohmann::json & domain, std::span<const std::shared_ptr<const TemplateDefinition>> definitions);

private:
    std::optional<CostLibrary> asset_;
    ExtrapolationPolicy policy_;
    DomainContext context_;
    std::map<std::pair<std::size_t, nlohmann::json>, WorkCosts> models_;
};

class ServiceTimes {
public:
    ServiceTimes(ServiceDuration given, ExecutionInputs * conditions, const ServiceCosts & costs, ExecutionObserver * observer);

    void bind(const std::string & group, const WorkCosts & costs);
    bool modeled() const { return costs_.available(); }
    ExecutionInputs * conditions() const { return conditions_; }
    std::optional<InvocationInput> action_input(const ServingAction & action);
    GraphTiming action(const ServingAction & action, const CoarseGraph & graph, std::span<const TemplateInterval> origins,
                       const std::optional<InvocationInput> & observed);
    ServiceDuration external(const std::string & group, const nlohmann::json & identity, WorkKind kind, const WorkFeatures & features);
    nlohmann::json finish() const;

private:
    ServiceDuration given_;
    ExecutionInputs * conditions_;
    const ServiceCosts & costs_;
    ExtrapolationLedger ledger_;
    ExecutionObserver * observer_;
    std::map<std::string, const WorkCosts *> participants_;
    std::size_t queries_ = 0;
    std::chrono::nanoseconds query_time_{};
};

} // namespace prologue
