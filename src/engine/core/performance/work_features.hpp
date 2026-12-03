#pragma once

#include <array>
#include <cstddef>
#include <cstdint>
#include <map>
#include <optional>
#include <string>
#include <vector>

#include "core/contracts/serving.hpp"
#include "core/performance/service_model.hpp"

namespace prologue {

class CoarseGraph;
struct GraphScope;
struct GraphWork;
struct Resource;
struct TensorCopy;
enum class WorkKind : std::uint8_t;

using PartitionValue = std::variant<std::string, std::int64_t, double, bool>;
using ScopePartition = std::vector<PartitionValue>;

struct PrimitiveStep {
    PrimitiveId primitive;
    ScopePartition partition;
    NamedFeatures features;
};
struct WorkDescriptor {
    // Steps describe same-stream serial service in execution order.
    std::vector<PrimitiveStep> steps;
};
struct DomainContext {
    std::map<std::string, PartitionValue, std::less<>> attributes;
    std::map<std::vector<std::int64_t>, std::string> topology_links;
};

struct CollectiveOperand {
    std::string dtype;
    std::size_t dimensions;
    std::string elements_axis;
    auto operator<=>(const CollectiveOperand &) const = default;
};

struct CollectiveTransport {
    std::string operation;
    std::vector<std::int64_t> members;
    std::vector<std::int64_t> required;
    std::int64_t rank;
    std::string implementation;
    std::map<std::string, std::map<std::string, CollectiveOperand>> ports{};
    CanonicalJson local_implementation{};
    std::optional<std::vector<std::string>> row_axes{};
    auto operator<=>(const CollectiveTransport &) const = default;
};

struct LocalCopyTransport {
    std::string caller;
    std::string implementation;
    std::string direction;
    std::array<std::string, 2> resource;
    auto operator<=>(const LocalCopyTransport &) const = default;
};

struct ExternalService {
    std::string operation;
    struct CpuRoute {
        CanonicalJson channel;
        std::int64_t source;
        std::int64_t target;
        std::string dtype;

        auto operator<=>(const CpuRoute &) const = default;
    };
    std::optional<CpuRoute> cpu{};

    auto operator<=>(const ExternalService &) const = default;
};

using TransportIdentity = std::variant<std::monostate, CollectiveTransport, LocalCopyTransport, ExternalService, CanonicalJson>;

struct WorkFeatures {
    explicit WorkFeatures(std::map<std::string, std::int64_t> parameters = {});
    WorkFeatures(const GraphScope & scope, WorkKind kind);
    WorkFeatures(const TensorCopy & copy, const GraphScope & scope, const Resource & resource);

    std::string phase;
    NamedFeatures axes;
    std::optional<std::int64_t> copy_bytes;
    TransportIdentity transport;
};

class WorkCoordinates {
public:
    explicit WorkCoordinates(const CoarseGraph & graph);
    std::size_t index(const GraphWork & work);
    const WorkFeatures & operator[](std::size_t point) const { return points_[point]; }

private:
    const CoarseGraph & graph_;
    std::vector<std::optional<std::size_t>> by_scope_;
    std::vector<WorkFeatures> points_;
};

[[nodiscard]] std::optional<WorkDescriptor> describe_work(const CoarseGraph & graph, std::size_t work_index, const DomainContext & context);

} // namespace prologue
