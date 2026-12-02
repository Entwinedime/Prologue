#include "core/contracts/json.hpp"

#include "core/templates/production.hpp"
#include "core/templates/entries.hpp"
#include "core/templates/guard.hpp"

#include <algorithm>
#include <cstdint>
#include <map>
#include <optional>
#include <set>
#include <tuple>
#include <utility>
#include <vector>

namespace prologue {
namespace {

using ObservedIntervals = std::map<std::pair<std::size_t, std::size_t>, TemplateInterval>;

struct ScopeCompilation {
    std::vector<std::size_t> children;
    std::vector<std::size_t> events;
    std::vector<std::size_t> work;
    std::vector<std::size_t> edges;
    std::vector<std::size_t> imports;
    std::map<std::size_t, std::size_t> exports;
    TemplateFrame frame;
};

class LibraryCompilation {
public:
    LibraryCompilation(const CoarseGraph & source, TemplateLibrary & library, std::map<StructuredValue, std::size_t> & shared)
        : source_(source),
          library_(library),
          shared_(shared),
          scopes_(source.scopes().size()),
          child_positions_(source.scopes().size()),
          event_positions_(source.events().size()) {
        std::map<std::string, std::size_t> value_owners, storage_owners;
        const auto observe_owner = [&](auto & owners, const auto & identity, std::size_t scope) {
            const auto [found, inserted] = owners.try_emplace(identity, scope);
            if (!inserted) found->second = source.common_scope(found->second, scope);
        };
        for (std::size_t scope = 0; scope < source.scopes().size(); ++scope) {
            for (const auto & port : source.scopes()[scope].ports) {
                if (!port.tensor) continue;
                const auto & tensor = *port.tensor;
                const auto owner = tensor.writer ? source.common_scope(scope, *tensor.writer) : scope;
                observe_owner(value_owners, tensor.value, owner);
                observe_owner(storage_owners, tensor.storage, owner);
                auto [version, inserted] = versions_.try_emplace(tensor.storage, tensor.version);
                if (!inserted) version->second = std::min(version->second, tensor.version);
                if (port.use == PortUse::Data && !tensor.allocation) external_.insert(tensor.storage);
            }
        }
        for (std::size_t scope = 1; scope < source.scopes().size(); ++scope) {
            auto & siblings = scopes_[*source.scopes()[scope].info.parent].children;
            child_positions_[scope] = siblings.size();
            siblings.push_back(scope);
        }

        // Private identities belong to their smallest shared scope, so changing one subtree cannot renumber its siblings.
        std::vector<std::string> spaces(source.scopes().size(), "scope/");
        for (std::size_t scope = 1; scope < source.scopes().size(); ++scope)
            spaces[scope] = spaces[*source.scopes()[scope].info.parent] + std::to_string(child_positions_[scope]) + "/";
        for (const auto & storage : external_) storage_owners.at(storage) = 0;
        std::vector<std::size_t> value_counts(scopes_.size()), storage_counts(scopes_.size());
        for (const auto & scope : source.scopes()) {
            for (const auto & port : scope.ports) {
                if (!port.tensor) continue;
                const auto & tensor = *port.tensor;
                const auto value_owner = value_owners.at(tensor.value), storage_owner = storage_owners.at(tensor.storage);
                if (!values_.contains(tensor.value))
                    values_.emplace(tensor.value, spaces[value_owner] + "value/" + std::to_string(value_counts[value_owner]++));
                if (!storage_.contains(tensor.storage))
                    storage_.emplace(tensor.storage, spaces[storage_owner] + "storage/" + std::to_string(storage_counts[storage_owner]++));

                // A local storage name can span siblings. Its allocating call is independent of that shared namespace.
                if (tensor.allocation && *tensor.allocation != 0)
                    scopes_[*tensor.allocation].frame.allocations.insert(storage_.at(tensor.storage));
            }
        }
        for (std::size_t event = 0; event < source.events().size(); ++event) {
            auto & local = scopes_[source.events()[event].scope].events;
            event_positions_[event] = local.size();
            local.push_back(event);
        }
        for (std::size_t work = 0; work < source.work().size(); ++work) scopes_[source.work()[work].scope].work.push_back(work);

        // Derive interfaces before interning definitions; later callers cannot mutate a shared child's body.
        std::vector<std::set<std::size_t>> boundaries(source.events().size());
        const auto boundary = [&](std::size_t scope, std::size_t event) {
            boundaries[event].insert(scope);
            expose(scope, event);
        };
        for (std::size_t scope = 0; scope < source.scopes().size(); ++scope) {
            for (const auto & port : source.scopes()[scope].ports) {
                boundary(scope, port.event);
                if (port.wait) boundary(scope, port.wait->begin);
                if (port.rendezvous) boundary(scope, *port.rendezvous);
            }
            for (const auto & access : source.scopes()[scope].slot_accesses) {
                boundary(scope, access.start);
                boundary(scope, access.finish);
            }

            for (const auto & access : source.scopes()[scope].kv_accesses) {
                boundary(scope, access.start);
                boundary(scope, access.finish);
            }
        }
        for (const auto & piece : source.work()) {
            boundary(piece.scope, piece.start);
            boundary(piece.scope, piece.finish);
        }
        for (std::size_t index = 0; index < source.edges().size(); ++index) {
            const auto & edge = source.edges()[index];
            const auto owner = edge_owner(edge, boundaries);
            scopes_[owner].edges.push_back(index);
            expose(owner, edge.source);
            expose(owner, edge.target);
        }
        for (auto & scope : scopes_) {

            // Callers may encounter the same endpoints in different orders; the interface follows source boundary order.
            std::size_t position = 0;
            for (auto & [event, index] : scope.exports) index = position++;
        }
    }

