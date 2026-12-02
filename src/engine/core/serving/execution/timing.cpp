#include "core/serving/execution/timing.hpp"

#include <algorithm>
#include <ranges>
#include <set>
#include <string>
#include <utility>

#include "core/graph/dependency_order.hpp"
#include "core/graph/graph.hpp"

namespace prologue {

Result<std::int64_t> same_ns_event_limit(std::int64_t value) {
    if (value <= 0) return invalid_value("same-nanosecond event budget must be positive", "/limits/max_same_ns_events");
    return value;
}

Result<GraphTiming> GraphTiming::conditioned(const CoarseGraph & graph, std::vector<ServiceDuration> work_ns, std::vector<BoundaryCondition> boundaries) {
    if (work_ns.size() != graph.work().size()) return invalid_value("graph timing requires one service declaration per work interval");
    GraphTiming result{ std::move(work_ns), std::move(boundaries) };
    if (std::ranges::all_of(result.work_ns, [](const auto & value) { return value.has_value(); })) return result;

    std::vector<std::vector<std::size_t>> next(graph.events().size());
    std::vector<std::optional<std::int64_t>> upper(graph.events().size());
    std::set<std::size_t> bounded;
    for (const auto & boundary : result.boundaries) {
        if (!boundary.window) continue;
        if (boundary.event >= upper.size()) return invalid_value("invalid invocation boundary condition");
        upper[boundary.event] = boundary.window->end_ns;
        bounded.insert(boundary.event);
    }
    for (const auto & edge : graph.edges()) next[edge.source].push_back(edge.target);
    for (const auto & work : graph.work()) next[work.start].push_back(work.finish);
    const auto ordered = dependency_order(next);

    // Named conditions bound their actual causal ancestors, never another stream's unrelated work.
    for (const auto event : std::views::reverse(ordered)) {
        for (const auto target : next[event]) {
            if (upper[target] && (!upper[event] || *upper[target] < *upper[event])) upper[event] = upper[target];
        }
    }
    for (std::size_t index = 0; index < graph.work().size(); ++index) {
        const auto & work = graph.work()[index];
        if (result.work_ns[index]) continue;
        if (bounded.contains(work.finish)) continue;
        if (!upper[work.finish])
            return invalid_value("unknown work has no explicit or causal completion bound at " + graph.scopes()[work.scope].info.site);

        result.boundaries.push_back({
            work.finish,
            TimeWindow{ 0, *upper[work.finish] }
        });
        bounded.insert(work.finish);
    }
    return result;
}

StructuredValue service_estimates(const GraphTiming & timing) {
    auto durations = StructuredValue::array();
    for (const auto duration : timing.work_ns) durations.push_back(duration ? StructuredValue(*duration) : nullptr);
    StructuredValue result{{"work_ns", std::move(durations)}};
    if (!timing.model_bindings.empty()) {
        auto bindings = StructuredValue::array();
        for (const auto binding : timing.model_bindings)
            bindings.push_back(binding ? StructuredValue(wire_ordinal(*binding)) : nullptr);
        result["model_bindings"] = std::move(bindings);
    }
    return result;
}

} // namespace prologue
