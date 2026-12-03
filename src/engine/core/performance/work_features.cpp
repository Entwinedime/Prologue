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
    const bool reads_kv =
        kind != WorkKind::Host && std::ranges::any_of(scope.kv_accesses, [](const auto & access) { return access.value.access == StateAccess::Read; });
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

std::optional<ScopePartition> partition_for(PrimitiveId primitive, const DomainContext & context, const auto & local, const auto & declared) {
    ScopePartition partition;
    for (const auto key : kPrimitives[static_cast<std::size_t>(primitive)].partition_keys) {
        if (const auto value = declared.find(key); value != declared.end()) partition.push_back(value->second);
        else if (const auto bound = local.find(key); bound != local.end()) partition.push_back(bound->second);
        else if (const auto fallback = context.attributes.find(key); fallback != context.attributes.end()) partition.push_back(fallback->second);
        else return {};
    }
    return partition;
}

std::optional<WorkDescriptor> primitive_work(PrimitiveId primitive, const DomainContext & context, NamedFeatures axes,
                                             const decltype(DomainContext::attributes) & local) {
    auto partition = partition_for(primitive, context, local, local);
    if (!partition) return {};
    return WorkDescriptor{ { PrimitiveStep{ primitive, std::move(*partition), std::move(axes) } } };
}

std::int64_t batch_add(std::int64_t left, std::int64_t right) {
    std::int64_t result;
    if (__builtin_add_overflow(left, right, &result)) throw std::overflow_error("batch coordinate exceeds int64");
    return result;
}

std::int64_t batch_mul(std::int64_t left, std::int64_t right) {
    std::int64_t result;
    if (__builtin_mul_overflow(left, right, &result)) throw std::overflow_error("batch coordinate exceeds int64");
    return result;
}

void bind_batch(Parameters & env, std::span<const BatchMember> batch) {
    if (batch.empty()) return;
    env["batch.members"] = static_cast<std::int64_t>(batch.size());
    std::int64_t query = 0, context = 0, max_query = 0, max_context = 0, pairs = 0;
    for (const auto & member : batch) {
        const auto q = member.new_tokens, c = member.context_tokens;
        query = batch_add(query, q);
        context = batch_add(context, c);
        max_query = std::max(max_query, q);
        max_context = std::max(max_context, c);
        const auto triangle = q % 2 == 0 ? batch_mul(q / 2, batch_add(q, 1)) : batch_mul(q, q / 2 + 1);
        pairs = batch_add(pairs, batch_add(batch_mul(q, c), triangle));
    }
    env["batch.query_tokens"] = query;
    env["batch.context_tokens"] = context;
    env["batch.max_query_tokens"] = max_query;
    env["batch.max_context_tokens"] = max_context;
    env["batch.attention_pairs"] = pairs;
}

const std::string * topology_link(const CommunicationGroup & group, const DomainContext & context) {
    auto members = group.members;
    std::ranges::sort(members);
    const auto link = context.topology_links.find(members);
    return link == context.topology_links.end() ? nullptr : &link->second;
}

std::optional<WorkDescriptor> describe_declared_primitives(const GraphWork & work, const GraphScope & scope, const DomainContext & context) {
    auto env = scope.info.parameters;
    decltype(DomainContext::attributes) local;
    const auto & batch = scope.info.work;
    const auto members = batch ? batch->admitted_members() : std::span<const BatchMember>{};
    if (batch) {
        bind_batch(env, members);
        if (!batch->phase.empty()) local.emplace("phase", batch->phase == "prefill" ? "extend" : batch->phase);
    }
    if (scope.communication) {
        local.emplace("group_size", static_cast<std::int64_t>(scope.communication->members.size()));
        if (const auto * link = topology_link(*scope.communication, context)) {
            local.emplace("topology_link", *link);
            local.emplace("link_class", *link);
        }
    }

    WorkDescriptor descriptor;
    for (const auto & step : work.primitives) {
        local.erase("distribution_regime");
        if (step.primitive == PrimitiveId::PagedAttention && !members.empty()) {
            const auto uniform = std::ranges::all_of(members, [&first = members.front()](const BatchMember & member) {
                return member.context_tokens == first.context_tokens && member.new_tokens == first.new_tokens;
            });
            local.emplace("distribution_regime", std::string(uniform ? "uniform" : "skew"));
        }
        if (step.primitive == PrimitiveId::MoeGroupedGemm && step.features.contains("max_expert_load") && !step.partition.contains("distribution_regime")) {
            const auto active = env.at("expert_active_count");
            const auto maximum = env.at("expert_max_load");
            const auto routes = env.at("expert_received_tokens");
            local.emplace("distribution_regime", std::string(batch_mul(active, maximum) == routes ? "uniform" : "skew"));
        }

        auto partition = partition_for(step.primitive, context, local, step.partition);
        if (!partition) return {};
        NamedFeatures features;
        for (const auto & [axis, expression] : step.features) features.emplace(axis, static_cast<double>(expression.evaluate(env)));
        descriptor.steps.push_back({ step.primitive, std::move(*partition), std::move(features) });
    }
    return descriptor;
}

