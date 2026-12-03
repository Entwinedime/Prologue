#include "core/graph/graph.hpp"

#include "core/graph/dependency_order.hpp"

#include <algorithm>
#include <compare>
#include <cstdint>
#include <functional>
#include <map>
#include <set>
#include <span>
#include <stdexcept>
#include <string_view>
#include <tuple>
#include <utility>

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

void CoarseGraph::validate() const {
    if (!environment || scopes.empty())
        throw std::invalid_argument("coarse graph requires an environment and a root scope");
    validate_resources();
    validate_events();
    OrderedIntervals intervals;
    validate_ports(intervals);
    validate_state_access(intervals);
    validate_edges(intervals);
}

void CoarseGraph::validate_resources() const {
    std::set<std::tuple<ResourceKind, std::int64_t, std::string>> resource_ids;
    for (const auto & resource : resources) {
        if (!resource_ids.emplace(resource.kind, resource.rank, resource.identity).second)
            throw std::invalid_argument("coarse graph declares the same native resource twice");
    }
}

void CoarseGraph::validate_events() const {
    for (const auto & event : events) {
        if (event.scope >= scopes.size() || event.resource >= resources.size()) throw std::invalid_argument("graph event has an undefined scope or resource");
    }
}

void CoarseGraph::validate_ports(OrderedIntervals & ordered_intervals) const {
    std::map<std::string, std::string> buffers;
    struct TableWrites {
        std::string source_storage;
        std::set<std::size_t> members;
    };
    std::map<std::pair<std::size_t, std::string>, TableWrites> row_writers;
    for (std::size_t scope = 0; scope < scopes.size(); ++scope) {
        const auto parent = scopes[scope].info.parent;
        if ((scope == 0 && parent) || (scope != 0 && (!parent || *parent >= scope)))
            throw std::invalid_argument("graph scopes require one root and parents before children");

        if (const auto & row = scopes[scope].info.row_call) {
            if (!parent) throw std::invalid_argument("a row call requires a parent packing its destination");
            const auto & packed = scopes[*parent].port(row->parent_port, Direction::Output);
            const auto & source = scopes[scope].port(row->source_port, Direction::Input);
            const auto & destination = scopes[scope].port(row->destination_port, Direction::Output);
            if (!packed.tensor || !packed.tensor->packing || !source.tensor || !destination.tensor)
                throw std::invalid_argument("row call requires its input slice, written slice and packed parent output");
            const auto & slice = packed.tensor->packing->slices.at(row->member);
            const auto length = slice.target_end - slice.target_begin;
            const std::vector<std::int64_t> shape{ length };
            auto & writes = row_writers[{*parent, row->parent_port}];
            if (writes.members.empty()) writes.source_storage = source.tensor->storage;
            if (writes.source_storage != source.tensor->storage || packed.use != PortUse::Data || destination.use != PortUse::Data
                || !scopes[scope].info.admits_row_of(scopes[*parent].info, row->member, slice.request)
                || source.tensor->shape != shape || destination.tensor->shape != shape
                || destination.tensor->storage != packed.tensor->storage || destination.tensor->dtype != packed.tensor->dtype
                || destination.tensor->writer != scope || !writes.members.insert(row->member).second)
                throw std::invalid_argument("row call does not own the declared member and destination slice");

            // Publishing a packed output must follow every contributing device write, including writes on other streams.
            if (destination.event != packed.event) ordered_intervals.emplace(destination.event, packed.event);
        }
        if (scopes[scope].communication) {
            scopes[scope].communication->validate();
            if (scopes[scope].communication->ordered_service && scope != 0)
                throw std::invalid_argument("ordered peer service requires its own invocation");
            for (const auto & field : scopes[scope].communication->agreements) {
                const auto & port = scopes[scope].port(field.port, field.direction);
                if ((port.use != PortUse::Data && port.use != PortUse::Metadata) || !port.tensor)
                    throw std::invalid_argument("communication payload agreement requires a tensor port");
            }
        }
        std::size_t rendezvous = 0;
        std::set<std::pair<Direction, std::string>> ports;

        for (const auto & port : scopes[scope].ports) {
            if (port.name.empty() || !ports.emplace(port.direction, port.name).second || port.event >= events.size())
                throw std::invalid_argument("scope has an invalid or duplicate port");
            if (port.use == PortUse::Data && !port.tensor) throw std::invalid_argument("data ports require a tensor binding");
            if (port.use == PortUse::Signal && (port.signal.empty() || port.relation != Relation::Signal || port.tensor || port.wait || port.rendezvous))
                throw std::invalid_argument("completion signals require an identity and a pure signal boundary");
            if (port.tensor && port.tensor->writer && *port.tensor->writer >= scopes.size())
                throw std::invalid_argument("tensor writer is outside the observed scope tree");
            if (port.tensor && port.tensor->allocation && *port.tensor->allocation >= scopes.size())
                throw std::invalid_argument("tensor allocation is outside the observed scope tree");
            if (port.tensor && !port.tensor->buffer.empty()) {
                const auto & tensor = *port.tensor;
                const auto [found, inserted] = buffers.emplace(tensor.buffer, tensor.storage);
                if (tensor.allocation || (!inserted && found->second != tensor.storage))
                    throw std::invalid_argument("declared persistent buffer changes its allocation");
            }
            if (port.rendezvous) {
                ++rendezvous;

                if (!scopes[scope].communication || *port.rendezvous >= events.size() || port.direction != Direction::Output || port.use != PortUse::Control
                    || port.relation != Relation::Communication || port.tensor || port.wait)
                    throw std::invalid_argument("invalid communication completion port");
                if (resources[events[*port.rendezvous].resource].rank != scopes[scope].communication->rank
                    || resources[events[port.event].resource].rank != scopes[scope].communication->rank)
                    throw std::invalid_argument("communication boundary belongs to another rank");
                ordered_intervals.emplace(*port.rendezvous, port.event);
            }
            if (port.wait) {
                const auto & wait = *port.wait;
                if (port.direction != Direction::Input || port.use != PortUse::Control || port.relation != Relation::Signal || port.tensor
                    || wait.resource >= resources.size() || resources[wait.resource].kind != ResourceKind::Stream || wait.begin >= events.size()
                    || events[wait.begin].resource != events[port.event].resource)
                    throw std::invalid_argument("invalid stream wait port");
                if (resources.at(events[port.event].resource).kind != ResourceKind::Thread)
                    throw std::invalid_argument("stream synchronization requires a host thread boundary");
                if (wait.begin != port.event) ordered_intervals.emplace(wait.begin, port.event);
            }
        }
        if (rendezvous != (scopes[scope].communication ? 1U : 0U)) throw std::invalid_argument("communication scope requires one completion port");
    }
    for (const auto & [output, writers] : row_writers) {
        const auto & tensor = *scopes[output.first].port(output.second, Direction::Output).tensor;
        if (writers.members.size() != tensor.packing->slices.size()) throw std::invalid_argument("packed output has a member without a row writer");
    }
}

