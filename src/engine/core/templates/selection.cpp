#include "core/templates/expand_action.hpp"
#include "core/contracts/json.hpp"
#include "core/contracts/checked_duration.hpp"

#include "core/templates/selection.hpp"
#include "core/templates/guard.hpp"

#include <algorithm>
#include <iterator>
#include <map>
#include <optional>
#include <set>
#include <span>
#include <string>
#include <utility>
#include <vector>

namespace prologue {

namespace {

auto frame_coordinates(const TemplateFrame & frame) {
    return std::tie(frame.site, frame.bindings, frame.resources, frame.tensors, frame.state_slots,
                    frame.state_input, frame.allocations, frame.pool_generations);
}

struct ForeignBindings {
    struct Tensor {
        TensorBinding binding;
        PortUse use;
        Relation relation;
        std::string dtype;
        std::vector<Expression> shape;
        std::optional<RowPacking> packing;
        std::vector<RowCall> path;
        bool operator==(const Tensor &) const = default;
    };
    std::set<std::pair<std::string, std::string>> allocations;
    std::map<std::tuple<std::string, std::string, Direction>, Tensor> tensors;
    bool operator==(const ForeignBindings &) const = default;
};

struct FamilyKey {
    decltype(frame_coordinates(std::declval<const TemplateFrame &>())) coordinates;
    std::variant<StateBindings, StateContract> state;
    std::optional<CommunicationGroup> communication;
    const Parameters & constants;
    const std::optional<RebindingCertificate> & rebinding;
    TemplateInterface interface;
    ForeignBindings shared_bindings;
    std::map<std::string, Expression> arguments;
    std::optional<RowCall> row;

    bool operator==(const FamilyKey & other) const {
        return std::tie(coordinates, state, communication, constants, rebinding, interface, shared_bindings, arguments, row)
            == std::tie(other.coordinates, other.state, other.communication, other.constants, other.rebinding,
                        other.interface, other.shared_bindings, other.arguments, other.row);
    }
};

struct RealizationKey {
    decltype(frame_coordinates(std::declval<const TemplateFrame &>())) coordinates;
    const StateBindings & state;
    const std::optional<CommunicationGroup> & communication;

    bool operator==(const RealizationKey & other) const {
        return coordinates == other.coordinates && state == other.state && communication == other.communication;
    }
};

bool same_declared_frame(const TemplateFrame & left, const TemplateFrame & right);

} // namespace

class TemplateSelection::FamilyIndex {
    using Callers = std::map<std::optional<std::size_t>, std::size_t>;
    struct Body {
        std::size_t definition;
        const TemplateGuard * guard;
        bool operator==(const Body & other) const {
            return definition == other.definition && *guard == *other.guard;
        }
    };

public:
    explicit FamilyIndex(TemplateSelection & index) : index_(index), library_(index.library_) {}

    Result<void> build() {
        for (const auto & implementation : library_.implementations) implementations_[implementation.contract].push_back(&implementation);
        for (const auto & entry : library_.entries) {
            const auto family = add(entry, entry.frame);
            if (!family) return std::unexpected(family.error());
            index_.roots_[{entry.action, entry.condition}].insert(*family);
        }
        for (const auto & [_, families] : sites_)
            for (const auto & [key, callers] : families)
                if (callers.size() > 1) share_observed_bodies(callers);
        return {};
    }

private:
    Result<std::size_t> add(const TemplateEntry & entry, const TemplateFrame & frame, const std::string & space = "scope/", std::optional<std::size_t> caller = {},
                    std::vector<std::size_t> position = {}) {
        for (std::size_t child = 0; child < frame.children.size(); ++child) {
            position.push_back(child);
            auto added = add(entry, frame.children[child], space + std::to_string(child) + "/", frame.definition, position);
            if (!added) return added;
            position.pop_back();
        }
        auto interface = library_.call_interface(frame);
        if (!interface) return std::unexpected(std::move(interface.error()));
        FamilyKey key{frame_coordinates(frame), frame.state, frame.communication, frame.constants,
                      frame.rebinding, *std::move(interface), {}, {}, {}};
        if (frame.state_input) key.state = frame.state.contract();
        if (key.communication && frame.bindings.contains("required_peers")) key.communication->required.clear();
        std::map<std::string, Expression> arguments;
        for (const auto & parameter : library_.definitions[frame.definition]->parameters) arguments.emplace(parameter, Expression::parameter(parameter));
        for (const auto & [name, value] : frame.constants) arguments.insert_or_assign(name, Expression::literal(value));
        foreign_bindings(frame, space, space, arguments, {}, key.shared_bindings);
        if (caller) {
            const auto & call = library_.definitions[*caller]->children[position.back()];
            key.arguments = call.arguments;
            if (call.row) key.row = *call.row;
        }

        auto & site = sites_[{entry.action, entry.condition, space}];
        auto family_entry = std::ranges::find_if(site, [&](const auto & row) { return row.first == key; });
        if (family_entry == site.end()) {
            site.emplace_back(std::move(key), Callers{});
            family_entry = std::prev(site.end());
        }
        auto & callers = family_entry->second;
        const auto [found, inserted] = callers.try_emplace(caller, index_.families_.size());
        if (inserted) index_.families_.emplace_back();
        auto & family = index_.families_[found->second];
        family.push_back({&frame, frame.definition, &frame.guard});

        auto contract = library_.local_contract(frame, position);
        if (!contract) return std::unexpected(std::move(contract.error()));
        if (const auto available = implementations_.find(*contract); available != implementations_.end()) {
            for (const auto * implementation : available->second) {

                // Rebind only the observed body and its guard; the recipient retains all caller and rank identities.
                auto replacement = frame;
                replacement.definition = implementation->definition;
                replacement.guard = implementation->guard;
                auto qualified = library_.local_contract(replacement, position);
                if (!qualified) return std::unexpected(std::move(qualified.error()));
                if (*qualified != *contract) return invalid_value("local implementation changes the recipient contract");
                family.push_back({&frame, implementation->definition, &implementation->guard});
            }
        }
        index_.membership_.emplace(&frame, found->second);
        return found->second;

    }

    bool same_child_bindings(const TemplateFrame & first, const TemplateFrame & second) const {
        const auto & left = *library_.definitions[first.definition];
        const auto & right = *library_.definitions[second.definition];
        return std::tie(left.resources, left.kv_accesses, left.slot_accesses)
                == std::tie(right.resources, right.kv_accesses, right.slot_accesses)
            && std::ranges::equal(left.children, right.children, [](const TemplateCall & a, const TemplateCall & b) {
                // Imports bind to each body's own events and can differ across implementations.
                return a.contract == b.contract && a.arguments == b.arguments
                    && (a.row && b.row ? *a.row == *b.row : !a.row && !b.row);
            })
            && std::ranges::equal(first.children, second.children, same_declared_frame);
    }

    void share_observed_bodies(const Callers & callers) {
        using Recipient = std::pair<std::size_t, const TemplateFrame *>;
        struct Witnesses {
            Body body;
            std::vector<Recipient> recipients;
        };
        std::vector<Witnesses> witnesses;
        for (const auto & [_, family] : callers) {
            for (const auto & candidate : index_.families_[family]) {
                const auto * frame = candidate.bindings;
                if (candidate.guard != &frame->guard) continue;
                const Body body{frame->definition, &frame->guard};
                auto observed = std::ranges::find(witnesses, body, &Witnesses::body);
                if (observed == witnesses.end()) observed = witnesses.emplace(witnesses.end(), Witnesses{body, {}});
                observed->recipients.emplace_back(family, frame);
            }
        }
        if (witnesses.size() < 2 || std::ranges::none_of(witnesses, [](const Witnesses & witness) {
                return witness.recipients.front().first != witness.recipients.back().first;
            })) return;

        // A common observed body links callers whose descendants carry the same bindings.
        struct Variations {
            std::size_t family;
            const TemplateFrame * binding;
            std::map<std::size_t, const TemplateFrame *> alternatives;
        };
        std::vector<Variations> variations;
        for (std::size_t index = 0; index < witnesses.size(); ++index) {
            for (const auto & [family, frame] : witnesses[index].recipients) {
                auto group = std::ranges::find_if(variations, [&](const Variations & row) {
                    return row.family == family && same_child_bindings(*row.binding, *frame);
                });
                if (group == variations.end()) group = variations.emplace(variations.end(), Variations{family, frame, {}});
                group->alternatives.emplace(index, frame);
            }
        }
        for (const auto & source : variations) {
            for (const auto & [shared, _] : source.alternatives) {
                for (const auto & [family, recipient] : witnesses[shared].recipients) {
                    if (family == source.family) continue;
                    for (const auto & [body, variant] : source.alternatives) {
                        if (body != shared) index_.families_[family].push_back({recipient, variant->definition, &variant->guard});
                    }
                }
            }
        }
    }

