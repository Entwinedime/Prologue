#include "core/graph/graph_io.hpp"

#include <algorithm>
#include <cmath>
#include <functional>
#include <ostream>
#include <stdexcept>
#include <tuple>
#include <utility>

#include "core/contracts/json_io.hpp"
#include "core/contracts/serving.hpp"

namespace prologue {

using Json = nlohmann::json;
namespace {

Json packed_slices_document(std::span<const PackedSlice> slices) {
    auto result = Json::array();
    for (const auto & slice : slices) {
        result.push_back({
            { "request",                            slice.request },
            {  "source", { slice.source_begin, slice.source_end } },
            {  "target", { slice.target_begin, slice.target_end } }
        });
    }
    return result;
}
} // namespace

std::shared_ptr<const ScopeWork> read_scope_work(JsonValue source, bool full) {
    ScopeWork result;
    if (full) result.raw_json = source.wire_json();
    else {
        result.raw_json = "{";
        std::string_view separator;
        for (const auto key : { "members", "context", "callers", "continuation", "preparation", "observation_context" }) {
            if (!source.contains(key)) continue;
            result.raw_json.append(separator).append(1, '"').append(key).append("\":").append(source.at(key).wire_json());
            separator = ",";
        }
        result.raw_json += '}';
    }

    result.phase_present = source.contains("phase");
    if (result.phase_present) result.phase = source.at("phase").text();
    if (source.contains("rank")) result.rank = source.at("rank").integer();
    if (source.contains("members")) {
        auto & members = result.members.emplace();
        const auto admitted = source.at("members").array();
        members.reserve(admitted.size());
        for (const auto member : admitted) {
            members.push_back({ std::string(member.at("id").text()), member.at("context_tokens").integer(), member.at("new_tokens").integer() });
            if (full) result.member_records.push_back(member.wire_json());
        }
    }
    for (const auto & [name, field] : source.object()) {
        if (!field.is_array()) continue;
        std::vector<std::string> ids;
        for (const auto item : field.array()) {
            if (!item.is_string()) break;
            ids.emplace_back(item.text());
        }
        if (ids.size() == field.array().size()) result.slot_members.emplace(name, std::move(ids));
    }
    return std::make_shared<const ScopeWork>(std::move(result));
}

std::shared_ptr<const ScopeBindings> read_scope_bindings(const Json & source) {
    ScopeBindings result;
    auto metadata = source;
    metadata.erase("state_input");
    result.raw_json = metadata.dump();
    result.comparison_key = canonical_json(metadata);
    result.collective_group = source.value("collective_group", "");
    result.required_peers = source.value("required_peers", "");
    result.state_input = source.value("state_input", "");
    if (const auto implementation = source.find("local_implementation"); implementation != source.end()) {
        result.local_implementation = canonical_json(*implementation);
        const auto backend = implementation->value("backend", "");
        if (backend == "hccl") result.collective_backend = CollectiveBackend::Hccl;
        else if (backend == "hccl_a2a") result.collective_backend = CollectiveBackend::HcclAllToAll;
        else if (backend == "p2p") result.collective_backend = CollectiveBackend::P2p;
    }
    return std::make_shared<const ScopeBindings>(std::move(result));
}

Json graph_json(const ScopeWork & work) {
    if (!work.raw_json.empty()) {
        auto document = parse_json(work.raw_json);
        if (work.trace_bindings) {
            document.erase("preparation");
            document.erase("expert_traffic");
            document["bindings"] = Json::object();
            if (const auto & order = work.trace_bindings->transport_order) document["bindings"]["transport_order"] = *order;
        }
        return document;
    }

    auto result = Json::object();
    if (work.members) {
        result["members"] = Json::array();
        for (std::size_t index = 0; index < work.members->size(); ++index) {
            const auto & member = (*work.members)[index];
            if (index < work.member_records.size()) {
                result["members"].push_back(parse_json(work.member_records[index]));
                continue;
            }
            result["members"].push_back({
                {             "id",             member.id },
                { "context_tokens", member.context_tokens },
                {     "new_tokens",     member.new_tokens }
            });
        }
    }
    if (work.phase_present || !work.phase.empty()) result["phase"] = work.phase;
    if (work.rank) result["rank"] = *work.rank;
    for (const auto & [name, members] : work.slot_members) result[name] = members;
    return result;
}

Json graph_json(const ScopeBindings & bindings) { return bindings.raw_json.empty() ? Json::object() : parse_json(bindings.raw_json); }

TokenRangeRule read_token_range_rule(const Json & source) { return { read_expression(source.at("begin")), read_expression(source.at("end")) }; }

Json graph_json(const TokenRangeRule & record) {
    return {
        { "begin", expression_json(record.begin) },
        {   "end",   expression_json(record.end) }
    };
}

namespace {

RowPacking read_row_packing(const Json & source) {
    return { source.at("table").get<std::string>(),
             read_expression(source.at("member_count")),
             read_expression(source.at("row_extent")),
             read_token_range_rule(source.at("range")) };
}

Json graph_json(const RowPacking & record, const std::map<std::string, Expression> & arguments = {}) {
    return {
        { "table", record.table },
        { "member_count", expression_json(record.member_count, arguments) },
        { "row_extent", expression_json(record.row_extent, arguments) },
        { "range", graph_json(record.range) }
    };
}

KvAccess read_kv_access(const Json & source) {
    KvAccess result{ source.at("pool").get<std::string>(),
                     read_nonnegative_integer(source.at("layer"), "layer"),
                     state_access(source.at("access").get_ref<const std::string &>()),
                     source.at("slice").get<KvSlice>(),
                     source.at("regions").get<std::vector<TokenRegion>>(),
                     {} };
    if (source.contains("rule")) result.rule = read_token_range_rule(source.at("rule"));
    return result;
}

Json graph_json(const KvAccess & record) {
    Json result{
        {   "space",                             "kv" },
        {    "pool",                      record.pool },
        {   "layer",                     record.layer },
        {  "access", state_access_name(record.access) },
        {   "slice",                     record.slice },
        { "regions",                   record.regions }
    };
    if (record.rule) result["rule"] = graph_json(*record.rule);
    return result;
}

SlotAccess read_slot_access(const Json & source) {
    return { source.at("pool").get<std::string>(),
             source.at("field").get<std::string>(),
             state_access(source.at("access").get_ref<const std::string &>()),
             source.at("members").get<std::string>(),
             source.at("requests").get<std::vector<std::string>>(),
             source.value("publication", std::string{}) };
}

Json graph_json(const SlotAccess & record) {
    Json result{
        {    "space",                           "slot" },
        {     "pool",                      record.pool },
        {    "field",                     record.field },
        {   "access", state_access_name(record.access) },
        {  "members",                   record.members },
        { "requests",                  record.requests }
    };
    if (!record.publication.empty()) result["publication"] = record.publication;
    return result;
}

} // namespace

std::span<const Json> admitted_members(const Json & work) {
    const auto members = work.find("members");
    return members == work.end() ? std::span<const Json>{} : members->get_ref<const Json::array_t &>();
}

ResourceClass read_resource_class(const Json & source) {
    return { resource_kind(source.at("kind").get_ref<const std::string &>()), source.at("role").get<std::string>(), source.at("serial").get<bool>() };
}

Json graph_json(const ResourceClass & record) {
    return {
        {   "kind", resource_name(record.kind) },
        {   "role",                record.role },
        { "serial",              record.serial }
    };
}

Resource read_resource(const Json & source) {
    Resource result{ read_resource_class(source), read_integer(source.at("rank"), "rank"), source.at("identity").get<std::string>() };
    if (source.contains("binding")) result.binding = source.at("binding").get<std::string>();
    return result;
}

Json graph_json(const Resource & record) {
    auto result = graph_json(static_cast<const ResourceClass &>(record));
    result["rank"] = record.rank;
    result["identity"] = record.identity;
    if (record.binding) result["binding"] = *record.binding;
    return result;
}

TensorRule read_tensor_rule(const Json & source) {
    TensorRule result{ source.at("dtype").get<std::string>(), {} };
    for (const auto & dimension : source.at("shape").get_ref<const Json::array_t &>()) result.shape.push_back(read_expression(dimension));
    if (source.contains("packing")) result.packing = std::make_shared<const RowPacking>(read_row_packing(source.at("packing")));
    return result;
}

Json graph_json(const TensorRule & record, const std::map<std::string, Expression> & arguments) {
    Json result{
        { "dtype", record.dtype },
        { "shape", json_array(record.shape, [&](const auto & expr) { return expression_json(expr, arguments); }) }
    };
    if (record.packing) result["packing"] = graph_json(*record.packing, arguments);
    return result;
}

std::shared_ptr<const TensorCopy> read_tensor_copy(const Json & work) {
    const auto found = work.find("copy");
    if (found == work.end()) return {};
    const auto & copy = *found;
    TensorCopy result{
        copy.at("operand").get<std::string>(), read_tensor_rule(copy.at("tensor")),          read_integer(copy.at("element_bytes"), "element_bytes"),
        copy.at("caller").get<std::string>(),  copy.at("implementation").get<std::string>(), copy.at("direction").get<std::string>()
    };
    return std::make_shared<const TensorCopy>(std::move(result));
}

Json graph_json(const TensorCopy & record) {
    return {
        {        "operand",            record.operand },
        {         "tensor", graph_json(record.tensor) },
        {  "element_bytes",      record.element_bytes },
        {         "caller",             record.caller },
        { "implementation",     record.implementation },
        {      "direction",          record.direction }
    };
}

namespace {

TensorObservation read_tensor_observation(const Json & source, const ScopeInfo & scope) {
    TensorObservation result{ source.at("value").get<std::string>(),
                              source.at("storage").get<std::string>(),
                              read_integer(source.at("version"), "version"),
                              source.at("dtype").get<std::string>(),
                              {},
                              std::nullopt };
    for (const auto & dimension : source.at("shape").get_ref<const Json::array_t &>()) result.shape.push_back(read_integer(dimension, "shape dimension"));
    if (source.contains("shape_rule") && !source.at("shape_rule").is_null()) {
        const auto & rules = source.at("shape_rule");
        result.shape_rule.emplace();
        for (const auto & rule : rules) result.shape_rule->push_back(read_expression(rule));
    }
    if (!source.at("writer").is_null()) result.writer = source.at("writer").get<std::size_t>();
    if (!source.at("allocation").is_null()) result.allocation = source.at("allocation").get<std::size_t>();
    result.buffer = source.at("buffer").get<std::string>();
    if (const auto found = source.find("packing"); found != source.end()) {
        result.bind_rows(std::make_shared<const RowPacking>(read_row_packing(*found)), scope.work->admitted_members(), scope.parameters);
    }
    return result;
}

Json graph_json(const TensorObservation & record) {
    Json result{
        {      "value",                                                 record.value },
        {    "storage",                                               record.storage },
        {    "version",                                               record.version },
        {      "dtype",                                                 record.dtype },
        {      "shape",                                                 record.shape },
        {     "writer",         record.writer ? Json(*record.writer) : Json(nullptr) },
        { "allocation", record.allocation ? Json(*record.allocation) : Json(nullptr) },
        {     "buffer",                                                record.buffer }
    };
    if (record.shape_rule) {
        result["shape_rule"] = Json::array();
        for (const auto & rule : *record.shape_rule) result["shape_rule"].push_back(expression_json(rule));
    }
    if (record.packing) {
        result["packing"] = graph_json(*record.packing->rule);
        result["packing"]["slices"] = packed_slices_document(record.packing->slices);
    }
    return result;
}

ScopeInfo read_scope_info(Json source) {
    ScopeInfo result;
    const auto & parent = source.at("parent");
    if (!parent.is_null()) {
        const auto value = read_integer(parent, "parent");
        result.parent = static_cast<std::size_t>(value);
    }
    result.role = source.at("role").get<std::string>();
    result.site = source.at("site").get<std::string>();
    result.implementation = source.at("implementation").get<std::string>();
    result.parameters = read_parameters(source.at("parameters"));
    result.constants = read_parameters(source.value("constants", Json::object()));
    result.work = read_scope_work(source.at("work"));
    const auto bindings = source.find("bindings");
    result.bindings = read_scope_bindings(bindings == source.end() ? Json::object() : *bindings);

    // Fixed implementation facts must agree with the observation, never override it.
    const auto arguments = source.value("arguments", Json::object());
    for (const auto & [name, value] : arguments.items()) result.arguments.emplace(name, read_expression(value));
    for (const auto & guard : source.value("guards", Json::array())) result.guards.push_back(read_expression(guard));
    if (source.contains("row_call")) result.row_call = std::make_shared<RowCall>(source.at("row_call").get<RowCall>());
    return result;
}

Json graph_json(const ScopeInfo & record) {
    Json arguments_json = Json::object();
    for (const auto & [name, expression] : record.arguments) arguments_json[name] = expression_json(expression);
    auto conditions = Json::array();
    for (const auto & guard : record.guards) conditions.push_back(expression_json(guard));
    Json result{
        {         "parent", record.parent ? Json(*record.parent) : Json(nullptr) },
        {           "role",                                          record.role },
        {           "site",                                          record.site },
        { "implementation",                                record.implementation },
        {     "parameters",                                    record.parameters },
        {      "constants",                                     record.constants },
        {      "arguments",                            std::move(arguments_json) },
        {           "work",                             graph_json(*record.work) },
        {       "bindings",                         graph_json(*record.bindings) },
        {         "guards",                                std::move(conditions) }
    };
    if (record.row_call) result["row_call"] = *record.row_call;
    return result;
}

} // namespace

void to_json(Json & destination, const PayloadAgreement & field) {
    destination = {
        {      "port",                      field.port },
        { "direction", direction_name(field.direction) },
        {     "shape",                     field.shape }
    };
}

void from_json(const Json & source, PayloadAgreement & field) {
    field = { source.at("port").get<std::string>(), direction_kind(source.at("direction").get_ref<const std::string &>()), source.at("shape").get<bool>() };
}

CommunicationGroup read_communication_group(const Json & source) {
    const auto ordinal = read_integer(source.at("order"), "order");
    CommunicationGroup result{ source.at("channel").get<std::string>(),
                               source.at("operation").get<std::string>(),
                               source.at("members").get<std::vector<std::int64_t>>(),
                               source.at("required").get<std::vector<std::int64_t>>(),
                               source.at("rank").get<std::int64_t>(),
                               static_cast<std::size_t>(ordinal) };
    if (source.contains("agreements")) result.agreements = source.at("agreements").get<std::vector<PayloadAgreement>>();
    result.ordered_service = source.value("ordered_service", false);
    if (const auto rows = source.find("peer_rows"); rows != source.end()) result.peer_rows = rows->get<PeerRows>();
    return result;
}

Json graph_json(const CommunicationGroup & record) {
    Json result{
        {   "channel",   record.channel },
        { "operation", record.operation },
        {   "members",   record.members },
        {  "required",  record.required },
        {      "rank",      record.rank },
        {     "order",     record.order }
    };
    if (!record.agreements.empty()) result["agreements"] = record.agreements;
    if (record.ordered_service) result["ordered_service"] = true;
    if (record.peer_rows) result["peer_rows"] = *record.peer_rows;
    return result;
}

PrimitiveId read_primitive_id(std::string_view name) {
    if (const auto primitive = parse_primitive_id(name)) return *primitive;
    throw std::invalid_argument("unknown primitive: " + std::string(name));
}

PartitionValue read_partition_value(const Json & value) {
    if (value.is_string()) return value.get<std::string>();
    if (value.is_boolean()) return value.get<bool>();
    if (value.is_number_integer()) return read_integer(value, "partition value");
    if (value.is_number_float()) {
        const auto result = value.get<double>();
        if (std::isfinite(result)) {
            if (std::trunc(result) == result && result >= -0x1p63 && result < 0x1p63) return static_cast<std::int64_t>(result);
            return result;
        }
    }
    throw std::invalid_argument("partition values must be strings, numbers or booleans");
}

std::vector<PrimitiveStepSpec> read_primitives(JsonValue work) {
    std::vector<PrimitiveStepSpec> result;
    if (!work.contains("primitives")) return result;

    for (const auto & value : work.at("primitives").array()) {
        PrimitiveStepSpec step{ read_primitive_id(value.at("primitive").text()) };
        for (const auto & [name, field] : value.at("partition").object()) step.partition.emplace(name, read_partition_value(field.materialize()));
        for (const auto & [axis, expression] : value.at("features").object()) step.features.emplace(axis, read_expression(expression.materialize()));
        result.push_back(std::move(step));
    }
    return result;
}

Json graph_json(std::span<const PrimitiveStepSpec> primitives) {
    auto result = Json::array();
    for (const auto & step : primitives) {
        auto partition = Json::object();
        for (const auto & [key, value] : step.partition) std::visit([&](const auto & item) { partition[key] = item; }, value);
        auto features = Json::object();
        for (const auto & [axis, expression] : step.features) features[axis] = expression_json(expression);
        result.push_back({
            { "primitive", kPrimitiveIdNames[static_cast<std::size_t>(step.primitive)] },
            { "partition",                                        std::move(partition) },
            {  "features",                                         std::move(features) }
        });
    }
    return result;
}

namespace {

NativeAnchor read_anchor(JsonValue source) { return { static_cast<std::size_t>(source.at("span").integer()), source.at("order").integer() }; }

template <class Port, class Scope, class Event> void read_scope_boundaries(Scope & scope, JsonValue source, std::string_view port_event, Event event) {
    using Coordinate = decltype(event(source));
    for (const auto port : source.at("ports").array()) {
        Port boundary{ std::string(port.at("name").text()), direction_kind(port.at("direction").text()),
                       port_use(port.at("use").text()),     relation_kind(port.at("relation").text()),
                       event(port.at(port_event)),          std::nullopt };
        if (port.contains("tensor") && !port.at("tensor").is_null()) boundary.tensor = read_tensor_observation(port.at("tensor").materialize(), scope.info);
        if (port.contains("wait")) {
            const auto wait = port.at("wait");
            boundary.wait = StreamWait<Coordinate>{ static_cast<std::size_t>(wait.at("resource").integer()), event(wait.at("begin")) };
        }
        if (port.contains("rendezvous")) boundary.rendezvous = event(port.at("rendezvous"));
        if (boundary.use == PortUse::Signal) boundary.signal = port.at("signal").text();
        scope.ports.push_back(std::move(boundary));
    }

    for (const auto access : source.at("kv_accesses").array())
        scope.kv_accesses.push_back({ read_kv_access(access.materialize()), event(access.at("start")), event(access.at("finish")) });
    for (const auto access : source.at("slot_accesses").array())
        scope.slot_accesses.push_back({ read_slot_access(access.materialize()), event(access.at("start")), event(access.at("finish")) });
}

template <class Scope> Scope read_scope(JsonValue source) {
    Scope result{ read_scope_info(source.materialize({ "ports", "kv_accesses", "slot_accesses", "communication" })), {} };
    if (source.contains("communication")) result.communication = read_communication_group(source.at("communication").materialize());
    return result;
}

} // namespace

CoarseGraph read_coarse_graph(JsonValue source) {
    CoarseGraph result;
    result.environment = std::make_shared<const CanonicalJson>(CanonicalJson{ source.at("environment").materialize().dump() });
    for (const auto resource : source.at("resources").array()) result.resources.push_back(read_resource(resource.materialize()));

    const auto event_id = [](JsonValue value) { return static_cast<std::size_t>(value.integer()); };
    for (const auto scope : source.at("scopes").array()) {
        auto & observed = result.scopes.emplace_back(read_scope<GraphScope>(scope));
        read_scope_boundaries<GraphPort>(observed, scope, "event", event_id);
    }

    for (const auto & event : source.at("events").array()) result.events.push_back({ event_id(event.at("scope")), event_id(event.at("resource")) });
    for (const auto & piece : source.at("work").array())
        result.work.push_back({ event_id(piece.at("scope")),
                                event_id(piece.at("resource")),
                                work_kind(piece.at("kind").text()),
                                event_id(piece.at("start")),
                                event_id(piece.at("finish")),
                                piece.contains("copy") ? read_tensor_copy(piece.materialize()) : nullptr,
                                read_primitives(piece) });
    for (const auto & edge : source.at("edges").array())
        result.edges.push_back({ event_id(edge.at("source")), event_id(edge.at("target")), relation_kind(edge.at("kind").text()) });

    return result;
}

namespace {

template <class Accesses> Json access_documents(const Accesses & accesses) {
    auto records = Json::array();
    for (const auto & access : accesses) {
        auto value = graph_json(access.value);
        value["start"] = access.start;
        value["finish"] = access.finish;
        records.push_back(std::move(value));
    }
    return records;
}

Json scope_document(const GraphScope & scope) {
    auto record = graph_json(scope.info);
    if (scope.communication) record["communication"] = graph_json(*scope.communication);
    record["slot_accesses"] = access_documents(scope.slot_accesses);
    record["kv_accesses"] = access_documents(scope.kv_accesses);
    record["ports"] = json_array(scope.ports, [](const auto & port) {
        Json boundary{
            {      "name",                      port.name },
            { "direction", direction_name(port.direction) },
            {       "use",        port_use_name(port.use) },
            {  "relation",   relation_name(port.relation) },
            {     "event",                     port.event }
        };
        if (port.tensor) boundary["tensor"] = graph_json(*port.tensor);
        if (port.wait)
            boundary["wait"] = {
                { "resource", port.wait->resource },
                {    "begin",    port.wait->begin }
            };
        if (port.rendezvous) boundary["rendezvous"] = *port.rendezvous;
        if (port.use == PortUse::Signal) boundary["signal"] = port.signal;
        return boundary;
    });
    return record;
}

template <class Value, class Array>
void graph_fields(const CoarseGraph & graph, bool include_environment, const ProjectionEvidence * evidence, Value value, Array array) {
    // Preserve the canonical object's sorted keys in both JSON output paths.
    array("edges", graph.edges, [](const GraphEdge & edge) -> Json {
        return {
            {   "kind", relation_name(edge.kind) },
            { "source",              edge.source },
            { "target",              edge.target }
        };
    });
    if (include_environment) {
        static const Json empty;
        value("environment", graph.environment ? parse_json(graph.environment->raw) : empty);
    }
    array("events", graph.events, [](const GraphEvent & event) -> Json {
        return {
            { "resource", event.resource },
            {    "scope",    event.scope }
        };
    });
    if (evidence) value("evidence", evidence_document(*evidence));

    array("resources", graph.resources, [](const Resource & resource) { return graph_json(resource); });
    array("scopes", graph.scopes, scope_document);
    array("work", graph.work, [](const GraphWork & piece) {
        Json row = {
            {   "finish",          piece.finish },
            {     "kind", work_name(piece.kind) },
            { "resource",        piece.resource },
            {    "scope",           piece.scope },
            {    "start",           piece.start }
        };

        if (piece.copy) row["copy"] = graph_json(*piece.copy);
        if (!piece.primitives.empty()) row["primitives"] = graph_json(piece.primitives);
        return row;
    });
}
} // namespace

Json graph_document(const CoarseGraph & graph, bool include_environment) {
    auto result = Json::object();
    graph_fields(
        graph,
        include_environment,
        nullptr,
        [&](std::string_view key, const Json & value) { result[key] = value; },
        [&](std::string_view key, const auto & rows, auto encode) { result[key] = json_array(rows, encode); });
    return result;
}

Json evidence_document(const ProjectionEvidence & evidence) {
    Json result{
        {         "clock",                                       evidence.clock },
        {     "window_ns", { evidence.window_begin_ns, evidence.window_end_ns } },
        {        "events",                                        Json::array() },
        {    "work_spans",                                  evidence.work_spans },
        {   "work_bursts",                                       Json::object() },
        { "folded_events",                                        Json::array() }
    };
    for (const auto & event : evidence.events)
        result["events"].push_back({
            {    "span",                                           event.span },
            {   "order",                                          event.order },
            { "time_ns", event.time_ns ? Json(*event.time_ns) : Json(nullptr) }
        });
    for (const auto & burst : evidence.work_bursts) {
        auto spans = Json::array();
        for (const auto & atom : burst.spans)
            spans.push_back({
                {         "span",         atom.span },
                {  "start_order",  atom.start_order },
                { "finish_order", atom.finish_order }
            });
        result["work_bursts"][std::to_string(burst.work)] = std::move(spans);
    }

    for (const auto & event : evidence.folded_events)
        result["folded_events"].push_back({
            {       "span",  event.anchor.span },
            {      "order", event.anchor.order },
            {       "work",         event.work },
            { "head_event",   event.head_event },
            { "tail_event",   event.tail_event }
        });
    return result;
}

void write_graph(std::ostream & output, const CoarseGraph & graph, const ProjectionEvidence * evidence) {
    char separator = '{';
    const auto field = [&](std::string_view key) { output << std::exchange(separator, ',') << '"' << key << "\":"; };
    graph_fields(
        graph,
        true,
        evidence,
        [&](std::string_view key, const Json & value) {
            field(key);
            output << value;
        },
        [&](std::string_view key, const auto & rows, auto encode) {
            field(key);
            output << '[';
            for (auto row = rows.begin(); row != rows.end(); ++row) {
                if (row != rows.begin()) output << ',';
                output << encode(*row);
            }
            output << ']';
        });
    output << '}';
}

ActionLayout action_layout(const CoarseGraph & graph) {
    const auto & [environment, resources, scopes, events, work, edges] = graph;
    std::vector<std::vector<std::size_t>> children(scopes.size()), owned(scopes.size());
    for (std::size_t scope = 1; scope < scopes.size(); ++scope) children[*scopes[scope].info.parent].push_back(scope);
    std::vector<std::size_t> order{ 0 }, scope_ids(scopes.size());
    order.reserve(scopes.size());
    for (std::size_t position = 0; position < order.size(); ++position) {
        const auto scope = order[position];
        scope_ids[scope] = position;
        for (const auto child : children[scope]) order.push_back(child);
    }
    for (std::size_t event = 0; event < events.size(); ++event) owned[events[event].scope].push_back(event);

    // Equal resource roles can occur in one action. Their uses distinguish the lanes without native IDs.
    struct LaneUse {
        std::vector<std::size_t> owners;
        std::vector<std::tuple<std::size_t, Direction, std::string_view>> ports;
        std::vector<std::pair<std::size_t, WorkKind>> work;
        auto operator<=>(const LaneUse &) const = default;
    };
    const auto internal_resource_port = [](std::size_t scope, const auto & port) {
        return scope == 0 && (port.name.starts_with("resource.enter/") || port.name.starts_with("resource.exit/"));
    };
    std::vector<LaneUse> uses(resources.size());
    for (const auto scope : order) {
        for (const auto event : owned[scope]) uses[events[event].resource].owners.push_back(scope_ids[scope]);
        for (const auto & port : scopes[scope].ports) {
            if (!internal_resource_port(scope, port)) uses[events[port.event].resource].ports.emplace_back(scope_ids[scope], port.direction, port.name);
        }
    }
    for (const auto & piece : work) uses[piece.resource].work.emplace_back(scope_ids[piece.scope], piece.kind);

    using Lane = std::tuple<ResourceKind, std::int64_t, std::string_view, bool>;
    std::map<Lane, std::vector<std::size_t>> lanes;
    for (std::size_t resource = 0; resource < resources.size(); ++resource) {
        if (uses[resource].owners.empty()) continue;
        const auto & lane = resources[resource];
        lanes[{ lane.kind, lane.rank, lane.role, lane.serial }].push_back(resource);
    }
    auto logical_resources = Json::array();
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
            logical_resources.push_back({ resource_name(kind), rank, role, serial });
        }
    }

    // Keep the template's within-scope boundary order on each logical lane. Raw graph IDs never cross runs.
    ActionLayout result;
    std::vector<std::size_t> event_ids(events.size());
    auto declarations = Json::array();
    for (const auto scope : order) {
        auto & local = owned[scope];
        std::ranges::stable_sort(local, [&](auto left, auto right) { return resource_ids[events[left].resource] < resource_ids[events[right].resource]; });
        auto positions = Json::array();
        for (const auto event : local) {
            event_ids[event] = result.events.size();
            result.events.push_back(event);
            positions.push_back(resource_ids[events[event].resource]);
        }
        const auto & info = scopes[scope].info;
        const Json parent = info.parent ? Json(scope_ids[*info.parent]) : nullptr;
        declarations.push_back({ parent, info.role, info.site, info.implementation, std::move(positions) });
    }

    Json::array_t interfaces;
    for (const auto scope : order) {
        for (const auto & port : scopes[scope].ports) {
            if (internal_resource_port(scope, port)) continue;
            const Json wait = port.wait ? Json(event_ids[port.wait->begin]) : nullptr;
            const Json rendezvous = port.rendezvous ? Json(event_ids[*port.rendezvous]) : nullptr;
            interfaces.push_back({ scope_ids[scope], port.name, direction_name(port.direction), event_ids[port.event], wait, rendezvous });
        }
    }
    std::ranges::sort(interfaces);

    Json::array_t intervals;
    for (const auto & piece : work) {
        intervals.push_back({ scope_ids[piece.scope], work_name(piece.kind), event_ids[piece.start], event_ids[piece.finish] });
        if (piece.copy) intervals.back().push_back(graph_json(*piece.copy));
        if (!piece.primitives.empty()) intervals.back().push_back(graph_json(piece.primitives));
    }
    std::ranges::sort(intervals);
    result.identity = { std::move(logical_resources), std::move(declarations), std::move(interfaces), std::move(intervals) };
    return result;
}

