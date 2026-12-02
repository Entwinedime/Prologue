#pragma once

#include <array>
#include <filesystem>
#include <map>
#include <optional>
#include <span>
#include <stop_token>
#include <string>
#include <vector>

#include "core/serving/action.hpp"
#include "core/serving/execution/timing.hpp"
#include "tools/publication.hpp"

namespace prologue {

class ControlObserver;
class ExecutionObserver;
class ExecutionInputsWriter;

struct InputPosition {
    std::string group;
    std::size_t step;
    auto operator<=>(const InputPosition &) const = default;
};

struct InvocationInput {
    const StructuredValue & record;
    InputPosition position;
    const StructuredValue * layout;

    const StructuredValue * bindings() const;
    [[nodiscard]] Result<GraphTiming> timing(const CoarseGraph & graph, ExecutionObserver * observer = nullptr) const;
};

class ExecutionInputs {
public:
    [[nodiscard]] static Result<ExecutionInputs> read(const std::filesystem::path & path, ControlObserver * observer = nullptr);
    [[nodiscard]] static Result<ExecutionInputs> read(const StructuredValue & source, ControlObserver * observer = nullptr);
    [[nodiscard]] Result<void> bind(std::span<const std::string> participants) const;
    static StructuredValue work_identity(const StructuredValue & work);
    static StructuredValue action_identity(const ServingAction & action);
    [[nodiscard]] static Result<StructuredValue> notification_identity(const StructuredValue & value);
    const StructuredValue * next_action(const ServingAction & action) const;
    [[nodiscard]] Result<InvocationInput> invocation(const std::string & group, const std::string & operation, const StructuredValue & identity);
    [[nodiscard]] Result<std::optional<TimeWindow>> input(const std::string & group, const StructuredValue & identity, bool in_flow);
    [[nodiscard]] Result<TimeWindow> notification(const StructuredValue & identity);
    [[nodiscard]] Result<std::array<TimeWindow, 2>> transfer(std::span<const InputPosition> posts);
    [[nodiscard]] Result<StructuredValue> finish() const;
    [[nodiscard]] Result<ExecutionInputsWriter> stream(std::filesystem::path destination, StorageBudget & budget,
        std::stop_token stop) const;
    const StructuredValue & ingress() const & { return ingress_; }
    const StructuredValue & ingress() const && = delete;
    void observe_with(ControlObserver * observer) { observer_ = observer; }

private:
    struct Actor {
        StructuredValue::Array steps;
        std::size_t next = 0;
    };

    template<class T>
    struct Condition {
        T value;
        bool consumed = false;
    };

    [[nodiscard]] Result<const StructuredValue *> take(const std::string & group, const std::string & operation, const StructuredValue & identity);

    StructuredValue::Array context_values_;
    StructuredValue::Array layouts_;
    StructuredValue ingress_;
    std::map<std::string, Actor, std::less<>> actors_;
    ControlObserver * observer_ = nullptr;
    std::map<StructuredValue, Condition<TimeWindow>> notifications_;
    std::map<std::vector<InputPosition>, Condition<std::array<TimeWindow, 2>>> transfers_;
    std::size_t graph_count_ = 0;
    std::size_t input_count_ = 0;
    bool has_cpu_steps_ = false;
    bool has_port_actions_ = false;
};

enum class InputBasis { measured, modeled, nominal };

class ExecutionInputsWriter {
public:
    [[nodiscard]] static Result<ExecutionInputsWriter> open(std::filesystem::path path, StorageBudget & budget, InputBasis basis,
        std::span<const std::string> actors, std::span<const StructuredValue> context_values = {},
        std::span<const StructuredValue> layouts = {}, std::stop_token stop = {},
        std::optional<std::span<const std::string_view>> ingress_instances = {});
    [[nodiscard]] Result<void> ingress(std::string_view instance, const StructuredValue & record);
    [[nodiscard]] Result<void> step(std::string_view actor, const StructuredValue & record);
    [[nodiscard]] Result<void> notification(const StructuredValue & record);
    [[nodiscard]] Result<void> transfer(const StructuredValue & record);
    [[nodiscard]] Result<void> prepare(bool complete = true);
    [[nodiscard]] Result<OutputReceipt> finish(bool transactional = false);
    void commit() noexcept { output_.commit(); }

private:
    friend class ExecutionInputs;
    explicit ExecutionInputsWriter(Publication output) : output_(std::move(output)) {}
    [[nodiscard]] Result<void> append(const StructuredValue & record);
    Publication output_;
    std::optional<bool> complete_;
    std::size_t stream_bytes_ = 0;
    std::optional<Diagnostic> failure_;
};

} // namespace prologue