    void foreign_bindings(const TemplateFrame & frame, std::string_view owner, const std::string & position,
                          const std::map<std::string, Expression> & arguments, const std::vector<RowCall> & rows,
                          ForeignBindings & shared) const {
        const auto & definition = *library_.definitions[frame.definition];
        for (const auto & storage : frame.allocations) {
            if (!storage.starts_with(owner)) shared.allocations.emplace(position, storage);
        }
        for (std::size_t port = 0; port < frame.tensors.size(); ++port) {
            const auto & tensor = frame.tensors[port];
            if (!tensor || (tensor->value.starts_with(owner) && tensor->storage.starts_with(owner))) continue;
            const auto & boundary = definition.ports[port];
            const auto & rule = *boundary.tensor;
            ForeignBindings::Tensor meaning{*tensor, boundary.use, boundary.relation, rule.dtype, {}, std::nullopt, rows};
            for (const auto & dimension : rule.shape) meaning.shape.push_back(dimension.substitute(arguments));
            if (rule.packing) {
                meaning.packing = *rule.packing;
                meaning.packing->member_count = rule.packing->member_count.substitute(arguments);
                meaning.packing->row_extent = rule.packing->row_extent.substitute(arguments);
            }
            shared.tensors.emplace(std::tuple{position, boundary.name, boundary.direction}, std::move(meaning));
        }
        for (std::size_t child = 0; child < frame.children.size(); ++child) {
            std::map<std::string, Expression> parameters;
            for (const auto & [name, value] : frame.children[child].constants) parameters.emplace(name, Expression::literal(value));
            const auto & call = definition.children[child];
            for (const auto & [name, expression] : call.arguments)
                parameters.emplace(name, call.row ? expression : expression.substitute(arguments));
            auto path = rows;
            if (call.row) path.push_back(*call.row);
            foreign_bindings(frame.children[child], owner, position + std::to_string(child) + "/", parameters, path, shared);
        }
    }

