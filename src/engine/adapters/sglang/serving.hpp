#pragma once

#include "adapters/sglang/workers.hpp"
#include "core/serving/controller/native.hpp"
#include "core/serving/session.hpp"

namespace prologue::sglang {

struct ServingTask {
    struct Participant {
        std::string group;
        std::int64_t rank;
        std::size_t source;
        CanonicalJson environment;
        CanonicalJson cost_domain;
        WorkerPlacement placement;
    };
    struct Instance {
        std::string id;
        ServingSettings capacity;
        std::optional<std::int64_t> microbatch_requests;
        std::int64_t prefill_chunk_tokens;
        bool mixed_batches;
        CanonicalJson expert_routes;
        std::optional<std::vector<IngressRound>> ingress;
        std::vector<Participant> participants;
    };
    std::vector<Request> requests;
    std::vector<Instance> instances;
    CanonicalJson sources;
    CanonicalJson prefixes;
    ServiceDuration given;
    std::optional<MeasuredInputs> timing;
    bool observed_ingress = false;
};

struct ServedOutput {
    ServingResult result;
    TimingSummary timing;
    CpuProtocolSummary cpu;
    bool observed_ingress;
};

std::expected<ServedOutput, ServingGap> serve(TemplateSelections & selections, ServingTask task, ServiceCosts & costs, ControlPeer & peer,
                                              ExecutionObserver * execution = nullptr, ResourceObserver * resources = nullptr,
                                              ControlObserver * control = nullptr, GapCollector * collector = nullptr);

} // namespace prologue::sglang
