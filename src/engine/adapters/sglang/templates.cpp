#include "core/contracts/json.hpp"

#include "adapters/sglang/templates.hpp"
#include "adapters/sglang/contract.hpp"

#include <algorithm>
#include <array>
#include <cstddef>
#include <map>
#include <optional>
#include <ranges>
#include <set>
#include <string>
#include <string_view>
#include <utility>
#include <vector>

#include "core/templates/production.hpp"

namespace prologue::sglang {

namespace {

Result<void> declare_payload_agreements(GraphScope & scope) {
    if (!scope.communication) return {};
    auto & group = *scope.communication;
    const auto rule = payload_rule(group.operation);
    if (!rule) return invalid_value("undeclared collective operation", "/communication/operation");
    const bool fixed_shape = *rule == PayloadRule::uniform;
    const bool expert = *rule == PayloadRule::expert;
    if (*rule == PayloadRule::p2p) return {};

    // Agreement uses observed ports; absent native geometry is not reconstructed from the enclosing model shape.
    group.agreements.clear();
    for (const auto & port : scope.ports) {
        if (!port.tensor || (port.use != PortUse::Data && port.use != PortUse::Metadata)) continue;
        if (expert && port.name != "hidden_states") continue;
        group.agreements.push_back({ port.name, port.direction, fixed_shape });
    }
    return {};
}

using NativeOperation = std::pair<std::string, std::string>;

NativeOperation native_operation(const TemplateLibrary & library, const TemplateEntry & entry) {
    return { entry.action, library.definitions.at(entry.frame.definition)->implementation };
}

bool batch_array(const TemplateEntry & entry) {
    if (entry.action != "batch_transform") return false;
    const auto * transform = entry.condition.find("transformation");
    const auto * operation = transform ? transform->find("operation") : nullptr;
    const auto * effect = transform ? transform->find("effect") : nullptr;
    return operation && effect && ((*operation == "merge" && *effect == "merge")
        || (*operation == "filter" && *effect == "subset"));
}

class ActionDeclarations {
public:
    using Lane = std::set<std::size_t>;

    explicit ActionDeclarations(const TemplateLibrary & library) : library_(library) {
        for (const auto & entry : library.entries) {
            operations_[native_operation(library, entry)].insert(entry.frame.resources.begin(), entry.frame.resources.end());
            const auto * owner = entry.condition.find("owner");
            if (entry.action == "batch_transform" || (entry.action == "segment" && owner && (*owner == "preparation" || *owner == "allocation")))
                foreground_.insert(entry.frame.resources.begin(), entry.frame.resources.end());
        }
    }

    const Lane * operation(const NativeOperation & family) const {
        const auto found = operations_.find(family);
        return found == operations_.end() ? nullptr : &found->second;
    }

    const Lane & foreground() const { return foreground_; }

    std::optional<std::vector<std::size_t>> bind(const ActionDeclarations & source, const TemplateEntry & entry, const Lane & lane) const {
        const auto & source_lane = batch_array(entry) ? source.foreground_ : source.operations_.at(native_operation(source.library_, entry));
        const auto source_streams = std::ranges::count_if(source_lane, [&](auto index) {
            return source.library_.resources.at(index).kind == ResourceKind::Stream;
        });
        const auto target_streams = std::ranges::count_if(lane, [&](auto index) {
            return library_.resources.at(index).kind == ResourceKind::Stream;
        });
        std::vector<std::size_t> bindings;
        for (const auto original : entry.frame.resources) {
            const auto & expected = source.library_.resources.at(original);
            std::vector<std::size_t> matches;
            for (const auto index : lane) {
                const auto & actual = library_.resources.at(index);

                // One observed operation lane can have different native stream roles in ordinary and PP workers.
                const bool foreground = expected.kind == ResourceKind::Stream && source_streams == 1 && target_streams == 1;
                if (actual.kind == expected.kind && actual.serial == expected.serial && (actual.role == expected.role || foreground))
                    matches.push_back(index);
            }
            if (matches.size() != 1) return std::nullopt;
            bindings.push_back(matches.front());
        }
        return bindings;
    }

private:
    const TemplateLibrary & library_;
    std::map<NativeOperation, Lane> operations_;
    Lane foreground_;
};

class ActionConditions {
public:
    explicit ActionConditions(const GraphBuilder & graph)
        : graph_(graph),
          children_(graph.scopes.size()),
          host_work_(graph.scopes.size()),
          other_work_(graph.scopes.size()) {
        for (std::size_t scope = 0; scope < graph.scopes.size(); ++scope) {
            if (const auto parent = graph.scopes[scope].info.parent) children_[*parent].push_back(scope);
        }
        for (const auto & work : graph.work) {
            const auto & resource = graph.resources[work.resource];
            if (work.kind == WorkKind::Host && resource.kind == ResourceKind::Thread && resource.role == "control") ++host_work_[work.scope];
            else other_work_[work.scope] = true;
        }
    }

