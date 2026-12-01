#include "core/contracts/json.hpp"

#include "core/templates/library.hpp"

#include <algorithm>
#include <functional>
#include <iterator>
#include <ranges>
#include <tuple>
#include <utility>

namespace prologue {
namespace {

Result<std::pair<std::int64_t, std::int64_t>> member_extent(const StructuredValue & member) {
    return member_parameters(member).transform([](const Parameters & fields) {
        return std::pair{fields.find("context_tokens")->second, fields.find("new_tokens")->second};
    });
}

std::unexpected<Diagnostic> unauthorized(std::string_view reason) {
    return std::unexpected(Diagnostic{ErrorCode::unauthorized_rebinding, "/frame/rebinding", std::string(reason)});
}

using StateKey = std::tuple<std::size_t, std::string, std::string>;

StateKey state_key(const StateSlot & slot) {
    return {slot.owner_scope, slot.state_domain, slot.slot_name};
}

Result<std::set<StateAccess>> read_permissions(const JsonCursor & row, std::string_view key) {
    auto fields = row.read<std::vector<std::string>>(key);
    if (!fields) return std::unexpected(std::move(fields.error()));
    std::set<StateAccess> result;
    for (const auto & item : *fields) {
        auto access = state_access(item);
        if (!access) return std::unexpected(std::move(access.error()));
        if (!result.insert(*access).second) return unauthorized("duplicate state permission");
    }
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

Result<RebindingCertificate> RebindingCertificate::read(const StructuredValue & value) {
    constexpr std::string_view path = "/frame/rebinding";
    if (!value.is_object()) return invalid_value("expected a rebinding certificate", std::string(path));
    if (auto checked = require_fields(value.members(), {"state_permissions", "source_resources", "target_resources", "pool_generations", "communication"},
                                     path); !checked)
        return std::unexpected(std::move(checked.error()));
    RebindingCertificate result;
    const JsonCursor cursor(value, std::string(path));
    if (auto states = read_rows(cursor, "state_permissions", result.states, [](const StructuredValue & field) -> Result<StateDelegation> {
        const JsonCursor row(field, "/frame/rebinding/state_permissions");
        if (!field.is_object()) return invalid_value("expected a state delegation", row.pointer());
        if (auto checked = require_fields(field.members(), {"grant", "source_delegable", "target_grant"}, row.pointer()); !checked)
            return std::unexpected(std::move(checked.error()));
        auto decoded_grant = parse_field(row, "grant", StateSlot::read);
        if (!decoded_grant) return std::unexpected(std::move(decoded_grant.error()));
        auto decoded_source_delegable = read_permissions(row, "source_delegable");
        if (!decoded_source_delegable) return std::unexpected(std::move(decoded_source_delegable.error()));
        auto decoded_target_grant = read_permissions(row, "target_grant");
        if (!decoded_target_grant) return std::unexpected(std::move(decoded_target_grant.error()));
        return StateDelegation{*std::move(decoded_grant),
            *std::move(decoded_source_delegable), *std::move(decoded_target_grant)};
    }); !states) return std::unexpected(std::move(states.error()));
    if (auto resources = read_rows(cursor, "source_resources", result.source_resources, Resource::read); !resources)
        return std::unexpected(std::move(resources.error()));
    if (auto resources = read_rows(cursor, "target_resources", result.target_resources, Resource::read); !resources)
        return std::unexpected(std::move(resources.error()));
    auto generations = cursor.read<Parameters>("pool_generations");
    if (!generations) return std::unexpected(std::move(generations.error()));
    result.pool_generations = *std::move(generations);
    auto communication = cursor.read<StructuredValue>("communication");
    if (!communication) return std::unexpected(std::move(communication.error()));
    result.communication = *std::move(communication);
    return result;
}

Result<void> RebindingCertificate::verify_resources(std::span<const Resource> source, std::span<const Resource> target) {
    if (source.size() != target.size()) return unauthorized("resource map is incomplete");
    for (std::size_t left = 0; left < source.size(); ++left) {
        if (static_cast<const ResourceClass &>(source[left]) != static_cast<const ResourceClass &>(target[left]))
            return unauthorized("resource map changes the resource class");
        for (std::size_t right = 0; right < left; ++right)
            if (aliases(source[left], source[right]) != aliases(target[left], target[right]))
                return unauthorized("resource alias classes are not bijective");
    }
    return {};
}

StructuredValue RebindingCertificate::group(const TemplateDefinition & body, const TemplateFrame & frame) {
    if (!frame.communication) return nullptr;
    auto result = frame.communication->document(false);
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

Result<void> TemplateLibrary::verify_rebindings(const TemplateFrame & root, const GraphInvocation * invocation) const {
    struct Verification {
        const TemplateLibrary & library;
        const GraphInvocation * invocation;
        Parameters generations;

        Result<void> run(const TemplateFrame & frame) const { return visit(frame, {}, false); }

    private:
        struct Grant {
            std::set<StateAccess> permissions;
            std::int64_t epoch;
            std::vector<KvBinding> coordinates;
        };
        using Grants = std::map<StateKey, Grant>;
        static std::vector<KvBinding> coordinates(const TemplateFrame & frame, const StateSlot & slot) {
            std::vector<KvBinding> result;
            for (const auto & binding : frame.state.kv) {
                if (binding.pool == slot.state_domain && "kv:" + std::to_string(binding.layer) == slot.slot_name)
                    result.push_back(binding);
            }
            return result;
        }

        static Result<void> constrain(std::vector<KvBinding> & local, const std::vector<KvBinding> & inherited) {
            if (local.empty()) local = inherited;
            else if (!inherited.empty() && std::ranges::any_of(local, [&](const auto & binding) {
                return std::ranges::none_of(inherited, [&](const auto & bound) {
                    return binding.pool == bound.pool && binding.layer == bound.layer
                        && binding.slice.token_bytes == bound.slice.token_bytes
                        && bound.slice.begin <= binding.slice.begin && binding.slice.end <= bound.slice.end;
                });
            })) return unauthorized("child changes the incoming absolute KV coordinates");
            return {};
        }

        Result<void> verify_pool(const std::string & pool, std::int64_t generation) const {
            if (generation < 0) return unauthorized("pool generation must be nonnegative");
            if (!invocation) return {};
            const auto bound = invocation->pools.find(pool);
            const auto owner = invocation->verified_pool_owners.find(pool);
            const auto & expected = owner == invocation->verified_pool_owners.end() ? pool : owner->second;
            if (bound == invocation->pools.end() || bound->second != expected)
                return unauthorized("pool identity or generation differs from the delegated pool");
            auto epoch = generations.find(bound->second);
            if (epoch == generations.end()) epoch = generations.find(pool);
            if ((epoch == generations.end() ? 0 : epoch->second) != generation)
                return unauthorized("pool identity or generation differs from the delegated pool");
            return {};
        }

        Result<void> verify_group(const TemplateFrame & frame, const CommunicationGroup & group) const {
            if (group.operation == "transfer" && invocation->work) {
                const auto route = JsonCursor(*invocation->work, "/work").optional_field("transfer");
                if (!route) return std::unexpected(route.error());
                if (*route) {
                    const auto members = (**route).read<std::vector<std::int64_t>>("members");
                    if (!members) return std::unexpected(members.error());
                    const auto channel = (**route).read<std::string>("channel");
                    if (!channel) return std::unexpected(channel.error());
                    if (*members != group.members || *channel != group.channel)
                        return unauthorized("invocation changes the certified transfer route");
                }
            }
            const JsonCursor environment(*invocation->environment, "/environment");
            const auto parallel = environment.optional_field("parallel");
            if (!parallel) return std::unexpected(parallel.error());
            if (*parallel) {
                const auto rank = (**parallel).read<std::int64_t>("rank");
                if (!rank) return std::unexpected(rank.error());
                if (*rank != group.rank) return unauthorized("invocation changes the certified communication participant");
            }
            if (!frame.bindings.contains("collective_group")) return {};
            const auto role = JsonCursor(frame.bindings, "/frame/bindings").read<std::string>("collective_group");
            if (!role) return std::unexpected(role.error());
            const auto actual = environment.field("worker_roles").and_then([&](const JsonCursor & workers) {
                return workers.field(std::to_string(group.rank));
            }).and_then([](const JsonCursor & worker) { return worker.field("groups"); })
              .and_then([&](const JsonCursor & groups) { return groups.field(*role); });
            if (!actual) return std::unexpected(actual.error());
            const auto members = actual->read<std::vector<std::int64_t>>("members");
            if (!members) return std::unexpected(members.error());
            const auto channel = actual->read<std::string>("channel");
            if (!channel) return std::unexpected(channel.error());
            if (*members != group.members || *channel != group.channel)
                return unauthorized("invocation changes the certified communication group");
            return {};
        }

        Result<void> visit(const TemplateFrame & frame, const Grants & inherited, bool delegated) const {
            if (frame.definition >= library.definitions.size()) return invalid_value("template frame refers to an unknown definition");
            const auto & body = *library.definitions[frame.definition];
            if (body.kv_accesses.size() != frame.state.kv.size() || body.slot_accesses.size() != frame.state.slots.size())
                return invalid_value("template frame does not match its definition");
            auto effective = inherited;
            if (invocation && frame.state_input && !frame.state_slots.empty() && (delegated || frame.rebinding)) {
                const auto bound = invocation->state_inputs.find(*frame.state_input);
                if (bound == invocation->state_inputs.end() || bound->second != frame.state)
                    return unauthorized("materialized state changes the delegated pool, layer or byte coordinates");
            }
            if (const auto & cert = frame.rebinding) {
                std::vector<Resource> target, runtime;
                for (const auto resource : frame.resources) {
                    if (resource >= library.resources.size()) return unauthorized("template has no certified resource");
                    target.push_back(library.resources[resource]);
                    if (invocation) {
                        if (resource >= invocation->resources.size()) return unauthorized("invocation has no certified resource");
                        runtime.push_back(invocation->resources[resource]);
                    }
                }
                if (auto checked = RebindingCertificate::verify_resources(cert->source_resources, target); !checked) return checked;
                if (cert->target_resources != target) return unauthorized("target differs from the certified resource bindings");
                if (invocation) {
                    if (auto checked = RebindingCertificate::verify_resources(target, runtime); !checked) return checked;
                }
                if (cert->pool_generations != frame.pool_generations) return unauthorized("pool generation differs from its certificate");
                for (const auto & [pool, generation] : cert->pool_generations)
                    if (auto checked = verify_pool(pool, generation); !checked) return checked;
                if (RebindingCertificate::group(body, frame) != cert->communication)
                    return unauthorized("communication group members, role, or direction differ from the certificate");
                if (invocation && frame.communication)
                    if (auto checked = verify_group(frame, *frame.communication); !checked) return checked;
                Grants granted;
                for (const auto & row : cert->states) {
                    const auto key = state_key(row.grant);
                    const auto epoch = cert->pool_generations.find(row.grant.state_domain);
                    if (row.grant.owner_scope != 0 || epoch == cert->pool_generations.end()
                        || !granted.emplace(key, Grant{row.grant.permissions, epoch->second, coordinates(frame, row.grant)}).second)
                        return unauthorized("certificate has an invalid state slot or omits its pool generation");
                    const auto from_parent = inherited.find(key);
                    if (delegated && from_parent == inherited.end()) return unauthorized("state slot was not delegated by the parent");
                    const RebindingCertificate certificate{row.grant.permissions};
                    auto attenuated = certificate.attenuate(frame.state_need(body, row.grant), row.source_delegable, row.target_grant);
                    if (!attenuated) return std::unexpected(std::move(attenuated.error()));
                    if (from_parent != inherited.end()) {
                        auto inherited_grant = certificate.attenuate({}, from_parent->second.permissions, row.target_grant);
                        if (!inherited_grant) return std::unexpected(std::move(inherited_grant.error()));
                        if (epoch->second != from_parent->second.epoch) return unauthorized("child changes the incoming pool generation");
                        if (auto checked = constrain(granted.at(key).coordinates, from_parent->second.coordinates); !checked) return checked;
                    }
                }
                for (const auto & slot : frame.state_slots) {
                    const auto limit = granted.find(state_key(slot));
                    if (limit == granted.end()) return unauthorized("frame has an uncertified state slot");
                }
                effective = std::move(granted);
            }
            for (const auto & slot : frame.state_slots) {
                const auto key = state_key(slot);
                const auto generation = frame.pool_generations.find(slot.state_domain);
                const auto epoch = generation == frame.pool_generations.end() ? 0 : generation->second;
                const auto limit = effective.find(state_key(slot));
                if (limit == effective.end()) {
                    if (delegated || frame.rebinding) return unauthorized("state slot was not delegated by the parent");
                    effective.emplace(key, Grant{slot.permissions, epoch, coordinates(frame, slot)});
                    continue;
                }
                if (!std::ranges::includes(limit->second.permissions, slot.permissions) ||
                    !std::ranges::includes(slot.permissions, frame.state_need(body, slot)))
                    return unauthorized("child state access exceeds the incoming delegation");
                if (epoch != limit->second.epoch)
                    return unauthorized("child state access changes the incoming pool generation");
                if (delegated && !frame.rebinding) {
                    if (auto checked = verify_pool(slot.state_domain, epoch); !checked) return checked;
                    auto materialized = coordinates(frame, slot);
                    if (auto checked = constrain(materialized, limit->second.coordinates); !checked) return checked;
                    limit->second.coordinates = std::move(materialized);
                }
                limit->second.permissions = slot.permissions;
            }
            if (delegated && !frame.rebinding)
                std::erase_if(effective, [&](const auto & row) {
                    return std::ranges::none_of(frame.state_slots, [&](const auto & slot) { return row.first == state_key(slot); });
                });
            for (const auto & child : frame.children)
                if (auto checked = visit(child, effective, delegated || frame.rebinding.has_value()); !checked) return checked;
            return {};
        }
    };
    Parameters generations;
    if (invocation) {
        if (!invocation->environment) return invalid_value("invocation requires its target environment", "/environment");
        auto parsed = JsonCursor(*invocation->environment, "/environment").read_or("pool_generations", Parameters{});
        if (!parsed) return std::unexpected(std::move(parsed.error()));
        generations = *std::move(parsed);
    }
    return Verification{*this, invocation, std::move(generations)}.run(root);
}

Result<TemplateCall::Inputs> TemplateCall::bind(const Parameters & parent, std::span<const StructuredValue> members) const {
    Parameters features;
    if (row) {
        if (row->member >= members.size()) return invalid_value("row call has no admitted member at " + std::to_string(row->member));
        members = members.subspan(row->member, 1);
        auto parsed = member_parameters(members.front());
        if (!parsed) return std::unexpected(std::move(parsed.error()));
        features = *std::move(parsed);
    }
    Inputs result{ {}, members };
    for (const auto & [name, expression] : arguments) {
        auto value = expression.evaluate_checked(row ? features : parent);
        if (!value) return std::unexpected(std::move(value.error()));
        result.parameters.emplace(name, *value);
    }
    return result;
}

std::expected<Parameters, StructuredValue> TemplateDefinition::bind(Parameters arguments, const Parameters & constants,
                                                                    const std::set<std::string> & unavailable) const {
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
    if (!unavailable.empty()) {
        std::erase_if(missing, [&](const auto & name) { return unavailable.contains(name); });
        for (const auto & name : unavailable)
            if (!parameters.contains(name)) unexpected.push_back(name);
        if (missing.empty() && unexpected.empty()) return arguments;
    }
    return std::expected<Parameters, StructuredValue>(std::unexpect, StructuredValue::SortedObject{{"missing", missing}, {"unexpected", unexpected}});
}

Result<Parameters> TemplateFrame::bind(const TemplateDefinition & body, Parameters arguments) const {
    auto input = body.bind(std::move(arguments), constants);
    if (input) return *std::move(input);
    auto encoded = wire_json(input.error());
    if (!encoded) return std::unexpected(std::move(encoded.error()));
    return invalid_value("template parameter contract at " + site + ": " + *encoded);
}

Result<ObservedArguments> ObservedArguments::capture(const Parameters & parameters, std::span<const StructuredValue> members) {
    if (parameters.contains("member_extents") || parameters.contains("member_inputs"))
        return invalid_value("member evidence belongs to the observation, outside its scalar parameters");
    ObservedArguments point{parameters, {}};
    for (const auto & member : members) {
        auto extent = member_extent(member);
        if (!extent) return std::unexpected(std::move(extent.error()));
        point.member_extents.push_back(*extent);
    }
    return point;
}

Result<bool> ObservedArguments::matches(const Parameters & arguments, const StructuredValue & work) const {
    if (parameters != arguments) return false;
    if (!member_extents.empty()) {
        const auto members = admitted_members(work);
        if (!members) return std::unexpected(members.error());
        if (members->size() != member_extents.size()) return false;
        for (std::size_t index = 0; index < members->size(); ++index) {
            const auto extent = member_extent((*members)[index]);
            if (!extent) return std::unexpected(extent.error());
            if (*extent != member_extents[index]) return false;
        }
    }
    for (const auto & [name, observed] : member_inputs) {
        const auto * input = work.find(name);
        if (!input || !input->is_array() || input->size() != observed.size()) return false;
        for (std::size_t index = 0; index < observed.size(); ++index) {
            Parameters features;
            const auto & member = input->elements()[index];
            if (!member.is_object()) return invalid_value("expected an observed member feature object");
            for (const auto & [feature, value] : member.members()) {
                if (const auto * integer = std::get_if<std::int64_t>(&value.value)) features.emplace(feature, *integer);
                else if (const auto * flag = std::get_if<bool>(&value.value)) features.emplace(feature, *flag);
            }
            if (features != observed[index]) return false;
        }
    }
    return true;
}

Result<bool> TemplateGuard::evaluate(const Parameters & parameters) const {
    return evaluate_partial(parameters, {}).transform([](GuardTruth truth) { return truth == GuardTruth::True; });
}

Result<GuardTruth> TemplateGuard::evaluate_partial(const Parameters & parameters,
                                                 const std::set<std::string> & unavailable) const {
    auto result = extents.evaluate_conjuncts(parameters, unavailable);
    for (const auto & branch : branches) join_guard(result, branch.evaluate_conjuncts(parameters, unavailable));
    return result;
}

std::set<std::string> TemplateGuard::variables() const {
    auto result = extents.variables();
    for (const auto & rule : branches) result.merge(rule.variables());
    return result;
}

StateContract StateBindings::contract() const {
    std::map<std::string, std::pair<std::int64_t, std::int64_t>> bases;
    for (const auto & value : kv) {
        auto & [layer, byte] = bases.try_emplace(value.pool, value.layer, value.slice.begin).first->second;
        layer = std::min(layer, value.layer);
        byte = std::min(byte, value.slice.begin);
    }
    std::map<std::string, std::size_t> pools;
    const auto pool = [&](const std::string & name) { return pools.try_emplace(name, pools.size()).first->second; };
    StateContract result;

    // Whole-pool relocation preserves relative layers and byte aliases, never overlapping independent slices.
    for (const auto & value : kv) {
        const auto & [first_layer, first_byte] = bases.at(value.pool);
        result.kv.push_back({pool(value.pool), value.layer - first_layer, value.slice.begin - first_byte,
                             value.slice.token_bytes, value.slice.end - value.slice.begin});
    }
    for (const auto & name : slots) result.slots.push_back(pool(name));
    return result;
}

bool TemplateFrame::accepts_state(const std::map<std::string, StateBindings> & inputs) const {
    if (!state_input) return true;
    const auto it = inputs.find(*state_input);
    return it != inputs.end() && it->second.contract() == state.contract();
}

Result<std::map<std::string, StateBindings>> TemplateFrame::state_inputs() const {
    std::map<std::string, StateBindings> result;
    std::vector<const TemplateFrame *> pending{ this };
    for (std::size_t index = 0; index < pending.size(); ++index) {
        const auto & frame = *pending[index];
        if (frame.state_input) {
            const auto [found, inserted] = result.emplace(*frame.state_input, frame.state);
            if (!inserted && found->second != frame.state)
                return invalid_value("template state input has conflicting source bindings: " + *frame.state_input);
        }
        for (const auto & child : frame.children) pending.push_back(&child);
    }
    return result;
}

} // namespace prologue
