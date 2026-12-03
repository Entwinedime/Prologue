#include "core/templates/library.hpp"

#include <algorithm>
#include <limits>
#include <set>
#include <stdexcept>
#include <utility>
#include <vector>

namespace prologue {
namespace {

struct InstanceScope {
    const TemplateFrame * frame;
    std::optional<std::size_t> parent;
    std::size_t call;
    std::size_t first_event;
    std::size_t first_child = 0;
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
                       std::vector<TemplateInterval> * origins, InstantiationMode mode)
        : library_(library),
          entry_(entry),
          invocation_(invocation),
          origins_(origins),
          full_(mode == InstantiationMode::Full) {
        if (invocation.identity.empty() || !invocation.work || invocation.resources.size() != library.resources.size())
            throw std::invalid_argument("graph invocation requires an identity, work and explicit resource bindings");
        if (!invocation.environment) throw std::invalid_argument("invocation requires its target environment");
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
        if (full_) graph_.environment = invocation.environment;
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
        append(entry_.frame, std::nullopt, 0, invocation_.parameters, {}, invocation_.work);

        // Allocate all local boundaries before resolving cross-scope references; no event is copied or guessed.
        for (std::size_t scope = 0; scope < scopes_.size(); ++scope) {
            const auto definition_id = scopes_[scope].frame->definition;
            const auto * bindings = scopes_[scope].frame;
            const auto & definition = *library_.definitions[definition_id];
            scopes_[scope].first_child = scopes_.size();
            for (std::size_t child = 0; child < definition.children.size(); ++child) {
                const auto & call = definition.children[child];
                const auto & parent = graph_.scopes[scope].info;
                auto bound = call.bind(parent.parameters, parent.work->admitted_members());

                auto work = parent.work;

                // Row calls narrow the admitted batch; other children share the full action context.
                if (call.row) {
                    ScopeWork row{ std::vector{ bound.members.front() }, work->phase, work->rank };
                    row.phase_present = work->phase_present;
                    if (full_ && call.row->member < work->member_records.size()) row.member_records.push_back(work->member_records[call.row->member]);
                    work = std::make_shared<const ScopeWork>(std::move(row));
                }
                append(bindings->children[child], scope, child, std::move(bound.parameters), call.arguments, std::move(work), call.row);
            }
        }
        for (std::size_t scope = 0; scope < scopes_.size(); ++scope) body(scope);
        if (full_) graph_.validate();
        else validate_row_shapes();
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
                const std::map<std::string, Expression> & relations, std::shared_ptr<const ScopeWork> work, std::shared_ptr<const RowCall> row = {}) {
        const auto & definition = *library_.definitions[frame.definition];
        auto parameters = frame.bind(definition, std::move(arguments));
        if (!frame.guard.evaluate(parameters)) throw std::invalid_argument("target parameters do not satisfy the local template guard at " + frame.site);

        const auto identity = scopes_.size();
        graph_.scopes.push_back({
            ScopeInfo{ parent,
                      definition.role,
                      frame.site,
                      definition.implementation,
                      std::move(parameters),
                      full_ ? frame.constants : Parameters{},
                      full_ ? relations : std::map<std::string, Expression>{},
                      std::move(work),
                      frame.bindings,
                      {},
                      full_ ? std::move(row) : nullptr },
            {}
        });

        // Empty-extent checks select a template. Only native branch predicates describe the work being timed.
        if (full_) graph_.scopes.back().info.guards = frame.guard.branches;
        graph_.scopes.back().cost_spec = frame.cost_spec ? frame.cost_spec : scope_cost_spec(definition, frame.guard, frame.constants);
        graph_.scopes.back().communication = frame.communication;
        for (const auto & storage : frame.allocations) {
            if (external_.contains(storage) || !allocations_.emplace(storage, identity).second)
                throw std::invalid_argument("local storage must have one allocating call: " + storage);
        }
        const auto first_event = graph_.events.size();
        for (std::size_t slot = 0; full_ && slot < definition.resources.size(); ++slot) {
            const auto & actual = graph_.resources.at(frame.resources[slot]);
            const auto & expected = definition.resources[slot];
            if (actual.kind != expected.kind || actual.role != expected.role || actual.serial != expected.serial)
                throw std::invalid_argument("invocation binds an incompatible execution resource");
        }
        // Local events and direct children are each appended in their definition's order.
        for (const auto resource : definition.events) graph_.events.push_back({ identity, frame.resources[resource] });
        scopes_.push_back({ &frame, parent, call, first_event });
    }

    std::size_t event(std::size_t scope, const TemplateReference & reference) const {
        if (reference.imported) {
            const auto & node = scopes_[scope];
            const auto parent = *node.parent;
            const auto & caller = *library_.definitions[scopes_[parent].frame->definition];
            return event(parent, caller.children[node.call].imports[reference.event]);
        }
        if (reference.child) {
            const auto child = scopes_[scope].first_child + *reference.child;
            return event(child, library_.definitions[scopes_[child].frame->definition]->exports[reference.event]);
        }
        return scopes_[scope].first_event + reference.event;
    }

