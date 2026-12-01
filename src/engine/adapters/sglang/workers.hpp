#pragma once

#include <cstdint>
#include <map>
#include <string>

#include "core/contracts/json.hpp"

#include "adapters/registry.hpp"

namespace prologue::sglang {

// Source-authorized relocation changes bindings, never the shared template definitions.
class WorkerBindings final : public LocalWorkerBindings {
public:
    [[nodiscard]] static Result<WorkerBindings> make(const TemplateLibrary & library, const StructuredValue & environment);
    [[nodiscard]] Result<void> bind(TemplateFrame & frame, const std::string & instance, StructuredValue & work) const override;
    [[nodiscard]] Result<std::map<std::string, StateBindings>> state_inputs(const StructuredValue & bindings, const StructuredValue & work) const override;

private:
    WorkerBindings(const TemplateLibrary & library, std::int64_t rank) : library_(library), rank_(rank) {}
    [[nodiscard]] Result<void> initialize(const JsonCursor & source, const JsonCursor & target, const StructuredValue & environment);
    [[nodiscard]] Result<void> bind_worker(TemplateFrame & frame, const std::string & instance, const StructuredValue & work) const;
    [[nodiscard]] Result<void> bind_pool(const std::string & name, const StructuredValue & source, const StructuredValue & target);
    [[nodiscard]] Result<void> relocate(StateBindings & state) const;

    const TemplateLibrary & library_;
    std::int64_t rank_;
    struct LayerPlacement {
        std::int64_t begin;
        std::int64_t end;
        std::int64_t target;
    };
    struct GroupBinding {
        std::string role;
        std::string channel;
        std::vector<std::int64_t> members;
    };
    std::map<std::string, std::string> sites_;
    std::map<std::string, LayerPlacement> layers_;
    std::map<std::string, GroupBinding> source_groups_, target_groups_;
    std::map<std::string, std::map<std::string, StateBindings>> states_;
};

} // namespace prologue::sglang
