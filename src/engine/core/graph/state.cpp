#include "core/graph/state.hpp"

#include "core/contracts/checked_duration.hpp"

#include "core/contracts/serving.hpp"

#include <set>
#include <utility>

namespace prologue {

Result<StateSlot> StateSlot::read(const StructuredValue & source) {
    if (!source.is_object()) return invalid_value("expected an object", "/state_slots");
    if (auto fields = require_fields(source.members(), {"owner_scope", "state_domain", "slot_name", "permissions"}, "/state_slots"); !fields)
        return std::unexpected(std::move(fields.error()));
    const JsonCursor cursor(source, "/state_slots");
    const auto owner = cursor.read<std::size_t>("owner_scope");
    if (!owner) return std::unexpected(owner.error());
    auto domain = cursor.read<std::string>("state_domain");
    if (!domain) return std::unexpected(std::move(domain.error()));
    auto name = cursor.read<std::string>("slot_name");
    if (!name) return std::unexpected(std::move(name.error()));
    const auto permissions = cursor.read<std::vector<std::string>>("permissions");
    if (!permissions) return std::unexpected(permissions.error());
    StateSlot result{*owner, *std::move(domain), *std::move(name), {}};
    for (const auto & allowed : *permissions) {
        const auto access = state_access(allowed);
        if (!access) return std::unexpected(access.error());
        if (!result.permissions.insert(*access).second)
            return invalid_value("duplicate permission", "/state_slots/permissions");
    }
    if (result.state_domain.empty() || result.slot_name.empty() || result.permissions.empty())
        return invalid_value("state slot needs a domain, name, and permissions", "/state_slots");
    return result;
}

StructuredValue StateSlot::document() const {
    auto result = slot_document();
    result["owner_scope"] = wire_ordinal(owner_scope);
    return result;
}

StructuredValue StateSlot::slot_document() const {
    auto allowed = StructuredValue::array();
    for (const auto permission : permissions) allowed.push_back(state_access_name(permission));
    return {{"state_domain", state_domain}, {"slot_name", slot_name},
            {"permissions", std::move(allowed)}};
}

Result<StateAccess> state_access(std::string_view name) {
    if (name == "read") return StateAccess::Read;
    if (name == "write") return StateAccess::Write;
    return invalid_value("unknown state access: " + std::string(name));
}

std::string_view state_access_name(StateAccess access) { return access == StateAccess::Read ? "read" : "write"; }

Result<TokenRegion> TokenRegion::read(const StructuredValue & source) {
    const JsonCursor cursor(source);
    auto request = cursor.read<std::string>("request");
    if (!request) return std::unexpected(std::move(request.error()));
    auto begin = cursor.read<std::int64_t>("begin");
    if (!begin) return std::unexpected(std::move(begin.error()));
    auto end = cursor.read<std::int64_t>("end");
    if (!end) return std::unexpected(std::move(end.error()));
    if (request->empty() || *begin < 0 || *begin > *end) return invalid_value("invalid request token region");
    return TokenRegion{*std::move(request), *begin, *end};
}

StructuredValue TokenRegion::document() const {
    return {
        { "request", request },
        {   "begin",   begin },
        {     "end",     end }
    };
}

Result<TokenRangeRule> TokenRangeRule::read(const StructuredValue & source) {
    const JsonCursor cursor(source);
    auto begin = cursor.field("begin").and_then([](const JsonCursor & field) { return Expression::parse(field.value()); });
    if (!begin) return std::unexpected(std::move(begin.error()));
    auto end = cursor.field("end").and_then([](const JsonCursor & field) { return Expression::parse(field.value()); });
    if (!end) return std::unexpected(std::move(end.error()));
    TokenRangeRule result{*std::move(begin), *std::move(end)};
    for (const auto * expression : { &result.begin, &result.end }) {
        for (const auto & variable : expression->variables()) {
            if (variable != "context_tokens" && variable != "new_tokens")
                return invalid_value("token range uses an unknown member feature: " + variable);
        }
    }
    return result;
}

StructuredValue TokenRangeRule::document() const {
    return {
        { "begin", begin.document() },
        {   "end",   end.document() }
    };
}

Result<std::vector<TokenRegion>> TokenRangeRule::evaluate(const StructuredValue & work) const {
    const auto rows = JsonCursor(work, "/work").field("members").and_then(
        [](const JsonCursor & field) { return field.as<StructuredValue::Array>(); });
    if (!rows) return std::unexpected(rows.error());
    std::vector<TokenRegion> regions;
    std::set<std::string> requests;
    for (std::size_t ordinal = 0; ordinal < (**rows).size(); ++ordinal) {
        const auto pointer = append_json_pointer("/work/members", std::to_string(ordinal));
        const auto & member = (**rows)[ordinal];
        auto id = JsonCursor(member, pointer).read<std::string>("id");
        if (!id) return std::unexpected(std::move(id.error()));
        const auto parameters = member_parameters(member, pointer);
        if (!parameters) return std::unexpected(parameters.error());
        const auto lower = begin.evaluate_checked(*parameters);
        if (!lower) return std::unexpected(lower.error());
        const auto upper = end.evaluate_checked(*parameters);
        if (!upper) return std::unexpected(upper.error());
        if (id->empty() || !requests.insert(*id).second || *lower < 0 || *upper < *lower)
            return invalid_value("token range produces an invalid request region", pointer);
        regions.push_back({*std::move(id), *lower, *upper});
    }
    return regions;
}

Result<RowPacking> RowPacking::read(const StructuredValue & source) {
    const JsonCursor cursor(source);
    auto table = cursor.read<std::string>("table");
    if (!table) return std::unexpected(std::move(table.error()));
    auto count = cursor.field("member_count").and_then([](const JsonCursor & field) { return Expression::parse(field.value()); });
    if (!count) return std::unexpected(std::move(count.error()));
    auto extent = cursor.field("row_extent").and_then([](const JsonCursor & field) { return Expression::parse(field.value()); });
    if (!extent) return std::unexpected(std::move(extent.error()));
    auto range = cursor.field("range").and_then([](const JsonCursor & field) { return TokenRangeRule::read(field.value()); });
    if (!range) return std::unexpected(std::move(range.error()));
    if (table->empty()) return invalid_value("packed rows require a source table", "/table");
    return RowPacking{*std::move(table), *std::move(count), *std::move(extent), *std::move(range)};
}

StructuredValue RowPacking::document(const std::map<std::string, Expression> & arguments) const {
    return {{ "table", table }, { "member_count", member_count.document(arguments) },
            { "row_extent", row_extent.document(arguments) }, { "range", range.document() }};
}

Result<StructuredValue> RowPacking::bind(const StructuredValue & work, const Parameters & parameters, const std::vector<std::int64_t> & shape) const {
    if (shape.empty() || shape.front() < 0) return invalid_value("packed rows require a leading tensor dimension");
    const auto regions = range.evaluate(work);
    if (!regions) return std::unexpected(regions.error());
    const auto count = member_count.evaluate_checked(parameters);
    if (!count) return std::unexpected(count.error());
    if (!std::cmp_equal(regions->size(), *count))
        return invalid_value("packed row count differs from the number of admitted members");
    const auto width = row_extent.evaluate_checked(parameters);
    if (!width) return std::unexpected(width.error());
    if (*width < 0) return invalid_value("packed source row extent is negative");

    auto slices = StructuredValue::array();
    std::int64_t offset = 0;
    for (const auto & region : *regions) {
        if (region.end > *width)
            return invalid_value("packed source exceeds " + table + " row for " + region.request + ": "
                                        + std::to_string(region.end) + " > " + std::to_string(*width));
        const auto length = region.end - region.begin;
        if (length > shape.front() - offset) return invalid_value("packed rows exceed the output extent");
        slices.push_back({
            { "request", region.request },
            { "source", StructuredValue::array({region.begin, region.end}) },
            { "target", StructuredValue::array({offset, offset + length}) },
        });
        offset += length;
    }
    if (offset != shape.front()) return invalid_value("packed rows do not fill the output extent");
    return slices;
}

Result<RowCall> RowCall::read(const StructuredValue & source) {
    const JsonCursor cursor(source);
    auto member = cursor.read<std::size_t>("member");
    if (!member) return std::unexpected(std::move(member.error()));
    auto parent = cursor.read<std::string>("parent_port");
    if (!parent) return std::unexpected(std::move(parent.error()));
    auto input = cursor.read<std::string>("source_port");
    if (!input) return std::unexpected(std::move(input.error()));
    auto output = cursor.read<std::string>("destination_port");
    if (!output) return std::unexpected(std::move(output.error()));
    auto depth = cursor.read_or("packing_depth", std::size_t{1});
    if (!depth) return std::unexpected(std::move(depth.error()));
    if (*depth == 0 || parent->empty() || input->empty() || output->empty())
        return invalid_value("a row call requires its source, destination and parent output ports");
    return RowCall{*member, *std::move(parent), *std::move(input), *std::move(output), *depth};
}

StructuredValue RowCall::document() const {
    StructuredValue result{{ "member", wire_ordinal(member) }, { "parent_port", parent_port }, { "source_port", source_port },
                           { "destination_port", destination_port }};
    if (packing_depth != 1) result["packing_depth"] = wire_ordinal(packing_depth);
    return result;
}

Result<std::span<const StructuredValue>> admitted_members(const StructuredValue & work) {
    const auto members = work.find("members");
    if (!members) return std::span<const StructuredValue>{};
    const auto * rows = std::get_if<StructuredValue::Array>(&members->value);
    if (!rows) return invalid_value("expected an array of admitted members", "/work/members");
    return std::span<const StructuredValue>(*rows);
}

Result<Parameters> member_parameters(const StructuredValue & member, std::string pointer) {
    const JsonCursor cursor(member, std::move(pointer));
    Parameters parameters;
    for (const auto * feature : {"context_tokens", "new_tokens"}) {
        const auto number = cursor.read<std::int64_t>(feature);
        if (!number) return std::unexpected(number.error());
        if (*number < 0) return invalid_value("member feature must be nonnegative", append_json_pointer(cursor.pointer(), feature));
        parameters.emplace(feature, *number);
    }
    return parameters;
}

Result<KvSlice> KvSlice::read(const StructuredValue & source) {
    const JsonCursor cursor(source);
    auto token_bytes = cursor.read<std::int64_t>("token_bytes");
    if (!token_bytes) return std::unexpected(std::move(token_bytes.error()));
    auto begin = cursor.read<std::int64_t>("begin");
    if (!begin) return std::unexpected(std::move(begin.error()));
    auto end = cursor.read<std::int64_t>("end");
    if (!end) return std::unexpected(std::move(end.error()));
    KvSlice result{*token_bytes, *begin, *end};
    if (auto valid = result.validate(); !valid) return std::unexpected(std::move(valid.error()));
    return result;
}

StructuredValue KvSlice::document() const {
    return {
        { "token_bytes", token_bytes },
        {       "begin",       begin },
        {         "end",         end }
    };
}

Result<void> KvSlice::validate() const {
    if (token_bytes <= 0 || begin < 0 || begin >= end || end > token_bytes)
        return invalid_value("KV slice must be a nonempty byte range within one token");
    return {};
}

Result<std::vector<std::pair<std::int64_t, std::int64_t>>> KvSlice::ranges(std::int64_t token_begin, std::int64_t token_end) const {
    if (token_begin < 0 || token_begin > token_end)
        return invalid_value("KV token range must be nonnegative and ordered");
    if (token_begin == token_end) return std::vector<std::pair<std::int64_t, std::int64_t>>{};

    // Full-token accesses remain one interval; partial slices only need their actual final byte to fit.
    if (begin == 0 && end == token_bytes) {
        const auto last = checked_mul(token_end, token_bytes, "/kv_accesses/token_bytes");
        if (!last) return std::unexpected(last.error());
        return std::vector<std::pair<std::int64_t, std::int64_t>>{{token_begin * token_bytes, *last}};
    }
    const auto offset = checked_mul(token_end - 1, token_bytes, "/kv_accesses/slice/offset");
    if (!offset) return std::unexpected(offset.error());
    const auto last = checked_add(*offset, end, "/kv_accesses/slice/end");
    if (!last) return std::unexpected(last.error());
    std::vector<std::pair<std::int64_t, std::int64_t>> result;
    for (auto token = token_begin; token < token_end; ++token) result.emplace_back(token * token_bytes + begin, token * token_bytes + end);
    return result;
}

Result<KvAccess> KvAccess::read(const StructuredValue & source) {
    return read(JsonCursor(source));
}

Result<KvAccess> KvAccess::read(const JsonCursor & cursor) {
    if (auto known = cursor.require_fields({"space", "pool", "layer", "access", "slice", "regions", "rule", "start", "finish"}); !known)
        return std::unexpected(known.error());
    auto space = cursor.read<std::string>("space");
    if (!space) return std::unexpected(std::move(space.error()));
    auto pool = cursor.read<std::string>("pool");
    if (!pool) return std::unexpected(std::move(pool.error()));
    auto layer = cursor.read<std::int64_t>("layer");
    if (!layer) return std::unexpected(std::move(layer.error()));
    auto access = cursor.read<std::string>("access").and_then(state_access);
    if (!access) return std::unexpected(std::move(access.error()));
    auto slice = cursor.field("slice").and_then([](const JsonCursor & field) { return KvSlice::read(field.value()); });
    if (!slice) return std::unexpected(std::move(slice.error()));
    auto regions = cursor.field("regions").and_then([](const JsonCursor & field) { return field.as<StructuredValue::Array>(); });
    if (!regions) return std::unexpected(std::move(regions.error()));
    auto rule = cursor.optional_field("rule");
    if (!rule) return std::unexpected(std::move(rule.error()));
    if (*space != "kv") return invalid_value("state access is not in the KV address space", "/space");
    if (pool->empty() || *layer < 0) return invalid_value("KV access requires an explicit pool binding and nonnegative layer");
    KvAccess result{*std::move(pool), *layer, *access, *slice, {}, {}};
    std::set<std::string> requests;
    for (const auto & region : **regions) {
        auto value = TokenRegion::read(region);
        if (!value) return std::unexpected(std::move(value.error()));
        if (!requests.insert(value->request).second) return invalid_value("KV access repeats a request region", "/regions");
        result.regions.push_back(*std::move(value));
    }
    if (*rule) {
        auto expression = TokenRangeRule::read((**rule).value());
        if (!expression) return std::unexpected(std::move(expression.error()));
        result.rule = *std::move(expression);
    }
    return result;
}

StructuredValue KvAccess::document() const {
    StructuredValue result{
        {   "space",                      "kv" },
        {    "pool",                      pool },
        {   "layer",                     layer },
        {  "access", state_access_name(access) },
        {   "slice",          slice.document() },
        { "regions",   StructuredValue::array() }
    };
    for (const auto & region : regions) result["regions"].push_back(region.document());
    if (rule) result["rule"] = rule->document();
    return result;
}

Result<SlotAccess> SlotAccess::read(const StructuredValue & source) {
    return read(JsonCursor(source));
}

Result<SlotAccess> SlotAccess::read(const JsonCursor & cursor) {
    if (auto known = cursor.require_fields({"space", "pool", "field", "access", "members", "requests", "publication", "start", "finish"}); !known)
        return std::unexpected(known.error());
    auto space = cursor.read<std::string>("space");
    if (!space) return std::unexpected(std::move(space.error()));
    auto pool = cursor.read<std::string>("pool");
    if (!pool) return std::unexpected(std::move(pool.error()));
    auto name = cursor.read<std::string>("field");
    if (!name) return std::unexpected(std::move(name.error()));
    auto access = cursor.read<std::string>("access").and_then(state_access);
    if (!access) return std::unexpected(std::move(access.error()));
    auto members = cursor.read<std::string>("members");
    if (!members) return std::unexpected(std::move(members.error()));
    auto requests = cursor.read<std::vector<std::string>>("requests");
    if (!requests) return std::unexpected(std::move(requests.error()));
    auto publication = cursor.read_or("publication", std::string{});
    if (!publication) return std::unexpected(std::move(publication.error()));
    if (*space != "slot") return invalid_value("state access is not in the request-slot address space", "/space");
    if (pool->empty() || name->empty() || members->empty()) return invalid_value("slot access requires a pool, field and member binding");
    if (!publication->empty() && *access != StateAccess::Write)
        return invalid_value("only slot writes can declare a replicated publication");
    std::set<std::string> seen;
    for (const auto & request : *requests) {
        if (request.empty() || !seen.insert(request).second) return invalid_value("slot access repeats or omits a request identity");
    }
    return SlotAccess{*std::move(pool), *std::move(name), *access, *std::move(members), *std::move(requests), *std::move(publication)};
}

StructuredValue SlotAccess::document() const {
    StructuredValue result{
        {    "space",                    "slot" },
        {     "pool",                      pool },
        {    "field",                     field },
        {   "access", state_access_name(access) },
        {  "members",                   members },
        { "requests",                  requests }
    };
    if (!publication.empty()) result["publication"] = publication;
    return result;
}

} // namespace prologue
