#pragma once

#include <cstdint>
#include <functional>
#include <optional>
#include <stop_token>
#include <string>

#include "core/serving/execution_inputs.hpp"
#include "core/serving/execution/timing.hpp"
#include "core/serving/session.hpp"
#include "core/templates/library.hpp"

namespace prologue {

class WorkerProtocol;
class ExecutionObserver;
class ResourceObserver;
class PollMargins;
class ControlObserver;
class ServiceCosts;
class TemplateSelections;

} // namespace prologue

namespace prologue::sglang {

struct ServingExecutionOptions {
    InputBasis basis = InputBasis::nominal;
    PollMargins * poll_margins = nullptr;
    std::optional<StructuredValue> * terminal_poll_margins = nullptr;
    std::int64_t * terminal_time = nullptr;
    std::int64_t max_same_ns_events = default_max_same_ns_events;
    std::stop_token stop;
    int cancel_fd = -1;
    std::string job_id;
    ExecutionInputsWriter * execution_inputs = nullptr;
    bool scan_frontier = false;
};

[[nodiscard]] Result<SimulationOutcome> simulate(TemplateSelections & selections, const StructuredValue & task,
    ExecutionInputs * timing, ServiceCosts & costs, const std::function<Result<WorkerProtocol *>()> & connect_worker,
    ExecutionObserver * execution,
    ResourceObserver * resources, ControlObserver * control, ServingExecutionOptions options);

} // namespace prologue::sglang
