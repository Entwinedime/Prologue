#include "core/contracts/json.hpp"

#include "core/templates/library.hpp"

#include <algorithm>
#include <map>
#include <set>
#include <tuple>
#include <utility>
#include <vector>

namespace prologue {
namespace {

class LocalCollection {
public:
    explicit LocalCollection(TemplateLibrary & library) : library_(library) {
        for (const auto & local : library.implementations) seen_.emplace(local.contract, local.definition, local.guard.document());
    }

    Result<void> add(const TemplateFrame & frame, std::vector<std::size_t> & position) {
        const auto contract = library_.local_contract(frame, position);
        if (!contract) return std::unexpected(contract.error());
        if (!contract->is_null() && seen_.emplace(*contract, frame.definition, frame.guard.document()).second)
            library_.implementations.push_back({*contract, frame.definition, frame.guard});

        for (std::size_t child = 0; child < frame.children.size(); ++child) {
            position.push_back(child);
            if (auto added = add(frame.children[child], position); !added) return added;
            position.pop_back();
        }
        return {};
    }

private:
    TemplateLibrary & library_;
    std::set<std::tuple<StructuredValue, std::size_t, StructuredValue>> seen_;
};

bool closed_leaf(const TemplateDefinition & body) {
    return body.children.empty() && body.imports.empty();
}

} // namespace

Result<std::set<StateAccess>> RebindingCertificate::attenuate(const std::set<StateAccess> & need,
                                                      const std::set<StateAccess> & source_delegable,
                                                      const std::set<StateAccess> & target_grant) const {
    if (!std::ranges::includes(permissions, need) || !std::ranges::includes(source_delegable, permissions)
        || !std::ranges::includes(target_grant, permissions))
        return std::unexpected(Diagnostic{ErrorCode::unauthorized_rebinding, "/state_permissions",
                               "rebinding exceeds source or target state permissions"});
    return permissions;
}

Result<void> TemplateLibrary::import_closed_entries(const TemplateLibrary & source, std::string_view framework_digest) {
    if (domain != source.domain || local_domain != source.local_domain || resources.empty() || source.resources.empty()
        || resources.front().rank != source.resources.front().rank)
        return invalid_value("local observations belong to different worker domains");
    if (auto valid = source.validate_observations(); !valid) return valid;
    auto candidate = *this;
    TemplateLeafImports imports(candidate);
    std::optional<std::string> source_id;
    for (const auto & entry : source.entries) {
        const auto & body = source.definitions.at(entry.frame.definition);
        if (!closed_leaf(*body) || entry.observations.empty()) continue;
        std::vector<std::size_t> placement;
        for (const auto slot : entry.frame.resources) {
            const auto & lane = source.resources.at(slot);
            const auto match = std::ranges::find_if(candidate.resources, [&](const auto & target) {
                return target == lane;
            });
            if (match == candidate.resources.end()) break;
            placement.push_back(static_cast<std::size_t>(match - candidate.resources.begin()));
        }
        const auto added = imports.add(body, entry, placement, source.resources);
        if (!added) return std::unexpected(added.error());
        if (!*added) continue;
        auto & imported = candidate.entries[**added];
        imported.observations = entry.observations;
        if (!source_id) {
            auto identity = source.addressed_document(framework_digest).and_then(
                [](const StructuredValue & document) { return content_id(DigestDomain::manifest, document); });
            if (!identity) return std::unexpected(std::move(identity.error()));
            source_id = *std::move(identity);
        }
        const auto digest = [](const StructuredValue & value) { return content_id(DigestDomain::interface, value); };
        const auto interface_id = candidate.interface_preimage(imported.frame).and_then(digest);
        if (!interface_id) return std::unexpected(interface_id.error());
        const auto from = source.interface_preimage(entry.frame).and_then(digest);
        if (!from) return std::unexpected(from.error());
        auto proof = imported.frame.rebinding->document();
        proof["kind"] = "rebinding_certificate";
        proof["source_interface_id"] = *from;
        proof["target_interface_id"] = *interface_id;
        const auto certificate = content_id(DigestDomain::manifest, proof);
        if (!certificate) return std::unexpected(certificate.error());
        const auto imported_id = candidate.entry_address(imported);
        if (!imported_id) return std::unexpected(imported_id.error());
        const auto source_entry = source.entry_address(entry);
        if (!source_entry) return std::unexpected(source_entry.error());
        const auto target_binding = candidate.frame_address(imported.frame);
        if (!target_binding) return std::unexpected(target_binding.error());
        candidate.import_receipts.push_back({{"schema_version", 2}, {"source_library_digest", *source_id},
            {"source_entry_id", *source_entry}, {"target_binding_id", *target_binding},
            {"interface_id", *interface_id}, {"certificate_digest", *certificate}, {"imported_entry_id", *imported_id}});
    }
    if (auto collected = candidate.collect_local_implementations(); !collected) return collected;
    if (auto valid = candidate.validate(); !valid) return valid;
    *this = std::move(candidate);
    return {};
}

TemplateLeafImports::TemplateLeafImports(TemplateLibrary & target) : target_(target), target_entry_count_(target.entries.size()) {
    for (std::size_t index = 0; index < target_.definitions.size(); ++index) {
        const auto & body = *target_.definitions[index];
        if (closed_leaf(body)) definitions_.try_emplace(body.document(), index);
    }
    for (const auto & entry : target_.entries) {
        if (closed_leaf(*target_.definitions[entry.frame.definition]))
            calls_.emplace(entry.action, entry.condition, entry.frame.document());
    }
}

Result<std::optional<std::size_t>> TemplateLeafImports::add(SharedTemplateDefinition body, const TemplateEntry & source,
                                                   std::span<const std::size_t> resource_bindings,
                                                   std::span<const Resource> source_resources) {
    if (!closed_leaf(*body) || (!source.frame.bindings.empty() && !source.frame.communication))
        return std::nullopt;
    const auto target_entries = std::span(target_.entries).first(target_entry_count_);
    for (const auto & tensor : source.frame.tensors) {
        if (tensor && (!tensor->buffer.empty() || (tensor->external && tensor->writer))) return std::nullopt;
    }
    for (const auto & port : body->ports) {
        if (port.use == PortUse::Signal) return std::nullopt;
    }

    // The adapter binds the declared native operation; the core preserves resource types and original aliasing.
    if (resource_bindings.size() != body->resources.size()) return std::nullopt;
    auto frame = source.frame;
    RebindingCertificate proof;
    if (frame.communication) {
        proof.communication = RebindingCertificate::group(*body, frame);
        const auto compatible = std::ranges::any_of(target_entries, [&](const auto & entry) {
            return entry.action == source.action && entry.condition == source.condition
                   && RebindingCertificate::group(*target_.definitions.at(entry.frame.definition), entry.frame) == proof.communication;
        });
        if (!compatible)
            return std::unexpected(Diagnostic{ErrorCode::unauthorized_rebinding, "/frame/communication",
                                   "target has no matching communication members, role and direction"});
    }
    for (auto & slot : frame.state_slots) {
        const auto need = frame.state_need(*body, slot);
        const auto source_permission = slot.permissions;
        const auto source_epoch = frame.pool_generations.contains(slot.state_domain) ? frame.pool_generations.at(slot.state_domain) : 0;
        std::set<StateAccess> grant;
        bool found = false;
        for (const auto & entry : target_entries) {
            for (const auto & target : entry.frame.state_slots) {
                if (target.owner_scope != slot.owner_scope || target.state_domain != slot.state_domain
                    || target.slot_name != slot.slot_name) continue;
                const auto & epochs = entry.frame.pool_generations;
                const auto target_epoch = epochs.contains(slot.state_domain) ? epochs.at(slot.state_domain) : 0;
                if (target_epoch != source_epoch)
                    return std::unexpected(Diagnostic{ErrorCode::unauthorized_rebinding, "/frame/pool_generations", "pool generations differ"});
                if (!found) grant = target.permissions;
                else {
                    std::erase_if(grant, [&](auto permission) { return !target.permissions.contains(permission); });
                }
                found = true;
            }
        }
        auto permissions = RebindingCertificate{need}.attenuate(need, slot.permissions, grant);
        if (!permissions) return std::unexpected(std::move(permissions.error()));
        slot.permissions = *std::move(permissions);
        if (!slot.permissions.empty()) {
            proof.states.push_back({slot, source_permission, grant});
            proof.pool_generations.emplace(slot.state_domain, source_epoch);
        }
    }
    std::erase_if(frame.state_slots, [](const auto & slot) { return slot.permissions.empty(); });
    const auto & original_resources = source.frame.resources;
    for (std::size_t index = 0; index < resource_bindings.size(); ++index) {
        const auto & resource = target_.resources.at(resource_bindings[index]);
        const auto & slot = body->resources[index];
        if (resource.kind != slot.kind || resource.serial != slot.serial) return std::nullopt;
        const auto original = original_resources.at(index);
        if (original >= source_resources.size())
            return std::unexpected(Diagnostic{ErrorCode::unauthorized_rebinding, "/frame/resources", "source resource binding is missing"});
        proof.source_resources.push_back(source_resources[original]);
        proof.target_resources.push_back(resource);
    }
    frame.resources.assign(resource_bindings.begin(), resource_bindings.end());
    for (std::size_t left = 0; left < original_resources.size(); ++left) {
        for (std::size_t right = 0; right < left; ++right) {
            if ((original_resources[left] == original_resources[right]) != (frame.resources[left] == frame.resources[right]))
                return std::unexpected(Diagnostic{ErrorCode::unauthorized_rebinding, "/frame/resources", "resource alias classes are not bijective"});
        }
    }
    if (auto verified = RebindingCertificate::verify_resources(proof.source_resources, proof.target_resources); !verified)
        return std::unexpected(std::move(verified.error()));
    frame.pool_generations = proof.pool_generations;
    frame.rebinding = std::move(proof);
    auto document = body->document();
    const auto found = definitions_.find(document);
    frame.definition = found == definitions_.end() ? target_.definitions.size() : found->second;
    if (!calls_.emplace(source.action, source.condition, frame.document()).second) return std::nullopt;

    if (found == definitions_.end()) {
        definitions_.emplace(std::move(document), frame.definition);
        target_.definitions.push_back(std::move(body));
    }

    // Imported calls were observed in another library, not at this recipient's scope numbers.
    target_.entries.push_back({ source.action, source.condition, std::move(frame), {} });
    return std::optional(target_.entries.size() - 1);
}

Result<StructuredValue> TemplateLibrary::local_contract(const TemplateFrame & frame, const std::vector<std::size_t> & position) const {
    const auto & body = *definitions.at(frame.definition);
    if (position.empty() || !frame.bindings.contains("local_implementation") || !body.children.empty() || !body.kv_accesses.empty()
        || !body.slot_accesses.empty())
        return StructuredValue(nullptr);
    for (const auto & port : body.ports) {
        if (port.use == PortUse::Signal) return StructuredValue(nullptr);
    }

    auto interface = call_interface(frame);
    if (!interface) return std::unexpected(std::move(interface.error()));

    // A replacement cannot invent bindings for resources hidden from its caller.
    if (interface->resources.size() != body.resources.size()) return StructuredValue(nullptr);

    std::map<std::string, std::size_t> values, storage;
    auto tensors = StructuredValue::array();
    for (const auto & tensor : frame.tensors) {
        if (!tensor) {
            tensors.push_back(nullptr);
            continue;
        }
        const auto value = values.try_emplace(tensor->value, values.size()).first->second;
        const auto allocation = storage.try_emplace(tensor->storage, storage.size()).first->second;

        // Retain alias/version and local-write semantics, while the caller keeps the actual external writer path.
        tensors.push_back({ { "value", wire_ordinal(value) }, { "storage", wire_ordinal(allocation) }, { "version", tensor->version }, { "external", tensor->external },
                            { "writer", !tensor->writer ? "absent" : *tensor->writer == position ? "local" : "outside" },
                            { "buffer", tensor->buffer } });
        if (frame.allocations.contains(tensor->storage)) tensors.elements().back()["allocates"] = true;
    }
    auto communication = StructuredValue();
    if (frame.communication) {
        const auto & group = *frame.communication;
        const auto member = [&](std::int64_t rank) { return std::ranges::find(group.members, rank) - group.members.begin(); };
        auto required = StructuredValue::array();
        for (const auto rank : group.required) required.push_back(member(rank));

        // The recipient keeps its rank binding when importing a closed body from another observed participant.
        communication = { { "operation", group.operation }, { "size", wire_ordinal(group.members.size()) } };
        if (!frame.bindings.contains("required_peers")) communication["required"] = std::move(required);
        if (!group.agreements.empty()) {
            auto agreements = StructuredValue::array();
            for (const auto & agreement : group.agreements) agreements.push_back(agreement.document());
            communication["agreements"] = std::move(agreements);
        }
    }
    return StructuredValue{ { "interface", interface->document() },
             { "bindings", frame.bindings }, { "constants", frame.constants }, { "tensors", std::move(tensors) },
             { "communication", std::move(communication) } };
}

Result<void> TemplateLibrary::collect_local_implementations() {
    LocalCollection collection(*this);
    std::vector<std::size_t> position;
    for (const auto & entry : entries)
        if (auto collected = collection.add(entry.frame, position); !collected) return collected;
    return {};
}

Result<void> TemplateLibrary::link_local_implementations(std::span<TemplateLibrary *> libraries) {
    struct Candidate {
        const TemplateLibrary * source;
        std::size_t definition;
        TemplateGuard guard;
    };
    using Key = std::pair<StructuredValue, StructuredValue>;
    std::map<Key, std::vector<Candidate>> candidates;
    std::vector<TemplateLibrary> linked;
    linked.reserve(libraries.size());
    for (const auto * source : libraries) {
        if (auto valid = source->validate_observations(); !valid) return valid;
        linked.push_back(*source);
        for (const auto & local : source->implementations)
            candidates[{ source->local_domain, local.contract }].push_back({ source, local.definition, local.guard });
    }

    for (auto & library : linked) {
        std::set<StructuredValue> contracts;
        for (const auto & local : library.implementations) contracts.insert(local.contract);
        std::map<StructuredValue, std::size_t> definitions;
        for (std::size_t index = 0; index < library.definitions.size(); ++index) definitions.emplace(library.definitions[index]->document(), index);
        std::set<std::tuple<StructuredValue, std::size_t, StructuredValue>> seen;
        library.implementations.clear();

        // Only import bodies for contracts already declared by this recipient; whole actions and domains remain separate.
        for (const auto & contract : contracts) {
            for (const auto & candidate : candidates.at({ library.local_domain, contract })) {

                // Libraries only append definitions; indices survive growth, while guards outlive the cleared candidate lists.
                const auto & body = candidate.source->definitions.at(candidate.definition);
                const auto [found, inserted] = definitions.try_emplace(body->document(), library.definitions.size());
                if (inserted) library.definitions.push_back(body);
                if (seen.emplace(contract, found->second, candidate.guard.document()).second)
                    library.implementations.push_back({ contract, found->second, candidate.guard });
            }
        }
        if (auto valid = library.validate(); !valid) return valid;
    }
    for (std::size_t index = 0; index < libraries.size(); ++index)
        *libraries[index] = std::move(linked[index]);
    return {};
}

} // namespace prologue
