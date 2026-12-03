#pragma once

#include <chrono>
#include <cstddef>
#include <map>
#include <optional>
#include <span>
#include <string>

#include "core/performance/work_costs.hpp"
#include "core/serving/execution/timing.hpp"
#include "core/serving/execution_inputs.hpp"
#include "core/templates/selection.hpp"

namespace prologue {

class ServiceCosts {
public:
    explicit ServiceCosts(std::optional<CostLibrary> asset, ExtrapolationPolicy policy = {}, DomainContext context = {});
    const CostLibrary & library() const { return *asset_; }
    ExtrapolationPolicy policy() const { return policy_; }
    const DomainContext & context() const { return context_; }
    bool available() const { return asset_.has_value(); }
    const WorkCosts & bind(std::size_t source, const CanonicalJson & domain, std::vector<std::string> definitions);

private:
    std::optional<CostLibrary> asset_;
    ExtrapolationPolicy policy_;
    DomainContext context_;
    std::map<std::pair<std::size_t, CanonicalJson>, WorkCosts> models_;
};

struct ExternalGapInfo {
    std::string domain;
    ExternalService identity;
    WorkKind kind;
    WorkFeatures features;
    StepGap failure;
};

// The external service's cost key is also its report definition.
CanonicalJson external_service_key(const ExternalService & identity);

using ServingGap = std::variant<TemplateGapInfo, CostGapInfo, ExternalGapInfo>;

struct ModeledTimingSummary {
    std::size_t queries;
    std::int64_t query_ns;
    ExtrapolationLedger extrapolation;
};

struct GivenTimingSummary {
    std::int64_t work_ns;
};

using TimingSummary = std::variant<MeasuredTimingSummary, GivenTimingSummary, ModeledTimingSummary>;

class ServiceTimes {
public:
    ServiceTimes(ServiceDuration given, ExecutionInputs * conditions, const ServiceCosts & costs, ExecutionObserver * observer,
                 GapCollector * collector = nullptr);

    void bind(const std::string & group, const WorkCosts & costs);
    bool requires_full_graph() const { return conditions_ || observer_; }
    bool modeled() const { return costs_.available(); }
    ExecutionInputs * conditions() const { return conditions_; }
    std::optional<InvocationInput> action_input(const ServingAction & action);
    std::expected<GraphTiming, CostGapInfo> action(const ServingAction & action, const CoarseGraph & graph, std::span<const TemplateInterval> origins,
                                                   const std::optional<InvocationInput> & observed);
    std::expected<ServiceDuration, ExternalGapInfo> external(const std::string & group, const ExternalService & identity, WorkKind kind,
                                                             const WorkFeatures & features);
    TimingSummary finish() const;

private:
    ServiceDuration given_;
    ExecutionInputs * conditions_;
    const ServiceCosts & costs_;
    GapCollector * collector_;
    ExtrapolationLedger independent_ledger_;
    ExtrapolationLedger & ledger_;
    ExecutionObserver * observer_;
    std::map<std::string, const WorkCosts *> participants_;
    std::size_t queries_ = 0;
    std::chrono::nanoseconds query_time_{};
};

} // namespace prologue
