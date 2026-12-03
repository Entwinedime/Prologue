#include "core/performance/work_features.hpp"

#include <algorithm>
#include <set>
#include <stdexcept>
#include <utility>

#include "core/graph/graph.hpp"

namespace prologue {

namespace {

TransportIdentity transport_operand(const GraphScope & scope, NamedFeatures & axes) {
    if (!scope.communication) return {};
    const bool missing_rule = scope.cost_spec ? !scope.cost_spec->all_tensors_have_shape_rule
                                              : std::ranges::any_of(scope.ports, [](const auto & port) { return port.tensor && !port.tensor->shape_rule; });
    if (missing_rule) return {};
    const auto & group = *scope.communication;
    CollectiveTransport identity{ group.operation, group.members, group.required, group.rank, scope.info.implementation };
    for (const auto & port : scope.ports) {
        if (!port.tensor) continue;
        const auto direction = std::string(direction_name(port.direction));
        const auto axis = "collective." + direction + "." + port.name + ".elements";
        std::int64_t elements = 1;
        for (const auto extent : port.tensor->shape) {
            if (__builtin_mul_overflow(elements, extent, &elements)) throw std::overflow_error("collective operand element count exceeds the supported range");
        }
        axes.emplace(axis, elements);
        identity.ports[direction].insert_or_assign(port.name, CollectiveOperand{ port.tensor->dtype, port.tensor->shape.size(), axis });
    }
    if (identity.ports.empty()) return {};

    // Layout and placement identify the service. Concrete payload sizes are model coordinates.
    identity.local_implementation = scope.info.bindings->local_implementation;
    if (group.peer_rows) {
        auto & names = identity.row_axes.emplace();
        for (std::size_t peer = 0; peer < group.members.size(); ++peer) {
            if (group.members[peer] == group.rank) continue;
            const auto prefix = "collective.peer." + std::to_string(group.members[peer]) + ".";
            const auto send = prefix + "send_rows", receive = prefix + "receive_rows";
            axes.emplace(send, group.peer_rows->send[peer]);
            axes.emplace(receive, group.peer_rows->receive[peer]);
            names.push_back(send);
            names.push_back(receive);
        }
    }
    return identity;
}

} // namespace

WorkFeatures::WorkFeatures(Parameters parameters) {
    for (const auto & [name, value] : parameters) axes.emplace("parameter." + name, value);
}

WorkFeatures::WorkFeatures(const TensorCopy & copy, const GraphScope & scope, const Resource & resource)
    : copy_bytes(copy.bytes(scope.info.parameters)),
      transport(LocalCopyTransport{
          copy.caller, copy.implementation, copy.direction, { std::string(resource_name(resource.kind)), resource.role }
}) {
    axes.emplace("transfer.bytes", static_cast<double>(*copy_bytes));
}

WorkFeatures::WorkFeatures(const GraphScope & scope, WorkKind kind) {
    if (kind == WorkKind::Collective) transport = transport_operand(scope, axes);
    const auto & info = scope.info;
    if (scope.cost_spec) {
        for (const auto & name : scope.cost_spec->parameter_axes) axes.emplace("parameter." + name, info.parameters.at(name));
        if (!scope.cost_spec->has_members_parameter) return;
    }
    else {
        if (!info.parameters.contains("members")) {
            // Local calls declare their own inputs. The enclosing batch can identify the call without driving its cost.
            for (const auto & [name, value] : info.parameters) {
                if (!info.constants.contains(name)) axes.emplace("parameter." + name, value);
            }
            return;
        }

        // Metadata describes backing storage. Data ports and local guards describe the call's actual shape.
        std::set<std::string> geometry;
        for (const auto & port : scope.ports) {
            if (port.use != PortUse::Data || !port.tensor || !port.tensor->shape_rule) continue;
            for (const auto & dimension : *port.tensor->shape_rule) geometry.merge(dimension.variables());
        }
        for (const auto & guard : info.guards) geometry.merge(guard.variables());
        for (const auto & name : geometry) axes.emplace("parameter." + name, info.parameters.at(name));
    }
    const auto & batch = info.work->members;
    if (!batch) return;
    phase = info.work->phase;

    // A local KV read gives the work an independent context-length and attention coordinate.
    const bool reads_kv = kind != WorkKind::Host && std::ranges::any_of(scope.kv_accesses, [](const auto & access) { return access.value.access == StateAccess::Read; });
    auto & members = axes["batch.members"];
    auto & tokens = axes["batch.query_tokens"];
    for (const auto & member : *batch) {
        const auto query = static_cast<double>(member.new_tokens);
        const auto context = static_cast<double>(member.context_tokens);
        ++members;
        tokens += query;
        if (!reads_kv) continue;
        axes["batch.context_tokens"] += context;
        auto & max_context = axes["batch.max_context_tokens"];
        auto & max_query = axes["batch.max_query_tokens"];
        max_context = std::max(max_context, context);
        max_query = std::max(max_query, query);
        axes["batch.attention_pairs"] += query * (context + (query + 1) / 2);
    }
}

namespace {
constexpr auto work_kinds = static_cast<std::size_t>(WorkKind::Boundary) + 1;
} // namespace

WorkCoordinates::WorkCoordinates(const CoarseGraph & graph) : graph_(graph), by_scope_(graph.scopes.size() * work_kinds) {}

std::size_t WorkCoordinates::index(const GraphWork & work) {
    const auto & scope = graph_.scopes[work.scope];
    if (work.copy) {
        points_.emplace_back(*work.copy, scope, graph_.resources[work.resource]);
        return points_.size() - 1;
    }

    const auto offset = work.scope * work_kinds + static_cast<std::size_t>(work.kind);
    auto & index = by_scope_[offset];
    if (!index) {
        index = points_.size();
        points_.emplace_back(scope, work.kind);
    }
    return *index;
}

namespace {

std::optional<WorkDescriptor> primitive_work(PrimitiveId primitive, const DomainContext & context, NamedFeatures axes, const DomainContext & local) {
    ScopePartition partition;
    for (const auto key : kPrimitives[static_cast<std::size_t>(primitive)].partition_keys) {
        if (const auto bound = local.attributes.find(key); bound != local.attributes.end()) partition.push_back(bound->second);
        else if (const auto candidate = context.attributes.find(key); candidate != context.attributes.end()) partition.push_back(candidate->second);
        else return {};
    }
    return WorkDescriptor{ { PrimitiveStep{ primitive, std::move(partition), std::move(axes) } } };
}

} // namespace

std::optional<WorkDescriptor> describe_work(const CoarseGraph & graph, std::size_t work_index, const DomainContext & context) {

    const auto & work = graph.work[work_index];
    const auto & scope = graph.scopes[work.scope];
    if (work.kind == WorkKind::Transfer && work.copy && context.attributes.contains("hardware")) {
        DomainContext local;
        local.attributes.emplace("direction", work.copy->direction);
        const auto primitive = work.copy->direction == "device_to_device" ? PrimitiveId::LocalD2d : PrimitiveId::HostTransfer;
        return primitive_work(primitive,
                              context,
                              {
                                  { "payload_bytes", static_cast<double>(work.copy->bytes(scope.info.parameters)) }
        },
                              local);
    }
    if (work.kind != WorkKind::Collective || !scope.communication || !context.attributes.contains("hardware")) return {};
    const auto & group = *scope.communication;
    if (group.members.size() < 2) return {};
    DomainContext local;
    auto members = group.members;
    std::ranges::sort(members);
    if (const auto link = context.topology_links.find(members); link != context.topology_links.end()) local.attributes.emplace("topology_link", link->second);
    else if (!context.attributes.contains("topology_link")) return {};
    local.attributes.emplace("group_size", static_cast<std::int64_t>(group.members.size()));

    if (scope.info.bindings->local_implementation.empty()) return {};
    const auto & backend = scope.info.bindings->local_backend;
    const TensorObservation * operand = nullptr;
    for (const auto & port : scope.ports) {
        if (port.direction != Direction::Input || !port.tensor || (port.use != PortUse::Data && port.name != "input.layout")) continue;
        if (operand && (operand->shape != port.tensor->shape || operand->dtype != port.tensor->dtype)) return {};
        operand = &*port.tensor;
    }
    if (!operand) return {};
    const auto dtype = std::string_view(operand->dtype);
    const auto normalized = dtype.starts_with("torch.") ? dtype.substr(6) : dtype;
    local.attributes.emplace("dtype", std::string(normalized));

    if (group.operation == "all_to_all" && backend == "hccl_a2a" && group.peer_rows) {
        local.attributes.emplace("backend", backend);
        local.attributes.emplace("observation_scope", std::string("rank_local"));
        double total = 0, send = 0, receive = 0, own = 0;
        for (std::size_t peer = 0; peer < group.members.size(); ++peer) {
            const auto sent = static_cast<double>(group.peer_rows->send[peer]);
            const auto received = static_cast<double>(group.peer_rows->receive[peer]);
            if (group.members[peer] == group.rank) {
                own = sent;
                continue;
            }
            total += sent + received;
            send = std::max(send, sent);
            receive = std::max(receive, received);
        }
        return primitive_work(PrimitiveId::EpAlltoall,
                              context,
                              {
                                  {     "remote_total_rows",   total },
                                  { "peak_remote_send_rows",    send },
                                  { "peak_remote_recv_rows", receive },
                                  {            "local_rows",     own }
        },
                              local);
    }

    if (backend != "sglang.srt.distributed.device_communicators.npu_communicator.NpuCommunicator") return {};
    const auto width = std::ranges::find(kDtypeBytes, normalized, &std::pair<std::string_view, int>::first);
    if (width == std::ranges::end(kDtypeBytes)) return {};
    for (std::size_t i = 0; i < std::size(kPrimitives); ++i) {
        const auto & spec = kPrimitives[i];
        if (spec.byte_source != "input" || spec.operation != group.operation) continue;
        const auto primitive = static_cast<PrimitiveId>(i);
        std::int64_t bytes = width->second;
        for (const auto extent : operand->shape) {
            if (__builtin_mul_overflow(bytes, extent, &bytes)) throw std::overflow_error("collective operand byte count exceeds the supported range");
        }
        if (spec.divide_by_group) bytes /= static_cast<std::int64_t>(group.members.size());
        return primitive_work(primitive,
                              context,
                              {
                                  { std::string(spec.regime_axis), static_cast<double>(bytes) }
        },
                              local);
    }
    return {};
}

} // namespace prologue
