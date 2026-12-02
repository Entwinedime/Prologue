#include "core/serving/resources/prefix_index.hpp"

#include <algorithm>
#include <limits>
#include <ranges>

namespace prologue {

PrefixIndex::PrefixIndex(std::size_t page_size) : page_size_(page_size) { nodes_.try_emplace(0); }

bool PrefixIndex::ByPage::operator()(std::span<const std::int64_t> a, std::span<const std::int64_t> b) const {
    return std::ranges::lexicographical_compare(a, b);
}

std::span<const std::int64_t> PrefixIndex::first_page(std::span<const std::int64_t> tokens) const {
    return tokens.first(page_size_);
}

PrefixIndex::Location PrefixIndex::locate(std::span<const std::int64_t> tokens) const {
    Location result;
    while (!tokens.empty()) {
        const auto & children = nodes_.find(result.node)->second.children;
        const auto found = children.find(first_page(tokens));
        if (found == children.end()) break;
        result.node = found->second;
        const auto & child = nodes_.find(result.node)->second;
        const auto end = std::ranges::mismatch(tokens, child.tokens).in1;
        const auto matched = static_cast<std::size_t>(end - tokens.begin()) / page_size_ * page_size_;
        result.matched += matched;
        if (matched < child.tokens.size()) {
            result.split_at = matched;
            break;
        }
        tokens = tokens.subspan(matched);
    }
    return result;
}

Result<PrefixMatch> PrefixIndex::edit(Location location, std::span<const std::int64_t> suffix,
                                     std::span<const std::size_t> pages) {
    const auto added = static_cast<std::size_t>(location.split_at != 0) + static_cast<std::size_t>(!suffix.empty());
    if (added > static_cast<std::size_t>(std::numeric_limits<std::int64_t>::max()) - next_node_ ||
        clock_ == std::numeric_limits<std::size_t>::max())
        return std::unexpected(Diagnostic{ErrorCode::overflow, "/prefix", "prefix identity or clock exhausted"});

    std::map<std::size_t, Node> staged;
    std::map<PageKey, std::size_t, ByPage> child_link;
    Leaves staged_leaves;
    auto & previous = nodes_.find(location.node)->second;
    auto node = location.node;
    auto next = next_node_;
    const auto time = clock_ + 1;
    PrefixSplit split;
    std::size_t * parent_link = nullptr;
    if (location.split_at != 0) {
        const auto count = location.split_at;
        const auto page_count = count / page_size_;
        node = next++;
        auto & prefix = staged[node];
        prefix.parent = previous.parent;
        prefix.tokens.assign(previous.tokens.begin(), previous.tokens.begin() + static_cast<std::ptrdiff_t>(count));
        prefix.pages.assign(previous.pages.begin(), previous.pages.begin() + static_cast<std::ptrdiff_t>(page_count));
        prefix.refs = previous.refs;
        prefix.recency = time;
        const auto key = first_page(std::span(previous.tokens).subspan(count));
        prefix.children.emplace(PageKey(key.begin(), key.end()), location.node);
        parent_link = &nodes_.find(previous.parent)->second.children.find(first_page(previous.tokens))->second;
        split = {count, previous.tokens.size() - count, node};
    }
    const auto parent = node;
    if (!suffix.empty()) {
        node = next++;
        auto & leaf = staged[node];
        leaf.parent = parent;
        leaf.tokens.assign(suffix.begin(), suffix.end());
        leaf.pages.assign(pages.begin(), pages.end());
        leaf.recency = time;
        const auto key = first_page(suffix);
        child_link.emplace(PageKey(key.begin(), key.end()), node);
        staged_leaves.emplace(time, node);
    }

    const auto previous_leaf = location.node != 0 && previous.refs == 0 && previous.children.empty();
    if (previous_leaf && (parent_link || suffix.empty())) staged_leaves.emplace(time, location.node);

    if (previous_leaf) leaves_.erase({previous.recency, location.node});
    if (parent_link) {
        *parent_link = split.node;
        previous.parent = split.node;
        previous.tokens.erase(previous.tokens.begin(), previous.tokens.begin() + static_cast<std::ptrdiff_t>(split.prefix_tokens));
        previous.pages.erase(previous.pages.begin(), previous.pages.begin() + static_cast<std::ptrdiff_t>(split.prefix_tokens / page_size_));
    }
    nodes_.merge(staged);
    nodes_.find(parent)->second.children.merge(child_link);
    leaves_.merge(staged_leaves);
    for (auto identity = location.node; identity != 0;) {
        auto & entry = nodes_.find(identity)->second;
        entry.recency = time;
        identity = entry.parent;
    }
    clock_ = time;
    next_node_ = next;
    evictable_tokens_ += static_cast<std::int64_t>(suffix.size());
    return PrefixMatch{node, location.matched, split, {}};
}

Result<std::vector<std::size_t>> PrefixIndex::binding(std::size_t identity) const {
    auto found = nodes_.find(identity);
    if (found == nodes_.end()) return std::unexpected(Diagnostic{ErrorCode::invalid_reference, "/node", "prefix is no longer live"});
    std::vector<const Node *> path;
    std::size_t count = 0;
    while (found->first != 0) {
        const auto & node = found->second;
        path.push_back(&node);
        count += node.pages.size();
        found = nodes_.find(node.parent);
    }
    std::vector<std::size_t> pages;
    pages.reserve(count);
    for (const auto * node : path | std::views::reverse) pages.insert(pages.end(), node->pages.begin(), node->pages.end());
    return pages;
}

Result<std::int64_t> PrefixIndex::lock(std::size_t identity, bool acquire) {
    const auto found = nodes_.find(identity);
    if (found == nodes_.end()) return std::unexpected(Diagnostic{ErrorCode::invalid_reference, "/node", "prefix is no longer live"});
    if (identity == 0) return 0;
    if (!acquire && found->second.direct_refs == 0)
        return std::unexpected(Diagnostic{ErrorCode::conflict, "/node", "prefix has no matching pin"});

    for (auto current = identity; acquire && current != 0;) {
        const auto & node = nodes_.find(current)->second;
        if (node.refs == std::numeric_limits<std::int64_t>::max())
            return std::unexpected(Diagnostic{ErrorCode::overflow, "/node", "prefix reference count exhausted"});
        current = node.parent;
    }
    auto & pinned = found->second;
    if (pinned.children.empty()) {
        if (acquire && pinned.refs == 0) leaves_.erase({pinned.recency, identity});
        if (!acquire && pinned.refs == 1) leaves_.emplace(pinned.recency, identity);
    }
    pinned.direct_refs += acquire ? 1 : -1;
    std::int64_t delta = 0;
    while (identity != 0) {
        auto & node = nodes_.find(identity)->second;
        if (node.refs == (acquire ? 0 : 1)) {
            const auto tokens = static_cast<std::int64_t>(node.tokens.size());
            delta += acquire ? -tokens : tokens;
        }
        node.refs += acquire ? 1 : -1;
        identity = node.parent;
    }
    evictable_tokens_ += delta;
    protected_tokens_ -= delta;
    return delta;
}

PrefixIndex::EvictionPlan PrefixIndex::eviction_plan(std::int64_t tokens) const {
    EvictionPlan plan;
    std::map<std::size_t, std::size_t> removed_children;
    auto next = leaves_.begin();
    while (tokens > 0 && (next != leaves_.end() || !plan.exposed_leaves.empty())) {
        const bool exposed = next == leaves_.end() ||
            (!plan.exposed_leaves.empty() && *plan.exposed_leaves.begin() < *next);
        const auto id = exposed ? plan.exposed_leaves.begin()->second : (next++)->second;
        if (exposed) plan.exposed_leaves.erase(plan.exposed_leaves.begin());
        plan.nodes.push_back(id);
        const auto & node = nodes_.find(id)->second;
        tokens -= static_cast<std::int64_t>(node.tokens.size());
        if (node.parent == 0) continue;
        const auto & parent = nodes_.find(node.parent)->second;
        if (parent.refs == 0 && ++removed_children[node.parent] == parent.children.size())
            plan.exposed_leaves.emplace(parent.recency, node.parent);
    }
    return plan;
}

void PrefixIndex::evict(EvictionPlan plan) {
    for (const auto id : plan.nodes) {
        const auto found = nodes_.find(id);
        auto & node = found->second;
        auto & children = nodes_.find(node.parent)->second.children;
        children.erase(children.find(first_page(node.tokens)));
        leaves_.erase({node.recency, id});
        evictable_tokens_ -= static_cast<std::int64_t>(node.tokens.size());
        nodes_.erase(found);
    }
    leaves_.merge(plan.exposed_leaves);
}

std::int64_t PrefixIndex::evictable_tokens() const { return evictable_tokens_; }
std::int64_t PrefixIndex::protected_tokens() const { return protected_tokens_; }

} // namespace prologue
