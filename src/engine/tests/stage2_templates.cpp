#include "core/legacy/result_bridge.hpp"
#include "adapters/sglang/templates.hpp"
#include "pbt_seed.hpp"
#include "core/templates/library.hpp"
#include "core/templates/guard.hpp"
#include "core/templates/selection.hpp"

#include <algorithm>
#include <array>
#include <iostream>
#include <cstddef>
#include <limits>
#include <set>
#include <source_location>
#include <stdexcept>
#include <string>
#include <vector>

namespace {

using namespace prologue;
using Json = StructuredValue;

void require(bool condition, const std::source_location location = std::source_location::current()) {
    if (!condition) throw std::runtime_error("Stage 2 template fixture assertion failed at line " + std::to_string(location.line()));
}

TemplateReference endpoint(std::size_t event) { return LocalEventRef{event}; }
TemplateReference exported(std::size_t event) { return ChildExportRef{event, 0}; }

TemplateDefinition leaf(bool ordered) {
    TemplateDefinition body;
    body.role = "query";
    body.implementation = "fixture";
    body.resources = {{ResourceKind::Thread, "control", true}};
    body.events = {0, 0, 0, 0};
    body.ports = {
        {"i", Direction::Input, PortUse::Control, Relation::Control, endpoint(0), {}},
        {"i", Direction::Output, PortUse::Control, Relation::Control, endpoint(0), {}},
        {"a", Direction::Output, PortUse::Control, Relation::Control, endpoint(1), {}},
        {"b", Direction::Output, PortUse::Control, Relation::Control, endpoint(2), {}},
        {"x", Direction::Input, PortUse::Control, Relation::Control, endpoint(3), {}},
    };
    body.exports = {endpoint(1), endpoint(2)};
    body.edges = {{endpoint(0), endpoint(1), Relation::Control},
                  {endpoint(ordered ? 1 : 0), endpoint(2), Relation::Control},
                  {endpoint(2), endpoint(3), Relation::Control}};
    return body;
}

TemplateFrame frame(std::size_t definition, std::size_t ports) {
    TemplateFrame result;
    result.definition = definition;
    result.bindings = Json::object();
    result.resources = {0};
    result.tensors.resize(ports);
    result.guard.extents = unwrap_or_throw(Expression::parse(1));
    return result;
}

void four_way(TemplateLibrary & library, const TemplateFrame & binding) {
    const auto preimage = unwrap_or_throw(library.interface_preimage(binding));
    require(preimage.size() == 9 && preimage.at("boundary_aliases").size() >= 1);
    const std::vector<std::vector<std::size_t>> edges{{1}, {2}, {3}, {}};
    const auto & body = *library.definitions.at(binding.definition);
    const auto & closure = preimage.at("causality");
    for (const auto & port : body.ports) {
        std::set<std::size_t> reached;
        auto pending = edges.at(std::get<LocalEventRef>(port.event).event);
        while (!pending.empty()) {
            const auto next = pending.back();
            pending.pop_back();
            if (!reached.insert(next).second) continue;
            for (const auto successor : edges.at(next)) pending.push_back(successor);
        }
        for (const auto & peer : body.ports) {
            const Json pair{{"from_boundary", Json{{"name", port.name}, {"direction", direction_name(port.direction)}}},
                            {"to_boundary", Json{{"name", peer.name}, {"direction", direction_name(peer.direction)}}}};
            bool actual = false;
            for (const auto & row : closure) actual |= row == pair;
            require(actual == reached.contains(std::get<LocalEventRef>(peer.event).event));
        }
    }
}

void composition(TemplateLibrary & library, std::size_t child, bool cyclic, bool missing = false) {
    auto bound = frame(child, 5);
    auto contract = unwrap_or_throw(library.call_interface(bound));
    if (missing) {
        contract.boundaries.push_back(0);
        contract.causality.emplace_back(contract.boundaries.size() - 1, 0);
    }
    TemplateDefinition parent;
    parent.role = "query";
    parent.implementation = "fixture";
    parent.resources = {{ResourceKind::Thread, "control", true}};
    parent.children.push_back({std::move(contract), {}, {}});
    parent.exports = {exported(0), exported(1)};
    parent.edges = {{exported(1), exported(0), Relation::Control}};
    const auto index = library.definitions.size();
    library.definitions.push_back(unwrap_or_throw(TemplateDefinition::freeze(std::move(parent))));
    auto caller = frame(index, 0);
    caller.children.push_back(std::move(bound));
    try {
        unwrap_or_throw(library.call_interface(caller));
    } catch (const DiagnosticError & failure) {
        require((cyclic && failure.diagnostic().code() == ErrorCode::cycle)
                || (missing && failure.diagnostic().code() == ErrorCode::invalid_reference));
        return;
    }
    require(!cyclic && !missing);
}

void guards_and_permissions() {
    const auto x_equals_y = unwrap_or_throw(Expression::parse(Json::array({"eq", "x", "y"})));
    const auto sum_one = unwrap_or_throw(Expression::parse(Json::array({"eq", Json::array({"add", "x", "y"}), 1})));
    const auto unconstrained = unwrap_or_throw(Expression::parse(1));
    const auto x_one = unwrap_or_throw(Expression::parse(Json::array({"eq", "x", 1})));
    const auto same = [](const Parameters &) { return true; };
    const auto compare = [](const Parameters & point) { return point.at("x") == 1; };
    require(prove_overlap(x_equals_y, sum_one, {{"x", {0, 1}}, {"y", {0, 1}}}, same, 0).value().result
            == GuardOverlap::disjoint);
    require(prove_overlap(x_one, unconstrained, {{"x", {0, 1024}}}, compare, 1).value().result
            == GuardOverlap::equivalent);
    const auto conflict = prove_overlap(unconstrained, unconstrained, {{"x", {0, 1024}}}, compare, 1);
    require(conflict && conflict->result == GuardOverlap::ambiguous_template && conflict->witness->at("x") == 0);
    require(prove_overlap(unconstrained, unconstrained, {{"x", {0, 1024}}}, same, 1).value().result
            == GuardOverlap::unproven_template);
    const auto nonlinear = require_linear_guard(Json::array({"eq", Json::array({"mul", "x", "y"}), 1}));
    require(!nonlinear && nonlinear.error().code() == ErrorCode::invalid_value);

    const std::set read{StateAccess::Read};
    const std::set write{StateAccess::Write};
    const std::set both{StateAccess::Read, StateAccess::Write};
    const auto delegated = unwrap_or_throw(RebindingCertificate{read}.attenuate(read, both, both));
    require(delegated == read);
    try {
        unwrap_or_throw(RebindingCertificate{write}.attenuate(write, delegated, both));
        throw std::runtime_error("delegated read was escalated to write");
    } catch (const DiagnosticError & failure) {
        require(failure.diagnostic().code() == ErrorCode::unauthorized_rebinding);
    }
}

void semantic_overlap() {
    TemplateLibrary library;
    library.domain = {{"framework", "sglang"}};
    library.resources = {{{ResourceKind::Thread, "control", true}, 0, "fixture"}};
    TemplateDefinition body;
    body.role = "output_skip";
    body.implementation = "fixture";
    body.parameters = {"x"};
    body.resources = {{ResourceKind::Thread, "control", true}};
    body.events = {0, 0};
    body.work = {{0, WorkKind::Host, endpoint(0), endpoint(1)}};
    auto symbolic = body;
    symbolic.work.front().repeat = SymbolicRepeat{unwrap_or_throw(Expression::parse("x"))};
    library.definitions.push_back(unwrap_or_throw(TemplateDefinition::freeze(std::move(symbolic))));
    library.definitions.push_back(unwrap_or_throw(TemplateDefinition::freeze(body)));
    for (std::size_t index = 0; index < 2; ++index) {
        auto binding = frame(index, 0);
        binding.guard.branches.push_back(unwrap_or_throw(Expression::parse(Json::array({"eq", "x", 1}))));
        library.entries.push_back({"output_skip", Json::object(), std::move(binding), {{{{"x", 1}}, {}}}});
    }
    const auto chosen = unwrap_or_throw(TemplateSelection::build(library).value().select("output_skip", Json::object(), {{"x", 1}}));
    require(unwrap_or_throw(library.frame_address(chosen.frame)) == std::min(unwrap_or_throw(library.frame_address(library.entries[0].frame)),
                                                           unwrap_or_throw(library.frame_address(library.entries[1].frame))));
    require(library.entries[0].observations.size() == 1 && library.entries[1].observations.size() == 1);
    const auto proof = unwrap_or_throw(library.overlap_qualifications({"a", "b"}));
    require(proof.size() == 1 && proof.at(0).at("status") == Json("equivalent"));
    body.work.front().repeat = FixedRepeat{PositiveRepeat::make(2).value()};
    library.definitions[1] = unwrap_or_throw(TemplateDefinition::freeze(std::move(body)));
    try {
        unwrap_or_throw(TemplateSelection::build(library).value().select("output_skip", Json::object(), {{"x", 1}}));
        throw std::runtime_error("different overlap was accepted");
    } catch (const DiagnosticError & failure) {
        require(failure.diagnostic().code() == ErrorCode::ambiguous_template);
    }
}

void optional_fixed_overlap() {
    for (const bool shared_fixed_name : {false, true}) {
        TemplateLibrary library;
        library.domain = {{"framework", "sglang"}};
        library.resources = {{{ResourceKind::Thread, "control", true}, 0, "fixture"}};
        for (const auto width : {16, 32}) {
            TemplateDefinition body;
            body.role = "output_skip";
            body.implementation = "fixture";
            body.parameters = {"x"};
            body.resources = {{ResourceKind::Thread, "control", true}};
            body.events = {0, 0};
            body.work = {{0, WorkKind::Host, endpoint(0), endpoint(1), {}, FixedRepeat{PositiveRepeat::make(width).value()}}};
            auto binding = frame(library.definitions.size(), 0);
            if (shared_fixed_name || width == 32) {
                body.parameters.insert("width");
                body.fixed.insert("width");
                binding.constants["width"] = width;
            }
            library.definitions.push_back(unwrap_or_throw(TemplateDefinition::freeze(std::move(body))));
            library.entries.push_back({"output_skip", Json::object(), std::move(binding), {}});
        }
        const auto check = [](const auto & operation) {
            try {
                operation();
            } catch (const DiagnosticError & error) {
                require(error.diagnostic().code() == ErrorCode::ambiguous_template);
                return;
            }
            throw std::runtime_error("public call ambiguity was hidden");
        };
        check([&] { unwrap_or_throw(library.overlap_qualifications({"a", "b"})); });
        library.entries.front().observations.insert({{{"x", 1}}, {}});
        check([&] { unwrap_or_throw(TemplateSelection::build(library).value().select("output_skip", Json::object(), {{"x", 1}})); });
    }
}

void visible_slot_effects() {
    TemplateLibrary library;
    library.resources = {{{ResourceKind::Thread, "control", true}, 0, "fixture"}};
    auto body = leaf(true);
    body.ports = {
        {"state", Direction::Input, PortUse::Control, Relation::State, endpoint(0), {}},
        {"state", Direction::Output, PortUse::Control, Relation::State, endpoint(3), {}},
    };
    body.slot_accesses = {{"token", StateAccess::Read, "selected", endpoint(1), endpoint(2), {}}};
    library.definitions.push_back(unwrap_or_throw(TemplateDefinition::freeze(body)));
    body.slot_accesses.at(0).access = StateAccess::Write;
    library.definitions.push_back(unwrap_or_throw(TemplateDefinition::freeze(body)));
    auto binding = frame(0, 2);
    binding.state.slots = {"local"};
    binding.state_slots = {{0, "local", "slot:token", {StateAccess::Read, StateAccess::Write}}};
    const auto read = unwrap_or_throw(library.interface_preimage(binding));
    binding.definition = 1;
    const auto write = unwrap_or_throw(library.interface_preimage(binding));
    require(read.at("boundary_effects").at(0).at("mode") == Json("read"));
    require(write.at("boundary_effects").at(0).at("mode") == Json("write"));
    require(content_id(DigestDomain::interface, read).value() != content_id(DigestDomain::interface, write).value());

    auto child = binding;
    const auto parent_read = [&] {
        TemplateDefinition parent;
        parent.role = "query";
        parent.implementation = "fixture";
        parent.resources = body.resources;
        parent.children.push_back({unwrap_or_throw(library.call_interface(child)), {}, {}});
        const auto index = library.definitions.size();
        library.definitions.push_back(unwrap_or_throw(TemplateDefinition::freeze(std::move(parent))));
        auto owner = frame(index, 0);
        owner.state_slots = binding.state_slots;
        owner.children.push_back(child);
        return unwrap_or_throw(library.interface_preimage(owner));
    };
    const auto child_write = parent_read();
    child.definition = 0;
    const auto child_read = parent_read();
    require(child_read.at("boundary_effects").at(0).at("mode") == Json("read"));
    require(child_write.at("boundary_effects").at(0).at("mode") == Json("write"));
    require(content_id(DigestDomain::interface, child_read).value() != content_id(DigestDomain::interface, child_write).value());
}

void geometry_overlap() {
    TemplateLibrary library;
    library.resources = {{{ResourceKind::Thread, "control", true}, 0, "fixture"}};
    auto body = leaf(true);
    body.parameters = {"width"};
    body.fixed = body.parameters;
    const auto width = unwrap_or_throw(Expression::parse("width"));
    const TokenRangeRule range{unwrap_or_throw(Expression::parse(0)), unwrap_or_throw(Expression::parse("new_tokens"))};
    const auto packing = std::make_shared<const RowPacking>(RowPacking{"table", unwrap_or_throw(Expression::parse(1)), width, range});
    const auto conflict = [&] {
        try {
            unwrap_or_throw(library.overlap_qualifications({"a", "b"}));
        } catch (const DiagnosticError & error) {
            require(error.diagnostic().code() == ErrorCode::ambiguous_template);
            return;
        }
        throw std::runtime_error("different resolved geometry was equivalent");
    };
    const auto put = [&](const TemplateDefinition & definition, std::int64_t first, std::int64_t second) {
        library.definitions = {unwrap_or_throw(TemplateDefinition::freeze(definition))};
        auto a = frame(0, definition.ports.size());
        a.constants = {{"width", first}};
        auto b = a;
        b.constants["width"] = second;
        library.entries = {{"output_skip", Json::object(), a, {}}, {"output_skip", Json::object(), b, {}}};
    };
    const auto copy = std::make_shared<const TensorCopy>(TensorCopy{"payload", {"fp16", {unwrap_or_throw(Expression::parse(4)), width}},
                                                                    2, "runner", "fixture", "h2d"});
    body.work = {{0, WorkKind::Transfer, endpoint(0), endpoint(1), copy}};
    put(body, 64, 128);
    require(copy->bytes({{"width", 64}}) == 512 && copy->bytes({{"width", 128}}) == 1024);
    conflict();
    require(copy->bytes({{"width", 0}}) == 0);
    put(body, 64, INT64_MAX);
    require(unwrap_or_throw(library.overlap_qualifications({"a", "b"})).at(0).at("status") == Json("unproven_template"));
    put(body, -1, 64);
    require(unwrap_or_throw(library.overlap_qualifications({"a", "b"})).at(0).at("status") == Json("unproven_template"));
    body.fixed.clear();
    put(body, 0, 0);
    for (auto & entry : library.entries) entry.frame.constants.clear();
    require(unwrap_or_throw(library.overlap_qualifications({"a", "b"})).at(0).at("status") == Json("unproven_template"));
    body.fixed = body.parameters;
    body.work.clear();
    body.ports[0].use = PortUse::Data;
    body.ports[0].tensor = TensorRule{"fp16", {unwrap_or_throw(Expression::parse(17))}, packing};
    put(body, 16, 32);
    require(unwrap_or_throw(library.overlap_qualifications({"a", "b"})).at(0).at("status") == Json("unproven_template"));
    const Json rows{{"members", Json::array({Json{{"id", "row"}, {"context_tokens", 0}, {"new_tokens", 17}}})}};
    const auto bounded = packing->bind(rows, {{"width", 16}}, {17});
    const auto admitted = packing->bind(rows, {{"width", 32}}, {17});
    require(!bounded && admitted && admitted->size() == 1);
    body.ports[0].tensor->shape = {unwrap_or_throw(Expression::parse(33))};
    put(body, 16, 32);
    require(unwrap_or_throw(library.overlap_qualifications({"a", "b"})).at(0).at("status") == Json("unproven_template"));
    body.ports[0].tensor->shape = {unwrap_or_throw(Expression::parse(16))};
    put(body, 16, 32);
    conflict();
    put(body, 32, 32);
    auto seventeen = body;
    seventeen.ports[0].tensor->shape = {unwrap_or_throw(Expression::parse(17))};
    library.definitions.push_back(unwrap_or_throw(TemplateDefinition::freeze(std::move(seventeen))));
    library.entries[1].frame.definition = 1;
    require(unwrap_or_throw(library.overlap_qualifications({"a", "b"})).at(0).at("status") == Json("unproven_template"));

    body.ports[0].tensor.reset();
    body.ports[0].use = PortUse::Control;
    body.fixed.clear();
    put(body, 0, 0);
    for (auto & entry : library.entries) entry.frame.constants.clear();
    library.entries[0].frame.guard.extents = unwrap_or_throw(Expression::parse(Json::array({"le", 1, "width"})));
    library.entries[1].frame.guard.extents = unwrap_or_throw(Expression::parse(Json::array({"le", 2, "width"})));
    const auto address = [&] {
        return unwrap_or_throw(library.frame_address(unwrap_or_throw(TemplateSelection::build(library).value().select("output_skip", Json::object(), {{"width", 2}})).frame));
    };
    const auto expected = std::min(unwrap_or_throw(library.frame_address(library.entries[0].frame)), unwrap_or_throw(library.frame_address(library.entries[1].frame)));
    require(address() == expected);
    std::ranges::reverse(library.entries);
    require(address() == expected);
}

void anonymous_exits() {
    TemplateLibrary library;
    library.resources = {{{ResourceKind::Thread, "control", true}, 0, "fixture"}};
    auto body = leaf(true);
    body.ports.clear();
    library.definitions.push_back(unwrap_or_throw(TemplateDefinition::freeze(body)));
    std::ranges::reverse(body.exports);
    library.definitions.push_back(unwrap_or_throw(TemplateDefinition::freeze(body)));
    auto first = unwrap_or_throw(library.call_interface(frame(0, 0)));
    auto second = unwrap_or_throw(library.call_interface(frame(1, 0)));
    require(!first.compatible_export(0, second));
    require(!first.compatible_export(1, second));
    first.exports.pop_back();
    second.exports.pop_back();
    require(first.compatible_export(0, second) == 0);
}

void member_causality() {
    TemplateLibrary library;
    library.resources = {{{ResourceKind::Service, "member", false}, 0, "fixture"}};
    TemplateDefinition child;
    child.role = "member";
    child.implementation = "fixture";
    child.resources = {library.resources[0]};
    child.events = {0, 0};
    child.exports = {endpoint(0), endpoint(1)};
    child.work = {{0, WorkKind::Host, endpoint(0), endpoint(1)}};
    child.ports = {{"call.enter", Direction::Input, PortUse::Control, Relation::Control, endpoint(0), {}},
                   {"call.return", Direction::Output, PortUse::Control, Relation::Control, endpoint(1), {}}};
    library.definitions.push_back(unwrap_or_throw(TemplateDefinition::freeze(child)));
    child.work.clear();
    library.definitions.push_back(unwrap_or_throw(TemplateDefinition::freeze(child)));
    auto root = frame(2, 2);
    root.children = {frame(0, 2), frame(1, 2)};
    TemplateDefinition body = child;
    body.exports.clear();
    for (const auto & binding : root.children) body.children.push_back({unwrap_or_throw(library.call_interface(binding)), {}, {}});
    const Json a{{"child_slot", 0}, {"guard", Json::array({"eq", "row.branch", 0})}, {"results", Json::object()}};
    const Json b{{"child_slot", 1}, {"guard", Json::array({"eq", "row.branch", 1})}, {"results", Json::object()}};
    Json document{{"input", "members"}, {"member_slot", "row"}, {"index_slot", "i"},
                  {"body", Json::array({a, b})}, {"results", Json::object()}, {"reductions", Json::object()}};
    body.member_edges = {{{endpoint(0), ChildExportRef{0, 0}, Relation::Order}, false},
                         {{ChildExportRef{1, 0}, endpoint(1), Relation::Order}, false}};
    body.map_members = MapMembers::read(document).value();
    library.definitions.push_back(unwrap_or_throw(TemplateDefinition::freeze(body)));
    const auto rejects = [&](ErrorCode wanted) {
        try { unwrap_or_throw(library.call_interface(root)); }
        catch (const DiagnosticError & error) { require(error.diagnostic().code() == wanted); return; }
        throw std::runtime_error("mapped interface overstated branch causality");
    };
    rejects(ErrorCode::unproven_template);
    body.edges.push_back({endpoint(1), endpoint(0), Relation::Control});
    library.definitions[2] = unwrap_or_throw(TemplateDefinition::freeze(body));
    rejects(ErrorCode::cycle);

    body.edges.clear();
    document["body"] = Json::array({a});
    body.map_members = MapMembers::read(document).value();
    library.definitions[2] = unwrap_or_throw(TemplateDefinition::freeze(body));
    rejects(ErrorCode::unproven_template); // K=1 connects in/out, but two parallel occurrences have no adjacency.

    auto alternate = *library.definitions[0];
    alternate.ports[0].name = "b.enter";
    alternate.ports[1].name = "b.return";
    library.definitions[1] = unwrap_or_throw(TemplateDefinition::freeze(alternate));
    body.children[1].contract = unwrap_or_throw(library.call_interface(root.children[1]));
    document["body"] = Json::array({a, b});
    body.map_members = MapMembers::read(document).value();
    std::get<ChildExportRef>(body.member_edges[1].edge.source).child = 1;
    body.member_edges.push_back({{ChildExportRef{1, 0}, ChildExportRef{0, 1}, Relation::Order}, true});
    body.edges.push_back({endpoint(1), endpoint(0), Relation::Control});
    library.definitions[2] = unwrap_or_throw(TemplateDefinition::freeze(body));
    rejects(ErrorCode::cycle); // Only the mixed [A, B] sequence closes the reverse root edge.

    library.resources[0].serial = true;
    auto serial = *library.definitions[0];
    serial.resources[0].serial = true;
    library.definitions[0] = unwrap_or_throw(TemplateDefinition::freeze(serial));
    root.children.resize(1);
    body.children.resize(1);
    body.children[0].contract = unwrap_or_throw(library.call_interface(root.children[0]));
    body.resources[0].serial = true;
    body.edges.clear();
    body.member_edges = {{{endpoint(0), ChildExportRef{0, 0}, Relation::Order}, false},
                         {{ChildExportRef{1, 0}, endpoint(1), Relation::Order}, false}};
    document["body"] = Json::array({a});
    body.map_members = MapMembers::read(document).value();
    Json work{{"members", Json::array()}};
    for (auto id : {"first", "second"})
        work["members"].push_back({{"id", id}, {"branch", 0}, {"new_tokens", 1}, {"context_tokens", 0}});
    for (auto adjacent : {false, true}) {
        if (adjacent) body.member_edges.push_back({{ChildExportRef{0, 0}, ChildExportRef{0, 0}, Relation::Order}, true});
        library.definitions[2] = unwrap_or_throw(TemplateDefinition::freeze(body));
        try {
            unwrap_or_throw(library.expand_members(root, work));
            throw std::runtime_error("invalid serial member chain was accepted");
        } catch (const DiagnosticError & error) {
            require(error.diagnostic().code() == ErrorCode::invalid_reference);
        }
    }
    std::get<ChildExportRef>(body.member_edges.back().edge.source).event = 1;
    library.definitions[2] = unwrap_or_throw(TemplateDefinition::freeze(body));
    require(unwrap_or_throw(library.expand_members(root, work)).children.size() == 2);
}

void positional_member_causality() {
    TemplateLibrary library;
    library.domain = {{"implementation", Json::object()}};
    library.local_domain = Json::object();
    library.resources = {{{ResourceKind::Service, "member", false}, 0, "fixture"}};
    TemplateDefinition body;
    body.role = "member";
    body.implementation = "fixture";
    body.resources = {library.resources[0]};
    body.events = {0, 0};
    body.exports = {endpoint(0), endpoint(1)};
    body.work = {{0, WorkKind::Host, endpoint(0), endpoint(1)}};
    library.definitions.push_back(unwrap_or_throw(TemplateDefinition::freeze(body)));
    body.work.clear();
    auto root = frame(1, 0);
    root.children = {frame(0, 0), frame(0, 0)};
    for (const auto & binding : root.children) body.children.push_back({unwrap_or_throw(library.call_interface(binding)), {}, {}});
    const auto branch = [](Json slot, Json guard) {
        return Json{{"child_slot", std::move(slot)}, {"guard", std::move(guard)}, {"results", Json::object()}};
    };
    Json document{{"input", "members"}, {"member_slot", "row"}, {"index_slot", "i"},
                  {"results", Json::object()}, {"reductions", Json::object()}};
    const auto initial = Json::array({"eq", "i", 0}), subsequent = Json::array({"le", 1, "i"});
    const MemberEdge incoming{{endpoint(0), ChildExportRef{0, 1}, Relation::Control}, false};
    const MemberEdge outgoing{{ChildExportRef{1, 0}, endpoint(1), Relation::Control}, false};
    body.edges = {{endpoint(1), endpoint(0), Relation::Control}};
    body.member_edges = {incoming, outgoing, {{ChildExportRef{1, 1}, ChildExportRef{0, 0}, Relation::Control}, true}};
    library.definitions.push_back(nullptr);
    library.entries.push_back({"query", Json::object(), root, {}});
    const auto install = [&](Json branches) {
        document["body"] = std::move(branches);
        body.map_members = MapMembers::read(document).value();
        library.definitions[1] = unwrap_or_throw(TemplateDefinition::freeze(body));
    };
    const auto rejects = [&](ErrorCode wanted) {
        try { unwrap_or_throw(TemplateLibrary::read(library.document())); }
        catch (const DiagnosticError & error) { require(error.diagnostic().code() == wanted); return; }
        throw std::runtime_error("mapped interface accepted inconsistent causality");
    };
    install(Json::array({branch(0, initial), branch(1, subsequent)}));
    auto accepted = unwrap_or_throw(TemplateLibrary::read(library.document()));
    const Parameters parameters;
    const auto environment = std::make_shared<const Json>(Json::object());
    Json work{{"members", Json::array()}};
    for (int size = 1; size <= 3; ++size) {
        work["members"].push_back({{"id", std::to_string(size)}, {"new_tokens", 1}, {"context_tokens", 0}});
        const auto selected = unwrap_or_throw(TemplateSelection::build(accepted).value().select("query", Json::object(), parameters, {}, work));
        const GraphInvocation invoke{parameters, accepted.resources, std::make_shared<const Json>(work), "position",
                                     environment, accepted.domain, {}};
        require(unwrap_or_throw(accepted.instantiate(selected, invoke)).scopes.size() == static_cast<std::size_t>(size + 1));
    }
    const auto baseline = unwrap_or_throw(accepted.call_interface(root));
    for (const auto & guard : {Json(0), Json::array({"eq", 0, 1}),
                              Json::array({"lt", "row.new_tokens", "row.new_tokens"})}) {
        install(Json::array({branch(0, initial), branch(1, subsequent), branch(0, guard)}));
        accepted = unwrap_or_throw(TemplateLibrary::read(library.document()));
        require(unwrap_or_throw(accepted.call_interface(root)) == baseline);
        for (std::size_t size = 1; size <= 3; ++size) {
            const Json input{{"members", Json::Array(work.at("members").begin(), work.at("members").begin() + static_cast<std::ptrdiff_t>(size))}};
            const auto selected = unwrap_or_throw(TemplateSelection::build(accepted).value().select("query", Json::object(), parameters, {}, input));
            const auto emitted = unwrap_or_throw(accepted.expand_members(selected.frame, input));
            require(emitted.children.size() == size && emitted.children[0].child_slot == 0);
            if (size > 1) require(emitted.children[1].child_slot == 1);
            require(unwrap_or_throw(accepted.instantiate(selected, {parameters, accepted.resources, std::make_shared<const Json>(input),
                       "position", environment, accepted.domain, {}})).scopes.size() == size + 1);
        }
    }
    install(Json::array({branch(0, initial), branch(1, Json::array({"le", 2, "i"}))}));
    require(unwrap_or_throw(unwrap_or_throw(TemplateLibrary::read(library.document())).call_interface(root)) == baseline);
    install(Json::array({branch(0, initial), branch(1, subsequent), branch(nullptr, Json::array({"eq", 0, 1}))}));
    accepted = unwrap_or_throw(TemplateLibrary::read(library.document()));
    require(unwrap_or_throw(accepted.call_interface(root)) == baseline && unwrap_or_throw(accepted.expand_members(root, work)).children.front().child_slot == 0);
    install(Json::array({branch(1, initial), branch(0, subsequent)}));
    rejects(ErrorCode::cycle);
    install(Json::array({branch(nullptr, initial), branch(1, Json::array({"eq", "i", 1})),
                         branch(0, Json::array({"le", 2, "i"}))}));
    rejects(ErrorCode::cycle);
    install(Json::array({branch(1, Json::array({"eq", "i", 1})), branch(0, Json::array({"le", 2, "i"}))}));
    rejects(ErrorCode::unproven_template);

    body.member_edges = {{{endpoint(0), ChildExportRef{0, 0}, Relation::Control}, false},
                         {{ChildExportRef{1, 0}, endpoint(1), Relation::Control}, false}};
    const auto zero = Json::array({"eq", "row.new_tokens", 0});
    install(Json::array({branch(0, zero), branch(nullptr, zero), branch(nullptr, Json::array({"le", 1, "row.new_tokens"}))}));
    rejects(ErrorCode::unproven_template);
    require(unwrap_or_throw(body.map_members->expand(work)).children.empty());
    auto zero_work = work;
    zero_work["members"].elements().front()["new_tokens"] = 0;
    const auto ambiguous = body.map_members->expand(zero_work);
    require(!ambiguous && ambiguous.error().code() == ErrorCode::ambiguous_template);

    body.edges.clear();
    body.member_edges = {incoming, {{ChildExportRef{1, 1}, endpoint(1), Relation::Control}, false}};
    install(Json::array({branch(nullptr, initial), branch(1, subsequent)}));
    require(body.map_members->expand(work).value().children.front().index == 1);
    rejects(ErrorCode::unproven_template); // A later input can emit the first member and add a root path.
    install(Json::array({branch(1, 1)}));
    rejects(ErrorCode::unproven_template);
    body.member_edges.clear();
    install(Json::array({branch(nullptr, initial), branch(1, subsequent)}));
    accepted = unwrap_or_throw(TemplateLibrary::read(library.document()));
    require(unwrap_or_throw(accepted.expand_members(root, work)).children.front().index == 1);
    install(Json::array({branch(1, 1)}));
    accepted = unwrap_or_throw(TemplateLibrary::read(library.document()));
    require(unwrap_or_throw(accepted.call_interface(root)).causality.empty());
    body.children.pop_back();
    library.entries[0].frame.children.pop_back();
    body.member_edges = {{{endpoint(0), ChildExportRef{0, 0}, Relation::Control}, false},
                         {{ChildExportRef{1, 0}, endpoint(1), Relation::Control}, false}};
    body.empty_members_no_effects = true;
    install(Json::array({branch(0, 1)}));
    accepted = unwrap_or_throw(TemplateLibrary::read(library.document()));
    require(unwrap_or_throw(accepted.call_interface(accepted.entries[0].frame, true)).causality.empty());
    require(unwrap_or_throw(accepted.call_interface(accepted.entries[0].frame)).causality.size() == 1);
}

void copy_candidate_selection() {
    constexpr auto large = std::int64_t{1} << 60;
    TemplateLibrary library;
    library.domain = {{"implementation", Json::object()}};
    library.local_domain = Json::object();
    library.resources = {{{ResourceKind::Service, "copy", false}, 0, "fixture"}};
    TemplateDefinition plain;
    plain.role = "query";
    plain.implementation = "fixture";
    plain.resources = {library.resources[0]};
    plain.events = {0, 0};
    plain.parameters = {"width"};
    auto copy = plain;
    copy.work = {{0, WorkKind::Transfer, endpoint(0), endpoint(1), std::make_shared<const TensorCopy>(
        TensorCopy{"payload", {"fp16", {unwrap_or_throw(Expression::parse(4)), unwrap_or_throw(Expression::parse("width"))}, {}},
                   2, "runner", "fixture", "h2d"})}};
    library.definitions = {unwrap_or_throw(TemplateDefinition::freeze(plain)), unwrap_or_throw(TemplateDefinition::freeze(copy))};
    auto guarded = frame(0, 0);
    guarded.guard.extents = unwrap_or_throw(Expression::parse(Json::array({"le", "width", 16})));
    copy.children = {{unwrap_or_throw(library.call_interface(guarded)), {{"width", unwrap_or_throw(Expression::parse("width"))}}, {}}};
    library.definitions.push_back(unwrap_or_throw(TemplateDefinition::freeze(copy)));
    auto a = frame(2, 0), b = frame(0, 0);
    a.guard.extents = unwrap_or_throw(Expression::parse(Json::array({"le", 0, "width"})));
    b.guard.extents = unwrap_or_throw(Expression::parse(Json::array({"le", large, "width"})));
    a.children = {guarded};
    const Parameters small{{"width", 4}}, wide{{"width", large}};
    library.entries = {{"query", Json::object(), a, {}}, {"query", Json::object(), b, {{wide, {}}}}};
    const auto select = [&](const TemplateLibrary & from, const Parameters & width, const Json & work = Json::object()) {
        return unwrap_or_throw(TemplateSelection::build(from).value().select("query", Json::object(), width, {}, work)).frame.definition;
    };
    const auto read = [&] { return unwrap_or_throw(TemplateLibrary::read(library.document())); };
    auto valid = read();
    require(select(valid, wide) == b.definition && select(valid, small) == a.definition);
    library.entries[0].frame.children[0].guard.extents = unwrap_or_throw(Expression::parse(1));
    require(select(read(), wide) == b.definition); // Same-family fallback after root copy overflow.
    library.entries[1].frame.site = "fallback";
    require(select(read(), wide) == b.definition); // Different root family.

    auto map = plain;
    map.children = {{unwrap_or_throw(library.call_interface(a)), {{"width", unwrap_or_throw(Expression::parse("new_tokens"))}}, {}}};
    map.map_members = MapMembers::read({{"input", "members"}, {"member_slot", "row"}, {"index_slot", "i"},
        {"body", Json::array({Json{{"child_slot", 0}, {"guard", 1}, {"results", Json::object()}}})},
        {"results", Json::object()}, {"reductions", Json::object()}}).value();
    library.definitions.push_back(unwrap_or_throw(TemplateDefinition::freeze(map)));
    library.entries[0].frame = frame(3, 0);
    auto & mapped = library.entries[0].frame.children.emplace_back(a);
    const Json members = Json::array({Json{{"id", "a"}, {"new_tokens", large}, {"context_tokens", 0}}});
    const Json work{{"members", members}};
    library.entries[1].observations = {unwrap_or_throw(ObservedArguments::capture(wide, members.elements()))};
    valid = read();
    require(std::holds_alternative<SelectionGap>(unwrap_or_throw(TemplateSelection::build(valid).value().select_result("query", Json::object(), small, {}, work))));
    mapped.children[0].guard.extents = unwrap_or_throw(Expression::parse(1));
    require(select(read(), wide, work) == b.definition); // An emitted member's copy cannot disqualify its sibling root.

    auto siblings = plain;
    auto overflow_child = frame(1, 0);
    siblings.children = {
        {unwrap_or_throw(library.call_interface(overflow_child)), {{"width", unwrap_or_throw(Expression::parse("width"))}}, {}},
        {unwrap_or_throw(library.call_interface(guarded)), {{"width", unwrap_or_throw(Expression::parse("width"))}}, {}},
    };
    const auto sibling_index = library.definitions.size();
    library.definitions.push_back(nullptr);
    auto siblings_frame = frame(sibling_index, 0);
    siblings_frame.children = {overflow_child, guarded};
    const auto mapped_index = library.definitions.size();
    library.definitions.push_back(nullptr);
    for (const bool reversed : {false, true}) {
        if (reversed) {
            std::ranges::reverse(siblings.children);
            std::ranges::reverse(siblings_frame.children);
        }
        library.definitions[sibling_index] = unwrap_or_throw(TemplateDefinition::freeze(siblings));
        map.children[0].contract = unwrap_or_throw(library.call_interface(siblings_frame));
        library.definitions[mapped_index] = unwrap_or_throw(TemplateDefinition::freeze(map));
        auto prototype = frame(mapped_index, 0);
        prototype.children = {siblings_frame};
        for (const auto & candidate : {siblings_frame, prototype}) {
            library.entries = {{"query", Json::object(), candidate, {}}};
            const auto qualified = read();
            const auto choose = TemplateSelection::build(qualified).value();
            const auto cache_on = unwrap_or_throw(choose.select_result("query", Json::object(), wide, {}, work));
            const auto cache_off = unwrap_or_throw(choose.select_result("query", Json::object(), wide, {}, work, false));
            require(std::get<SelectionGap>(cache_on).details == std::get<SelectionGap>(cache_off).details);
            require(std::get<SelectionGap>(cache_on).details.at("status") == Json("unmatched_conditions"));
            library.entries.push_back({"query", Json::object(), b, {}});
            require(select(read(), wide, work) == b.definition);
            std::ranges::reverse(library.entries);
            require(select(read(), wide, work) == b.definition);
        }
    }

    auto alternative = siblings_frame;
    const auto charged = std::ranges::find(alternative.children, overflow_child.definition, &TemplateFrame::definition);
    *charged = frame(0, 0);
    auto fallback = b;
    fallback.guard.extents = unwrap_or_throw(Expression::parse(1));
    library.entries = {{"query", Json::object(), siblings_frame, {}},
                       {"query", Json::object(), alternative, {}},
                       {"query", Json::object(), fallback, {}}};
    require(select(read(), {{"width", 32}}, work) == b.definition);

    library.entries = {{"query", Json::object(), frame(1, 0), {}}};
    try { select(read(), wide); }
    catch (const DiagnosticError & error) {
        require(error.diagnostic().code() == ErrorCode::overflow && error.diagnostic().pointer() == "/copy/operand_bytes");
        return;
    }
    throw std::runtime_error("sole overflowing copy was accepted");
}

void fixed_child_overlap() {
    TemplateLibrary library;
    library.resources = {{{ResourceKind::Thread, "control", true}, 0, "fixture"}};
    TemplateDefinition child;
    child.role = "member";
    child.implementation = "fixture";
    child.resources = {{ResourceKind::Thread, "control", true}};
    child.events = {0, 0};
    child.work = {{0, WorkKind::Host, endpoint(0), endpoint(1)}};
    library.definitions.push_back(unwrap_or_throw(TemplateDefinition::freeze(child)));
    child.work[0].repeat = FixedRepeat{PositiveRepeat::make(2).value()};
    library.definitions.push_back(unwrap_or_throw(TemplateDefinition::freeze(child)));
    TemplateDefinition parent;
    parent.role = "output_skip";
    parent.implementation = "fixture";
    parent.resources = child.resources;
    parent.children.push_back({unwrap_or_throw(library.call_interface(frame(0, 0))), {}, {}});
    library.definitions.push_back(unwrap_or_throw(TemplateDefinition::freeze(parent)));
    for (std::size_t index = 0; index != 2; ++index) {
        auto root = frame(2, 0);
        root.children.push_back(frame(index, 0));
        library.entries.push_back({"output_skip", Json::object(), std::move(root), {}});
    }
    try {
        unwrap_or_throw(library.overlap_qualifications({"a", "b"}));
    } catch (const DiagnosticError & error) {
        require(error.diagnostic().code() == ErrorCode::ambiguous_template);
        library.entries[1].frame.children[0].guard.extents = unwrap_or_throw(Expression::parse(0));
        require(unwrap_or_throw(library.overlap_qualifications({"a", "b"})).at(0).at("status") == Json("unproven_template"));
        const auto selection = TemplateSelection::build(library).value();
        SelectionMemoStats memo, uncached;
        const auto cached = unwrap_or_throw(selection.select_result("output_skip", Json::object(), {}, {}, nullptr, true, &memo));
        const auto direct = unwrap_or_throw(selection.select_result("output_skip", Json::object(), {}, {}, nullptr, false, &uncached));
        require(std::get<TemplateEntry>(cached).frame.document() == std::get<TemplateEntry>(direct).frame.document());
        require(memo.hits > 0 && memo.misses > 0 && memo.retained_bytes <= 512 * 1024 && uncached.entries == 0);
        return;
    }
    throw std::runtime_error("fixed child ambiguity was not checked");
}

void deep_selection_memo() {
    constexpr std::size_t depth = 6;
    TemplateLibrary library;
    library.resources = {{{ResourceKind::Service, "fixture", false}, 0, "fixture"}};
    TemplateDefinition body;
    body.role = "query";
    body.implementation = "fixture";
    body.resources = {library.resources[0]};
    library.definitions.push_back(unwrap_or_throw(TemplateDefinition::freeze(body)));
    auto root = frame(0, 0);
    for (std::size_t level = 1; level <= depth; ++level) {
        body.children = {{unwrap_or_throw(library.call_interface(root)), {}, {}}};
        library.definitions.push_back(unwrap_or_throw(TemplateDefinition::freeze(body)));
        auto parent = frame(level, 0);
        parent.children.push_back(std::move(root));
        root = std::move(parent);
    }
    library.entries = {{"query", Json::object(), root, {}}, {"query", Json::object(), root, {}}};
    const auto selection = unwrap_or_throw(TemplateSelection::build(library));
    SelectionMemoStats memo, uncached;
    const auto select = [&](bool enabled, SelectionMemoStats & stats) {
        return std::get<TemplateEntry>(unwrap_or_throw(selection.select_result(
            "query", Json::object(), {}, {}, nullptr, enabled, &stats)));
    };
    const auto cached = select(true, memo);
    const auto direct = select(false, uncached);
    require(cached.action == direct.action && cached.condition == direct.condition && cached.observations == direct.observations);
    require(cached.frame.document() == direct.frame.document());
    require(unwrap_or_throw(library.frame_address(cached.frame)) == unwrap_or_throw(library.frame_address(direct.frame)));
    require(memo.hits == depth && memo.misses == depth + 1 && memo.entries == depth + 1);
    require(memo.retained_bytes > 0 && memo.retained_bytes <= 512 * 1024);
    require(uncached.hits == 0 && uncached.misses == 0 && uncached.entries == 0 && uncached.retained_bytes == 0);
}

void selection_key_projections() {
    TemplateLibrary library;
    library.resources = {{{ResourceKind::Service, "fixture", false}, 0, "first"},
                         {{ResourceKind::Service, "fixture", false}, 0, "second"}};
    TemplateDefinition body;
    body.role = "query";
    body.implementation = "fixture";
    body.parameters = body.fixed = {"tag"};
    body.resources = {library.resources[0]};
    body.events = {0};
    body.ports = {{"data", Direction::Input, PortUse::Data, Relation::Data, endpoint(0),
                   TensorRule{"fp16", {Expression::literal(1)}}}};
    library.definitions = {unwrap_or_throw(TemplateDefinition::freeze(body)), unwrap_or_throw(TemplateDefinition::freeze(body))};
    auto source = frame(0, 1);
    source.constants = {{"tag", 1}};
    source.tensors[0] = TensorBinding{"value", "storage", 0, true, {}, ""};
    source.state.slots = {"first"};
    source.communication = CommunicationGroup{"channel", "send", {0, 1, 2}, {1}, 0, 0};
    const std::map<std::string, StateBindings> inputs{{"current", source.state}};
    const auto compare = [&](auto mutate, bool same_family, bool same_realization,
                             std::source_location location = std::source_location::current()) {
        auto changed = source;
        mutate(changed);
        for (const bool reversed : {false, true}) {
            library.entries = {{"query", Json::object(), source, {}}, {"query", Json::object(), changed, {}}};
            if (reversed) std::ranges::reverse(library.entries);
            const auto selection = unwrap_or_throw(TemplateSelection::build(library));
            SelectionMemoStats memo;
            const auto selected = selection.select_result("query", Json::object(), {}, inputs, nullptr, true, &memo);
            require(memo.misses == (same_family ? 1 : 2), location);
            if (same_realization) {
                require(selected && std::holds_alternative<TemplateEntry>(*selected), location);
                const auto expected = std::min(unwrap_or_throw(library.frame_address(source)), unwrap_or_throw(library.frame_address(changed)));
                require(unwrap_or_throw(library.frame_address(std::get<TemplateEntry>(*selected).frame)) == expected, location);
            } else {
                require(!selected && selected.error().code() == ErrorCode::ambiguous_template && selected.error().pointer() == "/selection", location);
            }
        }
    };
    compare([](auto & row) { row.guard.extents = Expression::literal(2); }, true, true);
    compare([](auto & row) { row.definition = 1; }, true, true);
    compare([](auto & row) { row.constants.at("tag") = 2; }, false, true);
    compare([](auto & row) { row.rebinding = RebindingCertificate{{StateAccess::Read}}; }, false, true);
    compare([](auto & row) { row.site = "other"; }, false, false);
    compare([](auto & row) { row.bindings["role"] = "other"; }, false, false);
    compare([](auto & row) { row.resources[0] = 1; }, false, false);
    compare([](auto & row) { row.tensors[0]->version = 1; }, false, false);
    compare([](auto & row) { row.state_slots = {{0, "first", "token", {StateAccess::Read}}}; }, false, false);
    compare([](auto & row) { row.allocations.insert("extra"); }, false, false);
    compare([](auto & row) { row.pool_generations["first"] = 1; }, false, false);
    compare([](auto & row) { row.state_input = "current"; }, false, false);
    compare([](auto & row) { row.state.slots[0] = "second"; }, false, false);
    compare([](auto & row) { row.communication->required = {2}; }, false, false);
    source.state_input = "current";
    source.bindings["required_peers"] = "dynamic";
    compare([](auto & row) { row.state.slots[0] = "second"; }, true, false);
    compare([](auto & row) { row.communication->required = {2}; }, true, false);
}

void candidate_binding_order() {
    TemplateLibrary library;
    library.domain = {{"implementation", Json::object()}};
    library.local_domain = Json::object();
    library.resources = {{{ResourceKind::Service, "fixture", false}, 0, "fixture"}};
    TemplateDefinition leaf_body;
    leaf_body.role = "query";
    leaf_body.implementation = "fixture";
    leaf_body.parameters = {"width"};
    leaf_body.resources = {library.resources.front()};
    library.definitions.push_back(unwrap_or_throw(TemplateDefinition::freeze(leaf_body)));
    auto root = leaf_body;
    const auto child = frame(0, 0);
    const auto interface = unwrap_or_throw(library.call_interface(child));
    const auto width = unwrap_or_throw(Expression::parse("width"));
    const auto rows = [](std::int64_t added) {
        return Json{{"members", Json::array({Json{{"id", "r"}, {"context_tokens", 0}, {"new_tokens", added}}})}};
    };
    const auto choose_guard = [](const Json & guard) {
        return MapMembers::read({{"input", "members"}, {"member_slot", "row"}, {"index_slot", "i"},
            {"body", Json::array({Json{{"child_slot", 1}, {"guard", guard}, {"results", Json::object()}}})},
            {"results", Json::object()}, {"reductions", Json::object()}}).value();
    };
    const Parameters small{{"width", 4}}, large{{"width", INT64_MAX}};
    const auto plus_one = unwrap_or_throw(Expression::parse(Json::array({"add", "width", 1})));
    root.children = {{interface, {{"width", plus_one}}, {}}, {interface, {{"width", unwrap_or_throw(Expression::parse("new_tokens"))}}, {}}};
    root.map_members = choose_guard(Json::array({"eq", "row.new_tokens", 1}));
    library.definitions.push_back(unwrap_or_throw(TemplateDefinition::freeze(root)));
    auto a = frame(1, 0);
    a.children = {child, child};
    auto b = child;
    b.guard.extents = unwrap_or_throw(Expression::parse(Json::array({"eq", "width", INT64_MAX})));
    library.entries = {{"query", Json::object(), a, {ObservedArguments{small, {{0, 1}}}}},
                       {"query", Json::object(), b, {ObservedArguments{large, {{0, 2}}}}}};
    const auto probe = [&](const Parameters & parameters, const Json & work, std::size_t def) {
        const auto checked = unwrap_or_throw(TemplateLibrary::read(library.document()));
        const auto chosen = unwrap_or_throw(TemplateSelection::build(checked).value().select("query", Json::object(), parameters, {}, work));
        require(chosen.frame.definition == def);
        return checked;
    };
    const auto checked = probe(small, rows(1), 1);
    const auto selection = TemplateSelection::build(checked).value();
    const auto work = std::make_shared<const Json>(rows(1));
    require(unwrap_or_throw(checked.instantiate(unwrap_or_throw(selection.select("query", Json::object(), small, {}, *work)),
                               {small, checked.resources, work, "candidate", std::make_shared<const Json>(Json::object()),
                                checked.domain, {}})).scopes.size() == 3);
    probe(large, rows(2), 0);
    root.children[0].arguments["width"] = width;
    root.children[1].arguments["width"] = unwrap_or_throw(Expression::parse(Json::array({"add", "new_tokens", 1})));
    root.map_members = choose_guard(1);
    library.definitions[1] = unwrap_or_throw(TemplateDefinition::freeze(root));
    library.entries[0].frame.children[0].guard.extents = unwrap_or_throw(Expression::parse(Json::array({"le", "width", 16})));
    const auto largest = rows(INT64_MAX);
    library.entries[1].observations = {unwrap_or_throw(ObservedArguments::capture(large, unwrap_or_throw(admitted_members(largest))))};
    probe(large, largest, 0);
}

void qualified_leaf() {
    TemplateLibrary simple;
    simple.resources = {{{ResourceKind::Thread, "control", true}, 0, "fixture"}};
    TemplateDefinition body;
    body.role = "output_skip";
    body.implementation = "reader";
    body.resources = {{ResourceKind::Thread, "control", true}};
    body.events = {0, 0};
    body.slot_accesses = {{"request", StateAccess::Read, "selected", endpoint(0), endpoint(1), {}}};
    const auto read = unwrap_or_throw(TemplateDefinition::freeze(std::move(body)));
    simple.definitions.push_back(read);
    auto frame_grant = frame(0, 0);
    frame_grant.state.slots = {"local"};
    frame_grant.state_slots = {{0, "local", "slot:request", {StateAccess::Read, StateAccess::Write}}};
    simple.entries.push_back({"grant", Json::object(), frame_grant, {}});
    const TemplateEntry source{"output_skip", Json::object(), frame_grant, {}};
    const std::vector<std::size_t> bindings{0};
    const auto imported = unwrap_or_throw(TemplateLeafImports(simple).add(read, source, bindings, simple.resources));
    require(imported.has_value());
    const auto & derived = simple.entries.at(*imported);
    require(derived.frame.state_slots.front().permissions == std::set{StateAccess::Read});

    auto unowned = simple;
    unowned.domain = {{"framework", "sglang"}};
    unowned.entries.back().frame.state_slots.front().owner_scope = 1;
    unowned.entries.back().frame.rebinding.reset();
    try {
        unwrap_or_throw(unowned.validate_observations());
        throw std::runtime_error("state access accepted a slot belonging to another scope");
    } catch (const DiagnosticError & failure) {
        require(failure.diagnostic().code() == ErrorCode::invalid_reference);
    }

    auto requested = *read;
    requested.slot_accesses.front().access = StateAccess::Write;
    const auto write = unwrap_or_throw(TemplateDefinition::freeze(std::move(requested)));
    try {
        unwrap_or_throw(TemplateLeafImports(simple).add(write, derived, bindings, simple.resources));
        throw std::runtime_error("closed leaf escalated delegated read");
    } catch (const DiagnosticError & failure) {
        require(failure.diagnostic().code() == ErrorCode::unauthorized_rebinding);
    }
}

void mapped_members() {
    auto reductions = Json::object();
    for (const auto op : {"count", "sum", "min", "max", "all", "any"})
        reductions[op] = {{"op", op}, {"result", std::string_view(op) == "all" || std::string_view(op) == "any"
                                                  ? "grammar" : "value"}};
    auto branches = Json::array();
    for (std::size_t child = 0; child != 2; ++child)
        branches.push_back({{"child_slot", wire_ordinal(child)}, {"guard", Json::array({"eq", "row.grammar", wire_ordinal(child)})},
                            {"results", Json{{"value", "row.value"}, {"grammar", "row.grammar"}}}});
    const auto map = MapMembers::read({{"input", "members"}, {"member_slot", "row"}, {"index_slot", "index"},
                                      {"body", branches}, {"results", Json{{"value", "int64"}, {"grammar", "bool"}}},
                                      {"reductions", reductions}}).value();
    auto changed_preimage = map.document();
    changed_preimage.at("body").at(0).at("results")["value"] = Json::array({"add", "row.value", 0});
    const auto changed_map = MapMembers::read(changed_preimage).value();
    require(changed_map.document() == changed_preimage && !changed_map.same_preimage(map));

    const Json missing{{"members", Json::array({Json{{"grammar", 0}, {"value", 2}}})}};
    auto eager = map.document();
    eager.at("body").at(1)["guard"] = Json::array({"and", 0, Json::array({"eq", "row.missing", 0})});
    const auto missing_fault = MapMembers::read(eager)->expand(missing);
    require(!missing_fault && missing_fault.error().detail() == "missing parameter: row.missing");
    eager.at("body").push_back(eager.at("body").at(0));
    const auto dual = MapMembers::read(eager)->expand(missing);
    require(!dual && dual.error().code() == ErrorCode::ambiguous_template && dual.error().pointer() == "/map_members/body");
    TemplateLibrary library;
    library.domain = Json::object();
    library.resources = {{{ResourceKind::Service, "member", false}, 0, "fixture"}};
    for (const auto kind : {"grammar", "to_finish"}) {
        TemplateDefinition alternative;
        alternative.role = "allocation_member";
        alternative.implementation = kind;
        alternative.events = {0, 0};
        alternative.resources = {{ResourceKind::Service, "member", false}};
        alternative.work = {{0, WorkKind::Host, endpoint(0), endpoint(1)}};
        library.definitions.push_back(unwrap_or_throw(TemplateDefinition::freeze(std::move(alternative))));
    }
    TemplateDefinition parent;
    parent.role = "output_skip";
    parent.implementation = "fixture";
    parent.events = {0, 0};
    parent.resources = {{ResourceKind::Service, "member", false}};
    parent.map_members = map;
    TemplateEntry entry{"output_skip", Json::object(), frame(2, 0), {}};
    for (std::size_t child = 0; child < 2; ++child) {
        auto bound = frame(child, 0);
        parent.children.push_back({unwrap_or_throw(library.call_interface(bound)), {}, {}});
        entry.frame.children.push_back(std::move(bound));
    }
    library.definitions.push_back(unwrap_or_throw(TemplateDefinition::freeze(std::move(parent))));
    const auto environment = std::make_shared<const Json>(Json::object());
    const Parameters parameters{};
    for (const auto size : {0, 1, 2, 4}) {
        auto work = Json{{"members", Json::array()}};
        for (int index = 0; index < size; ++index)
            work["members"].push_back({{"grammar", index % 2 == 0}, {"value", index + 1},
                                       {"id", std::to_string(index)}, {"context_tokens", 0}, {"new_tokens", 1}});
        const auto result = map.expand(work).value();
        require(result.children.size() == static_cast<std::size_t>(size));
        require(result.reductions.at("count") == Json(size));
        require(result.reductions.at("sum") == Json(size * (size + 1) / 2));
        require(result.reductions.at("all") == Json(size <= 1));
        require(result.reductions.at("any") == Json(size != 0));
        if (size == 0)
            require(result.reductions.at("min").is_null() && result.reductions.at("max").is_null());
        for (std::size_t index = 0; index < result.children.size(); ++index)
            require(result.children[index].index == index && result.children[index].child_slot == 1 - index % 2);
        const GraphInvocation call{parameters, library.resources, std::make_shared<const Json>(work),
                                   "member-fixture", environment, library.domain, {}};
        std::vector<TemplateInterval> origins;
        const auto graph = unwrap_or_throw(library.instantiate(entry, call, &origins));
        require(graph.edges.empty() && graph.work.size() == result.children.size());
        require(graph.scopes.size() == result.children.size() + 1 && origins.size() == result.children.size());
        for (std::size_t index = 0; index < origins.size(); ++index)
            require(!origins[index].legacy && origins[index].definition == result.children[index].child_slot);
    }
    auto projected = library;
    projected.entries = {entry, entry};
    auto alternate_map = *library.definitions[2];
    alternate_map.map_members = changed_map;
    projected.definitions.push_back(unwrap_or_throw(TemplateDefinition::freeze(std::move(alternate_map))));
    const Json selected_rows{{"members", Json::array({Json{{"id", "row"}, {"context_tokens", 0}, {"new_tokens", 1},
                                                          {"grammar", 0}, {"value", 2}}})}};
    const auto selects = [&] {
        const auto selection = unwrap_or_throw(TemplateSelection::build(projected));
        return selection.select_result(entry.action, entry.condition, {}, {}, selected_rows);
    };
    require(std::holds_alternative<TemplateEntry>(unwrap_or_throw(selects())));
    projected.entries[1].frame.definition = 3;
    auto difference = selects();
    require(!difference && difference.error().code() == ErrorCode::ambiguous_template && difference.error().pointer() == "/selection");
    projected.entries[1].frame.definition = 2;
    projected.entries[1].frame.children[0].guard.extents = Expression::literal(2);
    difference = selects();
    require(!difference && difference.error().code() == ErrorCode::ambiguous_template && difference.error().pointer() == "/selection");
    auto values = Json::array();
    for (const auto value : {std::numeric_limits<std::int64_t>::max(), std::int64_t{1}, std::int64_t{-1}})
        values.push_back({{"grammar", false}, {"value", value}});
    const auto reduction = map.expand({{"members", values}});
    require(!reduction && reduction.error().code() == ErrorCode::overflow &&
            reduction.error().pointer() == "/map_members/reductions");
    auto isolated = *library.definitions.at(2);
    auto declared = map.document();
    declared["input"] = "prebuilt_members";
    isolated.map_members = MapMembers::read(declared).value();
    isolated.empty_members_no_effects = true;
    isolated.parameters.insert("scale");
    isolated.work = {{0, WorkKind::Host, endpoint(0), endpoint(1), {}, SymbolicRepeat{unwrap_or_throw(Expression::parse(Json::array({"mul", 2, "scale"})))}}};
    library.definitions[2] = unwrap_or_throw(TemplateDefinition::freeze(std::move(isolated)));
    const Parameters overflow{{"scale", std::numeric_limits<std::int64_t>::max()}};
    const auto call_work = std::make_shared<const Json>(Json{{"members", Json::array({values.at(0)})},
                                                             {"prebuilt_members", Json::array()}});
    const GraphInvocation call{overflow, library.resources, call_work, "empty", environment, library.domain, {}};
    const auto graph = unwrap_or_throw(library.instantiate(entry, call));
    require(graph.work.empty() && graph.edges.empty() && graph.events.size() == 1);

    TemplateDefinition invalid_parent;
    invalid_parent.role = "output_skip";
    invalid_parent.implementation = "fixture";
    invalid_parent.resources = library.definitions[2]->resources;
    invalid_parent.children.push_back({unwrap_or_throw(library.call_interface(entry.frame)), {{"scale", unwrap_or_throw(Expression::parse(1))}}, {}});
    library.definitions.push_back(unwrap_or_throw(TemplateDefinition::freeze(std::move(invalid_parent))));
    auto root = frame(3, 0);
    root.children.push_back(entry.frame);
    library.domain = {{"implementation", Json::object()}};
    library.entries = {{"output_skip", Json::object(), root, {}}};
    try {
        unwrap_or_throw(library.validate_observations());
        throw std::runtime_error("a nested map was accepted");
    } catch (const DiagnosticError & failure) {
        require(failure.diagnostic().pointer() == "/map_members");
    }
}

void recursive_certificates() {
    TemplateLibrary library;
    library.domain = {{"framework", "sglang"}};
    library.resources = {{{ResourceKind::Thread, "control", true}, 0, "control"},
                         {{ResourceKind::Thread, "control", true}, 0, "peer"}};
    const StateSlot local{0, "request-pool", "slot:token", {StateAccess::Read, StateAccess::Write}};
    auto read_only = local;
    read_only.permissions = {StateAccess::Read};
    auto proof = RebindingCertificate{};
    proof.states = {{read_only, local.permissions, local.permissions}};
    proof.source_resources = proof.target_resources = {library.resources[0]};
    proof.pool_generations = {{local.state_domain, 7}};

    TemplateDefinition read;
    read.role = "query";
    read.implementation = "recursive";
    read.resources = {library.resources[0]};
    read.events = {0, 0};
    read.work = {{0, WorkKind::Host, endpoint(0), endpoint(1)}};
    read.slot_accesses = {{"token", StateAccess::Read, "selected", endpoint(0), endpoint(1), {}}};
    library.definitions.push_back(unwrap_or_throw(TemplateDefinition::freeze(read)));
    auto leaf = frame(0, 0);
    leaf.state.slots = {local.state_domain};
    leaf.state_slots = {read_only};
    leaf.pool_generations = proof.pool_generations;
    leaf.rebinding = proof;

    TemplateDefinition call;
    call.role = read.role;
    call.implementation = read.implementation;
    call.resources = read.resources;
    call.children.push_back({unwrap_or_throw(library.call_interface(leaf)), {}, {}});
    library.definitions.push_back(unwrap_or_throw(TemplateDefinition::freeze(call)));
    auto middle = frame(1, 0);
    middle.state_slots = {read_only};
    middle.pool_generations = proof.pool_generations;
    middle.rebinding = proof;
    middle.children.push_back(leaf);
    call.children.front().contract = unwrap_or_throw(library.call_interface(middle));
    library.definitions.push_back(unwrap_or_throw(TemplateDefinition::freeze(call)));
    auto outer = frame(2, 0);
    outer.children.push_back(middle);
    library.entries.push_back({"query", Json::object(), outer, {}});
    unwrap_or_throw(library.validate_observations());
    const Parameters parameters;
    const auto work = std::make_shared<const Json>(Json{{"selected", std::vector<std::string>{"id"}}});
    const auto environment = std::make_shared<const Json>(Json{{"pool_generations", proof.pool_generations}});
    const GraphInvocation invocation{parameters, library.resources, work, "rebind", environment, library.domain, {}, {},
                                     {{local.state_domain, local.state_domain}}};
    require(unwrap_or_throw(library.instantiate(library.entries[0], invocation)).scopes.back().slot_accesses.front().value.access == StateAccess::Read);
    auto placed = invocation;
    placed.pools[local.state_domain] = "participant/rank0";
    placed.verified_pool_owners = placed.pools;
    require(unwrap_or_throw(library.instantiate(library.entries[0], placed)).scopes.back().slot_accesses.front().value.pool == "participant/rank0");
    const auto deny = [](const auto & function) {
        try {
            function();
        } catch (const DiagnosticError & error) {
            require(error.diagnostic().code() == ErrorCode::unauthorized_rebinding);
            return;
        }
        throw std::runtime_error("unauthorized rebinding passed");
    };

    auto bad = library;
    auto inherited = library;
    auto & late = inherited.entries[0].frame.children[0].children[0];
    late.rebinding.reset();
    late.state_input = "late";
    auto local_input = invocation;
    local_input.state_inputs.emplace("late", late.state);
    unwrap_or_throw(inherited.validate_observations());
    require(unwrap_or_throw(inherited.instantiate(inherited.entries[0], local_input)).scopes.back().slot_accesses.front().value.pool == local.state_domain);
    local_input.pools["other"] = "other";
    local_input.state_inputs.at("late").slots = {"other"};
    deny([&] { unwrap_or_throw(inherited.instantiate(inherited.entries[0], local_input)); });

    auto kv = inherited;
    auto reader = *kv.definitions[0];
    reader.slot_accesses.clear();
    reader.kv_accesses = {{StateAccess::Read, {unwrap_or_throw(Expression::parse(0)), unwrap_or_throw(Expression::parse(1))}, endpoint(0), endpoint(1)}};
    reader.exports = {endpoint(0), endpoint(1)};
    kv.definitions[0] = unwrap_or_throw(TemplateDefinition::freeze(reader));
    auto owning_call = *kv.definitions[1];
    owning_call.events = {0, 0};
    owning_call.kv_accesses = reader.kv_accesses;
    owning_call.edges = {{endpoint(0), exported(0), Relation::Order}, {exported(1), endpoint(1), Relation::Order}};
    owning_call.children[0].contract = unwrap_or_throw(kv.call_interface(frame(0, 0)));
    kv.definitions[1] = unwrap_or_throw(TemplateDefinition::freeze(std::move(owning_call)));
    auto & ancestor = kv.entries[0].frame.children[0];
    auto & dependent = ancestor.children[0];
    for (auto * owner : {&ancestor, &dependent}) {
        owner->state_slots[0].slot_name = "kv:1";
        owner->state = {{{local.state_domain, 1, {64, 16, 32}}}, {}};
    }
    ancestor.rebinding->states[0].grant = ancestor.state_slots[0];
    auto parent_body = *kv.definitions[2];
    parent_body.children[0].contract = unwrap_or_throw(kv.call_interface(ancestor));
    kv.definitions[2] = unwrap_or_throw(TemplateDefinition::freeze(parent_body));
    auto actual = invocation;
    actual.state_inputs.emplace("late", dependent.state);
    unwrap_or_throw(kv.verify_rebindings(kv.entries[0].frame, &actual));
    ++actual.state_inputs.at("late").kv[0].layer;
    deny([&] { unwrap_or_throw(kv.verify_rebindings(kv.entries[0].frame, &actual)); });
    actual.state_inputs.at("late") = dependent.state;
    actual.state_inputs.at("late").kv[0].slice = {64, 32, 48};
    deny([&] { unwrap_or_throw(kv.verify_rebindings(kv.entries[0].frame, &actual)); });
    dependent.state.kv[0].slice = {64, 32, 48};
    deny([&] { unwrap_or_throw(kv.verify_rebindings(kv.entries[0].frame)); });
    dependent.state.kv[0].slice = {64, 16, 32};
    dependent.rebinding = ancestor.rebinding;
    actual.state_inputs.at("late") = dependent.state;
    actual.work = std::make_shared<const Json>(Json{{"members", Json::array({
        Json{{"id", "a"}, {"new_tokens", 1}, {"context_tokens", 0}}})}});
    unwrap_or_throw(kv.validate_observations());
    require(unwrap_or_throw(kv.instantiate(kv.entries[0], actual)).scopes.back().kv_accesses.front().value.slice.begin == 16);
    dependent.state.kv[0].slice = {64, 32, 48};
    actual.state_inputs.at("late") = dependent.state;
    deny([&] { unwrap_or_throw(TemplateLibrary::read(kv.document())); });
    deny([&] { unwrap_or_throw(kv.instantiate(kv.entries[0], actual)); });

    auto relay_body = *kv.definitions[1];
    relay_body.events.clear();
    relay_body.edges.clear();
    relay_body.kv_accesses.clear();
    relay_body.exports = {exported(0), exported(1)};
    auto relay = frame(kv.definitions.size(), 0);
    relay.state_slots = ancestor.state_slots;
    relay.pool_generations = ancestor.pool_generations;
    relay.rebinding = ancestor.rebinding;
    relay.children.push_back(dependent);
    kv.definitions.push_back(unwrap_or_throw(TemplateDefinition::freeze(relay_body)));
    auto enclosing = *kv.definitions[1];
    enclosing.children[0].contract = unwrap_or_throw(kv.call_interface(relay));
    kv.definitions[1] = unwrap_or_throw(TemplateDefinition::freeze(enclosing));
    ancestor.children[0] = std::move(relay);
    deny([&] { unwrap_or_throw(TemplateLibrary::read(kv.document())); });
    deny([&] { unwrap_or_throw(kv.instantiate(kv.entries[0], actual)); });
    auto & relayed = ancestor.children[0].children[0];
    relayed.state.kv[0].slice = {64, 16, 32};
    actual.state_inputs.at("late") = relayed.state;
    unwrap_or_throw(kv.validate_observations());
    require(unwrap_or_throw(kv.instantiate(kv.entries[0], actual)).scopes.back().kv_accesses.front().value.slice.begin == 16);
    auto & rebound = bad.entries[0].frame.children[0].children[0];
    rebound.rebinding->states[0].grant.permissions = {StateAccess::Write};
    read.slot_accesses.front().access = StateAccess::Write;
    bad.definitions[0] = unwrap_or_throw(TemplateDefinition::freeze(read));
    deny([&] { unwrap_or_throw(bad.validate_observations()); });
    deny([&] { unwrap_or_throw(bad.instantiate(bad.entries[0], invocation)); });
    const auto before = library.document();
    std::vector<TemplateLibrary *> libraries{&library, &bad};
    deny([&] { unwrap_or_throw(TemplateLibrary::link_local_implementations(libraries)); });
    require(library.document() == before);

    auto stale = invocation;
    stale.environment = std::make_shared<const Json>(Json{{"pool_generations", Json{{local.state_domain, 8}}}});
    deny([&] { unwrap_or_throw(library.instantiate(library.entries[0], stale)); });
    placed.environment = std::make_shared<const Json>(Json{{"pool_generations", Json{{"participant/rank0", 8}}}});
    deny([&] { unwrap_or_throw(library.instantiate(library.entries[0], placed)); });
    rebound = leaf;
    rebound.pool_generations[local.state_domain] = 8;
    deny([&] { unwrap_or_throw(bad.verify_rebindings(bad.entries[0].frame)); });
    const std::vector<Resource> distinct{library.resources[0], library.resources[1]};
    const std::vector<Resource> collapsed{library.resources[0], library.resources[0]};
    deny([&] { unwrap_or_throw(RebindingCertificate::verify_resources(distinct, collapsed)); });
    deny([&] { unwrap_or_throw(RebindingCertificate::verify_resources(collapsed, distinct)); });
    bad.definitions[0] = library.definitions[0];
    rebound = leaf;
    rebound.bindings = {{"participant_role", "sender"}, {"direction", "send"}};
    rebound.communication = CommunicationGroup{"channel", "transfer", {0, 1}, {0, 1}, 0, 0};
    rebound.rebinding->communication = RebindingCertificate::group(*bad.definitions[0], rebound);
    unwrap_or_throw(bad.verify_rebindings(bad.entries[0].frame));
    for (const auto field : {"participant_role", "direction"}) {
        const auto original = rebound.bindings.at(field);
        rebound.bindings[field] = "receive";
        deny([&] { unwrap_or_throw(bad.verify_rebindings(bad.entries[0].frame)); });
        rebound.bindings[field] = original;
    }
    rebound.communication->members = {0, 2};
    rebound.communication->required = {0, 2};
    deny([&] { unwrap_or_throw(bad.verify_rebindings(bad.entries[0].frame)); });
}

Expression expression(const Json & wire) {
    return unwrap_or_throw(Expression::parse(wire));
}

Json members_work(std::int64_t new_tokens) {
    return {{"members", Json::array({Json{{"id", "row/0"}, {"context_tokens", 0}, {"new_tokens", new_tokens}}})}};
}

std::string semantic_binding(const TemplateLibrary & library, std::string_view address) {
    constexpr std::string_view prefix = "/entries/";
    const auto ordinal = [&](std::string_view text) {
        const auto end = text.find('/');
        return static_cast<std::size_t>(std::stoull(std::string(text.substr(0, end))));
    };
    test::check(address.starts_with(prefix), "gap binding has an entry address");
    address.remove_prefix(prefix.size());
    const auto * binding = &library.entries.at(ordinal(address)).frame;
    address.remove_prefix(address.find('/') + std::string_view("/frame").size());
    while (!address.empty()) {
        test::check(address.starts_with("/children/"), "gap binding points to an ordinal child");
        address.remove_prefix(std::string_view("/children/").size());
        binding = &binding->children.at(ordinal(address));
        const auto end = address.find('/');
        address.remove_prefix(end == std::string_view::npos ? address.size() : end);
    }
    return unwrap_or_throw(library.frame_address(*binding));
}

Json normalize_gap(const TemplateLibrary & library, Json gap) {
    if (!gap.contains("cut")) return gap;
    auto & cut = gap["cut"];
    if (!cut.contains("binding")) return gap;
    cut["binding"] = semantic_binding(library, cut.at("binding").get<std::string>());
    for (auto & caller : cut["callers"].elements())
        caller["binding"] = semantic_binding(library, caller.at("binding").get<std::string>());
    return gap;
}

Json diagnostic_signature(const Diagnostic & diagnostic) {
    return {{"code", error_name(diagnostic.code())}, {"pointer", diagnostic.pointer()}, {"detail", diagnostic.detail()}};
}

Json selection_signature(const TemplateLibrary & library, const Result<SelectionResult> & selected) {
    if (!selected) return diagnostic_signature(selected.error());
    if (const auto * gap = std::get_if<SelectionGap>(&*selected)) return normalize_gap(library, gap->details);
    const auto & entry = std::get<TemplateEntry>(*selected);
    return {{"status", "covered"}, {"frame", unwrap_or_throw(library.frame_address(entry.frame))}};
}

void guard_properties(std::int64_t width) {
    const Parameters parameters{{"width", width}};
    const auto overflow = Json::array({"mul", "width", INT64_MAX});
    const auto division = Json::array({"floor_div", "width", 0});
    for (const auto & fault : {overflow, division}) {
        for (const auto reversed : {false, true}) {
            const auto wire = reversed ? Json::array({"and", fault, 0}) : Json::array({"and", 0, fault});
            const auto conjunction = expression(wire);
            const auto full = conjunction.evaluate_checked(parameters);
            const auto partial = expression(Json::array({"and", wire, "unbound"})).evaluate_conjuncts(parameters, {"unbound"});
            test::check(!full && !partial && diagnostic_signature(full.error()) == diagnostic_signature(partial.error()),
                        "bound arithmetic fault dominates false and suspended leaves");
            TemplateGuard clauses{{expression(reversed ? Json(0) : fault)}, expression(reversed ? fault : Json(0))};
            const auto all = clauses.evaluate(parameters);
            clauses.branches.push_back(Expression::parameter("unbound"));
            const auto available = clauses.evaluate_partial(parameters, {"unbound"});
            test::check(!all && !available && diagnostic_signature(all.error()) == diagnostic_signature(available.error()),
                        "template extents and branch guards use the same strict lattice");
        }
    }
    const auto both = expression(Json::array({"and", overflow, division})).evaluate_checked(parameters);
    const auto reversed = expression(Json::array({"and", division, overflow})).evaluate_checked(parameters);
    test::check(!both && !reversed && diagnostic_signature(both.error()) == diagnostic_signature(reversed.error()),
                "multiple bound faults use canonical precedence");
}

void rejected_and_faulting_candidates() {
    TemplateLibrary library;
    library.domain = Json::object();
    library.local_domain = Json::object();
    library.resources = {{{ResourceKind::Service, "fixture", false}, 0, "fixture"}};
    TemplateDefinition leaf;
    leaf.role = "query";
    leaf.implementation = "fixture";
    leaf.parameters = {"width"};
    leaf.resources = {library.resources.front()};
    leaf.events = {0, 0};
    leaf.work = {{0, WorkKind::Host, endpoint(0), endpoint(1)}};
    const auto freeze = [&](TemplateDefinition body) {
        const auto index = library.definitions.size();
        library.definitions.push_back(unwrap_or_throw(TemplateDefinition::freeze(std::move(body))));
        return index;
    };
    auto good = frame(freeze(leaf), 0);
    auto rejected = good;
    rejected.guard.extents = Expression::literal(0);
    const auto overflow = expression(Json::array({"mul", "width", INT64_MAX}));
    const auto fixed_call = TemplateCall{unwrap_or_throw(library.call_interface(good)),
                                         {{"width", Expression::parameter("width")}}, {}};
    const auto branch = [](Json slot) { return Json{{"child_slot", std::move(slot)}, {"guard", 1}, {"results", Json::object()}}; };
    const auto map = [&](Json branches) {
        return unwrap_or_throw(MapMembers::read({{"input", "members"}, {"member_slot", "row"}, {"index_slot", "i"},
            {"body", std::move(branches)}, {"results", Json::object()}, {"reductions", Json::object()}}));
    };
    const auto overlapping = map(Json::array({branch(nullptr), branch(nullptr)}));
    auto parent = leaf;
    parent.children = {fixed_call};
    parent.map_members = overlapping;
    auto root = frame(freeze(parent), 0);
    root.children = {rejected};
    const Parameters parameters{{"width", 4}};
    const auto work = members_work(1);
    const auto probe = [&](const TemplateFrame & candidate, bool gap, bool sibling = false) {
        library.entries = {{"query", Json::object(), candidate, {}}};
        if (sibling) library.entries.push_back({"query", Json::object(), good,
            {unwrap_or_throw(ObservedArguments::capture(parameters, unwrap_or_throw(admitted_members(work))))}});
        const auto selection = unwrap_or_throw(TemplateSelection::build(library));
        const auto selected = selection.select_result("query", Json::object(), parameters, {}, work);
        const auto query = selection.query({{"domain", library.domain}, {"action", "query"}, {"condition", Json::object()},
                                            {"parameters", parameters}, {"work", work}});
        if (gap) {
            require(selected && std::holds_alternative<SelectionGap>(*selected));
            require(query && query->at("status") == Json("unmatched_conditions"));
        } else if (sibling) {
            require(selected && std::get<TemplateEntry>(*selected).frame.definition == good.definition);
            require(query && query->at("status") == Json("covered") && query->at("observation") == Json(1));
        } else {
            require(!selected && selected.error().code() == ErrorCode::overflow);
            require(!query && diagnostic_signature(query.error()) == diagnostic_signature(selected.error()));
        }
    };
    probe(root, true);
    probe(root, false, true);
    parent.map_members.reset();
    root.definition = freeze(parent);
    root.guard.extents = overflow;
    probe(root, false);

    auto zero = leaf;
    zero.work.front().repeat = SymbolicRepeat{expression(Json::array({"add", "width", -4}))};
    auto zero_frame = frame(freeze(zero), 0);
    zero_frame.guard.extents = overflow;
    probe(zero_frame, false);

    auto mapped_parent = leaf;
    mapped_parent.map_members = map(Json::array({branch(0)}));
    mapped_parent.children = {fixed_call};
    mapped_parent.children[0].arguments["width"] = expression(Json::array({"add", "new_tokens", 1}));
    auto mapped = frame(freeze(mapped_parent), 0);
    mapped.children = {root};
    probe(mapped, false);

    auto map_fault = leaf;
    map_fault.map_members = overlapping;
    auto faulting = frame(freeze(map_fault), 0);
    faulting.guard.extents = overflow;
    probe(faulting, false, true);

    library.entries = {{"query", Json::object(), root, {}}};
    library.domain = {{"implementation", Json{{"framework_revision", "fixture"}}}};
    library.entries.front().frame.guard.extents = Expression::literal(1);
    const auto addressed = unwrap_or_throw(library.addressed_document(std::string(64, '0')));
    require(TemplateLibrary::read(addressed).has_value());
    for (const auto & row : {Json::array({0}), Json::array({0, 1, 567})}) {
        auto legacy = library.document();
        auto & causal = legacy["definitions"][root.definition]["children"][0]["contract"]["causality"];
        causal = Json::array({Json::array({0, 0}), row});
        const auto pointer = "/definitions/" + std::to_string(root.definition) + "/children/0/contract/causality/1";
        const auto bad_legacy = TemplateLibrary::read(legacy);
        require(!bad_legacy && bad_legacy.error().code() == ErrorCode::invalid_value && bad_legacy.error().pointer() == pointer);
        const auto bad_addressed = TemplateLibrary::read({{"schema_version", 2}, {"kind", "template_library"},
            {"bindings", Json{{"legacy_projection", legacy}}}});
        require(!bad_addressed && bad_addressed.error().code() == ErrorCode::invalid_value &&
                bad_addressed.error().pointer() == "/bindings/legacy_projection" + pointer);
        for (std::size_t index = 0; index < legacy["definitions"].size(); ++index)
            legacy["definitions"][index]["id"] = wire_ordinal(index);
        const auto bad_split = TemplateLibrary::read(legacy, &legacy);
        require(!bad_split && bad_split.error().code() == ErrorCode::invalid_value && bad_split.error().pointer() == pointer);

        auto bad_objects = addressed;
        auto & definitions = bad_objects["objects"]["definitions"].members();
        const auto definition = std::ranges::find_if(definitions, [](const auto & item) {
            return !item.second.at("child_slots").empty();
        });
        require(definition != definitions.end());
        definition->second["child_slots"][0]["contract"]["causality"] = Json::array({row});
        const auto object_pointer = "/objects/definitions/" + definition->first + "/child_slots/0/contract/causality/0";
        const auto parsed = TemplateLibrary::read(bad_objects);
        test::check(!parsed && parsed.error().code() == ErrorCode::invalid_value && parsed.error().pointer() == object_pointer,
                    parsed ? "accepted malformed addressed causality" : parsed.error().pointer() + " " + parsed.error().detail());
        bad_objects["bindings"]["legacy_projection"]["entries"][0]["frame"]["definition"] =
            wire_ordinal(library.definitions.size());
        const auto combined = TemplateLibrary::read_result(bad_objects);
        test::check(!combined && combined.error().code() == ErrorCode::invalid_value && combined.error().pointer() == object_pointer,
                    "addressed causality must precede the projection's missing definition");
    }
}

void packing_proof_requires_input() {
    TemplateLibrary library;
    library.domain = Json::object();
    library.local_domain = Json::object();
    library.resources = {{{ResourceKind::Thread, "control", true}, 0, "fixture"}};
    TemplateDefinition body;
    body.role = "query";
    body.implementation = "fixture";
    body.resources = {library.resources.front()};
    body.events = {0};
    const auto zero = Expression::literal(0);
    const auto packing = std::make_shared<const RowPacking>(RowPacking{"table", zero, zero, {zero, zero}});
    body.ports = {{"packed", Direction::Output, PortUse::Data, Relation::Data, endpoint(0), TensorRule{"fp16", {zero}, packing}}};
    auto root = frame(0, 1);
    root.tensors[0] = TensorBinding{"packed", "packed", 0, false, {}, ""};
    library.definitions = {unwrap_or_throw(TemplateDefinition::freeze(std::move(body)))};
    library.entries = {{"query", Json::object(), root, {}}};
    const auto selection = unwrap_or_throw(TemplateSelection::build(library));
    const Parameters parameters;
    const auto empty = Json{{"members", Json::array()}};
    auto selected = unwrap_or_throw(selection.select("query", Json::object(), parameters, {}, empty));
    require(selected.proof && selected.proof->packing_input);
    const auto object = std::make_shared<const Json>(Json::object());
    GraphInvocation invocation{parameters, library.resources, std::make_shared<const Json>(empty), "packing", object, library.domain, {}};
    require(library.instantiate(selected, invocation).has_value());
    invocation.work = object;
    const auto with_proof = library.instantiate(selected, invocation);
    selected.proof.reset();
    const auto without_proof = library.instantiate(selected, invocation);
    require(!with_proof && !without_proof && with_proof.error().pointer() == "/work/members" &&
            diagnostic_signature(with_proof.error()) == diagnostic_signature(without_proof.error()));
}

void fixed_row_ownership() {
    TemplateLibrary library;
    library.domain = Json::object();
    library.local_domain = Json::object();
    library.resources = {{{ResourceKind::Service, "copy", false}, 0, "fixture"}};
    TemplateDefinition child;
    child.role = "guard_child";
    child.implementation = "fixture";
    child.parameters = {"elements"};
    child.resources = {library.resources.front()};
    child.events = {0};
    const auto freeze = [&](const TemplateDefinition & body) {
        const auto id = library.definitions.size();
        library.definitions.push_back(unwrap_or_throw(TemplateDefinition::freeze(body)));
        return id;
    };
    auto guard_child = frame(freeze(child), 0);
    child.role = "row_copy";
    child.exports = {endpoint(0)};
    const auto elements = Expression::parameter("elements");
    child.ports = {{"source", Direction::Input, PortUse::Data, Relation::Data, endpoint(0), TensorRule{"fp16", {elements}}},
                   {"destination", Direction::Output, PortUse::Data, Relation::Data, endpoint(0), TensorRule{"fp16", {elements}}}};
    child.children = {{unwrap_or_throw(library.call_interface(guard_child)), {{"elements", elements}}, {}}};
    auto writer = frame(freeze(child), 2);
    writer.children = {guard_child};
    writer.tensors = {TensorBinding{"source", "table", 0, false, {}, ""},
                      TensorBinding{"destination", "packed", 0, false, std::vector<std::size_t>{0}, ""}};
    auto parent = child;
    parent.role = "query";
    parent.parameters.clear();
    const auto zero = Expression::literal(0), one = Expression::literal(1);
    const auto packing = std::make_shared<const RowPacking>(RowPacking{"table", one, one, {zero, one}});
    parent.ports = {{"packed", Direction::Output, PortUse::Data, Relation::Data, endpoint(0), TensorRule{"fp16", {one}, packing}}};
    parent.children = {{unwrap_or_throw(library.call_interface(writer)), {{"elements", Expression::literal(2)}}, {},
                        std::make_shared<const RowCall>(RowCall{0, "packed", "source", "destination"})}};
    parent.edges = {{exported(0), endpoint(0), Relation::Data}};
    auto root = frame(freeze(parent), 1);
    parent.children[0].arguments["elements"] = one;
    const auto good_id = freeze(parent);
    root.tensors[0] = TensorBinding{"packed", "packed", 0, false, {}, ""};
    root.children = {writer};
    library.entries = {{"query", Json::object(), root, {}}};
    const auto work = members_work(1);
    const Parameters parameters;
    const auto bad = unwrap_or_throw(TemplateSelection::build(library)).select_result("query", Json::object(), parameters, {}, work);
    require(!bad && bad.error().detail() == "row call does not own the declared member and destination slice");
    const auto bad_shape = root;
    root.definition = good_id;
    library.entries.push_back({"query", Json::object(), root, {}});
    const auto selected = unwrap_or_throw(unwrap_or_throw(TemplateSelection::build(library)).select(
        "query", Json::object(), parameters, {}, work));
    require(selected.frame.definition == good_id);
    GraphInvocation call{parameters, library.resources, std::make_shared<const Json>(work), "row",
                         std::make_shared<const Json>(Json::object()), library.domain, {}};
    require(unwrap_or_throw(library.instantiate(selected, call)).scopes.size() == 3);

    const auto query = [&](const TemplateSelection & index, const Json & input) {
        return index.query({{"domain", library.domain}, {"action", "query"}, {"condition", Json::object()},
                            {"parameters", parameters}, {"work", input}});
    };
    const auto probe_fault = [&](const TemplateFrame & invalid, const TemplateFrame & valid, const Json & input,
                                 std::string_view detail) {
        library.entries = {{"query", Json::object(), invalid, {}}};
        const auto rejected = unwrap_or_throw(TemplateSelection::build(library));
        const auto failed = rejected.select_result("query", Json::object(), parameters, {}, input);
        const auto report = query(rejected, input);
        require(!failed && failed.error().code() == ErrorCode::invalid_value && failed.error().detail() == detail);
        require(!report && diagnostic_signature(report.error()) == diagnostic_signature(failed.error()));
        auto invocation = call;
        invocation.work = std::make_shared<const Json>(input);
        const auto graph = library.instantiate(library.entries.front(), invocation);
        require(!graph && diagnostic_signature(graph.error()) == diagnostic_signature(failed.error()));
        library.entries.push_back({"query", Json::object(), valid, {}});
        for (const auto reverse : {false, true}) {
            if (reverse) std::ranges::reverse(library.entries);
            const auto index = unwrap_or_throw(TemplateSelection::build(library));
            auto match = unwrap_or_throw(index.select("query", Json::object(), parameters, {}, input));
            require(match.frame.document() == valid.document() && unwrap_or_throw(query(index, input)).at("status") == Json("covered"));
            require(library.instantiate(match, invocation).has_value());
        }
    };
    for (const auto & path : {std::optional<std::vector<std::size_t>>{}, std::optional(std::vector<std::size_t>{}),
                             std::optional(std::vector<std::size_t>{0, 0})}) {
        auto invalid = root;
        invalid.children[0].tensors[1]->writer = path;
        probe_fault(invalid, root, work, "row call does not own the declared member and destination slice");
    }
    auto wrong_storage = root;
    wrong_storage.children[0].tensors[1]->storage = "other";
    probe_fault(wrong_storage, root, work, "row call does not own the declared member and destination slice");

    auto two_members = work;
    two_members["members"].push_back(Json{{"id", "row/1"}, {"context_tokens", 1}, {"new_tokens", 1}});
    const auto two = Expression::literal(2);
    parent.ports[0].tensor = TensorRule{"fp16", {two}, std::make_shared<const RowPacking>(RowPacking{"table", two, one, {zero, one}})};
    auto missing = root;
    missing.definition = freeze(parent);
    auto second = writer;
    second.tensors[1]->writer = std::vector<std::size_t>{1};
    parent.children.push_back(parent.children.front());
    parent.edges.push_back({ChildExportRef{0, 1}, endpoint(0), Relation::Data});
    auto duplicate = root;
    duplicate.definition = freeze(parent);
    duplicate.children.push_back(second);
    auto other_row = *parent.children[1].row;
    other_row.member = 1;
    parent.children[1].row = std::make_shared<const RowCall>(std::move(other_row));
    auto valid = duplicate;
    valid.definition = freeze(parent);
    probe_fault(duplicate, valid, two_members, "row call does not own the declared member and destination slice");
    probe_fault(missing, valid, two_members, "packed output has a member without a row writer");
    auto split_source = valid;
    split_source.children[1].tensors[0]->storage = "other";
    probe_fault(split_source, valid, two_members, "row call does not own the declared member and destination slice");

    auto cut = bad_shape;
    cut.children[0].children[0].guard.extents = zero;
    const auto probe_gap = [&] {
        library.entries = {{"query", Json::object(), cut, {}}};
        const auto index = unwrap_or_throw(TemplateSelection::build(library));
        const auto outcome = index.select_result("query", Json::object(), parameters, {}, work);
        require(outcome && std::holds_alternative<SelectionGap>(*outcome));
        require(unwrap_or_throw(query(index, work)).at("status") == Json("unmatched_conditions"));
    };
    probe_gap();
    auto mapped = *library.definitions[bad_shape.definition];
    mapped.edges.clear();
    mapped.map_members = unwrap_or_throw(MapMembers::read({{"input", "members"}, {"member_slot", "row"},
        {"index_slot", "i"}, {"body", Json::array({Json{{"child_slot", 0}, {"guard", 1}, {"results", Json::object()}}})},
        {"results", Json::object()}, {"reductions", Json::object()}}));
    cut.definition = freeze(mapped);
    probe_gap();

    mapped.ports = parent.ports;
    mapped.children[0] = parent.children[0];
    mapped.empty_members_no_effects = true;
    mapped.member_edges = {{{exported(0), endpoint(0), Relation::Data}, false}};
    auto mapped_valid = root;
    mapped_valid.children[0].tensors[0]->external = true;
    mapped_valid.definition = freeze(mapped);
    auto map_document = mapped.map_members->document();
    map_document["input"] = "prebuilt_members";
    mapped.map_members = unwrap_or_throw(MapMembers::read(map_document));
    auto mapped_missing = mapped_valid;
    mapped_missing.definition = freeze(mapped);
    two_members["prebuilt_members"] = Json::array();
    call.storage.emplace("table", StorageBinding{"table", 0});
    probe_fault(mapped_missing, mapped_valid, two_members, "packed output has a member without a row writer");

    const auto probe_covered = [&](const TemplateFrame & binding, const Json & input) {
        library.entries = {{"query", Json::object(), binding, {}}};
        const auto index = unwrap_or_throw(TemplateSelection::build(library));
        const auto match = unwrap_or_throw(index.select("query", Json::object(), parameters, {}, input));
        require(unwrap_or_throw(query(index, input)).at("status") == Json("covered"));
        auto invocation = call;
        invocation.work = std::make_shared<const Json>(input);
        require(unwrap_or_throw(library.instantiate(match, invocation)).scopes.size() == 1);
    };
    auto zero_slices = mapped;
    zero_slices.ports[0].tensor = TensorRule{"fp16", {zero}, std::make_shared<const RowPacking>(RowPacking{"table", zero, one, {zero, one}})};
    auto empty_mapped = mapped_missing;
    empty_mapped.definition = freeze(zero_slices);
    probe_covered(empty_mapped, Json{{"members", Json::array()}, {"prebuilt_members", Json::array()}});

    auto monolithic = mapped;
    monolithic.map_members.reset();
    monolithic.empty_members_no_effects = false;
    monolithic.children.clear();
    monolithic.member_edges.clear();
    auto monolithic_root = root;
    monolithic_root.children.clear();
    monolithic_root.definition = freeze(monolithic);
    call.storage.clear();
    probe_covered(monolithic_root, two_members);

    auto middle = *library.definitions[good_id];
    middle.ports.clear();
    auto deep_row = *middle.children[0].row;
    deep_row.packing_depth = 2;
    middle.children[0].row = std::make_shared<const RowCall>(std::move(deep_row));
    auto mid = frame(freeze(middle), 0);
    auto deep_writer = writer;
    deep_writer.tensors[1]->writer = std::vector<std::size_t>{0, 0};
    mid.children = {deep_writer};
    auto outer = middle;
    outer.edges.clear();
    outer.parameters = {"cap"};
    outer.fixed = {"cap"};
    outer.events.push_back(0);
    outer.work = {{0, WorkKind::Host, endpoint(0), endpoint(1), {},
                   SymbolicRepeat{Expression::parameter("cap")}}};
    outer.children = {{unwrap_or_throw(library.call_interface(mid)), {}, {}}};
    auto capped = frame(freeze(outer), 0);
    capped.children = {mid};
    capped.constants = {{"cap", 0}};
    auto uncapped = capped;
    uncapped.constants["cap"] = 1;
    library.entries = {{"query", Json::object(), capped, {}}, {"query", Json::object(), uncapped, {}}};
    std::optional<Json> expected;
    for (const auto reverse : {false, true}) {
        if (reverse) std::ranges::reverse(library.entries);
        const auto index = unwrap_or_throw(TemplateSelection::build(library));
        for (const auto memoize : {false, true}) {
            const auto outcome = index.select_result("query", Json::object(), parameters, {}, work, memoize);
            require(!outcome && outcome.error().code() == ErrorCode::invalid_value);
            if (!expected) expected = diagnostic_signature(outcome.error());
            require(diagnostic_signature(outcome.error()) == *expected);
        }
        const auto report = query(index, work);
        require(!report && diagnostic_signature(report.error()) == *expected);
    }

    outer.children.clear();
    outer.map_members = unwrap_or_throw(MapMembers::read({{"input", "members"}, {"member_slot", "row"},
        {"index_slot", "i"}, {"body", Json::array({Json{{"child_slot", nullptr}, {"guard", 1}, {"results", Json::object()}},
                                                   Json{{"child_slot", nullptr}, {"guard", 1}, {"results", Json::object()}}})},
        {"results", Json::object()}, {"reductions", Json::object()}}));
    capped.definition = freeze(outer);
    capped.children.clear();
    library.entries = {{"query", Json::object(), capped, {}}};
    const auto index = unwrap_or_throw(TemplateSelection::build(library));
    const auto outcome = index.select_result("query", Json::object(), parameters, {}, work);
    const auto report = query(index, work);
    require(!outcome && outcome.error().code() == ErrorCode::invalid_value);
    require(!report && diagnostic_signature(report.error()) == diagnostic_signature(outcome.error()));
}

void selection_properties() {
    enum class Candidate { plain, equivalent, conflict, first_cut, second_cut, overflow, child_ambiguity, zero, packing, map };
    using enum Candidate;
    constexpr std::array triples{
        std::array{plain, equivalent, overflow}, std::array{plain, conflict, child_ambiguity},
        std::array{first_cut, second_cut, first_cut}, std::array{plain, zero, packing},
        std::array{zero, first_cut, second_cut}, std::array{plain, map, overflow},
        std::array{first_cut, equivalent, child_ambiguity}, std::array{packing, second_cut, overflow}
    };
    test::seeded_cases(0x25C011, 48, "selection algebra", [&](std::size_t index, std::mt19937_64 & random) {
        const auto width = INT64_C(2) + static_cast<std::int64_t>(random() % 31);
        guard_properties(width);
        const Parameters arguments{{"width", width}};
        const auto work = members_work(width);
        TemplateLibrary library;
        library.domain = Json::object();
        library.local_domain = Json::object();
        library.resources = {{{ResourceKind::Service, "fixture", false}, 0, "fixture"}};
        TemplateDefinition base;
        base.role = "query";
        base.implementation = "fixture";
        base.parameters = {"width", "fixed"};
        base.fixed = {"fixed"};
        base.resources = {library.resources.front()};
        base.events = {0, 0};
        base.work = {{0, WorkKind::Host, endpoint(0), endpoint(1)}};
        const auto freeze = [&](TemplateDefinition body) {
            const auto ordinal = library.definitions.size();
            library.definitions.push_back(unwrap_or_throw(TemplateDefinition::freeze(std::move(body))));
            return ordinal;
        };
        const auto binding = [&](std::size_t definition, std::size_t ports) {
            auto selected = frame(definition, ports);
            selected.constants = {{"fixed", 1}};
            return selected;
        };
        const auto make = [&](Candidate kind) {
            auto body = base;
            auto selected = binding(0, 0);
            switch (kind) {
            case plain: break;
            case equivalent: selected.guard.extents = expression(Json::array({"le", 1, "width"})); break;
            case conflict: body.work.front().repeat = FixedRepeat{unwrap_or_throw(PositiveRepeat::make(2))}; break;
            case first_cut: selected.guard.extents = expression(Json::array({"lt", "width", 0})); break;
            case second_cut: selected.guard.extents = expression(Json::array({"eq", "width", 0})); break;
            case overflow:
                selected.guard.extents = expression(Json::array({"and", 0, Json::array({"mul", "width", INT64_MAX})}));
                break;
            case child_ambiguity: {
                auto child = base;
                child.ports = {{"enter", Direction::Input, PortUse::Control, Relation::Control, endpoint(0), {}},
                               {"leave", Direction::Output, PortUse::Control, Relation::Control, endpoint(1), {}}};
                auto child_frame = binding(freeze(child), child.ports.size());
                child_frame.site = "z-child";
                child_frame.bindings["local_implementation"] = Json::object();
                child.work.front().repeat = FixedRepeat{unwrap_or_throw(PositiveRepeat::make(2))};
                library.implementations.push_back({unwrap_or_throw(library.local_contract(child_frame, {0})),
                                                   freeze(child), child_frame.guard});
                body.children.push_back({unwrap_or_throw(library.call_interface(child_frame)),
                                         {{"width", Expression::parameter("width")}}, {}});
                selected.children.push_back(std::move(child_frame));
                break;
            }
            case zero:
                body.work.front().repeat = SymbolicRepeat{expression(Json::array({"add", "width", -width}))};
                break;
            case packing: {
                const auto rule = std::make_shared<const RowPacking>(RowPacking{"table",
                    Expression::literal(1), Expression::literal(width),
                    {Expression::literal(0), Expression::parameter("new_tokens")}});
                body.ports = {{"packed", Direction::Output, PortUse::Data, Relation::Data, endpoint(1),
                               TensorRule{"fp16", {Expression::literal(width - 1)}, rule}}};
                selected.tensors = {TensorBinding{"value", "storage", 0, false, {}, ""}};
                break;
            }
            case map: {
                const Json skip{{"child_slot", nullptr}, {"guard", 1}, {"results", Json::object()}};
                body.map_members = unwrap_or_throw(MapMembers::read({{"input", "members"}, {"member_slot", "row"},
                    {"index_slot", "i"}, {"body", Json::array({skip, skip})},
                    {"results", Json::object()}, {"reductions", Json::object()}}));
                break;
            }
            }
            selected.definition = freeze(std::move(body));
            return TemplateEntry{"query", Json::object(), std::move(selected), {}};
        };
        const auto & patterns = triples[index % triples.size()];
        const std::array entries{make(patterns[0]), make(patterns[1]), make(patterns[2])};
        const Json demand{{"domain", library.domain}, {"action", "query"}, {"condition", Json::object()},
                          {"parameters", arguments}, {"work", work}};
        const auto verify = [&]() {
            const auto selection = unwrap_or_throw(TemplateSelection::build(library));
            SelectionMemoStats stats;
            const auto selected = selection.select_result("query", Json::object(), arguments, {}, work, true, &stats);
            const auto plain_result = selection.select_result("query", Json::object(), arguments, {}, work, false);
            const auto result = selection_signature(library, selected);
            test::check(result == selection_signature(library, plain_result), "memoization preserves the whole decision");
            test::check(stats.entries <= 128 && stats.retained_bytes <= 512 * 1024, "memoization honors both caps");
            const auto query = selection.query(demand);
            if (!selected) test::check(!query && diagnostic_signature(query.error()) == result, "query uses the selection fault");
            else if (std::holds_alternative<SelectionGap>(*selected))
                test::check(query && normalize_gap(library, *query) == result, "query uses the complete selection gap");
            else test::check(query && query->at("status") == Json("covered"), "query covers the chosen realization");
            return result;
        };

        std::array<std::size_t, 3> order{0, 1, 2};
        std::optional<Json> expected;
        do {
            library.entries = {entries[order[0]], entries[order[1]], entries[order[2]]};
            auto outcome = verify();
            if (!expected) expected = outcome;
            test::check(outcome == *expected, "permutations commute");
            library.entries.insert(library.entries.begin() + 1, entries[order[random() % order.size()]]);
            test::check(verify() == *expected, "duplicate candidates are idempotent");
        } while (std::ranges::next_permutation(order).found);
        if (index % triples.size() == 1) {
            test::check(expected->at("detail") == Json("different templates apply at query"), "parent and child ambiguity join by minimum site");
            for (const auto & groups : {std::array{1, 1, 2}, std::array{1, 2, 1}, std::array{1, 2, 3}}) {
                library.entries.assign(entries.begin(), entries.end());
                for (std::size_t i = 0; i < groups.size(); ++i) library.entries[i].frame.constants["fixed"] = groups[i];
                test::check(verify() == *expected, "family groupings associate at the root comparison site");
            }
        }
        if (index % triples.size() == 2)
            test::check(expected->at("cut").at("cause") == Json("competing_calls"), "equal-cause distinct witnesses compete");
        if (index % triples.size() == 3 || index % triples.size() == 0)
            test::check(expected->at("status") == Json("covered"), "qualified sibling defeats ordinary geometry and guard faults");
        if (index % triples.size() == 5)
            test::check(expected->at("pointer") == Json("/map_members/body"), "real map ambiguity remains independent of viable matches");
    });
}

void cross_definition_memo() {
    TemplateLibrary library;
    library.domain = Json::object();
    library.local_domain = Json::object();
    library.resources = {{{ResourceKind::Service, "fixture", false}, 0, "fixture"}};
    TemplateDefinition base;
    base.role = "query";
    base.implementation = "fixture";
    base.resources = {library.resources.front()};
    base.parameters = {"width"};
    base.events = {0, 0};
    base.work = {{0, WorkKind::Host, endpoint(0), endpoint(1)}};
    const auto add = [&](const TemplateDefinition & definition) {
        const auto ordinal = library.definitions.size();
        library.definitions.push_back(unwrap_or_throw(TemplateDefinition::freeze(definition)));
        return frame(ordinal, 0);
    };
    const auto descendant = add(base);
    const auto call = [&](const TemplateFrame & bound) -> TemplateCall {
        return {unwrap_or_throw(library.call_interface(bound)), {{"width", Expression::parameter("width")}}, {}};
    };
    auto parent = base;
    parent.children = {call(descendant)};
    auto first = add(parent);
    first.children = {descendant};
    parent.work.front().repeat = SymbolicRepeat{Expression::parameter("width")};
    auto second = add(parent);
    second.children = {descendant};
    auto grandparent = base;
    grandparent.children = {call(first)};
    auto denied = add(grandparent);
    denied.guard.extents = Expression::literal(0);
    auto with_first = denied, with_second = denied;
    with_first.children = {first};
    with_second.children = {second};
    grandparent.work.front().repeat = SymbolicRepeat{Expression::parameter("width")};
    auto allowed = add(grandparent);
    allowed.children = {first};
    library.entries = {{"query", Json::object(), with_first, {}}, {"query", Json::object(), with_second, {}},
                       {"query", Json::object(), allowed, {}}};
    const auto choose = unwrap_or_throw(TemplateSelection::build(library));
    SelectionMemoStats memo;
    const Parameters parameters{{"width", 1}};
    const auto selected = choose.select_result("query", Json::object(), parameters, {}, nullptr, true, &memo);
    require(selected && std::holds_alternative<TemplateEntry>(*selected));
    require(memo.hits == 1 && memo.entries == 3 && memo.retained_bytes <= 512 * 1024);
    require(selection_signature(library, selected) ==
            selection_signature(library, choose.select_result("query", Json::object(), parameters, {}, nullptr, false)));
    SelectionMemoStats empty;
    const auto missing = choose.select_result("missing", Json::object(), parameters, {}, nullptr, true, &empty);
    require(missing && std::holds_alternative<SelectionGap>(*missing) && empty.retained_bytes == 0 && empty.entries == 0);

    const std::string key(600 * 1024, 'p');
    base.parameters = {key};
    auto oversized = add(base);
    library.entries = {{"query", Json::object(), oversized, {}}};
    const auto capped = unwrap_or_throw(TemplateSelection::build(library));
    SelectionMemoStats budget;
    const Parameters large{{key, 1}};
    const auto still_selected = capped.select_result("query", Json::object(), large, {}, nullptr, true, &budget);
    require(still_selected && std::holds_alternative<TemplateEntry>(*still_selected) && budget.retained_bytes == 0);
    require(selection_signature(library, still_selected) ==
            selection_signature(library, capped.select_result("query", Json::object(), large, {}, nullptr, false)));
}

void position_properties(std::size_t index, std::mt19937_64 & random) {
    const auto k = static_cast<std::int64_t>(random() % 10) - 1;
    const auto operation = std::array<std::string_view, 3>{"eq", "le", "lt"}[index % 3];
    const bool reverse = (index / 3) % 2 != 0;
    const auto guard = reverse ? Json::array({operation, k, "i"}) : Json::array({operation, "i", k});
    const auto read = [](const Json & predicate) {
        return unwrap_or_throw(MapMembers::read({{"input", "members"}, {"member_slot", "row"}, {"index_slot", "i"},
            {"body", Json::array({Json{{"child_slot", 0}, {"guard", predicate}, {"results", Json::object()}}})},
            {"results", Json::object()}, {"reductions", Json::object()}}));
    };
    const auto map = read(guard);
    const auto formula = [&](std::int64_t position) {
        const auto a = reverse ? k : position;
        const auto b = reverse ? position : k;
        if (operation == "eq") return a == b;
        if (operation == "le") return a <= b;
        return a < b;
    };
    unsigned possible = 0, excluded = 0;
    for (std::int64_t position = 0; position <= 12; ++position)
        (formula(position) ? possible : excluded) |= 1U << std::min(position, INT64_C(2));
    test::check(map.positions().front().mask == static_cast<PositionMask>(possible) &&
        map.positions().front().exact == ((possible & excluded) == 0), "phase mask and universality match the threshold oracle");

    const auto dependent = read(Json::array({"eq", "row.new_tokens", k}));
    const auto checked = read(Json::array({"lt", Json::array({"add", "i", INT64_MAX}), 0}));
    const auto dead = read(Json::array({"lt", "i", 0}));
    test::check(!dependent.positions().front().exact && !checked.positions().front().exact &&
                checked.positions().front().mask == PositionMask::all &&
                dead.positions().front().mask == PositionMask::none && dead.positions().front().exact,
                "row observations and possible overflow cannot certify an index phase");
}

void malformed_native(std::size_t index, const Json & bad) {
    GraphBuilder graph;
    auto environment = Json{{"framework", "sglang"}};
    graph.scopes.resize(2);
    graph.scopes[0].info.role = "window";
    graph.scopes[1].info.parent = 0;
    auto & call = graph.scopes[1].info;
    call.role = "signal_wait";
    call.site = "mutated";
    call.bindings = Json::object();
    Json work = Json::object();
    std::string pointer = "/scopes/1/bindings/device_wait";
    switch (index % 12) {
    case 0: environment["framework"] = bad; pointer = "/environment/framework"; break;
    case 1: break;
    case 2: call.bindings["device_wait"] = bad; break;
    case 3: call.bindings["device_wait"] = true; pointer = "/scopes/1/work/context"; break;
    case 4: call.bindings["device_wait"] = true; work["context"] = bad; pointer = "/scopes/1/work/context"; break;
    case 5: call.role = "signal_record"; work["context"] = Json::object(); pointer = "/scopes/1/work/context/record_stream"; break;
    case 6: call.role = "stream_wait"; call.bindings["streams"] = bad; pointer = "/scopes/1/bindings/streams"; break;
    case 7: call.role = "gather"; call.bindings["collective"] = bad; pointer = "/scopes/1/bindings/collective"; break;
    case 8: call.role = "transfer_send"; pointer = "/scopes/1/bindings/dtype"; break;
    case 9: call.role = "segment"; pointer = "/scopes/1/bindings/segment"; break;
    case 10:
        call.role = "segment";
        call.bindings["segment"] = Json{{"owner", "result"}};
        pointer = "/scopes/1/work/continuation";
        break;
    case 11:
        graph.scopes.resize(1);
        graph.scopes[0].info.role = "expert_compute";
        pointer = "/scopes/0/parent";
        break;
    }
    graph.environment = std::make_shared<const Json>(std::move(environment));
    for (auto & scope : graph.scopes) {
        scope.info.work = std::make_shared<const Json>(scope.info.parent ? work : Json::object());
        if (!scope.info.bindings.is_object()) scope.info.bindings = Json::object();
    }
    const auto described = sglang::NativeTemplates::describe(unwrap_or_throw(std::move(graph).freeze()));
    test::check(!described && described.error().pointer() == pointer, "malformed native scope returns its field diagnostic");
}

void specialization_properties() {
    test::seeded_cases(0x25C030, 48, "template specialization and malformed boundaries",
        [](std::size_t index, std::mt19937_64 & random) {
        const auto x = INT64_C(1) + static_cast<std::int64_t>(random() % 19);
        const auto stride = INT64_C(1) + static_cast<std::int64_t>(random() % 5);
        const auto extra = static_cast<std::int64_t>(random() % 4);
        const Parameters parameters{{"x", x}};
        const auto extent = expression(Json::array({"add", Json::array({"mul", "x", stride}), extra}));
        const TensorRule tensor{"fp16", {extent, Expression::literal(2)}};
        TemplateLibrary library;
        library.domain = {{"implementation", Json{{"framework_revision", "fixture"}}}};
        library.local_domain = Json::object();
        library.resources = {{{ResourceKind::Service, "transfer", false}, 0, "fixture"}};
        TemplateDefinition body;
        body.role = "query";
        body.implementation = "fixture";
        body.parameters = {"x"};
        body.resources = {library.resources.front()};
        body.events = {0, 0};
        body.work = {{0, WorkKind::Transfer, endpoint(0), endpoint(1),
            std::make_shared<const TensorCopy>(TensorCopy{"payload", tensor, 2, "fixture", "fixture", "h2d"}),
            SymbolicRepeat{Expression::parameter("x")}}};
        body.ports = {{"value", Direction::Output, PortUse::Data, Relation::Data, endpoint(1), tensor}};
        library.definitions = {unwrap_or_throw(TemplateDefinition::freeze(body))};
        auto binding = frame(0, 1);
        binding.tensors[0] = TensorBinding{"value", "storage", 0, false, {}, ""};
        const auto work = std::make_shared<const Json>(Json::object());
        const auto environment = std::make_shared<const Json>(Json::object());
        library.entries = {{"query", Json{{"tag", 0}}, binding, {{parameters, {}}}},
                           {"query", Json{{"tag", 1}}, binding, {{{{"x", x + 1}}, {}}}}};
        const auto selector = unwrap_or_throw(TemplateSelection::build(library));
        const auto selected = unwrap_selection_or_throw(selector.select_result("query", Json{{"tag", 0}}, parameters, {}, *work));
        const auto graph = unwrap_or_throw(library.instantiate(selected,
            {parameters, library.resources, work, "specialization", environment, library.domain, {}}));
        const auto & port = graph.scopes.front().ports.front();
        const auto & piece = graph.work.front();
        const auto expected_extent = x * stride + extra;
        test::check(port.tensor && port.tensor->shape == std::vector<std::int64_t>{expected_extent, 2} &&
                    piece.repeat_count.value() == x && piece.copy->bytes(parameters) == 4 * expected_extent,
                    "materialized tensor geometry, bytes and repeat match the integer formula");

        constexpr std::string_view digest = "fixture";
        const auto objects = unwrap_or_throw(library.addressed_document(digest)).at("objects");
        auto reordered = library;
        std::ranges::reverse(reordered.entries);
        reordered.entries.front().observations.insert({{{"x", x + 2}}, {}});
        const auto after_order = unwrap_or_throw(reordered.addressed_document(digest)).at("objects");
        for (const auto key : {"definitions", "interfaces", "frames"})
            test::check(objects.at(key) == after_order.at(key), "addressed objects ignore observations and entry ordering");
        body.ports[0].tensor->shape[0] = expression(Json::array({"add", "x", stride + extra + 1}));
        reordered.definitions[0] = unwrap_or_throw(TemplateDefinition::freeze(body));
        const auto changed = unwrap_or_throw(reordered.addressed_document(digest)).at("objects");
        for (const auto key : {"definitions", "interfaces", "frames"})
            test::check(objects.at(key) != changed.at(key), "structural geometry changes its transitive content IDs");

        position_properties(index, random);
        const auto bad = std::array<Json, 3>{Json::array(), nullptr, Json(17)}[random() % 3];
        auto malformed = library.document();
        switch (index % 5) {
        case 0: malformed["resources"] = nullptr; break;
        case 1: malformed["definitions"] = 17; break;
        case 2: malformed["entries"] = Json::object(); break;
        case 3: malformed["entries"].elements().front()["frame"]["guard"] = bad; break;
        case 4: malformed["entries"].elements().front()["frame"]["tensors"] = nullptr; break;
        }
        const auto rejected = TemplateLibrary::read(malformed);
        test::check(!rejected, "malformed library returns a typed error");
        auto certified = binding;
        certified.communication = CommunicationGroup{"channel", "transfer", {0, 1}, {0, 1}, 0, 0};
        certified.rebinding = RebindingCertificate{};
        certified.rebinding->source_resources = library.resources;
        certified.rebinding->target_resources = library.resources;
        certified.rebinding->communication = RebindingCertificate::group(*library.definitions.front(), certified);
        const Json valid_environment{{"parallel", Json{{"rank", 0}}}};
        const Json valid_work{{"transfer", Json{{"members", Json::array({0, 1})}, {"channel", "channel"}}}};
        GraphInvocation invocation{parameters, library.resources, std::make_shared<const Json>(valid_work), "certificate",
                                   std::make_shared<const Json>(valid_environment), library.domain, {}};
        test::check(library.verify_rebindings(certified, &invocation).has_value(), "well-formed route establishes its certificate");
        auto invalid_work = valid_work;
        auto invalid_environment = valid_environment;
        std::string_view pointer;
        switch (index % 5) {
        case 0: invalid_work["transfer"] = bad; pointer = "/work/transfer"; break;
        case 1: invalid_work["transfer"]["members"] = "wrong"; pointer = "/work/transfer/members"; break;
        case 2: invalid_work["transfer"]["channel"] = bad; pointer = "/work/transfer/channel"; break;
        case 3: invalid_environment["parallel"]["rank"] = "wrong"; pointer = "/environment/parallel/rank"; break;
        case 4: invalid_environment["pool_generations"] = bad; pointer = "/environment/pool_generations"; break;
        }
        invocation.work = std::make_shared<const Json>(std::move(invalid_work));
        invocation.environment = std::make_shared<const Json>(std::move(invalid_environment));
        const auto denied = library.verify_rebindings(certified, &invocation);
        test::check(!denied && denied.error().pointer() == pointer, "malformed invocation route returns its field diagnostic");
        malformed_native(index, bad);
    });
}

} // namespace

