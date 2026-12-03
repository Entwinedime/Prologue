#include "core/serving/service_times.hpp"

#include <utility>
#include <vector>

#include "core/templates/library.hpp"

namespace prologue {

ServiceCosts::ServiceCosts(std::optional<CostLibrary> asset, ExtrapolationPolicy policy, DomainContext context)
    : asset_(std::move(asset)),
      policy_(policy),
      context_(std::move(context)) {}

const WorkCosts & ServiceCosts::bind(std::size_t source, const CanonicalJson & domain, std::vector<std::string> definitions) {
    const auto key = std::pair{ source, domain };
    if (const auto found = models_.find(key); found != models_.end()) return found->second;
    return models_.try_emplace(key, *asset_, domain.raw, std::move(definitions)).first->second;
}

ServiceTimes::ServiceTimes(ServiceDuration given, ExecutionInputs * conditions, const ServiceCosts & costs, ExecutionObserver * observer,
                           GapCollector * collector)
    : given_(given),
      conditions_(conditions),
      costs_(costs),
      collector_(collector),
      ledger_(collector ? collector->ledger : independent_ledger_),
      observer_(observer) {}

void ServiceTimes::bind(const std::string & group, const WorkCosts & costs) { participants_.try_emplace(group, &costs); }

std::optional<InvocationInput> ServiceTimes::action_input(const ServingAction & action) {
    if (!conditions_) return std::nullopt;
    return conditions_->invocation(action.task.group, ActionInputKey{ action.name, action.parameters, action.work.identity });
}

std::expected<GraphTiming, CostGapInfo> ServiceTimes::action(const ServingAction & action, const CoarseGraph & graph, std::span<const TemplateInterval> origins,
                                                             const std::optional<InvocationInput> & observed) {
    if (observed) return observed->timing(graph, observer_);
    if (given_) return GraphTiming{ std::vector<ServiceDuration>(graph.work.size(), given_), {} };

    const auto began = std::chrono::steady_clock::now();
    const auto & service = *participants_.at(action.task.group);
    std::optional<CostGapInfo> gap;
    const auto capture = [&action] {
        const auto & condition = action.invocation_condition.empty() ? action.condition : action.invocation_condition;
        return GapInvocationSummary{ action.name, condition, action.parameters, action.work.scope->raw_json };
    };
    auto result = service.timing(graph,
                                 origins,
                                 costs_.context(),
                                 costs_.policy(),
                                 ledger_,
                                 gap,
                                 observer_ != nullptr,
                                 true,
                                 collector_,
                                 collector_ ? GapCollector::CaptureInvocation(capture) : GapCollector::CaptureInvocation{});
    if (gap) {
        gap->domain = service.identity();
        gap->extrapolation = ledger_;
        gap->invocation = capture();
        return std::unexpected(std::move(*gap));
    }
    query_time_ += std::chrono::steady_clock::now() - began;
    queries_ += graph.work.size();
    return result;
}

std::expected<ServiceDuration, ExternalGapInfo> ServiceTimes::external(const std::string & group, const ExternalService & identity, WorkKind kind,
                                                                       const WorkFeatures & features) {
    if (given_) return given_;

    const auto began = std::chrono::steady_clock::now();
    const auto & service = *participants_.at(group);
    const auto duration = service.external(identity, kind, features, costs_.policy(), ledger_);
    if (!duration) {
        if (!collector_) return std::unexpected(ExternalGapInfo{ std::string(service.identity()), identity, kind, features, duration.error() });
        collector_->record_external(service.identity(), external_service_key(identity).raw, identity.operation, kind, features, duration.error());
    }
    query_time_ += std::chrono::steady_clock::now() - began;
    ++queries_;
    return duration ? duration->ns : collector_->fallback();
}

TimingSummary ServiceTimes::finish() const {
    if (conditions_) return conditions_->finish();
    if (given_) return GivenTimingSummary{ *given_ };
    return ModeledTimingSummary{ queries_, query_time_.count(), ledger_ };
}

} // namespace prologue
