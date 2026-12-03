#include "core/templates/template_io.hpp"

#include <map>
#include <stdexcept>
#include <utility>

#include "core/contracts/json_io.hpp"
#include "core/graph/graph_io.hpp"
#include "core/templates/library.hpp"
#include "core/templates/selection.hpp"

namespace prologue {

using Json = nlohmann::json;

namespace {

Json key_document(const CanonicalJson & key) { return key.empty() ? Json::object() : parse_json(key.raw); }

ObservedArguments read_observed_arguments(Json source) {
    ObservedArguments point;
    if (const auto extents = source.find("member_extents"); extents != source.end()) {
        for (const auto & pair : extents->get_ref<const Json::array_t &>()) {
            point.member_extents.emplace_back(pair.at(0).get<std::size_t>(), pair.at(1).get<std::size_t>());
        }
        source.erase(extents);
    }
    point.parameters = read_parameters(source);
    return point;
}

Json template_document(const ObservedArguments & record) {
    Json result(record.parameters);
    if (!record.member_extents.empty()) result["member_extents"] = record.member_extents;
    return result;
}

Json template_document(const TemplateGuard & record) {
    return {
        { "branches", json_array(record.branches, [](const auto & rule) { return expression_json(rule); }) },
        { "extents", expression_json(record.extents) }
    };
}

TemplateGuard read_template_guard(const Json & source) {
    TemplateGuard result{ {}, read_expression(source.at("extents")) };
    for (const auto & rule : source.at("branches")) result.branches.push_back(read_expression(rule));
    return result;
}

StateBindings read_state_bindings(const Json & source) {
    StateBindings result;
    for (const auto & value : source.at("kv"))
        result.kv.push_back(
            { value.at("pool").get<std::string>(), static_cast<std::int64_t>(value.at("layer").get<std::size_t>()), value.at("slice").get<KvSlice>() });
    result.slots = source.at("slots").get<std::vector<std::string>>();
    return result;
}

Json template_document(const StateBindings & record) {
    Json result{
        {    "kv", Json::array() },
        { "slots",  record.slots }
    };
    for (const auto & value : record.kv)
        result["kv"].push_back({
            {  "pool",  value.pool },
            { "layer", value.layer },
            { "slice", value.slice }
        });
    return result;
}

TemplateReference read_reference(const Json & source) {
    const auto & child = source.at("child");
    return { source.at("event").get<std::size_t>(),
             child.is_null() ? std::nullopt : std::optional(child.get<std::size_t>()),
             source.at("imported").get<bool>() };
}

Json template_document(const TemplateReference & record) {
    return {
        {    "event",                                       record.event },
        {    "child", record.child ? Json(*record.child) : Json(nullptr) },
        { "imported",                                    record.imported }
    };
}

template <class Port, class Encode> Json port_document(const Port & port, Encode encode) {
    Json result{
        {      "name",                                       port.name },
        { "direction",                  direction_name(port.direction) },
        {       "use",                         port_use_name(port.use) },
        {  "relation",                    relation_name(port.relation) },
        {    "tensor", port.tensor ? graph_json(*port.tensor) : Json{} },
        {     "event",                              encode(port.event) }
    };
    if (port.rendezvous) result["rendezvous"] = encode(*port.rendezvous);
    if (port.wait)
        result["wait"] = {
            { "resource",      port.wait->resource },
            {    "begin", encode(port.wait->begin) }
        };
    return result;
}

const auto encode_reference = [](const TemplateReference & ref) { return template_document(ref); };
const auto encode_resource = [](const auto & resource) { return graph_json(resource); };

template <class Port, class ReadEvent> Port read_port(const Json & port, ReadEvent read_event) {
    using Event = decltype(read_event(port));
    Port result{ port.at("name").get<std::string>(),
                 direction_kind(port.at("direction").get_ref<const std::string &>()),
                 port_use(port.at("use").get_ref<const std::string &>()),
                 relation_kind(port.at("relation").get_ref<const std::string &>()),
                 read_event(port.at("event")),
                 std::nullopt,
                 {},
                 {} };
    if (!port.at("tensor").is_null()) result.tensor = read_tensor_rule(port.at("tensor"));
    if (port.contains("wait")) {
        const auto & wait = port.at("wait");
        result.wait = StreamWait<Event>{ wait.at("resource").get<std::size_t>(), read_event(wait.at("begin")) };
    }
    if (port.contains("rendezvous")) result.rendezvous = read_event(port.at("rendezvous"));
    return result;
}

TemplateInterface read_interface(const Json & source) {
    TemplateInterface result{ source.at("role").get<std::string>(),
                              source.at("implementation").get<std::string>(),
                              source.at("parameters").get<std::set<std::string>>(),
                              source.at("fixed").get<std::set<std::string>>(),
                              {},
                              source.at("imports").get<std::vector<std::size_t>>(),
                              source.at("exports").get<std::vector<std::size_t>>(),
                              source.at("boundaries").get<std::vector<std::size_t>>(),
                              {},
                              {} };
    for (const auto & resource : source.at("resources")) result.resources.push_back(read_resource_class(resource));
    for (const auto & port : source.at("ports"))
        result.ports.push_back(read_port<InterfacePort>(port, [](const auto & event) { return event.template get<std::size_t>(); }));
    for (const auto & relation : source.at("causality")) result.causality.emplace_back(relation.at(0).get<std::size_t>(), relation.at(1).get<std::size_t>());
    return result;
}

Json template_document(const TemplateInterface & record) {
    return {
        { "role", record.role },
        { "implementation", record.implementation },
        { "parameters", record.parameters },
        { "fixed", record.fixed },
        { "imports", record.imports },
        { "exports", record.exports },
        { "boundaries", record.boundaries },
        { "causality", record.causality },
        { "resources", json_array(record.resources, encode_resource) },
        { "ports", json_array(record.ports, [](const auto & port) { return port_document(port, std::identity{}); }) }
    };
}

} // namespace

TemplateDefinition read_template_definition(const Json & source) {
    TemplateDefinition result;
    result.role = source.at("role").get<std::string>();
    result.implementation = source.at("implementation").get<std::string>();
    result.parameters = source.at("parameters").get<std::set<std::string>>();
    result.fixed = source.at("fixed").get<std::set<std::string>>();
    result.events = source.at("events").get<std::vector<std::size_t>>();
    result.imports = source.at("imports").get<std::vector<std::size_t>>();
    for (const auto & endpoint : source.at("exports")) result.exports.push_back(read_reference(endpoint));
    for (const auto & access : source.at("slot_accesses"))
        result.slot_accesses.push_back({ access.at("field").get<std::string>(),
                                         state_access(access.at("access").get_ref<const std::string &>()),
                                         access.at("members").get<std::string>(),
                                         read_reference(access.at("start")),
                                         read_reference(access.at("finish")),
                                         access.value("publication", std::string{}) });
    for (const auto & access : source.at("kv_accesses"))
        result.kv_accesses.push_back({ state_access(access.at("access").get_ref<const std::string &>()),
                                       read_token_range_rule(access.at("rule")),
                                       read_reference(access.at("start")),
                                       read_reference(access.at("finish")) });
    for (const auto & resource : source.at("resources")) result.resources.push_back(read_resource_class(resource));

    for (const auto & piece : source.at("work"))
        result.work.push_back({ piece.at("resource").get<std::size_t>(),
                                work_kind(piece.at("kind").get_ref<const std::string &>()),
                                read_reference(piece.at("start")),
                                read_reference(piece.at("finish")),
                                read_tensor_copy(piece),
                                read_primitives(JsonValue(piece)) });
    for (const auto & edge : source.at("edges"))
        result.edges.push_back(
            { read_reference(edge.at("source")), read_reference(edge.at("target")), relation_kind(edge.at("kind").get_ref<const std::string &>()) });

    for (const auto & port : source.at("ports")) result.ports.push_back(read_port<TemplatePort>(port, read_reference));
    for (const auto & child : source.at("children")) {
        TemplateCall call{ read_interface(child.at("contract")), {}, {} };
        if (child.contains("row_call")) call.row = std::make_shared<RowCall>(child.at("row_call").get<RowCall>());
        const auto & arguments = child.at("arguments").get_ref<const Json::object_t &>();
        for (const auto & [name, expression] : arguments) call.arguments.emplace(name, read_expression(expression));
        for (const auto & imported : child.at("imports")) call.imports.push_back(read_reference(imported));
        result.children.push_back(std::move(call));
    }
    return result;
}

Json template_document(const TemplateDefinition & record) {
    Json result{
        { "role", record.role },
        { "implementation", record.implementation },
        { "parameters", record.parameters },
        { "fixed", record.fixed },
        { "events", record.events },
        { "imports", record.imports },
        { "exports", json_array(record.exports, encode_reference) },
        { "resources", json_array(record.resources, encode_resource) },
        { "work", Json::array() },
        { "edges", Json::array() },
        { "ports", json_array(record.ports, [](const auto & port) { return port_document(port, encode_reference); }) },
        { "children", Json::array() }
    };
    result["slot_accesses"] = Json::array();
    for (const auto & access : record.slot_accesses) {
        result["slot_accesses"].push_back({
            {   "field",                     access.field },
            {  "access", state_access_name(access.access) },
            { "members",                   access.members },
            {   "start",  template_document(access.start) },
            {  "finish", template_document(access.finish) }
        });

        if (!access.publication.empty()) result["slot_accesses"].back()["publication"] = access.publication;
    }
    result["kv_accesses"] = Json::array();
    for (const auto & access : record.kv_accesses)
        result["kv_accesses"].push_back({
            { "access", state_access_name(access.access) },
            {   "rule",          graph_json(access.rule) },
            {  "start",  template_document(access.start) },
            { "finish", template_document(access.finish) }
        });
    for (const auto & piece : record.work) {
        result["work"].push_back({
            { "resource",                  piece.resource },
            {     "kind",           work_name(piece.kind) },
            {    "start",  template_document(piece.start) },
            {   "finish", template_document(piece.finish) }
        });

        if (piece.copy) result["work"].back()["copy"] = graph_json(*piece.copy);
        if (!piece.primitives.empty()) result["work"].back()["primitives"] = graph_json(piece.primitives);
    }
    for (const auto & edge : record.edges)
        result["edges"].push_back({
            { "source", template_document(edge.source) },
            { "target", template_document(edge.target) },
            {   "kind",       relation_name(edge.kind) }
        });

    for (const auto & child : record.children) {
        Json arguments = Json::object();
        for (const auto & [name, expression] : child.arguments) arguments[name] = expression_json(expression);
        result["children"].push_back({
            { "contract", template_document(child.contract) },
            { "arguments", std::move(arguments) },
            { "imports", json_array(child.imports, encode_reference) }
        });
        if (child.row) result["children"].back()["row_call"] = *child.row;
    }
    return result;
}

namespace {

template <class Binding> Json tensor_document(const Binding & binding, Json writer) {
    return {
        {    "value",     binding.value },
        {  "storage",   binding.storage },
        {  "version",   binding.version },
        { "external",  binding.external },
        {   "buffer",    binding.buffer },
        {   "writer", std::move(writer) }
    };
}

TemplateFrame read_frame(const Json & source, const std::map<std::size_t, std::size_t> & definitions, const Json & entry, const Json & domain) {
    TemplateFrame result;
    const auto id = source.at("definition").get<std::size_t>();
    const auto found = definitions.find(id);
    if (found == definitions.end())
        throw TemplateGap({
            {     "status",         "missing_definition" },
            {     "action",           entry.at("action") },
            {       "call", entry.at("frame").at("site") },
            {       "site",            source.at("site") },
            { "definition",                           id },
            {     "domain",                       domain }
        });

    result.definition = found->second;
    result.guard = read_template_guard(source.at("guard"));
    if (source.contains("communication")) result.communication = read_communication_group(source.at("communication"));
    result.site = source.at("site").get<std::string>();
    result.bindings = read_scope_bindings(source.at("bindings"));
    result.constants = read_parameters(source.at("constants"));
    result.resources = source.at("resources").get<std::vector<std::size_t>>();
    if (const auto owned = source.find("allocations"); owned != source.end()) result.allocations = owned->get<std::set<std::string>>();
    result.state = read_state_bindings(source.at("state"));

    if (!source.at("state_input").is_null()) result.state_input = source.at("state_input").get<std::string>();
    for (const auto & tensor : source.at("tensors")) {
        if (tensor.is_null()) result.tensors.push_back(std::nullopt);
        else {
            const auto version = tensor.at("version").get<std::size_t>();
            result.tensors.push_back(TensorBinding{ tensor.at("value").get<std::string>(),
                                                    tensor.at("storage").get<std::string>(),
                                                    static_cast<std::int64_t>(version),
                                                    tensor.at("external").get<bool>(),
                                                    std::nullopt,
                                                    tensor.at("buffer").get<std::string>() });
            if (!tensor.at("writer").is_null()) result.tensors.back()->writer = tensor.at("writer").get<std::vector<std::size_t>>();
        }
    }
    for (const auto & child : source.at("children")) result.children.push_back(read_frame(child, definitions, entry, domain));
    return result;
}
} // namespace

Json template_document(const TemplateFrame & record) {
    Json result{
        {  "definition",                                              record.definition },
        {       "guard",                                template_document(record.guard) },
        {        "site",                                                    record.site },
        {    "bindings",                                   graph_json(*record.bindings) },
        {   "constants",                                               record.constants },
        {   "resources",                                               record.resources },
        {     "tensors",                                                  Json::array() },
        {       "state",                                template_document(record.state) },
        { "state_input", record.state_input ? Json(*record.state_input) : Json(nullptr) }
    };
    for (const auto & tensor : record.tensors)
        result["tensors"].push_back(tensor ? tensor_document(*tensor, tensor->writer ? Json(*tensor->writer) : Json{}) : Json{});
    if (!record.allocations.empty()) result["allocations"] = record.allocations;
    if (record.communication) result["communication"] = graph_json(*record.communication);
    result["children"] = Json::array();
    for (const auto & child : record.children) result["children"].push_back(template_document(child));
    return result;
}

namespace {

LocalContract read_local_contract(const Json & source) {
    LocalContract result{ read_interface(source.at("interface")), canonical_json(source.at("bindings")), read_parameters(source.at("constants")), {}, {} };
    using Writer = LocalContract::Writer;
    for (const auto & tensor : source.at("tensors")) {
        if (tensor.is_null()) {
            result.tensors.push_back(std::nullopt);
            continue;
        }
        const auto & writer = tensor.at("writer").get_ref<const std::string &>();
        if (writer != "absent" && writer != "local" && writer != "outside") throw std::invalid_argument("invalid local writer");
        result.tensors.push_back(LocalContract::Tensor{ tensor.at("value").get<std::size_t>(),
                                                        tensor.at("storage").get<std::size_t>(),
                                                        read_nonnegative_integer(tensor.at("version"), "version"),
                                                        tensor.at("external").get<bool>(),
                                                        writer == "absent"  ? Writer::Absent
                                                        : writer == "local" ? Writer::Local
                                                                            : Writer::Outside,
                                                        tensor.at("buffer").get<std::string>(),
                                                        tensor.value("allocates", false) });
    }

    const auto & communication = source.at("communication");
    if (!communication.is_null()) {
        auto & value = result.communication.emplace(communication.at("operation").get<std::string>(),
                                                    communication.at("size").get<std::size_t>(),
                                                    std::nullopt,
                                                    std::vector<PayloadAgreement>{});
        if (communication.contains("required")) value.required = communication.at("required").get<std::vector<std::int64_t>>();
        if (communication.contains("agreements")) value.agreements = communication.at("agreements").get<std::vector<PayloadAgreement>>();
    }
    return result;
}

Json template_document(const LocalContract & contract) {
    auto tensors = Json::array();
    constexpr std::array writers{ "absent", "local", "outside" };
    for (const auto & tensor : contract.tensors) {
        if (!tensor) tensors.push_back(nullptr);
        else {
            tensors.push_back(tensor_document(*tensor, writers[static_cast<std::size_t>(tensor->writer)]));
            if (tensor->allocates) tensors.back()["allocates"] = true;
        }
    }
    auto communication = Json();
    if (contract.communication) {
        const auto & group = *contract.communication;
        communication = {
            { "operation", group.operation },
            {      "size",      group.size }
        };

        if (group.required) communication["required"] = *group.required;
        if (!group.agreements.empty()) communication["agreements"] = group.agreements;
    }
    return {
        {     "interface", template_document(contract.interface) },
        {      "bindings",       key_document(contract.bindings) },
        {     "constants",                    contract.constants },
        {       "tensors",                    std::move(tensors) },
        { "communication",              std::move(communication) }
    };
}

} // namespace

TemplateLibrary read_template_library(JsonValue source, const Json * published_header, const DefinitionLoader & load_definition) {
    TemplateLibrary result;
    const auto header = published_header ? JsonValue(*published_header) : source;
    result.domain = canonical_json(header.at("domain").materialize());
    result.local_domain = canonical_json(header.at("local_domain").materialize());
    for (const auto & resource : header.at("resources").array()) result.resources.push_back(read_resource(resource.materialize()));

    std::map<std::size_t, std::size_t> definitions;
    for (const auto & definition : source.at("definitions").array()) {
        const auto position = result.definitions.size();
        const auto id = published_header ? static_cast<std::size_t>(definition.at("id").integer()) : position;
        definitions.emplace(id, position);
        const auto value = definition.materialize();
        result.definitions.push_back(load_definition ? load_definition(value) : TemplateDefinition::freeze(read_template_definition(value)));
    }

    for (const auto record : source.at("entries").array()) {
        const auto entry = record.materialize({ "observations" });
        TemplateEntry value{ entry.at("action").get<std::string>(),
                             canonical_json(entry.at("condition")),
                             read_frame(entry.at("frame"), definitions, entry, key_document(result.domain)),
                             {} };
        for (const auto & observation : record.at("observations").array()) value.observations.insert(read_observed_arguments(observation.materialize()));
        result.entries.push_back(std::move(value));
    }
    for (const auto & local : source.at("implementations").array()) {
        const auto id = static_cast<std::size_t>(local.at("definition").integer());
        const auto found = definitions.find(id);
        if (found == definitions.end())
            throw TemplateGap({
                {     "status",               "missing_definition" },
                {   "contract", local.at("contract").materialize() },
                { "definition",                                 id },
                {     "domain",        key_document(result.domain) }
            });
        result.implementations.push_back(
            { read_local_contract(local.at("contract").materialize()), found->second, read_template_guard(local.at("guard").materialize()) });
    }
    return result;
}

Json template_document(const TemplateLibrary & record) {
    Json result{
        { "domain", key_document(record.domain) },
        { "local_domain", key_document(record.local_domain) },
        { "implementations", Json::array() },
        { "resources", json_array(record.resources, encode_resource) },
        { "definitions", Json::array() },
        { "entries", Json::array() }
    };

    // Definitions and their entry points retain their published ordinal order.
    for (const auto & definition : record.definitions) result["definitions"].push_back(template_document(*definition));
    for (const auto & local : record.implementations)
        result["implementations"].push_back({
            {   "contract", template_document(local.contract) },
            { "definition",                  local.definition },
            {      "guard",    template_document(local.guard) }
        });
    for (const auto & entry : record.entries) {
        auto observations = Json::array();
        for (const auto & point : entry.observations) observations.push_back(template_document(point));
        result["entries"].push_back({
            {       "action",                   entry.action },
            {    "condition",  key_document(entry.condition) },
            {        "frame", template_document(entry.frame) },
            { "observations",        std::move(observations) }
        });
    }
    return result;
}

TemplateGap::TemplateGap(Json details)
    : std::invalid_argument("template selection failed: " + details.dump()),
      details_(std::make_shared<const Json>(std::move(details))) {}

Json template_document(const TemplateGapInfo & gap) {
    constexpr std::array statuses{ "no_declared_candidates", "ambiguous_implementation", "unmatched_conditions" };
    Json result{
        {     "status", statuses[static_cast<std::size_t>(gap.status)] },
        {     "action",                                     gap.action },
        {  "condition",                    key_document(gap.condition) },
        { "parameters",                                 gap.parameters },
        {     "domain",                       key_document(gap.domain) }
    };
    if (gap.context) {
        const auto context = graph_json(*gap.context);
        for (const auto key : { "members", "context", "callers", "continuation", "preparation", "observation_context" }) {
            if (context.contains(key)) result[key] = context.at(key);
        }
    }
    for (const auto & [name, binding] : gap.state_inputs) result["state_inputs"][name] = template_document(binding);
    if (gap.site) result["site"] = *gap.site;
    if (gap.cut) {
        const auto & cut = *gap.cut;
        auto & value = result["cut"] = {
            { "path", cut.path }
        };

        if (cut.competing) value["cause"] = "competing_calls";
        else {
            value.update({
                {           "site",           cut.site },
                {           "role",           cut.role },
                { "implementation", cut.implementation },
                {     "parameters",     cut.parameters },
                {        "binding",        cut.binding },
                {        "callers",      Json::array() }
            });
            if (cut.interface) value["interface"] = template_document(*cut.interface);
            for (const auto & caller : cut.callers)
                value["callers"].push_back({
                    { "definition", caller.definition },
                    { "parameters", caller.parameters },
                    {    "binding",    caller.binding }
                });
            value["cause"] = "parameters";

            std::visit(Overloaded{
                           [](std::monostate) {},
                           [&](const ParameterBindError & error) {
                               std::visit(Overloaded{
                                              [&](const ParameterBindError::Fixed & fixed) {
                                                  value.update({
                                                      {    "fixed",     fixed.name },
                                                      { "expected", fixed.expected },
                                                      {   "actual",   fixed.actual }
                                                  });
                                              },
                                              [&](const ParameterBindError::Names & names) {
                                                  value.update({
                                                      {    "missing",    names.missing },
                                                      { "unexpected", names.unexpected }
                                                  });
                                              },
                                          },
                                          error.detail);
                           },

                           [&](const TemplateGapInfo::RowAdmission & row) {
                               value.update({
                                   { "row_call",      row.row },
                                   { "admitted", row.admitted }
                               });
                           },
                           [&](const TemplateGuard & guard) {
                               value.update({
                                   { "cause",                  "guard" },
                                   { "guard", template_document(guard) }
                               });
                           },
                           [&](const std::string & state) {
                               value.update({
                                   {       "cause", "state" },
                                   { "state_input",   state }
                               });
                           },
                       },
                       cut.detail);
        }
    }
    return result;
}

Json query_template(const TemplateSelection & selection, const Json & demand) {
    if (canonical_json(demand.at("domain")) != selection.library().domain) throw std::invalid_argument("query belongs to a different template domain");
    std::map<std::string, StateBindings> states;
    if (demand.contains("state_inputs")) {
        for (const auto & [name, state] : demand.at("state_inputs").items()) states.emplace(name, read_state_bindings(state));
    }
    ScopeWork work;
    work.raw_json = demand.dump();
    if (demand.contains("members")) {
        work.members.emplace();
        for (const auto & member : admitted_members(demand))
            work.members->push_back({ {},
                                      read_nonnegative_integer(member.at("context_tokens"), "context_tokens"),
                                      read_nonnegative_integer(member.at("new_tokens"), "new_tokens") });
    }

    const auto result = selection.query(demand.at("action").get_ref<const std::string &>(),
                                        canonical_json(demand.at("condition")),
                                        read_parameters(demand.at("parameters")),
                                        states,
                                        work);
    if (!result) return template_document(result.error());
    if (*result)
        return {
            {      "status",                           "covered" },
            { "observation",              (*result)->observation },
            {       "input", template_document((*result)->input) }
        };
    return {
        { "status", "covered" }
    };
}
} // namespace prologue
