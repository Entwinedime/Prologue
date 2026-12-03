"""Plan independent calibration for the shared physical primitive library."""

from math import isqrt
from typing import Any

from prologue.common.capture import JsonObject
from prologue.common.catalog import load_catalog_document
from prologue.common.io import read_json
from prologue.host.acquisition.recording import PublishedCapture, SessionCapture
from prologue.host.acquisition.rules import EvidenceGap
from prologue.host.libraries.release import asset_path
from prologue.integrations.frameworks.sglang.observation import primitives
from prologue.integrations.frameworks.sglang.observation.primitive_probes import (
    PEER_PRIMITIVES,
    PrimitiveProbePlan,
    attention_point,
)
from prologue.integrations.platforms.ascend.host.deployment import AscendDeployment

from .contracts import LocalCut, LocalRule, SGLangPlacement


class LocalPrimitive(LocalRule):
    name = "sglang.ascend.primitive_probe"
    worker = "--primitive-probe"
    priority = 30
    runtime_trace = False
    conditions = ("physical_participants", "hardware")

    @staticmethod
    def matches(query: JsonObject) -> bool:
        primitive = query.get("primitive", query.get("failure", {}).get("primitive"))
        return (
            primitive is not None
            and primitive not in {"host_interval", "config_residual"}
            and primitive in load_catalog_document()["primitives"]
        )

    @staticmethod
    def point(query: JsonObject) -> PrimitiveProbePlan:
        try:
            if "primitive" in query:
                return PrimitiveProbePlan.read(
                    {
                        key: query[key]
                        for key in ("primitive", "partition", "geometry", "repeats", "split")
                        if key in query
                    }
                )
            return _invert(query)
        except (KeyError, TypeError, ValueError, ArithmeticError) as error:
            raise EvidenceGap("unbound_primitive_geometry", detail=str(error)) from error

    @classmethod
    def session_key(cls, query: JsonObject, deployment: JsonObject) -> tuple[tuple[int, ...], str]:
        plan = cls.point(query)
        transport = query.get("features", {}).get("transport", {})
        ranks = tuple(
            query.get("ranks")
            or (transport.get("members") if plan.primitive in PEER_PRIMITIVES else ())
            or range(plan.peers)
        )
        if plan.primitive in PEER_PRIMITIVES:
            if len(ranks) != plan.peers:
                raise EvidenceGap("unbound_physical_peers", required=plan.peers)
            SGLangPlacement.check_local_placement(
                {
                    "work": "collective",
                    "features": {"transport": {"required": list(ranks)}},
                    "domain": {},
                },
                deployment,
            )
        platform = AscendDeployment(deployment, max(ranks, default=0) + 1, False)
        return tuple(platform.card(rank) for rank in ranks), str(plan.partition["hardware"])

    def cut(
        self,
        queries: list[JsonObject],
        session: tuple[tuple[int, ...], str],
        deployment: JsonObject,
        arguments: Any,
    ) -> LocalCut:
        cards, _ = session
        plans = [self.point(query).document() for query in queries]
        return LocalCut({"points": plans, "physical_workers": len(cards)}, list(cards), None)

    def qualify(
        self,
        queries: list[JsonObject],
        recording: PublishedCapture | SessionCapture,
        timeout: float | None = None,
    ) -> tuple[dict[str, JsonObject], list[JsonObject]]:
        name = "primitive-samples.json"
        product = read_json(asset_path(recording.source, recording.manifest["primitive_samples"]))
        for record in product["records"]:
            record["provenance"]["native_recording"] = recording.attempt_id
        return self.asset(name, product, [{"status": "qualified", "asset": name} for _ in queries])


_PAYLOAD_AXES = {
    "local_d2d": "payload_bytes",
    "host_transfer": "payload_bytes",
    "p2p_transfer": "payload_bytes",
    "hccl_allreduce": "rank_input_bytes",
    "hccl_allgather": "input_shard_bytes",
    "hccl_reducescatter": "output_shard_bytes",
}


