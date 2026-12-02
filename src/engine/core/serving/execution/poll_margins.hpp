#pragma once

#include <array>
#include <cstdint>
#include <map>
#include <optional>
#include <span>
#include <set>
#include <string>
#include <string_view>

#include "core/contracts/json.hpp"

namespace prologue {

enum class PollGate : std::uint8_t { input, completed, pd_ready };
enum class PollMode : std::uint8_t { all, any };

struct PollPosition {
    std::int64_t ns;
    std::uint64_t microstep;
    auto operator<=>(const PollPosition &) const = default;
};

struct PollCandidate {
    std::string_view readiness_id;
    std::optional<std::int64_t> ready_lower_bound;
    std::optional<PollPosition> committed;
    bool protocol_next = false;
};

struct MarginWitness {
    std::int64_t poll_action_id;
    std::string readiness_id;
    PollGate gate;
    std::int64_t poll_ns;
    std::int64_t ready_ns;
    std::int64_t margin_ns;
    std::int64_t pending_count;
    bool operator==(const MarginWitness &) const = default;

    StructuredValue document() const;
};

struct GateMargins {
    std::optional<MarginWitness> ready_min_nonnegative{};
    std::optional<MarginWitness> miss_max_negative{};
    std::int64_t poll_count = 0;
    std::int64_t exact_ties = 0;
    std::size_t terminal_pending_count = 0;
    bool operator==(const GateMargins &) const = default;
};

class PollMargins {
public:
    [[nodiscard]] Result<bool> poll(PollGate gate, PollMode mode, std::int64_t action_id, PollPosition at,
                                     std::span<const PollCandidate> candidates, std::int64_t additional_unready = 0);
    [[nodiscard]] Result<void> commit(PollGate gate, std::string_view readiness_id, PollPosition at);
    void watch(std::size_t event, PollGate gate, std::string_view readiness_id);
    [[nodiscard]] Result<void> complete(std::size_t event, PollPosition at);
    std::array<GateMargins, 3> snapshot() const;
    StructuredValue document() const;
    void clear();

private:
    struct Pending {
        PollPosition at;
        std::int64_t action_id;
        std::int64_t pending_count;
    };
    std::array<GateMargins, 3> margins_{};
    std::array<std::map<std::string, Pending, std::less<>>, 3> pending_;
    std::map<std::size_t, std::set<std::pair<PollGate, std::string>>> watched_;
};

} // namespace prologue