    Result<TemplateEntry> compile(const EntrySpecification & entry, std::span<const std::size_t> original_events,
                          ObservedIntervals * evidence) {

        // Compile children first to derive their call interfaces before sharing the caller's structure.
        for (std::size_t scope = scopes_.size(); scope-- > 0;) {
            if (auto compiled = compile_scope(scope); !compiled) return std::unexpected(std::move(compiled.error()));
            if (!evidence) continue;
            const auto & compiled = scopes_[scope];
            for (std::size_t interval = 0; interval < compiled.work.size(); ++interval) {
                const auto & piece = source_.work()[compiled.work[interval]];
                const auto bounds = std::pair{original_events[piece.start], original_events[piece.finish]};
                if (!evidence->try_emplace(bounds, compiled.frame.definition, interval).second)
                    return invalid_value("compiled work repeats an observed interval");
            }
        }
        const auto uses_members = std::ranges::any_of(source_.scopes(), [](const auto & scope) {
            return scope.info.row_call || std::ranges::any_of(scope.ports, [](const auto & port) {
                return port.tensor && port.tensor->packing;
            });
        }) || std::ranges::any_of(source_.work(), [](const auto & piece) {
            return piece.copy && piece.copy->tensor.packing;
        });
        const auto & root = source_.scopes()[0].info;
        const auto work = uses_members ? StructuredValue(*root.work) : StructuredValue::object();
        const auto members = admitted_members(work);
        if (!members) return std::unexpected(members.error());
        auto point = ObservedArguments::capture(root.parameters, *members);
        if (!point) return std::unexpected(std::move(point.error()));
        const auto & frame = scopes_[0].frame;
        if (const auto & map = library_.definitions.at(frame.definition)->map_members) {
            auto & rows = point->member_inputs[map->input_name()];
            const auto input = map->input(*root.work);
            if (!input) return std::unexpected(input.error());
            for (const auto & member : *input) {
                Parameters features;
                for (const auto & [name, value] : member.members()) {
                    if (const auto * integer = std::get_if<std::int64_t>(&value.value)) features.emplace(name, *integer);
                    else if (const auto * flag = std::get_if<bool>(&value.value)) features.emplace(name, *flag);
                }
                rows.push_back(std::move(features));
            }
        }
        return TemplateEntry{entry.action, entry.condition, std::move(scopes_[0].frame), {*std::move(point)}};
    }

private:
    std::size_t edge_owner(const GraphEdge & edge, const std::vector<std::set<std::size_t>> & boundaries) const {
        const auto owner = source_.common_scope(source_.events()[edge.source].scope, source_.events()[edge.target].scope);
        std::optional<std::size_t> candidate;
        for (const auto & [external, internal] : { std::pair{ edge.source, edge.target }, std::pair{ edge.target, edge.source } }) {
            for (const auto scope : boundaries[external]) {
                if (scope == owner || !source_.contains(owner, scope)) continue;
                if (!source_.contains(scope, source_.events()[internal].scope) && !boundaries[internal].contains(scope)) continue;

                // Shared endpoints may live in the parent while the child declaring both owns their relation.
                if (!candidate || source_.contains(*candidate, scope)) candidate = scope;
                else if (!source_.contains(scope, *candidate)) return owner;
            }
        }
        return candidate.value_or(owner);
    }

