#include "tools/execution_trace.hpp"

#include <set>
#include <utility>
#include <vector>

#include "core/contracts/checked_duration.hpp"
#include "core/contracts/context_values.hpp"
#include "core/graph/graph.hpp"
#include "core/serving/resources/kv_pool.hpp"

namespace prologue {

void ExecutionTrace::record(const StructuredValue & value) {
    if (failure_ || completeness_) return;
    if (auto added = records_.append(value); !added) failure_ = std::move(added.error());
}

void ExecutionTrace::encode_contexts(std::span<StructuredValue * const> frames) {
    if (failure_) return;
    std::set<std::string> record_values;
    std::size_t record_bytes = 0, extra_bytes = 0, extra_values = 0;
    for (const auto * frame : frames) {
        ContextValues::visit(*frame, [&](const auto & value) {
            if (failure_) return;
            auto key = wire_json(value);
            if (!key) {
                failure_ = std::move(key.error());
                return;
            }
            const auto [entry, inserted] = record_values.insert(*std::move(key));
            if (!inserted) return;
            if (record_values.size() > max_context_entries || entry->size() > max_context_bytes - record_bytes) {
                failure_ = Diagnostic{ErrorCode::limit, "/trace", "execution trace record exceeds context budget"};
                return;
            }
            record_bytes += entry->size();
            if (!context_indices_.contains(*entry)) {
                ++extra_values;
                extra_bytes += entry->size();
            }
        });
    }
    if (failure_) return;
    if (extra_values > max_context_entries - context_indices_.size() || extra_bytes > max_context_bytes - context_bytes_) {
        auto next = checked_add(generation_, 1, "/trace/generation");
        if (!next) {
            failure_ = std::move(next.error());
            return;
        }
        record({{"kind", "context_retire"}, {"generation", generation_}});
        generation_ = *next;
        context_indices_.clear();
        context_bytes_ = 0;
    }
    for (auto * frame : frames) {
        ContextValues::encode(*frame, [&](const auto & value) -> StructuredValue {
            if (failure_) return nullptr;
            // Wire encoding distinguishes integer, floating-point and signed zero representations.
            auto key = wire_json(value);
            if (!key) {
                failure_ = std::move(key.error());
                return nullptr;
            }
            if (const auto found = context_indices_.find(*key); found != context_indices_.end())
                return {{"context_ref", found->second}};
            auto next = checked_add(next_context_, 1, "/trace/id");
            if (!next) {
                failure_ = std::move(next.error());
                return nullptr;
            }
            const auto id = next_context_;
            next_context_ = *next;
            context_bytes_ += key->size();
            context_indices_.emplace(*std::move(key), id);
            record({{"kind", "context_def"}, {"id", id}, {"generation", generation_}, {"value", value}});
            return {{"context_ref", id}};
        });
    }
}

StructuredValue ExecutionTrace::encode_graph(const CoarseGraph & graph) {
    auto document = graph.document(false);
    std::vector<StructuredValue *> frames;
    for (auto & scope : document.at("scopes")) frames.push_back(&scope.at("work"));
    encode_contexts(frames);
    return document;
}

void ExecutionTrace::inserted(const CoarseGraph & graph, std::span<const std::size_t> events, const GraphTiming & timing, std::int64_t time_ns) {
    auto document = encode_graph(graph);
    auto record = service_estimates(timing);
    record["kind"] = "graph";
    record["time_ns"] = time_ns;
    record["graph"] = std::move(document);
    record["event_ids"] = wire_ordinals(events);
    this->record(record);
}

void ExecutionTrace::rejected_layout(const CoarseGraph & graph, std::string_view group, std::size_t step) {
    // This action has no timeline events. Preserve its own graph for comparison with the witnessed native call.
    record(StructuredValue{{ "kind", "rejected_layout" }, { "group", group }, { "step", wire_ordinal(step) }, { "graph", encode_graph(graph) }});
}

void ExecutionTrace::connected(std::size_t source, std::size_t target, Relation relation, std::int64_t delay_ns,
                               std::optional<std::size_t> activation) {
    StructuredValue record{
        {     "kind",                  "edge" },
        {   "source",                  wire_ordinal(source) },
        {   "target",                  wire_ordinal(target) },
        { "relation", relation_name(relation) },
        { "delay_ns",                delay_ns }
    };
    if (activation) record["activation"] = wire_ordinal(*activation);
    this->record(record);
}

void ExecutionTrace::activated(std::size_t event, std::int64_t time_ns) {
    record(StructuredValue{
        { "kind", "activation" }, { "event", wire_ordinal(event) }, { "time_ns", time_ns }
    });
}

void ExecutionTrace::completed(std::size_t event, std::int64_t time_ns) {
    record(StructuredValue{
        {    "kind", "completion" },
        {   "event",        wire_ordinal(event) },
        { "time_ns",      time_ns }
    });
}

void ExecutionTrace::conditioned(const BoundaryCondition & condition) {
    StructuredValue record{
        { "kind", condition.window ? "boundary_time" : "logical_boundary" },
        { "event", wire_ordinal(condition.event) }
    };
    if (condition.window) {
        record["begin_ns"] = condition.window->begin_ns;
        record["end_ns"] = condition.window->end_ns;
    }
    if (condition.source_event) record["source_event"] = wire_ordinal(*condition.source_event);
    this->record(record);
}

void ExecutionTrace::initialized(const StructuredValue & instances, const StructuredValue & requests, std::int64_t clock_epoch_ns) {

    // Request indices in resource operations resolve through this input order, not through graph event numbers.
    record(StructuredValue{
        {      "kind", "resources" },
        { "instances",   instances },
        {  "requests",    requests },
        { "clock_epoch_ns", clock_epoch_ns }
    });
}

void ExecutionTrace::applied(std::string_view group, const StructuredValue & operation, const StructuredValue & result, const ResourceChanges & changes,
                             std::int64_t time_ns) {
    const auto ordinals = [](const auto & returned) {
        StructuredValue::Array indices;
        indices.reserve(returned.size());
        for (const auto & unit : returned) indices.emplace_back(wire_ordinal(unit.index));
        return StructuredValue(std::move(indices));
    };
    auto fields = StructuredValue::array();
    for (const auto & [field, slot] : changes.returned_fields)
        fields.push_back(StructuredValue::array({field, wire_ordinal(slot.index)}));
    record(StructuredValue{
        {           "kind",             "resource" },
        {          "group",                  group },
        {        "time_ns",                time_ns },
        {      "operation",              operation },
        {         "result",                 result },
        { "returned_pages", ordinals(changes.returned_pages) },
        { "returned_slots", ordinals(changes.returned_slots) },
        { "returned_fields", std::move(fields) },
        { "capacity_increased", changes.capacity_increased }
    });
}

void ExecutionTrace::condition_used(std::string_view group, std::size_t step, std::string_view operation, const StructuredValue & source) {

    // The observed graph or input read already owns the actual work identity.
    record(StructuredValue{
        { "kind", "condition_used" }, { "group", group }, { "step", wire_ordinal(step) }, { "operation", operation },
        { "source", source }
    });
}

void ExecutionTrace::observed_values(std::string_view group, std::size_t boundary, const StructuredValue & values, std::int64_t time_ns) {
    record(StructuredValue{
        { "kind", "action_values" }, { "group", group }, { "boundary", wire_ordinal(boundary) }, { "values", values }, { "time_ns", time_ns }
    });
}

void ExecutionTrace::native_protocol(std::string_view group, const StructuredValue & message, std::int64_t time_ns) {
    record(StructuredValue{
        { "kind", "native_protocol" }, { "group", group }, { "record", message }, { "time_ns", time_ns }
    });
}

void ExecutionTrace::queried(std::string_view group, std::size_t boundary, const StructuredValue & result,
                                    const StructuredValue & clocks, std::int64_t time_ns) {
    record(StructuredValue{
        { "kind", "state_query" }, { "group", group }, { "boundary", wire_ordinal(boundary) }, { "result", result }, { "time_ns", time_ns },
        { "completion_reads", wire_ordinal(completion_reads_[boundary]) }, { "clocks", clocks }
    });
    completion_reads_.erase(boundary);
}

void ExecutionTrace::completion_read(std::string_view group, std::size_t boundary, std::string_view signal, std::size_t event,
                                    bool result, std::int64_t time_ns) {

    // Emit at the read itself: a later query result cannot reconstruct completion order at equal timestamps.
    record(StructuredValue{
        { "kind", "completion_read" }, { "group", group }, { "boundary", wire_ordinal(boundary) }, { "signal", signal },
        { "event", wire_ordinal(event) }, { "result", result }, { "time_ns", time_ns }
    });
    ++completion_reads_[boundary];
}

void ExecutionTrace::notification_declared(const StructuredValue & identity, std::size_t event) {
    record(StructuredValue{
        { "kind", "notification_declared" }, { "identity", identity }, { "event", wire_ordinal(event) }
    });
}

void ExecutionTrace::notification_ready(const StructuredValue & identity, std::size_t event,
                                       std::span<const std::size_t> prerequisites, std::int64_t time_ns) {
    record(StructuredValue{
        { "kind", "notification_ready" }, { "identity", identity }, { "event", wire_ordinal(event) }, { "time_ns", time_ns },
        { "prerequisites", wire_ordinals(prerequisites) }
    });
}

void ExecutionTrace::input_read(const StructuredValue & identity, std::span<const std::size_t> requests, bool in_flow,
                                std::int64_t time_ns, std::optional<std::int64_t> poll_deadline_ns) {
    auto observed = identity;
    StructuredValue * frame = &observed;
    encode_contexts(std::span(&frame, 1));
    record(StructuredValue{
        { "kind", "input_read" }, { "identity", std::move(observed) }, { "time_ns", time_ns }, { "in_flow", in_flow },
        { "poll_deadline_ns", poll_deadline_ns ? StructuredValue(*poll_deadline_ns) : nullptr },
        { "request_indices", wire_ordinals(requests) }
    });
}

void ExecutionTrace::state_bound(std::size_t invocation, std::string_view pool, std::string_view field, std::string_view request, std::size_t slot) {
    record(StructuredValue{
        { "kind", "state_binding" }, { "invocation", wire_ordinal(invocation) }, { "pool", pool }, { "field", field }, { "request", request }, { "slot", wire_ordinal(slot) }
    });
}

void ExecutionTrace::bound(std::size_t invocation, std::string_view pool, std::string_view request, std::optional<std::size_t> slot, std::int64_t begin,
                           std::span<const KvPageRange> ranges) {
    auto pages = StructuredValue::array();
    for (const auto & range : ranges) pages.push_back(StructuredValue::array({wire_ordinal(range.page), range.begin, range.end}));
    record(StructuredValue{
        {       "kind",                                       "binding" },
        { "invocation",                                      wire_ordinal(invocation) },
        {       "pool",                                            pool },
        {    "request",                                         request },
        {       "slot", slot ? StructuredValue(wire_ordinal(*slot)) : StructuredValue() },
        {      "begin",                                           begin },
        {     "ranges",                                           pages }
    });
}

Result<void> ExecutionTrace::prepare(bool complete) {
    if (failure_) return std::unexpected(*failure_);
    if (completeness_ == complete) return records_.prepare();
    auto sealed = records_.seal({{"kind", "end"}, {"complete", complete}});
    if (sealed) completeness_ = complete;
    return sealed;
}

Result<OutputReceipt> ExecutionTrace::finish(bool transactional) {
    if (failure_) return std::unexpected(*failure_);
    if (!completeness_) return invalid_value("stream must be prepared before publication");
    return records_.finish(*completeness_, transactional);
}
} // namespace prologue
