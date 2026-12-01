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
    virtual void bind(TemplateFrame & frame, const std::string & instance, StructuredValue & work) const = 0;
    virtual std::map<std::string, StateBindings> state_inputs(const StructuredValue & bindings, const StructuredValue & work) const = 0;
};

struct Framework {
    TemplateDeclarations (*describe)(CoarseGraph);
    TemplateLibrary (*compile)(const TemplateDeclarations &);
    ObservedTemplateWork (*observed_work)(const TemplateDeclarations &);
    StructuredValue (*domain)(const StructuredValue &);
    StructuredValue (*link)(std::map<std::size_t, TemplateLibrary> &);
    std::unique_ptr<LocalWorkerBindings> (*local_bindings)(const TemplateLibrary &, const StructuredValue &);
};

const Framework & framework(const StructuredValue & environment);
const Framework & framework(const std::map<std::size_t, TemplateLibrary> & libraries);

} // namespace prologue
