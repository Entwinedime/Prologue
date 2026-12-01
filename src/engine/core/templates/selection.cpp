#include "core/contracts/json.hpp"
#include "core/contracts/checked_duration.hpp"

#include "core/templates/selection.hpp"
#include "core/templates/guard.hpp"

#include <algorithm>
#include <map>
#include <optional>
#include <set>
#include <span>
#include <stdexcept>
#include <string>
#include <utility>
#include <vector>

namespace prologue {

class TemplateSelection::FamilyIndex {
    using Callers = std::map<std::optional<std::size_t>, std::size_t>;
    using Body = std::pair<std::size_t, StructuredValue>;

public:
    explicit FamilyIndex(TemplateSelection & index) : index_(index), library_(index.library_) {}

    void build() {
        for (const auto & implementation : library_.implementations) implementations_[implementation.contract].push_back(&implementation);
        for (const auto & entry : library_.entries) {
            index_.roots_[{ entry.action, entry.condition }].insert(add(entry, entry.frame));
        }
        for (const auto & [site, callers] : sites_) {
            if (callers.size() > 1) share_observed_bodies(callers);
        }
    }

private:
    std::size_t add(const TemplateEntry & entry, const TemplateFrame & frame, const std::string & space = "scope/", std::optional<std::size_t> caller = {},
                    std::vector<std::size_t> position = {}) {
        for (std::size_t child = 0; child < frame.children.size(); ++child) {
            position.push_back(child);
            add(entry, frame.children[child], space + std::to_string(child) + "/", frame.definition, position);
            position.pop_back();
        }
        auto local = frame.local_document();
        local.members().erase("definition");
        local.members().erase("guard");
        if (frame.state_input) local["state"] = frame.state.contract();
        if (frame.communication && frame.bindings.contains("required_peers")) local["communication"].members().erase("required");
        local["interface"] = library_.call_interface(frame).document();
        std::set<StructuredValue> shared;
        std::map<std::string, Expression> arguments;
        for (const auto & parameter : library_.definitions[frame.definition]->parameters) arguments.emplace(parameter, Expression::read(parameter));
        for (const auto & [name, value] : frame.constants) arguments.insert_or_assign(name, Expression::read(value));
        foreign_bindings(frame, space, space, arguments, {}, shared);
        local["shared_bindings"] = std::move(shared);
        if (caller) {
            const auto & call = library_.definitions[*caller]->children[position.back()];
            if (!call.arguments.empty()) local["arguments"] = StructuredValue::object();
            for (const auto & [name, expression] : call.arguments) local["arguments"][name] = StructuredValue(expression.document());
            if (call.row) local["row_call"] = call.row->document();
        }

        auto & callers = sites_[{ entry.action, entry.condition, space, std::move(local) }];
        const auto [found, inserted] = callers.try_emplace(caller, index_.families_.size());
        if (inserted) index_.families_.emplace_back();
        auto & family = index_.families_[found->second];
        family.push_back({&frame, frame.definition, &frame.guard});

        const auto contract = library_.local_contract(frame, position);
        if (const auto available = implementations_.find(contract); available != implementations_.end()) {
            for (const auto * implementation : available->second) {

                // Rebind only the observed body and its guard; the recipient retains all caller and rank identities.
                auto replacement = frame;
                replacement.definition = implementation->definition;
                replacement.guard = implementation->guard;
                if (library_.local_contract(replacement, position) != contract)
                    throw std::invalid_argument("local implementation changes the recipient contract");
                family.push_back({&frame, implementation->definition, &implementation->guard});
            }
        }
        index_.membership_.emplace(&frame, found->second);
        return found->second;

    }

    const StructuredValue & child_contracts(std::size_t definition) {
        auto [found, inserted] = binding_contracts_.try_emplace(definition);
        if (inserted) {
            auto body = library_.definitions[definition]->document();

            // Child imports bind to the selected body's own events. Child arguments, interfaces and state effects must agree.
            for (auto & call : body["children"]) call.members().erase("imports");
            found->second = StructuredValue::array({std::move(body["children"]), std::move(body["resources"]),
                                                     std::move(body["kv_accesses"]), std::move(body["slot_accesses"])});
        }
        return found->second;
    }

