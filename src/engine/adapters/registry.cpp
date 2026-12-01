#include "adapters/registry.hpp"

#include <string_view>

#include "adapters/sglang/templates.hpp"
#include "adapters/sglang/workers.hpp"

namespace prologue {
namespace {

Result<const Framework *> framework_named(std::string_view name) {
    static const std::map<std::string_view, Framework> adapters{
        {"sglang", {sglang::NativeTemplates::describe, sglang::NativeTemplates::compile, sglang::NativeTemplates::observed_work,
                    sglang::NativeTemplates::domain, sglang::link_serving_libraries,
                    [](const TemplateLibrary & library, const StructuredValue & target) {
                        return sglang::WorkerBindings::make(library, target).transform(
                            [](sglang::WorkerBindings binding) -> std::unique_ptr<LocalWorkerBindings> {
                                return std::make_unique<sglang::WorkerBindings>(std::move(binding));
                            });
                    }}}
    };
    const auto found = adapters.find(name);
    if (found == adapters.end())
        return std::unexpected(Diagnostic{ErrorCode::invalid_value, "/framework", "unsupported serving framework: " + std::string(name)});
    return &found->second;
}

} // namespace

Result<const Framework *> framework(const StructuredValue & environment) {
    return JsonCursor(environment).field("framework")
        .and_then([](const JsonCursor & node) { return node.as<std::string>(); })
        .and_then([](const std::string * name) { return framework_named(*name); });
}

Result<const Framework *> framework(const std::map<std::size_t, TemplateLibrary> & libraries) {
    const auto first = libraries.find(0);
    if (first == libraries.end())
        return std::unexpected(Diagnostic{ErrorCode::invalid_reference, "/libraries/0", "missing primary serving library"});
    const auto adapter = framework(first->second.domain);
    if (!adapter) return adapter;
    for (const auto & [_, library] : libraries) {
        const auto current = framework(library.domain);
        if (!current) return current;
        if (*current != *adapter)
            return std::unexpected(Diagnostic{ErrorCode::invalid_value, "/framework", "serving libraries must use the same framework"});
    }
    return adapter;
}

} // namespace prologue