    Result<StructuredValue> segment(std::size_t scope, const JsonCursor & segment) const {
        const auto & info = graph_.scopes[scope].info;
        const auto work_path = "/scopes/" + std::to_string(scope) + "/work";
        const auto continuation = JsonCursor(*info.work, work_path).field("continuation");
        if (!continuation) return std::unexpected(continuation.error());
        const auto owner = segment.read<std::string>("owner");
        if (!owner) return std::unexpected(owner.error());
        const auto declared_owner = continuation->read<std::string>("owner");
        if (!declared_owner) return std::unexpected(declared_owner.error());
        if (*declared_owner != *owner)
            return invalid_value("segment continuation names a different native owner: " + info.site);
        const auto returned_port = graph_.scopes[scope].port("call.return", Direction::Output);
        if (!returned_port) return std::unexpected(returned_port.error());
        const auto returned = (*returned_port)->event;
        if (std::ranges::any_of(graph_.scopes[scope].ports, [&](const auto & port) {
                return port.direction == Direction::Input && port.use == PortUse::Data && port.event == returned;
            }))
            return invalid_value("completed host reads require their own materialization action: " + info.site);
        StructuredValue condition{{"owner", *owner}};
        const auto host_only = segment.read_or("host_only", false);
        if (!host_only) return std::unexpected(host_only.error());
        if (*host_only) {
            if (auto status = validate_host(scope, graph_.scopes[scope].info.bindings.contains("prebuilt_map")); !status)
                return std::unexpected(std::move(status.error()));
            return condition;
        }

        // Capture and control already share these semantic cuts; observer scopes cannot redefine them.
        for (const auto name : { "entry", "exit" }) {
            auto boundary = continuation->read<std::string>(name);
            if (!boundary) return std::unexpected(std::move(boundary.error()));
            if (boundary->empty()) return invalid_value("segment has an unfinished native continuation: " + info.site,
                                                        append_json_pointer(continuation->pointer(), name));
            condition[name] = *std::move(boundary);
        }
        return condition;
    }

    Result<std::set<std::string>> bind_state(std::size_t scope, ScopeInfo & info) const {
        std::set<std::string> accesses;
        std::vector<std::size_t> pending{ scope };
        std::shared_ptr<StructuredValue> updated;

        // An action owns only its subtree; unrelated later actions cannot contribute request-state bindings.
        for (std::size_t position = 0; position < pending.size(); ++position) {
            const auto child = pending[position];
            if (child != scope && graph_.scopes[child].info.bindings.contains("prebuilt_member")) continue;
            for (const auto nested : children_[child]) pending.push_back(nested);
            for (const auto & access : graph_.scopes[child].slot_accesses) {
                const auto & value = access.value;
                accesses.insert(value.field + "/" + std::string(state_access_name(value.access)));

                // Background work must use the action's member binding, not a captured source request ID.
                const auto & work = updated ? *updated : *info.work;
                if (const auto member = work.find(value.members); member != nullptr) {
                    if (*member != value.requests)
                        return invalid_value("action children disagree on request-state member binding: " + value.members);
                    continue;
                }
                if (!updated) updated = std::make_shared<StructuredValue>(work);
                (*updated)[value.members] = value.requests;
            }
        }
        if (updated) info.work = std::move(updated);
        return accesses;
    }

