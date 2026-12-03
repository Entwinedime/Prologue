#include "core/graph/projection.hpp"

#include <algorithm>
#include <cstddef>
#include <limits>
#include <ranges>
#include <stdexcept>
#include <unordered_map>
#include <utility>
#include <vector>

#include "core/graph/dependency_order.hpp"

namespace prologue {
namespace {

constexpr auto absent = std::numeric_limits<std::size_t>::max();

struct EventLinks {
    std::size_t next = absent;
    std::size_t work = absent;
    std::vector<std::size_t> submissions_in;
    std::vector<std::size_t> submissions_out;
    bool cut = false;
    bool wait = false;
    bool fixed_release = false;
    bool burst_tail = false;
};

struct Burst {
    std::size_t head;
    std::size_t tail;
    bool emits;
    std::vector<std::size_t> interior;
    std::vector<std::size_t> work;
};

struct ActionControl {
    std::size_t resource = absent;
    bool contiguous = true;
    std::unordered_map<std::size_t, std::size_t> thread_tails;
    std::unordered_map<std::size_t, std::size_t> stream_limits;
};

struct ThreadVisibility {
    bool active = false;
    bool service = false;
    std::vector<std::size_t> streams;
};

EventAdjacency dependencies(const CoarseGraph & graph) {
    std::vector<EventAdjacency::Edge> edges;
    edges.reserve(graph.edges.size() + graph.work.size());
    for (const auto & piece : graph.work) edges.emplace_back(piece.start, piece.finish);
    for (const auto & edge : graph.edges) edges.emplace_back(edge.source, edge.target);
    return { graph.events.size(), std::move(edges) };
}

auto collect_lane_links(const CoarseGraph & graph, std::span<const std::size_t> order, std::span<EventLinks> links, bool submission) {
    std::vector<std::vector<std::size_t>> lanes(graph.resources.size());
    for (const auto event : order) {
        const auto resource = graph.events[event].resource;
        const auto & descriptor = graph.resources[resource];
        if (descriptor.kind == ResourceKind::Thread && descriptor.serial && (descriptor.role == (submission ? "submission" : "control")))
            lanes[resource].push_back(event);
    }
    for (const auto & lane : lanes) {
        for (std::size_t i = 1; i < lane.size(); ++i) links[lane[i - 1]].next = lane[i];
    }
    return lanes;
}

struct CoarsenContext {
    const CoarseGraph & graph;
    bool submission;
    std::size_t count = graph.events.size();
    EventAdjacency next = dependencies(graph);
    std::vector<std::size_t> order = dependency_order(next);
    std::vector<EventLinks> links = std::vector<EventLinks>(count);
    std::vector<std::vector<std::size_t>> lanes{};
    std::vector<std::size_t> positions = std::vector<std::size_t>(count);
    std::vector<std::size_t> action = std::vector<std::size_t>(graph.scopes.size());
    std::vector<std::vector<std::size_t>> retained_by = std::vector<std::vector<std::size_t>>(count);
    std::vector<bool> wait_finish = std::vector<bool>(count);
    std::vector<ActionControl> controls = std::vector<ActionControl>(graph.scopes.size());
    std::vector<ThreadVisibility> visibility = std::vector<ThreadVisibility>(graph.resources.size());
    std::vector<std::size_t> control_before = std::vector<std::size_t>(count);
    std::vector<bool> control_after = std::vector<bool>(count);
    std::vector<std::vector<std::size_t>> submitted_streams = std::vector<std::vector<std::size_t>>(submission ? 0 : count);
    std::vector<bool> signal = std::vector<bool>(count);
    std::vector<bool> local_order = std::vector<bool>(count);

