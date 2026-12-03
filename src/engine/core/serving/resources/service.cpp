#include "core/serving/resources/service.hpp"

#include <stdexcept>
#include <utility>

namespace prologue {
namespace {

template <class... Handler> struct ResourceOperations : Handler... {
    using Handler::operator()...;
};

} // namespace

ResourceService::ResourceService(KvPool & pool) : pool_(pool) {}

ResourceReply ResourceService::apply(const ResourceRequest & request) {
    return std::visit(ResourceOperations{ [&](const DeclareResources & op) -> ResourceReply {
                                             for (const auto & field : op.fields) {
                                                 if (field.empty() || fields_.contains(field))
                                                     throw std::invalid_argument("request slot field conflicts with another pool");
                                             }
                                             pool_.declare_resources(op.slots, op.reuse);
                                             request_fields_ = op.fields;
                                             return {};
                                         },
                                          [&](const DeclareSlots & op) -> ResourceReply {
                                              if (op.field.empty() || request_fields_.contains(op.field) || fields_.contains(op.field) || op.capacity == 0)
                                                  throw std::invalid_argument("state slot declaration requires a new field and positive capacity");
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
                                              for (const auto page : op.pages) {
                                                  if (page >= pool_.capacity().pages) throw std::invalid_argument("cached page lies outside its pool");
                                              }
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
                                              for (const auto page : op.pages) {
                                                  if (page >= pool_.capacity().pages) throw std::invalid_argument("returned page lies outside its pool");
                                              }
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

} // namespace prologue
