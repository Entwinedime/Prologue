#include "core/legacy/result_bridge.hpp"

#include <algorithm>
#include <array>
#include <bit>
#include <cstdint>
#include <cstdlib>
#include <filesystem>
#include <iostream>
#include <limits>
#include <numeric>
#include <stdexcept>
#include <string>
#include <string_view>
#include <vector>

#include "core/contracts/checked_duration.hpp"
#include "core/contracts/expression.hpp"
#include "core/contracts/json.hpp"
#include "core/contracts/serving.hpp"
#include "core/contracts/sha256.hpp"
#include "core/graph/graph.hpp"
#include "core/graph/reachability.hpp"
#include "core/graph/serial_lane.hpp"
#include "pbt_seed.hpp"
#include "tools/publication.hpp"

using namespace prologue;

static_assert(!std::constructible_from<JsonCursor, const StructuredValue &&>);
static_assert(!std::constructible_from<StructuredValue, std::uint64_t>);
static_assert(std::constructible_from<StructuredValue, std::uint32_t>);
static_assert(sizeof(CoarseGraph) == 16);

template<class Graph>
concept RvalueGraphBorrow = requires(Graph && graph) { std::move(graph).events(); };
static_assert(!RvalueGraphBorrow<CoarseGraph>);

void require(bool condition, std::string_view detail) {
    if (!condition) throw std::runtime_error(std::string(detail));
}

