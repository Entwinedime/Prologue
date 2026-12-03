#include "core/templates/library.hpp"
#include "core/graph/dependency_order.hpp"

#include <algorithm>
#include <functional>
#include <iterator>
#include <ranges>
#include <stdexcept>
#include <utility>

namespace prologue {
namespace {

auto member_extent(const BatchMember & member) { return std::pair{ member.context_tokens, member.new_tokens }; }

} // namespace

TemplateCall::Inputs TemplateCall::bind(const Parameters & parent, std::span<const BatchMember> members) const {
    if (row) {
        if (row->member >= members.size()) throw std::invalid_argument("row call has no admitted member at " + std::to_string(row->member));
        members = members.subspan(row->member, 1);
    }
    Inputs result{ {}, members };
    for (const auto & [name, expression] : arguments)
        result.parameters.emplace(name, row ? expression.evaluate(members.front().context_tokens, members.front().new_tokens) : expression.evaluate(parent));
    return result;
}

std::expected<Parameters, ParameterBindError> TemplateDefinition::bind(Parameters arguments, const Parameters & constants) const {
    for (const auto & [name, value] : constants) {
        const auto [bound, inserted] = arguments.try_emplace(name, value);
        if (!inserted && bound->second != value)
            return std::unexpected(ParameterBindError{
                ParameterBindError::Fixed{ name, value, bound->second }
            });
    }

    const auto names = std::views::keys(arguments);
    if (std::ranges::equal(parameters, names)) return arguments;

    std::vector<std::string> missing, unexpected;
    std::ranges::set_difference(parameters, names, std::back_inserter(missing));
    std::ranges::set_difference(names, parameters, std::back_inserter(unexpected));
    return std::unexpected(ParameterBindError{
        ParameterBindError::Names{ std::move(missing), std::move(unexpected) }
    });
}

Parameters TemplateFrame::bind(const TemplateDefinition & body, Parameters arguments) const {
    auto input = body.bind(std::move(arguments), constants);
    if (!input) throw std::invalid_argument("template parameter contract at " + site);
    return std::move(input.value());
}

ObservedArguments ObservedArguments::capture(const Parameters & parameters, std::span<const BatchMember> members) {
    ObservedArguments point{ parameters, {} };
    for (const auto & member : members) point.member_extents.push_back(member_extent(member));
    return point;
}

bool ObservedArguments::matches(const Parameters & arguments, std::span<const BatchMember> members) const {
    return parameters == arguments && (member_extents.empty() || std::ranges::equal(member_extents, members, {}, std::identity{}, member_extent));
}

bool TemplateGuard::evaluate(const Parameters & parameters) const {
    return extents.evaluate(parameters) && std::ranges::all_of(branches, [&](const Expression & rule) { return rule.evaluate(parameters) != 0; });
}

std::set<std::string> TemplateGuard::variables() const {
    auto result = extents.variables();
    for (const auto & rule : branches) result.merge(rule.variables());
    return result;
}

StateContract StateBindings::contract() const {
    std::map<std::string_view, std::pair<std::int64_t, std::int64_t>> bases;
    for (const auto & value : kv) {
        auto & [layer, byte] = bases.try_emplace(value.pool, value.layer, value.slice.begin).first->second;
        layer = std::min(layer, value.layer);
        byte = std::min(byte, value.slice.begin);
    }
    std::map<std::string_view, std::size_t> pools;
    const auto pool = [&](std::string_view name) { return pools.try_emplace(name, pools.size()).first->second; };
    StateContract result;
    result.kv.reserve(kv.size());
    result.slots.reserve(slots.size());

    // Whole-pool relocation preserves relative layers and byte aliases.
    for (const auto & value : kv) {
        const auto & [first_layer, first_byte] = bases.at(value.pool);
        result.kv.push_back(
            { pool(value.pool), value.layer - first_layer, value.slice.begin - first_byte, value.slice.token_bytes, value.slice.end - value.slice.begin });
    }
    for (const auto & name : slots) result.slots.push_back(pool(name));
    return result;
}

std::strong_ordering TemplateWork::operator<=>(const TemplateWork & other) const {
    if (const auto order = std::tie(resource, kind, start, finish) <=> std::tie(other.resource, other.kind, other.start, other.finish); order != 0)
        return order;
    if (copy && other.copy) return *copy <=> *other.copy;
    return bool(copy) <=> bool(other.copy);
}

bool TemplateWork::operator==(const TemplateWork & other) const { return (*this <=> other) == 0; }

std::strong_ordering TemplateCall::operator<=>(const TemplateCall & other) const {
    if (const auto order = std::tie(contract, arguments, imports) <=> std::tie(other.contract, other.arguments, other.imports); order != 0) return order;
    if (row && other.row) return *row <=> *other.row;
    return bool(row) <=> bool(other.row);
}

bool TemplateCall::operator==(const TemplateCall & other) const { return (*this <=> other) == 0; }

std::strong_ordering TemplateFrame::operator<=>(const TemplateFrame & other) const {
    return std::tie(definition,
                    guard,
                    site,
                    bindings->comparison_key,
                    constants,
                    resources,
                    tensors,
                    children,
                    state,
                    state_input,
                    communication,
                    allocations,
                    alternatives)
           <=> std::tie(other.definition,
                        other.guard,
                        other.site,
                        other.bindings->comparison_key,
                        other.constants,
                        other.resources,
                        other.tensors,
                        other.children,
                        other.state,
                        other.state_input,
                        other.communication,
                        other.allocations,
                        other.alternatives);
}

bool TemplateFrame::operator==(const TemplateFrame & other) const { return (*this <=> other) == 0; }

std::vector<BatchMember> ObservedArguments::members() const {
    std::vector<BatchMember> result;
    result.reserve(member_extents.size());
    for (const auto & [context, added] : member_extents) result.push_back({ {}, context, added });
    return result;
}

bool TemplateFrame::accepts_state(const std::map<std::string, StateBindings> & inputs) const {
    if (!state_input) return true;
    const auto it = inputs.find(*state_input);
    return it != inputs.end() && it->second.contract() == state.contract();
}

std::map<std::string, StateBindings> TemplateFrame::state_inputs() const {
    std::map<std::string, StateBindings> result;
    std::vector<const TemplateFrame *> pending{ this };
    for (std::size_t index = 0; index < pending.size(); ++index) {
        const auto & frame = *pending[index];
        if (frame.state_input) {
            const auto [found, inserted] = result.emplace(*frame.state_input, frame.state);
            if (!inserted && found->second != frame.state)
                throw std::invalid_argument("template state input has conflicting source bindings: " + *frame.state_input);
        }
        for (const auto & child : frame.children) pending.push_back(&child);
    }
    return result;
}

std::shared_ptr<const ScopeCostSpec> scope_cost_spec(const TemplateDefinition & definition, const TemplateGuard & guard, const Parameters & constants) {
    auto spec = std::make_shared<ScopeCostSpec>();
    spec->has_members_parameter = definition.parameters.contains("members");
    if (spec->has_members_parameter) {
        std::set<std::string> axes;
        for (const auto & port : definition.ports) {
            if (port.use != PortUse::Data || !port.tensor) continue;
            for (const auto & dimension : port.tensor->shape) axes.merge(dimension.variables());
        }
        for (const auto & branch : guard.branches) axes.merge(branch.variables());
        spec->parameter_axes.assign(axes.begin(), axes.end());
    }
    else {
        for (const auto & name : definition.parameters) {
            if (!constants.contains(name)) spec->parameter_axes.push_back(name);
        }
    }
    return spec;
}

namespace {

class InterfaceConstruction {
public:
    InterfaceConstruction(const TemplateLibrary & library, const TemplateFrame & frame) : library_(library) {
        const auto & definition = *library.definitions.at(frame.definition);
        result_ = { definition.role, definition.implementation, definition.parameters, definition.fixed, {}, {}, {}, {}, {}, {} };
        for (std::size_t imported = 0; imported < definition.imports.size(); ++imported) result_.imports.push_back(boundary(frame, { imported, {}, true }));
        for (const auto & exported : definition.exports) result_.exports.push_back(boundary(frame, exported));
        for (const auto & port : definition.ports) {
            InterfacePort contract{ port.name, port.direction, port.use, port.relation, boundary(frame, port.event), port.tensor, {}, {} };
            if (port.rendezvous) contract.rendezvous = boundary(frame, *port.rendezvous);
            if (port.wait) contract.wait = StreamWait<std::size_t>{ resource(frame.resources[port.wait->resource]), boundary(frame, port.wait->begin) };
            result_.ports.push_back(std::move(contract));
        }

        for (const auto & work : definition.work) connect(event(frame, work.start), event(frame, work.finish));
        for (const auto & edge : definition.edges) connect(event(frame, edge.source), event(frame, edge.target));
        std::vector<std::map<std::size_t, std::size_t>> child_boundaries(definition.children.size());
        for (std::size_t child = 0; child < definition.children.size(); ++child) {
            const auto & call = definition.children[child];
            auto & visible = child_boundaries[child];
            for (std::size_t imported = 0; imported < call.imports.size(); ++imported)
                visible.emplace(call.contract.imports[imported], event(frame, call.imports[imported]));
            for (std::size_t exported = 0; exported < call.contract.exports.size(); ++exported)
                visible.emplace(call.contract.exports[exported], event(frame, { exported, child, false }));

            // A parent composes the child's boundary guarantees without inspecting its internal work or edges.
            for (const auto & [source, target] : call.contract.causality) {
                const auto from = visible.find(source), to = visible.find(target);
                if (from != visible.end() && to != visible.end()) connect(from->second, to->second);
            }
        }

        // Internal paths must also be acyclic before a caller uses this contract.
        if (dependency_order(successors_).size() != successors_.size())
            throw std::invalid_argument("template graph contains cyclic dependencies at " + frame.site);

        for (std::size_t child = 0; child < definition.children.size(); ++child) {
            const auto & call = definition.children[child];
            const auto & row = call.row;
            if (!row) continue;
            const auto output = [](const auto & ports, const std::string & name) {
                return std::ranges::find_if(ports, [&](const auto & port) { return port.direction == Direction::Output && port.name == name; })->event;
            };
            const auto destination = output(call.contract.ports, row->destination_port);
            const auto target = event(frame, output(definition.ports, row->parent_port));
            const auto & visible = child_boundaries[child];
            const auto reaches_target = [&](std::size_t source) { return source == target || reachable(source)[target]; };
            const auto source = visible.find(destination);
            const bool ordered =
                source != visible.end() ? reaches_target(source->second) : std::ranges::any_of(call.contract.causality, [&](const auto & edge) {
                    if (edge.first != destination) return false;
                    const auto next = visible.find(edge.second);
                    return next != visible.end() && reaches_target(next->second);
                });
            if (!ordered) throw std::invalid_argument("template packed output can publish before its row writer at " + frame.children[child].site);
        }

        // Publish reachability only between public boundaries; internal event counts and paths remain private.
        for (std::size_t origin = 0; origin < result_.boundaries.size(); ++origin) {
            const auto reached = reachable(origin);
            for (std::size_t target = 0; target < result_.boundaries.size(); ++target) {
                if (reached[target]) result_.causality.emplace_back(origin, target);
            }
        }
    }

