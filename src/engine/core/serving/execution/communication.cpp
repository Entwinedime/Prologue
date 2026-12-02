#include "core/serving/execution/communication.hpp"

#include <algorithm>
#include <limits>
#include <set>
#include <tuple>

#include "adapters/sglang/contract.hpp"
#include "core/contracts/checked_duration.hpp"

namespace prologue {

Result<std::int64_t> communication_dtype_bytes(std::string_view dtype) {
    if (dtype.starts_with("torch.")) dtype.remove_prefix(6);
    if (dtype == "int8" || dtype == "uint8" || dtype == "bool" || dtype.starts_with("float8_")) return 1;
    if (dtype == "float16" || dtype == "bfloat16" || dtype == "int16" || dtype == "uint16" || dtype == "half") return 2;
    if (dtype == "float32" || dtype == "float" || dtype == "int32" || dtype == "uint32" || dtype == "complex32") return 4;
    if (dtype == "float64" || dtype == "double" || dtype == "int64" || dtype == "long" || dtype == "uint64" || dtype == "complex64") return 8;
    if (dtype == "complex128") return 16;
    return invalid_value("unknown split operand dtype", "/communication/operand/dtype");
}

namespace {

Result<std::int64_t> close_rows(const TensorObservation & tensor, std::span<const std::int64_t> rows) {
    if (tensor.shape.empty()) return invalid_value("split operand requires a row dimension", "/communication/operand");
    auto row_bytes = communication_dtype_bytes(tensor.dtype);
    if (!row_bytes) return std::unexpected(row_bytes.error());
    for (const auto dimension : std::span(tensor.shape).subspan(1)) {
        auto width = checked_mul(*row_bytes, dimension, "/communication/operand");
        if (!width) return std::unexpected(std::move(width.error()));
        row_bytes = *width;
    }
    auto payload_bytes = checked_mul(*row_bytes, tensor.shape.front(), "/communication/operand");
    if (!payload_bytes) return std::unexpected(payload_bytes.error());
    std::int64_t split_rows = 0;
    std::int64_t split_bytes = 0;
    for (const auto row : rows) {
        auto count = checked_add(split_rows, row, "/communication/peer_rows");
        if (!count) return std::unexpected(count.error());
        split_rows = *count;
        auto bytes = checked_mul(*row_bytes, row, "/communication/peer_rows");
        if (!bytes) return std::unexpected(bytes.error());
        auto sum = checked_add(split_bytes, *bytes, "/communication/peer_rows");
        if (!sum) return std::unexpected(sum.error());
        split_bytes = *sum;
    }
    if (split_rows != tensor.shape.front() || split_bytes != *payload_bytes)
        return invalid_value("split rows do not cover the payload bytes", "/communication/peer_rows");
    return *row_bytes;
}

} // namespace

Result<std::optional<ExecutionInput>> CommunicationLinks::preceding_service(const CoarseGraph & graph, const Timeline & timeline,
                                                                           CommunicationPosition position) const {
    const auto & group = graph.scopes().front().communication;
    if (!group || !group->ordered_service) return std::nullopt;
    const auto lane = channels_.find({std::string(position.world), position.epoch, group->channel, group->rank});
    if (lane == channels_.end()) return std::nullopt;
    const auto work = std::ranges::find_if(graph.work(), [](const auto & piece) {
        return piece.scope == 0 && piece.kind == WorkKind::Collective;
    });
    if (work == graph.work().end()) return invalid_value("ordered communication requires collective service");
    if (const auto * done = std::get_if<CompletedFrontier>(&lane->second.tail))
        return ExecutionInput{done->trace_event_id, work->start, Relation::Order, *done};
    if (const auto * lease = std::get_if<LeaseId>(&lane->second.tail)) {
        auto source = timeline.trace_id(*lease);
        if (!source) return std::unexpected(std::move(source.error()));
        return ExecutionInput{*source, work->start, Relation::Order};
    }
    return std::nullopt;
}

Result<void> CommunicationLinks::insert(const CoarseGraph & graph, std::span<const std::size_t> events,
                                       std::span<const ServiceDuration> durations, Timeline & timeline,
                                       CommunicationPosition position) {
    if (position.sequence && position.world.empty())
        return invalid_value("explicit communication requires a world", "/communication/world");
    if (events.size() != graph.events().size() || durations.size() != graph.work().size())
        return invalid_value("communication requires graph events and service durations");
    std::set<std::pair<std::string, std::size_t>> orders;
    std::vector<std::size_t> scopes;
    for (std::size_t scope = 0; scope < graph.scopes().size(); ++scope) {
        if (const auto & communication = graph.scopes()[scope].communication) {
            const auto & group = *communication;
            if (!orders.emplace(group.channel, group.order).second) return invalid_value("action repeats a communication channel position");
            scopes.push_back(scope);
        }
    }
    if (scopes.empty()) return {};

    std::vector<std::optional<Collective>> collectives(graph.scopes().size());
    for (std::size_t index = 0; index < graph.work().size(); ++index) {
        const auto & work = graph.work()[index];
        if (work.kind == WorkKind::Collective)
            collectives[work.scope] = Collective{ events[work.start], events[work.finish], durations[index].value_or(0) };
    }
    std::ranges::sort(scopes, [&](auto left, auto right) {
        const auto & first = *graph.scopes()[left].communication;
        const auto & second = *graph.scopes()[right].communication;
        return std::tie(first.channel, first.order) < std::tie(second.channel, second.order);
    });
    for (const auto scope_id : scopes) {
        const auto & scope = graph.scopes()[scope_id];
        const auto & group = *scope.communication;
        const auto port = std::ranges::find_if(scope.ports, [](const auto & value) { return value.rendezvous.has_value(); });
        if (port == scope.ports.end()) return invalid_value("communication requires a rendezvous port");
        const auto rule = sglang::payload_rule(group.operation);
        if (!rule) return invalid_value("unsupported communication operation", "/communication/operation");
        const auto & collective = collectives[scope_id];
        Payload payload;
        if (*rule == sglang::PayloadRule::p2p) {
            if (group.members.size() != 2 || group.required != group.members) return invalid_value("transfer requires one sender and one receiver");
            const auto direction = group.rank == group.members.front() ? Direction::Input : Direction::Output;
            for (const auto & field : scope.ports) {
                if (field.use != PortUse::Data && field.use != PortUse::Metadata) continue;
                if (!payload.empty() || field.direction != direction) return invalid_value("transfer requires one payload with the endpoint's direction");

                // State-backed transfers expose payload geometry; KV accesses own their contents and hazards.
                if (!field.tensor) return invalid_value("transfer payload has no layout");
                payload.emplace(std::tuple{ Direction::Input, std::string("payload"), true }, TensorLayout{ field.tensor->dtype, field.tensor->shape });
            }
            if (payload.empty()) return invalid_value("transfer has no payload");
        }
        for (const auto & agreement : group.agreements) {
            auto field = scope.port(agreement.port, agreement.direction);
            if (!field) return std::unexpected(std::move(field.error()));
            if (!(**field).tensor) return invalid_value("declared communication payload has no layout");
            const auto & tensor = *(**field).tensor;

            // Variable-size protocols can agree on dtype without requiring equal per-rank row counts.
            payload.emplace(std::tuple{ agreement.direction, agreement.port, agreement.shape },
                            TensorLayout{ tensor.dtype, agreement.shape ? tensor.shape : std::vector<std::int64_t>{} });
        }

        if (*rule == sglang::PayloadRule::uniform) {
            for (const auto & field : scope.ports) {
                if (field.name == "operand" && field.tensor)
                    payload.insert_or_assign({field.direction, field.name, true}, TensorLayout{field.tensor->dtype, field.tensor->shape});
            }
        }
        if (*rule == sglang::PayloadRule::split || *rule == sglang::PayloadRule::expert) {
            const auto name = *rule == sglang::PayloadRule::split ? "operand" : "hidden_states";
            std::optional<std::int64_t> row_bytes;
            std::size_t operands = 0;
            for (const auto & field : scope.ports) {
                if (field.name != name || !field.tensor) continue;
                ++operands;
                const auto & tensor = *field.tensor;
                if (group.peer_rows) {
                    const auto & rows = field.direction == Direction::Input ? group.peer_rows->send : group.peer_rows->receive;
                    auto width = close_rows(tensor, rows);
                    if (!width) return std::unexpected(width.error());
                    if (row_bytes && *row_bytes != *width)
                        return invalid_value("send and receive rows have different byte widths", "/communication/operand");
                    row_bytes = *width;
                }
                auto trailing = tensor.shape;
                if (!trailing.empty()) trailing.erase(trailing.begin());
                payload.insert_or_assign({field.direction, name, false}, TensorLayout{tensor.dtype, std::move(trailing)});
            }
            if (position.sequence && operands != 0 && (!group.peer_rows || operands != 2))
                return invalid_value("explicit split communication requires both payloads and peer rows", "/communication/peer_rows");
        }

        const Lane lane_key{std::string(position.world), position.epoch, group.channel, group.rank};
        auto & lane = channels_[lane_key];
        const auto sequence = position.sequence
            ? *position.sequence : lane.next;
        if ((position.sequence && std::cmp_greater(group.order, std::numeric_limits<std::uint64_t>::max() - sequence)) ||
            (!position.sequence && lane.next == std::numeric_limits<std::uint64_t>::max()))
            return invalid_value("communication sequence exceeds uint64", "/communication/sequence");
        const auto ordinal = position.sequence ? sequence + group.order : sequence;
        const Position position_key{std::string(position.world), position.epoch, group.channel, ordinal};
        const Key key{std::string(position.world), position.epoch, group.channel, ordinal, group.operation};
        if (const auto previous = operations_.find(position_key); previous != operations_.end() && previous->second != group.operation)
            return invalid_value("communication participants disagree on operation for channel " + group.channel);
        const auto existing = pending_.find(key);
        if (existing != pending_.end()) {
            const auto & prior = existing->second;
            if (prior.members != group.members || prior.payload != payload || prior.collective != collective.has_value())
                return invalid_value("communication participants disagree on channel " + group.channel);
            if (prior.endpoints.contains(group.rank)) return invalid_value("communication endpoint repeated");
            const auto rank_index = static_cast<std::size_t>(std::ranges::find(group.members, group.rank) - group.members.begin());
            for (const auto & [peer, endpoint] : prior.endpoints) {
                if (group.peer_rows.has_value() != endpoint.rows.has_value())
                    return invalid_value("communication participants disagree on split evidence");
                if (group.peer_rows) {
                    const auto peer_index = static_cast<std::size_t>(std::ranges::find(group.members, peer) - group.members.begin());
                    if (group.peer_rows->send[peer_index] != endpoint.rows->receive[rank_index] ||
                        group.peer_rows->receive[peer_index] != endpoint.rows->send[rank_index])
                        return invalid_value("communication send and receive byte rows do not transpose");
                }
            }
        }
        if (group.peer_rows) {
            const auto index = static_cast<std::size_t>(std::ranges::find(group.members, group.rank) - group.members.begin());
            if (group.peer_rows->send[index] != group.peer_rows->receive[index])
                return invalid_value("communication self-send and self-receive rows differ");
        }
        if (group.ordered_service && !collective) return invalid_value("ordered communication requires collective service");
        const auto readiness = collective ? collective->ready : events[*port->rendezvous];
        auto lease = timeline.acquire(readiness, LeaseOwnerKind::unpaired_communication, readiness);
        if (!lease) return std::unexpected(std::move(lease.error()));
        if (group.ordered_service) {
            if (const auto * old = std::get_if<LeaseId>(&lane.tail)) {
                auto id = timeline.trace_id(*old);
                if (!id) return std::unexpected(std::move(id.error()));
                active_tails_.erase(*id);
                if (auto released = timeline.release(*old); !released) return released;
            }
            auto tail = timeline.acquire(collective->finish, LeaseOwnerKind::active_stream_frontier,
                std::numeric_limits<std::uint64_t>::max());
            if (!tail) return std::unexpected(std::move(tail.error()));
            lane.tail = *tail;
            active_tails_.emplace(collective->finish, lane_key);
        }
        if (!position.sequence) ++lane.next;
        operations_.try_emplace(position_key, group.operation);
        auto [exchange_position, inserted] = pending_.try_emplace(key, Exchange{group.members, payload, collective.has_value(), {}});
        static_cast<void>(inserted);
        auto & exchange = exchange_position->second;
        if (payload.empty()) ++unknown_endpoints_;
        else ++payload_endpoints_;
        for (const auto & [field, _] : payload) {
            if (std::get<2>(field)) ++shape_fields_;
            else ++dtype_fields_;
        }
        exchange.endpoints.emplace(group.rank, Endpoint{*lease, events[port->event], group.required, collective, group.peer_rows});
        for (auto & [rank, endpoint] : exchange.endpoints) {
            if (endpoint.connected || !std::ranges::all_of(endpoint.required, [&](const auto peer) { return exchange.endpoints.contains(peer); })) continue;
            std::vector<std::size_t> sources;
            for (const auto peer : endpoint.required) {
                const auto & input = exchange.endpoints.find(peer)->second;
                auto id = timeline.trace_id(input.ready);
                if (!id) return std::unexpected(std::move(id.error()));
                sources.push_back(*id);
            }
            if (const auto & work = endpoint.collective) {
                if (auto resolved = timeline.resolve(work->finish, sources, Relation::Communication, {}, work->service_ns); !resolved) return resolved;

                // Call visibility follows transport, while caller-stream copies keep their own dependencies.
                sources.clear();
                if (work->finish != endpoint.completion) sources.push_back(work->finish);
            }
            if (auto resolved = timeline.resolve(endpoint.completion, sources, endpoint.collective ? Relation::Order : Relation::Communication); !resolved) return resolved;
            endpoint.connected = true;
        }

        // Broadcast's source can return before receivers arrive; retain its input boundary for those later calls.
        if (exchange.endpoints.size() == exchange.members.size()) {
            for (const auto & [_, endpoint] : exchange.endpoints)
                if (auto released = timeline.release(endpoint.ready); !released) return released;
            pending_.erase(exchange_position);
            operations_.erase(position_key);
        }
    }
    return {};
}

Result<void> CommunicationLinks::completed(const EventCompletion & event, Timeline & timeline) {
    auto entry = active_tails_.extract(event.event);
    if (entry.empty()) return {};
    auto & tail = channels_.find(entry.mapped())->second.tail;
    const auto lease = std::get<LeaseId>(tail);
    auto frontier = timeline.frontier(lease);
    if (!frontier) return std::unexpected(std::move(frontier.error()));
    tail = *frontier;
    return timeline.release(lease);
}

StructuredValue CommunicationLinks::payload_coverage() const {
    return { { "checked_endpoints", wire_ordinal(payload_endpoints_) }, { "undeclared_endpoints", wire_ordinal(unknown_endpoints_) },
             { "shape_fields", wire_ordinal(shape_fields_) }, { "dtype_only_fields", wire_ordinal(dtype_fields_) } };
}

} // namespace prologue
