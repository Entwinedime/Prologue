#include "core/serving/service_times.hpp"

#include <utility>
#include <vector>

#include "core/graph/graph.hpp"
#include "core/templates/library.hpp"

namespace prologue {

ServiceCosts::ServiceCosts(const std::filesystem::path & path, ExtrapolationPolicy policy, DomainContext context)
    : policy_(policy), context_(std::move(context)) {
    if (!path.empty()) asset_.emplace(read_cost_library(path));
}

const WorkCosts & ServiceCosts::bind(std::size_t source, const nlohmann::json & domain, std::span<const SharedTemplateDefinition> definitions) {
    const auto key = std::pair{source, domain};
    if (const auto found = models_.find(key); found != models_.end()) return found->second;
    return models_.emplace(key, bind_costs(*asset_, domain, definitions)).first->second;
}

ServiceTimes::ServiceTimes(ServiceDuration given, ExecutionInputs * conditions, const ServiceCosts & costs, ExecutionObserver * observer)
    : given_(given), conditions_(conditions), costs_(costs), observer_(observer) {}

void ServiceTimes::bind(const std::string & group, const WorkCosts & costs) {
    participants_.try_emplace(group, &costs);
}

std::optional<InvocationInput> ServiceTimes::action_input(const ServingAction & action) {
    if (!conditions_) return std::nullopt;
    return conditions_->invocation(action.task.group, "action", ExecutionInputs::action_identity(action));
}

GraphTiming ServiceTimes::action(const ServingAction & action, const CoarseGraph & graph, std::span<const TemplateInterval> origins,
                                 const std::optional<InvocationInput> & observed) {
    if (observed) return observed->timing(graph, observer_);
    if (given_) return { std::vector<ServiceDuration>(graph.work.size(), given_), {} };

    const auto began = std::chrono::steady_clock::now();
    const auto & service = *participants_.at(action.task.group);
    std::optional<CostGapInfo> gap;
    auto result = service.timing(graph, origins, costs_.context(), costs_.policy(), ledger_, gap, observer_ != nullptr, true);
    if (gap) {
        auto details = gap_document(costs_.library(), service, *gap);
        details["extrapolation"] = ledger_document(costs_.library(), ledger_);

        // Keep the measured work identity separate from the live invocation an adapter can use to reproduce it.
        auto & call = details["invocation"] = {{ "action", action.name }, { "condition", action.condition }, { "parameters", action.parameters }};
        for (const auto key : { "members", "context", "callers", "continuation", "preparation" }) {
            if (action.work.contains(key)) call[key] = action.work.at(key);
        }
        throw CostGap(std::move(details));
    }
    query_time_ += std::chrono::steady_clock::now() - began;
    queries_ += graph.work.size();
    return result;
}

ServiceDuration ServiceTimes::external(const std::string & group, const nlohmann::json & identity, WorkKind kind, const WorkFeatures & features) {
    if (given_) return given_;

    const auto began = std::chrono::steady_clock::now();
    const auto & service = *participants_.at(group);
    const auto duration = service.external(identity.dump(), kind, features, costs_.policy(), ledger_);
    if (!duration) throw external_gap(costs_.library(), service, identity, kind, features, duration.error());
    query_time_ += std::chrono::steady_clock::now() - began;
    ++queries_;
    return duration->ns;
}

nlohmann::json ServiceTimes::finish() const {
    if (conditions_) return conditions_->finish();
    if (given_) return {{ "duration_basis", "uniform_given_work_ns" }, { "given_work_ns", *given_ }};
    return {{ "duration_basis", "independent_service_costs" }, { "cost_queries", queries_ }, { "cost_query_ns", query_time_.count() },
            { "extrapolation", ledger_document(costs_.library(), ledger_) }};
}

} // namespace prologue