    TemplateSelection & index_;
    const TemplateLibrary & library_;
    std::map<StructuredValue, std::vector<const LocalImplementation *>> implementations_;
    std::map<std::tuple<std::string, StructuredValue, std::string>, std::vector<std::pair<FamilyKey, Callers>>> sites_;
};

Result<TemplateSelection> TemplateSelection::build(const TemplateLibrary & library) {
    TemplateSelection index(library);
    if (auto built = FamilyIndex(index).build(); !built) return std::unexpected(std::move(built.error()));
    return index;
}

Result<const TemplateSelection *> TemplateSelections::get(std::size_t source) & {
    if (const auto found = indexes_.find(source); found != indexes_.end()) return &found->second;
    const auto library = libraries_.find(source);
    if (library == libraries_.end()) return invalid_value("unknown template source");
    auto selection = TemplateSelection::build(library->second);
    if (!selection) return std::unexpected(std::move(selection.error()));
    return &indexes_.emplace(source, *std::move(selection)).first->second;
}

bool QualifiedPacking::operator==(const QualifiedPacking & other) const {
    return rule->table == other.rule->table && count == other.count && extent == other.extent &&
        rule->range == other.rule->range && slices == other.slices;
}

namespace {

Result<QualifiedTensor> resolve_tensor(const TensorRule & tensor, const Parameters & parameters,
                                       const StructuredValue * work) {
    auto layout = tensor.evaluate(parameters);
    if (!layout) return std::unexpected(std::move(layout.error()));
    if (!tensor.packing) return QualifiedTensor{*std::move(layout), std::nullopt};
    const auto count = tensor.packing->member_count.evaluate_checked(parameters);
    if (!count) return std::unexpected(count.error());
    const auto extent = tensor.packing->row_extent.evaluate_checked(parameters);
    if (!extent) return std::unexpected(extent.error());
    QualifiedPacking packing{tensor.packing, *count, *extent, std::nullopt};
    if (work) {
        auto slices = tensor.packing->bind(*work, parameters, layout->shape);
        if (!slices) return std::unexpected(std::move(slices.error()));
        packing.slices = *std::move(slices);
    } else {
        if (*count < 0 || *extent < 0) return invalid_value("tensor packing produces a negative extent");
        const auto & shape = layout->shape;
        if (shape.empty() || (shape.front() != 0 && (*extent == 0 || shape.front() / *extent > *count
            || (shape.front() / *extent == *count && shape.front() % *extent != 0))))
            return invalid_value("tensor packing cannot fill the output extent");
    }
    return QualifiedTensor{*std::move(layout), std::move(packing)};
}

bool uses_packing(const QualifiedGeometry & geometry) {
    return std::ranges::any_of(geometry.ports, [](const auto & port) { return port && port->packing; })
        || std::ranges::any_of(geometry.copies, [](const auto & copy) { return copy && copy->tensor.packing; });
}

} // namespace

Result<QualifiedGeometry> qualify_geometry(const TemplateDefinition & body, const Parameters & parameters,
                                           const StructuredValue * work) {
    QualifiedGeometry result{false, {}, {}, {}};
    if (body.empty_members_no_effects && work) {
        const auto members = body.map_members->input(*work);
        if (!members) return std::unexpected(members.error());
        result.empty = members->empty();
    }
    if (!result.empty) {
        for (const auto & piece : body.work) {
            const auto repeat = bind_repeat(piece.repeat, parameters);
            if (!repeat) return std::unexpected(repeat.error());
            result.repeats.push_back(*repeat);
            result.copies.emplace_back();
            if (!piece.copy) continue;
            const auto bytes = piece.copy->bytes(parameters);
            if (!bytes) return std::unexpected(bytes.error());
            auto tensor = resolve_tensor(piece.copy->tensor, parameters, work);
            if (!tensor) return std::unexpected(std::move(tensor.error()));
            result.copies.back() = QualifiedCopy{*bytes, *std::move(tensor)};
        }
    }
    for (const auto & port : body.ports) {
        result.ports.emplace_back();
        if (!port.tensor) continue;
        auto tensor = resolve_tensor(*port.tensor, parameters, work);
        if (!tensor) return std::unexpected(std::move(tensor.error()));
        result.ports.back() = *std::move(tensor);
    }
    return result;
}

StructuredValue single_member_work(const StructuredValue & parent, const StructuredValue & member) {
    StructuredValue work{{"members", StructuredValue::array({member})}};
    for (const auto key : {"phase", "rank"})
        if (const auto * value = parent.find(key)) work[key] = *value;
    return work;
}

bool FrameProof::applies(const TemplateDefinition & body, const Parameters & bound, const StructuredValue & work, bool empty) const {
    if (definition != &body || parameters != bound || geometry.empty != empty) return false;
    if (!uses_packing(geometry)) return true;
    if (!packing_input) return false;
    if (const auto * input = work.find("members")) return *packing_input == *input;
    return false;
}

namespace {

std::shared_ptr<const FrameProof> make_proof(const TemplateDefinition & body, const Parameters & parameters,
                                            const Parameters & supplied, QualifiedGeometry geometry, const StructuredValue * work,
                                            std::vector<std::shared_ptr<const FrameProof>> children = {},
                                            std::vector<std::shared_ptr<const FrameProof>> members = {}) {
    const auto * members_input = work && uses_packing(geometry) ? work->find("members") : nullptr;
    auto input = members_input ? std::optional(*members_input) : std::nullopt;
    return std::make_shared<const FrameProof>(&body, parameters, supplied, std::move(geometry), std::move(input), std::move(children),
                                              std::move(members));
}

struct ResolvedBody {
    QualifiedGeometry geometry;
    std::vector<Parameters> arguments;
    bool operator==(const ResolvedBody &) const = default;
};

Result<ResolvedBody> resolve_body(const TemplateDefinition & body, const Parameters & parameters,
                                  std::span<const StructuredValue> members) {
    auto geometry = qualify_geometry(body, parameters, nullptr);
    if (!geometry) return std::unexpected(std::move(geometry.error()));
    ResolvedBody result{*std::move(geometry), {}};
    if (!body.map_members) {
        for (const auto & child : body.children) {
            auto bound = child.bind(parameters, members);
            if (!bound) return std::unexpected(std::move(bound.error()));
            result.arguments.push_back(std::move(bound->parameters));
        }
    }
    return result;
}

bool same_body_structure(const TemplateDefinition & left, const TemplateDefinition & right) {
    const auto fields = [](const TemplateDefinition & body) {
        return std::tie(body.role, body.implementation, body.resources, body.events, body.imports, body.exports, body.edges,
                        body.kv_accesses, body.slot_accesses, body.member_edges, body.empty_members_no_effects);
    };
    return fields(left) == fields(right)
        && std::ranges::equal(left.work, right.work, [](const TemplateWork & a, const TemplateWork & b) {
            if (std::tie(a.resource, a.kind, a.start, a.finish) != std::tie(b.resource, b.kind, b.start, b.finish)) return false;
            if (!a.copy || !b.copy) return !a.copy && !b.copy;
            const auto copy = [](const TensorCopy & item) {
                return std::tie(item.operand, item.element_bytes, item.caller, item.implementation, item.direction);
            };
            return copy(*a.copy) == copy(*b.copy);
        })
        && std::ranges::equal(left.ports, right.ports, [](const TemplatePort & a, const TemplatePort & b) {
            const auto port = [](const TemplatePort & item) {
                return std::tie(item.name, item.direction, item.use, item.relation, item.event, item.wait, item.rendezvous);
            };
            return port(a) == port(b);
        })
        && std::ranges::equal(left.children, right.children, [&](const TemplateCall & a, const TemplateCall & b) {
            return a.contract == b.contract && a.imports == b.imports && (!left.map_members || a.arguments == b.arguments)
                && (a.row && b.row ? *a.row == *b.row : !a.row && !b.row);
        });
}

bool same_declared_frame(const TemplateFrame & left, const TemplateFrame & right) {
    return frame_coordinates(left) == frame_coordinates(right)
        && std::tie(left.state, left.communication, left.guard, left.rebinding, left.constants, left.definition)
            == std::tie(right.state, right.communication, right.guard, right.rebinding, right.constants, right.definition)
        && std::ranges::equal(left.children, right.children, same_declared_frame);
}

struct WitnessInput {
    const Parameters & parameters;
    const StructuredValue & work;
};

Result<void> require_witness(const TemplateLibrary & library, const TemplateFrame & frame, WitnessInput witness) {
    const auto & body = *library.definitions[frame.definition];
    const auto bound = body.bind(witness.parameters, frame.constants);
    if (!bound) return invalid_value("guard does not admit the overlap witness");
    const auto guard = frame.guard.evaluate(*bound);
    if (!guard) return std::unexpected(guard.error());
    if (!*guard) return invalid_value("guard does not admit the overlap witness");
    const auto members = admitted_members(witness.work);
    if (!members) return std::unexpected(members.error());
    const auto mapped = body.map_members ? body.map_members->declared_child_slots() : std::set<std::size_t>{};
    for (std::size_t index = 0; index < frame.children.size(); ++index) {
        if (mapped.contains(index)) continue;
        const auto call = body.children[index].bind(*bound, *members);
        if (!call) return std::unexpected(call.error());
        if (body.children[index].row) {
            const auto row_work = single_member_work(witness.work, call->members.front());
            if (auto valid = require_witness(library, frame.children[index], {call->parameters, row_work}); !valid) return valid;
        } else if (auto valid = require_witness(library, frame.children[index], {call->parameters, witness.work}); !valid) return valid;
    }
    return qualify_geometry(body, *bound, &witness.work).transform([](const QualifiedGeometry &) {});
}

void add_witness_row(StructuredValue & rows, std::int64_t context, std::int64_t added) {
    rows.push_back({{"id", "witness/" + std::to_string(rows.size())}, {"context_tokens", context}, {"new_tokens", added}});
}

void packing_witnesses(const TemplateLibrary & library, const TemplateFrame & frame, const Parameters & arguments,
                       std::set<StructuredValue> & work) {
    const auto & body = *library.definitions[frame.definition];
    const auto bound = body.bind(arguments, frame.constants);
    if (!bound) return;
    const auto propose = [&](const TensorRule & tensor) {
        if (!tensor.packing) return;
        const auto shape = tensor.evaluate(*bound);
        const auto count = tensor.packing->member_count.evaluate_checked(*bound);
        if (!shape || shape->shape.empty() || !count || *count < 1 || *count > 128) return;
        const auto extent = shape->shape.front();
        auto rows = StructuredValue::array();
        for (std::int64_t row = 0; row < *count; ++row)
            add_witness_row(rows, 0, extent / *count + (row < extent % *count));
        work.insert({{"members", std::move(rows)}});
    };
    for (const auto & port : body.ports) if (port.tensor) propose(*port.tensor);
    for (const auto & piece : body.work) if (piece.copy) propose(piece.copy->tensor);
    for (std::size_t index = 0; index < frame.children.size(); ++index) {
        const auto binding = body.children[index].bind(*bound, {});
        if (binding) packing_witnesses(library, frame.children[index], binding->parameters, work);
    }
}

Result<bool> same_realization(const TemplateLibrary & library, const TemplateFrame & left, const TemplateFrame & right,
                      const Parameters & parameters, std::span<const StructuredValue> members) {
    const auto & body = *library.definitions.at(left.definition);
    const auto & peer = *library.definitions.at(right.definition);
    auto left_bound = body.bind(parameters, left.constants);
    auto right_bound = peer.bind(parameters, right.constants);
    if (!left_bound || !right_bound) return false;
    const auto guard = left.guard.evaluate(*left_bound);
    if (!guard || !*guard) return guard;
    const auto peer_guard = right.guard.evaluate(*right_bound);
    if (!peer_guard || !*peer_guard) return peer_guard;
    if (left.children.size() != right.children.size()) return false;
    const RealizationKey first{frame_coordinates(left), left.state, left.communication};
    const RealizationKey second{frame_coordinates(right), right.state, right.communication};
    if (first != second) return false;
    if (body.map_members.has_value() != peer.map_members.has_value() ||
        (body.map_members && !body.map_members->same_preimage(*peer.map_members))) return false;
    if (left.definition != right.definition || *left_bound != *right_bound) {
        auto lhs = resolve_body(body, *left_bound, members);
        if (!lhs) return std::unexpected(std::move(lhs.error()));
        auto rhs = resolve_body(peer, *right_bound, members);
        if (!rhs) return std::unexpected(std::move(rhs.error()));
        if (*lhs != *rhs || !same_body_structure(body, peer)) return false;
    }
    const auto mapped = body.map_members ? body.map_members->declared_child_slots() : std::set<std::size_t>{};
    for (std::size_t index = 0; index < left.children.size(); ++index) {
        const auto & child = left.children[index];
        const auto & other = right.children[index];
        if (mapped.contains(index)) {
            if (!same_declared_frame(child, other)) return false;
            continue;
        }
        auto bound = body.children[index].bind(*left_bound, members);
        if (!bound) return std::unexpected(std::move(bound.error()));
        const auto peer_bound = peer.children[index].bind(*right_bound, members);
        if (!peer_bound) return std::unexpected(peer_bound.error());
        if (bound->parameters != peer_bound->parameters) return false;
        const auto same = same_realization(library, child, other, bound->parameters, bound->members);
        if (!same || !*same) return same;
    }
    return true;
}

bool same_qualified(const TemplateFrame & left, const FrameProof & lhs,
                    const TemplateFrame & right, const FrameProof & rhs) {
    const auto & body = *lhs.definition;
    const auto & peer = *rhs.definition;
    if (RealizationKey{frame_coordinates(left), left.state, left.communication}
        != RealizationKey{frame_coordinates(right), right.state, right.communication}) return false;
    if (left.children.size() != right.children.size() || lhs.geometry != rhs.geometry ||
        (lhs.definition != rhs.definition && !same_body_structure(body, peer))) return false;
    if (body.map_members.has_value() != peer.map_members.has_value() ||
        (body.map_members && !body.map_members->same_preimage(*peer.map_members))) return false;
    for (std::size_t index = 0; index < left.children.size(); ++index) {
        const auto & a = lhs.children[index];
        const auto & b = rhs.children[index];
        if (a && b) {
            if (a->supplied != b->supplied || !same_qualified(left.children[index], *a, right.children[index], *b)) return false;
        } else if (a || b || !same_declared_frame(left.children[index], right.children[index])) return false;
    }
    return true;
}

bool same_semantic_frame(const TemplateLibrary & library, const TemplateFrame & left, const TemplateFrame & right) {
    if (&left == &right) return true;
    const auto & body = library.definitions[left.definition];
    const auto & peer = library.definitions[right.definition];
    return (body == peer || body->document() == peer->document())
        && frame_coordinates(left) == frame_coordinates(right)
        && std::tie(left.state, left.communication, left.guard, left.rebinding, left.constants)
            == std::tie(right.state, right.communication, right.guard, right.rebinding, right.constants)
        && std::ranges::equal(left.children, right.children, [&](const TemplateFrame & a, const TemplateFrame & b) {
            return same_semantic_frame(library, a, b);
        });
}

enum class Rejection { Parameters, Guard, State };

struct QualifiedCaller {
    std::size_t definition;
    const TemplateFrame * frame;
    Parameters parameters;
    const TemplateGuard * guard;
};

struct RejectedCall {
    std::vector<std::size_t> path;
    const TemplateFrame * frame;
    const TemplateDefinition * body;
    const TemplateCall * caller;
    Rejection cause;
    Parameters arguments;
    StructuredValue detail;
    bool competing = false;
    std::vector<QualifiedCaller> callers{};
    const TemplateGuard * guard = nullptr;

    bool same_witness(const RejectedCall & other, const TemplateLibrary & library) const {
        return std::tie(frame->site, body->role, body->implementation, arguments, detail)
            == std::tie(other.frame->site, other.body->role, other.body->implementation, other.arguments, other.detail)
            && bool(caller) == bool(other.caller)
            && (!caller || (caller->contract == other.caller->contract && caller->arguments == other.caller->arguments
                && caller->imports == other.caller->imports &&
                (caller->row && other.caller->row ? *caller->row == *other.caller->row : !caller->row && !other.caller->row)))
            && (body == other.body || body->document() == other.body->document())
            && *(guard ? guard : &frame->guard) == *(other.guard ? other.guard : &other.frame->guard)
            && same_semantic_frame(library, *frame, *other.frame)
            && std::ranges::equal(callers, other.callers, [&](const QualifiedCaller & a, const QualifiedCaller & b) {
                const auto & lhs = library.definitions[a.definition];
                const auto & rhs = library.definitions[b.definition];
                return a.parameters == b.parameters && *a.guard == *b.guard
                    && (lhs == rhs || lhs->document() == rhs->document())
                    && same_semantic_frame(library, *a.frame, *b.frame);
            });
    }

