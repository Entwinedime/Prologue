#pragma once

#include <span>
#include <vector>

#include "core/graph/graph.hpp"
#include "core/templates/library.hpp"

namespace prologue {

struct EntrySpecification {
    std::size_t scope;
    std::string action;
    StructuredValue condition;
};

struct TemplateDeclarations {
    CoarseGraph graph;
    std::vector<EntrySpecification> entries;
};

struct ObservedTemplateWork {
    StructuredValue domain;
    std::vector<SharedTemplateDefinition> definitions;
    std::vector<TemplateInterval> origins;
};

class TemplateCompiler {
public:
    [[nodiscard]] static Result<TemplateLibrary> extract(const CoarseGraph & source, std::span<const EntrySpecification> entries, StructuredValue domain,
                                   std::vector<TemplateInterval> * origins = nullptr);
};

} // namespace prologue
