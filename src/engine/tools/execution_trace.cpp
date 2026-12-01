#include "tools/execution_trace.hpp"

#include <algorithm>
#include <cmath>
#include <utility>
#include <vector>

#include "core/contracts/checked_duration.hpp"
#include "core/legacy/result_bridge.hpp"
#include "core/legacy/context_values.hpp"
#include "core/legacy/json_io.hpp"
#include "core/graph/graph.hpp"
#include "core/serving/resources/kv_pool.hpp"

namespace prologue {

ExecutionTrace::ExecutionTrace(const std::filesystem::path & path) : records_(path) {}

namespace {

std::size_t context_size(const nlohmann::json & value) {
    const auto encoded = canonical_utf8(structured_json(value));
    if (!encoded) throw DiagnosticError(encoded.error());
    return encoded->size();
}

} // namespace

bool ExecutionTrace::ContextOrder::operator()(const nlohmann::json & left, const nlohmann::json & right) const {
    using Json = nlohmann::json;

    // Preserve JSON representations such as 1, 1.0 and -0.0. Positive signed and unsigned integers print identically.
    const auto type = [](const Json & value) {
        return value.type() == Json::value_t::number_integer && value.get<std::int64_t>() >= 0 ? Json::value_t::number_unsigned : value.type();
    };
    const auto kind = type(left);
    if (kind != type(right)) return std::to_underlying(kind) < std::to_underlying(type(right));
    if (kind == Json::value_t::number_unsigned) return left.get<std::uint64_t>() < right.get<std::uint64_t>();
    if (left.is_array()) return std::ranges::lexicographical_compare(left, right, *this);
    if (left.is_object()) {
        const auto member_less = [this](const auto & a, const auto & b) {
            return a.first != b.first ? a.first < b.first : (*this)(a.second, b.second);
        };
        return std::ranges::lexicographical_compare(left.get_ref<const Json::object_t &>(), right.get_ref<const Json::object_t &>(), member_less);
    }
    if (left.is_number_float() && left == 0 && right == 0)
        return std::signbit(left.get<double>()) && !std::signbit(right.get<double>());
    return left < right;
}

void ExecutionTrace::prepare_contexts(const std::set<nlohmann::json, ContextOrder> & record_values) {
    std::size_t record_bytes = 0, extra_bytes = 0, extra_values = 0;
    for (const auto & value : record_values) {
        const auto size = context_size(value);
        if (size > max_context_bytes - record_bytes)
            throw std::length_error("execution trace record exceeds context byte budget");
        record_bytes += size;
        if (!context_indices_.contains(value)) {
            ++extra_values;
            extra_bytes += size;
        }
    }
    if (record_values.size() > max_context_entries)
        throw std::length_error("execution trace record exceeds context entry budget");
    if (extra_values > max_context_entries - context_indices_.size() || extra_bytes > max_context_bytes - context_bytes_) {
        const auto next = unwrap_or_throw(checked_add(generation_, 1, "/trace/generation"));
        record(nlohmann::json{{"kind", "context_retire"}, {"generation", generation_}});
        generation_ = next;
        context_indices_.clear();
        context_bytes_ = 0;
    }
}

nlohmann::json ExecutionTrace::context_value(const nlohmann::json & value) {
    if (const auto found = context_indices_.find(value); found != context_indices_.end())
        return {{"context_ref", found->second}};
    const auto id = next_context_;
    next_context_ = unwrap_or_throw(checked_add(next_context_, 1, "/trace/id"));
    context_bytes_ += context_size(value);
    context_indices_.emplace(value, id);
    record({{"kind", "context_def"}, {"id", id}, {"generation", generation_}, {"value", value}});
    return {{"context_ref", id}};
}

nlohmann::json service_estimates(const GraphTiming & timing) {
    auto durations = nlohmann::json::array();
    for (const auto duration : timing.work_ns) durations.push_back(duration ? nlohmann::json(*duration) : nullptr);

    nlohmann::json result{{ "work_ns", std::move(durations) }};
    if (!timing.model_bindings.empty()) {
        auto & bindings = result["model_bindings"] = nlohmann::json::array();
        for (const auto binding : timing.model_bindings) bindings.push_back(binding ? nlohmann::json(*binding) : nullptr);
    }
    return result;
}

nlohmann::json ExecutionTrace::encode_graph(const CoarseGraph & graph) {
    auto document = legacy_json(graph.document(false));
    std::set<nlohmann::json, ContextOrder> contexts;
    for (const auto & scope : document.at("scopes")) {
        ContextValues::visit(scope.at("work"), [&](const auto & value) { contexts.insert(value); });
    }
    prepare_contexts(contexts);
    for (auto & scope : document.at("scopes")) {
        ContextValues::encode(scope.at("work"), [this](const auto & value) { return context_value(value); });
    }
    return document;
}

void ExecutionTrace::inserted(const CoarseGraph & graph, std::span<const std::size_t> events, const GraphTiming & timing, std::int64_t time_ns) {
    auto document = encode_graph(graph);
    auto record = service_estimates(timing);
    record["kind"] = "graph";
    record["time_ns"] = time_ns;
    record["graph"] = std::move(document);
    record["event_ids"] = events;
    this->record(record);
}

void ExecutionTrace::rejected_layout(const CoarseGraph & graph, std::string_view group, std::size_t step) {
    // This action has no timeline events. Preserve its own graph for comparison with the witnessed native call.
    record(nlohmann::json{{ "kind", "rejected_layout" }, { "group", group }, { "step", step }, { "graph", encode_graph(graph) }});
}

void ExecutionTrace::connected(std::size_t source, std::size_t target, Relation relation, std::int64_t delay_ns,
                               std::optional<std::size_t> activation) {
    nlohmann::json record{
        {     "kind",                  "edge" },
        {   "source",                  source },
        {   "target",                  target },
        { "relation", relation_name(relation) },
        { "delay_ns",                delay_ns }
    };
    if (activation) record["activation"] = *activation;
    this->record(record);
}

void ExecutionTrace::activated(std::size_t event, std::int64_t time_ns) {
    record(nlohmann::json{
        { "kind", "activation" }, { "event", event }, { "time_ns", time_ns }
    });
}

void ExecutionTrace::completed(std::size_t event, std::int64_t time_ns) {
    record(nlohmann::json{
        {    "kind", "completion" },
        {   "event",        event },
        { "time_ns",      time_ns }
    });
}

void ExecutionTrace::conditioned(const BoundaryCondition & condition) {
    nlohmann::json record{
        { "kind", condition.window ? "boundary_time" : "logical_boundary" },
        { "event", condition.event }
    };
    if (condition.window) {
        record["begin_ns"] = condition.window->begin_ns;
        record["end_ns"] = condition.window->end_ns;
    }
    if (condition.source_event) record["source_event"] = *condition.source_event;
    this->record(record);
}

void ExecutionTrace::initialized(const nlohmann::json & instances, const nlohmann::json & requests, std::int64_t clock_epoch_ns) {

    // Request indices in resource operations resolve through this input order, not through graph event numbers.
    record(nlohmann::json{
        {      "kind", "resources" },
        { "instances",   instances },
        {  "requests",    requests },
        { "clock_epoch_ns", clock_epoch_ns }
    });
}

void ExecutionTrace::applied(std::string_view group, const nlohmann::json & operation, const nlohmann::json & result, const ResourceChanges & changes,
                             std::int64_t time_ns) {
    record(nlohmann::json{
        {           "kind",             "resource" },
        {          "group",                  group },
        {        "time_ns",                time_ns },
        {      "operation",              operation },
        {         "result",                 result },
        { "returned_pages", changes.returned_pages },
        { "returned_slots", changes.returned_slots },
        { "returned_fields", changes.returned_fields },
        { "capacity_increased", changes.capacity_increased }
    });
}

void ExecutionTrace::condition_used(std::string_view group, std::size_t step, std::string_view operation, const nlohmann::json & source) {

    // The observed graph or input read already owns the actual work identity.
    record(nlohmann::json{
        { "kind", "condition_used" }, { "group", group }, { "step", step }, { "operation", operation },
        { "source", source }
    });
}

void ExecutionTrace::observed_values(std::string_view group, std::size_t boundary, const nlohmann::json & values, std::int64_t time_ns) {
    record(nlohmann::json{
        { "kind", "action_values" }, { "group", group }, { "boundary", boundary }, { "values", values }, { "time_ns", time_ns }
    });
}

void ExecutionTrace::native_protocol(std::string_view group, const nlohmann::json & message, std::int64_t time_ns) {
    record(nlohmann::json{
        { "kind", "native_protocol" }, { "group", group }, { "record", message }, { "time_ns", time_ns }
    });
}

void ExecutionTrace::queried(std::string_view group, std::size_t boundary, const nlohmann::json & result,
                                    const nlohmann::json & clocks, std::int64_t time_ns) {
    record(nlohmann::json{
        { "kind", "state_query" }, { "group", group }, { "boundary", boundary }, { "result", result }, { "time_ns", time_ns },
        { "completion_reads", completion_reads_[boundary] }, { "clocks", clocks }
    });
    completion_reads_.erase(boundary);
}

void ExecutionTrace::completion_read(std::string_view group, std::size_t boundary, std::string_view signal, std::size_t event,
                                    bool result, std::int64_t time_ns) {

    // Emit at the read itself: a later query result cannot reconstruct completion order at equal timestamps.
    record(nlohmann::json{
        { "kind", "completion_read" }, { "group", group }, { "boundary", boundary }, { "signal", signal },
        { "event", event }, { "result", result }, { "time_ns", time_ns }
    });
    ++completion_reads_[boundary];
}

void ExecutionTrace::notification_declared(const nlohmann::json & identity, std::size_t event) {
    record(nlohmann::json{
        { "kind", "notification_declared" }, { "identity", identity }, { "event", event }
    });
}

void ExecutionTrace::notification_ready(const nlohmann::json & identity, std::size_t event,
                                       std::span<const std::size_t> prerequisites, std::int64_t time_ns) {
    record(nlohmann::json{
        { "kind", "notification_ready" }, { "identity", identity }, { "event", event }, { "time_ns", time_ns },
        { "prerequisites", std::vector<std::size_t>(prerequisites.begin(), prerequisites.end()) }
    });
}

void ExecutionTrace::input_read(const nlohmann::json & identity, std::span<const std::size_t> requests, bool in_flow,
                                std::int64_t time_ns, std::optional<std::int64_t> poll_deadline_ns) {
    std::set<nlohmann::json, ContextOrder> contexts;
    ContextValues::visit(identity, [&](const auto & value) { contexts.insert(value); });
    prepare_contexts(contexts);
    auto observed = identity;
    ContextValues::encode(observed, [this](const auto & value) { return context_value(value); });
    record(nlohmann::json{
        { "kind", "input_read" }, { "identity", std::move(observed) }, { "time_ns", time_ns }, { "in_flow", in_flow },
        { "poll_deadline_ns", poll_deadline_ns ? nlohmann::json(*poll_deadline_ns) : nullptr },
        { "request_indices", std::vector<std::size_t>(requests.begin(), requests.end()) }
    });
}

void ExecutionTrace::state_bound(std::size_t invocation, std::string_view pool, std::string_view field, std::string_view request, std::size_t slot) {
    record(nlohmann::json{
        { "kind", "state_binding" }, { "invocation", invocation }, { "pool", pool }, { "field", field }, { "request", request }, { "slot", slot }
    });
}

void ExecutionTrace::bound(std::size_t invocation, std::string_view pool, std::string_view request, std::optional<std::size_t> slot, std::int64_t begin,
                           std::span<const KvPageRange> ranges) {
    auto pages = nlohmann::json::array();
    for (const auto & range : ranges) pages.push_back({ range.page, range.begin, range.end });
    record(nlohmann::json{
        {       "kind",                                       "binding" },
        { "invocation",                                      invocation },
        {       "pool",                                            pool },
        {    "request",                                         request },
        {       "slot", slot ? nlohmann::json(*slot) : nlohmann::json() },
        {      "begin",                                           begin },
        {     "ranges",                                           pages }
    });
}

void ExecutionTrace::finish() {
    records_.write({{"kind", "end"}});
}

} // namespace prologue
