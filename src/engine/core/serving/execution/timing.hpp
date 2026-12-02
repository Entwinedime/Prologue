#pragma once

#include <cstddef>
#include <cstdint>
#include <optional>
#include <vector>

#include "core/contracts/diagnostic.hpp"

namespace prologue {

inline constexpr std::int64_t default_max_same_ns_events = 1'000'000;
[[nodiscard]] Result<std::int64_t> same_ns_event_limit(std::int64_t value);

// Unknown service is retained as unknown; execution then requires an explicit completion condition.
using ServiceDuration = std::optional<std::int64_t>;

// A measured interval permits a causal realization, not an asserted exact timestamp.
struct TimeWindow {
    std::int64_t begin_ns;
    std::int64_t end_ns;
};

// A native witness without a window leaves readiness to the graph's dependencies.
struct BoundaryCondition {
    std::size_t event;
    std::optional<TimeWindow> window;
    std::optional<std::size_t> source_event{};
};

class CoarseGraph;
struct StructuredValue;

struct GraphTiming {
    std::vector<ServiceDuration> work_ns;
    std::vector<BoundaryCondition> boundaries;

    // Trace-only indices into this participant's fitted asset, in graph work order.
    std::vector<std::optional<std::size_t>> model_bindings{};

    // Unknown work needs its own condition or a bound from an actual causal successor; neither supplies its service cost.
    [[nodiscard]] static Result<GraphTiming> conditioned(const CoarseGraph & graph, std::vector<ServiceDuration> work_ns, std::vector<BoundaryCondition> boundaries);
};

struct EventTiming {
    ServiceDuration service_ns;
    std::optional<TimeWindow> window;
};

StructuredValue service_estimates(const GraphTiming & timing);

} // namespace prologue
