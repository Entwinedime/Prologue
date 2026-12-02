#include "core/serving/execution/fixed_graph.hpp"

#include "core/serving/execution/timeline.hpp"

namespace prologue {

Result<FixedGraphExecution> execute_fixed_graph(const CoarseGraph & graph, const GraphTiming & timing,
                                               ExecutionObserver * observer) {
    Timeline timeline(graph.resources(), observer);
    if (auto inserted = timeline.insert(graph, timing, {}); !inserted) return std::unexpected(inserted.error());
    std::size_t completed = 0;
    while (!timeline.done()) {
        auto batch = timeline.drain();
        if (!batch) return std::unexpected(batch.error());
        completed += batch->size();
    }
    return FixedGraphExecution{timeline.now_ns(), completed};
}

} // namespace prologue
