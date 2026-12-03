#pragma once

#include <optional>
#include <string>
#include <variant>
#include <vector>

#include "core/serving/execution_inputs.hpp"
#include "core/serving/resources/service.hpp"

namespace prologue {

struct CpuMessageKey {
    std::string group;
    std::int64_t source;
    std::int64_t target;
    std::int64_t tag;
    std::int64_t ordinal;

    auto operator<=>(const CpuMessageKey &) const = default;
};

struct CpuDescriptor {
    std::string dtype;
    std::int64_t elements;
    std::int64_t element_bytes;
    bool receiving;
    CanonicalJson record;
};

struct CpuExecution {
    std::string operation;
    bool in_flow;
    std::shared_ptr<const ScopeWork> work;
    CanonicalJson channel;
    CanonicalJson identity;
    CanonicalJson record;
};

struct CpuPost {
    CpuMessageKey key;
    CpuDescriptor descriptor;
    CpuExecution execution;
    std::string source;
    std::string target;
};

struct CpuWait {
    CpuMessageKey key;
    CpuExecution execution;
};

using CpuCall = std::variant<CpuPost, CpuWait>;

struct ReadInput {
    bool waiting;
    bool in_flow;
    CanonicalJson context;
    std::optional<std::int64_t> deadline;
    CanonicalJson trace_context{};
};

struct WakeActors {
    std::vector<std::string> groups;
};
struct DeclareNotice {
    std::size_t request;
    NotificationKey key;
    std::vector<NotificationKey> after;
    std::vector<std::string> signals;
};
struct ActionValues {
    std::size_t boundary;
    CanonicalJson values;
};
struct ReadResult {
    std::size_t boundary;
    CanonicalJson result;
    CanonicalJson clocks;
};
struct CheckCompletion {
    std::size_t boundary;
    std::string signal;
};
struct ObserveCompletion {
    std::size_t boundary;
    std::size_t event;
};
struct DescribeAction {
    std::string action;
    CanonicalJson condition;
    Parameters parameters;
};
struct NativeProtocol {
    CanonicalJson record;
};
struct RequestClock {};
struct ActorStopped {};
struct ActorIdle {
    bool waiting;
};
struct ResourceCall {
    ResourceRequest request;
    CanonicalJson record;
};

using PeerCallPayload = std::variant<ServingAction, CpuCall, ReadInput, WakeActors, DeclareNotice, ActionValues, ReadResult, CheckCompletion, ObserveCompletion,
                                     DescribeAction, NativeProtocol, RequestClock, ActorStopped, ActorIdle, ResourceCall>;

struct PeerCall {
    std::size_t id;
    std::string group;
    bool waiting;
    PeerCallPayload payload;
};

struct PeerReady {};
struct PeerWaiting {};
struct PeerResetDone {};
struct PeerFailure {
    std::string error;
};
using PeerMessage = std::variant<PeerReady, PeerWaiting, PeerResetDone, PeerFailure, PeerCall>;

struct PeerSource {
    CanonicalJson instances;
};
struct PeerConfigure {
    struct Instance {
        std::string id;
        std::vector<std::pair<std::string, std::size_t>> groups;
        ServingSettings settings;
        std::int64_t prefill_chunk_tokens;
        bool mixed_batches;
        CanonicalJson expert_routes;
        std::optional<std::int64_t> microbatch_requests;
    };

    std::vector<Instance> instances;
    std::vector<Request> requests;
    CanonicalJson prefixes;
    bool observe;
};
struct AdvanceInput {
    std::int64_t now_ns;
    std::vector<std::size_t> arrivals;
};
struct NoticeEvent {
    std::size_t event;
};
struct ActionReturned {
    std::int64_t completed_ns;
    std::map<std::string, StorageBinding> values;
    std::optional<std::size_t> read_boundary;
    std::optional<std::size_t> observation;
};

using PeerReply = std::variant<std::monostate, bool, std::int64_t, AdvanceInput, NoticeEvent, ActionReturned, CpuMessageKey,
                               std::map<std::string, TensorLayout>, ResourceReply>;
struct PeerTurn {
    bool next;
    std::optional<std::pair<std::size_t, PeerReply>> reply;
};
struct PeerShutdown {};
struct PeerReset {};
struct PeerClose {};
using PeerCommand = std::variant<PeerSource, PeerConfigure, PeerTurn, PeerShutdown, PeerReset, PeerClose>;

class ControlPeer {
public:
    virtual ~ControlPeer() = default;
    virtual PeerMessage receive() = 0;
    virtual void send(const PeerCommand & command) = 0;
};

// These projections are used only by observers.
CanonicalJson configuration_record(const PeerConfigure & configuration);
CanonicalJson requests_record(std::span<const Request> requests);
CanonicalJson input_record(const InputReadKey & key, const CanonicalJson & record);
CanonicalJson notification_record(const NotificationKey & key);
CanonicalJson resource_record(const ResourceReply & reply);
CanonicalJson outputs_record(std::span<const ActionOutput> outputs);
std::shared_ptr<const ScopeBindings> cpu_binding(const CpuMessageKey & key, const CpuDescriptor & descriptor, const CpuExecution & execution);

enum class CpuPhase : std::uint8_t { Post, Readiness, Ready, Consumed };
CanonicalJson cpu_record(CpuPhase phase, std::size_t rank, const CpuMessageKey & key, std::optional<std::size_t> event,
                         const CpuExecution * execution = nullptr, const CpuDescriptor * descriptor = nullptr, std::span<const std::size_t> prerequisites = {},
                         ServiceDuration service = {});

} // namespace prologue
