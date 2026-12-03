#pragma once

#include <cstddef>
#include <cstdint>
#include <map>
#include <string>
#include <vector>

#include "core/serving/action_graphs.hpp"
#include "core/serving/controller/native.hpp"
#include "core/serving/execution/communication.hpp"
#include "core/serving/execution/dependencies.hpp"

namespace prologue {

class ServiceTimes;

struct ServingParticipant {
    ActionGraphs & graphs;
    GraphDependencies & dependencies;
};

struct TokenPublication {
    std::string request;
    std::int64_t generated_tokens;
    bool finished;
    std::int64_t time_ns;
};

struct ServingResult {
    std::int64_t completed_ns;
    std::map<std::string, std::size_t> actions;
    std::size_t completed_events;
    std::size_t work_intervals;
    PayloadCoverage communication;
    std::size_t requests;
    std::size_t free_pages;
    std::vector<TokenPublication> outputs;
};

class ServingSession {
public:
    ServingSession(NativeController & control, Timeline & timeline, ServiceTimes & times, std::map<std::string, ServingParticipant> participants);
    std::expected<ServingResult, ServingGap> run();

private:
    NativeController & control_;
    Timeline & timeline_;
    ServiceTimes & times_;
    std::map<std::string, ServingParticipant> participants_;
};

} // namespace prologue
