#include "core/serving/service_times.hpp"

#include <ctime>

#include "core/contracts/checked_duration.hpp"

namespace prologue {
namespace {

std::int64_t monotonic_ns() {
    timespec time{};
    if (::clock_gettime(CLOCK_MONOTONIC, &time) != 0) return 0;
    return time.tv_sec * 1'000'000'000 + time.tv_nsec;
}

} // namespace

Result<const LegacyCostModel *> ServiceCosts::bind(std::size_t source, const StructuredValue & domain,
                                                   std::span<const SharedTemplateDefinition> definitions) {
    const auto key = std::pair{source, domain};
    if (const auto existing = models_.find(key); existing != models_.end()) return existing->second.get();
    if (!asset_) return invalid_value("missing performance asset", "/basis/performance_path");
    auto model = LegacyCostModel::load(domain, definitions, *asset_);
    if (!model) return std::unexpected(model.error());
    return models_.emplace(key, std::make_shared<const LegacyCostModel>(*std::move(model))).first->second.get();
}

ServiceTimes::ServiceTimes(InputBasis basis, ExecutionInputs * conditions, ExecutionObserver * observer)
    : basis_(basis), conditions_(conditions), observer_(observer) {}

void ServiceTimes::bind(const std::string & group, const LegacyCostModel & costs) {
    participants_.try_emplace(group, &costs);
}

Result<std::optional<InvocationInput>> ServiceTimes::action_input(const ServingAction & action) {
    if (!conditions_) return std::nullopt;
    return conditions_->invocation(action.task.group, "action", ExecutionInputs::action_identity(action))
        .transform([](InvocationInput observed) { return std::optional(std::move(observed)); });
}

Result<GraphTiming> ServiceTimes::action(const ServingAction & action, const CoarseGraph & graph,
    std::span<const TemplateInterval> origins, const std::optional<InvocationInput> & observed) {
    if (observed) return observed->timing(graph, observer_);
    if (basis_ == InputBasis::measured) return invalid_value("missing measured invocation", "/basis/measured_input_path");
    const auto participant = participants_.find(action.task.group);
    if (basis_ == InputBasis::modeled && participant == participants_.end())
        return invalid_value("modeled execution requires a bound cost asset", "/basis/performance_path");
    if (participant != participants_.end()) {
        const auto began = monotonic_ns();
        auto timing = basis_ == InputBasis::modeled ? participant->second->timing(graph, origins, observer_ != nullptr)
                                                   : participant->second->probe(graph, origins);
        if (!timing) return std::unexpected(timing.error());
        query_time_ns_ += monotonic_ns() - began;
        queries_ += graph.work().size();
        if (basis_ == InputBasis::modeled) return timing;
        for (std::size_t index = 0; index < timing->work_ns.size(); ++index) {
            if (timing->work_ns[index]) continue;
            auto count = checked_add(misses_, graph.work()[index].repeat_count.value(), "/summary/cost_misses");
            if (!count) return std::unexpected(count.error());
            misses_ = *count;
        }
    }
    GraphTiming result;
    result.work_ns.reserve(graph.work().size());
    for (const auto & work : graph.work()) {
        auto duration = repeated_duration(work.repeat_count, 1);
        if (!duration) return std::unexpected(duration.error());
        result.work_ns.push_back(*duration);
    }
    return result;
}

Result<ServiceDuration> ServiceTimes::external(const std::string & group, const StructuredValue & identity, WorkKind kind,
                                               Parameters features) {
    const auto participant = participants_.find(group);
    if (basis_ == InputBasis::measured) return invalid_value("missing measured external service", "/basis/measured_input_path");
    if (participant == participants_.end()) {
        if (basis_ == InputBasis::modeled) return invalid_value("modeled execution requires a bound cost asset", "/basis/performance_path");
        return 1;
    }
    const auto began = monotonic_ns();
    auto duration = participant->second->external(identity, kind, std::move(features));
    query_time_ns_ += monotonic_ns() - began;
    ++queries_;
    if (basis_ == InputBasis::modeled) {
        if (!duration) return std::unexpected(duration.error());
        return *duration;
    }
    if (!duration) {
        const auto code = duration.error().code();
        if (code != ErrorCode::unmodeled && code != ErrorCode::outside_sample_ranges) return std::unexpected(duration.error());
        auto count = checked_add(misses_, 1, "/summary/cost_misses");
        if (!count) return std::unexpected(count.error());
        misses_ = *count;
    }
    return 1;
}

Result<StructuredValue> ServiceTimes::finish() const {
    if (conditions_) return conditions_->finish();
    StructuredValue result{{"duration_basis", basis_ == InputBasis::nominal ? "nominal_one_ns_per_work" : "independent_service_costs"},
        {"cost_queries", wire_ordinal(queries_)}, {"cost_query_ns", query_time_ns_}};
    if (basis_ == InputBasis::nominal && !participants_.empty()) result["cost_misses"] = misses_;
    return result;
}

} // namespace prologue
