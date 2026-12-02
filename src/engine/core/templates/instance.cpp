#include "core/contracts/json.hpp"
#include "core/contracts/checked_duration.hpp"

#include "core/templates/library.hpp"

#include <algorithm>
#include <limits>
#include <set>
#include <utility>
#include <vector>

namespace prologue {
namespace {

using Json = StructuredValue;

struct InstanceScope {
    const TemplateFrame * frame;
    std::optional<std::size_t> parent;
    std::size_t call;
    std::vector<std::size_t> events;
    std::vector<std::size_t> children;
    std::optional<std::size_t> member_root;
    std::vector<std::pair<std::size_t, std::size_t>> members;
    bool empty_effects;
    const FrameProof * proof;
};

struct GraphSize {
    std::size_t scopes = 0;
    std::size_t events = 0;
    std::size_t work = 0;
    std::size_t edges = 0;
};

class GraphInstantiation {
public:
    GraphInstantiation(const TemplateLibrary & library, const TemplateEntry & entry, const GraphInvocation & invocation,
                       std::vector<TemplateInterval> * origins)
        : library_(library),
          entry_(entry),
          invocation_(invocation),
          origins_(origins) {}

    Result<void> initialize() {
        const auto & invocation = invocation_;
        const auto & entry = entry_;
        const auto & library = library_;
        if (invocation.identity.empty() || !invocation.work || !invocation.work->is_object() || invocation.resources.size() != library.resources.size())
            return invalid_value("graph invocation requires an identity, work and explicit resource bindings");
        if (!invocation.environment || !invocation.environment->is_object())
            return invalid_value("invocation requires its target environment");
        GraphSize size;
        if (auto checked = validate_inputs(entry.frame, size); !checked) return checked;
        if (external_.size() != invocation.storage.size()) return invalid_value("invocation has unknown external storage bindings");
        if (state_inputs_.size() != invocation.state_inputs.size()) return invalid_value("invocation has unknown state inputs");
        std::set<std::string> signals;
        for (const auto & port : library.definitions[entry.frame.definition]->ports) {
            if (port.use != PortUse::Signal) continue;
            const auto signal = invocation.signals.find(port.name);
            if (signal == invocation.signals.end() || signal->second.empty()) return invalid_value("target completion signal has an empty identity");
            signals.insert(port.name);
        }
        if (signals.size() != invocation.signals.size()) return invalid_value("invocation has unknown completion signal bindings");
        graph_.environment = std::make_shared<const StructuredValue>(StructuredValue(*invocation.environment));
        graph_.resources.assign(invocation.resources.begin(), invocation.resources.end());
        scopes_.reserve(size.scopes);
        graph_.scopes.reserve(size.scopes);
        graph_.events.reserve(size.events);
        graph_.work.reserve(size.work);
        graph_.edges.reserve(size.edges);
        if (origins_) origins_->reserve(size.work);
        return {};
    }

