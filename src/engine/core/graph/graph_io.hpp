#pragma once

#include <iosfwd>
#include <span>

#include <nlohmann/json.hpp>

#include "core/graph/projection.hpp"

namespace prologue {

class JsonValue;

struct ActionLayout {
    nlohmann::json identity;
    std::vector<std::size_t> events;
};

struct HostTail {
    nlohmann::json identity;
    std::size_t event;
};

NativeObservation read_native_observation(JsonValue source);
CoarseGraph read_coarse_graph(JsonValue source);
nlohmann::json graph_document(const CoarseGraph & graph, bool include_environment = true);
void write_graph(std::ostream & output, const CoarseGraph & graph, const ProjectionEvidence * evidence = nullptr);
nlohmann::json evidence_document(const ProjectionEvidence & evidence);
ActionLayout action_layout(const CoarseGraph & graph);
std::vector<HostTail> action_host_tails(const CoarseGraph & graph);

TokenRegion read_token_region(const nlohmann::json & source);
nlohmann::json graph_json(const TokenRegion & record);
TokenRangeRule read_token_range_rule(const nlohmann::json & source);
nlohmann::json graph_json(const TokenRangeRule & record);
RowPacking read_row_packing(const nlohmann::json & source);
nlohmann::json graph_json(const RowPacking & record, const std::map<std::string, Expression> & arguments = {});
RowCall read_row_call(const nlohmann::json & source);
nlohmann::json graph_json(const RowCall & record);
KvSlice read_kv_slice(const nlohmann::json & source);
nlohmann::json graph_json(const KvSlice & record);
KvAccess read_kv_access(const nlohmann::json & source);
nlohmann::json graph_json(const KvAccess & record);
SlotAccess read_slot_access(const nlohmann::json & source);
nlohmann::json graph_json(const SlotAccess & record);
std::span<const nlohmann::json> admitted_members(const nlohmann::json & work);
Parameters member_parameters(const nlohmann::json & member);
std::shared_ptr<const ScopeWork> read_scope_work(const nlohmann::json & source);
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
PeerRows read_peer_rows(const nlohmann::json & source);
nlohmann::json graph_json(const PeerRows & record);
CommunicationGroup read_communication_group(const nlohmann::json & source);
nlohmann::json graph_json(const CommunicationGroup & record);

} // namespace prologue
