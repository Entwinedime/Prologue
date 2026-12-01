#include "adapters/sglang/contract.hpp"

#include <algorithm>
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

using Json = StructuredValue;
using Names = std::set<std::string, std::less<>>;

std::unexpected<Diagnostic> invalid(std::string pointer, std::string detail, ErrorCode code = ErrorCode::invalid_value) {
    return std::unexpected(Diagnostic{code, std::move(pointer), std::move(detail)});
}

Result<void> fields(const Json & row, std::initializer_list<std::string_view> keys, std::string_view at) {
    const auto * object = std::get_if<Json::SortedObject>(&row.value);
    if (!object) return invalid(std::string(at), "expected an object");
    for (const auto & [key, _] : *object)
        if (std::ranges::find(keys, key) == keys.end()) return invalid(append_json_pointer(at, key), "unknown field");
    for (const auto key : keys)
        if (!object->contains(key)) return invalid(append_json_pointer(at, key), "missing required field");
    return {};
}

Result<std::string> identifier(const Json & value, std::string pointer) {
    const auto * name = std::get_if<std::string>(&value.value);
    if (!name || name->empty()) return invalid(std::move(pointer), "expected a nonempty identifier");
    return *name;
}

Result<std::string> token(const Json & value, std::initializer_list<std::string_view> options, std::string pointer) {
    const auto * name = std::get_if<std::string>(&value.value);
    if (!name || std::ranges::find(options, *name) == options.end())
        return invalid(std::move(pointer), "unknown declaration token");
    return *name;
}

template<class Visit>
Result<void> rows(const Json & source, std::string_view at, std::initializer_list<std::string_view> keys, Visit visit) {
    const auto * array = std::get_if<Json::Array>(&source.value);
    if (!array) return invalid(std::string(at), "expected an array of declarations");
    for (std::size_t i = 0; i < array->size(); ++i) {
        const auto pointer = append_json_pointer(at, std::to_string(i));
        if (auto shape = fields((*array)[i], keys, pointer); !shape) return shape;
        if (auto valid = visit((*array)[i], pointer); !valid) return valid;
    }
    return {};
}

struct Contract {
    Json document;
    Names actions;
    std::map<std::string, PayloadRule, std::less<>> collectives;
    std::string raw_sha256{};
    std::string shared_digest{};
    Json identity{};
};

