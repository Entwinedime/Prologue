#include "core/contracts/checked_duration.hpp"

#include "core/graph/types.hpp"

#include "core/contracts/serving.hpp"

#include <algorithm>
#include <array>
#include <set>
#include <utility>

namespace prologue {

Result<std::size_t> qualify_row_slice(std::size_t ordinal, const StructuredValue & work,
    const StructuredValue & caller, const StructuredValue & owner, const StructuredValue & slices,
    RowSlicePort packed, RowSlicePort source, RowSlicePort destination) {
    const auto members = admitted_members(work);
    if (!members) return std::unexpected(members.error());
    const auto local = admitted_members(caller);
    if (!local) return std::unexpected(local.error());
    if (members->size() != 1 || ordinal >= local->size() || members->front() != (*local)[ordinal])
        return invalid_value("row call member differs from its immediate caller");
    const auto all = admitted_members(owner);
    if (!all) return std::unexpected(all.error());
    const auto * identity = members->front().find("id");
    if (!identity) return invalid_value("row call has no admitted packing member");
    const auto member = std::ranges::find_if(*all, [&](const auto & value) {
        const auto * id = value.find("id");
        return id && *id == *identity;
    });
    if (member == all->end()) return invalid_value("row call has no admitted packing member");
    const auto position = static_cast<std::size_t>(member - all->begin());
    if (position >= slices.size()) return invalid_value("row call has no packed output position");
    const auto & slice = slices.at(position);
    const auto & target = slice.at("target");
    const auto length = target[1].get<std::int64_t>() - target[0].get<std::int64_t>();
    if (packed.use != PortUse::Data || destination.use != PortUse::Data || *identity != slice.at("request")
        || source.shape.size() != 1 || source.shape.front() != length
        || destination.shape.size() != 1 || destination.shape.front() != length || destination.dtype != packed.dtype)
        return invalid_value("row call does not own the declared member and destination slice");
    return position;
}

namespace {

constexpr std::array<std::string_view, 3> resource_names{ "thread", "stream", "service" };
constexpr std::array<std::string_view, 7> work_names{ "host", "device", "transfer", "communication", "collective", "wait", "boundary" };
constexpr std::array<std::string_view, 8> relation_names{ "order", "submission", "data", "signal", "control", "state", "communication", "observation" };
constexpr std::array<std::string_view, 2> direction_names{ "input", "output" };
constexpr std::array<std::string_view, 4> port_use_names{ "control", "data", "metadata", "signal" };

template <class Kind, std::size_t Size> Result<Kind> read_kind(std::string_view name, const std::array<std::string_view, Size> & names) {
    const auto found = std::ranges::find(names, name);
    if (found == names.end()) return invalid_value("unknown graph kind: " + std::string(name));
    return static_cast<Kind>(found - names.begin());
}

Result<std::vector<std::int64_t>> communicating_peers(const CommunicationGroup & group, const PeerRows & rows) {
    if (rows.send.size() != group.members.size() || rows.receive.size() != group.members.size())
        return invalid_value("peer rows must cover the declared communication group");

    std::vector<std::int64_t> result;
    for (std::size_t peer = 0; peer < group.members.size(); ++peer) {
        const auto sent = rows.send[peer], received = rows.receive[peer];
        if (sent < 0 || received < 0) return invalid_value("peer rows must be nonnegative");
        if (group.members[peer] == group.rank || sent || received) result.push_back(group.members[peer]);
    }
    return result;
}

} // namespace

Result<ResourceKind> resource_kind(std::string_view name) { return read_kind<ResourceKind>(name, resource_names); }
std::string_view resource_name(ResourceKind kind) { return resource_names.at(static_cast<std::size_t>(kind)); }
Result<WorkKind> work_kind(std::string_view name) { return read_kind<WorkKind>(name, work_names); }
std::string_view work_name(WorkKind kind) { return work_names.at(static_cast<std::size_t>(kind)); }
Result<Relation> relation_kind(std::string_view name) { return read_kind<Relation>(name, relation_names); }
std::string_view relation_name(Relation kind) { return relation_names.at(static_cast<std::size_t>(kind)); }
Result<Direction> direction_kind(std::string_view name) { return read_kind<Direction>(name, direction_names); }
std::string_view direction_name(Direction direction) { return direction_names.at(static_cast<std::size_t>(direction)); }
Result<PortUse> port_use(std::string_view name) { return read_kind<PortUse>(name, port_use_names); }
std::string_view port_use_name(PortUse use) { return port_use_names.at(static_cast<std::size_t>(use)); }

Result<ResourceClass> ResourceClass::read(const StructuredValue & source) {
    const JsonCursor cursor(source);
    auto decoded_kind = cursor.read<std::string>("kind").and_then(resource_kind);
    if (!decoded_kind) return std::unexpected(std::move(decoded_kind.error()));
    auto decoded_role = cursor.read<std::string>("role");
    if (!decoded_role) return std::unexpected(std::move(decoded_role.error()));
    auto decoded_serial = cursor.read<bool>("serial");
    if (!decoded_serial) return std::unexpected(std::move(decoded_serial.error()));
    return ResourceClass{*std::move(decoded_kind), *std::move(decoded_role), *std::move(decoded_serial)};
}

StructuredValue ResourceClass::document() const {
    return {{"kind", resource_name(kind)}, {"role", role}, {"serial", serial}};
}

Result<Resource> Resource::read(const StructuredValue & source) {
    const JsonCursor cursor(source);
    auto result = [&]() -> Result<Resource> {
        auto decoded_source = ResourceClass::read(source);
        if (!decoded_source) return std::unexpected(std::move(decoded_source.error()));
        auto decoded_rank = cursor.read<std::int64_t>("rank");
        if (!decoded_rank) return std::unexpected(std::move(decoded_rank.error()));
        auto decoded_identity = cursor.read<std::string>("identity");
        if (!decoded_identity) return std::unexpected(std::move(decoded_identity.error()));
        return Resource{*std::move(decoded_source), *std::move(decoded_rank), *std::move(decoded_identity)};
    }();
    if (!result) return result;
    if (result->rank < 0 || result->role.empty() || result->identity.empty()) return invalid_value("invalid graph resource identity");
    if (result->kind != ResourceKind::Service && !result->serial) return invalid_value("threads and streams require serial order");
    const auto field = cursor.optional_field("binding");
    if (!field) return std::unexpected(field.error());
    if (*field) {
        auto binding = (*field)->read<std::string>();
        if (!binding) return std::unexpected(std::move(binding.error()));
        if (binding->empty()) return invalid_value("empty logical resource binding", "/binding");
        result->binding = *std::move(binding);
    }
    return result;
}

StructuredValue Resource::document() const {
    auto result = ResourceClass::document();
    result["rank"] = rank;
    result["identity"] = identity;
    if (binding) result["binding"] = *binding;
    return result;
}

Result<TensorRule> TensorRule::read(const StructuredValue & source) {
    const JsonCursor cursor(source);
    auto dtype = cursor.read<std::string>("dtype");
    if (!dtype) return std::unexpected(std::move(dtype.error()));
    const auto shape = cursor.field("shape").and_then([](const JsonCursor & field) { return field.as<StructuredValue::Array>(); });
    if (!shape) return std::unexpected(shape.error());
    TensorRule result{*std::move(dtype), {}};
    for (const auto & dimension : **shape) {
        auto expression = Expression::parse(dimension);
        if (!expression) return std::unexpected(std::move(expression.error()));
        result.shape.push_back(*std::move(expression));
    }
    if (result.dtype.empty()) return invalid_value("tensor geometry requires a dtype", "/dtype");
    if (const auto * packing = source.find("packing")) {
        auto rule = RowPacking::read(*packing);
        if (!rule) return std::unexpected(std::move(rule.error()));
        result.packing = std::make_shared<const RowPacking>(*std::move(rule));
    }
    return result;
}

StructuredValue TensorRule::document(const std::map<std::string, Expression> & arguments) const {
    auto dimensions = StructuredValue::array();
    for (const auto & expression : shape) dimensions.push_back(expression.document(arguments));
    StructuredValue result{{ "dtype", dtype }, { "shape", std::move(dimensions) }};
    if (packing) result["packing"] = packing->document(arguments);
    return result;
}

Result<TensorLayout> TensorRule::evaluate(const Parameters & parameters) const {
    TensorLayout result{ dtype, {} };
    for (const auto & expression : shape) {
        const auto dimension = expression.evaluate_checked(parameters);
        if (!dimension) return std::unexpected(dimension.error());
        if (*dimension < 0)
            return std::unexpected(Diagnostic{ErrorCode::invalid_value, "", "tensor rule produces a negative dimension"});
        result.shape.push_back(*dimension);
    }
    return result;
}

Result<std::shared_ptr<const TensorCopy>> TensorCopy::read(const StructuredValue & work) {
    const auto found = work.find("copy");
    if (!found) return std::shared_ptr<const TensorCopy>{};
    const JsonCursor cursor(*found, "/copy");
    if (auto known = cursor.require_fields({"operand", "tensor", "element_bytes", "caller", "implementation", "direction"}); !known)
        return std::unexpected(known.error());
    auto result = [&]() -> Result<TensorCopy> {
        auto decoded_operand = cursor.read<std::string>("operand");
        if (!decoded_operand) return std::unexpected(std::move(decoded_operand.error()));
        auto decoded_tensor = cursor.field("tensor").and_then(
            [](const JsonCursor & field) { return TensorRule::read(field.value()); });
        if (!decoded_tensor) return std::unexpected(std::move(decoded_tensor.error()));
        auto decoded_element_bytes = cursor.read<std::int64_t>("element_bytes");
        if (!decoded_element_bytes) return std::unexpected(std::move(decoded_element_bytes.error()));
        auto decoded_caller = cursor.read<std::string>("caller");
        if (!decoded_caller) return std::unexpected(std::move(decoded_caller.error()));
        auto decoded_implementation = cursor.read<std::string>("implementation");
        if (!decoded_implementation) return std::unexpected(std::move(decoded_implementation.error()));
        auto decoded_direction = cursor.read<std::string>("direction");
        if (!decoded_direction) return std::unexpected(std::move(decoded_direction.error()));
        return TensorCopy{*std::move(decoded_operand), *std::move(decoded_tensor), *std::move(decoded_element_bytes),
            *std::move(decoded_caller), *std::move(decoded_implementation), *std::move(decoded_direction)};
    }();
    if (!result) return std::unexpected(std::move(result.error()));
    const auto * kind = work.find("kind");
    if (!kind || *kind != "transfer" || result->operand.empty() || result->element_bytes <= 0 || result->caller.empty()
        || result->implementation.empty() || result->direction.empty())
        return invalid_value("a tensor copy requires a transfer interval, operand, element width and native service", "/copy");
    return std::make_shared<const TensorCopy>(*std::move(result));
}

StructuredValue TensorCopy::document() const {
    return {{ "operand", operand }, { "tensor", tensor.document() }, { "element_bytes", element_bytes },
            { "caller", caller }, { "implementation", implementation }, { "direction", direction }};
}

Result<std::int64_t> TensorCopy::bytes(const Parameters & parameters) const {
    auto size = element_bytes;
    const auto layout = tensor.evaluate(parameters);
    if (!layout) return std::unexpected(layout.error());
    for (const auto extent : layout->shape) {
        const auto product = checked_mul(size, extent, "/copy/operand_bytes");
        if (!product) return std::unexpected(product.error());
        size = *product;
    }
    return size;
}

Result<TensorObservation> TensorObservation::read(const StructuredValue & source, const ScopeInfo & scope) {
    const JsonCursor cursor(source);
    auto result = [&]() -> Result<TensorObservation> {
        auto decoded_value = cursor.read<std::string>("value");
        if (!decoded_value) return std::unexpected(std::move(decoded_value.error()));
        auto decoded_storage = cursor.read<std::string>("storage");
        if (!decoded_storage) return std::unexpected(std::move(decoded_storage.error()));
        auto decoded_version = cursor.read<std::int64_t>("version");
        if (!decoded_version) return std::unexpected(std::move(decoded_version.error()));
        auto decoded_dtype = cursor.read<std::string>("dtype");
        if (!decoded_dtype) return std::unexpected(std::move(decoded_dtype.error()));
        auto decoded_shape = cursor.read<std::vector<std::int64_t>>("shape");
        if (!decoded_shape) return std::unexpected(std::move(decoded_shape.error()));
        return TensorObservation{*std::move(decoded_value), *std::move(decoded_storage), *std::move(decoded_version),
            *std::move(decoded_dtype), *std::move(decoded_shape), std::nullopt};
    }();
    if (!result) return result;
    if (result->value.empty() || result->storage.empty() || result->dtype.empty() || result->version < 0
        || std::ranges::any_of(result->shape, [](auto size) { return size < 0; }))
        return invalid_value("invalid observed tensor boundary");

    if (const auto * rules = source.find("shape_rule"); rules && !rules->is_null()) {
        if (!rules->is_array() || rules->size() != result->shape.size()) return invalid_value("shape rule rank differs from observation");
        result->shape_rule.emplace();
        for (const auto & rule : rules->elements()) {
            auto expression = Expression::parse(rule);
            if (!expression) return std::unexpected(std::move(expression.error()));
            result->shape_rule->push_back(*std::move(expression));
        }
    }
    for (const auto & [name, binding] : {std::pair{"writer", &result->writer}, std::pair{"allocation", &result->allocation}}) {
        const auto field = cursor.field(name);
        if (!field) return std::unexpected(field.error());
        if (!field->value().is_null()) {
            auto value = field->read<std::size_t>();
            if (!value) return std::unexpected(std::move(value.error()));
            *binding = *value;
        }
    }
    auto buffer = cursor.read<std::string>("buffer");
    if (!buffer) return std::unexpected(std::move(buffer.error()));
    result->buffer = *std::move(buffer);
    if (const auto * found = source.find("packing")) {
        auto rule = RowPacking::read(*found);
        if (!rule) return std::unexpected(std::move(rule.error()));
        if (auto bound = result->bind_rows(std::make_shared<const RowPacking>(*std::move(rule)), scope); !bound)
            return std::unexpected(std::move(bound.error()));
        const auto * slices = found->find("slices");
        if (!slices || result->packing->slices != *slices) return invalid_value("declared row packing differs from observed writes");
    }
    return result;
}

Result<void> TensorObservation::bind_rows(const std::shared_ptr<const RowPacking> & rule, const ScopeInfo & scope) {
    auto slices = rule->bind(*scope.work, scope.parameters, shape);
    if (!slices) return std::unexpected(std::move(slices.error()));
    packing = std::make_shared<const PackedRows>(rule, *std::move(slices));
    return {};
}

StructuredValue TensorObservation::document() const {
    StructuredValue result{
        {      "value",                                                              value },
        {    "storage",                                                            storage },
        {    "version",                                                            version },
        {      "dtype",                                                              dtype },
        {      "shape",                                                              shape },
        {     "writer",         writer ? StructuredValue(wire_ordinal(*writer)) : StructuredValue(nullptr) },
        { "allocation", allocation ? StructuredValue(wire_ordinal(*allocation)) : StructuredValue(nullptr) },
        {     "buffer", buffer }
    };
    if (shape_rule) {
        result["shape_rule"] = StructuredValue::array();
        for (const auto & rule : *shape_rule) result["shape_rule"].push_back(rule.document());
    }
    if (packing) {
        result["packing"] = packing->rule->document();
        result["packing"]["slices"] = packing->slices;
    }
    return result;
}

Result<ScopeInfo> ScopeInfo::read(StructuredValue source) {
    const JsonCursor cursor(source);
    ScopeInfo result;
    const auto parent = cursor.field("parent");
    if (!parent) return std::unexpected(parent.error());
    if (!parent->value().is_null()) {
        auto ordinal = parent->read<std::size_t>();
        if (!ordinal) return std::unexpected(std::move(ordinal.error()));
        result.parent = *ordinal;
    }
    for (const auto & [name, binding] : {std::pair{"role", &result.role}, std::pair{"site", &result.site},
                                         std::pair{"implementation", &result.implementation}}) {
        auto value = cursor.read<std::string>(name);
        if (!value) return std::unexpected(std::move(value.error()));
        *binding = *std::move(value);
    }
    auto parameters = cursor.read<Parameters>("parameters");
    if (!parameters) return std::unexpected(std::move(parameters.error()));
    result.parameters = *std::move(parameters);
    auto constants = cursor.read_or("constants", Parameters{});
    if (!constants) return std::unexpected(std::move(constants.error()));
    result.constants = *std::move(constants);
    const auto work = cursor.field("work");
    if (!work) return std::unexpected(work.error());
    result.work = std::make_shared<const StructuredValue>(std::move(source.at("work")));
    auto bindings = cursor.read_or("bindings", StructuredValue::object());
    if (!bindings) return std::unexpected(std::move(bindings.error()));
    result.bindings = *std::move(bindings);
    if (result.role.empty() || !result.work->is_object() || !result.bindings.is_object()) return invalid_value("invalid scope identity or bindings");

    // Fixed implementation facts must agree with the observation.
    for (const auto & [name, value] : result.constants) {
        const auto found = result.parameters.find(name);
        if (found == result.parameters.end() || found->second != value)
            return invalid_value("scope constant differs from observation: " + name, append_json_pointer("/constants", name));
    }
    if (const auto * arguments = source.find("arguments")) {
        if (!arguments->is_object()) return invalid_value("scope arguments must be an object", "/arguments");
        for (const auto & [name, value] : arguments->members()) {
            auto expression = Expression::parse(value);
            if (!expression) return std::unexpected(std::move(expression.error()));
            result.arguments.emplace(name, *std::move(expression));
        }
    }
    if (const auto * guards = source.find("guards")) {
        if (!guards->is_array()) return invalid_value("scope guards must be an array", "/guards");
        for (const auto & guard : guards->elements()) {
            auto expression = Expression::parse(guard);
            if (!expression) return std::unexpected(std::move(expression.error()));
            result.guards.push_back(*std::move(expression));
        }
    }
    if (const auto * slots = source.find("state_slots")) {
        if (!slots->is_array()) return invalid_value("scope state slots must be an array", "/state_slots");
        for (const auto & slot : slots->elements()) {
            auto parsed = StateSlot::read(slot);
            if (!parsed) return std::unexpected(std::move(parsed.error()));
            result.state_slots.push_back(*std::move(parsed));
        }
    }
    if (const auto * row = source.find("row_call")) {
        auto parsed = RowCall::read(*row);
        if (!parsed) return std::unexpected(std::move(parsed.error()));
        result.row_call = std::make_shared<const RowCall>(*std::move(parsed));
    }
    return result;
}

StructuredValue ScopeInfo::document() const {
    StructuredValue arguments_json = StructuredValue::object();
    for (const auto & [name, expression] : arguments) arguments_json[name] = expression.document();
    auto conditions = StructuredValue::array();
    for (const auto & guard : guards) conditions.push_back(guard.document());
    StructuredValue result{
        {         "parent", parent ? StructuredValue(wire_ordinal(*parent)) : StructuredValue(nullptr) },
        {           "role",                                                       role },
        {           "site",                                                       site },
        { "implementation",                                             implementation },
        {     "parameters",                                                 parameters },
        {      "constants",                                                  constants },
        {      "arguments",                                  std::move(arguments_json) },
        {           "work",                                                      *work },
        {       "bindings",                                                   bindings },
        {         "guards",                                      std::move(conditions) }
    };
    if (!state_slots.empty()) {
        auto slots = StructuredValue::array();
        for (const auto & slot : state_slots) slots.push_back(slot.document());
        result["state_slots"] = std::move(slots);
    }
    if (row_call) result["row_call"] = row_call->document();
    return result;
}

Result<PeerRows> PeerRows::read(const StructuredValue & source) {
    const JsonCursor cursor(source);
    if (auto known = cursor.require_fields({"send", "receive"}); !known) return std::unexpected(known.error());
    auto decoded_send = cursor.read<std::vector<std::int64_t>>("send");
    if (!decoded_send) return std::unexpected(std::move(decoded_send.error()));
    auto decoded_receive = cursor.read<std::vector<std::int64_t>>("receive");
    if (!decoded_receive) return std::unexpected(std::move(decoded_receive.error()));
    return PeerRows{*std::move(decoded_send), *std::move(decoded_receive)};
}

StructuredValue PeerRows::document() const {
    return {{ "send", send }, { "receive", receive }};
}

Result<CommunicationGroup> CommunicationGroup::read(const StructuredValue & source) {
    const JsonCursor cursor(source, "/communication");
    if (auto known = cursor.require_fields({"channel", "operation", "members", "required", "rank", "order",
                                            "agreements", "ordered_service", "peer_rows"}); !known)
        return std::unexpected(known.error());
    for (const auto name : {"channel", "operation", "members", "required", "rank", "order"}) {
        const auto * field = source.find(name);
        if (!field || field->is_null()) return invalid_value("missing communication field", append_json_pointer("/communication", name));
    }
    auto result = [&]() -> Result<CommunicationGroup> {
        auto decoded_channel = cursor.read<std::string>("channel");
        if (!decoded_channel) return std::unexpected(std::move(decoded_channel.error()));
        auto decoded_operation = cursor.read<std::string>("operation");
        if (!decoded_operation) return std::unexpected(std::move(decoded_operation.error()));
        auto decoded_members = cursor.read<std::vector<std::int64_t>>("members");
        if (!decoded_members) return std::unexpected(std::move(decoded_members.error()));
        auto decoded_required = cursor.read<std::vector<std::int64_t>>("required");
        if (!decoded_required) return std::unexpected(std::move(decoded_required.error()));
        auto decoded_rank = cursor.read<std::int64_t>("rank");
        if (!decoded_rank) return std::unexpected(std::move(decoded_rank.error()));
        auto decoded_order = cursor.read<std::size_t>("order");
        if (!decoded_order) return std::unexpected(std::move(decoded_order.error()));
        return CommunicationGroup{*std::move(decoded_channel), *std::move(decoded_operation), *std::move(decoded_members),
            *std::move(decoded_required), *std::move(decoded_rank), *std::move(decoded_order)};
    }();
    if (!result) return result;
    if (const auto * fields = source.find("agreements")) {
        if (!fields->is_array()) return invalid_value("expected an array", "/communication/agreements");
        for (std::size_t index = 0; index < fields->size(); ++index) {
            const JsonCursor agreement(fields->at(index), "/communication/agreements/" + std::to_string(index));
            if (auto known = agreement.require_fields({"port", "direction", "shape"}); !known)
                return std::unexpected(known.error());
            auto parsed = [&]() -> Result<PayloadAgreement> {
                auto decoded_port = agreement.read<std::string>("port");
                if (!decoded_port) return std::unexpected(std::move(decoded_port.error()));
                auto decoded_direction = agreement.read<std::string>("direction").and_then(direction_kind);
                if (!decoded_direction) return std::unexpected(std::move(decoded_direction.error()));
                auto decoded_shape = agreement.read<bool>("shape");
                if (!decoded_shape) return std::unexpected(std::move(decoded_shape.error()));
                return PayloadAgreement{*std::move(decoded_port), *std::move(decoded_direction), *std::move(decoded_shape)};
            }();
            if (!parsed) return std::unexpected(std::move(parsed.error()));
            result->agreements.push_back(*std::move(parsed));
        }
    }
    auto ordered = cursor.read_or("ordered_service", false);
    if (!ordered) return std::unexpected(std::move(ordered.error()));
    result->ordered_service = *ordered;
    if (const auto * rows = source.find("peer_rows")) {
        if (!rows->is_object()) return invalid_value("expected an object", "/communication/peer_rows");
        auto peers = PeerRows::read(*rows);
        if (!peers) return std::unexpected(std::move(peers.error()));
        result->peer_rows = *std::move(peers);
    }
    if (auto valid = result->validate(); !valid) return std::unexpected(std::move(valid.error()));
    return result;
}

StructuredValue PayloadAgreement::document() const {
    return {{"port", port}, {"direction", direction_name(direction)}, {"shape", shape}};
}

StructuredValue CommunicationGroup::document(bool include_peer_rows) const {
    StructuredValue result{
        {   "channel",   channel },
        { "operation", operation },
        {   "members",   members },
        {  "required",  required },
        {      "rank",      rank },
        {     "order",     wire_ordinal(order) }
    };
    if (!agreements.empty()) {
        result["agreements"] = StructuredValue::array();
        for (const auto & field : agreements)
            result["agreements"].push_back(field.document());
    }
    if (ordered_service) result["ordered_service"] = true;
    if (include_peer_rows && peer_rows) result["peer_rows"] = peer_rows->document();
    return result;
}

Result<void> CommunicationGroup::bind_rows(PeerRows rows) {
    auto peers = communicating_peers(*this, rows);
    if (!peers) return std::unexpected(std::move(peers.error()));
    required = *std::move(peers);
    peer_rows = std::move(rows);
    return {};
}

Result<void> CommunicationGroup::validate() const {
    const std::set<std::int64_t> participants(members.begin(), members.end());
    const std::set<std::int64_t> dependencies(required.begin(), required.end());
    if (channel.empty() || operation.empty() || participants.empty() || participants.size() != members.size() || *participants.begin() < 0
        || !participants.contains(rank) || dependencies.size() != required.size() || !std::ranges::includes(participants, dependencies))
        return invalid_value("invalid communication participant contract");
    if (peer_rows) {
        const auto peers = communicating_peers(*this, *peer_rows);
        if (!peers) return std::unexpected(peers.error());
        if (required != *peers) return invalid_value("communication prerequisites differ from the declared peer rows");
    }
    if (ordered_service && operation != "transfer")
        return invalid_value("ordered peer service requires a transfer");
    std::set<std::pair<Direction, std::string>> fields;
    for (const auto & field : agreements) {
        if (field.port.empty() || !fields.emplace(field.direction, field.port).second)
            return invalid_value("communication payload agreement requires distinct named ports");
    }
    return {};
}

} // namespace prologue
