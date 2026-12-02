#include "core/contracts/checked_duration.hpp"
#include "core/contracts/sha256.hpp"

#include "core/graph/graph.hpp"

#include "core/graph/wire_ids.hpp"

#include "core/graph/dependency_order.hpp"
#include "core/graph/serial_lane.hpp"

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

Result<void> check_projection_evidence(const StructuredValue & evidence, const GraphBuilder & graph,
                                       const WireIds & event_ids, const WireIds & work_ids) {
    const auto bad = [] {
        return std::unexpected(Diagnostic{ErrorCode::invalid_reference, "/evidence", "inconsistent projection evidence"});
    };
    const JsonCursor cursor(evidence, "/evidence");
    if (auto known = cursor.require_fields({"clock", "window_ns", "events", "work"}); !known)
        return std::unexpected(known.error());
    const auto event_rows = cursor.as<StructuredValue::Array>("events");
    const auto work_rows = cursor.as<StructuredValue::Array>("work");
    if (!event_rows || !work_rows || (**event_rows).size() != graph.events.size()
        || (**work_rows).size() != graph.work.size()) return bad();
    std::set<std::size_t> events, works;
    for (std::size_t index = 0; index < (**event_rows).size(); ++index) {
        const JsonCursor row((**event_rows)[index], "/evidence/events/" + std::to_string(index));
        if (auto known = row.require_fields({"event_id", "order", "span", "time_ns", "anchors"}); !known)
            return std::unexpected(known.error());
        const auto event = event_ids.resolve(row, "event_id");
        const auto order = row.read<std::size_t>("order");
        const auto primary = row.read<std::size_t>("span");
        const auto time = row.field("time_ns");
        if (!event || !events.insert(*event).second || !order || !primary
            || !time || (!time->value().is_null() && !time->read<std::size_t>())) return bad();
        const auto anchors = row.as<StructuredValue::Array>("anchors");
        if (!anchors) return bad();
        std::set<std::size_t> native_spans;
        for (std::size_t ordinal = 0; ordinal < (**anchors).size(); ++ordinal) {
            const JsonCursor position((**anchors)[ordinal], row.pointer() + "/anchors/" + std::to_string(ordinal));
            if (auto known = position.require_fields({"span", "order"}); !known) return std::unexpected(known.error());
            const auto span = position.read<std::size_t>("span");
            if (!span || position.read<std::size_t>("order") != *order || !native_spans.insert(*span).second) return bad();
        }
        if (!native_spans.contains(*primary)) return bad();
    }
    for (std::size_t index = 0; index < (**work_rows).size(); ++index) {
        const JsonCursor row((**work_rows)[index], "/evidence/work/" + std::to_string(index));
        if (auto known = row.require_fields({"work_id", "rule", "repeat_count", "ranges", "submission_sources"}); !known)
            return std::unexpected(known.error());
        const auto id = work_ids.resolve(row, "work_id");
        if (!id || !works.insert(*id).second || row.read<std::int64_t>("repeat_count") != graph.work[*id].repeat_count.value())
            return bad();
        const auto ranges = row.as<StructuredValue::Array>("ranges");
        if (!ranges || (**ranges).empty()) return bad();
        std::optional<std::size_t> previous;
        for (std::size_t ordinal = 0; ordinal < (**ranges).size(); ++ordinal) {
            const JsonCursor position((**ranges)[ordinal], row.pointer() + "/ranges/" + std::to_string(ordinal));
            if (auto known = position.require_fields({"span", "begin", "end", "span_begin", "span_end"}); !known)
                return std::unexpected(known.error());
            const auto begin = position.read<std::size_t>("begin");
            const auto end = position.read<std::size_t>("end");
            if (!position.read<std::size_t>("span") || !begin || !end || *begin >= *end || (previous && *previous != *begin))
                return bad();
            previous = *end;
        }
        const auto submissions = row.as<StructuredValue::Array>("submission_sources");
        if (!submissions) return bad();
        for (std::size_t ordinal = 0; ordinal < (**submissions).size(); ++ordinal) {
            const JsonCursor position((**submissions)[ordinal], row.pointer() + "/submission_sources/" + std::to_string(ordinal));
            if (auto known = position.require_fields({"span", "order"}); !known) return std::unexpected(known.error());
            if (!position.read<std::size_t>("span") || !position.read<std::size_t>("order")) return bad();
        }
    }
    return {};
}

template<class GraphAccess>
Result<void> read_accesses(const JsonCursor & scope, std::string_view field, const WireIds & events,
                           std::vector<GraphAccess> & result) {
    using Access = decltype(std::declval<GraphAccess>().value);
    const auto rows = scope.as<StructuredValue::Array>(field);
    if (!rows) return std::unexpected(rows.error());
    const auto pointer = append_json_pointer(scope.pointer(), field);
    for (std::size_t index = 0; index < (**rows).size(); ++index) {
        const auto & value = (**rows)[index];
        const JsonCursor row(value, append_json_pointer(pointer, std::to_string(index)));
        auto access = [&]() -> Result<GraphAccess> {
            auto decoded_value = Access::read(row);
            if (!decoded_value) return std::unexpected(std::move(decoded_value.error()));
            auto decoded_start = events.resolve(row, "start");
            if (!decoded_start) return std::unexpected(std::move(decoded_start.error()));
            auto decoded_finish = events.resolve(row, "finish");
            if (!decoded_finish) return std::unexpected(std::move(decoded_finish.error()));
            return GraphAccess{*std::move(decoded_value), *std::move(decoded_start), *std::move(decoded_finish)};
        }();
        if (!access) return std::unexpected(std::move(access.error()));
        result.push_back(*std::move(access));
    }
    return {};
}

} // namespace

