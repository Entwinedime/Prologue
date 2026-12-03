"""Physical work expressions shared by native leaves and calibration points."""

from dataclasses import dataclass
from enum import StrEnum
from functools import cache
from typing import Literal, TypedDict

from prologue.common.capture import ShapeRule
from prologue.common.catalog import load_catalog_document


class ObservationMode(StrEnum):
    STRUCTURAL = "structural"
    RESOURCE_TRACE = "resource-trace"
    PERFORMANCE_TIMING = "performance-timing"
    LATENCY_ONLY = "latency-only"
    HOST_TIMING = "host-timing"

    @property
    def structural(self) -> bool:
        return self in (self.STRUCTURAL, self.RESOURCE_TRACE)

    @property
    def physical_timing(self) -> bool:
        return self in (self.PERFORMANCE_TIMING, self.LATENCY_ONLY)


PartitionValue = str | int
AttentionPhase = Literal["decode", "extend"]
AttentionBackend = Literal["fa3", "cann", "fia"]


class PrimitiveStep(TypedDict):
    primitive: str
    partition: dict[str, PartitionValue]
    features: dict[str, ShapeRule]


@cache
def dtype_bytes() -> dict[str, int]:
    return load_catalog_document()["dtype_bytes"]


def product(coefficient: int, rows: ShapeRule) -> ShapeRule:
    if coefficient == 1:
        return rows
    match rows:
        case int():
            return coefficient * rows
        case _:
            return ["mul", coefficient, rows]


def total(left: ShapeRule, right: int) -> ShapeRule:
    match left:
        case int():
            return left + right
        case _:
            return ["add", left, right]


def dense_gemm(dtype: str, layout: str, n: int, k: int, rows: ShapeRule) -> PrimitiveStep:
    width = dtype_bytes()[dtype]
    return {
        "primitive": "dense_gemm", "partition": {"dtype": dtype, "layout": layout},
        "features": {"m": rows, "weight_bytes": width * n * k,
                     "act_bytes": product(width * (n + k), rows), "flops": product(2 * n * k, rows)},
    }


def rmsnorm(dtype: str, hidden: int, epsilon: float, rows: ShapeRule, *, residual: bool) -> PrimitiveStep:
    weight = dtype_bytes()[dtype] * hidden
    row_bytes = (4 if residual else 2) * weight + 4
    return {
        "primitive": "add_rmsnorm" if residual else "rmsnorm",
        "partition": {"dtype": dtype, "eps_bucket": str(epsilon), "layout": "dense_nd"},
        "features": {"logical_bytes": total(product(row_bytes, rows), weight)},
    }


def swiglu(dtype: str, intermediate: int, rows: ShapeRule) -> PrimitiveStep:
    return {
        "primitive": "swiglu", "partition": {"dtype": dtype, "layout": "dense_nd"},
        "features": {"logical_bytes": product(3 * dtype_bytes()[dtype] * intermediate, rows)},
    }


def rope(dtype: str, mode: str, hq: int, hkv: int, head_dim: int, rows: ShapeRule) -> PrimitiveStep:
    width = dtype_bytes()[dtype] * head_dim * (hq + 2 * hkv + 2)
    return {
        "primitive": "rope", "partition": {"dtype": dtype, "fused_mode": mode, "layout": "dense_nd"},
        "features": {"logical_bytes": product(width, rows)},
    }


def kv_cache_write(dtype: str, page_size: int, token_bytes: int, rows: ShapeRule) -> PrimitiveStep:
    return {
        "primitive": "kv_cache_write", "partition": {"dtype": dtype, "page_size": page_size},
        "features": {"write_bytes": product(token_bytes, rows)},
    }


def embedding(width: int, rows: ShapeRule, unique_rows: ShapeRule, tp_path: str, position: str) -> PrimitiveStep:
    return {
        "primitive": "embedding", "partition": {"tp_path": tp_path, "shard_position": position},
        "features": {"output_bytes": product(width, rows), "row_bytes": product(width, unique_rows)},
    }


def moe_grouped_gemm(layout: str, expert_shape: str) -> PrimitiveStep:
    return {
        "primitive": "moe_grouped_gemm", "partition": {"weight_layout": layout, "expert_shape": expert_shape},
        "features": {"active_experts": "expert_active_count", "local_routes": "expert_received_tokens",
                     "max_expert_load": "expert_max_load"},
    }


@dataclass(frozen=True, slots=True)
class AttentionMember:
    context_tokens: int
    query_tokens: int


@dataclass(frozen=True, slots=True)
class PagedAttentionProbePoint:
    members: tuple[AttentionMember, ...]
    phase: AttentionPhase
    backend: AttentionBackend
    page_size: int
    head_geometry: tuple[int, int, int]

    @property
    def partition(self) -> dict[str, PartitionValue]:
        return _attention_partition(self.phase, self.backend, self.page_size, *self.head_geometry) | {
            "distribution_regime": "uniform" if len(set(self.members)) == 1 else "skew",
        }

    def features(self, dtype: str) -> dict[str, int]:
        axes = {
            "batch.members": len(self.members),
            "batch.context_tokens": sum(m.context_tokens for m in self.members),
            "batch.query_tokens": sum(m.query_tokens for m in self.members),
            "batch.max_context_tokens": max(m.context_tokens for m in self.members),
            "batch.attention_pairs": sum(m.query_tokens * (2 * m.context_tokens + m.query_tokens + 1) // 2
                                         for m in self.members),
        }
        step = paged_attention(dtype, self.phase, self.backend, self.page_size, *self.head_geometry)
        return {key: evaluate(expression, axes) for key, expression in step["features"].items()}


def paged_attention(
    dtype: str, phase: AttentionPhase, backend: AttentionBackend, page_size: int,
    hq: int, hkv: int, head_dim: int,
) -> PrimitiveStep:
    features: dict[str, ShapeRule] = {
        "kv_bytes": ["mul", 2 * dtype_bytes()[dtype] * hkv * head_dim,
                     ["add", "batch.context_tokens", "batch.query_tokens"]],
        "members": "batch.members",
    }
    if phase == "decode":
        features["max_context_kv_heads"] = ["mul", hkv, ["add", "batch.max_context_tokens", 1]]
    else:
        features.update(causal_head_pairs=["mul", hq, "batch.attention_pairs"],
                        query_heads=["mul", hq, "batch.query_tokens"])

    return {
        "primitive": "paged_attention",
        "partition": _attention_partition(phase, backend, page_size, hq, hkv, head_dim),
        "features": features,
    }


def _attention_partition(
    phase: AttentionPhase, backend: AttentionBackend, page_size: int, hq: int, hkv: int, head_dim: int,
) -> dict[str, PartitionValue]:
    return {"backend": backend, "phase": phase, "page_size": page_size,
            "head_geometry": f"{hq}:{hkv}:{head_dim}",
            "timing_basis": "fa3_api_envelope" if backend == "fa3" else "device_event"}


def evaluate(expression: ShapeRule, variables: dict[str, int]) -> int:
    match expression:
        case int():
            return expression
        case str():
            return variables[expression]
        case ["add", left, right]:
            return evaluate(left, variables) + evaluate(right, variables)
        case ["mul", left, right]:
            return evaluate(left, variables) * evaluate(right, variables)
        case ["min", left, right]:
            return min(evaluate(left, variables), evaluate(right, variables))
        case _:
            raise ValueError(f"unsupported physical work expression: {expression}")