    void share_observed_bodies(const Callers & callers) {
        using Recipient = std::pair<std::size_t, const TemplateFrame *>;
        std::map<Body, std::vector<Recipient>> witnesses;
        for (const auto & [caller, family] : callers) {
            for (const auto & candidate : index_.families_[family]) {
                const auto * frame = candidate.bindings;
                if (candidate.guard == &frame->guard)
                    witnesses[{frame->definition, frame->guard.document()}].emplace_back(family, frame);
            }
        }
        if (witnesses.size() < 2 || std::ranges::none_of(witnesses, [](const auto & witness) {
                const auto & observed = witness.second;
                return observed.front().first != observed.back().first;
            })) return;

        // A source observation links two callers through a common body. Transfer only changes observed with identical descendants.
        std::map<std::pair<std::size_t, StructuredValue>, std::map<Body, const TemplateFrame *>> variations;
        for (const auto & [body, recipients] : witnesses) {
            for (const auto & [family, frame] : recipients) {
                auto binding = StructuredValue::array({child_contracts(frame->definition)});
                for (const auto & child : frame->children) binding.push_back(child.document());
                variations[{family, std::move(binding)}].emplace(body, frame);
            }
        }
        for (const auto & [source, alternatives] : variations) {
            if (alternatives.size() < 2) continue;
            for (const auto & [shared, original] : alternatives) {
                for (const auto & [family, recipient] : witnesses.at(shared)) {
                    if (family == source.first) continue;
                    for (const auto & [body, variant] : alternatives) {
                        if (body != shared) index_.families_[family].push_back({recipient, variant->definition, &variant->guard});
                    }
                }
            }
        }
    }

    void foreign_bindings(const TemplateFrame & frame, std::string_view owner, const std::string & position,
                          const std::map<std::string, Expression> & arguments, const std::vector<StructuredValue> & rows,
                          std::set<StructuredValue> & shared) const {
        const auto & definition = *library_.definitions[frame.definition];
        for (const auto & storage : frame.allocations) {
            if (!storage.starts_with(owner)) shared.insert({{"position", position}, {"allocates", storage}});
        }
        for (std::size_t port = 0; port < frame.tensors.size(); ++port) {
            const auto & tensor = frame.tensors[port];
            if (!tensor || (tensor->value.starts_with(owner) && tensor->storage.starts_with(owner))) continue;
            const auto & boundary = definition.ports[port];
            auto meaning = boundary.operand(arguments);
            if (!rows.empty()) meaning["row_path"] = rows;

            // A replacement cannot change another scope's aliases, versions, writers or data access contract.
            auto binding = tensor->document();
            binding["position"] = position;
            binding["port"] = std::move(meaning);
            shared.insert(std::move(binding));
        }
        for (std::size_t child = 0; child < frame.children.size(); ++child) {
            std::map<std::string, Expression> parameters;
            for (const auto & [name, value] : frame.children[child].constants) parameters.emplace(name, Expression::read(value));
            const auto & call = definition.children[child];
            for (const auto & [name, expression] : call.arguments)
                parameters.emplace(name, call.row ? expression : expression.substitute(arguments));
            auto path = rows;
            if (call.row) path.push_back(call.row->document());
            foreign_bindings(frame.children[child], owner, position + std::to_string(child) + "/", parameters, path, shared);
        }
    }

