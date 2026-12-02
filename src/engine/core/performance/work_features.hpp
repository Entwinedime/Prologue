#pragma once

#include <array>
#include <cstddef>
#include <cstdint>
#include <map>
#include <optional>
#include <string>
#include <vector>

#include "core/performance/service_model.hpp"

namespace prologue {

class CoarseGraph;
struct GraphScope;
struct GraphWork;
struct Resource;
struct TensorCopy;
enum class WorkKind;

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

struct WorkFeatures {
    explicit WorkFeatures(std::map<std::string, std::int64_t> parameters = {});
    WorkFeatures(const GraphScope & scope, WorkKind kind);
    WorkFeatures(const TensorCopy & copy, const GraphScope & scope, const Resource & resource);

    std::string phase;
    NamedFeatures axes;
    std::optional<std::int64_t> copy_bytes;
    std::string transport;
};

class WorkCoordinates {
public:
    explicit WorkCoordinates(const CoarseGraph & graph);
    std::size_t index(const GraphWork & work);
    const WorkFeatures & operator[](std::size_t point) const { return points_[point]; }

private:
    const CoarseGraph & graph_;
    std::vector<std::array<std::optional<std::size_t>, 2>> by_scope_;
    std::vector<WorkFeatures> points_;
};

[[nodiscard]] std::optional<WorkDescriptor> describe_work(const CoarseGraph & graph, std::size_t work_index, const DomainContext & context);

} // namespace prologue
