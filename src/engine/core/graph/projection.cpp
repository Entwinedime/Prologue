#include "core/graph/projection.hpp"

#include "core/contracts/checked_duration.hpp"

#include <algorithm>
#include <array>
#include <functional>
#include <map>
#include <optional>
#include <set>
#include <utility>
#include <vector>

namespace prologue {
namespace {

struct NativeWorkRange {
    std::size_t span;
    NativeOrder begin;
    NativeOrder end;
};

enum class CoarseningRule { Atomic, HostPrimitive, HostRepeat, StreamPrimitive, StreamRepeat };

struct WorkProvenance {
    std::vector<NativeWorkRange> ranges;
    CoarseningRule rule = CoarseningRule::Atomic;
    std::vector<NativeAnchor> release;
};

struct EventProvenance {
    NativeAnchor primary;
    std::vector<std::size_t> spans;
};

struct ProjectionEvidence {
    std::vector<EventProvenance> events;
    std::vector<WorkProvenance> work;

    Result<StructuredValue> document(const NativeObservation & observation, const CoarseGraph & graph) const;
};

struct Boundary {
    std::vector<std::size_t> entering;
    std::vector<std::size_t> touching;
};

struct SerialEvents {
    std::size_t first;
    std::vector<NativeOrder> positions;
};

void sort_positions(std::vector<NativeOrder> & positions) {
    std::ranges::sort(positions);
    const auto duplicates = std::ranges::unique(positions);
    positions.erase(duplicates.begin(), duplicates.end());
}

std::size_t position_index(const std::vector<NativeOrder> & positions, NativeOrder order) {
    const auto found = std::ranges::lower_bound(positions, order);
    // Every caller uses a coordinate inserted into this lane before projection.
    return static_cast<std::size_t>(found - positions.begin());
}

class ResourceProjection {
public:
    ResourceProjection(const NativeObservation & observation, GraphBuilder & graph, ProjectionEvidence & evidence)
        : observation_(observation),
          graph_(graph),
          evidence_(evidence) {}

    Result<void> project() {
        std::vector<std::vector<std::size_t>> members(observation_.resources.size());
        cuts_.resize(observation_.spans.size());
        service_first_.resize(observation_.spans.size());
        serial_events_.resize(observation_.resources.size());
        for (std::size_t span = 0; span < observation_.spans.size(); ++span) {
            const auto & region = observation_.spans[span];
            members[region.resource].push_back(span);
            cuts_[span] = { region.begin, region.end };
        }
        for (const auto & scope : observation_.scopes) {
            for (const auto & access : scope.kv_accesses) {
                add(access.start);
                add(access.finish);
            }
            for (const auto & access : scope.slot_accesses) {
                add(access.start);
                add(access.finish);
            }
            for (const auto & port : scope.ports) {
                add(port.at);

                if (port.wait) add(port.wait->begin);
                if (port.rendezvous) add(*port.rendezvous);
            }
        }
        for (const auto & edge : observation_.dependencies) {
            add(edge.source);
            add(edge.target);
        }
        for (auto & cuts : cuts_) sort_positions(cuts);

        for (std::size_t resource = 0; resource < members.size(); ++resource) {
            const auto & native = observation_.resources[resource];
            if (!members[resource].empty() && !native.observed) return invalid_value("required native resource was not observed");

            if (native.descriptor.serial) {
                if (auto projected = serial(resource, members[resource]); !projected) return projected;
            }
            else {
                for (const auto span : members[resource]) service(span);
            }
        }
        return {};
    }

    std::size_t event(NativeAnchor at) const {
        const auto resource = observation_.spans[at.span].resource;
        if (observation_.resources[resource].descriptor.serial) {
            const auto & serial = serial_events_[resource];
            return serial.first + position_index(serial.positions, at.order);
        }
        return service_first_[at.span] + position_index(cuts_[at.span], at.order);
    }

private:
    void add(NativeAnchor at) { cuts_[at.span].push_back(at.order); }

