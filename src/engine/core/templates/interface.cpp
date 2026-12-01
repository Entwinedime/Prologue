#include "core/contracts/json.hpp"

#include "core/templates/library.hpp"

#include <algorithm>
#include <map>
#include <numeric>
#include <set>

#include "core/graph/reachability.hpp"
#include <tuple>
#include <utility>
#include <vector>

namespace prologue {

std::optional<std::size_t> TemplateInterface::compatible_export(std::size_t ordinal, const TemplateInterface & other) const {
    if (ordinal >= exports.size()) return std::nullopt;
    const auto source = exports[ordinal];
    const auto labels = [](const TemplateInterface & contract, std::size_t event) {
        std::set<std::pair<std::string, std::string>> names;
        for (const auto & port : contract.ports)
            if (port.at("event").get<std::size_t>() == event && port.at("use") == StructuredValue("control"))
                names.emplace(port.at("name").get<std::string>(), port.at("direction").get<std::string>());
        return names;
    };
    const auto names = labels(*this, source);
    const auto & lane = resources.at(boundaries.at(source));
    if (names.empty() && std::ranges::count_if(exports, [&](const auto event) {
        return resources.at(boundaries.at(event)) == lane && labels(*this, event).empty();
    }) != 1) return std::nullopt;
    std::optional<std::size_t> result;
    for (std::size_t index = 0; index < other.exports.size(); ++index) {
        const auto target = other.exports[index];
        if (lane != other.resources.at(other.boundaries.at(target)) || labels(other, target) != names) continue;
        if (result) return std::nullopt;
        result = index;
    }
    return result;
}

std::optional<std::size_t> TemplateDefinition::member_export(const TemplateReference & reference, std::size_t slot,
                                                              Relation relation) const {
    if (reference.child == slot) return reference.event;
    if (relation != Relation::Order || !reference.child) return std::nullopt;
    return children.at(*reference.child).contract.compatible_export(reference.event, children.at(slot).contract);
}

bool TemplateDefinition::orders_members(std::size_t left, std::size_t right, const SerialMemberEnds & from,
                                        const SerialMemberEnds & to) const {
    return std::ranges::any_of(member_edges, [&](const auto & link) {
        if (!link.adjacent || link.edge.kind != Relation::Order) return false;
        const auto tail = member_export(link.edge.source, left, Relation::Order);
        const auto head = member_export(link.edge.target, right, Relation::Order);
        return tail && head && from.tail.contains(*tail) && to.head.contains(*head);
    });
}

namespace {

class InterfaceConstruction {
public:
    InterfaceConstruction(const TemplateLibrary & library, const TemplateFrame & frame, bool empty_members)
        : library_(library), empty_root_(empty_members ? &frame : nullptr) {
        index_bindings(frame);
        const auto & definition = *library.definitions.at(frame.definition);
        result_ = { definition.role, definition.implementation, definition.parameters, definition.fixed, {}, {}, {}, {}, StructuredValue::array(), {} };
        for (std::size_t imported = 0; imported < definition.imports.size(); ++imported) result_.imports.push_back(boundary(frame, { imported, {}, true }));
        for (const auto & exported : definition.exports) result_.exports.push_back(boundary(frame, exported));
        for (const auto & port : definition.ports) {
            auto contract = port.operand();
            contract["event"] = boundary(frame, port.event);
            if (port.rendezvous) contract["rendezvous"] = boundary(frame, *port.rendezvous);
            if (port.wait)
                contract["wait"] = {
                    { "resource", resource(frame.resources.at(port.wait->resource)) },
                    { "begin", boundary(frame, port.wait->begin) }
                };
            result_.ports.push_back(std::move(contract));
        }

        if (!empty_members) {
            for (const auto & work : definition.work) connect(event(frame, work.start), event(frame, work.finish));
            for (const auto & edge : definition.edges) connect(event(frame, edge.source), event(frame, edge.target));
        }
        const auto mapped = definition.map_members ? definition.map_members->child_slots() : std::set<std::size_t>{};
        for (std::size_t child = 0; child < definition.children.size(); ++child) {
            if (mapped.contains(child)) continue;
            const auto & call = definition.children[child];
            const auto & bound = frame.children.at(child);
            const auto & child_body = *library_.definitions.at(bound.definition);
            std::map<std::size_t, std::size_t> visible;
            const auto add = [&](std::size_t boundary_id, std::size_t event_id) {
                if (boundary_id >= call.contract.boundaries.size())
                    throw DiagnosticError({ErrorCode::invalid_reference, "/child_slots/causality", "undeclared child boundary"});
                const auto [row, inserted] = visible.emplace(boundary_id, event_id);
                if (!inserted && row->second != event_id)
                    throw DiagnosticError({ErrorCode::invalid_reference, "/child_slots/causality", "incompatible child co-anchor"});
            };
            if (call.imports.size() != call.contract.imports.size() || child_body.exports.size() != call.contract.exports.size()
                || child_body.ports.size() != call.contract.ports.size())
                throw DiagnosticError({ErrorCode::invalid_reference, "/child_slots", "incomplete child boundary mapping"});
            for (std::size_t imported = 0; imported < call.imports.size(); ++imported)
                add(call.contract.imports[imported], event(frame, call.imports[imported]));
            for (std::size_t exported = 0; exported < call.contract.exports.size(); ++exported)
                add(call.contract.exports[exported], event(frame, { exported, child, false }));
            for (std::size_t index = 0; index < child_body.ports.size(); ++index) {
                const auto & port = child_body.ports[index];
                const auto & declared = call.contract.ports.at(index);
                add(declared.at("event").get<std::size_t>(), event(bound, port.event));
                if (port.wait) add(declared.at("wait").at("begin").get<std::size_t>(), event(bound, port.wait->begin));
                if (port.rendezvous) add(declared.at("rendezvous").get<std::size_t>(), event(bound, *port.rendezvous));
            }

            // A parent composes the child's boundary guarantees without inspecting its internal work or edges.
            for (const auto & [source, target] : call.contract.causality) {
                const auto from = visible.find(source), to = visible.find(target);
                if (from == visible.end() || to == visible.end())
                    throw DiagnosticError({ErrorCode::invalid_reference, "/child_slots/causality", "unbound child causal endpoint"});
                connect(from->second, to->second);
            }
        }

    }

