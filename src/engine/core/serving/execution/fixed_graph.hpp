#pragma once

#include <cstddef>

#include "core/serving/execution/timing.hpp"

namespace prologue {

class CoarseGraph;
class ExecutionObserver;

struct FixedGraphExecution {
    std::int64_t completed_ns;
    std::size_t completed_events;
};

[[nodiscard]] Result<FixedGraphExecution> execute_fixed_graph(
    const CoarseGraph & graph, const GraphTiming & timing, ExecutionObserver * observer = nullptr);

} // namespace prologue
