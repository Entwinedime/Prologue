#include "core/contracts/json.hpp"

#include "core/templates/library.hpp"

#include <algorithm>
#include <functional>
#include <iterator>
#include <ranges>
#include <stdexcept>
#include <tuple>
#include <utility>

namespace prologue {
namespace {

auto member_extent(const StructuredValue & member) {
    const auto fields = member_parameters(member);
    return std::pair{ fields.at("context_tokens"), fields.at("new_tokens") };
}

[[noreturn]] void unauthorized(std::string_view reason) {
    throw DiagnosticError({ErrorCode::unauthorized_rebinding, "/frame/rebinding", std::string(reason)});
}

using StateKey = std::tuple<std::size_t, std::string, std::string>;

StateKey state_key(const StateSlot & slot) {
    return {slot.owner_scope, slot.state_domain, slot.slot_name};
}

auto read_permissions(const StructuredValue & row, std::string_view key) {
    std::set<StateAccess> result;
    for (const auto & item : row.at(key))
        if (!result.insert(state_access(item.get<std::string>())).second)
            unauthorized("duplicate state permission");
    return result;
}

auto permission_document(const std::set<StateAccess> & values) {
    auto result = StructuredValue::array();
    for (const auto value : values) result.push_back(std::string(state_access_name(value)));
    return result;
}

bool aliases(const Resource & left, const Resource & right) {
    return left.rank == right.rank && left.kind == right.kind && left.identity == right.identity;
}

} // namespace

StructuredValue RebindingCertificate::document() const {
    auto state = StructuredValue::array();
    auto source = StructuredValue::array();
    auto target = StructuredValue::array();
    for (const auto & value : source_resources) source.push_back(value.document());
    for (const auto & value : target_resources) target.push_back(value.document());
    for (const auto & item : states)
        state.push_back({{"grant", item.grant.document()}, {"source_delegable", permission_document(item.source_delegable)},
                         {"target_grant", permission_document(item.target_grant)}});
    return {{"state_permissions", std::move(state)}, {"source_resources", std::move(source)},
            {"target_resources", std::move(target)}, {"pool_generations", pool_generations}, {"communication", communication}};
}

RebindingCertificate RebindingCertificate::read(const StructuredValue & value) {
    require_fields(value.members(), {"state_permissions", "source_resources", "target_resources", "pool_generations", "communication"},
                   "/frame/rebinding");
    RebindingCertificate result;
    for (const auto & row : value.at("state_permissions")) {
        require_fields(row.members(), {"grant", "source_delegable", "target_grant"}, "/frame/rebinding/state_permissions");
        result.states.push_back({StateSlot::read(row.at("grant")), read_permissions(row, "source_delegable"),
                                 read_permissions(row, "target_grant")});
    }
    for (const auto & row : value.at("source_resources")) result.source_resources.push_back(Resource::read(row));
    for (const auto & row : value.at("target_resources")) result.target_resources.push_back(Resource::read(row));
    result.pool_generations = value.at("pool_generations").get<std::map<std::string, std::int64_t>>();
    result.communication = value.at("communication");
    return result;
}

void RebindingCertificate::verify_resources(std::span<const Resource> source, std::span<const Resource> target) {
    if (source.size() != target.size()) unauthorized("resource map is incomplete");
    for (std::size_t left = 0; left < source.size(); ++left) {
        if (static_cast<const ResourceClass &>(source[left]) != static_cast<const ResourceClass &>(target[left]))
            unauthorized("resource map changes the resource class");
        for (std::size_t right = 0; right < left; ++right)
            if (aliases(source[left], source[right]) != aliases(target[left], target[right]))
                unauthorized("resource alias classes are not bijective");
    }
}

StructuredValue RebindingCertificate::group(const TemplateDefinition & body, const TemplateFrame & frame) {
    if (!frame.communication) return nullptr;
    auto result = frame.communication->document();
    result.members().erase("peer_rows");
    auto ports = StructuredValue::array();
    for (const auto & port : body.ports) {
        if (port.relation == Relation::Communication || port.use == PortUse::Data)
            ports.push_back({{"name", port.name}, {"direction", std::string(direction_name(port.direction))}});
    }
    result["ports"] = std::move(ports);
    for (const auto name : {"collective_group", "direction", "participant_role"})
        if (const auto * field = frame.bindings.find(name)) result[name] = *field;
    return result;
}

std::set<StateAccess> TemplateFrame::state_need(const TemplateDefinition & body, const StateSlot & slot) const {
    std::set<StateAccess> need;
    for (std::size_t index = 0; index < body.kv_accesses.size(); ++index) {
        const auto & binding = state.kv.at(index);
        if (binding.pool == slot.state_domain && "kv:" + std::to_string(binding.layer) == slot.slot_name)
            need.insert(body.kv_accesses[index].access);
    }
    for (std::size_t index = 0; index < body.slot_accesses.size(); ++index) {
        const auto & access = body.slot_accesses[index];
        if (state.slots.at(index) == slot.state_domain && "slot:" + access.field == slot.slot_name) need.insert(access.access);
    }
    return need;
}

void TemplateLibrary::verify_rebindings(const TemplateFrame & root, const GraphInvocation * invocation) const {
    struct Grant {
        std::set<StateAccess> permissions;
        std::int64_t epoch;
        std::vector<KvBinding> coordinates;
    };
    using Grants = std::map<StateKey, Grant>;
    const auto coordinates = [](const TemplateFrame & frame, const StateSlot & slot) {
        std::vector<KvBinding> result;
        for (const auto & binding : frame.state.kv) {
            if (binding.pool == slot.state_domain && "kv:" + std::to_string(binding.layer) == slot.slot_name)
                result.push_back(binding);
        }
        return result;
    };
    const auto constrain = [](std::vector<KvBinding> & local, const std::vector<KvBinding> & inherited) {
        if (local.empty()) local = inherited;
        else if (!inherited.empty() && std::ranges::any_of(local, [&](const auto & binding) {
            return std::ranges::none_of(inherited, [&](const auto & bound) {
                return binding.pool == bound.pool && binding.layer == bound.layer
                    && binding.slice.token_bytes == bound.slice.token_bytes
                    && bound.slice.begin <= binding.slice.begin && binding.slice.end <= bound.slice.end;
            });
        })) unauthorized("child changes the incoming absolute KV coordinates");
    };
    const auto runtime_generations = invocation
        ? invocation->environment->get_or("pool_generations", StructuredValue::object()) : StructuredValue::object();
    const auto verify_pool = [&](const std::string & pool, std::int64_t generation) {
        if (generation < 0) unauthorized("pool generation must be nonnegative");
        if (!invocation) return;
        const auto bound = invocation->pools.find(pool);
        const auto owner = invocation->verified_pool_owners.find(pool);
        const auto & expected = owner == invocation->verified_pool_owners.end() ? pool : owner->second;
        if (bound == invocation->pools.end() || bound->second != expected
            || runtime_generations.get_or(bound->second, runtime_generations.get_or(pool, std::int64_t{0})) != generation)
            unauthorized("pool identity or generation differs from the delegated pool");
    };
    const auto verify = [&](const auto & visit, const TemplateFrame & frame, const Grants & inherited, bool delegated) -> void {
        const auto & body = *definitions.at(frame.definition);
        auto effective = inherited;
        if (invocation && frame.state_input && !frame.state_slots.empty() && (delegated || frame.rebinding)) {
            const auto bound = invocation->state_inputs.find(*frame.state_input);
            if (bound == invocation->state_inputs.end() || bound->second != frame.state)
                unauthorized("materialized state changes the delegated pool, layer or byte coordinates");
        }
        if (const auto & cert = frame.rebinding) {
            std::vector<Resource> target, runtime;
            for (const auto resource : frame.resources) {
                target.push_back(resources.at(resource));
                if (invocation) {
                    if (resource >= invocation->resources.size()) unauthorized("invocation has no certified resource");
                    runtime.push_back(invocation->resources[resource]);
                }
            }
            RebindingCertificate::verify_resources(cert->source_resources, target);
            if (cert->target_resources != target) unauthorized("target differs from the certified resource bindings");
            if (invocation) RebindingCertificate::verify_resources(target, runtime);
            if (cert->pool_generations != frame.pool_generations) unauthorized("pool generation differs from its certificate");
            for (const auto & [pool, generation] : cert->pool_generations) verify_pool(pool, generation);
            if (RebindingCertificate::group(body, frame) != cert->communication)
                unauthorized("communication group members, role, or direction differ from the certificate");
            if (invocation && frame.communication) {
                const auto & group = *frame.communication;
                if (group.operation == "transfer" && invocation->work) {
                    if (const auto * route = invocation->work->find("transfer"); route &&
                        (route->get_or("members", StructuredValue::array()) != StructuredValue(group.members) ||
                         route->get_or("channel", StructuredValue()) != StructuredValue(group.channel)))
                        unauthorized("invocation changes the certified transfer route");
                }
                if (const auto * parallel = invocation->environment->find("parallel");
                    parallel && parallel->at("rank") != StructuredValue(group.rank))
                    unauthorized("invocation changes the certified communication participant");
                if (const auto * role = frame.bindings.find("collective_group")) {
                    const auto * workers = invocation->environment->find("worker_roles");
                    const auto * worker = workers ? workers->find(std::to_string(group.rank)) : nullptr;
                    const auto * groups = worker ? worker->find("groups") : nullptr;
                    const auto * actual = groups ? groups->find(role->get<std::string>()) : nullptr;
                    if (!actual || actual->at("members") != StructuredValue(group.members) || actual->at("channel") != StructuredValue(group.channel))
                        unauthorized("invocation changes the certified communication group");
                }
            }
            Grants granted;
            for (const auto & row : cert->states) {
                const auto key = state_key(row.grant);
                const auto epoch = cert->pool_generations.find(row.grant.state_domain);
                if (row.grant.owner_scope != 0 || epoch == cert->pool_generations.end()
                    || !granted.emplace(key, Grant{row.grant.permissions, epoch->second, coordinates(frame, row.grant)}).second)
                    unauthorized("certificate has an invalid state slot or omits its pool generation");
                const auto from_parent = inherited.find(key);
                if (delegated && from_parent == inherited.end()) unauthorized("state slot was not delegated by the parent");
                RebindingCertificate{row.grant.permissions}.attenuate(frame.state_need(body, row.grant), row.source_delegable, row.target_grant);
                if (from_parent != inherited.end()) {
                    RebindingCertificate{row.grant.permissions}.attenuate({}, from_parent->second.permissions, row.target_grant);
                    if (epoch->second != from_parent->second.epoch) unauthorized("child changes the incoming pool generation");
                    constrain(granted.at(key).coordinates, from_parent->second.coordinates);
                }
            }
            for (const auto & slot : frame.state_slots) {
                const auto limit = granted.find(state_key(slot));
                if (limit == granted.end()) unauthorized("frame has an uncertified state slot");
            }
            effective = std::move(granted);
        }
        for (const auto & slot : frame.state_slots) {
            const auto key = state_key(slot);
            const auto generation = frame.pool_generations.find(slot.state_domain);
            const auto epoch = generation == frame.pool_generations.end() ? 0 : generation->second;
            const auto limit = effective.find(state_key(slot));
            if (limit == effective.end()) {
                if (delegated || frame.rebinding) unauthorized("state slot was not delegated by the parent");
                effective.emplace(key, Grant{slot.permissions, epoch, coordinates(frame, slot)});
                continue;
            }
            if (!std::ranges::includes(limit->second.permissions, slot.permissions) ||
                !std::ranges::includes(slot.permissions, frame.state_need(body, slot)))
                unauthorized("child state access exceeds the incoming delegation");
            if (epoch != limit->second.epoch)
                unauthorized("child state access changes the incoming pool generation");
            if (delegated && !frame.rebinding) {
                verify_pool(slot.state_domain, epoch);
                auto materialized = coordinates(frame, slot);
                constrain(materialized, limit->second.coordinates);
                limit->second.coordinates = std::move(materialized);
            }
            limit->second.permissions = slot.permissions;
        }
        if (delegated && !frame.rebinding)
            std::erase_if(effective, [&](const auto & row) {
                return std::ranges::none_of(frame.state_slots, [&](const auto & slot) { return row.first == state_key(slot); });
            });
        for (const auto & child : frame.children) visit(visit, child, effective, delegated || frame.rebinding.has_value());
    };
    verify(verify, root, Grants{}, false);
}

TemplateCall::Inputs TemplateCall::bind(const Parameters & parent, std::span<const StructuredValue> members) const {
    Parameters features;
    if (row) {
        if (row->member >= members.size()) throw std::invalid_argument("row call has no admitted member at " + std::to_string(row->member));
        members = members.subspan(row->member, 1);
        features = member_parameters(members.front());
    }
    Inputs result{ {}, members };
    for (const auto & [name, expression] : arguments)
        result.parameters.emplace(name, expression.evaluate(row ? features : parent));
    return result;
}

std::expected<Parameters, StructuredValue> TemplateDefinition::bind(Parameters arguments, const Parameters & constants) const {
    for (const auto & [name, value] : constants) {
        const auto [bound, inserted] = arguments.try_emplace(name, value);
        if (!inserted && bound->second != value)
            return std::expected<Parameters, StructuredValue>(std::unexpect, StructuredValue::SortedObject{{"fixed", name}, {"expected", value}, {"actual", bound->second}});
    }

    const auto names = std::views::keys(arguments);
    if (std::ranges::equal(parameters, names)) return arguments;

    std::vector<std::string> missing, unexpected;
    std::ranges::set_difference(parameters, names, std::back_inserter(missing));
    std::ranges::set_difference(names, parameters, std::back_inserter(unexpected));
    return std::expected<Parameters, StructuredValue>(std::unexpect, StructuredValue::SortedObject{{"missing", missing}, {"unexpected", unexpected}});
}

Parameters TemplateFrame::bind(const TemplateDefinition & body, Parameters arguments) const {
    auto input = body.bind(std::move(arguments), constants);
    if (!input) throw std::invalid_argument("template parameter contract at " + site + ": " + wire_json(input.error()).value());
    return std::move(input.value());
}

ObservedArguments ObservedArguments::capture(const Parameters & parameters, std::span<const StructuredValue> members) {
    ObservedArguments point{ parameters, {} };
    for (const auto & member : members) point.member_extents.push_back(member_extent(member));
    return point;
}

bool ObservedArguments::matches(const Parameters & arguments, const StructuredValue & work) const {
    if (parameters != arguments || (!member_extents.empty() &&
        !std::ranges::equal(member_extents, admitted_members(work), {}, std::identity{}, member_extent))) return false;
    for (const auto & [name, observed] : member_inputs) {
        const auto * input = work.find(name);
        if (!input || !input->is_array() || input->size() != observed.size()) return false;
        for (std::size_t index = 0; index < observed.size(); ++index) {
            Parameters features;
            for (const auto & [feature, value] : input->at(index).members()) {
                if (const auto * integer = std::get_if<std::int64_t>(&value.value)) features.emplace(feature, *integer);
                else if (const auto * flag = std::get_if<bool>(&value.value)) features.emplace(feature, *flag);
            }
            if (features != observed[index]) return false;
        }
    }
    return true;
}

bool TemplateGuard::evaluate(const Parameters & parameters) const {
    return extents.evaluate(parameters) && std::ranges::all_of(branches, [&](const Expression & rule) { return rule.evaluate(parameters) != 0; });
}

std::set<std::string> TemplateGuard::variables() const {
    auto result = extents.variables();
    for (const auto & rule : branches) result.merge(rule.variables());
    return result;
}

StructuredValue StateBindings::contract() const {
    std::map<std::string, std::pair<std::int64_t, std::int64_t>> bases;
    for (const auto & value : kv) {
        auto & [layer, byte] = bases.try_emplace(value.pool, value.layer, value.slice.begin).first->second;
        layer = std::min(layer, value.layer);
        byte = std::min(byte, value.slice.begin);
    }
    std::map<std::string, std::size_t> pools;
    const auto pool = [&](const std::string & name) { return pools.try_emplace(name, pools.size()).first->second; };
    StructuredValue result{{ "kv", StructuredValue::array() }, { "slots", StructuredValue::array() }};

    // Whole-pool relocation preserves relative layers and byte aliases, never overlapping independent slices.
    for (const auto & value : kv) {
        const auto & [first_layer, first_byte] = bases.at(value.pool);
        result["kv"].push_back({{ "pool", pool(value.pool) }, { "layer", value.layer - first_layer },
                                { "begin", value.slice.begin - first_byte },
                                { "token_bytes", value.slice.token_bytes }, { "bytes", value.slice.end - value.slice.begin }});
    }
    for (const auto & name : slots) result["slots"].push_back(pool(name));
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

} // namespace prologue
