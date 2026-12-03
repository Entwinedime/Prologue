#include "core/graph/graph_io.hpp"

#include "core/contracts/json_io.hpp"
#include "core/contracts/serving.hpp"

#include <algorithm>
#include <functional>
#include <ostream>
#include <set>
#include <stdexcept>
#include <tuple>
#include <utility>

namespace prologue {
namespace {

nlohmann::json packed_slices_document(std::span<const PackedSlice> slices) {
    auto result = nlohmann::json::array();
    for (const auto & slice : slices) {
        result.push_back({ { "request", slice.request }, { "source", { slice.source_begin, slice.source_end } },
                           { "target", { slice.target_begin, slice.target_end } } });
    }
    return result;
}

} // namespace

std::shared_ptr<const ScopeWork> read_scope_work(const nlohmann::json & source) {
    if (!source.is_object()) throw std::invalid_argument("scope work must be an object");
    ScopeWork result;
    result.raw_json = source.dump();
    result.phase = source.value("phase", "");
    result.phase_present = source.contains("phase");
    if (source.contains("rank")) result.rank = read_integer(source.at("rank"), "rank");
    if (source.contains("members")) {
        result.members.emplace();
        const auto members = admitted_members(source);
        result.members->reserve(members.size());
        std::set<std::string> requests;
        for (const auto & member : members) {
            auto request = member.at("id").get<std::string>();
            if (request.empty() || !requests.insert(request).second) throw std::invalid_argument("token members require distinct request identities");
            result.member_records.push_back(member.dump());
            result.members->push_back({ std::move(request),
                                        read_nonnegative_integer(member.at("context_tokens"), "context_tokens"),
                                        read_nonnegative_integer(member.at("new_tokens"), "new_tokens") });
        }
    }
    for (const auto & [name, field] : source.items()) {
        if (field.is_array() && std::ranges::all_of(field, &nlohmann::json::is_string))
            result.slot_members.emplace(name, field.get<std::vector<std::string>>());
    }
    return std::make_shared<const ScopeWork>(std::move(result));
}

std::shared_ptr<const ScopeBindings> read_scope_bindings(const nlohmann::json & source) {
    if (!source.is_object()) throw std::invalid_argument("scope bindings must be an object");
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
        result.local_backend = implementation->value("backend", "");
    }
    return std::make_shared<const ScopeBindings>(std::move(result));
}

