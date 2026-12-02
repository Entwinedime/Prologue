#pragma once

#include <cstddef>
#include <cstdint>
#include <map>
#include <set>
#include <span>
#include <utility>
#include <vector>

#include "core/contracts/diagnostic.hpp"

namespace prologue {

struct PrefixSplit {
    std::size_t prefix_tokens = 0;
    std::size_t suffix_tokens = 0;
    std::size_t node = 0;
};

struct PrefixMatch {
    std::size_t node = 0;
    std::size_t matched_tokens = 0;
    PrefixSplit split;
    std::vector<std::size_t> pages;
};

struct PrefixInsertion {
    std::size_t node;
    std::size_t existing_tokens;
    PrefixSplit split;
};

// The owning pool validates and commits physical page transitions around each radix edit.
class PrefixIndex {
public:
    [[nodiscard]] Result<std::vector<std::size_t>> binding(std::size_t node) const;
    std::int64_t evictable_tokens() const;
    std::int64_t protected_tokens() const;

private:
    friend class KvPool;
    using PageKey = std::vector<std::int64_t>;
    struct ByPage {
        using is_transparent = void;
        bool operator()(std::span<const std::int64_t> a, std::span<const std::int64_t> b) const;
    };
    using Leaves = std::set<std::pair<std::size_t, std::size_t>>;
    struct Node {
        std::size_t parent = 0;
        std::vector<std::int64_t> tokens;
        std::vector<std::size_t> pages;
        std::map<PageKey, std::size_t, ByPage> children;
        std::int64_t refs = 0;
        std::int64_t direct_refs = 0;
        std::size_t recency = 0;
    };
    struct Location {
        std::size_t node = 0;
        std::size_t matched = 0;
        std::size_t split_at = 0;
    };

    struct EvictionPlan {
        std::vector<std::size_t> nodes;
        Leaves exposed_leaves;
    };

    explicit PrefixIndex(std::size_t page_size);
    std::int64_t borrow_refs(std::size_t node) const { return nodes_.at(node).refs; }
    Location locate(std::span<const std::int64_t> tokens) const;
    [[nodiscard]] Result<PrefixMatch> edit(Location location, std::span<const std::int64_t> suffix,
                                           std::span<const std::size_t> pages);
    [[nodiscard]] Result<std::int64_t> lock(std::size_t node, bool acquire);
    EvictionPlan eviction_plan(std::int64_t tokens) const;
    void evict(EvictionPlan plan);
    std::span<const std::int64_t> first_page(std::span<const std::int64_t> tokens) const;

    std::size_t page_size_;
    std::size_t next_node_ = 1;
    std::size_t clock_ = 0;
    std::map<std::size_t, Node> nodes_;
    Leaves leaves_;
    std::int64_t evictable_tokens_ = 0;
    std::int64_t protected_tokens_ = 0;
};

} // namespace prologue
