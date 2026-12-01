#pragma once

#include <nlohmann/json.hpp>

#include "core/contracts/serving.hpp"

namespace prologue {

// One native decision names a template action; it does not prescribe a framework-specific step machine.
struct ServingAction {
    TaskIdentity task;
    std::string name;
    nlohmann::json condition;
    Parameters parameters;
    nlohmann::json work;

    // emits_output separates a publication from the later native request-state update.
    nlohmann::json outputs;
};

} // namespace prologue
