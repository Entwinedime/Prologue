#include "core/serving/serving_io.hpp"

#include <type_traits>
#include <utility>

#include "core/contracts/json_io.hpp"
#include "core/graph/graph_io.hpp"
#include "core/performance/performance_io.hpp"
#include "core/serving/controller/cpu_messages.hpp"
#include "core/serving/session.hpp"

namespace prologue {

InvocationBindings read_invocation_bindings(const nlohmann::json & source) {
    if (!source.is_object()) throw std::invalid_argument("native invocation bindings require an object");
    if (source.empty()) return {};
    if (source.size() != 1 || !source.contains("transport_order")) throw std::invalid_argument("native graph received unknown invocation bindings");
    return { source.at("transport_order").get<std::vector<std::string>>() };
}

nlohmann::json invocation_bindings_document(const InvocationBindings & bindings) {
    if (bindings.empty()) return nlohmann::json::object();
    return {
        { "transport_order", *bindings.transport_order }
    };
}

nlohmann::json resource_reply_document(const ResourceReply & reply) {
    using Json = nlohmann::json;
    return std::visit(
        [](const auto & result) -> Json {
            using Reply = std::decay_t<decltype(result)>;
            if constexpr (std::is_same_v<Reply, std::monostate>) return nullptr;
            else if constexpr (std::is_same_v<Reply, MatchedPrefix>) {
                return {
                    {  "node",                                                      result.match.node },
                    { "pages",                                                           result.pages },
                    { "split", { result.match.split.prefix_tokens, result.match.split.suffix_tokens } }
                };
            }
            else if constexpr (std::is_same_v<Reply, PrefixInsertion>) {
                return {
                    {            "node",                                                result.node },
                    { "existing_tokens",                                     result.existing_tokens },
                    {           "split", { result.split.prefix_tokens, result.split.suffix_tokens } }
                };
            }
            else if constexpr (std::is_same_v<Reply, AllocatedSlots>) {
                auto members = Json::array();
                for (const auto & member : result.members)
                    members.push_back({
                        {      "slot",      member.slot },
                        { "new_pages", member.new_pages },
                        {   "indices",   member.indices }
                    });
                if (result.slots_only) return members;
                Json ordering;
                if (result.ordering)
                    ordering = {
                        {    "ready_pages",    result.ordering->ready_pages },
                        { "released_pages", result.ordering->released_pages }
                    };
                return {
                    {  "members",  std::move(members) },
                    { "ordering", std::move(ordering) }
                };
            }
            else return result;
        },
        reply);
}

nlohmann::json serving_result_document(const ServingResult & result) {
    auto outputs = nlohmann::json::array();
    for (const auto & output : result.outputs) {
        outputs.push_back({
            {          "request",          output.request },
            { "generated_tokens", output.generated_tokens },
            {         "finished",         output.finished },
            {          "time_ns",          output.time_ns }
        });
    }
    const auto & coverage = result.communication;
    return {
        {           "completed_ns",result.completed_ns                                   },
        {                "actions",                result.actions },
        {       "completed_events",       result.completed_events },
        {         "work_intervals",         result.work_intervals },
        {               "requests",               result.requests },
        {             "free_pages",             result.free_pages },
        { "communication_payloads",
         { { "checked_endpoints", coverage.checked_endpoints },
         { "undeclared_endpoints", coverage.undeclared_endpoints },
         { "shape_fields", coverage.shape_fields },
         { "dtype_only_fields", coverage.dtype_only_fields } }   },
        {                "outputs",            std::move(outputs) }
    };
}

nlohmann::json action_outputs_document(std::span<const ActionOutput> outputs) {
    auto document = nlohmann::json::array();
    for (const auto & output : outputs)
        document.push_back({
            {          "request",          output.request },
            { "generated_tokens", output.generated_tokens },
            {         "finished",         output.finished },
            {     "emits_output",     output.emits_output }
        });
    return document;
}

namespace {

TimeWindow read_window(const nlohmann::json & record) {
    const auto values = read_parameters(record);
    const TimeWindow result{ values.at("begin_ns"), values.at("end_ns") };
    if (values.size() != 2 || result.begin_ns < 0 || result.end_ns < result.begin_ns)
        throw std::invalid_argument("execution condition needs ordered nonnegative nanoseconds");
    return result;
}

std::size_t input_index(const nlohmann::json & value, std::string_view label) {
    if (!value.is_number_unsigned()) throw std::invalid_argument("expected unsigned " + std::string(label));
    return static_cast<std::size_t>(read_nonnegative_integer(value, label));
}

BoundarySelector read_selector(const nlohmann::json & selector) {
    const bool resource = selector.contains("resource");
    const auto & identity = resource ? selector.at("resource") : selector;
    if (identity.size() != 2 || (resource && selector.size() != 1))
        throw std::invalid_argument("execution boundary requires a named port or a semantic resource interface");
    if (identity.contains("port"))
        return NamedBoundary{ identity.at("port").get<std::string>(), direction_kind(identity.at("direction").get<std::string>()), resource };
    return ResourceTail{ resource_kind(identity.at("kind").get<std::string>()), identity.at("role").get<std::string>() };
}

InvocationTiming read_invocation(const nlohmann::json & step, std::size_t layouts) {
    InvocationTiming result;
    if (step.contains("bindings")) result.bindings = read_invocation_bindings(step.at("bindings"));
    if (step.contains("boundaries")) {
        auto & semantic = result.semantic.emplace();
        const auto & service = step.at("service_ns");
        if (!service.is_null()) semantic.service = read_nonnegative_integer(service, "execution service");
        for (const auto & row : step.at("boundaries").get_ref<const nlohmann::json::array_t &>()) {
            if (!semantic.boundaries.emplace(read_selector(row.at("at")), read_window(row.at("window"))).second)
                throw std::invalid_argument("execution input repeats a boundary selector");
        }
    }
    if (step.contains("host_tails")) {
        auto & tails = result.host_tails.emplace();
        for (const auto & row : step.at("host_tails").get_ref<const nlohmann::json::array_t &>()) {
            const auto window = read_window(row.at("window"));
            if (window.begin_ns != window.end_ns) throw std::invalid_argument("host tail must specify one measured time");
            tails.push_back({ canonical_json(row.at("identity")), input_index(row.at("event"), "host tail event"), window });
        }
    }
    if (layouts) {
        if (!step.contains("layout")) throw std::invalid_argument("measured action requires a valid layout index");
        const auto layout = input_index(step.at("layout"), "layout index");
        if (layout >= layouts) throw std::invalid_argument("measured action requires a valid layout index");
        if (!result.semantic && result.bindings) throw std::invalid_argument("strict measured layouts require time facts without native construction bindings");
        auto & measured = result.measured.emplace();
        measured.layout = layout;
        std::set<std::size_t> native_events;
        for (const auto & row : step.at("endpoints").get_ref<const nlohmann::json::array_t &>()) {
            if (!row.is_array() || row.size() != 2) throw std::invalid_argument("full timing needs a source event and its timing condition");
            const auto event = input_index(row[0], "source event");
            if (!native_events.insert(event).second) throw std::invalid_argument("full timing repeats a native event");
            std::optional<TimeWindow> window;
            if (!row[1].is_null()) {
                const auto ns = read_nonnegative_integer(row[1], "measured endpoint");
                window = TimeWindow{ ns, ns };
            }
            measured.endpoints.emplace_back(event, window);
        }
        std::set<std::pair<std::size_t, std::size_t>> intervals;
        for (const auto & row : step.at("services").get_ref<const nlohmann::json::array_t &>()) {
            if (!row.is_array() || row.size() != 2) throw std::invalid_argument("observed service requires two measured endpoint positions");
            const auto begin = input_index(row[0], "begin endpoint"), end = input_index(row[1], "end endpoint");
            if (begin >= measured.endpoints.size() || end >= measured.endpoints.size())
                throw std::invalid_argument("observed service refers to an unavailable endpoint");
            const auto first = measured.endpoints[begin].second, last = measured.endpoints[end].second;
            if (!first || !last || last->begin_ns < first->begin_ns || !intervals.emplace(begin, end).second)
                throw std::invalid_argument("observed service has unmeasured, reversed or repeated endpoints");
            measured.services.emplace_back(begin, end);
        }
    }
    if (!result.measured && !result.semantic) throw std::invalid_argument("execution invocation has no timing conditions");
    return result;
}

nlohmann::json work_identity(const nlohmann::json & work) {
    auto members = work.value("members", nlohmann::json::array());
    for (auto & member : members) member.erase("slot");
    return {
        { "members", std::move(members) },
        { "context", work.at("context") },
        { "callers", work.value("callers", nlohmann::json::array()) },
        { "continuation", work.value("continuation", nlohmann::json()) },
        { "observation_context", work.value("observation_context", nlohmann::json()) }
    };
}

} // namespace

MeasuredGraphLayout measured_graph_layout(const CoarseGraph & graph) {
    auto layout = action_layout(graph);
    return { canonical_json(layout.identity), std::move(layout.events) };
}

std::vector<MeasuredGraphTail> measured_host_tails(const CoarseGraph & graph) {
    std::vector<MeasuredGraphTail> result;
    for (const auto & tail : action_host_tails(graph)) result.push_back({ canonical_json(tail.identity), tail.event });
    return result;
}

namespace {

NotificationKey read_notification_key(JsonValue value, bool trace = false) {
    const auto group = value.at("group").text();
    const auto name = value.at("name").text();
    const auto work = value.at("work");
    const auto fields = work.object();
    if (group.empty() || name.empty() || fields.empty()) throw std::invalid_argument("notification requires a participant, name and logical work identity");
    return { std::string(group), std::string(name), canonical_object(fields), { trace ? work.wire_json() : std::string{} } };
}

} // namespace

MeasuredInputs read_execution_inputs(const nlohmann::json & source) {
    MeasuredInputs result;
    const auto & contexts = source.at("context_values").get_ref<const nlohmann::json::array_t &>();
    for (const auto & [field, _] : source.items()) {
        if (field != "actors" && field != "context_values" && field != "notifications" && field != "transfers" && field != "ingress" && field != "layouts")
            throw std::invalid_argument("unknown execution input field: " + field);
    }
    if (source.contains("layouts")) {
        const auto & layouts = source.at("layouts").get_ref<const nlohmann::json::array_t &>();
        if (layouts.empty()) throw std::invalid_argument("measured action layouts require a nonempty array");
        for (const auto & layout : layouts) result.layouts.push_back(canonical_json(layout));
    }
    for (const auto & [group, actor] : source.at("actors").get_ref<const nlohmann::json::object_t &>()) {
        if (group.empty() || actor.size() != 1) throw std::invalid_argument("execution inputs require named actors containing only ordered operation arrays");
        auto & steps = result.actors[group];
        for (const auto & step : actor.at("steps").get_ref<const nlohmann::json::array_t &>()) {
            const auto & operation = step.at("operation").get_ref<const std::string &>();
            auto identity = step.at("identity");
            ContextValues::decode(identity, [&](const auto & index) -> nlohmann::json { return contexts.at(input_index(index, "context reference")); });
            const auto & reference = step.at("source");
            if (!identity.is_object() || !reference.is_object() || reference.empty())
                throw std::invalid_argument("execution input requires a logical identity and source reference");
            CanonicalJson provenance{ reference.dump() };
            if (operation == "action") {
                auto timing = read_invocation(step, result.layouts.size());
                result.has_port_actions |= timing.semantic.has_value();
                steps.push_back({
                    ActionInputKey{ identity.at("action").get<std::string>(), read_parameters(identity.at("parameters")), canonical_json(identity.at("work")) },
                    std::move(provenance),
                    std::move(timing)
                });
            }
            else if (operation == "cpu") {
                result.has_cpu_steps = true;
                steps.push_back({
                    CpuInputKey{ identity.at("operation").get<std::string>(), canonical_json(identity.at("work")) },
                    std::move(provenance),
                    read_invocation(step, 0)
                });
            }
            else if (operation == "input") {
                steps.push_back({
                    InputReadKey{ identity.at("instance").get<std::string>(),
                                 canonical_json(identity.at("context")),
                                 identity.at("received").get<std::set<std::string>>() },
                    std::move(provenance),
                    read_window(step.at("window"))
                });
            }
            else throw std::invalid_argument("unknown execution input operation " + operation);
        }
    }
    if (result.actors.empty()) throw std::invalid_argument("execution inputs require participants");
    for (const auto & record : source.at("notifications")) {
        if (!result.notifications.emplace(read_notification_key(JsonValue(record.at("identity"))), read_window(record.at("window"))).second)
            throw std::invalid_argument("execution inputs repeat a notification");
    }
    for (const auto & record : source.at("transfers")) {
        const auto & posts = record.at("posts").get_ref<const nlohmann::json::array_t &>();
        if (posts.empty() || posts.size() > 2) throw std::invalid_argument("CPU transfer requires its observed in-flow post positions");
        std::set<InputPosition> positions;
        for (const auto & post : posts) {
            const InputPosition position{ post.at("group").get<std::string>(), input_index(post.at("step"), "CPU post step") };
            const auto & steps = result.actors.at(position.group);
            if (position.step >= steps.size() || !positions.insert(position).second)
                throw std::invalid_argument("CPU transfer refers to an invalid or repeated post");
            const auto * cpu = std::get_if<CpuInputKey>(&steps[position.step].identity);
            if (!cpu || (cpu->operation != "send" && cpu->operation != "recv" && cpu->operation != "isend" && cpu->operation != "irecv"))
                throw std::invalid_argument("CPU transfer position does not refer to a post");
        }
        const auto & ready = record.at("ready");
        if (!result.transfers
                 .emplace(std::vector<InputPosition>(positions.begin(), positions.end()),
                          std::array{ read_window(ready.at("send")), read_window(ready.at("receive")) })
                 .second)
            throw std::invalid_argument("execution inputs repeat a CPU transfer");
    }
    return result;
}

std::vector<IngressRound> read_ingress(const nlohmann::json & ingress, std::span<const Request> requests) {
    std::vector<IngressRound> rounds;
    std::map<std::string, std::size_t> identities;
    for (std::size_t index = 0; index < requests.size(); ++index) identities.emplace(requests[index].id, index);
    std::set<std::size_t> received;
    for (const auto & record : ingress.get_ref<const nlohmann::json::array_t &>()) {
        const auto time_ns = read_integer(record.at("time_ns"), "time_ns");
        if (time_ns < 0 || (!rounds.empty() && time_ns < rounds.back().time_ns))
            throw std::invalid_argument("ingress rounds require nonnegative, nondecreasing nanoseconds");
        IngressRound round{ time_ns, {} };
        for (const auto & name : record.at("requests").get_ref<const nlohmann::json::array_t &>()) {
            const auto found = identities.find(name.get<std::string>());
            if (found == identities.end()) throw std::invalid_argument("ingress contains an unknown request: " + name.dump());
            const auto index = found->second;
            if (!received.insert(index).second) throw std::invalid_argument("ingress repeats request: " + requests[index].id);
            if (time_ns < requests[index].arrival_ns) throw std::invalid_argument("ingress precedes declared arrival: " + requests[index].id);
            round.requests.push_back(index);
        }
        if (round.requests.empty()) throw std::invalid_argument("ingress round must contain requests");
        rounds.push_back(std::move(round));
    }
    if (received.size() != requests.size()) throw std::invalid_argument("ingress must deliver every workload request exactly once");
    return rounds;
}

namespace {

using Json = nlohmann::json;

std::size_t nonnegative(JsonValue value) {
    const auto result = value.integer();
    if (result < 0) throw std::invalid_argument("native protocol needs a nonnegative index or count");
    return static_cast<std::size_t>(result);
}

std::vector<std::string> strings(JsonValue value) {
    std::vector<std::string> result;
    for (const auto member : value.array()) result.emplace_back(member.text());
    return result;
}

std::vector<std::int64_t> integers(JsonValue value) {
    std::vector<std::int64_t> result;
    for (const auto member : value.array()) result.push_back(member.integer());
    return result;
}

Parameters read_wire_parameters(JsonValue value) {
    Parameters result;
    for (const auto & [name, parameter] : value.object()) result.emplace(name, parameter.integer());
    return result;
}

InvocationBindings read_wire_bindings(JsonValue source) {
    const auto fields = source.object();
    if (fields.empty()) return {};
    if (fields.size() != 1 || !fields.contains("transport_order")) throw std::invalid_argument("native graph received unknown invocation bindings");
    return { strings(fields.at("transport_order")) };
}

std::shared_ptr<const ScopeWork> read_wire_scope(JsonValue source, bool full) {
    ScopeWork scope;
    if (full) scope.raw_json = source.wire_json();
    else {
        scope.raw_json = "{";
        auto separator = std::string_view{};
        for (const auto name : { "members", "context", "callers", "continuation", "preparation", "observation_context" }) {
            if (!source.contains(name)) continue;
            scope.raw_json += separator;
            separator = ",";
            scope.raw_json += '"';
            scope.raw_json += name;
            scope.raw_json += "\":";
            scope.raw_json += source.at(name).wire_json();
        }
        scope.raw_json += '}';
    }
    scope.phase_present = source.contains("phase");
    if (scope.phase_present) scope.phase = source.at("phase").text();
    if (source.contains("rank")) scope.rank = source.at("rank").integer();
    if (source.contains("members")) {
        auto & members = scope.members.emplace();
        std::set<std::string> requests;
        for (const auto member : source.at("members").array()) {
            const auto id = member.at("id").text();
            if (id.empty() || !requests.emplace(id).second) throw std::invalid_argument("token members require distinct request identities");
            members.push_back({ std::string(id),
                                static_cast<std::int64_t>(nonnegative(member.at("context_tokens"))),
                                static_cast<std::int64_t>(nonnegative(member.at("new_tokens"))) });
            if (full) scope.member_records.push_back(member.wire_json());
        }
    }
    for (const auto & [key, value] : source.object()) {
        if (key == "members" || key == "live_batches" || key == "live_values" || key == "live_signals" || key == "callers" || !value.is_array()) continue;
        std::vector<std::string> ids;
        bool all_strings = true;
        for (const auto item : value.array()) {
            if (!item.is_string()) {
                all_strings = false;
                break;
            }
            ids.emplace_back(item.text());
        }
        if (all_strings) scope.slot_members.emplace(key, std::move(ids));
    }
    return std::make_shared<const ScopeWork>(std::move(scope));
}

ActionRuntimeInputs read_wire_work(JsonValue source, bool full, bool measured) {
    ActionRuntimeInputs inputs;
    inputs.scope = read_wire_scope(source, full);
    if (measured) inputs.identity = canonical_json(work_identity(source.materialize()));
    if (source.contains("batch") && !source.at("batch").is_null()) inputs.batch = nonnegative(source.at("batch"));
    if (source.contains("live_batches")) {
        for (const auto value : source.at("live_batches").array()) inputs.live_batches.insert(nonnegative(value));
    }
    if (source.contains("live_values")) {
        for (const auto value : source.at("live_values").array()) inputs.live_values.emplace(value.text());
    }
    if (source.contains("live_signals")) {
        for (const auto value : source.at("live_signals").array()) inputs.live_signals.emplace(value.text());
    }
    for (auto [key, destination] : {
             std::pair{   "pools",   &inputs.pools },
             std::pair{ "signals", &inputs.signals }
    }) {
        if (source.contains(key)) {
            for (const auto & [name, value] : source.at(key).object()) destination->emplace(name, value.text());
        }
    }
    if (source.contains("bindings")) inputs.bindings = read_wire_bindings(source.at("bindings"));
    if (source.contains("transfer")) {
        const auto route = source.at("transfer");
        inputs.transfer = TransferRoute{ std::string(route.at("channel").text()), integers(route.at("members")) };
    }
    if (source.contains("expert_traffic")) {
        for (const auto & [name, rows] : source.at("expert_traffic").object())
            inputs.expert_traffic.emplace(name, PeerRows{ integers(rows.at("send")), integers(rows.at("receive")) });
    }
    for (auto [key, destination] : {
             std::pair{      "values",      &inputs.values },
             std::pair{ "allocations", &inputs.allocations }
    }) {
        if (source.contains(key)) {
            for (const auto & [name, value] : source.at(key).object())
                destination->emplace(name,
                                     StorageBinding{ std::string(value.at("identity").text()), static_cast<std::int64_t>(nonnegative(value.at("version"))) });
        }
    }
    return inputs;
}

ServingAction read_wire_action(JsonValue source, const std::string & group, const PeerDecode & decode) {
    const auto name = source.at("action").text();
    const auto condition = source.at("condition");
    if (name.empty() || !condition.is_object()) throw std::invalid_argument("native action has an incomplete declaration");
    const auto work = source.at("work");
    for (const auto field : { "batch", "live_batches", "live_values", "values", "allocations" }) {
        if (!work.contains(field)) throw std::invalid_argument("native action has no work field " + std::string(field));
    }
    ServingAction result{
        { group, 0 },
        std::string(name),
        decode.condition(name, condition),
        { condition.wire_json() },
        read_wire_parameters(source.at("parameters")),
        read_wire_work(work, decode.trace || decode.measured, decode.measured),
        {}
    };
    for (const auto output : source.at("outputs").array()) {
        result.outputs.push_back({ nonnegative(output.at("request")),
                                   static_cast<std::int64_t>(nonnegative(output.at("generated_tokens"))),
                                   output.at("finished").boolean(),
                                   output.at("emits_output").boolean() });
    }
    return result;
}

CpuMessageKey read_cpu_key(JsonValue source) {
    if (source.array().size() != 5) throw std::invalid_argument("CPU message requires a five-field key");
    return { std::string(source.at(0).text()),
             source.at(1).integer(),
             source.at(2).integer(),
             source.at(3).integer(),
             static_cast<std::int64_t>(nonnegative(source.at(4))) };
}

CpuExecution read_cpu_execution(JsonValue source, const PeerDecode & decode) {
    const auto work = source.at("work");
    const auto in_flow = source.at("in_flow").boolean();
    CanonicalJson channel, identity;
    if (in_flow) {
        work.at("context").at("cpu_transfer").at("group").append_comparison_key(channel.raw);
        if (decode.measured) identity = canonical_json(work_identity(work.materialize()));
    }
    return { std::string(source.at("operation").text()),           in_flow, read_wire_scope(work, decode.trace), std::move(channel), std::move(identity),
             { decode.trace ? source.wire_json() : std::string{} } };
}

ResourceRequest read_resource_request(JsonValue source) {
    const auto pages = [](JsonValue values) {
        std::vector<std::size_t> result;
        for (const auto value : values.array()) result.push_back(nonnegative(value));
        return result;
    };
    const auto & kind = source.at("kind").text();
    if (kind == "declare_resources") {
        const auto & reuse = source.at("page_reuse").text();
        if (reuse != "prepend" && reuse != "deferred_sorted") throw std::invalid_argument("unknown page reuse policy: " + std::string(reuse));
        auto fields = strings(source.at("fields"));
        return DeclareResources{
            { fields.begin(), fields.end() },
            nonnegative(source.at("slots")),
            reuse == "prepend" ? PageReuse::Prepend : PageReuse::DeferredSorted
        };
    }
    if (kind == "state_slots") {
        const auto field = std::string(source.at("field").text());
        const auto & op = source.at("operation").text();
        if (op == "declare") return DeclareSlots{ field, nonnegative(source.at("capacity")) };
        if (op == "available") return AvailableSlots{ field };
        if (op == "allocate") return ReserveSlot{ field };
        if (op == "bind") return BindSlot{ field, nonnegative(source.at("request")), nonnegative(source.at("slot")) };
        if (op == "release") return ReleaseSlot{ field, nonnegative(source.at("slot")) };
        throw std::invalid_argument("unknown state slot operation: " + std::string(op));
    }
    if (kind == "free_slots") return FreeSlotsQuery{};
    if (kind == "capacity") {
        const auto & resource = source.at("resource").text();
        if (resource == "slots") return CapacityQuery::Slots;
        if (resource == "pages") return CapacityQuery::Pages;
        if (resource == "evictable_tokens") return CapacityQuery::EvictableTokens;
        if (resource == "protected_tokens") return CapacityQuery::ProtectedTokens;
        throw std::invalid_argument("unknown capacity resource: " + std::string(resource));
    }
    if (kind == "prefix") {
        const auto & op = source.at("operation").text();
        if (op == "match") return MatchPrefix{ integers(source.at("tokens")) };
        if (op == "insert") return InsertPrefix{ integers(source.at("tokens")), pages(source.at("pages")) };
        if (op == "lock") return LockPrefix{ nonnegative(source.at("node")), source.at("acquire").boolean() };
        if (op == "evict") return EvictPrefix{ source.at("tokens").integer() };
        throw std::invalid_argument("unknown prefix operation: " + std::string(op));
    }
    const auto prefix = [](std::size_t id, JsonValue binding) { return BindPrefix{ id, nonnegative(binding.at("node")), binding.at("tokens").integer() }; };
    if (kind == "slots" || kind == "allocate") {
        AllocateSlots result{ {}, {}, kind == "slots" };
        std::set<std::size_t> members;
        for (const auto & member : source.at("members").array()) {
            const auto id = nonnegative(member.at("request"));
            if (!members.insert(id).second) throw std::invalid_argument("allocation repeats a request");
            result.demands.push_back({ id, result.slots_only ? 0 : member.at("tokens").integer() });
            if (result.slots_only && member.contains("prefix")) result.prefixes.push_back(prefix(id, member.at("prefix")));
        }
        return result;
    }
    if (kind == "bind_prefix") return prefix(nonnegative(source.at("request")), source);
    if (kind == "release_request") return ReleaseRequest{ nonnegative(source.at("request")) };
    if (kind == "release_pages") return ReleasePages{ pages(source.at("pages")) };
    throw std::invalid_argument("unknown resource operation: " + std::string(kind));
}

PeerCallPayload read_payload(std::string_view kind, JsonValue body, const std::string & group, const PeerDecode & decode) {
    if (kind == "action") return read_wire_action(body, group, decode);
    if (kind == "cpu_post") {
        auto key = read_cpu_key(body.at("key"));
        const auto description = body.at("descriptor");
        auto execution = read_cpu_execution(body.at("execution"), decode);
        CpuDescriptor descriptor{ std::string(description.at("dtype").text()),
                                  description.at("elements").integer(),
                                  description.at("element_bytes").integer(),
                                  description.at("receiving").boolean(),
                                  { decode.trace ? description.wire_json() : std::string{} } };
        const auto & operation = execution.operation;
        if ((descriptor.receiving && operation != "recv" && operation != "irecv") || (!descriptor.receiving && operation != "send" && operation != "isend")
            || key.group != description.at("group").text() || key.source != description.at("source").integer()
            || key.target != description.at("target").integer() || key.tag != description.at("tag").integer() || key.source == key.target || key.source < 0
            || key.target < 0 || descriptor.elements < 0 || descriptor.element_bytes <= 0)
            throw std::invalid_argument("CPU post has an inconsistent operation, route or wire geometry");
        return CpuCall{
            CpuPost{ std::move(key), std::move(descriptor), std::move(execution), std::string(body.at("source").text()), std::string(body.at("target").text()) }
        };
    }
    if (kind == "cpu_wait")
        return CpuCall{
            CpuWait{ read_cpu_key(body.at("key")), read_cpu_execution(body.at("execution"), decode) }
        };
    if (kind == "input") {
        const auto context = body.at("context");
        if (!context.is_object()) throw std::invalid_argument("native input read requires its entering logical context");
        const auto deadline = body.at("poll_deadline_ns");
        return ReadInput{ body.at("waiting").boolean(),
                          body.at("in_flow").boolean(),
                          decode.measured ? canonical_object(context.object()) : CanonicalJson{ decode.trace ? context.wire_json() : std::string{} },
                          deadline.is_null() ? std::nullopt : std::optional(deadline.integer()),
                          { decode.trace ? context.wire_json() : std::string{} } };
    }
    if (kind == "wake") return WakeActors{ strings(body.at("groups")) };
    if (kind == "completion_notice") {
        DeclareNotice notice{ nonnegative(body.at("request")), read_notification_key(body.at("notification"), decode.trace), {}, strings(body.at("signals")) };
        for (const auto value : body.at("after").array()) notice.after.push_back(read_notification_key(value, decode.trace));
        return notice;
    }
    if (kind == "action_values") {
        const auto values = body.at("values");
        if (values.object().empty()) throw std::invalid_argument("action values must be a nonempty object");
        return ActionValues{ nonnegative(body.at("boundary")), { values.wire_json() } };
    }
    if (kind == "read_result") {
        const auto result = body.at("result");
        if (!result.is_boolean()) static_cast<void>(result.integer());
        const auto clocks = body.at("clocks");
        static_cast<void>(clocks.array());
        return ReadResult{ nonnegative(body.at("boundary")),
                           { decode.trace ? result.wire_json() : std::string{} },
                           { decode.trace ? clocks.wire_json() : std::string{} } };
    }
    if (kind == "completed") return CheckCompletion{ nonnegative(body.at("boundary")), std::string(body.at("signal").text()) };
    if (kind == "observed_completion") return ObserveCompletion{ nonnegative(body.at("boundary")), nonnegative(body.at("event")) };
    if (kind == "describe")
        return DescribeAction{ std::string(body.at("action").text()),
                               decode.condition(body.at("action").text(), body.at("condition")),
                               read_wire_parameters(body.at("parameters")) };
    if (kind == "protocol") return NativeProtocol{ { decode.trace ? body.at("record").wire_json() : std::string{} } };
    if (kind == "clock") return RequestClock{};
    if (kind == "stopped") return ActorStopped{};
    if (kind == "idle") return ActorIdle{ body.at("waiting").boolean() };
    return ResourceCall{ read_resource_request(body), { decode.trace ? body.wire_json() : std::string{} } };
}

Json cpu_key_document(const CpuMessageKey & key) { return Json::array({ key.group, key.source, key.target, key.tag, key.ordinal }); }

Json notification_document(const NotificationKey & key) {
    return {
        { "group",                                                      key.group },
        {  "name",                                                       key.name },
        {  "work", parse_json(key.record.empty() ? key.work.raw : key.record.raw) }
    };
}

Json configuration_document(const PeerConfigure & configuration) {
    auto result = Json::array();
    for (const auto & instance : configuration.instances) {
        auto groups = Json::array();
        for (const auto & [id, rank] : instance.groups)
            groups.push_back({
                {   "id",   id },
                { "rank", rank }
            });
        const auto & settings = instance.settings;
        result.push_back({
            {       "id",                                                                  instance.id                         },
            {   "groups",                                                                                     std::move(groups) },
            { "settings",
             { { "max_running_requests", settings.max_running_requests },
             { "max_total_tokens", settings.max_total_tokens },
             { "page_size", settings.page_size },
             { "max_prefill_tokens", settings.max_prefill_tokens },
             { "prefill_chunk_tokens", instance.prefill_chunk_tokens },
             { "mixed_batches", instance.mixed_batches },
             { "expert_routes", parse_json(instance.expert_routes.raw) },
             { "microbatch_requests", instance.microbatch_requests ? Json(*instance.microbatch_requests) : Json(nullptr) } }   }
        });
    }
    return result;
}

Json requests_document(std::span<const Request> requests) {
    auto result = Json::array();
    for (const auto & request : requests) {
        Json document{
            {            "id",            request.id },
            {    "arrival_ns",    request.arrival_ns },
            { "prompt_tokens", request.prompt_tokens },
            { "output_tokens", request.output_tokens }
        };
        if (request.prefix_id) document["prefix_id"] = *request.prefix_id;
        result.push_back(std::move(document));
    }
    return result;
}

Json peer_reply_document(const PeerReply & reply) {
    return std::visit(
        [](const auto & value) -> Json {
            using T = std::decay_t<decltype(value)>;
            if constexpr (std::is_same_v<T, std::monostate>) return nullptr;
            else if constexpr (std::is_same_v<T, AdvanceInput>)
                return {
                    {     "kind",      "advance" },
                    {   "now_ns",   value.now_ns },
                    { "arrivals", value.arrivals }
                };
            else if constexpr (std::is_same_v<T, NoticeEvent>)
                return {
                    { "event", value.event }
                };
            else if constexpr (std::is_same_v<T, CpuMessageKey>)
                return {
                    { "key", cpu_key_document(value) }
                };
            else if constexpr (std::is_same_v<T, ResourceReply>) return resource_reply_document(value);
            else if constexpr (std::is_same_v<T, ActionReturned>) {
                auto values = Json::object();
                for (const auto & [name, binding] : value.values)
                    values[name] = {
                        { "identity", binding.identity },
                        {  "version",  binding.version }
                    };
                Json document{
                    { "completed_ns", value.completed_ns },
                    {       "values",  std::move(values) }
                };
                if (value.read_boundary) document["read_boundary"] = *value.read_boundary;
                if (value.observation) document["observation"] = *value.observation;
                return document;
            }
            else if constexpr (std::is_same_v<T, std::map<std::string, TensorLayout>>) {
                auto layouts = Json::object();
                for (const auto & [name, layout] : value)
                    layouts[name] = {
                        { "dtype", layout.dtype },
                        { "shape", layout.shape }
                    };
                return layouts;
            }
            else return value;
        },
        reply);
}

} // namespace

PeerMessage read_peer_message(std::string_view frame, const PeerDecode & decode) {
    const JsonFile document(frame, JsonFile::Input::Wire);
    const auto root = document.root();
    const auto kind = root.at("kind").text();
    if (kind == "control_failure") return PeerFailure{ std::string(root.at("error").text()) };
    if (kind == "waiting") return PeerWaiting{};
    if (kind == "reset_done") return PeerResetDone{};
    if (kind == "ready") return PeerReady{};
    if (kind != "call") throw std::invalid_argument("unknown native peer frame: " + std::string(kind));
    const auto body = root.at("message");
    const auto operation = body.at("kind").text();
    if (operation == "ready") return PeerReady{};
    auto group = std::string(body.at("group").text());
    const auto id = nonnegative(root.at("id"));
    auto payload = read_payload(operation, body, group, decode);
    return PeerCall{ id, std::move(group), root.contains("waiting") && root.at("waiting").boolean(), std::move(payload) };
}

std::string encode_peer_command(const PeerCommand & command) {
    const auto document = std::visit(
        [](const auto & value) -> Json {
            using T = std::decay_t<decltype(value)>;
            if constexpr (std::is_same_v<T, PeerSource>)
                return {
                    {      "kind",                        "source" },
                    { "instances", parse_json(value.instances.raw) }
                };
            if constexpr (std::is_same_v<T, PeerConfigure>)
                return {
                    {           "kind",                                                                                           "configure" },
                    {        "observe",                                                                                         value.observe },
                    { "clock_epoch_ns",                                                                                control_clock_epoch_ns },
                    {      "instances",                                                                         configuration_document(value) },
                    {       "workload", { { "requests", requests_document(value.requests) }, { "prefixes", parse_json(value.prefixes.raw) } } }
                };
            if constexpr (std::is_same_v<T, PeerTurn>) {
                Json turn{
                    { "kind",     "turn" },
                    { "next", value.next }
                };
                if (value.reply) {
                    turn["reply"] = value.reply->first;
                    turn["result"] = peer_reply_document(value.reply->second);
                }
                return turn;
            }
            if constexpr (std::is_same_v<T, PeerShutdown>)
                return {
                    { "kind", "shutdown" }
                };
            if constexpr (std::is_same_v<T, PeerReset>)
                return {
                    { "kind", "reset" }
                };
            if constexpr (std::is_same_v<T, PeerClose>)
                return {
                    { "kind", "close" }
                };
        },
        command);
    return document.dump() + '\n';
}

CanonicalJson configuration_record(const PeerConfigure & configuration) { return { configuration_document(configuration).dump() }; }
CanonicalJson requests_record(std::span<const Request> requests) { return { requests_document(requests).dump() }; }
CanonicalJson input_record(const InputReadKey & key, const CanonicalJson & record) {
    return {
        Json{ { "instance", key.instance }, { "context", parse_json(record.empty() ? key.context.raw : record.raw) }, { "received", key.received } }
        .dump()
    };
}
CanonicalJson notification_record(const NotificationKey & key) { return { notification_document(key).dump() }; }
CanonicalJson resource_record(const ResourceReply & reply) { return { resource_reply_document(reply).dump() }; }
CanonicalJson outputs_record(std::span<const ActionOutput> outputs) { return { Json{ { "outputs", action_outputs_document(outputs) } }.dump() }; }

std::shared_ptr<const ScopeBindings> cpu_binding(const CpuMessageKey & key, const CpuDescriptor & descriptor, const CpuExecution & execution) {
    return read_scope_bindings({
        { "cpu_protocol",
         { { "key", cpu_key_document(key) }, { "descriptor", parse_json(descriptor.record.raw) }, { "execution", parse_json(execution.record.raw) } } }
    });
}

CanonicalJson cpu_record(CpuPhase phase, std::size_t rank, const CpuMessageKey & key, std::optional<std::size_t> event, const CpuExecution * execution,
                         const CpuDescriptor * descriptor, std::span<const std::size_t> prerequisites, ServiceDuration service) {
    constexpr std::array phases{ "post", "readiness", "ready", "consumed" };
    Json result{
        { "phase", phases[static_cast<std::size_t>(phase)] },
        {  "rank",                                    rank },
        {   "key",                   cpu_key_document(key) },
        { "event",    event ? Json(*event) : Json(nullptr) }
    };
    if (execution) result["execution"] = parse_json(execution->record.raw);
    if (descriptor) result["descriptor"] = parse_json(descriptor->record.raw);
    if (phase == CpuPhase::Ready) {
        result["prerequisites"] = std::vector<std::size_t>(prerequisites.begin(), prerequisites.end());
        result["service_ns"] = service ? Json(*service) : Json(nullptr);
    }
    return { result.dump() };
}

ActionRuntimeInputs read_action_work(const nlohmann::json & source) { return read_wire_work(JsonValue(source), true, false); }

nlohmann::json timing_document(const TimingSummary & timing, const ServiceCosts & costs) {
    return std::visit(
        [&](const auto & info) -> nlohmann::json {
            using T = std::decay_t<decltype(info)>;
            if constexpr (std::is_same_v<T, MeasuredTimingSummary>) {
                return {
                    {      "duration_basis",         info.basis },
                    {   "timed_invocations",   info.invocations },
                    {   "timed_input_reads",   info.input_reads },
                    { "timed_notifications", info.notifications },
                    { "timed_cpu_transfers",     info.transfers },
                    {        "timing_scope",         info.scope }
                };
            }
            else if constexpr (std::is_same_v<T, GivenTimingSummary>) {
                return {
                    { "duration_basis", "uniform_given_work_ns" },
                    {  "given_work_ns",            info.work_ns }
                };
            }
            else {
                return {
                    { "duration_basis", "independent_service_costs" },
                    { "cost_queries", info.queries },
                    { "cost_query_ns", info.query_ns },
                    { "extrapolation", ledger_document(costs.library(), info.extrapolation) }
                };
            }
        },
        timing);
}

nlohmann::json cpu_summary_document(const CpuProtocolSummary & cpu) {
    return {
        { "service_intervals", cpu.service_intervals },
        {   "ready_endpoints",   cpu.ready_endpoints },
        {      "consumptions",      cpu.consumptions },
        {      "timing_basis",      cpu.timing_basis }
    };
}

} // namespace prologue
