#include "core/templates/library.hpp"

#include <algorithm>
#include <map>
#include <set>
#include <stdexcept>
#include <tuple>
#include <utility>

#include "core/graph/dependency_order.hpp"
#include "core/templates/selection.hpp"

namespace prologue {
namespace {

void variables(const auto & expression, const std::set<std::string> & parameters) {
    for (const auto & name : expression.variables()) {
        if (!parameters.contains(name)) throw std::invalid_argument("template expression uses an undeclared parameter: " + name);
    }
}

void reference(const TemplateDefinition & owner, const TemplateReference & endpoint) {
    if (endpoint.imported) {
        if (endpoint.child || endpoint.event >= owner.imports.size()) throw std::invalid_argument("invalid imported template endpoint");
        return;
    }
    if (endpoint.child) {
        const auto & callee = owner.children.at(*endpoint.child).contract;
        if (endpoint.event >= callee.exports.size()) throw std::invalid_argument("undefined child interface endpoint");
    }
    else if (endpoint.event >= owner.events.size()) throw std::invalid_argument("undefined local template endpoint");
}

void observed_frame(const TemplateLibrary & library, const TemplateFrame & bindings, Parameters parameters, std::span<const BatchMember> members);

std::size_t row_port(const TemplateDefinition & body, std::string_view name, Direction direction) {
    const auto found = std::ranges::find_if(body.ports, [&](const auto & port) { return port.direction == direction && port.name == name; });
    if (found == body.ports.end() || !found->tensor) throw std::invalid_argument("template row call requires tensor port " + std::string(name));
    return static_cast<std::size_t>(found - body.ports.begin());
}

TemplateInterface frame(const TemplateLibrary & library, const TemplateFrame & bindings, std::map<std::string, std::string> & buffers,
                        std::vector<std::size_t> & path, std::vector<const TemplateFrame *> & owners) {
    owners.push_back(&bindings);
    const auto & definition = *library.definitions.at(bindings.definition);
    variables(bindings.guard, definition.parameters);
    if (bindings.resources.size() != definition.resources.size() || bindings.tensors.size() != definition.ports.size()
        || bindings.children.size() != definition.children.size() || bindings.constants.size() != definition.fixed.size()
        || bindings.state.kv.size() != definition.kv_accesses.size() || bindings.state.slots.size() != definition.slot_accesses.size())
        throw std::invalid_argument("template frame does not match its definition");

    if (bindings.communication) {
        bindings.communication->validate();
        for (const auto & field : bindings.communication->agreements) {
            const auto found =
                std::ranges::find_if(definition.ports, [&](const auto & port) { return port.name == field.port && port.direction == field.direction; });
            if (found == definition.ports.end() || !found->tensor || (found->use != PortUse::Data && found->use != PortUse::Metadata))
                throw std::invalid_argument("template communication payload agreement requires a tensor port");
        }
    }
    const auto rendezvous = std::ranges::count_if(definition.ports, [](const auto & port) { return port.rendezvous.has_value(); });
    if (rendezvous != (bindings.communication ? 1 : 0)) throw std::invalid_argument("template communication binding differs from its ports");
    for (const auto & name : definition.fixed) bindings.constants.at(name);
    if (bindings.state_input && bindings.state_input->empty()) throw std::invalid_argument("template state input has no name");
    for (const auto & binding : bindings.state.kv) {
        if (binding.pool.empty() || binding.layer < 0) throw std::invalid_argument("template KV binding requires a pool and nonnegative layer");

        binding.slice.validate();
    }
    for (const auto & pool : bindings.state.slots) {
        if (pool.empty()) throw std::invalid_argument("template slot binding has no pool");
    }
    for (std::size_t index = 0; index < bindings.resources.size(); ++index) {
        const auto & resource = library.resources.at(bindings.resources[index]);
        const auto & slot = definition.resources[index];
        if (resource.kind != slot.kind || resource.role != slot.role || resource.serial != slot.serial)
            throw std::invalid_argument("template frame binds an incompatible resource");
    }
    for (std::size_t port = 0; port < definition.ports.size(); ++port) {
        if (bindings.tensors[port].has_value() != definition.ports[port].tensor.has_value())
            throw std::invalid_argument("template tensor binding is missing or unexpected");
        if (bindings.tensors[port]) {
            const auto & tensor = *bindings.tensors[port];

            if (tensor.value.empty() || tensor.storage.empty() || tensor.version < 0) throw std::invalid_argument("invalid template tensor binding");
            if (!tensor.buffer.empty()) {
                if (!tensor.external) throw std::invalid_argument("persistent buffer cannot be an invocation-local allocation");
                const auto [found, inserted] = buffers.emplace(tensor.buffer, tensor.storage);
                if (!inserted && found->second != tensor.storage) throw std::invalid_argument("persistent buffer name refers to different template storages");
                for (const auto & [name, storage] : buffers) {
                    if (storage == tensor.storage && name != tensor.buffer) throw std::invalid_argument("template storage has conflicting persistent owners");
                }
            }
            if (tensor.writer) {

                // An absolute writer inside the chosen branch must resolve in that branch's own call tree.
                const auto common = std::ranges::mismatch(path, *tensor.writer);
                const auto * owner = owners.at(static_cast<std::size_t>(common.in1 - path.begin()));
                for (auto child = common.in2; child != tensor.writer->end(); ++child) owner = &owner->children.at(*child);
            }
        }
    }
    std::map<std::string, std::pair<std::string, std::set<std::size_t>>> row_writers;
    for (std::size_t child = 0; child < definition.children.size(); ++child) {
        path.push_back(child);
        const auto child_interface = frame(library, bindings.children[child], buffers, path, owners);
        if (const auto & row = definition.children[child].row) {
            const auto & callee = bindings.children[child];
            const auto & body = *library.definitions[callee.definition];
            const auto packed = row_port(definition, row->parent_port, Direction::Output);
            const auto source = row_port(body, row->source_port, Direction::Input);
            const auto destination = row_port(body, row->destination_port, Direction::Output);
            const auto & target = *callee.tensors[destination];
            const auto & parent_port = definition.ports[packed];
            const auto & output = body.ports[destination];
            const auto & storage = callee.tensors[source]->storage;
            auto & [source_storage, members] = row_writers.try_emplace(row->parent_port, storage, std::set<std::size_t>{}).first->second;
            if (!parent_port.tensor->packing || parent_port.use != PortUse::Data || output.use != PortUse::Data
                || output.tensor->dtype != parent_port.tensor->dtype || target.storage != bindings.tensors[packed]->storage || target.writer != path
                || source_storage != storage || !members.insert(row->member).second)
                throw std::invalid_argument("invalid template row writer at " + callee.site);
        }
        path.pop_back();
        if (child_interface != definition.children[child].contract) throw std::invalid_argument("child implementation differs from the caller interface");
    }
    const auto interface = library.call_interface(bindings);
    owners.pop_back();
    for (const auto & alternative : bindings.alternatives) {
        if (path.empty()) throw std::invalid_argument("root observations belong to action entries");
        if (frame(library, alternative.frame, buffers, path, owners) != interface)
            throw std::invalid_argument("measured child changes the caller interface at " + bindings.site);
        const auto members = alternative.input.members();
        observed_frame(library, alternative.frame, alternative.input.parameters, members);
    }
    return interface;
}

void observed_frame(const TemplateLibrary & library, const TemplateFrame & bindings, Parameters parameters, std::span<const BatchMember> members) {
    const auto & definition = *library.definitions[bindings.definition];
    parameters = bindings.bind(definition, std::move(parameters));
    if (bindings.guard.evaluate(parameters) == 0) throw std::invalid_argument("local template guard contradicts its source at " + bindings.site);
    for (std::size_t child = 0; child < definition.children.size(); ++child) {
        auto bound = definition.children[child].bind(parameters, members);
        observed_frame(library, bindings.children[child], std::move(bound.parameters), bound.members);
    }
}

// Imports alias caller events, so only a complete root tree has a physical schedule.
void validate_schedule(const TemplateLibrary & library, std::span<const TemplateFrame * const> lineage, std::span<const std::size_t> path,
                       std::optional<std::size_t> replacement = {}) {
    struct Scope {
        const TemplateFrame * frame;
        const TemplateDefinition * body;
        std::size_t parent;
        std::size_t call;
        std::size_t first_event = 0;
        std::size_t first_child = 0;
    };
    const auto body = [&](const TemplateFrame & frame) {
        return library.definitions[&frame == lineage.back() && replacement ? *replacement : frame.definition].get();
    };
    std::vector<Scope> scopes{
        { lineage.front(), body(*lineage.front()), 0, 0 }
    };
    std::vector<GraphEvent> events;
    std::size_t next = 0;
    for (std::size_t index = 0; index < scopes.size(); ++index) {
        const auto * current = scopes[index].frame;
        const auto & definition = *scopes[index].body;
        scopes[index].first_event = events.size();
        scopes[index].first_child = scopes.size();
        for (const auto slot : definition.events) events.push_back({ index, current->resources[slot] });
        for (std::size_t child = 0; child < definition.children.size(); ++child) {
            const auto * selected = &current->children[child];
            if (next < path.size() && current == lineage[next] && child == path[next]) selected = lineage[++next];
            scopes.push_back({ selected, body(*selected), index, child });
        }
    }

    const auto event = [&](std::size_t scope, TemplateReference ref) {
        for (;;) {
            const auto & node = scopes[scope];
            if (ref.imported) {
                scope = node.parent;
                ref = scopes[scope].body->children[node.call].imports[ref.event];
            }
            else if (ref.child) {
                scope = node.first_child + *ref.child;
                ref = scopes[scope].body->exports[ref.event];
            }
            else return node.first_event + ref.event;
        }
    };
    std::vector<GraphWork> work;
    std::vector<GraphEdge> edges;
    for (std::size_t index = 0; index < scopes.size(); ++index) {
        const auto & scope = scopes[index];
        for (const auto & piece : scope.body->work)
            work.push_back({ index, scope.frame->resources[piece.resource], piece.kind, event(index, piece.start), event(index, piece.finish) });
        for (const auto & edge : scope.body->edges) edges.push_back({ event(index, edge.source), event(index, edge.target), edge.kind });
    }
    prologue::validate_schedule(library.resources, events, work, edges);
}

void visit_schedules(const TemplateFrame & current, std::vector<const TemplateFrame *> & lineage, std::vector<std::size_t> & path, bool branch,
                     const auto & visit) {
    lineage.push_back(&current);
    visit(branch);
    for (std::size_t child = 0; child < current.children.size(); ++child) {
        path.push_back(child);
        visit_schedules(current.children[child], lineage, path, false, visit);
        path.pop_back();
    }
    lineage.pop_back();
    for (const auto & alternative : current.alternatives) visit_schedules(alternative.frame, lineage, path, true, visit);
}

} // namespace

SharedTemplateDefinition TemplateDefinition::freeze(TemplateDefinition definition) {
    definition.validate();
    return std::make_shared<const TemplateDefinition>(std::move(definition));
}

void TemplateDefinition::validate() const {
    const auto & definition = *this;
    if (definition.role.empty() || !std::ranges::includes(definition.parameters, definition.fixed))
        throw std::invalid_argument("invalid template role or fixed parameters");
    for (const auto & resource : definition.resources) {
        if (resource.role.empty() || (resource.kind != ResourceKind::Service && !resource.serial))
            throw std::invalid_argument("invalid template resource slot");
    }
    for (const auto resource : definition.events) definition.resources.at(resource);
    for (const auto resource : definition.imports) definition.resources.at(resource);

    // Shared callers constrain interfaces; the finite frame tree owns concrete implementation choices.
    for (const auto & child : definition.children) {
        const auto & callee = child.contract;
        if (callee.role.empty() || !std::ranges::includes(callee.parameters, callee.fixed))
            throw std::invalid_argument("invalid child interface role or fixed parameters");
        for (const auto slot : callee.boundaries) callee.resources.at(slot);
        for (const auto endpoint : callee.imports) callee.boundaries.at(endpoint);
        for (const auto endpoint : callee.exports) callee.boundaries.at(endpoint);
        for (const auto & [source, target] : callee.causality) {
            callee.boundaries.at(source);
            callee.boundaries.at(target);
            if (source == target) throw std::invalid_argument("child interface has cyclic boundary causality");
        }
        if (child.imports.size() != callee.imports.size() || child.arguments.size() != callee.parameters.size() - callee.fixed.size())
            throw std::invalid_argument("template call arguments or imports are incomplete");
        for (const auto & [name, expression] : child.arguments) {
            if (!callee.parameters.contains(name) || callee.fixed.contains(name))
                throw std::invalid_argument("template call overrides a fixed or unknown parameter");
            if (child.row) variables(expression, { "context_tokens", "new_tokens" });
            else variables(expression, definition.parameters);
        }
    }

    for (const auto & piece : definition.work) {
        definition.resources.at(piece.resource);
        if (piece.kind == WorkKind::Wait || piece.kind == WorkKind::Boundary) throw std::invalid_argument("template charges a wait or pure boundary");
        if (piece.copy) {
            for (const auto & extent : piece.copy->tensor.shape) variables(extent, definition.parameters);
        }
        reference(definition, piece.start);
        reference(definition, piece.finish);
    }
    for (const auto & endpoint : definition.exports) {

        // Export resolution descends only; an imported alias could create a caller/callee reference cycle.
        if (endpoint.imported) throw std::invalid_argument("template cannot re-export an imported endpoint");
        reference(definition, endpoint);
    }
    for (const auto & edge : definition.edges) {
        reference(definition, edge.source);
        reference(definition, edge.target);
    }
    for (const auto & access : definition.slot_accesses) {
        if (access.field.empty() || access.members.empty()) throw std::invalid_argument("template slot access has an incomplete binding");
        if (!access.publication.empty() && access.access != StateAccess::Write)
            throw std::invalid_argument("only template slot writes can declare a replicated publication");
        reference(definition, access.start);
        reference(definition, access.finish);
    }
    for (const auto & access : definition.kv_accesses) {
        reference(definition, access.start);
        reference(definition, access.finish);
    }

    std::set<std::pair<Direction, std::string>> port_names;
    for (const auto & port : definition.ports) {
        if (port.name.empty() || !port_names.emplace(port.direction, port.name).second)
            throw std::invalid_argument("template port has an empty or duplicate name");
        reference(definition, port.event);
        if (port.rendezvous) {
            reference(definition, *port.rendezvous);
            if (port.direction != Direction::Output || port.use != PortUse::Control || port.relation != Relation::Communication || port.tensor || port.wait)
                throw std::invalid_argument("invalid template communication completion port");
        }
        if (port.wait) {
            if (port.direction != Direction::Input || port.use != PortUse::Control || port.relation != Relation::Signal || port.tensor
                || definition.resources.at(port.wait->resource).kind != ResourceKind::Stream)
                throw std::invalid_argument("invalid template stream wait port");

            reference(definition, port.wait->begin);
        }
        if (port.use == PortUse::Data && !port.tensor) throw std::invalid_argument("template data ports require a tensor");
        if (port.use == PortUse::Signal && (port.relation != Relation::Signal || port.tensor || port.wait || port.rendezvous))
            throw std::invalid_argument("template completion signal must be a pure signal boundary");
        if (port.tensor) {
            if (port.tensor->dtype.empty()) throw std::invalid_argument("template tensor has no dtype");
            for (const auto & dimension : port.tensor->shape) variables(dimension, definition.parameters);
            if (const auto & packing = port.tensor->packing) {
                variables(packing->member_count, definition.parameters);
                variables(packing->row_extent, definition.parameters);
            }
        }
    }

    for (const auto & child : definition.children) {
        for (const auto & imported : child.imports) reference(definition, imported);
    }
}

void TemplateLibrary::validate_observations() const {
    if (domain.empty() || domain.raw == "{}" || entries.empty())
        throw std::invalid_argument("template library requires an implementation domain and action entries");

    if (!implementations.empty() && (local_domain.empty() || local_domain.raw == "{}"))
        throw std::invalid_argument("local implementations require an adapter-declared environment domain");
    for (const auto & local : implementations) {
        const auto & definition = *definitions.at(local.definition);
        if (!definition.children.empty() || !definition.kv_accesses.empty() || !definition.slot_accesses.empty())
            throw std::invalid_argument("local implementation must be a closed leaf without request state");
        variables(local.guard, definition.parameters);
    }

    for (const auto & entry : entries) {
        if (entry.action.empty() || entry.condition.empty() || entry.frame.definition >= definitions.size()
            || !definitions[entry.frame.definition]->imports.empty())
            throw std::invalid_argument("template action requires a name, condition and closed definition");
        std::map<std::string, std::string> buffers;
        std::vector<std::size_t> path;
        std::vector<const TemplateFrame *> owners;
        frame(*this, entry.frame, buffers, path, owners);
        visit_schedules(entry.frame, owners, path, true, [&](bool branch) {
            if (branch) validate_schedule(*this, owners, path);
        });
        for (const auto & point : entry.observations) {
            const auto members = point.members();
            observed_frame(*this, entry.frame, point.parameters, members);
        }
    }
}

void TemplateLibrary::validate_replacement_schedules(const std::map<const TemplateFrame *, std::set<std::size_t>> & replacements) const {
    if (replacements.empty()) return;
    std::vector<const TemplateFrame *> lineage;
    std::vector<std::size_t> path;
    for (const auto & entry : entries) {
        visit_schedules(entry.frame, lineage, path, false, [&](bool) {
            const auto found = replacements.find(lineage.back());
            if (found == replacements.end()) return;
            for (const auto definition : found->second) validate_schedule(*this, lineage, path, definition);
        });
    }
}

void TemplateLibrary::validate() const {
    validate_observations();
    validate_selection();
}

void TemplateLibrary::validate_selection() const {
    // A published library must select one implementation for its own observations, before any serving run needs it.
    const TemplateSelection selection(*this);
    std::set<std::tuple<std::string, CanonicalJson, ObservedArguments, std::map<std::string, StateBindings>>> checked;
    for (const auto & entry : entries) {
        selection.validate_branches(entry.frame);
        const auto inputs = entry.frame.state_inputs();
        for (const auto & point : entry.observations) {
            if (checked.emplace(entry.action, entry.condition, point, inputs).second
                && !selection.select(entry.action, entry.condition, point.parameters, inputs, point.members()))
                throw std::invalid_argument("template cannot select its source observation at " + entry.frame.site);
        }
    }
}

} // namespace prologue
