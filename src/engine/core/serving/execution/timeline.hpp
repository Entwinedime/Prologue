#pragma once

#include <array>
#include <bitset>
#include <cstddef>
#include <cstdint>
#include <functional>
#include <map>
#include <memory>
#include <optional>
#include <queue>
#include <set>
#include <span>
#include <tuple>
#include <unordered_map>
#include <utility>
#include <vector>

#include "core/graph/graph.hpp"
#include "core/serving/execution/timing.hpp"
#include "core/serving/observer.hpp"

namespace prologue {

struct EventCompletion {
    std::size_t event;
    std::int64_t time_ns;
};

// An input connects an existing execution event to an event in the new invocation.
struct ExecutionInput {
    std::size_t source;
    std::size_t target;
    Relation relation;
};

class Timeline {
public:
    explicit Timeline(std::vector<Resource> resources, ExecutionObserver * observer = nullptr);

    // All queue, rendezvous and control decisions are already edges in a fixed execution.

    // Accept a validated graph and bound input readiness; check resources, durations and boundary conditions here.
    std::vector<std::size_t> insert(const CoarseGraph & graph, const GraphTiming & timing, std::span<const ExecutionInput> inputs);
    std::optional<EventCompletion> advance(std::optional<std::int64_t> until_ns = {});
    bool completed(std::size_t event) const;
    bool in_flight(std::size_t event) const;
    void observe(std::size_t source, std::size_t boundary);
    std::size_t defer();
    void resolve(std::size_t event, std::span<const std::size_t> sources, Relation relation = Relation::Communication, std::optional<TimeWindow> window = {},
                 ServiceDuration service_ns = 0);
    void retain(std::span<const std::size_t> events);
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
        std::optional<std::size_t> resource;
        std::size_t pending = 0;
        std::size_t holds = 0;
        std::int64_t ready_ns = 0;
        std::optional<std::int64_t> completed_ns;
        std::optional<std::int64_t> latest_ns;
        bool activated = false;
        bool retained = false;
        std::vector<Dependency> next;
        std::vector<Wait> waits;
        std::vector<std::size_t> enqueues;
    };

    struct Command {
        std::size_t resource;
        std::size_t finish;
        std::size_t pending;
    };

    class Events {
    public:
        void append(std::size_t identity, Event event);
        const Event * find(std::size_t identity) const;
        Event * find(std::size_t identity) { return const_cast<Event *>(std::as_const(*this).find(identity)); }
        const Event & at(std::size_t identity) const;
        Event & at(std::size_t identity);
        void retire(std::size_t identity);

    private:
        static constexpr std::size_t block_size = 256;
        static constexpr std::size_t reclamation_batch = 4'096;
        struct Block {
            std::array<Event, block_size> records;
            std::bitset<block_size> live;
            std::size_t occupied = 0;
        };

        std::vector<std::unique_ptr<Block>> blocks_;
        std::vector<std::size_t> retired_;
    };

    std::vector<std::size_t> register_events(const CoarseGraph & graph, std::span<const std::size_t> resources);
    void bind_conditions(std::span<const BoundaryCondition * const> conditions, std::size_t offset);
    void schedule_ready(const CoarseGraph & graph, std::span<const std::size_t> resources, std::span<const std::size_t> identities,
                        const std::vector<bool> & has_previous, const std::vector<bool> & has_next);
    void connect(std::size_t source, std::size_t target, std::int64_t delay_ns, Relation relation, std::optional<std::size_t> activation = {});
    void schedule(std::size_t event);

    std::vector<Resource> resources_;
    std::map<std::tuple<ResourceKind, std::int64_t, std::string>, std::size_t, std::less<>> resource_ids_;
    Events events_;
    std::vector<std::size_t> completed_events_;
    std::unordered_map<std::size_t, Command> commands_;
    std::size_t next_event_ = 0;
    std::size_t next_command_ = 0;
    std::vector<std::optional<std::size_t>> tails_;
    std::vector<std::set<std::size_t>> queued_;
    std::vector<std::optional<std::size_t>> completed_commands_;
    using Ready = std::pair<std::int64_t, std::size_t>;
    std::priority_queue<Ready, std::vector<Ready>, std::greater<>> ready_;
    std::size_t unfinished_ = 0;
    std::size_t work_count_ = 0;
    std::int64_t now_ns_ = 0;
    ExecutionObserver * observer_;
};

} // namespace prologue
