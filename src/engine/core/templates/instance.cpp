#include "core/graph/dependency_order.hpp"
#include "core/templates/library.hpp"

#include <algorithm>
#include <limits>
#include <stdexcept>
#include <utility>
#include <vector>

namespace prologue {
namespace {

// Publication and instantiation resolve imports and exports against the same frame tree.
class FrameTree {
public:
    struct Node {
        const TemplateFrame & frame;
        const TemplateDefinition & body;
        std::size_t parent;
        std::size_t call;
        std::size_t first_event = 0;
        std::size_t first_child = 0;
    };

    FrameTree(const TemplateLibrary & library, const TemplateFrame & root, CoarseGraph & graph, const TemplateFrame * replacement_frame = nullptr,
              std::size_t replacement = 0) {
        const auto append = [&](const TemplateFrame & frame, std::size_t parent, std::size_t call) {
            const auto definition = &frame == replacement_frame ? replacement : frame.definition;
            nodes.emplace_back(frame, *library.definitions[definition], parent, call);
        };
        append(root, 0, 0);
        std::size_t work_count = 0, edge_count = 0;
        for (std::size_t scope = 0; scope < nodes.size(); ++scope) {
            auto & current = nodes[scope];
            current.first_event = graph.events.size();
            current.first_child = nodes.size();
            const auto & frame = current.frame;
            const auto & body = current.body;
            for (const auto slot : body.events) graph.events.push_back({ scope, frame.resources[slot] });
            work_count += body.work.size();
            edge_count += body.edges.size();
            for (std::size_t child = 0; child < body.children.size(); ++child) append(frame.children[child], scope, child);
        }
        graph.work.reserve(work_count);
        graph.edges.reserve(edge_count);
    }

    std::size_t event(std::size_t scope, TemplateReference ref) const {
        for (;;) {
            const auto & node = nodes[scope];
            if (ref.imported) {
                scope = node.parent;
                ref = nodes[scope].body.children[node.call].imports[ref.event];
            }
            else if (ref.child) {
                scope = node.first_child + *ref.child;
                ref = nodes[scope].body.exports[ref.event];
            }
            else return node.first_event + ref.event;
        }
    }

    void append_schedule(CoarseGraph & graph, std::vector<TemplateInterval> * origins = nullptr) const {
        if (origins) origins->reserve(graph.work.capacity());
        for (std::size_t scope = 0; scope < nodes.size(); ++scope) {
            const auto & [frame, body, parent, call, first_event, first_child] = nodes[scope];
            for (std::size_t interval = 0; interval < body.work.size(); ++interval) {
                const auto & piece = body.work[interval];
                graph.work.push_back({ scope,
                                       frame.resources[piece.resource],
                                       piece.kind,
                                       event(scope, piece.start),
                                       event(scope, piece.finish),
                                       piece.copy,
                                       piece.primitives });
                if (origins) origins->push_back({ frame.definition, interval });
            }
            for (const auto & edge : body.edges) graph.edges.push_back({ event(scope, edge.source), event(scope, edge.target), edge.kind });
        }
    }

    std::vector<Node> nodes;
};

class GraphInstantiation {
public:
    GraphInstantiation(const TemplateLibrary & library, const TemplateEntry & entry, const GraphInvocation & invocation, InstantiationMode mode)
        : invocation_(invocation),
          full_(mode == InstantiationMode::Full),
          tree_(library, entry.frame, graph_) {
        if (full_) graph_.environment = invocation.environment;
        graph_.resources.assign(invocation.resources.begin(), invocation.resources.end());
        graph_.scopes.reserve(tree_.nodes.size());
    }

