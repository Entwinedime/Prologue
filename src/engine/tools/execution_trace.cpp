#include "tools/execution_trace.hpp"

#include <algorithm>
#include <cmath>
#include <utility>

#include <nlohmann/json.hpp>

#include "core/contracts/json_io.hpp"
#include "core/graph/graph_io.hpp"

namespace prologue {

ExecutionTrace::ExecutionTrace(const std::filesystem::path & path) {
    if (!path.parent_path().empty()) std::filesystem::create_directories(path.parent_path());
    stream_.exceptions(std::ios::badbit | std::ios::failbit);
    stream_.open(path, std::ios::out | std::ios::noreplace);
}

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
        const auto member_less = [this](const auto & a, const auto & b) { return a.first != b.first ? a.first < b.first : (*this)(a.second, b.second); };
        return std::ranges::lexicographical_compare(left.get_ref<const Json::object_t &>(), right.get_ref<const Json::object_t &>(), member_less);
    }
    if (left.is_number_float() && left == 0 && right == 0) return std::signbit(left.get<double>()) && !std::signbit(right.get<double>());
    return left < right;
}

std::size_t ExecutionTrace::context_value(const nlohmann::json & value) {
    const auto [entry, inserted] = context_indices_.try_emplace(value, context_indices_.size());
    if (inserted) { stream_ << "{\"kind\":\"context_value\",\"index\":" << entry->second << ",\"value\":" << value << "}\n"; }
    return entry->second;
}

void ExecutionTrace::inserted(const CoarseGraph & graph, std::span<const std::size_t> events) {
    // Input and template assets own the environment. The trace declares each shared context value before its first use.
    auto document = graph_document(graph, false);
    for (auto & scope : document.at("scopes")) {
        ContextValues::substitute(scope.at("work"), [this](const auto & value) { return context_value(value); });
    }
    auto record = nlohmann::json::object();
    record["kind"] = "graph";
    record["graph"] = std::move(document);
    record["event_ids"] = events;
    stream_ << record << '\n';
}

void ExecutionTrace::rejected_layout(const CoarseGraph & graph, std::string_view group, std::size_t step) {
    // This action has no timeline events. Preserve its own graph for comparison with the witnessed native call.
    stream_ << nlohmann::json{
        { "kind", "rejected_layout" },
        { "group", group },
        { "step", step },
        { "graph", graph_document(graph, false) }
    } << '\n';
}

void ExecutionTrace::connected(std::size_t source, std::size_t target, Relation relation, std::int64_t delay_ns, std::optional<std::size_t> activation) {
    nlohmann::json record{
        {     "kind",                  "edge" },
        {   "source",                  source },
        {   "target",                  target },
        { "relation", relation_name(relation) },
        { "delay_ns",                delay_ns }
    };
    if (activation) record["activation"] = *activation;
    stream_ << record << '\n';
}

void ExecutionTrace::completed(std::size_t event, std::int64_t time_ns) {
    stream_ << nlohmann::json{
        {    "kind", "completion" },
        {   "event",        event },
        { "time_ns",      time_ns }
    } << '\n';
}

void ExecutionTrace::initialized(const CanonicalJson & instances, const CanonicalJson & requests, std::int64_t clock_epoch_ns) {
    // Request indices in resource operations resolve through this input order, not through graph event numbers.
    stream_ << nlohmann::json{
        {           "kind",               "resources" },
        {      "instances", parse_json(instances.raw) },
        {       "requests",  parse_json(requests.raw) },
        { "clock_epoch_ns",            clock_epoch_ns }
    } << '\n';
}

void ExecutionTrace::condition_used(std::string_view group, std::size_t step, std::string_view operation, const CanonicalJson & source) {
    // The observed graph or input read already owns the actual work identity.
    stream_ << nlohmann::json{
        {      "kind",       "condition_used" },
        {     "group",                  group },
        {      "step",                   step },
        { "operation",              operation },
        {    "source", parse_json(source.raw) }
    } << '\n';
}

void ExecutionTrace::observed_values(std::string_view group, std::size_t boundary, const CanonicalJson & values, std::int64_t time_ns) {
    stream_ << nlohmann::json{
        {     "kind",        "action_values" },
        {    "group",                  group },
        { "boundary",               boundary },
        {   "values", parse_json(values.raw) },
        {  "time_ns",                time_ns }
    } << '\n';
}

void ExecutionTrace::native_protocol(std::string_view group, const CanonicalJson & record, std::int64_t time_ns) {
    stream_ << nlohmann::json{
        {    "kind",      "native_protocol" },
        {   "group",                  group },
        {  "record", parse_json(record.raw) },
        { "time_ns",                time_ns }
    } << '\n';
}

void ExecutionTrace::queried(std::string_view group, std::size_t boundary, const CanonicalJson & result, const CanonicalJson & clocks, std::int64_t time_ns) {
    stream_ << nlohmann::json{
        {     "kind",          "state_query" },
        {    "group",                  group },
        { "boundary",               boundary },
        {   "result", parse_json(result.raw) },
        {  "time_ns",                time_ns },
        {   "clocks", parse_json(clocks.raw) }
    } << '\n';
}

void ExecutionTrace::notification_declared(const CanonicalJson & identity, std::size_t event) {
    stream_ << nlohmann::json{
        {     "kind",  "notification_declared" },
        { "identity", parse_json(identity.raw) },
        {    "event",                    event }
    } << '\n';
}

void ExecutionTrace::input_read(const CanonicalJson & identity, std::span<const std::size_t> requests, bool in_flow, std::int64_t time_ns,
                                std::optional<std::int64_t> poll_deadline_ns) {
    auto observed = parse_json(identity.raw);
    ContextValues::substitute(observed, [this](const auto & value) { return context_value(value); });
    stream_ << nlohmann::json{
        {             "kind",                                                   "input_read" },
        {         "identity",                                            std::move(observed) },
        {          "time_ns",                                                        time_ns },
        {          "in_flow",                                                        in_flow },
        { "poll_deadline_ns", poll_deadline_ns ? nlohmann::json(*poll_deadline_ns) : nullptr },
        {  "request_indices",                                                       requests }
    } << '\n';
}

void ExecutionTrace::finish() {
    stream_ << nlohmann::json{
        { "kind", "end" }
    } << '\n';
    stream_.close();
}
} // namespace prologue
