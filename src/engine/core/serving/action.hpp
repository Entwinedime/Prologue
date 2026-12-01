#pragma once

#include "core/contracts/json.hpp"

#include "core/contracts/serving.hpp"

namespace prologue {

// One native decision names a template action; it does not prescribe a framework-specific step machine.
struct ServingAction {
    TaskIdentity task;
    std::string name;
    StructuredValue condition;
    Parameters parameters;
    StructuredValue work;

    // emits_output separates a publication from the later native request-state update.
    StructuredValue outputs;
};

} // namespace prologue