    void expose(std::size_t caller, std::size_t event) {
        auto owner = source_.events()[event].scope;
        const auto common = source_.common_scope(caller, owner);
        while (owner != common) {
            auto & exports = scopes_[owner].exports;
            exports.try_emplace(event, exports.size());
            owner = *source_.scopes()[owner].info.parent;
        }
    }

    std::size_t resource(std::size_t source, TemplateDefinition & definition, TemplateFrame & frame) const {
        for (std::size_t index = 0; index < frame.resources.size(); ++index) {
            if (frame.resources[index] == source) return index;
        }
        const auto index = frame.resources.size();
        frame.resources.push_back(source);
        definition.resources.push_back(source_.resources()[source]);
        return index;
    }

    TemplateReference reference(std::size_t scope, std::size_t event, TemplateDefinition & definition, TemplateFrame & frame) {
        const auto owner = source_.events()[event].scope;
        if (owner == scope) return LocalEventRef{event_positions_[event]};
        if (source_.contains(scope, owner)) {
            auto child = owner;
            while (*source_.scopes()[child].info.parent != scope) child = *source_.scopes()[child].info.parent;
            return ChildExportRef{scopes_[child].exports.at(event), child_positions_[child]};
        }

        auto & imports = scopes_[scope].imports;
        for (std::size_t index = 0; index < imports.size(); ++index) {
            if (imports[index] == event) return ImportedSlotRef{index};
        }
        const auto index = imports.size();
        imports.push_back(event);
        definition.imports.push_back(resource(source_.events()[event].resource, definition, frame));
        return ImportedSlotRef{index};
    }

    TensorBinding tensor_binding(const TensorObservation & tensor) {
        std::optional<std::vector<std::size_t>> writer;
        if (tensor.writer) {
            writer.emplace();
            for (auto scope = *tensor.writer; scope != 0; scope = *source_.scopes()[scope].info.parent) writer->push_back(child_positions_[scope]);
            std::reverse(writer->begin(), writer->end());
        }
        return { values_.at(tensor.value),
                 storage_.at(tensor.storage),
                 tensor.version - versions_.at(tensor.storage),
                 external_.contains(tensor.storage),
                 std::move(writer),
                 external_.contains(tensor.storage) ? tensor.buffer : std::string{} };
    }

