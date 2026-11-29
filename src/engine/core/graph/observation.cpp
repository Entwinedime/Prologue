#include "core/graph/observation.hpp"

#include "core/contracts/json_io.hpp"

#include <algorithm>
#include <stdexcept>
#include <string>
#include <string_view>
#include <utility>

namespace prologue {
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

NativeObservation NativeObservation::read(JsonValue source) {
    NativeObservation result;
    result.environment = source.at("environment").materialize();
    if (!result.environment.is_object()) throw std::invalid_argument("observation environment must be an object");

    for (const auto & resource : source.at("resources").array()) {
        NativeResource observed{ Resource::read(resource.materialize({"payload"})), resource.at("observed").boolean(), {} };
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
        auto info = ScopeInfo::read(scope.materialize({"ports", "kv_accesses", "slot_accesses", "communication"}));
        const auto identity = result.scopes.size();
        if ((identity == 0 && info.parent) || (identity != 0 && (!info.parent || *info.parent >= identity)))
            throw std::invalid_argument("observation scopes require one root and parents before children");
        result.scopes.push_back({ std::move(info), {} });
        if (scope.contains("communication")) result.scopes.back().communication = CommunicationGroup::read(scope.at("communication").materialize());
    }
    if (result.scopes.empty()) throw std::invalid_argument("observation requires a window root scope");

    for (const auto & span : source.at("spans").array()) {
        NativeSpan region{ index(span.at("scope"), result.scopes.size(), "scope"),
                           index(span.at("resource"), result.resources.size(), "resource"),
                           order(span.at("begin")),
                           order(span.at("end")),
                           work_kind(span.at("kind").text()),
                           span.contains("protocol_operand"), span.contains("copy") ? TensorCopy::read(span.materialize()) : nullptr };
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
                { KvAccess::read(access.materialize()), anchor(access.at("start"), result.spans), anchor(access.at("finish"), result.spans) });
        for (const auto & access : scope.at("slot_accesses").array())
            result.scopes[identity].slot_accesses.push_back(
                { SlotAccess::read(access.materialize()), anchor(access.at("start"), result.spans), anchor(access.at("finish"), result.spans) });
        for (const auto & port : scope.at("ports").array()) {
            NativePort observed{ std::string(port.at("name").text()),          direction_kind(port.at("direction").text()),
                                 port_use(port.at("use").text()), relation_kind(port.at("relation").text()),
                                 anchor(port.at("at"), result.spans),         std::nullopt };
            if (observed.name.empty()) throw std::invalid_argument("scope port name must not be empty");
            if (port.contains("tensor") && !port.at("tensor").is_null())
                observed.tensor = TensorObservation::read(port.at("tensor").materialize(), result.scopes[identity].info);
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