void CoarseGraph::validate_state_access(OrderedIntervals & ordered_intervals) const {
    for (std::size_t scope = 0; scope < scopes.size(); ++scope) {
        const auto check_interval = [&](const auto & access) {
            if (access.value.pool.empty()) throw std::invalid_argument("state access has no pool binding");
            if (access.start >= events.size() || access.finish >= events.size() || !contains(events[access.start].scope, scope)
                || !contains(events[access.finish].scope, scope))
                throw std::invalid_argument("state access has an invalid semantic interval");
            const auto resource = events[access.start].resource;
            if (resource != events[access.finish].resource) throw std::invalid_argument("state access interval changes execution resource");
            ordered_intervals.emplace(access.start, access.finish);
        };
        for (const auto & access : scopes[scope].kv_accesses) check_interval(access);
        for (const auto & access : scopes[scope].slot_accesses) {
            if (access.value.field.empty() || access.value.members.empty()) throw std::invalid_argument("slot access has an incomplete binding");
            check_interval(access);
        }
    }
}

ValidatedSchedule validate_schedule(std::span<const Resource> resources, std::span<const GraphEvent> events, std::span<const GraphWork> work,
                                    std::span<const GraphEdge> edges) {
    // A work interval contributes start -> finish; waiting itself contributes no additional cost.
    std::vector<EventAdjacency::Edge> dependencies;
    dependencies.reserve(edges.size() + work.size());
    std::vector<std::optional<std::size_t>> work_finish(events.size());
    for (const auto & piece : work) {
        if (piece.resource >= resources.size() || piece.start >= events.size() || piece.finish >= events.size() || piece.start == piece.finish
            || piece.kind == WorkKind::Wait || piece.kind == WorkKind::Boundary)
            throw std::invalid_argument("invalid coarse work interval");
        if (events[piece.start].resource != piece.resource || events[piece.finish].resource != piece.resource)
            throw std::invalid_argument("work interval changes resource between entry and completion");
        if (work_finish[piece.start]) throw std::invalid_argument("coarse work is charged twice at one entry boundary");

        work_finish[piece.start] = piece.finish;
        dependencies.emplace_back(piece.start, piece.finish);
    }
    for (const auto & edge : edges) {
        if (edge.source >= events.size() || edge.target >= events.size() || edge.source == edge.target)
            throw std::invalid_argument("invalid coarse dependency endpoint");
        dependencies.emplace_back(edge.source, edge.target);
    }
    EventAdjacency successors(events.size(), std::move(dependencies));
    auto order = dependency_order(successors);
    std::vector<std::optional<std::size_t>> frontiers(resources.size());
    for (const auto event : order) {
        // Serial resources must carry an explicit chain, not rely on a topological tie-break.
        const auto resource = events[event].resource;
        if (resources[resource].serial) {
            if (frontiers[resource] && !std::ranges::binary_search(successors[*frontiers[resource]], event))
                throw std::invalid_argument("serial resource has incomparable or discontinuous event boundaries");
            if (frontiers[resource] && work_finish[*frontiers[resource]] && *work_finish[*frontiers[resource]] != event)
                throw std::invalid_argument("coarse work crosses an unsplit serial resource boundary");
            frontiers[resource] = event;
        }
    }
    if (order.size() != events.size()) throw std::invalid_argument("coarse graph contains a dependency cycle");
    return { std::move(successors), std::move(order) };
}