    void body(std::size_t scope) {
        const auto & node = scopes_[scope];
        const auto & frame = *node.frame;
        const auto & definition = *library_.definitions[frame.definition];
        const auto & state = frame.state_input ? invocation_.state_inputs.at(*frame.state_input) : frame.state;
        for (std::size_t index = 0; index < definition.slot_accesses.size(); ++index) {
            const auto & access = definition.slot_accesses[index];
            graph_.scopes[scope].slot_accesses.push_back({
                { invocation_.pools.at(state.slots[index]),
                 access.field,
                 access.access,
                 access.members,
                 graph_.scopes[scope].info.work->slot_members.at(access.members),
                 access.publication },
                event(scope, access.start),
                event(scope, access.finish)
            });
        }

        for (std::size_t index = 0; index < definition.kv_accesses.size(); ++index) {
            const auto & access = definition.kv_accesses[index];
            const auto & binding = state.kv[index];
            graph_.scopes[scope].kv_accesses.push_back({
                { invocation_.pools.at(binding.pool),
                 binding.layer,
                 access.access,
                 binding.slice,
                 access.rule.evaluate(graph_.scopes[scope].info.work->admitted_members()),
                 full_ ? std::optional(access.rule) : std::nullopt },
                event(scope, access.start),
                event(scope, access.finish)
            });
        }
        for (std::size_t interval = 0; interval < definition.work.size(); ++interval) {
            const auto & piece = definition.work[interval];
            graph_.work.push_back({ scope, frame.resources[piece.resource], piece.kind, event(scope, piece.start), event(scope, piece.finish), piece.copy });
            if (origins_) origins_->push_back({ frame.definition, interval });
        }
        for (const auto & edge : definition.edges) graph_.edges.push_back({ event(scope, edge.source), event(scope, edge.target), edge.kind });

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

                auto storage = invocation_.identity + "/" + binding.storage;
                auto version = binding.version;
                if (binding.external) {
                    const auto & target = invocation_.storage.at(binding.storage);
                    storage = target.identity;
                    if (version > std::numeric_limits<std::int64_t>::max() - target.version) throw std::invalid_argument("target tensor version overflows");
                    version += target.version;
                }

                // Local values are fresh; existing allocations and epochs come only from the target resource owner.
                auto layout = description.tensor->evaluate(graph_.scopes[scope].info.parameters);
                TensorObservation tensor{ invocation_.identity + "/" + binding.value,
                                          std::move(storage),
                                          version,
                                          std::move(layout.dtype),
                                          std::move(layout.shape),
                                          full_ ? std::optional(description.tensor->shape) : std::nullopt };
                if (description.tensor->packing) {
                    const auto & info = graph_.scopes[scope].info;
                    if (full_) tensor.bind_rows(description.tensor->packing, info.work->admitted_members(), info.parameters);
                    else
                        packed_.emplace(std::pair{ scope, description.name },
                                        description.tensor->packing->bind(info.work->admitted_members(), info.parameters, tensor.shape));
                }
                if (!binding.external) {

                    // The invocation owns fresh storage unless a nested call declares its allocation.
                    const auto owner = allocations_.find(binding.storage);
                    tensor.allocation = owner == allocations_.end() ? 0 : owner->second;
                }
                if (full_) tensor.buffer = binding.buffer;
                if (binding.writer) {
                    std::size_t writer = 0;
                    for (const auto child : *binding.writer) writer = scopes_[writer].first_child + child;
                    tensor.writer = writer;
                }
                boundary.tensor = std::move(tensor);
            }
            graph_.scopes[scope].ports.push_back(std::move(boundary));
        }
    }

    void validate_row_shapes() const {
        std::map<std::pair<std::size_t, std::string>, std::size_t> writers;
        for (std::size_t scope = 1; scope < scopes_.size(); ++scope) {
            const auto & node = scopes_[scope];
            const auto parent = *node.parent;
            const auto & call = library_.definitions[scopes_[parent].frame->definition]->children[node.call];
            if (!call.row) continue;
            const auto & row = *call.row;
            const auto key = std::pair{ parent, row.parent_port };
            const auto & slice = packed_.at(key).at(row.member);
            const auto length = slice.target_end - slice.target_begin;
            const auto & child = graph_.scopes[scope];
            const auto & source = child.port(row.source_port, Direction::Input).tensor->shape;
            const auto & destination = child.port(row.destination_port, Direction::Output).tensor->shape;
            if (source.size() != 1 || source.front() != length || destination.size() != 1 || destination.front() != length)
                throw std::invalid_argument("row call shape differs from its packed slice");
            ++writers[key];
        }
        for (const auto & [key, count] : writers) {
            if (count != packed_.at(key).size()) throw std::invalid_argument("packed output has a member without a row writer");
        }
    }

    const TemplateLibrary & library_;
    const TemplateEntry & entry_;
    const GraphInvocation & invocation_;
    std::vector<TemplateInterval> * origins_;
    bool full_;
    std::map<std::pair<std::size_t, std::string>, std::vector<PackedSlice>> packed_;
    std::set<std::string> state_inputs_;
    CoarseGraph graph_;
    std::vector<InstanceScope> scopes_;
    std::set<std::string> external_;
    std::map<std::string, std::size_t> allocations_;
};

} // namespace

CoarseGraph TemplateLibrary::instantiate(const TemplateEntry & entry, const GraphInvocation & invocation, std::vector<TemplateInterval> * origins,
                                         InstantiationMode mode) const {
    if (&invocation.domain != &domain && invocation.domain != domain)
        throw std::invalid_argument("target implementation domain differs from the template source");
    return GraphInstantiation(*this, entry, invocation, origins, mode).instantiate();
}

} // namespace prologue
