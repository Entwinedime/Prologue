#include "core/serving/execution_inputs.hpp"
#include "core/contracts/serving.hpp"
#include "core/graph/graph.hpp"
#include "core/serving/observer.hpp"

#include <algorithm>
#include <set>
#include <stdexcept>
#include <string_view>
#include <utility>
#include <vector>

namespace prologue {

ExecutionInputs::ExecutionInputs(MeasuredInputs source, ControlObserver * observer) : inputs_(std::move(source)), observer_(observer) {
    for (const auto & [group, _] : inputs_.actors) next_.try_emplace(group, 0);
}

const ExecutionInputStep & ExecutionInputs::take(const std::string & group, const ExecutionInputStep::Identity & identity) {
    auto & next = next_.at(group);
    const auto & steps = inputs_.actors.at(group);
    const auto operation = std::array{ "action", "cpu", "input" }[identity.index()];
    if (next == steps.size()) throw std::invalid_argument("execution input exhausted for " + group + " before " + operation);
    const auto & expected = steps[next];
    if (expected.identity != identity)
        throw std::invalid_argument("first execution input divergence: " + group + " step " + std::to_string(next) + " (" + operation + ")");
    if (observer_) observer_->condition_used(group, next, operation, expected.source);
    ++next;
    return expected;
}

InvocationInput ExecutionInputs::invocation(const std::string & group, ExecutionInputStep::Identity identity) {
    const auto & record = std::get<InvocationTiming>(take(group, identity).timing);
    const auto * measured = std::get_if<MeasuredActionTiming>(&record);
    ++graph_count_;
    return {
        record,
        { group, next_.at(group) - 1 },
        measured ? &inputs_.layouts[measured->layout] : nullptr
    };
}

namespace {

GraphTiming measured_timing(const CoarseGraph & graph, std::span<const std::size_t> events, const MeasuredActionTiming & record) {
    GraphTiming result{ std::vector<ServiceDuration>(graph.work.size()), {} };
    result.boundaries.reserve(record.endpoints.size());
    for (std::size_t index = 0; index < record.endpoints.size(); ++index) {
        const auto & [source, measured] = record.endpoints[index];
        result.boundaries.push_back({ events[index], measured, source });
    }
    std::map<std::pair<std::size_t, std::size_t>, std::int64_t> services;
    for (const auto & [begin, end] : record.services) {
        const auto & start = result.boundaries[begin];
        const auto & finish = result.boundaries[end];
        services.emplace(std::pair{ start.event, finish.event }, finish.measured_window->begin_ns - start.measured_window->begin_ns);
    }
    for (std::size_t index = 0; index < graph.work.size(); ++index) {
        const auto & work = graph.work[index];
        if (auto measured = services.extract({ work.start, work.finish }); !measured.empty()) result.work_ns[index] = measured.mapped();
    }
    return GraphTiming::conditioned(graph, std::move(result.work_ns), std::move(result.boundaries));
}
} // namespace

GraphTiming InvocationInput::timing(const CoarseGraph & graph, ExecutionObserver * observer) const {
    if (const auto * measured = std::get_if<MeasuredActionTiming>(&record)) {
        auto binding = measured_graph_layout(graph);
        if (binding.identity == *layout) return measured_timing(graph, binding.events, *measured);
        if (observer) observer->rejected_layout(graph, position.group, position.step);
        throw std::invalid_argument("first measured action layout divergence at " + position.group + " step " + std::to_string(position.step) + " ("
                                    + graph.scopes.front().info.site + ")");
    }

    const auto & semantic = std::get<SemanticTiming>(record);
    std::map<std::size_t, TimeWindow> times;
    for (const auto & [named, value] : semantic.boundaries) {
        const auto event = graph.scopes.front().port(named.port, named.direction).event;
        const auto [found, inserted] = times.emplace(event, value);
        if (!inserted) {
            found->second.begin_ns = std::max(found->second.begin_ns, value.begin_ns);
            found->second.end_ns = std::min(found->second.end_ns, value.end_ns);
        }
    }
    std::vector<BoundaryCondition> boundaries;
    for (const auto & [event, value] : times) boundaries.push_back({ event, value });
    return GraphTiming::conditioned(graph, std::vector<ServiceDuration>(graph.work.size(), semantic.service), std::move(boundaries));
}

std::optional<TimeWindow> ExecutionInputs::input(const std::string & group, InputReadKey identity, bool in_flow) {
    const auto next = next_.at(group);
    const auto & steps = inputs_.actors.at(group);
    // Private empty polls outside the observed flow do not consume measured operations.
    if (!in_flow && (next == steps.size() || !std::holds_alternative<InputReadKey>(steps[next].identity))) return std::nullopt;
    const auto & record = take(group, identity);
    ++input_count_;
    return std::get<TimeWindow>(record.timing);
}

TimeWindow ExecutionInputs::notification(const NotificationKey & identity) {
    notifications_.insert(identity);
    return inputs_.notifications.at(identity);
}

std::array<TimeWindow, 2> ExecutionInputs::transfer(std::span<const InputPosition> posts) {
    std::vector<InputPosition> positions(posts.begin(), posts.end());
    std::ranges::sort(positions);
    transfers_.insert(positions);
    return inputs_.transfers.at(positions);
}

MeasuredTimingSummary ExecutionInputs::finish() const {
    for (const auto & [group, next] : next_) {
        if (next != inputs_.actors.at(group).size())
            throw std::runtime_error("execution ended before input stream drained: " + group + " at " + std::to_string(next));
    }
    if (notifications_.size() != inputs_.notifications.size() || transfers_.size() != inputs_.transfers.size())
        throw std::runtime_error("execution ended with an unused completion condition");
    const bool has_layouts = !inputs_.layouts.empty();
    const bool full = has_layouts && !inputs_.has_cpu_steps;
    std::string_view scope = "supplied_conditions_and_earliest_causal_realization_not_cost_accuracy";
    if (full) scope = "measured_work_and_event_coverage";
    else if (has_layouts) scope = "measured_action_endpoints_and_checked_cpu_protocol_bounds";
    return {
        full ? "fully_matched_native_endpoints" : "checked_causal_execution_inputs", scope, graph_count_, input_count_, notifications_.size(), transfers_.size()
    };
}
} // namespace prologue