    StructuredValue document() const {
        if (competing) return {{"path", wire_ordinals(path)}, {"cause", "competing_calls"}};
        auto cut = detail;
        cut["path"] = wire_ordinals(path);
        cut["site"] = frame->site;
        cut["role"] = body->role;
        cut["implementation"] = body->implementation;
        cut["parameters"] = arguments;
        cut["cause"] = cause == Rejection::Guard ? "guard" : cause == Rejection::State ? "state" : "parameters";
        if (caller) cut["interface"] = caller->contract.document();
        return cut;
    }
};

struct CandidateFault {
    Diagnostic diagnostic;
    std::string site;

    auto key() const {
        return std::tuple<std::string_view, std::string_view, std::string_view, std::string_view>{
            error_name(diagnostic.code()), diagnostic.pointer(), diagnostic.detail(), site};
    }
};

void minimize(std::optional<CandidateFault> & current, CandidateFault incoming) {
    if (!current || incoming.key() < current->key()) current = std::move(incoming);
}

struct Cuts {
    std::map<std::vector<std::size_t>, RejectedCall> paths;

    void add(RejectedCall incoming, const TemplateLibrary & library) {
        auto [found, fresh] = paths.try_emplace(incoming.path, std::move(incoming));
        if (fresh) return;
        auto & current = found->second;
        if (incoming.cause > current.cause) current = std::move(incoming);
        else if (incoming.cause == current.cause)
            current.competing = current.competing || incoming.competing || !current.same_witness(incoming, library);
    }

    void merge(Cuts other, const TemplateLibrary & library) {
        for (auto & [_, row] : other.paths) add(std::move(row), library);
    }

    std::optional<RejectedCall> cut() const {
        std::optional<RejectedCall> result;
        for (const auto & [path, row] : paths) {
            if (!result) {
                result = row;
                continue;
            }
            const auto common = std::ranges::mismatch(result->path, path);
            if (common.in1 == result->path.end() && !result->competing) result = row;
            else if (common.in1 != result->path.end()) {
                result->path.erase(common.in1, result->path.end());
                result->competing = true;
            }
        }
        return result;
    }
};

struct SelectedBody {
    const TemplateFrame * source;
    const TemplateGuard * guard;
    std::size_t definition;
    std::size_t children;
};

struct PackingScope;

// A selected subtree returns writes to its live ancestors until their packed ports can be checked.
struct RowWrite {
    const PackingScope * owner;
    std::size_t port;
    std::size_t member;
    std::pair<std::optional<std::size_t>, std::string> source;
};

struct NoMatch {};
struct ParentConflict { std::string site; };
struct UniqueMatch {
    TemplateFrame frame;
    std::shared_ptr<const FrameProof> proof;
    std::vector<SelectedBody> bodies;
    std::optional<std::string> address{};
    std::set<const TemplateFrame *> observed{};
    std::vector<RowWrite> writes{};
};
using MatchState = std::variant<NoMatch, UniqueMatch, ParentConflict>;

void min_site(std::optional<std::string> & current, const std::string & incoming) {
    if (!current || incoming < *current) current = incoming;
}

struct FrameChoice {
    MatchState match;
    std::optional<std::string> child_ambiguity;
    Cuts cuts;
    std::optional<CandidateFault> fault;
    std::optional<CandidateFault> map_ambiguity;

    UniqueMatch * unique() { return std::get_if<UniqueMatch>(&match); }

    std::optional<std::string> ambiguity() const {
        auto result = child_ambiguity;
        if (const auto * conflict = std::get_if<ParentConflict>(&match)) min_site(result, conflict->site);
        return result;
    }

    void merge(FrameChoice candidate, std::string_view site, const TemplateLibrary & library) {
        if (candidate.map_ambiguity) minimize(map_ambiguity, std::move(*candidate.map_ambiguity));
        if (candidate.fault) minimize(fault, std::move(*candidate.fault));
        if (candidate.child_ambiguity) min_site(child_ambiguity, *candidate.child_ambiguity);
        cuts.merge(std::move(candidate.cuts), library);

        if (std::holds_alternative<ParentConflict>(match) || std::holds_alternative<NoMatch>(candidate.match)) return;
        if (std::holds_alternative<NoMatch>(match) || std::holds_alternative<ParentConflict>(candidate.match)) {
            match = std::move(candidate.match);
            return;
        }
        auto & left = *unique();
        auto & right = *candidate.unique();
        if (!same_qualified(left.frame, *left.proof, right.frame, *right.proof)) {
            match = ParentConflict{std::string(site)};
            return;
        }
        if (right.address < left.address) std::swap(left, right);
        left.observed.merge(right.observed);
    }
};

struct PartialArguments {
    Parameters parameters;
    std::set<std::string> unavailable;
    std::optional<CandidateFault> fault;
};

PartialArguments evaluate_arguments(const TemplateCall & call, const Parameters & input, std::string_view site) {
    PartialArguments result;
    for (const auto & [name, expression] : call.arguments) {
        auto value = expression.evaluate_checked(input);
        if (value) result.parameters.emplace(name, *value);
        else {
            result.unavailable.insert(name);
            minimize(result.fault, {std::move(value.error()), std::string(site)});
        }
    }
    return result;
}

struct CandidateEval {
    Cuts cuts;
    std::optional<CandidateFault> fault;
    std::optional<CandidateFault> map_ambiguity;
    std::optional<std::string> ambiguity;

    void require(FrameChoice child, QualifiedCaller caller, const TemplateLibrary & library) {
        if (child.map_ambiguity) minimize(map_ambiguity, std::move(*child.map_ambiguity));
        if (const auto issue = child.ambiguity()) {
            min_site(ambiguity, *issue);
        } else if (!child.unique()) {
            if (child.fault) minimize(fault, std::move(*child.fault));
            else {
                for (auto & [_, rejected] : child.cuts.paths) rejected.callers.push_back(caller);
                cuts.merge(std::move(child.cuts), library);
            }
        }
    }

    FrameChoice finish(TemplateFrame frame, std::shared_ptr<const FrameProof> proof, std::vector<SelectedBody> bodies,
                       const TemplateFrame * observed, std::optional<std::string> address, std::vector<RowWrite> writes) && {
        FrameChoice result;
        if (!cuts.paths.empty()) result.cuts = std::move(cuts);
        else {
            result.fault = std::move(fault);
            if (!result.fault) {
                result.child_ambiguity = std::move(ambiguity);
                result.map_ambiguity = std::move(map_ambiguity);
            }
            if (!result.fault && !result.child_ambiguity && !result.map_ambiguity && proof) {
                UniqueMatch match{std::move(frame), std::move(proof), std::move(bodies), std::move(address)};
                if (observed) match.observed.insert(observed);
                match.writes = std::move(writes);
                result.match = std::move(match);
            }
        }
        return result;
    }
};

struct MappedQualification {
    std::optional<Diagnostic> rejection;
    std::optional<CandidateFault> fault;

    void reject(std::string detail) {
        if (!rejection || detail < rejection->detail())
            rejection = Diagnostic{ErrorCode::invalid_reference, "/work/map_members", std::move(detail)};
    }
};

struct PackingScope {
    const TemplateDefinition & definition;
    const TemplateFrame & frame;
    const QualifiedGeometry * geometry;
    const StructuredValue & work;
    const PackingScope * parent;
    bool has_packed_ancestor;
    std::size_t member_instance;
    std::size_t & next_member;
    std::vector<RowWrite> writes{};

    void append(std::vector<RowWrite> incoming) {
        if (writes.empty()) writes = std::move(incoming);
        else writes.insert(writes.end(), std::make_move_iterator(incoming.begin()), std::make_move_iterator(incoming.end()));
    }