Result<CoarseGraph> CoarseGraph::read(const StructuredValue & source) {
    if (!source.is_object()) return invalid_value("expected a graph object");
    if (auto checked = require_fields(source.members(), {"environment", "resources", "scopes", "events", "work", "edges", "evidence"}, ""); !checked)
        return std::unexpected(std::move(checked.error()));
    const JsonCursor cursor(source);
    const auto resource_ids = cursor.field("resources").and_then(WireIds::read);
    if (!resource_ids) return std::unexpected(resource_ids.error());
    const auto event_ids = cursor.field("events").and_then(WireIds::read);
    if (!event_ids) return std::unexpected(event_ids.error());
    const auto work_ids = cursor.field("work").and_then(WireIds::read);
    if (!work_ids) return std::unexpected(work_ids.error());
    auto scope_ids = cursor.field("scopes").and_then(WireIds::read);
    if (!scope_ids) return std::unexpected(std::move(scope_ids.error()));
    if (auto ordered = scope_ids->order_scopes(); !ordered) return std::unexpected(std::move(ordered.error()));
    const auto environment = cursor.field("environment");
    if (!environment) return std::unexpected(environment.error());
    GraphBuilder result;
    result.environment = std::make_shared<const StructuredValue>(environment->value());
    for (const auto * resource : resource_ids->rows()) {
        const auto row = resource_ids->row(*resource);
        if (auto known = row.require_fields({"id", "kind", "role", "serial", "rank", "identity", "binding"}); !known) return std::unexpected(known.error());
        auto parsed = Resource::read(*resource);
        if (!parsed) return std::unexpected(std::move(parsed.error()));
        result.resources.push_back(*std::move(parsed));
    }

    for (const auto * declaration : scope_ids->rows()) {
        const auto scope = scope_ids->row(*declaration);
        result.external_scope_ids_.push_back(declaration->at("id").get<std::int64_t>());
        if (auto known = scope.require_fields({"id", "parent", "role", "site", "implementation", "parameters",
                                             "constants", "arguments", "work", "bindings", "guards", "state_slots",
                                             "row_call", "ports", "kv_accesses", "slot_accesses", "communication"}); !known) return std::unexpected(known.error());
        auto info = ScopeInfo::read(*declaration);
        if (!info) return std::unexpected(std::move(info.error()));
        GraphScope observed{*std::move(info), {}};
        if (observed.info.parent) {
            const auto parent = scope_ids->resolve(scope, "parent");
            if (!parent) return std::unexpected(parent.error());
            observed.info.parent = *parent;
        }
        for (auto & slot : observed.info.state_slots) {
            const auto owner = scope_ids->resolve(static_cast<std::int64_t>(slot.owner_scope), "/scopes/state_slots/owner_scope");
            if (!owner) return std::unexpected(owner.error());
            slot.owner_scope = *owner;
        }
        if (const auto * communication = declaration->find("communication")) {
            auto group = CommunicationGroup::read(*communication);
            if (!group) return std::unexpected(std::move(group.error()));
            observed.communication = *std::move(group);
        }
        const auto port_rows = scope.field("ports");
        if (!port_rows) return std::unexpected(port_rows.error());
        const auto ports = port_rows->as<StructuredValue::Array>();
        if (!ports) return std::unexpected(ports.error());
        for (std::size_t index = 0; index < (**ports).size(); ++index) {
            const auto port = *port_rows->element(index);
            const auto & value = port.value();
            if (auto known = port.require_fields({"name", "direction", "use", "relation", "event",
                                                 "tensor", "wait", "rendezvous", "signal"}); !known) return std::unexpected(known.error());
            auto boundary = [&]() -> Result<GraphPort> {
                auto decoded_name = port.read<std::string>("name");
                if (!decoded_name) return std::unexpected(std::move(decoded_name.error()));
                auto decoded_direction = port.read<std::string>("direction").and_then(direction_kind);
                if (!decoded_direction) return std::unexpected(std::move(decoded_direction.error()));
                auto decoded_use = port.read<std::string>("use").and_then(port_use);
                if (!decoded_use) return std::unexpected(std::move(decoded_use.error()));
                auto decoded_relation = port.read<std::string>("relation").and_then(relation_kind);
                if (!decoded_relation) return std::unexpected(std::move(decoded_relation.error()));
                auto decoded_event = event_ids->resolve(port, "event");
                if (!decoded_event) return std::unexpected(std::move(decoded_event.error()));
                return GraphPort{*std::move(decoded_name), *std::move(decoded_direction), *std::move(decoded_use),
                    *std::move(decoded_relation), *std::move(decoded_event), std::nullopt};
            }();
            if (!boundary) return std::unexpected(std::move(boundary.error()));
            if (const auto * tensor = value.find("tensor"); tensor && !tensor->is_null()) {
                const JsonCursor tensor_row(*tensor, append_json_pointer(port.pointer(), "tensor"));
                if (auto known = tensor_row.require_fields({"value", "storage", "version", "dtype", "shape",
                                                           "shape_rule", "writer", "allocation", "buffer", "packing"}); !known) return std::unexpected(known.error());
                auto parsed = TensorObservation::read(*tensor, observed.info);
                if (!parsed) return std::unexpected(std::move(parsed.error()));
                for (const auto & [name, binding] : {std::pair{"writer", &parsed->writer}, std::pair{"allocation", &parsed->allocation}}) {
                    if (!*binding) continue;
                    const auto owner = scope_ids->resolve(tensor_row, name);
                    if (!owner) return std::unexpected(owner.error());
                    *binding = *owner;
                }
                boundary->tensor = *std::move(parsed);
            }
            if (const auto * value_wait = value.find("wait")) {
                const JsonCursor wait(*value_wait, append_json_pointer(port.pointer(), "wait"));
                if (auto known = wait.require_fields({"resource", "begin"}); !known) return std::unexpected(known.error());
                auto parsed = [&]() -> Result<StreamWait<std::size_t>> {
                    auto decoded_resource = resource_ids->resolve(wait, "resource");
                    if (!decoded_resource) return std::unexpected(std::move(decoded_resource.error()));
                    auto decoded_begin = event_ids->resolve(wait, "begin");
                    if (!decoded_begin) return std::unexpected(std::move(decoded_begin.error()));
                    return StreamWait<std::size_t>{*std::move(decoded_resource), *std::move(decoded_begin)};
                }();
                if (!parsed) return std::unexpected(std::move(parsed.error()));
                boundary->wait = *parsed;
            }
            if (value.contains("rendezvous")) {
                const auto event = event_ids->resolve(port, "rendezvous");
                if (!event) return std::unexpected(event.error());
                boundary->rendezvous = *event;
            }
            if (boundary->use == PortUse::Signal) {
                auto signal = port.read<std::string>("signal");
                if (!signal) return std::unexpected(std::move(signal.error()));
                boundary->signal = *std::move(signal);
            }
            observed.ports.push_back(*std::move(boundary));
        }
        if (auto access = read_accesses(scope, "kv_accesses", *event_ids, observed.kv_accesses); !access)
            return std::unexpected(std::move(access.error()));
        if (auto access = read_accesses(scope, "slot_accesses", *event_ids, observed.slot_accesses); !access)
            return std::unexpected(std::move(access.error()));
        result.scopes.push_back(std::move(observed));
    }

    for (const auto * event : event_ids->rows()) {
        const auto identity = event->at("id").get<std::int64_t>();
        const auto row = event_ids->row(*event);
        if (auto known = row.require_fields({"id", "scope", "resource"}); !known) return std::unexpected(known.error());
        auto parsed = [&]() -> Result<GraphEvent> {
            auto decoded_scope = scope_ids->resolve(row, "scope");
            if (!decoded_scope) return std::unexpected(std::move(decoded_scope.error()));
            auto decoded_resource = resource_ids->resolve(row, "resource");
            if (!decoded_resource) return std::unexpected(std::move(decoded_resource.error()));
            return GraphEvent{*std::move(decoded_scope), *std::move(decoded_resource)};
        }();
        if (!parsed) return std::unexpected(std::move(parsed.error()));
        result.input_event_ids_.emplace(identity, result.events.size());
        result.external_event_ids_.push_back(identity);
        result.events.push_back(*parsed);
    }
    for (const auto * declaration : work_ids->rows()) {
        const auto row = work_ids->row(*declaration);
        if (auto known = row.require_fields({"id", "scope", "resource", "kind", "start", "finish", "copy", "repeat_count"}); !known) return std::unexpected(known.error());
        auto parsed = [&]() -> Result<GraphWork> {
            auto decoded_scope = scope_ids->resolve(row, "scope");
            if (!decoded_scope) return std::unexpected(std::move(decoded_scope.error()));
            auto decoded_resource = resource_ids->resolve(row, "resource");
            if (!decoded_resource) return std::unexpected(std::move(decoded_resource.error()));
            auto decoded_kind = row.read<std::string>("kind").and_then(work_kind);
            if (!decoded_kind) return std::unexpected(std::move(decoded_kind.error()));
            auto decoded_start = event_ids->resolve(row, "start");
            if (!decoded_start) return std::unexpected(std::move(decoded_start.error()));
            auto decoded_finish = event_ids->resolve(row, "finish");
            if (!decoded_finish) return std::unexpected(std::move(decoded_finish.error()));
            auto decoded_declaration = TensorCopy::read(*declaration);
            if (!decoded_declaration) return std::unexpected(std::move(decoded_declaration.error()));
            auto decoded_repeat_count = row.read_or<std::int64_t>("repeat_count", 1).and_then(
                [](std::int64_t count) { return PositiveRepeat::make(count); });
            if (!decoded_repeat_count) return std::unexpected(std::move(decoded_repeat_count.error()));
            return GraphWork{*std::move(decoded_scope), *std::move(decoded_resource), *std::move(decoded_kind),
                *std::move(decoded_start), *std::move(decoded_finish), *std::move(decoded_declaration), *std::move(decoded_repeat_count)};
        }();
        if (!parsed) return std::unexpected(std::move(parsed.error()));
        result.work.push_back(*std::move(parsed));
    }
    const auto edges = cursor.as<StructuredValue::Array>("edges");
    if (!edges) return std::unexpected(edges.error());
    for (std::size_t index = 0; index < (**edges).size(); ++index) {
        const JsonCursor edge((**edges)[index], "/edges/" + std::to_string(index));
        if (auto known = edge.require_fields({"source", "target", "kind"}); !known) return std::unexpected(known.error());
        auto parsed = [&]() -> Result<GraphEdge> {
            auto decoded_source = event_ids->resolve(edge, "source");
            if (!decoded_source) return std::unexpected(std::move(decoded_source.error()));
            auto decoded_target = event_ids->resolve(edge, "target");
            if (!decoded_target) return std::unexpected(std::move(decoded_target.error()));
            auto decoded_kind = edge.read<std::string>("kind").and_then(relation_kind);
            if (!decoded_kind) return std::unexpected(std::move(decoded_kind.error()));
            return GraphEdge{*std::move(decoded_source), *std::move(decoded_target), *std::move(decoded_kind)};
        }();
        if (!parsed) return std::unexpected(std::move(parsed.error()));
        result.edges.push_back(*parsed);
    }

    if (const auto * evidence = source.find("evidence")) {
        if (auto checked = check_projection_evidence(*evidence, result, *event_ids, *work_ids); !checked)
            return std::unexpected(std::move(checked.error()));
    }
    return std::move(result).freeze();
}

