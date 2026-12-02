#pragma once

#include <map>
#include <string>
#include <stop_token>

#include "core/serving/action_graphs.hpp"
#include "core/serving/control.hpp"
#include "core/templates/expand_action.hpp"
#include "core/serving/execution/dependencies.hpp"

namespace prologue {

class ServiceTimes;
class ExecutionInputsWriter;
using SimulationOutcome = std::variant<StructuredValue, GapScan>;

struct ServingParticipant {
    ActionGraphs & graphs;
    GraphDependencies & dependencies;
    std::int64_t actor = 0;
};

class ServingSession {
public:
    ServingSession(ServingControl & control, Timeline & timeline, ServiceTimes & times, std::map<std::string, ServingParticipant> participants);
    [[nodiscard]] Result<SimulationOutcome> run(std::stop_token stop = {}, ExecutionInputsWriter * inputs = nullptr, bool scan_frontier = false);

private:
    ServingControl & control_;
    Timeline & timeline_;
    ServiceTimes & times_;
    std::map<std::string, ServingParticipant> participants_;
};

} // namespace prologue
