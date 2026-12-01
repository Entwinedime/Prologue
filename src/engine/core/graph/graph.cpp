#include "core/contracts/checked_duration.hpp"
#include "core/contracts/sha256.hpp"

#include "core/graph/graph.hpp"

#include "core/graph/wire_ids.hpp"

#include "core/graph/dependency_order.hpp"

#include <algorithm>
#include <compare>
#include <cstdint>
#include <functional>
#include <map>
#include <ostream>
#include <ranges>
#include <set>
#include <span>
#include <stdexcept>
#include <string_view>
#include <tuple>
#include <utility>

namespace prologue {
namespace {

void check_projection_evidence(const StructuredValue & evidence, const CoarseGraph & graph,
                               const WireIds & event_ids, const WireIds & work_ids) {
    const auto negative = [](const StructuredValue & value) { return value.get<std::int64_t>() < 0; };
    const auto bad = [] {
        throw DiagnosticError({ErrorCode::invalid_reference, "/evidence", "inconsistent projection evidence"});
    };
    if (evidence.at("events").size() != graph.events.size() || evidence.at("work").size() != graph.work.size()) bad();
    std::set<std::size_t> events, works;
    for (const auto & point : evidence.at("events").elements()) {
        if (!events.insert(event_ids.at(point.at("event_id"))).second) bad();
        const auto order = point.at("order").get<std::int64_t>();
        const auto primary = point.at("span").get<std::int64_t>();
        if (order < 0 || primary < 0 || (!point.at("time_ns").is_null() && negative(point.at("time_ns")))) bad();
        std::set<std::int64_t> native_spans;
        for (const auto & anchor : point.at("anchors").elements()) {
            const auto span = anchor.at("span").get<std::int64_t>();
            if (span < 0 || order != anchor.at("order").get<std::int64_t>() || !native_spans.insert(span).second) bad();
        }
        if (!native_spans.contains(primary)) bad();
    }
    for (const auto & proof : evidence.at("work").elements()) {
        const auto id = work_ids.at(proof.at("work_id"));
        if (!works.insert(id).second || proof.at("repeat_count").get<std::int64_t>() != graph.work[id].repeat_count) bad();
        const auto & ranges = proof.at("ranges").elements();
        if (ranges.empty()) bad();
        std::optional<std::int64_t> previous;
        for (const auto & range : ranges) {
            const auto begin = range.at("begin").get<std::int64_t>();
            const auto end = range.at("end").get<std::int64_t>();
            if (negative(range.at("span")) || begin < 0 || begin >= end || (previous && *previous != begin)) bad();
            previous = end;
        }
        for (const auto & source : proof.at("submission_sources").elements()) {
            if (negative(source.at("span")) || negative(source.at("order"))) bad();
        }
    }
}

} // namespace

CoarseGraph CoarseGraph::read(const StructuredValue & source) {
    require_fields(source.members(), {"environment", "resources", "scopes", "events", "work", "edges", "evidence"}, "");
    CoarseGraph result;
    const WireIds resource_ids(source.at("resources").elements()), event_ids(source.at("events").elements());
    const WireIds work_ids(source.at("work").elements());
    WireIds scope_ids(source.at("scopes").elements());
    scope_ids.order_scopes();
    result.environment = std::make_shared<const StructuredValue>(source.at("environment"));
    for (const auto * resource : resource_ids.rows()) result.resources.push_back(Resource::read(*resource));

    for (const auto * declaration : scope_ids.rows()) {
        const auto & scope = *declaration;
        result.external_scope_ids_.push_back(scope.at("id").get<std::int64_t>());
        GraphScope observed{ ScopeInfo::read(scope), {} };
        if (observed.info.parent) observed.info.parent = scope_ids.at(scope.at("parent"));
        for (auto & slot : observed.info.state_slots) slot.owner_scope = scope_ids.at(StructuredValue(slot.owner_scope));
        if (scope.contains("communication")) observed.communication = CommunicationGroup::read(scope.at("communication"));
        for (const auto & port : scope.at("ports").elements()) {
            GraphPort boundary{ std::string(port.at("name").get<std::string>()),
                                direction_kind(port.at("direction").get<std::string>()),
                                port_use(port.at("use").get<std::string>()),
                                relation_kind(port.at("relation").get<std::string>()),
                                event_ids.at(port.at("event")),
                                std::nullopt };
            if (port.contains("tensor") && !port.at("tensor").is_null()) {
                const auto & tensor = port.at("tensor");
                boundary.tensor = TensorObservation::read(tensor, observed.info);
                if (boundary.tensor->writer) boundary.tensor->writer = scope_ids.at(tensor.at("writer"));
                if (boundary.tensor->allocation) boundary.tensor->allocation = scope_ids.at(tensor.at("allocation"));
            }
            if (port.contains("wait")) {
                const auto & wait = port.at("wait");
                boundary.wait = StreamWait<std::size_t>{ resource_ids.at(wait.at("resource")), event_ids.at(wait.at("begin")) };
            }
            if (port.contains("rendezvous")) boundary.rendezvous = event_ids.at(port.at("rendezvous"));
            if (boundary.use == PortUse::Signal) boundary.signal = port.at("signal").get<std::string>();
            observed.ports.push_back(std::move(boundary));
        }
        for (const auto & access : scope.at("kv_accesses").elements())
            observed.kv_accesses.push_back({ KvAccess::read(access), event_ids.at(access.at("start")), event_ids.at(access.at("finish")) });
        for (const auto & access : scope.at("slot_accesses").elements())
            observed.slot_accesses.push_back({ SlotAccess::read(access), event_ids.at(access.at("start")), event_ids.at(access.at("finish")) });
        result.scopes.push_back(std::move(observed));
    }

    for (const auto * event : event_ids.rows()) {
        const auto identity = event->at("id").get<std::int64_t>();
        result.input_event_ids_.emplace(identity, result.events.size());
        result.external_event_ids_.push_back(identity);
        result.events.push_back({ scope_ids.at(event->at("scope")), resource_ids.at(event->at("resource")) });
    }
    for (const auto * declaration : work_ids.rows()) {
        const auto & piece = *declaration;
        require_fields(piece.members(), {"id", "scope", "resource", "kind", "start", "finish", "copy", "repeat_count"}, "/work");
        result.work.push_back({ scope_ids.at(piece.at("scope")),
                                resource_ids.at(piece.at("resource")),
                                work_kind(piece.at("kind").get<std::string>()),
                                event_ids.at(piece.at("start")),
                                event_ids.at(piece.at("finish")), piece.contains("copy") ? TensorCopy::read(piece) : nullptr,
                                piece.contains("repeat_count") ? require_repeat(piece.at("repeat_count").get<std::int64_t>()) : 1 });
    }
    for (const auto & edge : source.at("edges").elements())
        result.edges.push_back({ event_ids.at(edge.at("source")), event_ids.at(edge.at("target")), relation_kind(edge.at("kind").get<std::string>()) });

    if (const auto * evidence = source.find("evidence")) check_projection_evidence(*evidence, result, event_ids, work_ids);
    result.validate();
    return result;
}

namespace {

using Json = StructuredValue;

template<class Accesses>
Json access_documents(const Accesses & accesses) {
    auto records = Json::array();
    for (const auto & access : accesses) {
        auto value = access.value.document();
        value["start"] = access.start;
        value["finish"] = access.finish;
        records.push_back(std::move(value));
    }
    return records;
}

Json scope_document(const GraphScope & scope) {
    auto record = scope.info.document();
    if (scope.communication) record["communication"] = scope.communication->document();
    record["slot_accesses"] = access_documents(scope.slot_accesses);
    record["kv_accesses"] = access_documents(scope.kv_accesses);
    auto ports = Json::array();
    for (const auto & port : scope.ports) {
        Json boundary{
            { "name", port.name }, { "direction", direction_name(port.direction) }, { "use", port_use_name(port.use) },
            { "relation", relation_name(port.relation) }, { "event", port.event }
        };
        if (port.tensor) boundary["tensor"] = port.tensor->document();
        if (port.wait) boundary["wait"] = {{ "resource", port.wait->resource }, { "begin", port.wait->begin }};
        if (port.rendezvous) boundary["rendezvous"] = *port.rendezvous;
        if (port.use == PortUse::Signal) boundary["signal"] = port.signal;
        ports.push_back(std::move(boundary));
    }
    record["ports"] = std::move(ports);
    return record;
}

template<class Value, class Array>
void graph_fields(const CoarseGraph & graph, bool include_environment, const Json * evidence, Value value, Array array) {
    // Preserve the canonical object's sorted keys in both JSON output paths.
    array("edges", graph.edges, [](const GraphEdge & edge) -> Json {
        return {{ "kind", relation_name(edge.kind) }, { "source", edge.source }, { "target", edge.target }};
    });
    if (include_environment) {
        static const Json empty;
        value("environment", graph.environment ? *graph.environment : empty);
    }
    array("events", graph.events, [](const GraphEvent & event) -> Json {
        return {{ "resource", event.resource }, { "scope", event.scope }};
    });
    if (evidence) value("evidence", *evidence);
    array("resources", graph.resources, [](const Resource & resource) { return resource.document(); });
    array("scopes", graph.scopes, scope_document);
    array("work", graph.work, [](const GraphWork & piece) {
        Json row = {{ "finish", piece.finish }, { "kind", work_name(piece.kind) }, { "resource", piece.resource },
                    { "scope", piece.scope }, { "start", piece.start }};
        if (piece.repeat_count != 1) row["repeat_count"] = piece.repeat_count;
        if (piece.copy) row["copy"] = piece.copy->document();
        return row;
    });
}

} // namespace

Json CoarseGraph::document(bool include_environment) const {
    auto result = Json::object();
    graph_fields(*this, include_environment, nullptr, [&](std::string_view key, const Json & value) { result[key] = value; },
                 [&](std::string_view key, const auto & rows, auto encode) {
        Json::Array array;
        array.reserve(rows.size());
        for (const auto & row : rows) {
            auto record = encode(row);
            if (key != "edges") record["id"] = array.size();
            array.push_back(std::move(record));
        }
        result[key] = std::move(array);
    });
    return result;
}

void CoarseGraph::write(std::ostream & output, const Json * evidence) const {
    char separator = '{';
    const auto field = [&](std::string_view key) {
        output << std::exchange(separator, ',') << '"' << key << "\":";
    };
    graph_fields(*this, true, evidence, [&](std::string_view key, const Json & value) { field(key);
        const auto encoded = wire_json(value);
        if (!encoded) throw DiagnosticError(encoded.error());
        output << *encoded; },
                 [&](std::string_view key, const auto & rows, auto encode) {
        field(key);
        output << '[';
        for (auto row = rows.begin(); row != rows.end(); ++row) {
            if (row != rows.begin()) output << ',';
            auto record = encode(*row);
            if (key != "edges") record["id"] = static_cast<std::size_t>(row - rows.begin());
            const auto encoded = wire_json(record);
            if (!encoded) throw DiagnosticError(encoded.error());
            output << *encoded;
        }
        output << ']';
    });
    output << '}';
}

bool CoarseGraph::contains(std::size_t scope, std::size_t descendant) const {
    while (descendant > scope) descendant = *scopes[descendant].info.parent;
    return descendant == scope;
}

ActionLayout CoarseGraph::action_layout(std::span<const std::size_t> action_roots) const {
    std::vector<std::vector<std::size_t>> children(scopes.size()), owned(scopes.size());
    std::vector<bool> selected(scopes.size());
    selected[0] = true;
    for (const auto root : action_roots) selected.at(root) = true;
    std::vector<std::string> scope_semantics;
    scope_semantics.reserve(scopes.size());
    for (std::size_t scope = 0; scope < scopes.size(); ++scope) {
        const auto & info = scopes[scope].info;
        if (info.parent) children[*info.parent].push_back(scope);
        scope_semantics.push_back(canonical_utf8(Json::array({info.role, info.site, info.implementation,
                                                             static_cast<bool>(selected[scope])})).value());
    }
    const auto internal_resource_port = [](std::size_t scope, const auto & port) {
        return scope == 0 && (port.name.starts_with("resource.enter/") || port.name.starts_with("resource.exit/"));
    };
    std::vector<Json::Array> roles(events.size());
    std::vector<EventAdjacency::Edge> dependencies;
    std::vector<std::vector<std::pair<std::string_view, std::size_t>>> from(events.size()), to(events.size());
    const auto relate = [&](std::size_t source, std::size_t target, std::string_view kind) {
        dependencies.emplace_back(source, target);
        from[source].emplace_back(kind, target);
        to[target].emplace_back(kind, source);
    };
    for (const auto & piece : work) {
        const Json physical = piece.copy ? piece.copy->document() : Json(nullptr);
        roles[piece.start].push_back(Json::array({"work.start", scope_semantics[piece.scope], work_name(piece.kind),
                                                piece.repeat_count, physical}));
        roles[piece.finish].push_back(Json::array({"work.finish", scope_semantics[piece.scope], work_name(piece.kind),
                                                 piece.repeat_count, physical}));
        relate(piece.start, piece.finish, work_name(piece.kind));
    }
    for (const auto & edge : edges) relate(edge.source, edge.target, relation_name(edge.kind));
    for (std::size_t scope = 0; scope < scopes.size(); ++scope) {
        for (const auto & port : scopes[scope].ports) {
            if (internal_resource_port(scope, port)) continue;
            roles[port.event].push_back(Json::array({"port", scope_semantics[scope], direction_name(port.direction), port.name}));
            if (port.wait) roles[port.wait->begin].push_back(Json::array({"wait", scope_semantics[scope], port.name}));
            if (port.rendezvous) roles[*port.rendezvous].push_back(Json::array({"rendezvous", scope_semantics[scope], port.name}));
        }
        for (const auto & access : scopes[scope].kv_accesses) {
            roles[access.start].push_back(Json::array({"kv.start", scope_semantics[scope], access.value.pool, access.value.layer, state_access_name(access.value.access)}));
            roles[access.finish].push_back(Json::array({"kv.finish", scope_semantics[scope], access.value.pool, access.value.layer, state_access_name(access.value.access)}));
        }
        for (const auto & access : scopes[scope].slot_accesses) {
            roles[access.start].push_back(Json::array({"slot.start", scope_semantics[scope], access.value.pool, access.value.field, state_access_name(access.value.access)}));
            roles[access.finish].push_back(Json::array({"slot.finish", scope_semantics[scope], access.value.pool, access.value.field, state_access_name(access.value.access)}));
        }
    }
    for (std::size_t event = 0; event < events.size(); ++event) {
        auto & anchors = roles[event];
        std::ranges::sort(anchors, std::less{});
        const auto & lane = resources[events[event].resource];
        anchors.insert(anchors.begin(), Json::array({scope_semantics[events[event].scope], resource_name(lane.kind), lane.rank, lane.role, lane.serial}));
    }

    // Unnamed boundaries inherit semantic anchors along their incoming and outgoing paths.
    const EventAdjacency adjacency(events.size(), std::move(dependencies));
    const auto topological = dependency_order(adjacency);
    std::vector<std::string> upstream(events.size()), downstream(events.size()), anchors;
    anchors.reserve(events.size());
    for (auto & role : roles) anchors.push_back(canonical_utf8(Json(std::move(role))).value());
    const auto summarize = [&](std::size_t id, const auto & neighbors, const auto & summaries) {
        Json::Array links;
        for (const auto & [kind, peer] : neighbors[id]) links.push_back(Json::array({kind, summaries[peer]}));
        std::ranges::sort(links, std::less{});
        return sha256(canonical_utf8(Json::array({anchors[id], Json(std::move(links))})).value());
    };
    for (const auto id : topological) upstream[id] = summarize(id, to, upstream);
    for (const auto id : topological | std::views::reverse) downstream[id] = summarize(id, from, downstream);
    const auto semantic = [&](std::size_t id) { return std::tie(anchors[id], upstream[id], downstream[id]); };
    for (const auto event : dependency_order(adjacency, [&](auto left, auto right) { return semantic(right) < semantic(left); }))
        owned[events[event].scope].push_back(event);

    std::vector<Json::Array> scope_anchors(scopes.size());
    std::vector<std::string> subtree(scopes.size());
    for (std::size_t event = 0; event < events.size(); ++event)
        scope_anchors[events[event].scope].push_back(Json::array({upstream[event], downstream[event]}));
    for (std::size_t scope = scopes.size(); scope-- > 0;) {
        auto & local = scope_anchors[scope];
        for (const auto & port : scopes[scope].ports) {
            if (!internal_resource_port(scope, port))
                local.push_back(Json::array({port.name, direction_name(port.direction), port_use_name(port.use),
                                             upstream[port.event], downstream[port.event]}));
        }
        for (const auto & slot : scopes[scope].info.state_slots) {
            auto declaration = slot.document();
            declaration.members().erase("owner_scope");
            local.push_back(std::move(declaration));
        }
        const auto access_key = [&](const auto & access, const std::string & slot) {
            local.push_back(Json::array({"state.access", upstream[access.start], downstream[access.start],
                                        upstream[access.finish], downstream[access.finish], access.value.pool,
                                        slot, state_access_name(access.value.access)}));
        };
        for (const auto & access : scopes[scope].kv_accesses)
            access_key(access, "kv:" + std::to_string(access.value.layer));
        for (const auto & access : scopes[scope].slot_accesses)
            access_key(access, "slot:" + access.value.field);
        std::ranges::sort(local, std::less{});
        auto & siblings = children[scope];
        std::ranges::sort(siblings, [&](auto left, auto right) {
            return std::tie(scope_semantics[left], subtree[left]) < std::tie(scope_semantics[right], subtree[right]);
        });
        Json::Array descendants;
        for (const auto child : siblings) descendants.emplace_back(subtree[child]);
        subtree[scope] = sha256(canonical_utf8(Json::array({scope_semantics[scope], Json(std::move(local)),
                                                           Json(std::move(descendants))})).value());
    }
    std::vector<std::size_t> order{0}, scope_ids(scopes.size()), owners(scopes.size());
    order.reserve(scopes.size());
    auto actions = Json::array();
    for (std::size_t position = 0; position < order.size(); ++position) {
        const auto scope = order[position];
        const auto & info = scopes[scope].info;
        scope_ids[scope] = position;
        const auto parent_action = info.parent ? owners[*info.parent] : 0;
        owners[scope] = parent_action;
        if (selected[scope]) {
            owners[scope] = actions.size();
            Json action{{"action_slot", owners[scope]}, {"action_kind", info.role}};
            if (info.parent) action["parent_action_slot"] = parent_action;
            actions.push_back(std::move(action));
        }
        for (const auto child : children[scope]) order.push_back(child);
    }

    // Equal resource roles can occur in one action. Their uses distinguish the lanes without native IDs.
    struct LaneUse {
        std::vector<std::size_t> owners;
        std::vector<std::tuple<std::size_t, Direction, std::string_view>> ports;
        std::vector<std::pair<std::size_t, WorkKind>> work;
        auto operator<=>(const LaneUse &) const = default;
    };
    std::vector<LaneUse> uses(resources.size());
    for (const auto scope : order) {
        for (const auto event : owned[scope]) uses[events[event].resource].owners.push_back(scope_ids[scope]);
        for (const auto & port : scopes[scope].ports) {
            if (!internal_resource_port(scope, port))
                uses[events[port.event].resource].ports.emplace_back(scope_ids[scope], port.direction, port.name);
        }
    }
    for (const auto & piece : work) uses[piece.resource].work.emplace_back(scope_ids[piece.scope], piece.kind);

    using Lane = std::tuple<ResourceKind, std::int64_t, std::string_view, bool>;
    std::map<Lane, std::vector<std::size_t>> lanes;
    for (std::size_t resource = 0; resource < resources.size(); ++resource) {
        if (uses[resource].owners.empty()) continue;
        const auto & lane = resources[resource];
        lanes[{lane.kind, lane.rank, lane.role, lane.serial}].push_back(resource);
    }
    auto logical_resources = StructuredValue::array();
    std::vector<std::size_t> resource_ids(resources.size());
    for (auto & [lane, group] : lanes) {
        const auto & [kind, rank, role, serial] = lane;
        if (group.size() > 1) {
            for (const auto resource : group) {
                std::ranges::sort(uses[resource].ports);
                std::ranges::sort(uses[resource].work);
            }
            std::ranges::sort(group, std::less{}, [&](auto resource) -> const LaneUse & { return uses[resource]; });
            if (std::ranges::adjacent_find(group, std::equal_to{}, [&](auto resource) -> const LaneUse & { return uses[resource]; }) != group.end())
                throw std::invalid_argument("action timing has indistinguishable uses of resource role " + std::string(role));
        }
        for (const auto resource : group) {
            resource_ids[resource] = logical_resources.size();
            logical_resources.push_back({{"resource_slot", logical_resources.size()},
                {"kind", resource_name(kind)}, {"rank", rank}, {"role", role}, {"serial", serial}});
        }
    }

    // Keep the template's within-scope boundary order on each logical lane. Raw graph IDs never cross runs.
    ActionLayout result;
    std::vector<std::size_t> event_ids(events.size()), lane_orders(resources.size());
    auto event_declarations = Json::array();
    auto declarations = StructuredValue::array();
    for (const auto scope : order) {
        auto & local = owned[scope];
        std::stable_sort(local.begin(), local.end(), [&](auto left, auto right) {
            return resource_ids[events[left].resource] < resource_ids[events[right].resource];
        });
        auto positions = StructuredValue::array();
        for (const auto event : local) {
            const auto lane = events[event].resource;
            const auto slot = result.event_bindings.size();
            event_ids[event] = slot;
            result.event_bindings.push_back({slot, event});
            Json declaration{{"event_slot", slot}, {"scope_slot", scope_ids[scope]}, {"owner_action_slot", owners[scope]},
                             {"resource_slot", resource_ids[lane]}};
            if (resources[lane].serial) declaration["lane_order"] = lane_orders[lane]++;
            event_declarations.push_back(std::move(declaration));
            positions.push_back(resource_ids[lane]);
        }
        const auto & info = scopes[scope].info;
        const StructuredValue parent = info.parent ? StructuredValue(scope_ids[*info.parent]) : nullptr;
        declarations.push_back({{"scope_slot", scope_ids[scope]}, {"parent_scope_slot", parent},
            {"owner_action_slot", owners[scope]}, {"role", info.role}, {"site", info.site},
            {"implementation", info.implementation}, {"resource_slots", std::move(positions)}});
    }

    auto interfaces = StructuredValue::array();
    for (const auto scope : order) {
        for (const auto & port : scopes[scope].ports) {
            if (internal_resource_port(scope, port)) continue;
            const StructuredValue wait = port.wait ? StructuredValue(event_ids[port.wait->begin]) : nullptr;
            const StructuredValue rendezvous = port.rendezvous ? StructuredValue(event_ids[*port.rendezvous]) : nullptr;
            interfaces.push_back({{"scope_slot", scope_ids[scope]}, {"owner_action_slot", owners[scope]}, {"name", port.name},
                {"direction", direction_name(port.direction)}, {"event_slot", event_ids[port.event]},
                {"wait_event_slot", wait}, {"rendezvous_event_slot", rendezvous}, {"use", port_use_name(port.use)}});
        }
    }
    std::ranges::sort(interfaces.elements(), std::less{});

    auto intervals = StructuredValue::array();
    for (const auto & piece : work) {
        Json physical{{"repeat_count", piece.repeat_count}};
        if (piece.copy) physical["copy"] = piece.copy->document();
        intervals.push_back({{"scope_slot", scope_ids[piece.scope]}, {"owner_action_slot", owners[piece.scope]},
            {"resource_slot", resource_ids[piece.resource]}, {"kind", work_name(piece.kind)},
            {"start_event_slot", event_ids[piece.start]}, {"finish_event_slot", event_ids[piece.finish]},
            {"physical_work", std::move(physical)}});
    }
    std::ranges::sort(intervals.elements(), [](const auto & left, const auto & right) {
        const auto key = [](const auto & row) {
            return std::tuple(row.at("scope_slot"), row.at("resource_slot"), row.at("start_event_slot"), row.at("finish_event_slot"));
        };
        return key(left) < key(right);
    });
    auto accesses = Json::array();
    const auto add_access = [&](std::size_t scope, const std::string & domain, const std::string & name,
                                StateAccess access, std::size_t start, std::size_t finish) {
        const Json slot{{"owner_scope", scope}, {"state_domain", domain}, {"slot_name", name}};
        accesses.push_back({{"state_slot", slot}, {"kind", state_access_name(access)},
            {"permission", state_access_name(access)}, {"start_event_slot", event_ids[start]}, {"finish_event_slot", event_ids[finish]}});
    };
    for (const auto scope : order) {
        for (const auto & access : scopes[scope].kv_accesses)
            add_access(scope_ids[scope], access.value.pool, "kv:" + std::to_string(access.value.layer),
                       access.value.access, access.start, access.finish);
        for (const auto & access : scopes[scope].slot_accesses)
            add_access(scope_ids[scope], access.value.pool, "slot:" + access.value.field,
                       access.value.access, access.start, access.finish);
    }
    auto declarations_of_state = Json::array();
    for (const auto scope : order) {
        for (const auto & slot : scopes[scope].info.state_slots) {
            auto declaration = slot.document();
            declaration["owner_scope"] = scope_ids[slot.owner_scope];
            declaration["value_type"] = slot.slot_name.starts_with("kv:") ? "kv_slice" : "request_slot";
            declaration["aliases"] = Json::array();
            declarations_of_state.push_back(std::move(declaration));
        }
    }
    std::ranges::sort(declarations_of_state.elements(), std::less{});
    auto relations = Json::array();
    for (const auto & edge : edges)
        relations.push_back({{"from_slot", event_ids[edge.source]}, {"to_slot", event_ids[edge.target]},
                             {"relation", relation_name(edge.kind)}});
    std::ranges::sort(relations.elements(), std::less{});
    std::ranges::sort(accesses.elements(), std::less{});
    result.identity = {{"schema_version", "prologue.action_layout.v2"},
        {"actions", std::move(actions)},
        {"resources", std::move(logical_resources)}, {"scopes", std::move(declarations)},
        {"events", std::move(event_declarations)}, {"ports", std::move(interfaces)},
        {"work", std::move(intervals)}, {"relations", std::move(relations)},
        {"state_slots", std::move(declarations_of_state)}, {"state_accesses", std::move(accesses)}};
    return result;
}

std::vector<HostTail> CoarseGraph::action_host_tails() const {
    const auto & root = scopes.front();
    std::set<std::size_t> host_finishes;
    for (const auto & piece : work) {
        if (piece.scope == 0 && piece.kind == WorkKind::Host) host_finishes.insert(piece.finish);
    }

    std::set<std::size_t> named;
    for (const auto & port : root.ports) {
        if (!port.name.starts_with("resource.enter/") && !port.name.starts_with("resource.exit/"))
            named.insert(port.event);
    }

    std::vector<HostTail> tails;
    for (const auto & port : root.ports) {
        if (!port.name.starts_with("resource.exit/")) continue;
        const auto lane = events[port.event].resource;
        const auto & resource = resources[lane];
        if (resource.kind != ResourceKind::Thread || named.contains(port.event)
            || !host_finishes.contains(port.event))
            continue;

        // The role's release is a boundary of the action even when its internal submissions differ.
        tails.push_back({ Json::array({root.info.role, root.info.site, root.info.implementation, resource.role}), port.event });
    }
    return tails;
}

std::size_t CoarseGraph::input_event_index(std::int64_t external_id) const {
    if (const auto event = input_event_ids_.find(external_id); event != input_event_ids_.end()) return event->second;
    throw DiagnosticError({ErrorCode::invalid_reference, "/boundaries/event", "undefined input event ID"});
}

std::int64_t CoarseGraph::input_event_id(std::size_t index) const {
    return external_event_ids_.at(index);
}

std::size_t CoarseGraph::common_scope(std::size_t left, std::size_t right) const {
    while (left != right) {
        if (left > right) left = *scopes[left].info.parent;
        else right = *scopes[right].info.parent;
    }
    return left;
}

const GraphPort & GraphScope::port(std::string_view name, Direction direction) const {
    const auto found = std::ranges::find_if(ports, [&](const auto & boundary) { return boundary.name == name && boundary.direction == direction; });
    if (found == ports.end()) throw std::invalid_argument("scope has no required port: " + std::string(name));
    return *found;
}

void CoarseGraph::validate() const {
    if (!environment || !environment->is_object() || scopes.empty())
        throw std::invalid_argument("coarse graph requires an environment and a root scope");
    validate_resources();
    validate_events();
    OrderedIntervals intervals;
    validate_ports(intervals);
    validate_state_access(intervals);
    validate_edges(intervals);
}

void CoarseGraph::validate_resources() const {
    std::set<std::tuple<ResourceKind, std::int64_t, std::string>> resource_ids;
    for (const auto & resource : resources) {
        if (!resource_ids.emplace(resource.kind, resource.rank, resource.identity).second)
            throw std::invalid_argument("coarse graph declares the same native resource twice");
    }
}

void CoarseGraph::validate_events() const {
    for (const auto & event : events) {
        if (event.scope >= scopes.size() || event.resource >= resources.size()) throw std::invalid_argument("graph event has an undefined scope or resource");
    }
}

std::size_t CoarseGraph::packed_row_owner(std::size_t scope, const RowCall & row) const {
    auto owner = scope;
    for (std::size_t depth = 0; depth < row.packing_depth; ++depth) {
        const auto parent = scopes.at(owner).info.parent;
        if (!parent || *parent >= owner) throw std::invalid_argument("row call packing owner is outside its ancestors");
        owner = *parent;
    }
    return owner;
}

void CoarseGraph::validate_ports(OrderedIntervals & ordered_intervals) const {
    std::map<std::string, std::string> buffers;
    struct TableWrites {
        std::string source_storage;
        std::set<std::size_t> members;
    };
    std::map<std::pair<std::size_t, std::string>, TableWrites> row_writers;
    for (std::size_t scope = 0; scope < scopes.size(); ++scope) {
        const auto parent = scopes[scope].info.parent;
        if ((scope == 0 && parent) || (scope != 0 && (!parent || *parent >= scope)))
            throw std::invalid_argument("graph scopes require one root and parents before children");

        if (const auto & row = scopes[scope].info.row_call) {
            if (!parent) throw std::invalid_argument("a row call requires a parent packing its destination");
            const auto pack_owner = packed_row_owner(scope, *row);
            const auto & packed = scopes[pack_owner].port(row->parent_port, Direction::Output);
            const auto & source = scopes[scope].port(row->source_port, Direction::Input);
            const auto & destination = scopes[scope].port(row->destination_port, Direction::Output);
            if (!packed.tensor || !packed.tensor->packing || !source.tensor || !destination.tensor)
                throw std::invalid_argument("row call requires its input slice, written slice and packed parent output");
            const auto members = admitted_members(*scopes[scope].info.work);
            const auto local = admitted_members(*scopes[*parent].info.work);
            if (members.size() != 1 || row->member >= local.size() || members.front() != local[row->member])
                throw std::invalid_argument("row call member differs from its immediate caller");
            const auto all = admitted_members(*scopes[pack_owner].info.work);
            const auto member = std::ranges::find_if(all, [&](const auto & value) { return value.at("id") == members.front().at("id"); });
            if (member == all.end()) throw std::invalid_argument("row call has no admitted packing member");
            const auto position = static_cast<std::size_t>(member - all.begin());
            const auto & slice = packed.tensor->packing->slices.at(position);
            const auto length = slice.at("target")[1].get<std::int64_t>() - slice.at("target")[0].get<std::int64_t>();
            const std::vector<std::int64_t> shape{ length };
            auto & writes = row_writers[{pack_owner, row->parent_port}];
            if (writes.members.empty()) writes.source_storage = source.tensor->storage;
            if (writes.source_storage != source.tensor->storage || packed.use != PortUse::Data || destination.use != PortUse::Data
                || member->at("id") != slice.at("request") || source.tensor->shape != shape || destination.tensor->shape != shape
                || destination.tensor->storage != packed.tensor->storage || destination.tensor->dtype != packed.tensor->dtype
                || destination.tensor->writer != scope || !writes.members.insert(position).second)
                throw std::invalid_argument("row call does not own the declared member and destination slice");

            // Publishing a packed output must follow every contributing device write, including writes on other streams.
            if (destination.event != packed.event) ordered_intervals.emplace(destination.event, packed.event);
        }
        if (scopes[scope].communication) {
            scopes[scope].communication->validate();
            if (scopes[scope].communication->ordered_service && scope != 0)
                throw std::invalid_argument("ordered peer service requires its own invocation");
            for (const auto & field : scopes[scope].communication->agreements) {
                const auto & port = scopes[scope].port(field.port, field.direction);
                if ((port.use != PortUse::Data && port.use != PortUse::Metadata) || !port.tensor)
                    throw std::invalid_argument("communication payload agreement requires a tensor port");
            }
        }
        std::size_t rendezvous = 0;
        std::set<std::pair<Direction, std::string>> ports;

        for (const auto & port : scopes[scope].ports) {
            if (port.name.empty() || !ports.emplace(port.direction, port.name).second || port.event >= events.size())
                throw std::invalid_argument("scope has an invalid or duplicate port");
            if (port.use == PortUse::Data && !port.tensor) throw std::invalid_argument("data ports require a tensor binding");
            if (port.use == PortUse::Signal && (port.signal.empty() || port.relation != Relation::Signal || port.tensor || port.wait || port.rendezvous))
                throw std::invalid_argument("completion signals require an identity and a pure signal boundary");
            if (port.tensor && port.tensor->writer && *port.tensor->writer >= scopes.size())
                throw std::invalid_argument("tensor writer is outside the observed scope tree");
            if (port.tensor && port.tensor->allocation && *port.tensor->allocation >= scopes.size())
                throw std::invalid_argument("tensor allocation is outside the observed scope tree");
            if (port.tensor && !port.tensor->buffer.empty()) {
                const auto & tensor = *port.tensor;
                const auto [found, inserted] = buffers.emplace(tensor.buffer, tensor.storage);
                if (tensor.allocation || (!inserted && found->second != tensor.storage))
                    throw std::invalid_argument("declared persistent buffer changes its allocation");
            }
            if (port.rendezvous) {
                ++rendezvous;

                if (!scopes[scope].communication || *port.rendezvous >= events.size() || port.direction != Direction::Output || port.use != PortUse::Control
                    || port.relation != Relation::Communication || port.tensor || port.wait)
                    throw std::invalid_argument("invalid communication completion port");
                if (resources[events[*port.rendezvous].resource].rank != scopes[scope].communication->rank
                    || resources[events[port.event].resource].rank != scopes[scope].communication->rank)
                    throw std::invalid_argument("communication boundary belongs to another rank");
                ordered_intervals.emplace(*port.rendezvous, port.event);
            }
            if (port.wait) {
                const auto & wait = *port.wait;
                if (port.direction != Direction::Input || port.use != PortUse::Control || port.relation != Relation::Signal || port.tensor
                    || wait.resource >= resources.size() || resources[wait.resource].kind != ResourceKind::Stream || wait.begin >= events.size()
                    || events[wait.begin].resource != events[port.event].resource)
                    throw std::invalid_argument("invalid stream wait port");
                if (resources.at(events[port.event].resource).kind != ResourceKind::Thread)
                    throw std::invalid_argument("stream synchronization requires a host thread boundary");
                if (wait.begin != port.event) ordered_intervals.emplace(wait.begin, port.event);
            }
        }
        if (rendezvous != (scopes[scope].communication ? 1U : 0U)) throw std::invalid_argument("communication scope requires one completion port");
    }
    for (const auto & [output, writers] : row_writers) {
        const auto & tensor = *scopes[output.first].port(output.second, Direction::Output).tensor;
        if (writers.members.size() != tensor.packing->slices.size()) throw std::invalid_argument("packed output has a member without a row writer");
    }
}

void CoarseGraph::validate_state_access(OrderedIntervals & ordered_intervals) const {
    for (std::size_t scope = 0; scope < scopes.size(); ++scope) {
        std::map<std::pair<std::string_view, std::string_view>, const StateSlot *> slots;
        for (const auto & slot : scopes[scope].info.state_slots) {
            const std::pair<std::string_view, std::string_view> identity{slot.state_domain, slot.slot_name};
            if (slot.owner_scope != scope || !slots.emplace(identity, &slot).second)
                throw DiagnosticError({ErrorCode::invalid_reference, "/scopes/state_slots", "state slot owner differs or slot is repeated"});
        }
        const auto check_interval = [&](const auto & access, const std::string & name) {
            const auto slot = slots.find({access.value.pool, name});
            if (slot == slots.end() || !slot->second->permissions.contains(access.value.access))
                throw DiagnosticError({ErrorCode::invalid_reference, "/scopes/state_slots", "undeclared or unauthorized state access"});
            if (access.value.pool.empty()) throw std::invalid_argument("state access has no pool binding");
            if (access.start >= events.size() || access.finish >= events.size() || !contains(events[access.start].scope, scope)
                || !contains(events[access.finish].scope, scope))
                throw std::invalid_argument("state access has an invalid semantic interval");
            const auto resource = events[access.start].resource;
            if (resource != events[access.finish].resource) throw std::invalid_argument("state access interval changes execution resource");
            ordered_intervals.emplace(access.start, access.finish);
        };
        for (const auto & access : scopes[scope].kv_accesses) {
            access.value.slice.validate();
            check_interval(access, "kv:" + std::to_string(access.value.layer));
        }
        for (const auto & access : scopes[scope].slot_accesses) {
            if (access.value.field.empty() || access.value.members.empty()) throw std::invalid_argument("slot access has an incomplete binding");
            check_interval(access, "slot:" + access.value.field);
        }
    }
}

void CoarseGraph::validate_edges(const OrderedIntervals & ordered_intervals) const {
    // A work interval contributes start -> finish; waiting itself contributes no additional cost.
    std::vector<EventAdjacency::Edge> dependencies;
    dependencies.reserve(edges.size() + work.size());
    std::set<EventAdjacency::Edge> serial_links;
    std::vector<std::optional<std::size_t>> work_finish(events.size());
    std::set<std::size_t> collective_scopes;
    for (const auto & piece : work) {
        if (piece.scope >= scopes.size() || piece.resource >= resources.size() || piece.start >= events.size() || piece.finish >= events.size()
            || piece.start == piece.finish || piece.kind == WorkKind::Wait || piece.kind == WorkKind::Boundary)
            throw std::invalid_argument("invalid coarse work interval");
        if (events[piece.start].resource != piece.resource || events[piece.finish].resource != piece.resource)
            throw std::invalid_argument("work interval changes resource between entry and completion");
        if (!contains(events[piece.start].scope, piece.scope) || !contains(events[piece.finish].scope, piece.scope))
            throw std::invalid_argument("work interval is owned by an unrelated semantic scope");
        require_repeat(piece.repeat_count);
        if (piece.copy) piece.copy->bytes(scopes[piece.scope].info.parameters);
        if (piece.kind == WorkKind::Collective) {
            const auto & group = scopes[piece.scope].communication;
            if (!group || std::ranges::find(group->required, group->rank) == group->required.end()
                || resources[piece.resource].rank != group->rank || !collective_scopes.insert(piece.scope).second)
                throw std::invalid_argument("collective work requires one interval on its participating rank's resource");
            if (group->ordered_service && resources[piece.resource].kind != ResourceKind::Service)
                throw std::invalid_argument("ordered peer service requires a staged transport interval");
        }
        if (work_finish[piece.start]) throw std::invalid_argument("coarse work is charged twice at one entry boundary");

        work_finish[piece.start] = piece.finish;
        dependencies.emplace_back(piece.start, piece.finish);
        serial_links.emplace(piece.start, piece.finish);
    }
    if (scopes.front().communication && scopes.front().communication->ordered_service && !collective_scopes.contains(0))
        throw std::invalid_argument("ordered peer service requires a collective interval");
    for (const auto & edge : edges) {
        if (edge.source >= events.size() || edge.target >= events.size() || edge.source == edge.target)
            throw std::invalid_argument("invalid coarse dependency endpoint");
        dependencies.emplace_back(edge.source, edge.target);
        if (edge.kind == Relation::Order) serial_links.emplace(edge.source, edge.target);
    }
    const EventAdjacency successors(events.size(), std::move(dependencies));
    const auto order = dependency_order(successors);
    std::vector<std::optional<std::size_t>> frontiers(resources.size());
    std::vector<std::size_t> positions(events.size());
    for (std::size_t index = 0; index < order.size(); ++index) {
        const auto event = order[index];
        positions[event] = index;

        // Serial resources must carry an explicit chain, not rely on a topological tie-break.
        const auto resource = events[event].resource;
        if (resources[resource].serial) {
            if (frontiers[resource] && !serial_links.contains({*frontiers[resource], event}))
                throw std::invalid_argument("serial resource has incomparable or discontinuous event boundaries");
            if (frontiers[resource] && work_finish[*frontiers[resource]] && *work_finish[*frontiers[resource]] != event)
                throw std::invalid_argument("coarse work crosses an unsplit serial resource boundary");
            frontiers[resource] = event;
        }
    }
    if (order.size() != events.size()) throw std::invalid_argument("coarse graph contains a dependency cycle");

    // Topological order alone cannot prove causality across resources or concurrent service intervals.
    for (const auto & [start, finish] : ordered_intervals) {
        if (positions[start] >= positions[finish]) throw std::invalid_argument("semantic interval must start before it finishes");
        const auto resource = events[start].resource;
        if (resource == events[finish].resource && resources[resource].serial) continue;

        std::vector<bool> reached(events.size());
        std::vector<std::size_t> pending{ start };
        reached[start] = true;
        while (!pending.empty() && !reached[finish]) {
            const auto event = pending.back();
            pending.pop_back();
            for (const auto target : successors[event]) {
                if (reached[target] || positions[target] > positions[finish]) continue;
                reached[target] = true;
                pending.push_back(target);
            }
        }
        if (!reached[finish])
            throw std::invalid_argument("semantic interval has no causal path: " + std::to_string(start) + " -> " + std::to_string(finish));
    }
}

} // namespace prologue
