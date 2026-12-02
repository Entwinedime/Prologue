#include "adapters/registry.hpp"
#include "adapters/sglang/actions.hpp"
#include "adapters/sglang/contract.hpp"
#include "adapters/sglang/templates.hpp"
#include "core/templates/selection.hpp"
#include "core/graph/projection.hpp"
#include "core/templates/entries.hpp"
#include "core/legacy/result_bridge.hpp"
#include "pbt_seed.hpp"

#include <algorithm>
#include <array>
#include <deque>
#include <map>
#include <set>

#include <fstream>
#include <iostream>
#include <iterator>
#include <stdexcept>

namespace {

using namespace prologue;
using Json = StructuredValue;
using test::check;
using Adjacency = std::vector<std::vector<std::size_t>>;

std::vector<bool> reachable(const Adjacency & edges, std::size_t source) {
    std::vector<bool> seen(edges.size());
    std::deque<std::size_t> queue;
    queue.push_back(source);
    seen[source] = true;
    while (!queue.empty()) {
        const auto event = queue.front();
        queue.pop_front();
        for (const auto target : edges[event]) {
            if (seen[target]) continue;
            seen[target] = true;
            queue.push_back(target);
        }
    }
    return seen;
}

Json scope_row(std::int64_t id, Json parent, std::string role, Json ports) {
    return {{"id", id}, {"parent", std::move(parent)}, {"role", role}, {"site", role},
            {"implementation", "fixture"}, {"parameters", Json::object()}, {"constants", Json::object()},
            {"work", Json::object()}, {"bindings", Json::object()}, {"ports", std::move(ports)},
            {"kv_accesses", Json::array()}, {"slot_accesses", Json::array()}};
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

void projection_properties() {
    test::seeded_cases(0x25C020, 36, "native DAG projection and action cut",
        [](std::size_t, std::mt19937_64 & random) {
        const std::size_t lanes = 2 + random() % 3;
        constexpr std::size_t run_size = 3;
        constexpr std::size_t run_pieces = 2 * run_size;
        const std::size_t count = lanes + run_pieces + random() % 8;
        const auto identity = [](std::size_t n) { return static_cast<std::int64_t>(3 * n + 5); };
        const auto label = [](std::size_t n) { return "anchor/" + std::to_string(n); };
        struct Span {
            std::size_t lane;
            std::int64_t begin;
            std::int64_t end;
        };
        std::vector<Span> spans;
        std::vector<std::optional<std::size_t>> last(lanes);
        auto resources = Json::array(), pieces = Json::array(), ports = Json::array(), edges = Json::array();
        Adjacency native(2 * count);
        for (std::size_t lane = 0; lane < lanes; ++lane)
            resources.push_back({{"id", identity(lane)}, {"kind", lane == 0 ? "thread" : "stream"},
                {"role", "lane/" + std::to_string(lane)},
                {"identity", "native/" + std::to_string(lane)}, {"rank", static_cast<std::int64_t>(lane % 2)},
                {"serial", true}, {"observed", true}, {"payload", Json::array({Json::array({0, 128})})}});
        const auto anchor = [&](std::size_t ordinal) {
            const auto & span = spans[ordinal / 2];
            return Json{{"span", identity(ordinal / 2)}, {"order", ordinal % 2 ? span.end : span.begin}};
        };
        const auto retained = [](std::size_t ordinal) {
            return ordinal != 1 && ordinal != 2 && ordinal != 2 * run_size + 1 && ordinal != 2 * run_size + 2;
        };
        const auto connect = [&](std::size_t source, std::size_t target, std::string_view kind) {
            native[source].push_back(target);
            edges.push_back({{"source", anchor(source)}, {"target", anchor(target)}, {"kind", kind}});
        };
        for (std::size_t piece = 0; piece < count; ++piece) {
            const bool in_run = piece < run_pieces;
            const auto lane = in_run ? piece / run_size :
                (piece < run_pieces + lanes ? piece - run_pieces : static_cast<std::size_t>(random() % lanes));
            const auto begin = last[lane] ? spans[*last[lane] / 2].end + (in_run ? 0 : 3) : 0;
            const auto end = begin + 1 + static_cast<std::int64_t>(random() % 5);
            spans.push_back({lane, begin, end});
            const auto start = 2 * piece;
            native[start].push_back(start + 1);
            if (last[lane]) {
                native[*last[lane]].push_back(start);
                if (in_run) native[start].push_back(*last[lane]);
            }
            last[lane] = start + 1;
            pieces.push_back({{"id", identity(piece)}, {"scope", 1}, {"resource", identity(lane)},
                              {"begin", begin}, {"end", end}, {"kind", lane == 0 ? "host" : "device"}});
            if (in_run) pieces.elements().back()["work_point"] =
                {{"operation", lane == 0 ? "fixture_host" : "fixture_kernel"}, {"dtype", "uint8"}, {"shape", Json::array({1})}};
            if (in_run && lane == 1) connect(0, start, "submission");
            for (const auto ordinal : {start, start + 1}) {
                if (!retained(ordinal) || ordinal == 3 || ordinal == 4) continue;
                ports.push_back({{"name", label(ordinal)}, {"direction", ordinal % 2 ? "output" : "input"},
                                 {"use", "control"}, {"relation", "control"}, {"at", anchor(ordinal)}});
            }
        }
        connect(0, 4, "state");
        for (std::size_t source = run_pieces; source < count; ++source)
            for (std::size_t target = source + 1; target < count; ++target)
                if (spans[source].lane != spans[target].lane && random() % 5 == 0)
                    connect(2 * source + 1, 2 * target, "control");

        Json wire{{"environment", Json{{"framework", "sglang"}}},
                  {"scopes", Json::array({scope_row(0, nullptr, "window", Json::array()), scope_row(1, 0, "output_skip", ports)})},
                  {"resources", std::move(resources)}, {"spans", std::move(pieces)}, {"dependencies", std::move(edges)}};
        const auto project = [](const Json & document) {
            return unwrap_or_throw(CoarseProjection::project(unwrap_or_throw(NativeObservation::read(document)), false)).graph;
        };
        const auto projected = project(wire);
        std::vector<std::size_t> origins;
        const auto extracted = unwrap_or_throw(EntryExtraction(projected).extract(1, &origins));
        for (const auto field : {"scopes", "resources", "spans", "dependencies"}) std::ranges::shuffle(wire[field].elements(), random);
        const auto shuffled = project(wire);
        check(shuffled.document() == projected.document(), "native declaration order preserves wire projection");
        check(unwrap_or_throw(EntryExtraction(shuffled).extract(1)).document() == extracted.document(), "wire shuffle preserves action cut");

        for (const auto * graph : {&projected, &extracted}) {
            const auto scope = graph == &projected ? 1U : 0U;
            std::vector<std::size_t> events(2 * count);
            for (std::size_t ordinal = 0; ordinal < 2 * count; ++ordinal)
                if (retained(ordinal) && ordinal != 3 && ordinal != 4)
                    events[ordinal] = unwrap_or_throw(graph->scopes()[scope].port(
                        label(ordinal), ordinal % 2 ? Direction::Output : Direction::Input))->event;
            const auto state = std::ranges::find(graph->edges(), Relation::State, &GraphEdge::kind);
            check(state != graph->edges().end() && state->source == events[0], "state dependency retains its endpoints");
            events[3] = events[4] = state->target;
            Adjacency actual(graph->events().size());
            for (const auto & edge : graph->edges()) actual[edge.source].push_back(edge.target);
            using Interval = std::tuple<std::size_t, std::size_t, std::size_t, WorkKind, std::int64_t>;
            std::multiset<Interval> intervals, expected;
            std::vector<std::int64_t> repeats(lanes), charges(lanes);
            bool any_coarsened = false, any_cut_preserved = false;
            for (const auto & piece : graph->work()) {
                actual[piece.start].push_back(piece.finish);
                intervals.emplace(piece.resource, piece.start, piece.finish, piece.kind, piece.repeat_count.value());
                repeats[piece.resource] += piece.repeat_count.value();
                any_coarsened |= piece.repeat_count.value() > 1;
                any_cut_preserved |= piece.finish == events[3] && piece.repeat_count.value() == 2;
            }
            for (const auto & span : spans) ++charges[span.lane];
            for (std::size_t ordinal = 0; ordinal < count; ++ordinal) {
                if (ordinal == 1 || ordinal == run_size + 1) continue;
                const auto lane = spans[ordinal].lane;
                const bool merge = ordinal == 0 || ordinal == run_size;
                expected.emplace(lane, events[2 * ordinal], events[2 * (ordinal + merge) + 1],
                    lane == 0 ? WorkKind::Host : WorkKind::Device, merge ? 2 : 1);
            }
            check(any_coarsened && any_cut_preserved, "state dependency alone preserves the interior cut");
            check(intervals == expected && repeats == charges, "exact coarsened work multiset and per-lane repeat-count sums");
            for (std::size_t source = 0; source < events.size(); ++source) {
                if (!retained(source)) continue;
                const auto want = reachable(native, source);
                const auto got = reachable(actual, events[source]);
                for (std::size_t target = 0; target < events.size(); ++target)
                    if (retained(target))
                        check(want[target] == got[events[target]], "anchor reachability is preserved in both directions over edges and work");
            }
        }
        check(origins.size() == extracted.events().size(), "entry extraction retains an origin for every boundary");
        for (const auto & work : extracted.work()) {
            const auto source = std::ranges::find_if(projected.work(), [&](const GraphWork & original) {
                return original.start == origins[work.start] && original.finish == origins[work.finish]
                    && original.resource == work.resource && original.kind == work.kind && original.repeat_count == work.repeat_count;
            });
            check(source != projected.work().end(), "extracted work points back to its original interval");
        }
    });
}

} // namespace

int main(int argc, char ** argv) {
    using namespace prologue;
    using namespace prologue::sglang;
    if (argc > 1) {
        const bool batch = argc > 2 || std::string_view(argv[1]) == "--batch";
        const int first = std::string_view(argv[1]) == "--batch" ? 2 : 1;
        if (first == argc) return 2;
        int status = 0;
        for (int argument = first; argument < argc; ++argument) {
            std::ifstream source(argv[argument]);
            if (!source) {
                if (batch) std::cout << "2 io /\n";
                status = 2;
                continue;
            }
            const std::string bytes{std::istreambuf_iterator<char>(source), std::istreambuf_iterator<char>()};
            const auto checked = validate_contract(bytes);
            if (checked) {
                if (batch) std::cout << "0\n";
            } else {
                auto & diagnostics = batch ? std::cout : std::cerr;
                if (batch) diagnostics << "1 ";
                diagnostics << error_name(checked.error().code()) << ' ' << checked.error().pointer() << '\n';
                if (status == 0) status = 1;
            }
        }
        return status;
    }
    test::seeded_cases(0x25C030, 48, "malformed native boundaries", [](std::size_t index, std::mt19937_64 & random) {
        const auto bad = std::array<Json, 3>{Json::array(), nullptr, Json(17)}[random() % 3];
        malformed_native(index, bad);
    });
    const StructuredValue environment{{"framework", "sglang"}};
    const auto & adapter = *framework(environment).value();
    const TemplateLibrary library;
    const auto selection = TemplateSelection::build(library).value();
    projection_properties();
    if (NativeActionGraphs::make(selection, environment, {}, "local", "fixture")) return 2;
    if (!adapter.describe || !adapter.link || !adapter.local_bindings ||
        payload_rule("transfer") != PayloadRule::p2p || payload_rule("reduce") != PayloadRule::uniform)
        throw std::runtime_error("standalone SGLang adapter lacks the native table");
    for (const auto action : {"transfer_send", "transfer_receive", "transfer_send_wait", "transfer_receive_wait", "cache_match", "cache_insert"})
        if (!require_action(action)) throw std::runtime_error("required native action is absent");
    const auto rejects = [](const auto & action) {
        if (action()) throw std::runtime_error("invalid SGLang contract was accepted");
    };
    rejects([] { return require_action("unknown_action"); });
    for (const auto mutation : {0, 1, 2, 3}) {
        auto invalid = contract();
        auto & port = invalid.at("control_ports").at(0);
        if (mutation == 0) { port["use"] = "undefined"; port["payload"] = nullptr; }
        if (mutation == 1) { port["use"] = "control"; port["payload"] = "tensor"; }
        if (mutation == 2) port["use"] = StructuredValue::array();
        if (mutation == 3) {
            auto & collectives = invalid.at("collective_payload_consistency").elements();
            collectives.erase(collectives.begin(), collectives.end() - 1);
        }
        rejects([&] { return validate_contract(wire_json(invalid).value()); });
    }
}
