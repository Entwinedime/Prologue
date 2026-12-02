#include "core/performance/legacy_cost_bridge.hpp"

#include "core/legacy/json_io.hpp"
#include "core/performance/work_costs.hpp"
#include "core/performance/work_features.hpp"

namespace prologue {
namespace {

constexpr std::string_view asset_pointer = "/basis/performance_path";

template<class Operation>
auto cost_result(Operation operation) -> Result<decltype(operation())> {
    try {
        return operation();
    } catch (const CostGap & gap) {
        const auto & work_point = gap.details();
        const auto code = work_point.at("status") == "outside_sample_ranges" ? ErrorCode::outside_sample_ranges : ErrorCode::unmodeled;
        auto detail = canonical_utf8(structured_json(work_point));
        if (!detail) return std::unexpected(std::move(detail.error()));
        return std::unexpected(Diagnostic{code, std::string(asset_pointer), *std::move(detail)});
    } catch (const DiagnosticError & error) {
        return std::unexpected(error.diagnostic());
    } catch (const nlohmann::json::exception & error) {
        return invalid_value(error.what(), std::string(asset_pointer));
    } catch (const std::invalid_argument & error) {
        return invalid_value(error.what(), std::string(asset_pointer));
    } catch (const std::out_of_range & error) {
        return std::unexpected(Diagnostic{ErrorCode::invalid_reference, std::string(asset_pointer), error.what()});
    }
}

Result<void> check_origins(const CoarseGraph & graph, std::span<const TemplateInterval> origins,
                           std::span<const SharedTemplateDefinition> definitions) {
    if (origins.size() != graph.work().size()) return invalid_value("cost queries require one origin per work interval");
    for (const auto & origin : origins) {
        if (origin.definition >= definitions.size() || !definitions[origin.definition] ||
            origin.interval >= definitions[origin.definition]->work.size())
            return std::unexpected(Diagnostic{ErrorCode::invalid_reference, "/work", "work origin is outside its definition"});
    }
    return {};
}

} // namespace

struct LegacyCostModel::Model {
    Model(const StructuredValue & domain, std::span<const SharedTemplateDefinition> source, JsonValue asset)
        : definitions(source.begin(), source.end()), costs(legacy_json(domain), definitions, asset) {}
    std::vector<SharedTemplateDefinition> definitions;
    WorkCosts costs;
};

Result<LegacyCostModel> LegacyCostModel::load(const StructuredValue & domain,
    std::span<const SharedTemplateDefinition> definitions, const std::filesystem::path & asset) {
    auto document = JsonDocument::read(asset);
    if (!document) return std::unexpected(document.error());
    return load(domain, definitions, *document);
}

Result<LegacyCostModel> LegacyCostModel::load(const StructuredValue & domain,
    std::span<const SharedTemplateDefinition> definitions, const JsonDocument & asset) {
    for (const auto & definition : definitions) {
        if (!definition)
            return std::unexpected(Diagnostic{ErrorCode::invalid_reference, "/definitions", "missing cost definition"});
    }
    return cost_result([&] {
        const auto legacy = legacy_json(root_view(asset));
        return LegacyCostModel(std::make_shared<const Model>(domain, definitions, JsonValue(legacy)));
    });
}

Result<GraphTiming> LegacyCostModel::timing(const CoarseGraph & graph, std::span<const TemplateInterval> origins,
                                            bool bindings) const {
    if (auto valid = check_origins(graph, origins, model_->definitions); !valid) return std::unexpected(std::move(valid.error()));
    return cost_result([&] { return model_->costs.timing(graph, origins, nullptr, bindings); });
}

Result<GraphTiming> LegacyCostModel::probe(const CoarseGraph & graph, std::span<const TemplateInterval> origins) const {
    if (auto valid = check_origins(graph, origins, model_->definitions); !valid) return std::unexpected(std::move(valid.error()));
    return cost_result([&] {
        nlohmann::json first_gap;
        return model_->costs.timing(graph, origins, &first_gap);
    });
}

Result<std::int64_t> LegacyCostModel::external(const StructuredValue & identity, WorkKind kind, Parameters features) const {
    return cost_result([&] { return model_->costs.external(legacy_json(identity), kind, WorkFeatures(std::move(features))); });
}

Result<StructuredValue> LegacyCostBridge::work_identities(const CoarseGraph & graph, const ObservedTemplateWork & observed,
                                                         const StructuredValue & window) {
    if (auto valid = check_origins(graph, observed.origins, observed.definitions); !valid)
        return std::unexpected(std::move(valid.error()));
    for (const auto & definition : observed.definitions) {
        if (!definition)
            return std::unexpected(Diagnostic{ErrorCode::invalid_reference, "/definitions", "missing observed definition"});
    }
    return cost_result([&] {
        WorkCoordinates coordinates(graph);
        auto features = StructuredValue::array();
        auto intervals = StructuredValue::array();
        for (std::size_t index = 0; index < observed.origins.size(); ++index) {
            const auto & work = graph.work()[index];
            const auto & origin = observed.origins[index];
            const auto point = coordinates.index(work);
            if (point == features.size()) features.push_back(structured_json(coordinates[point].document()));
            intervals.push_back(StructuredValue::array({wire_ordinal(work.start), wire_ordinal(work.finish),
                wire_ordinal(origin.definition), wire_ordinal(origin.interval), wire_ordinal(point)}));
        }
        auto definitions = StructuredValue::array();
        for (const auto & definition : observed.definitions) definitions.push_back(definition->document());
        return StructuredValue{{"domain", observed.domain}, {"window_ns", window},
            {"definitions", std::move(definitions)}, {"features", std::move(features)}, {"intervals", std::move(intervals)}};
    });
}

Result<StructuredValue> LegacyCostBridge::work_costs(const CoarseGraph & graph, const ObservedTemplateWork & observed,
                                                      const std::filesystem::path & asset, bool bindings) {
    if (auto valid = check_origins(graph, observed.origins, observed.definitions); !valid)
        return std::unexpected(std::move(valid.error()));
    auto model = LegacyCostModel::load(observed.domain, observed.definitions, asset);
    if (!model) return std::unexpected(std::move(model.error()));
    return cost_result([&] {
        nlohmann::json missing;
        auto result = service_estimates(model->model_->costs.timing(graph, observed.origins, &missing, bindings));
        result["domain"] = observed.domain;
        result["first_cost_gap"] = structured_json(missing);
        return result;
    });
}

Result<StructuredValue> LegacyCostBridge::cost_points(const std::filesystem::path & points, const std::filesystem::path & asset,
                                                       bool bindings) {
    return cost_result([&] {
        const JsonFile queries(points), costs(asset);
        return structured_json(WorkCosts::evaluate(root_view(queries), root_view(costs), bindings));
    });
}

} // namespace prologue
