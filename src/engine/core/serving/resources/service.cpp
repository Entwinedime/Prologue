#include "core/serving/resources/service.hpp"

#include <algorithm>
#include <utility>

namespace prologue {
namespace {

Result<void> closed(const JsonCursor & row, std::initializer_list<std::string_view> keys) {
    return row.as<StructuredValue::SortedObject>().and_then([&](const auto * fields) {
        return require_fields(*fields, keys, row.pointer());
    });
}

std::unexpected<Diagnostic> unauthorized(std::string pointer) {
    return std::unexpected(Diagnostic{ErrorCode::unauthorized_rebinding, std::move(pointer), "resource operation lacks authority"});
}

Result<std::size_t> request(const JsonCursor & row, const std::set<std::size_t> & delivered) {
    auto id = row.read<std::size_t>("request");
    if (!id) return id;
    if (!delivered.contains(*id)) return unauthorized(append_json_pointer(row.pointer(), "request"));
    return id;
}

Result<PrefixBinding> binding(const JsonCursor & row) {
    const auto node = row.read<std::size_t>("node");
    if (!node) return std::unexpected(node.error());
    const auto tokens = row.read<std::int64_t>("tokens");
    if (!tokens) return std::unexpected(tokens.error());
    return PrefixBinding{*node, *tokens};
}

StructuredValue split_document(PrefixSplit split) {
    return StructuredValue::array({wire_ordinal(split.prefix_tokens), wire_ordinal(split.suffix_tokens)});
}

Result<StructuredValue> unit(Result<void> result) {
    return result.transform([] { return StructuredValue{}; });
}

} // namespace

ResourceService::ResourceService(KvPool & pool) : pool_(pool) {}

Result<KvAllocation> ResourceService::allocate(std::span<const KvDemand> demands, const std::set<std::size_t> & delivered) {
    for (std::size_t i = 0; i < demands.size(); ++i) {
        if (!delivered.contains(demands[i].request)) return unauthorized("/members/" + std::to_string(i) + "/request");
    }
    auto allocation = pool_.allocate(demands);
    if (!allocation) return allocation;
    changes_.automatic_merge |= allocation->ordering.has_value();
    return allocation;
}

Result<void> ResourceService::release_pages(std::span<const PageReturn> pages, const std::set<std::size_t> & delivered) {
    for (std::size_t i = 0; i < pages.size(); ++i) {
        const auto & page = pages[i];
        if (const auto * lease = std::get_if<OwnedPage>(&page)) {
            if (!delivered.contains(lease->request)) return unauthorized("/pages/" + std::to_string(i));
        } else {
            const auto & grant = std::get<EvictionGrant>(page);
            const auto issued = pending_evictions_.find(grant.binding.page);
            if (issued == pending_evictions_.end() || issued->second.binding != grant.binding ||
                issued->second.prefix != grant.prefix || issued->second.pool != grant.pool)
                return unauthorized("/pages/" + std::to_string(i));
        }
    }
    auto returned = pool_.plan_return(pages);
    if (!returned) return std::unexpected(std::move(returned.error()));
    changes_.returned_pages.reserve(changes_.returned_pages.size() + returned->size());
    pool_.commit_return(*returned);
    for (const auto & page : pages) {
        const auto binding = std::visit([](const auto & lease) { return lease.binding; }, page);
        changes_.returned_pages.push_back({binding.page, binding.generation});
        if (std::holds_alternative<EvictionGrant>(page)) pending_evictions_.erase(binding.page);
    }
    changes_.capacity_increased |= !returned->empty();
    return {};
}

Result<StructuredValue> ResourceService::state_slots(const JsonCursor & row, const std::set<std::size_t> & delivered, ResourceRole role) {
    const auto operation = row.read<std::string>("operation");
    if (!operation) return std::unexpected(operation.error());
    if (role != ResourceRole::PoolOwner && *operation != "available") return unauthorized("/operation");
    const auto field = row.read<std::string>("field");
    if (!field) return std::unexpected(field.error());
    const auto found = fields_.find(*field);
    if (*operation == "declare") {
        if (auto shape = closed(row, {"kind", "operation", "field", "capacity"}); !shape) return std::unexpected(shape.error());
        if (field->empty()) return invalid_value("state slot field cannot be empty", "/field");
        if (request_fields_.contains(*field) || found != fields_.end())
            return std::unexpected(Diagnostic{ErrorCode::conflict, "/field", "slot field already declared"});
        auto capacity = row.read<std::size_t>("capacity");
        if (!capacity) return std::unexpected(capacity.error());
        auto slots = SlotPool::declare(*capacity);
        if (!slots) return std::unexpected(std::move(slots.error()));
        fields_.emplace(*field, *std::move(slots));
        return StructuredValue{};
    }
    if (found == fields_.end()) return std::unexpected(Diagnostic{ErrorCode::invalid_reference, "/field", "unknown state slot field"});
    auto & slots = found->second;
    if (*operation == "available" || *operation == "allocate") {
        if (auto shape = closed(row, {"kind", "operation", "field"}); !shape) return std::unexpected(shape.error());
        if (*operation == "available") return StructuredValue(wire_ordinal(slots.available()));
        auto lease = slots.allocate();
        // The existing worker boundary encodes exhaustion as a null reservation.
        if (!lease && lease.error().code() == ErrorCode::limit) return StructuredValue{};
        return lease.transform([&](SlotLease slot) {
            issued_slots_[*field].emplace(slot.slot, slot);
            return StructuredValue(wire_ordinal(slot.slot));
        });
    }
    if (*operation != "bind" && *operation != "release") return invalid_value("unknown state slot operation", "/operation");
    const auto shape = *operation == "bind" ? closed(row, {"kind", "operation", "field", "slot", "request"})
                                           : closed(row, {"kind", "operation", "field", "slot"});
    if (!shape) return std::unexpected(shape.error());
    const auto slot = row.read<std::size_t>("slot");
    if (!slot) return std::unexpected(slot.error());
    if (*slot >= slots.capacity())
        return std::unexpected(Diagnostic{ErrorCode::invalid_reference, "/slot", "slot is outside the pool"});
    const auto grants = issued_slots_.find(*field);
    if (grants == issued_slots_.end() || !grants->second.contains(*slot))
        return std::unexpected(Diagnostic{ErrorCode::conflict, "/slot", "slot has no live issued reservation"});
    const auto issued = grants->second.find(*slot);
    const auto & lease = issued->second;
    if (*operation == "bind") {
        const auto id = request(row, delivered);
        if (!id) return std::unexpected(id.error());
        return unit(slots.bind(*id, lease));
    }
    std::pair<std::string, ReturnedUnit> returned{*field, {*slot, lease.generation}};
    changes_.returned_fields.reserve(changes_.returned_fields.size() + 1);
    auto released = slots.release(lease);
    if (!released) return std::unexpected(std::move(released.error()));
    grants->second.erase(issued);
    changes_.returned_fields.push_back(std::move(returned));
    changes_.capacity_increased = true;
    return StructuredValue{};
}

Result<StructuredValue> ResourceService::prefix(const JsonCursor & row, const std::set<std::size_t> & delivered) {
    const auto operation = row.read<std::string>("operation");
    if (!operation) return std::unexpected(operation.error());
    if (*operation == "match" || *operation == "insert") {
        const auto shape = *operation == "match" ? closed(row, {"kind", "operation", "tokens"})
                                                : closed(row, {"kind", "operation", "tokens", "pages"});
        if (!shape) return std::unexpected(shape.error());
        const auto tokens = row.read<std::vector<std::int64_t>>("tokens");
        if (!tokens) return std::unexpected(tokens.error());
        if (*operation == "match") {
            const auto match = pool_.match_prefix(*tokens);
            if (!match) return std::unexpected(match.error());
            return StructuredValue{{"node", wire_ordinal(match->node)}, {"pages", wire_ordinals(match->pages)},
                                   {"split", split_document(match->split)}};
        }
        const auto ids = row.read<std::vector<std::size_t>>("pages");
        if (!ids) return std::unexpected(ids.error());
        std::vector<CachePage> pages;
        pages.reserve(ids->size());
        for (const auto id : *ids) {
            auto page = pool_.page(id);
            if (!page) return std::unexpected(std::move(page.error()));
            const PageBinding lease{id, page->generation};
            if (page->owner) pages.emplace_back(OwnedPage{lease, *page->owner, &pool_});
            else pages.emplace_back(lease);
        }
        const auto before = pool_.prefixes().evictable_tokens();
        const auto inserted = pool_.cache_prefix(*tokens, pages, delivered);
        if (!inserted) return std::unexpected(inserted.error());
        changes_.capacity_increased |= pool_.prefixes().evictable_tokens() > before;
        return StructuredValue{{"node", wire_ordinal(inserted->node)}, {"existing_tokens", wire_ordinal(inserted->existing_tokens)},
                               {"split", split_document(inserted->split)}};
    }
    if (*operation == "lock") {
        if (auto shape = closed(row, {"kind", "operation", "node", "acquire"}); !shape) return std::unexpected(shape.error());
        const auto node = row.read<std::size_t>("node");
        if (!node) return std::unexpected(node.error());
        const auto acquire = row.read<bool>("acquire");
        if (!acquire) return std::unexpected(acquire.error());
        const auto delta = pool_.lock_prefix(*node, *acquire);
        if (!delta) return std::unexpected(delta.error());
        changes_.capacity_increased |= *delta > 0;
        return StructuredValue(*delta);
    }
    if (*operation != "evict") return invalid_value("unknown prefix operation", "/operation");
    if (auto shape = closed(row, {"kind", "operation", "tokens"}); !shape) return std::unexpected(shape.error());
    const auto tokens = row.read<std::int64_t>("tokens");
    if (!tokens) return std::unexpected(tokens.error());
    auto grants = pool_.evict_prefix(*tokens);
    if (!grants) return std::unexpected(std::move(grants.error()));
    StructuredValue::Array groups;
    groups.reserve(grants->size());
    for (const auto & group : *grants) {
        StructuredValue::Array pages;
        pages.reserve(group.size());
        for (const auto & grant : group) {
            pending_evictions_.emplace(grant.binding.page, grant);
            pages.emplace_back(wire_ordinal(grant.binding.page));
        }
        groups.emplace_back(std::move(pages));
    }
    return StructuredValue(std::move(groups));
}

ResourceService::Prepared::Prepared(ResourceService & owner) : owner_(&owner) {}
ResourceService::Prepared::Prepared(Prepared &&) noexcept = default;
ResourceService::Prepared::~Prepared() = default;

std::vector<ResourceService::Applied> ResourceService::Prepared::commit() {
    if (allocation_) return {{owner_->apply(*std::move(allocation_)), owner_->take_changes()}};
    if (declaration_) return {{owner_->apply(*std::move(declaration_)), owner_->take_changes()}};
    if (pool_) {
        owner_->pool_ = std::move(*pool_);
        for (auto & resident : owner_->pool_.residences_)
            if (resident.slot) resident.slot->pool = &owner_->pool_;
        owner_->pending_evictions_ = std::move(staged_->pending_evictions_);
        for (auto & [_, grant] : owner_->pending_evictions_) grant.pool = &owner_->pool_;
    }
    owner_->request_fields_ = std::move(staged_->request_fields_);
    for (auto field = staged_->fields_.begin(); field != staged_->fields_.end();) {
        const auto name = field->first;
        owner_->fields_.erase(name);
        owner_->fields_.insert(staged_->fields_.extract(field++));
        owner_->issued_slots_.erase(name);
        if (auto grants = staged_->issued_slots_.extract(name); !grants.empty())
            owner_->issued_slots_.insert(std::move(grants));
    }
    return std::move(applied_);
}

Result<ResourceService::Prepared> ResourceService::prepare(std::span<const StructuredValue * const> operations,
    const std::set<std::size_t> & delivered) {
    Prepared prepared(*this);
    if (operations.size() == 1) {
        const auto & operation = *operations.front();
        const auto & kind = operation.at("kind");
        if (kind == "allocate" || kind == "slots") {
            auto allocation = read_allocation(JsonCursor(operation), kind == "allocate", delivered);
            if (!allocation) return std::unexpected(allocation.error());
            prepared.allocation_ = *std::move(allocation);
            return prepared;
        }
        if (kind == "declare_resources") {
            auto declaration = read_declaration(JsonCursor(operation));
            if (!declaration) return std::unexpected(declaration.error());
            prepared.declaration_ = *std::move(declaration);
            return prepared;
        }
    }
    const auto needs_pool = std::ranges::any_of(operations, [](const auto * operation) {
        const auto & kind = operation->at("kind");
        return kind != "state_slots" && kind != "free_slots" && kind != "capacity";
    });
    if (needs_pool) prepared.pool_ = std::make_unique<KvPool>(KvPool::CloneTag{}, pool_);
    prepared.staged_ = std::make_unique<ResourceService>(prepared.pool_ ? *prepared.pool_ : pool_);
    auto & staged = *prepared.staged_;
    staged.request_fields_ = request_fields_;
    if (needs_pool) {
        staged.pending_evictions_ = pending_evictions_;
        for (auto & [_, grant] : staged.pending_evictions_) grant.pool = &staged.pool_;
    }
    for (const auto * operation : operations) {
        if (operation->at("kind") == "state_slots") {
            auto name = JsonCursor(*operation).read<std::string>("field");
            if (!name) return std::unexpected(name.error());
            if (!staged.fields_.contains(*name)) {
                if (auto found = fields_.find(*name); found != fields_.end()) {
                    auto & slots = staged.fields_.emplace(*name, SlotPool(found->second)).first->second;
                    if (const auto existing = issued_slots_.find(*name); existing != issued_slots_.end()) {
                        auto & issued = staged.issued_slots_[*name];
                        for (const auto & [id, lease] : existing->second)
                            issued.emplace(id, SlotLease{id, lease.generation, slots.entries_.data()});
                    }
                }
            }
        }
        if (operation->at("kind") == "declare_resources") {
            const auto names = JsonCursor(*operation).read<std::set<std::string>>("fields");
            if (!names) return std::unexpected(names.error());
            for (const auto & name : *names)
                if (fields_.contains(name)) return std::unexpected(Diagnostic{ErrorCode::conflict, "/fields", "request slot field already declared"});
        }
        auto result = staged.call(*operation, delivered, ResourceRole::PoolOwner);
        if (!result) return std::unexpected(result.error());
        prepared.applied_.push_back({*std::move(result), staged.take_changes()});
    }
    return prepared;
}

Result<ResourceService::Declaration> ResourceService::read_declaration(const JsonCursor & row) const {
    if (auto shape = closed(row, {"kind", "fields", "page_reuse", "slots"}); !shape) return std::unexpected(shape.error());
    auto fields = row.read<std::set<std::string>>("fields");
    if (!fields) return std::unexpected(std::move(fields.error()));
    for (const auto & field : *fields) {
        if (field.empty()) return invalid_value("request slot field cannot be empty", "/fields");
        if (fields_.contains(field)) return std::unexpected(Diagnostic{ErrorCode::conflict, "/fields", "request slot field already declared"});
    }
    const auto reuse = row.read<std::string>("page_reuse");
    if (!reuse) return std::unexpected(reuse.error());
    if (*reuse != "prepend" && *reuse != "deferred_sorted") return invalid_value("unknown page reuse policy", "/page_reuse");
    const auto slots = row.read<std::size_t>("slots");
    if (!slots) return std::unexpected(slots.error());
    const auto valid = pool_.validate_declaration(*slots);
    if (!valid) return std::unexpected(valid.error());
    return Declaration{*std::move(fields), *slots, *reuse == "prepend" ? PageReuse::Prepend : PageReuse::DeferredSorted};
}

StructuredValue ResourceService::apply(Declaration declaration) {
    pool_.commit_declaration(declaration.slots, declaration.reuse);
    request_fields_ = std::move(declaration.fields);
    return {};
}

Result<ResourceService::Allocation> ResourceService::read_allocation(const JsonCursor & row, bool allocating,
    const std::set<std::size_t> & delivered) const {
    if (auto shape = closed(row, {"kind", "members"}); !shape) return std::unexpected(shape.error());
    const auto members = row.as<StructuredValue::Array>("members");
    if (!members) return std::unexpected(members.error());
    std::vector<KvDemand> demands;
    demands.reserve((**members).size());
    for (std::size_t i = 0; i < (**members).size(); ++i) {
        const JsonCursor member((**members)[i], "/members/" + std::to_string(i));
        const auto shape = allocating ? closed(member, {"request", "tokens"}) : closed(member, {"request", "prefix"});
        if (!shape) return std::unexpected(shape.error());
        const auto id = member.read<std::size_t>("request");
        if (!id) return std::unexpected(id.error());
        auto & demand = demands.emplace_back(KvDemand{*id, 0});
        if (allocating) {
            const auto tokens = member.read<std::int64_t>("tokens");
            if (!tokens) return std::unexpected(tokens.error());
            demand.tokens = *tokens;
        } else {
            auto node = member.optional_field("prefix");
            if (!node) return std::unexpected(std::move(node.error()));
            if (!*node) continue;
            if (auto keys = closed(**node, {"node", "tokens"}); !keys) return std::unexpected(keys.error());
            const auto prefix_binding = binding(**node);
            if (!prefix_binding) return std::unexpected(prefix_binding.error());
            demand.prefix = *prefix_binding;
        }
    }
    for (std::size_t index = 0; index < demands.size(); ++index)
        if (!delivered.contains(demands[index].request)) return unauthorized("/members/" + std::to_string(index) + "/request");
    return pool_.prepare_allocation(demands).transform([&](auto plan) { return Allocation{allocating, std::move(plan)}; });
}

StructuredValue ResourceService::apply(Allocation prepared) {
    const auto allocation = pool_.commit_allocation(std::move(prepared.plan));
    StructuredValue::Array bindings;
    bindings.reserve(allocation.members.size());
    changes_.automatic_merge |= allocation.ordering.has_value();
    for (const auto & member : allocation.members) {
        bindings.emplace_back(StructuredValue{{"slot", wire_ordinal(member.slot)}, {"new_pages", wire_ordinals(member.new_pages)},
                                               {"indices", StructuredValue(member.indices)}});
    }
    if (!prepared.allocating) return StructuredValue(std::move(bindings));
    StructuredValue ordering;
    if (allocation.ordering)
        ordering = {{"ready_pages", allocation.ordering->ready_pages}, {"released_pages", allocation.ordering->released_pages}};
    return StructuredValue{{"members", StructuredValue(std::move(bindings))}, {"ordering", std::move(ordering)}};
}

Result<StructuredValue> ResourceService::call(const StructuredValue & message, const std::set<std::size_t> & delivered, ResourceRole role) {
    const JsonCursor row(message);
    const auto kind = row.read<std::string>("kind");
    if (!kind) return std::unexpected(kind.error());
    if (*kind == "state_slots") return state_slots(row, delivered, role);
    if (*kind == "free_slots") {
        if (auto shape = closed(row, {"kind"}); !shape) return std::unexpected(shape.error());
        StructuredValue::Array slots;
        slots.reserve(pool_.free_slots().size());
        for (const auto slot : pool_.free_slots()) slots.emplace_back(wire_ordinal(slot));
        return StructuredValue(std::move(slots));
    }
    if (*kind == "capacity") {
        if (auto shape = closed(row, {"kind", "resource"}); !shape) return std::unexpected(shape.error());
        const auto resource = row.read<std::string>("resource");
        if (!resource) return std::unexpected(resource.error());
        if (*resource == "slots") return StructuredValue(wire_ordinal(pool_.free_slots().size()));
        if (*resource == "pages") return StructuredValue(wire_ordinal(pool_.free_pages()));
        if (*resource == "evictable_tokens") return StructuredValue(pool_.prefixes().evictable_tokens());
        if (*resource == "protected_tokens") return StructuredValue(pool_.prefixes().protected_tokens());
        return invalid_value("unknown capacity resource", "/resource");
    }
    if (role != ResourceRole::PoolOwner) return unauthorized("/kind");
    if (*kind == "declare_resources")
        return read_declaration(row).transform([&](Declaration declaration) { return apply(std::move(declaration)); });
    if (*kind == "prefix") return prefix(row, delivered);
    if (*kind == "slots" || *kind == "allocate")
        return read_allocation(row, *kind == "allocate", delivered).transform([&](Allocation allocation) { return apply(std::move(allocation)); });
    if (*kind == "bind_prefix") {
        if (auto shape = closed(row, {"kind", "request", "node", "tokens"}); !shape) return std::unexpected(shape.error());
        const auto id = request(row, delivered);
        if (!id) return std::unexpected(id.error());
        const auto prefix_binding = binding(row);
        if (!prefix_binding) return std::unexpected(prefix_binding.error());
        return unit(pool_.bind_prefix(*id, *prefix_binding));
    }
    if (*kind == "release_request") {
        if (auto shape = closed(row, {"kind", "request"}); !shape) return std::unexpected(shape.error());
        const auto id = request(row, delivered);
        if (!id) return std::unexpected(id.error());
        changes_.returned_slots.reserve(changes_.returned_slots.size() + 1);
        const auto lease = pool_.release(*id);
        if (!lease) return std::unexpected(lease.error());
        changes_.returned_slots.push_back({lease->slot, lease->generation});
        changes_.capacity_increased = true;
        return StructuredValue{};
    }
    if (*kind == "release_pages") {
        if (auto shape = closed(row, {"kind", "pages"}); !shape) return std::unexpected(shape.error());
        const auto ids = row.read<std::vector<std::size_t>>("pages");
        if (!ids) return std::unexpected(ids.error());
        std::vector<PageReturn> pages;
        pages.reserve(ids->size());
        for (std::size_t index = 0; index < ids->size(); ++index) {
            const auto id = (*ids)[index];
            if (const auto grant = pending_evictions_.find(id); grant != pending_evictions_.end()) {
                pages.emplace_back(grant->second);
                continue;
            }
            auto page = pool_.page(id);
            if (!page) return std::unexpected(page.error());
            if (!page->owner) {
                if (page->eviction_granted) return unauthorized("/pages/" + std::to_string(index));
                return std::unexpected(Diagnostic{ErrorCode::conflict, "/pages/" + std::to_string(index), "page has no return authority"});
            }
            if (!delivered.contains(*page->owner)) return unauthorized("/pages/" + std::to_string(index));
            pages.emplace_back(OwnedPage{{id, page->generation}, *page->owner, &pool_});
        }
        auto returned = release_pages(pages, delivered);
        if (!returned) return std::unexpected(std::move(returned.error()));
        return StructuredValue(wire_ordinal(pages.size()));
    }
    return invalid_value("unknown resource operation", "/kind");
}

ResourceChanges ResourceService::take_changes() { return std::exchange(changes_, {}); }
std::size_t ResourceService::free_pages() const { return pool_.free_pages(); }

Result<SlotLease> ResourceService::slot(const std::string & field, std::size_t request) const {
    if (request_fields_.contains(field)) {
        const auto resident = pool_.residence(request);
        if (!resident) return std::unexpected(resident.error());
        if (!(**resident).slot) return std::unexpected(Diagnostic{ErrorCode::invalid_reference, "/request", "request has no live slot"});
        return *(**resident).slot;
    }
    const auto found = fields_.find(field);
    if (found == fields_.end()) return std::unexpected(Diagnostic{ErrorCode::invalid_reference, "/field", "unknown state slot field"});
    return found->second.slot(request);
}

} // namespace prologue