nlohmann::json graph_json(const ScopeWork & work) {
    if (!work.raw_json.empty()) {
        auto document = parse_json(work.raw_json);
        if (work.trace_bindings) {
            document.erase("preparation");
            document.erase("expert_traffic");
            document["bindings"] = nlohmann::json::object();
            if (const auto & order = work.trace_bindings->transport_order) document["bindings"]["transport_order"] = *order;
        }
        return document;
    }
    auto result = nlohmann::json::object();
    if (work.members) {
        result["members"] = nlohmann::json::array();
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

nlohmann::json graph_json(const ScopeBindings & bindings) { return bindings.raw_json.empty() ? nlohmann::json::object() : parse_json(bindings.raw_json); }

TokenRegion read_token_region(const nlohmann::json & source) {
    TokenRegion result{ source.at("request").get<std::string>(), read_nonnegative_integer(source.at("begin"), "begin"), read_nonnegative_integer(source.at("end"), "end") };
    if (result.request.empty() || result.begin > result.end) throw std::invalid_argument("invalid request token region");
    return result;

}

nlohmann::json graph_json(const TokenRegion & record) {
    return {
        { "request", record.request },
        {   "begin",   record.begin },
        {     "end",     record.end }
    };

}

TokenRangeRule read_token_range_rule(const nlohmann::json & source) {
    TokenRangeRule result{ read_expression(source.at("begin")), read_expression(source.at("end")) };
    for (const auto * expression : { &result.begin, &result.end }) {
        for (const auto & variable : expression->variables()) {
            if (variable != "context_tokens" && variable != "new_tokens")
                throw std::invalid_argument("token range uses an unknown member feature: " + variable);
        }
    }
    return result;

}

nlohmann::json graph_json(const TokenRangeRule & record) {
    return {
        { "begin", expression_json(record.begin) },
        {   "end",   expression_json(record.end) }
    };
}

RowPacking read_row_packing(const nlohmann::json & source) {
    RowPacking rule{ source.at("table").get<std::string>(),
                     read_expression(source.at("member_count")),
                     read_expression(source.at("row_extent")),
                     read_token_range_rule(source.at("range")) };
    if (rule.table.empty()) throw std::invalid_argument("packed rows require a source table");
    return rule;

}

nlohmann::json graph_json(const RowPacking & record, const std::map<std::string, Expression> & arguments) {
    return {
        { "table", record.table },
        { "member_count", expression_json(record.member_count, arguments) },
        { "row_extent", expression_json(record.row_extent, arguments) },
        { "range", graph_json(record.range) }
    };
}

RowCall read_row_call(const nlohmann::json & source) {
    RowCall result{ static_cast<std::size_t>(read_nonnegative_integer(source.at("member"), "member")), source.at("parent_port").get<std::string>(),
                   source.at("source_port").get<std::string>(), source.at("destination_port").get<std::string>() };
    if (result.parent_port.empty() || result.source_port.empty() || result.destination_port.empty())
        throw std::invalid_argument("a row call requires its source, destination and parent output ports");
    return result;

}

nlohmann::json graph_json(const RowCall & record) {
    return {{ "member", record.member }, { "parent_port", record.parent_port }, { "source_port", record.source_port }, { "destination_port", record.destination_port }};

}

KvSlice read_kv_slice(const nlohmann::json & source) {
    KvSlice result{ read_nonnegative_integer(source.at("token_bytes"), "token_bytes"), read_nonnegative_integer(source.at("begin"), "begin"), read_nonnegative_integer(source.at("end"), "end") };
    result.validate();
    return result;

}

nlohmann::json graph_json(const KvSlice & record) {
    return {
        { "token_bytes", record.token_bytes },
        {       "begin",       record.begin },
        {         "end",         record.end }
    };

}

KvAccess read_kv_access(const nlohmann::json & source) {
    if (source.at("space") != "kv") throw std::invalid_argument("state access is not in the KV address space");
    KvAccess result{ source.at("pool").get<std::string>(),
                     read_nonnegative_integer(source.at("layer"), "layer"),
                     state_access(source.at("access").get<std::string>()),
                     read_kv_slice(source.at("slice")),
                     {},
                     {} };
    if (result.pool.empty()) throw std::invalid_argument("KV access requires an explicit pool binding");
    std::set<std::string> requests;
    for (const auto & region : source.at("regions").get_ref<const nlohmann::json::array_t &>()) {
        auto value = read_token_region(region);
        if (!requests.insert(value.request).second) throw std::invalid_argument("KV access repeats a request region");
        result.regions.push_back(std::move(value));
    }
    if (source.contains("rule")) result.rule = read_token_range_rule(source.at("rule"));
    return result;

}

nlohmann::json graph_json(const KvAccess & record) {
    nlohmann::json result{
        {   "space",                      "kv" },
        {    "pool",                      record.pool },
        {   "layer",                     record.layer },
        {  "access", state_access_name(record.access) },
        {   "slice",          graph_json(record.slice) },
        { "regions",   nlohmann::json::array() }
    };
    for (const auto & region : record.regions) result["regions"].push_back(graph_json(region));
    if (record.rule) result["rule"] = graph_json(*record.rule);
    return result;

}

SlotAccess read_slot_access(const nlohmann::json & source) {
    if (source.at("space") != "slot") throw std::invalid_argument("state access is not in the request-slot address space");
    SlotAccess result{ source.at("pool").get<std::string>(),
                       source.at("field").get<std::string>(),
                       state_access(source.at("access").get<std::string>()),
                       source.at("members").get<std::string>(),
                       source.at("requests").get<std::vector<std::string>>(),
                       source.value("publication", std::string{}) };
    if (result.pool.empty() || result.field.empty() || result.members.empty())
        throw std::invalid_argument("slot access requires a pool, field and member binding");
    if (!result.publication.empty() && result.access != StateAccess::Write)
        throw std::invalid_argument("only slot writes can declare a replicated publication");
    std::set<std::string> seen;
    for (const auto & request : result.requests) {
        if (request.empty() || !seen.insert(request).second) throw std::invalid_argument("slot access repeats or omits a request identity");
    }
    return result;

}

nlohmann::json graph_json(const SlotAccess & record) {
    nlohmann::json result{
        {    "space",                    "slot" },
        {     "pool",                      record.pool },
        {    "field",                     record.field },
        {   "access", state_access_name(record.access) },
        {  "members",                   record.members },
        { "requests",                  record.requests }
    };
    if (!record.publication.empty()) result["publication"] = record.publication;
    return result;

}

std::span<const nlohmann::json> admitted_members(const nlohmann::json & work) {
    const auto members = work.find("members");
    return members == work.end() ? std::span<const nlohmann::json>{} : members->get_ref<const nlohmann::json::array_t &>();
}

Parameters member_parameters(const nlohmann::json & member) {
    return {{ "context_tokens", read_nonnegative_integer(member.at("context_tokens"), "context_tokens") }, { "new_tokens", read_nonnegative_integer(member.at("new_tokens"), "new_tokens") }};
}

ResourceClass read_resource_class(const nlohmann::json & source) {
    return {resource_kind(source.at("kind").get<std::string>()), source.at("role").get<std::string>(), source.at("serial").get<bool>()};

}

nlohmann::json graph_json(const ResourceClass & record) {
    return {{"kind", resource_name(record.kind)}, {"role", record.role}, {"serial", record.serial}};

}

Resource read_resource(const nlohmann::json & source) {
    Resource result{ read_resource_class(source), read_integer(source.at("rank"), "rank"), source.at("identity").get<std::string>() };
    if (result.rank < 0 || result.role.empty() || result.identity.empty()) throw std::invalid_argument("invalid graph resource identity");
    if (result.kind != ResourceKind::Service && !result.serial) throw std::invalid_argument("threads and streams require serial order");
    if (source.contains("binding")) {
        result.binding = source.at("binding").get<std::string>();
        if (result.binding->empty()) throw std::invalid_argument("empty logical resource binding");
    }
    return result;

}

nlohmann::json graph_json(const Resource & record) {
    auto result = graph_json(static_cast<const ResourceClass &>(record));
    result["rank"] = record.rank;
    result["identity"] = record.identity;
    if (record.binding) result["binding"] = *record.binding;
    return result;

}

TensorRule read_tensor_rule(const nlohmann::json & source) {
    TensorRule result{ source.at("dtype").get<std::string>(), {} };
    for (const auto & dimension : source.at("shape").get_ref<const nlohmann::json::array_t &>()) result.shape.push_back(read_expression(dimension));
    if (result.dtype.empty()) throw std::invalid_argument("tensor geometry requires a dtype");
    if (source.contains("packing")) result.packing = std::make_shared<const RowPacking>(read_row_packing(source.at("packing")));
    return result;

}

nlohmann::json graph_json(const TensorRule & record, const std::map<std::string, Expression> & arguments) {
    auto dimensions = nlohmann::json::array();
    for (const auto & expression : record.shape) dimensions.push_back(expression_json(expression, arguments));
    nlohmann::json result{{ "dtype", record.dtype }, { "shape", std::move(dimensions) }};
    if (record.packing) result["packing"] = graph_json(*record.packing, arguments);
    return result;

}

std::shared_ptr<const TensorCopy> read_tensor_copy(const nlohmann::json & work) {
    const auto found = work.find("copy");
    if (found == work.end()) return {};
    const auto & copy = *found;
    TensorCopy result{ copy.at("operand").get<std::string>(), read_tensor_rule(copy.at("tensor")),
                       read_integer(copy.at("element_bytes"), "element_bytes"), copy.at("caller").get<std::string>(),
                       copy.at("implementation").get<std::string>(), copy.at("direction").get<std::string>() };
    if (work.at("kind") != "transfer" || result.operand.empty() || result.element_bytes <= 0 || result.caller.empty()
        || result.implementation.empty() || result.direction.empty())
        throw std::invalid_argument("a tensor copy requires a transfer interval, operand, element width and native service");
    return std::make_shared<const TensorCopy>(std::move(result));

}

nlohmann::json graph_json(const TensorCopy & record) {
    return {{ "operand", record.operand }, { "tensor", graph_json(record.tensor) }, { "element_bytes", record.element_bytes },
            { "caller", record.caller }, { "implementation", record.implementation }, { "direction", record.direction }};

}

TensorObservation read_tensor_observation(const nlohmann::json & source, const ScopeInfo & scope) {
    TensorObservation result{ source.at("value").get<std::string>(),
                              source.at("storage").get<std::string>(),
                              read_integer(source.at("version"), "version"),
                              source.at("dtype").get<std::string>(),
                              {},
                              std::nullopt };
    for (const auto & dimension : source.at("shape").get_ref<const nlohmann::json::array_t &>()) result.shape.push_back(read_integer(dimension, "shape dimension"));
    if (result.value.empty() || result.storage.empty() || result.dtype.empty() || result.version < 0
        || std::ranges::any_of(result.shape, [](auto size) { return size < 0; }))
        throw std::invalid_argument("invalid observed tensor boundary");

    if (source.contains("shape_rule") && !source.at("shape_rule").is_null()) {
        const auto & rules = source.at("shape_rule");
        if (!rules.is_array() || rules.size() != result.shape.size()) throw std::invalid_argument("shape rule rank differs from observation");
        result.shape_rule.emplace();
        for (const auto & rule : rules) result.shape_rule->push_back(read_expression(rule));
    }
    if (!source.at("writer").is_null()) {
        const auto writer = read_integer(source.at("writer"), "writer");
        if (writer < 0) throw std::invalid_argument("invalid tensor writer scope");
        result.writer = static_cast<std::size_t>(writer);
    }
    if (!source.at("allocation").is_null()) {
        const auto allocation = read_integer(source.at("allocation"), "allocation");
        if (allocation < 0) throw std::invalid_argument("invalid tensor allocation scope");
        result.allocation = static_cast<std::size_t>(allocation);
    }
    result.buffer = source.at("buffer").get<std::string>();
    if (const auto found = source.find("packing"); found != source.end()) {
        result.bind_rows(std::make_shared<const RowPacking>(read_row_packing(*found)), scope.work->admitted_members(), scope.parameters);
        if (packed_slices_document(result.packing->slices) != found->at("slices")) throw std::invalid_argument("declared row packing differs from observed writes");
    }
    return result;

}

nlohmann::json graph_json(const TensorObservation & record) {
    nlohmann::json result{
        {      "value",                                                              record.value },
        {    "storage",                                                            record.storage },
        {    "version",                                                            record.version },
        {      "dtype",                                                              record.dtype },
        {      "shape",                                                              record.shape },
        {     "writer",         record.writer ? nlohmann::json(*record.writer) : nlohmann::json(nullptr) },
        { "allocation", record.allocation ? nlohmann::json(*record.allocation) : nlohmann::json(nullptr) },
        {     "buffer", record.buffer }
    };
    if (record.shape_rule) {
        result["shape_rule"] = nlohmann::json::array();
        for (const auto & rule : *record.shape_rule) result["shape_rule"].push_back(expression_json(rule));
    }
    if (record.packing) {
        result["packing"] = graph_json(*record.packing->rule);
        result["packing"]["slices"] = packed_slices_document(record.packing->slices);
    }
    return result;

}

ScopeInfo read_scope_info(nlohmann::json source) {
    ScopeInfo result;
    const auto & parent = source.at("parent");
    if (!parent.is_null()) {
        const auto value = read_integer(parent, "parent");
        if (value < 0) throw std::invalid_argument("invalid scope parent");
        result.parent = static_cast<std::size_t>(value);
    }
    result.role = source.at("role").get<std::string>();
    result.site = source.at("site").get<std::string>();
    result.implementation = source.at("implementation").get<std::string>();
    result.parameters = read_parameters(source.at("parameters"));
    result.constants = read_parameters(source.value("constants", nlohmann::json::object()));
    result.work = read_scope_work(source.at("work"));
    const auto bindings = source.find("bindings");
    result.bindings = read_scope_bindings(bindings == source.end() ? nlohmann::json::object() : *bindings);
    if (result.role.empty()) throw std::invalid_argument("invalid scope identity or bindings");

    // Fixed implementation facts must agree with the observation, never override it.
    for (const auto & [name, value] : result.constants) {
        if (result.parameters.at(name) != value) throw std::invalid_argument("scope constant differs from observation: " + name);
    }
    const auto arguments = source.value("arguments", nlohmann::json::object());
    if (!arguments.is_object()) throw std::invalid_argument("scope arguments must be an object");
    for (const auto & [name, value] : arguments.items()) result.arguments.emplace(name, read_expression(value));
    for (const auto & guard : source.value("guards", nlohmann::json::array())) result.guards.push_back(read_expression(guard));
    if (source.contains("row_call")) result.row_call = std::make_shared<RowCall>(read_row_call(source.at("row_call")));
    return result;

}

nlohmann::json graph_json(const ScopeInfo & record) {
    nlohmann::json arguments_json = nlohmann::json::object();
    for (const auto & [name, expression] : record.arguments) arguments_json[name] = expression_json(expression);
    auto conditions = nlohmann::json::array();
    for (const auto & guard : record.guards) conditions.push_back(expression_json(guard));
    nlohmann::json result{
        {         "parent", record.parent ? nlohmann::json(*record.parent) : nlohmann::json(nullptr) },
        {           "role",                                                              record.role },
        {           "site",                                                              record.site },
        { "implementation",                                                    record.implementation },
        {     "parameters",                                                        record.parameters },
        {      "constants",                                                         record.constants },
        {      "arguments",                                                std::move(arguments_json) },
        {           "work",                                                 graph_json(*record.work) },
        {       "bindings",                                             graph_json(*record.bindings) },
        {         "guards",                                                    std::move(conditions) }
    };
    if (record.row_call) result["row_call"] = graph_json(*record.row_call);
    return result;

}

PeerRows read_peer_rows(const nlohmann::json & source) {
    auto rows = [&](std::string_view name) {
        std::vector<std::int64_t> result;
        for (const auto & value : source.at(name).get_ref<const nlohmann::json::array_t &>()) result.push_back(read_integer(value, name));
        return result;
    };
    return { rows("send"), rows("receive") };

}

nlohmann::json graph_json(const PeerRows & record) {
    return {{ "send", record.send }, { "receive", record.receive }};

}

CommunicationGroup read_communication_group(const nlohmann::json & source) {
    const auto ordinal = read_integer(source.at("order"), "order");
    if (ordinal < 0) throw std::invalid_argument("communication order must be nonnegative");
    CommunicationGroup result{ source.at("channel").get<std::string>(),
                               source.at("operation").get<std::string>(),
                               source.at("members").get<std::vector<std::int64_t>>(),
                               source.at("required").get<std::vector<std::int64_t>>(),
                               source.at("rank").get<std::int64_t>(),
                               static_cast<std::size_t>(ordinal) };
    if (source.contains("agreements")) {
        for (const auto & field : source.at("agreements").get_ref<const nlohmann::json::array_t &>())
            result.agreements.push_back({ field.at("port").get<std::string>(), direction_kind(field.at("direction").get<std::string>()),
                                          field.at("shape").get<bool>() });
    }
    result.ordered_service = source.value("ordered_service", false);
    if (const auto rows = source.find("peer_rows"); rows != source.end()) result.peer_rows = read_peer_rows(*rows);
    result.validate();
    return result;

}

nlohmann::json graph_json(const CommunicationGroup & record) {
    nlohmann::json result{
        {   "channel",   record.channel },
        { "operation", record.operation },
        {   "members",   record.members },
        {  "required",  record.required },
        {      "rank",      record.rank },
        {     "order",     record.order }
    };
    if (!record.agreements.empty()) {
        result["agreements"] = nlohmann::json::array();
        for (const auto & field : record.agreements)
            result["agreements"].push_back({ { "port", field.port }, { "direction", direction_name(field.direction) }, { "shape", field.shape } });
    }
    if (record.ordered_service) result["ordered_service"] = true;
    if (record.peer_rows) result["peer_rows"] = graph_json(*record.peer_rows);
    return result;

}

namespace {

std::size_t identity(JsonValue value) {
    const auto coordinate = value.integer();
    if (coordinate < 0) throw std::invalid_argument("graph identity must be a nonnegative integer");
    return static_cast<std::size_t>(coordinate);
}

} // namespace

CoarseGraph read_coarse_graph(JsonValue source) {
    CoarseGraph result;
    const auto environment = source.at("environment");
    if (!environment.is_object()) throw std::invalid_argument("graph environment must be an object");
    result.environment = std::make_shared<const CanonicalJson>(CanonicalJson{ environment.materialize().dump() });
    for (const auto & resource : source.at("resources").array()) result.resources.push_back(read_resource(resource.materialize()));

    for (const auto & scope : source.at("scopes").array()) {
        GraphScope observed{ read_scope_info(scope.materialize({"ports", "kv_accesses", "slot_accesses", "communication"})), {} };
        if (scope.contains("communication")) observed.communication = read_communication_group(scope.at("communication").materialize());
        for (const auto & port : scope.at("ports").array()) {
            GraphPort boundary{ std::string(port.at("name").text()),
                                direction_kind(port.at("direction").text()),
                                port_use(port.at("use").text()),
                                relation_kind(port.at("relation").text()),
                                identity(port.at("event")),
                                std::nullopt };
            if (port.contains("tensor") && !port.at("tensor").is_null()) boundary.tensor = read_tensor_observation(port.at("tensor").materialize(), observed.info);
            if (port.contains("wait")) {
                const auto & wait = port.at("wait");
                boundary.wait = StreamWait<std::size_t>{ identity(wait.at("resource")), identity(wait.at("begin")) };
            }
            if (port.contains("rendezvous")) boundary.rendezvous = identity(port.at("rendezvous"));
            if (boundary.use == PortUse::Signal) boundary.signal = port.at("signal").text();
            observed.ports.push_back(std::move(boundary));
        }
        for (const auto & access : scope.at("kv_accesses").array())
            observed.kv_accesses.push_back({ read_kv_access(access.materialize()), identity(access.at("start")), identity(access.at("finish")) });
        for (const auto & access : scope.at("slot_accesses").array())
            observed.slot_accesses.push_back({ read_slot_access(access.materialize()), identity(access.at("start")), identity(access.at("finish")) });
        result.scopes.push_back(std::move(observed));
    }

    for (const auto & event : source.at("events").array())
        result.events.push_back({ identity(event.at("scope")), identity(event.at("resource")) });
    for (const auto & piece : source.at("work").array())
        result.work.push_back({ identity(piece.at("scope")),
                                identity(piece.at("resource")),
                                work_kind(piece.at("kind").text()),
                                identity(piece.at("start")),
                                identity(piece.at("finish")), piece.contains("copy") ? read_tensor_copy(piece.materialize()) : nullptr });
    for (const auto & edge : source.at("edges").array())
        result.edges.push_back({ identity(edge.at("source")), identity(edge.at("target")), relation_kind(edge.at("kind").text()) });

    result.validate();
    return result;
}

namespace {

using Json = nlohmann::json;

template<class Accesses>
Json access_documents(const Accesses & accesses) {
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
    auto ports = Json::array();
    for (const auto & port : scope.ports) {
        Json boundary{
            { "name", port.name }, { "direction", direction_name(port.direction) }, { "use", port_use_name(port.use) },
            { "relation", relation_name(port.relation) }, { "event", port.event }
        };
        if (port.tensor) boundary["tensor"] = graph_json(*port.tensor);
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
        value("environment", graph.environment ? parse_json(graph.environment->raw) : empty);
    }
    array("events", graph.events, [](const GraphEvent & event) -> Json {
        return {{ "resource", event.resource }, { "scope", event.scope }};
    });
    if (evidence) value("evidence", *evidence);
    array("resources", graph.resources, [](const Resource & resource) { return graph_json(resource); });
    array("scopes", graph.scopes, scope_document);
    array("work", graph.work, [](const GraphWork & piece) {
        Json row = {{ "finish", piece.finish }, { "kind", work_name(piece.kind) }, { "resource", piece.resource },
                    { "scope", piece.scope }, { "start", piece.start }};
        if (piece.copy) row["copy"] = graph_json(*piece.copy);
        return row;
    });
}

} // namespace

Json graph_document(const CoarseGraph & graph, bool include_environment) {
    auto result = Json::object();
    graph_fields(graph, include_environment, nullptr, [&](std::string_view key, const Json & value) { result[key] = value; },
                 [&](std::string_view key, const auto & rows, auto encode) {
        Json::array_t array;
        array.reserve(rows.size());
        for (const auto & row : rows) array.push_back(encode(row));
        result[key] = std::move(array);
    });
    return result;
}

Json evidence_document(const ProjectionEvidence & evidence) {
    Json result{
        { "clock", evidence.clock },
        { "window_ns", { evidence.window_begin_ns, evidence.window_end_ns } },
        { "events", Json::array() },
        { "work_spans", evidence.work_spans },
        { "work_bursts", Json::object() },
        { "folded_events", Json::array() }
    };
    for (const auto & event : evidence.events)
        result["events"].push_back({ { "span", event.span }, { "order", event.order },
                                     { "time_ns", event.time_ns ? Json(*event.time_ns) : Json(nullptr) } });
    for (const auto & burst : evidence.work_bursts) {
        auto spans = Json::array();
        for (const auto & atom : burst.spans)
            spans.push_back({ { "span", atom.span }, { "start_order", atom.start_order }, { "finish_order", atom.finish_order } });
        result["work_bursts"][std::to_string(burst.work)] = std::move(spans);
    }
    for (const auto & event : evidence.folded_events)
        result["folded_events"].push_back({ { "span", event.anchor.span }, { "order", event.anchor.order }, { "work", event.work },
                                            { "head_event", event.head_event }, { "tail_event", event.tail_event } });
    return result;
}

void write_graph(std::ostream & output, const CoarseGraph & graph, const ProjectionEvidence * evidence) {
    char separator = '{';
    const auto field = [&](std::string_view key) {
        output << std::exchange(separator, ',') << '"' << key << "\":";
    };
    const auto document = evidence ? std::optional(evidence_document(*evidence)) : std::nullopt;
    graph_fields(graph, true, document ? &*document : nullptr, [&](std::string_view key, const Json & value) { field(key); output << value; },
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
    std::vector<std::size_t> order{0}, scope_ids(scopes.size());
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
    auto logical_resources = nlohmann::json::array();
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
            logical_resources.push_back({resource_name(kind), rank, role, serial});
        }
    }

    // Keep the template's within-scope boundary order on each logical lane. Raw graph IDs never cross runs.
    ActionLayout result;
    std::vector<std::size_t> event_ids(events.size());
    auto declarations = nlohmann::json::array();
    for (const auto scope : order) {
        auto & local = owned[scope];
        std::stable_sort(local.begin(), local.end(), [&](auto left, auto right) {
            return resource_ids[events[left].resource] < resource_ids[events[right].resource];
        });
        auto positions = nlohmann::json::array();
        for (const auto event : local) {
            event_ids[event] = result.events.size();
            result.events.push_back(event);
            positions.push_back(resource_ids[events[event].resource]);
        }
        const auto & info = scopes[scope].info;
        const nlohmann::json parent = info.parent ? nlohmann::json(scope_ids[*info.parent]) : nullptr;
        declarations.push_back({parent, info.role, info.site, info.implementation, std::move(positions)});
    }

    auto interfaces = nlohmann::json::array();
    for (const auto scope : order) {
        for (const auto & port : scopes[scope].ports) {
            if (internal_resource_port(scope, port)) continue;
            const nlohmann::json wait = port.wait ? nlohmann::json(event_ids[port.wait->begin]) : nullptr;
            const nlohmann::json rendezvous = port.rendezvous ? nlohmann::json(event_ids[*port.rendezvous]) : nullptr;
            interfaces.push_back({scope_ids[scope], port.name, direction_name(port.direction), event_ids[port.event], wait, rendezvous});
        }
    }
    std::sort(interfaces.begin(), interfaces.end());

    auto intervals = nlohmann::json::array();
    for (const auto & piece : work) {
        intervals.push_back({scope_ids[piece.scope], work_name(piece.kind), event_ids[piece.start], event_ids[piece.finish]});
        if (piece.copy) intervals.back().push_back(graph_json(*piece.copy));
    }
    std::sort(intervals.begin(), intervals.end());
    result.identity = {std::move(logical_resources), std::move(declarations), std::move(interfaces), std::move(intervals)};
    return result;
}

std::vector<HostTail> action_host_tails(const CoarseGraph & graph) {
    const auto & [environment, resources, scopes, events, work, edges] = graph;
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
        tails.push_back({ { root.info.role, root.info.site, root.info.implementation, resource.role }, port.event });
    }
    return tails;
}