    void interval(std::size_t resource, std::optional<std::size_t> span, NativeOrder begin, NativeOrder end, std::size_t start, std::size_t finish) {
        if (span) {
            const auto & region = observation_.spans[*span];
            const bool timed = region.kind != WorkKind::Wait && region.kind != WorkKind::Boundary;
            const bool payload = region.kind == WorkKind::Host || region.supplied_operand || observation_.resources[resource].has_payload(begin, end);
            if (timed && payload) {

                // Only the entire native copy carries the measured operand. An internal cut cannot copy it twice.
                const auto copy = begin == region.begin && end == region.end ? region.copy : nullptr;
                graph_.work.push_back({ region.scope, resource, region.kind, start, finish, copy });
                evidence_.work.push_back({{{*span, begin, end}}, CoarseningRule::Atomic, {}});
                return;
            }
        }
        graph_.edges.push_back({ start, finish, Relation::Order });
    }

    Result<void> serial(std::size_t resource, const std::vector<std::size_t> & spans) {
        auto & [first_event, positions] = serial_events_[resource];
        first_event = graph_.events.size();
        for (const auto span : spans) positions.insert(positions.end(), cuts_[span].begin(), cuts_[span].end());
        sort_positions(positions);

        std::vector<Boundary> boundaries(positions.size());
        for (const auto span : spans) {
            const auto & region = observation_.spans[span];
            auto & begin = boundaries[position_index(positions, region.begin)];
            auto & end = boundaries[position_index(positions, region.end)];
            if (region.begin != region.end) begin.entering.push_back(span);
            begin.touching.push_back(span);
            end.touching.push_back(span);
        }

        std::vector<std::size_t> active;
        std::optional<std::size_t> previous;
        NativeOrder previous_order = 0;
        for (std::size_t index = 0; index < positions.size(); ++index) {
            const auto position = positions[index];
            auto & boundary = boundaries[index];

            // A touching boundary belongs to both sides; moving it into only the entering child would lose an import.
            const auto preceding = active.empty() ? std::nullopt : std::optional(active.back());
            std::optional<std::size_t> owner;
            if (preceding) owner = observation_.spans[*preceding].scope;

            while (!active.empty() && observation_.spans[active.back()].end == position) active.pop_back();
            std::ranges::sort(boundary.entering, [this](auto left, auto right) {
                const auto & first = observation_.spans[left];
                const auto & second = observation_.spans[right];
                if (first.end != second.end) return first.end > second.end;
                if (first.scope != second.scope) return first.scope < second.scope;
                return first.kind != WorkKind::Wait && second.kind == WorkKind::Wait;
            });
            for (const auto span : boundary.entering) {
                const auto & entering = observation_.spans[span];
                if (!active.empty()) {
                    const auto & parent = observation_.spans[active.back()];
                    if (entering.end > parent.end || !graph_.contains(parent.scope, entering.scope))
                        return invalid_value("serial native spans overlap without a nested semantic owner");
                }
                active.push_back(span);
            }
            if (!active.empty()) {
                const auto scope = observation_.spans[active.back()].scope;
                owner = owner ? graph_.common_scope(*owner, scope) : scope;
            }
            for (const auto span : boundary.touching) {
                const auto scope = observation_.spans[span].scope;
                owner = owner ? graph_.common_scope(*owner, scope) : scope;
            }

            const auto current = graph_.events.size();
            graph_.events.push_back({ *owner, resource });
            auto witnesses = boundary.touching;
            witnesses.insert(witnesses.end(), active.begin(), active.end());
            if (preceding) witnesses.push_back(*preceding);
            std::ranges::sort(witnesses);
            const auto duplicate = std::ranges::unique(witnesses);
            witnesses.erase(duplicate.begin(), duplicate.end());
            const auto primary = boundary.touching.empty() ? active.back() : boundary.touching.front();
            evidence_.events.push_back({{primary, position}, std::move(witnesses)});
            if (previous) interval(resource, preceding, previous_order, position, *previous, current);
            previous = current;
            previous_order = position;
        }
        if (!active.empty()) return invalid_value("native resource span has no closing boundary");
        return {};
    }

    void service(std::size_t span) {
        const auto & region = observation_.spans[span];
        std::optional<std::size_t> previous;
        NativeOrder previous_order = 0;
        service_first_[span] = graph_.events.size();
        for (const auto position : cuts_[span]) {
            const auto current = graph_.events.size();
            graph_.events.push_back({ region.scope, region.resource });
            evidence_.events.push_back({{span, position}, {span}});
            if (previous) interval(region.resource, span, previous_order, position, *previous, current);
            previous = current;
            previous_order = position;
        }
    }

