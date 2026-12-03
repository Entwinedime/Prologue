#pragma once

#include <span>

#include <nlohmann/json_fwd.hpp>

#include "core/contracts/serving.hpp"
#include "core/serving/controller/control_peer.hpp"
#include "core/serving/controller/delivery.hpp"
#include "core/serving/execution_inputs.hpp"
#include "core/serving/resources/service.hpp"
#include "core/serving/service_times.hpp"

namespace prologue {

struct ServingResult;
struct CpuProtocolSummary;
nlohmann::json timing_document(const TimingSummary & timing, const ServiceCosts & costs);
nlohmann::json cpu_summary_document(const CpuProtocolSummary & summary);
std::vector<IngressRound> read_ingress(const nlohmann::json & ingress, std::span<const Request> requests);
MeasuredInputs read_execution_inputs(const nlohmann::json & source);

InvocationBindings read_invocation_bindings(const nlohmann::json & source);
nlohmann::json invocation_bindings_document(const InvocationBindings & bindings);
ActionRuntimeInputs read_action_work(const nlohmann::json & source);
class JsonValue;
struct PeerDecode {
    CanonicalJson (*condition)(std::string_view, JsonValue);
    bool trace;
    bool measured;
};
PeerMessage read_peer_message(std::string_view frame, const PeerDecode & decode);
std::string encode_peer_command(const PeerCommand & command);
nlohmann::json resource_reply_document(const ResourceReply & reply);
nlohmann::json serving_result_document(const ServingResult & result);
nlohmann::json action_outputs_document(std::span<const ActionOutput> outputs);

} // namespace prologue
