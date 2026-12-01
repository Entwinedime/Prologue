#include "core/contracts/checked_duration.hpp"

#include "core/contracts/json.hpp"
#include "core/templates/library.hpp"

#include <map>
#include <stdexcept>
#include <utility>

#include "core/templates/selection.hpp"
#include "core/templates/guard.hpp"

namespace prologue {
namespace {

std::size_t index(const StructuredValue & value) {
    return static_cast<std::size_t>(read_nonnegative_integer(value, "template index"));
}

std::vector<std::size_t> indices(const StructuredValue & source) {
    std::vector<std::size_t> result;
    for (const auto & item : source.elements()) result.push_back(index(item));
    return result;
}

void validate_import_receipts(const StructuredValue & receipts, const StructuredValue & objects) {
    if (!receipts.is_array())
        throw DiagnosticError({ErrorCode::invalid_value, "/import_receipts", "expected an array of import receipts"});
    for (std::size_t index = 0; index < receipts.size(); ++index) {
        const auto & row = receipts.at(index);
        const auto path = "/import_receipts/" + std::to_string(index);
        if (!row.is_object() || row.size() != 7 || row.get_or("schema_version", StructuredValue()) != StructuredValue(2))
            throw DiagnosticError({ErrorCode::invalid_value, path, "expected a version 2 import receipt"});
        for (const auto * key : {"source_library_digest", "source_entry_id", "target_binding_id", "interface_id",
                                 "certificate_digest", "imported_entry_id"}) {
            const auto * value = row.find(key);
            const auto * digest = value ? std::get_if<std::string>(&value->value) : nullptr;
            if (!digest || digest->size() != 64 || digest->find_first_not_of("0123456789abcdef") != std::string::npos)
                throw DiagnosticError({ErrorCode::invalid_value, path + "/" + key, "expected a lowercase SHA-256 digest"});
        }
        const auto * entry = objects.at("entries").find(row.at("imported_entry_id").get<std::string>());
        const auto * frame = objects.at("frames").find(row.at("target_binding_id").get<std::string>());
        if (!entry || !frame || entry->at("frame_id") != row.at("target_binding_id")
            || entry->at("interface_id") != row.at("interface_id") || !frame->at("pool_slots").contains("rebinding"))
            throw DiagnosticError({ErrorCode::invalid_reference, path, "import receipt has no matching local certified entry"});
    }
}

} // namespace

ObservedArguments ObservedArguments::read(StructuredValue source) {
    ObservedArguments point;
    if (const auto * inputs = source.find("member_inputs")) {
        for (const auto & [name, rows] : inputs->members()) {
            auto & members = point.member_inputs[name];
            for (const auto & row : rows.elements()) members.push_back(read_parameters(row));
        }
        source.members().erase("member_inputs");
    }
    if (const auto * extents = source.find("member_extents")) {
        for (const auto & pair : extents->elements()) {
            if (!pair.is_array() || pair.size() != 2) throw std::invalid_argument("an observed member needs its context and new token counts");
            point.member_extents.emplace_back(index(pair[0]), index(pair[1]));
        }
        source.members().erase("member_extents");
    }
    point.parameters = read_parameters(source);
    return point;
}

StructuredValue ObservedArguments::document() const {
    StructuredValue result = parameters;
    if (result.contains("member_extents") || result.contains("member_inputs"))
        throw std::invalid_argument("member evidence belongs to the observation, outside its scalar parameters");
    if (!member_inputs.empty()) {
        auto inputs = StructuredValue::object();
        for (const auto & [name, members] : member_inputs) {
            auto rows = StructuredValue::array();
            for (const auto & row : members) rows.push_back(StructuredValue(row));
            inputs[name] = std::move(rows);
        }
        result["member_inputs"] = std::move(inputs);
    }
    if (!member_extents.empty()) {
        auto values = StructuredValue::array();
        for (const auto & [context, added] : member_extents) values.push_back(StructuredValue::array({context, added}));
        result["member_extents"] = std::move(values);
    }
    return result;
}

StructuredValue ObservedArguments::work() const {
    auto members = StructuredValue::array();
    for (const auto & [context, added] : member_extents) members.push_back({{ "context_tokens", context }, { "new_tokens", added }});
    auto result = StructuredValue{{ "members", std::move(members) }};
    for (const auto & [name, rows] : member_inputs) {
        auto input = StructuredValue::array();
        for (const auto & row : rows) input.push_back(StructuredValue(row));
        result[name] = std::move(input);
    }
    return result;
}

StructuredValue TemplateGuard::document() const {
    auto rules = StructuredValue::array();
    for (const auto & rule : branches) rules.push_back(StructuredValue(rule.document()));
    return { { "branches", std::move(rules) }, { "extents", StructuredValue(extents.document()) } };
}

TemplateGuard TemplateGuard::read(const StructuredValue & source) {
    require_fields(source.members(), {"branches", "extents"}, "/guard");
    require_linear_guard(source.at("extents"));
    TemplateGuard result{ {}, Expression::read(source.at("extents")) };
    for (const auto & rule : source.at("branches").elements()) {
        require_linear_guard(rule);
        result.branches.push_back(Expression::read(rule));
    }
    return result;
}

StateBindings StateBindings::read(const StructuredValue & source) {
    StateBindings result;
    for (const auto & value : source.at("kv"))
        result.kv.push_back({ value.at("pool").get<std::string>(), static_cast<std::int64_t>(index(value.at("layer"))), KvSlice::read(value.at("slice")) });
    result.slots = source.at("slots").get<std::vector<std::string>>();
    return result;
}

StructuredValue StateBindings::document() const {
    StructuredValue result{{ "kv", StructuredValue::array() }, { "slots", slots }};
    for (const auto & value : kv)
        result["kv"].push_back({{ "pool", value.pool }, { "layer", value.layer }, { "slice", value.slice.document() }});
    return result;
}

TemplateReference TemplateReference::read(const StructuredValue & source) {
    const auto & child = source.at("child");
    return { index(source.at("event")), child.is_null() ? std::nullopt : std::optional(index(child)), source.at("imported").get<bool>() };
}

StructuredValue TemplateReference::document() const {
    return {
        {    "event",                                                    event },
        {    "child", child ? StructuredValue(*child) : StructuredValue(nullptr) },
        { "imported",                                                 imported }
    };
}

StructuredValue TemplatePort::operand(const std::map<std::string, Expression> & arguments) const {
    return {
        {      "name",                      name },
        { "direction", direction_name(direction) },
        {       "use",        port_use_name(use) },
        {  "relation",   relation_name(relation) },
        {    "tensor", tensor ? StructuredValue(tensor->document(arguments)) : StructuredValue(nullptr) }
    };
}

StructuredValue TemplatePort::document() const {
    auto result = operand();
    result["event"] = event.document();
    if (rendezvous) result["rendezvous"] = rendezvous->document();
    if (wait)
        result["wait"] = {
            { "resource",         wait->resource },
            {    "begin", wait->begin.document() }
        };
    return result;
}

TemplateInterface TemplateInterface::read(const StructuredValue & source) {
    TemplateInterface result{ source.at("role").get<std::string>(),
                              source.at("implementation").get<std::string>(),
                              source.at("parameters").get<std::set<std::string>>(),
                              source.at("fixed").get<std::set<std::string>>(),
                              {},
                              indices(source.at("imports")),
                              indices(source.at("exports")),
                              indices(source.at("boundaries")),
                              source.at("ports"),
                              {} };
    for (const auto & resource : source.at("resources").elements())
        result.resources.push_back(ResourceClass::read(resource));
    for (const auto & relation : source.at("causality")) result.causality.emplace_back(index(relation.at(0)), index(relation.at(1)));
    return result;
}

StructuredValue TemplateInterface::document() const {
    StructuredValue result{
        {           "role",                    role },
        { "implementation",          implementation },
        {     "parameters",              parameters },
        {          "fixed",                   fixed },
        {        "imports",                 imports },
        {        "exports",                 exports },
        {     "boundaries",              boundaries },
        {          "ports",                   ports },
        {      "causality",               causality },
        {      "resources", StructuredValue::array() }
    };
    for (const auto & resource : resources) result["resources"].push_back(resource.document());
    return result;
}

TemplateDefinition TemplateDefinition::read(const StructuredValue & source) {
    require_fields(source.members(),
                   {"role", "implementation", "parameters", "fixed", "events", "imports", "exports", "slot_accesses",
                    "kv_accesses", "resources", "work", "edges", "ports", "children", "map_members", "member_edges",
                    "empty_members_no_effects"}, "/definitions");
    TemplateDefinition result;
    result.role = source.at("role").get<std::string>();
    result.implementation = source.at("implementation").get<std::string>();
    result.parameters = source.at("parameters").get<std::set<std::string>>();
    result.fixed = source.at("fixed").get<std::set<std::string>>();
    if (const auto * map = source.find("map_members")) result.map_members = MapMembers::read(*map);
    result.empty_members_no_effects = source.get_or("empty_members_no_effects", false);
    result.events = indices(source.at("events"));
    result.imports = indices(source.at("imports"));
    for (const auto & endpoint : source.at("exports").elements()) result.exports.push_back(TemplateReference::read(endpoint));
    for (const auto & access : source.at("slot_accesses"))
        result.slot_accesses.push_back({ access.at("field").get<std::string>(),
                                         state_access(access.at("access").get<std::string>()),
                                         access.at("members").get<std::string>(),
                                         TemplateReference::read(access.at("start")),
                                         TemplateReference::read(access.at("finish")),
                                         access.get_or("publication", std::string{}) });
    for (const auto & access : source.at("kv_accesses").elements())
        result.kv_accesses.push_back({ state_access(access.at("access").get<std::string>()),
                                       TokenRangeRule::read(access.at("rule")),
                                       TemplateReference::read(access.at("start")),
                                       TemplateReference::read(access.at("finish")) });
    for (const auto & resource : source.at("resources").elements())
        result.resources.push_back(ResourceClass::read(resource));

    for (const auto & piece : source.at("work").elements()) {
        require_fields(piece.members(),
                       {"resource", "kind", "start", "finish", "copy", "repeat_count", "repeat"}, "/definitions/work");
        const auto * repeat = piece.find("repeat");
        if (repeat && piece.contains("repeat_count"))
            throw DiagnosticError({ErrorCode::invalid_value, "/definitions/work/repeat", "repeat cannot have two declarations"});
        result.work.push_back({ index(piece.at("resource")),
                                work_kind(piece.at("kind").get<std::string>()),
                                TemplateReference::read(piece.at("start")),
                                TemplateReference::read(piece.at("finish")), TensorCopy::read(piece),
                                piece.contains("repeat_count")
                                    ? require_repeat(read_integer(piece.at("repeat_count"), "repeat_count")) : 1,
                                repeat ? std::optional(Expression::read(*repeat)) : std::nullopt });
    }
    for (const auto & edge : source.at("edges").elements())
        result.edges.push_back(
            { TemplateReference::read(edge.at("source")), TemplateReference::read(edge.at("target")), relation_kind(edge.at("kind").get<std::string>()) });
    if (const auto * edges = source.find("member_edges")) {
        for (const auto & edge : *edges) {
            require_fields(edge.members(), {"source", "target", "kind", "adjacent"}, "/definitions/member_edges");
            result.member_edges.push_back({{TemplateReference::read(edge.at("source")), TemplateReference::read(edge.at("target")),
                                            relation_kind(edge.at("kind").get<std::string>())}, edge.at("adjacent").get<bool>()});
        }
    }

    for (const auto & port : source.at("ports").elements()) {
        TemplatePort boundary{ port.at("name").get<std::string>(),          direction_kind(port.at("direction").get<std::string>()),
                               port_use(port.at("use").get<std::string>()), relation_kind(port.at("relation").get<std::string>()),
                               TemplateReference::read(port.at("event")),   std::nullopt };
        if (port.contains("wait")) {
            const auto & wait = port.at("wait");
            boundary.wait = StreamWait<TemplateReference>{ index(wait.at("resource")), TemplateReference::read(wait.at("begin")) };
        }
        if (!port.at("tensor").is_null()) boundary.tensor = TensorRule::read(port.at("tensor"));
        if (port.contains("rendezvous")) boundary.rendezvous = TemplateReference::read(port.at("rendezvous"));
        result.ports.push_back(std::move(boundary));
    }
    for (const auto & child : source.at("children").elements()) {
        TemplateCall call{ TemplateInterface::read(child.at("contract")), {}, {} };
        if (child.contains("row_call")) call.row = std::make_shared<RowCall>(RowCall::read(child.at("row_call")));
        const auto & arguments = child.at("arguments").members();
        for (const auto & [name, expression] : arguments) call.arguments.emplace(name, Expression::read(expression));
        for (const auto & imported : child.at("imports").elements()) call.imports.push_back(TemplateReference::read(imported));
        result.children.push_back(std::move(call));
    }
    return result;
}

StructuredValue TemplateDefinition::document() const {
    StructuredValue result{
        {           "role",                    role },
        { "implementation",          implementation },
        {     "parameters",              parameters },
        {          "fixed",                   fixed },
        {         "events",                  events },
        {        "imports",                 imports },
        {        "exports", StructuredValue::array() },
        {      "resources", StructuredValue::array() },
        {           "work", StructuredValue::array() },
        {          "edges", StructuredValue::array() },
        {          "ports", StructuredValue::array() },
        {       "children", StructuredValue::array() }
    };
    if (map_members) result["map_members"] = map_members->document();
    if (empty_members_no_effects) result["empty_members_no_effects"] = true;
    if (!member_edges.empty()) {
        auto links = StructuredValue::array();
        for (const auto & link : member_edges)
            links.push_back({{"source", link.edge.source.document()}, {"target", link.edge.target.document()},
                             {"kind", relation_name(link.edge.kind)}, {"adjacent", link.adjacent}});
        result["member_edges"] = std::move(links);
    }
    result["slot_accesses"] = StructuredValue::array();
    for (const auto & access : slot_accesses) {
        result["slot_accesses"].push_back({
            {   "field",                     access.field },
            {  "access", state_access_name(access.access) },
            { "members",                   access.members },
            {   "start",          access.start.document() },
            {  "finish",         access.finish.document() }
        });

        if (!access.publication.empty()) result["slot_accesses"].elements().back()["publication"] = access.publication;
    }
    result["kv_accesses"] = StructuredValue::array();
    for (const auto & endpoint : exports) result["exports"].push_back(endpoint.document());
    for (const auto & access : kv_accesses)
        result["kv_accesses"].push_back({
            { "access", state_access_name(access.access) },
            {   "rule",           access.rule.document() },
            {  "start",          access.start.document() },
            { "finish",         access.finish.document() }
        });
    for (const auto & resource : resources) result["resources"].push_back(resource.document());
    for (const auto & piece : work) {
        result["work"].push_back({
            { "resource",          piece.resource },
            {     "kind",   work_name(piece.kind) },
            {    "start",  piece.start.document() },
            {   "finish", piece.finish.document() }
        });

        if (piece.repeat_count != 1) result["work"].elements().back()["repeat_count"] = piece.repeat_count;
        if (piece.repeat) result["work"].elements().back()["repeat"] = piece.repeat->document();
        if (piece.copy) result["work"].elements().back()["copy"] = piece.copy->document();
    }
    for (const auto & edge : edges)
        result["edges"].push_back({
            { "source",   edge.source.document() },
            { "target",   edge.target.document() },
            {   "kind", relation_name(edge.kind) }
        });

    for (const auto & port : ports) result["ports"].push_back(port.document());
    for (const auto & child : children) {
        StructuredValue arguments = StructuredValue::object();
        for (const auto & [name, expression] : child.arguments) arguments[name] = StructuredValue(expression.document());
        auto imports_json = StructuredValue::array();
        for (const auto & imported : child.imports) imports_json.push_back(imported.document());
        result["children"].push_back({
            {  "contract", child.contract.document() },
            { "arguments",      std::move(arguments) },
            {   "imports",   std::move(imports_json) }
        });
        if (child.row) result["children"].elements().back()["row_call"] = child.row->document();
    }
    return result;
}

namespace {

TemplateFrame read_frame(const StructuredValue & source, const std::map<std::size_t, std::size_t> & definitions,
                         const StructuredValue & entry, const StructuredValue & domain, const std::string & pointer) {
    require_fields(source.members(), {"definition", "guard", "communication", "site", "bindings", "constants", "resources",
                                      "allocations", "state", "state_slots", "state_input", "tensors", "children", "pool_generations",
                                      "rebinding"}, "/frame");
    TemplateFrame result;
    const auto id = index(source.at("definition"));
    const auto found = definitions.find(id);
    if (found == definitions.end())
        throw TemplateGap({ { "status", "missing_definition" }, { "action", entry.at("action") }, { "call", entry.at("frame").at("site") },
                            { "site", source.at("site") }, { "definition", id }, { "domain", domain } });

    result.definition = found->second;
    result.guard = TemplateGuard::read(source.at("guard"));
    const auto optional = [&](std::string_view name, auto valid) {
        const auto * field = source.find(name);
        if (field && !valid(*field))
            throw DiagnosticError({ErrorCode::invalid_value, pointer + "/" + std::string(name), "invalid optional frame field"});
        return field;
    };
    const auto object = [](const auto & value) { return value.is_object(); };
    const auto array = [](const auto & value) { return value.is_array(); };
    if (const auto * group = optional("communication", object)) result.communication = CommunicationGroup::read(*group);
    result.site = source.at("site").get<std::string>();
    result.bindings = source.at("bindings");
    result.constants = read_parameters(source.at("constants"));
    result.resources = indices(source.at("resources"));
    if (const auto * owned = optional("allocations", array))
        result.allocations = owned->get<std::set<std::string>>();
    result.state = StateBindings::read(source.at("state"));
    if (const auto * generations = optional("pool_generations", object))
        result.pool_generations = generations->get<std::map<std::string, std::int64_t>>();
    if (const auto * certificate = optional("rebinding", object))
        result.rebinding = RebindingCertificate::read(*certificate);
    if (const auto * slots = optional("state_slots", array)) {
        for (const auto & slot : slots->elements())
            result.state_slots.push_back(StateSlot::read(StructuredValue(slot)));
    }

    if (const auto * input = optional("state_input", [](const auto & value) {
            return value.is_null() || std::holds_alternative<std::string>(value.value);
        }); input && !input->is_null()) result.state_input = input->get<std::string>();
    for (const auto & tensor : source.at("tensors").elements()) {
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
    for (const auto & child : source.at("children").elements())
        result.children.push_back(read_frame(child, definitions, entry, domain, pointer + "/children/" +
                                             std::to_string(result.children.size())));
    return result;
}

} // namespace

StructuredValue TensorBinding::document() const {
    return {{ "value", value }, { "storage", storage }, { "version", version }, { "external", external }, { "buffer", buffer },
            { "writer", writer ? StructuredValue(*writer) : StructuredValue(nullptr) }};
}

StructuredValue TemplateFrame::local_document() const {
    StructuredValue result{
        { "definition",              definition },
        {      "guard",        guard.document() },
        {       "site",                    site },
        {   "bindings",                bindings },
        {  "constants",               constants },
        {  "resources",               resources },
        {    "tensors", StructuredValue::array() },
        {      "state",        state.document() },
        { "state_input", state_input ? StructuredValue(*state_input) : StructuredValue(nullptr) }
    };
    if (!state_slots.empty()) {
        auto slots = StructuredValue::array();
        for (const auto & slot : state_slots) slots.push_back(StructuredValue(slot.document()));
        result["state_slots"] = std::move(slots);
    }
    for (const auto & tensor : tensors) result["tensors"].push_back(tensor ? tensor->document() : StructuredValue(nullptr));
    if (!allocations.empty()) result["allocations"] = allocations;
    if (communication) result["communication"] = communication->document();
    if (!pool_generations.empty()) result["pool_generations"] = pool_generations;
    if (rebinding) result["rebinding"] = rebinding->document();
    return result;
}

StructuredValue TemplateFrame::document() const {
    auto result = local_document();
    result["children"] = StructuredValue::array();
    for (const auto & child : children) result["children"].push_back(child.document());
    return result;
}

TemplateLibrary TemplateLibrary::read(const StructuredValue & source, const StructuredValue * published_header,
                                      const DefinitionLoader & load_definition) {
    if (source.contains("schema_version")) {
        if (published_header || load_definition || source.at("schema_version") != StructuredValue(2))
            throw DiagnosticError({ErrorCode::unsupported_version, "/schema_version", "unsupported template library version"});
        if (source.at("kind") != StructuredValue("template_library"))
            throw DiagnosticError({ErrorCode::invalid_value, "/kind", "expected a template library"});
        auto result = decode(source.at("bindings").at("legacy_projection"));
        result.import_receipts = source.at("import_receipts");
        result.validate();
        const auto normalized = result.addressed_document(source.at("sglang_contract_digest").get<std::string>());
        validate_import_receipts(result.import_receipts, normalized.at("objects"));
        if (normalized != source)
            throw DiagnosticError({ErrorCode::invalid_reference, "/objects", "template objects do not match their addresses"});
        return result;
    }
    auto result = decode(source, published_header, load_definition);
    result.validate();
    return result;
}

TemplateLibrary TemplateLibrary::decode(const StructuredValue & source, const StructuredValue * published_header,
                                        const DefinitionLoader & load_definition) {
    TemplateLibrary result;
    const auto & header = published_header ? *published_header : source;
    result.domain = header.at("domain");
    result.local_domain = header.at("local_domain");
    for (const auto & resource : header.at("resources").elements()) result.resources.push_back(Resource::read(resource));

    std::map<std::size_t, std::size_t> definitions;
    for (const auto & definition : source.at("definitions").elements()) {
        const auto position = result.definitions.size();
        const auto id = published_header ? index(definition.at("id")) : position;
        if (!definitions.emplace(id, position).second) throw std::invalid_argument("duplicate published template definition id");
        auto value = definition;
        if (published_header) value.members().erase("id");
        result.definitions.push_back(load_definition ? load_definition(value) : TemplateDefinition::freeze(TemplateDefinition::read(value)));
    }

    for (const auto & record : source.at("entries").elements()) {

        TemplateEntry value{ record.at("action").get<std::string>(), record.at("condition"),
                             read_frame(record.at("frame"), definitions, record, result.domain, "/entries/" +
                                        std::to_string(result.entries.size()) + "/frame"), {} };
        for (const auto & observation : record.at("observations").elements())
            value.observations.insert(ObservedArguments::read(observation));
        result.entries.push_back(std::move(value));
    }
    for (const auto & local : source.at("implementations").elements()) {
        const auto id = index(local.at("definition"));
        const auto found = definitions.find(id);
        if (found == definitions.end())
            throw TemplateGap({ { "status", "missing_definition" }, { "contract", local.at("contract") },
                                { "definition", id }, { "domain", result.domain } });
        result.implementations.push_back({ local.at("contract"), found->second, TemplateGuard::read(local.at("guard")) });
    }
    return result;
}

StructuredValue TemplateLibrary::document() const {
    StructuredValue result{
        {      "domain",                  domain },
        { "local_domain",           local_domain },
        { "implementations", StructuredValue::array() },
        {   "resources", StructuredValue::array() },
        { "definitions", StructuredValue::array() },
        {     "entries", StructuredValue::array() }
    };
    for (const auto & resource : resources) result["resources"].push_back(resource.document());
    for (const auto & definition : definitions) result["definitions"].push_back(definition->document());
    for (const auto & local : implementations)
        result["implementations"].push_back({ { "contract", local.contract }, { "definition", local.definition }, { "guard", local.guard.document() } });
    for (const auto & entry : entries) {
        auto observations = StructuredValue::array();
        for (const auto & point : entry.observations) observations.push_back(point.document());
        result["entries"].push_back({
            {       "action",            entry.action },
            {    "condition",         entry.condition },
            {        "frame",  entry.frame.document() },
            { "observations", std::move(observations) }
        });
    }
    return result;
}


} // namespace prologue
