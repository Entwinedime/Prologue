#pragma once

#include <cstddef>
#include <cstdint>
#include <deque>
#include <optional>
#include <ranges>
#include <set>
#include <span>
#include <variant>
#include <vector>

#include "core/contracts/serving.hpp"
#include "core/serving/resources/prefix_index.hpp"
#include "core/serving/resources/slot_pool.hpp"

namespace prologue {

enum class PageReuse { Prepend, DeferredSorted };
enum class PageState : std::uint8_t { FreeOrdered, FreeDeferred, Owned, Cached };

struct PageBinding {
    std::size_t page;
    std::uint64_t generation;
    bool operator==(const PageBinding &) const = default;
};

class KvPool;

struct OwnedPage {
    PageBinding binding;
    std::size_t request;
    const KvPool * pool = nullptr;
};

struct EvictionGrant {
    PageBinding binding;
    std::size_t prefix;
    const KvPool * pool = nullptr;
};

using PageReturn = std::variant<OwnedPage, EvictionGrant>;
using CachePage = std::variant<OwnedPage, PageBinding>;

struct PageSnapshot {
    PageState state;
    std::uint64_t generation;
    std::optional<std::size_t> owner;
    std::optional<std::size_t> prefix;
    std::int64_t borrow_refs;
    bool eviction_granted;

    bool operator==(const PageSnapshot &) const = default;
};

struct KvResidence {
    std::optional<SlotLease> slot;
    std::int64_t allocated_tokens = 0;
    std::vector<PageBinding> pages;

    bool operator==(const KvResidence &) const = default;
};

struct PrefixBinding {
    std::size_t node;
    std::int64_t tokens;
};

struct KvDemand {
    std::size_t request;
    std::int64_t tokens;
    std::optional<PrefixBinding> prefix{};
};

struct KvCapacity {
    std::size_t slots;
    std::size_t pages;
};

// Offsets are tokens within one physical page.
struct KvPageRange {
    std::size_t page;
    std::int64_t begin;
    std::int64_t end;
    std::uint64_t generation;
};

struct KvReservation {
    std::size_t request;
    std::size_t slot;
    std::int64_t context_tokens;
    std::int64_t new_tokens;
    std::vector<std::size_t> new_pages;
    std::vector<std::int64_t> indices;
};

struct PageOrdering {
    std::int64_t ready_pages;
    std::int64_t released_pages;
};

struct KvAllocation {
    std::vector<KvReservation> members;
    std::int64_t allocated_pages = 0;
    std::optional<PageOrdering> ordering;
};

class KvPool {
    struct CloneTag {
        explicit CloneTag() = default;
    };

public:
    KvPool(std::size_t request_count, const ServingSettings & settings);
    KvPool(CloneTag, const KvPool & source) : KvPool(source) {}
    KvPool & operator=(const KvPool &) = delete;

    [[nodiscard]] Result<const KvResidence *> residence(std::size_t request) const &;
    Result<const KvResidence *> residence(std::size_t) const && = delete;
    const std::deque<std::size_t> & free_slots() const & { return free_slots_; }
    const std::deque<std::size_t> & free_slots() const && = delete;
    auto ordered_pages() const & { return std::views::reverse(ordered_); }
    auto ordered_pages() const && = delete;
    const std::vector<std::size_t> & deferred_pages() const & { return deferred_; }
    const std::vector<std::size_t> & deferred_pages() const && = delete;
    std::size_t free_pages() const { return ordered_.size() + deferred_.size(); }
    KvCapacity capacity() const { return capacity_; }
    const PrefixIndex & prefixes() const & { return prefixes_; }
    const PrefixIndex & prefixes() const && = delete;

    [[nodiscard]] Result<PageSnapshot> page(std::size_t page) const;
    [[nodiscard]] Result<PageReturn> return_handle(std::size_t page) const;
    [[nodiscard]] Result<KvAllocation> allocate(std::span<const KvDemand> demands);
    [[nodiscard]] Result<std::vector<KvPageRange>> ranges(std::size_t request, std::int64_t begin, std::int64_t end) const;
    [[nodiscard]] Result<std::vector<std::int64_t>> indices(std::size_t request, std::int64_t begin, std::int64_t end) const;
    [[nodiscard]] Result<void> declare_resources(std::size_t slots, PageReuse reuse);
    [[nodiscard]] Result<void> bind_prefix(std::size_t request, PrefixBinding prefix);
    [[nodiscard]] Result<PrefixMatch> match_prefix(std::span<const std::int64_t> tokens);
    [[nodiscard]] Result<PrefixInsertion> cache_prefix(std::span<const std::int64_t> tokens,
        std::span<const CachePage> pages, const std::set<std::size_t> & delivered);
    [[nodiscard]] Result<std::int64_t> lock_prefix(std::size_t node, bool acquire);
    [[nodiscard]] Result<std::vector<std::vector<EvictionGrant>>> evict_prefix(std::int64_t tokens);
    [[nodiscard]] Result<SlotLease> release(std::size_t request);
    [[nodiscard]] Result<void> return_pages(std::span<const PageReturn> pages);
    void flush();

private:
    friend class ResourceService;
    KvPool(const KvPool &) = default;
    KvPool & operator=(KvPool &&) = default;
    struct AllocationPlan {
        KvAllocation allocation;
        std::vector<std::optional<std::vector<PageBinding>>> prefixes;
    };
    [[nodiscard]] Result<AllocationPlan> prepare_allocation(std::span<const KvDemand> demands) const;
    KvAllocation commit_allocation(AllocationPlan plan);
    [[nodiscard]] Result<void> validate_declaration(std::size_t slots) const;
    void commit_declaration(std::size_t slots, PageReuse reuse);

    struct PageData {
        std::uint64_t generation = 0;
        std::size_t owner_or_prefix = 0;
        std::int64_t borrow_refs = 0;
        bool eviction_granted = false;
    };

    std::int64_t pages_for(std::int64_t tokens) const;
    PageState state(std::size_t page) const;
    void set_state(std::size_t page, PageState value);
    [[nodiscard]] Result<void> validate_owned(const OwnedPage & lease) const;
    [[nodiscard]] Result<void> validate_binding(PageBinding binding, std::size_t request) const;
    [[nodiscard]] Result<std::vector<PageBinding>> prefix_pages(const KvResidence & resident, std::size_t request, PrefixBinding prefix) const;
    [[nodiscard]] Result<std::vector<std::size_t>> plan_return(std::span<const PageReturn> pages) const;
    void commit_return(std::span<const std::size_t> pages);
    void sync_split(PrefixSplit split);

    std::size_t request_capacity_;
    std::int64_t page_size_;
    KvCapacity capacity_;
    std::vector<KvResidence> residences_;
    std::deque<std::size_t> free_slots_;
    std::vector<std::uint64_t> slot_generations_;
    std::vector<std::uint8_t> bitmap_;
    std::vector<PageData> pages_;
    // Reverse physical order makes both prepend and allocation suffix operations.
    std::vector<std::size_t> ordered_;
    std::vector<std::size_t> deferred_;
    std::optional<PageReuse> reuse_;
    PrefixIndex prefixes_;
};

} // namespace prologue
