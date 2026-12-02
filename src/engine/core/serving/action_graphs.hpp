#pragma once

#include <map>
#include <stop_token>
#include <string>
#include <string_view>
#include <variant>
#include <vector>

#include "core/serving/action.hpp"
#include "core/templates/evidence_gaps.hpp"
#include "core/graph/graph.hpp"

namespace prologue {

struct TemplateInterval;
using ActionOutcome = std::variant<CoarseGraph, StructuralGap>;

// Framework ABI binds actions and describes their results without exposing native implementation details.
class ActionGraphs {
public:
    virtual ~ActionGraphs() = default;

    // Origins, when requested, follow the instantiated work order and are resolved before execution.
    [[nodiscard]] virtual Result<ActionOutcome> build(const ServingAction & action, const StructuredValue & bindings,
                              std::vector<TemplateInterval> * origins, std::stop_token stop) = 0;
    [[nodiscard]] virtual Result<std::map<std::string, TensorLayout>> outputs(std::string_view action, const StructuredValue & condition, const Parameters & parameters) const = 0;
    [[nodiscard]] virtual Result<std::optional<StructuralGap>> probe(const ServingAction & action, const StructuredValue & bindings) const = 0;
    [[nodiscard]] virtual Result<void> qualify_bindings(const StructuredValue & bindings, const StructuredValue & work) const = 0;
    virtual void append_retained_bindings(std::vector<std::string_view> & bindings) const = 0;
};

} // namespace prologue
