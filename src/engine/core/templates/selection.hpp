#pragma once

#include <map>
#include <set>
#include <stdexcept>
#include <string>
#include <string_view>
#include <utility>
#include <variant>
#include <vector>

#include "core/contracts/json.hpp"

#include "core/templates/library.hpp"

namespace prologue {

class TemplateGap final : public std::invalid_argument {
public:
    explicit TemplateGap(StructuredValue details);
    const StructuredValue & details() const { return details_; }

private:
    StructuredValue details_;
};

using SelectionResult = std::variant<TemplateEntry, TemplateGap>;

// The immutable library outlives this index; dynamic target choices never modify its source candidates.
class TemplateSelection {
public:
    explicit TemplateSelection(const TemplateLibrary & library);
    TemplateSelection(const TemplateSelection &) = delete;
    TemplateSelection & operator=(const TemplateSelection &) = delete;
    const TemplateLibrary & library() const { return library_; }
    TemplateEntry select(std::string_view action, const StructuredValue & condition, const Parameters & parameters,
                         const std::map<std::string, StateBindings> & state_inputs = {}, const StructuredValue & work = nullptr) const;
    SelectionResult select_result(std::string_view action, const StructuredValue & condition, const Parameters & parameters,
                                  const std::map<std::string, StateBindings> & state_inputs = {},
                                  const StructuredValue & work = nullptr) const;
    StructuredValue query(const StructuredValue & demand) const;

private:
    struct Candidate {
        const TemplateFrame * bindings;
        std::size_t definition;
        const TemplateGuard * guard;
    };
    using Family = std::vector<Candidate>;


    class FamilyIndex;
    class FrameSelection;

    const TemplateLibrary & library_;
    std::vector<Family> families_;
    std::map<const TemplateFrame *, std::size_t> membership_;
    std::map<std::pair<std::string, StructuredValue>, std::set<std::size_t>> roots_;
};

class TemplateSelections {
public:
    explicit TemplateSelections(const std::map<std::size_t, TemplateLibrary> & libraries) : libraries_(libraries) {}
    const TemplateSelection & get(std::size_t source);

private:
    const std::map<std::size_t, TemplateLibrary> & libraries_;
    std::map<std::size_t, TemplateSelection> indexes_;
};

} // namespace prologue
