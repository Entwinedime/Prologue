#pragma once

#include <cstddef>
#include <cstdint>
#include <deque>
#include <functional>
#include <map>
#include <optional>
#include <set>
#include <span>
#include <stop_token>
#include <string>
#include <tuple>
#include <vector>


#include "core/serving/action.hpp"
#include "core/serving/action_graphs.hpp"
#include "core/serving/control.hpp"
#include "core/serving/controller/worker_protocol.hpp"
#include "core/serving/controller/cpu_messages.hpp"
#include "core/serving/controller/delivery.hpp"
#include "core/serving/execution_inputs.hpp"
#include "core/serving/observer.hpp"
#include "core/serving/execution/dependencies.hpp"
#include "core/serving/execution/timing.hpp"
#include "core/serving/resources/kv_pool.hpp"
#include "core/serving/resources/observer.hpp"
#include "core/serving/resources/service.hpp"

namespace prologue {

struct NativeParticipant {
    std::string group;
    std::size_t rank;
    Resource control;
    ResourceService & resources;
    ActionGraphs & graphs;
    GraphDependencies & dependencies;
    StructuredValue parallel_groups;
    StructuredValue kv_layout;
    StructuredValue kv_peers;
};

struct NativeInstance {
    std::string id;
    ServingSettings settings;
    std::optional<std::int64_t> microbatch_requests;
    std::vector<NativeParticipant> participants;
    std::int64_t prefill_chunk_tokens = 0;
    bool mixed_batches = false;
    StructuredValue expert_routes = nullptr;
    std::string mode;
    std::size_t tensor_width = 1, expert_width = 1;
    std::int64_t pp_async_batch_depth = 0;
};

// The peer owns native queues and progress; this endpoint owns delivery and in-flight work only.
class NativeController final : public ServingControl {
public:
    NativeController(std::vector<Request> requests,
                     Timeline & timeline,  ServiceTimes & times,
                     ResourceObserver * observer, ControlObserver * control_observer, ExecutionInputsWriter * inputs);

    void fail_pending(const Diagnostic & diagnostic);
    [[nodiscard]] Result<void> initialize(std::span<const NativeInstance> instances, const StructuredValue & prefixes,
        const StructuredValue & ingress, const StructuredValue & source, std::string job, int cancel_fd,
        const std::function<Result<WorkerProtocol *>()> & connect_worker, std::stop_token stop);

