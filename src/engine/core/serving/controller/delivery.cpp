#include "core/contracts/serving.hpp"
#include "core/serving/controller/delivery.hpp"

#include <utility>

namespace prologue {

RequestDelivery::RequestDelivery(std::span<const Request> requests, std::optional<std::vector<IngressRound>> ingress) : observed_(ingress.has_value()) {
    if (ingress) rounds_ = std::move(*ingress);
    else {
        for (std::size_t index = 0; index < requests.size(); ++index) rounds_.push_back({ requests[index].arrival_ns, { index } });
    }
}

std::optional<std::int64_t> RequestDelivery::next_ns() const {
    return next_ == rounds_.size() ? std::nullopt : std::optional{ rounds_[next_].time_ns };
}

bool RequestDelivery::ready(std::int64_t now_ns) const {
    const auto next = next_ns();
    return next && *next <= now_ns;
}

std::vector<std::size_t> RequestDelivery::take(std::int64_t now_ns) {
    std::vector<std::size_t> result;
    while (ready(now_ns)) {
        const auto & requests = rounds_[next_++].requests;
        result.insert(result.end(), requests.begin(), requests.end());
        delivered_.insert(requests.begin(), requests.end());

        // Declared arrivals accumulate while busy; an observed poll retains its actual receive cohort.
        if (observed_) break;
    }
    return result;
}

const std::set<std::size_t> & RequestDelivery::delivered() const { return delivered_; }

} // namespace prologue
