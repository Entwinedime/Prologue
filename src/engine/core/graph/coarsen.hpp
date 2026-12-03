#pragma once

#include <cstddef>

namespace prologue {

class CoarseGraph;
struct ProjectionEvidence;

struct CoarsenStats {
    std::size_t events_removed{};
    std::size_t work_removed{};
};

CoarsenStats coarsen_host_bursts(CoarseGraph & graph, ProjectionEvidence * evidence = nullptr);

} // namespace prologue