    Result<void> validate(std::size_t scope, std::string_view action, const StructuredValue & condition) const {
        if (action == "query") {
            const auto port = graph_.scopes[scope].port("caller.return", Direction::Output);
            if (!port) return std::unexpected(port.error());
        }
        const auto * transformation = condition.find("transformation");
        const auto * effect = transformation ? transformation->find("effect") : nullptr;
        const auto * owner = condition.find("owner");
        const bool control_transform = action == "batch_transform" && effect && *effect == "control";
        const bool result_continuation = action == "segment" && owner && *owner == "result";
        if (control_transform || result_continuation) return validate_host(scope);
        return {};
    }

private:
    Result<void> validate_host(std::size_t scope, bool mapped_members = false) const {
        const auto & observed = graph_.scopes[scope];
        const bool host_ports = observed.ports.size() == 2 && std::ranges::all_of(observed.ports, [&](const auto & port) {
                                    const auto & resource = graph_.resources[graph_.events[port.event].resource];
                                    const bool host = (port.name == "call.enter" || port.name == "call.return") && resource.kind == ResourceKind::Thread
                                                      && resource.role == "control";
                                    return host && port.use == PortUse::Control && port.relation == Relation::Control && !port.tensor && !port.wait
                                           && !port.rendezvous && port.signal.empty();
                                });

        // A declared control continuation may share its CPU structure, never hidden device or state effects.
        const auto children_allowed = std::ranges::all_of(children_[scope], [&](std::size_t child) {
            return mapped_members && graph_.scopes[child].info.bindings.contains("prebuilt_member");
        });
        if ((!mapped_members && host_work_[scope] != 1) || other_work_[scope] || !children_allowed || !host_ports || observed.communication
            || !observed.kv_accesses.empty()
            || !observed.slot_accesses.empty())
            return invalid_value("host-only control fragment contains an undeclared execution boundary: " + observed.info.site);
        return {};
    }

