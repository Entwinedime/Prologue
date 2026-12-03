#pragma once

#include <map>
#include <string>
#include <string_view>
#include <vector>

#include "core/contracts/serving.hpp"
#include "core/graph/graph.hpp"
#include "core/templates/selection.hpp"

namespace prologue {

struct TemplateInterval;
enum class InstantiationMode : std::uint8_t;

// Framework ABI binds actions and describes their results without exposing native implementation details.
class ActionGraphs {
public:
    virtual ~ActionGraphs() = default;

    // Origins, when requested, follow the instantiated work order and are resolved before execution.
    virtual std::expected<CoarseGraph, TemplateGapInfo> build(const ServingAction & action, const InvocationBindings & bindings,
                                                              std::vector<TemplateInterval> * origins, InstantiationMode mode) = 0;
    virtual std::expected<std::map<std::string, TensorLayout>, TemplateGapInfo> outputs(std::string_view action, const CanonicalJson & condition,
                                                                                        const Parameters & parameters) const = 0;
    virtual void append_retained_bindings(std::vector<std::string_view> & bindings) const = 0;
};

} // namespace prologue
