#include "core/contracts/json.hpp"
#include "core/contracts/checked_duration.hpp"

#include "core/templates/library.hpp"

#include <algorithm>
#include <map>
#include <set>
#include <tuple>
#include <utility>

#include "core/templates/selection.hpp"
#include "core/templates/guard.hpp"

namespace prologue {
namespace {

Result<void> variables(const auto & expression, const std::set<std::string> & parameters) {
    for (const auto & name : expression.variables()) {
        if (!parameters.contains(name)) return invalid_value("template expression uses an undeclared parameter: " + name);
    }
    return {};
}

Result<void> reference(const TemplateDefinition & owner, const TemplateReference & endpoint, bool member_edge = false) {
    if (const auto * imported = std::get_if<ImportedSlotRef>(&endpoint)) {
        if (imported->slot >= owner.imports.size()) return invalid_value("invalid imported template endpoint");
    } else if (const auto * child = std::get_if<ChildExportRef>(&endpoint)) {
        if (!member_edge && owner.map_members && owner.map_members->declared_child_slots().contains(child->child))
            return invalid_value("mapped child endpoint must be declared as a member edge");
        if (child->child >= owner.children.size()) return invalid_value("undefined child template slot");
        const auto & callee = owner.children[child->child].contract;
        if (child->event >= callee.exports.size()) return invalid_value("undefined child interface endpoint");
    } else if (std::get<LocalEventRef>(endpoint).event >= owner.events.size()) {
        return invalid_value("undefined local template endpoint");
    }
    return {};
}

Result<void> observed_frame(const TemplateLibrary & library, const TemplateFrame & bindings, Parameters parameters, std::span<const StructuredValue> members);

Result<void> frame(const TemplateLibrary & library, const TemplateFrame & bindings, std::map<std::string, std::string> & buffers,
           std::vector<std::size_t> & path, std::vector<const TemplateFrame *> & owners) {
    owners.push_back(&bindings);
    const auto & definition = *library.definitions.at(bindings.definition);
    if (!path.empty() && definition.map_members)
        return std::unexpected(Diagnostic{ErrorCode::invalid_reference, "/map_members", "member maps are supported only at the root"});
    if (auto checked = variables(bindings.guard, definition.parameters); !checked) return checked;
    if (auto guard = require_linear_guard(bindings.guard.extents.document()); !guard)
        return guard;
    for (const auto & rule : bindings.guard.branches)
        if (auto guard = require_linear_guard(rule.document()); !guard) return guard;
    if (!bindings.bindings.is_object() || bindings.resources.size() != definition.resources.size() || bindings.tensors.size() != definition.ports.size()
        || bindings.children.size() != definition.children.size() || bindings.constants.size() != definition.fixed.size()
        || bindings.state.kv.size() != definition.kv_accesses.size() || bindings.state.slots.size() != definition.slot_accesses.size())
        return invalid_value("template frame does not match its definition");

    if (bindings.communication) {
        if (auto valid = bindings.communication->validate(); !valid) return valid;
        for (const auto & field : bindings.communication->agreements) {
            const auto found = std::ranges::find_if(definition.ports, [&](const auto & port) {
                return port.name == field.port && port.direction == field.direction;
            });
            if (found == definition.ports.end() || !found->tensor || (found->use != PortUse::Data && found->use != PortUse::Metadata))
                return invalid_value("template communication payload agreement requires a tensor port");
        }
    }
    const auto rendezvous = std::ranges::count_if(definition.ports, [](const auto & port) { return port.rendezvous.has_value(); });
    if (rendezvous != (bindings.communication ? 1 : 0)) return invalid_value("template communication binding differs from its ports");
    for (const auto & name : definition.fixed)
        if (!bindings.constants.contains(name)) return invalid_value("missing fixed template constant: " + name);
    std::map<std::pair<std::string_view, std::string_view>, const StateSlot *> state_slots;
    for (const auto & slot : bindings.state_slots) {
        const std::pair<std::string_view, std::string_view> identity{slot.state_domain, slot.slot_name};
        if (slot.owner_scope != 0 || !state_slots.emplace(identity, &slot).second)
            return std::unexpected(Diagnostic{ErrorCode::invalid_reference, "/frame/state_slots", "invalid owner or duplicate slot"});
    }
    const auto require_access = [&](const std::string & domain, const std::string & name, StateAccess access) -> Result<void> {
        const auto declaration = state_slots.find({domain, name});
        if (declaration == state_slots.end() || !declaration->second->permissions.contains(access))
            return std::unexpected(Diagnostic{ErrorCode::invalid_reference, "/frame/state_slots", "undeclared or unauthorized template state access"});
        return {};
    };
    for (std::size_t index = 0; index < definition.kv_accesses.size(); ++index) {
        const auto & binding = bindings.state.kv[index];
        if (auto checked = require_access(binding.pool, "kv:" + std::to_string(binding.layer), definition.kv_accesses[index].access); !checked) return checked;
    }
    for (std::size_t index = 0; index < definition.slot_accesses.size(); ++index)
        if (auto checked = require_access(bindings.state.slots[index], "slot:" + definition.slot_accesses[index].field, definition.slot_accesses[index].access); !checked) return checked;
    if (bindings.state_input && bindings.state_input->empty()) return invalid_value("template state input has no name");
    for (const auto & binding : bindings.state.kv) {
        if (binding.pool.empty() || binding.layer < 0) return invalid_value("template KV binding requires a pool and nonnegative layer");

        if (auto valid = binding.slice.validate(); !valid) return valid;
    }
    for (const auto & pool : bindings.state.slots) {
        if (pool.empty()) return invalid_value("template slot binding has no pool");
    }
    for (std::size_t index = 0; index < bindings.resources.size(); ++index) {
        if (bindings.resources[index] >= library.resources.size()) return invalid_value("unknown frame resource");
        const auto & resource = library.resources[bindings.resources[index]];
        const auto & slot = definition.resources[index];
        if (resource.kind != slot.kind || resource.role != slot.role || resource.serial != slot.serial)
            return invalid_value("template frame binds an incompatible resource");
    }
    for (std::size_t port = 0; port < definition.ports.size(); ++port) {
        if (bindings.tensors[port].has_value() != definition.ports[port].tensor.has_value())
            return invalid_value("template tensor binding is missing or unexpected");
        if (bindings.tensors[port]) {
            const auto & tensor = *bindings.tensors[port];

            if (tensor.value.empty() || tensor.storage.empty() || tensor.version < 0) return invalid_value("invalid template tensor binding");
            if (!tensor.buffer.empty()) {
                if (!tensor.external) return invalid_value("persistent buffer cannot be an invocation-local allocation");
                const auto [found, inserted] = buffers.emplace(tensor.buffer, tensor.storage);
                if (!inserted && found->second != tensor.storage)
                    return invalid_value("persistent buffer name refers to different template storages");
                for (const auto & [name, storage] : buffers) {
                    if (storage == tensor.storage && name != tensor.buffer)
                        return invalid_value("template storage has conflicting persistent owners");
                }
            }
            if (tensor.writer) {

                // An absolute writer inside the chosen branch must resolve in that branch's own call tree.
                const auto common = std::ranges::mismatch(path, *tensor.writer);
                const auto * owner = owners.at(static_cast<std::size_t>(common.in1 - path.begin()));
                for (auto child = common.in2; child != tensor.writer->end(); ++child) {
                    if (*child >= owner->children.size()) return invalid_value("undefined template tensor writer");
                    owner = &owner->children[*child];
                }
            }
        }
    }
    for (std::size_t child = 0; child < definition.children.size(); ++child) {
        path.push_back(child);
        if (auto checked = frame(library, bindings.children[child], buffers, path, owners); !checked) return checked;
        path.pop_back();
        auto interface = library.call_interface(bindings.children[child]);
        if (!interface) return std::unexpected(std::move(interface.error()));
        if (*interface != definition.children[child].contract)
            return invalid_value("child implementation differs from the caller interface");
    }
    owners.pop_back();
    return {};
}

Result<void> observed_frame(const TemplateLibrary & library, const TemplateFrame & bindings, Parameters parameters, std::span<const StructuredValue> members) {
    const auto & definition = *library.definitions[bindings.definition];
    auto arguments = bindings.bind(definition, std::move(parameters));
    if (!arguments) return std::unexpected(std::move(arguments.error()));
    auto guard = bindings.guard.evaluate(*arguments);
    if (!guard) return std::unexpected(std::move(guard.error()));
    if (!*guard) return invalid_value("local template guard contradicts its source at " + bindings.site);
    const auto mapped = definition.map_members ? definition.map_members->declared_child_slots() : std::set<std::size_t>{};
    for (std::size_t child = 0; child < definition.children.size(); ++child) {
        if (mapped.contains(child)) continue;
        auto bound = definition.children[child].bind(*arguments, members);
        if (!bound) return std::unexpected(std::move(bound.error()));
        if (auto checked = observed_frame(library, bindings.children[child], std::move(bound->parameters), bound->members); !checked) return checked;
    }
    return {};
}

} // namespace

Result<SharedTemplateDefinition> TemplateDefinition::freeze(TemplateDefinition definition) {
    if (auto valid = definition.validate(); !valid) return std::unexpected(std::move(valid.error()));
    return std::make_shared<const TemplateDefinition>(std::move(definition));
}

Result<void> TemplateDefinition::validate() const {
    const auto & definition = *this;
    if (definition.empty_members_no_effects &&
        (!definition.map_members || definition.map_members->declared_child_slots().size() != definition.children.size()))
        return std::unexpected(Diagnostic{ErrorCode::invalid_value, "/empty_members_no_effects", "empty member semantics require a map without fixed children"});
    if (definition.role.empty() || !std::ranges::includes(definition.parameters, definition.fixed))
        return invalid_value("invalid template role or fixed parameters");
    for (const auto & resource : definition.resources) {
        if (resource.role.empty() || (resource.kind != ResourceKind::Service && !resource.serial))
            return invalid_value("invalid template resource slot");
    }
    for (const auto * table : {&definition.events, &definition.imports})
        for (const auto resource : *table)
            if (resource >= definition.resources.size()) return invalid_value("unknown template resource");
    const auto mapped = definition.map_members ? definition.map_members->declared_child_slots() : std::set<std::size_t>{};
    for (const auto index : mapped) {
        if (index >= definition.children.size() || !definition.children[index].imports.empty())
            return std::unexpected(Diagnostic{ErrorCode::invalid_reference, "/map_members/body", "mapped branch needs a closed member child"});
    }

    // Shared callers constrain interfaces; the finite frame tree owns concrete implementation choices.
    for (std::size_t index = 0; index < definition.children.size(); ++index) {
        const auto & child = definition.children[index];
        const auto & callee = child.contract;
        if (callee.role.empty() || !std::ranges::includes(callee.parameters, callee.fixed))
            return invalid_value("invalid child interface role or fixed parameters");
        for (const auto slot : callee.boundaries)
            if (slot >= callee.resources.size()) return invalid_value("unknown child interface resource");
        for (const auto * table : {&callee.imports, &callee.exports})
            for (const auto boundary : *table)
                if (boundary >= callee.boundaries.size()) return invalid_value("unknown child interface boundary");
        for (const auto & [source, target] : callee.causality) {
            if (source >= callee.boundaries.size() || target >= callee.boundaries.size())
                return std::unexpected(Diagnostic{ErrorCode::invalid_reference, "/child_slots/causality", "undeclared causal boundary"});
            if (source == target)
                return std::unexpected(Diagnostic{ErrorCode::cycle, "/child_slots/causality", "child interface has cyclic boundary causality"});
        }
        if (child.imports.size() != callee.imports.size() || child.arguments.size() != callee.parameters.size() - callee.fixed.size())
            return invalid_value("template call arguments or imports are incomplete");
        for (const auto & [name, expression] : child.arguments) {
            if (!callee.parameters.contains(name) || callee.fixed.contains(name))
                return invalid_value("template call overrides a fixed or unknown parameter");
            if (child.row || mapped.contains(index)) {
                if (auto checked = variables(expression, {"context_tokens", "new_tokens"}); !checked) return checked;
            } else if (auto checked = variables(expression, definition.parameters); !checked) return checked;
        }
    }

    for (const auto & piece : definition.work) {
        if (const auto * repeat = std::get_if<SymbolicRepeat>(&piece.repeat))
            if (auto checked = variables(repeat->expression, definition.parameters); !checked) return checked;
        if (piece.resource >= definition.resources.size()) return invalid_value("work has no declared template resource");
        if (piece.kind == WorkKind::Wait || piece.kind == WorkKind::Boundary) return invalid_value("template charges a wait or pure boundary");
        if (piece.copy) {
            for (const auto & extent : piece.copy->tensor.shape)  if (auto checked = variables(extent, definition.parameters); !checked) return checked;
        }
        if (auto checked = reference(definition, piece.start); !checked) return checked;
        if (auto checked = reference(definition, piece.finish); !checked) return checked;
    }
    for (const auto & endpoint : definition.exports) {

        // Export resolution descends only; an imported alias could create a caller/callee reference cycle.
        if (std::holds_alternative<ImportedSlotRef>(endpoint)) return invalid_value("template cannot re-export an imported endpoint");
        if (auto checked = reference(definition, endpoint); !checked) return checked;
    }
    for (const auto & edge : definition.edges) {
        if (auto checked = reference(definition, edge.source); !checked) return checked;
        if (auto checked = reference(definition, edge.target); !checked) return checked;
    }
    for (const auto & link : definition.member_edges) {
        const auto & [source, target, kind] = link.edge;
        const auto * from = std::get_if<ChildExportRef>(&source);
        const auto * to = std::get_if<ChildExportRef>(&target);
        const bool source_member = from && mapped.contains(from->child);
        const bool target_member = to && mapped.contains(to->child);
        if ((source_member && target_member) != link.adjacent || (!source_member && !target_member))
            return std::unexpected(Diagnostic{ErrorCode::invalid_reference, "/member_edges", "edge has no corresponding map occurrence"});
        if (auto checked = reference(definition, source, true); !checked) return checked;
        if (auto checked = reference(definition, target, true); !checked) return checked;
    }
    for (const auto & access : definition.slot_accesses) {
        if (access.field.empty() || access.members.empty())
            return invalid_value("template slot access has an incomplete binding");
        if (!access.publication.empty() && access.access != StateAccess::Write)
            return invalid_value("only template slot writes can declare a replicated publication");
        if (auto checked = reference(definition, access.start); !checked) return checked;
        if (auto checked = reference(definition, access.finish); !checked) return checked;
    }
    for (const auto & access : definition.kv_accesses) {
        if (auto checked = reference(definition, access.start); !checked) return checked;
        if (auto checked = reference(definition, access.finish); !checked) return checked;
    }

    std::set<std::pair<Direction, std::string>> port_names;
    for (const auto & port : definition.ports) {
        if (port.name.empty() || !port_names.emplace(port.direction, port.name).second)
            return invalid_value("template port has an empty or duplicate name");
        if (auto checked = reference(definition, port.event); !checked) return checked;
        if (port.rendezvous) {
            if (auto checked = reference(definition, *port.rendezvous); !checked) return checked;
            if (port.direction != Direction::Output || port.use != PortUse::Control || port.relation != Relation::Communication || port.tensor || port.wait)
                return invalid_value("invalid template communication completion port");
        }
        if (port.wait) {
            if (port.direction != Direction::Input || port.use != PortUse::Control || port.relation != Relation::Signal || port.tensor
                || port.wait->resource >= definition.resources.size() || definition.resources[port.wait->resource].kind != ResourceKind::Stream)
                return invalid_value("invalid template stream wait port");

            if (auto checked = reference(definition, port.wait->begin); !checked) return checked;
        }
        if (port.use == PortUse::Data && !port.tensor) return invalid_value("template data ports require a tensor");
        if (port.use == PortUse::Signal && (port.relation != Relation::Signal || port.tensor || port.wait || port.rendezvous))
            return invalid_value("template completion signal must be a pure signal boundary");
        if (port.tensor) {
            if (port.tensor->dtype.empty()) return invalid_value("template tensor has no dtype");
            for (const auto & dimension : port.tensor->shape)  if (auto checked = variables(dimension, definition.parameters); !checked) return checked;
            if (const auto & packing = port.tensor->packing) {
                if (auto checked = variables(packing->member_count, definition.parameters); !checked) return checked;
                if (auto checked = variables(packing->row_extent, definition.parameters); !checked) return checked;
            }
        }
    }

    for (const auto & child : definition.children) {
        for (const auto & imported : child.imports)  if (auto checked = reference(definition, imported); !checked) return checked;
    }
    return {};
}

bool TemplateLibrary::has_row_writers(const TemplateFrame & owner, std::string_view packed_port) const {
    const auto visit = [&](const auto & descend, const TemplateFrame & frame, std::size_t depth) -> bool {
        const auto & calls = definitions[frame.definition]->children;
        for (std::size_t child = 0; child < calls.size(); ++child) {
            const auto & row = calls[child].row;
            if ((row && row->packing_depth == depth && row->parent_port == packed_port)
                || descend(descend, frame.children[child], depth + 1))
                return true;
        }
        return false;
    };
    return visit(visit, owner, 1);
}

Result<void> TemplateLibrary::validate_observations() const {
    if (!domain.is_object() || domain.empty() || entries.empty())
        return invalid_value("template library requires an implementation domain and action entries");

    if (!implementations.empty() && (!local_domain.is_object() || local_domain.empty()))
        return invalid_value("local implementations require an adapter-declared environment domain");
    for (const auto & local : implementations) {
        if (local.definition >= definitions.size()) return invalid_value("unknown local implementation definition");
        const auto & definition = *definitions[local.definition];
        if (!local.contract.is_object() || !definition.children.empty() || !definition.kv_accesses.empty() || !definition.slot_accesses.empty())
            return invalid_value("local implementation must be a closed leaf without request state");
        if (auto checked = variables(local.guard, definition.parameters); !checked) return checked;
    }

    for (const auto & entry : entries) {
        if (entry.action.empty() || !entry.condition.is_object() || entry.frame.definition >= definitions.size()
            || !definitions[entry.frame.definition]->imports.empty())
            return invalid_value("template action requires a name, condition and closed definition");
        if (auto checked = verify_rebindings(entry.frame); !checked) return checked;
        std::map<std::string, std::string> buffers;
        std::vector<std::size_t> path;
        std::vector<const TemplateFrame *> owners;
        if (auto checked = frame(*this, entry.frame, buffers, path, owners); !checked) return checked;
        for (const auto & point : entry.observations) {
            const auto work = point.work();
            const auto members = admitted_members(work);
            if (!members) return std::unexpected(members.error());
            if (auto checked = observed_frame(*this, entry.frame, point.parameters, *members); !checked) return checked;
        }
    }
    return {};
}

Result<void> TemplateLibrary::validate() const {
    if (auto valid = validate_observations(); !valid) return valid;
    auto gap = selection_problem();
    if (!gap) return std::unexpected(std::move(gap.error()));
    if (*gap) return std::unexpected(Diagnostic{ErrorCode::invalid_reference, (**gap).pointer, "template selection failed"});
    return {};
}

Result<std::optional<SelectionGap>> TemplateLibrary::selection_problem() const {
    // A published library must select one implementation for its own observations, before any serving run needs it.
    auto selection = TemplateSelection::build(*this);
    if (!selection) return std::unexpected(std::move(selection.error()));
    std::set<std::tuple<std::string, StructuredValue, ObservedArguments, std::map<std::string, StateBindings>>> checked;
    for (const auto & entry : entries) {
        const auto inputs = entry.frame.state_inputs();
        if (!inputs) return std::unexpected(inputs.error());
        for (const auto & point : entry.observations) {
            if (checked.emplace(entry.action, entry.condition, point, *inputs).second) {
                auto selected = selection->select_result(entry.action, entry.condition, point.parameters, *inputs, point.work());
                if (!selected) return std::unexpected(std::move(selected.error()));
                if (auto * gap = std::get_if<SelectionGap>(&*selected)) return std::move(*gap);
            }
        }
    }
    return {};
}

} // namespace prologue