    TemplateSelection & index_;
    const TemplateLibrary & library_;
    std::map<StructuredValue, std::vector<const LocalImplementation *>> implementations_;
    std::map<std::tuple<std::string, StructuredValue, std::string, StructuredValue>, Callers> sites_;
    std::map<std::size_t, StructuredValue> binding_contracts_;
};

TemplateSelection::TemplateSelection(const TemplateLibrary & library) : library_(library) {
    FamilyIndex(*this).build();
}



const TemplateSelection & TemplateSelections::get(std::size_t source) {
    return indexes_.try_emplace(source, libraries_.at(source)).first->second;
}

namespace {

void resolve_tensor(StructuredValue & document, const TensorRule & tensor, const Parameters & parameters) {
    auto shape = tensor.evaluate(parameters).shape;
    document["shape"] = shape;
    if (!tensor.packing) return;
    auto & packing = document.at("packing");
    for (const auto & [name, expression] : {std::pair{"member_count", &tensor.packing->member_count},
                                            std::pair{"row_extent", &tensor.packing->row_extent}}) {
        const auto extent = expression->evaluate(parameters);
        if (extent < 0) throw std::invalid_argument("tensor packing produces a negative extent");
        packing[name] = extent;
    }
    const auto count = packing.at("member_count").get<std::int64_t>(), extent = packing.at("row_extent").get<std::int64_t>();
    if (shape.empty() || (shape.front() != 0 && (extent == 0 || shape.front() / extent > count
        || (shape.front() / extent == count && shape.front() % extent != 0))))
        throw std::invalid_argument("tensor packing cannot fill the output extent");
}

void require_copy_geometry(const TemplateDefinition & body, const Parameters & parameters) {
    for (const auto & work : body.work)
        if (work.copy) work.copy->bytes(parameters);
}

StructuredValue resolved_body(const TemplateDefinition & body, const Parameters & parameters,
                              std::span<const StructuredValue> members) {
    auto document = body.document();
    for (std::size_t index = 0; index < body.work.size(); ++index) {
        const auto & work = body.work[index];
        auto & piece = document.at("work").at(index);
        if (work.repeat) {
            const auto repeat = require_repeat(work.repeat->evaluate(parameters));
            piece.members().erase("repeat");
            if (repeat != 1) piece["repeat_count"] = repeat;
        }
        if (work.copy) {
            resolve_tensor(piece.at("copy").at("tensor"), work.copy->tensor, parameters);
        }
    }
    for (std::size_t index = 0; index < body.ports.size(); ++index) {
        if (const auto & tensor = body.ports[index].tensor)
            resolve_tensor(document.at("ports").at(index).at("tensor"), *tensor, parameters);
    }
    if (!body.map_members) {
        for (std::size_t index = 0; index < body.children.size(); ++index)
            document.at("children").at(index)["arguments"] = body.children[index].bind(parameters, members).parameters;
    }
    return document;
}

void require_witness(const TemplateLibrary & library, const TemplateFrame & frame, const Parameters & parameters,
                     std::span<const StructuredValue> members) {
    const auto & body = *library.definitions.at(frame.definition);
    const auto bound = body.bind(parameters, frame.constants);
    if (!bound || !frame.guard.evaluate(*bound)) throw std::invalid_argument("guard does not admit the overlap witness");
    for (std::size_t index = 0; index < frame.children.size(); ++index) {
        const auto call = body.children[index].bind(*bound, members);
        require_witness(library, frame.children[index], call.parameters, call.members);
    }
    require_copy_geometry(body, *bound);
    resolved_body(body, *bound, members);
}

bool same_realization(const TemplateLibrary & library, const TemplateFrame & left, const TemplateFrame & right,
                      const Parameters & parameters, std::span<const StructuredValue> members) {
    const auto & body = *library.definitions.at(left.definition);
    const auto & peer = *library.definitions.at(right.definition);
    auto left_bound = body.bind(parameters, left.constants);
    auto right_bound = peer.bind(parameters, right.constants);
    if (!left_bound || !right_bound) return false;
    if (!left.guard.evaluate(*left_bound) || !right.guard.evaluate(*right_bound)) return false;
    if (left.children.size() != right.children.size()) return false;
    auto first = left.local_document(), second = right.local_document();
    first.members().erase("guard");
    second.members().erase("guard");
    first.members().erase("definition");
    second.members().erase("definition");
    first.members().erase("rebinding");
    second.members().erase("rebinding");
    first.members().erase("constants");
    second.members().erase("constants");
    if (first != second) return false;
    if (left.definition != right.definition || *left_bound != *right_bound) {
        auto lhs = resolved_body(body, *left_bound, members), rhs = resolved_body(peer, *right_bound, members);
        for (auto * side : {&lhs, &rhs}) {
            side->members().erase("parameters");
            side->members().erase("fixed");
        }
        if (lhs != rhs) return false;
    }
    const auto mapped = body.map_members ? body.map_members->child_slots() : std::set<std::size_t>{};
    for (std::size_t index = 0; index < left.children.size(); ++index) {
        const auto & child = left.children[index];
        const auto & other = right.children[index];
        if (mapped.contains(index)) {
            if (child.document() != other.document()) return false;
            continue;
        }
        auto bound = body.children[index].bind(*left_bound, members);
        const auto peer_bound = peer.children[index].bind(*right_bound, members);
        if (bound.parameters != peer_bound.parameters || !same_realization(library, child, other, bound.parameters, bound.members)) return false;
    }
    return true;
}

enum class Rejection { Parameters, Guard, State };

struct QualifiedCaller {
    std::size_t definition;
    const TemplateFrame * frame;
    Parameters parameters;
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

