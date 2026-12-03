#pragma once

#include <optional>

#include "core/graph/graph.hpp"
#include "core/graph/observation.hpp"

namespace prologue {

struct ProjectionEventEvidence {
    std::size_t span;
    NativeOrder order;
    std::optional<std::int64_t> time_ns{};
};

struct ProjectionBurstSpan {
    std::size_t span;
    NativeOrder start_order;
    NativeOrder finish_order;
};

struct ProjectionWorkBurst {
    std::size_t work;
    std::vector<ProjectionBurstSpan> spans;
};

struct ProjectionFoldedEvent {
    NativeAnchor anchor;
    std::size_t work;
    std::size_t head_event;
    std::size_t tail_event;
};

struct ProjectionEvidence {
    std::string clock;
    std::int64_t window_begin_ns{};
    std::int64_t window_end_ns{};
    std::vector<ProjectionEventEvidence> events;
    std::vector<std::size_t> work_spans;
    std::vector<ProjectionWorkBurst> work_bursts;
    std::vector<ProjectionFoldedEvent> folded_events;
};

struct ProjectedGraph {
    CoarseGraph graph;
    std::optional<ProjectionEvidence> evidence;
};

class CoarseProjection {
public:
    [[nodiscard]] static ProjectedGraph project(NativeObservation observation, bool include_evidence);
};

class CoarseGraph;
struct ProjectionEvidence;

struct CoarsenStats {
    std::size_t events_removed{};
    std::size_t work_removed{};
};

CoarsenStats coarsen_host_bursts(CoarseGraph & graph, ProjectionEvidence * evidence = nullptr);

} // namespace prologue