def _positive(value: int | float, divisor: int = 1) -> int:
    if value <= 0 or divisor <= 0 or value % divisor:
        raise ValueError("primitive dimensions must divide exactly into positive integers")
    return int(value // divisor)


def _dense(features: JsonObject, width: int, hidden: int | None) -> JsonObject:
    m = _positive(features["m"])
    product = _positive(features["weight_bytes"], width)
    total = _positive(features["act_bytes"], width * m)
    root = isqrt(total * total - 4 * product)
    k = (total - root) // 2
    n = total - k
    if n == hidden:
        n, k = k, n
    return {"m": m, "n": _positive(n), "k": _positive(k)}


def _norm(query: JsonObject, model: JsonObject, width: int, residual: bool, logical: int) -> JsonObject:
    choices = []
    for hidden in dict.fromkeys([model["hidden_size"], model.get("head_dim")]):
        if not hidden:
            continue
        row_bytes = (4 if residual else 2) * width * hidden + 4
        rest = logical - width * hidden
        if rest > 0 and rest % row_bytes == 0:
            choices.append({"m": int(rest // row_bytes), "hidden": hidden})
    tokens = query["features"]["axes"].get("batch.query_tokens")
    if choices:
        return next((g for g in choices if g["m"] == tokens), choices[0])
    raise ValueError("no model width fits the normalization coordinates")


def _experts(domain: JsonObject, part: JsonObject, features: JsonObject, dtype: str) -> JsonObject:
    first, second = part["expert_shape"].split("/")
    hidden, expanded = map(int, first.strip("[]").split(","))
    inter, output = map(int, second.strip("[]").split(","))
    if hidden != output or expanded != 2 * inter:
        raise ValueError("expert weight shapes are inconsistent")

    local = domain["expert_layers"][0]["experts"] // domain["parallel"]["logical_ep"]
    active, routes, peak = (_positive(features[key]) for key in ("active_experts", "local_routes", "max_expert_load"))
    uniform = routes == active * peak
    if not (
        active <= local
        and peak + active - 1 <= routes <= active * peak
        and part["distribution_regime"] == ("uniform" if uniform else "skew")
    ):
        raise ValueError("expert routes do not fit the observed distribution")

    remaining = routes - peak - active + 1
    counts = [peak]
    for _ in range(active - 1):
        extra = min(peak - 1, remaining)
        counts.append(1 + extra)
        remaining -= extra
    return {"counts": counts + [0] * (local - active), "hidden": hidden, "intermediate": inter, "dtype": dtype}


def _embedding(
    model: JsonObject,
    parallel: JsonObject,
    part: JsonObject,
    features: JsonObject,
    dtype: str,
    width: int,
) -> tuple[JsonObject, JsonObject]:
    hidden, tp = model["hidden_size"], parallel["logical_tp"]
    vocab = (model["vocab_size"] + tp - 1) // tp
    start = parallel["tp_rank"] * vocab
    rows = _positive(features["output_bytes"], width * hidden)
    unique = features["row_bytes"] // (width * hidden)
    if not 0 <= unique <= min(vocab, rows) or (not unique and part["tp_path"] == "tp1"):
        raise ValueError("embedding rows exceed the local vocabulary or token count")

    unique = int(unique)
    tokens = list(range(start, start + unique))
    tokens.extend([start if unique else (0 if start else vocab)] * (rows - unique))
    step = primitives.embedding(
        width * hidden,
        rows,
        len({t for t in tokens if start <= t < start + vocab}),
        part["tp_path"],
        part["shard_position"],
    )
    return {"vocab": vocab, "hidden": hidden, "tokens": tokens, "shard_start": start, "dtype": dtype}, step["features"]


def _tensor_geometry(
    name: str,
    part: JsonObject,
    features: JsonObject,
    query: JsonObject,
) -> tuple[JsonObject, JsonObject]:
    domain = query["domain"]
    implementation = domain["implementation"]
    model = implementation["model"]
    dtype = str(part.get("dtype", implementation["dtype"])).removeprefix("torch.")
    width = primitives.dtype_bytes()[dtype]

    match name:
        case "dense_gemm":
            g = _dense(features, width, model.get("hidden_size"))
            step = primitives.dense_gemm(dtype, part["layout"], g["n"], g["k"], g["m"])
        case "rmsnorm" | "add_rmsnorm":
            residual = name == "add_rmsnorm"
            g = _norm(query, model, width, residual, features["logical_bytes"])
            step = primitives.rmsnorm(dtype, g["hidden"], float(part["eps_bucket"]), g["m"], residual=residual)
        case "swiglu":
            sizes = (
                model.get("intermediate_size", 0) // domain["parallel"]["logical_tp"],
                model.get("moe_intermediate_size"),
            )
            logical = features["logical_bytes"]
            inter = next((n for n in sizes if n and logical % (3 * width * n) == 0), None)
            if inter is None:
                raise ValueError("no intermediate width fits the SwiGLU coordinates")
            g = {"intermediate": inter, "m": _positive(logical, 3 * width * inter)}
            step = primitives.swiglu(dtype, inter, g["m"])
        case "rope" | "kv_cache_write":
            return _heads(name, part, features, domain, model, dtype, width)
        case "embedding":
            return _embedding(model, domain["parallel"], part, features, dtype, width)
        case "moe_grouped_gemm":
            g = _experts(domain, part, features, dtype)
            counts = g["counts"]
            return g, {
                "active_experts": sum(n > 0 for n in counts),
                "local_routes": sum(counts),
                "max_expert_load": max(counts),
            }
        case _:
            raise ValueError(f"cannot invert {name} from one reported primitive step")

    return g, {key: primitives.evaluate(value, {}) for key, value in step["features"].items()}


def _heads(
    name: str,
    part: JsonObject,
    features: JsonObject,
    domain: JsonObject,
    model: JsonObject,
    dtype: str,
    width: int,
) -> tuple[JsonObject, JsonObject]:
    head = model.get("head_dim") or model["hidden_size"] // model["num_attention_heads"]
    hkv = domain["kv_layout"]["head_num"]
    g = {"kv_heads": hkv, "head_dim": head}
    if name == "rope":
        hq = model["num_attention_heads"] // domain["parallel"]["logical_tp"]
        m = _positive(features["logical_bytes"], width * head * (hq + 2 * hkv + 2))
        g.update(m=m, query_heads=hq)
        if part["fused_mode"] == "fused_qk_norm":
            g["epsilon"] = float(model["rms_norm_eps"])
        step = primitives.rope(dtype, part["fused_mode"], hq, hkv, head, m)
    else:
        token_bytes = 2 * width * hkv * head
        m = g["m"] = _positive(features["write_bytes"], token_bytes)
        step = primitives.kv_cache_write(dtype, part["page_size"], token_bytes, m)

    return g, {key: primitives.evaluate(value, {}) for key, value in step["features"].items()}


def _invert(query: JsonObject) -> PrimitiveProbePlan:
    failure = query["failure"]
    name, part = failure["primitive"], failure["partition"]
    features = query["features"]["steps"][failure.get("step", 0)]["features"]
    if name == "ep_alltoall":
        raise ValueError("the rank-local operand does not identify the peer matrix")

    if axis := _PAYLOAD_AXES.get(name):
        size = _positive(features[axis])
        g, computed = {"payload_bytes": size}, {axis: size}
    elif name == "paged_attention":
        dtype = query["domain"]["implementation"]["dtype"].removeprefix("torch.")
        members = [
            {"context_tokens": member["context_tokens"], "query_tokens": member["new_tokens"]}
            for member in query["invocation"]["members"]
        ]
        g = {"dtype": dtype, "members": members}
        computed = attention_point(PrimitiveProbePlan(name, part, g)).features(dtype)
    else:
        g, computed = _tensor_geometry(name, part, features, query)

    if computed != features:
        raise ValueError("probe forward features differ from the requested coordinates")
    return PrimitiveProbePlan.read({"primitive": name, "partition": part, "geometry": g})


rules = (LocalPrimitive,)
