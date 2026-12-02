#include "core/serving/resources/slot_pool.hpp"

#include <limits>
#include <numeric>

#include "core/contracts/serving.hpp"

namespace prologue {

SlotPool::SlotPool(std::size_t capacity) : free_(capacity), entries_(capacity) {
    std::iota(free_.begin(), free_.end(), 0uz);
}

Result<SlotPool> SlotPool::declare(std::size_t capacity) {
    if (capacity > static_cast<std::size_t>(max_dense_pool_units))
        return std::unexpected(Diagnostic{ErrorCode::limit, "/capacity", "state slot capacity exceeds dense pool limit"});
    if (capacity == 0)
        return invalid_value("state slot capacity is out of bounds", "/capacity");
    return SlotPool(capacity);
}

std::size_t SlotPool::available() const { return free_.size(); }

Result<SlotLease> SlotPool::allocate() {
    if (free_.empty()) return std::unexpected(Diagnostic{ErrorCode::limit, "/capacity", "state slot pool is exhausted"});
    const auto slot = free_.front();
    free_.pop_front();
    auto & entry = entries_[slot];
    entry.state = Reserved{};
    return SlotLease{slot, entry.generation, entries_.data()};
}

Result<SlotLease> SlotPool::current(std::size_t slot) const {
    if (slot >= entries_.size())
        return std::unexpected(Diagnostic{ErrorCode::invalid_reference, "/slot", "slot index is outside the pool"});
    if (std::holds_alternative<Free>(entries_[slot].state))
        return std::unexpected(Diagnostic{ErrorCode::conflict, "/slot", "slot is free"});
    return SlotLease{slot, entries_[slot].generation, entries_.data()};
}

Result<SlotPool::Entry *> SlotPool::live(SlotLease lease) {
    if (lease.slot >= entries_.size())
        return std::unexpected(Diagnostic{ErrorCode::invalid_reference, "/slot", "slot index is outside the pool"});
    if (lease.pool != entries_.data())
        return std::unexpected(Diagnostic{ErrorCode::unauthorized_rebinding, "/slot", "lease belongs to another slot pool"});
    auto & entry = entries_[lease.slot];
    if (lease.generation != entry.generation)
        return std::unexpected(Diagnostic{ErrorCode::stale_generation, "/slot", "slot generation changed"});
    if (std::holds_alternative<Free>(entry.state))
        return std::unexpected(Diagnostic{ErrorCode::conflict, "/slot", "slot is free"});
    return &entry;
}

Result<void> SlotPool::bind(std::size_t request, SlotLease lease) {
    auto entry = live(lease);
    if (!entry) return std::unexpected(std::move(entry.error()));
    if (const auto * bound = std::get_if<Bound>(&(*entry)->state)) {
        if (bound->request == request) return {};
        return std::unexpected(Diagnostic{ErrorCode::conflict, "/slot", "slot already belongs to another request"});
    }
    if (!bindings_.emplace(request, lease.slot).second)
        return std::unexpected(Diagnostic{ErrorCode::conflict, "/request", "request already has a slot"});
    (*entry)->state = Bound{request};
    return {};
}

Result<void> SlotPool::release(SlotLease lease, std::optional<std::size_t> request) {
    auto entry = live(lease);
    if (!entry) return std::unexpected(std::move(entry.error()));
    const auto * bound = std::get_if<Bound>(&(*entry)->state);
    if (request && (!bound || *request != bound->request))
        return std::unexpected(Diagnostic{ErrorCode::unauthorized_rebinding, "/request", "slot belongs to another request"});
    if ((*entry)->generation == std::numeric_limits<std::uint64_t>::max())
        return std::unexpected(Diagnostic{ErrorCode::overflow, "/slot", "slot generation exhausted"});
    free_.push_back(lease.slot);
    if (bound) bindings_.erase(bound->request);
    (*entry)->state = Free{};
    ++(*entry)->generation;
    return {};
}

Result<SlotLease> SlotPool::slot(std::size_t request) const {
    const auto it = bindings_.find(request);
    if (it == bindings_.end())
        return std::unexpected(Diagnostic{ErrorCode::invalid_reference, "/request", "request has no state slot binding"});
    return SlotLease{it->second, entries_[it->second].generation, entries_.data()};
}

} // namespace prologue
