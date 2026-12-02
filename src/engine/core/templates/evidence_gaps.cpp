#include "core/templates/evidence_gaps.hpp"

#include <algorithm>

namespace prologue {
namespace {

using Object = StructuredValue::SortedObject;
using Array = StructuredValue::Array;

constexpr std::size_t max_gap_rows = 65'536;

Result<std::optional<std::string>> nullable_string(const JsonCursor & owner, std::string_view name) {
    auto field = owner.field(name);
    if (!field) return std::unexpected(field.error());
    if (field->value().is_null()) return std::nullopt;
    return field->read<std::string>().transform([](auto value) { return std::optional(std::move(value)); });
}

Result<Array> object_rows(const JsonCursor & owner, std::string_view name) {
    auto values = owner.as<Array>(name);
    if (!values) return std::unexpected(values.error());
    if ((**values).size() > max_gap_rows || !std::ranges::all_of(**values, &StructuredValue::is_object))
        return invalid_value("expected a bounded array of objects", append_json_pointer(owner.pointer(), name));
    return **values;
}

Result<StructuralGap> structural(const JsonCursor & body, std::int64_t action, std::string_view reason) {
    if (reason != "no_declared_candidates" && reason != "unmatched_conditions")
        return invalid_value("unknown structural gap reason", "/reason");
    auto fields = body.as<Object>();
    if (!fields) return std::unexpected(fields.error());
    if (auto known = require_fields(**fields, {"abi_id", "action_kind", "branch_tag_hint", "role", "topology",
        "member_lengths_vector", "page_table_geometry", "mask_kind", "state_summary"}, body.pointer()); !known)
        return std::unexpected(known.error());
    auto abi = body.read<std::string>("abi_id");
    if (!abi) return std::unexpected(abi.error());
    auto name = body.read<std::string>("action_kind");
    if (!name) return std::unexpected(name.error());
    auto branch = nullable_string(body, "branch_tag_hint");
    if (!branch) return std::unexpected(branch.error());
    auto role = body.read<std::string>("role");
    if (!role) return std::unexpected(role.error());
    auto topology = body.as<Object>("topology");
    if (!topology) return std::unexpected(topology.error());
    auto lengths = object_rows(body, "member_lengths_vector");
    if (!lengths) return std::unexpected(lengths.error());
    auto pages = object_rows(body, "page_table_geometry");
    if (!pages) return std::unexpected(pages.error());
    auto mask = nullable_string(body, "mask_kind");
    if (!mask) return std::unexpected(mask.error());
    auto state = body.as<Object>("state_summary");
    if (!state) return std::unexpected(state.error());
    const auto status = reason == "no_declared_candidates" ? StructuralGapReason::no_declared_candidates : StructuralGapReason::unmatched_conditions;
    return StructuralGap{action, status, *std::move(abi), *std::move(name), *std::move(branch), *std::move(role),
        **topology, *std::move(lengths), *std::move(pages), *std::move(mask), **state};
}

Result<evidence::CostGap> cost(const JsonCursor & body, std::int64_t action, std::string_view reason) {
    if (reason != "unmodeled" && reason != "outside_sample_ranges") return invalid_value("unknown cost gap reason", "/reason");
    auto fields = body.as<Object>();
    if (!fields) return std::unexpected(fields.error());
    if (auto known = require_fields(**fields, {"work_key", "primitive_signature", "dynamic_axes_point",
        "bounded_member_operand_vectors"}, body.pointer()); !known) return std::unexpected(known.error());
    auto key = body.read<std::string>("work_key");
    if (!key) return std::unexpected(key.error());
    auto signature = body.as<Object>("primitive_signature");
    if (!signature) return std::unexpected(signature.error());
    auto axes = body.as<Object>("dynamic_axes_point");
    if (!axes) return std::unexpected(axes.error());
    auto operands = object_rows(body, "bounded_member_operand_vectors");
    if (!operands) return std::unexpected(operands.error());
    if (key->empty() || (**signature).empty()) return invalid_value("cost gap requires a work key and primitive signature", "/body");
    const auto status = reason == "unmodeled" ? CostGapReason::unmodeled : CostGapReason::outside_sample_ranges;
    return evidence::CostGap{action, status, *std::move(key), **signature, **axes, *std::move(operands)};
}

} // namespace

StructuredValue StructuralGap::document() const {
    return {{"kind", "structural"}, {"action_id", action_id},
        {"reason", reason == StructuralGapReason::no_declared_candidates ? "no_declared_candidates" : "unmatched_conditions"},
        {"body", {{"abi_id", abi_id}, {"action_kind", action_kind},
            {"branch_tag_hint", branch_tag_hint ? StructuredValue(*branch_tag_hint) : nullptr}, {"role", role},
            {"topology", topology}, {"member_lengths_vector", member_lengths_vector}, {"page_table_geometry", page_table_geometry},
            {"mask_kind", mask_kind ? StructuredValue(*mask_kind) : nullptr}, {"state_summary", state_summary}}}};
}

StructuredValue evidence::CostGap::document() const {
    return {{"kind", "cost"}, {"action_id", action_id}, {"reason", reason == CostGapReason::unmodeled ? "unmodeled" : "outside_sample_ranges"},
        {"body", {{"work_key", work_key}, {"primitive_signature", primitive_signature}, {"dynamic_axes_point", dynamic_axes_point},
            {"bounded_member_operand_vectors", bounded_member_operand_vectors}}}};
}

Result<EvidenceGap> read_evidence_gap(const StructuredValue & value) {
    const JsonCursor row(value);
    auto fields = row.as<Object>();
    if (!fields) return std::unexpected(fields.error());
    if (auto known = require_fields(**fields, {"kind", "action_id", "reason", "body"}, ""); !known)
        return std::unexpected(known.error());
    auto kind = row.read<std::string>("kind");
    if (!kind) return std::unexpected(kind.error());
    auto action = row.read<std::int64_t>("action_id");
    if (!action) return std::unexpected(action.error());
    auto reason = row.read<std::string>("reason");
    if (!reason) return std::unexpected(reason.error());
    auto body = row.field("body");
    if (!body) return std::unexpected(body.error());
    if (*kind == "structural")
        return structural(*body, *action, *reason).transform([](auto gap) { return EvidenceGap(std::move(gap)); });
    if (*kind == "cost")
        return cost(*body, *action, *reason).transform([](auto gap) { return EvidenceGap(std::move(gap)); });
    return invalid_value("unknown evidence gap kind", "/kind");
}

StructuredValue evidence_gap_document(const EvidenceGap & gap) {
    return std::visit([](const auto & item) { return item.document(); }, gap);
}

} // namespace prologue