    std::size_t action_of(std::size_t event) const { return action[graph.events[event].scope]; }
};

void add_stream(std::vector<std::size_t> & streams, std::size_t stream) {
    if (!std::ranges::contains(streams, stream)) streams.push_back(stream);
}

void bind_scope_boundaries(CoarsenContext & context) {
    const auto & graph = context.graph;
    for (std::size_t i = 0; i < context.order.size(); ++i) context.positions[context.order[i]] = i;

    for (std::size_t scope_id = 0; scope_id < graph.scopes.size(); ++scope_id) {
        const auto & scope = graph.scopes[scope_id];
        const auto parent = scope.info.parent.value_or(0);
        context.action[scope_id] = parent == 0 ? scope_id : context.action[parent];
        const auto protect = [&](std::size_t event) {
            context.links[event].cut = true;
            if (graph.events[event].scope != scope_id) context.retained_by[event].push_back(scope_id);
        };
        for (const auto & port : scope.ports) {
            protect(port.event);
            if (port.rendezvous) protect(*port.rendezvous);
            if (port.wait) {
                protect(port.wait->begin);
                context.links[port.wait->begin].wait = true;
                context.wait_finish[port.event] = true;
            }
        }
        for (const auto & access : scope.kv_accesses) {
            protect(access.start);
            protect(access.finish);
        }
        for (const auto & access : scope.slot_accesses) {
            protect(access.start);
            protect(access.finish);
        }
    }

    for (std::size_t work = 0; work < graph.work.size(); ++work) {
        const auto & piece = graph.work[work];
        context.links[piece.start].work = work;
        for (const auto event : { piece.start, piece.finish }) {
            if (graph.events[event].scope != piece.scope) context.retained_by[event].push_back(piece.scope);
        }
        if (piece.kind != WorkKind::Host || piece.copy || !piece.primitives.empty()) context.links[piece.start].cut = context.links[piece.finish].cut = true;
    }
}

void bracket_control(CoarsenContext & context) {
    const auto & graph = context.graph;
    std::vector<std::size_t> previous_action(graph.resources.size(), absent);
    for (const auto event : context.order) {
        const auto resource = graph.events[event].resource;
        const auto & descriptor = graph.resources[resource];
        if (descriptor.kind != ResourceKind::Thread) continue;
        context.visibility[resource].active = true;
        const auto owner = context.action_of(event);
        auto & control = context.controls[owner];
        const auto [_, inserted] = control.thread_tails.insert_or_assign(resource, event);
        if (descriptor.serial && descriptor.role == "control") {
            if ((control.resource != absent && control.resource != resource) || (!inserted && previous_action[resource] != owner)) control.contiguous = false;
            control.resource = resource;
            previous_action[resource] = owner;
        }
    }

    // Prove control order through paths that survive extracting the action. Recorded wait signals are replayed dynamically.
    const auto action_edge = [&](auto source, auto target) {
        return context.action_of(source) == context.action_of(target)
               && !(context.wait_finish[target] && graph.resources[graph.events[source].resource].kind == ResourceKind::Stream);
    };
    for (const auto event : context.order) {
        const auto & control = context.controls[context.action_of(event)];
        if (control.contiguous && control.resource == graph.events[event].resource) {
            context.control_before[event] = context.positions[event] + 1;
            context.control_after[event] = true;
        }
        for (const auto target : context.next[event]) {
            if (action_edge(event, target)) context.control_before[target] = std::max(context.control_before[target], context.control_before[event]);
        }
    }
    for (const auto event : context.order | std::views::reverse) {
        // Recorded dependencies establish the capture's exit bracket, including its observed wait signals.
        for (const auto target : context.next[event]) {
            if (context.control_after[target] && context.action_of(event) == context.action_of(target)) context.control_after[event] = true;
        }
    }
}

void mark_boundary_cuts(CoarsenContext & context) {
    const auto & graph = context.graph;
    const auto record_visibility = [&](std::size_t thread, std::size_t other) {
        if (graph.resources[thread].kind != ResourceKind::Thread) return;
        const auto kind = graph.resources[other].kind;
        if (kind == ResourceKind::Stream) add_stream(context.visibility[thread].streams, other);
        if (kind == ResourceKind::Service) context.visibility[thread].service = true;
    };

    for (const auto & edge : graph.edges) {
        const auto source = edge.source;
        const auto target = edge.target;
        const auto source_resource = graph.events[source].resource;
        const auto target_resource = graph.events[target].resource;
        if (!context.submission && source_resource != target_resource) {
            record_visibility(source_resource, target_resource);
            record_visibility(target_resource, source_resource);
        }
        if (edge.kind == Relation::Signal) context.signal[target] = true;
        if (edge.kind == Relation::Submission) context.links[target].submissions_in.push_back(source);
        if (edge.kind == Relation::Order && context.links[source].next == target) context.local_order[source] = true;
        else if (edge.kind == Relation::Submission && source_resource != target_resource) {
            context.links[source].submissions_out.push_back(target);
            if (!context.lanes[source_resource].empty() && !context.lanes[target_resource].empty()) {
                context.links[source].fixed_release = true;
                context.links[target].cut = true;
            }
        }
        else { context.links[source].cut = context.links[target].cut = true; }
    }
}

void trace_submissions(CoarsenContext & context) {
    const auto & graph = context.graph;
    std::vector<std::optional<std::size_t>> waiters(graph.resources.size()), observed(context.count);
    std::vector<std::unordered_map<std::size_t, std::size_t>> action_waits(graph.scopes.size());
    const auto observe = [](std::optional<std::size_t> & current, std::size_t waiter) { current = !current || *current == waiter ? waiter : absent; };

    for (std::size_t scope_id = 0; scope_id < graph.scopes.size(); ++scope_id) {
        for (const auto & port : graph.scopes[scope_id].ports) {
            if (!port.wait) continue;
            const auto [stream, begin] = *port.wait;
            const auto thread = graph.events[begin].resource;
            add_stream(context.visibility[thread].streams, stream);
            const auto owner = context.action[scope_id];
            if (thread != context.controls[owner].resource && context.action_of(begin) == owner && context.control_before[begin] != 0
                && context.control_after[begin]) {
                auto & waits = action_waits[owner];
                const auto [found, inserted] = waits.try_emplace(stream, thread);
                if (!inserted && found->second != thread) found->second = absent;
            }
            else { observe(waiters[stream], thread); }
        }
    }
    mark_boundary_cuts(context);

    // Queue acceptance follows Submission edges to their ultimate roots, even across the dequeue lane.
    for (const auto event : context.order | std::views::reverse) {
        const auto resource = graph.events[event].resource;
        const auto & roots = context.links[event].submissions_in;
        if (waiters[resource]) observe(observed[event], *waiters[resource]);
        const auto & waits = action_waits[context.action_of(event)];
        if (const auto waiter = waits.find(resource); waiter != waits.end()) observe(observed[event], waiter->second);
        if (observed[event]) {
            if (roots.empty() && *observed[event] != resource) context.links[event].fixed_release = true;
            for (const auto root : roots) observe(observed[root], *observed[event]);
        }
        if (!context.submission) {
            auto & streams = context.submitted_streams[event];
            if (!roots.empty() && graph.resources[resource].kind == ResourceKind::Stream) add_stream(streams, resource);
            for (const auto root : roots)
                for (const auto stream : streams) add_stream(context.submitted_streams[root], stream);
            if (graph.resources[resource].kind == ResourceKind::Thread)
                for (const auto stream : streams) add_stream(context.visibility[resource].streams, stream);
        }
    }
    for (std::size_t event = 0; event < context.count; ++event) {
        auto & link = context.links[event];
        std::ranges::sort(link.submissions_in);
        if (link.submissions_out.empty()) {
            if (!context.submission && !link.submissions_in.empty()) link.cut = true;
            continue;
        }

        const auto scope = graph.events[event].scope;
        for (const auto target : link.submissions_out) {
            // Action extraction retains a boundary by ownership, work or an explicit reference.
            // A new Order has no declared-input substitute in any of those cuts.
            if (context.signal[target] || !graph.contains(graph.events[target].scope, scope)
                || std::ranges::any_of(context.retained_by[target], [&](auto owner) { return !graph.contains(owner, scope); }))
                link.fixed_release = true;
        }
        link.cut = link.cut || link.fixed_release;
    }
}

std::size_t release_limit(CoarsenContext & context, std::size_t event) {
    const auto & graph = context.graph;
    const auto resource = graph.events[event].resource;
    auto & control = context.controls[context.action_of(event)];
    auto limit = context.count;
    for (const auto stream : context.submitted_streams[event]) {
        const auto [cached, inserted] = control.stream_limits.try_emplace(stream, context.count);
        if (inserted) {
            for (std::size_t other = 0; other < context.visibility.size(); ++other) {
                const auto & descriptor = graph.resources[other];
                if (other == resource || descriptor.kind != ResourceKind::Thread) continue;
                const auto & view = context.visibility[other];
                if (!view.active || descriptor.role != "submission") {
                    cached->second = 0;
                    break;
                }

                if (view.streams.empty() ? view.service : !std::ranges::contains(view.streams, stream)) continue;
                const auto tail = control.thread_tails.find(other);
                const auto before = descriptor.serial && tail != control.thread_tails.end() ? context.control_before[tail->second] : 0;
                cached->second = std::min(cached->second, before);
            }
        }
        limit = std::min(limit, cached->second);
    }
    return limit;
}

std::vector<Burst> collect_bursts(CoarsenContext & context) {
    const auto & graph = context.graph;
    std::vector<Burst> bursts;
    for (const auto & lane : context.lanes) {
        if (lane.size() < 3) continue;
        const auto host_scope = [&](std::size_t pos) {
            const auto work = context.links[lane[pos]].work;
            if (work == absent) return absent;
            const auto & piece = graph.work[work];
            return piece.kind == WorkKind::Host && !piece.copy && piece.primitives.empty() ? piece.scope : absent;
        };
        const auto add = [&](std::size_t first, std::size_t last, bool emits) {
            if (last <= first + 1) return;
            Burst burst{ lane[first], lane[last], emits, {}, {} };
            for (auto i = first; i < last; ++i) {
                const auto work = context.links[lane[i]].work;
                if (work != absent) burst.work.push_back(work);
                if (i > first) burst.interior.push_back(lane[i]);
            }
            if (burst.work.size() <= 1) return;
            if (emits) context.links[burst.tail].burst_tail = true;
            bursts.push_back(std::move(burst));
        };

        const auto add_pure = [&](std::size_t first, std::size_t last) {
            auto begin = first;
            for (auto i = first; i < last; ++i) {
                const auto & link = context.links[lane[i]];
                if (!link.submissions_in.empty() || link.work == absent) {
                    add(begin, i, false);
                    begin = link.work == absent ? i + 1 : i;
                }
            }
            add(begin, last, false);
        };

        for (std::size_t begin = 0; begin + 1 < lane.size();) {
            const auto scope = host_scope(begin);
            if (scope == absent) {
                ++begin;
                continue;
            }
            auto end = begin + 1;
            auto last_host = end;
            for (; end + 1 < lane.size(); ++end) {
                if (context.links[lane[end]].cut || graph.events[lane[end]].scope != scope) break;
                const auto owner = host_scope(end);
                if (owner == scope) last_host = end + 1;
                else if (!context.submission || context.links[lane[end]].work != absent || !context.local_order[lane[end]]) break;
            }
            end = last_host;

            auto first = begin;
            while (first < end) {
                auto head = first;
                const auto emits = [&](auto position) {
                    const auto & link = context.links[lane[position]];
                    return !link.submissions_out.empty() && !link.burst_tail;
                };
                while (head < end && !emits(head)) ++head;
                if (!emits(head)) {
                    add_pure(first, end);
                    break;
                }

                // Unreleased leading work and trailing work are independent of the emission span.
                add_pure(first, head);
                auto tail = head;
                const auto start = lane[head];
                const auto & roots = context.links[start].submissions_in;
                if (!context.links[start].wait && !context.links[start].fixed_release && (!roots.empty() || !context.submission)
                    && graph.events[start].scope == scope) {
                    const bool moves_roots = roots.empty();
                    auto limit = moves_roots ? release_limit(context, start) : context.count;
                    for (auto boundary = head + 1; boundary <= end; ++boundary) {
                        const auto release = lane[boundary];
                        const auto & link = context.links[release];
                        // All redirected incoming edges must still go forward in the original order.
                        // Moved outgoing edges go forward by the lane chain; tail edges keep their target.
                        if ((!link.submissions_in.empty() && link.submissions_in != roots)
                            || std::ranges::any_of(link.submissions_in, [&](auto root) { return context.positions[root] >= context.positions[start]; }))
                            break;
                        if (link.submissions_out.empty()) continue;
                        if (link.fixed_release || graph.events[release].scope != scope || link.submissions_in != roots) break;

                        // A later invocation can observe the queue after its own serial tail.
                        if (moves_roots) {
                            limit = std::min(limit, release_limit(context, release));
                            if (context.positions[release] >= limit) break;
                        }
                        tail = boundary;
                    }
                }
                add(head, tail, true);
                first = tail > head ? tail : head + 1;
            }
            begin = end;
        }
    }
    return bursts;
}

std::vector<Burst> find_bursts(const CoarseGraph & graph, bool submission) {
    CoarsenContext context{ graph, submission };
    if (context.order.size() != context.count) throw std::invalid_argument("native graph contains a dependency cycle");

    context.lanes = collect_lane_links(graph, context.order, context.links, submission);
    bind_scope_boundaries(context);
    bracket_control(context);
    trace_submissions(context);
    return collect_bursts(context);
}

void rewrite_evidence(ProjectionEvidence & evidence, const CoarseGraph & graph, const std::vector<Burst> & bursts, const std::vector<bool> & removed,
                      const std::vector<std::size_t> & event_ids, const std::vector<std::size_t> & work_ids) {
    for (auto & burst : evidence.work_bursts) burst.work = work_ids[burst.work];
    for (auto & folded : evidence.folded_events) {
        folded.work = work_ids[folded.work];
        folded.head_event = event_ids[folded.head_event];
        folded.tail_event = event_ids[folded.tail_event];
    }

    for (const auto & burst : bursts) {
        ProjectionWorkBurst record{ work_ids[burst.work.front()], {} };
        for (const auto original : burst.work) {
            const auto & piece = graph.work[original];
            record.spans.push_back({ evidence.work_spans[original], evidence.events[piece.start].order, evidence.events[piece.finish].order });
        }
        for (const auto event : burst.interior) {
            const auto & anchor = evidence.events[event];
            evidence.folded_events.push_back({
                { anchor.span, anchor.order },
                record.work,
                event_ids[burst.head],
                event_ids[burst.tail]
            });
        }
        evidence.work_bursts.push_back(std::move(record));
    }

    std::vector<ProjectionEventEvidence> retained_events;
    retained_events.reserve(evidence.events.size());
    for (std::size_t i = 0; i < removed.size(); ++i) {
        if (!removed[i]) retained_events.push_back(evidence.events[i]);
    }
    std::vector<std::size_t> retained_work;
    retained_work.reserve(work_ids.size());
    for (std::size_t i = 0; i < work_ids.size(); ++i) {
        if (work_ids[i] != absent) retained_work.push_back(evidence.work_spans[i]);
    }
    evidence.events = std::move(retained_events);
    evidence.work_spans = std::move(retained_work);
}

void apply(CoarseGraph & graph, ProjectionEvidence * evidence, const std::vector<Burst> & bursts) {
    if (bursts.empty()) return;
    const auto count = graph.events.size();
    std::vector<std::size_t> heads(count, absent), work_owners(graph.work.size(), absent);
    std::vector<bool> removed(count);
    for (std::size_t i = 0; i < bursts.size(); ++i) {
        const auto & burst = bursts[i];
        if (burst.emits) heads[burst.tail] = burst.head;
        for (const auto event : burst.interior) {
            heads[event] = burst.head;
            removed[event] = true;
        }
        for (const auto work : burst.work) work_owners[work] = i;
    }
    std::vector<std::size_t> event_ids(count, absent);
    std::vector<GraphEvent> events;
    events.reserve(count);
    for (std::size_t i = 0; i < count; ++i) {
        if (!removed[i]) {
            event_ids[i] = events.size();
            events.push_back(graph.events[i]);
        }
    }

    std::vector<std::size_t> work_ids(graph.work.size(), absent);
    std::vector<GraphWork> work;
    work.reserve(graph.work.size());
    for (std::size_t i = 0; i < graph.work.size(); ++i) {
        auto piece = graph.work[i];
        const auto owner = work_owners[i];
        if (owner != absent) {
            const auto & burst = bursts[owner];
            if (i != burst.work.front()) continue;
            piece.start = burst.head;
            piece.finish = burst.tail;
        }
        work_ids[i] = work.size();
        piece.start = event_ids[piece.start];
        piece.finish = event_ids[piece.finish];
        work.push_back(std::move(piece));
    }

    std::vector<GraphEdge> edges;
    edges.reserve(graph.edges.size());
    for (auto edge : graph.edges) {
        if (edge.kind == Relation::Submission && graph.events[edge.source].resource != graph.events[edge.target].resource) {
            auto source = edge.source;
            auto target = edge.target;
            if (heads[source] != absent) {
                // The last native release witnesses a service-start gate even after its queue origin moves.
                if (!removed[source]) edges.push_back({ event_ids[source], event_ids[target], Relation::Order });
                source = heads[source];
            }
            if (removed[target]) target = heads[target];
            edges.push_back({ event_ids[source], event_ids[target], edge.kind });
        }
        else if (!removed[edge.source] && !removed[edge.target]) { edges.push_back({ event_ids[edge.source], event_ids[edge.target], edge.kind }); }
    }
    std::ranges::sort(edges);
    const auto duplicates = std::ranges::unique(edges);
    edges.erase(duplicates.begin(), duplicates.end());

    for (auto & scope : graph.scopes) {
        for (auto & port : scope.ports) {
            port.event = event_ids[port.event];
            if (port.wait) port.wait->begin = event_ids[port.wait->begin];
            if (port.rendezvous) *port.rendezvous = event_ids[*port.rendezvous];
        }
        for (auto & access : scope.kv_accesses) {
            access.start = event_ids[access.start];
            access.finish = event_ids[access.finish];
        }
        for (auto & access : scope.slot_accesses) {
            access.start = event_ids[access.start];
            access.finish = event_ids[access.finish];
        }
    }

    if (evidence) rewrite_evidence(*evidence, graph, bursts, removed, event_ids, work_ids);
    graph.events = std::move(events);
    graph.work = std::move(work);
    graph.edges = std::move(edges);
}
} // namespace

CoarsenStats coarsen_host_bursts(CoarseGraph & graph, ProjectionEvidence * evidence) {
    const auto events = graph.events.size();
    const auto work = graph.work.size();
    apply(graph, evidence, find_bursts(graph, false));
    apply(graph, evidence, find_bursts(graph, true));
    return { events - graph.events.size(), work - graph.work.size() };
}
} // namespace prologue