    CoarseGraph instantiate(std::vector<TemplateInterval> * origins) {
        if (origins) origins->clear();
        append_scope(0, invocation_.parameters, {}, invocation_.work, nullptr);
        for (std::size_t scope = 1; scope < tree_.nodes.size(); ++scope) {
            const auto & node = tree_.nodes[scope];
            const auto & parent = graph_.scopes[node.parent].info;
            const auto & call = tree_.nodes[node.parent].body.children[node.call];
            auto bound = call.bind(parent.parameters, parent.work->admitted_members());

            // Row calls narrow the admitted batch; other children share the full action context.
            auto work = parent.work;
            if (call.row) {
                ScopeWork row{ std::vector{ bound.members.front() }, work->phase, work->rank };
                row.phase_present = work->phase_present;
                if (full_ && call.row->member < work->member_records.size()) row.member_records.push_back(work->member_records[call.row->member]);
                work = std::make_shared<const ScopeWork>(std::move(row));
            }
            append_scope(scope, std::move(bound.parameters), call.arguments, std::move(work), call.row);
        }

        tree_.append_schedule(graph_, origins);
        for (std::size_t scope = 0; scope < tree_.nodes.size(); ++scope) body(scope);
        return std::move(graph_);
    }

private:
    void append_scope(std::size_t scope, Parameters arguments, const std::map<std::string, Expression> & relations, std::shared_ptr<const ScopeWork> work,
                      std::shared_ptr<const RowCall> row) {
        const auto & node = tree_.nodes[scope];
        const auto & frame = node.frame;
        const auto & definition = node.body;
        auto & target = graph_.scopes.emplace_back(GraphScope{
            ScopeInfo{ scope ? std::optional(node.parent) : std::nullopt,
                      definition.role,
                      frame.site,
                      definition.implementation,
                      frame.bind(definition, std::move(arguments)),
                      full_ ? frame.constants : Parameters{},
                      full_ ? relations : std::map<std::string, Expression>{},
                      std::move(work),
                      frame.bindings,
                      {},
                      full_ ? std::move(row) : nullptr },
            {}
        });

        // Empty-extent checks select a template. Only native branch predicates describe the work being timed.
        if (full_) target.info.guards = frame.guard.branches;
        target.cost_spec = frame.cost_spec ? frame.cost_spec : scope_cost_spec(definition, frame.guard, frame.constants);
        target.communication = frame.communication;
        for (const auto & storage : frame.allocations) allocations_.emplace(storage, scope);
    }

    void body(std::size_t scope) {
        const auto & node = tree_.nodes[scope];
        const auto & frame = node.frame;
        const auto & definition = node.body;
        const auto event = [&](TemplateReference reference) { return tree_.event(scope, reference); };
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
                event(access.start),
                event(access.finish)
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
                event(access.start),
                event(access.finish)
            });
        }
        for (std::size_t port = 0; port < definition.ports.size(); ++port) {
            const auto & description = definition.ports[port];
            GraphPort boundary{ description.name, description.direction, description.use, description.relation, event(description.event), std::nullopt };
            if (description.wait) boundary.wait = StreamWait<std::size_t>{ frame.resources[description.wait->resource], event(description.wait->begin) };
            if (description.rendezvous) boundary.rendezvous = event(*description.rendezvous);
            if (description.use == PortUse::Signal) { boundary.signal = invocation_.signals.at(description.name); }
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
                if (const auto & packing = description.tensor->packing) {
                    const auto & info = graph_.scopes[scope].info;
                    const auto members = info.work->admitted_members();
                    if (full_) tensor.bind_rows(packing, members, info.parameters);
                    else packing->bind(members, info.parameters, tensor.shape);
                }
                if (!binding.external) {

                    // The invocation owns fresh storage unless a nested call declares its allocation.
                    const auto owner = allocations_.find(binding.storage);
                    tensor.allocation = owner == allocations_.end() ? 0 : owner->second;
                }
                if (full_) tensor.buffer = binding.buffer;
                if (binding.writer) {
                    std::size_t writer = 0;
                    for (const auto child : *binding.writer) writer = tree_.nodes[writer].first_child + child;
                    tensor.writer = writer;
                }
                boundary.tensor = std::move(tensor);
            }
            graph_.scopes[scope].ports.push_back(std::move(boundary));
        }
    }

    const GraphInvocation & invocation_;
    bool full_;
    CoarseGraph graph_;
    FrameTree tree_;
    std::map<std::string, std::size_t> allocations_;
};
} // namespace

void TemplateLibrary::validate_frame_schedule(const TemplateFrame & root, const TemplateFrame * replacement_frame, std::size_t replacement) const {
    CoarseGraph graph;
    FrameTree(*this, root, graph, replacement_frame, replacement).append_schedule(graph);
    validate_schedule(resources, graph.events, graph.work, graph.edges);
}

CoarseGraph TemplateLibrary::instantiate(const TemplateEntry & entry, const GraphInvocation & invocation, std::vector<TemplateInterval> * origins,
                                         InstantiationMode mode) const {
    return GraphInstantiation(*this, entry, invocation, mode).instantiate(origins);
}
} // namespace prologue
