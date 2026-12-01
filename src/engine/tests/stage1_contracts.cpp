#include <array>
#include <bit>
#include <cstdint>
#include <iostream>
#include <stdexcept>
#include <string>
#include <string_view>
#include <vector>

#include "core/contracts/checked_duration.hpp"
#include "core/contracts/expression.hpp"
#include "core/contracts/json.hpp"
#include "core/contracts/sha256.hpp"
#include "core/graph/reachability.hpp"

using namespace prologue;

void require(bool condition, std::string_view detail) {
    if (!condition) throw std::runtime_error(std::string(detail));
}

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
            while (std::getline(std::cin, line)) std::cout << sha256(line) << '\n';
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
        try {
            repeated_duration(2, INT64_MAX);
            throw std::runtime_error("repeat duration overflow was accepted");
        } catch (const DiagnosticError & error) {
            require(error.diagnostic().code == ErrorCode::overflow, "repeat overflow diagnostic");
        }

        const auto expression = JsonDocument::parse(R"(["floor_div",["add","x",1],3])");
        require(Expression::read(root_view(*expression)).evaluate({{"x", -6}}) == -2, "checked expression evaluation");
        const auto exercise = [](std::string_view raw, ErrorCode expected) {
            const auto json = JsonDocument::parse(raw);
            require(json.has_value(), "bad arithmetic test fixture");
            try {
                (void)Expression::read(root_view(*json)).evaluate({{"x", -11}});
                throw std::runtime_error("invalid arithmetic was accepted");
            } catch (const DiagnosticError & error) {
                require(error.diagnostic().code == expected && !error.diagnostic().pointer.empty(),
                        "arithmetic diagnostic lost its code or location");
            }
        };
        exercise(R"(["mul",2,9223372036854775807])", ErrorCode::overflow);
        exercise(R"(["floor_div",-9223372036854775808,-1])", ErrorCode::overflow);
        exercise(R"(["mod",-9223372036854775808,-1])", ErrorCode::overflow);
        exercise(R"(["floor_div","x",0])", ErrorCode::invalid_value);
        exercise(R"(["mod","x",0])", ErrorCode::invalid_value);
        for (const auto & value : {std::string("a\0b", 3), std::string("\xff"), std::string("\xed\xa0\x80")}) {
            require(!canonical_utf8(StructuredValue(value)) && !canonical_utf8(StructuredValue({{value, 0}})),
                    "canonical writer accepted an invalid string or key");
        }
        const auto malformed = JsonDocument::parse(R"(["mod",1])");
        try {
            Expression::read(root_view(*malformed));
            throw std::runtime_error("invalid expression arity was accepted");
        } catch (const DiagnosticError & error) {
            require(error.diagnostic().code == ErrorCode::invalid_value, "expression arity diagnostic");
        }
        return 0;
    } catch (const std::exception & error) {
        std::cerr << error.what() << '\n';
        return 1;
    }
}
