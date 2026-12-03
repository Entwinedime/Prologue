#pragma once

#include <compare>
#include <cstddef>
#include <cstdint>
#include <map>
#include <memory>
#include <optional>
#include <set>
#include <stdexcept>
#include <string>
#include <string_view>
#include <vector>

#include "core/contracts/expression.hpp"

namespace prologue {

template <class... Fs> struct Overloaded : Fs... {
    using Fs::operator()...;
};

using PartitionValue = std::variant<std::string, std::int64_t, double, bool>;

// Native policy reserves zero for unset timestamps; all virtual clock APIs share this origin.
inline constexpr std::int64_t control_clock_epoch_ns = 1'000'000'000;

struct CanonicalJson {
    std::string raw;
    auto operator<=>(const CanonicalJson &) const = default;
    bool empty() const noexcept { return raw.empty(); }
};

struct ActionOutput {
    std::size_t request;
    std::int64_t generated_tokens;
    bool finished;
    bool emits_output;
};

struct TransferRoute {
    std::string channel;
    std::vector<std::int64_t> members;
};

struct InvocationBindings {
    std::optional<std::vector<std::string>> transport_order{};
    bool empty() const noexcept { return !transport_order.has_value(); }
};

struct Request {
    std::string id;
    std::int64_t arrival_ns;
    std::int64_t prompt_tokens;
    std::int64_t output_tokens;
    std::optional<std::string> prefix_id{};
};

struct ServingSettings {
    ServingSettings(std::int64_t requests, std::int64_t tokens, std::int64_t page, std::int64_t prefill)
        : max_running_requests(requests),
          max_total_tokens(tokens),
          page_size(page),
          max_prefill_tokens(prefill) {
        if (requests <= 0 || page <= 0 || tokens < page || prefill <= 0)
            throw std::invalid_argument("serving needs positive request/prefill capacity and at least one KV page");
    }

    std::int64_t max_running_requests;
    std::int64_t max_total_tokens;
    std::int64_t page_size;
    std::int64_t max_prefill_tokens;
};

// Group-local sequences remain unique when independent controllers share one executor.
struct TaskIdentity {
    std::string group;
    std::size_t sequence;

    auto operator<=>(const TaskIdentity &) const = default;
};

struct StorageBinding {
    std::string identity;
    std::int64_t version;
};

struct PeerRows {
    std::vector<std::int64_t> send;
    std::vector<std::int64_t> receive;
    auto operator<=>(const PeerRows &) const = default;
};

struct ScopeWork;

struct ActionRuntimeInputs {
    std::shared_ptr<const ScopeWork> scope;
    std::optional<std::size_t> batch;
    std::set<std::size_t> live_batches;
    std::set<std::string> live_values;
    std::set<std::string> live_signals;
    std::map<std::string, StorageBinding> values;
    std::map<std::string, StorageBinding> allocations;
    std::map<std::string, std::string> pools;
    std::map<std::string, std::string> signals;
    InvocationBindings bindings;
    std::optional<TransferRoute> transfer;
    std::map<std::string, PeerRows> expert_traffic;
    CanonicalJson identity{};
};

// One native decision names a template action; it does not prescribe a framework-specific step machine.
struct ServingAction {
    TaskIdentity task;
    std::string name;
    CanonicalJson condition;
    CanonicalJson invocation_condition{};
    Parameters parameters;
    ActionRuntimeInputs work;

    // emits_output separates a publication from the later native request-state update.
    std::vector<ActionOutput> outputs;
};

} // namespace prologue
