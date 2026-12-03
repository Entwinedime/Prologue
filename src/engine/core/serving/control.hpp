#pragma once

#include <cstddef>
#include <cstdint>
#include <map>
#include <optional>
#include <span>
#include <string>
#include <vector>

#include "core/contracts/serving.hpp"
#include "core/graph/types.hpp"
#include "core/serving/service_times.hpp"

namespace prologue {

// Control owns request progress and coordinates shared resources; the serving loop delivers execution feedback.
class ServingControl {
public:
    virtual ~ServingControl() = default;

    virtual std::expected<std::optional<ServingAction>, ServingGap> plan(std::int64_t now_ns) = 0;

    // Reads expose a result at operation return, then resume their caller at its declared continuation.
    virtual void finish(const ServingAction & action, std::size_t returned_event, std::size_t caller_returned_event, std::int64_t completed_ns,
                        const std::map<std::string, StorageBinding> & values) = 0;

    // An observed device boundary can wake polling even when no CPU action returns.
    virtual bool notify(std::size_t event) = 0;
    virtual void append_retained_events(std::vector<std::size_t> & events) const = 0;

    virtual std::optional<std::int64_t> next_wakeup_ns(std::int64_t now_ns) const = 0;
    virtual bool done() const = 0;

    // Results read the owner's state without keeping another request or page ledger.
    virtual std::size_t free_pages() const = 0;
    virtual std::size_t request_count() const = 0;
    virtual const Request & request(std::size_t identity) const = 0;
};

} // namespace prologue