CoarseGraph::CoarseGraph(GraphBuilder && builder)
    : topology_(std::make_shared<const GraphBuilder>(std::move(builder))) {}

Result<CoarseGraph> GraphBuilder::freeze() && {
    if (auto valid = validate(); !valid) return std::unexpected(std::move(valid.error()));
    return CoarseGraph(std::move(*this));
}

namespace {

using Json = StructuredValue;

template<class Accesses>
Json access_documents(const Accesses & accesses) {
    auto records = Json::array();
    for (const auto & access : accesses) {
        auto value = access.value.document();
        value["start"] = wire_ordinal(access.start);
        value["finish"] = wire_ordinal(access.finish);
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
            { "relation", relation_name(port.relation) }, { "event", wire_ordinal(port.event) }
        };
        if (port.tensor) boundary["tensor"] = port.tensor->document();
        if (port.wait) boundary["wait"] = {{ "resource", wire_ordinal(port.wait->resource) }, { "begin", wire_ordinal(port.wait->begin) }};
        if (port.rendezvous) boundary["rendezvous"] = wire_ordinal(*port.rendezvous);
        if (port.use == PortUse::Signal) boundary["signal"] = port.signal;
        ports.push_back(std::move(boundary));
    }
    record["ports"] = std::move(ports);
    return record;
}

template<class Value, class Array>
void graph_fields(const CoarseGraph & graph, bool include_environment, const Json * evidence, Value value, Array array) {
    // Preserve the canonical object's sorted keys in both JSON output paths.
    array("edges", graph.edges(), [](const GraphEdge & edge) -> Json {
        return {{ "kind", relation_name(edge.kind) }, { "source", wire_ordinal(edge.source) }, { "target", wire_ordinal(edge.target) }};
    });
    if (include_environment) {
        static const Json empty;
        value("environment", graph.environment() ? *graph.environment() : empty);
    }
    array("events", graph.events(), [](const GraphEvent & event) -> Json {
        return {{ "resource", wire_ordinal(event.resource) }, { "scope", wire_ordinal(event.scope) }};
    });
    if (evidence) value("evidence", *evidence);
    array("resources", graph.resources(), [](const Resource & resource) { return resource.document(); });
    array("scopes", graph.scopes(), scope_document);
    array("work", graph.work(), [](const GraphWork & piece) {
        Json row = {{ "finish", wire_ordinal(piece.finish) }, { "kind", work_name(piece.kind) }, { "resource", wire_ordinal(piece.resource) },
                    { "scope", wire_ordinal(piece.scope) }, { "start", wire_ordinal(piece.start) }};
        if (piece.repeat_count.value() != 1) row["repeat_count"] = piece.repeat_count.value();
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
            if (key != "edges") record["id"] = wire_ordinal(array.size());
            array.push_back(std::move(record));
        }
        result[key] = std::move(array);
    });
    return result;
}