    void merge(RejectedCall other) {
        if (path == other.path) {
            if (competing || other.competing) competing = true;
            else if (cause != other.cause) {
                if (other.cause > cause) *this = std::move(other);
            }
            else competing = frame->site != other.frame->site || body->implementation != other.body->implementation || arguments != other.arguments
                          || (caller && other.caller && caller->contract != other.caller->contract);
            return;
        }
        const auto common = std::ranges::mismatch(path, other.path);
        if (common.in1 == path.end()) {
            if (!competing) *this = std::move(other);
            return;
        }
        if (common.in2 == other.path.end()) {
            if (other.competing) *this = std::move(other);
            return;
        }

        // Different children of qualified callers need different evidence.
        path.erase(common.in1, path.end());
        competing = true;
    }

    StructuredValue document() const {
        if (competing) return {{"path", path}, {"cause", "competing_calls"}};
        auto cut = detail;
        cut["path"] = path;
        cut["site"] = frame->site;
        cut["role"] = body->role;
        cut["implementation"] = body->implementation;
        cut["parameters"] = arguments;
        cut["cause"] = cause == Rejection::Guard ? "guard" : cause == Rejection::State ? "state" : "parameters";
        if (caller) cut["interface"] = caller->contract.document();
        return cut;
    }
};

struct FrameChoice {
    std::optional<TemplateFrame> frame;
    std::optional<std::string> ambiguity;
    std::optional<RejectedCall> rejection;
    std::optional<Diagnostic> overflow{};

    void merge(FrameChoice candidate, std::string_view site, const TemplateLibrary & library,
               const Parameters & parameters, std::span<const StructuredValue> members) {
        if (!overflow) overflow = std::move(candidate.overflow);
        if (candidate.rejection) {
            if (rejection) rejection->merge(std::move(*candidate.rejection));
            else rejection = std::move(candidate.rejection);
        }
        if (candidate.ambiguity) {
            frame.reset();
            ambiguity = std::move(candidate.ambiguity);
        }
        else if (candidate.frame) {
            if (frame && same_realization(library, *frame, *candidate.frame, parameters, members)) {
                const auto current = library.frame_address(*frame);
                const auto incoming = library.frame_address(*candidate.frame);
                if (incoming < current) frame = std::move(candidate.frame);
                return;
            }
            if (frame || ambiguity) {
                frame.reset();
                if (!ambiguity) ambiguity = std::string(site);
            }
            else frame = std::move(candidate.frame);
        }
    }
};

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

std::string binding_address(const TemplateLibrary & library, const TemplateFrame * frame) {
    for (std::size_t entry = 0; entry < library.entries.size(); ++entry) {
        auto address = "/entries/" + std::to_string(entry) + "/frame";
        if (locate(library.entries[entry].frame, frame, address)) return address;
    }
    throw std::logic_error("selected binding has no source call");
}

} // namespace

class TemplateSelection::FrameSelection {
public:
    FrameSelection(const TemplateSelection & index, const std::map<std::string, StateBindings> & state_inputs,
                   const StructuredValue & work)
        : index_(index), state_inputs_(state_inputs), work_(work) {}