NativeObservation read_native_observation(JsonValue source) {
    NativeObservation result;
    result.environment = std::make_shared<const CanonicalJson>(CanonicalJson{ source.at("environment").materialize().dump() });

    for (const auto resource : source.at("resources").array()) {
        auto & observed =
            result.resources.emplace_back(read_resource(resource.materialize({ "payload" })), resource.at("observed").boolean(), std::vector<NativeRange>{});
        for (const auto interval : resource.at("payload").array()) observed.payload.push_back({ interval.at(0).integer(), interval.at(1).integer() });
    }
    for (const auto scope : source.at("scopes").array()) {
        auto & observed = result.scopes.emplace_back(read_scope<NativeScope>(scope));
        read_scope_boundaries<NativePort>(observed, scope, "at", read_anchor);
    }

    for (const auto span : source.at("spans").array()) {
        auto & region = result.spans.emplace_back(NativeSpan{
            static_cast<std::size_t>(span.at("scope").integer()),
            static_cast<std::size_t>(span.at("resource").integer()),
            span.at("begin").integer(),
            span.at("end").integer(),
            work_kind(span.at("kind").text()),
            span.contains("protocol_operand"),
            span.contains("copy") ? read_tensor_copy(span.materialize()) : nullptr,
            read_primitives(span),
        });
        if (region.copy && region.copy->bytes(result.scopes[region.scope].info.parameters) != span.at("operand_bytes").integer())
            throw std::invalid_argument("declared copy operand geometry differs from the measured native transfer size");
    }
    for (const auto dependency : source.at("dependencies").array())
        result.dependencies.push_back(
            { read_anchor(dependency.at("source")), read_anchor(dependency.at("target")), relation_kind(dependency.at("kind").text()) });

    if (source.contains("measurements")) {
        const auto measured = source.at("measurements");
        const auto window = measured.at("window_ns");
        auto & clocks = result.measurements.emplace(std::string(measured.at("clock").text()),
                                                    window.at(0).integer(),
                                                    window.at(1).integer(),
                                                    std::vector<std::vector<NativeMeasurements::Coordinate>>(result.resources.size()));
        for (const auto point : measured.at("coordinates").array()) {
            const auto resource = static_cast<std::size_t>(point.at("resource").integer());
            const auto time = point.at("time_ns");
            clocks.coordinates[resource].push_back({ point.at("order").integer(), time.is_null() ? std::nullopt : std::optional(time.integer()) });
        }
        for (auto & points : clocks.coordinates) std::ranges::sort(points, {}, &NativeMeasurements::Coordinate::order);
    }
    return result;
}
} // namespace prologue
