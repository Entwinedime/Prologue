#include "core/contracts/json.hpp"
#include "core/contracts/checked_duration.hpp"

#include "core/templates/library.hpp"

#include <algorithm>
#include <limits>
#include <set>
#include <stdexcept>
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
          origins_(origins) {
        if (invocation.identity.empty() || !invocation.work || !invocation.work->is_object() || invocation.resources.size() != library.resources.size())
            throw std::invalid_argument("graph invocation requires an identity, work and explicit resource bindings");
        if (!invocation.environment || !invocation.environment->is_object())
            throw std::invalid_argument("invocation requires its target environment");
        GraphSize size;
        validate_inputs(entry.frame, size);
        if (external_.size() != invocation.storage.size()) throw std::invalid_argument("invocation has unknown external storage bindings");
        if (state_inputs_.size() != invocation.state_inputs.size()) throw std::invalid_argument("invocation has unknown state inputs");
        std::set<std::string> signals;
        for (const auto & port : library.definitions[entry.frame.definition]->ports) {
            if (port.use != PortUse::Signal) continue;
            if (invocation.signals.at(port.name).empty()) throw std::invalid_argument("target completion signal has an empty identity");
            signals.insert(port.name);
        }
        if (signals.size() != invocation.signals.size()) throw std::invalid_argument("invocation has unknown completion signal bindings");
        graph_.environment = std::make_shared<const StructuredValue>(StructuredValue(*invocation.environment));
        graph_.resources.assign(invocation.resources.begin(), invocation.resources.end());
        scopes_.reserve(size.scopes);
        graph_.scopes.reserve(size.scopes);
        graph_.events.reserve(size.events);
        graph_.work.reserve(size.work);
        graph_.edges.reserve(size.edges);
        if (origins_) origins_->reserve(size.work);
    }

    CoarseGraph instantiate() {
        if (origins_) origins_->clear();
        append(entry_.frame, std::nullopt, 0, invocation_.parameters, {}, std::make_shared<const StructuredValue>(StructuredValue(*invocation_.work)));

        // Allocate all local boundaries before resolving cross-scope references; no event is copied or guessed.
        for (std::size_t scope = 0; scope < scopes_.size(); ++scope) {
            const auto definition_id = scopes_[scope].frame->definition;
            const auto * bindings = scopes_[scope].frame;
            const auto & definition = *library_.definitions[definition_id];
            scopes_[scope].children.resize(definition.children.size());
            const auto mapped = definition.map_members ? definition.map_members->child_slots() : std::set<std::size_t>{};
            for (std::size_t child = 0; child < definition.children.size(); ++child) {
                if (mapped.contains(child)) continue;
                const auto & call = definition.children[child];
                const auto & parent = graph_.scopes[scope].info;
                const auto parent_work = StructuredValue(*parent.work);
                auto bound = call.bind(parent.parameters, admitted_members(parent_work));

                auto work = parent.work;

                // Row calls narrow the admitted batch; other children share the full action context.
                if (call.row) {
                    StructuredValue row_work{{ "members", StructuredValue::array({bound.members.front()}) }};
                    for (const auto key : {"phase", "rank"}) {
                        if (const auto value = work->find(key); value != nullptr) row_work[key] = *value;
                    }
                    work = std::make_shared<const StructuredValue>(StructuredValue(row_work));
                }
                scopes_[scope].children[child] = scopes_.size();
                append(bindings->children[child], scope, child, std::move(bound.parameters), call.arguments, std::move(work), call.row);
            }
            if (definition.map_members) {
                auto work = *graph_.scopes[scope].info.work;
                auto expanded = library_.expand_members(*bindings, work);
                const auto & members = definition.map_members->input(work);
                for (const auto & [index, child] : expanded.children) {
                    const auto & call = definition.children.at(child);
                    std::shared_ptr<RowCall> row;
                    if (call.row) {
                        row = std::make_shared<RowCall>(*call.row);
                        row->member = index;
                    }
                    const auto & binding = bindings->children.at(child);
                    Parameters arguments;
                    const auto features = member_parameters(members[index]);
                    for (const auto & [name, expression] : call.arguments)
                        arguments.emplace(name, expression.evaluate(features));
                    Json member_work{{"members", Json::array({members[index]})}};
                    for (const auto key : {"phase", "rank"})
                        if (const auto * value = work.find(key)) member_work[key] = *value;
                    const auto & member = members[index];
                    const auto bind_slots = [&](const auto & visit, const TemplateFrame & prototype) -> void {
                        for (const auto & access : library_.definitions.at(prototype.definition)->slot_accesses)
                            member_work[access.members] = Json::array({member.at("id")});
                        for (const auto & nested : prototype.children) visit(visit, nested);
                    };
                    bind_slots(bind_slots, binding);
                    scopes_[scope].members.emplace_back(child, scopes_.size());
                    append(binding, scope, child, std::move(arguments), call.arguments,
                           std::make_shared<const StructuredValue>(std::move(member_work)), std::move(row), true);
                }
                work["map_results"] = std::move(expanded.results);
                work["map_reductions"] = std::move(expanded.reductions);
                graph_.scopes[scope].info.work = std::make_shared<const StructuredValue>(std::move(work));
            }
        }
        for (std::size_t scope = 0; scope < scopes_.size(); ++scope) body(scope);
        graph_.validate();
        return std::move(graph_);
    }

