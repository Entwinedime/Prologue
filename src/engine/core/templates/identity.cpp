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

std::string intern(Json & objects, DigestDomain domain, Json value) {
    const auto key = content_id(domain, value).value();
    objects.members().try_emplace(key, std::move(value));
    return key;
}

class ObjectTable {
public:
    explicit ObjectTable(const TemplateLibrary & library) : library_(library) {}

    std::pair<std::string, std::string> frame(const TemplateFrame & frame) {
        const auto & definition = *library_.definitions.at(frame.definition);
        const auto interface_id = intern(interfaces, DigestDomain::interface, library_.interface_preimage(frame));
        auto graph = definition.document();
        graph.members().erase("parameters");
        graph.members().erase("children");
        auto calls = Json::array();
        auto children = Json::array();
        for (std::size_t index = 0; index < frame.children.size(); ++index) {
            const auto [frame_id, child_interface] = this->frame(frame.children[index]);
            const auto & call = definition.children.at(index);
            const auto name = "child/" + std::to_string(index);
            auto args = Json::object();
            for (const auto & [parameter, expression] : call.arguments) args[parameter] = expression.document();
            auto endpoints = Json::array();
            for (const auto & input : call.imports) endpoints.push_back(input.document());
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
            {{"schema_version", 2}, {"interface_id", interface_id}, {"parameters", definition.parameters},
             {"graph", std::move(graph)}, {"child_slots", std::move(calls)}});
        auto placement = frame.local_document();
        placement.members().erase("definition");
        placement.members().erase("communication");
        const auto frame_id = intern(frames, DigestDomain::template_frame,
            {{"schema_version", 2}, {"definition_id", definition_id}, {"interface_id", interface_id},
             {"resource_slots", frame.resources}, {"pool_slots", std::move(placement)},
             {"group_slots", frame.communication ? frame.communication->document() : Json::object()},
             {"child_bindings", std::move(children)}});
        return {frame_id, interface_id};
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

StructuredValue TemplateLibrary::interface_preimage(const TemplateFrame & frame, bool empty_members) const {
    const auto interface = call_interface(frame, empty_members);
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
        const auto anchor = port.at("event").get<std::size_t>();
        const auto identity = named_boundary(port.at("name").get<std::string>(), port.at("direction").get<std::string>());
        uses.at(interface.boundaries.at(anchor)).push_back({{"boundary", identity}, {"role", "event"}});
        if (const auto * wait = port.find("wait"))
            uses.at(wait->at("resource").get<std::size_t>()).push_back({{"boundary", identity}, {"role", "wait"}});
    }
    for (const auto * endpoints : {&interface.imports, &interface.exports}) {
        const auto direction = endpoints == &interface.imports ? "input" : "output";
        for (std::size_t index = 0; index < endpoints->size(); ++index)
            uses.at(interface.boundaries.at(endpoints->at(index))).push_back({{"ordinal", index}, {"direction", direction}});
    }
    std::vector<std::string> resource_ids;
    for (std::size_t index = 0; index < interface.resources.size(); ++index) {
        sort_set(uses[index]);
        auto resource = Json{{"class", interface.resources[index].document()}, {"bindings", std::move(uses[index])}};
        resource_ids.push_back(content_id(DigestDomain::interface, resource).value());
        resource["slot"] = resource_ids.back();
        resource_slots.push_back(std::move(resource));
    }
    sort_set(resource_slots);
    for (const auto & port : interface.ports) {
        const auto & name = port.at("name");
        const auto & direction = port.at("direction");
        const auto identity = named_boundary(name.get<std::string>(), direction.get<std::string>());
        const auto anchor = port.at("event").get<std::size_t>();
        auto timing = Json{{"resource", resource_ids.at(interface.boundaries.at(anchor))}};
        if (const auto wait = port.find("wait"))
            timing["wait_resource"] = resource_ids.at(wait->at("resource").get<std::size_t>());
        if (port.contains("rendezvous")) timing["rendezvous"] = true;
        ports.push_back({{"name", name}, {"direction", direction}, {"use", port.at("use")},
                         {"operand_type", port.at("tensor")}, {"relation", port.at("relation")}, {"timing", timing}});
        names[anchor].push_back(identity);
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
        const auto endpoint = at.document();
        const bool anchored = &owner == &frame && std::ranges::any_of(definition.ports, [&](const auto & port) {
            return port.event.document() == endpoint;
        });
        const auto add = [&](Json port) {
            effects.push_back({{"port", std::move(port)},
                               {"state_slot", Json{{"state_domain", pool}, {"owner_scope", "root"}, {"slot_name", slot}}},
                               {"mode", state_access_name(mode)}, {"permission", state_access_name(mode)}});
        };
        bool projected = false;
        for (const auto & port : definition.ports) {
            const auto effect_direction = mode == StateAccess::Read ? Direction::Input : Direction::Output;
            if (anchored ? port.event.document() != endpoint : port.direction != effect_direction) continue;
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
        groups.push_back({{"operation", group.operation}, {"members", group.members.size()}, {"required", group.required.size()}});
    }
    for (auto * set : {&ports, &aliases, &relations, &states, &effects}) sort_set(*set);
    return {{"schema_version", 2}, {"parameters", interface.parameters}, {"ports", std::move(ports)},
            {"resource_slots", std::move(resource_slots)}, {"state_slots", std::move(states)}, {"comm_groups", std::move(groups)},
            {"boundary_effects", std::move(effects)}, {"boundary_aliases", std::move(aliases)}, {"causality", std::move(relations)}};
}

StructuredValue TemplateLibrary::addressed_document(std::string_view framework_digest) const {
    ObjectTable objects(*this);
    auto entries_by_id = Json::object();
    auto index = Json::array();
    auto evidence = Json::object();
    auto interfaces_by_members = Json::object();
    std::vector<std::string> entry_ids;
    const auto & abi = domain.at("implementation").at("framework_revision");
    for (const auto & entry : entries) {
        const auto [frame_id, interface_id] = objects.frame(entry.frame);
        const auto digest = intern(entries_by_id, DigestDomain::manifest, entry_document(entry, abi, frame_id, interface_id));
        entry_ids.push_back(digest);
        const auto & body = *definitions.at(entry.frame.definition);
        if (body.empty_members_no_effects) {
            const auto empty = intern(objects.interfaces, DigestDomain::interface, interface_preimage(entry.frame, true));
            interfaces_by_members[digest] = Json::array({
                {{"input", body.map_members.value().input_name()}, {"empty", true}, {"interface_id", empty}},
                {{"input", body.map_members.value().input_name()}, {"empty", false}, {"interface_id", interface_id}},
            });
        }
        index.push_back(digest);
        if (!evidence.contains(digest)) evidence[digest] = Json::array();
        for (const auto & source : entry.observations) evidence[digest].push_back(source.document());
        sort_set(evidence[digest]);
    }
    sort_set(index);
    return {{"kind", "template_library"}, {"schema_version", 2}, {"sglang_contract_digest", framework_digest},
            {"objects", Json{{"definitions", std::move(objects.definitions)}, {"interfaces", std::move(objects.interfaces)},
                             {"frames", std::move(objects.frames)}, {"entries", std::move(entries_by_id)}}},
            {"entry_index", std::move(index)},
            {"bindings", Json{{"sources", std::move(evidence)}, {"overlaps", overlap_qualifications(entry_ids)},
                             {"member_interfaces", std::move(interfaces_by_members)},
                             {"projection_entries", entry_ids},
                             {"projection_digest", content_id(DigestDomain::shared, document()).value()},
                             {"legacy_projection", document()}}},
            {"import_receipts", import_receipts}};
}

std::string TemplateLibrary::frame_address(const TemplateFrame & frame) const {
    return ObjectTable(*this).frame(frame).first;
}

std::string TemplateLibrary::entry_address(const TemplateEntry & entry) const {
    const auto [frame_id, interface_id] = ObjectTable(*this).frame(entry.frame);
    return content_id(DigestDomain::manifest,
        entry_document(entry, domain.at("implementation").at("framework_revision"), frame_id, interface_id)).value();
}

} // namespace prologue
