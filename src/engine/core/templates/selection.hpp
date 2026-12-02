#pragma once

#include <map>
#include <set>
#include <string>
#include <string_view>
#include <utility>
#include <variant>
#include <vector>

#include "core/contracts/json.hpp"

#include "core/templates/library.hpp"

namespace prologue {

template<class T>
[[nodiscard]] Result<T> selection_value(Result<SelectionOutcome<T>> selected) {
    if (!selected) return std::unexpected(std::move(selected.error()));
    if (const auto * gap = std::get_if<SelectionGap>(&*selected)) {
        auto detail = wire_json(gap->details);
        if (!detail) return std::unexpected(std::move(detail.error()));
        return std::unexpected(Diagnostic{ErrorCode::template_gap, gap->pointer, *std::move(detail)});
    }
    return std::get<T>(*std::move(selected));
}

using SelectionResult = SelectionOutcome<TemplateEntry>;

struct SelectionMemoStats {
    std::size_t hits = 0;
    std::size_t misses = 0;
    std::size_t entries = 0;
    std::size_t retained_bytes = 0;
};

// The immutable library outlives this index; dynamic target choices never modify its source candidates.
class TemplateSelection {
public:
    [[nodiscard]] static Result<TemplateSelection> build(const TemplateLibrary & library);
    [[nodiscard]] static Result<TemplateSelection> build(const TemplateLibrary &&) = delete;
    TemplateSelection(TemplateSelection &&) = default;
    TemplateSelection(const TemplateSelection &) = delete;
    TemplateSelection & operator=(const TemplateSelection &) = delete;
    const TemplateLibrary & library() const & { return library_; }
    const TemplateLibrary & library() const && = delete;
    [[nodiscard]] Result<TemplateEntry> select(std::string_view action, const StructuredValue & condition, const Parameters & parameters,
                         const std::map<std::string, StateBindings> & state_inputs = {}, const StructuredValue & work = nullptr) const;
    [[nodiscard]] Result<SelectionResult> select_result(std::string_view action, const StructuredValue & condition, const Parameters & parameters,
                                  const std::map<std::string, StateBindings> & state_inputs = {},
                                  const StructuredValue & work = nullptr,
                                  bool memoize = true, SelectionMemoStats * stats = nullptr) const;
    [[nodiscard]] Result<StructuredValue> query(const StructuredValue & demand) const;

private:
    explicit TemplateSelection(const TemplateLibrary & library) : library_(library) {}

    struct Candidate {
        const TemplateFrame * bindings;
        std::size_t definition;
        const TemplateGuard * guard;
    };
    using Family = std::vector<Candidate>;


    class FamilyIndex;
    class FrameSelection;

    [[nodiscard]] Result<SelectionResult> evaluate_request(std::string_view action, const StructuredValue & condition,
        const Parameters & parameters, const std::map<std::string, StateBindings> & state_inputs,
        const StructuredValue & work, bool memoize, SelectionMemoStats * stats,
        std::set<const TemplateFrame *> * observed) const;

    const TemplateLibrary & library_;
    std::vector<Family> families_;
    std::map<const TemplateFrame *, std::size_t> membership_;
    std::map<std::pair<std::string, StructuredValue>, std::set<std::size_t>> roots_;
};

class TemplateSelections {
public:
    explicit TemplateSelections(const std::map<std::size_t, TemplateLibrary> & libraries) : libraries_(libraries) {}
    [[nodiscard]] Result<const TemplateSelection *> get(std::size_t source) &;
    [[nodiscard]] Result<const TemplateSelection *> get(std::size_t) && = delete;

private:
    const std::map<std::size_t, TemplateLibrary> & libraries_;
    std::map<std::size_t, TemplateSelection> indexes_;
};

} // namespace prologue
