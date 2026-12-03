#pragma once

#include <map>
#include <set>
#include <stdexcept>
#include <string>
#include <string_view>
#include <utility>
#include <vector>

#include "core/templates/library.hpp"

namespace prologue {

struct TemplateGapInfo {
    enum class Status : std::uint8_t { NoDeclaredCandidates, AmbiguousImplementation, UnmatchedConditions };

    struct Caller {
        std::size_t definition;
        Parameters parameters;
        std::string binding;
    };
    struct RowAdmission {
        RowCall row;
        std::size_t admitted;
    };
    struct Cut {
        std::vector<std::size_t> path;
        bool competing;
        std::string site;
        std::string role;
        std::string implementation;
        Parameters parameters;
        std::optional<TemplateInterface> interface;
        std::variant<std::monostate, ParameterBindError, RowAdmission, TemplateGuard, std::string> detail;
        std::string binding;
        std::vector<Caller> callers;
    };

    Status status;
    std::string action;
    CanonicalJson condition;
    Parameters parameters;
    CanonicalJson domain;
    std::optional<ScopeWork> context;
    std::map<std::string, StateBindings> state_inputs;
    std::optional<std::string> site;
    std::optional<Cut> cut;
};

struct TemplateMatch {
    std::size_t observation;
    ObservedArguments input;
};

// The immutable library outlives this index; dynamic target choices never modify its source candidates.
class TemplateSelection {
public:
    explicit TemplateSelection(const TemplateLibrary & library);
    TemplateSelection(const TemplateSelection &) = delete;
    TemplateSelection & operator=(const TemplateSelection &) = delete;
    const TemplateLibrary & library() const { return library_; }
    std::expected<TemplateEntry, TemplateGapInfo> select(std::string_view action, const CanonicalJson & condition, const Parameters & parameters,
                                                         const std::map<std::string, StateBindings> & state_inputs = {},
                                                         std::span<const BatchMember> members = {}, const ScopeWork * context = nullptr) const;
    std::expected<std::optional<TemplateMatch>, TemplateGapInfo> query(std::string_view action, const CanonicalJson & condition, const Parameters & parameters,
                                                                       const std::map<std::string, StateBindings> & state_inputs, const ScopeWork & work) const;
    void validate_branches(const TemplateFrame & frame) const;

private:
    struct Candidate {
        const TemplateFrame * bindings;
        std::size_t definition;
        const TemplateGuard * guard;
        std::shared_ptr<const ScopeCostSpec> cost_spec{};
    };
    using Family = std::vector<Candidate>;

    struct ActionFamilies {
        std::set<std::size_t> observed;
        std::set<std::size_t> imported;
    };

    class FamilyIndex;
    class FrameSelection;

    const TemplateLibrary & library_;
    std::vector<Family> families_;
    std::map<const TemplateFrame *, std::size_t> membership_;
    std::map<std::pair<std::string, CanonicalJson>, ActionFamilies> roots_;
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
