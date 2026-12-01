#pragma once

#include "core/serving/action.hpp"

#include <chrono>
#include <cstddef>
#include <filesystem>
#include <map>
#include <optional>
#include <span>
#include <string>

#include <nlohmann/json.hpp>

#include "core/legacy/json_io.hpp"
#include "core/performance/work_costs.hpp"
#include "core/serving/execution/timing.hpp"
#include "core/serving/execution_inputs.hpp"

namespace prologue {

class ServiceCosts {
public:
    explicit ServiceCosts(const std::filesystem::path & path);
    bool available() const { return asset_.has_value(); }
    const WorkCosts & bind(std::size_t source, const nlohmann::json & domain, std::span<const SharedTemplateDefinition> definitions);

private:
    std::optional<JsonFile> asset_;
    std::map<std::pair<std::size_t, nlohmann::json>, WorkCosts> models_;
};

class ServiceTimes {
public:
    ServiceTimes(ServiceDuration given, ExecutionInputs * conditions, bool modeled, ExecutionObserver * observer);

    void bind(const std::string & group, const WorkCosts & costs);
    bool modeled() const { return modeled_; }
    ExecutionInputs * conditions() const { return conditions_; }
    std::optional<InvocationInput> action_input(const ServingAction & action);
    GraphTiming action(const ServingAction & action, const CoarseGraph & graph, std::span<const TemplateInterval> origins,
                       const std::optional<InvocationInput> & observed);
    ServiceDuration external(const std::string & group, const nlohmann::json & identity, WorkKind kind, const WorkFeatures & features);
    nlohmann::json finish() const;

private:
    ServiceDuration given_;
    ExecutionInputs * conditions_;
    bool modeled_;
    ExecutionObserver * observer_;
    std::map<std::string, const WorkCosts *> participants_;
    std::size_t queries_ = 0;
    std::chrono::nanoseconds query_time_{};
};

} // namespace prologue
