#pragma once

#include <cstddef>
#include <cstdint>
#include <compare>
#include <expected>
#include <functional>
#include <map>
#include <memory>
#include <optional>
#include <set>
#include <span>
#include <string>
#include <string_view>
#include <tuple>
#include <utility>
#include <vector>

#include <nlohmann/json.hpp>

#include "core/graph/graph.hpp"
#include "core/graph/types.hpp"

namespace prologue {

class JsonValue;

// A caller sees a direct child's exported boundary, never its private event numbering.
struct TemplateReference {
    std::size_t event;
    std::optional<std::size_t> child;
    bool imported;

    static TemplateReference read(const nlohmann::json & source);
    nlohmann::json document() const;
};

struct TemplateWork {
    std::size_t resource;
    WorkKind kind;
    TemplateReference start;
    TemplateReference finish;
    std::shared_ptr<const TensorCopy> copy{};
    std::int64_t repeat_count = 1;
};

struct TemplateInterval {
    std::size_t definition;
    std::size_t interval;
};

struct TemplateEdge {
    TemplateReference source;
    TemplateReference target;
    Relation kind;
};

struct TemplatePort {
    std::string name;
    Direction direction;
    PortUse use;
    Relation relation;
    TemplateReference event;
    std::optional<TensorRule> tensor;
    std::optional<StreamWait<TemplateReference>> wait{};
    std::optional<TemplateReference> rendezvous{};

    nlohmann::json operand(const std::map<std::string, Expression> & arguments = {}) const;
    nlohmann::json document() const;
};

struct TemplateInterface {
    std::string role;
    std::string implementation;
    std::set<std::string> parameters;
    std::set<std::string> fixed;
    std::vector<ResourceClass> resources;

    // Imports, exports and named ports address boundary slots; each boundary binds one resource slot.
    std::vector<std::size_t> imports;
    std::vector<std::size_t> exports;
    std::vector<std::size_t> boundaries;
    nlohmann::json ports;

    // Caller-visible reachability is invariant across implementations sharing this interface.
    std::vector<std::pair<std::size_t, std::size_t>> causality;

    static TemplateInterface read(const nlohmann::json & source);
    nlohmann::json document() const;
    bool operator==(const TemplateInterface &) const = default;
};

struct TemplateCall {
    TemplateInterface contract;
    std::map<std::string, Expression> arguments;
    std::vector<TemplateReference> imports;
    std::shared_ptr<const RowCall> row{};

    struct Inputs {
        Parameters parameters;
        std::span<const nlohmann::json> members;
    };
    Inputs bind(const Parameters & parent, std::span<const nlohmann::json> members) const;
};

struct TemplateKvAccess {
    StateAccess access;
    TokenRangeRule rule;
    TemplateReference start;
    TemplateReference finish;
};

struct TemplateSlotAccess {
    std::string field;
    StateAccess access;
    std::string members;
    TemplateReference start;
    TemplateReference finish;
    std::string publication;
};

struct TemplateDefinition {
    std::string role;
    std::string implementation;
    std::set<std::string> parameters;
    std::set<std::string> fixed;
    std::vector<ResourceClass> resources;
    std::vector<std::size_t> events;
    std::vector<std::size_t> imports;
    std::vector<TemplateReference> exports;
    std::vector<TemplateWork> work;
    std::vector<TemplateEdge> edges;
    std::vector<TemplatePort> ports;
    std::vector<TemplateCall> children;
    std::vector<TemplateKvAccess> kv_accesses;
    std::vector<TemplateSlotAccess> slot_accesses;

    static TemplateDefinition read(const nlohmann::json & source);
    static std::shared_ptr<const TemplateDefinition> freeze(TemplateDefinition definition);
    nlohmann::json document() const;
    std::expected<Parameters, nlohmann::json> bind(Parameters arguments, const Parameters & constants) const;

private:
    void validate() const;
};

using SharedTemplateDefinition = std::shared_ptr<const TemplateDefinition>;

// Concrete sites, model constants and aliases are bindings, never part of shared identity.
struct TensorBinding {
    std::string value;
    std::string storage;
    std::int64_t version;
    bool external;

    // A pre-existing allocation may still receive its current value inside this action.
    std::optional<std::vector<std::size_t>> writer;
    std::string buffer;

    nlohmann::json document() const;
};

struct KvBinding {
    std::string pool;
    std::int64_t layer;
    KvSlice slice;

    bool operator==(const KvBinding &) const = default;
};

// Access rules are shared; pool identities and byte placement belong to each invocation.
struct StateBindings {
    std::vector<KvBinding> kv;
    std::vector<std::string> slots;

    static StateBindings read(const nlohmann::json & source);
    nlohmann::json document() const;
    nlohmann::json contract() const;
    bool operator==(const StateBindings &) const = default;
};

struct TemplateGuard {
    std::vector<Expression> branches;
    Expression extents;