    Result<void> lower_member_calls(std::size_t scope, TemplateDefinition & body, TemplateFrame & frame, const StructuredValue & declaration) {
        body.empty_members_no_effects = true;
        const auto scope_path = "/scopes/" + std::to_string(scope);
        const JsonCursor map(declaration, scope_path + "/bindings/prebuilt_map");
        const auto input = map.read<std::string>("input");
        if (!input) return std::unexpected(input.error());
        const auto branch_field = map.read_or("branch_field", std::string{});
        if (!branch_field) return std::unexpected(branch_field.error());
        const auto flags = map.read_or("flags", StructuredValue::SortedObject{});
        if (!flags) return std::unexpected(flags.error());
        auto branches = StructuredValue::array();
        std::map<std::int64_t, std::size_t> variants;
        std::map<std::int64_t, std::size_t> representatives;
        std::vector<std::size_t> relocations(body.children.size());
        std::map<std::size_t, std::size_t> occurrences;
        std::vector<TemplateCall> calls;
        std::vector<TemplateFrame> bindings;
        const auto members = JsonCursor(*source_.scopes()[scope].info.work, scope_path + "/work").field(*input);
        if (!members) return std::unexpected(members.error());
        const auto member_rows = members->as<StructuredValue::Array>();
        if (!member_rows) return std::unexpected(member_rows.error());
        const auto path_for = [&](std::size_t index) {
            std::vector<std::size_t> path{index};
            for (auto owner = scope; owner != 0; owner = *source_.scopes()[owner].info.parent)
                path.push_back(child_positions_[owner]);
            std::ranges::reverse(path);
            return path;
        };
        const auto prototype_document = [&](const auto & visit, const TemplateFrame & binding,
                                            const std::vector<std::size_t> & path) -> StructuredValue {
            auto local = binding.pool_document();
            local["definition"] = wire_ordinal(binding.definition);
            if (binding.communication) local["communication"] = binding.communication->document();
            auto prefix = std::string("scope/");
            for (const auto component : path) prefix += std::to_string(component) + "/";
            const auto relative = [&](const std::string & name) {
                return name.starts_with(prefix) ? "member/" + name.substr(prefix.size()) : name;
            };
            if (!binding.allocations.empty()) {
                std::set<std::string> allocations;
                for (const auto & allocation : binding.allocations) allocations.insert(relative(allocation));
                local["allocations"] = allocations;
            }
            for (std::size_t index = 0; index < binding.tensors.size(); ++index) {
                const auto & tensor = binding.tensors[index];
                if (!tensor) continue;
                auto & value = local["tensors"].elements()[index];
                value["value"] = relative(tensor->value);
                value["storage"] = relative(tensor->storage);
                if (tensor->writer && tensor->writer->size() >= path.size() &&
                    std::ranges::equal(path, std::span(*tensor->writer).first(path.size()))) {
                    const auto writer = std::span(*tensor->writer).subspan(path.size());
                    value["writer"] = wire_ordinals(writer);
                }
            }
            auto children = StructuredValue::array();
            for (const auto & child : binding.children) children.push_back(visit(visit, child, path));
            local["children"] = std::move(children);
            return local;
        };
        for (std::size_t index = 0; index < body.children.size(); ++index) {
            auto & call = body.children[index];
            auto & child = frame.children[index];
            const auto & native = source_.scopes()[scopes_[scope].children[index]].info.bindings;
            const auto * member = native.find("prebuilt_member");
            if (!call.row && !member) {
                relocations[index] = calls.size();
                calls.push_back(std::move(call));
                bindings.push_back(std::move(child));
                continue;
            }
            const auto position = call.row ? Result<std::size_t>(call.row->member)
                : JsonCursor(*member, "/scopes/" + std::to_string(scopes_[scope].children[index]) + "/bindings/prebuilt_member").read<std::size_t>();
            if (!position) return std::unexpected(position.error());
            occurrences.emplace(index, *position);
            const auto sample = members->element(*position);
            if (!sample) return std::unexpected(sample.error());
            const auto branch = branch_field->empty() ? Result<std::int64_t>(0) : sample->read<std::int64_t>(*branch_field);
            if (!branch) return std::unexpected(branch.error());
            const auto tag = *branch;
            if (call.row) {
                auto row = std::make_shared<RowCall>(*call.row);
                row->member = 0;
                call.row = std::move(row);
            }
            const auto [variant, inserted] = variants.try_emplace(tag, calls.size());
            relocations[index] = variant->second;
            if (inserted) {
                representatives.emplace(tag, index);
                calls.push_back(std::move(call));
                bindings.push_back(std::move(child));
            } else {
                const auto & prototype = bindings.at(variant->second);
                const auto & first = calls.at(variant->second);
                const auto arguments = [](const auto & values) {
                    auto result = StructuredValue::object();
                    for (const auto & [name, expression] : values) result[name] = expression.document();
                    return result;
                };
                if (arguments(first.arguments) != arguments(call.arguments) ||
                    bool(first.row) != bool(call.row) || (first.row && first.row->document() != call.row->document()) ||
                    prototype_document(prototype_document, prototype, path_for(representatives.at(tag))) !=
                    prototype_document(prototype_document, child, path_for(index)))
                    return std::unexpected(Diagnostic{ErrorCode::unproven_template, "/map_members/body", "member branch has inconsistent observed structure"});
            }
        }
        const auto relocate = [&](TemplateReference & reference) {
            if (auto * child = std::get_if<ChildExportRef>(&reference)) child->child = relocations.at(child->child);
        };
        for (auto & child : calls)
            for (auto & endpoint : child.imports) relocate(endpoint);
        for (auto & endpoint : body.exports) relocate(endpoint);
        for (auto & piece : body.work) {
            relocate(piece.start);
            relocate(piece.finish);
        }
        for (auto & access : body.slot_accesses) {
            relocate(access.start);
            relocate(access.finish);
        }
        for (auto & access : body.kv_accesses) {
            relocate(access.start);
            relocate(access.finish);
        }
        for (auto & port : body.ports) {
            relocate(port.event);
            if (port.wait) relocate(port.wait->begin);
            if (port.rendezvous) relocate(*port.rendezvous);
        }
        std::vector<std::size_t> path;
        for (auto child = scope; child != 0; child = *source_.scopes()[child].info.parent)
            path.push_back(child_positions_[child]);
        std::ranges::reverse(path);
        const auto rewrite_writers = [&](const auto & rewrite, TemplateFrame & binding, bool parent) -> void {
            for (auto & tensor : binding.tensors) {
                if (!tensor || !tensor->writer) continue;
                auto & writer = *tensor->writer;
                if (writer.size() <= path.size() || !std::ranges::equal(path, std::span(writer).first(path.size()))) continue;
                auto & local = writer[path.size()];
                if (parent && occurrences.contains(local)) writer.resize(path.size());
                else local = relocations.at(local);
            }
            for (auto & child : binding.children) rewrite(rewrite, child, false);
        };
        rewrite_writers(rewrite_writers, frame, true);
        for (auto & binding : bindings) rewrite_writers(rewrite_writers, binding, false);
        std::vector<TemplateEdge> ordinary;
        std::set<std::tuple<TemplateReference, TemplateReference, Relation>> seen;
        for (auto edge : body.edges) {
            const auto * source = std::get_if<ChildExportRef>(&edge.source);
            const auto * target = std::get_if<ChildExportRef>(&edge.target);
            const auto from = source ? occurrences.find(source->child) : occurrences.end();
            const auto to = target ? occurrences.find(target->child) : occurrences.end();
            relocate(edge.source);
            relocate(edge.target);
            if (from == occurrences.end() && to == occurrences.end()) {
                ordinary.push_back(edge);
                continue;
            }
            const bool adjacent = from != occurrences.end() && to != occurrences.end();
            if (adjacent && to->second != from->second + 1)
                return std::unexpected(Diagnostic{ErrorCode::unproven_template, "/map_members/body", "nonlocal relation between observed members"});
            if (seen.emplace(edge.source, edge.target, edge.kind).second)
                body.member_edges.push_back({edge, adjacent});
        }
        body.edges = std::move(ordinary);
        body.children = std::move(calls);
        frame.children = std::move(bindings);
        auto results = StructuredValue{{"tokens", "int64"}, {"active", "bool"}};
        for (const auto & [name, flag] : *flags) results[name] = "bool";
        const auto member_results = [&](std::int64_t tag, bool active) {
            auto values = StructuredValue{{"tokens", "member.new_tokens"}, {"active", active ? 1 : 0}};
            for (const auto & [name, flag] : *flags) values[name] = active && flag == StructuredValue(tag) ? 1 : 0;
            return values;
        };
        for (const auto & [tag, slot] : variants) {
            const auto guard = branch_field->empty() ? StructuredValue(1) : StructuredValue::array({"eq", "member." + *branch_field, tag});
            branches.push_back({{"child_slot", wire_ordinal(slot)}, {"guard", guard}, {"results", member_results(tag, true)}});
        }
        if (branches.empty())
            branches.push_back({{"child_slot", nullptr}, {"guard", 0}, {"results", member_results(0, false)}});
        auto compiled = MapMembers::read({{"input", *input}, {"member_slot", "member"}, {"index_slot", "index"}, {"body", std::move(branches)},
            {"results", std::move(results)},
            {"reductions", {{"count", {{"op", "count"}, {"result", "tokens"}}}, {"sum", {{"op", "sum"}, {"result", "tokens"}}},
                            {"min", {{"op", "min"}, {"result", "tokens"}}}, {"max", {{"op", "max"}, {"result", "tokens"}}},
                            {"all", {{"op", "all"}, {"result", "active"}}}, {"any", {{"op", "any"}, {"result", "active"}}}}}});
        if (!compiled) return std::unexpected(compiled.error());
        body.map_members = *std::move(compiled);
        return {};
    }

