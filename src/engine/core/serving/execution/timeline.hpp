#pragma once

#include <array>
#include <cstddef>
#include <cstdint>
#include <functional>
#include <optional>
#include <map>
#include <queue>
#include <set>
#include <span>
#include <stop_token>
#include <unordered_map>
#include <tuple>
#include <utility>
#include <variant>
#include <vector>

#include "core/serving/execution/observer.hpp"
#include "core/serving/execution/poll_margins.hpp"
#include "core/serving/execution/timing.hpp"
#include "core/graph/graph.hpp"

namespace prologue {

enum class LeaseOwnerKind : std::uint8_t {
    pending_return, caller_return, unconsumed_observation, observation_producer,
    unpaired_communication, active_stream_frontier, in_flight_state
};

struct LeaseId {
    std::uint32_t event_index;
    std::uint32_t generation;
    LeaseOwnerKind owner_kind;
    std::uint64_t owner_key;
    auto operator<=>(const LeaseId &) const = default;
};

using Nanoseconds = std::int64_t;

struct CompletedFrontier {
    Nanoseconds completed_ns;
    std::uint64_t trace_event_id;
    bool operator==(const CompletedFrontier &) const = default;
};

struct EventOrder {
    std::int64_t stage = 0;
    std::int64_t kind = 0;
    std::int64_t epoch = 0;
    std::int64_t actor = 0;
    std::int64_t action_id = 0;
    std::int64_t lane_order = 0;
    auto operator<=>(const EventOrder &) const = default;
};

struct StallOutcome {
    Nanoseconds t;
    std::int64_t consumed_budget;
    std::string reason;
    std::vector<std::size_t> frontier;
    StructuredValue document() const;
};

struct EventCompletion {
    std::size_t event;
    std::int64_t time_ns;
};

// An input connects an existing execution event to an event in the new invocation.
struct ExecutionInput {
    std::size_t source;
    std::size_t target;
    Relation relation;
    std::optional<CompletedFrontier> completed{};
};

struct TimedDependency {
    std::size_t source;
    std::size_t target;
    std::int64_t delay_ns;
};

class Timeline {
public:
    explicit Timeline(std::vector<Resource> resources, ExecutionObserver * observer = nullptr,
                      PollMargins * poll_margins = nullptr,
                      std::int64_t max_same_ns_events = default_max_same_ns_events);
    [[nodiscard]] Result<LeaseId> acquire(std::size_t event, LeaseOwnerKind kind, std::uint64_t owner_key);
    [[nodiscard]] Result<CompletedFrontier> frontier(const LeaseId & lease) const;
    [[nodiscard]] Result<std::size_t> trace_id(const LeaseId & lease) const;
    [[nodiscard]] Result<void> release(const LeaseId & lease);
    [[nodiscard]] Result<std::vector<EventCompletion>> drain(std::optional<Nanoseconds> until_ns = {}, std::stop_token stop = {});
    [[nodiscard]] Result<void> next_microstep();
    [[nodiscard]] Result<void> pin_in_flight_state(std::size_t event);
    std::uint64_t microstep() const { return microstep_; }
    PollMargins * poll_margins() const { return poll_margins_; }
    [[nodiscard]] Result<std::optional<PollPosition>> readiness(std::size_t event, PollGate gate, std::string_view readiness_id);
    [[nodiscard]] Diagnostic stall(std::string reason);
    const std::optional<StallOutcome> & stall_outcome() const { return stall_; }
    void revoke();
    const std::optional<StructuredValue> & poll_snapshot() const { return poll_snapshot_; }
    std::size_t slot_count() const { return slots_.size(); }
    std::size_t live_slots() const { return live_.size(); }
    std::size_t active_leases() const { return active_leases_; }

    // All queue, rendezvous and control decisions are already edges in a fixed execution.
    [[nodiscard]] static Result<std::vector<std::int64_t>> replay(std::span<const std::int64_t> releases_ns, std::span<const TimedDependency> dependencies);