    TemplateInterface take() { return std::move(result_); }

private:
    std::vector<bool> reachable(std::size_t origin) const {
        std::vector<bool> reached(successors_.size());
        auto pending = successors_[origin];
        while (!pending.empty()) {
            const auto current = pending.back();
            pending.pop_back();
            if (reached[current]) continue;
            reached[current] = true;
            pending.insert(pending.end(), successors_[current].begin(), successors_[current].end());
        }
        return reached;
    }

    std::size_t boundary(const TemplateFrame & frame, const TemplateReference & reference) {
        const auto & definition = *library_.definitions.at(frame.definition);
        if (reference.child) {
            const auto & child = frame.children.at(*reference.child);
            return boundary(child, library_.definitions.at(child.definition)->exports.at(reference.event));
        }

        // Boundary aliases and named port meanings survive internal event renumbering or different child bodies.
        const auto identity = event(frame, reference);
        if (identity == result_.boundaries.size()) {
            const auto slot = reference.imported ? definition.imports.at(reference.event) : definition.events.at(reference.event);
            result_.boundaries.push_back(resource(frame.resources.at(slot)));
        }
        return identity;
    }

    std::size_t event(const TemplateFrame & frame, const TemplateReference & reference) {
        if (reference.child) {
            const auto & child = frame.children.at(*reference.child);
            return event(child, library_.definitions.at(child.definition)->exports.at(reference.event));
        }
        const auto [found, inserted] = endpoints_.try_emplace(std::tuple{ &frame, reference.imported, reference.event }, endpoints_.size());
        if (inserted) successors_.emplace_back();
        return found->second;
    }

    void connect(std::size_t source, std::size_t target) { successors_[source].push_back(target); }

    std::size_t resource(std::size_t identity) {
        const auto [found, inserted] = resources_.try_emplace(identity, resources_.size());
        if (inserted) result_.resources.push_back(library_.resources.at(identity));
        return found->second;
    }

    const TemplateLibrary & library_;
    TemplateInterface result_;
    std::map<std::size_t, std::size_t> resources_;
    std::map<std::tuple<const TemplateFrame *, bool, std::size_t>, std::size_t> endpoints_;
    std::vector<std::vector<std::size_t>> successors_;
};

} // namespace

TemplateInterface TemplateLibrary::call_interface(const TemplateFrame & frame) const { return InterfaceConstruction(*this, frame).take(); }

} // namespace prologue
