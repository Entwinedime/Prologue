#include "core/templates/library.hpp"

#include <algorithm>
#include <map>
#include <string>
#include <tuple>
#include <utility>
#include <vector>

namespace prologue {
namespace {

using Json = StructuredValue;

void sort_set(Json & document) {
    auto & rows = document.elements();
    std::ranges::sort(rows, std::less{});
    rows.erase(std::unique(rows.begin(), rows.end()), rows.end());
}

Json named_boundary(std::string_view name, std::string_view direction) {
    return {{"name", name}, {"direction", direction}};
}

Result<std::string> intern(Json & objects, DigestDomain domain, Json value) {
    auto key = content_id(domain, value);
    if (!key) return key;
    objects.members().try_emplace(*key, std::move(value));
    return key;
}

class ObjectTable {
public:
    explicit ObjectTable(const TemplateLibrary & library) : library_(library) {}

    Result<std::pair<std::string, std::string>> frame(const TemplateFrame & frame) {
        const auto & definition = *library_.definitions.at(frame.definition);
        auto interface = library_.interface_preimage(frame);
        if (!interface) return std::unexpected(std::move(interface.error()));
        auto interface_id = intern(interfaces, DigestDomain::interface, *std::move(interface));
        if (!interface_id) return std::unexpected(std::move(interface_id.error()));
        auto graph = definition.graph_document();
        auto calls = Json::array();
        auto children = Json::array();
        for (std::size_t index = 0; index < frame.children.size(); ++index) {
            auto child_address = this->frame(frame.children[index]);
            if (!child_address) return std::unexpected(std::move(child_address.error()));
            const auto & [frame_id, child_interface] = *child_address;
            const auto & call = definition.children.at(index);
            const auto name = "child/" + std::to_string(index);
            auto args = Json::object();
            for (const auto & [parameter, expression] : call.arguments) args[parameter] = expression.document();
            auto endpoints = Json::array();
            for (const auto & input : call.imports) endpoints.push_back(reference_document(input));
            auto slot = Json{{"name", name}, {"interface_id", child_interface}, {"arguments", std::move(args)},
                             {"imports", std::move(endpoints)}, {"contract", call.contract.document()}};
            if (call.row) slot["member"] = call.row->document();
            calls.push_back(std::move(slot));
            auto child = Json{{"name", name}, {"frame_id", frame_id}};
            if (const auto & certificate = frame.children[index].rebinding)
                child["rebinding"] = certificate->document();
            children.push_back(std::move(child));
        }
        const auto definition_id = intern(definitions, DigestDomain::template_definition,
            {{"schema_version", 2}, {"interface_id", *interface_id}, {"parameters", definition.parameters},
             {"graph", std::move(graph)}, {"child_slots", std::move(calls)}});
        if (!definition_id) return std::unexpected(definition_id.error());
        auto placement = frame.pool_document();
        const auto frame_id = intern(frames, DigestDomain::template_frame,
            {{"schema_version", 2}, {"definition_id", *definition_id}, {"interface_id", *interface_id},
             {"resource_slots", wire_ordinals(frame.resources)}, {"pool_slots", std::move(placement)},
             {"group_slots", frame.communication ? frame.communication->document() : Json::object()},
             {"child_bindings", std::move(children)}});
        if (!frame_id) return std::unexpected(frame_id.error());
        return std::pair{*frame_id, *std::move(interface_id)};
    }