private:
    void validate_inputs(const TemplateFrame & frame, GraphSize & size) {
        const auto & definition = *library_.definitions[frame.definition];
        ++size.scopes;
        size.events += definition.events.size();
        size.work += definition.work.size();
        size.edges += definition.edges.size();

        if (frame.state_input) {
            if (!frame.accepts_state(invocation_.state_inputs))
                throw std::invalid_argument("invocation changes its state binding contract: " + *frame.state_input);
            state_inputs_.insert(*frame.state_input);
        }
        for (const auto & tensor : frame.tensors) {
            if (!tensor || !tensor->external) continue;
            const auto & target = invocation_.storage.at(tensor->storage);
            if (target.identity.empty() || target.version < 0) throw std::invalid_argument("invalid target storage identity or version");
            external_.insert(tensor->storage);
        }
        for (const auto & child : frame.children) validate_inputs(child, size);
    }

    void append(const TemplateFrame & frame, std::optional<std::size_t> parent, std::size_t call, Parameters arguments,
                const std::map<std::string, Expression> & relations, std::shared_ptr<const StructuredValue> work,
                std::shared_ptr<const RowCall> row = {}, bool independent_member = false) {
        const auto & definition = *library_.definitions[frame.definition];
        auto parameters = frame.bind(definition, std::move(arguments));
        if (!frame.guard.evaluate(parameters)) throw std::invalid_argument("target parameters do not satisfy the local template guard at " + frame.site);

        const auto identity = scopes_.size();
        auto member_root = parent ? scopes_.at(*parent).member_root : std::nullopt;
        if (independent_member) member_root = identity;
        graph_.scopes.push_back({
            ScopeInfo{ parent,
                      definition.role,
                      frame.site,
                      definition.implementation,
                      std::move(parameters),
                      frame.constants,
                      relations, std::move(work),
                      frame.bindings, {}, std::move(row) },
            {}
        });

        // Empty-extent checks select a template. Only native branch predicates describe the work being timed.
        graph_.scopes.back().info.guards = frame.guard.branches;
        graph_.scopes.back().communication = frame.communication;
        const bool empty = definition.empty_members_no_effects && definition.map_members.value().input(*graph_.scopes.back().info.work).empty();
        for (const auto & storage : frame.allocations) {
            if (empty) break;
            const auto local = member_storage(member_root, storage);
            if (external_.contains(local) || !allocations_.emplace(local, identity).second)
                throw std::invalid_argument("local storage must have one allocating call: " + storage);
        }
        for (std::size_t slot = 0; slot < definition.resources.size(); ++slot) {
            const auto & actual = graph_.resources.at(frame.resources[slot]);
            const auto & expected = definition.resources[slot];
            if (actual.kind != expected.kind || actual.role != expected.role || actual.serial != expected.serial)
                throw std::invalid_argument("invocation binds an incompatible execution resource");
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
        scopes_.push_back({ &frame, parent, call, std::move(events), {}, member_root, {}, empty });
    }

    static std::string member_storage(std::optional<std::size_t> owner, const std::string & binding) {
        return owner ? "member/" + std::to_string(*owner) + "/" + binding : binding;
    }

    std::size_t event(std::size_t scope, const TemplateReference & reference) const {
        if (reference.imported) {
            const auto & node = scopes_[scope];
            const auto parent = *node.parent;
            const auto & caller = *library_.definitions[scopes_[parent].frame->definition];
            return event(parent, caller.children[node.call].imports[reference.event]);
        }
        if (reference.child) {
            const auto child = scopes_[scope].children.at(*reference.child);
            return event(child, library_.definitions[scopes_[child].frame->definition]->exports[reference.event]);
        }
        return scopes_[scope].events.at(reference.event);
    }

    void body(std::size_t scope) {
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
        auto & declarations = graph_.scopes[scope].info.state_slots;
        for (const auto & slot : frame.state_slots) {
            if (node.empty_effects) break;
            if (slot.owner_scope != 0) throw std::invalid_argument("template state slot must be owned by its local frame");
            const auto variants = relocations.find({slot.state_domain, slot.slot_name});
            if (variants == relocations.end()) {
                declarations.push_back({scope, invocation_.pools.at(slot.state_domain), slot.slot_name, slot.permissions});
            } else {
                for (const auto & [pool, name] : variants->second)
                    declarations.push_back({scope, invocation_.pools.at(pool), name, slot.permissions});
            }
        }
        for (std::size_t index = 0; !node.empty_effects && index < definition.slot_accesses.size(); ++index) {
            const auto & access = definition.slot_accesses[index];
            graph_.scopes[scope].slot_accesses.push_back({
                { invocation_.pools.at(state.slots[index]),
                 access.field,
                 access.access,
                 access.members,
                 graph_.scopes[scope].info.work->at(access.members).get<std::vector<std::string>>(),
                 access.publication },
                event(scope, access.start),
                event(scope, access.finish)
            });
        }

        for (std::size_t index = 0; !node.empty_effects && index < definition.kv_accesses.size(); ++index) {
            const auto & access = definition.kv_accesses[index];
            const auto & binding = state.kv[index];
            graph_.scopes[scope].kv_accesses.push_back({
                { invocation_.pools.at(binding.pool),
                 binding.layer,
                 access.access,
                 binding.slice,
                 access.rule.evaluate(*graph_.scopes[scope].info.work),
                 access.rule },
                event(scope, access.start),
                event(scope, access.finish)
            });
        }
        for (std::size_t interval = 0; !node.empty_effects && interval < definition.work.size(); ++interval) {
            const auto & piece = definition.work[interval];
            const auto repeat = piece.repeat ? require_repeat(piece.repeat->evaluate(graph_.scopes[scope].info.parameters))
                : piece.repeat_count;
            graph_.work.push_back({ scope, frame.resources[piece.resource], piece.kind, event(scope, piece.start),
                                    event(scope, piece.finish), piece.copy, repeat });
            if (origins_) origins_->push_back({ frame.definition, interval, !node.member_root && !piece.repeat && !definition.map_members });
        }
        if (!node.empty_effects)
            for (const auto & edge : definition.edges) graph_.edges.push_back({ event(scope, edge.source), event(scope, edge.target), edge.kind });
        const auto member_event = [&](std::size_t member, std::size_t ordinal) {
            return event(member, library_.definitions.at(scopes_[member].frame->definition)->exports.at(ordinal));
        };
        const auto mapped = definition.map_members ? definition.map_members->child_slots() : std::set<std::size_t>{};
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
                } else if (source.child && mapped.contains(*source.child)) {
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
                if (scope != 0) throw std::invalid_argument("completion signal is not exposed on the action boundary");
                boundary.signal = invocation_.signals.at(description.name);
            }
            if (description.tensor) {
                const auto & binding = *frame.tensors[port];

                const auto local = binding.external ? binding.storage : member_storage(node.member_root, binding.storage);
                auto storage = invocation_.identity + "/" + local;
                auto version = binding.version;
                if (binding.external) {
                    const auto & target = invocation_.storage.at(binding.storage);
                    storage = target.identity;
                    if (version > std::numeric_limits<std::int64_t>::max() - target.version) throw std::invalid_argument("target tensor version overflows");
                    version += target.version;
                }

                // Local values are fresh; existing allocations and epochs come only from the target resource owner.
                auto layout = description.tensor->evaluate(graph_.scopes[scope].info.parameters);
                TensorObservation tensor{ invocation_.identity + "/" + member_storage(node.member_root, binding.value),
                                          std::move(storage),
                                          version,
                                          std::move(layout.dtype),
                                          std::move(layout.shape),
                                          description.tensor->shape };
                if (description.tensor->packing) tensor.bind_rows(description.tensor->packing, graph_.scopes[scope].info);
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
                    const auto & packed = graph_.scopes.at(owner).port(row->parent_port, Direction::Output).tensor.value();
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
    }

    const TemplateLibrary & library_;
    const TemplateEntry & entry_;
    const GraphInvocation & invocation_;
    std::vector<TemplateInterval> * origins_;
    std::set<std::string> state_inputs_;
    CoarseGraph graph_;
    std::vector<InstanceScope> scopes_;
    std::set<std::string> external_;
    std::map<std::string, std::size_t> allocations_;
};

} // namespace

CoarseGraph TemplateLibrary::instantiate(const TemplateEntry & entry, const GraphInvocation & invocation,
                                         std::vector<TemplateInterval> * origins) const {
    if (&invocation.domain != &domain && invocation.domain != domain)
        throw std::invalid_argument("target implementation domain differs from the template source");
    if (!invocation.environment || !invocation.environment->is_object())
        throw std::invalid_argument("invocation requires its target environment");
    verify_rebindings(entry.frame, &invocation);
    return GraphInstantiation(*this, entry, invocation, origins).instantiate();
}

} // namespace prologue
