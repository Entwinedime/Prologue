#pragma once

#include <functional>
#include <set>
#include <span>

#include "core/templates/selection.hpp"

namespace prologue {

[[nodiscard]] Result<StructuralGap> qualify_structural_gap(std::int64_t action_id, StructuralGapReason reason,
    const StructuredValue & domain, std::string_view action, const StructuredValue & condition,
    std::span<const StructuredValue> members, const StructuredValue & work,
    const std::map<std::string, StateBindings> & state);

[[nodiscard]] Result<SelectionOutcome<CoarseGraph>> expand_action(const TemplateSelection & selection, std::int64_t action_id,
    std::string_view action, const StructuredValue & condition, const GraphInvocation & invocation,
    std::vector<TemplateInterval> * origins = nullptr);

struct GapProbe {
    std::int64_t action_id;
    std::string_view action;
    const StructuredValue * condition;
    const GraphInvocation * invocation;
    std::span<const std::int64_t> prerequisites{};
};

struct GapScan {
    std::vector<StructuralGap> gaps;
    std::vector<std::int64_t> frontier;
    std::size_t visits = 0;
    bool truncated = false;
    std::size_t requests = 0, completed_requests = 0;
};

struct GapCandidate {
    std::int64_t action_id;
    StructuredValue qualification;
    std::string owner;
};

using ProbeGap = std::function<Result<std::optional<StructuralGap>>(std::size_t)>;
[[nodiscard]] Result<GapScan> scan_gaps(std::span<const GapCandidate> frontier, std::size_t max_visits,
    const ProbeGap & probe, const GapCandidate * trigger = nullptr, std::optional<StructuralGap> triggering_gap = {});

// Only already committed prerequisites qualify a probe. The scan never submits work.
[[nodiscard]] Result<GapScan> scan_gaps(const TemplateSelection & selection, std::span<const GapProbe> pending,
                                       const std::set<std::int64_t> & committed, std::size_t max_visits);

} // namespace prologue
