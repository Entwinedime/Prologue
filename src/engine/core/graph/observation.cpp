#include "core/graph/observation.hpp"

#include "core/graph/wire_ids.hpp"

#include <algorithm>
#include <stdexcept>
#include <string>
#include <string_view>
#include <utility>

namespace prologue {
namespace {

NativeOrder order(const StructuredValue & value) {
    const auto coordinate = value.get<std::int64_t>();
    if (coordinate < 0) throw std::invalid_argument("native order must be a nonnegative integer");
    return coordinate;
}

NativeAnchor anchor(const StructuredValue & source, const WireIds & span_ids, const std::vector<NativeSpan> & spans) {
    NativeAnchor result{ span_ids.at(source.at("span")), order(source.at("order")) };
    const auto & span = spans[result.span];
    if (result.order < span.begin || result.order > span.end) throw std::invalid_argument("native anchor lies outside its declared span");
    return result;
}

} // namespace

std::optional<std::int64_t> NativeMeasurements::time(std::size_t resource, NativeOrder order) const {
    const auto & points = coordinates.at(resource);
    const auto point = std::ranges::lower_bound(points, order, {}, &Coordinate::order);
    if (point == points.end() || point->order != order) throw std::out_of_range("native coordinate is missing a time observation");
    return point->time;
}

bool NativeResource::has_payload(NativeOrder begin, NativeOrder end) const {
    const auto found = std::ranges::upper_bound(payload, begin, {}, &NativeRange::end);
    return found != payload.end() && found->begin < end;
}

static std::string canonical_work_point(const StructuredValue & source) {
    require_fields(source.members(), {"operation", "dtype", "shape", "attributes"}, "/spans/work_point");
    const auto operation = source.at("operation").get<std::string>();
    const auto dtype = source.at("dtype").get<std::string>();
    const auto shape = source.at("shape").get<std::vector<std::int64_t>>();
    auto attributes = source.get_or("attributes", StructuredValue::object());
    if (operation.empty() || dtype.empty() || !attributes.is_object() ||
        std::ranges::any_of(shape, [](auto extent) { return extent < 0; }))
        throw DiagnosticError({ErrorCode::invalid_value, "/spans/work_point", "incomplete or invalid native work point"});
    const auto encoded = canonical_utf8({{"operation", operation}, {"dtype", dtype}, {"shape", shape},
                                         {"attributes", std::move(attributes)}});
    if (!encoded) throw DiagnosticError(encoded.error());
    return *encoded;
}

NativeObservation NativeObservation::read(const StructuredValue & source) {
    require_fields(source.members(), {"environment", "resources", "scopes", "spans", "dependencies", "measurements"}, "");
    NativeObservation result;
    const WireIds resource_ids(source.at("resources").elements());
    const WireIds span_ids(source.at("spans").elements());
    WireIds scope_ids(source.at("scopes").elements());
    scope_ids.order_scopes();
    result.environment = source.at("environment");
    if (!result.environment.is_object()) throw std::invalid_argument("observation environment must be an object");

    for (const auto * declaration : resource_ids.rows()) {
        const auto & resource = *declaration;
        NativeResource observed{ Resource::read(resource), resource.at("observed").get<bool>(), {} };
        for (const auto & interval : resource.at("payload").elements()) {
            if (interval.elements().size() != 2) throw std::invalid_argument("native payload range requires two coordinates");
            NativeRange range{ order(interval.at(0)), order(interval.at(1)) };
            if (range.begin >= range.end || (!observed.payload.empty() && observed.payload.back().end > range.begin))
                throw std::invalid_argument("native payload ranges must be ordered and non-overlapping");
            observed.payload.push_back(range);
        }
        if (!observed.observed && !observed.payload.empty()) throw std::invalid_argument("unobserved resource contains claimed payload");
        result.resources.push_back(std::move(observed));
    }

    for (const auto * declaration : scope_ids.rows()) {
        const auto & scope = *declaration;
        auto info = ScopeInfo::read(scope);
        if (info.parent) info.parent = scope_ids.at(scope.at("parent"));
        for (auto & slot : info.state_slots) slot.owner_scope = scope_ids.at(StructuredValue(slot.owner_scope));
        result.scopes.push_back({ std::move(info), {} });
        if (scope.contains("communication")) result.scopes.back().communication = CommunicationGroup::read(scope.at("communication"));
    }
    if (result.scopes.empty()) throw std::invalid_argument("observation requires a window root scope");

    for (const auto * declaration : span_ids.rows()) {
        const auto & span = *declaration;
        require_fields(span.members(), {"id", "scope", "resource", "kind", "begin", "end", "protocol_operand",
                                       "copy", "operand_bytes", "work_point"}, "/spans");
        NativeSpan region{ scope_ids.at(span.at("scope")),
                           resource_ids.at(span.at("resource")),
                           order(span.at("begin")),
                           order(span.at("end")),
                           work_kind(span.at("kind").get<std::string>()),
                           span.contains("protocol_operand"), span.contains("copy") ? TensorCopy::read(span) : nullptr,
                           span.at("id").get<std::int64_t>() };
        if (const auto * point = span.find("work_point"); point && !point->is_null())
            region.work_point = canonical_work_point(*point);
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
    for (const auto * declaration : scope_ids.rows()) {
        const auto & scope = *declaration;
        for (const auto & access : scope.at("kv_accesses").elements())
            result.scopes[identity].kv_accesses.push_back(
                { KvAccess::read(access), anchor(access.at("start"), span_ids, result.spans), anchor(access.at("finish"), span_ids, result.spans) });
        for (const auto & access : scope.at("slot_accesses").elements())
            result.scopes[identity].slot_accesses.push_back(
                { SlotAccess::read(access), anchor(access.at("start"), span_ids, result.spans), anchor(access.at("finish"), span_ids, result.spans) });
        for (const auto & port : scope.at("ports").elements()) {
            NativePort observed{ std::string(port.at("name").get<std::string>()),          direction_kind(port.at("direction").get<std::string>()),
                                 port_use(port.at("use").get<std::string>()), relation_kind(port.at("relation").get<std::string>()),
                                 anchor(port.at("at"), span_ids, result.spans),         std::nullopt };
            if (observed.name.empty()) throw std::invalid_argument("scope port name must not be empty");
            if (port.contains("tensor") && !port.at("tensor").is_null()) {
                observed.tensor = TensorObservation::read(port.at("tensor"), result.scopes[identity].info);
                if (observed.tensor->writer) observed.tensor->writer = scope_ids.at(port.at("tensor").at("writer"));
                if (observed.tensor->allocation) observed.tensor->allocation = scope_ids.at(port.at("tensor").at("allocation"));
            }
            if (port.contains("wait")) {
                const auto & wait = port.at("wait");
                observed.wait =
                    StreamWait<NativeAnchor>{ resource_ids.at(wait.at("resource")), anchor(wait.at("begin"), span_ids, result.spans) };
            }
            if (port.contains("rendezvous")) observed.rendezvous = anchor(port.at("rendezvous"), span_ids, result.spans);
            if (observed.use == PortUse::Signal) observed.signal = port.at("signal").get<std::string>();
            result.scopes[identity].ports.push_back(std::move(observed));
        }
        ++identity;
    }

    for (const auto & dependency : source.at("dependencies").elements())
        result.dependencies.push_back({ anchor(dependency.at("source"), span_ids, result.spans),
                                        anchor(dependency.at("target"), span_ids, result.spans),
                                        relation_kind(dependency.at("kind").get<std::string>()) });
    if (source.contains("measurements")) {
        const auto & measured = source.at("measurements");
        const auto & window = measured.at("window_ns");
        if (window.elements().size() != 2) throw std::invalid_argument("native measurement window requires two nanosecond boundaries");
        NativeMeasurements clocks{ std::string(measured.at("clock").get<std::string>()), order(window.at(0)), order(window.at(1)), {} };
        if (clocks.clock.empty() || clocks.window_begin_ns > clocks.window_end_ns) throw std::invalid_argument("invalid native measurement clock or window");
        clocks.coordinates.resize(result.resources.size());
        for (const auto & point : measured.at("coordinates").elements()) {
            const auto resource = resource_ids.at(point.at("resource"));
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