    bool evaluate(const Parameters & parameters) const;
    std::set<std::string> variables() const;
    nlohmann::json document() const;
    static TemplateGuard read(const nlohmann::json & source);
};

struct ObservedArguments {
    Parameters parameters;
    std::vector<std::pair<std::int64_t, std::int64_t>> member_extents;

    auto operator<=>(const ObservedArguments &) const = default;
    static ObservedArguments read(nlohmann::json source);
    static ObservedArguments capture(const Parameters & parameters, std::span<const nlohmann::json> members);
    bool matches(const Parameters & arguments, std::span<const nlohmann::json> members) const;
    nlohmann::json document() const;
    nlohmann::json work() const;
};

struct ObservedBranch;

struct TemplateFrame {

    // Implementation selection belongs to this call; the shared caller only specifies its interface.
    std::size_t definition = 0;
    TemplateGuard guard;
    std::string site;
    nlohmann::json bindings;
    Parameters constants;
    std::vector<std::size_t> resources;
    std::vector<std::optional<TensorBinding>> tensors;
    std::vector<TemplateFrame> children;
    StateBindings state;
    std::vector<StateSlot> state_slots;
    std::optional<std::string> state_input;
    std::optional<CommunicationGroup> communication;
    std::set<std::string> allocations{};
    std::vector<ObservedBranch> alternatives;

    nlohmann::json local_document() const;
    nlohmann::json document() const;
    Parameters bind(const TemplateDefinition & body, Parameters arguments) const;
    bool accepts_state(const std::map<std::string, StateBindings> & inputs) const;
    std::map<std::string, StateBindings> state_inputs() const;
};

// A measured alternative qualifies this call only. Its ancestors gain no new whole-action observation.
struct ObservedBranch {
    TemplateFrame frame;
    ObservedArguments input;
};

struct GraphInvocation {
    const Parameters & parameters;
    std::span<const Resource> resources;
    std::shared_ptr<const nlohmann::json> work;
    std::string identity;
    std::shared_ptr<const nlohmann::json> environment;
    const nlohmann::json & domain;
    std::map<std::string, StorageBinding> storage;
    std::map<std::string, std::string> signals{};
    std::map<std::string, std::string> pools{};
    std::map<std::string, StateBindings> state_inputs{};
};

struct TemplateEntry {
    std::string action;
    nlohmann::json condition;
    TemplateFrame frame;

    // Distinct source parameter points qualify selection. Imported actions have no observations in this library.
    std::set<ObservedArguments> observations;
};

// A local implementation carries no caller tensor identities, communication ranks or physical resources.
struct LocalImplementation {
    nlohmann::json contract;
    std::size_t definition;
    TemplateGuard guard;
};

class TemplateLibrary {
public:
    using DefinitionLoader = std::function<SharedTemplateDefinition(const nlohmann::json &)>;

    static TemplateLibrary read(JsonValue body, const nlohmann::json * published_header = nullptr,
                                const DefinitionLoader & load_definition = {});
    nlohmann::json document() const;
    nlohmann::json evidence(const nlohmann::json & measured, const TemplateLibrary & recipient) const;
    TemplateLibrary supplement(const nlohmann::json & demand, const nlohmann::json & evidence) const;
    void join_observation(const TemplateLibrary & observed);
    void validate_observations() const;
    void validate() const;
    TemplateInterface call_interface(const TemplateFrame & frame) const;
    nlohmann::json local_contract(const TemplateFrame & frame, const std::vector<std::size_t> & position) const;
    void collect_local_implementations();
    static void link_local_implementations(std::span<TemplateLibrary *> libraries);

    CoarseGraph instantiate(const TemplateEntry & entry, const GraphInvocation & invocation,
                            std::vector<TemplateInterval> * origins = nullptr) const;

    nlohmann::json domain;
    nlohmann::json local_domain;
    std::vector<Resource> resources;
    std::vector<SharedTemplateDefinition> definitions;
    std::vector<TemplateEntry> entries;
    std::vector<LocalImplementation> implementations;

private:
    static TemplateLibrary decode(JsonValue body, const nlohmann::json * header = nullptr,
                                  const DefinitionLoader & load_definition = {});
    void validate_selection() const;
};

class TemplateLeafImports {
public:
    explicit TemplateLeafImports(TemplateLibrary & target);

    // The adapter binds operation resources; the core preserves resource types and aliasing.
    std::optional<std::size_t> add(SharedTemplateDefinition body, const TemplateEntry & source,
                                   std::span<const std::size_t> resource_bindings);

private:
    TemplateLibrary & target_;
    std::map<nlohmann::json, std::size_t> definitions_;
    std::set<std::tuple<std::string, nlohmann::json, nlohmann::json>> calls_;
};

} // namespace prologue