    TemplateInterface take(const TemplateFrame & frame);

    SerialMemberLanes serial_lanes(const TemplateFrame & root) {
        std::map<std::size_t, std::size_t> placements;
        std::vector<std::pair<std::size_t, std::size_t>> links;
        const auto scan = [&](const auto & visit, const TemplateFrame & frame) -> void {
            const auto & body = *library_.definitions.at(frame.definition);
            for (std::size_t index = 0; index < body.events.size(); ++index)
                placements.emplace(event(frame, {index, {}, false}), frame.resources.at(body.events[index]));
            for (const auto & work : body.work) links.emplace_back(event(frame, work.start), event(frame, work.finish));
            for (const auto & edge : body.edges)
                if (edge.kind == Relation::Order) links.emplace_back(event(frame, edge.source), event(frame, edge.target));
            for (const auto & child : frame.children) visit(visit, child);
        };
        scan(scan, root);
        std::set<std::size_t> incoming, outgoing;
        for (const auto & [source, target] : links) {
            if (placements.at(source) != placements.at(target)) continue;
            incoming.insert(target);
            outgoing.insert(source);
        }
        std::map<std::size_t, std::vector<std::size_t>> heads, tails;
        SerialMemberLanes result;
        for (const auto & [at, lane] : placements) {
            if (!library_.resources.at(lane).serial) continue;
            result.try_emplace(lane);
            if (!incoming.contains(at)) heads[lane].push_back(at);
            if (!outgoing.contains(at)) tails[lane].push_back(at);
        }
        const auto & exports = library_.definitions.at(root.definition)->exports;
        for (std::size_t index = 0; index < exports.size(); ++index) {
            const auto at = event(root, exports[index]);
            const auto lane = placements.at(at);
            auto ends = result.find(lane);
            if (ends == result.end()) continue;
            if (heads[lane].size() == 1 && heads[lane].front() == at) ends->second.head.insert(index);
            if (tails[lane].size() == 1 && tails[lane].front() == at) ends->second.tail.insert(index);
        }
        return result;
    }

private:
    void index_bindings(const TemplateFrame & frame) {
        for (std::size_t index = 0; index < frame.children.size(); ++index) {
            const auto & child = frame.children[index];
            parents_.emplace(&child, std::pair(&frame, index));
            index_bindings(child);
        }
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
        const auto key = std::tuple{&frame, reference.imported, reference.event, reference.child};
        if (!resolving_.insert(key).second)
            throw DiagnosticError({ErrorCode::cycle, "/child_slots/causality", "cyclic child endpoint bindings"});
        const auto result = resolve(frame, reference);
        resolving_.erase(key);
        return result;
    }

