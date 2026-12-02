#pragma once

#include <map>
#include <optional>
#include <span>
#include <string>
#include <string_view>
#include <tuple>
#include <variant>
#include <vector>

#include "core/serving/execution/timeline.hpp"

namespace prologue {

[[nodiscard]] Result<std::int64_t> communication_dtype_bytes(std::string_view dtype);

struct CommunicationPosition {
    std::string_view world;
    std::uint64_t epoch = 0;
    std::optional<std::uint64_t> sequence{};
};

class CommunicationLinks {
public:
    [[nodiscard]] Result<std::optional<ExecutionInput>> preceding_service(const CoarseGraph & graph, const Timeline & timeline,
                                                                        CommunicationPosition position = {}) const;
    [[nodiscard]] Result<void> insert(const CoarseGraph & graph, std::span<const std::size_t> events,
                                      std::span<const ServiceDuration> durations, Timeline & timeline,
                                      CommunicationPosition position = {});
    [[nodiscard]] Result<void> completed(const EventCompletion & event, Timeline & timeline);
    bool empty() const { return pending_.empty(); }
    StructuredValue payload_coverage() const;

private:
    using Lane = std::tuple<std::string, std::uint64_t, std::string, std::int64_t>;
    using Position = std::tuple<std::string, std::uint64_t, std::string, std::uint64_t>;
    using Key = std::tuple<std::string, std::uint64_t, std::string, std::uint64_t, std::string>;
    using Payload = std::map<std::tuple<Direction, std::string, bool>, TensorLayout>;

    struct Channel {
        std::uint64_t next = 0;
        std::variant<std::monostate, LeaseId, CompletedFrontier> tail;
    };
    struct Collective {
        std::size_t ready;
        std::size_t finish;
        std::int64_t service_ns;
    };
    struct Endpoint {
        LeaseId ready;
        std::size_t completion;
        std::vector<std::int64_t> required;
        std::optional<Collective> collective;
        std::optional<PeerRows> rows;
        bool connected = false;
    };
    struct Exchange {
        std::vector<std::int64_t> members;
        Payload payload;
        bool collective;
        std::map<std::int64_t, Endpoint> endpoints;
    };

    std::map<Lane, Channel> channels_;
    std::map<std::size_t, Lane> active_tails_;
    std::map<Position, std::string> operations_;
    std::map<Key, Exchange> pending_;
    std::size_t payload_endpoints_ = 0;
    std::size_t unknown_endpoints_ = 0;
    std::size_t shape_fields_ = 0;
    std::size_t dtype_fields_ = 0;
};

} // namespace prologue
