#include "core/templates/library.hpp"

#include <algorithm>
#include <stdexcept>

namespace prologue {

std::expected<std::optional<std::size_t>, Resource> match_template_resource(const Resource & lane, std::span<const Resource> observed,
                                                                            std::span<const Resource> known) {
    const auto equivalent = [&](const Resource & other) {
        return other.kind == lane.kind && other.rank == lane.rank && other.role == lane.role && other.serial == lane.serial
            && other.binding == lane.binding;
    };

    // A declared logical lane survives process-local stream numbers. Unnamed lanes still need an unambiguous match.
    if (!lane.binding) {
        auto exact = std::ranges::find(known, lane);
        if (exact != known.end()) return std::optional(static_cast<std::size_t>(exact - known.begin()));
    }
    auto found = std::ranges::find_if(known, equivalent);
    if (found == known.end()) return std::nullopt;
    if (std::ranges::count_if(known, equivalent) != 1 || std::ranges::count_if(observed, equivalent) != 1) return std::unexpected(lane);
    return std::optional(static_cast<std::size_t>(found - known.begin()));
}

namespace {

void relocate(TemplateFrame & frame, const std::vector<std::size_t> & definitions, const std::vector<std::size_t> & lanes) {
    frame.definition = definitions.at(frame.definition);
    for (auto & lane : frame.resources) lane = lanes.at(lane);
    for (auto & child : frame.children) relocate(child, definitions, lanes);
    for (auto & branch : frame.alternatives) relocate(branch.frame, definitions, lanes);
}

} // namespace

std::expected<void, Resource> TemplateLibrary::join_observation(const TemplateLibrary & observed) {
    if (domain != observed.domain || local_domain != observed.local_domain || resources.at(0).rank != observed.resources.at(0).rank)
        throw std::invalid_argument("local observations belong to different worker domains");

    // Idle initialization may only have run a control thread. New lanes come from this worker's actual call.
    std::vector<std::size_t> lanes, bodies;
    std::vector<Resource> added;
    for (const auto & lane : observed.resources) {
        const auto found = match_template_resource(lane, observed.resources, resources);
        if (!found) return std::unexpected(found.error());
        lanes.push_back(found->value_or(resources.size() + added.size()));
        if (!*found) added.push_back(lane);
    }
    resources.insert(resources.end(), added.begin(), added.end());
    std::map<TemplateDefinition, std::size_t> known;
    for (std::size_t i = 0; i < definitions.size(); ++i) known.emplace(*definitions[i], i);
    for (const auto & definition : observed.definitions) {
        auto [body, inserted] = known.try_emplace(*definition, definitions.size());
        bodies.push_back(body->second);
        if (inserted) definitions.push_back(definition);
    }

    // A whole observation retains its own arguments; identical programs accumulate the measured coordinates.
    std::map<std::tuple<std::string, CanonicalJson, TemplateFrame>, std::size_t> calls;
    const auto key = [](const TemplateEntry & entry) { return std::tuple{ entry.action, entry.condition, entry.frame }; };
    for (std::size_t i = 0; i < entries.size(); ++i) calls.emplace(key(entries[i]), i);
    for (auto entry : observed.entries) {
        if (entry.observations.empty()) continue;
        relocate(entry.frame, bodies, lanes);
        auto [call, inserted] = calls.try_emplace(key(entry), entries.size());
        if (inserted) entries.push_back(std::move(entry));
        else entries[call->second].observations.merge(entry.observations);
    }
    collect_local_implementations();
    validate();
    return {};
}

} // namespace prologue
