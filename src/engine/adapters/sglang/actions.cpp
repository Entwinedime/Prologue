#include "core/contracts/json.hpp"

#include "core/serving/action.hpp"

#include "adapters/sglang/actions.hpp"
#include "adapters/sglang/templates.hpp"

#include <algorithm>
#include <cstdint>
#include <limits>
#include <utility>
#include <vector>

namespace prologue::sglang {
namespace {

std::unexpected<Diagnostic> invalid_action(std::string detail, ErrorCode code = ErrorCode::invalid_value) {
    return std::unexpected(Diagnostic{code, "", std::move(detail)});
}

} // namespace

Result<NativeActionGraphs> NativeActionGraphs::make(const TemplateSelection & selection, StructuredValue environment,
                                                   std::vector<Resource> resources, std::string group, std::string instance) {
    auto worker = WorkerBindings::make(selection.library(), environment);
    if (!worker) return std::unexpected(std::move(worker.error()));
    return NativeActionGraphs(selection, std::move(environment), std::move(resources), *std::move(worker),
                              std::move(group), std::move(instance));
}

NativeActionGraphs::NativeActionGraphs(const TemplateSelection & selection, StructuredValue environment, std::vector<Resource> resources,
                                      WorkerBindings worker, std::string group, std::string instance)
    : library_(selection.library()),
      selection_(selection),
      environment_(std::make_shared<const StructuredValue>(std::move(environment))),
      resources_(std::move(resources)),
      worker_(std::move(worker)),
      group_(std::move(group)),
      instance_(std::move(instance)) {}

Result<void> NativeActionGraphs::bind_inputs(const TemplateFrame & frame, const std::map<std::string, StorageBinding> & fields,
                                     const std::set<std::string> & explicit_inputs, GraphInvocation & call) const {
    const auto & body = *library_.definitions[frame.definition];
    for (std::size_t port = 0; port < frame.tensors.size(); ++port) {
        const auto & tensor = frame.tensors[port];
        if (body.ports[port].use != PortUse::Data || !tensor || !tensor->external || tensor->writer) continue;

        // An explicit boundary value also binds every child view of that same source storage.
        if (explicit_inputs.contains(tensor->storage)) continue;
        const auto & name = body.ports[port].name;
        const auto found = fields.find(name);
        if (found == fields.end()) return invalid_action("native batch has no preceding value for " + frame.site + ":" + name);
        auto binding = found->second;
        binding.version -= tensor->version;
        if (binding.version < 0) return invalid_action("native batch tensor version precedes its template input");
        const auto [previous, inserted] = call.storage.emplace(tensor->storage, binding);
        if (!inserted && (previous->second.identity != binding.identity || previous->second.version != binding.version))
            return invalid_action("native batch aliases disagree at " + name);
    }
    for (const auto & child : frame.children)
        if (auto bound = bind_inputs(child, fields, explicit_inputs, call); !bound) return bound;
    return {};
}

Result<std::set<std::string>> NativeActionGraphs::bind_values(const TemplateEntry & entry, const StructuredValue & values, Direction direction,
                                                      GraphInvocation & call) const {
    if (!values.is_object()) return invalid_action("native value bindings require an object");
    const auto & ports = library_.definitions[entry.frame.definition]->ports;
    std::set<std::string> bound;
    for (const auto & [name, value] : values.members()) {
        const auto port = std::ranges::find_if(ports, [&](const auto & item) { return item.name == name && item.direction == direction; });
        if (port == ports.end() || !port->tensor
            || (port->use != PortUse::Data && !(direction == Direction::Input && port->use == PortUse::Metadata)))
            return invalid_action("native binding needs a tensor data port or metadata input: " + name);

        // A forwarded handle binds child views without making the caller an early reader of their contents.
        const auto & tensor = *entry.frame.tensors[static_cast<std::size_t>(port - ports.begin())];
        const JsonCursor cursor(value, append_json_pointer("/work", name));
        auto parsed = [&]() -> Result<StorageBinding> {
            auto decoded_identity = cursor.read<std::string>("identity");
            if (!decoded_identity) return std::unexpected(std::move(decoded_identity.error()));
            auto decoded_version = cursor.read<std::int64_t>("version");
            if (!decoded_version) return std::unexpected(std::move(decoded_version.error()));
            return StorageBinding{*std::move(decoded_identity), *std::move(decoded_version)};
        }();
        if (!parsed) return std::unexpected(std::move(parsed.error()));
        auto & binding = *parsed;
        if (!tensor.external || tensor.writer.has_value() != (direction == Direction::Output) || !values_.contains(binding.identity) || binding.version < 0)
            return invalid_action("native value cannot bind the template boundary: " + name);
        if (direction == Direction::Input) {
            binding.version -= tensor.version;
            if (binding.version < 0) return invalid_action("native value precedes the template input: " + name);
        }
        const auto [previous, inserted] = call.storage.emplace(tensor.storage, binding);
        if (!inserted && (previous->second.identity != binding.identity || previous->second.version != binding.version))
            return invalid_action("native input aliases disagree at " + name);
        bound.insert(tensor.storage);
    }
    return bound;
}

Result<void> NativeActionGraphs::bind_buffers(const TemplateFrame & frame, GraphInvocation & call) {
    std::map<std::string, std::pair<std::string, std::int64_t>> storages;
    std::vector<const TemplateFrame *> frames{ &frame };
    for (std::size_t index = 0; index < frames.size(); ++index) {
        const auto & current = *frames[index];
        const auto & body = *library_.definitions[current.definition];
        for (const auto & child : current.children) frames.push_back(&child);
        for (std::size_t port = 0; port < current.tensors.size(); ++port) {
            const auto & tensor = current.tensors[port];
            if (body.ports[port].use != PortUse::Data || !tensor || !tensor->external || call.storage.contains(tensor->storage)) continue;
            if (!tensor->writer) return invalid_action("unbound external input after batch binding", ErrorCode::internal);
            if (tensor->buffer.empty())
                return invalid_action("external writable tensor has no declared storage owner: " + current.site + ":" + body.ports[port].name);
            auto & storage = storages.try_emplace(tensor->storage, tensor->buffer, 0).first->second;
            storage.second = std::max(storage.second, tensor->version);
        }
    }

    // One native owner binds all views; reserve every mutation epoch before the next invocation reuses it.
    for (const auto & [storage, layout] : storages) {
        const auto & [name, last_version] = layout;
        auto & buffer = buffers_.try_emplace(name, StorageBinding{ group_ + "/buffer/" + name, 0 }).first->second;
        if (last_version >= std::numeric_limits<std::int64_t>::max() - buffer.version)
            return invalid_action("persistent buffer version exceeds int64", ErrorCode::overflow);
        call.storage.emplace(storage, buffer);
        buffer.version += last_version + 1;
    }
    return {};
}

Result<SelectionResult> NativeActionGraphs::select(std::string_view action, const StructuredValue & condition, const Parameters & parameters,
                                        const std::map<std::string, StateBindings> & state_inputs, const StructuredValue & work) const {
    auto normalized = NativeTemplates::condition(action, condition);
    if (!normalized) return std::unexpected(std::move(normalized.error()));
    auto selected = selection_.select_result(action, *normalized, parameters, state_inputs, work);
    if (!selected) return selected;
    const auto * entry = std::get_if<TemplateEntry>(&*selected);
    if (!entry) return selected;
    const auto & expected = library_.definitions[entry->frame.definition]->parameters;

    // Native descriptions include fixed parameters too; the shared selector already checks names and values.
    if (parameters.size() != expected.size()) return invalid_action("native action parameters differ from its template declaration");
    return selected;
}

Result<SelectionOutcome<std::map<std::string, TensorLayout>>> NativeActionGraphs::outputs(std::string_view action, const StructuredValue & condition,
                                                                const Parameters & parameters) const {
    auto selected = select(action, condition, parameters);
    if (!selected) return std::unexpected(std::move(selected.error()));
    if (auto * gap = std::get_if<SelectionGap>(&*selected)) return std::move(*gap);
    const auto & entry = std::get<TemplateEntry>(*selected);
    std::map<std::string, TensorLayout> result;
    const auto & ports = library_.definitions[entry.frame.definition]->ports;
    for (std::size_t index = 0; index < ports.size(); ++index) {
        const auto & port = ports[index];
        if (port.use != PortUse::Data || port.direction != Direction::Output) continue;
        result.emplace(port.name, entry.proof->geometry.ports[index]->layout);
    }
    return result;
}

Result<SelectionOutcome<CoarseGraph>> NativeActionGraphs::build(const ServingAction & action, const StructuredValue & bindings,
                                      std::vector<TemplateInterval> * origins, std::stop_token stop) {
    if (stop.stop_requested()) return std::unexpected(Diagnostic{ErrorCode::cancelled, "", "job cancelled"});
    if (action.task.group != group_) return invalid_action("action sent to another participant's graph provider");
    const auto state_inputs = worker_.state_inputs(bindings, action.work);
    if (!state_inputs) return std::unexpected(state_inputs.error());
    auto selected = select(action.name, action.condition, action.parameters, *state_inputs, action.work);
    if (!selected) return std::unexpected(std::move(selected.error()));
    if (auto * gap = std::get_if<SelectionGap>(&*selected)) {
        if (gap->structural) gap->structural->action_id = wire_ordinal(action.task.sequence);
        return std::move(*gap);
    }
    auto * entry = std::get_if<TemplateEntry>(&*selected);
    auto graph_work = action.work;
    if (auto bound = worker_.bind(entry->frame, instance_, graph_work); !bound) return std::unexpected(std::move(bound.error()));
    graph_work["bindings"] = bindings;

    const JsonCursor work(action.work, "/work");
    const auto live = work.read<std::set<std::size_t>>("live_batches");
    if (!live) return std::unexpected(live.error());
    std::erase_if(batches_, [&](const auto & batch) { return !live->contains(batch.first); });
    GraphInvocation call{ action.parameters, resources_, std::make_shared<const StructuredValue>(std::move(graph_work)),
                          group_ + "/action/" + std::to_string(action.task.sequence),
                          environment_, library_.domain, {} };
    call.stop = stop;
    if (!state_inputs->empty()) {
        const auto states = entry->frame.state_inputs();
        if (!states) return std::unexpected(states.error());
        for (const auto & [name, _] : *states) {
            const auto state = state_inputs->find(name);
            if (state == state_inputs->end()) return invalid_action("native graph has no selected state input: " + name);
            call.state_inputs.emplace(name, state->second);
        }
    }
    call.pools.emplace("local", group_);
    call.verified_pool_owners.emplace("local", group_);
    const auto pools = work.read_or("pools", std::map<std::string, std::string>{});
    if (!pools) return std::unexpected(pools.error());
    for (const auto & [name, owner] : *pools) {
        if (!call.pools.emplace(name, owner).second) return invalid_action("native action overrides its local KV pool");
    }
    auto live_signals = work.read_or("live_signals", std::set<std::string>{});
    if (!live_signals) return std::unexpected(std::move(live_signals.error()));
    signals_ = *std::move(live_signals);
    auto signals = work.read_or("signals", std::map<std::string, std::string>{});
    if (!signals) return std::unexpected(std::move(signals.error()));
    for (const auto & [_, signal] : *signals) {
        if (!signals_.contains(signal)) return invalid_action("native action refers to a released completion signal");
    }
    call.signals = *std::move(signals);
    auto live_values = work.read<std::set<std::string>>("live_values");
    if (!live_values) return std::unexpected(std::move(live_values.error()));
    values_ = *std::move(live_values);
    const auto inputs = work.field("values");
    if (!inputs) return std::unexpected(inputs.error());
    const auto explicit_inputs = bind_values(*entry, inputs->value(), Direction::Input, call);
    if (!explicit_inputs) return std::unexpected(explicit_inputs.error());
    const auto allocations = work.field("allocations");
    if (!allocations) return std::unexpected(allocations.error());
    if (auto outputs = bind_values(*entry, allocations->value(), Direction::Output, call); !outputs)
        return std::unexpected(outputs.error());
    const auto batch = work.field("batch");
    if (!batch) return std::unexpected(batch.error());
    std::optional<std::size_t> batch_id;
    if (!batch->value().is_null()) {
        const auto identity = batch->read<std::size_t>();
        if (!identity) return std::unexpected(identity.error());
        batch_id = *identity;
    }
    const std::map<std::string, StorageBinding> empty;
    const auto & fields = batch_id ? batches_[*batch_id] : empty;
    if (auto bound = bind_inputs(entry->frame, fields, *explicit_inputs, call); !bound)
        return std::unexpected(bound.error());
    if (auto buffers = bind_buffers(entry->frame, call); !buffers)
        return std::unexpected(buffers.error());
    auto graph = library_.instantiate(*entry, call, origins);
    if (!graph) return std::unexpected(std::move(graph.error()));
    if (action.name == "query") {
        const auto result = graph->scopes().front().port("caller.return", Direction::Output);
        if (!result) return std::unexpected(result.error());
    }
    for (const auto & port : graph->scopes().front().ports) {
        if (port.use != PortUse::Data || port.direction != Direction::Output) continue;
        const auto & tensor = *port.tensor;
        values_.insert(tensor.storage);
        if (batch_id) batches_.at(*batch_id).insert_or_assign(port.name, StorageBinding{tensor.storage, tensor.version});
    }
    return *std::move(graph);
}

Result<std::optional<SelectionGap>> NativeActionGraphs::probe(const ServingAction & action, const StructuredValue & bindings) const {
    const auto state = worker_.state_inputs(bindings, action.work);
    if (!state) return std::unexpected(state.error());
    auto selected = select(action.name, action.condition, action.parameters, *state, action.work);
    if (!selected) return std::unexpected(selected.error());
    auto * gap = std::get_if<SelectionGap>(&*selected);
    if (!gap || !gap->structural) return std::nullopt;
    gap->structural->action_id = wire_ordinal(action.task.sequence);
    return std::optional(std::move(*gap));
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
