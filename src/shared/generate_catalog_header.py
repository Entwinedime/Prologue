"""Compile the canonical catalog into the engine's value types and lookup tables."""

import json
import re
import sys
from pathlib import Path


def identifier(name: str) -> str:
    return "".join(part.capitalize() for part in re.split(r"[._]", name))


def enum(name: str, values: list[str]) -> str:
    labels = ", ".join(map(identifier, values))
    labels_and_names = ", ".join(map(json.dumps, values))
    return (
        f"enum class {name} : std::uint8_t {{ {labels} }};\n"
        f"inline constexpr std::array<std::string_view, {len(values)}> k{name}Names{{{labels_and_names}}};"
    )


def generate(source: Path, destination: Path) -> None:
    catalog = json.loads(source.read_text(encoding="utf-8"))
    primitives = catalog["primitives"]
    enums = "\n\n".join(
        enum(name, values)
        for name, values in (
            ("ShareTier", catalog["tiers"]),
            ("ModelForm", catalog["forms"]),
            ("PrimitiveId", list(primitives)),
            ("AxisId", catalog["axes"]),
        )
    )

    keys = []
    for name, primitive in primitives.items():
        partition_keys = primitive["partition_keys"]
        values = ", ".join(map(json.dumps, partition_keys))
        keys.append(
            f"inline constexpr std::array<std::string_view, {len(partition_keys)}> k{identifier(name)}Keys{{{values}}};"
        )

    rows = []
    for name, primitive in primitives.items():
        rule = primitive.get("bytes", {})
        rows.append(
            f"    {{ShareTier::{identifier(primitive['tier'])}, k{identifier(name)}Keys, "
            f"{json.dumps(primitive.get('regime_axis', ''))}, {json.dumps(rule.get('operation', ''))}, "
            f"{json.dumps(rule.get('source', ''))}, "
            f"{str(rule.get('divisor') == 'group_size').lower()}}},"
        )

    dtype_bytes = catalog["dtype_bytes"]
    widths = ", ".join(f'{{"{name}", {width}}}' for name, width in dtype_bytes.items())
    destination.parent.mkdir(parents=True, exist_ok=True)
    destination.write_text(
        f"""// Generated from performance_catalog.json.
#pragma once

#include <array>
#include <cstdint>
#include <optional>
#include <span>
#include <string_view>
#include <utility>

namespace prologue {{

inline constexpr int kPerformanceSchemaVersion = {catalog['schema_version']};

{enums}

constexpr std::optional<PrimitiveId> parse_primitive_id(std::string_view name) noexcept {{
    for (std::size_t i = 0; i < kPrimitiveIdNames.size(); ++i) {{
        if (kPrimitiveIdNames[i] == name) return static_cast<PrimitiveId>(i);
    }}
    return std::nullopt;
}}

struct PrimitiveSpec {{
    ShareTier tier;
    std::span<const std::string_view> partition_keys;
    std::string_view regime_axis;
    std::string_view operation;
    std::string_view byte_source;
    bool divide_by_group;
}};

{chr(10).join(keys)}

inline constexpr std::array<PrimitiveSpec, {len(rows)}> kPrimitives{{{{
{chr(10).join(rows)}
}}}};

inline constexpr std::array<std::pair<std::string_view, int>, {len(dtype_bytes)}> kDtypeBytes{{{{{widths}}}}};

}} // namespace prologue
""",
        encoding="utf-8",
    )


if __name__ == "__main__":
    generate(Path(sys.argv[1]), Path(sys.argv[2]))
