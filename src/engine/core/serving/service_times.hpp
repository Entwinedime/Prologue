#pragma once

#include <filesystem>
#include <map>
#include <memory>
#include <optional>
#include <span>
#include <string>

#include "core/performance/legacy_cost_bridge.hpp"
#include "core/serving/execution_inputs.hpp"

namespace prologue {

class ServiceCosts {
public:
    ServiceCosts() = default;
    explicit ServiceCosts(JsonDocument asset) : asset_(std::move(asset)) {}
    bool available() const { return asset_.has_value(); }
    [[nodiscard]] Result<const LegacyCostModel *> bind(std::size_t source, const StructuredValue & domain,
                                                      std::span<const SharedTemplateDefinition> definitions);

private:
    std::optional<JsonDocument> asset_;
    std::map<std::pair<std::size_t, StructuredValue>, std::shared_ptr<const LegacyCostModel>> models_;
};

class ServiceTimes {
public:
    explicit ServiceTimes(InputBasis basis, ExecutionInputs * conditions = nullptr, ExecutionObserver * observer = nullptr);
    void bind(const std::string & group, const LegacyCostModel & costs);
    bool modeled() const { return basis_ == InputBasis::modeled || (basis_ == InputBasis::nominal && !participants_.empty()); }
    ExecutionInputs * conditions() const { return conditions_; }
    [[nodiscard]] Result<std::optional<InvocationInput>> action_input(const ServingAction & action);
    [[nodiscard]] Result<GraphTiming> action(const ServingAction & action, const CoarseGraph & graph,
        std::span<const TemplateInterval> origins, const std::optional<InvocationInput> & observed);
    [[nodiscard]] Result<ServiceDuration> external(const std::string & group, const StructuredValue & identity, WorkKind kind,
                                                   Parameters features);
    [[nodiscard]] Result<StructuredValue> finish() const;

private:
    InputBasis basis_;
    ExecutionInputs * conditions_;
    ExecutionObserver * observer_;
    std::map<std::string, const LegacyCostModel *, std::less<>> participants_;
    std::size_t queries_ = 0;
    std::int64_t misses_ = 0;
    std::int64_t query_time_ns_ = 0;
};

} // namespace prologue
