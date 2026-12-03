#include "core/serving/execution/timing.hpp"

#include <algorithm>
#include <ranges>
#include <stdexcept>
#include <string>
#include <utility>

#include "core/graph/dependency_order.hpp"
#include "core/graph/graph.hpp"

namespace prologue {

GraphTiming GraphTiming::conditioned(const CoarseGraph & graph, std::vector<ServiceDuration> work_ns, std::vector<BoundaryCondition> boundaries) {
    if (work_ns.size() != graph.work.size()) throw std::invalid_argument("graph timing requires one service declaration per work interval");
    GraphTiming result{ std::move(work_ns), std::move(boundaries) };
    if (std::ranges::all_of(result.work_ns, [](const auto & value) { return value.has_value(); })) return result;

    std::vector<std::vector<std::size_t>> next(graph.events.size());
    std::vector<std::optional<std::int64_t>> upper(graph.events.size());
    std::vector<std::optional<std::size_t>> by_event(graph.events.size());
    for (std::size_t index = 0; index < result.boundaries.size(); ++index) {
        const auto & boundary = result.boundaries[index];
        by_event.at(boundary.event) = index;
        if (const auto & window = boundary.effective_window()) upper[boundary.event] = window->end_ns;
    }
    for (const auto & edge : graph.edges) next[edge.source].push_back(edge.target);
    for (const auto & work : graph.work) next[work.start].push_back(work.finish);
    const auto ordered = dependency_order(next);

    // Named conditions bound their actual causal ancestors, never another stream's unrelated work.
    for (const auto event : std::views::reverse(ordered)) {
        for (const auto target : next[event]) {
            if (upper[target] && (!upper[event] || *upper[target] < *upper[event])) upper[event] = upper[target];
        }
    }
    for (std::size_t index = 0; index < graph.work.size(); ++index) {
        const auto & work = graph.work[index];
        if (result.work_ns[index]) continue;
        auto & existing = by_event[work.finish];
        if (existing && result.boundaries[*existing].effective_window()) continue;
        if (!upper[work.finish])
            throw std::invalid_argument("unknown work has no explicit or causal completion bound at " + graph.scopes[work.scope].info.site);

        const TimeWindow derived{ 0, *upper[work.finish] };
        if (existing) result.boundaries[*existing].derived_window = derived;
        else {
            existing = result.boundaries.size();
            result.boundaries.push_back({ work.finish, {}, {}, derived });
        }
    }
    return result;
}

} // namespace prologue