    std::size_t resolve(const TemplateFrame & frame, const TemplateReference & reference) {
        if (reference.child) {
            const auto & child = frame.children.at(*reference.child);
            return event(child, library_.definitions.at(child.definition)->exports.at(reference.event));
        }
        if (reference.imported) {
            if (const auto parent = parents_.find(&frame); parent != parents_.end()) {
                const auto & [owner, child] = parent->second;
                const auto & definition = *library_.definitions.at(owner->definition);
                const auto & imports = definition.children.at(child).imports;
                if (reference.event >= imports.size())
                    throw DiagnosticError({ErrorCode::invalid_reference, "/child_slots/imports", "unbound child input"});
                return event(*owner, imports[reference.event]);
            }
        }
        const auto local = &frame == empty_root_ && !reference.imported
            ? library_.definitions.at(frame.definition)->events.at(reference.event) : reference.event;
        const auto [found, inserted] = endpoints_.try_emplace(std::tuple{ &frame, reference.imported, local }, endpoints_.size());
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
    const TemplateFrame * empty_root_;
    TemplateInterface result_;
    std::map<std::size_t, std::size_t> resources_;
    std::map<const TemplateFrame *, std::pair<const TemplateFrame *, std::size_t>> parents_;
    std::set<std::tuple<const TemplateFrame *, bool, std::size_t, std::optional<std::size_t>>> resolving_;
    std::map<std::tuple<const TemplateFrame *, bool, std::size_t>, std::size_t> endpoints_;
    std::vector<std::vector<std::size_t>> successors_;
};

TemplateInterface InterfaceConstruction::take(const TemplateFrame & frame) {
    const auto & body = *library_.definitions.at(frame.definition);
    std::vector<std::size_t> visible(result_.boundaries.size());
    std::iota(visible.begin(), visible.end(), 0);
    const auto checked = [](Result<Reachability> paths) {
        if (!paths) throw DiagnosticError({ErrorCode::cycle, "/causality", paths.error().detail});
        return std::move(*paths);
    };
    if (empty_root_ || !body.map_members) {
        result_.causality = checked(visible_reachability(successors_, visible));
        return std::move(result_);
    }

    const auto mapped = body.map_members->child_slots();
    std::vector<std::pair<const MemberEdge *, std::size_t>> root_edges;
    for (const auto & link : body.member_edges) {
        if (link.adjacent) continue;
        const auto & [from, to, kind] = link.edge;
        root_edges.emplace_back(&link, event(frame, from.child && mapped.contains(*from.child) ? to : from));
    }
    enum { first = 1, later = 2, either = first | later };
    struct Branch { SerialMemberLanes lanes; int positions = 0; };
    std::map<std::size_t, Branch> branches;
    int skipped = 0;
    bool exact_positions = true;
    const auto & map = body.map_members->document();
    const auto & index_slot = map.at("index_slot");
    for (const auto & branch : map.at("body")) {
        const auto & guard = branch.at("guard");
        if (guard == StructuredValue(0)) continue;
        int positions = either;
        if (guard == StructuredValue::array({"eq", index_slot, 0}) || guard == StructuredValue::array({"eq", 0, index_slot})
            || guard == StructuredValue::array({"le", index_slot, 0}) || guard == StructuredValue::array({"lt", index_slot, 1})) positions = first;
        else if (guard == StructuredValue::array({"le", 1, index_slot}) || guard == StructuredValue::array({"lt", 0, index_slot})) positions = later;
        else exact_positions &= !Expression::read(guard).variables().contains(index_slot.get<std::string>());
        const auto & value = branch.at("child_slot");
        if (value.is_null()) skipped |= positions;
        else {
            const auto slot = value.get<std::size_t>();
            auto [entry, fresh] = branches.try_emplace(slot);
            if (fresh) entry->second.lanes = library_.serial_member_lanes(frame.children.at(slot));
            entry->second.positions |= positions;
        }
    }

    struct Frontier {
        std::size_t slot;
        Reachability paths;
        std::optional<std::size_t> previous;
        bool legal;
    };
    const auto roots = successors_.size();
    const auto contract = [&](std::size_t slot) -> const TemplateInterface & { return body.children.at(slot).contract; };
    const auto append = [&](const Frontier * prior, std::size_t slot, bool last) {
        const auto offset = roots + (prior ? contract(prior->slot).boundaries.size() : 0);
        auto graph = prior ? std::vector<std::vector<std::size_t>>(offset) : successors_;
        if (prior) for (const auto & [from, to] : prior->paths) graph[from].push_back(to);
        graph.resize(offset + contract(slot).boundaries.size());
        for (const auto & [from, to] : contract(slot).causality) graph[offset + from].push_back(offset + to);
        for (const auto & [link, at] : root_edges) {
            const auto & [from, to, kind] = link->edge;
            const bool outgoing = from.child && mapped.contains(*from.child);
            if (kind == Relation::Order && (outgoing ? !last : prior != nullptr)) continue;
            if (const auto port = body.member_export(outgoing ? from : to, slot, kind)) {
                const auto member = offset + contract(slot).exports.at(*port);
                if (outgoing) graph[member].push_back(at);
                else graph[at].push_back(member);
            }
        }
        if (prior) for (const auto & link : body.member_edges) {
            if (!link.adjacent) continue;
            const auto & [from, to, kind] = link.edge;
            const auto tail = body.member_export(from, prior->slot, kind), head = body.member_export(to, slot, kind);
            if (tail && head) graph[roots + contract(prior->slot).exports.at(*tail)].push_back(offset + contract(slot).exports.at(*head));
        }
        if (last) return visible_reachability(graph, visible);
        std::vector<std::size_t> retained(roots);
        std::iota(retained.begin(), retained.end(), 0);
        for (std::size_t event_id = offset; event_id < graph.size(); ++event_id) retained.push_back(event_id);
        auto paths = visible_reachability(graph, retained);
        if (paths) for (auto & [from, to] : *paths) {
            if (from >= offset) from -= offset - roots;
            if (to >= offset) to -= offset - roots;
        }
        return paths;
    };

    std::optional<Reachability> expected;
    bool proven = true;
    const auto compare = [&](Reachability actual) {
        if (!expected) expected = std::move(actual);
        else if (*expected != actual) proven = false;
    };
    const auto feasible_paths = [&](Result<Reachability> paths, bool legal) -> std::optional<Reachability> {
        if (paths || legal) return checked(std::move(paths));
        proven = false;
        return std::nullopt;
    };
    if (!body.empty_members_no_effects || (skipped & first)) compare(checked(visible_reachability(successors_, visible)));
    std::vector<Frontier> frontiers;
    frontiers.reserve(2 * branches.size());
    // A skipped input at index zero lets the first emitted member use a later-position branch.
    for (const auto & [slot, branch] : branches) {
        if (!(branch.positions & (skipped & first ? either : first))) continue;
        if (auto full = feasible_paths(append(nullptr, slot, true), exact_positions)) compare(std::move(*full));
        if (auto next = feasible_paths(append(nullptr, slot, false), exact_positions))
            frontiers.push_back({slot, std::move(*next), {}, exact_positions});
    }

    // A middle position retains the root and its last member. Repeating the same frontier proves
    // every further extension from that slot, without enumerating member counts or merging paths.
    std::map<std::size_t, std::size_t> middle;
    for (std::size_t index = 0; index < frontiers.size(); ++index) {
        const auto & current = frontiers[index];
        const auto & preceding = branches.at(current.slot).lanes;
        for (const auto & [slot, branch] : branches) {
            if (!(branch.positions & later)) continue;
            const auto & lanes = branch.lanes;
            if (std::ranges::any_of(lanes, [&](const auto & lane) {
                const auto found = preceding.find(lane.first);
                return found != preceding.end() && !body.orders_members(current.slot, slot, found->second, lane.second);
            })) continue;
            bool legal = current.legal;
            for (auto earlier = current.previous; legal && earlier; earlier = frontiers[*earlier].previous) {
                legal = std::ranges::none_of(lanes, [&](const auto & lane) {
                    return !preceding.contains(lane.first) && branches.at(frontiers[*earlier].slot).lanes.contains(lane.first);
                });
            }
            if (auto full = feasible_paths(append(&current, slot, true), legal)) compare(std::move(*full));
            auto next = feasible_paths(append(&current, slot, false), legal);
            if (!next) continue;
            const auto [seen, inserted] = middle.try_emplace(slot, frontiers.size());
            if (inserted) frontiers.push_back({slot, std::move(*next), index, legal});
            else if (frontiers[seen->second].paths != *next) proven = false;
        }
    }
    if (!proven)
        throw DiagnosticError({ErrorCode::unproven_template, "/map_members/body", "member sequences disagree on root-visible causality"});
    result_.causality = expected ? std::move(*expected) : checked(visible_reachability(successors_, visible));
    return std::move(result_);
}

} // namespace

TemplateInterface TemplateLibrary::call_interface(const TemplateFrame & frame, bool empty_members) const {
    return InterfaceConstruction(*this, frame, empty_members).take(frame);
}

SerialMemberLanes TemplateLibrary::serial_member_lanes(const TemplateFrame & frame) const {
    return InterfaceConstruction(*this, frame, false).serial_lanes(frame);
}

} // namespace prologue