    Result<CoarseGraph> instantiate() {
        if (origins_) origins_->clear();
        auto root = append(entry_.frame, std::nullopt, 0, invocation_.parameters, {}, invocation_.work, {}, false, entry_.proof.get());
        if (!root) return std::unexpected(std::move(root.error()));

        // Allocate all local boundaries before resolving cross-scope references; no event is copied or guessed.
        for (std::size_t scope = 0; scope < scopes_.size(); ++scope) {
            if (invocation_.stop.stop_requested())
                return std::unexpected(Diagnostic{ErrorCode::cancelled, "", "job cancelled"});
            const auto definition_id = scopes_[scope].frame->definition;
            const auto * bindings = scopes_[scope].frame;
            const auto & definition = *library_.definitions[definition_id];
            scopes_[scope].children.resize(definition.children.size());
            const auto mapped = definition.map_members ? definition.map_members->declared_child_slots() : std::set<std::size_t>{};
            for (std::size_t child = 0; child < definition.children.size(); ++child) {
                if (mapped.contains(child)) continue;
                const auto & call = definition.children[child];
                const auto & parent = graph_.scopes[scope].info;
                const auto members = admitted_members(*parent.work);
                if (!members) return std::unexpected(members.error());
                auto bound = call.bind(parent.parameters, *members);
                if (!bound) return std::unexpected(std::move(bound.error()));

                auto work = parent.work;

                // Row calls narrow the admitted batch; other children share the full action context.
                if (call.row) {
                    work = std::make_shared<const StructuredValue>(single_member_work(*work, bound->members.front()));
                }
                scopes_[scope].children[child] = scopes_.size();
                const auto * proof = scopes_[scope].proof;
                const auto * child_proof = proof && child < proof->children.size() ? proof->children[child].get() : nullptr;
                auto added = append(bindings->children[child], scope, child, std::move(bound->parameters), call.arguments,
                                    std::move(work), call.row, false, child_proof);
                if (!added) return std::unexpected(std::move(added.error()));
            }
            if (definition.map_members) {
                auto work = *graph_.scopes[scope].info.work;
                auto expanded = library_.expand_members(*bindings, work);
                if (!expanded) return std::unexpected(std::move(expanded.error()));
                const auto members = definition.map_members->input(work);
                if (!members) return std::unexpected(members.error());
                for (std::size_t position = 0; position < expanded->children.size(); ++position) {
                    const auto & [index, child] = expanded->children[position];
                    const auto & call = definition.children.at(child);
                    std::shared_ptr<RowCall> row;
                    if (call.row) {
                        row = std::make_shared<RowCall>(*call.row);
                        row->member = index;
                    }
                    const auto & binding = bindings->children.at(child);
                    Parameters arguments;
                    const auto & member = (*members)[index];
                    const auto features = member_parameters(member);
                    if (!features) return std::unexpected(features.error());
                    for (const auto & [name, expression] : call.arguments) {
                        const auto value = expression.evaluate_checked(*features);
                        if (!value) return std::unexpected(value.error());
                        arguments.emplace(name, *value);
                    }
                    auto member_work = single_member_work(work, member);
                    const auto * member_id = member.find("id");
                    const auto bind_slots = [&](const auto & visit, const TemplateFrame & prototype) -> Result<void> {
                        for (const auto & access : library_.definitions[prototype.definition]->slot_accesses) {
                            if (!member_id) return invalid_value("mapped state access requires a member identity", "/work/members");
                            member_work[access.members] = Json::array({*member_id});
                        }
                        for (const auto & nested : prototype.children)
                            if (auto bound_slot = visit(visit, nested); !bound_slot) return bound_slot;
                        return {};
                    };
                    if (auto slots = bind_slots(bind_slots, binding); !slots) return std::unexpected(std::move(slots.error()));
                    scopes_[scope].members.emplace_back(child, scopes_.size());
                    const auto * proof = scopes_[scope].proof;
                    const auto * member_proof = proof && position < proof->members.size() ? proof->members[position].get() : nullptr;
                    auto added = append(binding, scope, child, std::move(arguments), call.arguments,
                                        std::make_shared<const StructuredValue>(std::move(member_work)), std::move(row), true, member_proof);
                    if (!added) return std::unexpected(std::move(added.error()));
                }
                work["map_results"] = std::move(expanded->results);
                work["map_reductions"] = std::move(expanded->reductions);
                graph_.scopes[scope].info.work = std::make_shared<const StructuredValue>(std::move(work));
            }
        }
        for (std::size_t scope = 0; scope < scopes_.size(); ++scope)
            if (auto projected = body(scope); !projected) return std::unexpected(std::move(projected.error()));
        return std::move(graph_).freeze();
    }

private:
    Result<void> validate_inputs(const TemplateFrame & frame, GraphSize & size) {
        if (invocation_.stop.stop_requested())
            return std::unexpected(Diagnostic{ErrorCode::cancelled, "", "job cancelled"});
        const auto & definition = *library_.definitions[frame.definition];
        ++size.scopes;
        size.events += definition.events.size();
        size.work += definition.work.size();
        size.edges += definition.edges.size();

        if (frame.state_input) {
            if (!frame.accepts_state(invocation_.state_inputs))
                return invalid_value("invocation changes its state binding contract: " + *frame.state_input);
            state_inputs_.insert(*frame.state_input);
        }
        for (const auto & tensor : frame.tensors) {
            if (!tensor || !tensor->external) continue;
            const auto target = invocation_.storage.find(tensor->storage);
            if (target == invocation_.storage.end() || target->second.identity.empty() || target->second.version < 0) return invalid_value("invalid target storage identity or version");
            external_.insert(tensor->storage);
        }
        for (const auto & child : frame.children)
            if (auto checked = validate_inputs(child, size); !checked) return checked;
        return {};
    }