    [[nodiscard]] Result<std::optional<ServingAction>> plan(std::int64_t now_ns) override;
    [[nodiscard]] Result<void> finish(const ServingAction & action, std::size_t returned_event, std::size_t caller_returned_event, std::int64_t completed_ns,
                const std::map<std::string, StorageBinding> & values) override;
    [[nodiscard]] Result<bool> notify(std::size_t event) override;
    std::optional<std::int64_t> next_wakeup_ns(std::int64_t now_ns) const override;
    bool done() const override;
    [[nodiscard]] Result<std::vector<ServingAction>> frontier(std::size_t limit) const override;
    std::size_t free_pages() const override;
    std::size_t request_count() const override;
    std::size_t completed_request_count() const override;
    const Request & request(std::size_t identity) const override;
    StructuredValue cpu_summary() const;

private:
    [[nodiscard]] Result<void> flush_inputs(std::int64_t now_ns);
    [[nodiscard]] Result<bool> try_shutdown();
    struct AdmittedCall {
        std::size_t id;
        std::string group;
        StructuredValue message;
        std::optional<Parameters> parameters;
        std::optional<ResourceService::Applied> resource;
        StructuredValue description{};
    };
    [[nodiscard]] Result<std::optional<ServingAction>> handle_message(AdmittedCall && call, std::int64_t now_ns);
    [[nodiscard]] Result<void> receive_input(std::size_t call, const std::string & group, const StructuredValue & message, std::int64_t now_ns);
    [[nodiscard]] Result<void> declare_notification(std::size_t call, const std::string & group, const StructuredValue & message);
    [[nodiscard]] Result<std::optional<AdmittedCall>> receive_call();
    using NoticeAdmissions = std::map<StructuredValue, std::pair<std::size_t, bool>>;
    [[nodiscard]] Result<void> qualify_call(AdmittedCall & call, std::set<std::string> & action_ranks,
        std::set<std::string> & result_ranks, std::set<std::string> & input_instances, NoticeAdmissions & notices, bool resource) const;
    void reply(std::size_t call, StructuredValue result);
    using CollectivePosition = std::tuple<std::string, std::vector<std::int64_t>, std::int64_t>;
    struct CollectiveExchange {
        std::string operation, dtype;
        std::vector<std::int64_t> shape, members;
        std::map<std::int64_t, std::pair<std::vector<std::int64_t>, std::vector<std::int64_t>>> endpoints;
    };
    struct CollectiveState {
        std::map<CollectivePosition, CollectiveExchange> exchanges;
        std::map<CollectivePosition, std::int64_t> next_by_rank;
    };
    [[nodiscard]] Result<void> collective(const WorkerCall & call, CollectiveState & state) const;
    CollectiveState collectives_;
    [[nodiscard]] Result<StructuredValue> decode_call(const WorkerCall & call);
    struct Outgoing {
        WorkerCall call;
        StructuredValue value;
        std::string_view type;
    };
    std::vector<Outgoing> replies_;
    std::map<std::size_t, WorkerCall> outstanding_;
    std::deque<AdmittedCall> calls_;
    std::set<std::string> query_admissions_;
    std::set<std::string> bootstrapped_, initialized_;
    bool priming_ = true;
    std::map<std::int64_t, std::string> ranks_;
    using ParallelGroups = std::map<std::string, std::vector<std::int64_t>, std::less<>>;
    std::map<std::int64_t, ParallelGroups> native_groups_;
    std::set<std::pair<std::int64_t, std::int64_t>> pipeline_routes_, pd_routes_;
    [[nodiscard]] Result<void> qualify_communication(std::span<const NativeInstance> instances);
    std::size_t next_call_ = 0;
    bool peer_waiting_ = false;
    void reach_idle(const std::string & group, std::size_t call, bool waiting);
    bool release_idle(const std::string & instance);
    std::optional<std::size_t> completion_event(const std::string & signal) const;
    [[nodiscard]] Result<std::size_t> read_boundary(const std::string & group, const StructuredValue & message) const;
    [[nodiscard]] Result<void> resolve_notifications();
    [[nodiscard]] Result<bool> cpu_call(std::size_t call, const std::string & group, const StructuredValue & message);
    [[nodiscard]] Result<bool> release_cpu();
    [[nodiscard]] Result<bool> release_reads();

    struct CompletionNotice {
        StructuredValue identity;
        std::size_t request;
        LeaseId lease;
        PollPosition registered_at;
        std::optional<std::size_t> call;
        std::vector<std::string> signals;
        std::vector<std::size_t> prerequisites;
    };
    [[nodiscard]] Result<std::size_t> notification_event(const StructuredValue & identity, std::size_t request);
    [[nodiscard]] Result<void> release_notifications(std::size_t request);

    struct Input {
        RequestDelivery delivery;
        std::optional<std::size_t> call = std::nullopt;
        StructuredValue identity = nullptr;
        std::optional<std::int64_t> return_ns = std::nullopt;
        std::optional<std::int64_t> poll_deadline_ns = std::nullopt;
        bool waiting = false;
        bool woken = false;
        bool in_flow = false;
        std::size_t committed_ingress_rounds = 0;
        std::vector<std::size_t> ingress_ties{};
    };

    struct PdRead { std::string request; std::string transition; };

    struct PendingRead {
        std::size_t boundary;
        PollPosition sample;
        std::size_t caller_returned;
        std::optional<std::size_t> reply;
        LeaseId observation;
        LeaseId caller;
        std::size_t action;
        std::optional<PdRead> pd{};
    };

    [[nodiscard]] Result<void> track_pd_poll(const std::string & group, const PendingRead & read);
    [[nodiscard]] Result<StructuredValue> resource_call(AdmittedCall & call);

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
    WorkerProtocol * peer_ = nullptr;
    Timeline & timeline_;
    ServiceTimes & times_;
    ResourceObserver * observer_;
    ControlObserver * control_observer_;
    ExecutionInputsWriter * execution_inputs_;
    CpuMessages cpu_;
    struct Observers {
        LeaseId producer;
        std::set<std::string> instances;
    };
    std::map<std::size_t, Observers> observed_;
    std::map<StructuredValue, std::size_t> notification_ids_;
    std::map<std::size_t, CompletionNotice> notices_;
    std::set<std::size_t> pending_notices_;
    std::map<TaskIdentity, std::size_t> running_calls_;
    std::map<std::string, PendingRead> pending_reads_;
    std::size_t next_action_ = 0;
    bool shutdown_ = false;
};

} // namespace prologue
