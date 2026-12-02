#pragma once

#include <cstddef>
#include <cstdint>
#include <optional>
#include <set>
#include <span>
#include <vector>


#include "core/contracts/serving.hpp"

namespace prologue {

// Input availability and receive cohorts are independent of the batches chosen by native control.
class RequestDelivery {
public:
    [[nodiscard]] static Result<RequestDelivery> read(std::span<const Request> requests, const StructuredValue * ingress);
    std::optional<std::int64_t> next_ns() const;
    bool ready(std::int64_t now_ns) const;
    std::vector<std::size_t> take(std::int64_t now_ns);
    const std::set<std::size_t> & delivered() const;

    struct Round {
        std::int64_t time_ns;
        std::vector<std::size_t> requests;
    };

    std::size_t next_round() const { return next_; }
    std::span<const Round> rounds() const & { return rounds_; }
    std::span<const Round> rounds() const && = delete;

private:
    explicit RequestDelivery(bool observed) : observed_(observed) {}
    std::vector<Round> rounds_;
    std::size_t next_ = 0;
    std::set<std::size_t> delivered_;
    bool observed_;
};

} // namespace prologue