    Result<void> complete(const TemplateLibrary & library, const TemplateFrame & selected) {
        struct TableWrites {
            const RowWrite * first = nullptr;
            std::set<std::size_t> members;
        };
        std::map<std::size_t, TableWrites> tables;
        for (std::size_t port = 0; port < geometry->ports.size(); ++port) {
            const auto & tensor = geometry->ports[port];
            const auto & boundary = definition.ports[port];
            if (boundary.direction == Direction::Output && tensor && tensor->packing && tensor->packing->slices
                && library.has_row_writers(selected, boundary.name))
                tables.try_emplace(port);
        }
        for (const auto & write : writes) {
            if (write.owner != this) continue;
            auto & table = tables[write.port];
            if (!table.first) table.first = &write;
            if (write.source != table.first->source || !table.members.insert(write.member).second)
                return invalid_value("row call does not own the declared member and destination slice");
        }
        for (const auto & [port, table] : tables)
            if (table.members.size() != geometry->ports[port]->packing->slices->size())
                return invalid_value("packed output has a member without a row writer");
        std::erase_if(writes, [&](const auto & write) { return write.owner == this; });
        return {};
    }
};

Result<void> qualify_row(PackingScope & scope, const RowCall & row, std::size_t ordinal,
                         std::span<const std::size_t> writer_path = {}) {
    const auto * owner = &scope;
    for (std::size_t depth = 0; depth < row.packing_depth; ++depth) {
        owner = owner->parent;
        if (!owner) return invalid_value("row call packing owner is outside its ancestors");
    }
    if (!owner->geometry) return {}; // The owner reports its own geometry fault.
    const auto port = [](const PackingScope & context, std::string_view name, Direction direction) {
        const auto & ports = context.definition.ports;
        return std::ranges::find_if(ports, [&](const auto & boundary) {
            return boundary.name == name && boundary.direction == direction;
        });
    };
    const auto packed = port(*owner, row.parent_port, Direction::Output);
    const auto source = port(scope, row.source_port, Direction::Input);
    const auto destination = port(scope, row.destination_port, Direction::Output);
    if (packed == owner->definition.ports.end() || source == scope.definition.ports.end()
        || destination == scope.definition.ports.end())
        return invalid_value("row call has no required tensor port");
    const auto output_slot = static_cast<std::size_t>(packed - owner->definition.ports.begin());
    const auto input_slot = static_cast<std::size_t>(source - scope.definition.ports.begin());
    const auto destination_slot = static_cast<std::size_t>(destination - scope.definition.ports.begin());
    const auto & output = owner->geometry->ports[output_slot];
    const auto & input = scope.geometry->ports[input_slot];
    const auto & written = scope.geometry->ports[destination_slot];
    if (!output || !output->packing || !input || !written)
        return invalid_value("row call requires its input slice, written slice and packed parent output");
    const auto & packed_binding = *owner->frame.tensors[output_slot];
    const auto & destination_binding = *scope.frame.tensors[destination_slot];
    // Instantiation redirects member-local row destinations to the packing owner and makes the row its writer.
    if (scope.member_instance == 0 && (destination_binding.external != packed_binding.external
        || destination_binding.storage != packed_binding.storage || !destination_binding.writer
        || !std::ranges::equal(*destination_binding.writer, writer_path)))
        return invalid_value("row call does not own the declared member and destination slice");
    if (!output->packing->slices) return {};
    const auto view = [](const TemplatePort & boundary, const QualifiedTensor & tensor) -> RowSlicePort {
        return {boundary.use, tensor.layout.dtype, tensor.layout.shape};
    };
    const auto position = qualify_row_slice(ordinal, scope.work, scope.parent->work, owner->work, *output->packing->slices,
        view(*packed, *output), view(*source, *input), view(*destination, *written));
    if (!position) return std::unexpected(position.error());
    const auto & source_binding = *scope.frame.tensors[input_slot];
    const auto instance = source_binding.external ? std::nullopt : std::optional(scope.member_instance);
    scope.writes.push_back({owner, output_slot, *position, {instance, source_binding.storage}});
    return {};
}

Result<MemberExpansion> qualify_members(const TemplateLibrary & library, const TemplateFrame & root,
                                        const StructuredValue & work,
                                        const std::map<std::string, StateBindings> * state_inputs = nullptr,
                                        std::vector<std::shared_ptr<const FrameProof>> * proofs = nullptr,
                                        PackingScope * root_scope = nullptr) {
    const auto & body = *library.definitions.at(root.definition);
    auto result = body.map_members->expand(work);
    if (!result) return result;

    const auto members = body.map_members->input(work);
    if (!members) return std::unexpected(members.error());
    MappedQualification qualified;
    std::size_t instances = 0;
    auto & next_member = root_scope ? root_scope->next_member : instances;
    const auto verify = [&](const auto & visit, const TemplateFrame & frame, const PartialArguments & arguments,
                            std::span<const StructuredValue> input, const StructuredValue & local_work,
                            PackingScope * parent, const RowCall * row_call, std::size_t ordinal, std::size_t member_instance)
                            -> std::shared_ptr<const FrameProof> {
        const auto & definition = *library.definitions[frame.definition];
        const auto parameters = definition.bind(arguments.parameters, frame.constants, arguments.unavailable);
        if (!parameters || (state_inputs && !frame.accepts_state(*state_inputs))) {
            qualified.reject("mapped member does not satisfy its child guard or arguments");
            return {};
        }
        const auto guard = frame.guard.evaluate_partial(*parameters, arguments.unavailable);
        if (guard == GuardTruth::False) {
            qualified.reject("mapped member does not satisfy its child guard or arguments");
            return {};
        }
        if (!guard) minimize(qualified.fault, {guard.error(), frame.site});
        if (arguments.fault) minimize(qualified.fault, *arguments.fault);
        if (!guard || arguments.fault) return {};
        auto geometry = qualify_geometry(definition, *parameters, &local_work);
        PackingScope scope{definition, frame, geometry ? &*geometry : nullptr, local_work, parent, false, member_instance, next_member};
        auto * context = root_scope ? &scope : nullptr;
        std::vector<std::shared_ptr<const FrameProof>> children(frame.children.size());
        const auto mapped = definition.map_members ? definition.map_members->declared_child_slots() : std::set<std::size_t>{};
        for (std::size_t index = 0; index < frame.children.size(); ++index) {
            if (mapped.contains(index)) continue;
            const auto & child = definition.children[index];
            const auto & binding = frame.children[index];
            if (child.row) {
                if (child.row->member >= input.size()) {
                    qualified.reject("mapped child has no admitted row");
                    continue;
                }
                const auto row = input.subspan(child.row->member, 1);
                const auto features = member_parameters(row.front());
                if (!features) minimize(qualified.fault, {features.error(), binding.site});
                else {
                    const auto row_work = single_member_work(local_work, row.front());
                    children[index] = visit(visit, binding, evaluate_arguments(child, *features, binding.site), row, row_work,
                                            context, child.row.get(), child.row->member, member_instance);
                }
            } else children[index] = visit(visit, binding, evaluate_arguments(child, *parameters, binding.site), input,
                                           local_work, context, nullptr, 0, member_instance);
        }
        std::vector<std::shared_ptr<const FrameProof>> nested_members;
        if (definition.map_members) {
            const auto nested = qualify_members(library, frame, local_work, state_inputs, proofs ? &nested_members : nullptr, context);
            if (!nested) {
                if (nested.error().code() == ErrorCode::invalid_reference)
                    qualified.reject(nested.error().detail());
                else minimize(qualified.fault, {nested.error(), frame.site});
            }
        }
        if (!geometry) {
            minimize(qualified.fault, {std::move(geometry.error()), frame.site});
            return {};
        }
        if (context) {
            if (row_call) {
                if (auto ownership = qualify_row(scope, *row_call, ordinal); !ownership) {
                    minimize(qualified.fault, {std::move(ownership.error()), frame.site});
                    return {};
                }
            }
            if (qualified.rejection || qualified.fault) return {};
            if (auto complete = scope.complete(library, frame); !complete) {
                minimize(qualified.fault, {std::move(complete.error()), frame.site});
                return {};
            }
            parent->append(std::move(scope.writes));
        }
        if (!proofs) return {};
        return make_proof(definition, *parameters, arguments.parameters, *std::move(geometry), &local_work,
                          std::move(children), std::move(nested_members));
    };

    std::map<std::size_t, SerialMemberLanes> layouts;
    std::map<std::size_t, std::size_t> prior;
    for (std::size_t position = 0; position < result->children.size(); ++position) {
        const auto [index, slot] = result->children[position];
        const auto input = members->subspan(index, 1);
        const auto features = member_parameters(input.front());
        const auto & binding = root.children[slot];
        if (features) {
            const auto member_work = single_member_work(work, input.front());
            const auto & call = body.children[slot];
            auto proof = verify(verify, binding, evaluate_arguments(call, *features, binding.site), input, member_work,
                                root_scope, call.row.get(), index, ++next_member);
            if (proofs) proofs->push_back(std::move(proof));
        } else minimize(qualified.fault, {features.error(), binding.site});
        const auto [layout, fresh] = layouts.try_emplace(slot);
        if (fresh) {
            auto lanes = library.serial_member_lanes(binding);
            if (!lanes) return std::unexpected(std::move(lanes.error()));
            layout->second = *std::move(lanes);
        }
        for (const auto & [resource, ends] : layout->second) {
            const auto [previous, inserted] = prior.try_emplace(resource, position);
            if (inserted) continue;
            const auto last_slot = result->children[previous->second].child_slot;
            const bool adjacent = previous->second + 1 == position;
            previous->second = position;
            if (!adjacent || !body.orders_members(last_slot, slot, layouts.at(last_slot).at(resource), ends))
                qualified.reject("mapped members require an observed tail-to-head order on their shared serial resource");
        }
    }

    if (qualified.rejection) return std::unexpected(std::move(*qualified.rejection));
    if (qualified.fault) return std::unexpected(std::move(qualified.fault->diagnostic));
    return result;
}

bool locate(const TemplateFrame & frame, const TemplateFrame * wanted, std::string & address) {
    if (&frame == wanted) return true;
    const auto base = address.size();
    for (std::size_t child = 0; child < frame.children.size(); ++child) {
        address += "/children/" + std::to_string(child);
        if (locate(frame.children[child], wanted, address)) return true;
        address.resize(base);
    }
    return false;
}

Result<std::string> binding_address(const TemplateLibrary & library, const TemplateFrame * frame) {
    for (std::size_t entry = 0; entry < library.entries.size(); ++entry) {
        auto address = "/entries/" + std::to_string(entry) + "/frame";
        if (locate(library.entries[entry].frame, frame, address)) return address;
    }
    return std::unexpected(Diagnostic{ErrorCode::internal, "/selection", "selected binding has no source call"});
}

} // namespace

class TemplateSelection::FrameSelection {
public:
    FrameSelection(const TemplateSelection & index, const std::map<std::string, StateBindings> & state_inputs,
                   bool memoize, bool observe, SelectionMemoStats & stats)
        : index_(index), state_inputs_(state_inputs), memoize_(memoize), observe_(observe), stats_(stats) {}

