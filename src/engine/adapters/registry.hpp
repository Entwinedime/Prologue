#pragma once

#include <cstddef>
#include <map>
#include <memory>
#include <string>

#include "core/templates/production.hpp"

namespace prologue {

// Worker-specific state and placement bind a selected local frame to its target.
class LocalWorkerBindings {
public:
    virtual ~LocalWorkerBindings() = default;
    [[nodiscard]] virtual Result<void> bind(TemplateFrame & frame, const std::string & instance, StructuredValue & work) const = 0;
    [[nodiscard]] virtual Result<std::map<std::string, StateBindings>> state_inputs(const StructuredValue & bindings, const StructuredValue & work) const = 0;
};

struct Framework {
    Result<TemplateDeclarations> (*describe)(CoarseGraph);
    Result<TemplateLibrary> (*compile)(const TemplateDeclarations &);
    Result<ObservedTemplateWork> (*observed_work)(const TemplateDeclarations &);
    Result<StructuredValue> (*domain)(const StructuredValue &);
    Result<StructuredValue> (*link)(std::map<std::size_t, TemplateLibrary> &);
    Result<std::unique_ptr<LocalWorkerBindings>> (*local_bindings)(const TemplateLibrary &, const StructuredValue &);
};

[[nodiscard]] Result<const Framework *> framework(const StructuredValue & environment);
[[nodiscard]] Result<const Framework *> framework(const std::map<std::size_t, TemplateLibrary> & libraries);

} // namespace prologue