int main() {
    rejected_and_faulting_candidates();
    packing_proof_requires_input();
    fixed_row_ownership();
    selection_properties();
    cross_definition_memo();
    specialization_properties();
    guards_and_permissions();
    semantic_overlap();
    optional_fixed_overlap();
    visible_slot_effects();
    geometry_overlap();
    anonymous_exits();
    member_causality();
    positional_member_causality();
    copy_candidate_selection();
    fixed_child_overlap();
    deep_selection_memo();
    selection_key_projections();
    candidate_binding_order();
    qualified_leaf();
    recursive_certificates();
    mapped_members();
    TemplateLibrary library;
    library.domain = {{"implementation", Json{{"framework_revision", "4e155ecc31af486c2878af4943a41c8378f69525"}}}};
    library.local_domain = Json::object();
    library.resources = {{{ResourceKind::Thread, "control", true}, 0, "fixture"}};
    library.definitions.push_back(unwrap_or_throw(TemplateDefinition::freeze(leaf(true))));
    library.definitions.push_back(unwrap_or_throw(TemplateDefinition::freeze(leaf(false))));
    const auto binding = frame(0, 5);
    four_way(library, binding);
    require(content_id(DigestDomain::interface, unwrap_or_throw(library.interface_preimage(binding))).value()
            != content_id(DigestDomain::interface, unwrap_or_throw(library.interface_preimage(frame(1, 5)))).value());
    composition(library, 0, true);
    composition(library, 1, false);
    composition(library, 1, false, true);
}
