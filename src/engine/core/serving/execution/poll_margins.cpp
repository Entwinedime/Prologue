#include "core/serving/execution/poll_margins.hpp"

#include <tuple>
#include <utility>

#include "core/contracts/checked_duration.hpp"

namespace prologue {
namespace {

constexpr std::array<std::string_view, 3> gate_names{"input", "completed", "pd_ready"};

bool first_witness(const MarginWitness & first, const MarginWitness & second) {
    return std::tie(first.poll_action_id, first.readiness_id) < std::tie(second.poll_action_id, second.readiness_id);
}

void record_miss(GateMargins & summary, MarginWitness witness) {
    auto & best = summary.miss_max_negative;
    if (!best || witness.margin_ns > best->margin_ns ||
        (witness.margin_ns == best->margin_ns && first_witness(witness, *best)))
        best = std::move(witness);
}

} // namespace

StructuredValue MarginWitness::document() const {
    return {{"poll_action_id", poll_action_id}, {"readiness_id", readiness_id},
        {"gate", gate_names[std::to_underlying(gate)]}, {"poll_ns", poll_ns}, {"ready_ns", ready_ns},
        {"margin_ns", margin_ns}, {"pending_count", pending_count}};
}

Result<bool> PollMargins::poll(PollGate gate, PollMode mode, std::int64_t action_id, PollPosition at,
                               std::span<const PollCandidate> candidates, std::int64_t additional_unready) {
    const auto index = std::to_underlying(gate);
    auto & summary = margins_[index];
    if (additional_unready < 0 || std::cmp_greater(candidates.size(), INT64_MAX - additional_unready))
        return invalid_value("too many readiness candidates");
    auto polls = checked_add(summary.poll_count, 1, "/poll_margins/poll_count");
    if (!polls) return std::unexpected(std::move(polls.error()));
    std::int64_t unready = additional_unready;
    const PollCandidate * visible = nullptr;
    const PollCandidate * target = nullptr;
    const auto prefer = [](const PollCandidate & a, const PollCandidate & b) {
        if (a.ready_lower_bound && b.ready_lower_bound)
            return std::tie(a.ready_lower_bound, a.readiness_id) < std::tie(b.ready_lower_bound, b.readiness_id);
        if (a.ready_lower_bound.has_value() != b.ready_lower_bound.has_value()) return a.ready_lower_bound.has_value();
        return a.readiness_id < b.readiness_id;
    };
    for (const auto & candidate : candidates) {
        if (candidate.committed && *candidate.committed <= at) {
            if (!visible || (candidate.committed->ns == visible->committed->ns
                    ? candidate.readiness_id < visible->readiness_id
                    : (mode == PollMode::all ? candidate.committed->ns > visible->committed->ns
                                             : candidate.committed->ns < visible->committed->ns)))
                visible = &candidate;
        } else {
            ++unready;
            if ((candidate.ready_lower_bound || candidate.protocol_next) && (!target || prefer(candidate, *target)))
                target = &candidate;
        }
    }
    const bool ready = mode == PollMode::all ? unready == 0 : visible != nullptr;
    if (ready && visible) {
        const auto margin = checked_sub(at.ns, visible->committed->ns, "/poll_margins/margin_ns");
        if (!margin) return std::unexpected(margin.error());
        MarginWitness witness{action_id, std::string(visible->readiness_id), gate, at.ns, visible->committed->ns, *margin, unready};
        auto & best = summary.ready_min_nonnegative;
        if (!best || *margin < best->margin_ns || (*margin == best->margin_ns && first_witness(witness, *best)))
            best = std::move(witness);
        if (*margin == 0) ++summary.exact_ties;
    } else if (!ready && target) {
        auto & retained = pending_[index];
        if (target->committed) {
            const auto margin = checked_sub(at.ns, target->committed->ns, "/poll_margins/margin_ns");
            if (!margin) return std::unexpected(margin.error());
            retained.erase(std::string(target->readiness_id));
            if (*margin < 0)
                record_miss(summary, {action_id, std::string(target->readiness_id), gate, at.ns,
                    target->committed->ns, *margin, unready});
        } else {
            auto [where, inserted] = retained.try_emplace(std::string(target->readiness_id), Pending{at, action_id, unready});
            auto & previous = where->second;
            if (!inserted && (at.ns > previous.at.ns || (at.ns == previous.at.ns && action_id < previous.action_id)))
                previous = {at, action_id, unready};
        }
    }
    summary.poll_count = *polls;
    return ready;
}

Result<void> PollMargins::commit(PollGate gate, std::string_view readiness_id, PollPosition at) {
    const auto index = std::to_underlying(gate);
    auto & owners = pending_[index];
    const auto found = owners.find(readiness_id);
    if (found == owners.end()) return {};
    const auto & poll = found->second;
    const auto margin = checked_sub(poll.at.ns, at.ns, "/poll_margins/margin_ns");
    if (!margin) return std::unexpected(margin.error());
    if (*margin < 0)
        record_miss(margins_[index], {poll.action_id, found->first, gate, poll.at.ns, at.ns, *margin, poll.pending_count});
    owners.erase(found);
    return {};
}

void PollMargins::watch(std::size_t event, PollGate gate, std::string_view readiness_id) {
    watched_[event].emplace(gate, readiness_id);
}

Result<void> PollMargins::complete(std::size_t event, PollPosition at) {
    const auto watched = watched_.extract(event);
    if (watched.empty()) return {};
    for (const auto & [gate, readiness] : watched.mapped()) {
        if (auto result = commit(gate, readiness, at); !result) return result;
    }
    return {};
}

std::array<GateMargins, 3> PollMargins::snapshot() const {
    auto snapshot = margins_;
    for (std::size_t index = 0; index < snapshot.size(); ++index)
        snapshot[index].terminal_pending_count = pending_[index].size();
    return snapshot;
}

StructuredValue PollMargins::document() const {
    auto rows = StructuredValue::array();
    const auto margins = snapshot();
    for (std::size_t index = 0; index < margins.size(); ++index) {
        const auto & row = margins[index];
        rows.push_back({{"gate", gate_names[index]},
            {"ready_min_nonnegative", row.ready_min_nonnegative ? row.ready_min_nonnegative->document() : nullptr},
            {"miss_max_negative", row.miss_max_negative ? row.miss_max_negative->document() : nullptr},
            {"poll_count", row.poll_count}, {"exact_ties", row.exact_ties},
            {"terminal_pending_count", wire_ordinal(row.terminal_pending_count)}});
    }
    return {{"by_gate", std::move(rows)}};
}

void PollMargins::clear() {
    watched_.clear();
    for (auto & gate : pending_) gate.clear();
    margins_ = {};
}

} // namespace prologue