    Result<void> compile_scope(std::size_t scope) {
        auto & compiled = scopes_[scope];
        const auto & observed = source_.scopes()[scope];
        TemplateDefinition definition;
        definition.role = observed.info.role;
        definition.implementation = observed.info.implementation;

        // The adapter declares call inputs; observation context in work never adds template parameters.
        for (const auto & [name, value] : observed.info.parameters) definition.parameters.insert(name);
        for (const auto & [name, value] : observed.info.constants) definition.fixed.insert(name);

        auto & frame = compiled.frame;

        // Import identities follow named boundaries, not whichever implementation edge happens to mention them first.
        for (const auto & port : observed.ports) {
            reference(scope, port.event, definition, frame);
            if (port.wait) reference(scope, port.wait->begin, definition, frame);
            if (port.rendezvous) reference(scope, *port.rendezvous, definition, frame);
        }

        std::set<StructuredValue> predicates;
        const auto nonnegative = [&](const Expression & extent) {
            if (!extent.parameterized()) return;
            const auto rule = StructuredValue::array({"le", 0, extent.document()});
            if (!require_linear_guard(rule)) return;
            predicates.insert(rule);
        };
        const auto packing_extents = [&](const TensorRule & tensor) {
            if (tensor.packing) {
                nonnegative(tensor.packing->member_count);
                nonnegative(tensor.packing->row_extent);
            }
        };
        for (const auto & predicate : observed.info.guards) {
            const auto valid = predicate.evaluate_checked(observed.info.parameters);
            if (!valid) return std::unexpected(valid.error());
            if (!*valid) return invalid_value("native guard contradicts source at " + observed.info.site);
            frame.guard.branches.push_back(predicate);
        }
        frame.site = observed.info.site;
        frame.communication = observed.communication;

        // A template retains the binding site; observed row counts belong to a concrete invocation.
        if (frame.communication) frame.communication->peer_rows.reset();
        const auto scope_path = "/scopes/" + std::to_string(scope);
        const JsonCursor bindings(observed.info.bindings, scope_path + "/bindings");
        frame.bindings = StructuredValue::object();
        if (observed.info.bindings.is_object()) {
            for (const auto & [name, value] : observed.info.bindings.members())
                if (name != "rebinding" && name != "state_input" && name != "prebuilt_map" && name != "prebuilt_member")
                    frame.bindings.members().emplace(name, value);
        }
        if (const auto * certificate = observed.info.bindings.find("rebinding")) {
            auto parsed = RebindingCertificate::read(*certificate);
            if (!parsed) return std::unexpected(std::move(parsed.error()));
            frame.rebinding = *std::move(parsed);
        }
        if (observed.info.bindings.contains("state_input")) {
            auto name = bindings.read<std::string>("state_input");
            if (!name) return std::unexpected(name.error());
            frame.state_input = *std::move(name);
        }
        frame.constants = observed.info.constants;
        frame.state_slots = observed.info.state_slots;
        for (auto & slot : frame.state_slots) slot.owner_scope = 0;
        if (const auto * epochs = source_.environment()->find("pool_generations")) {
            const JsonCursor generations(*epochs, "/environment/pool_generations");
            for (const auto & slot : frame.state_slots) {
                const auto generation = generations.read<std::int64_t>(slot.state_domain);
                if (!generation) return std::unexpected(generation.error());
                frame.pool_generations.try_emplace(slot.state_domain, *generation);
            }
        }
        for (const auto & access : observed.slot_accesses) {
            const auto requests = JsonCursor(*observed.info.work, scope_path + "/work").read<std::vector<std::string>>(access.value.members);
            if (!requests) return std::unexpected(requests.error());
            if (*requests != access.value.requests)
                return invalid_value("slot member binding differs from observation at " + frame.site);
            frame.state.slots.push_back(access.value.pool);
            definition.slot_accesses.push_back({ access.value.field,
                                                 access.value.access,
                                                 access.value.members,
                                                 reference(scope, access.start, definition, frame),
                                                 reference(scope, access.finish, definition, frame),
                                                 access.value.publication });
        }
        for (const auto & access : observed.kv_accesses) {
            if (!access.value.rule) return invalid_value("KV access has no declared member range rule at " + frame.site);
            const auto regions = access.value.rule->evaluate(*observed.info.work);
            if (!regions) return std::unexpected(regions.error());
            if (*regions != access.value.regions)
                return invalid_value("declared KV range differs from observation at " + frame.site);

            definition.kv_accesses.push_back({ access.value.access,
                                               *access.value.rule,
                                               reference(scope, access.start, definition, frame),
                                               reference(scope, access.finish, definition, frame) });
            frame.state.kv.push_back({ access.value.pool, access.value.layer, access.value.slice });
        }
        for (const auto event : compiled.events) definition.events.push_back(resource(source_.events()[event].resource, definition, frame));
        definition.exports.resize(compiled.exports.size());
        for (const auto & [event, position] : compiled.exports) definition.exports[position] = reference(scope, event, definition, frame);
        for (const auto work : compiled.work) {
            const auto & piece = source_.work()[work];
            if (piece.copy) {
                for (const auto & dimension : piece.copy->tensor.shape) nonnegative(dimension);
                packing_extents(piece.copy->tensor);
            }
            definition.work.push_back({ resource(piece.resource, definition, frame),
                                        piece.kind,
                                        reference(scope, piece.start, definition, frame),
                                        reference(scope, piece.finish, definition, frame), piece.copy, FixedRepeat{piece.repeat_count} });
        }
        for (const auto edge : compiled.edges) {
            const auto & link = source_.edges()[edge];
            definition.edges.push_back({ reference(scope, link.source, definition, frame), reference(scope, link.target, definition, frame), link.kind });
        }

        for (const auto & port : observed.ports) {
            if (port.use == PortUse::Signal && scope != 0) return invalid_value("cross-action signals must be exposed on the action boundary");
            TemplatePort boundary{ port.name, port.direction, port.use, port.relation, reference(scope, port.event, definition, frame), std::nullopt };
            if (port.wait)
                boundary.wait =
                    StreamWait<TemplateReference>{ resource(port.wait->resource, definition, frame), reference(scope, port.wait->begin, definition, frame) };
            std::optional<TensorBinding> binding;
            if (port.tensor) {
                const auto & tensor = *port.tensor;
                if (!tensor.shape_rule) return invalid_value("template boundary requires a declared shape rule at " + frame.site + ":" + port.name);
                boundary.tensor = TensorRule{ tensor.dtype, *tensor.shape_rule };
                if (tensor.packing) boundary.tensor->packing = tensor.packing->rule;
                packing_extents(*boundary.tensor);
                for (std::size_t axis = 0; axis < tensor.shape.size(); ++axis) {
                    const auto & dimension = (*tensor.shape_rule)[axis];
                    nonnegative(dimension);
                    const auto extent = dimension.evaluate_checked(observed.info.parameters);
                    if (!extent) return std::unexpected(extent.error());
                    if (*extent != tensor.shape[axis])
                        return invalid_value("declared boundary shape differs from observation at " + frame.site + ":" + port.name);

                    // Empty dimensions can omit work and child calls; resizing cannot invent the missing structure.
                    const auto axes = dimension.variables();
                    const bool member_extent = observed.info.bindings.contains("prebuilt_map") &&
                                               (axes.contains("members") || axes.contains("input_tokens"));
                    if (dimension.parameterized() && !member_extent)
                        predicates.insert(StructuredValue::array({tensor.shape[axis] == 0 ? "eq" : "lt", 0, dimension.document()}));
                }
                binding = tensor_binding(tensor);
            }
            if (port.rendezvous) boundary.rendezvous = reference(scope, *port.rendezvous, definition, frame);
            definition.ports.push_back(std::move(boundary));
            frame.tensors.push_back(std::move(binding));
        }

        auto guard = StructuredValue::array({"and", 1});
        for (const auto & predicate : predicates) guard.push_back(predicate);
        auto compiled_guard = Expression::parse(guard);
        if (!compiled_guard) return std::unexpected(std::move(compiled_guard.error()));
        frame.guard.extents = *std::move(compiled_guard);

        for (const auto child : compiled.children) {
            auto & result = scopes_[child];
            const auto & info = source_.scopes()[child].info;
            const auto & child_definition = *library_.definitions[result.frame.definition];
            auto interface = library_.call_interface(result.frame);
            if (!interface) return std::unexpected(std::move(interface.error()));
            TemplateCall call{*std::move(interface), info.arguments, {}, info.row_call};
            const auto members = admitted_members(*observed.info.work);
            if (!members) return std::unexpected(members.error());
            auto bound = call.bind(observed.info.parameters, *members);
            if (!bound) return std::unexpected(std::move(bound.error()));
            auto parameters = result.frame.bind(child_definition, std::move(bound->parameters));
            if (!parameters) return std::unexpected(std::move(parameters.error()));
            if (*parameters != info.parameters)
                return invalid_value("declared call arguments differ from observation at " + info.site);
            for (const auto imported : result.imports) call.imports.push_back(reference(scope, imported, definition, frame));
            definition.children.push_back(std::move(call));
            frame.children.push_back(std::move(result.frame));
        }
        if (const auto * map = observed.info.bindings.find("prebuilt_map")) {
            if (auto lowered = lower_member_calls(scope, definition, frame, *map); !lowered) return lowered;
        }

        // Equality uses the normalized structure only; source sites, resources and tensor identities stay in the frame.
        const auto key = definition.document();
        const auto [found, inserted] = shared_.try_emplace(key, library_.definitions.size());
        frame.definition = found->second;
        if (inserted) {
            auto frozen = TemplateDefinition::freeze(std::move(definition));
            if (!frozen) return std::unexpected(std::move(frozen.error()));
            library_.definitions.push_back(*std::move(frozen));
        }
        return {};
    }