    Result<void> append(const TemplateFrame & frame, std::optional<std::size_t> parent, std::size_t call, Parameters arguments,
                const std::map<std::string, Expression> & relations, std::shared_ptr<const StructuredValue> work,
                std::shared_ptr<const RowCall> row, bool independent_member, const FrameProof * proof) {
        const auto & definition = *library_.definitions[frame.definition];
        auto parameters = frame.bind(definition, std::move(arguments));
        if (!parameters) return std::unexpected(std::move(parameters.error()));
        const auto guard = frame.guard.evaluate(*parameters);
        if (!guard) return std::unexpected(guard.error());
        if (!*guard) return invalid_value("target parameters do not satisfy the local template guard at " + frame.site);

        const auto identity = scopes_.size();
        auto member_root = parent ? scopes_.at(*parent).member_root : std::nullopt;
        if (independent_member) member_root = identity;
        graph_.scopes.push_back({
            ScopeInfo{ parent,
                      definition.role,
                      frame.site,
                      definition.implementation,
                      *std::move(parameters),
                      frame.constants,
                      relations, std::move(work),
                      frame.bindings, {}, std::move(row) },
            {}
        });

        // Empty-extent checks select a template. Only native branch predicates describe the work being timed.
        graph_.scopes.back().info.guards = frame.guard.branches;
        graph_.scopes.back().communication = frame.communication;
        bool empty = false;
        if (definition.empty_members_no_effects) {
            const auto members = definition.map_members->input(*graph_.scopes.back().info.work);
            if (!members) return std::unexpected(members.error());
            empty = members->empty();
        }
        for (const auto & storage : frame.allocations) {
            if (empty) break;
            const auto local = member_storage(member_root, storage);
            if (external_.contains(local) || !allocations_.emplace(local, identity).second)
                return invalid_value("local storage must have one allocating call: " + storage);
        }
        for (std::size_t slot = 0; slot < definition.resources.size(); ++slot) {
            const auto & actual = graph_.resources.at(frame.resources[slot]);
            const auto & expected = definition.resources[slot];
            if (actual.kind != expected.kind || actual.role != expected.role || actual.serial != expected.serial)
                return invalid_value("invocation binds an incompatible execution resource");
        }
        std::vector<std::size_t> events;
        std::map<std::size_t, std::size_t> boundaries;
        for (const auto resource : definition.events) {
            const auto index = graph_.events.size();
            if (empty) {
                const auto [prior, inserted] = boundaries.try_emplace(resource, index);
                events.push_back(prior->second);
                if (!inserted) continue;
            } else events.push_back(index);
            graph_.events.push_back({identity, frame.resources[resource]});
        }
        scopes_.push_back({ &frame, parent, call, std::move(events), {}, member_root, {}, empty, proof });
        return {};
    }

    static std::string member_storage(std::optional<std::size_t> owner, const std::string & binding) {
        return owner ? "member/" + std::to_string(*owner) + "/" + binding : binding;
    }