namespace {

std::size_t index(JsonValue value, std::size_t count, std::string_view field) {
    const auto coordinate = value.integer();
    if (coordinate < 0 || static_cast<std::uint64_t>(coordinate) >= count)
        throw std::invalid_argument("undefined observation " + std::string(field));
    return static_cast<std::size_t>(coordinate);
}

NativeOrder order(JsonValue value) {
    const auto coordinate = value.integer();
    if (coordinate < 0) throw std::invalid_argument("native order must be a nonnegative integer");
    return coordinate;
}

NativeAnchor anchor(JsonValue source, const std::vector<NativeSpan> & spans) {
    NativeAnchor result{ index(source.at("span"), spans.size(), "span"), order(source.at("order")) };
    const auto & span = spans[result.span];
    if (result.order < span.begin || result.order > span.end) throw std::invalid_argument("native anchor lies outside its declared span");
    return result;
}

} // namespace

NativeObservation read_native_observation(JsonValue source) {
    NativeObservation result;
    const auto environment = source.at("environment");
    if (!environment.is_object()) throw std::invalid_argument("observation environment must be an object");
    result.environment = std::make_shared<const CanonicalJson>(CanonicalJson{ environment.materialize().dump() });

    for (const auto & resource : source.at("resources").array()) {
        NativeResource observed{ read_resource(resource.materialize({"payload"})), resource.at("observed").boolean(), {} };
        for (const auto & interval : resource.at("payload").array()) {
            if (interval.array().size() != 2) throw std::invalid_argument("native payload range requires two coordinates");
            NativeRange range{ order(interval.at(0)), order(interval.at(1)) };
            if (range.begin >= range.end || (!observed.payload.empty() && observed.payload.back().end > range.begin))
                throw std::invalid_argument("native payload ranges must be ordered and non-overlapping");
            observed.payload.push_back(range);
        }
        if (!observed.observed && !observed.payload.empty()) throw std::invalid_argument("unobserved resource contains claimed payload");
        result.resources.push_back(std::move(observed));
    }

    for (const auto & scope : source.at("scopes").array()) {
        auto info = read_scope_info(scope.materialize({"ports", "kv_accesses", "slot_accesses", "communication"}));
        const auto identity = result.scopes.size();
        if ((identity == 0 && info.parent) || (identity != 0 && (!info.parent || *info.parent >= identity)))
            throw std::invalid_argument("observation scopes require one root and parents before children");
        result.scopes.push_back({ std::move(info), {} });
        if (scope.contains("communication")) result.scopes.back().communication = read_communication_group(scope.at("communication").materialize());
    }
    if (result.scopes.empty()) throw std::invalid_argument("observation requires a window root scope");

    for (const auto & span : source.at("spans").array()) {
        NativeSpan region{ index(span.at("scope"), result.scopes.size(), "scope"),
                           index(span.at("resource"), result.resources.size(), "resource"),
                           order(span.at("begin")),
                           order(span.at("end")),
                           work_kind(span.at("kind").text()),
                           span.contains("protocol_operand"), span.contains("copy") ? read_tensor_copy(span.materialize()) : nullptr };
        if (region.copy && region.copy->bytes(result.scopes[region.scope].info.parameters) != order(span.at("operand_bytes")))
            throw std::invalid_argument("declared copy operand geometry differs from the measured native transfer size");
        if (region.begin > region.end || (region.begin == region.end && region.kind != WorkKind::Boundary && region.kind != WorkKind::Wait))
            throw std::invalid_argument("native work span must have distinct entry and return boundaries");
        if (region.supplied_operand && (!result.scopes[region.scope].communication ||
            (region.kind != WorkKind::Collective && region.kind != WorkKind::Communication)))
            throw std::invalid_argument("a supplied peer operand requires a declared communication service");
        result.spans.push_back(region);
    }

    std::size_t identity = 0;
    for (const auto & scope : source.at("scopes").array()) {
        for (const auto & access : scope.at("kv_accesses").array())
            result.scopes[identity].kv_accesses.push_back(
                { read_kv_access(access.materialize()), anchor(access.at("start"), result.spans), anchor(access.at("finish"), result.spans) });
        for (const auto & access : scope.at("slot_accesses").array())
            result.scopes[identity].slot_accesses.push_back(
                { read_slot_access(access.materialize()), anchor(access.at("start"), result.spans), anchor(access.at("finish"), result.spans) });
        for (const auto & port : scope.at("ports").array()) {
            NativePort observed{ std::string(port.at("name").text()),          direction_kind(port.at("direction").text()),
                                 port_use(port.at("use").text()), relation_kind(port.at("relation").text()),
                                 anchor(port.at("at"), result.spans),         std::nullopt };
            if (observed.name.empty()) throw std::invalid_argument("scope port name must not be empty");
            if (port.contains("tensor") && !port.at("tensor").is_null())
                observed.tensor = read_tensor_observation(port.at("tensor").materialize(), result.scopes[identity].info);
            if (port.contains("wait")) {
                const auto & wait = port.at("wait");
                observed.wait =
                    StreamWait<NativeAnchor>{ index(wait.at("resource"), result.resources.size(), "wait stream"), anchor(wait.at("begin"), result.spans) };
            }
            if (port.contains("rendezvous")) observed.rendezvous = anchor(port.at("rendezvous"), result.spans);
            if (observed.use == PortUse::Signal) observed.signal = port.at("signal").text();
            result.scopes[identity].ports.push_back(std::move(observed));
        }
        ++identity;
    }

    for (const auto & dependency : source.at("dependencies").array())
        result.dependencies.push_back({ anchor(dependency.at("source"), result.spans),
                                        anchor(dependency.at("target"), result.spans),
                                        relation_kind(dependency.at("kind").text()) });
    if (source.contains("measurements")) {
        const auto & measured = source.at("measurements");
        const auto & window = measured.at("window_ns");
        if (window.array().size() != 2) throw std::invalid_argument("native measurement window requires two nanosecond boundaries");
        NativeMeasurements clocks{ std::string(measured.at("clock").text()), order(window.at(0)), order(window.at(1)), {} };
        if (clocks.clock.empty() || clocks.window_begin_ns > clocks.window_end_ns) throw std::invalid_argument("invalid native measurement clock or window");
        clocks.coordinates.resize(result.resources.size());
        for (const auto & point : measured.at("coordinates").array()) {
            const auto resource = index(point.at("resource"), result.resources.size(), "measurement resource");
            const auto time = point.at("time_ns").is_null() ? std::nullopt : std::optional(order(point.at("time_ns")));
            clocks.coordinates[resource].push_back({ order(point.at("order")), time });
        }
        for (auto & points : clocks.coordinates) {
            std::ranges::sort(points, {}, &NativeMeasurements::Coordinate::order);
            if (std::ranges::adjacent_find(points, {}, &NativeMeasurements::Coordinate::order) != points.end())
                throw std::invalid_argument("native coordinate has competing time measurements");
        }
        result.measurements = std::move(clocks);
    }
    return result;
}

} // namespace prologue