void CoarseGraph::validate_edges(const OrderedIntervals & ordered_intervals) const {
    const auto [successors, order] = validate_schedule(resources, events, work, edges);
    std::set<std::size_t> collective_scopes;
    for (const auto & piece : work) {
        if (piece.scope >= scopes.size()) throw std::invalid_argument("invalid coarse work interval");
        if (!contains(events[piece.start].scope, piece.scope) || !contains(events[piece.finish].scope, piece.scope))
            throw std::invalid_argument("work interval is owned by an unrelated semantic scope");
        if (piece.copy) piece.copy->bytes(scopes[piece.scope].info.parameters);
        if (piece.kind == WorkKind::Collective) {
            const auto & group = scopes[piece.scope].communication;
            if (!group || std::ranges::find(group->required, group->rank) == group->required.end() || resources[piece.resource].rank != group->rank
                || !collective_scopes.insert(piece.scope).second)
                throw std::invalid_argument("collective work requires one interval on its participating rank's resource");
            if (group->ordered_service && resources[piece.resource].kind != ResourceKind::Service)
                throw std::invalid_argument("ordered peer service requires a staged transport interval");
        }
    }
    if (scopes.front().communication && scopes.front().communication->ordered_service && !collective_scopes.contains(0))
        throw std::invalid_argument("ordered peer service requires a collective interval");

    std::vector<std::size_t> positions(events.size());
    for (std::size_t index = 0; index < order.size(); ++index) positions[order[index]] = index;

    // Topological order alone cannot prove causality across resources or concurrent service intervals.
    for (const auto & [start, finish] : ordered_intervals) {
        if (positions[start] >= positions[finish]) throw std::invalid_argument("semantic interval must start before it finishes");
        const auto resource = events[start].resource;
        if (resource == events[finish].resource && resources[resource].serial) continue;

        std::vector<bool> reached(events.size());
        std::vector<std::size_t> pending{ start };
        reached[start] = true;
        while (!pending.empty() && !reached[finish]) {
            const auto event = pending.back();
            pending.pop_back();
            for (const auto target : successors[event]) {
                if (reached[target] || positions[target] > positions[finish]) continue;
                reached[target] = true;
                pending.push_back(target);
            }
        }
        if (!reached[finish])
            throw std::invalid_argument("semantic interval has no causal path: " + std::to_string(start) + " -> " + std::to_string(finish));
    }
}

} // namespace prologue
