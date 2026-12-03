#pragma once

#include <stdexcept>
#include <string>

#include <nlohmann/json_fwd.hpp>

#include "core/templates/selection.hpp"

namespace prologue {

class JsonValue;

class TemplateGap final : public std::invalid_argument {
public:
    explicit TemplateGap(nlohmann::json details);
    const nlohmann::json & details() const { return *details_; }

private:
    std::shared_ptr<const nlohmann::json> details_;
};

using DefinitionLoader = std::function<SharedTemplateDefinition(const nlohmann::json &)>;
TemplateLibrary read_template_library(JsonValue source, const nlohmann::json * header = nullptr, const DefinitionLoader & loader = {});
TemplateDefinition read_template_definition(const nlohmann::json & source);
StateBindings read_state_bindings(const nlohmann::json & source);
nlohmann::json template_document(const TemplateDefinition & definition);
nlohmann::json template_document(const TemplateLibrary & library);
nlohmann::json template_document(const TemplateGapInfo & gap);
nlohmann::json query_template(const TemplateSelection & selection, const nlohmann::json & demand);
nlohmann::json template_evidence(const TemplateLibrary & library, const nlohmann::json & measured, const TemplateLibrary & recipient);
TemplateLibrary supplement_template(const TemplateLibrary & library, const nlohmann::json & demand, const nlohmann::json & evidence);
std::string definition_digest(const nlohmann::json & definition);

} // namespace prologue
