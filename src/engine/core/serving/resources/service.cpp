#include "core/serving/resources/service.hpp"

#include <numeric>
#include <stdexcept>
#include <utility>

namespace prologue {
ResourceService::ResourceService(KvPool & pool) : pool_(pool) {}

ResourceReply ResourceService::apply(const ResourceRequest & request) {
    return std::visit(Overloaded{ [&](const DeclareResources & op) -> ResourceReply {
                                     pool_.declare_resources(op.slots, op.reuse);
                                     request_fields_ = op.fields;
                                     return {};
                                 },
                                  [&](const DeclareSlots & op) -> ResourceReply {
                                      fields_.try_emplace(op.field, op.capacity);
                                      return {};
                                  },
                                  [&](const AvailableSlots & op) -> ResourceReply { return fields_.at(op.field).available(); },
                                  [&](const ReserveSlot & op) -> ResourceReply {
                                      if (const auto slot = fields_.at(op.field).allocate()) return *slot;
                                      return {};
                                  },
                                  [&](const BindSlot & op) -> ResourceReply {
                                      fields_.at(op.field).bind(op.request, op.slot);
                                      return {};
                                  },
                                  [&](const ReleaseSlot & op) -> ResourceReply {
                                      fields_.at(op.field).release(op.slot);
                                      changes_.returned_fields.emplace_back(op.field, op.slot);
                                      changes_.capacity_increased = true;
                                      return {};
                                  },

                                  [&](FreeSlotsQuery) -> ResourceReply {
                                      const auto & slots = pool_.free_slots();
                                      return std::vector<std::size_t>(slots.begin(), slots.end());
                                  },
                                  [&](CapacityQuery op) -> ResourceReply {
                                      switch (op) {
                                      case CapacityQuery::Slots:
                                          return pool_.free_slots().size();
                                      case CapacityQuery::Pages:
                                          return pool_.free_pages().size();
                                      case CapacityQuery::EvictableTokens:
                                          return pool_.prefixes().evictable_tokens();
                                      case CapacityQuery::ProtectedTokens:
                                          return pool_.prefixes().protected_tokens();
                                      }
                                      std::unreachable();
                                  },

                                  [&](const MatchPrefix & op) -> ResourceReply {
                                      const auto match = pool_.prefixes().match(op.tokens);
                                      return MatchedPrefix{ match, pool_.prefixes().binding(match.node) };
                                  },
                                  [&](const InsertPrefix & op) -> ResourceReply {
                                      const auto before = pool_.prefixes().evictable_tokens();
                                      auto inserted = pool_.prefixes().insert(op.tokens, op.pages);
                                      changes_.capacity_increased |= pool_.prefixes().evictable_tokens() > before;
                                      return inserted;
                                  },
                                  [&](const LockPrefix & op) -> ResourceReply {
                                      const auto delta = pool_.prefixes().lock(op.node, op.acquire);
                                      changes_.capacity_increased |= delta > 0;
                                      return delta;
                                  },
                                  [&](const EvictPrefix & op) -> ResourceReply { return pool_.prefixes().evict(op.tokens); },
                                  [&](const BindPrefix & op) -> ResourceReply {
                                      pool_.bind_prefix(op.request, op.node, op.tokens);
                                      return {};
                                  },

                                  [&](const AllocateSlots & op) -> ResourceReply {
                                      for (const auto & prefix : op.prefixes) pool_.bind_prefix(prefix.request, prefix.node, prefix.tokens);
                                      auto allocation = pool_.allocate(op.demands);
                                      AllocatedSlots reply{ {}, allocation.ordering, op.slots_only };
                                      reply.members.reserve(allocation.members.size());
                                      for (auto & member : allocation.members)
                                          reply.members.push_back(
                                              { member.slot,
                                                std::move(member.new_pages),
                                                pool_.indices(member.request, member.context_tokens, member.context_tokens + member.new_tokens) });
                                      return reply;
                                  },

                                  [&](const ReleaseRequest & op) -> ResourceReply {
                                      const auto slot = pool_.residence(op.request).slot.value();
                                      pool_.release(op.request);
                                      changes_.returned_slots.push_back(slot);
                                      changes_.capacity_increased = true;
                                      return {};
                                  },
                                  [&](const ReleasePages & op) -> ResourceReply {
                                      const auto destination_empty = pool_.return_pages(op.pages);
                                      changes_.returned_pages.insert(changes_.returned_pages.end(), op.pages.begin(), op.pages.end());
                                      changes_.capacity_increased |= !op.pages.empty();
                                      return destination_empty;
                                  } },
                      request);
}

ResourceChanges ResourceService::take_changes() { return std::exchange(changes_, {}); }
std::size_t ResourceService::free_pages() const { return pool_.free_pages().size(); }

std::size_t ResourceService::slot(const std::string & field, std::size_t request) const {
    return request_fields_.contains(field) ? pool_.residence(request).slot.value() : fields_.at(field).slot(request);
}

const std::set<std::string> & ResourceService::request_fields() const { return request_fields_; }

SlotPool::SlotPool(std::size_t capacity) : free_(capacity) { std::iota(free_.begin(), free_.end(), std::size_t{ 0 }); }

std::size_t SlotPool::available() const { return free_.size(); }

std::optional<std::size_t> SlotPool::allocate() {
    if (free_.empty()) return std::nullopt;
    const auto slot = free_.front();
    free_.pop_front();
    return slot;
}

void SlotPool::bind(std::size_t request, std::size_t slot) {
    for (const auto & [owner, address] : bindings_) {
        if ((owner == request || address == slot) && (owner != request || address != slot))
            throw std::invalid_argument("slot binding conflicts with a live owner");
    }
    bindings_[request] = slot;
}

void SlotPool::release(std::size_t slot) {
    std::erase_if(bindings_, [slot](const auto & binding) { return binding.second == slot; });
    free_.push_back(slot);
}

std::size_t SlotPool::slot(std::size_t request) const { return bindings_.at(request); }
} // namespace prologue