    // Accept a validated graph and bound input readiness; check resources, durations and boundary conditions here.
    [[nodiscard]] Result<std::vector<std::size_t>> insert(const CoarseGraph & graph, const GraphTiming & timing, std::span<const ExecutionInput> inputs, std::optional<EventOrder> order = {});
    [[nodiscard]] Result<std::optional<EventCompletion>> advance(std::optional<std::int64_t> until_ns = {});
    [[nodiscard]] Result<bool> completed(std::size_t event) const;
    bool in_flight(std::size_t event) const;
    [[nodiscard]] Result<void> observe(std::size_t source, std::size_t boundary);
    [[nodiscard]] Result<std::size_t> defer(std::optional<EventOrder> order = {});
    [[nodiscard]] Result<void> resolve(std::size_t event, std::span<const std::size_t> sources, Relation relation = Relation::Communication,
                 std::optional<TimeWindow> window = {}, ServiceDuration service_ns = 0);
    bool ready_now() const { return !ready_.empty() && std::get<0>(ready_.top()) == now_ns_; }
    bool done() const;
    std::int64_t now_ns() const;
    std::size_t work_count() const;

private:
    struct Dependency {
        std::size_t target;
        std::int64_t delay_ns;
    };

    struct Wait {
        std::size_t resource;
        std::size_t finish;
    };

    struct Event {
        std::optional<std::size_t> resource{};
        std::size_t pending = 0;
        std::size_t holds = 0;
        std::int64_t ready_ns = 0;
        std::optional<std::int64_t> completed_ns{};
        std::uint64_t completed_microstep = 0;
        std::optional<std::int64_t> latest_ns{};
        bool activated = false;
        bool scheduled = false;
        std::size_t queue_refs = 0;
        EventOrder order{};
        std::vector<Dependency> next{};
        std::vector<Wait> waits{};
        std::vector<std::size_t> enqueues{};
    };

    struct Command {
        std::size_t resource;
        std::size_t finish;
        std::size_t pending;
    };

    struct EventSlot {
        std::uint32_t generation = 0;
        std::size_t trace_id = 0;
        std::optional<Event> event;
        std::set<std::pair<LeaseOwnerKind, std::uint64_t>> owners;
    };

    using LaneTail = std::variant<std::monostate, LeaseId, CompletedFrontier>;
    const EventSlot * find(std::size_t identity) const;
    EventSlot * find(std::size_t identity) { return const_cast<EventSlot *>(std::as_const(*this).find(identity)); }
    Event & at(std::size_t identity);
    [[nodiscard]] Result<const EventSlot *> qualify(const LeaseId & lease) const;
    [[nodiscard]] Result<std::size_t> register_event(Event event);
    void reclaim(std::size_t identity);
    [[nodiscard]] Result<void> charge(std::size_t count = 1);
    void move_to(Nanoseconds t);
    [[nodiscard]] Result<void> connect(CompletedFrontier source, std::size_t target, Relation relation,
                                       std::optional<std::size_t> activation = {});

    [[nodiscard]] Result<void> connect(std::size_t source, std::size_t target, std::int64_t delay_ns, Relation relation,
                 std::optional<std::size_t> activation = {});
    [[nodiscard]] Result<void> schedule(std::size_t event);

    std::vector<Resource> resources_;
    std::vector<EventSlot> slots_;
    std::vector<std::uint32_t> free_;
    std::unordered_map<std::size_t, std::uint32_t> live_;
    std::size_t active_leases_ = 0;
    std::unordered_map<std::size_t, Command> commands_;
    std::size_t next_event_ = 0;
    std::size_t next_command_ = 0;
    std::vector<LaneTail> tails_;
    std::vector<std::map<std::size_t, LeaseId>> queued_;
    std::vector<std::optional<CompletedFrontier>> stream_last_completed_;
    using Ready = std::tuple<Nanoseconds, EventOrder, std::uint32_t, std::size_t>;
    std::priority_queue<Ready, std::vector<Ready>, std::greater<>> ready_;
    std::size_t unfinished_ = 0;
    std::size_t work_count_ = 0;
    std::int64_t now_ns_ = 0;
    ExecutionObserver * observer_;
    PollMargins * poll_margins_;
    std::optional<StructuredValue> poll_snapshot_;
    std::int64_t budget_limit_;
    std::int64_t consumed_budget_ = 0;
    std::uint64_t microstep_ = 0;
    std::optional<StallOutcome> stall_;
};

} // namespace prologue