    const NativeObservation & observation_;
    GraphBuilder & graph_;
    ProjectionEvidence & evidence_;
    std::vector<std::vector<NativeOrder>> cuts_;
    std::vector<SerialEvents> serial_events_;
    std::vector<std::size_t> service_first_;
};

class GraphCoarsening {
public:
    static Result<void> apply(GraphBuilder & graph, ProjectionEvidence & evidence, const NativeObservation & native) {
        if (auto combined = combine(graph, evidence, native, false); !combined) return combined;
        return combine(graph, evidence, native, true);
    }

private:
    static Result<void> combine(GraphBuilder & graph, ProjectionEvidence & evidence, const NativeObservation & native, bool repeat) {
        std::vector<bool> protected_cut(graph.events.size());
        for (const auto & scope : graph.scopes) {
            for (const auto & port : scope.ports) {
                protected_cut[port.event] = true;
                if (port.wait) protected_cut[port.wait->begin] = true;
                if (port.rendezvous) protected_cut[*port.rendezvous] = true;
            }
            for (const auto & access : scope.kv_accesses)
                protected_cut[access.start] = protected_cut[access.finish] = true;
            for (const auto & access : scope.slot_accesses)
                protected_cut[access.start] = protected_cut[access.finish] = true;
        }
        std::map<std::size_t, std::vector<NativeAnchor>> submissions;
        for (const auto & edge : graph.edges) {
            protected_cut[edge.source] = true;
            if (edge.kind == Relation::Submission) {
                submissions[edge.target].push_back(evidence.events[edge.source].primary);
                // Only the repeat pass may remove an identical acceptance at a whole-span junction.
                if (repeat && graph.events[edge.source].scope == graph.events[edge.target].scope) continue;
            }
            protected_cut[edge.target] = true;
        }
        for (auto & [_, origins] : submissions) std::ranges::sort(origins);

        std::vector<bool> removed(graph.events.size());
        std::vector<GraphWork> combined;
        std::vector<WorkProvenance> provenance;
        combined.reserve(graph.work.size());
        provenance.reserve(graph.work.size());
        for (std::size_t index = 0; index < graph.work.size(); ++index) {
            const auto & current = graph.work[index];
            auto & source = evidence.work[index];
            if (!combined.empty()) {
                auto & prior = combined.back();
                auto & prior_source = provenance.back();
                const auto & lane = graph.resources[current.resource];
                const bool host = current.kind == WorkKind::Host && lane.kind == ResourceKind::Thread;
                const bool device = current.kind == WorkKind::Device && lane.kind == ResourceKind::Stream;
                const bool closed = lane.serial && prior.finish == current.start && !protected_cut[current.start]
                    && prior.scope == current.scope && graph.events[current.start].scope == current.scope
                    && prior.resource == current.resource && prior.kind == current.kind && !prior.copy && !current.copy;
                const auto & last = prior_source.ranges.back();
                const auto & next = source.ranges.front();
                if (closed && (host || device) && last.end == next.begin) {
                    if (!repeat && last.span == next.span && !native.spans[last.span].copy) {
                        prior_source.rule = host ? CoarseningRule::HostPrimitive : CoarseningRule::StreamPrimitive;
                    } else if (repeat && last.span != next.span) {
                        const auto & left = native.spans[last.span];
                        const auto & right = native.spans[next.span];
                        const auto & first = prior_source.ranges.front();
                        const bool complete = (prior.repeat_count.value() > 1 || first.begin == left.begin)
                            && last.end == left.end && next.begin == right.begin
                            && source.ranges.back().end == right.end;
                        const auto release = submissions.find(prior.start);
                        const auto secondary = submissions.find(current.start);
                        const bool same_release = release != submissions.end() &&
                            (secondary == submissions.end() || release->second == secondary->second);
                        // A changed driver acceptance has its own edge. With no second edge, the only
                        // incoming condition at a closed junction is the preceding FIFO completion.
                        const bool equal_point = left.work_point && left.work_point == right.work_point;
                        if (!complete || !equal_point || (host && secondary != submissions.end()) || (device && !same_release)) {
                            combined.push_back(current);
                            provenance.push_back(std::move(source));
                            continue;
                        }
                        const auto combined_count = checked_add(prior.repeat_count.value(), 1, "/work/repeat_count").and_then(
                            [](std::int64_t count) { return PositiveRepeat::make(count); });
                        if (!combined_count) return std::unexpected(combined_count.error());
                        prior.repeat_count = *combined_count;
                        prior_source.rule = host ? CoarseningRule::HostRepeat : CoarseningRule::StreamRepeat;
                        if (device) prior_source.release = release->second;
                    } else {
                        combined.push_back(current);
                        provenance.push_back(std::move(source));
                        continue;
                    }
                    prior.finish = current.finish;
                    prior_source.ranges.insert(prior_source.ranges.end(), source.ranges.begin(), source.ranges.end());
                    removed[current.start] = true;
                    continue;
                }
            }
            combined.push_back(current);
            provenance.push_back(std::move(source));
        }

        graph.work = std::move(combined);
        evidence.work = std::move(provenance);
        if (std::ranges::none_of(removed, std::identity{})) return {};
        std::erase_if(graph.edges, [&](const auto & edge) { return removed[edge.target]; });
        compact(graph, evidence, removed);
        return {};
    }

