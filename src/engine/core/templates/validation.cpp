#include "core/contracts/json.hpp"
#include "core/contracts/checked_duration.hpp"

#include "core/templates/library.hpp"

#include <algorithm>
#include <map>
#include <set>
#include <stdexcept>
#include <tuple>
#include <utility>

#include "core/templates/selection.hpp"
#include "core/templates/guard.hpp"

namespace prologue {
namespace {

void variables(const auto & expression, const std::set<std::string> & parameters) {
    for (const auto & name : expression.variables()) {
        if (!parameters.contains(name)) throw std::invalid_argument("template expression uses an undeclared parameter: " + name);
    }
}

void reference(const TemplateDefinition & owner, const TemplateReference & endpoint, bool member_edge = false) {
    if (endpoint.imported) {
        if (endpoint.child || endpoint.event >= owner.imports.size()) throw std::invalid_argument("invalid imported template endpoint");
        return;
    }
    if (endpoint.child) {
        if (!member_edge && owner.map_members && owner.map_members->child_slots().contains(*endpoint.child))
            throw DiagnosticError({ErrorCode::invalid_reference, "/map_members/body", "mapped children do not have a fixed endpoint"});
        const auto & callee = owner.children.at(*endpoint.child).contract;
        if (endpoint.event >= callee.exports.size()) throw std::invalid_argument("undefined child interface endpoint");
    }
    else if (endpoint.event >= owner.events.size()) throw std::invalid_argument("undefined local template endpoint");
}

void observed_frame(const TemplateLibrary & library, const TemplateFrame & bindings, Parameters parameters, std::span<const StructuredValue> members);

void frame(const TemplateLibrary & library, const TemplateFrame & bindings, std::map<std::string, std::string> & buffers,
           std::vector<std::size_t> & path, std::vector<const TemplateFrame *> & owners) {
    owners.push_back(&bindings);
    const auto & definition = *library.definitions.at(bindings.definition);
    if (!path.empty() && definition.map_members)
        throw DiagnosticError({ErrorCode::invalid_reference, "/map_members", "member maps are supported only at the root"});
    variables(bindings.guard, definition.parameters);
    require_linear_guard(bindings.guard.extents.document());
    for (const auto & rule : bindings.guard.branches) require_linear_guard(rule.document());
    if (!bindings.bindings.is_object() || bindings.resources.size() != definition.resources.size() || bindings.tensors.size() != definition.ports.size()
        || bindings.children.size() != definition.children.size() || bindings.constants.size() != definition.fixed.size()
        || bindings.state.kv.size() != definition.kv_accesses.size() || bindings.state.slots.size() != definition.slot_accesses.size())
        throw std::invalid_argument("template frame does not match its definition");

    if (bindings.communication) {
        bindings.communication->validate();
        for (const auto & field : bindings.communication->agreements) {
            const auto found = std::ranges::find_if(definition.ports, [&](const auto & port) {
                return port.name == field.port && port.direction == field.direction;
            });
            if (found == definition.ports.end() || !found->tensor || (found->use != PortUse::Data && found->use != PortUse::Metadata))
                throw std::invalid_argument("template communication payload agreement requires a tensor port");
        }
    }
    const auto rendezvous = std::ranges::count_if(definition.ports, [](const auto & port) { return port.rendezvous.has_value(); });
    if (rendezvous != (bindings.communication ? 1 : 0)) throw std::invalid_argument("template communication binding differs from its ports");
    for (const auto & name : definition.fixed) bindings.constants.at(name);
    std::map<std::pair<std::string_view, std::string_view>, const StateSlot *> state_slots;
    for (const auto & slot : bindings.state_slots) {
        const std::pair<std::string_view, std::string_view> identity{slot.state_domain, slot.slot_name};
        if (slot.owner_scope != 0 || !state_slots.emplace(identity, &slot).second)
            throw DiagnosticError({ErrorCode::invalid_reference, "/frame/state_slots", "invalid owner or duplicate slot"});
    }
    const auto require_access = [&](const std::string & domain, const std::string & name, StateAccess access) {
        const auto declaration = state_slots.find({domain, name});
        if (declaration == state_slots.end() || !declaration->second->permissions.contains(access))
            throw DiagnosticError({ErrorCode::invalid_reference, "/frame/state_slots", "undeclared or unauthorized template state access"});
    };
    for (std::size_t index = 0; index < definition.kv_accesses.size(); ++index) {
        const auto & binding = bindings.state.kv[index];
        require_access(binding.pool, "kv:" + std::to_string(binding.layer), definition.kv_accesses[index].access);
    }
    for (std::size_t index = 0; index < definition.slot_accesses.size(); ++index)
        require_access(bindings.state.slots[index], "slot:" + definition.slot_accesses[index].field, definition.slot_accesses[index].access);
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
                if (!inserted && found->second != tensor.storage)
                    throw std::invalid_argument("persistent buffer name refers to different template storages");
                for (const auto & [name, storage] : buffers) {
                    if (storage == tensor.storage && name != tensor.buffer)
                        throw std::invalid_argument("template storage has conflicting persistent owners");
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
    for (std::size_t child = 0; child < definition.children.size(); ++child) {
        path.push_back(child);
        frame(library, bindings.children[child], buffers, path, owners);
        path.pop_back();
        if (library.call_interface(bindings.children[child]) != definition.children[child].contract)
            throw std::invalid_argument("child implementation differs from the caller interface");
    }
    owners.pop_back();
}

void observed_frame(const TemplateLibrary & library, const TemplateFrame & bindings, Parameters parameters, std::span<const StructuredValue> members) {
    const auto & definition = *library.definitions[bindings.definition];
    parameters = bindings.bind(definition, std::move(parameters));
    if (bindings.guard.evaluate(parameters) == 0) throw std::invalid_argument("local template guard contradicts its source at " + bindings.site);
    const auto mapped = definition.map_members ? definition.map_members->child_slots() : std::set<std::size_t>{};
    for (std::size_t child = 0; child < definition.children.size(); ++child) {
        if (mapped.contains(child)) continue;
        auto bound = definition.children[child].bind(parameters, members);
        observed_frame(library, bindings.children[child], std::move(bound.parameters), bound.members);
    }
}

} // namespace

SharedTemplateDefinition TemplateDefinition::freeze(TemplateDefinition definition) {
    definition.validate();
    return std::make_shared<const TemplateDefinition>(std::move(definition));
}

void TemplateDefinition::validate() const {
    const auto & definition = *this;
    if (definition.empty_members_no_effects &&
        (!definition.map_members || definition.map_members->child_slots().size() != definition.children.size()))
        throw DiagnosticError({ErrorCode::invalid_value, "/empty_members_no_effects", "empty member semantics require a map without fixed children"});
    if (definition.role.empty() || !std::ranges::includes(definition.parameters, definition.fixed))
        throw std::invalid_argument("invalid template role or fixed parameters");
    for (const auto & resource : definition.resources) {
        if (resource.role.empty() || (resource.kind != ResourceKind::Service && !resource.serial))
            throw std::invalid_argument("invalid template resource slot");
    }
    for (const auto resource : definition.events) definition.resources.at(resource);
    for (const auto resource : definition.imports) definition.resources.at(resource);
    const auto mapped = definition.map_members ? definition.map_members->child_slots() : std::set<std::size_t>{};
    for (const auto index : mapped) {
        if (index >= definition.children.size() || !definition.children[index].imports.empty())
            throw DiagnosticError({ErrorCode::invalid_reference, "/map_members/body", "mapped branch needs a closed member child"});
    }

    // Shared callers constrain interfaces; the finite frame tree owns concrete implementation choices.
    for (std::size_t index = 0; index < definition.children.size(); ++index) {
        const auto & child = definition.children[index];
        const auto & callee = child.contract;
        if (callee.role.empty() || !std::ranges::includes(callee.parameters, callee.fixed))
            throw std::invalid_argument("invalid child interface role or fixed parameters");
        for (const auto slot : callee.boundaries) callee.resources.at(slot);
        for (const auto endpoint : callee.imports) callee.boundaries.at(endpoint);
        for (const auto endpoint : callee.exports) callee.boundaries.at(endpoint);
        for (const auto & [source, target] : callee.causality) {
            if (source >= callee.boundaries.size() || target >= callee.boundaries.size())
                throw DiagnosticError({ErrorCode::invalid_reference, "/child_slots/causality", "undeclared causal boundary"});
            if (source == target)
                throw DiagnosticError({ErrorCode::cycle, "/child_slots/causality", "child interface has cyclic boundary causality"});
        }
        if (child.imports.size() != callee.imports.size() || child.arguments.size() != callee.parameters.size() - callee.fixed.size())
            throw std::invalid_argument("template call arguments or imports are incomplete");
        for (const auto & [name, expression] : child.arguments) {
            if (!callee.parameters.contains(name) || callee.fixed.contains(name))
                throw std::invalid_argument("template call overrides a fixed or unknown parameter");
            if (child.row || mapped.contains(index)) variables(expression, {"context_tokens", "new_tokens"});
            else variables(expression, definition.parameters);
        }
    }

    for (const auto & piece : definition.work) {
        require_repeat(piece.repeat_count);
        if (piece.repeat) variables(*piece.repeat, definition.parameters);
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
    for (const auto & link : definition.member_edges) {
        const auto & [source, target, kind] = link.edge;
        const bool source_member = source.child && mapped.contains(*source.child);
        const bool target_member = target.child && mapped.contains(*target.child);
        if ((source_member && target_member) != link.adjacent || (!source_member && !target_member))
            throw DiagnosticError({ErrorCode::invalid_reference, "/member_edges", "edge has no corresponding map occurrence"});
        reference(definition, source, true);
        reference(definition, target, true);
    }
    for (const auto & access : definition.slot_accesses) {
        if (access.field.empty() || access.members.empty())
            throw std::invalid_argument("template slot access has an incomplete binding");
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
    if (!domain.is_object() || domain.empty() || entries.empty())
        throw std::invalid_argument("template library requires an implementation domain and action entries");

    if (!implementations.empty() && (!local_domain.is_object() || local_domain.empty()))
        throw std::invalid_argument("local implementations require an adapter-declared environment domain");
    for (const auto & local : implementations) {
        const auto & definition = *definitions.at(local.definition);
        if (!local.contract.is_object() || !definition.children.empty() || !definition.kv_accesses.empty() || !definition.slot_accesses.empty())
            throw std::invalid_argument("local implementation must be a closed leaf without request state");
        variables(local.guard, definition.parameters);
    }

    for (const auto & entry : entries) {
        if (entry.action.empty() || !entry.condition.is_object() || entry.frame.definition >= definitions.size()
            || !definitions[entry.frame.definition]->imports.empty())
            throw std::invalid_argument("template action requires a name, condition and closed definition");
        verify_rebindings(entry.frame);
        std::map<std::string, std::string> buffers;
        std::vector<std::size_t> path;
        std::vector<const TemplateFrame *> owners;
        frame(*this, entry.frame, buffers, path, owners);
        for (const auto & point : entry.observations) {
            const auto work = point.work();
            observed_frame(*this, entry.frame, point.parameters, admitted_members(work));
        }
    }
}

void TemplateLibrary::validate() const {
    validate_observations();
    validate_selection();
}

void TemplateLibrary::validate_selection() const {
    // A published library must select one implementation for its own observations, before any serving run needs it.
    const TemplateSelection selection(*this);
    std::set<std::tuple<std::string, StructuredValue, ObservedArguments, StructuredValue>> checked;
    for (const auto & entry : entries) {
        const auto inputs = entry.frame.state_inputs();
        auto state = StructuredValue::object();
        for (const auto & [name, value] : inputs) state[name] = value.document();
        for (const auto & point : entry.observations) {
            if (checked.emplace(entry.action, entry.condition, point, state).second)
                selection.select(entry.action, entry.condition, point.parameters, inputs, point.work());
        }
    }
}

} // namespace prologue
