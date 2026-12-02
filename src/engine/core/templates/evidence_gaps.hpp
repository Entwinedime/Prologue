#pragma once

#include <cstdint>
#include <optional>
#include <string>
#include <variant>

#include "core/contracts/json.hpp"

namespace prologue {

enum class StructuralGapReason { no_declared_candidates, unmatched_conditions };
enum class CostGapReason { unmodeled, outside_sample_ranges };

struct StructuralGap {
    std::int64_t action_id;
    StructuralGapReason reason;
    std::string abi_id;
    std::string action_kind;
    std::optional<std::string> branch_tag_hint;
    std::string role;
    StructuredValue::SortedObject topology;
    StructuredValue::Array member_lengths_vector;
    StructuredValue::Array page_table_geometry;
    std::optional<std::string> mask_kind;
    StructuredValue::SortedObject state_summary;

    StructuredValue document() const;
    bool operator==(const StructuralGap &) const = default;
};

namespace evidence {

struct CostGap {
    std::int64_t action_id;
    CostGapReason reason;
    std::string work_key;
    StructuredValue::SortedObject primitive_signature;
    StructuredValue::SortedObject dynamic_axes_point;
    StructuredValue::Array bounded_member_operand_vectors;

    StructuredValue document() const;
    bool operator==(const CostGap &) const = default;
};

} // namespace evidence

using EvidenceGap = std::variant<StructuralGap, evidence::CostGap>;
[[nodiscard]] Result<EvidenceGap> read_evidence_gap(const StructuredValue & value);
StructuredValue evidence_gap_document(const EvidenceGap & gap);

} // namespace prologue