    static void compact(GraphBuilder & graph, ProjectionEvidence & evidence, const std::vector<bool> & removed) {
        std::vector<std::size_t> ids(graph.events.size());
        std::size_t count = 0;
        for (std::size_t id = 0; id < removed.size(); ++id) {
            if (removed[id]) continue;
            ids[id] = count;
            graph.events[count] = graph.events[id];
            if (count != id) evidence.events[count] = std::move(evidence.events[id]);
            ++count;
        }
        graph.events.resize(count);
        evidence.events.resize(count);
        for (auto & work : graph.work) {
            work.start = ids[work.start];
            work.finish = ids[work.finish];
        }
        for (auto & edge : graph.edges) {
            edge.source = ids[edge.source];
            edge.target = ids[edge.target];
        }
        for (auto & scope : graph.scopes) {
            for (auto & port : scope.ports) {
                port.event = ids[port.event];
                if (port.wait) port.wait->begin = ids[port.wait->begin];
                if (port.rendezvous) *port.rendezvous = ids[*port.rendezvous];
            }
            for (auto & access : scope.kv_accesses) {
                access.start = ids[access.start];
                access.finish = ids[access.finish];
            }
            for (auto & access : scope.slot_accesses) {
                access.start = ids[access.start];
                access.finish = ids[access.finish];
            }
        }
    }
};

Result<StructuredValue> ProjectionEvidence::document(const NativeObservation & observation, const CoarseGraph & graph) const {
    if (!observation.measurements) return invalid_value("projection evidence requires interpreted boundary measurements");
    if (events.size() != graph.events().size() || work.size() != graph.work().size())
        return std::unexpected(Diagnostic{ErrorCode::internal, "/evidence", "projection evidence differs from graph identities"});
    const auto & measurements = *observation.measurements;
    auto event_records = StructuredValue::array();
    auto work_records = StructuredValue::array();
    for (const auto & event : events) {
        const auto & [span, order] = event.primary;
        const auto resource = observation.spans.at(span).resource;
        const auto time = measurements.time(resource, order);
        if (!time) return std::unexpected(time.error());
        auto anchors = StructuredValue::array();
        for (const auto native : event.spans) {
            const auto & region = observation.spans.at(native);
            if (region.resource != resource || order < region.begin || order > region.end)
                return std::unexpected(Diagnostic{ErrorCode::internal, "/evidence", "event evidence changes native resource or coordinate"});
            anchors.push_back({{"span", region.id}, {"order", order}});
        }
        event_records.push_back({{"event_id", wire_ordinal(event_records.size())}, {"span", observation.spans.at(span).id}, {"order", order},
                                 {"time_ns", *time ? StructuredValue(**time) : StructuredValue(nullptr)},
                                 {"anchors", std::move(anchors)}});
    }
    constexpr std::array<std::string_view, 5> rule_names {"atomic", "host_primitive", "host_repeat", "stream_primitive", "stream_repeat"};
    for (const auto & item : work) {
        const auto work_id = work_records.size();
        auto ranges = StructuredValue::array();
        for (const auto & range : item.ranges) {
            const auto & span = observation.spans.at(range.span);
            if (range.begin < span.begin || range.end > span.end || range.begin >= range.end)
                return std::unexpected(Diagnostic{ErrorCode::internal, "/evidence", "work evidence lies outside its source span"});
            ranges.push_back({{"span", span.id}, {"begin", range.begin}, {"end", range.end},
                              {"span_begin", span.begin}, {"span_end", span.end}});
        }
        auto release = StructuredValue::array();
        for (const auto & anchor : item.release) release.push_back({{"span", observation.spans.at(anchor.span).id}, {"order", anchor.order}});
        work_records.push_back({{"work_id", wire_ordinal(work_id)}, {"ranges", std::move(ranges)},
            {"rule", rule_names[static_cast<std::size_t>(item.rule)]}, {"repeat_count", graph.work()[work_id].repeat_count.value()},
            {"submission_sources", std::move(release)}});
    }
    return StructuredValue{{"clock", measurements.clock},
        {"window_ns", StructuredValue::array({measurements.window_begin_ns, measurements.window_end_ns})},
        {"events", std::move(event_records)}, {"work", std::move(work_records)}};
}

} // namespace

Result<ProjectedGraph> CoarseProjection::project(NativeObservation observation, bool include_evidence) {
    GraphBuilder graph;

    // Resource projection needs only the parent hierarchy to decide which scope owns an interval.
    graph.scopes.resize(observation.scopes.size());
    for (std::size_t i = 0; i < graph.scopes.size(); ++i) graph.scopes[i].info.parent = observation.scopes[i].info.parent;
    ProjectionEvidence anchors;
    ResourceProjection projection(observation, graph, anchors);
    if (auto projected = projection.project(); !projected) return std::unexpected(std::move(projected.error()));

    graph.environment = std::make_shared<const StructuredValue>(std::move(observation.environment));
    for (std::size_t scope = 0; scope < observation.scopes.size(); ++scope) {
        graph.scopes[scope].info = std::move(observation.scopes[scope].info);
        graph.scopes[scope].communication = std::move(observation.scopes[scope].communication);
        for (auto & access : observation.scopes[scope].kv_accesses)
            graph.scopes[scope].kv_accesses.push_back({ std::move(access.value), projection.event(access.start), projection.event(access.finish) });
        for (auto & access : observation.scopes[scope].slot_accesses)
            graph.scopes[scope].slot_accesses.push_back({ std::move(access.value), projection.event(access.start), projection.event(access.finish) });
        for (auto & port : observation.scopes[scope].ports) {
            GraphPort boundary{ std::move(port.name), port.direction, port.use, port.relation, projection.event(port.at), std::move(port.tensor) };
            if (port.wait) boundary.wait = StreamWait<std::size_t>{ port.wait->resource, projection.event(port.wait->begin) };
            if (port.rendezvous) boundary.rendezvous = projection.event(*port.rendezvous);
            boundary.signal = std::move(port.signal);
            graph.scopes[scope].ports.push_back(std::move(boundary));
        }
    }
    for (const auto & dependency : observation.dependencies) {
        const auto source = projection.event(dependency.source);
        const auto target = projection.event(dependency.target);
        if (source == target) {
            if (dependency.kind == Relation::Order && dependency.source != dependency.target) continue;
            return std::unexpected(Diagnostic{ErrorCode::cycle, "/dependencies", "projected dependency is a self-cycle"});
        }
        graph.edges.push_back({ source, target, dependency.kind });
    }

    for (auto & resource : observation.resources) graph.resources.push_back(std::move(resource.descriptor));
    std::ranges::sort(graph.edges);
    graph.edges.erase(std::unique(graph.edges.begin(), graph.edges.end()), graph.edges.end());
    if (auto valid = graph.validate(); !valid) return std::unexpected(std::move(valid.error()));
    if (auto coarsened = GraphCoarsening::apply(graph, anchors, observation); !coarsened)
        return std::unexpected(std::move(coarsened.error()));
    auto frozen = std::move(graph).freeze();
    if (!frozen) return std::unexpected(std::move(frozen.error()));
    std::optional<StructuredValue> evidence;
    if (include_evidence) {
        auto document = anchors.document(observation, *frozen);
        if (!document) return std::unexpected(std::move(document.error()));
        evidence = *std::move(document);
    }
    return ProjectedGraph{*std::move(frozen), std::move(evidence)};
}

} // namespace prologue
