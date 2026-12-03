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

void ExecutionInputs::bind(std::span<const std::string> participants) const {
    if (participants.size() != next_.size() || std::ranges::any_of(participants, [&](const auto & group) { return !next_.contains(group); }))
        throw std::invalid_argument("execution input actors differ from the actual serving participants");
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
    ++graph_count_;
    return {
        record,
        { group, next_.at(group) - 1 },
        record.measured ? &inputs_.layouts[record.measured->layout] : nullptr
    };
}

namespace {

std::optional<std::size_t> boundary(const CoarseGraph & graph, const BoundarySelector & selector) {
    const auto & root = graph.scopes.front();
    std::optional<std::size_t> resource;
    if (const auto * named = std::get_if<NamedBoundary>(&selector)) {
        const auto & port = root.port(named->port, named->direction);
        if (!named->resource_tail) return port.event;
        resource = graph.events[port.event].resource;
    }

    // Resource tails are the invocation's declared interface, never a native stream/thread number.
    std::optional<std::size_t> result;
    for (const auto & port : root.ports) {
        if (!port.name.starts_with("resource.exit/")) continue;
        const auto index = graph.events[port.event].resource;
        if (!resource && std::ranges::any_of(root.ports, [&](const auto & named) {
                return !named.name.starts_with("resource.enter/") && !named.name.starts_with("resource.exit/") && graph.events[named.event].resource == index;
            }))
            continue;
        const auto & descriptor = graph.resources[index];
        const bool matches = resource ? *resource == index
                                      : descriptor.kind == std::get<ResourceTail>(selector).kind && descriptor.role == std::get<ResourceTail>(selector).role;
        if (!matches) continue;
        if (result) throw std::invalid_argument("execution resource tail has an ambiguous semantic interface");
        result = port.event;
    }
    return result;
}

GraphTiming measured_timing(const CoarseGraph & graph, std::span<const std::size_t> events, const MeasuredActionTiming & record) {
    if (record.endpoints.size() != events.size()) throw std::invalid_argument("measured action layout has an incomplete endpoint list");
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
        if (auto measured = services.extract({work.start, work.finish}); !measured.empty()) result.work_ns[index] = measured.mapped();
    }
    if (!services.empty()) throw std::invalid_argument("observed service has no matched work");
    return GraphTiming::conditioned(graph, std::move(result.work_ns), std::move(result.boundaries));
}

void bind_host_tails(const CoarseGraph & graph, std::span<const HostTailTiming> observed, std::vector<BoundaryCondition> & conditions) {
    const auto candidates = measured_host_tails(graph);
    for (const auto & tail : candidates) {
        if (std::ranges::count(candidates, tail.identity, &MeasuredGraphTail::identity) != 1) continue;
        if (std::ranges::count(observed, tail.identity, &HostTailTiming::identity) != 1) continue;
        const auto & match = *std::ranges::find(observed, tail.identity, &HostTailTiming::identity);
        conditions.push_back({ tail.event, match.window, match.event });
    }
}

} // namespace

GraphTiming InvocationInput::timing(const CoarseGraph & graph, ExecutionObserver * observer) const {
    if (layout) {
        auto measured = measured_graph_layout(graph);
        if (measured.identity == *layout) return measured_timing(graph, measured.events, *record.measured);
        if (!record.semantic) {
            if (observer) observer->rejected_layout(graph, position.group, position.step);
            throw std::invalid_argument("first measured action layout divergence at " + position.group + " step " + std::to_string(position.step)
                                        + " (" + graph.scopes.front().info.site + ")");
        }
        if (!record.host_tails) throw std::invalid_argument("semantic boundary fallback requires a host tail array");
    }
    std::map<std::size_t, TimeWindow> times;
    std::set<std::pair<std::string, Direction>> names;
    for (const auto & [selector, value] : record.semantic->boundaries) {
        const auto * named = std::get_if<NamedBoundary>(&selector);
        if (layout && (!named || named->resource_tail || named->port.starts_with("resource.")))
            throw std::invalid_argument("different action layouts require semantic port timing");
        if (named && !named->resource_tail) names.emplace(named->port, named->direction);
        const auto event = boundary(graph, selector);
        if (!event) throw std::invalid_argument("required resource tail is absent at " + graph.scopes.front().info.site);
        const auto [found, inserted] = times.emplace(*event, value);
        if (!inserted) {
            found->second.begin_ns = std::max(found->second.begin_ns, value.begin_ns);
            found->second.end_ns = std::min(found->second.end_ns, value.end_ns);
            if (found->second.begin_ns > found->second.end_ns) throw std::invalid_argument("aliased execution conditions conflict");
        }
    }
    if (!names.contains({ "call.enter", Direction::Input }) || !names.contains({ "call.return", Direction::Output }))
        throw std::invalid_argument("controlled invocation requires its actual CPU entry and return conditions");
    std::vector<BoundaryCondition> boundaries;
    for (const auto & [event, value] : times) boundaries.push_back({ event, value });
    if (layout) bind_host_tails(graph, *record.host_tails, boundaries);
    return GraphTiming::conditioned(graph, std::vector<ServiceDuration>(graph.work.size(), record.semantic->service), std::move(boundaries));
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
    if (!notifications_.insert(identity).second) throw std::invalid_argument("notification condition consumed twice");
    return inputs_.notifications.at(identity);
}

std::array<TimeWindow, 2> ExecutionInputs::transfer(std::span<const InputPosition> posts) {
    std::vector<InputPosition> positions(posts.begin(), posts.end());
    std::ranges::sort(positions);
    for (const auto & post : positions) {
        if (next_.at(post.group) <= post.step) throw std::logic_error("CPU transfer precedes its checked input post");
    }
    if (!transfers_.insert(positions).second) throw std::invalid_argument("CPU transfer condition consumed twice");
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
    const bool strict = has_layouts && !inputs_.has_port_actions;
    const bool full = strict && !inputs_.has_cpu_steps;
    std::string_view scope = "supplied_conditions_and_earliest_causal_realization_not_cost_accuracy";
    if (full) scope = "measured_work_and_event_coverage";
    else if (strict) scope = "measured_action_endpoints_and_checked_cpu_protocol_bounds";
    else if (has_layouts) scope = "measured_action_layouts_and_shared_boundaries";
    return {
        full ? "fully_matched_native_endpoints" : "checked_causal_execution_inputs", scope, graph_count_, input_count_, notifications_.size(), transfers_.size()
    };
}

} // namespace prologue
