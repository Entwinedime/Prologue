#include "core/templates/expand_action.hpp"

#include <algorithm>
#include <iterator>

namespace prologue {
namespace {

using Json = StructuredValue;
using Object = Json::SortedObject;
using Array = Json::Array;

const Json * named(const Json & work, const Json & condition, std::string_view key) {
    const auto * field = work.find(key);
    return field ? field : condition.find(key);
}

Result<void> append_geometry(Array & out, const Json & geometry) {
    constexpr std::size_t max_geometry_rows = 65'536;
    const auto count = geometry.is_array() ? geometry.size() : 1;
    if (count > max_geometry_rows - out.size()) return invalid_value("page geometry exceeds the structural gap limit", "/work/page_table_geometry");
    if (geometry.is_object()) {
        out.push_back(geometry);
    } else if (geometry.is_array() && std::ranges::all_of(geometry.elements(), &Json::is_object)) {
        out.insert(out.end(), geometry.begin(), geometry.end());
    } else {
        return invalid_value("page geometry requires named rows", "/work/page_table_geometry");
    }
    return {};
}

std::optional<std::string> string_value(const Json * field) {
    const auto * value = field ? std::get_if<std::string>(&field->value) : nullptr;
    return value ? std::optional(*value) : std::nullopt;
}

} // namespace

Result<StructuralGap> qualify_structural_gap(std::int64_t action_id, StructuralGapReason reason, const Json & domain,
    std::string_view action, const Json & condition, std::span<const Json> members, const Json & work,
    const std::map<std::string, StateBindings> & state) {
    constexpr std::size_t max_active_members = 65'536;
    if (members.size() > max_active_members) return invalid_value("active members exceed the structural gap limit", "/work/members");
    auto abi = string_value(domain.find("abi_id"));
    if (!abi) {
        if (const auto * implementation = domain.find("implementation"))
            abi = string_value(implementation->find("framework_revision"));
    }
    if (!abi) {
        auto digest = content_id(DigestDomain::shared, domain);
        if (!digest) return std::unexpected(digest.error());
        abi = *std::move(digest);
    }
    auto role = string_value(named(work, condition, "role"));
    if (!role) role = string_value(domain.find("role"));
    auto branch = string_value(named(work, condition, "branch_tag"));
    if (!branch) branch = string_value(&condition);
    auto mask = string_value(named(work, condition, "mask_kind"));
    Object topology;
    const auto * parallel = domain.find("topology");
    if (!parallel) parallel = domain.find("parallel");
    if (parallel && parallel->is_object()) topology = parallel->members();

    Array lengths;
    lengths.reserve(members.size());
    Array pages;
    const auto * explicit_geometry = work.find("page_table_geometry");
    if (!explicit_geometry) explicit_geometry = work.find("page_table");
    if (explicit_geometry) {
        if (auto added = append_geometry(pages, *explicit_geometry); !added) return std::unexpected(added.error());
    }
    for (std::size_t index = 0; index < members.size(); ++index) {
        const auto & member = members[index];
        const JsonCursor row(member, "/work/members/" + std::to_string(index));
        auto object = row.as<Object>();
        if (!object) return std::unexpected(object.error());
        Json length{{"member", wire_ordinal(index)}};
        for (const auto key : {"id", "request", "context_tokens", "new_tokens", "prefix_len", "extend_len"}) {
            if (const auto * field = member.find(key)) length[key] = *field;
        }
        lengths.push_back(std::move(length));
        if (explicit_geometry) continue;
        for (const auto key : {"page_table_geometry", "page_table", "pages", "fragments"}) {
            const auto * field = member.find(key);
            if (!field) continue;
            const Json geometry{{"member", wire_ordinal(index)}, {key, *field}};
            if (auto added = append_geometry(pages, geometry); !added) return std::unexpected(added.error());
        }
    }
    Object summary;
    for (const auto & [name, binding] : state) summary.emplace(name, binding.document());
    if (const auto * explicit_state = work.find("state_summary")) {
        auto fields = JsonCursor(*explicit_state, "/work/state_summary").as<Object>();
        if (!fields) return std::unexpected(fields.error());
        for (const auto & [name, value] : **fields) {
            if (!summary.emplace(name, value).second)
                return invalid_value("duplicate structural gap state input", append_json_pointer("/work/state_summary", name));
        }
    }
    return StructuralGap{action_id, reason, *std::move(abi), std::string(action), std::move(branch),
        role.value_or(std::string(action)), std::move(topology), std::move(lengths), std::move(pages), std::move(mask), std::move(summary)};
}

Result<SelectionOutcome<CoarseGraph>> expand_action(const TemplateSelection & selection, std::int64_t action_id,
    std::string_view action, const Json & condition, const GraphInvocation & invocation, std::vector<TemplateInterval> * origins) {
    if (!invocation.work) return invalid_value("action expansion requires current work operands", "/work");
    if (invocation.stop.stop_requested())
        return std::unexpected(Diagnostic{ErrorCode::cancelled, "", "job cancelled"});
    auto selected = selection.select_result(action, condition, invocation.parameters, invocation.state_inputs, *invocation.work);
    if (!selected) return std::unexpected(selected.error());
    if (auto * gap = std::get_if<SelectionGap>(&*selected)) {
        if (gap->structural) gap->structural->action_id = action_id;
        return std::move(*gap);
    }
    return selection.library().instantiate(std::get<TemplateEntry>(*selected), invocation, origins)
        .transform([](CoarseGraph graph) { return SelectionOutcome<CoarseGraph>(std::move(graph)); });
}

Result<GapScan> scan_gaps(std::span<const GapCandidate> frontier, std::size_t max_visits,
    const ProbeGap & probe, const GapCandidate * trigger, std::optional<StructuralGap> triggering_gap) {
    if (max_visits == 0) return invalid_value("gap scan requires a positive visit limit", "/scan_gaps");
    GapScan result;
    std::set<std::pair<std::string, Json>> visited;
    std::set<std::tuple<Json, StructuralGapReason, Json>> gaps;
    const auto add = [&](const GapCandidate & candidate, StructuralGap gap) {
        auto document = gap.document();
        if (gaps.emplace(candidate.qualification, gap.reason, std::move(document.at("body"))).second)
            result.gaps.push_back(std::move(gap));
    };
    if (trigger && triggering_gap) {
        visited.emplace(trigger->owner, trigger->qualification);
        add(*trigger, *std::move(triggering_gap));
    }
    std::vector<std::size_t> ordered;
    ordered.reserve(frontier.size());
    for (std::size_t index = 0; index < frontier.size(); ++index) ordered.push_back(index);
    std::ranges::sort(ordered, {}, [&](auto index) { return frontier[index].action_id; });
    for (const auto index : ordered) {
        const auto & row = frontier[index];
        result.frontier.push_back(row.action_id);
        if (!visited.emplace(row.owner, row.qualification).second) continue;
        if (result.visits == max_visits) {
            result.truncated = true;
            continue;
        }
        ++result.visits;
        auto gap = probe(index);
        if (!gap) return std::unexpected(gap.error());
        if (*gap) add(row, *std::move(*gap));
    }
    return result;
}

Result<GapScan> scan_gaps(const TemplateSelection & selection, std::span<const GapProbe> pending,
    const std::set<std::int64_t> & committed, std::size_t max_visits) {
    std::vector<GapCandidate> frontier;
    std::vector<const GapProbe *> eligible;
    for (const auto & probe : pending) {
        if (committed.contains(probe.action_id) ||
            !std::ranges::all_of(probe.prerequisites, [&](auto id) { return committed.contains(id); })) continue;
        if (!probe.condition || !probe.invocation || !probe.invocation->work)
            return invalid_value("gap probe has no qualified action input", "/scan_gaps");
        const auto & call = *probe.invocation;
        auto state = Json::object();
        for (const auto & [name, input] : call.state_inputs) state[name] = input.document();
        frontier.push_back({probe.action_id, Json{{"action", probe.action}, {"condition", *probe.condition},
            {"parameters", call.parameters}, {"work", *call.work}, {"state", std::move(state)}}, {}});
        eligible.push_back(&probe);
    }
    return scan_gaps(frontier, max_visits, [&](std::size_t index) -> Result<std::optional<StructuralGap>> {
        const auto & probe = *eligible[index];
        const auto & call = *probe.invocation;
        auto selected = selection.select_result(probe.action, *probe.condition, call.parameters, call.state_inputs, *call.work);
        if (!selected) return std::unexpected(selected.error());
        auto * gap = std::get_if<SelectionGap>(&*selected);
        if (!gap || !gap->structural) return std::nullopt;
        gap->structural->action_id = probe.action_id;
        return std::move(gap->structural);
    });
}

} // namespace prologue
