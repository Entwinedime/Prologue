#include "core/templates/template_io.hpp"
#include "core/contracts/json_io.hpp"
#include "core/graph/graph_io.hpp"
#include "core/templates/library.hpp"

#include <map>
#include <stdexcept>
#include <utility>

#include "core/templates/selection.hpp"

namespace prologue {

std::string definition_digest(const nlohmann::json & definition) { return sha256(definition.dump(-1, ' ', true)); }

namespace {

std::size_t index(const nlohmann::json & value) {
    if (!value.is_number_integer() || value.get<std::int64_t>() < 0) throw std::invalid_argument("template index must be a nonnegative integer");
    return value.get<std::size_t>();
}

std::vector<std::size_t> indices(const nlohmann::json & source) {
    std::vector<std::size_t> result;
    for (const auto & item : source.get_ref<const nlohmann::json::array_t &>()) result.push_back(index(item));
    return result;
}

CanonicalJson object_key(const nlohmann::json & source) {
    if (!source.is_object()) throw std::invalid_argument("template comparison key requires an object");
    return canonical_json(source);
}

nlohmann::json key_document(const CanonicalJson & key) { return key.empty() ? nlohmann::json::object() : parse_json(key.raw); }

} // namespace

ObservedArguments read_observed_arguments(nlohmann::json source) {
    ObservedArguments point;
    if (const auto extents = source.find("member_extents"); extents != source.end()) {
        for (const auto & pair : extents->get_ref<const nlohmann::json::array_t &>()) {
            if (!pair.is_array() || pair.size() != 2) throw std::invalid_argument("an observed member needs its context and new token counts");
            point.member_extents.emplace_back(index(pair[0]), index(pair[1]));
        }
        source.erase(extents);
    }
    point.parameters = read_parameters(source);
    return point;
}

nlohmann::json template_document(const ObservedArguments & record) {
    const auto & parameters = record.parameters;
    const auto & member_extents = record.member_extents;

    nlohmann::json result = parameters;
    if (result.contains("member_extents")) throw std::invalid_argument("member_extents belongs to the observation, outside its scalar parameters");
    if (!member_extents.empty()) result["member_extents"] = member_extents;
    return result;
}

nlohmann::json template_document(const TemplateGuard & record) {
    const auto & branches = record.branches;
    const auto & extents = record.extents;

    auto rules = nlohmann::json::array();
    for (const auto & rule : branches) rules.push_back(expression_json(rule));
    return {
        { "branches",         std::move(rules) },
        {  "extents", expression_json(extents) }
    };
}

TemplateGuard read_template_guard(const nlohmann::json & source) {
    TemplateGuard result{ {}, read_expression(source.at("extents")) };
    for (const auto & rule : source.at("branches").get_ref<const nlohmann::json::array_t &>()) result.branches.push_back(read_expression(rule));
    return result;
}

StateBindings read_state_bindings(const nlohmann::json & source) {
    StateBindings result;
    for (const auto & value : source.at("kv"))
        result.kv.push_back({ value.at("pool").get<std::string>(), static_cast<std::int64_t>(index(value.at("layer"))), read_kv_slice(value.at("slice")) });
    result.slots = source.at("slots").get<std::vector<std::string>>();
    return result;
}

nlohmann::json template_document(const StateBindings & record) {
    const auto & kv = record.kv;
    const auto & slots = record.slots;

    nlohmann::json result{
        {    "kv", nlohmann::json::array() },
        { "slots",                   slots }
    };
    for (const auto & value : kv)
        result["kv"].push_back({
            {  "pool",              value.pool },
            { "layer",             value.layer },
            { "slice", graph_json(value.slice) }
        });
    return result;
}

TemplateReference read_reference(const nlohmann::json & source) {
    const auto & child = source.at("child");
    return { index(source.at("event")), child.is_null() ? std::nullopt : std::optional(index(child)), source.at("imported").get<bool>() };
}

nlohmann::json template_document(const TemplateReference & record) {
    const auto & event = record.event;
    const auto & child = record.child;
    const auto & imported = record.imported;

    return {
        {    "event",                                                    event },
        {    "child", child ? nlohmann::json(*child) : nlohmann::json(nullptr) },
        { "imported",                                                 imported }
    };
}

nlohmann::json operand_document(const TemplatePort & record, const std::map<std::string, Expression> & arguments) {
    const auto & name = record.name;
    const auto & direction = record.direction;
    const auto & use = record.use;
    const auto & relation = record.relation;
    const auto & tensor = record.tensor;

    return {
        { "name", name },
        { "direction", direction_name(direction) },
        { "use", port_use_name(use) },
        { "relation", relation_name(relation) },
        { "tensor", tensor ? graph_json(*tensor, arguments) : nlohmann::json(nullptr) }
    };
}

nlohmann::json template_document(const TemplatePort & record) {
    const auto & event = record.event;
    const auto & wait = record.wait;
    const auto & rendezvous = record.rendezvous;

    auto result = operand_document(record, {});
    result["event"] = template_document(event);
    if (rendezvous) result["rendezvous"] = template_document(*rendezvous);
    if (wait)
        result["wait"] = {
            { "resource",                 wait->resource },
            {    "begin", template_document(wait->begin) }
        };
    return result;
}

TemplateInterface read_interface(const nlohmann::json & source) {
    TemplateInterface result{ source.at("role").get<std::string>(),
                              source.at("implementation").get<std::string>(),
                              source.at("parameters").get<std::set<std::string>>(),
                              source.at("fixed").get<std::set<std::string>>(),
                              {},
                              indices(source.at("imports")),
                              indices(source.at("exports")),
                              indices(source.at("boundaries")),
                              {},
                              {} };
    for (const auto & resource : source.at("resources").get_ref<const nlohmann::json::array_t &>()) result.resources.push_back(read_resource_class(resource));
    for (const auto & port : source.at("ports").get_ref<const nlohmann::json::array_t &>()) {
        InterfacePort boundary{ port.at("name").get<std::string>(),
                                direction_kind(port.at("direction").get<std::string>()),
                                port_use(port.at("use").get<std::string>()),
                                relation_kind(port.at("relation").get<std::string>()),
                                index(port.at("event")),
                                {},
                                {},
                                {} };
        if (!port.at("tensor").is_null()) boundary.tensor = read_tensor_rule(port.at("tensor"));
        if (port.contains("wait")) {
            const auto & wait = port.at("wait");
            boundary.wait = StreamWait<std::size_t>{ index(wait.at("resource")), index(wait.at("begin")) };
        }
        if (port.contains("rendezvous")) boundary.rendezvous = index(port.at("rendezvous"));
        result.ports.push_back(std::move(boundary));
    }
    for (const auto & relation : source.at("causality")) result.causality.emplace_back(index(relation.at(0)), index(relation.at(1)));
    return result;
}

nlohmann::json template_document(const TemplateInterface & record) {
    const auto & role = record.role;
    const auto & implementation = record.implementation;
    const auto & parameters = record.parameters;
    const auto & fixed = record.fixed;
    const auto & imports = record.imports;
    const auto & exports = record.exports;
    const auto & boundaries = record.boundaries;
    const auto & causality = record.causality;
    const auto & resources = record.resources;
    const auto & ports = record.ports;

    nlohmann::json result{
        {           "role",                    role },
        { "implementation",          implementation },
        {     "parameters",              parameters },
        {          "fixed",                   fixed },
        {        "imports",                 imports },
        {        "exports",                 exports },
        {     "boundaries",              boundaries },
        {          "ports", nlohmann::json::array() },
        {      "causality",               causality },
        {      "resources", nlohmann::json::array() }
    };
    for (const auto & port : ports) {
        auto boundary = operand_document(TemplatePort{ port.name, port.direction, port.use, port.relation, {}, port.tensor }, {});
        boundary["event"] = port.event;
        if (port.wait)
            boundary["wait"] = {
                { "resource", port.wait->resource },
                {    "begin",    port.wait->begin }
            };
        if (port.rendezvous) boundary["rendezvous"] = *port.rendezvous;
        result["ports"].push_back(std::move(boundary));
    }
    for (const auto & resource : resources) result["resources"].push_back(graph_json(resource));
    return result;
}

TemplateDefinition read_template_definition(const nlohmann::json & source) {
    TemplateDefinition result;
    result.role = source.at("role").get<std::string>();
    result.implementation = source.at("implementation").get<std::string>();
    result.parameters = source.at("parameters").get<std::set<std::string>>();
    result.fixed = source.at("fixed").get<std::set<std::string>>();
    result.events = indices(source.at("events"));
    result.imports = indices(source.at("imports"));
    for (const auto & endpoint : source.at("exports").get_ref<const nlohmann::json::array_t &>()) result.exports.push_back(read_reference(endpoint));
    for (const auto & access : source.at("slot_accesses"))
        result.slot_accesses.push_back({ access.at("field").get<std::string>(),
                                         state_access(access.at("access").get<std::string>()),
                                         access.at("members").get<std::string>(),
                                         read_reference(access.at("start")),
                                         read_reference(access.at("finish")),
                                         access.value("publication", std::string{}) });
    for (const auto & access : source.at("kv_accesses").get_ref<const nlohmann::json::array_t &>())
        result.kv_accesses.push_back({ state_access(access.at("access").get<std::string>()),
                                       read_token_range_rule(access.at("rule")),
                                       read_reference(access.at("start")),
                                       read_reference(access.at("finish")) });
    for (const auto & resource : source.at("resources").get_ref<const nlohmann::json::array_t &>()) result.resources.push_back(read_resource_class(resource));

    for (const auto & piece : source.at("work").get_ref<const nlohmann::json::array_t &>())
        result.work.push_back({ index(piece.at("resource")),
                                work_kind(piece.at("kind").get<std::string>()),
                                read_reference(piece.at("start")),
                                read_reference(piece.at("finish")),
                                read_tensor_copy(piece) });
    for (const auto & edge : source.at("edges").get_ref<const nlohmann::json::array_t &>())
        result.edges.push_back({ read_reference(edge.at("source")), read_reference(edge.at("target")), relation_kind(edge.at("kind").get<std::string>()) });

    for (const auto & port : source.at("ports").get_ref<const nlohmann::json::array_t &>()) {
        TemplatePort boundary{ port.at("name").get<std::string>(),
                               direction_kind(port.at("direction").get<std::string>()),
                               port_use(port.at("use").get<std::string>()),
                               relation_kind(port.at("relation").get<std::string>()),
                               read_reference(port.at("event")),
                               std::nullopt };
        if (port.contains("wait")) {
            const auto & wait = port.at("wait");
            boundary.wait = StreamWait<TemplateReference>{ index(wait.at("resource")), read_reference(wait.at("begin")) };
        }
        if (!port.at("tensor").is_null()) boundary.tensor = read_tensor_rule(port.at("tensor"));
        if (port.contains("rendezvous")) boundary.rendezvous = read_reference(port.at("rendezvous"));
        result.ports.push_back(std::move(boundary));
    }
    for (const auto & child : source.at("children").get_ref<const nlohmann::json::array_t &>()) {
        TemplateCall call{ read_interface(child.at("contract")), {}, {} };
        if (child.contains("row_call")) call.row = std::make_shared<RowCall>(read_row_call(child.at("row_call")));
        const auto & arguments = child.at("arguments").get_ref<const nlohmann::json::object_t &>();
        for (const auto & [name, expression] : arguments) call.arguments.emplace(name, read_expression(expression));
        for (const auto & imported : child.at("imports").get_ref<const nlohmann::json::array_t &>()) call.imports.push_back(read_reference(imported));
        result.children.push_back(std::move(call));
    }
    return result;
}

nlohmann::json template_document(const TemplateDefinition & record) {
    const auto & role = record.role;
    const auto & implementation = record.implementation;
    const auto & parameters = record.parameters;
    const auto & fixed = record.fixed;
    const auto & events = record.events;
    const auto & imports = record.imports;
    const auto & exports = record.exports;
    const auto & resources = record.resources;
    const auto & slot_accesses = record.slot_accesses;
    const auto & kv_accesses = record.kv_accesses;
    const auto & work = record.work;
    const auto & edges = record.edges;
    const auto & ports = record.ports;
    const auto & children = record.children;

    nlohmann::json result{
        {           "role",                    role },
        { "implementation",          implementation },
        {     "parameters",              parameters },
        {          "fixed",                   fixed },
        {         "events",                  events },
        {        "imports",                 imports },
        {        "exports", nlohmann::json::array() },
        {      "resources", nlohmann::json::array() },
        {           "work", nlohmann::json::array() },
        {          "edges", nlohmann::json::array() },
        {          "ports", nlohmann::json::array() },
        {       "children", nlohmann::json::array() }
    };
    result["slot_accesses"] = nlohmann::json::array();
    for (const auto & access : slot_accesses) {
        result["slot_accesses"].push_back({
            {   "field",                     access.field },
            {  "access", state_access_name(access.access) },
            { "members",                   access.members },
            {   "start",  template_document(access.start) },
            {  "finish", template_document(access.finish) }
        });

        if (!access.publication.empty()) result["slot_accesses"].back()["publication"] = access.publication;
    }
    result["kv_accesses"] = nlohmann::json::array();
    for (const auto & endpoint : exports) result["exports"].push_back(template_document(endpoint));
    for (const auto & access : kv_accesses)
        result["kv_accesses"].push_back({
            { "access", state_access_name(access.access) },
            {   "rule",          graph_json(access.rule) },
            {  "start",  template_document(access.start) },
            { "finish", template_document(access.finish) }
        });
    for (const auto & resource : resources) result["resources"].push_back(graph_json(resource));
    for (const auto & piece : work) {
        result["work"].push_back({
            { "resource",                  piece.resource },
            {     "kind",           work_name(piece.kind) },
            {    "start",  template_document(piece.start) },
            {   "finish", template_document(piece.finish) }
        });

        if (piece.copy) result["work"].back()["copy"] = graph_json(*piece.copy);
    }
    for (const auto & edge : edges)
        result["edges"].push_back({
            { "source", template_document(edge.source) },
            { "target", template_document(edge.target) },
            {   "kind",       relation_name(edge.kind) }
        });

    for (const auto & port : ports) result["ports"].push_back(template_document(port));
    for (const auto & child : children) {
        nlohmann::json arguments = nlohmann::json::object();
        for (const auto & [name, expression] : child.arguments) arguments[name] = expression_json(expression);
        auto imports_json = nlohmann::json::array();
        for (const auto & imported : child.imports) imports_json.push_back(template_document(imported));
        result["children"].push_back({
            {  "contract", template_document(child.contract) },
            { "arguments",              std::move(arguments) },
            {   "imports",           std::move(imports_json) }
        });
        if (child.row) result["children"].back()["row_call"] = graph_json(*child.row);
    }
    return result;
}

namespace {

TemplateFrame read_frame(const nlohmann::json & source, const std::map<std::size_t, std::size_t> & definitions, const nlohmann::json & entry,
                         const nlohmann::json & domain) {
    TemplateFrame result;
    const auto id = index(source.at("definition"));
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
    result.resources = indices(source.at("resources"));
    if (const auto owned = source.find("allocations"); owned != source.end()) result.allocations = owned->get<std::set<std::string>>();
    result.state = read_state_bindings(source.at("state"));

    if (!source.at("state_input").is_null()) result.state_input = source.at("state_input").get<std::string>();
    for (const auto & tensor : source.at("tensors").get_ref<const nlohmann::json::array_t &>()) {
        if (tensor.is_null()) result.tensors.push_back(std::nullopt);
        else {
            const auto version = index(tensor.at("version"));
            result.tensors.push_back(TensorBinding{ tensor.at("value").get<std::string>(),
                                                    tensor.at("storage").get<std::string>(),
                                                    static_cast<std::int64_t>(version),
                                                    tensor.at("external").get<bool>(),
                                                    std::nullopt,
                                                    tensor.at("buffer").get<std::string>() });
            if (!tensor.at("writer").is_null()) result.tensors.back()->writer = indices(tensor.at("writer"));
        }
    }
    for (const auto & child : source.at("children").get_ref<const nlohmann::json::array_t &>())
        result.children.push_back(read_frame(child, definitions, entry, domain));
    if (const auto alternatives = source.find("alternatives"); alternatives != source.end()) {
        for (const auto & branch : alternatives->get_ref<const nlohmann::json::array_t &>())
            result.alternatives.push_back({ read_frame(branch.at("frame"), definitions, entry, domain), read_observed_arguments(branch.at("input")) });
    }
    return result;
}

} // namespace

nlohmann::json template_document(const TensorBinding & record) {
    const auto & value = record.value;
    const auto & storage = record.storage;
    const auto & version = record.version;
    const auto & external = record.external;
    const auto & buffer = record.buffer;
    const auto & writer = record.writer;

    return {
        {    "value",                                                      value },
        {  "storage",                                                    storage },
        {  "version",                                                    version },
        { "external",                                                   external },
        {   "buffer",                                                     buffer },
        {   "writer", writer ? nlohmann::json(*writer) : nlohmann::json(nullptr) }
    };
}

nlohmann::json local_document(const TemplateFrame & record) {
    const auto & definition = record.definition;
    const auto & guard = record.guard;
    const auto & site = record.site;
    const auto & bindings = record.bindings;
    const auto & constants = record.constants;
    const auto & resources = record.resources;
    const auto & tensors = record.tensors;
    const auto & state = record.state;
    const auto & state_input = record.state_input;
    const auto & allocations = record.allocations;
    const auto & communication = record.communication;

    nlohmann::json result{
        {  "definition",                                                           definition },
        {       "guard",                                             template_document(guard) },
        {        "site",                                                                 site },
        {    "bindings",                                                graph_json(*bindings) },
        {   "constants",                                                            constants },
        {   "resources",                                                            resources },
        {     "tensors",                                              nlohmann::json::array() },
        {       "state",                                             template_document(state) },
        { "state_input", state_input ? nlohmann::json(*state_input) : nlohmann::json(nullptr) }
    };
    for (const auto & tensor : tensors) result["tensors"].push_back(tensor ? template_document(*tensor) : nlohmann::json(nullptr));
    if (!allocations.empty()) result["allocations"] = allocations;
    if (communication) result["communication"] = graph_json(*communication);
    return result;
}

nlohmann::json template_document(const TemplateFrame & record) {
    const auto & children = record.children;
    const auto & alternatives = record.alternatives;

    auto result = local_document(record);
    result["children"] = nlohmann::json::array();
    for (const auto & child : children) result["children"].push_back(template_document(child));
    for (const auto & alternative : alternatives)
        result["alternatives"].push_back({
            { "frame", template_document(alternative.frame) },
            { "input", template_document(alternative.input) }
        });
    return result;
}

namespace {

LocalContract read_local_contract(const nlohmann::json & source) {
    LocalContract result{ read_interface(source.at("interface")), object_key(source.at("bindings")), read_parameters(source.at("constants")), {}, {} };
    using Writer = LocalContract::Writer;
    for (const auto & tensor : source.at("tensors").get_ref<const nlohmann::json::array_t &>()) {
        if (tensor.is_null()) {
            result.tensors.push_back(std::nullopt);
            continue;
        }
        const auto writer = tensor.at("writer").get<std::string>();
        if (writer != "absent" && writer != "local" && writer != "outside") throw std::invalid_argument("invalid local writer");
        result.tensors.push_back(LocalContract::Tensor{ index(tensor.at("value")),
                                                        index(tensor.at("storage")),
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
                                                    index(communication.at("size")),
                                                    std::nullopt,
                                                    std::vector<PayloadAgreement>{});
        if (communication.contains("required")) value.required = communication.at("required").get<std::vector<std::int64_t>>();
        if (communication.contains("agreements")) {
            for (const auto & field : communication.at("agreements"))
                value.agreements.push_back(
                    { field.at("port").get<std::string>(), direction_kind(field.at("direction").get<std::string>()), field.at("shape").get<bool>() });
        }
    }
    return result;
}

nlohmann::json template_document(const LocalContract & contract) {
    auto tensors = nlohmann::json::array();
    constexpr std::array writers{ "absent", "local", "outside" };
    for (const auto & tensor : contract.tensors) {
        if (!tensor) tensors.push_back(nullptr);
        else {
            tensors.push_back({
                {    "value",                                     tensor->value },
                {  "storage",                                   tensor->storage },
                {  "version",                                   tensor->version },
                { "external",                                  tensor->external },
                {   "writer", writers[static_cast<std::size_t>(tensor->writer)] },
                {   "buffer",                                    tensor->buffer }
            });
            if (tensor->allocates) tensors.back()["allocates"] = true;
        }
    }
    auto communication = nlohmann::json();
    if (contract.communication) {
        const auto & group = *contract.communication;
        communication = {
            { "operation", group.operation },
            {      "size",      group.size }
        };
        if (group.required) communication["required"] = *group.required;
        for (const auto & field : group.agreements)
            communication["agreements"].push_back({
                {      "port",                      field.port },
                { "direction", direction_name(field.direction) },
                {     "shape",                     field.shape }
            });
    }
    return {
        {     "interface", template_document(contract.interface) },
        {      "bindings",       key_document(contract.bindings) },
        {     "constants",                    contract.constants },
        {       "tensors",                    std::move(tensors) },
        { "communication",              std::move(communication) }
    };
}

TemplateLibrary decode_library(JsonValue source, const nlohmann::json * published_header, const DefinitionLoader & load_definition) {
    TemplateLibrary result;
    const auto header = published_header ? JsonValue(*published_header) : source;
    result.domain = object_key(header.at("domain").materialize());
    result.local_domain = object_key(header.at("local_domain").materialize());
    for (const auto & resource : header.at("resources").array()) result.resources.push_back(read_resource(resource.materialize()));

    std::map<std::size_t, std::size_t> definitions;
    for (const auto & definition : source.at("definitions").array()) {
        const auto position = result.definitions.size();
        const auto id = published_header ? index(definition.at("id").materialize()) : position;
        if (!definitions.emplace(id, position).second) throw std::invalid_argument("duplicate published template definition id");
        const auto value = definition.materialize();
        result.definitions.push_back(load_definition ? load_definition(value) : TemplateDefinition::freeze(read_template_definition(value)));
    }

    for (const auto record : source.at("entries").array()) {
        const auto entry = record.materialize({ "observations" });
        TemplateEntry value{ entry.at("action").get<std::string>(),
                             object_key(entry.at("condition")),
                             read_frame(entry.at("frame"), definitions, entry, key_document(result.domain)),
                             {} };
        for (const auto & observation : record.at("observations").array()) value.observations.insert(read_observed_arguments(observation.materialize()));
        result.entries.push_back(std::move(value));
    }
    for (const auto & local : source.at("implementations").array()) {
        const auto id = index(local.at("definition").materialize());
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

} // namespace

TemplateLibrary read_template_library(JsonValue source, const nlohmann::json * published_header, const DefinitionLoader & load_definition) {
    auto result = decode_library(source, published_header, load_definition);
    result.validate();
    return result;
}

nlohmann::json template_document(const TemplateLibrary & record) {
    const auto & domain = record.domain;
    const auto & local_domain = record.local_domain;
    const auto & resources = record.resources;
    const auto & definitions = record.definitions;
    const auto & implementations = record.implementations;
    const auto & entries = record.entries;

    nlohmann::json result{
        {          "domain",       key_document(domain) },
        {    "local_domain", key_document(local_domain) },
        { "implementations",    nlohmann::json::array() },
        {       "resources",    nlohmann::json::array() },
        {     "definitions",    nlohmann::json::array() },
        {         "entries",    nlohmann::json::array() }
    };
    for (const auto & resource : resources) result["resources"].push_back(graph_json(resource));
    for (const auto & definition : definitions) result["definitions"].push_back(template_document(*definition));
    for (const auto & local : implementations)
        result["implementations"].push_back({
            {   "contract", template_document(local.contract) },
            { "definition",                  local.definition },
            {      "guard",    template_document(local.guard) }
        });
    for (const auto & entry : entries) {
        auto observations = nlohmann::json::array();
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


TemplateGap::TemplateGap(nlohmann::json details)
    : std::invalid_argument("template selection failed: " + details.dump()),
      details_(std::make_shared<const nlohmann::json>(std::move(details))) {}

nlohmann::json template_document(const TemplateGapInfo & gap) {
    constexpr std::array statuses{ "no_declared_candidates", "ambiguous_implementation", "unmatched_conditions" };
    nlohmann::json result{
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
                {           "site",                cut.site },
                {           "role",                cut.role },
                { "implementation",      cut.implementation },
                {     "parameters",          cut.parameters },
                {        "binding",             cut.binding },
                {        "callers", nlohmann::json::array() }
            });
            if (cut.interface) value["interface"] = template_document(*cut.interface);
            for (const auto & caller : cut.callers)
                value["callers"].push_back({
                    { "definition", caller.definition },
                    { "parameters", caller.parameters },
                    {    "binding",    caller.binding }
                });
            value["cause"] = "parameters";
            if (const auto * error = std::get_if<ParameterBindError>(&cut.detail)) {
                if (const auto * fixed = std::get_if<ParameterBindError::Fixed>(&error->detail))
                    value.update({
                        {    "fixed",     fixed->name },
                        { "expected", fixed->expected },
                        {   "actual",   fixed->actual }
                    });
                else {
                    const auto & names = std::get<ParameterBindError::Names>(error->detail);
                    value.update({
                        {    "missing",    names.missing },
                        { "unexpected", names.unexpected }
                    });
                }
            }
            else if (const auto * row = std::get_if<TemplateGapInfo::RowAdmission>(&cut.detail)) {
                value.update({
                    { "row_call", graph_json(row->row) },
                    { "admitted",        row->admitted }
                });
            }
            else if (const auto * guard = std::get_if<TemplateGuard>(&cut.detail)) {
                value.update({
                    { "cause",                   "guard" },
                    { "guard", template_document(*guard) }
                });
            }
            else if (const auto * state = std::get_if<std::string>(&cut.detail)) {
                value.update({
                    {       "cause", "state" },
                    { "state_input",  *state }
                });
            }
        }
    }
    return result;
}

nlohmann::json query_template(const TemplateSelection & selection, const nlohmann::json & demand) {
    if (object_key(demand.at("domain")) != selection.library().domain) throw std::invalid_argument("query belongs to a different template domain");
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
                                        object_key(demand.at("condition")),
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

namespace {

using Json = nlohmann::json;

std::string body_key(const Json & body) { return sha256(body.dump()); }

struct SourceCall {
    const TemplateFrame * frame;
    Parameters parameters;
    std::span<const BatchMember> members;

    SourceCall child(const TemplateLibrary & library, std::size_t position) const {
        auto bound = library.definitions.at(frame->definition)->children.at(position).bind(parameters, members);
        const auto & callee = frame->children.at(position);
        return { &callee, callee.bind(*library.definitions.at(callee.definition), std::move(bound.parameters)), bound.members };
    }
};

bool same_program(const TemplateFrame & first, const TemplateFrame & second) {
    return first.definition == second.definition && first.guard == second.guard && std::ranges::equal(first.children, second.children, same_program);
}

class MeasuredCalls {
public:
    MeasuredCalls(const TemplateLibrary & source, const TemplateLibrary & target) : source_(source) {
        if (source.domain != target.domain || source.local_domain != target.local_domain)
            throw std::invalid_argument("measured call belongs to another template domain");
        for (const auto & body : target.definitions) known_.insert(body_key(template_document(*body)));
        result_ = {
            {       "domain",       key_document(source.domain) },
            { "local_domain", key_document(source.local_domain) },
            {    "resources",                     Json::array() },
            {  "definitions",                    Json::object() },
            {        "calls",                     Json::array() }
        };
        for (const auto & resource : source.resources) result_["resources"].push_back(graph_json(resource));
    }

    Json extract(const Json & measured) {
        const auto answer = query_template(TemplateSelection(source_), measured);
        if (!answer.contains("observation"))
            throw TemplateGap({
                {     "status",   "no_direct_observation" },
                {     "action",     measured.at("action") },
                { "parameters", measured.at("parameters") }
            });
        const auto & entry = source_.entries.at(answer.at("observation").get<std::size_t>());
        result_["context"] = {
            {    "action",                  entry.action },
            { "condition", key_document(entry.condition) }
        };
        const auto work = read_scope_work(measured);
        SourceCall parent{ &entry.frame, read_observed_arguments(answer.at("input")).parameters, work->admitted_members() };
        const auto path = measured.value("path", std::vector<std::size_t>{});
        result_["root"] = path.empty();
        if (path.empty()) {
            result_["interface"] = template_document(source_.call_interface(*parent.frame));
            append(parent, 0);
        }
        else {
            for (std::size_t depth = 0; depth + 1 < path.size(); ++depth) parent = parent.child(source_, path[depth]);

            const auto position = path.back();
            const auto call = parent.child(source_, position);
            const auto interface = source_.call_interface(*call.frame);
            result_["interface"] = template_document(interface);
            append(call, position);
            for (std::size_t i = 0; i < parent.frame->children.size(); ++i) {
                const auto & sibling = parent.frame->children[i];
                if (i != position && same_program(*call.frame, sibling) && source_.call_interface(sibling) == interface) append(parent.child(source_, i), i);
            }
        }
        return std::move(result_);
    }

private:
    Json binding(const TemplateFrame & frame, bool & uses_members) {
        auto local = local_document(frame);
        const auto [it, added] = keys_.try_emplace(frame.definition);
        const auto & body = *source_.definitions.at(frame.definition);
        if (added) {
            auto document = template_document(body);
            it->second = body_key(document);

            // Known children travel as content references. Their internal work is absent from the parent's evidence.
            if (!known_.contains(it->second)) result_["definitions"][it->second] = std::move(document);
        }
        local["definition"] = it->second;
        if (std::ranges::any_of(body.children, [](const auto & child) { return bool(child.row); })) uses_members = true;
        auto & children = local["children"] = Json::array();
        for (const auto & child : frame.children) children.push_back(binding(child, uses_members));
        return local;
    }

    void append(const SourceCall & call, std::size_t position) {
        bool uses_members = false;
        auto frame = binding(*call.frame, uses_members);
        auto input = ObservedArguments::capture(call.parameters, uses_members ? call.members : std::span<const BatchMember>{});
        result_["calls"].push_back({
            { "position",                 position },
            {    "frame",         std::move(frame) },
            {    "input", template_document(input) }
        });
    }

    const TemplateLibrary & source_;
    Json result_;
    std::set<std::string> known_;
    std::map<std::size_t, std::string> keys_;
};

class CandidateBindings {
public:
    CandidateBindings(const TemplateLibrary & target, const Json & evidence) : target_(target), evidence_(evidence), candidate_(target) {
        if (target.domain != object_key(evidence.at("domain")) || target.local_domain != object_key(evidence.at("local_domain")))
            throw std::invalid_argument("evidence belongs to a different template domain");
        for (std::size_t i = 0; i < target.definitions.size(); ++i) known_.emplace(body_key(template_document(*candidate_.definitions[i])), i);
        for (const auto & lane : evidence.at("resources")) observed_resources_.push_back(read_resource(lane));
    }

    void apply(const Json & demand, const Json & gap) {
        const auto & context = evidence_.at("context");
        if (context.at("action") != demand.at("action") || context.at("condition") != demand.at("condition"))
            throw std::invalid_argument("measured call has a different action or structural condition");
        const auto & samples = evidence_.at("calls").get_ref<const Json::array_t &>();
        const auto & first = samples.at(0);
        const auto cut = gap.value("cut", Json::object());
        const auto original = cut.value("path", std::vector<std::size_t>{});
        auto path = original;
        if (demand.value("status", "") == "caller_evidence_required") {
            path = demand.at("caller_path").get<std::vector<std::size_t>>();
            if (path.size() >= original.size() || !std::ranges::equal(path, std::span(original).first(path.size())))
                throw std::invalid_argument("requested caller does not enclose the current template gap");
        }

        const auto work = read_scope_work(demand);
        auto members = work->admitted_members();
        if (path.empty()) {
            if (!evidence_.at("root").get<bool>() || samples.size() != 1)
                throw std::invalid_argument("the requested action requires one directly measured root");
            candidate_.entries.push_back({ context.at("action").get<std::string>(),
                                           object_key(context.at("condition")),
                                           bind(first.at("frame")),
                                           { read_observed_arguments(first.at("input")) } });
            return;
        }

        const auto & callers = cut.at("callers");
        for (std::size_t depth = 0; depth + 1 < path.size(); ++depth) {
            const auto & parent = callers.at(depth);
            const auto & call = target_.definitions.at(parent.at("definition").get<std::size_t>())->children.at(path[depth]);
            members = call.bind(read_parameters(parent.at("parameters")), members).members;
        }
        const auto & parent = callers.at(path.size() - 1);
        const auto parameters = read_parameters(parent.at("parameters"));
        const auto & body = *target_.definitions.at(parent.at("definition").get<std::size_t>());
        const auto & site = path.size() == original.size() ? cut : callers.at(path.size());
        const Json::json_pointer address(site.at("binding").get<std::string>());
        if (address.back() != std::to_string(path.back()) || address.parent_pointer().back() != "children")
            throw std::invalid_argument("recipient binding differs from the requested child position");
        auto & siblings = frame_at(address.parent_pointer().parent_pointer()).children;
        const auto original_body = siblings.at(path.back()).definition;

        // Only the first cut is required. Additional measured occurrences can use it at their own bound coordinates.
        for (std::size_t i = 0; i < samples.size(); ++i) {
            const auto & sample = samples[i];
            const auto pos = i == 0 ? path.back() : sample.at("position").get<std::size_t>();
            if (pos >= siblings.size() || (i && pos == path.back())) continue;
            auto & slot = siblings.at(pos);
            const auto id = slot.definition;
            if (i && id != original_body) continue;
            auto bound = body.children.at(pos).bind(parameters, members);
            const auto arguments = target_.definitions.at(id)->bind(std::move(bound.parameters), slot.constants);

            if (i && (!arguments || slot.guard.evaluate(*arguments))) continue;
            if (!arguments || sample.at("frame").at("site") != slot.site || !read_observed_arguments(sample.at("input")).matches(*arguments, bound.members)) {
                if (i) continue;
                throw std::invalid_argument("measured child differs from the requested site or local inputs");
            }
            if (read_interface(evidence_.at("interface")) != body.children[pos].contract) {
                if (i) continue;
                auto next = gap;
                next["status"] = "caller_evidence_required";
                next["caller_path"] = std::vector<std::size_t>(path.begin(), path.end() - 1);
                next["changed_site"] = slot.site;
                throw TemplateGap(std::move(next));
            }
            auto frame = bind(sample.at("frame"));
            if (!std::ranges::any_of(slot.alternatives, [&](const auto & item) { return item.frame == frame; }))
                slot.alternatives.push_back({ std::move(frame), read_observed_arguments(sample.at("input")) });
        }
    }

    TemplateLibrary take() { return std::move(candidate_); }

private:
    TemplateFrame & frame_at(Json::json_pointer pointer) {
        std::vector<std::pair<std::string, std::size_t>> steps;
        while (pointer.back() != "frame" || pointer.parent_pointer().parent_pointer().back() != "entries") {
            if (pointer.back() == "frame") pointer.pop_back();
            const auto child = static_cast<std::size_t>(std::stoull(pointer.back()));
            pointer.pop_back();
            steps.emplace_back(pointer.back(), child);
            pointer.pop_back();
        }
        auto * frame = &candidate_.entries.at(std::stoull(pointer.parent_pointer().back())).frame;
        for (auto step = steps.rbegin(); step != steps.rend(); ++step) {
            const auto & [kind, index] = *step;
            frame = kind == "alternatives" ? &frame->alternatives.at(index).frame : &frame->children.at(index);
        }
        return *frame;
    }

    std::size_t resource(std::size_t slot) {
        if (const auto it = resources_.find(slot); it != resources_.end()) return it->second;
        const auto & observed = observed_resources_.at(slot);
        const auto found = match_template_resource(observed, observed_resources_, target_.resources);
        if (!found || !*found)
            throw TemplateGap({
                {   "status", "unbound_evidence_resource" },
                { "resource",        graph_json(observed) }
            });
        return resources_.emplace(slot, **found).first->second;
    }

    Json relocate(const Json & observed) {
        if (observed.contains("alternatives")) throw std::invalid_argument("evidence must contain only the directly observed call");
        const auto key = observed.at("definition").get<std::string>();
        auto & definitions = candidate_.definitions;
        const auto [body, added] = known_.try_emplace(key, definitions.size());
        if (added) {
            const auto & incoming = evidence_.at("definitions");
            if (!incoming.contains(key))
                throw TemplateGap({
                    {     "status", "missing_reused_definition" },
                    { "definition",                         key }
                });
            auto definition = read_template_definition(incoming.at(key));
            if (body_key(template_document(definition)) != key) throw std::invalid_argument("evidence definition differs from its content identity");
            definitions.push_back(TemplateDefinition::freeze(std::move(definition)));
        }
        auto frame = observed;
        frame["definition"] = body->second;
        ids_.try_emplace(body->second, body->second);
        for (auto & item : frame.at("resources")) item = resource(item.get<std::size_t>());
        for (auto & child : frame.at("children")) child = relocate(child);
        return frame;
    }

    TemplateFrame bind(const Json & observed) {
        const auto frame = relocate(observed);
        return read_frame(frame, ids_, Json::object(), key_document(target_.domain));
    }

    const TemplateLibrary & target_;
    const Json & evidence_;
    TemplateLibrary candidate_;
    std::map<std::size_t, std::size_t> ids_;
    std::map<std::string, std::size_t> known_;
    std::map<std::size_t, std::size_t> resources_;
    std::vector<Resource> observed_resources_;
};

} // namespace

Json template_evidence(const TemplateLibrary & library, const Json & measured, const TemplateLibrary & recipient) {
    return MeasuredCalls(library, recipient).extract(measured);
}

TemplateLibrary supplement_template(const TemplateLibrary & library, const Json & demand, const Json & evidence) {
    const auto gap = query_template(TemplateSelection(library), demand);
    const auto status = gap.at("status").get<std::string>();
    if (status == "covered") throw std::invalid_argument("the original query is already covered");
    const auto cut = gap.value("cut", Json::object());
    if (status != "no_declared_candidates" && (status != "unmatched_conditions" || cut.value("cause", "") != "guard")) throw TemplateGap(gap);

    CandidateBindings increment(library, evidence);
    increment.apply(demand, gap);
    auto candidate = increment.take();
    candidate.validate_observations();
    candidate.collect_local_implementations();
    candidate.validate_selection();

    // Another child may still need observation. The supplied cut itself must have become usable.
    const auto next = query_template(TemplateSelection(candidate), demand);
    if (evidence.at("root").get<bool>() && (!next.contains("observation") || next.at("input") != evidence.at("calls").at(0).at("input")))
        throw std::invalid_argument("measured parent differs from the requested action or inputs");
    if (next.at("status") != "covered"
        && (!next.contains("cut") || next.at("cut").value("cause", "") != "guard" || (!cut.empty() && next.at("cut").at("path") == cut.at("path"))))
        throw TemplateGap(next);
    return candidate;
}

} // namespace prologue
