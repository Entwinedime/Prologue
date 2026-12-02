#include "core/serving/action.hpp"
#include "core/serving/controller/native.hpp"

#include <algorithm>
#include <array>
#include <map>
#include <set>
#include <string>
#include <utility>

#include "core/serving/service_times.hpp"
#include "core/serving/execution/communication.hpp"
#include "adapters/sglang/contract.hpp"
#include "adapters/sglang/templates.hpp"
#include "core/contracts/checked_duration.hpp"

namespace prologue {
namespace {

constexpr std::array<std::string_view, 21> parallel_group_roles{
    "default", "world", "world_cpu", "pp", "pp_cpu", "tp", "tp_cpu", "attn_tp", "attn_tp_cpu",
    "attn_cp", "attn_cp_cpu", "moe_dp", "moe_dp_cpu", "moe_ep", "moe_ep_cpu", "moe_tp", "moe_tp_cpu",
    "dp", "dp_cpu", "ep", "ep_cpu",
};

std::string ingress_readiness(std::string_view instance, std::size_t round) {
    return std::string(instance) + "/ingress/" + std::to_string(round);
}

} // namespace

NativeController::NativeController(std::vector<Request> requests,
                                    Timeline & timeline,
                                   ServiceTimes & times, ResourceObserver * observer, ControlObserver * control_observer,
                                   ExecutionInputsWriter * inputs)
    : requests_(std::move(requests)),
      timeline_(timeline),
      times_(times),
      observer_(observer),
      control_observer_(control_observer),
      execution_inputs_(inputs),
      cpu_(timeline, times, control_observer, inputs) {}

Result<void> NativeController::qualify_communication(std::span<const NativeInstance> instances) {
    for (const auto & instance : instances) {
        std::vector<std::int64_t> world;
        for (const auto & participant : instance.participants) world.push_back(wire_ordinal(participant.rank));
        const std::set world_ranks(world.begin(), world.end());
        const auto tp = instance.tensor_width;
        const auto ep = instance.expert_width;
        for (std::size_t index = 0; index < world.size(); ++index) {
            const auto rank = world[index];
            const auto lane = index % tp;
            const auto stage = index - lane;
            std::vector<std::int64_t> pipeline;
            for (std::size_t member = lane; member < world.size(); member += tp) pipeline.push_back(world[member]);
            if (pipeline.size() > 1) pipeline_routes_.emplace(rank, world[(index + tp) % world.size()]);
            const auto & declared = instance.participants[index].parallel_groups;
            auto & groups = native_groups_[rank];
            if (!declared.is_null()) {
                const auto rows = JsonCursor(declared, "/instances/participants/environment/worker_roles/groups")
                    .as<StructuredValue::SortedObject>();
                if (!rows) return std::unexpected(rows.error());
                for (const auto & [name, value] : **rows) {
                    if (std::ranges::find(parallel_group_roles, name) == parallel_group_roles.end())
                        return invalid_value("unknown native parallel group role", "/instances/participants/environment");
                    auto members = JsonCursor(value, "/instances/participants/environment/worker_roles/groups/" + name)
                        .read<std::set<std::int64_t>>("members");
                    if (!members) return std::unexpected(members.error());
                    if (!members->contains(rank) || !std::ranges::includes(world_ranks, *members))
                        return invalid_value("parallel group contains ranks outside its instance", "/instances/participants/environment");
                    groups.emplace(name, std::vector(members->begin(), members->end()));
                }
            } else {
                groups.emplace("default", world);
                groups.emplace("world", world);
                groups.emplace("world_cpu", world);
                groups.emplace("pp", pipeline);
                groups.emplace("pp_cpu", std::move(pipeline));
                const auto tensor = std::span(world).subspan(stage, tp);
                groups.emplace("tp", std::vector(tensor.begin(), tensor.end()));
                groups.emplace("tp_cpu", groups.at("tp"));
                const auto experts = tensor.subspan(lane - lane % ep, ep);
                groups.emplace("moe_ep", std::vector(experts.begin(), experts.end()));
                groups.emplace("moe_ep_cpu", groups.at("moe_ep"));
            }
            for (auto & [_, members] : groups) std::ranges::sort(members);
        }
    }

    for (const auto & prefill : instances) {
        if (prefill.mode != "prefill") continue;
        for (const auto & decode : instances) {
            if (decode.mode != "decode") continue;
            const auto prefill_tp = prefill.tensor_width;
            const auto decode_tp = decode.tensor_width;
            const auto decode_pp = decode.participants.size() / decode_tp;
            const auto prefill_pp = prefill.participants.size() / prefill_tp;
            if ((decode_pp != 1 && decode_pp != prefill_pp) ||
                std::max(prefill_tp, decode_tp) % std::min(prefill_tp, decode_tp) != 0) continue;
            for (std::size_t source = 0; source < prefill.participants.size(); ++source) {
                const auto & sender = prefill.participants[source];
                std::size_t destination = 0;
                for (std::size_t target = 0; target < decode.participants.size(); ++target) {
                    const auto s_lane = source % prefill_tp;
                    const auto t_lane = target % decode_tp;
                    if (decode_pp != 1 && source / prefill_tp != target / decode_tp) continue;
                    if (prefill_tp >= decode_tp ? s_lane / (prefill_tp / decode_tp) != t_lane
                                               : t_lane / (decode_tp / prefill_tp) != s_lane) continue;
                    const auto & receiver = decode.participants[target];
                    const auto * binding = sender.kv_peers.find("destination/" + std::to_string(destination++));
                    if (binding && *binding == StructuredValue{{"layout", receiver.kv_layout},
                            {"tp", wire_ordinal(decode_tp)}, {"pp", wire_ordinal(decode_pp)}})
                        pd_routes_.emplace(wire_ordinal(sender.rank), wire_ordinal(receiver.rank));
                }
            }
        }
    }
    return {};
}

Result<void> NativeController::initialize(std::span<const NativeInstance> instances, const StructuredValue & prefixes,
    const StructuredValue & ingress, const StructuredValue & source, std::string job, int cancel_fd,
    const std::function<Result<WorkerProtocol *>()> & connect_worker, std::stop_token stop) {
    if (auto groups = qualify_communication(instances); !groups) return groups;
    auto roles = StructuredValue::array();
    auto configuration = StructuredValue::array();
    if (!ingress.is_null() && (!ingress.is_object() || ingress.size() != instances.size()))
        return invalid_value("ingress must describe every serving instance");
    for (const auto & instance : instances) {
        const auto * observed = ingress.find(instance.id);
        if (!ingress.is_null() && !observed) return invalid_value("missing ingress instance", "/ingress");
        auto delivery = RequestDelivery::read(requests_, observed);
        if (!delivery) return std::unexpected(delivery.error());
        auto & input = inputs_.emplace(instance.id, Input{*std::move(delivery)}).first->second;
        if (timeline_.poll_margins()) {
            const auto rounds = input.delivery.rounds();
            input.ingress_ties.resize(rounds.size());
            for (std::size_t end = rounds.size(); end > 0; --end) {
                const auto index = end - 1;
                auto & best = input.ingress_ties[index];
                best = index;
                if (end < rounds.size() && rounds[index].time_ns == rounds[end].time_ns &&
                    ingress_readiness(instance.id, input.ingress_ties[end]) < ingress_readiness(instance.id, index))
                    best = input.ingress_ties[end];
            }
        }
        auto bindings = StructuredValue::array();
        for (const auto & participant : instance.participants) {
            groups_.emplace(participant.group, Participant{ participant.resources, participant.graphs, participant.dependencies });
            completed_.try_emplace(participant.group);
            instances_.emplace(participant.group, instance.id);
            cpu_.add_actor(participant.group, { instance.id, participant.control });
            if (!ranks_.emplace(wire_ordinal(participant.rank), participant.group).second)
                return invalid_value("duplicate participant rank", "/instances/participants/rank");
            roles.push_back({{"rank", wire_ordinal(participant.rank)}, {"role", participant.group}});
            bindings.push_back({
                {   "id", participant.group },
                { "rank",  wire_ordinal(participant.rank) }
            });
        }

        const auto & settings = instance.settings;
        configuration.push_back({
            {       "id",                                                                                      instance.id                         },
            {   "groups",                                                                                                       std::move(bindings) },
            { "settings",
             { { "max_running_requests", settings.max_running_requests },
             { "max_total_tokens", settings.max_total_tokens },
             { "page_size", settings.page_size },
             { "max_prefill_tokens", settings.max_prefill_tokens },
             { "prefill_chunk_tokens", instance.prefill_chunk_tokens },
             { "pp_async_batch_depth", instance.pp_async_batch_depth },
             { "mixed_batches", instance.mixed_batches },
             { "expert_routes", instance.expert_routes },
             { "microbatch_requests", instance.microbatch_requests ? StructuredValue(*instance.microbatch_requests) : StructuredValue(nullptr) } }   }
        });
    }
    if (auto * observed = times_.conditions()) {
        std::vector<std::string> names;
        for (const auto & [name, _] : groups_) names.push_back(name);
        if (auto result = observed->bind(names); !result) return std::unexpected(result.error());
    }

    auto content = StructuredValue::array();
    for (const auto & request : requests_) {
        StructuredValue value{
            {            "id",            request.id },
            {    "arrival_ns",    request.arrival_ns },
            { "prompt_tokens", request.prompt_tokens },
            { "output_tokens", request.output_tokens }
        };
        if (request.prefix_id) value["prefix_id"] = *request.prefix_id;
        content.push_back(std::move(value));
    }
    if (control_observer_) control_observer_->initialized(configuration, content, control_clock_epoch_ns);
    if (stop.stop_requested()) return std::unexpected(Diagnostic{ErrorCode::cancelled, "", "job cancelled"});
    auto worker = connect_worker();
    if (!worker) return std::unexpected(worker.error());
    if (!*worker) return invalid_value("rank participants require a broker socket", "/broker_socket");
    if (stop.stop_requested()) return std::unexpected(Diagnostic{ErrorCode::cancelled, "", "job cancelled"});
    peer_ = *worker;
    if (auto hello = peer_->hello(std::move(job), cancel_fd, roles); !hello) return std::unexpected(hello.error());
    const StructuredValue settings{{"observe", control_observer_ != nullptr}, {"clock_epoch_ns", control_clock_epoch_ns},
        {"instances", std::move(configuration)}};
    const StructuredValue workload{{"requests", std::move(content)}, {"prefixes", prefixes}};
    const StructuredValue plan{{"source", source}, {"settings", settings}, {"workload", workload}};
    std::map<std::string, std::string> ingress_groups;
    while (idle_.size() != groups_.size()) {
        auto received = receive_call();
        if (!received) return std::unexpected(received.error());
        auto & call = *received;
        if (!call) {

            // Pipeline peers can wait for their next metadata round while each ingress is already parked at idle.
            if (initialized_.size() == groups_.size() && ingress_groups.size() == inputs_.size() && std::ranges::all_of(ingress_groups, [&](const auto & entry) {
                    const auto idle = idle_.find(entry.second);
                    return idle != idle_.end() && idle->second.has_value();
                }))
                break;
            auto observed = StructuredValue::array();
            for (const auto & [name, _] : idle_) observed.push_back(name);
            return invalid_value("native priming stopped: " + StructuredValue{ { "observed_idle", observed } }.diagnostic_text());
        }
        const auto & message = call->message;
        const auto & kind = message.at("kind").get<std::string>();
        const auto & name = call->group;
        const auto identity = call->id;
        if (kind == "ready") {
            const auto phase = message.at("phase").get<std::string>();
            if (phase == "bootstrap" && bootstrapped_.insert(name).second) {
                auto pending = outstanding_.extract(identity);
                replies_.push_back({std::move(pending.mapped()), plan, "rank_plan"});
            } else if (phase == "initialized" && bootstrapped_.contains(name) && initialized_.insert(name).second) {
                reply(identity, nullptr);
            } else return invalid_value("invalid rank readiness transition", "/args/phase");
            continue;
        }
        if (!bootstrapped_.contains(name)) return invalid_value("rank must bootstrap before issuing calls");
        auto cpu = cpu_call(identity, name, message);
        if (!cpu) return std::unexpected(cpu.error());
        if (*cpu) continue;
        if (kind == "idle") {
            const auto waiting = message.at("waiting").get<bool>();
            reach_idle(name, identity, waiting);
            if (!waiting) reply(identity, nullptr);
        }
        else if (kind == "input") {
            ingress_groups.insert_or_assign(instances_.at(name), name);
            reply(identity,
                  {
                      {     "kind",               "advance" },
                      {   "now_ns",                       0 },
                      { "arrivals", StructuredValue::array() }
            });
        }
        else {
            auto result = resource_call(*call);
            if (!result) return std::unexpected(result.error());
            reply(identity, *std::move(result));
        }
    }
    if (initialized_.size() != groups_.size()) return invalid_value("rank priming ended before initialization");
    priming_ = false;
    cpu_.prime();
    return {};
}

Result<bool> NativeController::cpu_call(std::size_t call, const std::string & group, const StructuredValue & message) {
    if (message.at("kind") != "transport.post" && message.at("kind") != "transport.wait") return false;
    if (const auto * execution = message.find("execution"); execution && execution->at("in_flow").get<bool>()) idle_.erase(group);
    if (auto handled = cpu_.call(call, group, message); !handled) return std::unexpected(handled.error());
    if (auto released = release_cpu(); !released) return std::unexpected(released.error());
    return true;
}

Result<bool> NativeController::release_cpu() {
    auto replies = cpu_.take_replies();
    if (!replies) return std::unexpected(replies.error());
    for (auto & [call, result] : *replies) reply(call, std::move(result));
    return !replies->empty();
}

Result<StructuredValue> NativeController::decode_call(const WorkerCall & call) {
    using Json = StructuredValue;
    const auto & op = call.operation;
    const JsonCursor args(call.args, "/args");
    enum class Type { object, array, boolean, ordinal, text, nullable_time, scalar };
    const auto shape = [&](std::initializer_list<std::pair<std::string_view, Type>> fields) -> Result<void> {
        for (const auto & [key, _] : call.args.members()) {
            if (std::ranges::none_of(fields, [&](const auto & field) { return field.first == key; }))
                return invalid_value("unknown rank argument", append_json_pointer("/args", key));
        }
        for (const auto & [key, type] : fields) {
            const auto field = args.field(key);
            if (!field) return std::unexpected(field.error());
            const auto & value = field->value();
            const bool valid = [&] {
                switch (type) {
                    case Type::object: return value.is_object();
                    case Type::array: return value.is_array();
                    case Type::boolean: return value.is_type<bool>();
                    case Type::ordinal: return value.is_type<std::int64_t>() && value.get<std::int64_t>() >= 0;
                    case Type::text: return value.is_type<std::string>() && !value.get<std::string>().empty();
                    case Type::nullable_time: return value.is_null() || (value.is_type<std::int64_t>() && value.get<std::int64_t>() >= 0);
                    case Type::scalar: return value.is_type<bool>() || value.is_type<std::int64_t>();
                }
                return false;
            }();
            if (!valid) return invalid_value("invalid rank argument", field->pointer());
        }
        return {};
    };
    const auto ticket_key = [&](const JsonCursor & ticket) -> Result<Json> {
        const auto fields = ticket.as<Json::SortedObject>();
        if (!fields) return std::unexpected(fields.error());
        if (auto closed = require_fields(**fields, {"world_epoch", "rank", "key"}, ticket.pointer()); !closed)
            return std::unexpected(closed.error());
        const auto epoch = ticket.read<std::int64_t>("world_epoch");
        if (!epoch) return std::unexpected(epoch.error());
        const auto rank = ticket.read<std::int64_t>("rank");
        if (!rank) return std::unexpected(rank.error());
        if (*epoch != peer_->epoch() || *rank != call.rank)
            return std::unexpected(Diagnostic{ErrorCode::stale_generation, ticket.pointer(), "transport ticket has a different epoch or owner"});
        return ticket.read<Json::Array>("key").transform([](auto key) { return Json(std::move(key)); });
    };
    const auto context = [](const JsonCursor & execution) -> Result<Json> {
        const auto fields = execution.as<Json::SortedObject>();
        if (!fields) return std::unexpected(fields.error());
        if (auto closed = require_fields(**fields, {"in_flow", "operation", "work"}, execution.pointer()); !closed)
            return std::unexpected(closed.error());
        if (auto in_flow = execution.read<bool>("in_flow"); !in_flow) return std::unexpected(in_flow.error());
        if (auto operation = execution.read<std::string>("operation"); !operation) return std::unexpected(operation.error());
        if (auto work = execution.as<Json::SortedObject>("work"); !work) return std::unexpected(work.error());
        return execution.value();
    };
    Result<void> valid;
    if (op == "resource") {
        return resource_operation(call.args);
    }
    if (op == "ready") valid = shape({{"phase", Type::text}});
    else if (op == "clock" || op == "stopped") valid = shape({});
    else if (op == "idle") valid = shape({{"waiting", Type::boolean}});
    else if (op == "input") valid = shape({{"waiting", Type::boolean}, {"in_flow", Type::boolean},
        {"context", Type::object}, {"poll_deadline_ns", Type::nullable_time}});
    else if (op == "wake") {
        const auto groups = args.read<std::vector<std::string>>("groups");
        if (!groups) return std::unexpected(groups.error());
        valid = shape({{"groups", Type::array}});
    } else if (op == "protocol") {
        valid = shape({{"record", Type::object}});
        if (!valid) return std::unexpected(valid.error());
        const auto record = args.field("record");
        if (const auto * kind = record->value().find("kind"); kind && *kind == "transport.wait_context") {
            if (auto closed = require_fields(record->value().members(), {"kind", "ticket", "execution"}, record->pointer()); !closed)
                return std::unexpected(closed.error());
            auto key = record->field("ticket").and_then(ticket_key);
            if (!key) return std::unexpected(key.error());
            auto execution = record->field("execution").and_then(context);
            if (!execution) return std::unexpected(execution.error());
            return Json{{"kind", "transport.wait_context"}, {"key", *std::move(key)}, {"execution", *std::move(execution)}};
        }
    }
    else if (op == "action_values") valid = shape({{"boundary", Type::ordinal}, {"values", Type::object}});
    else if (op == "read_result") valid = shape({{"boundary", Type::ordinal}, {"result", Type::scalar}, {"clocks", Type::array}});
    else if (op == "completed") valid = shape({{"boundary", Type::ordinal}, {"signal", Type::text}});
    else if (op == "observed_completion") valid = shape({{"boundary", Type::ordinal}, {"event", Type::ordinal}});
    else if (op == "completion_notice") {
        const auto signals = args.read<std::vector<std::string>>("signals");
        if (!signals) return std::unexpected(signals.error());
        valid = shape({{"request", Type::ordinal}, {"notification", Type::object}, {"signals", Type::array}, {"after", Type::array}});
    } else if (op == "describe" || op == "action") {
        valid = op == "describe" ? shape({{"action", Type::text}, {"condition", Type::object}, {"parameters", Type::object}})
            : shape({{"action", Type::text}, {"condition", Type::object}, {"parameters", Type::object},
                     {"work", Type::object}, {"outputs", Type::array}});
        if (valid && op == "action") {
            for (const auto & output : call.args.at("outputs")) {
                const JsonCursor row(output, "/args/outputs");
                const auto fields = row.as<Json::SortedObject>();
                if (!fields) return std::unexpected(fields.error());
                if (auto closed = require_fields(**fields, {"request", "emits_output", "finished", "generated_tokens"}, row.pointer()); !closed)
                    return std::unexpected(closed.error());
                const auto request = row.read<std::size_t>("request");
                if (!request) return std::unexpected(request.error());
                if (*request >= requests_.size()) return invalid_value("unknown output request", "/args/outputs/request");
                if (auto emits = row.read<bool>("emits_output"); !emits) return std::unexpected(emits.error());
                if (auto finished = row.read<bool>("finished"); !finished) return std::unexpected(finished.error());
                if (auto tokens = row.read<std::size_t>("generated_tokens"); !tokens) return std::unexpected(tokens.error());
            }
        }
    } else if (op == "transport.post") {
        valid = shape({{"channel", Type::text}, {"sequence", Type::ordinal}, {"group", Type::array},
            {"peer", Type::ordinal}, {"tag", Type::ordinal}, {"direction", Type::text}, {"operand", Type::object}});
        if (!valid) return std::unexpected(valid.error());
        const auto peer = args.read<std::int64_t>("peer");
        const auto members = args.read<std::set<std::int64_t>>("group");
        if (!members) return std::unexpected(members.error());
        const auto direction = call.args.at("direction").get<std::string>();
        if (direction != "send" && direction != "recv") return invalid_value("unknown transport direction", "/args/direction");
        const auto receiving = direction == "recv";
        const auto source = receiving ? *peer : call.rank;
        const auto target = receiving ? call.rank : *peer;
        const auto & channel = call.args.at("channel").get<std::string>();
        if (!members->contains(source) || !members->contains(target) || !ranks_.contains(*peer))
            return invalid_value("transport group must contain its declared endpoints", "/args/group");
        const std::vector canonical(members->begin(), members->end());
        if (channel == "pd") {
            if (canonical.size() != 2 || !pd_routes_.contains({source, target}))
                return invalid_value("transport endpoints have no declared PD route", "/args/channel");
        } else {
            const auto & groups = native_groups_.at(call.rank);
            const auto group = groups.find(channel);
            if (group == groups.end() || group->second != canonical)
                return invalid_value("transport channel does not own this group", "/args/group");
            if ((channel != "world_cpu" && channel != "world" && channel != "default" &&
                channel != "pp_cpu" && channel != "pp") || !pipeline_routes_.contains({source, target}))
                return invalid_value("transport channel does not own this pipeline route", "/args/channel");
        }
        const auto operand = args.field("operand");
        const auto fields = operand->as<Json::SortedObject>();
        if (auto closed = require_fields(**fields, {"dtype", "shape", "bytes", "binding"}, operand->pointer()); !closed)
            return std::unexpected(closed.error());
        const auto dtype = operand->read<std::string>("dtype");
        if (!dtype) return std::unexpected(dtype.error());
        const auto dimensions = operand->read<std::vector<std::size_t>>("shape");
        if (!dimensions) return std::unexpected(dimensions.error());
        const auto bytes = operand->read<std::int64_t>("bytes");
        if (!bytes) return std::unexpected(bytes.error());
        const auto binding = operand->field("binding");
        if (!binding) return std::unexpected(binding.error());
        auto dtype_width = communication_dtype_bytes(*dtype);
        if (!dtype_width) return std::unexpected(dtype_width.error());
        StructuredValue execution;
        if (binding->value().is_type<std::string>()) {
            if (binding->value().get<std::string>().empty()) return invalid_value("empty transport binding", binding->pointer());
            execution = {{"operation", receiving ? "irecv" : "isend"}, {"in_flow", false}, {"work", StructuredValue::object()}};
        } else {
            const auto binding_fields = binding->as<Json::SortedObject>();
            if (!binding_fields) return std::unexpected(binding_fields.error());
            if (auto closed = require_fields(**binding_fields, {"execution", "element_bytes"}, binding->pointer()); !closed)
                return std::unexpected(closed.error());
            const auto provided = binding->read<std::int64_t>("element_bytes");
            if (!provided) return std::unexpected(provided.error());
            if (*provided != *dtype_width) return invalid_value("native operand bytes disagree with dtype", binding->pointer());
            auto supplied = binding->field("execution").and_then(context);
            if (!supplied) return std::unexpected(supplied.error());
            execution = *std::move(supplied);
        }
        std::int64_t elements = 1;
        for (const auto dim : *dimensions) {
            auto count = checked_mul(elements, wire_ordinal(dim), "/args/operand/shape");
            if (!count) return std::unexpected(count.error());
            elements = *count;
        }
        const auto expected_bytes = checked_mul(elements, *dtype_width, "/args/operand/bytes");
        if (!expected_bytes) return std::unexpected(expected_bytes.error());
        if (*expected_bytes != *bytes) return invalid_value("transport operand byte count differs from shape", "/args/operand/bytes");
        const auto & tag = call.args.at("tag");
        const auto & sequence = call.args.at("sequence");
        auto key = Json::array({channel, source, target, tag, sequence, *members});
        return Json{{"kind", "transport.post"}, {"key", std::move(key)},
            {"source", ranks_.at(source)}, {"target", ranks_.at(target)}, {"execution", std::move(execution)},
            {"descriptor", Json{{"group", channel}, {"source", source}, {"target", target}, {"tag", tag},
                {"receiving", receiving}, {"dtype", *dtype}, {"elements", elements}, {"element_bytes", *dtype_width}, {"shape", wire_ordinals(*dimensions)}}}};
    } else if (op == "transport.wait") {
        valid = shape({{"ticket", Type::object}});
        if (!valid) return std::unexpected(valid.error());
        auto key = args.field("ticket").and_then(ticket_key);
        if (!key) return std::unexpected(key.error());
        return Json{{"kind", "transport.wait"}, {"key", *std::move(key)}};
    } else if (op == "collective") {
        const auto operation = args.read<std::string>("operation");
        if (!operation) return std::unexpected(operation.error());
        if (!sglang::payload_rule(*operation)) return invalid_value("unknown collective operation", "/args/operation");
        if (call.args.contains("splits"))
            valid = shape({{"operation", Type::text}, {"group", Type::array}, {"sequence", Type::ordinal},
                {"operand", Type::object}, {"splits", Type::object}});
        else valid = shape({{"operation", Type::text}, {"group", Type::array}, {"sequence", Type::ordinal}, {"operand", Type::object}});
    }
    if (!valid) return std::unexpected(valid.error());
    if (op == "collective") return Json{{"kind", op}};
    auto message = call.args;
    message["kind"] = op;
    return message;
}
Result<void> NativeController::collective(const WorkerCall & call,
    CollectiveState & state) const {
    const JsonCursor args(call.args, "/args");
    auto members = args.read<std::vector<std::int64_t>>("group");
    if (!members) return std::unexpected(members.error());
    if (members->empty() || std::set(members->begin(), members->end()).size() != members->size() ||
        std::ranges::find(*members, call.rank) == members->end())
        return invalid_value("collective group requires unique members including the caller", "/args/group");
    const auto & operation = call.args.at("operation").get<std::string>();
    const auto rule = *sglang::payload_rule(operation);
    auto canonical = *members;
    std::ranges::sort(canonical);
    const auto operand = args.field("operand");
    const auto fields = operand->as<StructuredValue::SortedObject>();
    if (auto valid = require_fields(**fields, {"dtype", "shape", "bytes", "binding"}, operand->pointer()); !valid)
        return std::unexpected(valid.error());
    auto dtype = operand->read<std::string>("dtype");
    if (!dtype) return std::unexpected(dtype.error());
    auto shape = operand->read<std::vector<std::int64_t>>("shape");
    if (!shape) return std::unexpected(shape.error());
    const auto bytes = operand->read<std::int64_t>("bytes");
    if (!bytes) return std::unexpected(bytes.error());
    const auto binding = operand->read<std::string>("binding");
    if (!binding) return std::unexpected(binding.error());
    if (binding->empty()) return invalid_value("collective operand binding is empty", "/args/operand/binding");
    if (rule == sglang::PayloadRule::p2p) {
        if (members->size() != 2 || (!pipeline_routes_.contains({members->front(), members->back()}) &&
                                    !pd_routes_.contains({members->front(), members->back()})))
            return invalid_value("paired transfer requires a declared PP or PD route", "/args/group");
        const auto direction = call.rank == members->front() ? "send" : "recv";
        if (*binding != direction) return invalid_value("transfer binding must prove its endpoint direction", "/args/operand/binding");
    } else {
        const auto & groups = native_groups_.at(call.rank);
        const auto declared = groups.find(*binding);
        if (declared == groups.end() || declared->second != canonical)
            return invalid_value("collective binding does not own this group", "/args/group");
        const auto role = std::string_view(*binding);
        const bool expert = role == "moe_ep" || role == "moe_ep_cpu" || role == "ep" || role == "ep_cpu";
        const bool tensor_or_data = role.starts_with("tp") || role.starts_with("attn_tp") ||
            role.starts_with("moe_tp") || role.starts_with("moe_dp") || role.starts_with("dp");
        if ((rule == sglang::PayloadRule::expert && !expert) ||
            (rule == sglang::PayloadRule::split && !expert && !tensor_or_data))
            return invalid_value("collective operation is not authorized for this group role", "/args/operation");
    }
    const auto width = communication_dtype_bytes(*dtype);
    if (!width) return std::unexpected(width.error());
    auto payload_bytes = *width;
    for (const auto dimension : *shape) {
        if (dimension < 0) return invalid_value("negative operand dimension", "/args/operand/shape");
        const auto count = checked_mul(payload_bytes, dimension, "/args/operand/bytes");
        if (!count) return std::unexpected(count.error());
        payload_bytes = *count;
    }
    if (payload_bytes != *bytes) return invalid_value("collective operand size differs from its layout", "/args/operand/bytes");
    const bool rows_required = rule == sglang::PayloadRule::split || rule == sglang::PayloadRule::expert;
    std::vector<std::int64_t> send, receive;
    if (rows_required) {
        if (shape->empty()) return invalid_value("split operand requires a row dimension", "/args/operand/shape");
        const auto splits = args.field("splits");
        if (!splits) return std::unexpected(splits.error());
        const auto split_fields = splits->as<StructuredValue::SortedObject>();
        if (!split_fields) return std::unexpected(split_fields.error());
        if (auto valid = require_fields(**split_fields, {"send", "receive"}, splits->pointer()); !valid)
            return std::unexpected(valid.error());
        auto out = splits->read<std::vector<std::int64_t>>("send");
        if (!out) return std::unexpected(out.error());
        auto in = splits->read<std::vector<std::int64_t>>("receive");
        if (!in) return std::unexpected(in.error());
        if (out->size() != members->size() || in->size() != members->size())
            return invalid_value("split must name every rank", "/args/splits");
        const auto actual = std::ranges::find(*members, call.rank);
        const auto index = static_cast<std::size_t>(actual - members->begin());
        if ((*out)[index] != (*in)[index]) return invalid_value("self split does not agree", "/args/splits");
        const auto sum_rows = [](const auto & counts, const std::string & pointer) -> Result<std::int64_t> {
            std::int64_t rows = 0;
            for (const auto count : counts) {
                if (count < 0) return invalid_value("negative split row count", pointer);
                const auto next = checked_add(rows, count, pointer);
                if (!next) return std::unexpected(next.error());
                rows = *next;
            }
            return rows;
        };
        const auto sent = sum_rows(*out, "/args/splits/send");
        if (!sent) return std::unexpected(sent.error());
        const auto received = sum_rows(*in, "/args/splits/receive");
        if (!received) return std::unexpected(received.error());
        if (*sent != shape->front()) return invalid_value("split does not close operand rows", "/args/splits/send");
        shape->erase(shape->begin());
        auto row_stride = *width;
        for (const auto dimension : *shape) {
            const auto size = checked_mul(row_stride, dimension, "/args/splits/receive");
            if (!size) return std::unexpected(size.error());
            row_stride = *size;
        }
        if (auto size = checked_mul(*received, row_stride, "/args/splits/receive"); !size)
            return std::unexpected(size.error());
        send = *std::move(out);
        receive = *std::move(in);
    } else if (call.args.contains("splits")) {
        return invalid_value("operation does not accept split rows", "/args/splits");
    }
    if (!rows_required && rule != sglang::PayloadRule::p2p) std::ranges::sort(*members);
    const auto sequence = call.args.at("sequence").get<std::int64_t>();
    const auto channel = rule == sglang::PayloadRule::p2p ? std::string("transfer") : *binding;
    const auto & group = rule == sglang::PayloadRule::p2p ? *members : canonical;
    auto & next = state.next_by_rank[{channel, group, call.rank}];
    if (sequence != next || sequence == INT64_MAX)
        return invalid_value("collective sequence must be consecutive for its group and rank", "/args/sequence");
    ++next;
    auto [where, inserted] = state.exchanges.try_emplace({channel, group, sequence},
        CollectiveExchange{operation, *dtype, *shape, *members, {}});
    auto & exchange = where->second;
    if (!inserted && exchange.members != *members)
        return invalid_value("collective endpoints disagree on ordered membership", "/args/group");
    if (!inserted && (exchange.operation != operation || exchange.dtype != *dtype || exchange.shape != *shape))
        return invalid_value("collective endpoints disagree on operation or geometry", "/args/operand");
    if (exchange.endpoints.contains(call.rank)) return invalid_value("duplicate collective endpoint", "/args/sequence");
    if (rows_required) {
        const auto index = static_cast<std::size_t>(std::ranges::find(*members, call.rank) - members->begin());
        for (const auto & [rank, prior] : exchange.endpoints) {
            const auto peer = static_cast<std::size_t>(std::ranges::find(*members, rank) - members->begin());
            if (send[peer] != prior.second[index] || receive[peer] != prior.first[index])
                return invalid_value("collective split matrix does not transpose", "/args/splits");
        }
    }
    exchange.endpoints.emplace(call.rank, std::pair{std::move(send), std::move(receive)});
    if (exchange.endpoints.size() == members->size()) state.exchanges.erase(where);
    return {};
}

Result<void> NativeController::qualify_call(AdmittedCall & call, std::set<std::string> & action_ranks,
    std::set<std::string> & result_ranks, std::set<std::string> & input_instances, NoticeAdmissions & notices, bool resource) const {
    const auto & message = call.message;
    const auto & kind = message.at("kind").get<std::string>();
    const auto & name = call.group;
    if (stopped_.contains(name)) return invalid_value("rank already stopped", "/rank");
    if (kind == "ready") {
        const auto & phase = message.at("phase");
        if (!priming_ || !action_ranks.insert(name).second ||
            (phase == "bootstrap" ? bootstrapped_.contains(name) :
                phase != "initialized" || !bootstrapped_.contains(name) || initialized_.contains(name)))
            return invalid_value("invalid rank readiness transition", "/args/phase");
        return {};
    }
    if (priming_ && !bootstrapped_.contains(name)) return invalid_value("rank must bootstrap before issuing calls", "/rank");
    if (priming_ && !resource && kind != "idle" && kind != "input" && kind != "clock" &&
        kind != "protocol" && kind != "collective" && kind != "transport.post" &&
        kind != "transport.wait" && kind != "transport.wait_context")
        return invalid_value("rank cannot issue serving work during priming", "/op");
    if (kind == "action" || kind == "describe") {
        auto parameters = JsonCursor(message, "/args").read<Parameters>("parameters");
        if (!parameters) return std::unexpected(parameters.error());
        call.parameters = *std::move(parameters);
    }
    if (kind == "describe") {
        const auto layouts = groups_.at(name).graphs.outputs(message.at("action").get<std::string>(),
            message.at("condition"), *call.parameters);
        if (!layouts) return std::unexpected(layouts.error());
        call.description = StructuredValue::object();
        for (const auto & [field, layout] : *layouts)
            call.description[field] = {{"dtype", layout.dtype}, {"shape", layout.shape}};
    } else if (kind == "action") {
        const auto & work = message.at("work");
        if (auto checked = sglang::NativeTemplates::qualify_action(message.at("action").get<std::string>(),
            message.at("condition"), work); !checked) return checked;
        if (const auto * bindings = work.find("bindings")) {
            if (auto checked = groups_.at(name).graphs.qualify_bindings(*bindings, work); !checked) return checked;
        }
        if (pending_reads_.contains(name) || query_admissions_.contains(name) || !action_ranks.insert(name).second)
            return invalid_value("native action precedes its read result or repeats a rank submission", "/args/action");
        const auto & delivered = inputs_.at(instances_.at(name)).delivery.delivered();
        std::set<std::size_t> finished;
        for (const auto & output : message.at("outputs")) {
            const auto request = output.at("request").get_ordinal();
            if (!delivered.contains(request)) return invalid_value("native action published an undelivered request", "/args/outputs/request");
            if (output.at("finished").get<bool>() && !output.at("emits_output").get<bool>() &&
                (completed_.at(name).contains(request) || !finished.insert(request).second))
                return invalid_value("native action completed a request twice", "/args/outputs/request");
        }
    } else if (kind == "wake") {
        const auto & groups = message.at("groups");
        for (std::size_t index = 0; index < groups.size(); ++index)
            if (!instances_.contains(groups[index].get<std::string>()))
                return invalid_value("wake targets an undeclared group", "/args/groups/" + std::to_string(index));
    } else if (kind == "input" && !priming_) {
        const auto & instance = instances_.at(name);
        if (inputs_.at(instance).call || !input_instances.insert(instance).second)
            return invalid_value("native input already parked", "/args");
    } else if (kind == "stopped") {
        if (completed_.at(name).size() != requests_.size() || !action_ranks.insert(name).second)
            return invalid_value("native participant stopped with unfinished requests or repeated stop", "/op");
    } else if (kind == "read_result" || kind == "completed" || kind == "observed_completion") {
        const auto boundary = read_boundary(name, message);
        if (!boundary) return std::unexpected(boundary.error());
        if (pending_reads_.at(name).reply || result_ranks.contains(name))
            return invalid_value("native read already has a result", "/args/boundary");
        if (kind == "read_result") result_ranks.insert(name);
        if (kind == "completed") {
            const auto producer = completion_event(message.at("signal").get<std::string>());
            if (!producer || *producer == *boundary)
                return invalid_value("completion observation requires a distinct live producer", "/args/signal");
        }
        if (kind == "observed_completion") {
            const auto event = message.at("event").get_ordinal();
            const auto ready = timeline_.completed(event);
            if (!ready || !*ready || event == *boundary)
                return invalid_value("observation requires a completed producer", "/args/event");
        }
    } else if (kind == "action_values") {
        const auto ready = timeline_.completed(message.at("boundary").get_ordinal());
        if (!ready || !*ready || !control_observer_ || message.at("values").empty())
            return invalid_value("value observation requires a completed boundary and nonempty object", "/args/boundary");
    } else if (kind == "completion_notice") {
        const auto owner = message.at("request").get_ordinal();
        if (!inputs_.at(instances_.at(name)).delivery.delivered().contains(owner) ||
            std::ranges::all_of(completed_, [&](const auto & entry) { return entry.second.contains(owner); }))
            return invalid_value("notification owner was not delivered or is complete", "/args/request");
        auto key = ExecutionInputs::notification_identity(message.at("notification"));
        if (!key) return std::unexpected(key.error());
        if (!groups_.contains(key->at("group").get<std::string>()))
            return invalid_value("notification refers to an unknown participant", "/args/notification/group");
        const auto reserve_notice = [&](const StructuredValue & identity, bool declared) {
            const auto event = notification_ids_.find(identity);
            if (event != notification_ids_.end()) {
                const auto & notice = notices_.at(event->second);
                if (notice.request != owner || (declared && notice.call)) return false;
            }
            auto & reservation = notices.try_emplace(identity, owner, false).first->second;
            if (reservation.first != owner || (declared && reservation.second)) return false;
            reservation.second |= declared;
            return true;
        };
        if (!reserve_notice(*key, true))
            return invalid_value("notification was declared or changed owner", "/args/notification");
        for (const auto & dependency : message.at("after")) {
            auto prior = ExecutionInputs::notification_identity(dependency);
            if (!prior) return std::unexpected(prior.error());
            if (!groups_.contains(prior->at("group").get<std::string>()) || *prior == *key || !reserve_notice(*prior, false))
                return invalid_value("invalid notification prerequisite", "/args/after");
        }
    }
    return {};
}

Result<std::optional<NativeController::AdmittedCall>> NativeController::receive_call() {
    while (calls_.empty()) {
        if (!replies_.empty()) {
            if (auto step = timeline_.next_microstep(); !step) return std::unexpected(step.error());
            for (auto & outgoing : replies_) peer_->reply(outgoing.call, std::move(outgoing.value), outgoing.type);
            replies_.clear();
        }
        auto turn = peer_->advance(peer_waiting_);
        if (!turn) return std::unexpected(turn.error());
        peer_waiting_ = turn->progress == WorkerProgress::waiting;
        if (peer_waiting_) continue;
        if (turn->progress == WorkerProgress::quiescent) return std::nullopt;
        std::vector<AdmittedCall> decoded;
        decoded.reserve(turn->calls.size());
        std::optional<CollectiveState> collectives;
        const auto reject = [&](const Diagnostic & error) -> Result<std::optional<AdmittedCall>> {
            for (const auto & call : turn->calls) peer_->fail(call, error);
            return std::unexpected(error);
        };
        std::map<std::string, std::vector<std::size_t>> resources;
        std::vector<std::pair<std::string_view, const StructuredValue *>> transport;
        std::set<std::string> action_ranks, result_ranks, input_instances;
        NoticeAdmissions notices;
        for (const auto & call : turn->calls) {
            auto message = decode_call(call);
            if (!message) return reject(message.error());
            const auto & name = ranks_.at(call.rank);
            auto & entry = decoded.emplace_back(AdmittedCall{next_call_ + decoded.size(), name, *std::move(message), {}, {}});
            const auto & kind = entry.message.at("kind");
            if (auto checked = qualify_call(entry, action_ranks, result_ranks, input_instances, notices, call.operation == "resource"); !checked)
                return reject(checked.error());
            if (call.operation == "collective") {
                if (!collectives) collectives = collectives_;
                if (auto checked = collective(call, *collectives); !checked) return reject(checked.error());
            }
            if (call.operation == "resource") resources[name].push_back(decoded.size() - 1);
            if (kind == "transport.post" || kind == "transport.wait") transport.emplace_back(entry.group, &entry.message);
        }
        for (std::size_t index = 0; index < decoded.size(); ++index) {
            auto & entry = decoded[index];
            if (entry.message.at("kind") != "transport.wait_context") continue;
            if (index + 1 == decoded.size()) return reject(invalid_value("wait context requires its same-turn wait", "/args/record").error());
            auto & waiter = decoded[index + 1];
            if (waiter.group != entry.group || waiter.message.at("kind") != "transport.wait" ||
                waiter.message.at("key") != entry.message.at("key") || waiter.message.contains("execution"))
                return reject(invalid_value("wait context must immediately precede its owned ticket", "/args/record/ticket").error());
            waiter.message["execution"] = std::move(entry.message.at("execution"));
        }
        if (auto checked = cpu_.preflight(transport); !checked) return reject(checked.error());

        using PreparedGroup = std::pair<const std::vector<std::size_t> *, ResourceService::Prepared>;
        std::vector<PreparedGroup> prepared;
        auto direct = resources.end();
        for (auto item = resources.begin(); item != resources.end(); ++item) {
            const auto & [group, indices] = *item;
            // One independently atomic operation can commit last after every other operation has prepared.
            if (indices.size() == 1 && direct == resources.end()) {
                direct = item;
                continue;
            }
            std::vector<const StructuredValue *> operations;
            operations.reserve(indices.size());
            for (const auto index : indices) operations.push_back(&decoded[index].message);
            const auto & delivered = inputs_.at(instances_.at(group)).delivery.delivered();
            auto staged = groups_.at(group).resources.prepare(operations, delivered);
            if (!staged) return reject(staged.error());
            prepared.emplace_back(&indices, *std::move(staged));
        }
        if (direct != resources.end()) {
            auto & entry = decoded[direct->second.front()];
            const auto & delivered = inputs_.at(instances_.at(entry.group)).delivery.delivered();
            auto & service = groups_.at(entry.group).resources;
            auto applied = service.call(entry.message, delivered, ResourceRole::PoolOwner);
            if (!applied) return reject(applied.error());
            entry.resource.emplace(ResourceService::Applied{*std::move(applied), service.take_changes()});
        }
        for (auto & [indices, changes] : prepared) {
            auto applied = changes.commit();
            for (std::size_t index = 0; index < indices->size(); ++index)
                decoded[(*indices)[index]].resource.emplace(std::move(applied[index]));
        }
        if (collectives) collectives_ = *std::move(collectives);
        for (std::size_t index = 0; index < decoded.size(); ++index) {
            auto & entry = decoded[index];
            if (entry.message.at("kind") == "action" && entry.message.at("action") == "query")
                query_admissions_.insert(entry.group);
            outstanding_.emplace(entry.id, std::move(turn->calls[index]));
            calls_.push_back(std::move(entry));
        }
        next_call_ += decoded.size();
    }
    auto call = std::move(calls_.front());
    calls_.pop_front();
    return call;
}

void NativeController::reply(std::size_t call, StructuredValue result) {
    auto pending = outstanding_.extract(call);
    if (pending.empty()) return;
    auto & request = pending.mapped();
    if (request.operation == "transport.post") {
        auto ticket = StructuredValue{{"world_epoch", peer_->epoch()}, {"rank", request.rank}, {"key", std::move(result.at("key"))}};
        replies_.push_back({std::move(request), std::move(ticket), "ticket"});
    } else if (request.operation == "transport.wait") {
        replies_.push_back({std::move(request), nullptr, "unit"});
    } else {
        replies_.push_back({std::move(request), std::move(result), "value"});
    }
}

void NativeController::fail_pending(const Diagnostic & diagnostic) {
    if (!peer_) return;
    for (const auto & outgoing : replies_) peer_->fail(outgoing.call, diagnostic);
    for (const auto & [_, call] : outstanding_) peer_->fail(call, diagnostic);
    replies_.clear();
    outstanding_.clear();
}

void NativeController::reach_idle(const std::string & group, std::size_t call, bool waiting) {

    // Native ingress sleeps on its own idle boundary; peers finish their current turns independently.
    idle_.insert_or_assign(group, waiting ? std::optional(call) : std::nullopt);
}

bool NativeController::release_idle(const std::string & instance) {
    bool resumed = false;
    for (auto group = idle_.begin(); group != idle_.end();) {
        if (instances_.at(group->first) != instance) {
            ++group;
            continue;
        }
        if (group->second) {
            reply(*group->second, nullptr);
            resumed = true;
        }
        group = idle_.erase(group);
    }
    return resumed;
}

Result<std::optional<ServingAction>> NativeController::plan(std::int64_t now_ns) {
    while (!done() || !replies_.empty()) {
        if (auto resolved = resolve_notifications(); !resolved) return std::unexpected(resolved.error());
        if (auto flushed = flush_inputs(now_ns); !flushed) return std::unexpected(flushed.error());
        if (calls_.empty() && timeline_.ready_now()) return std::nullopt;
        auto received = receive_call();
        if (!received) return std::unexpected(received.error());
        if (!*received) {
            auto shutdown = try_shutdown();
            if (!shutdown) return std::unexpected(shutdown.error());
            if (!*shutdown) return std::nullopt;
        } else {
            auto action = handle_message(*std::move(*received), now_ns);
            if (!action || *action) return action;
        }
    }
    return std::nullopt;
}

Result<void> NativeController::flush_inputs(std::int64_t now_ns) {
    for (auto & [instance, input] : inputs_) {
        const bool arrived = input.delivery.ready(now_ns);
        if (auto * margins = timeline_.poll_margins()) {
            const auto rounds = input.delivery.rounds();
            while (input.committed_ingress_rounds < rounds.size()) {
                const auto ordinal = input.committed_ingress_rounds;
                const auto time = rounds[ordinal].time_ns;
                if (time > now_ns) break;
                if (auto result = margins->commit(PollGate::input, ingress_readiness(instance, ordinal), {time, 0}); !result) return std::unexpected(result.error());
                ++input.committed_ingress_rounds;
            }
        }

        // Real progress wakes either park; consume it only when a sleeping native actor actually resumes.
        if (!shutdown_ && (arrived || input.woken) && release_idle(instance)) input.woken = false;
        if (!input.call) continue;

        if (input.return_ns && *input.return_ns < now_ns)
            return invalid_value("native input read reached after its observed return: " + input.identity.diagnostic_text());

        // A measured read completes at its own boundary; it never prescribes which requests or batch to choose.
        const bool expired = input.poll_deadline_ns && *input.poll_deadline_ns <= now_ns;

        // Resource progress wakes internal waits. The native socket poll wakes for a message or its own timeout.
        const bool progress = input.woken && !input.poll_deadline_ns;
        const bool ready = input.return_ns ? *input.return_ns == now_ns : arrived || progress || expired || !input.waiting;
        if (ready) {
            const auto arrivals = input.delivery.take(now_ns);
            const bool in_flow = input.in_flow || !arrivals.empty();
            if (execution_inputs_ && !arrivals.empty()) {
                std::vector<std::string> names;
                names.reserve(arrivals.size());
                for (const auto request : arrivals) names.push_back(requests_[request].id);
                if (auto written = execution_inputs_->ingress(instance, {{"time_ns", now_ns}, {"requests", names}}); !written)
                    return std::unexpected(written.error());
            }

            // The first nonempty pull enters serving; idle polls after local drain remain observable outside it.
            if (control_observer_) control_observer_->input_read(input.identity, arrivals, in_flow, now_ns, input.poll_deadline_ns);
            reply(*input.call,
                  {
                      {     "kind",           "advance" },
                      {   "now_ns",              now_ns },
                      { "arrivals", wire_ordinals(arrivals) }
            });
            input.call.reset();
            input.return_ns.reset();
            input.poll_deadline_ns.reset();

            // Peers can publish midway through a PP round; keep that wake until the next declared wait consumes it.
            if (input.waiting) input.woken = false;
        }
    }
    return {};
}

// True when draining or shutdown released a peer and the controller should poll again.
Result<bool> NativeController::try_shutdown() {
    if (shutdown_ || !timeline_.done() || !running_calls_.empty() || !pending_reads_.empty()
        || std::ranges::any_of(inputs_, [](const auto & entry) { return entry.second.return_ns.has_value(); })
        || !std::ranges::all_of(completed_, [&](const auto & entry) { return entry.second.size() == requests_.size(); }))
        return false;

    if (idle_.size() != groups_.size()) {

        // Native peers can need another empty control turn before their final idle housekeeping.
        std::set<std::string> draining;
        for (const auto & [group, _] : groups_) {
            if (!idle_.contains(group)) draining.insert(instances_.at(group));
        }
        bool resumed = false;
        for (auto & [instance, input] : inputs_) {
            if (draining.contains(instance) && input.call) {
                input.woken = true;
                resumed = true;
            }
        }
        for (auto & [group, idle_call] : idle_) {
            if (idle_call && draining.contains(instances_.at(group))) {
                reply(*idle_call, nullptr);
                idle_call.reset();
                resumed = true;
            }
        }
        return resumed;
    }
    if (!cpu_.shutdown_ready() || !collectives_.exchanges.empty()) return false;

    // All native actors are suspended after serving cleanup, and no execution work can still release a caller.
    for (const auto & [group, _] : groups_) stopped_.insert(group);
    for (auto & [_, input] : inputs_) input.call.reset();
    idle_.clear();
    shutdown_ = true;
    return true;
}

Result<void> NativeController::receive_input(std::size_t identity, const std::string & name, const StructuredValue & message, std::int64_t now_ns) {
    const auto & instance = instances_.at(name);
    auto & input = inputs_.at(instance);
    if (auto * margins = timeline_.poll_margins()) {
        const auto first = input.delivery.next_round();
        const auto rounds = input.delivery.rounds();
        const auto unready = std::max(first, input.committed_ingress_rounds);
        std::string ready_key, next_key;
        std::array<PollCandidate, 2> candidates;
        std::size_t count = 0;
        if (first < unready) {
            ready_key = ingress_readiness(instance, input.ingress_ties[first]);
            candidates[count++] = {ready_key, rounds[first].time_ns, PollPosition{rounds[first].time_ns, 0}};
        }
        if (unready < rounds.size()) {
            next_key = ingress_readiness(instance, input.ingress_ties[unready]);
            candidates[count++] = {next_key, rounds[unready].time_ns, {}};
        }
        const auto skipped = rounds.size() - unready - (unready < rounds.size() ? 1 : 0);
        if (auto result = margins->poll(PollGate::input, PollMode::any, wire_ordinal(identity),
            {now_ns, timeline_.microstep()}, std::span(candidates).first(count), wire_ordinal(skipped)); !result)
            return std::unexpected(result.error());
    }
    input.call = identity;
    input.waiting = message.at("waiting").get<bool>();
    input.in_flow = message.at("in_flow").get<bool>();
    const auto & context = message.at("context");
    if (!context.is_object()) return invalid_value("native input read requires its entering logical context");
    auto * observed = times_.conditions();
    if (observed || control_observer_) {
        std::set<std::string> received;
        for (const auto request : input.delivery.delivered()) received.insert(requests_[request].id);

        // Only measured input matching needs to distinguish empty queues with different arrival histories.
        input.identity = { { "instance", instances_.at(name) }, { "context", context }, { "received", received } };
    }
    auto condition = observed ? observed->input(name, input.identity, input.in_flow)
        : Result<std::optional<TimeWindow>>(std::nullopt);
    if (!condition) return std::unexpected(condition.error());
    if (*condition) {
        input.return_ns = std::max(now_ns, (*condition)->begin_ns);
        if (*input.return_ns > (*condition)->end_ns) return invalid_value("native input entered after its supplied return window: " + input.identity.diagnostic_text());
    }
    else if (const auto & deadline = message.at("poll_deadline_ns"); !deadline.is_null()) {

        // An ordinary timed socket poll can wake early when a request or a peer becomes ready.
        input.poll_deadline_ns = deadline.get<std::int64_t>();
    }
    return {};
}

Result<void> NativeController::declare_notification(std::size_t identity, const std::string & name, const StructuredValue & message) {
    const auto & input = inputs_.at(instances_.at(name));
    const auto owner = message.at("request").get<std::int64_t>();
    if (owner < 0 || !input.delivery.delivered().contains(static_cast<std::size_t>(owner)))
        return invalid_value("notification owner was not delivered to this instance");
    const auto request = static_cast<std::size_t>(owner);
    if (std::ranges::all_of(completed_, [&](const auto & entry) { return entry.second.contains(request); }))
        return invalid_value("notification belongs to an already completed request");

    const auto key = ExecutionInputs::notification_identity(message.at("notification"));
    if (!key) return std::unexpected(key.error());
    const auto event = notification_event(*key, request);
    if (!event) return std::unexpected(event.error());
    auto & notice = notices_.at(*event);
    if (notice.call) return invalid_value("notification declared twice: " + key->diagnostic_text());
    std::set<std::size_t> prerequisites;
    for (const auto & dependency : message.at("after")) {
        const auto dependency_key = ExecutionInputs::notification_identity(dependency);
        if (!dependency_key) return std::unexpected(dependency_key.error());
        const auto prerequisite = notification_event(*dependency_key, request);
        if (!prerequisite) return std::unexpected(prerequisite.error());
        prerequisites.insert(*prerequisite);
    }
    notice.call = identity;
    notice.signals = message.at("signals").get<std::vector<std::string>>();
    notice.prerequisites.assign(prerequisites.begin(), prerequisites.end());
    pending_notices_.insert(*event);
    return {};
}

Result<std::optional<ServingAction>> NativeController::handle_message(AdmittedCall && call, std::int64_t now_ns) {
    auto & message = call.message;
    const auto identity = call.id;
    const auto & kind = message.at("kind").get<std::string>();
    const auto & name = call.group;
    const auto cpu = cpu_call(identity, name, message);
    if (!cpu) return std::unexpected(cpu.error());
    if (*cpu) return std::nullopt;
    if (kind == "input") {
        return receive_input(identity, name, message, now_ns).transform([] { return std::optional<ServingAction>{}; });
    }
    if (kind == "wake") {
        for (const auto & group : message.at("groups")) {
            const auto instance = instances_.find(group.get<std::string>());
            if (instance == instances_.end()) return invalid_value("wake targets an undeclared group", "/args/groups");
            inputs_.at(instance->second).woken = true;
        }
        reply(identity, nullptr);
        return std::nullopt;
    }
    auto & participant = groups_.at(name);
    if (kind == "completion_notice") {
        return declare_notification(identity, name, message).transform([] { return std::optional<ServingAction>{}; });
    }
    if (kind == "action_values") {
        const auto boundary = message.at("boundary").get_ordinal();
        const auto & values = message.at("values");

        const auto completed = timeline_.completed(boundary);
        if (!completed) return std::unexpected(completed.error());
        if (!control_observer_ || !*completed || !values.is_object() || values.empty())
            return invalid_value("value observation requires a completed boundary and nonempty object");
        control_observer_->observed_values(name, boundary, values, now_ns);
        reply(identity, nullptr);
        return std::nullopt;
    }
    if (kind == "read_result") {
        const auto read = read_boundary(name, message);
        if (!read) return std::unexpected(read.error());
        const auto boundary = *read;
        const auto & result = message.at("result");
        const auto & clocks = message.at("clocks");
        if (!clocks.is_array() || (!result.is_type<bool>() && !result.is_type<std::int64_t>()))
            return invalid_value("native read requires its scalar result and clock records");
        if (control_observer_) control_observer_->queried(name, boundary, result, clocks, now_ns);
        auto & pending = pending_reads_.at(name);
        if (pending.pd)
            if (auto tracked = track_pd_poll(name, pending); !tracked) return std::unexpected(tracked.error());
        pending.reply = identity;
        if (auto released = release_reads(); !released) return std::unexpected(released.error());
        return std::nullopt;
    }
    if (kind == "completed") {
        const auto read = read_boundary(name, message);
        if (!read) return std::unexpected(read.error());
        const auto boundary = *read;
        const auto signal = message.at("signal").get<std::string>();
        const auto producer = completion_event(signal);

        if (!producer) return invalid_value("native completion reference has no live producer: " + signal);
        const auto event = *producer;
        auto completed_result = timeline_.completed(event);
        if (!completed_result) return std::unexpected(completed_result.error());
        const bool completed = *std::move(completed_result);
        if (auto * margins = timeline_.poll_margins()) {
            auto committed_result = timeline_.readiness(event, PollGate::completed, signal);
            if (!committed_result) return std::unexpected(committed_result.error());
            const auto committed = *std::move(committed_result);
            const std::array candidate{PollCandidate{signal, {}, committed, true}};
            const auto & pending = pending_reads_.at(name);
            if (auto result = margins->poll(PollGate::completed, PollMode::all, wire_ordinal(pending.action),
                pending.sample, candidate); !result) return std::unexpected(result.error());
        }
        if (completed) {
            if (auto result = timeline_.observe(event, boundary); !result) return std::unexpected(result.error());
            if (auto observed = participant.dependencies.observe_completion(event, timeline_); !observed)
                return std::unexpected(observed.error());
        }
        else {
            auto producers = observed_.find(event);
            if (producers == observed_.end()) {
                auto lease_result = timeline_.acquire(event, LeaseOwnerKind::observation_producer, UINT64_MAX);
                if (!lease_result) return std::unexpected(lease_result.error());
                const auto lease = *std::move(lease_result);
                producers = observed_.emplace(event, Observers{lease, {}}).first;
            }
            producers->second.instances.insert(instances_.at(name));
        }
        if (control_observer_) control_observer_->completion_read(name, boundary, signal, event, completed, now_ns);

        reply(identity, completed);
        return std::nullopt;
    }
    if (kind == "observed_completion") {
        const auto read = read_boundary(name, message);
        if (!read) return std::unexpected(read.error());
        const auto boundary = *read;
        const auto event = message.at("event").get_ordinal();
        if (auto result = timeline_.observe(event, boundary); !result) return std::unexpected(result.error());
        if (auto observed = participant.dependencies.observe_completion(event, timeline_); !observed)
                return std::unexpected(observed.error());
        reply(identity, nullptr);
        return std::nullopt;
    }
    if (kind == "describe") {
        reply(identity, std::move(call.description));
        return std::nullopt;
    }
    if (kind == "stopped") {
        if (completed_.at(name).size() != requests_.size()) return invalid_value("native participant stopped with unfinished requests");
        stopped_.insert(name);
        reply(identity, nullptr);
        return std::nullopt;
    }
    if (kind == "idle") {
        const auto waiting = message.at("waiting").get<bool>();
        reach_idle(name, identity, waiting);
        if (!waiting) reply(identity, nullptr);
        return std::nullopt;
    }
    if (kind == "action") {
        // A new serving action ends this participant's previously reported idle interval.
        idle_.erase(name);
        ServingAction action{
            { name, next_action_++ },
            message.at("action").get<std::string>(),
            std::move(message.at("condition")), *std::move(call.parameters),
            std::move(message.at("work")),      std::move(message.at("outputs"))
        };
        if (action.name.empty() || !action.condition.is_object() || !action.work.is_object() || !action.outputs.is_array())
            return invalid_value("native action has an incomplete declaration");
        running_calls_.emplace(action.task, identity);
        return std::optional(std::move(action));
    }
    auto result = resource_call(call);
    if (!result) return std::unexpected(result.error());
    reply(identity, *std::move(result));
    return std::nullopt;
}

Result<StructuredValue> NativeController::resource_call(AdmittedCall & call) {
    const auto & group = call.group;
    auto & participant = groups_.at(group);
    const auto & message = call.message;
    if (message.at("kind") == "clock") return timeline_.now_ns();
    if (message.at("kind") == "collective" || message.at("kind") == "transport.wait_context") return StructuredValue{};
    if (message.at("kind") == "protocol") {
        if (control_observer_) control_observer_->native_protocol(group, message.at("record"), timeline_.now_ns());
        return StructuredValue{};
    }
    if (!call.resource) return invalid_value("operation is outside the current rank phase", "/op");
    auto & [result, changes] = *call.resource;
    participant.dependencies.invalidate(changes, timeline_);
    auto & input = inputs_.at(instances_.at(group));
    if (changes.capacity_increased) input.woken = true;
    if (observer_) {
        auto record = message;
        record["group"] = group;
        observer_->applied(group, record, result, changes, timeline_.now_ns());
    }
    return std::move(result);
}

Result<std::size_t> NativeController::read_boundary(const std::string & group, const StructuredValue & message) const {
    const auto found = pending_reads_.find(group);
    if (found == pending_reads_.end()) return invalid_value("rank has no pending read", "/args/boundary");
    const auto & read = found->second;
    if (message.at("boundary").get_ordinal() != read.boundary || timeline_.now_ns() != read.sample.ns)
        return invalid_value("nonblocking native read left its actual return boundary: " + group);
    return read.boundary;
}

std::optional<std::size_t> NativeController::completion_event(const std::string & signal) const {
    for (const auto & [_, owner] : groups_) {
        if (const auto lease = owner.dependencies.signal(signal)) {
            const auto event = timeline_.trace_id(*lease);
            if (event) return *event;
        }
    }
    return std::nullopt;
}

Result<void> NativeController::resolve_notifications() {
    for (auto pending = pending_notices_.begin(); pending != pending_notices_.end();) {
        auto & notice = notices_.at(*pending);
        std::set<std::size_t> prerequisites(notice.prerequisites.begin(), notice.prerequisites.end());
        bool submitted = true;
        for (const auto & signal : notice.signals) {
            const auto event = completion_event(signal);
            if (!event) {
                submitted = false;
                break;
            }
            prerequisites.insert(*event);
        }
        if (!submitted) {
            ++pending;
            continue;
        }

        // Bind when graph producers exist, before advancing time or waiting for the enclosing CPU return.
        notice.prerequisites.assign(prerequisites.begin(), prerequisites.end());
        if (auto * observed = times_.conditions()) {
            const auto timing = observed->notification(notice.identity);
            if (!timing) return std::unexpected(timing.error());
            if (auto result = timeline_.resolve(*pending, notice.prerequisites, Relation::Signal, *timing, std::nullopt); !result) return std::unexpected(result.error());
        } else {
            const StructuredValue work{{ "operation", notice.identity.at("name").get<std::string>() }};
            Parameters features{{ "dependencies", wire_ordinal(prerequisites.size()) }};
            auto ns_result = times_.external(notice.identity.at("group").get<std::string>(), work, WorkKind::Transfer, std::move(features));
            if (!ns_result) return std::unexpected(ns_result.error());
            const auto ns = *std::move(ns_result);
            if (auto result = timeline_.resolve(*pending, notice.prerequisites, Relation::Signal, std::nullopt, ns); !result) return std::unexpected(result.error());
        }
        notice.signals.clear();
        pending = pending_notices_.erase(pending);
    }
    return {};
}

Result<std::size_t> NativeController::notification_event(const StructuredValue & identity, std::size_t request) {
    if (!groups_.contains(identity.at("group").get<std::string>())) return invalid_value("notification refers to an unknown participant");
    const auto found = notification_ids_.find(identity);
    if (found != notification_ids_.end()) {
        if (notices_.at(found->second).request != request) return invalid_value("notification changes its request owner");
        return found->second;
    }

    // Receivers may declare their dependencies before the asynchronous producers have submitted work.
    auto event_result = timeline_.defer();
    if (!event_result) return std::unexpected(event_result.error());
    const auto event = *std::move(event_result);
    auto lease = timeline_.acquire(event, LeaseOwnerKind::unpaired_communication, event);
    if (!lease) return std::unexpected(lease.error());
    notification_ids_.emplace(identity, event);
    notices_.emplace(event, CompletionNotice{ identity, request, *lease, {timeline_.now_ns(), timeline_.microstep()}, {}, {}, {} });
    if (control_observer_) control_observer_->notification_declared(identity, event);
    return event;
}

Result<void> NativeController::release_notifications(std::size_t request) {

    // A sender may finish before its receivers register; retirement waits for every participant's native cleanup.
    if (!std::ranges::all_of(completed_, [&](const auto & entry) { return entry.second.contains(request); })) return {};
    for (auto found = notices_.begin(); found != notices_.end();) {
        if (found->second.request != request) { ++found; continue; }
        const auto done = timeline_.completed(found->first);
        if (!done) return std::unexpected(done.error());
        if (!*done) return invalid_value("native request completed with a pending notification");
        if (auto released = timeline_.release(found->second.lease); !released) return released;
        notification_ids_.erase(found->second.identity);
        found = notices_.erase(found);
    }
    return {};
}

Result<bool> NativeController::notify(std::size_t event) {
    if (auto notified = cpu_.notify(event); !notified) return std::unexpected(notified.error());
    const auto reads = release_reads();
    if (!reads) return std::unexpected(reads.error());
    auto cpu = release_cpu();
    if (!cpu) return std::unexpected(cpu.error());
    bool released = *cpu || *reads;

    const auto notification = notices_.find(event);
    if (notification != notices_.end() && notification->second.call) {
        const auto & notice = notification->second;
        if (control_observer_) control_observer_->notification_ready(notice.identity, event, notice.prerequisites, timeline_.now_ns());
        if (execution_inputs_) {
            auto recorded = execution_inputs_->notification({{"identity", notice.identity}, {"time_ns", timeline_.now_ns()}});
            if (!recorded) return std::unexpected(recorded.error());
        }
        reply(*notice.call, { { "event", wire_ordinal(event) } });
        released = true;
    }

    const auto observed = observed_.find(event);
    if (observed == observed_.end()) return released;

    // Completion wakes its actual observers, not every instance that happens to be polling.
    for (const auto & instance : observed->second.instances) inputs_.at(instance).woken = true;
    if (auto result = timeline_.release(observed->second.producer); !result) return std::unexpected(result.error());
    observed_.erase(observed);
    return true;
}

Result<bool> NativeController::release_reads() {
    bool released = false;
    for (auto read = pending_reads_.begin(); read != pending_reads_.end();) {
        const auto done = timeline_.completed(read->second.caller_returned);
        if (!done) return std::unexpected(done.error());
        if (!read->second.reply || !*done) {
            ++read;
            continue;
        }

        // Sampling and caller continuation are distinct; post-read work must finish before native decisions continue.
        reply(*read->second.reply, nullptr);
        if (auto result = timeline_.release(read->second.observation); !result) return std::unexpected(result.error());
        if (auto result = timeline_.release(read->second.caller); !result) return std::unexpected(result.error());
        read = pending_reads_.erase(read);
        released = true;
    }
    return released;
}

Result<void> NativeController::finish(const ServingAction & action, std::size_t returned_event, std::size_t caller_returned_event, std::int64_t completed_ns,
                              const std::map<std::string, StorageBinding> & values) {
    const auto call = running_calls_.at(action.task);
    auto & completed = completed_.at(action.task.group);
    auto & input = inputs_.at(instances_.at(action.task.group));
    for (const auto & output : action.outputs) {
        auto request_result = JsonCursor(output, "/outputs").read<std::size_t>("request");
        if (!request_result) return std::unexpected(request_result.error());
        const auto request = *std::move(request_result);
        if (!input.delivery.delivered().contains(request))
            return invalid_value("native action published an undelivered request");

        // Publishing a final token can precede native resource cleanup and the result call's return.
        if (!output.at("emits_output").get<bool>() && output.at("finished").get<bool>()) {
            if (!completed.insert(request).second) return invalid_value("native action completed a request twice");
            input.woken = true;
            if (auto released = release_notifications(request); !released) return std::unexpected(released.error());
        }
    }

    // Native results belong to this actual return, not to the source template's observed effects.
    if (control_observer_)
        control_observer_->observed_values(action.task.group, returned_event, {{ "outputs", action.outputs }}, completed_ns);

    auto bindings = StructuredValue::object();
    for (const auto & [name, value] : values)
        bindings[name] = {
            { "identity", value.identity },
            {  "version",  value.version }
        };

    // Identity is available at CPU return; actual data readiness remains in the execution graph.
    StructuredValue returned{ { "completed_ns", completed_ns }, { "values", std::move(bindings) } };
    if (action.name == "query") {
        auto observation_result = timeline_.acquire(returned_event, LeaseOwnerKind::unconsumed_observation, returned_event);
        if (!observation_result) return std::unexpected(observation_result.error());
        const auto observation = *std::move(observation_result);
        auto caller_result = timeline_.acquire(caller_returned_event, LeaseOwnerKind::caller_return, UINT64_MAX);
        if (!caller_result) return std::unexpected(caller_result.error());
        const auto caller = *std::move(caller_result);
        PendingRead pending{returned_event, {completed_ns, timeline_.microstep()}, caller_returned_event, {},
            observation, caller, action.task.sequence};
        if (timeline_.poll_margins()) {
            const auto * type = action.condition.find("query");
            const auto * transition = action.work.find("pd_transition");
            if (type && *type == StructuredValue("transport") && transition) {
                const auto & id = action.work.at("context").at("request").at("id").get<std::string>();
                pending.pd.emplace(PdRead{id, transition->get<std::string>()});
            }
        }
        query_admissions_.erase(action.task.group);
        pending_reads_.emplace(action.task.group, std::move(pending));
        returned["read_boundary"] = wire_ordinal(returned_event);
    }
    if (control_observer_) returned["observation"] = wire_ordinal(returned_event);
    reply(call, std::move(returned));
    running_calls_.erase(action.task);
    return {};
}

Result<void> NativeController::track_pd_poll(const std::string & group, const PendingRead & read) {
    auto * margins = timeline_.poll_margins();
    if (!margins) return {};
    std::vector<std::pair<std::size_t, std::string>> ready;
    for (const auto & [event, notice] : notices_) {
        const auto & identity = notice.identity;
        if (notice.registered_at <= read.sample && requests_[notice.request].id == read.pd->request && identity.at("group") == group &&
            identity.at("name") == read.pd->transition)
            ready.emplace_back(event, read.pd->transition + "/" + group + "/" + read.pd->request + "/" + std::to_string(event));
    }
    std::vector<PollCandidate> candidates;
    candidates.reserve(ready.size());
    for (const auto & [event, key] : ready) {
        auto committed_result = timeline_.readiness(event, PollGate::pd_ready, key);
        if (!committed_result) return std::unexpected(committed_result.error());
        auto committed = *std::move(committed_result);
        candidates.push_back({key, {}, committed, true});
    }
    if (auto result = margins->poll(PollGate::pd_ready, PollMode::any, wire_ordinal(read.action), read.sample, candidates); !result) return std::unexpected(result.error());
    return {};
}

std::optional<std::int64_t> NativeController::next_wakeup_ns(std::int64_t now_ns) const {
    std::optional<std::int64_t> next;
    for (const auto & [_, input] : inputs_) {

        // Arrivals and measured read returns wake control independently; elapsed boundaries cannot stall the clock.
        for (const auto boundary : { input.delivery.next_ns(), input.return_ns, input.poll_deadline_ns }) {
            if (boundary && *boundary > now_ns && (!next || *boundary < *next)) next = boundary;
        }
    }
    return next;
}

Result<std::vector<ServingAction>> NativeController::frontier(std::size_t limit) const {
    std::vector<ServingAction> actions;
    std::set<std::string> parked;
    auto sequence = next_action_;
    for (const auto & frame : calls_) {
        if (actions.size() == limit) break;
        const auto & message = frame.message;
        if (message.at("kind") != "action") {
            parked.insert(frame.group);
            continue;
        }
        const auto ordinal = sequence++;
        if (parked.contains(frame.group) || pending_reads_.contains(frame.group)) continue;
        actions.push_back({{frame.group, ordinal}, message.at("action").get<std::string>(),
            message.at("condition"), *frame.parameters, message.at("work"), message.at("outputs")});
    }
    return actions;
}

bool NativeController::done() const {
    return stopped_.size() == groups_.size() && running_calls_.empty() && pending_reads_.empty() &&
        query_admissions_.empty() && cpu_.shutdown_ready() && collectives_.exchanges.empty();
}
std::size_t NativeController::free_pages() const {
    std::size_t pages = 0;
    for (const auto & [name, group] : groups_) pages += group.resources.free_pages();
    return pages;
}
std::size_t NativeController::request_count() const { return requests_.size(); }
std::size_t NativeController::completed_request_count() const {
    return static_cast<std::size_t>(std::ranges::count_if(std::views::iota(0uz, requests_.size()), [&](auto request) {
        return std::ranges::all_of(completed_, [&](const auto & entry) { return entry.second.contains(request); });
    }));
}
const Request & NativeController::request(std::size_t identity) const { return requests_.at(identity); }
StructuredValue NativeController::cpu_summary() const { return cpu_.summary(); }

} // namespace prologue
