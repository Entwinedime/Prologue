#include "core/serving/execution/dependencies.hpp"

#include <algorithm>
#include <iterator>
#include <limits>
#include <tuple>

namespace prologue {
namespace {

Result<std::pair<std::size_t, std::size_t>> interval(const CoarseGraph & graph, std::size_t scope, std::size_t resource) {
    const auto & owner = graph.scopes()[scope];
    if (owner.communication) {
        const auto completion = std::ranges::find_if(owner.ports, [](const auto & port) { return port.rendezvous.has_value(); });
        if (graph.events()[*completion->rendezvous].resource == resource || graph.events()[completion->event].resource == resource)
            return std::pair{*completion->rendezvous, completion->event};
    }
    const auto device = graph.resources()[resource].kind == ResourceKind::Stream;
    const auto enter = owner.port(device ? "device.enter" : "call.enter", Direction::Input);
    if (!enter) return std::unexpected(enter.error());
    const auto leave = owner.port(device ? "device.complete" : "call.return", Direction::Output);
    if (!leave) return std::unexpected(leave.error());
    const auto start = (*enter)->event;
    const auto finish = (*leave)->event;
    if (graph.events()[start].resource != resource || graph.events()[finish].resource != resource)
        return invalid_value("tensor lifetime has no boundary on its declared resource");
    return std::pair{start, finish};
}

using ByteInterval = std::pair<std::int64_t, std::int64_t>;

bool overlaps(ByteInterval a, ByteInterval b) {
    return a.first < b.second && b.first < a.second;
}

void subtract(std::vector<ByteInterval> & intervals, ByteInterval cut) {
    const auto count = intervals.size();
    for (std::size_t i = 0; i < count; ++i) {
        auto & [begin, end] = intervals[i];
        if (!overlaps({begin, end}, cut)) continue;
        if (begin < cut.first && cut.second < end) {
            const auto tail = end;
            end = cut.first;
            intervals.emplace_back(cut.second, tail);
        } else if (begin < cut.first) end = cut.first;
        else begin = std::min(end, cut.second);
    }
    std::erase_if(intervals, [](const auto & interval) { return interval.first == interval.second; });
}

template<class Table, class Key>
auto lookup(const Table & table, const Key & key, std::string_view pointer) -> Result<typename Table::mapped_type> {
    const auto found = table.find(key);
    if (found == table.end()) return std::unexpected(Diagnostic{ErrorCode::invalid_reference, std::string(pointer), "unknown graph binding"});
    return found->second;
}

} // namespace

GraphDependencies::GraphDependencies(KvPool & pool, ResourceService & resources, std::span<const Request> requests, ResourceObserver * observer)
    : pool_(pool), resources_(resources), observer_(observer) {
    for (std::size_t index = 0; index < requests.size(); ++index) requests_.emplace(requests[index].id, index);
}

void GraphDependencies::Contents::prune(const Timeline & timeline) {
    const auto retired = [&](const auto & access) { return !timeline.in_flight(access.finish); };
    std::erase_if(active, retired);
    std::erase_if(latest_writers, retired);
}

bool GraphDependencies::LogicalContents::covers(Interval bytes) const {
    return std::ranges::any_of(initialized, [&](const auto & range) { return range.first <= bytes.first && range.second >= bytes.second; });
}

void GraphDependencies::Contents::dependencies(const Access & access, const Timeline & timeline, std::vector<ExecutionInput> & inputs) const {
    const auto add = [&](const auto & previous) {
        if (overlaps(access.bytes, previous.bytes) && timeline.in_flight(previous.finish))
            inputs.push_back({previous.finish, access.start, Relation::State});
    };
    if (access.write) std::ranges::for_each(active, add);
    else std::ranges::for_each(latest_writers, add);
}

void GraphDependencies::Contents::commit(std::span<const Access> accesses, std::span<const Writer> latest,
                                         std::span<const std::size_t> events, std::uint64_t generation, const Timeline & timeline) {
    prune(timeline);
    // New writes joined the older overlapping writers as WAW dependencies. They now own RAW for those bytes.
    if (!latest.empty()) {
        std::vector<Writer> frontier;
        frontier.reserve(latest_writers.size() + latest.size());
        std::vector<Interval> remaining;
        for (const auto & previous : latest_writers) {
            remaining.assign(1, previous.bytes);
            for (const auto & writer : latest) subtract(remaining, writer.bytes);
            for (const auto & bytes : remaining) frontier.push_back({bytes, previous.finish});
        }
        for (const auto & writer : latest) frontier.push_back({writer.bytes, events[writer.finish]});
        latest_writers.swap(frontier);
    }
    if (!logical || logical->generation != generation) logical = LogicalContents{generation, {}};
    auto & initialized = logical->initialized;
    const auto previous_ranges = initialized.size();
    active.reserve(active.size() + accesses.size());
    for (const auto & access : accesses) {
        active.push_back({access.bytes, access.write, events[access.start], events[access.finish]});
        if (access.write) initialized.push_back(access.bytes);
    }
    if (initialized.size() == previous_ranges) return;
    std::ranges::sort(initialized);
    std::size_t count = 0;
    for (const auto & range : initialized) {
        if (count == 0 || initialized[count - 1].second < range.first) initialized[count++] = range;
        else initialized[count - 1].second = std::max(initialized[count - 1].second, range.second);
    }
    initialized.resize(count);
}

void GraphDependencies::invalidate(const ResourceChanges & changes, const Timeline & timeline) {
    const auto clear = [&](auto it, std::uint64_t generation) {
        auto & contents = it->second;
        if (contents.logical && contents.logical->generation <= generation) contents.logical.reset();
        contents.prune(timeline);
        return !contents.logical && contents.active.empty() ? contents_.erase(it) : std::next(it);
    };
    for (const auto [page, generation] : changes.returned_pages) {
        auto it = contents_.lower_bound({AddressDomain::Kv, page, std::numeric_limits<std::int64_t>::min()});
        while (it != contents_.end() && it->first.domain == AddressDomain::Kv && it->first.unit == page)
            it = clear(it, generation);
    }
    for (const auto [slot, generation] : changes.returned_slots) {
        // Independent field pools may use the same physical ordinal as the shared request slots.
        for (auto it = contents_.lower_bound({AddressDomain::Slot, slot});
             it != contents_.end() && it->first.domain == AddressDomain::Slot && it->first.unit == slot;) {
            if (resources_.request_field(it->first.field)) it = clear(it, generation);
            else ++it;
        }
    }
    for (const auto & [field, slot] : changes.returned_fields) {
        const auto it = contents_.find({AddressDomain::Slot, slot.index, 0, field});
        if (it != contents_.end()) clear(it, slot.generation);
    }
}

Result<std::vector<std::size_t>> GraphDependencies::insert(const CoarseGraph & graph, Timeline & timeline, const GraphTiming & timing,
    const std::map<std::string, GraphDependencies *> & pools, std::optional<ExecutionInput> external_order, std::optional<EventOrder> order) {
    const auto & root = graph.scopes().front();
    const auto enter = root.port("call.enter", Direction::Input);
    if (!enter) return std::unexpected(enter.error());
    const auto entered = (*enter)->event;
    std::set<std::string> exposed;
    for (const auto & port : root.ports) {
        if (port.use == PortUse::Data && port.direction == Direction::Output) exposed.insert(port.tensor->storage);
    }

    struct Pending {
        std::uint64_t generation;
        const Contents * previous;
        std::vector<Access> accesses;
        std::vector<Writer> latest;
    };
    std::map<GraphDependencies *, std::map<Address, Pending>> staged;
    const auto record = [&](GraphDependencies & owner, Address address, std::uint64_t generation, Access access) {
        auto & regions = staged[&owner];
        const auto previous = owner.contents_.find(address);
        const Contents * contents = previous == owner.contents_.end() ? nullptr : &previous->second;
        const auto [entry, _] = regions.try_emplace(std::move(address), Pending{generation, contents, {}, {}});
        entry->second.accesses.push_back(access);
    };

    std::vector<ExecutionInput> inputs;
    using PageKey = std::tuple<std::string, std::string, std::int64_t, std::int64_t>;
    std::map<PageKey, std::vector<KvPageRange>> page_bindings;
    std::map<std::tuple<std::string, std::string, std::string>, std::size_t> state_bindings;
    for (const auto & [_, lease] : observations_) {
        const auto event = timeline.trace_id(lease);
        if (!event) return std::unexpected(event.error());
        inputs.push_back({*event, entered, Relation::Observation});
    }
    for (const auto & port : root.ports) {
        if (port.use != PortUse::Signal) continue;
        std::optional<LeaseId> producer;
        for (const auto & [_, owner] : pools) {
            if ((producer = owner->signal(port.signal))) break;
        }
        if (port.direction == Direction::Input) {
            if (!producer) return invalid_value("completion signal has no live producer: " + port.signal);
            const auto event = timeline.trace_id(*producer);
            if (!event) return std::unexpected(event.error());
            inputs.push_back({*event, port.event, Relation::Signal});
        } else if (producer) return invalid_value("completion signal generation was already published: " + port.signal);
    }
    for (std::size_t scope = 0; scope < graph.scopes().size(); ++scope) {
        const auto & node = graph.scopes()[scope];
        for (const auto & port : node.ports) {
            if (port.use != PortUse::Data) continue;
            const auto & tensor = *port.tensor;
            if (std::ranges::find(tensor.shape, 0) != tensor.shape.end()) continue;
            if (tensor.allocation && !exposed.contains(tensor.storage)) continue;
            const Address address{AddressDomain::Tensor, 0, 0, tensor.storage};
            const auto resource = graph.events()[port.event].resource;
            if (port.direction == Direction::Input) {
                const auto lifetime = interval(graph, scope, resource);
                if (!lifetime) return std::unexpected(lifetime.error());
                record(*this, address, 0, {{0, 1}, false, port.event, lifetime->second});
                if (!tensor.writer) {
                    const auto producer = values_.find(tensor.storage);
                    if (producer == values_.end() || producer->second.first != tensor.version)
                        return invalid_value("no producer for target input " + node.info.site + ":" + port.name);
                    const auto event = timeline.trace_id(producer->second.second);
                    if (!event) return std::unexpected(event.error());
                    inputs.push_back({*event, port.event, Relation::Data});
                }
            }
            if (tensor.writer) {
                const auto lifetime = interval(graph, *tensor.writer, resource);
                if (!lifetime) return std::unexpected(lifetime.error());
                record(*this, address, 0, {{0, 1}, true, lifetime->first, lifetime->second});
            }
        }
        for (const auto & access : node.slot_accesses) {
            const auto target = lookup(pools, access.value.pool, "/pool");
            if (!target) return std::unexpected(target.error());
            auto & owner = **target;
            for (const auto & request : access.value.requests) {
                const auto id = lookup(owner.requests_, request, "/request");
                if (!id) return std::unexpected(id.error());
                const auto lease = owner.resources_.slot(access.value.field, *id);
                if (!lease) return std::unexpected(lease.error());
                record(owner, {AddressDomain::Slot, lease->slot, 0, access.value.field}, lease->generation,
                       {{0, 1}, access.value.access == StateAccess::Write, access.start, access.finish});
                if (observer_) state_bindings.try_emplace({access.value.pool, access.value.field, request}, lease->slot);
            }
        }
        for (const auto & access : node.kv_accesses) {
            const auto target = lookup(pools, access.value.pool, "/pool");
            if (!target) return std::unexpected(target.error());
            auto & owner = **target;
            for (const auto & region : access.value.regions) {
                const PageKey key{access.value.pool, region.request, region.begin, region.end};
                auto mapping = page_bindings.find(key);
                if (mapping == page_bindings.end()) {
                    const auto request = lookup(owner.requests_, region.request, "/request");
                    if (!request) return std::unexpected(request.error());
                    auto ranges = owner.pool_.ranges(*request, region.begin, region.end);
                    if (!ranges) return std::unexpected(std::move(ranges.error()));
                    mapping = page_bindings.emplace(key, *std::move(ranges)).first;
                }
                for (const auto & range : mapping->second) {
                    const auto bytes = access.value.slice.ranges(range.begin, range.end);
                    if (!bytes) return std::unexpected(bytes.error());
                    for (const auto & [begin, end] : *bytes) {
                        record(owner, {AddressDomain::Kv, range.page, access.value.layer}, range.generation,
                               {{begin, end}, access.value.access == StateAccess::Write, access.start, access.finish});
                    }
                }
            }
        }
    }

    std::vector<std::vector<std::size_t>> predecessors;
    std::map<std::size_t, std::vector<bool>> preceding;
    const auto reaches = [&](std::size_t start) -> const std::vector<bool> & {
        const auto [entry, added] = preceding.try_emplace(start, graph.events().size());
        auto & seen = entry->second;
        if (!added) return seen;
        if (predecessors.empty()) {
            predecessors.resize(graph.events().size());
            for (const auto & edge : graph.edges()) predecessors[edge.target].push_back(edge.source);
            for (const auto & work : graph.work()) predecessors[work.finish].push_back(work.start);
        }
        std::vector<std::size_t> stack{start};
        seen[start] = true;
        while (!stack.empty()) {
            const auto event = stack.back();
            stack.pop_back();
            for (const auto previous : predecessors[event]) {
                if (seen[previous]) continue;
                seen[previous] = true;
                stack.push_back(previous);
            }
        }
        return seen;
    };

    for (auto & [_, regions] : staged) {
        for (auto & [address, pending] : regions) {
            auto & accesses = pending.accesses;
            std::ranges::sort(accesses);
            const auto duplicate = std::ranges::unique(accesses);
            accesses.erase(duplicate.begin(), duplicate.end());
            const auto * previous = pending.previous;
            const auto * logical = previous && previous->logical && previous->logical->generation == pending.generation
                ? &*previous->logical : nullptr;
            auto writes = accesses | std::views::filter(&Access::write);
            std::vector<Interval> newest;
            for (const auto & write : writes) {
                newest.assign(1, write.bytes);
                for (const auto & later : writes) {
                    if (write.finish != later.finish && overlaps(write.bytes, later.bytes) && reaches(later.start)[write.finish])
                        subtract(newest, later.bytes);
                }
                for (const auto & bytes : newest) pending.latest.push_back({bytes, write.finish});
            }
            for (const auto & access : accesses) {
                if (!access.write && address.domain != AddressDomain::Tensor && !(logical && logical->covers(access.bytes))) {
                    const auto & ancestors = reaches(access.start);
                    std::vector<Interval> initialized = logical ? logical->initialized : std::vector<Interval>{};
                    for (const auto & write : accesses) {
                        if (write.write && ancestors[write.finish]) initialized.push_back(write.bytes);
                    }
                    std::ranges::sort(initialized);
                    auto covered = access.bytes.first;
                    for (const auto & [begin, end] : initialized) {
                        if (begin > covered) break;
                        covered = std::max(covered, end);
                    }
                    if (covered < access.bytes.second)
                        return invalid_value("state read at boundary " + std::to_string(access.start)
                            + " has no causally preceding write for its full range");
                }
                if (previous) previous->dependencies(access, timeline, inputs);
            }
        }
    }

    const auto input_key = [](const auto & input) { return std::tuple{input.source, input.target, input.relation}; };
    std::ranges::sort(inputs, {}, input_key);
    const auto duplicates = std::ranges::unique(inputs, {}, input_key);
    inputs.erase(duplicates.begin(), duplicates.end());
    if (external_order) inputs.insert(inputs.begin(), *external_order);
    auto events = timeline.insert(graph, timing, inputs, order);
    if (!events) return events;
    for (const auto & [_, lease] : observations_)
        if (auto released = timeline.release(lease); !released) return std::unexpected(released.error());
    observations_.clear();

    if (observer_) {
        for (const auto & [key, ranges] : page_bindings) {
            const auto & [pool, request, begin, end] = key;
            const auto & owner = *pools.find(pool)->second;
            const auto slot = (**owner.pool_.residence(owner.requests_.find(request)->second)).slot->slot;
            observer_->bound((*events)[entered], pool, request, slot, begin, ranges);
        }
        for (const auto & [key, slot] : state_bindings) {
            const auto & [pool, field, request] = key;
            observer_->state_bound((*events)[entered], pool, field, request, slot);
        }
    }
    for (auto & [owner, regions] : staged) {
        for (auto & [address, pending] : regions) {
            for (const auto & access : pending.accesses) {
                if (auto held = timeline.pin_in_flight_state((*events)[access.finish]); !held) return std::unexpected(held.error());
            }
            owner->contents_[address].commit(pending.accesses, pending.latest, *events, pending.generation, timeline);
        }
    }
    for (std::size_t index = 0; index < root.ports.size(); ++index) {
        const auto & port = root.ports[index];
        if (port.direction != Direction::Output) continue;
        if (port.use == PortUse::Signal) {
            auto lease = timeline.acquire((*events)[port.event], LeaseOwnerKind::observation_producer, index);
            if (!lease) return std::unexpected(lease.error());
            signals_.emplace(port.signal, *lease);
        }
        if (port.use == PortUse::Data && port.tensor->writer) {
            if (auto previous = values_.find(port.tensor->storage); previous != values_.end()) {
                if (auto released = timeline.release(previous->second.second); !released) return std::unexpected(released.error());
            }
            auto lease = timeline.acquire((*events)[port.event], LeaseOwnerKind::observation_producer, index);
            if (!lease) return std::unexpected(lease.error());
            values_.insert_or_assign(port.tensor->storage, std::pair{port.tensor->version, *lease});
        }
    }
    return events;
}

std::optional<LeaseId> GraphDependencies::signal(const std::string & name) const {
    const auto found = signals_.find(name);
    return found == signals_.end() ? std::nullopt : std::optional(found->second);
}

Result<void> GraphDependencies::observe_completion(std::size_t event, Timeline & timeline) {
    if (observations_.contains(event)) return {};
    const auto owner = reinterpret_cast<std::uintptr_t>(this);
    auto lease = timeline.acquire(event, LeaseOwnerKind::unconsumed_observation, owner);
    if (!lease) return std::unexpected(lease.error());
    observations_.emplace(event, *lease);
    return {};
}

Result<void> GraphDependencies::prune(std::span<const std::string_view> sorted_bindings, Timeline & timeline) {
    const auto unbound = [&](std::string_view name) { return !std::ranges::binary_search(sorted_bindings, name); };
    for (auto it = values_.begin(); it != values_.end();) {
        if (!unbound(it->first)) { ++it; continue; }
        if (auto released = timeline.release(it->second.second); !released) return released;
        it = values_.erase(it);
    }
    for (auto it = signals_.begin(); it != signals_.end();) {
        if (!unbound(it->first)) { ++it; continue; }
        if (auto released = timeline.release(it->second); !released) return released;
        it = signals_.erase(it);
    }
    for (auto it = contents_.lower_bound({AddressDomain::Tensor, 0});
         it != contents_.end() && it->first.domain == AddressDomain::Tensor;) {
        it->second.prune(timeline);
        if (it->second.active.empty() && unbound(it->first.field)) it = contents_.erase(it);
        else ++it;
    }
    return {};
}

} // namespace prologue