std::optional<WorkDescriptor> describe_copy(const GraphWork & work, const GraphScope & scope, const DomainContext & context) {
    const auto primitive = work.copy->direction == "device_to_device" ? PrimitiveId::LocalD2d : PrimitiveId::HostTransfer;
    return primitive_work(primitive,
                          context,
                          {
                              { "payload_bytes", static_cast<double>(work.copy->bytes(scope.info.parameters)) }
    },
                          { { "direction", work.copy->direction } });
}

const TensorObservation * communication_operand(const GraphScope & scope, Direction direction) {
    const TensorObservation * operand = nullptr;
    for (const auto & port : scope.ports) {
        if (port.direction != direction || !port.tensor || (port.use != PortUse::Data && port.name != "input.layout")) continue;
        if (operand && (operand->shape != port.tensor->shape || operand->dtype != port.tensor->dtype)) return nullptr;
        operand = &*port.tensor;
    }
    return operand;
}

std::optional<double> payload_bytes(const TensorObservation & operand, std::string_view dtype, std::int64_t divisor = 1) {
    const auto width = std::ranges::find(kDtypeBytes, dtype, &std::pair<std::string_view, int>::first);
    if (width == std::ranges::end(kDtypeBytes)) return {};
    std::int64_t bytes = width->second;
    for (const auto extent : operand.shape) {
        if (__builtin_mul_overflow(bytes, extent, &bytes)) throw std::overflow_error("communication operand byte count exceeds the supported range");
    }
    return static_cast<double>(bytes / divisor);
}

std::string_view canonical_operation(std::string_view operation) {
    if (operation == "all_gather_into_tensor") return "all_gather";
    if (operation == "reduce_scatter_tensor") return "reduce_scatter";
    if (operation == "all_to_all_single") return "all_to_all";
    return operation;
}

std::optional<WorkDescriptor> describe_communication(const GraphWork & work, const GraphScope & scope, const DomainContext & context) {
    const auto & group = *scope.communication;
    const auto operation = canonical_operation(group.operation);
    const auto size = static_cast<std::int64_t>(group.members.size());
    if (size < 2) return {};
    const auto backend = scope.info.bindings ? scope.info.bindings->collective_backend : CollectiveBackend::Unknown;
    const auto p2p = size == 2
                     && (backend == CollectiveBackend::P2p || group.operation == "transfer" || group.operation == "p2p_transfer" || group.operation == "send"
                         || group.operation == "recv");
    if (!p2p && work.kind != WorkKind::Collective) return {};

    const auto * operand = communication_operand(scope, Direction::Input);
    if (!operand && p2p) operand = communication_operand(scope, Direction::Output);
    if (!operand) return {};
    auto dtype = std::string_view(operand->dtype);
    if (dtype.starts_with("torch.")) dtype.remove_prefix(6);
    decltype(DomainContext::attributes) local{
        { "dtype", std::string(dtype) }
    };

    const auto * link = topology_link(group, context);
    if (p2p) {
        if (link) local.emplace("link_class", *link);
        const auto bytes = payload_bytes(*operand, dtype);
        if (!bytes) return {};
        return primitive_work(PrimitiveId::P2pTransfer,
                              context,
                              {
                                  { "payload_bytes", *bytes }
        },
                              local);
    }

    if (link) local.emplace("topology_link", *link);
    local.emplace("group_size", size);
    if (operation == "all_to_all" && backend == CollectiveBackend::HcclAllToAll && group.peer_rows) {
        local.emplace("backend", std::string("hccl_a2a"));
        local.emplace("observation_scope", std::string("rank_local"));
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

    if (backend != CollectiveBackend::Hccl) return {};
    for (std::size_t i = 0; i < std::size(kPrimitives); ++i) {
        const auto & spec = kPrimitives[i];
        if (spec.byte_source != "input" || spec.operation != operation) continue;
        const auto bytes = payload_bytes(*operand, dtype, spec.divide_by_group ? size : 1);
        if (!bytes) return {};
        return primitive_work(static_cast<PrimitiveId>(i),
                              context,
                              {
                                  { std::string(spec.regime_axis), *bytes }
        },
                              local);
    }
    return {};
}
} // namespace

std::optional<WorkDescriptor> describe_work(const CoarseGraph & graph, std::size_t work_index, const DomainContext & context) {
    const auto & work = graph.work[work_index];
    const auto & scope = graph.scopes[work.scope];
    if (!work.primitives.empty()) return describe_declared_primitives(work, scope, context);
    if (!context.attributes.contains("hardware")) return {};
    if (work.kind == WorkKind::Transfer && work.copy) return describe_copy(work, scope, context);
    if ((work.kind == WorkKind::Collective || work.kind == WorkKind::Communication) && scope.communication) return describe_communication(work, scope, context);
    return {};
}
} // namespace prologue