    const CoarseGraph & source_;
    TemplateLibrary & library_;
    std::map<StructuredValue, std::size_t> & shared_;
    std::vector<ScopeCompilation> scopes_;
    std::vector<std::size_t> child_positions_;
    std::vector<std::size_t> event_positions_;
    std::map<std::string, std::int64_t> versions_;
    std::set<std::string> external_;
    std::map<std::string, std::string> values_;
    std::map<std::string, std::string> storage_;
};

} // namespace

Result<TemplateLibrary> TemplateCompiler::extract(const CoarseGraph & source, std::span<const EntrySpecification> entries, StructuredValue domain,
                                          std::vector<TemplateInterval> * origins) {
    TemplateLibrary library;
    library.domain = std::move(domain);
    library.resources = source.resources();
    std::map<StructuredValue, std::size_t> shared;
    std::map<std::tuple<std::string, StructuredValue, StructuredValue>, std::size_t> shared_entries;
    ObservedIntervals evidence;
    std::vector<std::size_t> action_roots;
    for (const auto & entry : entries) action_roots.push_back(entry.scope);
    const EntryExtraction extraction(source, action_roots);
    for (const auto & specification : entries) {
        std::vector<std::size_t> original_events;
        const auto cut = extraction.extract(specification.scope, origins ? &original_events : nullptr);
        if (!cut) return std::unexpected(cut.error());
        auto entry = LibraryCompilation(*cut, library, shared).compile(specification, original_events, origins ? &evidence : nullptr);
        if (!entry) return std::unexpected(std::move(entry.error()));
        auto key = std::tuple{entry->action, entry->condition, entry->frame.document()};
        const auto [found, inserted] = shared_entries.try_emplace(std::move(key), library.entries.size());
        if (inserted) library.entries.push_back(*std::move(entry));
        else library.entries[found->second].observations.merge(entry->observations);
    }

    // Definitions may be shared across calls. Consumers index costs by the original graph's work order.
    if (origins) {
        origins->clear();
        origins->reserve(source.work().size());
        for (const auto & work : source.work()) {
            auto binding = evidence.extract({work.start, work.finish});
            if (binding.empty()) return invalid_value("observed work has no unique template interval");
            origins->push_back(binding.mapped());
        }
        if (!evidence.empty()) return invalid_value("template contains work outside the observed intervals");
    }
    return library;
}

} // namespace prologue
