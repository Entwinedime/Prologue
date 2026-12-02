#include "core/serving/controller/delivery.hpp"

#include <map>
#include <string>
#include <utility>

namespace prologue {

Result<RequestDelivery> RequestDelivery::read(std::span<const Request> requests, const StructuredValue * ingress) {
    RequestDelivery result(ingress != nullptr);
    if (!ingress) {
        for (std::size_t index = 0; index < requests.size(); ++index)
            result.rounds_.push_back({requests[index].arrival_ns, {index}});
        return result;
    }
    std::map<std::string, std::size_t> identities;
    for (std::size_t index = 0; index < requests.size(); ++index) identities.emplace(requests[index].id, index);
    std::set<std::size_t> received;
    const auto records = JsonCursor(*ingress, "/ingress").as<StructuredValue::Array>();
    if (!records) return std::unexpected(records.error());
    for (const auto & record : **records) {
        const JsonCursor row(record, "/ingress");
        const auto time_ns = row.read<std::int64_t>("time_ns");
        if (!time_ns) return std::unexpected(time_ns.error());
        if (*time_ns < 0 || (!result.rounds_.empty() && *time_ns < result.rounds_.back().time_ns))
            return invalid_value("ingress rounds require nonnegative, nondecreasing nanoseconds", "/ingress/time_ns");
        const auto names = row.read<std::vector<std::string>>("requests");
        if (!names) return std::unexpected(names.error());
        Round round{*time_ns, {}};
        for (const auto & name : *names) {
            const auto found = identities.find(name);
            if (found == identities.end()) return invalid_value("ingress contains an unknown request: " + name, "/ingress/requests");
            const auto index = found->second;
            if (!received.insert(index).second) return invalid_value("ingress repeats request: " + name, "/ingress/requests");
            if (*time_ns < requests[index].arrival_ns)
                return invalid_value("ingress precedes declared arrival: " + name, "/ingress/time_ns");
            round.requests.push_back(index);
        }
        if (round.requests.empty()) return invalid_value("ingress round must contain requests", "/ingress/requests");
        result.rounds_.push_back(std::move(round));
    }
    if (received.size() != requests.size()) return invalid_value("ingress must deliver every workload request exactly once", "/ingress");
    return result;
}

std::optional<std::int64_t> RequestDelivery::next_ns() const {
    return next_ == rounds_.size() ? std::nullopt : std::optional{rounds_[next_].time_ns};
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
