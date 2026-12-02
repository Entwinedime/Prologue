#include "core/serving/resources/kv_pool.hpp"

#include <algorithm>
#include <iterator>
#include <limits>
#include <numeric>
#include <utility>

#include "core/contracts/checked_duration.hpp"

namespace prologue {
namespace {

std::unexpected<Diagnostic> page_error(ErrorCode code, std::string detail) {
    return std::unexpected(Diagnostic{code, "/pages", std::move(detail)});
}

constexpr auto last_generation = std::numeric_limits<std::uint64_t>::max();

} // namespace

KvPool::KvPool(std::size_t request_count, const ServingSettings & settings)
    : request_capacity_(static_cast<std::size_t>(settings.max_running_requests)),
      page_size_(settings.page_size),
      capacity_{request_capacity_, static_cast<std::size_t>(settings.max_total_tokens / page_size_)},
      residences_(request_count),
      free_slots_(capacity_.slots),
      slot_generations_(capacity_.slots),
      bitmap_(capacity_.pages / 4 + (capacity_.pages % 4 != 0)),
      pages_(capacity_.pages),
      ordered_(capacity_.pages),
      prefixes_(static_cast<std::size_t>(page_size_)) {
    std::iota(free_slots_.begin(), free_slots_.end(), 0uz);
    std::iota(ordered_.rbegin(), ordered_.rend(), 0uz);
}

std::int64_t KvPool::pages_for(std::int64_t tokens) const { return tokens == 0 ? 0 : (tokens - 1) / page_size_ + 1; }

Result<const KvResidence *> KvPool::residence(std::size_t request) const & {
    if (request >= residences_.size())
        return std::unexpected(Diagnostic{ErrorCode::invalid_reference, "/request", "request is outside the pool"});
    return &residences_[request];
}

PageState KvPool::state(std::size_t page) const {
    return static_cast<PageState>((bitmap_[page / 4] >> (2 * (page % 4))) & 3);
}

void KvPool::set_state(std::size_t page, PageState value) {
    const auto shift = 2 * (page % 4);
    auto & byte = bitmap_[page / 4];
    byte = static_cast<std::uint8_t>((byte & ~(3u << shift)) | (static_cast<unsigned>(value) << shift));
}

Result<PageSnapshot> KvPool::page(std::size_t page) const {
    if (page >= pages_.size()) return page_error(ErrorCode::invalid_reference, "page is outside the pool");
    const auto kind = state(page);
    const auto & data = pages_[page];
    return PageSnapshot{kind, data.generation,
        kind == PageState::Owned ? std::optional(data.owner_or_prefix) : std::nullopt,
        kind == PageState::Cached ? std::optional(data.owner_or_prefix) : std::nullopt,
        data.borrow_refs, data.eviction_granted};
}

Result<PageReturn> KvPool::return_handle(std::size_t page) const {
    auto entry = this->page(page);
    if (!entry) return std::unexpected(std::move(entry.error()));
    if (entry->owner) return OwnedPage{{page, entry->generation}, *entry->owner, this};
    if (entry->eviction_granted) return EvictionGrant{{page, entry->generation}, *entry->prefix, this};
    return page_error(ErrorCode::conflict, "page is neither owned nor granted for eviction");
}

Result<void> KvPool::declare_resources(std::size_t slots, PageReuse reuse) {
    auto valid = validate_declaration(slots);
    if (!valid) return valid;
    commit_declaration(slots, reuse);
    return {};
}

Result<void> KvPool::validate_declaration(std::size_t slots) const {
    if (reuse_) return std::unexpected(Diagnostic{ErrorCode::conflict, "/slots", "resources already declared"});
    if (slots > static_cast<std::size_t>(max_dense_pool_units))
        return std::unexpected(Diagnostic{ErrorCode::limit, "/slots", "request slot capacity exceeds dense pool limit"});
    if (slots < request_capacity_)
        return invalid_value("resource declaration must cover running requests", "/slots");
    return {};
}

void KvPool::commit_declaration(std::size_t slots, PageReuse reuse) {
    std::deque<std::size_t> free(slots);
    std::iota(free.begin(), free.end(), 0uz);
    slot_generations_.resize(slots);
    free_slots_.swap(free);
    capacity_.slots = slots;
    reuse_ = reuse;
}

Result<void> KvPool::validate_binding(PageBinding binding, std::size_t request) const {
    const auto & data = pages_[binding.page];
    if (data.generation != binding.generation)
        return page_error(ErrorCode::stale_generation, "request page generation changed");
    const auto kind = state(binding.page);
    if ((kind == PageState::Owned && data.owner_or_prefix == request) ||
        (kind == PageState::Cached && !data.eviction_granted)) return {};
    return page_error(ErrorCode::unauthorized_rebinding, "page is not live for this request");
}

Result<std::vector<PageBinding>> KvPool::prefix_pages(const KvResidence & resident, std::size_t request, PrefixBinding prefix) const {
    auto binding = prefixes_.binding(prefix.node);
    if (!binding) return std::unexpected(std::move(binding.error()));
    if (!binding->empty() && prefixes_.borrow_refs(prefix.node) == 0)
        return std::unexpected(Diagnostic{ErrorCode::conflict, "/node", "cached prefix must be pinned before binding"});
    const auto cached_tokens = static_cast<std::int64_t>(binding->size()) * page_size_;
    if (prefix.tokens < cached_tokens || (resident.allocated_tokens != 0 && prefix.tokens != resident.allocated_tokens))
        return invalid_value("prefix binding differs from the live request extent", "/tokens");
    if (prefix.tokens > cached_tokens && prefix.tokens > resident.allocated_tokens)
        return invalid_value("prefix binding has no allocated tail", "/tokens");

    std::vector<PageBinding> pages;
    pages.reserve(static_cast<std::size_t>(pages_for(prefix.tokens)));
    for (const auto page : *binding) pages.push_back({page, pages_[page].generation});
    if (prefix.tokens > cached_tokens) {
        for (const auto tail : std::span(resident.pages).subspan(binding->size())) {
            auto valid = validate_binding(tail, request);
            if (!valid) return std::unexpected(std::move(valid.error()));
            if (std::ranges::find(*binding, tail.page) != binding->end())
                return page_error(ErrorCode::conflict, "cached prefix overlaps the request's allocated tail");
            pages.push_back(tail);
        }
    }
    return pages;
}

Result<void> KvPool::bind_prefix(std::size_t request, PrefixBinding prefix) {
    const auto found = residence(request);
    if (!found) return std::unexpected(found.error());
    auto pages = prefix_pages(**found, request, prefix);
    if (!pages) return std::unexpected(std::move(pages.error()));
    auto & resident = residences_[request];
    resident.pages = *std::move(pages);
    resident.allocated_tokens = prefix.tokens;
    return {};
}

Result<KvAllocation> KvPool::allocate(std::span<const KvDemand> demands) {
    return prepare_allocation(demands).transform([&](AllocationPlan plan) { return commit_allocation(std::move(plan)); });
}

Result<KvPool::AllocationPlan> KvPool::prepare_allocation(std::span<const KvDemand> demands) const {
    if (!reuse_) return std::unexpected(Diagnostic{ErrorCode::conflict, "/slots", "resources are not declared"});
    KvAllocation allocation;
    allocation.members.reserve(demands.size());
    std::vector<std::optional<std::vector<PageBinding>>> bindings;
    bindings.reserve(demands.size());
    std::set<std::size_t> members;
    std::size_t new_slots = 0;
    for (const auto & [request, tokens, prefix] : demands) {
        const auto found = residence(request);
        if (!found) return std::unexpected(found.error());
        if (!members.insert(request).second)
            return std::unexpected(Diagnostic{ErrorCode::conflict, "/members", "allocation repeats a request"});
        const auto & resident = **found;
        if (!resident.slot && new_slots == free_slots_.size())
            return std::unexpected(Diagnostic{ErrorCode::limit, "/slots", "allocation exceeds available request slots"});
        const auto slot = resident.slot ? resident.slot->slot : free_slots_[new_slots++];
        auto & binding = bindings.emplace_back();
        if (prefix) {
            auto pages = prefix_pages(resident, request, *prefix);
            if (!pages) return std::unexpected(std::move(pages.error()));
            binding.emplace(*std::move(pages));
        }
        const auto & current = binding ? *binding : resident.pages;
        const auto context = prefix ? prefix->tokens : resident.allocated_tokens;
        if (tokens < 0) return invalid_value("KV allocation must be nonnegative", "/tokens");
        const auto end = checked_add(context, tokens, "/tokens");
        if (!end) return std::unexpected(end.error());
        if (!binding && tokens != 0) {
            for (const auto page : current) {
                auto valid = validate_binding(page, request);
                if (!valid) return std::unexpected(std::move(valid.error()));
            }
        }
        const auto pages = pages_for(*end) - static_cast<std::int64_t>(current.size());
        if (pages > static_cast<std::int64_t>(free_pages()) - allocation.allocated_pages)
            return page_error(ErrorCode::limit, "allocation exceeds available KV pages");
        allocation.members.push_back({request, slot, context, tokens, {}, {}});
        if (tokens > max_dense_pool_units)
            return std::unexpected(Diagnostic{ErrorCode::limit, "/tokens", "allocation has too many token indices"});
        allocation.members.back().indices.reserve(static_cast<std::size_t>(tokens));
        allocation.members.back().new_pages.resize(static_cast<std::size_t>(pages));
        allocation.allocated_pages += pages;
    }

    if (static_cast<std::size_t>(allocation.allocated_pages) > ordered_.size())
        allocation.ordering = PageOrdering{static_cast<std::int64_t>(ordered_.size()), static_cast<std::int64_t>(deferred_.size())};
    return AllocationPlan{std::move(allocation), std::move(bindings)};
}

KvAllocation KvPool::commit_allocation(AllocationPlan plan) {
    auto & [allocation, bindings] = plan;
    const auto count = allocation.members.size();
    for (std::size_t i = 0; i < count; ++i) {
        const auto & member = allocation.members[i];
        auto & binding = bindings[i] ? *bindings[i] : residences_[member.request].pages;
        binding.reserve(binding.size() + member.new_pages.size());
    }
    if (allocation.ordering) flush();
    for (std::size_t i = 0; i < count; ++i) {
        auto & member = allocation.members[i];
        auto & resident = residences_[member.request];
        if (bindings[i]) resident.pages = *std::move(bindings[i]);
        if (!resident.slot) {
            resident.slot = SlotLease{member.slot, slot_generations_[member.slot], this};
            free_slots_.pop_front();
        }
        for (auto & page : member.new_pages) {
            page = ordered_.back();
            ordered_.pop_back();
            set_state(page, PageState::Owned);
            auto & data = pages_[page];
            data.owner_or_prefix = member.request;
            resident.pages.push_back({page, data.generation});
        }
        resident.allocated_tokens = member.context_tokens + member.new_tokens;
        for (auto token = member.context_tokens; token < resident.allocated_tokens; ++token) {
            const auto page = resident.pages[static_cast<std::size_t>(token / page_size_)].page;
            member.indices.push_back(static_cast<std::int64_t>(page) * page_size_ + token % page_size_);
        }
    }
    return std::move(allocation);
}

Result<std::vector<KvPageRange>> KvPool::ranges(std::size_t request, std::int64_t begin, std::int64_t end) const {
    const auto found = residence(request);
    if (!found) return std::unexpected(found.error());
    const auto & resident = **found;
    if (!resident.slot) return std::unexpected(Diagnostic{ErrorCode::invalid_reference, "/request", "request has no live slot"});
    if (begin < 0 || end < begin || end > resident.allocated_tokens)
        return invalid_value("KV access is outside the request's allocated token range", "/tokens");
    std::vector<KvPageRange> result;
    for (auto token = begin; token < end;) {
        const auto offset = token % page_size_;
        const auto length = std::min(page_size_ - offset, end - token);
        const auto binding = resident.pages[static_cast<std::size_t>(token / page_size_)];
        auto valid = validate_binding(binding, request);
        if (!valid) return std::unexpected(std::move(valid.error()));
        result.push_back({binding.page, offset, offset + length, binding.generation});
        token += length;
    }
    return result;
}

Result<std::vector<std::int64_t>> KvPool::indices(std::size_t request, std::int64_t begin, std::int64_t end) const {
    const auto pages = ranges(request, begin, end);
    if (!pages) return std::unexpected(pages.error());
    if (end - begin > max_dense_pool_units)
        return std::unexpected(Diagnostic{ErrorCode::limit, "/tokens", "too many dense token indices"});
    std::vector<std::int64_t> result;
    result.reserve(static_cast<std::size_t>(end - begin));
    for (const auto & range : *pages) {
        const auto base = static_cast<std::int64_t>(range.page) * page_size_;
        for (auto offset = range.begin; offset < range.end; ++offset) result.push_back(base + offset);
    }
    return result;
}

Result<SlotLease> KvPool::release(std::size_t request) {
    const auto found = residence(request);
    if (!found) return std::unexpected(found.error());
    auto & resident = residences_[request];
    if (!resident.slot) return std::unexpected(Diagnostic{ErrorCode::conflict, "/request", "request has no live slot"});
    const auto lease = *resident.slot;
    if (slot_generations_[lease.slot] == last_generation)
        return std::unexpected(Diagnostic{ErrorCode::overflow, "/slot", "request slot generation exhausted"});
    free_slots_.push_back(lease.slot);
    ++slot_generations_[lease.slot];
    resident = {};
    return lease;
}

Result<void> KvPool::validate_owned(const OwnedPage & lease) const {
    const auto page = lease.binding.page;
    if (page >= pages_.size()) return page_error(ErrorCode::invalid_reference, "page is outside the pool");
    if (lease.pool != this) return page_error(ErrorCode::unauthorized_rebinding, "page belongs to another pool");
    const auto & data = pages_[page];
    if (data.generation != lease.binding.generation) return page_error(ErrorCode::stale_generation, "page generation changed");
    if (state(page) != PageState::Owned) return page_error(ErrorCode::conflict, "page is not owned by a request");
    if (data.owner_or_prefix != lease.request)
        return page_error(ErrorCode::unauthorized_rebinding, "page belongs to another request");
    return {};
}

Result<std::vector<std::size_t>> KvPool::plan_return(std::span<const PageReturn> pages) const {
    if (!reuse_) return page_error(ErrorCode::conflict, "resources are not declared");
    std::set<std::size_t> seen;
    std::vector<std::size_t> returned;
    returned.reserve(pages.size());
    for (const auto & handle : pages) {
        auto valid = std::visit(Overloaded{
            [&](const OwnedPage & lease) { return validate_owned(lease); },
            [&](const EvictionGrant & grant) -> Result<void> {
                const auto id = grant.binding.page;
                if (id >= pages_.size()) return page_error(ErrorCode::invalid_reference, "page is outside the pool");
                if (grant.pool != this) return page_error(ErrorCode::unauthorized_rebinding, "eviction grant belongs to another pool");
                const auto & data = pages_[id];
                if (data.generation != grant.binding.generation) return page_error(ErrorCode::stale_generation, "eviction grant generation changed");
                if (!data.eviction_granted || data.owner_or_prefix != grant.prefix)
                    return page_error(ErrorCode::conflict, "page has no matching eviction grant");
                return {};
            }
        }, handle);
        if (!valid) return std::unexpected(std::move(valid.error()));
        const auto id = std::visit([](const auto & lease) { return lease.binding.page; }, handle);
        if (!seen.insert(id).second) return page_error(ErrorCode::conflict, "duplicate page return");
        if (pages_[id].generation == last_generation) return page_error(ErrorCode::overflow, "page generation exhausted");
        returned.push_back(id);
    }
    return returned;
}

void KvPool::commit_return(std::span<const std::size_t> returned) {
    const bool deferred = *reuse_ == PageReuse::DeferredSorted;
    auto & queue = deferred ? deferred_ : ordered_;
    queue.reserve(queue.size() + returned.size());
    for (const auto page : returned) {
        auto & data = pages_[page];
        data = PageData{data.generation + 1};
        set_state(page, deferred ? PageState::FreeDeferred : PageState::FreeOrdered);
    }
    if (deferred) queue.insert(queue.end(), returned.begin(), returned.end());
    else queue.insert(queue.end(), returned.rbegin(), returned.rend());
}

Result<void> KvPool::return_pages(std::span<const PageReturn> pages) {
    auto returned = plan_return(pages);
    if (!returned) return std::unexpected(std::move(returned.error()));
    commit_return(*returned);
    return {};
}

void KvPool::flush() {
    if (deferred_.empty()) return;
    std::vector<std::size_t> merged;
    merged.reserve(free_pages());
    std::ranges::sort(deferred_, std::greater<>{});
    std::ranges::merge(ordered_, deferred_, std::back_inserter(merged), std::greater<>{});
    for (const auto page : deferred_) set_state(page, PageState::FreeOrdered);
    ordered_.swap(merged);
    deferred_.clear();
}

void KvPool::sync_split(PrefixSplit split) {
    if (split.node == 0) return;
    for (const auto page : prefixes_.nodes_.find(split.node)->second.pages) pages_[page].owner_or_prefix = split.node;
}

Result<PrefixMatch> KvPool::match_prefix(std::span<const std::int64_t> tokens) {
    const auto size = static_cast<std::size_t>(page_size_);
    tokens = tokens.first(tokens.size() / size * size);
    if (tokens.empty()) return PrefixMatch{};
    const auto location = prefixes_.locate(tokens);
    auto binding = prefixes_.binding(location.node);
    binding->resize(location.matched / size);
    auto match = prefixes_.edit(location, {}, {});
    if (!match) return match;
    match->pages = *std::move(binding);
    sync_split(match->split);
    return match;
}

Result<PrefixInsertion> KvPool::cache_prefix(std::span<const std::int64_t> tokens, std::span<const CachePage> pages,
                                            const std::set<std::size_t> & delivered) {
    const auto size = static_cast<std::size_t>(page_size_);
    tokens = tokens.first(tokens.size() / size * size);
    if (pages.size() != tokens.size() / size)
        return invalid_value("cached tokens and page bindings have different lengths", "/pages");
    const auto location = prefixes_.locate(tokens);
    const auto existing = location.matched / size;
    std::set<std::size_t> seen;
    std::vector<std::size_t> suffix;
    suffix.reserve(pages.size() - existing);
    std::optional<std::size_t> request;
    const auto canonical = prefixes_.binding(location.node);
    for (std::size_t i = 0; i < pages.size(); ++i) {
        const auto * owned = std::get_if<OwnedPage>(&pages[i]);
        const auto binding = owned ? owned->binding : std::get<PageBinding>(pages[i]);
        const auto id = binding.page;
        if (!seen.insert(id).second) return page_error(ErrorCode::conflict, "duplicate cached page");
        if (id >= pages_.size()) return page_error(ErrorCode::invalid_reference, "page is outside the pool");
        if (pages_[id].generation != binding.generation) return page_error(ErrorCode::stale_generation, "page generation changed");
        if (i < existing && (*canonical)[i] == id && !owned) continue;
        if (!owned) return page_error(ErrorCode::conflict, "cache insertion requires owned pages");
        if (auto valid = validate_owned(*owned); !valid) return std::unexpected(std::move(valid.error()));
        if (!delivered.contains(owned->request) || (request && *request != owned->request))
            return page_error(ErrorCode::unauthorized_rebinding, "cache insertion spans unauthorized owners");
        request = owned->request;
        if (i >= existing) suffix.push_back(id);
    }
    auto match = prefixes_.edit(location, tokens.subspan(location.matched), suffix);
    if (!match) return std::unexpected(std::move(match.error()));
    sync_split(match->split);
    for (const auto id : suffix) {
        set_state(id, PageState::Cached);
        pages_[id].owner_or_prefix = match->node;
    }
    return PrefixInsertion{match->node, match->matched_tokens, match->split};
}

Result<std::int64_t> KvPool::lock_prefix(std::size_t node, bool acquire) {
    auto binding = prefixes_.binding(node);
    if (!binding) return std::unexpected(std::move(binding.error()));
    auto delta = prefixes_.lock(node, acquire);
    if (!delta) return delta;
    for (const auto page : *binding) pages_[page].borrow_refs += acquire ? 1 : -1;
    return delta;
}

Result<std::vector<std::vector<EvictionGrant>>> KvPool::evict_prefix(std::int64_t tokens) {
    if (tokens < 0) return invalid_value("prefix eviction demand must be nonnegative", "/tokens");
    auto plan = prefixes_.eviction_plan(tokens);
    std::vector<std::vector<EvictionGrant>> grants;
    grants.reserve(plan.nodes.size());
    for (const auto node : plan.nodes) {
        const auto & pages = prefixes_.nodes_.find(node)->second.pages;
        auto & group = grants.emplace_back();
        group.reserve(pages.size());
        for (const auto page : pages) {
            const auto & data = pages_[page];
            if (data.borrow_refs != 0) return page_error(ErrorCode::conflict, "cached page is borrowed");
            if (data.generation >= last_generation - 1) return page_error(ErrorCode::overflow, "page generation exhausted");
            group.push_back({{page, data.generation + 1}, node, this});
        }
    }
    prefixes_.evict(std::move(plan));
    for (const auto & group : grants) {
        for (const auto & grant : group) {
            auto & data = pages_[grant.binding.page];
            data.generation = grant.binding.generation;
            data.eviction_granted = true;
        }
    }
    return grants;
}

} // namespace prologue
