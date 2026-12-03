#include "core/graph/graph.hpp"

#include <algorithm>
#include <stdexcept>
#include <utility>
#include <vector>

#include "core/graph/dependency_order.hpp"

namespace prologue {

bool CoarseGraph::contains(std::size_t scope, std::size_t descendant) const {
    while (descendant > scope) descendant = *scopes[descendant].info.parent;
    return descendant == scope;
}

std::size_t CoarseGraph::common_scope(std::size_t left, std::size_t right) const {
    while (left != right) {
        if (left > right) left = *scopes[left].info.parent;
        else right = *scopes[right].info.parent;
    }
    return left;
}

const GraphPort & GraphScope::port(std::string_view name, Direction direction) const {
    const auto found = std::ranges::find_if(ports, [&](const auto & boundary) { return boundary.name == name && boundary.direction == direction; });
    if (found == ports.end()) throw std::invalid_argument("scope has no required port: " + std::string(name));
    return *found;
}

ValidatedSchedule validate_schedule(std::span<const Resource> resources, std::span<const GraphEvent> events, std::span<const GraphWork> work,
                                    std::span<const GraphEdge> edges) {
    std::vector<EventAdjacency::Edge> dependencies;
    dependencies.reserve(edges.size() + work.size());
    std::vector<std::optional<std::size_t>> work_finish(events.size());
    for (const auto & piece : work) {
        if (piece.start == piece.finish || work_finish[piece.start] || events[piece.start].resource != piece.resource
            || events[piece.finish].resource != piece.resource || piece.kind == WorkKind::Wait || piece.kind == WorkKind::Boundary)
            throw std::invalid_argument("invalid coarse work interval");
        work_finish[piece.start] = piece.finish;
        dependencies.emplace_back(piece.start, piece.finish);
    }
    for (const auto & edge : edges) dependencies.emplace_back(edge.source, edge.target);

    EventAdjacency successors(events.size(), std::move(dependencies));
    auto order = dependency_order(successors);
    if (order.size() != events.size()) throw std::invalid_argument("coarse graph contains a dependency cycle");

    std::vector<std::optional<std::size_t>> frontiers(resources.size());
    for (const auto event : order) {
        const auto resource = events[event].resource;
        if (!resources[resource].serial) continue;
        auto & previous = frontiers[resource];
        if (previous && !std::ranges::binary_search(successors[*previous], event))
            throw std::invalid_argument("serial resource has incomparable or discontinuous event boundaries");
        if (previous && work_finish[*previous] && *work_finish[*previous] != event)
            throw std::invalid_argument("coarse work crosses an unsplit serial resource boundary");
        previous = event;
    }
    return { std::move(successors), std::move(order) };
}

void CoarseGraph::validate() const {
    const auto [successors, order] = validate_schedule(resources, events, work, edges);
    std::vector<std::size_t> positions(events.size());
    for (std::size_t index = 0; index < order.size(); ++index) positions[order[index]] = index;

    const auto require_path = [&](std::size_t start, std::size_t finish) {
        if (positions[start] >= positions[finish]) throw std::invalid_argument("semantic interval must start before it finishes");
        const auto resource = events[start].resource;
        if (resource == events[finish].resource && resources[resource].serial) return;
        std::vector<bool> visited(events.size());
        std::vector pending{ start };
        while (!pending.empty()) {
            const auto event = pending.back();
            pending.pop_back();
            for (const auto target : successors[event]) {
                if (target == finish) return;
                if (positions[target] > positions[finish] || visited[target]) continue;
                visited[target] = true;
                pending.push_back(target);
            }
        }
        throw std::invalid_argument("semantic interval has no causal path");
    };

    for (const auto & scope : scopes) {
        for (const auto & access : scope.kv_accesses) require_path(access.start, access.finish);
        for (const auto & access : scope.slot_accesses) require_path(access.start, access.finish);
        for (const auto & port : scope.ports) {
            if (port.rendezvous) require_path(*port.rendezvous, port.event);
            if (port.wait && port.wait->begin != port.event) require_path(port.wait->begin, port.event);
        }
        if (const auto & row = scope.info.row_call) {
            const auto & packed = scopes[*scope.info.parent].port(row->parent_port, Direction::Output);
            const auto & written = scope.port(row->destination_port, Direction::Output);
            if (written.event != packed.event) require_path(written.event, packed.event);
        }
    }
}
} // namespace prologue
