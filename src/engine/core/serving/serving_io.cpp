#include "core/serving/serving_io.hpp"

#include <functional>
#include <utility>

#include "core/contracts/json_io.hpp"
#include "core/graph/graph_io.hpp"
#include "core/performance/performance_io.hpp"
#include "core/serving/controller/cpu_messages.hpp"
#include "core/serving/session.hpp"

namespace prologue {

using Json = nlohmann::json;

Json invocation_bindings_document(const InvocationBindings & bindings) {
    if (bindings.empty()) return Json::object();
    return {
        { "transport_order", *bindings.transport_order }
    };
}

Json serving_result_document(const ServingResult & result) {
    auto outputs = json_array(result.outputs, [](const auto & output) -> Json {
        return {
            {          "request",          output.request },
            { "generated_tokens", output.generated_tokens },
            {         "finished",         output.finished },
            {          "time_ns",          output.time_ns }
        };
    });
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

namespace {

Json action_outputs_document(std::span<const ActionOutput> outputs) {
    return json_array(outputs, [](const auto & output) -> Json {
        return {
            {          "request",          output.request },
            { "generated_tokens", output.generated_tokens },
            {         "finished",         output.finished },
            {     "emits_output",     output.emits_output }
        };
    });
}

TimeWindow read_window(const Json & record) { return { record.at("begin_ns").get<std::int64_t>(), record.at("end_ns").get<std::int64_t>() }; }

std::size_t input_index(const Json & value, std::string_view label) { return static_cast<std::size_t>(read_nonnegative_integer(value, label)); }

SemanticTiming read_semantic_timing(const Json & step) {
    SemanticTiming result;
    const auto & service = step.at("service_ns");
    if (!service.is_null()) result.service = read_nonnegative_integer(service, "execution service");
    for (const auto & row : step.at("boundaries")) {
        const auto & port = row.at("at");
        NamedBoundary name{ port.at("port").get<std::string>(), direction_kind(port.at("direction").get_ref<const std::string &>()) };
        result.boundaries.emplace(std::move(name), read_window(row.at("window")));
    }
    return result;
}

MeasuredActionTiming read_action_timing(const Json & step, std::size_t layouts) {
    MeasuredActionTiming measured{ input_index(step.at("layout"), "layout index"), {}, {} };
    if (measured.layout >= layouts) throw std::invalid_argument("measured action requires a valid layout index");

    for (const auto & row : step.at("endpoints").get_ref<const Json::array_t &>()) {
        const auto event = input_index(row[0], "source event");
        std::optional<TimeWindow> window;
        if (!row[1].is_null()) {
            const auto ns = read_nonnegative_integer(row[1], "measured endpoint");
            window = TimeWindow{ ns, ns };
        }
        measured.endpoints.emplace_back(event, window);
    }
    for (const auto & row : step.at("services"))
        measured.services.emplace_back(input_index(row.at(0), "begin endpoint"), input_index(row.at(1), "end endpoint"));
    return measured;
}

Json work_identity(const Json & work) {
    auto members = work.value("members", Json::array());
    for (auto & member : members) member.erase("slot");
    return {
        { "members", std::move(members) },
        { "context", work.at("context") },
        { "callers", work.value("callers", Json::array()) },
        { "continuation", work.value("continuation", Json()) },
        { "observation_context", work.value("observation_context", Json()) }
    };
}
} // namespace

MeasuredGraphLayout measured_graph_layout(const CoarseGraph & graph) {
    auto layout = action_layout(graph);
    return { canonical_json(layout.identity), std::move(layout.events) };
}

namespace {

NotificationKey read_notification_key(JsonValue value, bool trace = false) {
    const auto group = value.at("group").text();
    const auto name = value.at("name").text();
    const auto work = value.at("work");
    const auto fields = work.object();
    return { std::string(group), std::string(name), canonical_object(fields), { trace ? work.wire_json() : std::string{} } };
}
} // namespace

InvocationBindings read_invocation_bindings(JsonValue source) {
    const auto fields = source.object();
    if (fields.empty()) return {};
    std::vector<std::string> order;
    for (const auto entry : fields.at("transport_order").array()) order.emplace_back(entry.text());
    return { std::move(order) };
}

MeasuredInputs read_execution_inputs(const Json & source) {
    MeasuredInputs result;
    const auto & contexts = source.at("context_values").get_ref<const Json::array_t &>();
    if (source.contains("layouts")) {
        const auto & layouts = source.at("layouts").get_ref<const Json::array_t &>();
        for (const auto & layout : layouts) result.layouts.push_back(canonical_json(layout));
    }
    for (const auto & [group, actor] : source.at("actors").get_ref<const Json::object_t &>()) {
        auto & steps = result.actors[group];
        for (const auto & step : actor.at("steps").get_ref<const Json::array_t &>()) {
            const auto & operation = step.at("operation").get_ref<const std::string &>();
            auto identity = step.at("identity");
            ContextValues::substitute(identity, [&](const auto & index) -> Json { return contexts.at(input_index(index, "context reference")); });
            const auto & reference = step.at("source");
            CanonicalJson provenance{ reference.dump() };

            if (operation == "action") {
                auto timing = read_action_timing(step, result.layouts.size());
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
                    read_semantic_timing(step)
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

    for (const auto & record : source.at("notifications"))
        result.notifications.emplace(read_notification_key(JsonValue(record.at("identity"))), read_window(record.at("window")));
    for (const auto & record : source.at("transfers")) {
        std::vector<InputPosition> positions;
        for (const auto & post : record.at("posts"))
            positions.push_back({ post.at("group").get<std::string>(), input_index(post.at("step"), "CPU post step") });
        std::ranges::sort(positions);
        const auto & ready = record.at("ready");
        result.transfers.emplace(std::move(positions), std::array{ read_window(ready.at("send")), read_window(ready.at("receive")) });
    }
    return result;
}

std::vector<IngressRound> read_ingress(const Json & ingress, std::span<const Request> requests) {
    std::vector<IngressRound> rounds;
    std::map<std::string, std::size_t> identities;
    for (std::size_t index = 0; index < requests.size(); ++index) identities.emplace(requests[index].id, index);
    for (const auto & record : ingress) {
        auto & round = rounds.emplace_back(record.at("time_ns").get<std::int64_t>(), std::vector<std::size_t>{});
        for (const auto & name : record.at("requests")) round.requests.push_back(identities.at(name.get_ref<const std::string &>()));
    }
    return rounds;
}

namespace {

std::size_t nonnegative(JsonValue value) { return static_cast<std::size_t>(value.integer()); }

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

ActionRuntimeInputs read_wire_work(JsonValue source, bool full, bool measured) {
    ActionRuntimeInputs inputs;
    inputs.scope = read_scope_work(source, full);
    if (measured) inputs.identity = canonical_json(work_identity(source.materialize()));
    if (source.contains("batch") && !source.at("batch").is_null()) inputs.batch = nonnegative(source.at("batch"));
    const auto fields = [&](std::string_view key, auto & target, auto decode) {
        if (source.contains(key))
            for (const auto & [name, value] : source.at(key).object()) target.emplace(name, std::invoke(decode, value));
    };
    const auto live = [&](std::string_view key, auto & target, auto decode) {
        if (source.contains(key))
            for (const auto value : source.at(key).array()) target.emplace(std::invoke(decode, value));
    };
    live("live_batches", inputs.live_batches, nonnegative);
    live("live_values", inputs.live_values, &JsonValue::text);
    live("live_signals", inputs.live_signals, &JsonValue::text);
    fields("pools", inputs.pools, &JsonValue::text);
    fields("signals", inputs.signals, &JsonValue::text);
    if (source.contains("bindings")) inputs.bindings = read_invocation_bindings(source.at("bindings"));
    if (source.contains("transfer")) {
        const auto route = source.at("transfer");
        inputs.transfer = TransferRoute{ std::string(route.at("channel").text()), integers(route.at("members")) };
    }

    fields("expert_traffic", inputs.expert_traffic, [](JsonValue rows) { return PeerRows{ integers(rows.at("send")), integers(rows.at("receive")) }; });
    const auto storage = [](JsonValue value) { return StorageBinding{ std::string(value.at("identity").text()), value.at("version").integer() }; };
    fields("values", inputs.values, storage);
    fields("allocations", inputs.allocations, storage);
    return inputs;
}

ServingAction read_wire_action(JsonValue source, const std::string & group, const PeerDecode & decode) {
    const auto name = source.at("action").text();
    const auto condition = source.at("condition");
    const auto work = source.at("work");
    ServingAction result{
        { group, 0 },
        std::string(name),
        decode.condition(name, condition),
        { condition.wire_json() },
        read_parameters(source.at("parameters")),
        read_wire_work(work, decode.trace || decode.measured, decode.measured),
        {}
    };
    for (const auto output : source.at("outputs").array()) {
        result.outputs.push_back({ nonnegative(output.at("request")),
                                   output.at("generated_tokens").integer(),
                                   output.at("finished").boolean(),
                                   output.at("emits_output").boolean() });
    }
    return result;
}

CpuMessageKey read_cpu_key(JsonValue source) {
    return { std::string(source.at(0).text()), source.at(1).integer(), source.at(2).integer(), source.at(3).integer(), source.at(4).integer() };
}

CpuExecution read_cpu_execution(JsonValue source, const PeerDecode & decode) {
    const auto work = source.at("work");
    const auto in_flow = source.at("in_flow").boolean();
    CanonicalJson channel, identity;
    if (in_flow) {
        work.at("context").at("cpu_transfer").at("group").append_comparison_key(channel.raw);
        if (decode.measured) identity = canonical_json(work_identity(work.materialize()));
    }
    return { std::string(source.at("operation").text()),           in_flow, read_scope_work(work, decode.trace), std::move(channel), std::move(identity),
             { decode.trace ? source.wire_json() : std::string{} } };
}

ResourceRequest read_resource_request(JsonValue source) {
    const auto pages = [](JsonValue values) {
        std::vector<std::size_t> result;
        for (const auto value : values.array()) result.push_back(nonnegative(value));
        return result;
    };
    const auto kind = source.at("kind").text();
    if (kind == "declare_resources") {
        const auto reuse = source.at("page_reuse").text();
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
        const auto op = source.at("operation").text();
        if (op == "declare") return DeclareSlots{ field, nonnegative(source.at("capacity")) };
        if (op == "available") return AvailableSlots{ field };
        if (op == "allocate") return ReserveSlot{ field };
        if (op == "bind") return BindSlot{ field, nonnegative(source.at("request")), nonnegative(source.at("slot")) };
        if (op == "release") return ReleaseSlot{ field, nonnegative(source.at("slot")) };
        throw std::invalid_argument("unknown state slot operation: " + std::string(op));
    }

    if (kind == "free_slots") return FreeSlotsQuery{};
    if (kind == "capacity") {
        const auto resource = source.at("resource").text();
        if (resource == "slots") return CapacityQuery::Slots;
        if (resource == "pages") return CapacityQuery::Pages;
        if (resource == "evictable_tokens") return CapacityQuery::EvictableTokens;
        if (resource == "protected_tokens") return CapacityQuery::ProtectedTokens;
        throw std::invalid_argument("unknown capacity resource: " + std::string(resource));
    }
    if (kind == "prefix") {
        const auto op = source.at("operation").text();
        if (op == "match") return MatchPrefix{ integers(source.at("tokens")) };
        if (op == "insert") return InsertPrefix{ integers(source.at("tokens")), pages(source.at("pages")) };
        if (op == "lock") return LockPrefix{ nonnegative(source.at("node")), source.at("acquire").boolean() };
        if (op == "evict") return EvictPrefix{ source.at("tokens").integer() };
        throw std::invalid_argument("unknown prefix operation: " + std::string(op));
    }

    const auto prefix = [](std::size_t id, JsonValue binding) { return BindPrefix{ id, nonnegative(binding.at("node")), binding.at("tokens").integer() }; };
    if (kind == "slots" || kind == "allocate") {
        AllocateSlots result{ {}, {}, kind == "slots" };
        for (const auto & member : source.at("members").array()) {
            const auto id = nonnegative(member.at("request"));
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
        const auto description = body.at("descriptor");
        return CpuCall{
            CpuPost{ read_cpu_key(body.at("key")),
                    { std::string(description.at("dtype").text()),
                       description.at("elements").integer(),
                       description.at("element_bytes").integer(),
                       description.at("receiving").boolean(),
                       { decode.trace ? description.wire_json() : std::string{} } },
                    read_cpu_execution(body.at("execution"), decode) }
        };
    }
    if (kind == "cpu_wait")
        return CpuCall{
            CpuWait{ read_cpu_key(body.at("key")), read_cpu_execution(body.at("execution"), decode) }
        };

    if (kind == "input") {
        const auto context = body.at("context");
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
        return ActionValues{ nonnegative(body.at("boundary")), { values.wire_json() } };
    }
    if (kind == "read_result")
        return ReadResult{ { decode.trace ? body.at("result").wire_json() : std::string{} }, { decode.trace ? body.at("clocks").wire_json() : std::string{} } };

    if (kind == "completed") return CheckCompletion{ std::string(body.at("signal").text()) };
    if (kind == "observed_completion") return ObserveCompletion{ nonnegative(body.at("event")) };
    if (kind == "describe")
        return DescribeAction{ std::string(body.at("action").text()),
                               decode.condition(body.at("action").text(), body.at("condition")),
                               read_parameters(body.at("parameters")) };
    if (kind == "protocol") return NativeProtocol{ { decode.trace ? body.at("record").wire_json() : std::string{} } };
    if (kind == "clock") return RequestClock{};
    if (kind == "stopped") return ActorStopped{};
    if (kind == "idle") return ActorIdle{ body.at("waiting").boolean() };
    return ResourceCall{ read_resource_request(body) };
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
    return json_array(configuration.instances, [](const auto & instance) -> Json {
        auto groups = json_array(instance.groups, [](const auto & participant) -> Json {
            const auto & [id, rank] = participant;
            return {
                {   "id",   id },
                { "rank", rank }
            };
        });
        const auto & settings = instance.settings;
        return {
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
        };
    });
}

Json requests_document(std::span<const Request> requests) {
    return json_array(requests, [](const Request & request) {
        Json document{
            {            "id",            request.id },
            {    "arrival_ns",    request.arrival_ns },
            { "prompt_tokens", request.prompt_tokens },
            { "output_tokens", request.output_tokens }
        };
        if (request.prefix_id) document["prefix_id"] = *request.prefix_id;
        return document;
    });
}

Json resource_reply_document(const ResourceReply & reply) {
    return std::visit(Overloaded{ [](std::monostate) -> Json { return nullptr; },
                                  [](const MatchedPrefix & value) -> Json {
                                      return {
                                          {  "node",                                                     value.match.node },
                                          { "pages",                                                          value.pages },
                                          { "split", { value.match.split.prefix_tokens, value.match.split.suffix_tokens } }
                                      };
                                  },
                                  [](const PrefixInsertion & value) -> Json {
                                      return {
                                          {            "node",                                               value.node },
                                          { "existing_tokens",                                    value.existing_tokens },
                                          {           "split", { value.split.prefix_tokens, value.split.suffix_tokens } }
                                      };
                                  },

                                  [](const AllocatedSlots & value) -> Json {
                                      auto members = Json::array();
                                      for (const auto & row : value.members)
                                          members.push_back({
                                              {      "slot",      row.slot },
                                              { "new_pages", row.new_pages },
                                              {   "indices",   row.indices }
                                          });
                                      if (value.slots_only) return members;
                                      Json ordering;
                                      if (value.ordering)
                                          ordering = {
                                              {    "ready_pages",    value.ordering->ready_pages },
                                              { "released_pages", value.ordering->released_pages }
                                          };

                                      return {
                                          {  "members",  std::move(members) },
                                          { "ordering", std::move(ordering) }
                                      };
                                  },
                                  [](const auto & value) -> Json { return value; } },
                      reply);
}

Json peer_reply_document(const PeerReply & reply) {
    return std::visit(Overloaded{ [](std::monostate) -> Json { return nullptr; },
                                  [](const AdvanceInput & value) -> Json {
                                      return {
                                          {     "kind",      "advance" },
                                          {   "now_ns",   value.now_ns },
                                          { "arrivals", value.arrivals }
                                      };
                                  },
                                  [](NoticeEvent value) -> Json {
                                      return Json::object({
                                          { "event", value.event }
                                      });
                                  },
                                  [](const CpuMessageKey & value) {
                                      return Json::object({
                                          { "key", cpu_key_document(value) }
                                      });
                                  },
                                  [](const ResourceReply & value) { return resource_reply_document(value); },
                                  [](const ActionReturned & value) -> Json {
                                      auto values = Json::object();
                                      for (const auto & [name, binding] : value.values)
                                          values[name] = {
                                              { "identity", binding.identity },
                                              {  "version",  binding.version }
                                          };

                                      Json result{
                                          { "completed_ns", value.completed_ns },
                                          {       "values",  std::move(values) }
                                      };
                                      if (value.read_boundary) result["read_boundary"] = *value.read_boundary;
                                      if (value.observation) result["observation"] = *value.observation;
                                      return result;
                                  },
                                  [](const std::map<std::string, TensorLayout> & value) -> Json {
                                      auto layouts = Json::object();
                                      for (const auto & [name, layout] : value)
                                          layouts[name] = {
                                              { "dtype", layout.dtype },
                                              { "shape", layout.shape }
                                          };
                                      return layouts;
                                  },
                                  [](const auto & value) -> Json { return value; } },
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
    const auto document =
        std::visit(Overloaded{ [](const PeerSource & value) -> Json {
                                  return {
                                      {      "kind",                        "source" },
                                      { "instances", parse_json(value.instances.raw) }
                                  };
                              },
                               [](const PeerConfigure & value) -> Json {
                                   return {
                                       {           "kind",                                                                                           "configure" },
                                       {        "observe",                                                                                         value.observe },
                                       { "clock_epoch_ns",                                                                                control_clock_epoch_ns },
                                       {      "instances",                                                                         configuration_document(value) },
                                       {       "workload", { { "requests", requests_document(value.requests) }, { "prefixes", parse_json(value.prefixes.raw) } } }
                                   };
                               },
                               [](const PeerTurn & value) -> Json {
                                   Json result{
                                       { "kind",     "turn" },
                                       { "next", value.next }
                                   };
                                   if (value.reply) {
                                       result["reply"] = value.reply->first;
                                       result["result"] = peer_reply_document(value.reply->second);
                                   }

                                   return result;
                               },
                               [](PeerShutdown) {
                                   return Json::object({
                                       { "kind", "shutdown" }
                                   });
                               },
                               [](PeerReset) {
                                   return Json::object({
                                       { "kind", "reset" }
                                   });
                               },
                               [](PeerClose) {
                                   return Json::object({
                                       { "kind", "close" }
                                   });
                               } },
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

Json timing_document(const TimingSummary & timing, const ServiceCosts & costs) {
    return std::visit(Overloaded{ [](const MeasuredTimingSummary & info) -> Json {
                                     return {
                                         {      "duration_basis",         info.basis },
                                         {   "timed_invocations",   info.invocations },
                                         {   "timed_input_reads",   info.input_reads },
                                         { "timed_notifications", info.notifications },
                                         { "timed_cpu_transfers",     info.transfers },
                                         {        "timing_scope",         info.scope }
                                     };
                                 },
                                  [](const GivenTimingSummary & info) -> Json {
                                      return {
                                          { "duration_basis", "uniform_given_work_ns" },
                                          {  "given_work_ns",            info.work_ns }
                                      };
                                  },
                                  [&](const ModeledTimingSummary & info) -> Json {
                                      return {
                                          { "duration_basis", "independent_service_costs" },
                                          { "cost_queries", info.queries },
                                          { "cost_query_ns", info.query_ns },
                                          { "extrapolation", ledger_document(costs.library(), info.extrapolation) }
                                      };
                                  } },
                      timing);
}

Json cpu_summary_document(const CpuProtocolSummary & cpu) {
    return {
        { "service_intervals", cpu.service_intervals },
        {   "ready_endpoints",   cpu.ready_endpoints },
        {      "consumptions",      cpu.consumptions },
        {      "timing_basis",      cpu.timing_basis }
    };
}
} // namespace prologue
