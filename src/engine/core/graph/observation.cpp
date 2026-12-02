#include "core/graph/observation.hpp"

#include "core/graph/wire_ids.hpp"

#include <algorithm>
#include <string>
#include <string_view>
#include <utility>

namespace prologue {
namespace {

Result<NativeOrder> order(const JsonCursor & coordinate) {
    const auto value = coordinate.read<NativeOrder>();
    if (!value) return value;
    if (*value < 0) return invalid_value("native order must be a nonnegative integer", coordinate.pointer());
    return value;
}

Result<NativeAnchor> anchor(const JsonCursor & source, const WireIds & span_ids, const std::vector<NativeSpan> & spans) {
    if (auto known = source.require_fields({"span", "order"}); !known) return std::unexpected(known.error());
    auto result = [&]() -> Result<NativeAnchor> {
        auto decoded_span = span_ids.resolve(source, "span");
        if (!decoded_span) return std::unexpected(std::move(decoded_span.error()));
        auto decoded_order = source.field("order").and_then(order);
        if (!decoded_order) return std::unexpected(std::move(decoded_order.error()));
        return NativeAnchor{*std::move(decoded_span), *std::move(decoded_order)};
    }();
    if (!result) return result;
    const auto & span = spans[result->span];
    if (result->order < span.begin || result->order > span.end)
        return invalid_value("native anchor lies outside its declared span", source.pointer());
    return result;
}

template<class NativeAccess>
Result<void> read_accesses(const JsonCursor & scope, std::string_view name, const WireIds & span_ids,
                           const std::vector<NativeSpan> & spans, std::vector<NativeAccess> & result) {
    using Access = decltype(std::declval<NativeAccess>().value);
    const auto rows = scope.as<StructuredValue::Array>(name);
    if (!rows) return std::unexpected(rows.error());
    const auto endpoint = [&](const JsonCursor & field) { return anchor(field, span_ids, spans); };
    const auto pointer = append_json_pointer(scope.pointer(), name);
    for (std::size_t index = 0; index < (**rows).size(); ++index) {
        const auto & value = (**rows)[index];
        const JsonCursor row(value, append_json_pointer(pointer, std::to_string(index)));
        auto parsed = [&]() -> Result<NativeAccess> {
            auto decoded_value = Access::read(row);
            if (!decoded_value) return std::unexpected(std::move(decoded_value.error()));
            auto decoded_start = row.field("start").and_then(endpoint);
            if (!decoded_start) return std::unexpected(std::move(decoded_start.error()));
            auto decoded_finish = row.field("finish").and_then(endpoint);
            if (!decoded_finish) return std::unexpected(std::move(decoded_finish.error()));
            return NativeAccess{*std::move(decoded_value), *std::move(decoded_start), *std::move(decoded_finish)};
        }();
        if (!parsed) return std::unexpected(std::move(parsed.error()));
        result.push_back(*std::move(parsed));
    }
    return {};
}

} // namespace

Result<std::optional<std::int64_t>> NativeMeasurements::time(std::size_t resource, NativeOrder order) const {
    if (resource >= coordinates.size()) return invalid_value("native resource has no time observations");
    const auto & points = coordinates[resource];
    const auto point = std::ranges::lower_bound(points, order, {}, &Coordinate::order);
    if (point == points.end() || point->order != order)
        return invalid_value("native coordinate is missing a time observation");
    return point->time;
}

bool NativeResource::has_payload(NativeOrder begin, NativeOrder end) const {
    const auto found = std::ranges::upper_bound(payload, begin, {}, &NativeRange::end);
    return found != payload.end() && found->begin < end;
}

static Result<std::string> canonical_work_point(const StructuredValue & source) {
    constexpr std::string_view pointer = "/spans/work_point";
    if (!source.is_object()) return invalid_value("expected an object", std::string(pointer));
    if (auto checked = require_fields(source.members(), {"operation", "dtype", "shape", "attributes"}, pointer); !checked)
        return std::unexpected(std::move(checked.error()));
    const JsonCursor cursor(source, std::string(pointer));
    const auto operation = cursor.read<std::string>("operation");
    if (!operation) return std::unexpected(operation.error());
    const auto dtype = cursor.read<std::string>("dtype");
    if (!dtype) return std::unexpected(dtype.error());
    const auto shape = cursor.read<std::vector<std::int64_t>>("shape");
    if (!shape) return std::unexpected(shape.error());
    auto attributes = cursor.read_or("attributes", StructuredValue::object());
    if (!attributes) return std::unexpected(std::move(attributes.error()));
    if (operation->empty() || dtype->empty() || !attributes->is_object() ||
        std::ranges::any_of(*shape, [](auto extent) { return extent < 0; }))
        return invalid_value("incomplete or invalid native work point", std::string(pointer));
    return canonical_utf8({{"operation", *operation}, {"dtype", *dtype}, {"shape", *shape},
                           {"attributes", *std::move(attributes)}});
}

Result<NativeObservation> NativeObservation::read(const StructuredValue & source) {
    if (!source.is_object()) return invalid_value("expected an observation object");
    if (auto checked = require_fields(source.members(), {"environment", "resources", "scopes", "spans", "dependencies", "measurements"}, ""); !checked)
        return std::unexpected(std::move(checked.error()));
    const JsonCursor cursor(source);
    const auto resource_ids = cursor.field("resources").and_then(WireIds::read);
    if (!resource_ids) return std::unexpected(resource_ids.error());
    const auto span_ids = cursor.field("spans").and_then(WireIds::read);
    if (!span_ids) return std::unexpected(span_ids.error());
    auto scope_ids = cursor.field("scopes").and_then(WireIds::read);
    if (!scope_ids) return std::unexpected(std::move(scope_ids.error()));
    if (auto ordered = scope_ids->order_scopes(); !ordered) return std::unexpected(std::move(ordered.error()));
    const auto environment = cursor.field("environment");
    if (!environment) return std::unexpected(environment.error());
    NativeObservation result;
    result.environment = environment->value();
    if (!result.environment.is_object()) return invalid_value("observation environment must be an object");

    for (const auto * declaration : resource_ids->rows()) {
        const auto row = resource_ids->row(*declaration);
        if (auto known = row.require_fields({"id", "kind", "role", "serial", "rank", "identity", "binding", "observed", "payload"}); !known) return std::unexpected(known.error());
        auto observed = [&]() -> Result<NativeResource> {
            auto decoded_declaration = Resource::read(*declaration);
            if (!decoded_declaration) return std::unexpected(std::move(decoded_declaration.error()));
            auto decoded_observed = row.read<bool>("observed");
            if (!decoded_observed) return std::unexpected(std::move(decoded_observed.error()));
            return NativeResource{*std::move(decoded_declaration), *std::move(decoded_observed), {}};
        }();
        if (!observed) return std::unexpected(std::move(observed.error()));
        const auto intervals = row.as<StructuredValue::Array>("payload");
        if (!intervals) return std::unexpected(intervals.error());
        for (const auto & interval : **intervals) {
            const JsonCursor range(interval, "/resources/payload");
            if (!interval.is_array() || interval.size() != 2) return invalid_value("native payload range requires two coordinates");
            const auto parsed = [&]() -> Result<NativeRange> {
                auto decoded_order = range.element(0).and_then(order);
                if (!decoded_order) return std::unexpected(std::move(decoded_order.error()));
                auto decoded_order_2 = range.element(1).and_then(order);
                if (!decoded_order_2) return std::unexpected(std::move(decoded_order_2.error()));
                return NativeRange{*std::move(decoded_order), *std::move(decoded_order_2)};
            }();
            if (!parsed) return std::unexpected(parsed.error());
            if (parsed->begin >= parsed->end || (!observed->payload.empty() && observed->payload.back().end > parsed->begin))
                return invalid_value("native payload ranges must be ordered and non-overlapping");
            observed->payload.push_back(*parsed);
        }
        if (!observed->observed && !observed->payload.empty()) return invalid_value("unobserved resource contains claimed payload");
        result.resources.push_back(*std::move(observed));
    }

    for (const auto * declaration : scope_ids->rows()) {
        const auto scope = scope_ids->row(*declaration);
        if (auto known = scope.require_fields({"id", "parent", "role", "site", "implementation", "parameters",
                                             "constants", "arguments", "work", "bindings", "guards", "state_slots",
                                             "row_call", "ports", "kv_accesses", "slot_accesses", "communication"}); !known) return std::unexpected(known.error());
        auto info = ScopeInfo::read(*declaration);
        if (!info) return std::unexpected(std::move(info.error()));
        if (info->parent) {
            const auto parent = scope_ids->resolve(scope, "parent");
            if (!parent) return std::unexpected(parent.error());
            info->parent = *parent;
        }
        for (auto & slot : info->state_slots) {
            const auto owner = scope_ids->resolve(static_cast<std::int64_t>(slot.owner_scope), "/scopes/state_slots/owner_scope");
            if (!owner) return std::unexpected(owner.error());
            slot.owner_scope = *owner;
        }
        result.scopes.push_back({*std::move(info), {}});
        if (const auto * communication = declaration->find("communication")) {
            auto group = CommunicationGroup::read(*communication);
            if (!group) return std::unexpected(std::move(group.error()));
            result.scopes.back().communication = *std::move(group);
        }
    }
    if (result.scopes.empty()) return invalid_value("observation requires a window root scope");

    for (const auto * declaration : span_ids->rows()) {
        const auto span = span_ids->row(*declaration);
        if (auto known = span.require_fields({"id", "scope", "resource", "kind", "begin", "end", "protocol_operand",
                                              "copy", "operand_bytes", "work_point"}); !known) return std::unexpected(known.error());
        auto region = [&]() -> Result<NativeSpan> {
            auto decoded_scope = scope_ids->resolve(span, "scope");
            if (!decoded_scope) return std::unexpected(std::move(decoded_scope.error()));
            auto decoded_resource = resource_ids->resolve(span, "resource");
            if (!decoded_resource) return std::unexpected(std::move(decoded_resource.error()));
            auto decoded_begin = span.field("begin").and_then(order);
            if (!decoded_begin) return std::unexpected(std::move(decoded_begin.error()));
            auto decoded_end = span.field("end").and_then(order);
            if (!decoded_end) return std::unexpected(std::move(decoded_end.error()));
            auto decoded_kind = span.read<std::string>("kind").and_then(work_kind);
            if (!decoded_kind) return std::unexpected(std::move(decoded_kind.error()));
            auto decoded_declaration = TensorCopy::read(*declaration);
            if (!decoded_declaration) return std::unexpected(std::move(decoded_declaration.error()));
            auto decoded_id = span.read<std::int64_t>("id");
            if (!decoded_id) return std::unexpected(std::move(decoded_id.error()));
            return NativeSpan{*std::move(decoded_scope), *std::move(decoded_resource), *std::move(decoded_begin), *std::move(decoded_end),
                *std::move(decoded_kind), declaration->contains("protocol_operand"), *std::move(decoded_declaration), *decoded_id};
        }();
        if (!region) return std::unexpected(std::move(region.error()));
        if (const auto * point = declaration->find("work_point"); point && !point->is_null()) {
            auto canonical = canonical_work_point(*point);
            if (!canonical) return std::unexpected(std::move(canonical.error()));
            region->work_point = *std::move(canonical);
        }
        if (region->copy) {
            const auto bytes = region->copy->bytes(result.scopes[region->scope].info.parameters);
            if (!bytes) return std::unexpected(bytes.error());
            const auto measured = span.field("operand_bytes").and_then(order);
            if (!measured) return std::unexpected(measured.error());
            if (*bytes != *measured)
                return invalid_value("declared copy operand geometry differs from the measured native transfer size");
        }
        if (region->begin > region->end || (region->begin == region->end && region->kind != WorkKind::Boundary && region->kind != WorkKind::Wait))
            return invalid_value("native work span must have distinct entry and return boundaries");
        if (region->supplied_operand && (!result.scopes[region->scope].communication ||
            (region->kind != WorkKind::Collective && region->kind != WorkKind::Communication)))
            return invalid_value("a supplied peer operand requires a declared communication service");
        result.spans.push_back(*std::move(region));
    }

    const auto endpoint = [&](const JsonCursor & field) { return anchor(field, *span_ids, result.spans); };
    std::size_t identity = 0;
    for (const auto * declaration : scope_ids->rows()) {
        const auto scope = scope_ids->row(*declaration);
        auto & destination = result.scopes[identity++];
        if (auto checked = read_accesses(scope, "kv_accesses", *span_ids, result.spans, destination.kv_accesses); !checked)
            return std::unexpected(std::move(checked.error()));
        if (auto checked = read_accesses(scope, "slot_accesses", *span_ids, result.spans, destination.slot_accesses); !checked)
            return std::unexpected(std::move(checked.error()));
        const auto port_rows = scope.field("ports");
        if (!port_rows) return std::unexpected(port_rows.error());
        const auto ports = port_rows->as<StructuredValue::Array>();
        if (!ports) return std::unexpected(ports.error());
        for (std::size_t index = 0; index < (**ports).size(); ++index) {
            const auto port = *port_rows->element(index);
            const auto & value = port.value();
            if (auto known = port.require_fields({"name", "direction", "use", "relation", "at",
                                                 "tensor", "wait", "rendezvous", "signal"}); !known) return std::unexpected(known.error());
            auto observed = [&]() -> Result<NativePort> {
                auto decoded_name = port.read<std::string>("name");
                if (!decoded_name) return std::unexpected(std::move(decoded_name.error()));
                auto decoded_direction = port.read<std::string>("direction").and_then(direction_kind);
                if (!decoded_direction) return std::unexpected(std::move(decoded_direction.error()));
                auto decoded_use = port.read<std::string>("use").and_then(port_use);
                if (!decoded_use) return std::unexpected(std::move(decoded_use.error()));
                auto decoded_relation = port.read<std::string>("relation").and_then(relation_kind);
                if (!decoded_relation) return std::unexpected(std::move(decoded_relation.error()));
                auto decoded_at = port.field("at").and_then(endpoint);
                if (!decoded_at) return std::unexpected(std::move(decoded_at.error()));
                return NativePort{*std::move(decoded_name), *std::move(decoded_direction), *std::move(decoded_use),
                    *std::move(decoded_relation), *std::move(decoded_at), std::nullopt};
            }();
            if (!observed) return std::unexpected(std::move(observed.error()));
            if (observed->name.empty()) return invalid_value("scope port name must not be empty");
            if (const auto * tensor = value.find("tensor"); tensor && !tensor->is_null()) {
                const JsonCursor tensor_row(*tensor, append_json_pointer(port.pointer(), "tensor"));
                if (auto known = tensor_row.require_fields({"value", "storage", "version", "dtype", "shape",
                                                           "shape_rule", "writer", "allocation", "buffer", "packing"}); !known) return std::unexpected(known.error());
                auto parsed = TensorObservation::read(*tensor, destination.info);
                if (!parsed) return std::unexpected(std::move(parsed.error()));
                for (const auto & [name, binding] : {std::pair{"writer", &parsed->writer}, std::pair{"allocation", &parsed->allocation}}) {
                    if (!*binding) continue;
                    const auto owner = scope_ids->resolve(tensor_row, name);
                    if (!owner) return std::unexpected(owner.error());
                    *binding = *owner;
                }
                observed->tensor = *std::move(parsed);
            }
            if (const auto * wait_value = value.find("wait")) {
                const JsonCursor wait(*wait_value, append_json_pointer(port.pointer(), "wait"));
                if (auto known = wait.require_fields({"resource", "begin"}); !known) return std::unexpected(known.error());
                const auto parsed = [&]() -> Result<StreamWait<NativeAnchor>> {
                    auto decoded_resource = resource_ids->resolve(wait, "resource");
                    if (!decoded_resource) return std::unexpected(std::move(decoded_resource.error()));
                    auto decoded_begin = wait.field("begin").and_then(endpoint);
                    if (!decoded_begin) return std::unexpected(std::move(decoded_begin.error()));
                    return StreamWait<NativeAnchor>{*std::move(decoded_resource), *std::move(decoded_begin)};
                }();
                if (!parsed) return std::unexpected(parsed.error());
                observed->wait = *parsed;
            }
            if (value.contains("rendezvous")) {
                const auto parsed = port.field("rendezvous").and_then(endpoint);
                if (!parsed) return std::unexpected(parsed.error());
                observed->rendezvous = *parsed;
            }
            if (observed->use == PortUse::Signal) {
                auto signal = port.read<std::string>("signal");
                if (!signal) return std::unexpected(std::move(signal.error()));
                observed->signal = *std::move(signal);
            }
            destination.ports.push_back(*std::move(observed));
        }
    }

    const auto dependencies = cursor.as<StructuredValue::Array>("dependencies");
    if (!dependencies) return std::unexpected(dependencies.error());
    for (std::size_t index = 0; index < (**dependencies).size(); ++index) {
        const JsonCursor row((**dependencies)[index], "/dependencies/" + std::to_string(index));
        if (auto known = row.require_fields({"source", "target", "kind"}); !known) return std::unexpected(known.error());
        const auto parsed = [&]() -> Result<NativeDependency> {
            auto decoded_source = row.field("source").and_then(endpoint);
            if (!decoded_source) return std::unexpected(std::move(decoded_source.error()));
            auto decoded_target = row.field("target").and_then(endpoint);
            if (!decoded_target) return std::unexpected(std::move(decoded_target.error()));
            auto decoded_kind = row.read<std::string>("kind").and_then(relation_kind);
            if (!decoded_kind) return std::unexpected(std::move(decoded_kind.error()));
            return NativeDependency{*std::move(decoded_source), *std::move(decoded_target), *std::move(decoded_kind)};
        }();
        if (!parsed) return std::unexpected(parsed.error());
        result.dependencies.push_back(*parsed);
    }
    if (const auto * measured = source.find("measurements")) {
        const JsonCursor measurement(*measured, "/measurements");
        if (auto known = measurement.require_fields({"window_ns", "clock", "coordinates"}); !known) return std::unexpected(known.error());
        const auto window = measurement.field("window_ns");
        if (!window) return std::unexpected(window.error());
        if (!window->value().is_array() || window->value().size() != 2)
            return invalid_value("native measurement window requires two nanosecond boundaries");
        auto clocks = [&]() -> Result<NativeMeasurements> {
            auto decoded_clock = measurement.read<std::string>("clock");
            if (!decoded_clock) return std::unexpected(std::move(decoded_clock.error()));
            auto decoded_order = window->element(0).and_then(order);
            if (!decoded_order) return std::unexpected(std::move(decoded_order.error()));
            auto decoded_order_3 = window->element(1).and_then(order);
            if (!decoded_order_3) return std::unexpected(std::move(decoded_order_3.error()));
            return NativeMeasurements{*std::move(decoded_clock), *std::move(decoded_order),
                *std::move(decoded_order_3), {}};
        }();
        if (!clocks) return std::unexpected(std::move(clocks.error()));
        if (clocks->clock.empty() || clocks->window_begin_ns > clocks->window_end_ns)
            return invalid_value("invalid native measurement clock or window");
        clocks->coordinates.resize(result.resources.size());
        const auto points = measurement.as<StructuredValue::Array>("coordinates");
        if (!points) return std::unexpected(points.error());
        for (std::size_t index = 0; index < (**points).size(); ++index) {
            const JsonCursor point((**points)[index], "/measurements/coordinates/" + std::to_string(index));
            if (auto known = point.require_fields({"resource", "order", "time_ns"}); !known) return std::unexpected(known.error());
            const auto resource = resource_ids->resolve(point, "resource");
            if (!resource) return std::unexpected(resource.error());
            const auto time = point.field("time_ns").and_then([](const JsonCursor & field) -> Result<std::optional<NativeOrder>> {
                if (field.value().is_null()) return std::nullopt;
                return order(field).transform([](NativeOrder tick) { return std::optional(tick); });
            });
            if (!time) return std::unexpected(time.error());
            const auto coordinate = point.field("order").and_then(order);
            if (!coordinate) return std::unexpected(coordinate.error());
            clocks->coordinates[*resource].push_back({*coordinate, *time});
        }
        for (auto & coordinates : clocks->coordinates) {
            std::ranges::sort(coordinates, {}, &NativeMeasurements::Coordinate::order);
            if (std::ranges::adjacent_find(coordinates, {}, &NativeMeasurements::Coordinate::order) != coordinates.end())
                return invalid_value("native coordinate has competing time measurements");
        }
        result.measurements = *std::move(clocks);
    }
    return result;
}

} // namespace prologue
