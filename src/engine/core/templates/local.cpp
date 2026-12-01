#include "core/legacy/json_io.hpp"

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

    void add(const TemplateFrame & frame, std::vector<std::size_t> & position) {
        const auto contract = library_.local_contract(frame, position);
        if (!contract.is_null() && seen_.emplace(contract, frame.definition, frame.guard.document()).second)
            library_.implementations.push_back({ contract, frame.definition, frame.guard });

        for (std::size_t child = 0; child < frame.children.size(); ++child) {
            position.push_back(child);
            add(frame.children[child], position);
            position.pop_back();
        }
        for (const auto & alternative : frame.alternatives) add(alternative.frame, position);
    }

private:
    TemplateLibrary & library_;
    std::set<std::tuple<nlohmann::json, std::size_t, nlohmann::json>> seen_;
};

bool closed_leaf(const TemplateDefinition & body) {
    return body.children.empty() && body.imports.empty() && body.kv_accesses.empty() && body.slot_accesses.empty();
}

} // namespace

TemplateLeafImports::TemplateLeafImports(TemplateLibrary & target) : target_(target) {
    for (std::size_t index = 0; index < target_.definitions.size(); ++index) {
        const auto & body = *target_.definitions[index];
        if (closed_leaf(body)) definitions_.try_emplace(body.document(), index);
    }
    for (const auto & entry : target_.entries) {
        if (closed_leaf(*target_.definitions[entry.frame.definition]))
            calls_.emplace(entry.action, entry.condition, entry.frame.document());
    }
}

std::optional<std::size_t> TemplateLeafImports::add(SharedTemplateDefinition body, const TemplateEntry & source,
                                                   std::span<const std::size_t> resource_bindings) {
    if (!closed_leaf(*body) || source.frame.communication || !source.frame.bindings.empty())
        return std::nullopt;
    for (const auto & tensor : source.frame.tensors) {
        if (tensor && (!tensor->buffer.empty() || (tensor->external && tensor->writer))) return std::nullopt;
    }
    for (const auto & port : body->ports) {
        if (port.use == PortUse::Signal || port.rendezvous) return std::nullopt;
    }

    // The adapter binds the declared native operation; the core preserves resource types and original aliasing.
    if (resource_bindings.size() != body->resources.size()) return std::nullopt;
    auto frame = source.frame;
    const auto & original_resources = source.frame.resources;
    bool changes_roles = false;
    for (std::size_t index = 0; index < resource_bindings.size(); ++index) {
        const auto & resource = target_.resources.at(resource_bindings[index]);
        const auto & slot = body->resources[index];
        if (resource.kind != slot.kind || resource.serial != slot.serial) return std::nullopt;
        changes_roles |= resource.role != slot.role;
    }
    frame.resources.assign(resource_bindings.begin(), resource_bindings.end());
    for (std::size_t left = 0; left < original_resources.size(); ++left) {
        for (std::size_t right = 0; right < left; ++right) {
            if ((original_resources[left] == original_resources[right]) != (frame.resources[left] == frame.resources[right]))
                return std::nullopt;
        }
    }

    if (changes_roles) {
        auto rebound = *body;
        for (std::size_t index = 0; index < resource_bindings.size(); ++index)
            rebound.resources[index].role = target_.resources[resource_bindings[index]].role;
        body = TemplateDefinition::freeze(std::move(rebound));
    }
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
    return target_.entries.size() - 1;
}

nlohmann::json TemplateLibrary::local_contract(const TemplateFrame & frame, const std::vector<std::size_t> & position) const {
    const auto & body = *definitions.at(frame.definition);
    if (position.empty() || !frame.bindings.contains("local_implementation") || !body.children.empty() || !body.kv_accesses.empty()
        || !body.slot_accesses.empty())
        return nullptr;
    for (const auto & port : body.ports) {
        if (port.use == PortUse::Signal) return nullptr;
    }

    const auto interface = call_interface(frame);

    // A replacement cannot invent bindings for resources hidden from its caller.
    if (interface.resources.size() != body.resources.size()) return nullptr;

    std::map<std::string, std::size_t> values, storage;
    auto tensors = nlohmann::json::array();
    for (const auto & tensor : frame.tensors) {
        if (!tensor) {
            tensors.push_back(nullptr);
            continue;
        }
        const auto value = values.try_emplace(tensor->value, values.size()).first->second;
        const auto allocation = storage.try_emplace(tensor->storage, storage.size()).first->second;

        // Retain alias/version and local-write semantics, while the caller keeps the actual external writer path.
        tensors.push_back({ { "value", value }, { "storage", allocation }, { "version", tensor->version }, { "external", tensor->external },
                            { "writer", !tensor->writer ? "absent" : *tensor->writer == position ? "local" : "outside" },
                            { "buffer", tensor->buffer } });
        if (frame.allocations.contains(tensor->storage)) tensors.back()["allocates"] = true;
    }
    auto communication = nlohmann::json();
    if (frame.communication) {
        const auto & group = *frame.communication;
        const auto member = [&](std::int64_t rank) { return std::ranges::find(group.members, rank) - group.members.begin(); };
        auto required = nlohmann::json::array();
        for (const auto rank : group.required) required.push_back(member(rank));

        // The recipient keeps its rank binding when importing a closed body from another observed participant.
        communication = { { "operation", group.operation }, { "size", group.members.size() }, { "required", std::move(required) } };
        if (frame.bindings.contains("required_peers")) communication.erase("required");
        if (!group.agreements.empty()) communication["agreements"] = group.document().at("agreements");
    }
    return { { "interface", interface.document() },
             { "bindings", frame.bindings }, { "constants", frame.constants }, { "tensors", std::move(tensors) },
             { "communication", std::move(communication) } };
}

void TemplateLibrary::collect_local_implementations() {
    LocalCollection collection(*this);
    std::vector<std::size_t> position;
    for (const auto & entry : entries) collection.add(entry.frame, position);
}

void TemplateLibrary::link_local_implementations(std::span<TemplateLibrary *> libraries) {
    struct Candidate {
        const TemplateLibrary * source;
        std::size_t definition;
        TemplateGuard guard;
    };
    using Key = std::pair<nlohmann::json, nlohmann::json>;
    std::map<Key, std::vector<Candidate>> candidates;
    for (const auto * source : libraries) {
        for (const auto & local : source->implementations)
            candidates[{ source->local_domain, local.contract }].push_back({ source, local.definition, local.guard });
    }

    for (auto * target : libraries) {
        auto & library = *target;
        std::set<nlohmann::json> contracts;
        for (const auto & local : library.implementations) contracts.insert(local.contract);
        std::map<nlohmann::json, std::size_t> definitions;
        for (std::size_t index = 0; index < library.definitions.size(); ++index) definitions.emplace(library.definitions[index]->document(), index);
        std::set<std::tuple<nlohmann::json, std::size_t, nlohmann::json>> seen;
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
        library.validate();
    }
}

} // namespace prologue