Result<void> CoarseGraph::write(std::ostream & output, const Json * evidence) const {
    char separator = '{';
    const auto field = [&](std::string_view key) {
        output << std::exchange(separator, ',') << '"' << key << "\":";
    };
    Result<void> status;
    graph_fields(*this, true, evidence, [&](std::string_view key, const Json & value) {
        if (!status) return;
        field(key);
        const auto encoded = wire_json(value);
        if (encoded) output << *encoded;
        else status = std::unexpected(encoded.error());
    },
                 [&](std::string_view key, const auto & rows, auto encode) {
        if (!status) return;
        field(key);
        output << '[';
        for (auto row = rows.begin(); row != rows.end(); ++row) {
            if (row != rows.begin()) output << ',';
            auto record = encode(*row);
            if (key != "edges") record["id"] = wire_ordinal(static_cast<std::size_t>(row - rows.begin()));
            const auto encoded = wire_json(record);
            if (!encoded) {
                status = std::unexpected(encoded.error());
                return;
            }
            output << *encoded;
        }
        output << ']';
    });
    if (!status) return status;
    output << '}';
    return {};
}

bool GraphBuilder::contains(std::size_t scope, std::size_t descendant) const {
    while (descendant > scope) descendant = *scopes[descendant].info.parent;
    return descendant == scope;
}

