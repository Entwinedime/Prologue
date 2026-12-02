#pragma once

#include <cstddef>
#include <cstdint>
#include <deque>
#include <map>
#include <optional>
#include <variant>
#include <vector>

#include "core/contracts/diagnostic.hpp"

namespace prologue {

struct SlotLease {
    std::size_t slot;
    std::uint64_t generation;
    const void * pool;

    bool operator==(const SlotLease &) const = default;
};

class SlotPool {
public:
    [[nodiscard]] static Result<SlotPool> declare(std::size_t capacity);
    SlotPool(SlotPool &&) = default;
    SlotPool & operator=(SlotPool &&) = delete;
    std::size_t available() const;
    std::size_t capacity() const { return entries_.size(); }
    [[nodiscard]] Result<SlotLease> allocate();
    [[nodiscard]] Result<SlotLease> current(std::size_t slot) const;
    [[nodiscard]] Result<void> bind(std::size_t request, SlotLease lease);
    [[nodiscard]] Result<void> release(SlotLease lease, std::optional<std::size_t> request = {});
    [[nodiscard]] Result<SlotLease> slot(std::size_t request) const;

private:
    friend class ResourceService;
    SlotPool(const SlotPool &) = default;
    struct Free {};
    struct Reserved {};
    struct Bound { std::size_t request; };
    struct Entry {
        std::uint64_t generation = 0;
        std::variant<Free, Reserved, Bound> state;
    };

    explicit SlotPool(std::size_t capacity);
    [[nodiscard]] Result<Entry *> live(SlotLease lease);

    std::deque<std::size_t> free_;
    std::vector<Entry> entries_;
    std::map<std::size_t, std::size_t> bindings_;
};

} // namespace prologue
