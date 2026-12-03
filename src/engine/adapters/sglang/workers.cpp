#include "adapters/sglang/workers.hpp"

#include <algorithm>
#include <cstddef>
#include <set>
#include <stdexcept>
#include <string_view>
#include <utility>
#include <vector>


namespace prologue::sglang {

WorkerBindings::WorkerBindings(const TemplateLibrary & library, WorkerPlacement placement) : library_(library), placement_(std::move(placement)) {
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
        if (peers.size() != 1) throw std::invalid_argument("native transport binding requires one observed destination");
        const auto kind = frame.state_input->substr(0, frame.state_input->find('/'));
        const auto [found, inserted] = states_[kind].emplace(*peers.begin(), frame.state);
        if (!inserted && found->second != frame.state)
            throw std::invalid_argument("native transport destination has conflicting observed geometry: " + *peers.begin());
    }
}

std::map<std::string, StateBindings> WorkerBindings::state_inputs(const InvocationBindings & bindings, const ActionRuntimeInputs & work) const {
    std::map<std::string, StateBindings> result;
    if (bindings.empty()) return result;
    const auto & order = *bindings.transport_order;
    std::map<std::string, std::string> destinations;
    for (const auto & [name, owner] : work.pools) {
        if (!destinations.emplace(owner, name).second) throw std::invalid_argument("native transport repeats a destination owner");
    }
    const std::set<std::string> unique(order.begin(), order.end());
    if (unique.size() != order.size() || order.size() != destinations.size())
        throw std::invalid_argument("native transport order does not cover each destination once");

    // Geometry comes from captured endpoint facts; only the invocation's iteration order is dynamic.
    for (const auto & [kind, peers] : states_) {
        for (std::size_t index = 0; index < order.size(); ++index) {
            auto state = peers.at(destinations.at(order[index]));
            for (auto & value : state.kv) value.layer = placement_.layers.at(value.pool).at(value.layer);
            result.emplace(kind + "/" + std::to_string(index), std::move(state));
        }
    }
    return result;
}

void WorkerBindings::bind(TemplateFrame & frame, const std::string & instance, const ActionRuntimeInputs & work) const {
    bind_worker(frame, instance, work);
    if (work.transfer || (frame.communication && frame.communication->operation == "transfer")) {
        auto & communication = frame.communication;
        if (!communication || communication->operation != "transfer") throw std::invalid_argument("native transfer requires a transfer template");
        if (!work.transfer) throw std::invalid_argument("native transfer requires a live route");
        const auto & transfer = *work.transfer;

        // Bind the native route before instantiation validates endpoint/resource ownership.
        communication->channel = transfer.channel;
        communication->members = transfer.members;
        communication->required = communication->members;
        const auto & body = *library_.definitions.at(frame.definition);

        // The staged device operand uses the native peer stream order for its bound route.
        communication->ordered_service = std::ranges::any_of(body.work, [&](const auto & interval) {
            const auto & lane = body.resources.at(interval.resource);
            return interval.kind == WorkKind::Collective && lane.kind == ResourceKind::Service && lane.role == "peer_transport";
        });
        communication->validate();
    }
}

void WorkerBindings::bind_worker(TemplateFrame & frame, const std::string & instance, const ActionRuntimeInputs & work) const {
    if (const auto site = placement_.sites.find(frame.site); site != placement_.sites.end()) frame.site = site->second;

    // Local and remote pools each use their own initialized layer correspondence.
    for (auto & value : frame.state.kv) value.layer = placement_.layers.at(value.pool).at(value.layer);
    if (frame.communication) {
        auto & communication = *frame.communication;
        communication.rank = placement_.rank;
        if (communication.operation != "transfer") {
            const auto & role = frame.bindings->collective_group;
            const auto & source = placement_.source_groups.at(role);
            const auto & target = placement_.target_groups.at(role);
            const auto & members = target.members;
            if (source.members != communication.members || source.channel != communication.channel || source.role != target.role
                || members.size() != communication.members.size())
                throw std::invalid_argument("collective template disagrees with its native group binding");

            // A root is an index in the actual group, not a global rank offset.
            for (auto & rank : communication.required) {
                const auto position = std::ranges::find(communication.members, rank);
                if (position == communication.members.end()) throw std::invalid_argument("collective requirement is outside its native group");
                rank = members.at(static_cast<std::size_t>(position - communication.members.begin()));
            }
            communication.members = members;
            communication.channel = instance + "/" + target.channel;
            if (!frame.bindings->required_peers.empty()) {
                const auto & key = frame.bindings->required_peers;
                const auto traffic = work.expert_traffic.find(key);
                if (traffic == work.expert_traffic.end()) throw std::invalid_argument("missing expert_traffic binding: " + key);
                auto rows = traffic->second;

                // Dispatch and combine traverse the same row split in opposite directions.
                if (communication.operation == "dispatch") std::swap(rows.send, rows.receive);
                communication.bind_rows(std::move(rows));
            }
            communication.validate();
        }
    }
    for (auto & child : frame.children) bind_worker(child, instance, work);
}

} // namespace prologue::sglang