    Json interfaces = Json::object();
    Json definitions = Json::object();
    Json frames = Json::object();

private:
    const TemplateLibrary & library_;
};

Json entry_document(const TemplateEntry & entry, const Json & abi, const std::string & frame_id,
                    const std::string & interface_id) {
    return {{"kind", "template_entry"}, {"abi_id", abi}, {"action_kind", entry.action},
            {"branch_tag", entry.condition}, {"interface_id", interface_id}, {"guard", entry.frame.guard.document()},
            {"frame_id", frame_id}};
}

} // namespace

Result<StructuredValue> TemplateLibrary::interface_preimage(const TemplateFrame & frame, bool empty_members) const {
    const auto qualified = call_interface(frame, empty_members);
    if (!qualified) return std::unexpected(qualified.error());
    const auto & interface = *qualified;
    const auto & definition = *definitions.at(frame.definition);
    auto ports = Json::array();
    auto aliases = Json::array();
    auto relations = Json::array();
    auto resource_slots = Json::array();
    auto states = Json::array();
    auto effects = Json::array();
    auto groups = Json::array();
    std::map<std::size_t, std::vector<Json>> names;
    std::vector<Json> uses(interface.resources.size(), Json::array());
    for (const auto & port : interface.ports) {
        const auto identity = named_boundary(port.name, direction_name(port.direction));
        uses.at(interface.boundaries.at(port.event)).push_back({{"boundary", identity}, {"role", "event"}});
        if (port.wait) uses.at(port.wait->resource).push_back({{"boundary", identity}, {"role", "wait"}});
    }
    for (const auto * endpoints : {&interface.imports, &interface.exports}) {
        const auto direction = endpoints == &interface.imports ? "input" : "output";
        for (std::size_t index = 0; index < endpoints->size(); ++index)
            uses.at(interface.boundaries.at(endpoints->at(index))).push_back({{"ordinal", wire_ordinal(index)}, {"direction", direction}});
    }
    std::vector<std::string> resource_ids;
    for (std::size_t index = 0; index < interface.resources.size(); ++index) {
        sort_set(uses[index]);
        auto resource = Json{{"class", interface.resources[index].document()}, {"bindings", std::move(uses[index])}};
        auto key = content_id(DigestDomain::interface, resource);
        if (!key) return std::unexpected(std::move(key.error()));
        resource_ids.push_back(*std::move(key));
        resource["slot"] = resource_ids.back();
        resource_slots.push_back(std::move(resource));
    }
    sort_set(resource_slots);
    for (const auto & port : interface.ports) {
        const auto direction = direction_name(port.direction);
        auto timing = Json{{"resource", resource_ids.at(interface.boundaries.at(port.event))}};
        if (port.wait) timing["wait_resource"] = resource_ids.at(port.wait->resource);
        if (port.rendezvous) timing["rendezvous"] = true;
        ports.push_back({{"name", port.name}, {"direction", direction}, {"use", port_use_name(port.use)},
                         {"operand_type", port.tensor ? port.tensor->document() : Json(nullptr)},
                         {"relation", relation_name(port.relation)}, {"timing", timing}});
        names[port.event].push_back(named_boundary(port.name, direction));
    }
    for (std::size_t index = 0; index < interface.imports.size(); ++index)
        names[interface.imports[index]].push_back(named_boundary("import/" + std::to_string(index), "input"));
    for (std::size_t index = 0; index < interface.exports.size(); ++index)
        names[interface.exports[index]].push_back(named_boundary("export/" + std::to_string(index), "output"));
    for (const auto & [_, group] : names)
        for (const auto & source : group)
            for (const auto & target : group)
                if (source < target)
                    aliases.push_back({{"port", source}, {"state_slot", nullptr}, {"target_port", target}, {"target_state_slot", nullptr}});
    for (const auto & [source, target] : interface.causality) {
        for (const auto & from : names[source])
            for (const auto & to : names[target])
                relations.push_back({{"from_boundary", from}, {"to_boundary", to}});
    }
    for (const auto & slot : frame.state_slots) {
        auto record = slot.document();
        record["owner_scope"] = "root";
        states.push_back(std::move(record));
    }
    const auto effect = [&](const TemplateFrame & owner, const TemplateReference & at, const std::string & pool,
                            const std::string & slot, StateAccess mode) {
        const auto exposed = std::ranges::find_if(frame.state_slots, [&](const auto & declaration) {
            return declaration.owner_scope == 0 && declaration.state_domain == pool && declaration.slot_name == slot;
        });
        if (exposed == frame.state_slots.end()) return;
        const bool anchored = &owner == &frame && std::ranges::any_of(definition.ports, [&](const auto & port) {
            return port.event == at;
        });
        const auto add = [&](Json port) {
            effects.push_back({{"port", std::move(port)},
                               {"state_slot", Json{{"state_domain", pool}, {"owner_scope", "root"}, {"slot_name", slot}}},
                               {"mode", state_access_name(mode)}, {"permission", state_access_name(mode)}});
        };
        bool projected = false;
        for (const auto & port : definition.ports) {
            const auto effect_direction = mode == StateAccess::Read ? Direction::Input : Direction::Output;
            if (anchored ? port.event != at : port.direction != effect_direction) continue;
            add(named_boundary(port.name, direction_name(port.direction)));
            projected = true;
        }
        if (!projected) add(nullptr);
    };
    const auto project = [&](const auto & visit, const TemplateFrame & owner) -> void {
        const auto & body = *definitions.at(owner.definition);
        for (std::size_t index = 0; index < body.kv_accesses.size(); ++index) {
            const auto & access = body.kv_accesses[index];
            const auto & binding = owner.state.kv.at(index);
            effect(owner, access.start, binding.pool, "kv:" + std::to_string(binding.layer), access.access);
            effect(owner, access.finish, binding.pool, "kv:" + std::to_string(binding.layer), access.access);
        }
        for (std::size_t index = 0; index < body.slot_accesses.size(); ++index) {
            const auto & access = body.slot_accesses[index];
            effect(owner, access.start, owner.state.slots.at(index), "slot:" + access.field, access.access);
            effect(owner, access.finish, owner.state.slots.at(index), "slot:" + access.field, access.access);
        }
        for (const auto & child : owner.children) visit(visit, child);
    };
    if (!empty_members && !frame.state_slots.empty()) project(project, frame);
    if (frame.communication) {
        const auto & group = *frame.communication;
        groups.push_back({{"operation", group.operation}, {"members", wire_ordinal(group.members.size())}, {"required", wire_ordinal(group.required.size())}});
    }
    for (auto * set : {&ports, &aliases, &relations, &states, &effects}) sort_set(*set);
    return Json{{"schema_version", 2}, {"parameters", interface.parameters}, {"ports", std::move(ports)},
            {"resource_slots", std::move(resource_slots)}, {"state_slots", std::move(states)}, {"comm_groups", std::move(groups)},
            {"boundary_effects", std::move(effects)}, {"boundary_aliases", std::move(aliases)}, {"causality", std::move(relations)}};
}

Result<StructuredValue> TemplateLibrary::addressed_document(std::string_view framework_digest) const {
    ObjectTable objects(*this);
    auto entries_by_id = Json::object();
    auto index = Json::array();
    auto evidence = Json::object();
    auto interfaces_by_members = Json::object();
    std::vector<std::string> entry_ids;
    const auto abi = JsonCursor(domain, "/domain").field("implementation").and_then(
        [](const JsonCursor & implementation) { return implementation.field("framework_revision"); });
    if (!abi) return std::unexpected(abi.error());
    for (const auto & entry : entries) {
        auto address = objects.frame(entry.frame);
        if (!address) return std::unexpected(std::move(address.error()));
        const auto & [frame_id, interface_id] = *address;
        const auto digest = intern(entries_by_id, DigestDomain::manifest, entry_document(entry, abi->value(), frame_id, interface_id));
        if (!digest) return std::unexpected(digest.error());
        entry_ids.push_back(*digest);
        const auto & body = *definitions.at(entry.frame.definition);
        if (body.empty_members_no_effects) {
            auto interface = interface_preimage(entry.frame, true);
            if (!interface) return std::unexpected(std::move(interface.error()));
            auto empty = intern(objects.interfaces, DigestDomain::interface, *std::move(interface));
            if (!empty) return std::unexpected(std::move(empty.error()));
            interfaces_by_members[*digest] = Json::array({
                {{"input", body.map_members.value().input_name()}, {"empty", true}, {"interface_id", *empty}},
                {{"input", body.map_members.value().input_name()}, {"empty", false}, {"interface_id", interface_id}},
            });
        }
        index.push_back(*digest);
        if (!evidence.contains(*digest)) evidence[*digest] = Json::array();
        for (const auto & source : entry.observations) evidence[*digest].push_back(source.document());
        sort_set(evidence[*digest]);
    }
    sort_set(index);
    auto overlaps = overlap_qualifications(entry_ids);
    if (!overlaps) return std::unexpected(std::move(overlaps.error()));
    auto projection = document();
    const auto projection_digest = content_id(DigestDomain::shared, projection);
    if (!projection_digest) return std::unexpected(projection_digest.error());
    return Json{{"kind", "template_library"}, {"schema_version", 2}, {"sglang_contract_digest", framework_digest},
            {"objects", Json{{"definitions", std::move(objects.definitions)}, {"interfaces", std::move(objects.interfaces)},
                             {"frames", std::move(objects.frames)}, {"entries", std::move(entries_by_id)}}},
            {"entry_index", std::move(index)},
            {"bindings", Json{{"sources", std::move(evidence)}, {"overlaps", *std::move(overlaps)},
                             {"member_interfaces", std::move(interfaces_by_members)},
                             {"projection_entries", entry_ids},
                             {"projection_digest", *projection_digest},
                             {"legacy_projection", std::move(projection)}}},
            {"import_receipts", import_receipts}};
}

Result<std::string> TemplateLibrary::frame_address(const TemplateFrame & frame) const {
    return ObjectTable(*this).frame(frame).transform([](auto address) { return std::move(address.first); });
}

Result<std::string> TemplateLibrary::entry_address(const TemplateEntry & entry) const {
    auto address = ObjectTable(*this).frame(entry.frame);
    if (!address) return std::unexpected(std::move(address.error()));
    const auto & [frame_id, interface_id] = *address;
    const auto abi = JsonCursor(domain, "/domain").field("implementation").and_then(
        [](const JsonCursor & implementation) { return implementation.field("framework_revision"); });
    if (!abi) return std::unexpected(abi.error());
    return content_id(DigestDomain::manifest, entry_document(entry, abi->value(), frame_id, interface_id));
}

} // namespace prologue