    FrameChoice resolve(std::size_t family, const PartialArguments & arguments,
                        std::span<const StructuredValue> members, const StructuredValue & work,
                        bool row_scope, std::string_view comparison_site, const TemplateCall * caller = nullptr,
                        bool compare_across_families = false, const PackingScope * parent = nullptr) {
        const auto candidates = std::span(index_.families_[family]);
        const bool compare = compare_across_families || candidates.size() > 1;
        if (!memoize_ || arguments.fault || (caller && caller->row) || (parent && parent->has_packed_ancestor))
            return evaluate(candidates, arguments, members, work, row_scope, comparison_site, caller, compare, parent);

        const MemoSite site{family, members.data(), members.size(), row_scope};
        for (const auto & memo : memo_) {
            if (memo.site != site || !std::ranges::equal(memo.arguments, arguments.parameters,
                    [](const auto & saved, const auto & argument) {
                        return saved.first == argument.first && saved.second == argument.second;
                    })) continue;
            ++stats_.hits;
            auto bodies = std::span(memo.bodies);
            FrameChoice choice;
            choice.match = UniqueMatch{materialize(bodies), memo.proof, memo.bodies, memo.address, memo.observed};
            return choice;
        }

        ++stats_.misses;
        auto choice = evaluate(candidates, arguments, members, work, row_scope, comparison_site, caller, compare, parent);
        const auto * match = choice.unique();
        if (match && !choice.child_ambiguity && !choice.map_ambiguity && !match->bodies.empty())
            retain(site, arguments.parameters, *match);
        return choice;
    }

private:
    // A row scope may share its member span with the request while omitting other named inputs.
    using MemoSite = std::tuple<std::size_t, const StructuredValue *, std::size_t, bool>;
    using MemoArgument = std::pair<std::string, std::int64_t>;
    struct MemoEntry {
        MemoSite site;
        std::vector<MemoArgument> arguments;
        std::vector<SelectedBody> bodies;
        std::shared_ptr<const FrameProof> proof;
        std::optional<std::string> address;
        std::set<const TemplateFrame *> observed;
    };
    static constexpr std::size_t memo_entries = 128;
    static constexpr std::size_t memo_bytes = 512 * 1024;

    static std::optional<std::size_t> proof_bytes(const FrameProof & proof) {
        // Concrete row payloads can dominate the budget. Qualify them on demand.
        if (proof.packing_input || !proof.members.empty()) return std::nullopt;
        auto bytes = sizeof(FrameProof) + 2 * sizeof(void *)
            + proof.children.capacity() * sizeof(std::shared_ptr<const FrameProof>)
            + proof.geometry.repeats.capacity() * sizeof(PositiveRepeat)
            + proof.geometry.copies.capacity() * sizeof(std::optional<QualifiedCopy>)
            + proof.geometry.ports.capacity() * sizeof(std::optional<QualifiedTensor>);
        for (const auto * values : {&proof.parameters, &proof.supplied})
            for (const auto & [name, _] : *values)
                bytes += sizeof(Parameters::value_type) + 4 * sizeof(void *) + name.capacity() + 1;
        const auto layout_bytes = [](const TensorLayout & layout) {
            return layout.dtype.capacity() + 1 + layout.shape.capacity() * sizeof(std::int64_t);
        };
        for (const auto & port : proof.geometry.ports)
            if (port) bytes += layout_bytes(port->layout);
        for (const auto & copy : proof.geometry.copies)
            if (copy) bytes += layout_bytes(copy->tensor.layout);
        for (const auto & child : proof.children) {
            if (!child) continue;
            const auto size = proof_bytes(*child);
            if (!size || *size > memo_bytes || bytes > memo_bytes - *size) return std::nullopt;
            bytes += *size;
        }
        return bytes;
    }

    void retain(const MemoSite & site, const Parameters & parameters, const UniqueMatch & match) {
        if (memo_.size() == memo_entries) return;
        const auto capacity = memo_.size() == memo_.capacity()
            ? std::min(memo_entries, std::max(std::size_t{1}, 2 * memo_.capacity())) : memo_.capacity();
        const auto container = (capacity - memo_.capacity()) * sizeof(MemoEntry);
        const auto proof = proof_bytes(*match.proof);
        if (!proof || *proof > memo_bytes) return;
        const auto observed = match.observed.size() * (sizeof(const TemplateFrame *) + 4 * sizeof(void *));
        const auto address = match.address ? match.address->capacity() + 1 : 0;
        auto bytes = container + *proof + observed + address + parameters.size() * sizeof(MemoArgument)
            + match.bodies.size() * sizeof(SelectedBody);
        for (const auto & [name, _] : parameters) bytes += name.size() + 1;
        const auto left = memo_bytes - stats_.retained_bytes;
        if (bytes > left) return;

        MemoEntry entry{site, {}, match.bodies, match.proof, match.address, match.observed};
        entry.arguments.assign(parameters.begin(), parameters.end());
        bytes = container + *proof + observed + address + entry.arguments.capacity() * sizeof(MemoArgument)
            + entry.bodies.capacity() * sizeof(SelectedBody);
        for (const auto & [name, _] : entry.arguments) bytes += name.capacity() + 1;
        if (bytes > left) return;
        if (capacity > memo_.capacity()) memo_.reserve(capacity);
        memo_.push_back(std::move(entry));
        stats_.entries = memo_.size();
        stats_.retained_bytes += bytes;
    }

    static TemplateFrame materialize(std::span<const SelectedBody> & bodies) {
        const auto selected = bodies.front();
        bodies = bodies.subspan(1);
        auto frame = *selected.source;
        if (!selected.guard) return frame;
        frame.definition = selected.definition;
        frame.guard = *selected.guard;
        frame.children.clear();
        for (std::size_t child = 0; child < selected.children; ++child)
            frame.children.push_back(materialize(bodies));
        return frame;
    }

