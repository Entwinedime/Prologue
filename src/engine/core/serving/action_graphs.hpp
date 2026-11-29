#pragma once

#include <map>
#include <string>
#include <string_view>
#include <vector>

#include "core/contracts/serving.hpp"
#include "core/graph/graph.hpp"

namespace prologue {

struct TemplateInterval;

// Framework ABI binds actions and describes their results without exposing native implementation details.
class ActionGraphs {
public:
    virtual ~ActionGraphs() = default;

    // Origins, when requested, follow the instantiated work order and are resolved before execution.
    virtual CoarseGraph build(const ServingAction & action, const nlohmann::json & bindings,
                              std::vector<TemplateInterval> * origins) = 0;
    virtual std::map<std::string, TensorLayout> outputs(std::string_view action, const nlohmann::json & condition, const Parameters & parameters) const = 0;
    virtual void append_retained_bindings(std::vector<std::string_view> & bindings) const = 0;
};

} // namespace prologue