namespace {

using Json = StructuredValue;
using test::check;

void publication_vectors() {
    auto name = (std::filesystem::temp_directory_path() / "wave1-publication-XXXXXX").string();
    require(::mkdtemp(name.data()) != nullptr, "publication test directory");
    struct Directory {
        std::filesystem::path path;
        ~Directory() {
            std::error_code ignored;
            std::filesystem::remove_all(path, ignored);
        }
    } directory{name};
    const auto destination = directory.path / "nested" / "trace.jsonl";
    StorageBudget zero(0);
    const auto disabled = Publication::open(destination, "trace", zero);
    require(!disabled && disabled.error().code() == ErrorCode::allowance_exhausted &&
            !std::filesystem::exists(destination.parent_path()), "zero allowance staged output");

    const StructuredValue record{{"kind", "event"}};
    const auto bytes = wire_json(record).value() + '\n';
    StorageBudget exact(bytes.size());
    {
        auto writer = unwrap_or_throw(Publication::open(destination, "trace", exact));
        unwrap_or_throw(writer.append(record));
        require(exact.remaining() == 0 && !std::filesystem::exists(destination), "staged output became visible early");
    }
    require(exact.remaining() == bytes.size() && !std::filesystem::exists(destination.parent_path()), "abandoned quota, file, or newly created parent");
    auto writer = unwrap_or_throw(Publication::open(destination, "trace", exact));
    unwrap_or_throw(writer.append(record));
    const auto exhausted = writer.append(record);
    require(!exhausted && exhausted.error().code() == ErrorCode::allowance_exhausted, "over-quota record was admitted");
    const auto receipt = unwrap_or_throw(writer.finish(false));
    require(!receipt.complete && receipt.role == "trace" && receipt.path == destination && receipt.bytes == bytes.size() &&
            sha256(bytes) == receipt.sha256 && sha256_file(destination) == receipt.sha256, "partial publication receipt");
    require(!writer.append(record) && exact.remaining() == 0, "finished output accepted another record");

    const auto sidecar = directory.path / "rollback" / "nested" / "inputs.jsonl";
    StorageBudget batch(4096);
    {
        auto first = unwrap_or_throw(Publication::open(sidecar, "execution_inputs", batch));
        auto second = unwrap_or_throw(Publication::open(destination, "result", batch));
        unwrap_or_throw(first.append(record));
        unwrap_or_throw(second.append(StructuredValue{{"kind", "different"}}));
        unwrap_or_throw(first.prepare());
        unwrap_or_throw(second.prepare());
        unwrap_or_throw(first.finish(true, true));
        const auto conflict = second.finish(true, true);
        require(!conflict && conflict.error().code() == ErrorCode::conflict, "later destination conflict");
    }
    require(!std::filesystem::exists(sidecar.parent_path().parent_path()) &&
        sha256_file(destination) == receipt.sha256 && batch.remaining() == 4096, "multi-output rollback preserves existing output");
}

void request_vectors() {
    const auto request = [](std::string id, std::int64_t arrival) {
        return StructuredValue{{"id", std::move(id)}, {"arrival_ns", arrival}, {"prompt_tokens", 4}, {"output_tokens", 1}};
    };
    auto source = StructuredValue::array({request("later", 7), request("first", 1), request("second", 1)});
    const auto parsed = unwrap_or_throw(read_requests(source));
    require(parsed[0].id == "first" && parsed[1].id == "second" && parsed[2].id == "later", "request arrival order");
    source[0uz]["arrival_ns"] = true;
    const auto wrong = read_requests(source);
    require(!wrong && wrong.error().pointer() == "/workload/0/arrival_ns", "request accepted a boolean arrival");
    source[0uz] = request("first", 7);
    const auto duplicate = read_requests(source);
    require(!duplicate && duplicate.error().code() == ErrorCode::conflict && duplicate.error().pointer() == "/workload/1/id",
            "request accepted a duplicate ID");
}

Json tree(std::mt19937_64 & random, unsigned depth, unsigned kind) {
    switch (kind) {
        case 0: return nullptr;
        case 1: return bool(random() & 1);
        case 2: {
            constexpr std::array extremes{INT64_MIN, INT64_MAX, INT64_C(0), INT64_C(-1), INT64_C(0x20000000000001)};
            return extremes[random() % extremes.size()];
        }
        case 3: return std::bit_cast<std::int64_t>(random());
        case 4: {
            constexpr std::array boundary_bits{UINT64_C(0x8000000000000000), UINT64_C(1), UINT64_C(0x8000000000000001),
                UINT64_C(0x000fffffffffffff), UINT64_C(0x0010000000000000), UINT64_C(0x7fefffffffffffff)};
            return std::bit_cast<double>(boundary_bits[random() % boundary_bits.size()]);
        }
        case 5: {
            auto bits = random();
            if ((bits & UINT64_C(0x7ff0000000000000)) == UINT64_C(0x7ff0000000000000)) bits ^= UINT64_C(1) << 52;
            return std::bit_cast<double>(bits);
        }
        case 6: return std::string("文字/~/😀 ") + static_cast<char>(1 + random() % 31) + "\\\"";
        case 7: {
            auto rows = Json::array();
            const auto count = random() % 5;
            for (std::size_t index = 0; index < count; ++index)
                rows.push_back(tree(random, depth - 1, static_cast<unsigned>(random() % (depth == 1 ? 7 : 9))));
            return rows;
        }
        default: {
            auto object = Json::object();
            const auto count = random() % 5;
            for (std::size_t index = 0; index < count; ++index) {
                const auto key = std::string("键~/") + static_cast<char>(1 + random() % 31) + std::to_string(index);
                object[key] = tree(random, depth - 1, static_cast<unsigned>(random() % (depth == 1 ? 7 : 9)));
            }
            return object;
        }
    }
}

std::string shuffled_wire(const Json & value, std::mt19937_64 & random) {
    if (!value.is_object() && !value.is_array()) return unwrap_or_throw(wire_json(value));
    std::string result = value.is_object() ? "{\n " : "[\t ";
    bool first = true;
    const auto append = [&](std::string part) {
        if (!std::exchange(first, false)) result += ", \n ";
        result += part;
    };
    if (value.is_array()) {
        for (const auto & item : value.elements()) append(shuffled_wire(item, random));
    } else {
        std::vector<std::string_view> keys;
        for (const auto & [key, _] : value.members()) keys.push_back(key);
        std::ranges::shuffle(keys, random);
        for (const auto key : keys)
            append(unwrap_or_throw(wire_json(Json(key))) + " : \t " + shuffled_wire(*value.find(key), random));
    }
    result += value.is_object() ? " }" : " ]";
    return result;
}

bool exact_tree(const Json & left, const Json & right) {
    if (const auto * real = std::get_if<double>(&left.value)) {
        const auto * decoded = std::get_if<double>(&right.value);
        return decoded && std::bit_cast<std::uint64_t>(*real) == std::bit_cast<std::uint64_t>(*decoded);
    }
    if (left.is_array())
        return right.is_array() && std::ranges::equal(left.elements(), right.elements(), exact_tree);
    if (left.is_object())
        return right.is_object() && std::ranges::equal(left.members(), right.members(), [](const auto & a, const auto & b) {
            return a.first == b.first && exact_tree(a.second, b.second);
        });
    return left == right;
}

void codec_properties() {
    test::seeded_cases(0x25C001, 192, "canonical JSON", [](std::size_t index, std::mt19937_64 & random) {
        const auto original = tree(random, 4, static_cast<unsigned>(index % 9));
        const auto canonical = unwrap_or_throw(canonical_utf8(original));
        const auto decoded = unwrap_or_throw(JsonDocument::parse(unwrap_or_throw(wire_json(original))));
        check(exact_tree(original, root_view(decoded)), "wire round-trip preserves types and binary64 bits");
        const auto shuffled = unwrap_or_throw(JsonDocument::parse(shuffled_wire(original, random)));
        check(exact_tree(original, root_view(shuffled)), "shuffled keys and whitespace preserve the tree");
        const auto second_wire = unwrap_or_throw(wire_json(root_view(shuffled)));
        const auto reparsed = unwrap_or_throw(JsonDocument::parse(second_wire));
        check(canonical_utf8(root_view(reparsed)) == canonical, "canonical bytes are idempotent and invariant to key order");
        if (index == 0) {
            const Json negative(-1);
            check(!JsonCursor(negative, "/n").read<std::size_t>(), "negative JSON integer cannot become size_t");
            check(!JsonDocument::parse("18446744073709551615"), "uint64 max cannot enter the signed wire domain");
            check(!Json::checked_integer(UINT64_MAX, "/n") && Json::checked_integer(static_cast<std::uint64_t>(INT64_MAX)) == Json(INT64_MAX),
                  "explicit uint64 conversion rejects overflow");
            const Diagnostic error{ErrorCode::overflow, "/n", "bounds"};
            auto copy = error;
            auto moved = std::move(copy);
            check(moved.code() == ErrorCode::overflow && moved.pointer() == "/n" && moved.detail() == "bounds" &&
                  copy.code() == ErrorCode::internal && copy.pointer().empty(), "boxed diagnostic preserves value semantics");
        }
    });
    constexpr std::array<std::size_t, 10> lengths{0, 1, 55, 56, 63, 64, 65, 127, 128, 129};
    test::seeded_cases(0x25C002, lengths.size() + 32, "incremental SHA-256", [&](std::size_t index, std::mt19937_64 & random) {
        const auto length = index < lengths.size() ? lengths[index] : static_cast<std::size_t>(random() % 4097);
        std::string bytes(length, '\0');
        for (auto & byte : bytes) byte = static_cast<char>(random() & 0xff);
        Sha256 baseline;
        unwrap_or_throw(baseline.update(bytes));
        const auto digest = unwrap_or_throw(baseline.finalize());
        for (const auto first : lengths) {
            Sha256 hash;
            const auto split = std::min(first, bytes.size());
            unwrap_or_throw(hash.update(std::string_view(bytes).substr(0, split)));
            for (auto offset = split; offset < bytes.size();) {
                const auto chunk = std::min<std::size_t>(bytes.size() - offset, 1 + random() % 129);
                unwrap_or_throw(hash.update(std::string_view(bytes).substr(offset, chunk)));
                offset += chunk;
            }
            check(unwrap_or_throw(hash.finalize()) == digest, "digest invariant under chunk boundary");
        }
    });
}

void reachability_properties() {
    test::seeded_cases(0x25C020, 128, "DAG reachability", [](std::size_t, std::mt19937_64 & random) {
        const std::size_t count = 2 + random() % 22;
        std::vector<std::size_t> order(count), visible;
        std::iota(order.begin(), order.end(), 0);
        std::ranges::shuffle(order, random);
        std::vector<std::vector<std::size_t>> graph(count);
        std::vector<std::vector<bool>> closure(count, std::vector<bool>(count));
        for (std::size_t source = 0; source < count; ++source)
            for (std::size_t target = source + 1; target < count; ++target)
                if (random() % 4 == 0) {
                    graph[order[source]].push_back(order[target]);
                    closure[order[source]][order[target]] = true;
                }
        for (std::size_t via = 0; via < count; ++via)
            for (std::size_t source = 0; source < count; ++source)
                for (std::size_t target = 0; target < count; ++target)
                    if (closure[source][via] && closure[via][target]) closure[source][target] = true;
        for (const auto event : order) if (random() & 1) visible.push_back(event);
        Reachability expected;
        for (const auto source : visible)
            for (const auto target : visible)
                if (closure[source][target]) expected.emplace_back(source, target);
        check(visible_reachability(graph, visible) == expected, "visible ordered pairs agree with Floyd-Warshall");
    });
}

} // namespace

