#include "core/templates/selection.hpp"


#include <algorithm>
#include <map>
#include <optional>
#include <set>
#include <tuple>
#include <utility>
#include <vector>

namespace prologue {

class TemplateSelection::FamilyIndex {
    using Callers = std::map<std::optional<std::size_t>, std::size_t>;
    using Body = std::pair<std::size_t, TemplateGuard>;
    struct SharedBinding {
        std::string position;
        std::variant<std::string, TensorBinding> binding;
        std::optional<TemplatePort> port;
        std::vector<RowCall> rows;

        auto operator<=>(const SharedBinding &) const = default;
    };
    struct Site {
        std::string name;
        CanonicalJson bindings;
        Parameters constants;
        std::vector<std::size_t> resources;
        std::vector<std::optional<TensorBinding>> tensors;
        std::variant<StateBindings, StateContract> state;
        std::optional<std::string> state_input;
        std::optional<CommunicationGroup> communication;
        std::set<std::string> allocations;
        TemplateInterface interface;
        std::set<SharedBinding> foreign;
        std::map<std::string, Expression> arguments;
        std::optional<RowCall> row;

        auto operator<=>(const Site &) const = default;
    };
    using ChildContract = std::tuple<TemplateInterface, std::map<std::string, Expression>, std::optional<RowCall>>;
    using BindingContract = std::tuple<std::vector<ChildContract>, std::vector<ResourceClass>, std::vector<TemplateKvAccess>, std::vector<TemplateSlotAccess>>;

public:
    explicit FamilyIndex(TemplateSelection & index) : index_(index), library_(index.library_) {}

