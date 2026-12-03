#pragma once

#include <iosfwd>
#include <span>

#include "core/contracts/json_io.hpp"

#include "core/graph/projection.hpp"

namespace prologue {

struct ActionLayout {
    nlohmann::json identity;
    std::vector<std::size_t> events;
};

NativeObservation read_native_observation(JsonValue source);
CoarseGraph read_coarse_graph(JsonValue source);

PrimitiveId read_primitive_id(std::string_view name);
PartitionValue read_partition_value(const nlohmann::json & value);
std::vector<PrimitiveStepSpec> read_primitives(JsonValue work);
nlohmann::json graph_json(std::span<const PrimitiveStepSpec> primitives);

nlohmann::json graph_document(const CoarseGraph & graph, bool include_environment = true);
void write_graph(std::ostream & output, const CoarseGraph & graph, const ProjectionEvidence * evidence = nullptr);
nlohmann::json evidence_document(const ProjectionEvidence & evidence);
ActionLayout action_layout(const CoarseGraph & graph);

// These captured records use their domain field names on the wire.
void to_json(nlohmann::json & destination, const PayloadAgreement & agreement);
void from_json(const nlohmann::json & source, PayloadAgreement & agreement);

NLOHMANN_DEFINE_TYPE_NON_INTRUSIVE(TokenRegion, request, begin, end)
NLOHMANN_DEFINE_TYPE_NON_INTRUSIVE(RowCall, member, parent_port, source_port, destination_port)
NLOHMANN_DEFINE_TYPE_NON_INTRUSIVE(KvSlice, token_bytes, begin, end)
NLOHMANN_DEFINE_TYPE_NON_INTRUSIVE(PeerRows, send, receive)

TokenRangeRule read_token_range_rule(const nlohmann::json & source);
nlohmann::json graph_json(const TokenRangeRule & record);
RowPacking read_row_packing(const nlohmann::json & source);
nlohmann::json graph_json(const RowPacking & record, const std::map<std::string, Expression> & arguments = {});
KvAccess read_kv_access(const nlohmann::json & source);
nlohmann::json graph_json(const KvAccess & record);
SlotAccess read_slot_access(const nlohmann::json & source);
nlohmann::json graph_json(const SlotAccess & record);
std::span<const nlohmann::json> admitted_members(const nlohmann::json & work);
std::shared_ptr<const ScopeWork> read_scope_work(JsonValue source, bool full = true);
std::shared_ptr<const ScopeBindings> read_scope_bindings(const nlohmann::json & source);
nlohmann::json graph_json(const ScopeWork & work);
nlohmann::json graph_json(const ScopeBindings & bindings);
ResourceClass read_resource_class(const nlohmann::json & source);
nlohmann::json graph_json(const ResourceClass & record);
Resource read_resource(const nlohmann::json & source);
nlohmann::json graph_json(const Resource & record);
TensorRule read_tensor_rule(const nlohmann::json & source);
nlohmann::json graph_json(const TensorRule & record, const std::map<std::string, Expression> & arguments = {});
std::shared_ptr<const TensorCopy> read_tensor_copy(const nlohmann::json & work);

nlohmann::json graph_json(const TensorCopy & record);
TensorObservation read_tensor_observation(const nlohmann::json & source, const ScopeInfo & scope);
nlohmann::json graph_json(const TensorObservation & record);
ScopeInfo read_scope_info(nlohmann::json source);
nlohmann::json graph_json(const ScopeInfo & record);
CommunicationGroup read_communication_group(const nlohmann::json & source);
nlohmann::json graph_json(const CommunicationGroup & record);

} // namespace prologue
