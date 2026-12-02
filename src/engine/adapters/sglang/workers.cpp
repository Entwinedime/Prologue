#include "core/contracts/json.hpp"

#include "adapters/sglang/workers.hpp"

#include <algorithm>
#include <cstddef>
#include <set>
#include <string_view>
#include <utility>
#include <vector>

#include "adapters/sglang/templates.hpp"

namespace prologue::sglang {

Result<WorkerBindings> WorkerBindings::make(const TemplateLibrary & library, const StructuredValue & environment) {
    if (library.resources.empty()) return invalid_value("native worker requires a source resource", "/resources");
    const JsonCursor cursor(environment);
    const auto rank = cursor.field("parallel").and_then([](const JsonCursor & parallel) {
        return parallel.read<std::int64_t>("rank");
    });
    if (!rank) return std::unexpected(rank.error());
    const auto roles = JsonCursor(library.domain).field("worker_roles");
    if (!roles) return std::unexpected(roles.error());
    const auto source = roles->field(std::to_string(library.resources.front().rank));
    if (!source) return std::unexpected(source.error());
    const auto target = roles->field(std::to_string(*rank));
    if (!target) return std::unexpected(target.error());
    WorkerBindings result(library, *rank);
    if (auto initialized = result.initialize(*source, *target, environment); !initialized)
        return std::unexpected(std::move(initialized.error()));
    return result;
}

Result<void> WorkerBindings::initialize(const JsonCursor & source, const JsonCursor & target, const StructuredValue & environment) {
    const auto & library = library_;
    const auto representative = source.read<std::int64_t>("representative");
    if (!representative) return std::unexpected(representative.error());
    const auto chosen = target.read<std::int64_t>("representative");
    if (!chosen) return std::unexpected(chosen.error());
    if (*representative != *chosen) return invalid_value("target worker has no source-declared equivalent role");
    auto domain = NativeTemplates::domain(environment);
    if (!domain) return std::unexpected(std::move(domain.error()));
    for (const std::string_view name : {"parallel", "kv_layout", "expert_layers", "kv_peers"}) {
        const auto * original = source.value().find(name);
        if (!original) continue;
        const auto * observed = target.value().find(name);
        const auto * supplied = environment.find(name);
        if (!observed || !supplied || *observed != *supplied)
            return invalid_value("target worker differs from its observed role binding");
        if (name == "parallel" && !original->is_object()) return invalid_value("source worker parallel binding must be an object");
        auto binding = name == "parallel" ? StructuredValue::object() : *original;
        if (name == "parallel")
            for (const auto & [key, value] : original->members())
                if (key != "rank") binding.members().emplace(key, value);
        const auto * field = library.domain.find(name);
        if (!field || binding != *field) return invalid_value("source worker facts disagree with the template domain");
        (*domain)[name] = std::move(binding);
    }

    // The source domain qualifies all unchanged implementation facts.
    if (*domain != library.domain) return invalid_value("action provider requires a matching implementation domain");
    const auto source_sites = source.read<std::vector<std::string>>("modules");
    if (!source_sites) return std::unexpected(source_sites.error());
    const auto target_sites = target.read<std::vector<std::string>>("modules");
    if (!target_sites) return std::unexpected(target_sites.error());
    if (source_sites->size() != target_sites->size())
        return invalid_value("equivalent workers require corresponding native module positions");
    for (std::size_t index = 0; index < source_sites->size(); ++index) {
        if (!sites_.emplace((*source_sites)[index], (*target_sites)[index]).second)
            return invalid_value("native worker contains duplicate module bindings");
    }

    const auto source_pool = source.field("kv_layout");
    if (!source_pool) return std::unexpected(source_pool.error());
    const auto target_pool = target.field("kv_layout");
    if (!target_pool) return std::unexpected(target_pool.error());
    if (auto bound = bind_pool("local", source_pool->value(), target_pool->value()); !bound) return bound;
    if (source.value().contains("kv_peers")) {
        const auto peers = source.as<StructuredValue::SortedObject>("kv_peers");
        if (!peers) return std::unexpected(peers.error());
        const auto target_peers = target.field("kv_peers");
        if (!target_peers) return std::unexpected(target_peers.error());
        for (const auto & [name, peer] : **peers) {
            const auto before = JsonCursor(peer).field("layout");
            if (!before) return std::unexpected(before.error());
            const auto after = target_peers->field(name).and_then([](const JsonCursor & node) { return node.field("layout"); });
            if (!after) return std::unexpected(after.error());
            if (auto bound = bind_pool(name, before->value(), after->value()); !bound) return bound;
        }
    }
    for (const auto & [worker, bindings] : {std::pair{&source, &source_groups_}, std::pair{&target, &target_groups_}}) {
        if (!worker->value().contains("groups")) continue;
        const auto groups = worker->as<StructuredValue::SortedObject>("groups");
        if (!groups) return std::unexpected(groups.error());
        for (const auto & [name, value] : **groups) {
            const JsonCursor group(value);
            auto binding = [&]() -> Result<GroupBinding> {
                auto decoded_role = group.read<std::string>("role");
                if (!decoded_role) return std::unexpected(std::move(decoded_role.error()));
                auto decoded_channel = group.read<std::string>("channel");
                if (!decoded_channel) return std::unexpected(std::move(decoded_channel.error()));
                auto decoded_members = group.read<std::vector<std::int64_t>>("members");
                if (!decoded_members) return std::unexpected(std::move(decoded_members.error()));
                return GroupBinding{*std::move(decoded_role), *std::move(decoded_channel), *std::move(decoded_members)};
            }();
            if (!binding) return std::unexpected(std::move(binding.error()));
            bindings->emplace(name, *std::move(binding));
        }
    }

    std::vector<const TemplateFrame *> frames;
    for (const auto & entry : library.entries) frames.push_back(&entry.frame);
    for (std::size_t index = 0; index < frames.size(); ++index) {
        const auto & frame = *frames[index];
        for (const auto & child : frame.children) frames.push_back(&child);
        if (!frame.state_input) continue;
        const auto & body = *library.definitions[frame.definition];
        std::set<std::string> peers;
        for (std::size_t access = 0; access < body.kv_accesses.size(); ++access) {
            if (body.kv_accesses[access].access == StateAccess::Write) peers.insert(frame.state.kv[access].pool);
        }
        for (std::size_t access = 0; access < body.slot_accesses.size(); ++access) {
            if (body.slot_accesses[access].access == StateAccess::Write) peers.insert(frame.state.slots[access]);
        }
        if (peers.size() != 1) return invalid_value("native transport binding requires one observed destination");
        const auto kind = frame.state_input->substr(0, frame.state_input->find('/'));
        const auto [found, inserted] = states_[kind].emplace(*peers.begin(), frame.state);
        if (!inserted && found->second != frame.state)
            return invalid_value("native transport destination has conflicting observed geometry: " + *peers.begin());
    }
    return {};
}

Result<std::map<std::string, StateBindings>> WorkerBindings::state_inputs(const StructuredValue & bindings, const StructuredValue & work) const {
    std::map<std::string, StateBindings> result;
    const JsonCursor input(bindings, "/work/bindings");
    if (auto known = input.require_fields({"transport_order"}); !known) return std::unexpected(known.error());
    if (bindings.empty()) return result;
    const auto order_value = input.read<std::vector<std::string>>("transport_order");
    if (!order_value) return std::unexpected(order_value.error());
    const auto & order = *order_value;
    const auto pools = JsonCursor(work, "/work").read<std::map<std::string, std::string>>("pools");
    if (!pools) return std::unexpected(pools.error());
    std::map<std::string, std::string> destinations;
    for (const auto & [name, owner] : *pools) {
        if (!destinations.emplace(owner, name).second) return invalid_value("native transport repeats a destination owner");
    }
    const std::set<std::string> unique(order.begin(), order.end());
    if (unique.size() != order.size() || order.size() != destinations.size())
        return invalid_value("native transport order does not cover each destination once", "/work/bindings/transport_order");

    // Geometry comes from captured endpoint facts; only the invocation's iteration order is dynamic.
    for (std::size_t index = 0; index < order.size(); ++index) {
        const auto destination = destinations.find(order[index]);
        if (destination == destinations.end())
            return invalid_value("unlisted native transport destination", "/work/bindings/transport_order/" + std::to_string(index));
        for (const auto & [kind, peers] : states_) {
            const auto peer = peers.find(destination->second);
            if (peer == peers.end()) return invalid_value("unknown native transport destination", "/work/pools");
            auto state = peer->second;
            if (auto placed = relocate(state); !placed) return std::unexpected(std::move(placed.error()));
            result.emplace(kind + "/" + std::to_string(index), std::move(state));
        }
    }
    return result;
}

Result<void> WorkerBindings::bind_pool(const std::string & name, const StructuredValue & source, const StructuredValue & target) {
    const JsonCursor from(source, "/kv_layout"), to(target, "/kv_layout");
    const auto source_begin = from.read<std::int64_t>("start_layer");
    if (!source_begin) return std::unexpected(source_begin.error());
    const auto source_end = from.read<std::int64_t>("end_layer");
    if (!source_end) return std::unexpected(source_end.error());
    const auto target_begin = to.read<std::int64_t>("start_layer");
    if (!target_begin) return std::unexpected(target_begin.error());
    const auto target_end = to.read<std::int64_t>("end_layer");
    if (!target_end) return std::unexpected(target_end.error());
    if (*source_begin < 0 || *target_begin < 0 || *source_end < *source_begin || *target_end < *target_begin
        || *source_end - *source_begin != *target_end - *target_begin)
        return invalid_value("equivalent workers require equal native pool layer counts");
    layers_.emplace(name, LayerPlacement{*source_begin, *source_end, *target_begin});
    return {};
}

Result<void> WorkerBindings::relocate(StateBindings & state) const {
    for (auto & value : state.kv) {
        const auto layout = layers_.find(value.pool);
        if (layout == layers_.end() || value.layer < layout->second.begin || value.layer >= layout->second.end)
            return invalid_value("native state has no qualified pool layer: " + value.pool);
        value.layer = layout->second.target + (value.layer - layout->second.begin);
    }
    return {};
}

Result<void> WorkerBindings::bind(TemplateFrame & frame, const std::string & instance, StructuredValue & work) const {
    if (!work.is_object()) return invalid_value("native work must be an object", "/work");
    if (auto bound = bind_worker(frame, instance, work); !bound) return bound;
    if (work.contains("transfer") || (frame.communication && frame.communication->operation == "transfer")) {
        auto & communication = frame.communication;
        if (!communication || communication->operation != "transfer") return invalid_value("native transfer requires a transfer template");
        const auto transfer = JsonCursor(work, "/work").field("transfer");
        if (!transfer) return std::unexpected(transfer.error());
        auto channel = transfer->read<std::string>("channel");
        if (!channel) return std::unexpected(std::move(channel.error()));
        auto members = transfer->read<std::vector<std::int64_t>>("members");
        if (!members) return std::unexpected(std::move(members.error()));

        // Bind the native route before instantiation validates endpoint/resource ownership.
        communication->channel = *std::move(channel);
        communication->members = *std::move(members);
        communication->required = communication->members;
        const auto & body = *library_.definitions.at(frame.definition);

        // The staged device operand uses the native peer stream order for its bound route.
        communication->ordered_service = std::ranges::any_of(body.work, [&](const auto & interval) {
            const auto & lane = body.resources.at(interval.resource);
            return interval.kind == WorkKind::Collective && lane.kind == ResourceKind::Service && lane.role == "peer_transport";
        });
    }

    // Concrete communication scopes own the invocation's traffic after binding.
    auto bound_work = StructuredValue::object();
    for (auto & [name, value] : work.members())
        if (name != "expert_traffic") bound_work.members().emplace(name, std::move(value));
    work = std::move(bound_work);
    return {};
}

Result<void> WorkerBindings::bind_worker(TemplateFrame & frame, const std::string & instance, const StructuredValue & work) const {
    if (const auto site = sites_.find(frame.site); site != sites_.end()) frame.site = site->second;

    // Local and remote pools each use their own initialized layer correspondence.
    if (auto placed = relocate(frame.state); !placed) return placed;
    if (frame.communication) {
        auto & communication = *frame.communication;
        communication.rank = rank_;
        if (communication.operation != "transfer") {
            const JsonCursor binding(frame.bindings, "/frame/bindings");
            const auto role = binding.read<std::string>("collective_group");
            if (!role) return std::unexpected(role.error());
            const auto source = source_groups_.find(*role);
            const auto target = target_groups_.find(*role);
            if (source == source_groups_.end() || target == target_groups_.end())
                return invalid_value("collective template has no native group binding");
            const auto & before = source->second;
            const auto & after = target->second;
            const auto & members = after.members;
            if (before.members != communication.members || before.channel != communication.channel || before.role != after.role
                || members.size() != communication.members.size())
                return invalid_value("collective template disagrees with its native group binding");

            // A root is an index in the actual group, not a global rank offset.
            for (auto & rank : communication.required) {
                const auto position = std::ranges::find(communication.members, rank);
                if (position == communication.members.end()) return invalid_value("collective requirement is outside its native group");
                rank = members.at(static_cast<std::size_t>(position - communication.members.begin()));
            }
            communication.members = members;
            communication.channel = instance + "/" + after.channel;
            if (frame.bindings.contains("required_peers")) {
                const auto key = binding.read<std::string>("required_peers");
                if (!key) return std::unexpected(key.error());
                const auto traffic = JsonCursor(work, "/work").field("expert_traffic");
                if (!traffic) return std::unexpected(traffic.error());
                auto rows = parse_field(*traffic, *key, PeerRows::read);
                if (!rows) return std::unexpected(std::move(rows.error()));

                // Dispatch and combine traverse the same row split in opposite directions.
                if (communication.operation == "dispatch") std::swap(rows->send, rows->receive);
                if (auto bound = communication.bind_rows(*std::move(rows)); !bound) return bound;
            }
        }
    }
    for (auto & child : frame.children)
        if (auto bound = bind_worker(child, instance, work); !bound) return bound;
    return {};
}

} // namespace prologue::sglang
