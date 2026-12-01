#include "core/legacy/result_bridge.hpp"

#include "core/serving/action.hpp"
#include "core/serving/execution_inputs.hpp"
#include "core/serving/execution/observer.hpp"

#include <algorithm>
#include <set>
#include <stdexcept>
#include <string_view>
#include <utility>
#include <vector>

#include "core/legacy/context_values.hpp"
#include "core/legacy/json_io.hpp"
#include "core/graph/graph.hpp"
#include "core/serving/observer.hpp"

namespace prologue {

namespace {

TimeWindow window(const nlohmann::json & record) {
    const auto values = read_parameters(record);
    const TimeWindow result{ values.at("begin_ns"), values.at("end_ns") };
    if (values.size() != 2 || result.begin_ns < 0 || result.end_ns < result.begin_ns)
        throw std::invalid_argument("execution condition needs ordered nonnegative nanoseconds");
    return result;
}

ServiceDuration service(const nlohmann::json & record) {
    if (record.at("service_ns").is_null()) return std::nullopt;
    const auto result = read_integer(record.at("service_ns"), "service_ns");
    if (result < 0) throw std::invalid_argument("execution service must be nonnegative nanoseconds or unknown");
    return result;
}

void validate_layout(const nlohmann::json & envelope) {
    const auto & layout = envelope.at("identity");
    if (envelope.size() != 2 || envelope.at("layout_id") != content_id(DigestDomain::layout, layout))
        throw DiagnosticError({ErrorCode::conflict, "/layouts/layout_id", "action layout digest differs"});
    if (layout.at("schema_version") != "prologue.action_layout.v2")
        throw std::invalid_argument("unsupported action layout version");
    using Slot = std::tuple<std::size_t, std::string, std::string>;
    const auto identity = [&](const auto & slot) -> Slot {
        const auto scope = slot.at("owner_scope").template get<std::size_t>();
        const auto domain = slot.at("state_domain").template get<std::string>();
        const auto name = slot.at("slot_name").template get<std::string>();
        if (scope >= layout.at("scopes").size() || domain.empty() || name.empty())
            throw std::invalid_argument("invalid action layout state slot identity");
        return {scope, domain, name};
    };
    std::map<Slot, std::set<StateAccess>> declared;
    for (const auto & slot : layout.at("state_slots").get_ref<const nlohmann::json::array_t &>()) {
        auto [where, inserted] = declared.try_emplace(identity(slot));
        if (!inserted) throw std::invalid_argument("duplicate action layout state slot");
        for (const auto & permission : slot.at("permissions").get_ref<const nlohmann::json::array_t &>()) {
            if (!where->second.insert(prologue::unwrap_or_throw(state_access(permission.get<std::string>()))).second)
                throw std::invalid_argument("duplicate action layout state permission");
        }
    }
    for (const auto & access : layout.at("state_accesses").get_ref<const nlohmann::json::array_t &>()) {
        const auto found = declared.find(identity(access.at("state_slot")));
        const auto kind = prologue::unwrap_or_throw(state_access(access.at("kind").get<std::string>()));
        if (found == declared.end() || access.at("permission") != state_access_name(kind) || !found->second.contains(kind))
            throw DiagnosticError({ErrorCode::invalid_reference, "/layouts/state_accesses",
                                   "undeclared or unauthorized action layout state access"});
    }
}

} // namespace

ExecutionInputs::ExecutionInputs(const nlohmann::json & source, ControlObserver * observer)
    : context_values_(source.at("context_values")), layouts_(source.contains("layouts") ? &source.at("layouts") : nullptr), observer_(observer) {
    if (!source.at("actors").is_object()) throw std::invalid_argument("execution inputs require an actor mapping");
    if (!context_values_.is_array()) throw std::invalid_argument("execution inputs require a context value array");
    for (const auto & [field, _] : source.items()) {
        if (field != "actors" && field != "context_values" && field != "notifications" && field != "transfers" && field != "ingress" && field != "layouts")
            throw std::invalid_argument("unknown execution input field: " + field);
    }
    if (layouts_ && (!layouts_->is_array() || layouts_->empty()))
        throw std::invalid_argument("measured action layouts require a nonempty array");
    if (layouts_) {
        for (const auto & layout : *layouts_) validate_layout(layout);
    }
    for (const auto & [group, record] : source.at("actors").items()) {
        const auto & steps = record.at("steps");
        if (group.empty() || !steps.is_array() || record.size() != 1)
            throw std::invalid_argument("execution inputs require named actors containing only ordered operation arrays");
        for (const auto & step : steps) {
            const auto operation = step.at("operation").get<std::string>();
            if ((operation != "action" && operation != "cpu" && operation != "input") || !step.at("identity").is_object()
                || !step.at("source").is_object() || step.at("source").empty())
                throw std::invalid_argument("execution input requires an operation, logical identity and source reference");
            ContextValues::visit(step.at("identity"), [&](const auto & reference) {
                if (!reference.is_object() || reference.size() != 1 || !reference.contains("context_ref")
                    || !reference.at("context_ref").is_number_unsigned()
                    || reference.at("context_ref").template get<std::size_t>() >= context_values_.size())
                    throw DiagnosticError({ErrorCode::invalid_reference, "/actors/steps/identity",
                                           "execution input refers to an undefined context value"});
            });
            if (operation == "action") {
                const bool ports = step.contains("boundaries");

                if (layouts_ && (!step.at("layout").is_number_unsigned() || (!ports && step.contains("bindings"))))
                    throw std::invalid_argument("strict measured layouts require time facts without native construction bindings");
                has_port_actions_ |= ports;
            }
            has_cpu_steps_ |= operation == "cpu";
        }
        actors_.emplace(group, Actor{ steps });
    }
    if (actors_.empty()) throw std::invalid_argument("execution inputs require participants");
    for (const auto & record : source.at("notifications")) {
        const auto key = notification_identity(record.at("identity"));
        window(record.at("window"));
        if (!notifications_.emplace(key, Condition{ record.at("window") }).second)
            throw std::invalid_argument("execution inputs repeat a notification");
    }
    for (const auto & record : source.at("transfers")) {
        const auto & posts = record.at("posts");

        if (!posts.is_array() || posts.empty() || posts.size() > 2)
            throw std::invalid_argument("CPU transfer requires its observed in-flow post positions");
        std::set<nlohmann::json> positions;
        for (const auto & post : posts) {
            const auto & actor = actors_.at(post.at("group").get<std::string>());
            const auto index = read_integer(post.at("step"), "step");
            if (index < 0 || static_cast<std::size_t>(index) >= actor.steps.size() || actor.steps[static_cast<std::size_t>(index)].at("operation") != "cpu"
                || !positions.insert(post).second)
                throw std::invalid_argument("CPU transfer refers to an invalid or repeated post");
            const auto operation = actor.steps[static_cast<std::size_t>(index)].at("identity").at("operation").get<std::string>();
            if (operation != "send" && operation != "recv" && operation != "isend" && operation != "irecv")
                throw std::invalid_argument("CPU transfer position does not refer to a post");
        }
        const nlohmann::json key = std::vector<nlohmann::json>(positions.begin(), positions.end());
        const auto & ready = record.at("ready");
        window(ready.at("send"));
        window(ready.at("receive"));
        if (!transfers_.emplace(key, Condition{ record }).second) throw std::invalid_argument("execution inputs repeat a CPU transfer");
    }
}

void ExecutionInputs::bind(std::span<const std::string> participants) const {
    if (participants.size() != actors_.size() || std::ranges::any_of(participants, [&](const auto & group) { return !actors_.contains(group); }))
        throw std::invalid_argument("execution input actors differ from the actual serving participants");
}

nlohmann::json ExecutionInputs::work_identity(const nlohmann::json & work) {
    auto members = work.value("members", nlohmann::json::array());
    for (auto & member : members) member.erase("slot");
    return {{ "members", std::move(members) }, { "context", work.at("context") },
             { "callers", work.value("callers", nlohmann::json::array()) },
             { "continuation", work.value("continuation", nlohmann::json()) },
             { "observation_context", work.value("observation_context", nlohmann::json()) }};
}

nlohmann::json ExecutionInputs::action_identity(const ServingAction & action) {
    return {{ "action", action.name }, { "parameters", action.parameters }, { "work", work_identity(action.work) }};
}

nlohmann::json ExecutionInputs::notification_identity(const nlohmann::json & value) {
    const auto group = value.at("group").get<std::string>();
    const auto name = value.at("name").get<std::string>();
    const auto & work = value.at("work");
    if (group.empty() || name.empty() || !work.is_object() || work.empty())
        throw std::invalid_argument("notification requires a participant, name and logical work identity");
    return {{ "group", group }, { "name", name }, { "work", work }};
}

const nlohmann::json & ExecutionInputs::take(const std::string & group, const std::string & operation, const nlohmann::json & identity) {
    auto & actor = actors_.at(group);
    if (actor.next == actor.steps.size())
        throw std::invalid_argument("execution input exhausted for " + group + " before " + operation + ": " + identity.dump());
    const auto & expected = actor.steps[actor.next];
    if (expected.at("operation") != operation || !ContextValues::matches(expected.at("identity"), identity, context_values_))
        throw std::invalid_argument("first execution input divergence: " + nlohmann::json{
            { "group", group }, { "step", actor.next }, { "expected", expected },
            { "actual", {{ "operation", operation }, { "identity", identity }} }
        }.dump());

    if (observer_) observer_->condition_used(group, actor.next, operation, expected.at("source"));
    ++actor.next;
    return expected;
}

InvocationInput ExecutionInputs::invocation(const std::string & group, const std::string & operation, const nlohmann::json & identity) {
    const auto & record = take(group, operation, identity);
    ++graph_count_;
    return { record, { group, actors_.at(group).next - 1 }, operation == "action" ? layouts_ : nullptr };
}

const nlohmann::json * InvocationInput::bindings() const {
    const auto value = record.find("bindings");
    if (value == record.end()) return nullptr;
    if (!value->is_object()) throw std::invalid_argument("execution invocation bindings require an object");
    return &*value;
}

namespace {

std::optional<std::size_t> boundary(const CoarseGraph & graph, const nlohmann::json & selector) {
    const auto & root = graph.scopes.front();
    const auto & identity = selector.contains("resource") ? selector.at("resource") : selector;
    if (identity.size() != 2 || (selector.contains("resource") && selector.size() != 1))
        throw std::invalid_argument("execution boundary requires a named port or a semantic resource interface");
    std::optional<std::size_t> resource;
    if (identity.contains("port")) {
        const auto & port = (*prologue::unwrap_or_throw(root.port(identity.at("port").get<std::string>(), prologue::unwrap_or_throw(direction_kind(identity.at("direction").get<std::string>())))));
        if (!selector.contains("resource")) return port.event;
        resource = graph.events[port.event].resource;
    }

    // Resource tails are the invocation's declared interface, never a native stream/thread number.
    std::optional<std::size_t> result;
    for (const auto & port : root.ports) {
        if (!port.name.starts_with("resource.exit/")) continue;
        const auto index = graph.events[port.event].resource;
        if (!resource && std::ranges::any_of(root.ports, [&](const auto & named) {
                return !named.name.starts_with("resource.enter/") && !named.name.starts_with("resource.exit/") && graph.events[named.event].resource == index;
            }))
            continue;
        const auto & descriptor = graph.resources[index];
        const bool matches =
            resource ? *resource == index
                     : descriptor.kind == prologue::unwrap_or_throw(resource_kind(identity.at("kind").get<std::string>())) && descriptor.role == identity.at("role").get<std::string>();
        if (!matches) continue;
        if (result) throw std::invalid_argument("execution resource tail has an ambiguous semantic interface");
        result = port.event;
    }
    return result;
}

GraphTiming measured_timing(const CoarseGraph & graph, const ActionLayout & layout, const nlohmann::json & record) {
    const auto & endpoints = record.at("endpoints").get_ref<const nlohmann::json::array_t &>();
    if (endpoints.size() != layout.event_bindings.size()) throw std::invalid_argument("measured action layout has an incomplete endpoint list");

    // Timed endpoints pin a boundary; a pure order witness supplies only its original identity.
    GraphTiming result{ std::vector<ServiceDuration>(graph.work.size()), {} };
    result.boundaries.reserve(endpoints.size());
    std::set<std::size_t> native_events;
    for (std::size_t index = 0; index < endpoints.size(); ++index) {
        const auto & observation = endpoints[index];
        if (!observation.is_array() || observation.size() != 2 || !observation[0].is_number_unsigned())
            throw std::invalid_argument("full timing needs a source event and its timing condition");
        const auto source = observation[0].get<std::size_t>();
        if (!native_events.insert(source).second) throw std::invalid_argument("full timing repeats a native event");

        std::optional<TimeWindow> observed;
        const auto & selected = observation[1];
        if (!selected.is_null()) {
            if (!selected.is_number_integer() || selected.get<std::int64_t>() < 0)
                throw std::invalid_argument("measured endpoint time must be nonnegative integer nanoseconds");
            const auto time = selected.get<std::int64_t>();
            observed = TimeWindow{ time, time };
        }
        result.boundaries.push_back({ layout.event_bindings[index].event_id, observed, source });
    }
    std::map<std::pair<std::size_t, std::size_t>, std::int64_t> services;
    for (const auto & interval : record.at("services").get_ref<const nlohmann::json::array_t &>()) {
        if (!interval.is_array() || interval.size() != 2 || !interval[0].is_number_unsigned() || !interval[1].is_number_unsigned())
            throw std::invalid_argument("observed service requires two measured endpoint positions");

        const auto & start = result.boundaries.at(interval[0].get<std::size_t>());
        const auto & finish = result.boundaries.at(interval[1].get<std::size_t>());
        if (!start.window || !finish.window) throw std::invalid_argument("observed service requires measured start and finish");
        if (const auto elapsed = finish.window->begin_ns - start.window->begin_ns;
            elapsed < 0 || !services.emplace(std::pair{start.event, finish.event}, elapsed).second)
            throw std::invalid_argument("observed service reverses time or repeats an interval");
    }
    for (std::size_t index = 0; index < graph.work.size(); ++index) {
        const auto & work = graph.work[index];
        if (auto measured = services.extract({work.start, work.finish}); !measured.empty()) result.work_ns[index] = measured.mapped();
    }
    if (!services.empty()) throw std::invalid_argument("observed service has no matched work");
    return result;
}

void bind_host_tails(const CoarseGraph & graph, const nlohmann::json & observed, std::vector<BoundaryCondition> & conditions) {
    const auto candidates = graph.action_host_tails();
    for (const auto & tail : candidates) {
        if (std::ranges::count(candidates, tail.identity, &HostTail::identity) != 1) continue;
        const auto identity = [](const auto & row) -> const nlohmann::json & { return row.at("identity"); };
        if (std::ranges::count(observed, legacy_json(tail.identity), identity) != 1) continue;
        const auto & match = *std::ranges::find(observed, legacy_json(tail.identity), identity);
        const auto time = window(match.at("window"));
        if (time.begin_ns != time.end_ns || !match.at("event").is_number_unsigned())
            throw std::invalid_argument("matched host tail requires a measured source event and time");
        conditions.push_back({ tail.event, time, match.at("event").get<std::size_t>() });
    }
}

} // namespace

GraphTiming InvocationInput::timing(const CoarseGraph & graph, ExecutionObserver * observer) const {
    if (layouts) {
        const auto layout = prologue::unwrap_or_throw(graph.action_layout());
        if (layout.identity == layouts->at(record.at("layout").get<std::size_t>()).at("identity")) return measured_timing(graph, layout, record);
        if (!record.contains("boundaries")) {
            if (observer) observer->rejected_layout(graph, position.group, position.step);
            throw std::invalid_argument("first measured action layout divergence at " + position.group + " step " + std::to_string(position.step)
                                        + " (" + graph.scopes.front().info.site + ")");
        }
    }

    std::map<std::size_t, TimeWindow> times;
    std::set<std::pair<std::string, Direction>> names;
    std::set<nlohmann::json> selectors;
    for (const auto & condition : record.at("boundaries")) {
        const auto & selector = condition.at("at");
        if (!selectors.insert(selector).second) throw std::invalid_argument("execution input repeats a boundary selector");
        if (layouts && (!selector.contains("port") || selector.at("port").get_ref<const std::string &>().starts_with("resource.")))
            throw std::invalid_argument("different action layouts require semantic port timing");
        if (selector.contains("port")) names.emplace(selector.at("port").get<std::string>(), prologue::unwrap_or_throw(direction_kind(selector.at("direction").get<std::string>())));

        const auto value = window(condition.at("window"));
        const auto event = boundary(graph, selector);
        if (!event) throw std::invalid_argument("required resource tail is absent at " + graph.scopes.front().info.site + ": " + selector.dump());
        const auto [found, inserted] = times.emplace(*event, value);
        if (!inserted) {
            found->second.begin_ns = std::max(found->second.begin_ns, value.begin_ns);
            found->second.end_ns = std::min(found->second.end_ns, value.end_ns);
            if (found->second.begin_ns > found->second.end_ns) throw std::invalid_argument("aliased execution conditions conflict");
        }
    }
    if (!names.contains({ "call.enter", Direction::Input }) || !names.contains({ "call.return", Direction::Output }))
        throw std::invalid_argument("controlled invocation requires its actual CPU entry and return conditions");
    std::vector<BoundaryCondition> boundaries;
    for (const auto & [event, value] : times) boundaries.push_back({ event, value });
    if (layouts) bind_host_tails(graph, record.at("host_tails"), boundaries);
    return GraphTiming::conditioned(graph, std::vector<ServiceDuration>(graph.work.size(), service(record)), std::move(boundaries));
}

std::optional<TimeWindow> ExecutionInputs::input(const std::string & group, const nlohmann::json & identity, bool in_flow) {
    const auto & actor = actors_.at(group);

    // Private empty polls before or after the observed serving window are not fabricated into measured operations.
    if (!in_flow && (actor.next == actor.steps.size() || actor.steps[actor.next].at("operation") != "input")) return std::nullopt;
    const auto & record = take(group, "input", identity);
    ++input_count_;
    return window(record.at("window"));
}

TimeWindow ExecutionInputs::notification(const nlohmann::json & identity) {
    auto & condition = notifications_.at(identity);
    if (std::exchange(condition.consumed, true)) throw std::invalid_argument("notification condition consumed twice: " + identity.dump());
    return window(condition.value);
}

std::array<TimeWindow, 2> ExecutionInputs::transfer(std::span<const InputPosition> posts) {
    std::set<nlohmann::json> positions;
    for (const auto & post : posts) {
        if (actors_.at(post.group).next <= post.step) throw std::logic_error("CPU transfer precedes its checked input post");
        positions.insert(nlohmann::json{{ "group", post.group }, { "step", post.step }});
    }
    const nlohmann::json key = std::vector<nlohmann::json>(positions.begin(), positions.end());
    auto & condition = transfers_.at(key);
    if (std::exchange(condition.consumed, true)) throw std::invalid_argument("CPU transfer condition consumed twice: " + key.dump());
    const auto & ready = condition.value.at("ready");
    return { window(ready.at("send")), window(ready.at("receive")) };
}

nlohmann::json ExecutionInputs::finish() const {
    for (const auto & [group, actor] : actors_) {
        if (actor.next != actor.steps.size())
            throw std::runtime_error("execution ended before input stream drained: " + group + " at " + std::to_string(actor.next));
    }
    for (const auto & conditions : { &notifications_, &transfers_ }) {
        for (const auto & [identity, condition] : *conditions) {
            if (!condition.consumed) throw std::runtime_error("execution ended with an unused completion condition: " + identity.dump());
        }
    }
    const bool strict = layouts_ && !has_port_actions_;
    const bool full = strict && !has_cpu_steps_;
    std::string_view scope = "supplied_conditions_and_earliest_causal_realization_not_cost_accuracy";
    if (full) scope = "measured_work_and_event_coverage";
    else if (strict) scope = "measured_action_endpoints_and_checked_cpu_protocol_bounds";
    else if (layouts_) scope = "measured_action_layouts_and_shared_boundaries";
    return {{ "duration_basis", full ? "fully_matched_native_endpoints" : "checked_causal_execution_inputs" }, { "timed_invocations", graph_count_ },
             { "timed_input_reads", input_count_ }, { "timed_notifications", notifications_.size() }, { "timed_cpu_transfers", transfers_.size() },
             { "timing_scope", scope }};
}

} // namespace prologue
