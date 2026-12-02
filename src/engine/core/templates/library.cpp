#include "core/contracts/checked_duration.hpp"

#include "core/contracts/json.hpp"
#include "core/templates/library.hpp"

#include <map>
#include <utility>

#include "core/templates/selection.hpp"
#include "core/templates/guard.hpp"

namespace prologue {
namespace {

Result<TemplateReference> endpoint(const JsonCursor & owner, std::string_view name) {
    return parse_field(owner, name, read_template_reference);
}

Result<TemplateEdge> read_edge(const StructuredValue & value) {
    const JsonCursor row(value);
    auto decoded_source = endpoint(row, "source");
    if (!decoded_source) return std::unexpected(std::move(decoded_source.error()));
    auto decoded_target = endpoint(row, "target");
    if (!decoded_target) return std::unexpected(std::move(decoded_target.error()));
    auto decoded_kind = row.read<std::string>("kind").and_then(relation_kind);
    if (!decoded_kind) return std::unexpected(std::move(decoded_kind.error()));
    return TemplateEdge{*std::move(decoded_source), *std::move(decoded_target), *std::move(decoded_kind)};
}

Result<Expression> read_guard(const StructuredValue & value) {
    return require_linear_guard(value).and_then([&] { return Expression::parse(value); });
}

Result<std::map<std::string, Expression>> read_arguments(const JsonCursor & row) {
    const auto fields = row.as<StructuredValue::SortedObject>("arguments");
    if (!fields) return std::unexpected(fields.error());
    std::map<std::string, Expression> result;
    for (const auto & [name, expression] : **fields) {
        auto parsed = Expression::parse(expression);
        if (!parsed) return std::unexpected(std::move(parsed.error()));
        result.emplace(name, *std::move(parsed));
    }
    return result;
}

Result<void> validate_import_receipts(const StructuredValue & receipts, const StructuredValue & objects) {
    if (!receipts.is_array())
        return std::unexpected(Diagnostic{ErrorCode::invalid_value, "/import_receipts", "expected an array of import receipts"});
    for (std::size_t index = 0; index < receipts.size(); ++index) {
        const auto & row = receipts.elements()[index];
        const auto path = "/import_receipts/" + std::to_string(index);
        const auto * version = row.find("schema_version");
        if (!version || *version != StructuredValue(2) || row.size() != 7)
            return std::unexpected(Diagnostic{ErrorCode::invalid_value, path, "expected a version 2 import receipt"});
        for (const auto * key : {"source_library_digest", "source_entry_id", "target_binding_id", "interface_id",
                                 "certificate_digest", "imported_entry_id"}) {
            const auto * value = row.find(key);
            const auto * digest = value ? std::get_if<std::string>(&value->value) : nullptr;
            if (!digest || digest->size() != 64 || digest->find_first_not_of("0123456789abcdef") != std::string::npos)
                return std::unexpected(Diagnostic{ErrorCode::invalid_value, path + "/" + key, "expected a lowercase SHA-256 digest"});
        }
        const JsonCursor receipt(row, path);
        const auto entry_id = receipt.read<std::string>("imported_entry_id");
        if (!entry_id) return std::unexpected(entry_id.error());
        const auto frame_id = receipt.read<std::string>("target_binding_id");
        if (!frame_id) return std::unexpected(frame_id.error());
        const auto * entries = objects.find("entries");
        const auto * frames = objects.find("frames");
        const auto * entry = entries ? entries->find(*entry_id) : nullptr;
        const auto * frame = frames ? frames->find(*frame_id) : nullptr;
        const auto * linked_frame = entry ? entry->find("frame_id") : nullptr;
        const auto * linked_interface = entry ? entry->find("interface_id") : nullptr;
        const auto * pools = frame ? frame->find("pool_slots") : nullptr;
        if (!linked_frame || !linked_interface || *linked_frame != StructuredValue(*frame_id)
            || *linked_interface != *row.find("interface_id") || !pools || !pools->contains("rebinding"))
            return std::unexpected(Diagnostic{ErrorCode::invalid_reference, path, "import receipt has no matching local certified entry"});
    }
    return {};
}

} // namespace

Result<ObservedArguments> ObservedArguments::read(StructuredValue source) {
    if (!source.is_object()) return invalid_value("expected an observed parameter point");
    ObservedArguments point;
    if (const auto * inputs = source.find("member_inputs")) {
        if (!inputs->is_object()) return invalid_value("expected member input tables", "/member_inputs");
        for (const auto & [name, rows] : inputs->members()) {
            auto parameters = JsonCursor(rows, append_json_pointer("/member_inputs", name)).read<std::vector<Parameters>>();
            if (!parameters) return std::unexpected(std::move(parameters.error()));
            point.member_inputs.emplace(name, *std::move(parameters));
        }
    }
    if (const auto * extents = source.find("member_extents")) {
        if (!extents->is_array()) return invalid_value("expected member extents", "/member_extents");
        for (const auto & pair : extents->elements()) {
            if (!pair.is_array() || pair.size() != 2) return invalid_value("an observed member needs its context and new token counts");
            const JsonCursor row(pair, "/member_extents");
            const auto context = row.element(0).and_then([](const JsonCursor & field) { return field.read<std::int64_t>(); });
            if (!context) return std::unexpected(context.error());
            const auto added = row.element(1).and_then([](const JsonCursor & field) { return field.read<std::int64_t>(); });
            if (!added) return std::unexpected(added.error());
            if (*context < 0 || *added < 0) return invalid_value("an observed member needs nonnegative token counts", "/member_extents");
            point.member_extents.emplace_back(*context, *added);
        }
    }
    const JsonCursor arguments(source);
    const auto fields = arguments.as<StructuredValue::SortedObject>();
    if (!fields) return std::unexpected(fields.error());
    for (const auto & [name, value] : **fields) {
        if (name == "member_inputs" || name == "member_extents") continue;
        auto parameter = JsonCursor(value, append_json_pointer("", name)).read<std::int64_t>();
        if (!parameter) return std::unexpected(parameter.error());
        point.parameters.emplace(name, *parameter);
    }
    return point;
}

StructuredValue ObservedArguments::document() const {
    StructuredValue result = parameters;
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
    const auto observation_id = [](std::size_t index) { return "observed/" + std::to_string(index); };
    for (const auto & [context, added] : member_extents)
        members.push_back({{"id", observation_id(members.size())}, {"context_tokens", context}, {"new_tokens", added}});
    auto result = StructuredValue{{"members", std::move(members)}};
    for (const auto & [name, rows] : member_inputs) {
        auto input = StructuredValue::array();
        for (const auto & row : rows) {
            auto member = StructuredValue(row);
            member["id"] = observation_id(input.size());
            input.push_back(std::move(member));
        }
        result[name] = std::move(input);
    }
    return result;
}

StructuredValue TemplateGuard::document() const {
    auto rules = StructuredValue::array();
    for (const auto & rule : branches) rules.push_back(StructuredValue(rule.document()));
    return { { "branches", std::move(rules) }, { "extents", StructuredValue(extents.document()) } };
}

Result<TemplateGuard> TemplateGuard::read(const StructuredValue & source) {
    if (!source.is_object()) return invalid_value("expected a guard object", "/guard");
    if (auto checked = require_fields(source.members(), {"branches", "extents"}, "/guard"); !checked)
        return std::unexpected(std::move(checked.error()));
    const JsonCursor cursor(source, "/guard");
    auto extents = parse_field(cursor, "extents", read_guard);
    if (!extents) return std::unexpected(std::move(extents.error()));
    TemplateGuard result{{}, *std::move(extents)};
    if (auto branches = read_rows(cursor, "branches", result.branches, read_guard); !branches)
        return std::unexpected(std::move(branches.error()));
    return result;
}

Result<StateBindings> StateBindings::read(const StructuredValue & source) {
    const JsonCursor cursor(source);
    StateBindings result;
    if (auto kv = read_rows(cursor, "kv", result.kv, [](const StructuredValue & value) -> Result<KvBinding> {
        const JsonCursor row(value, "/kv");
        auto binding = [&]() -> Result<KvBinding> {
            auto decoded_pool = row.read<std::string>("pool");
            if (!decoded_pool) return std::unexpected(std::move(decoded_pool.error()));
            auto decoded_layer = row.read<std::int64_t>("layer");
            if (!decoded_layer) return std::unexpected(std::move(decoded_layer.error()));
            auto decoded_slice = parse_field(row, "slice", KvSlice::read);
            if (!decoded_slice) return std::unexpected(std::move(decoded_slice.error()));
            return KvBinding{*std::move(decoded_pool), *std::move(decoded_layer), *std::move(decoded_slice)};
        }();
        if (binding && binding->layer < 0) return invalid_value("KV binding requires a nonnegative layer", "/kv/layer");
        return binding;
    }); !kv) return std::unexpected(std::move(kv.error()));
    auto slots = cursor.read<std::vector<std::string>>("slots");
    if (!slots) return std::unexpected(std::move(slots.error()));
    result.slots = *std::move(slots);
    return result;
}

StructuredValue StateBindings::document() const {
    StructuredValue result{{ "kv", StructuredValue::array() }, { "slots", slots }};
    for (const auto & value : kv)
        result["kv"].push_back({{ "pool", value.pool }, { "layer", value.layer }, { "slice", value.slice.document() }});
    return result;
}

Result<TemplateReference> read_template_reference(const StructuredValue & source) {
    const JsonCursor node(source);
    const auto ordinal = [](const JsonCursor & cursor) -> Result<std::size_t> {
        const auto number = cursor.as<std::int64_t>();
        if (!number) return std::unexpected(number.error());
        if (!std::in_range<std::size_t>(**number))
            return std::unexpected(Diagnostic{ErrorCode::invalid_value, cursor.pointer(), "invalid endpoint index"});
        return static_cast<std::size_t>(**number);
    };
    const auto event = node.field("event").and_then(ordinal);
    if (!event) return std::unexpected(event.error());
    const auto child = node.field("child");
    if (!child) return std::unexpected(child.error());
    const auto imported = node.field("imported").and_then([](const JsonCursor & field) { return field.as<bool>(); });
    if (!imported) return std::unexpected(imported.error());
    if (child->value().is_null()) {
        if (**imported) return ImportedSlotRef{*event};
        return LocalEventRef{*event};
    }
    if (**imported)
        return std::unexpected(Diagnostic{ErrorCode::invalid_value, "/child", "an imported endpoint cannot name a child"});
    return ordinal(*child).transform([&](std::size_t slot) -> TemplateReference { return ChildExportRef{*event, slot}; });
}

StructuredValue reference_document(const TemplateReference & reference) {
    return std::visit(Overloaded{
        [](LocalEventRef local) -> StructuredValue { return {{"event", wire_ordinal(local.event)}, {"child", nullptr}, {"imported", false}}; },
        [](ImportedSlotRef imported) -> StructuredValue { return {{"event", wire_ordinal(imported.slot)}, {"child", nullptr}, {"imported", true}}; },
        [](ChildExportRef child) -> StructuredValue { return {{"event", wire_ordinal(child.event)}, {"child", wire_ordinal(child.child)}, {"imported", false}}; },
    }, reference);
}

Result<PositiveRepeat> bind_repeat(const RepeatSpec & repeat, const Parameters & parameters) {
    return std::visit(Overloaded{
        [](FixedRepeat fixed) -> Result<PositiveRepeat> { return fixed.count; },
        [&](const SymbolicRepeat & symbolic) {
            return symbolic.expression.evaluate_checked(parameters).and_then(
                [](std::int64_t count) { return PositiveRepeat::make(count); });
        },
    }, repeat);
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
    result["event"] = reference_document(event);
    if (rendezvous) result["rendezvous"] = reference_document(*rendezvous);
    if (wait)
        result["wait"] = {
            { "resource", wire_ordinal(wait->resource) },
            {    "begin", reference_document(wait->begin) }
        };
    return result;
}

StructuredValue InterfacePort::document() const {
    StructuredValue result{{"name", name}, {"direction", direction_name(direction)}, {"use", port_use_name(use)},
                           {"relation", relation_name(relation)}, {"event", wire_ordinal(event)},
                           {"tensor", tensor ? tensor->document() : StructuredValue(nullptr)}};
    if (wait) result["wait"] = {{"resource", wire_ordinal(wait->resource)}, {"begin", wire_ordinal(wait->begin)}};
    if (rendezvous) result["rendezvous"] = wire_ordinal(*rendezvous);
    return result;
}

Result<TemplateInterface> TemplateInterface::read(const JsonCursor & cursor) {
    auto result = [&]() -> Result<TemplateInterface> {
        auto decoded_role = cursor.read<std::string>("role");
        if (!decoded_role) return std::unexpected(std::move(decoded_role.error()));
        auto decoded_implementation = cursor.read<std::string>("implementation");
        if (!decoded_implementation) return std::unexpected(std::move(decoded_implementation.error()));
        auto decoded_parameters = cursor.read<std::set<std::string>>("parameters");
        if (!decoded_parameters) return std::unexpected(std::move(decoded_parameters.error()));
        auto decoded_fixed = cursor.read<std::set<std::string>>("fixed");
        if (!decoded_fixed) return std::unexpected(std::move(decoded_fixed.error()));
        auto decoded_imports = cursor.read<std::vector<std::size_t>>("imports");
        if (!decoded_imports) return std::unexpected(std::move(decoded_imports.error()));
        auto decoded_exports = cursor.read<std::vector<std::size_t>>("exports");
        if (!decoded_exports) return std::unexpected(std::move(decoded_exports.error()));
        auto decoded_boundaries = cursor.read<std::vector<std::size_t>>("boundaries");
        if (!decoded_boundaries) return std::unexpected(std::move(decoded_boundaries.error()));
        return TemplateInterface{*std::move(decoded_role), *std::move(decoded_implementation), *std::move(decoded_parameters), *std::move(decoded_fixed), {},
            *std::move(decoded_imports), *std::move(decoded_exports), *std::move(decoded_boundaries), {}, {}};
    }();
    if (!result) return result;
    if (auto resources = read_rows(cursor, "resources", result->resources, ResourceClass::read); !resources)
        return std::unexpected(std::move(resources.error()));
    if (auto ports = read_rows(cursor, "ports", result->ports, [](const StructuredValue & value) -> Result<InterfacePort> {
        const JsonCursor row(value, "/ports");
        auto port = [&]() -> Result<InterfacePort> {
            auto decoded_name = row.read<std::string>("name");
            if (!decoded_name) return std::unexpected(std::move(decoded_name.error()));
            auto decoded_direction = row.read<std::string>("direction").and_then(direction_kind);
            if (!decoded_direction) return std::unexpected(std::move(decoded_direction.error()));
            auto decoded_use = row.read<std::string>("use").and_then(port_use);
            if (!decoded_use) return std::unexpected(std::move(decoded_use.error()));
            auto decoded_relation = row.read<std::string>("relation").and_then(relation_kind);
            if (!decoded_relation) return std::unexpected(std::move(decoded_relation.error()));
            auto decoded_event = row.read<std::size_t>("event");
            if (!decoded_event) return std::unexpected(std::move(decoded_event.error()));
            return InterfacePort{*std::move(decoded_name), *std::move(decoded_direction), *std::move(decoded_use),
                *std::move(decoded_relation), *std::move(decoded_event), std::nullopt};
        }();
        if (!port) return port;
        const auto tensor = row.field("tensor");
        if (!tensor) return std::unexpected(tensor.error());
        if (!tensor->value().is_null()) {
            auto parsed = TensorRule::read(tensor->value());
            if (!parsed) return std::unexpected(std::move(parsed.error()));
            port->tensor = *std::move(parsed);
        }
        if (const auto * wait = value.find("wait")) {
            const JsonCursor fields(*wait);
            const auto parsed = [&]() -> Result<StreamWait<std::size_t>> {
                auto decoded_resource = fields.read<std::size_t>("resource");
                if (!decoded_resource) return std::unexpected(std::move(decoded_resource.error()));
                auto decoded_begin = fields.read<std::size_t>("begin");
                if (!decoded_begin) return std::unexpected(std::move(decoded_begin.error()));
                return StreamWait<std::size_t>{*std::move(decoded_resource), *std::move(decoded_begin)};
            }();
            if (!parsed) return std::unexpected(parsed.error());
            port->wait = *parsed;
        }
        if (value.contains("rendezvous")) {
            const auto ready = row.read<std::size_t>("rendezvous");
            if (!ready) return std::unexpected(ready.error());
            port->rendezvous = *ready;
        }
        return port;
    }); !ports) return std::unexpected(std::move(ports.error()));
    const auto causal = cursor.field("causality");
    if (!causal) return std::unexpected(causal.error());
    const auto rows = causal->as<StructuredValue::Array>();
    if (!rows) return std::unexpected(rows.error());
    result->causality.reserve((**rows).size());
    for (std::size_t index = 0; index < (**rows).size(); ++index) {
        const auto row = causal->element(index);
        const auto pair = row->as<StructuredValue::Array>();
        if (!pair || (**pair).size() != 2) return invalid_value("expected an array of length 2", row->pointer());
        const auto ordinal = [](const JsonCursor & field) { return field.read<std::size_t>(); };
        const auto from = row->element(0).and_then(ordinal);
        if (!from) return std::unexpected(from.error());
        const auto to = row->element(1).and_then(ordinal);
        if (!to) return std::unexpected(to.error());
        result->causality.emplace_back(*from, *to);
    }
    return result;
}

StructuredValue TemplateInterface::document() const {
    StructuredValue result{
        {           "role",                    role },
        { "implementation",          implementation },
        {     "parameters",              parameters },
        {          "fixed",                   fixed },
        {        "imports", wire_ordinals(imports) },
        {        "exports", wire_ordinals(exports) },
        {     "boundaries", wire_ordinals(boundaries) },
        {          "ports", StructuredValue::array() },
        {      "causality", StructuredValue::array() },
        {      "resources", StructuredValue::array() }
    };
    for (const auto & resource : resources) result["resources"].push_back(resource.document());
    for (const auto & port : ports) result["ports"].push_back(port.document());
    for (const auto & [from, to] : causality)
        result["causality"].push_back(StructuredValue::array({wire_ordinal(from), wire_ordinal(to)}));
    return result;
}

Result<TemplateDefinition> TemplateDefinition::read(const StructuredValue & source, std::string pointer) {
    if (!source.is_object()) return invalid_value("expected a definition object", pointer);
    if (auto checked = require_fields(source.members(),
            {"role", "implementation", "parameters", "fixed", "events", "imports", "exports", "slot_accesses",
             "kv_accesses", "resources", "work", "edges", "ports", "children", "map_members", "member_edges",
             "empty_members_no_effects"}, pointer); !checked)
        return std::unexpected(std::move(checked.error()));
    const JsonCursor cursor(source, std::move(pointer));
    TemplateDefinition result;
    for (const auto & [name, target] : {std::pair{"role", &result.role}, std::pair{"implementation", &result.implementation}}) {
        auto text = cursor.read<std::string>(name);
        if (!text) return std::unexpected(std::move(text.error()));
        *target = *std::move(text);
    }
    for (const auto & [name, target] : {std::pair{"parameters", &result.parameters}, std::pair{"fixed", &result.fixed}}) {
        auto names = cursor.read<std::set<std::string>>(name);
        if (!names) return std::unexpected(std::move(names.error()));
        *target = *std::move(names);
    }
    if (const auto * map = source.find("map_members")) {
        auto compiled = MapMembers::read(*map);
        if (!compiled) return std::unexpected(std::move(compiled.error()));
        result.map_members = *std::move(compiled);
    }
    const auto empty = cursor.read_or("empty_members_no_effects", false);
    if (!empty) return std::unexpected(empty.error());
    result.empty_members_no_effects = *empty;
    for (const auto & [name, target] : {std::pair{"events", &result.events}, std::pair{"imports", &result.imports}}) {
        auto ordinals = cursor.read<std::vector<std::size_t>>(name);
        if (!ordinals) return std::unexpected(std::move(ordinals.error()));
        *target = *std::move(ordinals);
    }
    if (auto exports = read_rows(cursor, "exports", result.exports, read_template_reference); !exports)
        return std::unexpected(std::move(exports.error()));
    if (auto accesses = read_rows(cursor, "slot_accesses", result.slot_accesses, [](const StructuredValue & value) -> Result<TemplateSlotAccess> {
        const JsonCursor row(value, "/definitions/slot_accesses");
        auto decoded_field = row.read<std::string>("field");
        if (!decoded_field) return std::unexpected(std::move(decoded_field.error()));
        auto decoded_access = row.read<std::string>("access").and_then(state_access);
        if (!decoded_access) return std::unexpected(std::move(decoded_access.error()));
        auto decoded_members = row.read<std::string>("members");
        if (!decoded_members) return std::unexpected(std::move(decoded_members.error()));
        auto decoded_start = endpoint(row, "start");
        if (!decoded_start) return std::unexpected(std::move(decoded_start.error()));
        auto decoded_finish = endpoint(row, "finish");
        if (!decoded_finish) return std::unexpected(std::move(decoded_finish.error()));
        auto decoded_publication = row.read_or("publication", std::string{});
        if (!decoded_publication) return std::unexpected(std::move(decoded_publication.error()));
        return TemplateSlotAccess{*std::move(decoded_field), *std::move(decoded_access), *std::move(decoded_members),
            *std::move(decoded_start), *std::move(decoded_finish), *std::move(decoded_publication)};
    }); !accesses) return std::unexpected(std::move(accesses.error()));
    if (auto accesses = read_rows(cursor, "kv_accesses", result.kv_accesses, [](const StructuredValue & value) -> Result<TemplateKvAccess> {
        const JsonCursor row(value, "/definitions/kv_accesses");
        auto decoded_access = row.read<std::string>("access").and_then(state_access);
        if (!decoded_access) return std::unexpected(std::move(decoded_access.error()));
        auto decoded_rule = parse_field(row, "rule", TokenRangeRule::read);
        if (!decoded_rule) return std::unexpected(std::move(decoded_rule.error()));
        auto decoded_start = endpoint(row, "start");
        if (!decoded_start) return std::unexpected(std::move(decoded_start.error()));
        auto decoded_finish = endpoint(row, "finish");
        if (!decoded_finish) return std::unexpected(std::move(decoded_finish.error()));
        return TemplateKvAccess{*std::move(decoded_access), *std::move(decoded_rule),
            *std::move(decoded_start), *std::move(decoded_finish)};
    }); !accesses) return std::unexpected(std::move(accesses.error()));
    if (auto resources = read_rows(cursor, "resources", result.resources, ResourceClass::read); !resources)
        return std::unexpected(std::move(resources.error()));

    if (auto work = read_rows(cursor, "work", result.work, [](const StructuredValue & value) -> Result<TemplateWork> {
        const JsonCursor row(value, "/definitions/work");
        if (!value.is_object()) return invalid_value("expected work object", row.pointer());
        if (auto checked = require_fields(value.members(), {"resource", "kind", "start", "finish", "copy", "repeat_count", "repeat"},
                                          row.pointer()); !checked)
            return std::unexpected(std::move(checked.error()));
        const auto * repeat = value.find("repeat");
        if (repeat && value.contains("repeat_count")) return invalid_value("repeat cannot have two declarations", "/definitions/work/repeat");
        const auto read_repeat = [&]() -> Result<RepeatSpec> {
            if (repeat) return Expression::parse(*repeat).transform([](Expression expression) -> RepeatSpec {
                return SymbolicRepeat{std::move(expression)};
            });
            return row.read_or<std::int64_t>("repeat_count", 1).and_then(
                [](std::int64_t count) { return PositiveRepeat::make(count); }).transform(
                [](PositiveRepeat count) -> RepeatSpec { return FixedRepeat{count}; });
        };
        auto decoded_resource = row.read<std::size_t>("resource");
        if (!decoded_resource) return std::unexpected(std::move(decoded_resource.error()));
        auto decoded_kind = row.read<std::string>("kind").and_then(work_kind);
        if (!decoded_kind) return std::unexpected(std::move(decoded_kind.error()));
        auto decoded_start = endpoint(row, "start");
        if (!decoded_start) return std::unexpected(std::move(decoded_start.error()));
        auto decoded_finish = endpoint(row, "finish");
        if (!decoded_finish) return std::unexpected(std::move(decoded_finish.error()));
        auto decoded_value = TensorCopy::read(value);
        if (!decoded_value) return std::unexpected(std::move(decoded_value.error()));
        auto decoded_field_6 = read_repeat();
        if (!decoded_field_6) return std::unexpected(std::move(decoded_field_6.error()));
        return TemplateWork{*std::move(decoded_resource), *std::move(decoded_kind), *std::move(decoded_start),
            *std::move(decoded_finish), *std::move(decoded_value), *std::move(decoded_field_6)};
    }); !work) return std::unexpected(std::move(work.error()));
    if (auto edges = read_rows(cursor, "edges", result.edges, read_edge); !edges)
        return std::unexpected(std::move(edges.error()));
    if (source.contains("member_edges")) {
        if (auto edges = read_rows(cursor, "member_edges", result.member_edges, [](const StructuredValue & value) -> Result<MemberEdge> {
            const JsonCursor row(value, "/definitions/member_edges");
            if (!value.is_object()) return invalid_value("expected member edge object", row.pointer());
            if (auto checked = require_fields(value.members(), {"source", "target", "kind", "adjacent"}, row.pointer()); !checked)
                return std::unexpected(std::move(checked.error()));
            auto decoded_value = read_edge(value);
            if (!decoded_value) return std::unexpected(std::move(decoded_value.error()));
            auto decoded_adjacent = row.read<bool>("adjacent");
            if (!decoded_adjacent) return std::unexpected(std::move(decoded_adjacent.error()));
            return MemberEdge{*std::move(decoded_value), *std::move(decoded_adjacent)};
        }); !edges) return std::unexpected(std::move(edges.error()));
    }

    if (auto ports = read_rows(cursor, "ports", result.ports, [](const StructuredValue & value) -> Result<TemplatePort> {
        const JsonCursor row(value, "/definitions/ports");
        auto boundary = [&]() -> Result<TemplatePort> {
            auto decoded_name = row.read<std::string>("name");
            if (!decoded_name) return std::unexpected(std::move(decoded_name.error()));
            auto decoded_direction = row.read<std::string>("direction").and_then(direction_kind);
            if (!decoded_direction) return std::unexpected(std::move(decoded_direction.error()));
            auto decoded_use = row.read<std::string>("use").and_then(port_use);
            if (!decoded_use) return std::unexpected(std::move(decoded_use.error()));
            auto decoded_relation = row.read<std::string>("relation").and_then(relation_kind);
            if (!decoded_relation) return std::unexpected(std::move(decoded_relation.error()));
            auto decoded_event = endpoint(row, "event");
            if (!decoded_event) return std::unexpected(std::move(decoded_event.error()));
            return TemplatePort{*std::move(decoded_name), *std::move(decoded_direction), *std::move(decoded_use),
                *std::move(decoded_relation), *std::move(decoded_event), std::nullopt};
        }();
        if (!boundary) return boundary;
        if (const auto * field = value.find("wait")) {
            const JsonCursor wait(*field);
            const auto parsed = [&]() -> Result<StreamWait<TemplateReference>> {
                auto decoded_resource = wait.read<std::size_t>("resource");
                if (!decoded_resource) return std::unexpected(std::move(decoded_resource.error()));
                auto decoded_begin = endpoint(wait, "begin");
                if (!decoded_begin) return std::unexpected(std::move(decoded_begin.error()));
                return StreamWait<TemplateReference>{*std::move(decoded_resource), *std::move(decoded_begin)};
            }();
            if (!parsed) return std::unexpected(parsed.error());
            boundary->wait = *parsed;
        }
        const auto tensor = row.field("tensor");
        if (!tensor) return std::unexpected(tensor.error());
        if (!tensor->value().is_null()) {
            auto rule = TensorRule::read(tensor->value());
            if (!rule) return std::unexpected(std::move(rule.error()));
            boundary->tensor = *std::move(rule);
        }
        if (value.contains("rendezvous")) {
            auto reference = endpoint(row, "rendezvous");
            if (!reference) return std::unexpected(std::move(reference.error()));
            boundary->rendezvous = *reference;
        }
        return boundary;
    }); !ports) return std::unexpected(std::move(ports.error()));
    const auto children = cursor.field("children");
    if (!children) return std::unexpected(children.error());
    const auto slots = children->as<StructuredValue::Array>();
    if (!slots) return std::unexpected(slots.error());
    result.children.reserve((**slots).size());
    for (std::size_t index = 0; index < (**slots).size(); ++index) {
        const JsonCursor row((**slots)[index], append_json_pointer(children->pointer(), std::to_string(index)));
        auto call = [&]() -> Result<TemplateCall> {
            auto decoded_contract = row.field("contract").and_then(TemplateInterface::read);
            if (!decoded_contract) return std::unexpected(std::move(decoded_contract.error()));
            auto decoded_row = read_arguments(row);
            if (!decoded_row) return std::unexpected(std::move(decoded_row.error()));
            return TemplateCall{*std::move(decoded_contract), *std::move(decoded_row), {}};
        }();
        if (!call) return std::unexpected(call.error());
        if (const auto * field = row.value().find("row_call")) {
            auto binding = RowCall::read(*field);
            if (!binding) return std::unexpected(std::move(binding.error()));
            call->row = std::make_shared<const RowCall>(*std::move(binding));
        }
        if (auto imports = read_rows(row, "imports", call->imports, read_template_reference); !imports)
            return std::unexpected(std::move(imports.error()));
        result.children.push_back(*std::move(call));
    }
    return result;
}

StructuredValue TemplateDefinition::graph_document() const {
    StructuredValue result{
        {           "role",                    role },
        { "implementation",          implementation },
        {          "fixed",                   fixed },
        {         "events", wire_ordinals(events) },
        {        "imports", wire_ordinals(imports) },
        {        "exports", StructuredValue::array() },
        {      "resources", StructuredValue::array() },
        {           "work", StructuredValue::array() },
        {          "edges", StructuredValue::array() },
        {          "ports", StructuredValue::array() }
    };
    if (map_members) result["map_members"] = map_members->document();
    if (empty_members_no_effects) result["empty_members_no_effects"] = true;
    if (!member_edges.empty()) {
        auto links = StructuredValue::array();
        for (const auto & link : member_edges)
            links.push_back({{"source", reference_document(link.edge.source)}, {"target", reference_document(link.edge.target)},
                             {"kind", relation_name(link.edge.kind)}, {"adjacent", link.adjacent}});
        result["member_edges"] = std::move(links);
    }
    result["slot_accesses"] = StructuredValue::array();
    for (const auto & access : slot_accesses) {
        result["slot_accesses"].push_back({
            {   "field",                     access.field },
            {  "access", state_access_name(access.access) },
            { "members",                   access.members },
            {   "start",          reference_document(access.start) },
            {  "finish",         reference_document(access.finish) }
        });

        if (!access.publication.empty()) result["slot_accesses"].elements().back()["publication"] = access.publication;
    }
    result["kv_accesses"] = StructuredValue::array();
    for (const auto & endpoint : exports) result["exports"].push_back(reference_document(endpoint));
    for (const auto & access : kv_accesses)
        result["kv_accesses"].push_back({
            { "access", state_access_name(access.access) },
            {   "rule",           access.rule.document() },
            {  "start",          reference_document(access.start) },
            { "finish",         reference_document(access.finish) }
        });
    for (const auto & resource : resources) result["resources"].push_back(resource.document());
    for (const auto & piece : work) {
        result["work"].push_back({
            { "resource", wire_ordinal(piece.resource) },
            {     "kind",   work_name(piece.kind) },
            {    "start",  reference_document(piece.start) },
            {   "finish", reference_document(piece.finish) }
        });

        std::visit(Overloaded{
            [&](FixedRepeat repeats) {
                if (repeats.count.value() != 1) result["work"].elements().back()["repeat_count"] = repeats.count.value();
            },
            [&](const SymbolicRepeat & symbolic) { result["work"].elements().back()["repeat"] = symbolic.expression.document(); },
        }, piece.repeat);
        if (piece.copy) result["work"].elements().back()["copy"] = piece.copy->document();
    }
    for (const auto & edge : edges)
        result["edges"].push_back({
            { "source",   reference_document(edge.source) },
            { "target",   reference_document(edge.target) },
            {   "kind", relation_name(edge.kind) }
        });

    for (const auto & port : ports) result["ports"].push_back(port.document());
    return result;
}

StructuredValue TemplateDefinition::document() const {
    auto result = graph_document();
    result["parameters"] = parameters;
    result["children"] = StructuredValue::array();
    for (const auto & child : children) {
        StructuredValue arguments = StructuredValue::object();
        for (const auto & [name, expression] : child.arguments) arguments[name] = StructuredValue(expression.document());
        auto imports_json = StructuredValue::array();
        for (const auto & imported : child.imports) imports_json.push_back(reference_document(imported));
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

Result<TensorBinding> read_tensor_binding(const StructuredValue & source) {
    const JsonCursor row(source);
    auto result = [&]() -> Result<TensorBinding> {
        auto decoded_value = row.read<std::string>("value");
        if (!decoded_value) return std::unexpected(std::move(decoded_value.error()));
        auto decoded_storage = row.read<std::string>("storage");
        if (!decoded_storage) return std::unexpected(std::move(decoded_storage.error()));
        auto decoded_version = row.read<std::int64_t>("version");
        if (!decoded_version) return std::unexpected(std::move(decoded_version.error()));
        auto decoded_external = row.read<bool>("external");
        if (!decoded_external) return std::unexpected(std::move(decoded_external.error()));
        auto decoded_buffer = row.read<std::string>("buffer");
        if (!decoded_buffer) return std::unexpected(std::move(decoded_buffer.error()));
        return TensorBinding{*std::move(decoded_value), *std::move(decoded_storage), *std::move(decoded_version),
            *std::move(decoded_external), std::nullopt, *std::move(decoded_buffer)};
    }();
    if (!result) return result;
    const auto writer = row.field("writer");
    if (!writer) return std::unexpected(writer.error());
    if (!writer->value().is_null()) {
        auto path = writer->read<std::vector<std::size_t>>();
        if (!path) return std::unexpected(std::move(path.error()));
        result->writer = *std::move(path);
    }
    return result;
}

Result<SelectionOutcome<TemplateFrame>> read_frame(const StructuredValue & source, const std::map<std::size_t, std::size_t> & definitions,
                                 std::string_view action, const StructuredValue & call_site, const StructuredValue & domain,
                                 const std::string & pointer) {
    if (!source.is_object()) return invalid_value("expected a frame object", pointer);
    if (auto checked = require_fields(source.members(), {"definition", "guard", "communication", "site", "bindings", "constants", "resources",
                                       "allocations", "state", "state_slots", "state_input", "tensors", "children", "pool_generations",
                                       "rebinding"}, "/frame"); !checked)
        return std::unexpected(std::move(checked.error()));
    const JsonCursor row(source, pointer);
    const auto id = row.read<std::size_t>("definition");
    if (!id) return std::unexpected(id.error());
    auto site = row.read<std::string>("site");
    if (!site) return std::unexpected(std::move(site.error()));
    const auto found = definitions.find(*id);
    if (found == definitions.end())
        return SelectionGap{{{"status", "missing_definition"}, {"action", action}, {"call", call_site},
                             {"site", *site}, {"definition", wire_ordinal(*id)}, {"domain", domain}}, pointer + "/definition"};

    TemplateFrame result;
    result.definition = found->second;
    result.site = *std::move(site);
    auto guard = parse_field(row, "guard", TemplateGuard::read);
    if (!guard) return std::unexpected(std::move(guard.error()));
    result.guard = *std::move(guard);
    if (const auto * group = source.find("communication")) {
        if (!group->is_object()) return invalid_value("invalid optional frame field", pointer + "/communication");
        auto parsed = CommunicationGroup::read(*group);
        if (!parsed) return std::unexpected(std::move(parsed.error()));
        result.communication = *std::move(parsed);
    }
    auto bindings = row.read<StructuredValue>("bindings");
    if (!bindings) return std::unexpected(std::move(bindings.error()));
    result.bindings = *std::move(bindings);
    auto constants = row.read<Parameters>("constants");
    if (!constants) return std::unexpected(std::move(constants.error()));
    result.constants = *std::move(constants);
    auto resources = row.read<std::vector<std::size_t>>("resources");
    if (!resources) return std::unexpected(std::move(resources.error()));
    result.resources = *std::move(resources);
    auto allocations = row.read_or("allocations", std::set<std::string>{});
    if (!allocations) return std::unexpected(std::move(allocations.error()));
    result.allocations = *std::move(allocations);
    auto state = parse_field(row, "state", StateBindings::read);
    if (!state) return std::unexpected(std::move(state.error()));
    result.state = *std::move(state);
    auto generations = row.read_or("pool_generations", Parameters{});
    if (!generations) return std::unexpected(std::move(generations.error()));
    result.pool_generations = *std::move(generations);
    if (const auto * certificate = source.find("rebinding")) {
        if (!certificate->is_object()) return invalid_value("invalid optional frame field", pointer + "/rebinding");
        auto parsed = RebindingCertificate::read(*certificate);
        if (!parsed) return std::unexpected(std::move(parsed.error()));
        result.rebinding = *std::move(parsed);
    }
    if (source.contains("state_slots")) {
        if (auto slots = read_rows(row, "state_slots", result.state_slots, StateSlot::read); !slots)
            return std::unexpected(std::move(slots.error()));
    }
    if (const auto * input = source.find("state_input"); input && !input->is_null()) {
        auto name = row.read<std::string>("state_input");
        if (!name) return std::unexpected(std::move(name.error()));
        result.state_input = *std::move(name);
    }
    if (auto tensors = read_rows(row, "tensors", result.tensors, [](const StructuredValue & value) -> Result<std::optional<TensorBinding>> {
        if (value.is_null()) return std::nullopt;
        return read_tensor_binding(value).transform([](TensorBinding parsed) { return std::optional(std::move(parsed)); });
    }); !tensors) return std::unexpected(std::move(tensors.error()));
    const auto children = row.as<StructuredValue::Array>("children");
    if (!children) return std::unexpected(children.error());
    for (const auto & child : **children) {
        auto parsed = read_frame(child, definitions, action, call_site, domain,
                                 pointer + "/children/" + std::to_string(result.children.size()));
        if (!parsed) return parsed;
        if (auto * gap = std::get_if<SelectionGap>(&*parsed)) return std::move(*gap);
        result.children.push_back(std::move(*std::get_if<TemplateFrame>(&*parsed)));
    }
    return result;
}

} // namespace

StructuredValue TensorBinding::document() const {
    return {{ "value", value }, { "storage", storage }, { "version", version }, { "external", external }, { "buffer", buffer },
            { "writer", writer ? wire_ordinals(*writer) : StructuredValue(nullptr) }};
}

StructuredValue TemplateFrame::pool_document() const {
    StructuredValue result{
        {      "guard",        guard.document() },
        {       "site",                    site },
        {   "bindings",                bindings },
        {  "constants",               constants },
        {  "resources", wire_ordinals(resources) },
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
    if (!pool_generations.empty()) result["pool_generations"] = pool_generations;
    if (rebinding) result["rebinding"] = rebinding->document();
    return result;
}

StructuredValue TemplateFrame::document() const {
    auto result = pool_document();
    result["definition"] = wire_ordinal(definition);
    if (communication) result["communication"] = communication->document();
    result["children"] = StructuredValue::array();
    for (const auto & child : children) result["children"].push_back(child.document());
    return result;
}

Result<TemplateLibrary> TemplateLibrary::read(const StructuredValue & source, const StructuredValue * published_header,
                                              const DefinitionLoader & load_definition) {
    auto parsed = read_result(source, published_header, load_definition);
    if (!parsed) return std::unexpected(std::move(parsed.error()));
    if (auto * library = std::get_if<TemplateLibrary>(&*parsed)) return std::move(*library);
    return std::unexpected(Diagnostic{ErrorCode::invalid_reference, std::get<SelectionGap>(*parsed).pointer, "template selection failed"});
}

Result<SelectionOutcome<TemplateLibrary>> TemplateLibrary::read_result(const StructuredValue & source,
    const StructuredValue * published_header, const DefinitionLoader & load_definition) {
    const JsonCursor row(source);
    if (const auto * version = source.find("schema_version")) {
        if (published_header || load_definition || *version != StructuredValue(2))
            return std::unexpected(Diagnostic{ErrorCode::unsupported_version, "/schema_version", "unsupported template library version"});
        const auto kind = row.read<std::string>("kind");
        if (!kind) return std::unexpected(kind.error());
        if (*kind != "template_library") return invalid_value("expected a template library", "/kind");
        const auto projection = row.field("bindings").and_then([](const JsonCursor & node) { return node.field("legacy_projection"); });
        if (!projection) return std::unexpected(projection.error());
        auto result = decode(projection->value(), nullptr, {}, projection->pointer());
        if (!result) return result;
        const auto definitions = row.field("objects").and_then([](const JsonCursor & objects) {
            return objects.field("definitions");
        });
        if (!definitions) return std::unexpected(definitions.error());
        const auto table = definitions->as<StructuredValue::SortedObject>();
        if (!table) return std::unexpected(table.error());
        for (const auto & [id, body] : **table) {
            const JsonCursor definition(body, append_json_pointer(definitions->pointer(), id));
            const auto slots = definition.field("child_slots");
            if (!slots) return std::unexpected(slots.error());
            const auto children = slots->as<StructuredValue::Array>();
            if (!children) return std::unexpected(children.error());
            for (std::size_t index = 0; index < (**children).size(); ++index) {
                const auto contract = slots->element(index).and_then([](const JsonCursor & slot) { return slot.field("contract"); });
                if (!contract) return std::unexpected(contract.error());
                if (auto parsed = TemplateInterface::read(*contract); !parsed)
                    return std::unexpected(std::move(parsed.error()));
            }
        }
        auto * library = std::get_if<TemplateLibrary>(&*result);
        if (!library) return result;
        auto receipts = row.read<StructuredValue>("import_receipts");
        if (!receipts) return std::unexpected(std::move(receipts.error()));
        library->import_receipts = *std::move(receipts);
        if (auto valid = library->validate_observations(); !valid) return std::unexpected(std::move(valid.error()));
        auto gap = library->selection_problem();
        if (!gap) return std::unexpected(std::move(gap.error()));
        if (*gap) return std::move(**gap);
        const auto digest = row.read<std::string>("sglang_contract_digest");
        if (!digest) return std::unexpected(digest.error());
        auto normalized = library->addressed_document(*digest);
        if (!normalized) return std::unexpected(std::move(normalized.error()));
        const auto objects = JsonCursor(*normalized).field("objects");
        if (!objects) return std::unexpected(objects.error());
        if (auto imports = validate_import_receipts(library->import_receipts, objects->value()); !imports)
            return std::unexpected(std::move(imports.error()));
        if (*normalized != source)
            return std::unexpected(Diagnostic{ErrorCode::invalid_reference, "/objects", "template objects do not match their addresses"});
        return result;
    }
    auto result = decode(source, published_header, load_definition);
    if (!result) return result;
    auto * library = std::get_if<TemplateLibrary>(&*result);
    if (!library) return result;
    if (auto valid = library->validate_observations(); !valid) return std::unexpected(std::move(valid.error()));
    auto gap = library->selection_problem();
    if (!gap) return std::unexpected(std::move(gap.error()));
    if (*gap) return std::move(**gap);
    return result;
}

Result<SelectionOutcome<TemplateLibrary>> TemplateLibrary::decode(const StructuredValue & source,
    const StructuredValue * published_header, const DefinitionLoader & load_definition, const std::string & prefix) {
    TemplateLibrary result;
    const JsonCursor header(published_header ? *published_header : source);
    const JsonCursor row(source, prefix);
    auto domain = header.read<StructuredValue>("domain");
    if (!domain) return std::unexpected(std::move(domain.error()));
    result.domain = *std::move(domain);
    auto local_domain = header.read<StructuredValue>("local_domain");
    if (!local_domain) return std::unexpected(std::move(local_domain.error()));
    result.local_domain = *std::move(local_domain);
    if (auto resources = read_rows(header, "resources", result.resources, Resource::read); !resources)
        return std::unexpected(std::move(resources.error()));

    std::map<std::size_t, std::size_t> definitions;
    const auto bodies = row.as<StructuredValue::Array>("definitions");
    if (!bodies) return std::unexpected(bodies.error());
    for (const auto & definition : **bodies) {
        const auto position = result.definitions.size();
        auto id = position;
        if (published_header) {
            auto parsed = JsonCursor(definition, "/definitions").read<std::size_t>("id");
            if (!parsed) return std::unexpected(std::move(parsed.error()));
            id = *parsed;
        }
        if (!definitions.emplace(id, position).second) return invalid_value("duplicate published template definition id", "/definitions");
        const auto at = prefix + "/definitions/" + std::to_string(position);
        const auto parse = [&](const StructuredValue & value) {
            return load_definition ? load_definition(value, at) : TemplateDefinition::read(value, at).and_then(TemplateDefinition::freeze);
        };
        auto loaded = [&] {
            if (!published_header) return parse(definition);
            StructuredValue::SortedObject body;
            for (const auto & [name, value] : definition.members())
                if (name != "id") body.emplace(name, value);
            return parse(StructuredValue(std::move(body)));
        }();
        if (!loaded) return std::unexpected(std::move(loaded.error()));
        result.definitions.push_back(*std::move(loaded));
    }

    const auto entries = row.as<StructuredValue::Array>("entries");
    if (!entries) return std::unexpected(entries.error());
    for (const auto & record : **entries) {
        const auto pointer = "/entries/" + std::to_string(result.entries.size());
        const JsonCursor entry(record, pointer);
        auto action = entry.read<std::string>("action");
        if (!action) return std::unexpected(std::move(action.error()));
        auto condition = entry.read<StructuredValue>("condition");
        if (!condition) return std::unexpected(std::move(condition.error()));
        const auto frame = entry.field("frame");
        if (!frame) return std::unexpected(frame.error());
        const auto site = frame->field("site");
        if (!site) return std::unexpected(site.error());
        auto parsed = read_frame(frame->value(), definitions, *action, site->value(), result.domain, pointer + "/frame");
        if (!parsed) return std::unexpected(std::move(parsed.error()));
        if (auto * gap = std::get_if<SelectionGap>(&*parsed)) return std::move(*gap);
        TemplateEntry value{*std::move(action), *std::move(condition), std::move(*std::get_if<TemplateFrame>(&*parsed)), {}};
        const auto observations = entry.as<StructuredValue::Array>("observations");
        if (!observations) return std::unexpected(observations.error());
        for (const auto & observation : **observations) {
            auto point = ObservedArguments::read(observation);
            if (!point) return std::unexpected(std::move(point.error()));
            value.observations.insert(*std::move(point));
        }
        result.entries.push_back(std::move(value));
    }
    const auto implementations = row.as<StructuredValue::Array>("implementations");
    if (!implementations) return std::unexpected(implementations.error());
    for (const auto & local : **implementations) {
        const JsonCursor implementation(local, "/implementations");
        const auto id = implementation.read<std::size_t>("definition");
        if (!id) return std::unexpected(id.error());
        auto contract = implementation.read<StructuredValue>("contract");
        if (!contract) return std::unexpected(std::move(contract.error()));
        const auto found = definitions.find(*id);
        if (found == definitions.end())
            return SelectionGap{{{"status", "missing_definition"}, {"contract", *contract},
                                 {"definition", wire_ordinal(*id)}, {"domain", result.domain}}, "/implementations/definition"};
        auto guard = parse_field(implementation, "guard", TemplateGuard::read);
        if (!guard) return std::unexpected(std::move(guard.error()));
        result.implementations.push_back({*std::move(contract), found->second, *std::move(guard)});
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
        result["implementations"].push_back({ { "contract", local.contract }, { "definition", wire_ordinal(local.definition) }, { "guard", local.guard.document() } });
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
