#include "core/contracts/json.hpp"

#include "core/templates/library.hpp"

#include <algorithm>
#include <array>
#include <deque>
#include <map>
#include <numeric>
#include <set>

#include "core/graph/reachability.hpp"
#include "core/graph/serial_lane.hpp"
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
            if (port.event == event && port.use == PortUse::Control)
                names.emplace(port.name, direction_name(port.direction));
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
    const auto * child = std::get_if<ChildExportRef>(&reference);
    if (!child) return std::nullopt;
    if (child->child == slot) return child->event;
    if (relation != Relation::Order) return std::nullopt;
    return children.at(child->child).contract.compatible_export(child->event, children.at(slot).contract);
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
        : library_(library), empty_root_(empty_members ? &frame : nullptr) {}

    Result<void> initialize(const TemplateFrame & frame) {
        index_bindings(frame);
        if (frame.definition >= library_.definitions.size()) return invalid_value("undefined template definition");
        const bool empty_members = empty_root_ != nullptr;
        const auto & definition = *library_.definitions[frame.definition];
        result_ = { definition.role, definition.implementation, definition.parameters, definition.fixed, {}, {}, {}, {}, {}, {} };
        for (std::size_t imported = 0; imported < definition.imports.size(); ++imported) {
            const auto at = boundary(frame, ImportedSlotRef{imported});
            if (!at) return std::unexpected(at.error());
            result_.imports.push_back(*at);
        }
        for (const auto & exported : definition.exports) {
            const auto at = boundary(frame, exported);
            if (!at) return std::unexpected(at.error());
            result_.exports.push_back(*at);
        }
        for (const auto & port : definition.ports) {
            const auto at = boundary(frame, port.event);
            if (!at) return std::unexpected(at.error());
            InterfacePort contract{port.name, port.direction, port.use, port.relation, *at, port.tensor};
            if (port.rendezvous) {
                const auto ready = boundary(frame, *port.rendezvous);
                if (!ready) return std::unexpected(ready.error());
                contract.rendezvous = *ready;
            }
            if (port.wait) {
                const auto begin = boundary(frame, port.wait->begin);
                if (!begin) return std::unexpected(begin.error());
                if (port.wait->resource >= frame.resources.size() || frame.resources[port.wait->resource] >= library_.resources.size())
                    return invalid_value("unbound stream wait resource");
                contract.wait = StreamWait<std::size_t>{resource(frame.resources[port.wait->resource]), *begin};
            }
            result_.ports.push_back(std::move(contract));
        }

        if (!empty_members) {
            for (const auto & work : definition.work)
                if (auto joined = connect(frame, work.start, work.finish); !joined) return joined;
            for (const auto & edge : definition.edges)
                if (auto joined = connect(frame, edge.source, edge.target); !joined) return joined;
        }
        const auto mapped = definition.map_members ? definition.map_members->declared_child_slots() : std::set<std::size_t>{};
        for (std::size_t child = 0; child < definition.children.size(); ++child) {
            if (mapped.contains(child)) continue;
            const auto & call = definition.children[child];
            if (child >= frame.children.size() || frame.children[child].definition >= library_.definitions.size())
                return invalid_value("undefined child template frame", "/child_slots");
            const auto & bound = frame.children[child];
            const auto & child_body = *library_.definitions[bound.definition];
            std::map<std::size_t, std::size_t> visible;
            const auto add = [&](Result<std::size_t> boundary_id, Result<std::size_t> event_id) -> Result<void> {
                if (!boundary_id) return std::unexpected(std::move(boundary_id.error()));
                if (!event_id) return std::unexpected(std::move(event_id.error()));
                if (*boundary_id >= call.contract.boundaries.size())
                    return std::unexpected(Diagnostic{ErrorCode::invalid_reference, "/child_slots/causality", "undeclared child boundary"});
                const auto [row, inserted] = visible.emplace(*boundary_id, *event_id);
                if (!inserted && row->second != *event_id)
                    return std::unexpected(Diagnostic{ErrorCode::invalid_reference, "/child_slots/causality", "incompatible child co-anchor"});
                return {};
            };
            if (call.imports.size() != call.contract.imports.size() || child_body.exports.size() != call.contract.exports.size()
                || child_body.ports.size() != call.contract.ports.size())
                return std::unexpected(Diagnostic{ErrorCode::invalid_reference, "/child_slots", "incomplete child boundary mapping"});
            for (std::size_t imported = 0; imported < call.imports.size(); ++imported)
                if (auto added = add(call.contract.imports[imported], event(frame, call.imports[imported])); !added) return added;
            for (std::size_t exported = 0; exported < call.contract.exports.size(); ++exported)
                if (auto added = add(call.contract.exports[exported], event(frame, ChildExportRef{exported, child})); !added) return added;
            for (std::size_t index = 0; index < child_body.ports.size(); ++index) {
                const auto & port = child_body.ports[index];
                const auto & declared = call.contract.ports[index];
                if (auto added = add(declared.event, event(bound, port.event)); !added) return added;
                if (port.wait) {
                    if (!declared.wait) return invalid_value("undeclared child wait boundary", "/child_slots/ports");
                    if (auto added = add(declared.wait->begin, event(bound, port.wait->begin)); !added) return added;
                }
                if (port.rendezvous) {
                    if (!declared.rendezvous) return invalid_value("undeclared child completion boundary", "/child_slots/ports");
                    if (auto added = add(*declared.rendezvous, event(bound, *port.rendezvous)); !added) return added;
                }
            }

            // A parent composes the child's boundary guarantees without inspecting its internal work or edges.
            for (const auto & [source, target] : call.contract.causality) {
                const auto from = visible.find(source), to = visible.find(target);
                if (from == visible.end() || to == visible.end())
                    return std::unexpected(Diagnostic{ErrorCode::invalid_reference, "/child_slots/causality", "unbound child causal endpoint"});
                successors_[from->second].push_back(to->second);
            }
        }
        return {};
    }

    Result<TemplateInterface> take(const TemplateFrame & frame);

    Result<SerialMemberLanes> serial_lanes(const TemplateFrame & root) {
        struct Scanner {
            InterfaceConstruction & owner;
            std::map<std::size_t, std::size_t> placements;
            std::vector<EventAdjacency::Edge> work_links;
            std::vector<EventAdjacency::Edge> order_links;
            std::vector<EventAdjacency::Edge> dependencies;
            Result<void> scan(const TemplateFrame & frame) {
                const auto & body = *owner.library_.definitions[frame.definition];
                for (std::size_t index = 0; index < body.events.size(); ++index) {
                    const auto at = owner.event(frame, LocalEventRef{index});
                    if (!at) return std::unexpected(at.error());
                    placements.emplace(*at, frame.resources[body.events[index]]);
                }
                for (const auto & work : body.work) {
                    const auto link = [&]() -> Result<EventAdjacency::Edge> {
                        auto decoded_start = owner.event(frame, work.start);
                        if (!decoded_start) return std::unexpected(std::move(decoded_start.error()));
                        auto decoded_finish = owner.event(frame, work.finish);
                        if (!decoded_finish) return std::unexpected(std::move(decoded_finish.error()));
                        return EventAdjacency::Edge{*std::move(decoded_start), *std::move(decoded_finish)};
                    }();
                    if (!link) return std::unexpected(link.error());
                    work_links.push_back(*link);
                    dependencies.push_back(*link);
                }
                for (const auto & edge : body.edges) {
                    const auto link = [&]() -> Result<EventAdjacency::Edge> {
                        auto decoded_source = owner.event(frame, edge.source);
                        if (!decoded_source) return std::unexpected(std::move(decoded_source.error()));
                        auto decoded_target = owner.event(frame, edge.target);
                        if (!decoded_target) return std::unexpected(std::move(decoded_target.error()));
                        return EventAdjacency::Edge{*std::move(decoded_source), *std::move(decoded_target)};
                    }();
                    if (!link) return std::unexpected(link.error());
                    if (edge.kind == Relation::Order) order_links.push_back(*link);
                    dependencies.push_back(*link);
                }
                for (const auto & child : frame.children)
                    if (auto scanned = scan(child); !scanned) return scanned;
                return {};
            }
        };
        Scanner scanner{*this, {}, {}, {}, {}};
        if (auto scanned = scanner.scan(root); !scanned) return std::unexpected(std::move(scanned.error()));
        auto & [owner, placements, work_links, order_links, dependencies] = scanner;
        static_cast<void>(owner);

        const auto events = successors_.size();
        std::vector<std::size_t> placement(events, library_.resources.size());
        for (const auto & [id, lane] : placements) placement[id] = lane;
        std::vector<std::optional<std::size_t>> work_finish(events);
        for (const auto & [start, finish] : work_links) {
            if (placement[start] >= library_.resources.size() || !library_.resources[placement[start]].serial) continue;
            if (placement[start] != placement[finish])
                return std::unexpected(Diagnostic{ErrorCode::invalid_value, "", "work interval changes resource between entry and completion"});
            if (work_finish[start])
                return std::unexpected(Diagnostic{ErrorCode::invalid_value, "", "coarse work is charged twice at one entry boundary"});
            work_finish[start] = finish;
            order_links.emplace_back(start, finish);
        }
        const EventAdjacency adjacency(events, std::move(dependencies));
        const EventAdjacency links(events, std::move(order_links));
        const auto order = dependency_order(adjacency);
        if (order.size() != events)
            return std::unexpected(Diagnostic{ErrorCode::cycle, "/causality", "member has a dependency cycle"});
        const auto qualified = qualify_serial_lane(links, order, placement, library_.resources, work_finish);
        if (!qualified) return std::unexpected(qualified.error());

        SerialMemberLanes result;
        for (std::size_t lane = 0; lane < qualified->size(); ++lane)
            if ((*qualified)[lane].head) result.try_emplace(lane);
        const auto & exports = library_.definitions.at(root.definition)->exports;
        for (std::size_t index = 0; index < exports.size(); ++index) {
            const auto at = event(root, exports[index]);
            if (!at) return std::unexpected(at.error());
            const auto placed = placements.find(*at);
            if (placed == placements.end()) return invalid_value("export has no serial lane placement");
            const auto lane = placed->second;
            auto ends = result.find(lane);
            if (ends == result.end()) continue;
            if ((*qualified)[lane].head == *at) ends->second.head.insert(index);
            if ((*qualified)[lane].tail == *at) ends->second.tail.insert(index);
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

    Result<std::size_t> boundary(const TemplateFrame & frame, const TemplateReference & reference) {
        const auto & definition = *library_.definitions.at(frame.definition);
        if (const auto * export_ref = std::get_if<ChildExportRef>(&reference)) {
            if (export_ref->child >= frame.children.size()) return invalid_value("unknown child export");
            const auto & child = frame.children[export_ref->child];
            if (child.definition >= library_.definitions.size()) return invalid_value("unknown child definition");
            const auto & exports = library_.definitions[child.definition]->exports;
            if (export_ref->event >= exports.size()) return invalid_value("unknown child export");
            return boundary(child, exports[export_ref->event]);
        }

        // Boundary aliases and named port meanings survive internal event renumbering or different child bodies.
        const auto identity = event(frame, reference);
        if (!identity) return identity;
        if (*identity == result_.boundaries.size()) {
            const auto * imported = std::get_if<ImportedSlotRef>(&reference);
            const auto slot = imported ? definition.imports.at(imported->slot) : definition.events.at(std::get<LocalEventRef>(reference).event);
            if (slot >= frame.resources.size() || frame.resources[slot] >= library_.resources.size())
                return invalid_value("unknown template boundary resource");
            result_.boundaries.push_back(resource(frame.resources[slot]));
        }
        return identity;
    }

    Result<std::size_t> event(const TemplateFrame & frame, const TemplateReference & reference) {
        const auto key = std::pair{&frame, reference};
        if (!resolving_.insert(key).second)
            return std::unexpected(Diagnostic{ErrorCode::cycle, "/child_slots/causality", "cyclic child endpoint bindings"});
        const auto result = resolve(frame, reference);
        resolving_.erase(key);
        return result;
    }

    Result<std::size_t> resolve(const TemplateFrame & frame, const TemplateReference & reference) {
        const auto endpoint = [&](bool imported, std::size_t local) {
            const auto [found, inserted] = endpoints_.try_emplace(std::tuple{&frame, imported, local}, endpoints_.size());
            if (inserted) successors_.emplace_back();
            return found->second;
        };
        return std::visit(Overloaded{
            [&](LocalEventRef local) -> Result<std::size_t> {
                if (local.event >= library_.definitions[frame.definition]->events.size()) return invalid_value("unknown local event");
                const auto ordinal = &frame == empty_root_
                    ? library_.definitions.at(frame.definition)->events.at(local.event) : local.event;
                return endpoint(false, ordinal);
            },
            [&](ImportedSlotRef imported) -> Result<std::size_t> {
                if (imported.slot >= library_.definitions[frame.definition]->imports.size()) return invalid_value("unknown import slot");
                const auto parent = parents_.find(&frame);
                if (parent == parents_.end()) return endpoint(true, imported.slot);
                const auto & [owner, child] = parent->second;
                const auto & definition = *library_.definitions.at(owner->definition);
                const auto & imports = definition.children.at(child).imports;
                if (imported.slot >= imports.size())
                    return std::unexpected(Diagnostic{ErrorCode::invalid_reference, "/child_slots/imports", "unbound child input"});
                return event(*owner, imports[imported.slot]);
            },
            [&](ChildExportRef ref) -> Result<std::size_t> {
                if (ref.child >= frame.children.size()) return invalid_value("unknown child slot");
                const auto & child = frame.children[ref.child];
                if (child.definition >= library_.definitions.size()) return invalid_value("unknown child definition");
                const auto & exports = library_.definitions[child.definition]->exports;
                if (ref.event >= exports.size()) return invalid_value("unknown child export");
                return event(child, exports[ref.event]);
            },
        }, reference);
    }

    Result<void> connect(const TemplateFrame & frame, const TemplateReference & from, const TemplateReference & to) {
        auto source = event(frame, from);
        if (!source) return std::unexpected(std::move(source.error()));
        auto target = event(frame, to);
        if (!target) return std::unexpected(std::move(target.error()));
        successors_[*source].push_back(*target);
        return {};
    }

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
    std::set<std::pair<const TemplateFrame *, TemplateReference>> resolving_;
    std::map<std::tuple<const TemplateFrame *, bool, std::size_t>, std::size_t> endpoints_;
    std::vector<std::vector<std::size_t>> successors_;
};

Result<TemplateInterface> InterfaceConstruction::take(const TemplateFrame & frame) {
    const auto & body = *library_.definitions.at(frame.definition);
    std::vector<std::size_t> visible(result_.boundaries.size());
    std::iota(visible.begin(), visible.end(), 0);
    const auto checked = [](Result<Reachability> paths) {
        return std::move(paths).transform_error([](Diagnostic error) {
            return Diagnostic{ErrorCode::cycle, "/causality", error.detail()};
        });
    };
    if (empty_root_ || !body.map_members) {
        auto paths = checked(visible_reachability(successors_, visible));
        if (!paths) return std::unexpected(std::move(paths.error()));
        result_.causality = *std::move(paths);
        return std::move(result_);
    }

    const auto mapped = body.map_members->declared_child_slots();
    std::vector<std::pair<const MemberEdge *, std::size_t>> root_edges;
    for (const auto & link : body.member_edges) {
        if (link.adjacent) continue;
        const auto & [from, to, kind] = link.edge;
        const auto * child = std::get_if<ChildExportRef>(&from);
        const auto at = event(frame, child && mapped.contains(child->child) ? to : from);
        if (!at) return std::unexpected(at.error());
        root_edges.emplace_back(&link, *at);
    }
    constexpr std::array position_bits{PositionMask::first, PositionMask::second, PositionMask::tail};
    struct Branch { SerialMemberLanes lanes; std::array<bool, 3> positions{}; };
    std::map<std::size_t, Branch> branches;
    std::array<bool, 3> skipped{};
    for (const auto & position : body.map_members->positions()) {
        if (position.mask == PositionMask::none) continue;
        auto * allowed = &skipped;
        if (position.child_slot) {
            auto [entry, fresh] = branches.try_emplace(*position.child_slot);
            if (*position.child_slot >= frame.children.size()) return invalid_value("unbound member child slot");
            if (fresh) {
                auto lanes = library_.serial_member_lanes(frame.children[*position.child_slot]);
                if (!lanes) return std::unexpected(std::move(lanes.error()));
                entry->second.lanes = *std::move(lanes);
            }
            allowed = &entry->second.positions;
        }
        for (std::size_t phase = 0; phase < position_bits.size(); ++phase)
            (*allowed)[phase] |= includes(position.mask, position_bits[phase]);
    }
    const auto last_phase = position_bits.size() - 1;
    const auto last_reachable = [&](std::size_t phase) {
        while (phase < last_phase && skipped[phase]) ++phase;
        return phase;
    };

    struct Frontier {
        std::size_t slot;
        std::size_t phase;
        Reachability paths;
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
            const auto * child = std::get_if<ChildExportRef>(&from);
            const bool outgoing = child && mapped.contains(child->child);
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
    const auto concrete_cycle = [&] {
        constexpr std::size_t limit = 64;
        std::size_t evaluated = 0;
        const auto replay = [&](const StructuredValue & work, const Parameters & parameters) {
            if (evaluated == limit) return false;
            ++evaluated;
            const auto expansion = library_.witness_members(frame, parameters, work);
            if (!expansion) return false;
            if (expansion->children.empty()) return !visible_reachability(successors_, visible);
            std::optional<Frontier> prior;
            for (std::size_t i = 0; i < expansion->children.size(); ++i) {
                const auto & member = expansion->children[i];
                const auto paths = append(prior ? &*prior : nullptr, member.child_slot, i + 1 == expansion->children.size());
                if (!paths) return true;
                prior = Frontier{member.child_slot, member.index, *paths};
            }
            return false;
        };
        const auto & input_name = body.map_members->input_name();
        for (const auto & entry : library_.entries) {
            if (&entry.frame != &frame) continue;
            for (const auto & observed : entry.observations) {
                if (evaluated >= limit / 2) break;
                const auto work = observed.work();
                const auto rows = body.map_members->input(work);
                if (!rows) continue;
                for (std::size_t length = 1; length <= std::min(rows->size(), std::size_t{3}); ++length) {
                    auto prefix = work;
                    prefix[input_name] = StructuredValue::Array(rows->begin(), rows->begin() + static_cast<std::ptrdiff_t>(length));
                    if (replay(prefix, observed.parameters)) return true;
                }
            }
        }

        auto fields = body.map_members->witness_fields();
        fields["context_tokens"].insert({0, 1, 2});
        fields["new_tokens"].insert({0, 1, 2});
        std::vector<StructuredValue> rows{{{"context_tokens", 0}, {"new_tokens", 0}}};
        for (const auto & [field, values] : fields) {
            for (auto & row : rows) row[field] = 0;
            auto variants = rows;
            for (const auto value : values) {
                if (value == 0) continue;
                for (auto row : rows) {
                    if (variants.size() >= limit / 3) break;
                    row[field] = value;
                    variants.push_back(std::move(row));
                }
            }
            rows = std::move(variants);
        }
        Parameters zero, one;
        for (const auto & name : body.parameters) {
            if (body.fixed.contains(name)) continue;
            zero.emplace(name, 0);
            one.emplace(name, 1);
        }
        const auto try_rows = [&](const std::array<std::size_t, 3> & pattern) {
            auto members = StructuredValue::array();
            for (std::size_t i = 0; i < pattern.size() && evaluated < limit; ++i) {
                auto row = rows[pattern[i]];
                row["id"] = "witness/" + std::to_string(i);
                members.push_back(std::move(row));
                const StructuredValue work{{input_name, members}};
                if (replay(work, zero) || (!one.empty() && replay(work, one))) return true;
            }
            return false;
        };
        for (std::size_t variant = 0; variant < rows.size() && evaluated < limit; ++variant) {
            if (try_rows({variant, variant, variant})) return true;
            if (variant != 0 && (try_rows({0, variant, variant}) || try_rows({variant, 0, 0}))) return true;
        }
        return false;
    };

    bool checked_witness = false;
    const auto feasible_paths = [&](Result<Reachability> paths) -> Result<std::optional<Reachability>> {
        if (paths) return std::optional(*std::move(paths));
        if (!checked_witness) {
            checked_witness = true;
            if (concrete_cycle())
                return std::unexpected(Diagnostic{ErrorCode::cycle, "/causality", paths.error().detail()});
        }
        proven = false;
        return std::nullopt;
    };
    if (!body.empty_members_no_effects) {
        auto paths = checked(visible_reachability(successors_, visible));
        if (!paths) return std::unexpected(std::move(paths.error()));
        compare(*std::move(paths));
    } else if (skipped.front()) {
        auto paths = feasible_paths(visible_reachability(successors_, visible));
        if (!paths) return std::unexpected(std::move(paths.error()));
        if (*paths) compare(**std::move(paths));
    }
    std::deque<Frontier> frontiers;
    // Leading skips advance the input position without emitting a member.
    for (const auto & [slot, branch] : branches) {
        for (std::size_t phase = 0; phase <= last_reachable(0); ++phase) {
            if (!branch.positions[phase]) continue;
            auto full = feasible_paths(append(nullptr, slot, true));
            if (!full) return std::unexpected(std::move(full.error()));
            if (*full) compare(**std::move(full));
            auto next = feasible_paths(append(nullptr, slot, false));
            if (!next) return std::unexpected(std::move(next.error()));
            if (*next) frontiers.push_back({slot, phase, **std::move(next)});
        }
    }

    if (frontiers.empty() && !branches.empty() && !skipped.front()) proven = false;

    // Each phase retains the root and its last member. Retain the two prefix positions before
    // saturating at the tail so a missing branch at index one cannot lead to a later emission.
    std::map<std::pair<std::size_t, std::size_t>, std::size_t> middle;
    for (std::size_t index = 0; index < frontiers.size(); ++index) {
        const auto & current = frontiers[index];
        const auto & preceding = branches.at(current.slot).lanes;
        const auto first_phase = std::min(current.phase + 1, last_phase);
        for (const auto & [slot, branch] : branches) {
            const auto & lanes = branch.lanes;
            if (std::ranges::any_of(lanes, [&](const auto & lane) {
                const auto found = preceding.find(lane.first);
                return found != preceding.end() && !body.orders_members(current.slot, slot, found->second, lane.second);
            })) continue;
            for (std::size_t phase = first_phase; phase <= last_reachable(first_phase); ++phase) {
                if (!branch.positions[phase]) continue;
                auto full = feasible_paths(append(&current, slot, true));
                if (!full) return std::unexpected(std::move(full.error()));
                if (*full) compare(**std::move(full));
                auto next = feasible_paths(append(&current, slot, false));
                if (!next) return std::unexpected(std::move(next.error()));
                if (!*next) continue;
                const auto [seen, inserted] = middle.try_emplace(std::pair{slot, phase}, frontiers.size());
                if (inserted) frontiers.push_back({slot, phase, **std::move(next)});
                else if (frontiers[seen->second].paths != **next) proven = false;
            }
        }
    }
    if (!proven)
        return std::unexpected(Diagnostic{ErrorCode::unproven_template, "/map_members/body", "member sequences disagree on root-visible causality"});
    if (!expected && body.empty_members_no_effects) return library_.call_interface(frame, true);
    if (!expected) {
        auto paths = checked(visible_reachability(successors_, visible));
        if (!paths) return std::unexpected(std::move(paths.error()));
        expected = *std::move(paths);
    }
    result_.causality = *std::move(expected);
    return std::move(result_);
}

} // namespace

Result<TemplateInterface> TemplateLibrary::call_interface(const TemplateFrame & frame, bool empty_members) const {
    InterfaceConstruction construction(*this, frame, empty_members);
    if (auto initialized = construction.initialize(frame); !initialized) return std::unexpected(std::move(initialized.error()));
    return construction.take(frame);
}

Result<SerialMemberLanes> TemplateLibrary::serial_member_lanes(const TemplateFrame & frame) const {
    InterfaceConstruction construction(*this, frame, false);
    if (auto initialized = construction.initialize(frame); !initialized) return std::unexpected(std::move(initialized.error()));
    return construction.serial_lanes(frame);
}

} // namespace prologue
