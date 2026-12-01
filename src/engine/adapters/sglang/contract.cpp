#include "adapters/sglang/contract.hpp"

#include <initializer_list>
#include <map>
#include <optional>
#include <set>
#include <string>
#include <tuple>
#include <vector>
#include <utility>

#include "adapters/sglang/contract_bytes.hpp"
#include "core/contracts/sha256.hpp"
#include "core/templates/library.hpp"

namespace prologue::sglang {
namespace {

void fields(const StructuredValue & object, std::initializer_list<std::string_view> keys) {
    require_fields(object.members(), keys, "/sglang_contract");
    for (const auto key : keys) object.at(key);
}

std::string identifier(const StructuredValue & value, std::string_view pointer) {
    const auto * name = std::get_if<std::string>(&value.value);
    if (!name || name->empty())
        throw DiagnosticError({ErrorCode::invalid_value, std::string(pointer), "expected a nonempty identifier"});
    return *name;
}

void token(const StructuredValue & value, std::initializer_list<std::string_view> options, std::string_view pointer = "/sglang_contract") {
    if (!std::holds_alternative<std::string>(value.value))
        throw DiagnosticError({ErrorCode::invalid_value, std::string(pointer), "expected a string token"});
    const auto name = value.get<std::string>();
    for (const auto option : options) if (name == option) return;
    throw DiagnosticError({ErrorCode::invalid_value, std::string(pointer), "unknown token: " + name});
}

template<class Key>
void unique(std::set<Key> & existing, Key value) {
    if (!existing.insert(std::move(value)).second)
        throw DiagnosticError({ErrorCode::conflict, "/sglang_contract", "duplicate declaration"});
}

struct Contract {
    StructuredValue document;
    std::map<std::string, PayloadRule, std::less<>> collectives;
};

Contract load_contract(std::string_view bytes) {
    auto parsed = JsonDocument::parse(bytes);
    if (!parsed) throw DiagnosticError(parsed.error());
    Contract result{root_view(*parsed), {}};
    const auto & doc = result.document;
    fields(doc, {"schema_version", "framework", "framework_protocol_version", "action_kinds", "control_ports",
                 "signals", "resource_calls", "collective_payload_consistency", "ipc"});
    token(doc.at("framework"), {"sglang"});
    if (doc.at("schema_version") != StructuredValue(2) || doc.at("framework_protocol_version") != StructuredValue(2))
        throw DiagnosticError({ErrorCode::unsupported_version, "/sglang_contract", "unsupported SGLang contract version"});

    std::set<std::string> actions, signals;
    for (const auto & row : doc.at("action_kinds")) {
        fields(row, {"id", "role"});
        unique(actions, identifier(row.at("id"), "/action_kinds/id"));
        token(row.at("role"), {"scheduler", "worker", "resource", "communication"});
    }
    using Port = std::pair<std::string, std::string>;
    std::map<Port, std::string> ports;
    for (const auto & row : doc.at("control_ports")) {
        fields(row, {"id", "direction", "use", "payload"});
        token(row.at("direction"), {"input", "output"}, "/control_ports/direction");
        token(row.at("use"), {"control", "data", "metadata", "signal", "state"}, "/control_ports/use");
        const std::map<std::string, std::string> payloads{{"control", "unit"}, {"data", "tensor"},
            {"metadata", "metadata"}, {"state", "state_ref"}, {"signal", "signal_ref"}};
        if (row.at("payload") != StructuredValue(payloads.at(row.at("use").get<std::string>())))
            throw DiagnosticError({ErrorCode::invalid_value, "/control_ports/payload", "payload differs from port use"});
        Port port{identifier(row.at("id"), "/control_ports/id"), row.at("direction").get<std::string>()};
        if (!ports.emplace(std::move(port), row.at("use").get<std::string>()).second)
            throw DiagnosticError({ErrorCode::conflict, "/control_ports", "duplicate named port"});
    }
    for (const auto & row : doc.at("signals")) {
        fields(row, {"id", "port_id", "gate"});
        unique(signals, identifier(row.at("id"), "/signals/id"));
        token(row.at("gate"), {"input", "completed", "pd_ready"}, "/signals/gate");
        const auto gate = row.at("gate").get<std::string>();
        const auto port = ports.find({identifier(row.at("port_id"), "/signals/port_id"), gate == "input" ? "input" : "output"});
        if (port == ports.end() || port->second != "signal")
            throw DiagnosticError({ErrorCode::invalid_reference, "/signals/port_id", "signal requires a matching port"});
    }
    std::set<std::tuple<std::string, std::optional<std::string>, std::string>> resources;
    for (const auto & row : doc.at("resource_calls")) {
        fields(row, {"op", "operation", "resource_kind"});
        const auto & operation = row.at("operation");
        token(row.at("resource_kind"), {"slots", "pages", "evictable_tokens", "protected_tokens", "prefix", "worker"}, "/resource_calls/resource_kind");
        unique(resources, std::tuple(identifier(row.at("op"), "/resource_calls/op"),
                                     operation.is_null() ? std::nullopt : std::optional(identifier(operation, "/resource_calls/operation")),
                                     row.at("resource_kind").get<std::string>()));
    }
    const std::map<std::string, PayloadRule> rules{{"uniform", PayloadRule::uniform}, {"split", PayloadRule::split},
                                                  {"expert", PayloadRule::expert}, {"p2p", PayloadRule::p2p}};
    for (const auto & row : doc.at("collective_payload_consistency")) {
        fields(row, {"operation", "rule", "ports"});
        const auto operation = identifier(row.at("operation"), "/collective_payload_consistency/operation");
        const auto rule = rules.find(identifier(row.at("rule"), "/collective_payload_consistency/rule"));
        if (rule == rules.end() || (operation == "transfer") != (rule->second == PayloadRule::p2p))
            throw DiagnosticError({ErrorCode::invalid_value, "/collective_payload_consistency/rule", "invalid payload rule"});
        if (!result.collectives.emplace(operation, rule->second).second)
            throw DiagnosticError({ErrorCode::conflict, "/collective_payload_consistency", "duplicate operation"});
        std::set<Port> used;
        bool input = false, output = false;
        for (const auto & ref : row.at("ports")) {
            fields(ref, {"id", "direction"});
            Port key{identifier(ref.at("id"), "/collective_payload_consistency/ports/id"),
                     identifier(ref.at("direction"), "/collective_payload_consistency/ports/direction")};
            const auto port = ports.find(key);
            if (port == ports.end() || (port->second != "data" && port->second != "metadata"))
                throw DiagnosticError({ErrorCode::invalid_reference, "/collective_payload_consistency/ports", "unknown operand"});
            input |= key.second == "input";
            output |= key.second == "output";
            unique(used, std::move(key));
        }
        if (!input || !output)
            throw DiagnosticError({ErrorCode::invalid_reference, "/collective_payload_consistency/ports", "missing operand direction"});
    }
    const std::map<std::string, PayloadRule, std::less<>> expected{
        {"all_gather", PayloadRule::uniform}, {"all_gather_into_tensor", PayloadRule::uniform},
        {"all_reduce", PayloadRule::uniform}, {"broadcast", PayloadRule::uniform},
        {"quant_all_reduce", PayloadRule::uniform}, {"reduce", PayloadRule::uniform},
        {"reduce_scatter", PayloadRule::uniform}, {"reduce_scatter_tensor", PayloadRule::uniform},
        {"all_to_all", PayloadRule::split}, {"all_to_all_single", PayloadRule::split}, {"all_to_all_v", PayloadRule::split},
        {"combine", PayloadRule::expert}, {"dispatch", PayloadRule::expert}, {"transfer", PayloadRule::p2p}};
    if (result.collectives != expected)
        throw DiagnosticError({ErrorCode::invalid_value, "/collective_payload_consistency", "collective operations differ from the supported set"});
    const auto & ipc = doc.at("ipc");
    fields(ipc, {"management_opcodes", "worker_opcodes"});
    const auto management = ipc.at("management_opcodes").get<std::vector<std::string>>();
    const std::set<std::string> management_set(management.begin(), management.end());
    if (management.size() != 4 || management_set != std::set<std::string>{"hello", "run_job", "cancel_job", "shutdown"})
        throw DiagnosticError({ErrorCode::invalid_value, "/ipc/management_opcodes", "management opcodes differ from the engine"});
    std::set<Port> workers;
    for (const auto & row : ipc.at("worker_opcodes")) {
        fields(row, {"op", "role", "body_tag"});
        token(row.at("role"), {"engine_to_broker", "broker_to_engine", "rank_call"});
        const auto role = row.at("role").get<std::string>();
        const auto op = identifier(row.at("op"), "/ipc/worker_opcodes/op");
        if (row.at("body_tag").get<std::string>() != role + "." + op)
            throw DiagnosticError({ErrorCode::invalid_value, "/ipc/worker_opcodes", "worker body type does not match its role"});
        unique(workers, Port{role, op});
    }
    return result;
}

const Contract & loaded() {
    static const auto result = load_contract(contract_bytes());
    return result;
}

} // namespace

std::string_view contract_bytes() {
    return {reinterpret_cast<const char *>(embedded_contract), sizeof(embedded_contract)};
}

const StructuredValue & contract() {
    return loaded().document;
}

StructuredValue validate_contract(std::string_view bytes) {
    return load_contract(bytes).document;
}

void require_action(std::string_view name) {
    for (const auto & action : contract().at("action_kinds"))
        if (action.at("id") == StructuredValue(name)) return;
    throw DiagnosticError({ErrorCode::invalid_reference, "/action", "unknown SGLang structural action: " + std::string(name)});
}

TemplateLibrary read_library(const StructuredValue & document) {
    if (document.contains("schema_version")) {
        const auto * digest = document.find("sglang_contract_digest");
        if (!digest || *digest != contract_identity().at("shared_digest"))
            throw DiagnosticError({ErrorCode::unsupported_version, "/sglang_contract_digest", "template uses another SGLang contract"});
    }
    auto result = TemplateLibrary::read(document);
    for (const auto & entry : result.entries) require_action(entry.action);
    return result;
}

StructuredValue contract_identity() {
    return {{"bytes", contract_bytes().size()}, {"raw_sha256", sha256(contract_bytes())},
            {"shared_digest", content_id(DigestDomain::shared, contract()).value()}};
}

std::optional<PayloadRule> payload_rule(std::string_view operation) {
    const auto & operations = loaded().collectives;
    const auto found = operations.find(operation);
    return found == operations.end() ? std::nullopt : std::optional(found->second);
}

} // namespace prologue::sglang