    FrameChoice evaluate(std::span<const Candidate> candidates, const PartialArguments & arguments,
                         std::span<const StructuredValue> members, const StructuredValue & work, bool row_scope,
                         std::string_view comparison_site, const TemplateCall * caller, bool compare, const PackingScope * parent) {
        FrameChoice result;
        const auto & library = index_.library_;
        for (const auto & candidate : candidates) {
            const auto & source = *candidate.bindings;
            const auto & body = *library.definitions[candidate.definition];
            const auto reject = [&](Cuts & cuts, Rejection cause, const Parameters & values, StructuredValue detail) {
                cuts.add({path_, &source, &body, caller, cause, values, std::move(detail), false, {}, candidate.guard}, library);
            };
            const auto parameters = body.bind(arguments.parameters, source.constants, arguments.unavailable);
            if (!parameters) {
                reject(result.cuts, Rejection::Parameters, arguments.parameters, parameters.error());
                continue;
            }

            CandidateEval eval;
            if (!source.accepts_state(state_inputs_))
                reject(eval.cuts, Rejection::State, *parameters, {{"state_input", *source.state_input}});
            const auto guard = candidate.guard->evaluate_partial(*parameters, arguments.unavailable);
            if (guard == GuardTruth::False)
                reject(eval.cuts, Rejection::Guard, *parameters, {{"guard", candidate.guard->document()}});
            else if (!guard) minimize(eval.fault, {guard.error(), source.site});
            if (arguments.fault) minimize(eval.fault, *arguments.fault);

            auto frame = source;
            std::vector<SelectedBody> bodies;
            std::shared_ptr<const FrameProof> proof;
            std::vector<RowWrite> writes;
            frame.definition = candidate.definition;
            frame.guard = *candidate.guard;
            bool is_observed = observe_ && candidate.definition == source.definition && candidate.guard == &source.guard;
            if (eval.cuts.paths.empty() && !eval.fault) {
                const auto * concrete = work.is_null() ? nullptr : &work;
                auto geometry = qualify_geometry(body, *parameters, concrete);
                PackingScope scope{body, source, geometry ? &*geometry : nullptr, work, parent,
                    !geometry || uses_packing(*geometry) || (parent && parent->has_packed_ancestor), 0, next_member_};
                std::vector<std::shared_ptr<const FrameProof>> children(body.children.size());
                std::vector<std::shared_ptr<const FrameProof>> mapped_proofs;
                if (memoize_) bodies.push_back({&source, candidate.guard, candidate.definition, body.children.size()});
                const auto mapped = body.map_members ? body.map_members->declared_child_slots() : std::set<std::size_t>{};
                for (std::size_t child = 0; child < body.children.size(); ++child) {
                    const auto & binding = source.children[child];
                    if (mapped.contains(child)) {
                        if (memoize_) bodies.push_back({&binding, nullptr, 0, 0});
                        continue;
                    }
                    const auto & call = body.children[child];
                    auto input = members;
                    const auto * values = &*parameters;
                    const auto * effective_work = &work;
                    StructuredValue row_work;
                    Parameters features;
                    if (call.row) {
                        if (call.row->member >= members.size()) {
                            reject(eval.cuts, Rejection::Parameters, *parameters,
                                   {{"row_call", call.row->document()}, {"admitted", wire_ordinal(members.size())}});
                            continue;
                        }
                        input = members.subspan(call.row->member, 1);
                        auto row = member_parameters(input.front());
                        if (!row) {
                            minimize(eval.fault, {std::move(row.error()), binding.site});
                            continue;
                        }
                        features = *std::move(row);
                        values = &features;
                        row_work = single_member_work(work, input.front());
                        effective_work = &row_work;
                    }
                    const auto family = index_.membership_.find(&binding)->second;
                    const auto bound = evaluate_arguments(call, *values, binding.site);
                    path_.push_back(child);
                    auto choice = resolve(family, bound, input, *effective_work, row_scope || bool(call.row), binding.site,
                                          &call, false, &scope);
                    path_.pop_back();
                    if (auto * match = choice.unique()) {
                        is_observed &= match->observed.contains(&binding);
                        frame.children[child] = std::move(match->frame);
                        children[child] = std::move(match->proof);
                        bodies.insert(bodies.end(), match->bodies.begin(), match->bodies.end());
                        scope.append(std::move(match->writes));
                    } else is_observed = false;
                    eval.require(std::move(choice), {candidate.definition, &source, *parameters, candidate.guard}, library);
                }

                if (body.map_members && eval.cuts.paths.empty()) {
                    auto expanded = qualify_members(library, frame, work, &state_inputs_, &mapped_proofs, &scope);
                    if (!expanded) {
                        auto & diagnostic = expanded.error();
                        if (diagnostic.code() == ErrorCode::ambiguous_template && diagnostic.pointer() == "/map_members/body")
                            minimize(eval.map_ambiguity, {std::move(diagnostic), source.site});
                        else if (diagnostic.code() == ErrorCode::invalid_reference)
                            reject(eval.cuts, Rejection::Guard, *parameters, {{"map_input", body.map_members->input_name()}});
                        else minimize(eval.fault, {std::move(diagnostic), source.site});
                    }
                }
                if (eval.cuts.paths.empty() && geometry && caller && caller->row) {
                    if (auto ownership = qualify_row(scope, *caller->row, caller->row->member, path_); !ownership)
                        minimize(eval.fault, {std::move(ownership.error()), source.site});
                }
                if (eval.cuts.paths.empty()) {
                    if (!geometry) minimize(eval.fault, {std::move(geometry.error()), source.site});
                    if (!eval.fault && !eval.ambiguity && !eval.map_ambiguity) {
                        if (auto complete = scope.complete(library, frame); !complete)
                            minimize(eval.fault, {std::move(complete.error()), source.site});
                        else {
                            proof = make_proof(body, *parameters, arguments.parameters, *std::move(geometry), concrete,
                                               std::move(children), std::move(mapped_proofs));
                            writes = std::move(scope.writes);
                        }
                    }
                }
            }
            std::optional<std::string> address;
            if (compare && proof) {
                auto key = library.frame_address(frame);
                if (!key) minimize(eval.fault, {std::move(key.error()), source.site});
                else address = *std::move(key);
            }
            const auto * observed = is_observed && proof ? &source : nullptr;
            result.merge(std::move(eval).finish(std::move(frame), std::move(proof), std::move(bodies), observed,
                                               std::move(address), std::move(writes)),
                         comparison_site, library);
        }
        return result;
    }