    const GraphBuilder & graph_;
    std::vector<std::vector<std::size_t>> children_;
    std::vector<std::size_t> host_work_;
    std::vector<bool> other_work_;
};

} // namespace

Result<TemplateDeclarations> NativeTemplates::describe(CoarseGraph source) {
    auto graph = source.edit();
    if (!graph.environment) return invalid_value("source requires an environment", "/environment");
    const auto framework = JsonCursor(*graph.environment, "/environment").read<std::string>("framework");
    if (!framework) return std::unexpected(framework.error());
    if (*framework != "sglang") return invalid_value("source framework has no SGLang template recipe", "/environment/framework");
    const ActionConditions conditions(graph);
    std::vector<EntrySpecification> entries;
    std::map<std::size_t, std::map<std::string, std::size_t>> transfer_peers;

    // Read initialized parent implementations before deriving the parent's own expert-call binding.
    for (std::size_t scope = graph.scopes.size(); scope-- > 0;) {
        auto & observed = graph.scopes[scope];
        const auto binding_path = "/scopes/" + std::to_string(scope) + "/bindings";
        if (!observed.info.bindings.is_object()) return invalid_value("expected an object", binding_path);
        const auto & communication = observed.communication;
        if (observed.info.role == "expert_compute" || (communication && (communication->operation == "dispatch" || communication->operation == "combine"))) {
            if (!observed.info.parent)
                return invalid_value("expert or collective scope requires a parent", "/scopes/" + std::to_string(scope) + "/parent");
            const auto parent = *observed.info.parent;
            const auto & owner = graph.scopes[parent].info;
            const auto implementation = JsonCursor(owner.bindings, "/scopes/" + std::to_string(parent) + "/bindings")
                .as<StructuredValue::SortedObject>("local_implementation");
            if (!implementation) return std::unexpected(implementation.error());
            observed.info.bindings["local_implementation"] = **implementation;
        }
    }

    for (std::size_t scope = 0; scope < graph.scopes.size(); ++scope) {
        if (auto declared = declare_payload_agreements(graph.scopes[scope]); !declared)
            return std::unexpected(std::move(declared.error()));
        auto & info = graph.scopes[scope].info;
        const auto bindings = std::move(info.bindings);
        const auto scope_path = "/scopes/" + std::to_string(scope);
        const JsonCursor binding(bindings, scope_path + "/bindings");
        const auto declared_bindings = binding.as<StructuredValue::SortedObject>();
        if (!declared_bindings) return std::unexpected(declared_bindings.error());

        // Entry selection is separate from per-worker model and collective bindings.
        constexpr auto worker_fields = std::to_array<std::string_view>({"weights", "collective_group", "local_implementation", "required_peers",
            "rebinding", "participant_role", "direction", "prebuilt_map", "prebuilt_member"});
        StructuredValue::SortedObject retained;
        for (const auto & [name, value] : **declared_bindings)
            if (std::ranges::find(worker_fields, name) != std::end(worker_fields)) retained.emplace(name, value);
        info.bindings = std::move(retained);

        if (info.role == "kv_transfer") {
            std::set<std::string> peers;
            for (const auto & access : graph.scopes[scope].kv_accesses) {
                if (access.value.access == StateAccess::Write) peers.insert(access.value.pool);
            }
            for (const auto & access : graph.scopes[scope].slot_accesses) {
                if (access.value.access == StateAccess::Write) peers.insert(access.value.pool);
            }
            if (!peers.empty()) {
                if (peers.size() != 1) return invalid_value("native transport service requires one destination pool");
                if (!info.parent) return invalid_value("native transport scope requires a parent", scope_path + "/parent");
                auto & ordered = transfer_peers[*info.parent];
                const auto position = ordered.try_emplace(*peers.begin(), ordered.size()).first->second;
                info.bindings["state_input"] = std::string(graph.scopes[scope].kv_accesses.empty() ? "slot/" : "kv/") + std::to_string(position);
            }
        }

        // Native selection can run between PD caller segments while remaining an independently submitted action.
        const auto action = binding.read_or("action", false);
        if (!action) return std::unexpected(action.error());
        if (scope == 0 || !(info.role == "segment" || *action || (info.parent == 0 && info.role != "invocation"))) continue;
        if (auto valid = require_action(info.role); !valid) return std::unexpected(std::move(valid.error()));

        if (!info.work) return invalid_value("expected an object", scope_path + "/work");
        const auto phase = JsonCursor(*info.work, scope_path + "/work").read_or("phase", std::string("idle"));
        if (!phase) return std::unexpected(phase.error());
        StructuredValue condition{{"phase", *phase}};
        auto accesses = conditions.bind_state(scope, info);
        if (!accesses) return std::unexpected(std::move(accesses.error()));
        condition["state_accesses"] = *std::move(accesses);
        if (bindings.contains("condition")) {
            const auto facts = binding.as<StructuredValue::SortedObject>("condition");
            if (!facts) return std::unexpected(facts.error());
            for (const auto & [key, value] : **facts) condition[key] = value;
        }
        if (info.role == "segment") {
            const auto declaration = binding.field("segment");
            if (!declaration) return std::unexpected(declaration.error());
            const auto segment = conditions.segment(scope, *declaration);
            if (!segment) return std::unexpected(segment.error());
            for (const auto & [key, value] : segment->members()) condition[key] = value;
        }
        const auto bind_stream = [&](std::string_view name) -> Result<void> {
            const auto context = JsonCursor(*info.work, scope_path + "/work").field("context");
            if (!context) return std::unexpected(context.error());
            auto stream = context->read<std::string>(name);
            if (!stream) return std::unexpected(std::move(stream.error()));
            condition["stream"] = *std::move(stream);
            return {};
        };
        if (info.role == "signal_wait") {
            const auto device = binding.read<bool>("device_wait");
            if (!device) return std::unexpected(device.error());
            condition["device_wait"] = *device;
            if (*device) if (auto stream = bind_stream("wait_stream"); !stream) return std::unexpected(std::move(stream.error()));
        }
        if (info.role == "signal_record")
            if (auto stream = bind_stream("record_stream"); !stream) return std::unexpected(std::move(stream.error()));
        if (info.role == "stream_wait" || info.role == "gather") {
            const auto field = info.role == "stream_wait" ? "streams" : "collective";
            const auto value = binding.as<StructuredValue::SortedObject>(field);
            if (!value) return std::unexpected(value.error());
            condition[field] = **value;
        }
        if (info.role == "transfer_send" || info.role == "transfer_receive") {
            auto dtype = binding.read<std::string>("dtype");
            if (!dtype) return std::unexpected(std::move(dtype.error()));
            condition["dtype"] = *std::move(dtype);
        }

        auto normalized = NativeTemplates::condition(info.role, std::move(condition));
        if (!normalized) return std::unexpected(std::move(normalized.error()));
        if (auto checked = conditions.validate(scope, info.role, *normalized); !checked)
            return std::unexpected(std::move(checked.error()));
        entries.push_back({scope, info.role, *std::move(normalized)});
    }
    for (const auto & [scope, peers] : transfer_peers) {
        std::vector<std::string> order(peers.size());
        auto pools = StructuredValue::object();
        for (const auto & [peer, position] : peers) {
            order[position] = peer;
            pools[peer] = peer;
        }

        // Local expansion receives endpoint identities and order, never target byte geometry or graph bodies.
        auto & info = graph.scopes[scope].info;
        auto work = *info.work;
        work["bindings"] = {{ "transport_order", order }};
        work["pools"] = std::move(pools);
        info.work = std::make_shared<const StructuredValue>(std::move(work));
    }
    auto frozen = std::move(graph).freeze();
    if (!frozen) return std::unexpected(std::move(frozen.error()));
    return TemplateDeclarations{*std::move(frozen), std::move(entries)};
}

Result<ObservedTemplateWork> NativeTemplates::observed_work(const TemplateDeclarations & source) {
    const auto & [graph, entries] = source;
    std::vector<TemplateInterval> origins;
    auto domain = NativeTemplates::domain(*graph.environment());
    if (!domain) return std::unexpected(std::move(domain.error()));
    auto observed = TemplateCompiler::extract(graph, entries, *std::move(domain), &origins);

    // Each cost belongs to the implementation that actually ran at this position in the graph.
    if (!observed) return std::unexpected(std::move(observed.error()));
    if (auto valid = observed->validate_observations(); !valid) return std::unexpected(std::move(valid.error()));
    return ObservedTemplateWork{std::move(observed->domain), std::move(observed->definitions), std::move(origins)};
}

Result<TemplateLibrary> NativeTemplates::compile(const TemplateDeclarations & source) {
    const auto & [graph, entries] = source;
    const auto environment = StructuredValue(*graph.environment());
    auto domain = NativeTemplates::domain(environment);
    if (!domain) return std::unexpected(std::move(domain.error()));
    auto library = TemplateCompiler::extract(graph, entries, *std::move(domain));

    if (!library) return library;
    // All candidate libraries belong to one initialized model/layout; PD mode and capacity remain caller-owned.
    library->local_domain = StructuredValue::object();
    const JsonCursor env(environment, "/environment");
    for (const auto field : {"framework", "device", "torch"}) {
        auto value = env.read<std::string>(field);
        if (!value) return std::unexpected(std::move(value.error()));
        library->local_domain[field] = *std::move(value);
    }

    // A declared key is authoritative. Existing recordings declare their runtime by a single versioned extension.
    const auto declared_key = env.read_or("runtime_domain_key", std::string{});
    if (!declared_key) return std::unexpected(declared_key.error());
    const auto & fields = environment.members();
    auto extensions = fields | std::views::filter([&declared_key](const auto & field) {
        return (declared_key->empty() ? field.first.starts_with("torch_") : field.first == *declared_key)
            && std::holds_alternative<std::string>(field.second.value);
    });
    if (std::ranges::distance(extensions) != 1) return invalid_value("expected one accelerator runtime version");
    const auto & [key, version] = *extensions.begin();
    library->local_domain[key] = version;

    const auto implementation = env.field("implementation");
    if (!implementation) return std::unexpected(implementation.error());
    const auto model = implementation->as<StructuredValue::SortedObject>("model");
    if (!model) return std::unexpected(model.error());
    library->local_domain["model"] = **model;
    for (const auto field : {"dtype", "load_format", "framework_revision"}) {
        auto value = implementation->read<std::string>(field);
        if (!value) return std::unexpected(std::move(value.error()));
        library->local_domain[field] = *std::move(value);
    }
    auto layout = implementation->read_or("expert_layout", StructuredValue{});
    if (!layout) return std::unexpected(std::move(layout.error()));
    library->local_domain["expert_layout"] = *std::move(layout);
    auto layers = env.read_or("expert_layers", StructuredValue::array());
    if (!layers) return std::unexpected(std::move(layers.error()));
    library->local_domain["expert_layers"] = *std::move(layers);
    const auto parallel = env.field("parallel");
    if (!parallel) return std::unexpected(parallel.error());
    for (const auto field : {"logical_tp", "logical_pp", "logical_ep"}) {
        auto value = parallel->read<std::int64_t>(field);
        if (!value) return std::unexpected(std::move(value.error()));
        library->local_domain[field] = *value;
    }
    if (auto collected = library->collect_local_implementations(); !collected) return std::unexpected(std::move(collected.error()));
    if (auto valid = library->validate(); !valid) return std::unexpected(std::move(valid.error()));
    return library;
}

Result<void> NativeTemplates::qualify_action(std::string_view action, const StructuredValue & facts,
                                             const StructuredValue & work) {
    if (auto known = require_action(action); !known) return known;
    if (auto checked = condition(action, facts); !checked) return std::unexpected(checked.error());
    const JsonCursor conditions(facts, "/condition");
    if (const auto * phase = facts.find("phase"); phase && !phase->is_type<std::string>())
        return invalid_value("phase must be a string", "/condition/phase");
    if (facts.contains("state_accesses")) {
        if (auto accesses = conditions.read<std::vector<std::string>>("state_accesses"); !accesses)
            return std::unexpected(accesses.error());
    }
    bool pd_query = false;
    if (action == "query") {
        const auto query = conditions.read<std::string>("query");
        if (!query) return std::unexpected(query.error());
        pd_query = *query == "transport";
    }
    const JsonCursor row(work, "/work");
    const auto members = admitted_members(work);
    if (!members) return std::unexpected(members.error());
    for (std::size_t index = 0; index < members->size(); ++index) {
        const auto pointer = "/work/members/" + std::to_string(index);
        if (auto features = member_parameters((*members)[index], pointer); !features)
            return std::unexpected(features.error());
    }
    for (const auto field : {"values", "allocations"}) {
        auto bindings = row.as<StructuredValue::SortedObject>(field);
        if (!bindings) return std::unexpected(bindings.error());
        for (const auto & [name, value] : **bindings) {
            const JsonCursor binding(value, append_json_pointer(append_json_pointer(row.pointer(), field), name));
            if (auto identity = binding.read<std::string>("identity"); !identity) return std::unexpected(identity.error());
            if (auto version = binding.read<std::size_t>("version"); !version) return std::unexpected(version.error());
        }
    }
    if (auto batches = row.read<std::set<std::size_t>>("live_batches"); !batches) return std::unexpected(batches.error());
    if (auto values = row.read<std::set<std::string>>("live_values"); !values) return std::unexpected(values.error());
    if (auto signals = row.read_or("live_signals", std::set<std::string>{}); !signals) return std::unexpected(signals.error());
    if (auto signals = row.read_or("signals", std::map<std::string, std::string>{}); !signals) return std::unexpected(signals.error());
    if (auto pools = row.read_or("pools", std::map<std::string, std::string>{}); !pools) return std::unexpected(pools.error());
    if (auto batch = row.field("batch"); !batch) return std::unexpected(batch.error());
    else if (!batch->value().is_null()) {
        if (auto id = batch->read<std::size_t>(); !id) return std::unexpected(id.error());
    }
    if (pd_query || work.contains("pd_transition")) {
        const auto transition = row.read<std::string>("pd_transition");
        if (!transition) return std::unexpected(transition.error());
        if (!pd_query || (*transition != "kv_ready" && *transition != "kv_success"))
            return invalid_value("invalid PD poll transition", "/work/pd_transition");
        const auto request = row.field("context").and_then([](const auto & ctx) { return ctx.field("request"); });
        if (!request) return std::unexpected(request.error());
        if (auto id = request->read<std::string>("id"); !id) return std::unexpected(id.error());
    }
    return {};
}

Result<StructuredValue> NativeTemplates::condition(std::string_view action, StructuredValue facts) {
    if (!facts.is_object()) return invalid_value("expected native action condition object", "/condition");
    constexpr std::array<std::string_view, 7> resource_calls{
        "eviction", "cache.finished", "cache.unfinished", "pages.free", "pages.flush", "pages.sort", "slots.free"
    };

    const bool scalar_read = action == "query" && facts.contains("read");
    bool resource_phase = false, prebuilt = false, result = false;
    if (action == "segment") {
        auto parsed = JsonCursor(facts, "/condition").read<std::string>("owner");
        if (!parsed) return std::unexpected(parsed.error());
        resource_phase = std::ranges::find(resource_calls, *parsed) != resource_calls.end();
        prebuilt = *parsed == "prebuilt_commit" || *parsed == "prebuilt_result";
        result = *parsed == "result";
    }
    if (scalar_read || resource_phase || prebuilt || result) {
        StructuredValue::SortedObject condition;
        for (auto & [key, value] : facts.members()) {
            if (((scalar_read || resource_phase) && key == "phase") ||
                (prebuilt && key == "state_accesses") || (result && (key == "entry" || key == "exit"))) continue;
            condition.emplace(key, std::move(value));
        }
        return StructuredValue(std::move(condition));
    }
    if (action != "batch_transform") return facts;
    const auto transformation = JsonCursor(facts, "/condition").field("transformation");
    if (!transformation) return std::unexpected(transformation.error());
    auto outcome = transformation->read<std::string>("outcome");
    if (!outcome) return std::unexpected(std::move(outcome.error()));
    const auto operation = transformation->read<std::string>("operation");
    if (!operation) return std::unexpected(operation.error());

    // Native filter returns before tensor operations for both empty and unchanged membership.
    const bool control_only = *operation == "filter" && (*outcome == "empty" || *outcome == "unchanged");
    auto projected = StructuredValue::object();
    for (const auto & [key, value] : transformation->value().members())
        if (key != "outcome") projected.members().emplace(key, value);
    projected["effect"] = control_only ? "control" : *outcome;
    facts["transformation"] = std::move(projected);
    return facts;
}

Result<StructuredValue> NativeTemplates::domain(const StructuredValue & environment) {
    const JsonCursor cursor(environment, "/environment");
    const auto framework = cursor.read<std::string>("framework");
    if (!framework) return std::unexpected(framework.error());
    if (*framework != "sglang") return invalid_value("target framework has no SGLang implementation domain");
    const auto revision = cursor.field("implementation").and_then([](const JsonCursor & implementation) {
        return implementation.field("framework_revision").and_then([](const JsonCursor & node) { return node.as<std::string>(); });
    });
    if (!revision) return std::unexpected(revision.error());
    if ((**revision).empty()) return invalid_value("SGLang implementation domain requires its upstream revision");
    const auto parallel = cursor.field("parallel");
    if (!parallel) return std::unexpected(parallel.error());
    if (!parallel->value().is_object()) return invalid_value("expected an object", parallel->pointer());
    if (parallel->value().contains("rank")) {
        const auto rank = parallel->read<std::int64_t>("rank");
        if (!rank) return std::unexpected(rank.error());
    }

    // Placement and initial state are target bindings; implementation and worker layout still require matching evidence.
    auto result = StructuredValue::object();
    for (const auto & [name, value] : environment.members()) {
        if (name != "device_index" && name != "initial_state" && name != "closure" &&
            name != "pool_generations" && name != "parallel") result.members().emplace(name, value);
    }
    auto & workers = result["parallel"] = StructuredValue::object();
    for (const auto & [name, value] : parallel->value().members())
        if (name != "rank") workers.members().emplace(name, value);
    return result;
}

Result<StructuredValue> link_serving_libraries(std::map<std::size_t, TemplateLibrary> & libraries) {
    struct Candidate {
        std::size_t source;
        std::size_t entry;
    };
    std::map<StructuredValue, std::vector<Candidate>> candidates;
    std::map<std::size_t, StructuredValue> domains;
    std::map<std::size_t, ActionDeclarations> declarations;
    for (const auto & [index, library] : libraries) {
        // The initialized implementation stays fixed; an operation's closed ABI qualifies reuse across worker layouts.
        const JsonCursor domain(library.domain, "/domain");
        const auto implementation = domain.as<StructuredValue::SortedObject>("implementation");
        if (!implementation) return std::unexpected(implementation.error());
        auto environment = StructuredValue::object();
        for (const auto & [name, value] : library.domain.members())
            if (name != "worker_roles" && name != "kv_peers" && name != "parallel" && name != "kv_layout" &&
                name != "expert_layers" && name != "implementation") environment.members().emplace(name, value);
        StructuredValue::SortedObject projected;
        for (const auto & [name, value] : **implementation)
            if (name != "disaggregation_mode" && name != "expert_layout") projected.emplace(name, value);
        environment["implementation"] = std::move(projected);
        domains.emplace(index, environment);

        // Imported entries cannot authorize more native methods or change the recipient's original lane declarations.
        declarations.try_emplace(index, library);
        for (std::size_t entry = 0; entry < library.entries.size(); ++entry) candidates[environment].push_back({ index, entry });
    }

    auto imports = StructuredValue::array();
    for (auto & [index, library] : libraries) {
        const auto found = candidates.find(domains.at(index));
        if (found == candidates.end()) continue;
        const auto & declared = declarations.at(index);
        TemplateLeafImports leaves(library);
        for (const auto & candidate : found->second) {
            if (candidate.source == index) continue;
            const auto & source = libraries.at(candidate.source);
            const auto & call = source.entries.at(candidate.entry);
            const auto & body = source.definitions.at(call.frame.definition);
            const auto * lane = declared.operation(native_operation(source, call));

            // Device-side layout stays worker-specific; declared member arrays and closed native CPU residuals can cross it.
            if (source.domain != library.domain && !batch_array(call)
                && (lane == nullptr || !std::ranges::all_of(body->work, [](const auto & work) { return work.kind == WorkKind::Host; })))
                continue;

            // A control-only observation of filter does not declare its tensor branch; member arrays use the foreground ABI.
            const auto & resources = !batch_array(call) && lane ? *lane : declared.foreground();
            const auto bindings = declared.bind(declarations.at(candidate.source), call, resources);
            if (!bindings) continue;
            bool classes_match = bindings->size() == body->resources.size();
            for (std::size_t slot = 0; classes_match && slot < bindings->size(); ++slot)
                classes_match = body->resources[slot] == static_cast<const ResourceClass &>(library.resources.at(bindings->at(slot)));
            if (!classes_match) continue;
            const auto entry = leaves.add(body, call, *bindings, source.resources);
            if (!entry) return std::unexpected(entry.error());
            if (*entry) {
                const auto recipient = StructuredValue::checked_integer(index, "/imports/recipient");
                if (!recipient) return std::unexpected(recipient.error());
                const auto origin = StructuredValue::checked_integer(candidate.source, "/imports/source");
                if (!origin) return std::unexpected(origin.error());
                imports.push_back({{"recipient", *recipient}, {"entry", wire_ordinal(**entry)}, {"source", *origin},
                                   {"source_entry", wire_ordinal(candidate.entry)} });
            }
        }
    }
    std::vector<TemplateLibrary *> sources;
    for (auto & [_, library] : libraries) sources.push_back(&library);
    if (auto linked = TemplateLibrary::link_local_implementations(sources); !linked)
        return std::unexpected(std::move(linked.error()));
    return imports;
}

} // namespace prologue::sglang