int main(int argc, char ** argv) {
    try {
        if (argc == 2 && std::string_view(argv[1]) == "codec") {
            std::string line;
            while (std::getline(std::cin, line)) {
                const auto value = JsonDocument::parse(line);
                if (!value) {
                    std::cout << "ERROR\n";
                    continue;
                }
                const auto & root = root_view(*value);
                std::cout << canonical_utf8(root).value() << '\t' << wire_json(root).value()
                          << '\t' << content_id(DigestDomain::template_definition, root).value()
                          << '\t' << content_id(DigestDomain::release, root).value_or("-") << '\n';
            }
            return 0;
        }
        if (argc == 2 && std::string_view(argv[1]) == "digests") {
            constexpr std::array domains{DigestDomain::template_definition, DigestDomain::template_frame,
                DigestDomain::interface, DigestDomain::layout, DigestDomain::action, DigestDomain::primitive,
                DigestDomain::work, DigestDomain::manifest, DigestDomain::release, DigestDomain::build_step,
                DigestDomain::shared};
            std::string line;
            for (const auto domain : domains) {
                require(static_cast<bool>(std::getline(std::cin, line)), "missing digest fixture");
                const auto value = JsonDocument::parse(line);
                require(value.has_value(), "invalid digest fixture");
                std::cout << unwrap_or_throw(content_id(domain, root_view(*value))) << '\n';
            }
            return 0;
        }
        if (argc == 2 && std::string_view(argv[1]) == "manifest") {
            std::string line;
            while (std::getline(std::cin, line)) {
                const auto value = JsonDocument::parse(line);
                require(value.has_value(), "invalid manifest fixture");
                std::cout << content_id(DigestDomain::manifest, root_view(*value)).value_or("ERROR") << '\n';
            }
            return 0;
        }
        if (argc == 2 && std::string_view(argv[1]) == "release") {
            std::string line;
            while (std::getline(std::cin, line)) {
                const auto json = JsonDocument::parse(line);
                require(json.has_value(), "invalid release fixture");
                const auto & root = root_view(*json);
                const auto captures = root.at("captures").get<std::vector<std::string>>();
                std::cout << (validate_release(root.at("release"), captures) ? "valid" : "invalid") << '\n';
            }
            return 0;
        }
        if (argc == 2 && std::string_view(argv[1]) == "sha") {
            std::string line;
            while (std::getline(std::cin, line)) std::cout << sha256(line).value() << '\n';
            Sha256 hash;
            require(hash.update("a").has_value() && hash.update("bc").has_value(), "incremental SHA-256");
            const auto expected = Sha256::Digest{
                0xba, 0x78, 0x16, 0xbf, 0x8f, 0x01, 0xcf, 0xea, 0x41, 0x41, 0x40, 0xde, 0x5d, 0xae, 0x22, 0x23,
                0xb0, 0x03, 0x61, 0xa3, 0x96, 0x17, 0x7a, 0x9c, 0xb4, 0x10, 0xff, 0x61, 0xf2, 0x00, 0x15, 0xad,
            };
            require(hash.finalize().value() == expected, "incremental digest mismatch");
            require(!hash.update("x") && !hash.finalize(), "SHA-256 state machine accepted writes after finalization");
            return 0;
        }

        codec_properties();
        reachability_properties();

        const std::array<std::size_t, 3> visible{0, 1, 2};
        std::vector<std::vector<std::size_t>> leaf_a{{1}, {2}, {}}, leaf_b{{1, 2}, {}, {}};
        const auto a = visible_reachability(leaf_a, visible).value();
        const auto b = visible_reachability(leaf_b, visible).value();
        require(a.size() == 3 && b.size() == 2, "visible reachability lost outward relation");
        leaf_a[2].push_back(1);
        leaf_b[2].push_back(1);
        require(!visible_reachability(leaf_a, visible) && visible_reachability(leaf_b, visible).has_value(),
                "parent failed to distinguish the leaf cycle");
        require(repeated_duration(2, 10) == 20, "repeat duration was not applied");
        const auto overflow = repeated_duration(2, INT64_MAX);
        require(!overflow && overflow.error().code() == ErrorCode::overflow && overflow.error().pointer() == "/work_ns",
                "repeat overflow diagnostic");
        require(repeated_duration(0, 1).error().pointer() == "/repeat_count", "nonpositive repeat diagnostic");
        require(repeated_duration(1, -1).error().pointer() == "/work_ns", "negative work diagnostic");
        require(checked_sub(4, 7) == -3 && checked_sub(INT64_MIN, INT64_MIN) == 0 &&
                checked_sub(-1, INT64_MIN) == INT64_MAX, "checked subtraction at signed limits");
        const auto below = checked_sub(INT64_MIN, 1, "/margin_ns");
        const auto above = checked_sub(INT64_MAX, -1);
        require(!below && !above && below.error().code() == ErrorCode::integer_overflow &&
                above.error().code() == ErrorCode::integer_overflow && below.error().pointer() == "/margin_ns",
                "subtraction overflow diagnostic");
        publication_vectors();
        request_vectors();
        require(checked_floor_div(7, -3) == -3 && checked_mod(7, -3) == -2, "negative divisor arithmetic");
        require(checked_mod(INT64_MIN, -1).error().code() == ErrorCode::overflow &&
                checked_floor_div(1, 0).error().pointer() == "/expression/divisor", "divisor diagnostic");

        const StructuredValue cursor_data{{"a/~", StructuredValue::array({1})}};
        const JsonCursor cursor(cursor_data);
        const auto array = cursor.field("a/~");
        require(array && array->element(0)->pointer() == "/a~1~0/0", "cursor pointer must escape each segment");
        require(array && !array->optional_field("x") && cursor.optional_field("x") == std::nullopt,
                "wrong cursor parent and absent optional key are distinct");

        const std::array<std::size_t, 4> schedule{0, 1, 2, 3}, placement{0, 0, 0, 0};
        const std::array<Resource, 1> lane{{{{ResourceKind::Thread, "fixture", true}, 0, "fixture"}}};
        const EventAdjacency diamond(4, {{0, 1}, {0, 2}, {1, 3}, {2, 3}});
        const EventAdjacency ordered(4, {{0, 1}, {0, 1}, {1, 2}, {2, 3}, {0, 3}});
        std::array<std::optional<std::size_t>, 4> finishes{};
        require(!qualify_serial_lane(diamond, schedule, placement, lane, finishes), "diamond qualified as a serial lane");
        finishes[0] = 3;
        require(!qualify_serial_lane(ordered, schedule, placement, lane, finishes), "unsplit work skipped a serial boundary");
        finishes[0] = 1;
        const auto qualified = qualify_serial_lane(ordered, schedule, placement, lane, finishes);
        require(qualified && qualified->front().head == 0 && qualified->front().tail == 3,
                "redundant links changed the qualified serial lane");

        const auto expression = JsonDocument::parse(R"(["floor_div",["add","x",1],3])");
        require(unwrap_or_throw(Expression::parse(root_view(*expression))).evaluate_checked({{"x", -6}}) == -2, "checked expression evaluation");
        const auto exercise = [](std::string_view raw, ErrorCode expected) {
            const auto json = JsonDocument::parse(raw);
            require(json.has_value(), "bad arithmetic test fixture");
            try {
                unwrap_or_throw(unwrap_or_throw(Expression::parse(root_view(*json))).evaluate_checked({{"x", -11}}));
                throw std::runtime_error("invalid arithmetic was accepted");
            } catch (const DiagnosticError & error) {
                require(error.diagnostic().code() == expected && !error.diagnostic().pointer().empty(),
                        "arithmetic diagnostic lost its code or location");
            }
        };
        exercise(R"(["mul",2,9223372036854775807])", ErrorCode::overflow);
        exercise(R"(["floor_div",-9223372036854775808,-1])", ErrorCode::overflow);
        exercise(R"(["mod",-9223372036854775808,-1])", ErrorCode::overflow);
        exercise(R"(["floor_div","x",0])", ErrorCode::invalid_value);
        exercise(R"(["mod","x",0])", ErrorCode::invalid_value);
        const auto parse = [](const StructuredValue & wire) { return unwrap_or_throw(Expression::parse(wire)); };
        for (const auto & [operation, value] : std::array{std::pair{"eq", 0}, std::pair{"add", 7}, std::pair{"mul", 12}}) {
            for (const auto bound : {3, 2}) {
                const auto scale = bound == 3 ? std::int64_t{1} : INT64_MAX;
                const auto left = StructuredValue::array({"mul", "x", scale});
                const auto right = StructuredValue::array({"add", "x", scale});
                const auto original = parse(StructuredValue::array({operation, left, right}));
                const auto swapped = parse(StructuredValue::array({operation, right, left}));
                const auto restored = parse(original.document());
                require(original == swapped && original == restored && original.document() == swapped.document(),
                        "binary canonical expressions share an identity");
                const Parameters input{{"x", bound}};
                const auto expected = original.evaluate_checked(input);
                require(bool(expected) == (bound == 3), "binary fixture covers values and dual overflow");
                if (expected) require(*expected == value, "binary arithmetic has the independently expected value");
                if (!expected) require(expected.error().code() == ErrorCode::overflow &&
                    expected.error().pointer() == "/expression/add", "canonical first operand supplies the fault");
                for (const auto * equivalent : {&swapped, &restored}) {
                    const auto actual = equivalent->evaluate_checked(input);
                    require(bool(actual) == bool(expected), "canonical evaluation preserves success or failure");
                    if (expected) require(*actual == *expected, "canonical evaluation preserves the value");
                    else require(actual.error().code() == expected.error().code() &&
                                 actual.error().pointer() == expected.error().pointer() &&
                                 actual.error().detail() == expected.error().detail(),
                                 "canonical evaluation preserves the complete diagnostic");
                }
            }
        }
        for (const auto * operation : {"add", "mul"}) {
            const Parameters input{{"x", INT64_MAX}, {"y", operation == std::string_view("add") ? 1 : 2},
                                   {"z", operation == std::string_view("add") ? -1 : 0}};
            const auto first = parse(StructuredValue::array({operation, "x", "y", "z"}));
            const auto reordered = parse(StructuredValue::array({operation, "z", "y", "x"}));
            const auto result = parse(first.document()).evaluate_checked(input);
            require(!result && result.error().code() == ErrorCode::overflow && reordered.evaluate_checked(input),
                    "longer arithmetic preserves checked left-to-right fold order");
        }
        for (const auto & value : {std::string("a\0b", 3), std::string("\xff"), std::string("\xed\xa0\x80")}) {
            require(!canonical_utf8(StructuredValue(value)) && !canonical_utf8(StructuredValue({{value, 0}})),
                    "canonical writer accepted an invalid string or key");
        }
        const auto malformed = JsonDocument::parse(R"(["mod",1])");
        try {
            unwrap_or_throw(Expression::parse(root_view(*malformed)));
            throw std::runtime_error("invalid expression arity was accepted");
        } catch (const DiagnosticError & error) {
            require(error.diagnostic().code() == ErrorCode::invalid_value, "expression arity diagnostic");
        }
        return 0;
    } catch (const std::exception & error) {
        std::cerr << error.what() << '\n';
        return 1;
    }
}