    void build() {
        for (const auto & implementation : library_.implementations) implementations_[implementation.contract].push_back(&implementation);
        for (const auto & entry : library_.entries) {
            auto & roots = index_.roots_[{ entry.action, entry.condition }];
            auto & families = entry.observations.empty() ? roots.imported : roots.observed;
            families.insert(add(entry, entry.frame));
        }
        for (const auto & [site, callers] : sites_) {
            if (callers.size() > 1) share_observed_bodies(callers);
        }
        library_.validate_replacement_schedules(replacements_);
        for (auto & family : index_.families_) {
            for (auto & candidate : family)
                candidate.cost_spec = scope_cost_spec(*library_.definitions[candidate.definition], *candidate.guard, candidate.bindings->constants);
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
        Site local{ frame.site,
                    frame.bindings->comparison_key,
                    frame.constants,
                    frame.resources,
                    frame.tensors,
                    frame.state,
                    frame.state_input,
                    frame.communication,
                    frame.allocations,
                    library_.call_interface(frame),
                    {},
                    {},
                    {} };
        if (frame.state_input) local.state = frame.state.contract();
        if (local.communication && !frame.bindings->required_peers.empty()) local.communication->required.clear();
        std::map<std::string, Expression> arguments;
        for (const auto & parameter : library_.definitions[frame.definition]->parameters) arguments.emplace(parameter, Expression(parameter));
        for (const auto & [name, value] : frame.constants) arguments.insert_or_assign(name, Expression(value));
        foreign_bindings(frame, space, space, arguments, {}, local.foreign);
        if (caller) {
            const auto & call = library_.definitions[*caller]->children[position.back()];
            local.arguments = call.arguments;
            if (call.row) local.row = *call.row;
        }

        // An imported root has no observations in this library and cannot supply bodies to observed callers.
        auto & callers = sites_[{ entry.action, entry.condition, space, std::move(local), entry.observations.empty() }];
        const auto [found, inserted] = callers.try_emplace(caller, index_.families_.size());
        if (inserted) index_.families_.emplace_back();
        auto & family = index_.families_[found->second];
        family.push_back({ &frame, frame.definition, &frame.guard });

        const auto contract = library_.local_contract(frame, position);
        const auto available = contract ? implementations_.find(*contract) : implementations_.end();
        if (available != implementations_.end()) {
            for (const auto * implementation : available->second) {

                // Rebind only the observed body and its guard; the recipient retains all caller and rank identities.
                auto replacement = frame;
                replacement.definition = implementation->definition;
                replacement.guard = implementation->guard;
                if (library_.definitions[replacement.definition]->resources != library_.definitions[frame.definition]->resources
                    || library_.local_contract(replacement, position) != contract)
                    throw std::invalid_argument("local implementation changes the recipient contract");
                family.push_back({ &frame, implementation->definition, &implementation->guard });
                if (implementation->definition != frame.definition) replacements_[&frame].insert(implementation->definition);
            }
        }
        index_.membership_.emplace(&frame, found->second);
        for (const auto & branch : frame.alternatives) {
            if (!caller || add(entry, branch.frame, space, caller, position) != found->second)
                throw std::invalid_argument("measured branch changes its caller-visible bindings at " + frame.site);
        }
        return found->second;
    }

    const BindingContract & child_contracts(std::size_t definition) {
        auto [found, inserted] = binding_contracts_.try_emplace(definition);
        if (inserted) {
            const auto & body = *library_.definitions[definition];
            auto & [children, resources, kv, slots] = found->second;
            for (const auto & call : body.children) children.emplace_back(call.contract, call.arguments, call.row ? std::optional(*call.row) : std::nullopt);
            resources = body.resources;
            kv = body.kv_accesses;
            slots = body.slot_accesses;
        }
        return found->second;
    }

    void share_observed_bodies(const Callers & callers) {
        using Recipient = std::pair<std::size_t, const TemplateFrame *>;
        std::map<Body, std::vector<Recipient>> witnesses;
        for (const auto & [caller, family] : callers) {
            for (const auto & candidate : index_.families_[family]) {
                const auto * frame = candidate.bindings;
                if (candidate.guard == &frame->guard) witnesses[{ frame->definition, frame->guard }].emplace_back(family, frame);
            }
        }
        if (witnesses.size() < 2 || std::ranges::none_of(witnesses, [](const auto & witness) {
                const auto & observed = witness.second;
                return observed.front().first != observed.back().first;
            }))
            return;

        // A source observation links two callers through a common body. Transfer only changes observed with identical descendants.
        std::map<std::tuple<std::size_t, BindingContract, std::vector<TemplateFrame>>, std::map<Body, const TemplateFrame *>> variations;
        for (const auto & [body, recipients] : witnesses) {
            for (const auto & [family, frame] : recipients) {
                variations[{ family, child_contracts(frame->definition), frame->children }].emplace(body, frame);
            }
        }
        for (const auto & [source, alternatives] : variations) {
            if (alternatives.size() < 2) continue;
            for (const auto & [shared, original] : alternatives) {
                for (const auto & [family, recipient] : witnesses.at(shared)) {
                    if (family == std::get<0>(source)) continue;
                    for (const auto & [body, variant] : alternatives) {
                        if (body == shared) continue;
                        index_.families_[family].push_back({ recipient, variant->definition, &variant->guard });
                        if (variant->definition != recipient->definition) replacements_[recipient].insert(variant->definition);
                    }
                }
            }
        }
    }

    void foreign_bindings(const TemplateFrame & frame, std::string_view owner, const std::string & position,
                          const std::map<std::string, Expression> & arguments, const std::vector<RowCall> & rows, std::set<SharedBinding> & shared) const {
        const auto & definition = *library_.definitions[frame.definition];
        for (const auto & storage : frame.allocations) {
            if (!storage.starts_with(owner)) shared.insert({ position, storage, {}, {} });
        }
        for (std::size_t port = 0; port < frame.tensors.size(); ++port) {
            const auto & tensor = frame.tensors[port];
            if (!tensor || (tensor->value.starts_with(owner) && tensor->storage.starts_with(owner))) continue;
            const auto & boundary = definition.ports[port];
            TemplatePort meaning{ boundary.name,
                                  boundary.direction,
                                  boundary.use,
                                  boundary.relation,
                                  {},
                                  boundary.tensor ? std::optional(boundary.tensor->substitute(arguments)) : std::nullopt };
            shared.insert({ position, *tensor, std::move(meaning), rows });
        }
        for (std::size_t child = 0; child < frame.children.size(); ++child) {
            std::map<std::string, Expression> parameters;
            for (const auto & [name, value] : frame.children[child].constants) parameters.emplace(name, Expression(value));
            const auto & call = definition.children[child];
            for (const auto & [name, expression] : call.arguments) parameters.emplace(name, call.row ? expression : expression.substitute(arguments));
            auto path = rows;
            if (call.row) path.push_back(*call.row);
            foreign_bindings(frame.children[child], owner, position + std::to_string(child) + "/", parameters, path, shared);
        }
    }

    TemplateSelection & index_;
    const TemplateLibrary & library_;
    std::map<LocalContract, std::vector<const LocalImplementation *>> implementations_;
    std::map<std::tuple<std::string, CanonicalJson, std::string, Site, bool>, Callers> sites_;
    std::map<std::size_t, BindingContract> binding_contracts_;
    std::map<const TemplateFrame *, std::set<std::size_t>> replacements_;
};

TemplateSelection::TemplateSelection(const TemplateLibrary & library) : library_(library) { FamilyIndex(*this).build(); }

} // namespace prologue