Result<ActionLayout> CoarseGraph::action_layout(std::span<const std::size_t> action_roots) const {
    const auto digest = [](const Json & value) {
        return canonical_utf8(value).and_then(sha256);
    };
    std::vector<std::vector<std::size_t>> children(scopes().size()), owned(scopes().size());
    std::vector<bool> selected(scopes().size());
    selected[0] = true;
    for (const auto root : action_roots) {
        if (root >= selected.size()) return invalid_value("undefined action root");
        selected[root] = true;
    }
    std::vector<std::string> scope_semantics;
    scope_semantics.reserve(scopes().size());
    for (std::size_t scope = 0; scope < scopes().size(); ++scope) {
        const auto & info = scopes()[scope].info;
        if (info.parent) children[*info.parent].push_back(scope);
        auto semantics = canonical_utf8(Json::array({info.role, info.site, info.implementation,
                                                     static_cast<bool>(selected[scope])}));
        if (!semantics) return std::unexpected(std::move(semantics.error()));
        scope_semantics.push_back(*std::move(semantics));
    }
    const auto internal_resource_port = [](std::size_t scope, const auto & port) {
        return scope == 0 && (port.name.starts_with("resource.enter/") || port.name.starts_with("resource.exit/"));
    };
    std::vector<Json::Array> roles(events().size());
    std::vector<EventAdjacency::Edge> dependencies;
    std::vector<std::vector<std::pair<std::string_view, std::size_t>>> from(events().size()), to(events().size());
    const auto relate = [&](std::size_t source, std::size_t target, std::string_view kind) {
        dependencies.emplace_back(source, target);
        from[source].emplace_back(kind, target);
        to[target].emplace_back(kind, source);
    };
    for (const auto & piece : work()) {
        const Json physical = piece.copy ? piece.copy->document() : Json(nullptr);
        roles[piece.start].push_back(Json::array({"work.start", scope_semantics[piece.scope], work_name(piece.kind),
                                                piece.repeat_count.value(), physical}));
        roles[piece.finish].push_back(Json::array({"work.finish", scope_semantics[piece.scope], work_name(piece.kind),
                                                 piece.repeat_count.value(), physical}));
        relate(piece.start, piece.finish, work_name(piece.kind));
    }
    for (const auto & edge : edges()) relate(edge.source, edge.target, relation_name(edge.kind));
    for (std::size_t scope = 0; scope < scopes().size(); ++scope) {
        for (const auto & port : scopes()[scope].ports) {
            if (internal_resource_port(scope, port)) continue;
            roles[port.event].push_back(Json::array({"port", scope_semantics[scope], direction_name(port.direction), port.name}));
            if (port.wait) roles[port.wait->begin].push_back(Json::array({"wait", scope_semantics[scope], port.name}));
            if (port.rendezvous) roles[*port.rendezvous].push_back(Json::array({"rendezvous", scope_semantics[scope], port.name}));
        }
        for (const auto & access : scopes()[scope].kv_accesses) {
            roles[access.start].push_back(Json::array({"kv.start", scope_semantics[scope], access.value.pool, access.value.layer, state_access_name(access.value.access)}));
            roles[access.finish].push_back(Json::array({"kv.finish", scope_semantics[scope], access.value.pool, access.value.layer, state_access_name(access.value.access)}));
        }
        for (const auto & access : scopes()[scope].slot_accesses) {
            roles[access.start].push_back(Json::array({"slot.start", scope_semantics[scope], access.value.pool, access.value.field, state_access_name(access.value.access)}));
            roles[access.finish].push_back(Json::array({"slot.finish", scope_semantics[scope], access.value.pool, access.value.field, state_access_name(access.value.access)}));
        }
    }
    for (std::size_t event = 0; event < events().size(); ++event) {
        auto & anchors = roles[event];
        std::ranges::sort(anchors, std::less{});
        const auto & lane = resources()[events()[event].resource];
        anchors.insert(anchors.begin(), Json::array({scope_semantics[events()[event].scope], resource_name(lane.kind), lane.rank, lane.role, lane.serial}));
    }

    // Unnamed boundaries inherit semantic anchors along their incoming and outgoing paths.
    const EventAdjacency adjacency(events().size(), std::move(dependencies));
    const auto topological = dependency_order(adjacency);
    std::vector<std::string> upstream(events().size()), downstream(events().size()), anchors;
    anchors.reserve(events().size());
    for (auto & role : roles) {
        auto encoded = canonical_utf8(Json(std::move(role)));
        if (!encoded) return std::unexpected(std::move(encoded.error()));
        anchors.push_back(*std::move(encoded));
    }
    const auto summarize = [&](std::size_t id, const auto & neighbors, const auto & summaries) {
        Json::Array links;
        for (const auto & [kind, peer] : neighbors[id]) links.push_back(Json::array({kind, summaries[peer]}));
        std::ranges::sort(links, std::less{});
        return digest(Json::array({anchors[id], Json(std::move(links))}));
    };
    for (const auto id : topological) {
        auto summary = summarize(id, to, upstream);
        if (!summary) return std::unexpected(std::move(summary.error()));
        upstream[id] = *std::move(summary);
    }
    for (const auto id : topological | std::views::reverse) {
        auto summary = summarize(id, from, downstream);
        if (!summary) return std::unexpected(std::move(summary.error()));
        downstream[id] = *std::move(summary);
    }
    const auto semantic = [&](std::size_t id) { return std::tie(anchors[id], upstream[id], downstream[id]); };
    for (const auto event : dependency_order(adjacency, [&](auto left, auto right) { return semantic(right) < semantic(left); }))
        owned[events()[event].scope].push_back(event);

    std::vector<Json::Array> scope_anchors(scopes().size());
    std::vector<std::string> subtree(scopes().size());
    for (std::size_t event = 0; event < events().size(); ++event)
        scope_anchors[events()[event].scope].push_back(Json::array({upstream[event], downstream[event]}));
    for (std::size_t scope = scopes().size(); scope-- > 0;) {
        auto & local = scope_anchors[scope];
        for (const auto & port : scopes()[scope].ports) {
            if (!internal_resource_port(scope, port))
                local.push_back(Json::array({port.name, direction_name(port.direction), port_use_name(port.use),
                                             upstream[port.event], downstream[port.event]}));
        }
        for (const auto & slot : scopes()[scope].info.state_slots) {
            local.push_back(slot.slot_document());
        }
        const auto access_key = [&](const auto & access, const std::string & slot) {
            local.push_back(Json::array({"state.access", upstream[access.start], downstream[access.start],
                                        upstream[access.finish], downstream[access.finish], access.value.pool,
                                        slot, state_access_name(access.value.access)}));
        };
        for (const auto & access : scopes()[scope].kv_accesses)
            access_key(access, "kv:" + std::to_string(access.value.layer));
        for (const auto & access : scopes()[scope].slot_accesses)
            access_key(access, "slot:" + access.value.field);
        std::ranges::sort(local, std::less{});
        auto & siblings = children[scope];
        std::ranges::sort(siblings, [&](auto left, auto right) {
            return std::tie(scope_semantics[left], subtree[left]) < std::tie(scope_semantics[right], subtree[right]);
        });
        Json::Array descendants;
        for (const auto child : siblings) descendants.emplace_back(subtree[child]);
        auto key = digest(Json::array({scope_semantics[scope], Json(std::move(local)), Json(std::move(descendants))}));
        if (!key) return std::unexpected(std::move(key.error()));
        subtree[scope] = *std::move(key);
    }
    std::vector<std::size_t> order{0}, scope_ids(scopes().size()), owners(scopes().size());
    order.reserve(scopes().size());
    auto actions = Json::array();
    for (std::size_t position = 0; position < order.size(); ++position) {
        const auto scope = order[position];
        const auto & info = scopes()[scope].info;
        scope_ids[scope] = position;
        const auto parent_action = info.parent ? owners[*info.parent] : 0;
        owners[scope] = parent_action;
        if (selected[scope]) {
            owners[scope] = actions.size();
            Json action{{"action_slot", wire_ordinal(owners[scope])}, {"action_kind", info.role}};
            if (info.parent) action["parent_action_slot"] = wire_ordinal(parent_action);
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
    std::vector<LaneUse> uses(resources().size());
    for (const auto scope : order) {
        for (const auto event : owned[scope]) uses[events()[event].resource].owners.push_back(scope_ids[scope]);
        for (const auto & port : scopes()[scope].ports) {
            if (!internal_resource_port(scope, port))
                uses[events()[port.event].resource].ports.emplace_back(scope_ids[scope], port.direction, port.name);
        }
    }
    for (const auto & piece : work()) uses[piece.resource].work.emplace_back(scope_ids[piece.scope], piece.kind);

    using Lane = std::tuple<ResourceKind, std::int64_t, std::string_view, bool>;
    std::map<Lane, std::vector<std::size_t>> lanes;
    for (std::size_t resource = 0; resource < resources().size(); ++resource) {
        if (uses[resource].owners.empty()) continue;
        const auto & lane = resources()[resource];
        lanes[{lane.kind, lane.rank, lane.role, lane.serial}].push_back(resource);
    }
    auto logical_resources = StructuredValue::array();
    std::vector<std::size_t> resource_ids(resources().size());
    for (auto & [lane, group] : lanes) {
        const auto & [kind, rank, role, serial] = lane;
        if (group.size() > 1) {
            for (const auto resource : group) {
                std::ranges::sort(uses[resource].ports);
                std::ranges::sort(uses[resource].work);
            }
            std::ranges::sort(group, std::less{}, [&](auto resource) -> const LaneUse & { return uses[resource]; });
            if (std::ranges::adjacent_find(group, std::equal_to{}, [&](auto resource) -> const LaneUse & { return uses[resource]; }) != group.end())
                return invalid_value("action timing has indistinguishable uses of resource role " + std::string(role));
        }
        for (const auto resource : group) {
            resource_ids[resource] = logical_resources.size();
            logical_resources.push_back({{"resource_slot", wire_ordinal(logical_resources.size())},
                {"kind", resource_name(kind)}, {"rank", rank}, {"role", role}, {"serial", serial}});
        }
    }

    // Keep the template's within-scope boundary order on each logical lane. Raw graph IDs never cross runs.
    ActionLayout result;
    std::vector<std::size_t> event_ids(events().size()), lane_orders(resources().size());
    auto event_declarations = Json::array();
    auto declarations = StructuredValue::array();
    for (const auto scope : order) {
        auto & local = owned[scope];
        std::stable_sort(local.begin(), local.end(), [&](auto left, auto right) {
            return resource_ids[events()[left].resource] < resource_ids[events()[right].resource];
        });
        auto positions = StructuredValue::array();
        for (const auto event : local) {
            const auto lane = events()[event].resource;
            const auto slot = result.event_bindings.size();
            event_ids[event] = slot;
            result.event_bindings.push_back({slot, event});
            Json declaration{{"event_slot", wire_ordinal(slot)}, {"scope_slot", wire_ordinal(scope_ids[scope])}, {"owner_action_slot", wire_ordinal(owners[scope])},
                             {"resource_slot", wire_ordinal(resource_ids[lane])}};
            if (resources()[lane].serial) declaration["lane_order"] = wire_ordinal(lane_orders[lane]++);
            event_declarations.push_back(std::move(declaration));
            positions.push_back(wire_ordinal(resource_ids[lane]));
        }
        const auto & info = scopes()[scope].info;
        const StructuredValue parent = info.parent ? StructuredValue(wire_ordinal(scope_ids[*info.parent])) : nullptr;
        declarations.push_back({{"scope_slot", wire_ordinal(scope_ids[scope])}, {"parent_scope_slot", parent},
            {"owner_action_slot", wire_ordinal(owners[scope])}, {"role", info.role}, {"site", info.site},
            {"implementation", info.implementation}, {"resource_slots", std::move(positions)}});
    }

    auto interfaces = StructuredValue::array();
    for (const auto scope : order) {
        for (const auto & port : scopes()[scope].ports) {
            if (internal_resource_port(scope, port)) continue;
            const StructuredValue wait = port.wait ? StructuredValue(wire_ordinal(event_ids[port.wait->begin])) : nullptr;
            const StructuredValue rendezvous = port.rendezvous ? StructuredValue(wire_ordinal(event_ids[*port.rendezvous])) : nullptr;
            interfaces.push_back({{"scope_slot", wire_ordinal(scope_ids[scope])}, {"owner_action_slot", wire_ordinal(owners[scope])}, {"name", port.name},
                {"direction", direction_name(port.direction)}, {"event_slot", wire_ordinal(event_ids[port.event])},
                {"wait_event_slot", wait}, {"rendezvous_event_slot", rendezvous}, {"use", port_use_name(port.use)}});
        }
    }
    std::ranges::sort(interfaces.elements(), std::less{});

    auto intervals = StructuredValue::array();
    for (const auto & piece : work()) {
        Json physical{{"repeat_count", piece.repeat_count.value()}};
        if (piece.copy) physical["copy"] = piece.copy->document();
        intervals.push_back({{"scope_slot", wire_ordinal(scope_ids[piece.scope])}, {"owner_action_slot", wire_ordinal(owners[piece.scope])},
            {"resource_slot", wire_ordinal(resource_ids[piece.resource])}, {"kind", work_name(piece.kind)},
            {"start_event_slot", wire_ordinal(event_ids[piece.start])}, {"finish_event_slot", wire_ordinal(event_ids[piece.finish])},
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
        const Json slot{{"owner_scope", wire_ordinal(scope)}, {"state_domain", domain}, {"slot_name", name}};
        accesses.push_back({{"state_slot", slot}, {"kind", state_access_name(access)},
            {"permission", state_access_name(access)}, {"start_event_slot", wire_ordinal(event_ids[start])}, {"finish_event_slot", wire_ordinal(event_ids[finish])}});
    };
    for (const auto scope : order) {
        for (const auto & access : scopes()[scope].kv_accesses)
            add_access(scope_ids[scope], access.value.pool, "kv:" + std::to_string(access.value.layer),
                       access.value.access, access.start, access.finish);
        for (const auto & access : scopes()[scope].slot_accesses)
            add_access(scope_ids[scope], access.value.pool, "slot:" + access.value.field,
                       access.value.access, access.start, access.finish);
    }
    auto declarations_of_state = Json::array();
    for (const auto scope : order) {
        for (const auto & slot : scopes()[scope].info.state_slots) {
            auto declaration = slot.document();
            declaration["owner_scope"] = wire_ordinal(scope_ids[slot.owner_scope]);
            declaration["value_type"] = slot.slot_name.starts_with("kv:") ? "kv_slice" : "request_slot";
            declaration["aliases"] = Json::array();
            declarations_of_state.push_back(std::move(declaration));
        }
    }
    std::ranges::sort(declarations_of_state.elements(), std::less{});
    auto relations = Json::array();
    for (const auto & edge : edges())
        relations.push_back({{"from_slot", wire_ordinal(event_ids[edge.source])}, {"to_slot", wire_ordinal(event_ids[edge.target])},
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
    const auto & root = scopes().front();
    std::set<std::size_t> host_finishes;
    for (const auto & piece : work()) {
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
        const auto lane = events()[port.event].resource;
        const auto & resource = resources()[lane];
        if (resource.kind != ResourceKind::Thread || named.contains(port.event)
            || !host_finishes.contains(port.event))
            continue;

        // The role's release is a boundary of the action even when its internal submissions differ.
        tails.push_back({ Json::array({root.info.role, root.info.site, root.info.implementation, resource.role}), port.event });
    }
    return tails;
}

Result<std::size_t> CoarseGraph::input_event_index(std::int64_t external_id) const {
    if (const auto event = topology_->input_event_ids_.find(external_id); event != topology_->input_event_ids_.end()) return event->second;
    return std::unexpected(Diagnostic{ErrorCode::invalid_reference, "/boundaries/event", "undefined input event ID"});
}

std::int64_t CoarseGraph::input_event_id(std::size_t index) const {
    return topology_->external_event_ids_.at(index);
}

std::size_t GraphBuilder::common_scope(std::size_t left, std::size_t right) const {
    while (left != right) {
        if (left > right) left = *scopes[left].info.parent;
        else right = *scopes[right].info.parent;
    }
    return left;
}

Result<const GraphPort *> GraphScope::port(std::string_view name, Direction direction) const {
    const auto found = std::ranges::find_if(ports, [&](const auto & boundary) { return boundary.name == name && boundary.direction == direction; });
    if (found == ports.end()) return invalid_value("scope has no required port: " + std::string(name));
    return &*found;
}

Result<void> GraphBuilder::validate() const {
    if (!environment || !environment->is_object() || scopes.empty())
        return invalid_value("coarse graph requires an environment and a root scope");
    if (auto checked = validate_resources(); !checked) return checked;
    if (auto checked = validate_events(); !checked) return checked;
    OrderedIntervals intervals;
    if (auto checked = validate_ports(intervals); !checked) return checked;
    if (auto checked = validate_state_access(intervals); !checked) return checked;
    return validate_edges(intervals);
}

Result<void> GraphBuilder::validate_resources() const {
    std::set<std::tuple<ResourceKind, std::int64_t, std::string>> resource_ids;
    for (const auto & resource : resources) {
        if (!resource_ids.emplace(resource.kind, resource.rank, resource.identity).second)
            return invalid_value("coarse graph declares the same native resource twice");
    }
    return {};
}

Result<void> GraphBuilder::validate_events() const {
    for (const auto & event : events) {
        if (event.scope >= scopes.size() || event.resource >= resources.size()) return invalid_value("graph event has an undefined scope or resource");
    }
    return {};
}

Result<std::size_t> GraphBuilder::packed_row_owner(std::size_t scope, const RowCall & row) const {
    if (scope >= scopes.size()) return invalid_value("row call has an undefined scope");
    auto owner = scope;
    for (std::size_t depth = 0; depth < row.packing_depth; ++depth) {
        const auto parent = scopes.at(owner).info.parent;
        if (!parent || *parent >= owner) return invalid_value("row call packing owner is outside its ancestors");
        owner = *parent;
    }
    return owner;
}

Result<void> GraphBuilder::validate_ports(OrderedIntervals & ordered_intervals) const {
    std::map<std::string, std::string> buffers;
    struct TableWrites {
        std::string source_storage;
        std::set<std::size_t> members;
    };
    std::map<std::pair<std::size_t, std::string>, TableWrites> row_writers;
    for (std::size_t scope = 0; scope < scopes.size(); ++scope) {
        const auto parent = scopes[scope].info.parent;
        if ((scope == 0 && parent) || (scope != 0 && (!parent || *parent >= scope)))
            return invalid_value("graph scopes require one root and parents before children");

        if (const auto & row = scopes[scope].info.row_call) {
            if (!parent) return invalid_value("a row call requires a parent packing its destination");
            const auto pack_owner = packed_row_owner(scope, *row);
            if (!pack_owner) return std::unexpected(pack_owner.error());
            const auto packing_port = scopes[*pack_owner].port(row->parent_port, Direction::Output);
            if (!packing_port) return std::unexpected(packing_port.error());
            const auto input = scopes[scope].port(row->source_port, Direction::Input);
            if (!input) return std::unexpected(input.error());
            const auto output = scopes[scope].port(row->destination_port, Direction::Output);
            if (!output) return std::unexpected(output.error());
            const auto & packed = **packing_port;
            const auto & source = **input;
            const auto & destination = **output;
            if (!packed.tensor || !packed.tensor->packing || !source.tensor || !destination.tensor)
                return invalid_value("row call requires its input slice, written slice and packed parent output");
            const auto view = [](const GraphPort & port) -> RowSlicePort {
                return {port.use, port.tensor->dtype, port.tensor->shape};
            };
            const auto position = qualify_row_slice(row->member, *scopes[scope].info.work, *scopes[*parent].info.work,
                *scopes[*pack_owner].info.work, packed.tensor->packing->slices, view(packed), view(source), view(destination));
            if (!position) return std::unexpected(position.error());
            auto & writes = row_writers[{*pack_owner, row->parent_port}];
            if (writes.members.empty()) writes.source_storage = source.tensor->storage;
            if (writes.source_storage != source.tensor->storage || destination.tensor->storage != packed.tensor->storage
                || destination.tensor->writer != scope || !writes.members.insert(*position).second)
                return invalid_value("row call does not own the declared member and destination slice");

            // Publishing a packed output must follow every contributing device write, including writes on other streams.
            if (destination.event != packed.event) ordered_intervals.emplace(destination.event, packed.event);
        }
        if (scopes[scope].communication) {
            if (auto valid = scopes[scope].communication->validate(); !valid) return valid;
            if (scopes[scope].communication->ordered_service && scope != 0)
                return invalid_value("ordered peer service requires its own invocation");
            for (const auto & field : scopes[scope].communication->agreements) {
                const auto port = scopes[scope].port(field.port, field.direction);
                if (!port) return std::unexpected(port.error());
                if (((*port)->use != PortUse::Data && (*port)->use != PortUse::Metadata) || !(*port)->tensor)
                    return invalid_value("communication payload agreement requires a tensor port");
            }
        }
        std::size_t rendezvous = 0;
        std::set<std::pair<Direction, std::string>> ports;

        for (const auto & port : scopes[scope].ports) {
            if (port.name.empty() || !ports.emplace(port.direction, port.name).second || port.event >= events.size())
                return invalid_value("scope has an invalid or duplicate port");
            if (port.direction == Direction::Output && port.tensor && port.tensor->packing && port.tensor->packing->requires_row_writers)
                row_writers.try_emplace({scope, port.name});
            if (port.use == PortUse::Data && !port.tensor) return invalid_value("data ports require a tensor binding");
            if (port.use == PortUse::Signal && (port.signal.empty() || port.relation != Relation::Signal || port.tensor || port.wait || port.rendezvous))
                return invalid_value("completion signals require an identity and a pure signal boundary");
            if (port.tensor && port.tensor->writer && *port.tensor->writer >= scopes.size())
                return invalid_value("tensor writer is outside the observed scope tree");
            if (port.tensor && port.tensor->allocation && *port.tensor->allocation >= scopes.size())
                return invalid_value("tensor allocation is outside the observed scope tree");
            if (port.tensor && !port.tensor->buffer.empty()) {
                const auto & tensor = *port.tensor;
                const auto [found, inserted] = buffers.emplace(tensor.buffer, tensor.storage);
                if (tensor.allocation || (!inserted && found->second != tensor.storage))
                    return invalid_value("declared persistent buffer changes its allocation");
            }
            if (port.rendezvous) {
                ++rendezvous;

                if (!scopes[scope].communication || *port.rendezvous >= events.size() || port.direction != Direction::Output || port.use != PortUse::Control
                    || port.relation != Relation::Communication || port.tensor || port.wait)
                    return invalid_value("invalid communication completion port");
                if (resources[events[*port.rendezvous].resource].rank != scopes[scope].communication->rank
                    || resources[events[port.event].resource].rank != scopes[scope].communication->rank)
                    return invalid_value("communication boundary belongs to another rank");
                ordered_intervals.emplace(*port.rendezvous, port.event);
            }
            if (port.wait) {
                const auto & wait = *port.wait;
                if (port.direction != Direction::Input || port.use != PortUse::Control || port.relation != Relation::Signal || port.tensor
                    || wait.resource >= resources.size() || resources[wait.resource].kind != ResourceKind::Stream || wait.begin >= events.size()
                    || events[wait.begin].resource != events[port.event].resource)
                    return invalid_value("invalid stream wait port");
                if (resources.at(events[port.event].resource).kind != ResourceKind::Thread)
                    return invalid_value("stream synchronization requires a host thread boundary");
                if (wait.begin != port.event) ordered_intervals.emplace(wait.begin, port.event);
            }
        }
        if (rendezvous != (scopes[scope].communication ? 1U : 0U)) return invalid_value("communication scope requires one completion port");
    }
    for (const auto & [output, writers] : row_writers) {
        const auto found = scopes[output.first].port(output.second, Direction::Output);
        if (!found) return std::unexpected(found.error());
        const auto & tensor = *(*found)->tensor;
        if (writers.members.size() != tensor.packing->slices.size()) return invalid_value("packed output has a member without a row writer");
    }
    return {};
}

Result<void> GraphBuilder::validate_state_access(OrderedIntervals & ordered_intervals) const {
    for (std::size_t scope = 0; scope < scopes.size(); ++scope) {
        std::map<std::pair<std::string_view, std::string_view>, const StateSlot *> slots;
        for (const auto & slot : scopes[scope].info.state_slots) {
            const std::pair<std::string_view, std::string_view> identity{slot.state_domain, slot.slot_name};
            if (slot.owner_scope != scope || !slots.emplace(identity, &slot).second)
                return std::unexpected(Diagnostic{ErrorCode::invalid_reference, "/scopes/state_slots", "state slot owner differs or slot is repeated"});
        }
        const auto check_interval = [&](const auto & access, const std::string & name) -> Result<void> {
            const auto slot = slots.find({access.value.pool, name});
            if (slot == slots.end() || !slot->second->permissions.contains(access.value.access))
                return std::unexpected(Diagnostic{ErrorCode::invalid_reference, "/scopes/state_slots", "undeclared or unauthorized state access"});
            if (access.value.pool.empty()) return invalid_value("state access has no pool binding");
            if (access.start >= events.size() || access.finish >= events.size() || !contains(events[access.start].scope, scope)
                || !contains(events[access.finish].scope, scope))
                return invalid_value("state access has an invalid semantic interval");
            const auto resource = events[access.start].resource;
            if (resource != events[access.finish].resource) return invalid_value("state access interval changes execution resource");
            ordered_intervals.emplace(access.start, access.finish);
            return {};
        };
        for (const auto & access : scopes[scope].kv_accesses) {
            if (auto valid = access.value.slice.validate(); !valid) return valid;
            if (auto checked = check_interval(access, "kv:" + std::to_string(access.value.layer)); !checked) return checked;
        }
        for (const auto & access : scopes[scope].slot_accesses) {
            if (access.value.field.empty() || access.value.members.empty()) return invalid_value("slot access has an incomplete binding");
            if (auto checked = check_interval(access, "slot:" + access.value.field); !checked) return checked;
        }
    }
    return {};
}

Result<void> GraphBuilder::validate_edges(const OrderedIntervals & ordered_intervals) const {
    // A work interval contributes start -> finish; waiting itself contributes no additional cost.
    std::vector<EventAdjacency::Edge> dependencies;
    dependencies.reserve(edges.size() + work.size());
    std::vector<EventAdjacency::Edge> serial_links;
    std::vector<std::optional<std::size_t>> work_finish(events.size());
    std::set<std::size_t> collective_scopes;
    for (const auto & piece : work) {
        if (piece.scope >= scopes.size() || piece.resource >= resources.size() || piece.start >= events.size() || piece.finish >= events.size()
            || piece.start == piece.finish || piece.kind == WorkKind::Wait || piece.kind == WorkKind::Boundary)
            return invalid_value("invalid coarse work interval");
        if (events[piece.start].resource != piece.resource || events[piece.finish].resource != piece.resource)
            return invalid_value("work interval changes resource between entry and completion");
        if (!contains(events[piece.start].scope, piece.scope) || !contains(events[piece.finish].scope, piece.scope))
            return invalid_value("work interval is owned by an unrelated semantic scope");
        if (piece.copy) {
            const auto bytes = piece.copy->bytes(scopes[piece.scope].info.parameters);
            if (!bytes) return std::unexpected(bytes.error());
        }
        if (piece.kind == WorkKind::Collective) {
            const auto & group = scopes[piece.scope].communication;
            if (!group || std::ranges::find(group->required, group->rank) == group->required.end()
                || resources[piece.resource].rank != group->rank || !collective_scopes.insert(piece.scope).second)
                return invalid_value("collective work requires one interval on its participating rank's resource");
            if (group->ordered_service && resources[piece.resource].kind != ResourceKind::Service)
                return invalid_value("ordered peer service requires a staged transport interval");
        }
        if (work_finish[piece.start]) return invalid_value("coarse work is charged twice at one entry boundary");

        work_finish[piece.start] = piece.finish;
        dependencies.emplace_back(piece.start, piece.finish);
        serial_links.emplace_back(piece.start, piece.finish);
    }
    if (scopes.front().communication && scopes.front().communication->ordered_service && !collective_scopes.contains(0))
        return invalid_value("ordered peer service requires a collective interval");
    for (const auto & edge : edges) {
        if (edge.source >= events.size() || edge.target >= events.size() || edge.source == edge.target)
            return invalid_value("invalid coarse dependency endpoint");
        dependencies.emplace_back(edge.source, edge.target);
        if (edge.kind == Relation::Order) serial_links.emplace_back(edge.source, edge.target);
    }
    const EventAdjacency successors(events.size(), std::move(dependencies));
    const auto order = dependency_order(successors);
    if (order.size() != events.size()) return invalid_value("coarse graph contains a dependency cycle");

    std::vector<std::size_t> positions(events.size());
    for (std::size_t index = 0; index < order.size(); ++index) positions[order[index]] = index;
    const EventAdjacency links(events.size(), std::move(serial_links));
    std::vector<std::size_t> placement;
    placement.reserve(events.size());
    for (const auto & event : events) placement.push_back(event.resource);
    const auto lanes = qualify_serial_lane(links, order, placement, resources, work_finish);
    if (!lanes) return std::unexpected(lanes.error());

    // Topological order alone cannot prove causality across resources or concurrent service intervals.
    for (const auto & [start, finish] : ordered_intervals) {
        if (positions[start] >= positions[finish]) return invalid_value("semantic interval must start before it finishes");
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
            return invalid_value("semantic interval has no causal path: " + std::to_string(start) + " -> " + std::to_string(finish));
    }
    return {};
}

} // namespace prologue