Result<Contract> load_contract(std::string_view bytes) {
    auto parsed = JsonDocument::parse(bytes);
    if (!parsed) return std::unexpected(parsed.error());
    Contract result{root_view(*parsed), {}, {}};
    const auto & doc = result.document;
    if (auto known = fields(doc, {"framework", "schema_version", "framework_protocol_version", "action_kinds",
            "control_ports", "signals", "resource_calls", "collective_payload_consistency", "ipc"}, ""); !known)
        return std::unexpected(known.error());
    if (doc.at("framework") != Json("sglang")) return invalid("/sglang_contract", "expected a SGLang declaration");
    if (doc.at("schema_version") != Json(2) || doc.at("framework_protocol_version") != Json(2))
        return invalid("/sglang_contract", "unsupported SGLang contract version", ErrorCode::unsupported_version);

    auto checked = rows(doc.at("action_kinds"), "/action_kinds", {"id", "role"},
        [&](const Json & row, const std::string & at) -> Result<void> {
            const auto id = identifier(row.at("id"), "/action_kinds/id");
            if (!id) return std::unexpected(id.error());
            if (!result.actions.insert(*id).second)
                return invalid(at, "duplicate structural action", ErrorCode::conflict);
            return token(row.at("role"), {"scheduler", "worker", "resource", "communication"}, at + "/role")
                .and_then([](const auto &) -> Result<void> { return {}; });
        });
    if (!checked) return std::unexpected(checked.error());

    using Port = std::pair<std::string, std::string>;
    const std::map<std::string, std::string> payloads{{"control", "unit"}, {"data", "tensor"},
        {"metadata", "metadata"}, {"state", "state_ref"}, {"signal", "signal_ref"}};
    std::map<Port, std::string> ports;
    checked = rows(doc.at("control_ports"), "/control_ports", {"direction", "use", "payload", "id"},
        [&](const Json & row, const std::string & at) -> Result<void> {
            const auto direction = token(row.at("direction"), {"input", "output"}, "/control_ports/direction");
            if (!direction) return std::unexpected(direction.error());
            const auto use = token(row.at("use"), {"control", "data", "metadata", "signal", "state"}, "/control_ports/use");
            if (!use) return std::unexpected(use.error());
            if (row.at("payload") != Json(payloads.at(*use)))
                return invalid("/control_ports/payload", "payload differs from port use");
            const auto id = identifier(row.at("id"), "/control_ports/id");
            if (!id) return std::unexpected(id.error());
            if (!ports.emplace(Port{*id, *direction}, *use).second)
                return invalid(at, "duplicate named port", ErrorCode::conflict);
            return {};
        });
    if (!checked) return std::unexpected(checked.error());

    Names signals;
    checked = rows(doc.at("signals"), "/signals", {"id", "gate", "port_id"},
        [&](const Json & row, const std::string & at) -> Result<void> {
            const auto id = identifier(row.at("id"), at + "/id");
            if (!id) return std::unexpected(id.error());
            if (!signals.insert(*id).second) return invalid(at, "duplicate signal", ErrorCode::conflict);
            const auto gate = token(row.at("gate"), {"input", "completed", "pd_ready"}, "/signals/gate");
            if (!gate) return std::unexpected(gate.error());
            const auto port_id = identifier(row.at("port_id"), "/signals/port_id");
            if (!port_id) return std::unexpected(port_id.error());
            const auto port = ports.find({*port_id, *gate == "input" ? "input" : "output"});
            if (port == ports.end() || port->second != "signal")
                return invalid("/signals/port_id", "signal requires a matching port", ErrorCode::invalid_reference);
            return {};
        });
    if (!checked) return std::unexpected(checked.error());

    std::set<std::tuple<std::string, std::optional<std::string>, std::string>> resources;
    checked = rows(doc.at("resource_calls"), "/resource_calls", {"resource_kind", "operation", "op"},
        [&](const Json & row, const std::string & at) -> Result<void> {
            const auto kind = token(row.at("resource_kind"), {"slots", "pages", "evictable_tokens",
                "protected_tokens", "prefix", "worker"}, "/resource_calls/resource_kind");
            if (!kind) return std::unexpected(kind.error());
            std::optional<std::string> operation;
            if (!row.at("operation").is_null()) {
                auto id = identifier(row.at("operation"), "/resource_calls/operation");
                if (!id) return std::unexpected(id.error());
                operation = *std::move(id);
            }
            const auto op = identifier(row.at("op"), "/resource_calls/op");
            if (!op) return std::unexpected(op.error());
            if (!resources.emplace(*op, std::move(operation), *kind).second)
                return invalid(at, "duplicate resource call", ErrorCode::conflict);
            return {};
        });
    if (!checked) return std::unexpected(checked.error());

    const std::map<std::string, PayloadRule> rules{{"uniform", PayloadRule::uniform}, {"split", PayloadRule::split},
                                                  {"expert", PayloadRule::expert}, {"p2p", PayloadRule::p2p}};
    const auto operands = [&](const Json & source, const std::string & pointer) -> Result<void> {
        std::set<Port> used;
        bool input = false, output = false;
        auto known = rows(source, pointer, {"id", "direction"}, [&](const Json & row, const std::string & at) -> Result<void> {
            const auto id = identifier(row.at("id"), at + "/id");
            if (!id) return std::unexpected(id.error());
            const auto direction = identifier(row.at("direction"), at + "/direction");
            if (!direction) return std::unexpected(direction.error());
            Port key{*id, *direction};
            const auto port = ports.find(key);
            if (port == ports.end() || (port->second != "data" && port->second != "metadata"))
                return invalid(at, "unknown collective operand", ErrorCode::invalid_reference);
            if (!used.insert(key).second) return invalid(at, "duplicate operand", ErrorCode::conflict);
            input |= *direction == "input";
            output |= *direction == "output";
            return {};
        });
        if (!known) return known;
        if (!input || !output) return invalid(pointer, "missing operand direction", ErrorCode::invalid_reference);
        return {};
    };
    checked = rows(doc.at("collective_payload_consistency"), "/collective_payload_consistency", {"operation", "rule", "ports"},
        [&](const Json & row, const std::string & at) -> Result<void> {
            const auto operation = identifier(row.at("operation"), at + "/operation");
            if (!operation) return std::unexpected(operation.error());
            const auto rule = token(row.at("rule"), {"uniform", "split", "expert", "p2p"}, at + "/rule");
            if (!rule) return std::unexpected(rule.error());
            if ((*operation == "transfer") != (*rule == "p2p")) return invalid(at + "/rule", "invalid payload rule");
            if (!result.collectives.emplace(*operation, rules.at(*rule)).second)
                return invalid(at, "duplicate collective operation", ErrorCode::conflict);
            return operands(row.at("ports"), at + "/ports");
        });
    if (!checked) return std::unexpected(checked.error());
    const std::map<std::string, PayloadRule, std::less<>> expected{
        {"all_gather", PayloadRule::uniform}, {"all_gather_into_tensor", PayloadRule::uniform},
        {"all_reduce", PayloadRule::uniform}, {"broadcast", PayloadRule::uniform},
        {"quant_all_reduce", PayloadRule::uniform}, {"reduce", PayloadRule::uniform},
        {"reduce_scatter", PayloadRule::uniform}, {"reduce_scatter_tensor", PayloadRule::uniform},
        {"all_to_all", PayloadRule::split}, {"all_to_all_single", PayloadRule::split}, {"all_to_all_v", PayloadRule::split},
        {"combine", PayloadRule::expert}, {"dispatch", PayloadRule::expert}, {"transfer", PayloadRule::p2p}};
    if (result.collectives != expected)
        return invalid("/collective_payload_consistency", "collective operations differ from the supported set");

    const auto & ipc = doc.at("ipc");
    if (auto shape = fields(ipc, {"management_opcodes", "worker_opcodes"}, "/ipc"); !shape)
        return std::unexpected(shape.error());
    const auto * management = std::get_if<Json::Array>(&ipc.at("management_opcodes").value);
    if (!management) return invalid("/ipc/management_opcodes", "expected an array");
    Names opcodes;
    for (std::size_t i = 0; i < management->size(); ++i) {
        const auto * op = std::get_if<std::string>(&(*management)[i].value);
        if (!op) return invalid(append_json_pointer("/ipc/management_opcodes", std::to_string(i)), "expected a string");
        opcodes.insert(*op);
    }
    if (management->size() != 4 || opcodes != Names{"hello", "run_job", "cancel_job", "shutdown"})
        return invalid("/ipc/management_opcodes", "management opcodes differ from the engine");
    std::set<Port> workers;
    checked = rows(ipc.at("worker_opcodes"), "/ipc/worker_opcodes", {"role", "op", "body_tag"},
        [&](const Json & row, const std::string & at) -> Result<void> {
            const auto role = token(row.at("role"), {"engine_to_broker", "broker_to_engine", "rank_call"}, at + "/role");
            if (!role) return std::unexpected(role.error());
            const auto op = identifier(row.at("op"), at + "/op");
            if (!op) return std::unexpected(op.error());
            if (row.at("body_tag") != Json(*role + "." + *op))
                return invalid(at + "/body_tag", "worker body type does not match its role");
            if (!workers.emplace(*role, *op).second) return invalid(at, "duplicate worker opcode", ErrorCode::conflict);
            return {};
        });
    if (!checked) return std::unexpected(checked.error());
    return result;
}

