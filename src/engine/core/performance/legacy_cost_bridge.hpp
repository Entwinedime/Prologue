#pragma once

#include <filesystem>
#include <memory>
#include <span>

#include "core/serving/execution/timing.hpp"
#include "core/templates/production.hpp"

namespace prologue {

class LegacyCostModel {
public:
    [[nodiscard]] static Result<LegacyCostModel> load(const StructuredValue & domain,
        std::span<const SharedTemplateDefinition> definitions, const std::filesystem::path & asset);
    [[nodiscard]] static Result<LegacyCostModel> load(const StructuredValue & domain,
        std::span<const SharedTemplateDefinition> definitions, const JsonDocument & asset);
    [[nodiscard]] Result<GraphTiming> timing(const CoarseGraph & graph, std::span<const TemplateInterval> origins,
                                             bool bindings = false) const;
    [[nodiscard]] Result<GraphTiming> probe(const CoarseGraph & graph, std::span<const TemplateInterval> origins) const;
    [[nodiscard]] Result<std::int64_t> external(const StructuredValue & identity, WorkKind kind, Parameters features) const;

private:
    struct Model;
    explicit LegacyCostModel(std::shared_ptr<const Model> model) : model_(std::move(model)) {}
    std::shared_ptr<const Model> model_;

    friend class LegacyCostBridge;
};

class LegacyCostBridge {
public:
    [[nodiscard]] static Result<StructuredValue> work_identities(const CoarseGraph & graph,
        const ObservedTemplateWork & observed, const StructuredValue & window);
    [[nodiscard]] static Result<StructuredValue> work_costs(const CoarseGraph & graph,
        const ObservedTemplateWork & observed, const std::filesystem::path & asset, bool bindings);
    [[nodiscard]] static Result<StructuredValue> cost_points(const std::filesystem::path & points,
        const std::filesystem::path & asset, bool bindings);
};

} // namespace prologue