    FrameChoice resolve(std::span<const Candidate> candidates, const Parameters & arguments, std::span<const StructuredValue> members,
                        const TemplateCall * caller = nullptr) {
        FrameChoice result;
        const auto & first = *candidates.front().bindings;
        const auto & declaration = *index_.library_.definitions[first.definition];
        auto input = declaration.bind(arguments, first.constants);
        if (!input) {
            result.rejection = RejectedCall{path_, &first, &declaration, caller, Rejection::Parameters, arguments, std::move(input.error())};
            return result;
        }
        const auto & parameters = *input;

        const Candidate * rejected = nullptr;
        std::vector<std::pair<std::vector<std::size_t>, const Candidate *>> implementations;
        for (const auto & candidate : candidates) {
            if (candidate.guard->evaluate(parameters) == 0) {
                if (!rejected) rejected = &candidate;
                continue;
            }
            const auto & bindings = *candidate.bindings;
            const auto & body = *index_.library_.definitions[candidate.definition];
            if (!bindings.accepts_state(state_inputs_)) {
                result.rejection = RejectedCall{path_, &bindings, &body, caller,
                                                Rejection::State, parameters, {{"state_input", *bindings.state_input}}};
                continue;
            }
            std::vector<std::size_t> children;
            for (const auto & child : bindings.children) children.push_back(index_.membership_.at(&child));
            implementations.emplace_back(std::move(children), &candidate);
        }

        if (implementations.empty() && !result.rejection && rejected) {
            result.rejection = RejectedCall{path_, rejected->bindings, index_.library_.definitions[rejected->definition].get(), caller,
                                            Rejection::Guard, parameters, {{"guard", rejected->guard->document()}}};
        }
        for (const auto & [child_families, candidate] : implementations) {
            const auto identity = candidate->definition;
            const auto & source = *candidate->bindings;
            const auto & body = *index_.library_.definitions[identity];

            // Keep this observed caller body; only compatible child implementations are independently selected.
            FrameChoice chosen{
                TemplateFrame{ identity,
                              *candidate->guard,
                              source.site,
                              source.bindings,
                              source.constants,
                              source.resources,
                              source.tensors,
                              {},
                              source.state,
                              source.state_slots,
                              source.state_input,
                              source.communication,
                              source.allocations,
                              source.pool_generations,
                              source.rebinding },
                {},
                {}
            };
            const auto mapped = body.map_members ? body.map_members->child_slots() : std::set<std::size_t>{};
            for (std::size_t child = 0; child < body.children.size(); ++child) {
                const auto & call = body.children[child];
                if (mapped.contains(child)) {
                    chosen.frame->children.push_back(source.children.at(child));
                    continue;
                }

                if (call.row && call.row->member >= members.size()) {
                    chosen = {};
                    chosen.rejection = RejectedCall{path_, &source, &body, caller, Rejection::Parameters, parameters,
                                                    {{"row_call", call.row->document()}, {"admitted", members.size()}}};
                    break;
                }
                const auto bound = call.bind(parameters, members);
                path_.push_back(child);
                auto selected = resolve(index_.families_[child_families[child]], bound.parameters, bound.members, &call);
                path_.pop_back();
                if (!selected.frame && !selected.ambiguity) {
                    chosen = std::move(selected);
                    if (chosen.rejection) chosen.rejection->callers.push_back({identity, &source, parameters});
                    break;
                }
                if (selected.ambiguity) chosen.ambiguity = std::move(selected.ambiguity);
                else chosen.frame->children.push_back(std::move(*selected.frame));
            }
            if (chosen.frame) {
                try {
                    if (body.map_members) index_.library_.expand_members(source, work_);
                    if (!body.empty_members_no_effects || !body.map_members->input(work_).empty())
                        require_copy_geometry(body, parameters);
                } catch (const DiagnosticError & error) {
                    const auto & diagnosis = error.diagnostic();
                    if (diagnosis.code == ErrorCode::overflow && diagnosis.pointer == "/copy/operand_bytes")
                        result.overflow = diagnosis;
                    else if (body.map_members && diagnosis.code == ErrorCode::invalid_reference)
                        result.rejection = RejectedCall{path_, &source, &body, caller, Rejection::Guard, parameters,
                                                        {{"map_input", body.map_members->input_name()}}};
                    else throw;
                    continue;
                }
            }
            if (chosen.ambiguity) chosen.frame.reset();
            result.merge(std::move(chosen), source.site, index_.library_, parameters, members);
        }
        return result;
    }

private:
    const TemplateSelection & index_;
    const std::map<std::string, StateBindings> & state_inputs_;
    const StructuredValue & work_;
    std::vector<std::size_t> path_;
};

MemberExpansion TemplateLibrary::expand_members(const TemplateFrame & root, const StructuredValue & work) const {
    const auto & body = *definitions.at(root.definition);
    auto result = body.map_members.value().expand(work);
    const auto & members = body.map_members->input(work);
    const auto reject = [](std::string_view reason) {
        throw DiagnosticError({ErrorCode::invalid_reference, "/work/map_members", std::string(reason)});
    };
    const auto validate = [&](const auto & visit, const TemplateFrame & frame, const Parameters & arguments,
                              std::span<const StructuredValue> input) -> void {
        const auto & definition = *definitions.at(frame.definition);
        const auto parameters = definition.bind(arguments, frame.constants);
        if (!parameters || !frame.guard.evaluate(*parameters)) reject("mapped member does not satisfy its child guard or arguments");
        for (std::size_t index = 0; index < frame.children.size(); ++index) {
            const auto & child = definition.children[index];
            if (child.row && child.row->member >= input.size()) reject("mapped child has no admitted row");
            const auto bound = child.bind(*parameters, input);
            visit(visit, frame.children[index], bound.parameters, bound.members);
        }
        require_copy_geometry(definition, *parameters);
    };
    std::map<std::size_t, SerialMemberLanes> layouts;
    std::map<std::size_t, std::size_t> prior;
    for (std::size_t position = 0; position < result.children.size(); ++position) {
        const auto [index, slot] = result.children[position];
        const auto input = std::span(members).subspan(index, 1);
        const auto features = member_parameters(input.front());
        Parameters arguments;
        for (const auto & [name, expression] : body.children[slot].arguments) arguments.emplace(name, expression.evaluate(features));
        validate(validate, root.children[slot], arguments, input);
        const auto [layout, fresh] = layouts.try_emplace(slot);
        if (fresh) layout->second = serial_member_lanes(root.children[slot]);
        for (const auto & [resource, ends] : layout->second) {
            const auto [previous, inserted] = prior.try_emplace(resource, position);
            if (inserted) continue;
            const auto last_slot = result.children[previous->second].child_slot;
            const bool adjacent = previous->second + 1 == position;
            previous->second = position;
            if (!adjacent || !body.orders_members(last_slot, slot, layouts.at(last_slot).at(resource), ends))
                reject("mapped members require an observed tail-to-head order on their shared serial resource");
        }
    }
    return result;
}

TemplateGap::TemplateGap(StructuredValue details)
    : std::invalid_argument("template selection failed: " + wire_json(details).value()), details_(std::move(details)) {}

TemplateEntry TemplateSelection::select(std::string_view action, const StructuredValue & condition, const Parameters & parameters,
                                       const std::map<std::string, StateBindings> & state_inputs, const StructuredValue & work) const {
    auto result = select_result(action, condition, parameters, state_inputs, work);
    if (auto * entry = std::get_if<TemplateEntry>(&result)) return std::move(*entry);
    throw std::get<TemplateGap>(std::move(result));
}

SelectionResult TemplateSelection::select_result(std::string_view action, const StructuredValue & condition,
                                                const Parameters & parameters,
                                                const std::map<std::string, StateBindings> & state_inputs,
                                                const StructuredValue & work) const {
    const auto roots = roots_.find({ std::string(action), condition });
    const auto members = admitted_members(work);
    FrameChoice chosen;
    if (roots != roots_.end()) {
        FrameSelection selection(*this, state_inputs, work);
        for (const auto family : roots->second)
            chosen.merge(selection.resolve(families_[family], parameters, members), action, library_, parameters, members);
    }
    if (chosen.ambiguity)
        throw DiagnosticError({ErrorCode::ambiguous_template, "/selection", "different templates apply at " + *chosen.ambiguity});
    if (!chosen.frame) {
        if (chosen.overflow) throw DiagnosticError(std::move(*chosen.overflow));
        const auto status = roots == roots_.end() ? "no_declared_candidates" : "unmatched_conditions";
        StructuredValue details{
            { "status", status }, { "action", action }, { "condition", condition }, { "parameters", parameters }, { "domain", library_.domain }
        };

        // Preserve the inputs that identify the native cut, including its continuation through resource work.
        for (const auto key : { "members", "prebuilt_members", "context", "callers", "continuation", "preparation" }) {
            if (work.contains(key)) details[key] = work.at(key);
        }
        if (!state_inputs.empty()) details["state_inputs"] = StructuredValue::object();
        for (const auto & [name, state] : state_inputs) details["state_inputs"][name] = state.document();
        if (chosen.rejection) {
            const auto & rejection = *chosen.rejection;
            auto & cut = details["cut"] = rejection.document();
            if (!rejection.competing) {
                cut["binding"] = binding_address(library_, rejection.frame);
                auto & callers = cut["callers"] = StructuredValue::array();
                for (auto i = rejection.callers.rbegin(); i != rejection.callers.rend(); ++i)
                    callers.push_back({{"definition", i->definition}, {"parameters", i->parameters}, {"binding", binding_address(library_, i->frame)}});
            }
        }
        return TemplateGap(std::move(details));
    }

    // A composed target is not an observed whole call; source observations remain on the stored candidates.
    return TemplateEntry{ std::string(action), condition, std::move(*chosen.frame), {} };
}

StructuredValue TemplateSelection::query(const StructuredValue & demand) const {
    if (demand.at("domain") != library_.domain) throw std::invalid_argument("query belongs to a different template domain");
    const auto action = demand.at("action").get<std::string>();
    const auto & condition = demand.at("condition");
    const auto parameters = read_parameters(demand.at("parameters"));
    std::map<std::string, StateBindings> states;
    if (demand.contains("state_inputs")) {
        for (const auto & [name, state] : demand.at("state_inputs").members()) states.emplace(name, StateBindings::read(state));
    }
    try {
        const auto & work = demand.contains("work") && demand.at("work").is_object() ? demand.at("work") : demand;
        const auto selected = select(action, condition, parameters, states, work);
        const auto members = admitted_members(work);
        auto result = StructuredValue{{"status", "covered"}};
        const auto & body = *library_.definitions.at(selected.frame.definition);
        if (body.map_members) {
            const bool empty = body.empty_members_no_effects && body.map_members->input(work).empty();
            result["interface_id"] = content_id(DigestDomain::interface, library_.interface_preimage(selected.frame, empty)).value();
        }
        for (std::size_t id = 0; id < library_.entries.size(); ++id) {
            const auto & entry = library_.entries[id];
            if (entry.action != action || entry.condition != condition) continue;
            const auto bound = library_.definitions.at(entry.frame.definition)->bind(parameters, entry.frame.constants);
            if (!bound || !entry.frame.guard.evaluate(*bound)) continue;
            const auto point = std::ranges::find_if(entry.observations, [&](const auto & sample) { return sample.matches(*bound, work); });
            if (point != entry.observations.end() && same_realization(library_, entry.frame, selected.frame, parameters, members)) {
                if (!result.contains("observations")) result["observations"] = StructuredValue::array();
                result["observations"].push_back(id);
                if (!result.contains("observation")) {
                    result["observation"] = id;
                    result["input"] = point->document();
                }
            }
        }

        // A predictable point may have no direct native observation to donate.
        return result;
    }
    catch (const TemplateGap & gap) {
        return gap.details();
    }
}

StructuredValue TemplateLibrary::overlap_qualifications(const std::vector<std::string> & entry_ids) const {
    std::map<std::pair<std::string, StructuredValue>, std::vector<std::size_t>> candidates;
    for (std::size_t index = 0; index < entries.size(); ++index)
        candidates[{entries[index].action, entries[index].condition}].push_back(index);
    const auto predicate = [](const TemplateFrame & frame) {
        std::map<std::string, Expression> values;
        for (const auto & [name, value] : frame.constants) values.emplace(name, Expression::read(value));
        auto doc = StructuredValue::array({"and", frame.guard.extents.document(values)});
        for (const auto & branch : frame.guard.branches) doc.push_back(branch.document(values));
        return Expression::read(doc);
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
                    try {
                        proof = prove_overlap(predicate(left), predicate(right), bounds, [&](const auto & parameters) -> std::optional<bool> {
                            if (!comparable) return true;
                            try {
                                require_witness(*this, left, parameters, {});
                                require_witness(*this, right, parameters, {});
                                return same_realization(*this, left, right, parameters, {});
                            } catch (const DiagnosticError & failure) {
                                if (const auto code = failure.diagnostic().code;
                                    code != ErrorCode::overflow && code != ErrorCode::invalid_value) throw;
                            } catch (const std::invalid_argument &) {
                                // The callee or its tensor geometry cannot materialize this witness.
                            }
                            return std::nullopt;
                        }, 128);
                    } catch (const DiagnosticError & failure) {
                        if (const auto code = failure.diagnostic().code;
                            code != ErrorCode::overflow && code != ErrorCode::invalid_value) throw;
                    } catch (const std::invalid_argument &) {
                        // This witness cannot establish that both implementations can materialize.
                    }
                    if (proof.result == GuardOverlap::ambiguous_template)
                        throw DiagnosticError({ErrorCode::ambiguous_template, "/guard", "candidate leaves differ at a shared call"});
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