    const TemplateSelection & index_;
    const std::map<std::string, StateBindings> & state_inputs_;
    std::vector<std::size_t> path_;
    bool memoize_;
    bool observe_;
    SelectionMemoStats & stats_;
    std::vector<MemoEntry> memo_;
    std::size_t next_member_ = 0;
};

Result<MemberExpansion> TemplateLibrary::expand_members(const TemplateFrame & root, const StructuredValue & work) const {
    return qualify_members(*this, root, work);
}

Result<MemberExpansion> TemplateLibrary::witness_members(const TemplateFrame & root, const Parameters & parameters,
                                                         const StructuredValue & work) const {
    if (auto qualified = require_witness(*this, root, {parameters, work}); !qualified)
        return std::unexpected(std::move(qualified.error()));
    return expand_members(root, work);
}

Result<TemplateEntry> TemplateSelection::select(std::string_view action, const StructuredValue & condition, const Parameters & parameters,
                                       const std::map<std::string, StateBindings> & state_inputs, const StructuredValue & work) const {
    auto result = select_result(action, condition, parameters, state_inputs, work);
    if (!result) return std::unexpected(std::move(result.error()));
    if (auto * entry = std::get_if<TemplateEntry>(&*result)) return std::move(*entry);
    return std::unexpected(Diagnostic{ErrorCode::invalid_reference, "/selection", "template selection failed"});
}

Result<SelectionResult> TemplateSelection::select_result(std::string_view action, const StructuredValue & condition,
                                                const Parameters & parameters,
                                                const std::map<std::string, StateBindings> & state_inputs,
                                                const StructuredValue & work,
                                                bool memoize, SelectionMemoStats * stats) const {
    return evaluate_request(action, condition, parameters, state_inputs, work, memoize, stats, nullptr);
}

Result<SelectionResult> TemplateSelection::evaluate_request(std::string_view action, const StructuredValue & condition,
                                        const Parameters & parameters, const std::map<std::string, StateBindings> & state_inputs,
                                        const StructuredValue & work, bool memoize, SelectionMemoStats * stats,
                                        std::set<const TemplateFrame *> * observed) const {
    SelectionMemoStats counts;
    if (stats) *stats = {};
    if (!work.is_null() && !work.is_object()) return invalid_value("expected an object", "/work");
    const auto roots = roots_.find({ std::string(action), condition });
    const auto members = admitted_members(work);
    if (!members) return std::unexpected(members.error());
    FrameChoice chosen;
    if (roots != roots_.end()) {
        FrameSelection selection(*this, state_inputs, memoize, observed != nullptr, counts);
        for (const auto family : roots->second) {
            auto choice = selection.resolve(family, PartialArguments{parameters, {}, {}}, *members, work, false, action, nullptr,
                                            roots->second.size() > 1);
            chosen.merge(std::move(choice), action, library_);
        }
    }
    if (stats) *stats = counts;
    if (chosen.map_ambiguity) return std::unexpected(std::move(chosen.map_ambiguity->diagnostic));
    if (const auto issue = chosen.ambiguity())
        return std::unexpected(Diagnostic{ErrorCode::ambiguous_template, "/selection", "different templates apply at " + *issue});
    auto * match = chosen.unique();
    if (!match) {
        if (chosen.fault) return std::unexpected(std::move(chosen.fault->diagnostic));
        const auto status = roots == roots_.end() ? "no_declared_candidates" : "unmatched_conditions";
        StructuredValue details{
            { "status", status }, { "action", action }, { "condition", condition }, { "parameters", parameters }, { "domain", library_.domain }
        };

        // Preserve the inputs that identify the native cut, including its continuation through resource work.
        for (const auto key : { "members", "prebuilt_members", "context", "callers", "continuation" }) {
            if (const auto * field = work.find(key)) details[key] = *field;
        }
        if (!state_inputs.empty()) details["state_inputs"] = StructuredValue::object();
        for (const auto & [name, state] : state_inputs) details["state_inputs"][name] = state.document();
        if (const auto rejected = chosen.cuts.cut()) {
            const auto & rejection = *rejected;
            auto & cut = details["cut"] = rejection.document();
            if (!rejection.competing) {
                auto address = binding_address(library_, rejection.frame);
                if (!address) return std::unexpected(std::move(address.error()));
                cut["binding"] = *std::move(address);
                auto & callers = cut["callers"] = StructuredValue::array();
                for (auto i = rejection.callers.rbegin(); i != rejection.callers.rend(); ++i) {
                    auto binding = binding_address(library_, i->frame);
                    if (!binding) return std::unexpected(std::move(binding.error()));
                    callers.push_back({{"definition", wire_ordinal(i->definition)}, {"parameters", i->parameters}, {"binding", *std::move(binding)}});
                }
            }
        }
        const auto reason = roots == roots_.end() ? StructuralGapReason::no_declared_candidates : StructuralGapReason::unmatched_conditions;
        auto structural = qualify_structural_gap(0, reason, library_.domain, action, condition, *members, work, state_inputs);
        if (!structural) return std::unexpected(structural.error());
        return SelectionGap{std::move(details), "/selection", *std::move(structural)};
    }

    // A composed target is not an observed whole call; source observations remain on the stored candidates.
    if (observed) *observed = std::move(match->observed);
    return TemplateEntry{std::string(action), condition, std::move(match->frame), {}, std::move(match->proof)};
}

Result<StructuredValue> TemplateSelection::query(const StructuredValue & demand) const {
    const JsonCursor cursor(demand);
    const auto domain = cursor.field("domain");
    if (!domain) return std::unexpected(domain.error());
    if (domain->value() != library_.domain)
        return std::unexpected(Diagnostic{ErrorCode::invalid_value, "", "query belongs to a different template domain"});
    const auto action_field = cursor.field("action");
    if (!action_field) return std::unexpected(action_field.error());
    const auto action_value = action_field->as<std::string>();
    if (!action_value) return std::unexpected(action_value.error());
    const auto & action = **action_value;
    const auto condition_field = cursor.field("condition");
    if (!condition_field) return std::unexpected(condition_field.error());
    const auto & condition = condition_field->value();
    const auto parameters = cursor.read<Parameters>("parameters");
    if (!parameters) return std::unexpected(parameters.error());
    std::map<std::string, StateBindings> states;
    if (demand.contains("state_inputs")) {
        const auto fields = cursor.as<StructuredValue::SortedObject>("state_inputs");
        if (!fields) return std::unexpected(fields.error());
        for (const auto & [name, state] : **fields) {
            auto parsed = StateBindings::read(state);
            if (!parsed) return std::unexpected(std::move(parsed.error()));
            states.emplace(name, *std::move(parsed));
        }
    }
    const auto supplied = cursor.optional_field("work");
    if (!supplied) return std::unexpected(supplied.error());
    const auto inline_work = std::ranges::any_of(demand.members(), [](const auto & field) {
        return field.first != "domain" && field.first != "action" && field.first != "condition"
            && field.first != "parameters" && field.first != "state_inputs" && field.first != "work";
    });
    const StructuredValue no_work;
    const auto & work = *supplied ? (**supplied).value() : inline_work ? demand : no_work;
    std::set<const TemplateFrame *> observed;
    auto choice = evaluate_request(action, condition, *parameters, states, work, true, nullptr, &observed);
    if (!choice) return std::unexpected(std::move(choice.error()));
    if (auto * gap = std::get_if<SelectionGap>(&*choice)) return std::move(gap->details);
    const auto & selected = std::get<TemplateEntry>(*choice);
    auto result = StructuredValue{{"status", "covered"}};
    const auto & body = *library_.definitions.at(selected.frame.definition);
    if (body.map_members) {
        auto interface = library_.interface_preimage(selected.frame, selected.proof->geometry.empty).and_then(
            [](const StructuredValue & value) { return content_id(DigestDomain::interface, value); });
        if (!interface) return std::unexpected(std::move(interface.error()));
        result["interface_id"] = *std::move(interface);
    }
    for (std::size_t id = 0; id < library_.entries.size(); ++id) {
        const auto & entry = library_.entries[id];
        if (!observed.contains(&entry.frame)) continue;
        const auto bound = library_.definitions[entry.frame.definition]->bind(*parameters, entry.frame.constants);
        if (!bound) continue;
        const ObservedArguments * point = nullptr;
        for (const auto & sample : entry.observations) {
            const auto matches = sample.matches(*bound, work);
            if (matches == true) {
                point = &sample;
                break;
            }
        }
        if (!point) continue;
        if (!result.contains("observations")) result["observations"] = StructuredValue::array();
        result["observations"].push_back(wire_ordinal(id));
        if (!result.contains("observation")) {
            result["observation"] = wire_ordinal(id);
            result["input"] = point->document();
        }
    }

    // A predictable point may have no direct native observation to donate.
    return result;
}

Result<StructuredValue> TemplateLibrary::overlap_qualifications(const std::vector<std::string> & entry_ids) const {
    if (entry_ids.size() != entries.size()) return invalid_value("missing overlap qualification entry ID");
    std::map<std::pair<std::string, StructuredValue>, std::vector<std::size_t>> candidates;
    for (std::size_t index = 0; index < entries.size(); ++index)
        candidates[{entries[index].action, entries[index].condition}].push_back(index);
    const auto predicate = [](const TemplateFrame & frame) {
        std::map<std::string, Expression> values;
        for (const auto & [name, value] : frame.constants) values.emplace(name, Expression::literal(value));
        std::vector<Expression> clauses{frame.guard.extents.substitute(values)};
        for (const auto & branch : frame.guard.branches) clauses.push_back(branch.substitute(values));
        return Expression::conjunction(std::move(clauses));
    };
    auto result = StructuredValue::array();
    std::size_t remaining = 4096;
    for (const auto & [_, group] : candidates) {
        for (std::size_t i = 0; i < group.size(); ++i) {
            for (std::size_t j = i + 1; j < group.size(); ++j) {
                if (entry_ids.at(group[i]) == entry_ids.at(group[j])) continue;
                if (remaining == 0) {
                    result.push_back({{"status", "unproven_template"}, {"reason", "candidate pair budget"}});
                    return result;
                }
                --remaining;
                const auto & left = entries[group[i]].frame;
                const auto & right = entries[group[j]].frame;
                const auto & a = *definitions.at(left.definition);
                const auto & b = *definitions.at(right.definition);
                auto status = "disjoint";
                auto required = a.parameters;
                for (const auto & name : a.fixed) required.erase(name);
                for (const auto & name : b.parameters)
                    if (!b.fixed.contains(name)) required.insert(name);
                if (std::ranges::includes(a.parameters, required) && std::ranges::includes(b.parameters, required)) {
                    GuardBounds bounds;
                    for (const auto & name : required) bounds.emplace(name, std::pair{INT64_MIN, INT64_MAX});
                    for (const auto & [name, value] : left.constants)
                        if (bounds.contains(name)) bounds.at(name) = {value, value};
                    for (const auto & [name, value] : right.constants) {
                        if (!bounds.contains(name)) continue;
                        auto & [lower, upper] = bounds.at(name);
                        lower = std::max(lower, value);
                        upper = std::min(upper, value);
                    }
                    const auto comparable_frame = [&](const auto & visit, const TemplateFrame & frame) -> bool {
                        const auto & body = *definitions.at(frame.definition);
                        return !body.map_members && !frame.state_input
                            && std::ranges::none_of(body.children, [](const auto & child) { return bool(child.row); })
                            && std::ranges::all_of(frame.children, [&](const auto & child) { return visit(visit, child); });
                    };
                    const bool comparable = comparable_frame(comparable_frame, left) && comparable_frame(comparable_frame, right);
                    auto proof = GuardProof{GuardOverlap::unproven_template};
                    std::set<StructuredValue> observed_work{{{"members", StructuredValue::array()}}};
                    for (const auto at : {group[i], group[j]}) {
                        for (const auto & observation : entries[at].observations) {
                            if (observation.member_extents.empty()) continue;
                            auto rows = StructuredValue::array();
                            for (const auto & [context, added] : observation.member_extents) add_witness_row(rows, context, added);
                            observed_work.insert({{"members", std::move(rows)}});
                            if (observed_work.size() == 128) break;
                        }
                        if (observed_work.size() == 128) break;
                    }
                    std::size_t witness_budget = 128;
                    const auto inconclusive = [](const Diagnostic & diagnostic) {
                        return diagnostic.code() == ErrorCode::overflow || diagnostic.code() == ErrorCode::invalid_value;
                    };
                    auto checked = prove_overlap(predicate(left), predicate(right), bounds,
                        [&](const Parameters & parameters) -> Result<std::optional<bool>> {
                            if (!comparable) return true;
                            auto work = observed_work;
                            packing_witnesses(*this, left, parameters, work);
                            packing_witnesses(*this, right, parameters, work);
                            bool shared = false;
                            for (const auto & input : work) {
                                if (witness_budget == 0) return std::nullopt;
                                --witness_budget;
                                const WitnessInput witness{parameters, input};
                                auto qualified = require_witness(*this, left, witness).and_then(
                                    [&] { return require_witness(*this, right, witness); });
                                if (!qualified) {
                                    if (inconclusive(qualified.error())) continue;
                                    return std::unexpected(std::move(qualified.error()));
                                }
                                const auto members = admitted_members(input);
                                if (!members) return std::unexpected(members.error());
                                auto same = same_realization(*this, left, right, parameters, *members);
                                if (!same) {
                                    if (inconclusive(same.error())) continue;
                                    return std::unexpected(std::move(same.error()));
                                }
                                if (!*same) return false;
                                shared = true;
                            }
                            return shared ? std::optional(true) : std::nullopt;
                        }, 128);
                    if (checked) proof = *std::move(checked);
                    else if (!inconclusive(checked.error())) return std::unexpected(std::move(checked.error()));
                    if (proof.result == GuardOverlap::ambiguous_template)
                        return std::unexpected(Diagnostic{ErrorCode::ambiguous_template, "/guard", "candidate leaves differ at a shared call"});
                    status = proof.result == GuardOverlap::disjoint ? "disjoint"
                        : proof.result == GuardOverlap::equivalent && comparable ? "equivalent" : "unproven_template";
                }
                const auto [first, second] = std::minmax(entry_ids.at(group[i]), entry_ids.at(group[j]));
                result.push_back({{"first", first}, {"second", second}, {"status", status}});
            }
        }
    }
    std::ranges::sort(result.elements(), std::less{});
    return result;
}

} // namespace prologue
