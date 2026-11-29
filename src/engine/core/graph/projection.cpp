#include "core/graph/projection.hpp"

#include <algorithm>
#include <optional>
#include <stdexcept>
#include <utility>
#include <vector>

namespace prologue {
namespace {

struct ProjectionEvidence {

    // Shared serial boundaries may have several anchors; one observed span supplies the same resource coordinate.
    std::vector<NativeAnchor> events;
    std::vector<std::size_t> work_spans;

    nlohmann::json document(const NativeObservation & observation) const;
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
    if (found == positions.end() || *found != order) throw std::out_of_range("native anchor was not projected");
    return static_cast<std::size_t>(found - positions.begin());
}

class ResourceProjection {
public:
    ResourceProjection(const NativeObservation & observation, CoarseGraph & graph, ProjectionEvidence * evidence)
        : observation_(observation),
          graph_(graph),
          evidence_(evidence) {}

    void project() {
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
            if (!members[resource].empty() && !native.observed) throw std::invalid_argument("required native resource was not observed");

            if (native.descriptor.serial) serial(resource, members[resource]);
            else {
                for (const auto span : members[resource]) service(span);
            }
        }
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
                if (evidence_) evidence_->work_spans.push_back(*span);
                return;
            }
        }
        graph_.edges.push_back({ start, finish, Relation::Order });
    }

    void serial(std::size_t resource, const std::vector<std::size_t> & spans) {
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
                        throw std::invalid_argument("serial native spans overlap without a nested semantic owner");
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
            if (evidence_) evidence_->events.push_back({ boundary.touching.empty() ? active.back() : boundary.touching.front(), position });
            if (previous) interval(resource, preceding, previous_order, position, *previous, current);
            previous = current;
            previous_order = position;
        }
        if (!active.empty()) throw std::invalid_argument("native resource span has no closing boundary");
    }

    void service(std::size_t span) {
        const auto & region = observation_.spans[span];
        std::optional<std::size_t> previous;
        NativeOrder previous_order = 0;
        service_first_[span] = graph_.events.size();
        for (const auto position : cuts_[span]) {
            const auto current = graph_.events.size();
            graph_.events.push_back({ region.scope, region.resource });
            if (evidence_) evidence_->events.push_back({ span, position });
            if (previous) interval(region.resource, span, previous_order, position, *previous, current);
            previous = current;
            previous_order = position;
        }
    }

    const NativeObservation & observation_;
    CoarseGraph & graph_;
    ProjectionEvidence * evidence_;
    std::vector<std::vector<NativeOrder>> cuts_;
    std::vector<SerialEvents> serial_events_;
    std::vector<std::size_t> service_first_;
};

nlohmann::json ProjectionEvidence::document(const NativeObservation & observation) const {
    if (!observation.measurements) throw std::invalid_argument("projection evidence requires interpreted boundary measurements");
    const auto & measurements = *observation.measurements;
    nlohmann::json result{
        {      "clock",                                           measurements.clock },
        {  "window_ns", { measurements.window_begin_ns, measurements.window_end_ns } },
        {     "events",                                      nlohmann::json::array() },
        { "work_spans",                                                   work_spans }
    };
    for (const auto & event : events) {
        const auto resource = observation.spans[event.span].resource;
        const auto time = measurements.time(resource, event.order);
        result["events"].push_back({
            {    "span",                                             event.span },
            {   "order",                                            event.order },
            { "time_ns", time ? nlohmann::json(*time) : nlohmann::json(nullptr) }
        });
    }
    return result;
}

} // namespace

ProjectedGraph CoarseProjection::project(NativeObservation observation, bool include_evidence) {
    ProjectedGraph result;
    auto & graph = result.graph;

    // Resource projection needs only the parent hierarchy to decide which scope owns an interval.
    graph.scopes.resize(observation.scopes.size());
    for (std::size_t i = 0; i < graph.scopes.size(); ++i) graph.scopes[i].info.parent = observation.scopes[i].info.parent;
    ProjectionEvidence anchors;
    ResourceProjection projection(observation, graph, include_evidence ? &anchors : nullptr);
    projection.project();
    if (include_evidence) result.evidence = anchors.document(observation);

    graph.environment = std::make_shared<const nlohmann::json>(std::move(observation.environment));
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
        if (source != target) graph.edges.push_back({ source, target, dependency.kind });
    }

    for (auto & resource : observation.resources) graph.resources.push_back(std::move(resource.descriptor));
    std::ranges::sort(graph.edges);
    graph.edges.erase(std::unique(graph.edges.begin(), graph.edges.end()), graph.edges.end());
    graph.validate();
    return result;
}

} // namespace prologue
