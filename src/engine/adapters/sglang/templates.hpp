#pragma once

#include <cstddef>
#include <map>
#include <string_view>
#include <vector>

#include "core/contracts/json.hpp"

#include "core/graph/graph.hpp"
#include "core/templates/production.hpp"
#include "core/templates/library.hpp"

namespace prologue::sglang {

// Native facts select execution classes; capture and control share the same template contract.
class NativeTemplates {
public:
    [[nodiscard]] static Result<TemplateDeclarations> describe(CoarseGraph graph);
    [[nodiscard]] static Result<TemplateLibrary> compile(const TemplateDeclarations & source);
    [[nodiscard]] static Result<ObservedTemplateWork> observed_work(const TemplateDeclarations & source);
    [[nodiscard]] static Result<void> qualify_action(std::string_view action, const StructuredValue & facts,
                                                    const StructuredValue & work);
    [[nodiscard]] static Result<StructuredValue> condition(std::string_view action, StructuredValue facts);
    [[nodiscard]] static Result<StructuredValue> domain(const StructuredValue & environment);
};

[[nodiscard]] Result<StructuredValue> link_serving_libraries(std::map<std::size_t, TemplateLibrary> & libraries);

} // namespace prologue::sglang
