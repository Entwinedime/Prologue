#pragma once

#include <cstdint>
#include <map>
#include <string>

#include "core/templates/library.hpp"

namespace prologue::sglang {

struct WorkerPlacement {
    struct Group {
        std::string channel;
        std::string role;
        std::vector<std::int64_t> members;
    };
    std::int64_t rank;
    std::map<std::string, std::string> sites;
    std::map<std::string, std::map<std::int64_t, std::int64_t>> layers;
    std::map<std::string, Group> source_groups;
    std::map<std::string, Group> target_groups;
};

// Source-authorized relocation changes bindings, never the shared template definitions.
class WorkerBindings {
public:
    WorkerBindings(const TemplateLibrary & library, WorkerPlacement placement);
    void bind(TemplateFrame & frame, const std::string & instance, const ActionRuntimeInputs & work) const;
    std::map<std::string, StateBindings> state_inputs(const InvocationBindings & bindings, const ActionRuntimeInputs & work) const;

private:
    void bind_worker(TemplateFrame & frame, const std::string & instance, const ActionRuntimeInputs & work, const PeerRows * inherited_rows = nullptr) const;
    const TemplateLibrary & library_;
    WorkerPlacement placement_;
    std::map<std::string, std::map<std::string, StateBindings>> states_;
};

} // namespace prologue::sglang
