#pragma once

#include "core/serving/action.hpp"

#include <cstddef>
#include <map>
#include <set>
#include <string>
#include <string_view>
#include <vector>

#include "core/contracts/json.hpp"

#include "adapters/sglang/workers.hpp"
#include "core/serving/action_graphs.hpp"
#include "core/templates/library.hpp"
#include "core/templates/selection.hpp"

namespace prologue::sglang {

class NativeActionGraphs final : public ActionGraphs {
public:
    NativeActionGraphs(const TemplateSelection & selection, StructuredValue environment, std::vector<Resource> resources,
                       std::string group, std::string instance);
    CoarseGraph build(const ServingAction & action, const StructuredValue & bindings,
                      std::vector<TemplateInterval> * origins) override;
    std::map<std::string, TensorLayout> outputs(std::string_view action, const StructuredValue & condition, const Parameters & parameters) const override;
    void append_retained_bindings(std::vector<std::string_view> & bindings) const override;

private:
    TemplateEntry select(std::string_view action, const StructuredValue & condition, const Parameters & parameters,
                         const std::map<std::string, StateBindings> & state_inputs = {}, const StructuredValue & work = nullptr) const;
    std::set<std::string> bind_values(const TemplateEntry & entry, const StructuredValue & values, Direction direction, GraphInvocation & call) const;
    void bind_inputs(const TemplateFrame & frame, const std::map<std::string, StorageBinding> & fields, const std::set<std::string> & explicit_inputs,
                     GraphInvocation & call) const;
    void bind_buffers(const TemplateFrame & frame, GraphInvocation & call);

    const TemplateLibrary & library_;
    const TemplateSelection & selection_;
    std::shared_ptr<const StructuredValue> environment_;
    std::vector<Resource> resources_;
    WorkerBindings worker_;
    std::string group_;
    std::string instance_;
    std::map<std::size_t, std::map<std::string, StorageBinding>> batches_;
    std::map<std::string, StorageBinding> buffers_;
    std::set<std::string> signals_;
    std::set<std::string> values_;
};

} // namespace prologue::sglang
