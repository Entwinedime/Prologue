#include "core/contracts/checked_duration.hpp"
#include "core/legacy/result_bridge.hpp"

#include "core/serving/action.hpp"

#include "core/serving/service_times.hpp"

#include <utility>
#include <vector>

#include "core/graph/graph.hpp"
#include "core/templates/library.hpp"

namespace prologue {

ServiceCosts::ServiceCosts(const std::filesystem::path & path) {
    if (path.empty()) return;
    asset_.emplace(path);
    if (!root_view(*asset_).is_object()) throw std::invalid_argument("cost asset requires an object");
}

const WorkCosts & ServiceCosts::bind(std::size_t source, const nlohmann::json & domain, std::span<const SharedTemplateDefinition> definitions) {
    return models_.try_emplace({source, domain}, domain, definitions, root_view(*asset_)).first->second;
}

ServiceTimes::ServiceTimes(ServiceDuration given, ExecutionInputs * conditions, bool modeled, ExecutionObserver * observer)
    : given_(given), conditions_(conditions), modeled_(modeled), observer_(observer) {}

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
    if (given_) {
        GraphTiming result;
        result.work_ns.reserve(graph.work.size());
        for (const auto & work : graph.work)
            result.work_ns.push_back(unwrap_or_throw(repeated_duration(work.repeat_count, *given_)));
        return result;
    }

    const auto began = std::chrono::steady_clock::now();
    GraphTiming result;
    try {
        result = participants_.at(action.task.group)->timing(graph, origins, nullptr, observer_ != nullptr);
    } catch (const CostGap & gap) {
        auto details = gap.details();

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
    const auto duration = participants_.at(group)->external(identity, kind, features);
    query_time_ += std::chrono::steady_clock::now() - began;
    ++queries_;
    return duration;
}

nlohmann::json ServiceTimes::finish() const {
    if (conditions_) return conditions_->finish();
    if (given_) return {{ "duration_basis", "uniform_given_work_ns" }, { "given_work_ns", *given_ }};
    return {{ "duration_basis", "independent_service_costs" }, { "cost_queries", queries_ }, { "cost_query_ns", query_time_.count() }};
}

} // namespace prologue