const Result<Contract> & loaded() {
    static const auto result = load_contract(contract_bytes()).and_then([](Contract parsed) -> Result<Contract> {
        const auto bytes = contract_bytes();
        auto raw = sha256(bytes);
        if (!raw) return std::unexpected(std::move(raw.error()));
        auto digest = content_id(DigestDomain::shared, parsed.document);
        if (!digest) return std::unexpected(std::move(digest.error()));
        parsed.raw_sha256 = *std::move(raw);
        parsed.shared_digest = *std::move(digest);
        parsed.identity = {{"bytes", wire_ordinal(bytes.size())}, {"raw_sha256", parsed.raw_sha256},
                           {"shared_digest", parsed.shared_digest}};
        return parsed;
    });
    return result;
}

} // namespace

std::string_view contract_bytes() {
    return {reinterpret_cast<const char *>(embedded_contract), sizeof(embedded_contract)};
}

const StructuredValue & contract() {
    const auto & embedded = loaded();
    static const StructuredValue empty;
    return embedded ? embedded->document : empty;
}

Result<StructuredValue> validate_contract(std::string_view bytes) {
    return load_contract(bytes).transform([](Contract parsed) { return std::move(parsed.document); });
}

Result<void> require_action(std::string_view name) {
    const auto & declaration = loaded();
    if (!declaration) return std::unexpected(declaration.error());
    if (!declaration->actions.contains(name))
        return invalid("/action", "unknown SGLang structural action: " + std::string(name), ErrorCode::invalid_reference);
    return {};
}

Result<SelectionOutcome<TemplateLibrary>> read_library(const StructuredValue & document) {
    if (document.contains("schema_version")) {
        const auto & embedded = loaded();
        if (!embedded) return std::unexpected(embedded.error());
        const auto * digest = document.find("sglang_contract_digest");
        if (!digest || *digest != Json(embedded->shared_digest))
            return std::unexpected(Diagnostic{ErrorCode::unsupported_version, "/sglang_contract_digest", "template uses another SGLang contract"});
    }
    auto result = TemplateLibrary::read_result(document);
    if (!result) return result;
    const auto * library = std::get_if<TemplateLibrary>(&*result);
    if (!library) return result;
    for (const auto & entry : library->entries)
        if (auto action = require_action(entry.action); !action) return std::unexpected(std::move(action.error()));
    return result;
}

const StructuredValue & contract_identity() {
    const auto & embedded = loaded();
    static const StructuredValue empty;
    return embedded ? embedded->identity : empty;
}

std::optional<PayloadRule> payload_rule(std::string_view operation) {
    const auto & embedded = loaded();
    if (!embedded) return std::nullopt;
    const auto & operations = embedded->collectives;
    const auto found = operations.find(operation);
    return found == operations.end() ? std::nullopt : std::optional(found->second);
}

} // namespace prologue::sglang
