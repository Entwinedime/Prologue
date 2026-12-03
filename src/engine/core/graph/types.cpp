#include "core/graph/types.hpp"

#include <tuple>

#include <algorithm>
#include <array>
#include <set>
#include <stdexcept>
#include <utility>

namespace prologue {
namespace {

constexpr std::array<std::string_view, 3> resource_names{ "thread", "stream", "service" };
constexpr std::array<std::string_view, 7> work_names{ "host", "device", "transfer", "communication", "collective", "wait", "boundary" };
constexpr std::array<std::string_view, 8> relation_names{ "order", "submission", "data", "signal", "control", "state", "communication", "observation" };
constexpr std::array<std::string_view, 2> direction_names{ "input", "output" };
constexpr std::array<std::string_view, 4> port_use_names{ "control", "data", "metadata", "signal" };

template <class Kind, std::size_t Size> Kind read_kind(std::string_view name, const std::array<std::string_view, Size> & names) {
    const auto found = std::ranges::find(names, name);
    if (found == names.end()) throw std::invalid_argument("unknown graph kind: " + std::string(name));
    return static_cast<Kind>(found - names.begin());
}

std::vector<std::int64_t> communicating_peers(const CommunicationGroup & group, const PeerRows & rows) {
    std::vector<std::int64_t> result;
    for (std::size_t peer = 0; peer < group.members.size(); ++peer) {
        const auto sent = rows.send[peer], received = rows.receive[peer];
        if (group.members[peer] == group.rank || sent || received) result.push_back(group.members[peer]);
    }
    return result;
}
} // namespace

ResourceKind resource_kind(std::string_view name) { return read_kind<ResourceKind>(name, resource_names); }
std::string_view resource_name(ResourceKind kind) { return resource_names.at(static_cast<std::size_t>(kind)); }
WorkKind work_kind(std::string_view name) { return read_kind<WorkKind>(name, work_names); }
std::string_view work_name(WorkKind kind) { return work_names.at(static_cast<std::size_t>(kind)); }
Relation relation_kind(std::string_view name) { return read_kind<Relation>(name, relation_names); }
std::string_view relation_name(Relation kind) { return relation_names.at(static_cast<std::size_t>(kind)); }
Direction direction_kind(std::string_view name) { return read_kind<Direction>(name, direction_names); }
std::string_view direction_name(Direction direction) { return direction_names.at(static_cast<std::size_t>(direction)); }
PortUse port_use(std::string_view name) { return read_kind<PortUse>(name, port_use_names); }
std::string_view port_use_name(PortUse use) { return port_use_names.at(static_cast<std::size_t>(use)); }

std::strong_ordering PrimitiveStepSpec::operator<=>(const PrimitiveStepSpec & other) const {
    if (const auto order = primitive <=> other.primitive; order != 0) return order;
    const auto compare = [](const auto & left, const auto & right) {
        if (const auto order = left.first <=> right.first; order != 0) return order;
        const auto & a = left.second;
        const auto & b = right.second;
        if (const auto order = a.index() <=> b.index(); order != 0) return order;
        return std::visit([&](const auto & value) { return std::strong_order(value, std::get<std::decay_t<decltype(value)>>(b)); }, a);
    };

    if (const auto order = std::lexicographical_compare_three_way(partition.begin(), partition.end(), other.partition.begin(), other.partition.end(), compare);
        order != 0)
        return order;
    return features <=> other.features;
}

bool PrimitiveStepSpec::operator==(const PrimitiveStepSpec & other) const { return (*this <=> other) == 0; }

std::strong_ordering TensorRule::operator<=>(const TensorRule & other) const {
    if (const auto order = std::tie(dtype, shape) <=> std::tie(other.dtype, other.shape); order != 0) return order;
    if (packing && other.packing) return *packing <=> *other.packing;
    return bool(packing) <=> bool(other.packing);
}

bool TensorRule::operator==(const TensorRule & other) const { return (*this <=> other) == 0; }

TensorRule TensorRule::substitute(const std::map<std::string, Expression> & arguments) const {
    auto result = *this;
    for (auto & dimension : result.shape) dimension = dimension.substitute(arguments);
    if (packing) {
        auto rule = *packing;
        rule.member_count = rule.member_count.substitute(arguments);
        rule.row_extent = rule.row_extent.substitute(arguments);
        result.packing = std::make_shared<const RowPacking>(std::move(rule));
    }
    return result;
}

TensorLayout TensorRule::evaluate(const Parameters & parameters) const {
    TensorLayout result{ dtype, {} };
    for (const auto & expression : shape) {
        const auto dimension = expression.evaluate(parameters);
        if (dimension < 0) throw std::invalid_argument("tensor rule produces a negative dimension");
        result.shape.push_back(dimension);
    }
    return result;
}

std::int64_t TensorCopy::bytes(const Parameters & parameters) const {
    auto size = element_bytes;
    for (const auto extent : tensor.evaluate(parameters).shape) {
        if (__builtin_mul_overflow(size, extent, &size)) throw std::overflow_error("copy operand byte extent exceeds the supported range");
    }
    return size;
}

ScopeInfo::ScopeInfo(std::optional<std::size_t> parent_id, std::string scope_role, std::string scope_site, std::string scope_implementation,
                     Parameters observed_parameters, Parameters fixed_parameters, std::map<std::string, Expression> scope_arguments,
                     std::shared_ptr<const ScopeWork> scope_work, std::shared_ptr<const ScopeBindings> native_bindings, std::vector<Expression> scope_guards,
                     std::shared_ptr<const RowCall> row)
    : parent(parent_id),
      role(std::move(scope_role)),
      site(std::move(scope_site)),
      implementation(std::move(scope_implementation)),
      parameters(std::move(observed_parameters)),
      constants(std::move(fixed_parameters)),
      arguments(std::move(scope_arguments)),
      work(std::move(scope_work)),
      bindings(std::move(native_bindings)),
      guards(std::move(scope_guards)),
      row_call(std::move(row)) {}

bool ScopeInfo::admits_row_of(const ScopeInfo & source, std::size_t member, std::string_view request) const {
    const auto members = work->admitted_members();
    const auto source_members = source.work->admitted_members();
    return members.size() == 1 && member < source_members.size() && members.front() == source_members[member] && members.front().id == request;
}

void TensorObservation::bind_rows(const std::shared_ptr<const RowPacking> & rule, std::span<const BatchMember> members, const Parameters & parameters) {
    packing = std::make_shared<const PackedRows>(rule, rule->bind(members, parameters, shape));
}

void CommunicationGroup::bind_rows(PeerRows rows) {
    required = communicating_peers(*this, rows);
    peer_rows = std::move(rows);
}

void CommunicationGroup::validate() const {
    const std::set<std::int64_t> participants(members.begin(), members.end());
    const std::set<std::int64_t> dependencies(required.begin(), required.end());
    if (channel.empty() || operation.empty() || participants.empty() || participants.size() != members.size() || *participants.begin() < 0
        || !participants.contains(rank) || dependencies.size() != required.size() || !std::ranges::includes(participants, dependencies))
        throw std::invalid_argument("invalid communication participant contract");
}
} // namespace prologue
