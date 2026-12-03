#pragma once

#include <cstddef>
#include <cstdint>
#include <map>
#include <memory>
#include <optional>
#include <string>
#include <string_view>
#include <vector>

#include <nlohmann/json_fwd.hpp>

#include "core/contracts/expression.hpp"
#include "core/graph/state.hpp"

namespace prologue {

enum class ResourceKind : std::uint8_t { Thread, Stream, Service };
enum class WorkKind { Host, Device, Transfer, Communication, Collective, Wait, Boundary };
enum class Relation : std::uint8_t { Order, Submission, Data, Signal, Control, State, Communication, Observation };
enum class Direction : std::uint8_t { Input, Output };
enum class PortUse : std::uint8_t { Control, Data, Metadata, Signal };

// Snapshot accepted commands on the peer stream; host queueing and device submission can finish later.
template <class Boundary> struct StreamWait {
    std::size_t resource;
    Boundary begin;
};

ResourceKind resource_kind(std::string_view name);
std::string_view resource_name(ResourceKind kind);
WorkKind work_kind(std::string_view name);
std::string_view work_name(WorkKind kind);
Relation relation_kind(std::string_view name);
std::string_view relation_name(Relation kind);
Direction direction_kind(std::string_view name);
std::string_view direction_name(Direction direction);
PortUse port_use(std::string_view name);
std::string_view port_use_name(PortUse use);

struct PayloadAgreement {
    std::string port;
    Direction direction;
    bool shape;

    bool operator==(const PayloadAgreement &) const = default;
};

struct PeerRows {
    std::vector<std::int64_t> send;
    std::vector<std::int64_t> receive;

};

// Participants declare dependencies and any observed tensor fields that must agree across peers.
struct CommunicationGroup {
    std::string channel;
    std::string operation;
    std::vector<std::int64_t> members;
    std::vector<std::int64_t> required;
    std::int64_t rank;
    std::size_t order;
    std::vector<PayloadAgreement> agreements{};
    bool ordered_service = false;
    std::optional<PeerRows> peer_rows{};

    void bind_rows(PeerRows rows);
    void validate() const;
};

struct ResourceClass {
    ResourceKind kind;
    std::string role;
    bool serial;

    bool operator==(const ResourceClass &) const = default;
};

struct Resource : ResourceClass {
    std::int64_t rank;
    std::string identity;
    std::optional<std::string> binding{};

    bool operator==(const Resource &) const = default;

};

// Actual geometry is evidence; a rule is a separate declaration for template construction.
struct TensorLayout {
    std::string dtype;
    std::vector<std::int64_t> shape;

    bool operator==(const TensorLayout &) const = default;
};

struct TensorRule {
    std::string dtype;
    std::vector<Expression> shape;
    std::shared_ptr<const RowPacking> packing{};

    TensorLayout evaluate(const Parameters & parameters) const;
};

// The observed operand belongs to the service. It need not cross the scheduling boundary.
struct TensorCopy {
    std::string operand;
    TensorRule tensor;
    std::int64_t element_bytes;
    std::string caller;
    std::string implementation;
    std::string direction;

    std::int64_t bytes(const Parameters & parameters) const;
};

struct StorageBinding {
    std::string identity;
    std::int64_t version;
};

struct ScopeInfo {
    ScopeInfo() = default;
    ScopeInfo(std::optional<std::size_t> parent, std::string role, std::string site,
              std::string implementation, Parameters parameters, Parameters constants,
              std::map<std::string, Expression> arguments, std::shared_ptr<const nlohmann::json> work,
              nlohmann::json bindings, std::vector<Expression> guards, std::shared_ptr<const RowCall> row_call = {});


    std::optional<std::size_t> parent;
    std::string role;
    std::string site;
    std::string implementation;
    Parameters parameters;
    Parameters constants;
    std::map<std::string, Expression> arguments;
    std::shared_ptr<const nlohmann::json> work;
    std::shared_ptr<const nlohmann::json> bindings;
    std::vector<Expression> guards{};
    std::shared_ptr<const RowCall> row_call{};

    bool admits_row_of(const ScopeInfo & source, std::size_t member, std::string_view request) const;

};

struct PackedRows {
    std::shared_ptr<const RowPacking> rule;
    std::vector<PackedSlice> slices;
};

struct TensorObservation {
    std::string value;
    std::string storage;
    std::int64_t version;
    std::string dtype;
    std::vector<std::int64_t> shape;
    std::optional<std::vector<Expression>> shape_rule;
    std::optional<std::size_t> writer{};

    // Mutation changes the writer, never the allocation's owner.
    std::optional<std::size_t> allocation{};

    // An adapter-declared persistent storage owner, independent of the observing callsite.
    std::string buffer{};

    std::shared_ptr<const PackedRows> packing{};

    void bind_rows(const std::shared_ptr<const RowPacking> & rule, std::span<const TokenMember> members,
                   const Parameters & parameters);
};

} // namespace prologue
