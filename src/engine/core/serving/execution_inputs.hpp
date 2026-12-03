#pragma once

#include <array>
#include <cstddef>
#include <map>
#include <optional>
#include <set>
#include <span>
#include <string>
#include <tuple>
#include <variant>
#include <vector>

#include "core/contracts/serving.hpp"
#include "core/graph/types.hpp"
#include "core/serving/execution/timing.hpp"

namespace prologue {

class ControlObserver;
class ExecutionObserver;

struct MeasuredGraphLayout {
    CanonicalJson identity;
    std::vector<std::size_t> events;
};

struct MeasuredGraphTail {
    CanonicalJson identity;
    std::size_t event;
};

MeasuredGraphLayout measured_graph_layout(const CoarseGraph & graph);
std::vector<MeasuredGraphTail> measured_host_tails(const CoarseGraph & graph);

struct InputPosition {
    std::string group;
    std::size_t step;

    auto operator<=>(const InputPosition &) const = default;
};

struct ActionInputKey {
    std::string action;
    Parameters parameters;
    CanonicalJson work;

    bool operator==(const ActionInputKey &) const = default;
};

struct CpuInputKey {
    std::string operation;
    CanonicalJson work;

    bool operator==(const CpuInputKey &) const = default;
};

struct InputReadKey {
    std::string instance;
    CanonicalJson context;
    std::set<std::string> received;

    bool operator==(const InputReadKey &) const = default;
};

struct NotificationKey {
    std::string group;
    std::string name;
    CanonicalJson work;
    CanonicalJson record{};

    auto operator<=>(const NotificationKey & other) const { return std::tie(group, name, work) <=> std::tie(other.group, other.name, other.work); }
    bool operator==(const NotificationKey & other) const { return (*this <=> other) == 0; }
};

struct NamedBoundary {
    std::string port;
    Direction direction;
    bool resource_tail;

    auto operator<=>(const NamedBoundary &) const = default;
};

struct ResourceTail {
    ResourceKind kind;
    std::string role;

    auto operator<=>(const ResourceTail &) const = default;
};

using BoundarySelector = std::variant<NamedBoundary, ResourceTail>;

struct SemanticTiming {
    std::map<BoundarySelector, TimeWindow> boundaries;
    ServiceDuration service;
};

struct HostTailTiming {
    CanonicalJson identity;
    std::size_t event;
    TimeWindow window;
};

struct MeasuredActionTiming {
    std::size_t layout;
    std::vector<std::pair<std::size_t, std::optional<TimeWindow>>> endpoints;
    std::vector<std::pair<std::size_t, std::size_t>> services;
};

struct InvocationTiming {
    std::optional<InvocationBindings> bindings;
    std::optional<SemanticTiming> semantic;
    std::optional<MeasuredActionTiming> measured;
    std::optional<std::vector<HostTailTiming>> host_tails;
};

struct InvocationInput {
    const InvocationTiming & record;
    InputPosition position;
    const CanonicalJson * layout;

    std::optional<InvocationBindings> bindings() const { return record.bindings; }
    GraphTiming timing(const CoarseGraph & graph, ExecutionObserver * observer = nullptr) const;
};

struct ExecutionInputStep {
    using Identity = std::variant<ActionInputKey, CpuInputKey, InputReadKey>;
    Identity identity;
    CanonicalJson source;
    std::variant<InvocationTiming, TimeWindow> timing;
};

struct MeasuredInputs {
    std::vector<CanonicalJson> layouts;
    std::map<std::string, std::vector<ExecutionInputStep>> actors;
    std::map<NotificationKey, TimeWindow> notifications;
    std::map<std::vector<InputPosition>, std::array<TimeWindow, 2>> transfers;
    bool has_cpu_steps = false;
    bool has_port_actions = false;
};

struct MeasuredTimingSummary {
    std::string_view basis;
    std::string_view scope;
    std::size_t invocations;
    std::size_t input_reads;
    std::size_t notifications;
    std::size_t transfers;
};

class ExecutionInputs {
public:
    ExecutionInputs(MeasuredInputs source, ControlObserver * observer);
    void bind(std::span<const std::string> participants) const;
    InvocationInput invocation(const std::string & group, ExecutionInputStep::Identity identity);
    std::optional<TimeWindow> input(const std::string & group, InputReadKey identity, bool in_flow);
    TimeWindow notification(const NotificationKey & identity);
    std::array<TimeWindow, 2> transfer(std::span<const InputPosition> posts);
    MeasuredTimingSummary finish() const;

private:
    const ExecutionInputStep & take(const std::string & group, const ExecutionInputStep::Identity & identity);

    MeasuredInputs inputs_;
    ControlObserver * observer_;
    std::map<std::string, std::size_t> next_;
    std::set<NotificationKey> notifications_;
    std::set<std::vector<InputPosition>> transfers_;
    std::size_t graph_count_ = 0;
    std::size_t input_count_ = 0;
};

} // namespace prologue