    std::size_t event(std::size_t scope, const TemplateReference & reference) const {
        return std::visit(Overloaded{
            [&](ImportedSlotRef imported) {
                const auto & node = scopes_[scope];
                const auto parent = *node.parent;
                const auto & caller = *library_.definitions[scopes_[parent].frame->definition];
                return event(parent, caller.children[node.call].imports[imported.slot]);
            },
            [&](ChildExportRef ref) {
                const auto child = scopes_[scope].children.at(ref.child);
                return event(child, library_.definitions[scopes_[child].frame->definition]->exports[ref.event]);
            },
            [&](LocalEventRef local) { return scopes_[scope].events.at(local.event); },
        }, reference);
    }

    Result<void> body(std::size_t scope) {
        const auto & node = scopes_[scope];
        const auto & frame = *node.frame;
        const auto & definition = *library_.definitions[frame.definition];
        const auto & state = frame.state_input ? invocation_.state_inputs.at(*frame.state_input) : frame.state;
        using SlotKey = std::pair<std::string, std::string>;
        std::map<SlotKey, std::set<SlotKey>> relocations;
        for (std::size_t index = 0; index < frame.state.slots.size(); ++index) {
            const auto name = "slot:" + definition.slot_accesses[index].field;
            relocations[{frame.state.slots[index], name}].emplace(state.slots[index], name);
        }
        for (std::size_t index = 0; index < frame.state.kv.size(); ++index) {
            const auto & original = frame.state.kv[index];
            const auto & bound = state.kv[index];
            relocations[{original.pool, "kv:" + std::to_string(original.layer)}].emplace(
                bound.pool, "kv:" + std::to_string(bound.layer));
        }
        const auto pool_owner = [&](const std::string & pool) -> Result<const std::string *> {
            const auto found = invocation_.pools.find(pool);
            if (found == invocation_.pools.end()) return invalid_value("invocation has no state pool: " + pool);
            return &found->second;
        };
        auto & declarations = graph_.scopes[scope].info.state_slots;
        for (const auto & slot : frame.state_slots) {
            if (node.empty_effects) break;
            if (slot.owner_scope != 0) return invalid_value("template state slot must be owned by its local frame");
            const auto variants = relocations.find({slot.state_domain, slot.slot_name});
            if (variants == relocations.end()) {
                const auto pool = pool_owner(slot.state_domain);
                if (!pool) return std::unexpected(pool.error());
                declarations.push_back({scope, **pool, slot.slot_name, slot.permissions});
            } else {
                for (const auto & [pool, name] : variants->second) {
                    const auto target = pool_owner(pool);
                    if (!target) return std::unexpected(target.error());
                    declarations.push_back({scope, **target, name, slot.permissions});
                }
            }
        }
        for (std::size_t index = 0; !node.empty_effects && index < definition.slot_accesses.size(); ++index) {
            const auto & access = definition.slot_accesses[index];
            const auto pool = pool_owner(state.slots[index]);
            if (!pool) return std::unexpected(pool.error());
            auto requests = JsonCursor(*graph_.scopes[scope].info.work, "/work").read<std::vector<std::string>>(access.members);
            if (!requests) return std::unexpected(std::move(requests.error()));
            graph_.scopes[scope].slot_accesses.push_back({
                { **pool,
                 access.field,
                 access.access,
                 access.members,
                 *std::move(requests),
                 access.publication },
                event(scope, access.start),
                event(scope, access.finish)
            });
        }

        for (std::size_t index = 0; !node.empty_effects && index < definition.kv_accesses.size(); ++index) {
            const auto & access = definition.kv_accesses[index];
            const auto & binding = state.kv[index];
            const auto pool = pool_owner(binding.pool);
            if (!pool) return std::unexpected(pool.error());
            auto regions = access.rule.evaluate(*graph_.scopes[scope].info.work);
            if (!regions) return std::unexpected(std::move(regions.error()));
            graph_.scopes[scope].kv_accesses.push_back({
                { **pool,
                 binding.layer,
                 access.access,
                 binding.slice,
                 *std::move(regions),
                 access.rule },
                event(scope, access.start),
                event(scope, access.finish)
            });
        }
        const auto & info = graph_.scopes[scope].info;
        std::optional<QualifiedGeometry> qualified;
        const auto * geometry = node.proof && node.proof->applies(definition, info.parameters, *info.work, node.empty_effects)
            ? &node.proof->geometry : nullptr;
        if (!geometry) {
            auto bound = qualify_geometry(definition, info.parameters, info.work.get());
            if (!bound) return std::unexpected(std::move(bound.error()));
            qualified = *std::move(bound);
            geometry = &*qualified;
        }
        for (std::size_t interval = 0; !node.empty_effects && interval < definition.work.size(); ++interval) {
            const auto & piece = definition.work[interval];
            graph_.work.push_back({ scope, frame.resources[piece.resource], piece.kind, event(scope, piece.start),
                                    event(scope, piece.finish), piece.copy, geometry->repeats[interval] });
            if (origins_) origins_->push_back({ frame.definition, interval, !node.member_root && std::holds_alternative<FixedRepeat>(piece.repeat) && !definition.map_members });
        }
        if (!node.empty_effects)
            for (const auto & edge : definition.edges) graph_.edges.push_back({ event(scope, edge.source), event(scope, edge.target), edge.kind });
        const auto member_event = [&](std::size_t member, std::size_t ordinal) {
            return event(member, library_.definitions.at(scopes_[member].frame->definition)->exports.at(ordinal));
        };
        const auto mapped = definition.map_members ? definition.map_members->declared_child_slots() : std::set<std::size_t>{};
        std::set<std::tuple<std::size_t, std::size_t, Relation>> member_links;
        for (std::size_t index = 0; index < node.members.size(); ++index) {
            const auto & [slot, child] = node.members[index];
            for (const auto & link : definition.member_edges) {
                const auto & [source, target, kind] = link.edge;
                if (link.adjacent) {
                    if (index == 0) continue;
                    const auto from = definition.member_export(source, node.members[index - 1].first, kind);
                    const auto to = definition.member_export(target, slot, kind);
                    if (from && to)
                        member_links.emplace(member_event(node.members[index - 1].second, *from), member_event(child, *to), kind);
                } else if (const auto * from_child = std::get_if<ChildExportRef>(&source);
                           from_child && mapped.contains(from_child->child)) {
                    if (kind == Relation::Order && index + 1 != node.members.size()) continue;
                    if (const auto from = definition.member_export(source, slot, kind))
                        member_links.emplace(member_event(child, *from), event(scope, target), kind);
                } else {
                    if (kind == Relation::Order && index != 0) continue;
                    if (const auto to = definition.member_export(target, slot, kind))
                        member_links.emplace(event(scope, source), member_event(child, *to), kind);
                }
            }
        }
        for (const auto & [source, target, kind] : member_links) graph_.edges.push_back({source, target, kind});

        for (std::size_t port = 0; port < definition.ports.size(); ++port) {
            const auto & description = definition.ports[port];
            GraphPort boundary{ description.name, description.direction, description.use, description.relation, event(scope, description.event), std::nullopt };
            if (description.wait) boundary.wait = StreamWait<std::size_t>{ frame.resources[description.wait->resource], event(scope, description.wait->begin) };
            if (description.rendezvous) boundary.rendezvous = event(scope, *description.rendezvous);
            if (description.use == PortUse::Signal) {
                if (scope != 0) return invalid_value("completion signal is not exposed on the action boundary");
                boundary.signal = invocation_.signals.at(description.name);
            }
            if (description.tensor) {
                const auto & binding = *frame.tensors[port];

                const auto local = binding.external ? binding.storage : member_storage(node.member_root, binding.storage);
                auto storage = invocation_.identity + "/" + local;
                auto version = binding.version;
                if (binding.external) {
                    const auto bound = invocation_.storage.find(binding.storage);
                    if (bound == invocation_.storage.end()) return invalid_value("unknown external storage: " + binding.storage, "/storage");
                    const auto & target = bound->second;
                    storage = target.identity;
                    if (version > std::numeric_limits<std::int64_t>::max() - target.version) return invalid_value("target tensor version overflows");
                    version += target.version;
                }

                // Local values are fresh; existing allocations and epochs come only from the target resource owner.
                const auto & resolved = *geometry->ports[port];
                TensorObservation tensor{ invocation_.identity + "/" + member_storage(node.member_root, binding.value),
                                          std::move(storage),
                                          version,
                                          resolved.layout.dtype,
                                          resolved.layout.shape,
                                          description.tensor->shape };
                if (resolved.packing) {
                    const bool requires_row_writers = boundary.direction == Direction::Output
                        && library_.has_row_writers(frame, boundary.name);
                    tensor.packing = std::make_shared<const PackedRows>(
                        resolved.packing->rule, *resolved.packing->slices, requires_row_writers);
                }
                if (!binding.external) {

                    // The invocation owns fresh storage unless a nested call declares its allocation.
                    const auto owner = allocations_.find(local);
                    tensor.allocation = owner == allocations_.end() ? node.member_root.value_or(0) : owner->second;
                }
                tensor.buffer = binding.buffer;
                const auto & row = graph_.scopes[scope].info.row_call;
                if (node.member_root && row && boundary.direction == Direction::Output
                    && boundary.name == row->destination_port) {
                    const auto owner = graph_.packed_row_owner(scope, *row);
                    if (!owner) return std::unexpected(owner.error());
                    const auto output = graph_.scopes[*owner].port(row->parent_port, Direction::Output);
                    if (!output) return std::unexpected(output.error());
                    if (!(*output)->tensor) return invalid_value("packing owner has no output tensor");
                    const auto & packed = *(*output)->tensor;
                    tensor.storage = packed.storage;
                    tensor.version = packed.version;
                    tensor.allocation = packed.allocation;
                    tensor.writer = scope;
                } else if (binding.writer) {
                    std::size_t writer = 0;
                    std::size_t first = 0;
                    if (node.member_root) {
                        std::vector<std::size_t> path;
                        for (auto current = *node.member_root; scopes_[current].parent; current = *scopes_[current].parent)
                            path.push_back(scopes_[current].call);
                        std::ranges::reverse(path);
                        if (binding.writer->size() >= path.size()
                            && std::ranges::equal(path, std::span(*binding.writer).first(path.size()))) {
                            writer = *node.member_root;
                            first = path.size();
                        }
                    }
                    for (const auto child : std::span(*binding.writer).subspan(first)) writer = scopes_[writer].children.at(child);
                    tensor.writer = writer;
                }
                boundary.tensor = std::move(tensor);
            }
            graph_.scopes[scope].ports.push_back(std::move(boundary));
        }
        return {};
    }

    const TemplateLibrary & library_;
    const TemplateEntry & entry_;
    const GraphInvocation & invocation_;
    std::vector<TemplateInterval> * origins_;
    std::set<std::string> state_inputs_;
    GraphBuilder graph_;
    std::vector<InstanceScope> scopes_;
    std::set<std::string> external_;
    std::map<std::string, std::size_t> allocations_;
};

} // namespace

Result<CoarseGraph> TemplateLibrary::instantiate(const TemplateEntry & entry, const GraphInvocation & invocation,
                                         std::vector<TemplateInterval> * origins) const {
    if (invocation.stop.stop_requested())
        return std::unexpected(Diagnostic{ErrorCode::cancelled, "", "job cancelled"});
    if (&invocation.domain != &domain && invocation.domain != domain)
        return invalid_value("target implementation domain differs from the template source");
    if (!invocation.environment || !invocation.environment->is_object())
        return invalid_value("invocation requires its target environment");
    if (auto authorized = verify_rebindings(entry.frame, &invocation); !authorized)
        return std::unexpected(std::move(authorized.error()));
    GraphInstantiation instantiation(*this, entry, invocation, origins);
    return instantiation.initialize().and_then([&] { return instantiation.instantiate(); });
}

} // namespace prologue
