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
    WorkerBindings(const TemplateLibrary & library, const StructuredValue & environment);
    void bind(TemplateFrame & frame, const std::string & instance, StructuredValue & work) const override;
    std::map<std::string, StateBindings> state_inputs(const StructuredValue & bindings, const StructuredValue & work) const override;

private:
    void bind_worker(TemplateFrame & frame, const std::string & instance, const StructuredValue & work) const;
    void bind_pool(const std::string & name, const StructuredValue & source, const StructuredValue & target);

    const TemplateLibrary & library_;
    const StructuredValue & source_;
    const StructuredValue & target_;
    std::map<std::string, std::string> sites_;
    std::map<std::string, std::map<std::int64_t, std::int64_t>> layers_;
    std::map<std::string, std::map<std::string, StateBindings>> states_;
};

} // namespace prologue::sglang
