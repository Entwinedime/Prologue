#pragma once

#include <cstddef>
#include <cstdint>
#include <filesystem>
#include <fstream>
#include <map>
#include <optional>
#include <span>
#include <string>
#include <string_view>

#include <nlohmann/json_fwd.hpp>

#include "core/serving/observer.hpp"

namespace prologue {

class ExecutionTrace final : public ExecutionObserver, public ControlObserver {
public:
    explicit ExecutionTrace(const std::filesystem::path & path);
    void inserted(const CoarseGraph & graph, std::span<const std::size_t> events) override;
    void rejected_layout(const CoarseGraph & graph, std::string_view group, std::size_t step) override;
    void connected(std::size_t source, std::size_t target, Relation relation, std::int64_t delay_ns, std::optional<std::size_t> activation) override;
    void completed(std::size_t event, std::int64_t time_ns) override;
    void initialized(const CanonicalJson & instances, const CanonicalJson & requests, std::int64_t clock_epoch_ns) override;
    void condition_used(std::string_view group, std::size_t step, std::string_view operation, const CanonicalJson & source) override;
    void input_read(const CanonicalJson & identity, std::span<const std::size_t> requests, bool in_flow, std::int64_t time_ns,
                    std::optional<std::int64_t> poll_deadline_ns) override;
    void observed_values(std::string_view group, std::size_t boundary, const CanonicalJson & values, std::int64_t time_ns) override;
    void native_protocol(std::string_view group, const CanonicalJson & record, std::int64_t time_ns) override;
    void queried(std::string_view group, std::size_t boundary, const CanonicalJson & result, const CanonicalJson & clocks, std::int64_t time_ns) override;
    void notification_declared(const CanonicalJson & identity, std::size_t event) override;
    void finish();

private:
    std::size_t context_value(const nlohmann::json & value);

    std::ofstream stream_;
    struct ContextOrder {
        bool operator()(const nlohmann::json & left, const nlohmann::json & right) const;
    };
    std::map<nlohmann::json, std::size_t, ContextOrder> context_indices_;
};

} // namespace prologue
