#pragma once

#include <cstddef>
#include <cstdint>
#include <map>
#include <optional>
#include <set>
#include <span>
#include <string>
#include <vector>

#include "core/contracts/serving.hpp"
#include "core/serving/action_graphs.hpp"
#include "core/serving/controller/control_peer.hpp"
#include "core/serving/controller/cpu_messages.hpp"
#include "core/serving/execution/dependencies.hpp"
#include "core/serving/execution/timing.hpp"
#include "core/serving/execution_inputs.hpp"
#include "core/serving/observer.hpp"
#include "core/serving/resources/kv_pool.hpp"
#include "core/serving/resources/service.hpp"

namespace prologue {

struct NativeParticipant {
    std::string group;
    std::size_t rank;
    Resource control;
    ResourceService & resources;
    ActionGraphs & graphs;
    GraphDependencies & dependencies;
};

struct IngressRound {
    std::int64_t time_ns;
    std::vector<std::size_t> requests;
};

// Input availability and receive cohorts are independent of the batches chosen by native control.
class RequestDelivery {
public:
    RequestDelivery(std::span<const Request> requests, std::optional<std::vector<IngressRound>> ingress);
    std::optional<std::int64_t> next_ns() const;
    bool ready(std::int64_t now_ns) const;
    std::vector<std::size_t> take(std::int64_t now_ns);
    const std::set<std::size_t> & delivered() const;

private:
    std::vector<IngressRound> rounds_;
    std::size_t next_ = 0;
    std::set<std::size_t> delivered_;
    bool observed_;
};

struct NativeInstance {
    std::string id;
    ServingSettings settings;
    std::optional<std::int64_t> microbatch_requests;
    std::vector<NativeParticipant> participants;
    std::int64_t prefill_chunk_tokens = 0;
    bool mixed_batches = false;
    CanonicalJson expert_routes{ "null" };
    std::optional<std::vector<IngressRound>> ingress{};
};

// The peer owns native queues and progress; this endpoint owns delivery and in-flight work only.
class NativeController {
public:
    NativeController(std::vector<Request> requests, std::span<const NativeInstance> instances, ControlPeer & peer, CanonicalJson prefixes, Timeline & timeline,
                     ServiceTimes & times, ControlObserver * control_observer);

    std::expected<std::optional<ServingAction>, ServingGap> plan(std::int64_t now_ns);
    void finish(const ServingAction & action, std::size_t returned_event, std::size_t caller_returned_event, std::int64_t completed_ns,
                const std::map<std::string, StorageBinding> & values);
    bool notify(std::size_t event);
    void append_retained_events(std::vector<std::size_t> & events) const;
    std::optional<std::int64_t> next_wakeup_ns(std::int64_t now_ns) const;
    bool done() const;
    std::size_t free_pages() const;
    std::size_t request_count() const;
    const Request & request(std::size_t identity) const;
    CpuProtocolSummary cpu_summary() const;

private:
    void flush_inputs(std::int64_t now_ns);
    bool try_shutdown();
    std::expected<std::optional<ServingAction>, ServingGap> handle_message(PeerCall call, std::int64_t now_ns);
    void receive_input(std::size_t call, const std::string & group, const ReadInput & message, std::int64_t now_ns);
    void declare_notification(std::size_t call, const DeclareNotice & message);
    PeerMessage receive_call();
    void send_turn(bool next);
    void reply(std::size_t call, PeerReply result);
    std::optional<std::pair<std::size_t, PeerReply>> reply_;
    bool peer_waiting_ = false;
    void reach_idle(const std::string & group, std::size_t call, bool waiting);
    bool release_idle(const std::string & instance);
    std::optional<std::size_t> completion_event(const std::string & signal) const;
    std::expected<void, ExternalGapInfo> resolve_notifications();
    std::expected<void, ExternalGapInfo> cpu_call(std::size_t call, const std::string & group, const CpuCall & message);
    bool release_cpu();
    bool release_reads();

    struct CompletionNotice {
        NotificationKey identity;
        std::size_t request;
        std::optional<std::size_t> call;
        std::vector<std::string> signals;
        std::vector<std::size_t> prerequisites;
    };
    std::size_t notification_event(const NotificationKey & identity, std::size_t request);
    void release_notifications(std::size_t request);

    struct Input {
        RequestDelivery delivery;
        std::optional<std::size_t> call = std::nullopt;
        InputReadKey identity{};
        CanonicalJson trace_context{};
        std::optional<std::int64_t> return_ns = std::nullopt;
        std::optional<std::int64_t> poll_deadline_ns = std::nullopt;
        bool waiting = false;
        bool woken = false;
        bool in_flow = false;
    };

    struct PendingRead {
        std::size_t boundary;
        std::size_t caller_returned;
        std::optional<std::size_t> reply;
    };

    ResourceReply resource_call(const std::string & group, const ResourceCall & message);

    struct Participant {
        ResourceService & resources;
        ActionGraphs & graphs;
        GraphDependencies & dependencies;
    };

    std::vector<Request> requests_;
    std::map<std::string, Participant> groups_;
    std::map<std::string, std::set<std::size_t>> completed_;
    std::set<std::string> stopped_;
    std::map<std::string, std::optional<std::size_t>> idle_;
    std::map<std::string, Input> inputs_;
    std::map<std::string, std::string> instances_;
    ControlPeer & peer_;
    Timeline & timeline_;
    ServiceTimes & times_;
    ControlObserver * control_observer_;
    CpuMessages cpu_;
    std::map<std::size_t, std::set<std::string>> observed_;
    std::map<NotificationKey, std::size_t> notification_ids_;
    std::map<std::size_t, CompletionNotice> notices_;
    std::set<std::size_t> pending_notices_;
    std::map<TaskIdentity, std::size_t> running_calls_;
    std::map<std::string, PendingRead> pending_reads_;
    std::size_t next_action_ = 0;
    bool shutdown_ = false;
};

} // namespace prologue
