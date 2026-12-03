#include "adapters/sglang/actions.hpp"

#include <algorithm>
#include <cstdint>
#include <limits>
#include <stdexcept>
#include <utility>
#include <vector>

namespace prologue::sglang {

NativeActionGraphs::NativeActionGraphs(const TemplateSelection & selection, CanonicalJson environment, WorkerPlacement placement,
                                       std::vector<Resource> resources, std::string group, std::string instance)
    : library_(selection.library()),
      selection_(selection),
      environment_(std::make_shared<const CanonicalJson>(std::move(environment))),
      resources_(std::move(resources)),
      worker_(library_, std::move(placement)),
      group_(std::move(group)),
      instance_(std::move(instance)) {}

void NativeActionGraphs::bind_inputs(const TemplateFrame & frame, const std::map<std::string, StorageBinding> & fields,
                                     const std::set<std::string> & explicit_inputs, GraphInvocation & call) const {
    const auto & body = *library_.definitions[frame.definition];
    for (std::size_t port = 0; port < frame.tensors.size(); ++port) {
        const auto & tensor = frame.tensors[port];
        if (body.ports[port].use != PortUse::Data || !tensor || !tensor->external || tensor->writer) continue;

        // An explicit boundary value also binds every child view of that same source storage.
        if (explicit_inputs.contains(tensor->storage)) continue;
        const auto & name = body.ports[port].name;
        auto binding = fields.at(name);
        binding.version -= tensor->version;
        call.storage.emplace(tensor->storage, binding);
    }
    for (std::size_t child = 0; child < frame.children.size(); ++child) bind_inputs(frame.children[child], fields, explicit_inputs, call);
}

std::set<std::string> NativeActionGraphs::bind_values(const TemplateEntry & entry, const std::map<std::string, StorageBinding> & values, Direction direction,
                                                      GraphInvocation & call) const {
    const auto & ports = library_.definitions[entry.frame.definition]->ports;
    std::set<std::string> bound;
    for (const auto & [name, value] : values) {
        const auto port = std::ranges::find_if(ports, [&](const auto & item) { return item.name == name && item.direction == direction; });

        // A forwarded handle binds child views without making the caller an early reader of their contents.
        const auto & tensor = *entry.frame.tensors[static_cast<std::size_t>(port - ports.begin())];
        auto binding = value;
        if (direction == Direction::Input) { binding.version -= tensor.version; }
        call.storage.emplace(tensor.storage, binding);
        bound.insert(tensor.storage);
    }
    return bound;
}

void NativeActionGraphs::bind_buffers(const TemplateFrame & frame, GraphInvocation & call) {
    std::map<std::string, std::pair<std::string, std::int64_t>> storages;
    std::vector<const TemplateFrame *> frames{ &frame };
    for (std::size_t index = 0; index < frames.size(); ++index) {
        const auto & current = *frames[index];
        const auto & body = *library_.definitions[current.definition];
        for (const auto & child : current.children) frames.push_back(&child);
        for (std::size_t port = 0; port < current.tensors.size(); ++port) {
            const auto & tensor = current.tensors[port];
            if (body.ports[port].use != PortUse::Data || !tensor || !tensor->external || call.storage.contains(tensor->storage)) continue;
            if (tensor->buffer.empty())
                throw std::invalid_argument("external writable tensor has no declared storage owner: " + current.site + ":" + body.ports[port].name);
            auto & storage = storages.try_emplace(tensor->storage, tensor->buffer, 0).first->second;
            storage.second = std::max(storage.second, tensor->version);
        }
    }

    // One native owner binds all views; reserve every mutation epoch before the next invocation reuses it.
    for (const auto & [storage, layout] : storages) {
        const auto & [name, last_version] = layout;
        auto & buffer = buffers_.try_emplace(name, StorageBinding{ group_ + "/buffer/" + name, 0 }).first->second;
        call.storage.emplace(storage, buffer);
        if (last_version >= std::numeric_limits<std::int64_t>::max() - buffer.version) throw std::overflow_error("persistent buffer version exceeds int64");
        buffer.version += last_version + 1;
    }
}

std::expected<std::map<std::string, TensorLayout>, TemplateGapInfo> NativeActionGraphs::outputs(std::string_view action, const CanonicalJson & condition,
                                                                                                const Parameters & parameters) const {
    auto entry = selection_.select(action, condition, parameters);
    if (!entry) return std::unexpected(std::move(entry.error()));
    std::map<std::string, TensorLayout> result;
    for (const auto & port : library_.definitions[entry->frame.definition]->ports) {
        if (port.use == PortUse::Data && port.direction == Direction::Output) result.emplace(port.name, port.tensor->evaluate(parameters));
    }
    return result;
}

std::expected<CoarseGraph, TemplateGapInfo> NativeActionGraphs::build(const ServingAction & action, const InvocationBindings & bindings,
                                                                      std::vector<TemplateInterval> * origins, InstantiationMode mode) {
    const auto & work = action.work;
    const auto state_inputs = worker_.state_inputs(bindings, work);
    auto entry = selection_.select(action.name, action.condition, action.parameters, state_inputs, work.scope->admitted_members(), work.scope.get());
    if (!entry) return std::unexpected(std::move(entry.error()));
    worker_.bind(entry->frame, instance_, work);
    auto graph_work = work.scope;
    if (mode == InstantiationMode::Full) {
        auto full = *work.scope;
        full.trace_bindings = bindings;
        graph_work = std::make_shared<const ScopeWork>(std::move(full));
    }

    const auto & live = work.live_batches;
    std::erase_if(batches_, [&](const auto & batch) { return !live.contains(batch.first); });
    GraphInvocation call{ action.parameters, resources_, std::move(graph_work), group_ + "/action/" + std::to_string(action.task.sequence), environment_, {} };
    if (!state_inputs.empty()) {
        for (const auto & [name, state] : entry->frame.state_inputs()) call.state_inputs.emplace(name, state_inputs.at(name));
    }
    call.pools.emplace("local", group_);
    for (const auto & [name, owner] : work.pools) call.pools.emplace(name, owner);
    signals_ = work.live_signals;
    for (const auto & [name, signal] : work.signals) { call.signals.emplace(name, signal); }
    values_ = work.live_values;
    const auto explicit_inputs = bind_values(*entry, work.values, Direction::Input, call);
    bind_values(*entry, work.allocations, Direction::Output, call);
    const auto & batch = work.batch;
    const std::map<std::string, StorageBinding> empty;
    const auto & fields = batch ? batches_[*batch] : empty;
    bind_inputs(entry->frame, fields, explicit_inputs, call);
    bind_buffers(entry->frame, call);
    auto graph = library_.instantiate(*entry, call, origins, mode);
    if (action.name == "query") graph.scopes.front().port("caller.return", Direction::Output);
    for (const auto & port : graph.scopes.front().ports) {
        if (port.use != PortUse::Data || port.direction != Direction::Output) continue;
        const auto & tensor = *port.tensor;
        values_.insert(tensor.storage);
        if (batch) batches_.at(*batch).insert_or_assign(port.name, StorageBinding{ tensor.storage, tensor.version });
    }
    return graph;
}

void NativeActionGraphs::append_retained_bindings(std::vector<std::string_view> & bindings) const {
    bindings.insert(bindings.end(), signals_.begin(), signals_.end());
    bindings.insert(bindings.end(), values_.begin(), values_.end());
    for (const auto & [_, fields] : batches_) {
        for (const auto & [name, value] : fields) bindings.emplace_back(value.identity);
    }
    for (const auto & [_, value] : buffers_) bindings.emplace_back(value.identity);
}
} // namespace prologue::sglang
