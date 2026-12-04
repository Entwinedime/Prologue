"""Acquire independent physical calibration coordinates on native Ascend devices."""

import os
from collections.abc import Callable, Mapping
from dataclasses import asdict, dataclass
from functools import partial
from itertools import accumulate
from pathlib import Path
from tempfile import TemporaryDirectory
from time import perf_counter_ns
from typing import Any, Literal, Self, cast

from prologue.common.capture import JsonObject
from prologue.common.catalog import load_catalog_document
from prologue.common.io import read_json, write_json
from prologue.integrations.frameworks.sglang.abi.symbols import SYMBOLS, image_revision, resolve
from prologue.integrations.frameworks.sglang.observation import primitives
from prologue.integrations.frameworks.sglang.observation.window import publish_capture
from prologue.integrations.platforms.ascend.placement import WorkerPlacement

PEER_PRIMITIVES = frozenset({"hccl_allreduce", "hccl_allgather", "hccl_reducescatter", "p2p_transfer", "ep_alltoall"})
COLD_BYTES = 512 * 1024**2


@dataclass(frozen=True, slots=True)
class PrimitiveProbePlan:
    primitive: str
    partition: dict[str, primitives.PartitionValue]
    geometry: dict[str, Any]
    repeats: int = 32
    split: Literal["train", "holdout"] = "train"

    @classmethod
    def read(cls, value: JsonObject) -> Self:
        plan = cls(**value)
        if problem := plan.input_problem():
            raise ValueError(problem)
        return plan

    def input_problem(self) -> str | None:
        name, partition = self.primitive, self.partition
        spec = load_catalog_document()["primitives"][name]
        if partition.keys() != set(spec["partition_keys"]):
            return f"invalid probe partition for {name}"
        if self.repeats <= 0 or self.split not in ("train", "holdout"):
            return "probe requires positive repeats and a train or holdout split"

        match name:
            case "paged_attention":
                if partition["phase"] not in ("decode", "extend") or partition["backend"] not in ("fa3", "cann", "fia"):
                    return "paged attention requires a supported phase and backend"
                if self.geometry["dtype"] not in primitives.dtype_bytes():
                    return "paged attention requires a supported dtype"
                point = attention_point(self)
                hq, hkv, head_dim = point.head_geometry
                if (point.page_size <= 0 or min(hq, hkv, head_dim) <= 0 or hq % hkv or not point.members
                    or any(m.context_tokens < 0 or m.query_tokens <= 0
                           or (point.phase == "decode" and m.query_tokens != 1)
                           for m in point.members)):
                    return "invalid paged attention member or head geometry"
                if any(partition[key] != value for key, value in point.partition.items()):
                    return "paged attention partition differs from the requested members"

            case "local_d2d":
                if partition["cache_regime"] != "cold":
                    return "device copy calibration uses cold operands"
            case "host_transfer":
                if (partition["memory_kind"], partition["numa_locality"]) not in (
                    ("pinned", "unknown_pinned"), ("pageable", "same_numa"),
                ):
                    return "copy calibration requires pinned memory or same-NUMA pageable memory"

            case "hccl_allreduce" | "hccl_allgather" | "hccl_reducescatter" | "p2p_transfer":
                size = self.geometry["payload_bytes"]
                dtype = str(partition["dtype"])
                if size <= 0 or size % primitives.dtype_bytes()[dtype]:
                    return "peer payload must contain complete dtype elements"
            case "host_interval" | "config_residual":
                return f"{name} requires a native serving cut"

        return None

    @property
    def peers(self) -> int:
        if self.primitive == "p2p_transfer":
            return 2
        return int(self.partition["group_size"]) if self.primitive in PEER_PRIMITIVES else 1

    def document(self) -> JsonObject:
        return asdict(self)


def attention_point(plan: PrimitiveProbePlan) -> primitives.PagedAttentionProbePoint:
    partition = plan.partition
    members = tuple(primitives.AttentionMember(**member) for member in plan.geometry["members"])
    phase = cast(primitives.AttentionPhase, partition["phase"])
    backend = cast(primitives.AttentionBackend, partition["backend"])
    page_size = int(partition["page_size"])
    hq, hkv, head_dim = map(int, str(partition["head_geometry"]).split(":"))
    return primitives.PagedAttentionProbePoint(members, phase, backend, page_size, (hq, hkv, head_dim))


def sample_record(
    plan: PrimitiveProbePlan, features: Mapping[str, int], samples: list[int],
    output: Path, index: int, protocol: str,
) -> JsonObject:
    return {
        "primitive": plan.primitive, "partition": plan.partition, "features": dict(features),
        "observations_ns": samples, "split": plan.split,
        "provenance": {"campaign": "sglang-primitive-probe", "file": str(output), "row": index,
                       "protocol": protocol, "geometry": plan.geometry},
    }


class NativeProbe:
    def __init__(self, rank: int, *, numa_bound: bool) -> None:
        import torch
        import torch_npu

        self.torch = torch
        self.sdk = torch_npu
        self.npu = torch.npu
        self.device = f"npu:{rank}"
        self.npu.set_device(rank)
        self.rank = rank
        self.numa_bound = numa_bound
        self.eviction = self.tensor((COLD_BYTES // 2,), "bfloat16")
        self.sink = torch.empty_like(self.eviction)
        self.lead = [self.tensor((6144, 6144), "bfloat16") for _ in range(3)]

    def tensor(self, shape: tuple[int, ...], dtype: str) -> Any:
        return self.torch.zeros(shape, dtype=getattr(self.torch, dtype), device=self.device)

    def measure(
        self, operation: Callable[[], Any], count: int, *, barrier: Callable[[], Any] | None = None,
        timing_basis: str = "device_event",
    ) -> list[int]:
        self.torch.mm(self.lead[0], self.lead[1], out=self.lead[2])
        self.sink.copy_(self.eviction)
        for _ in range(4):
            operation()
        self.npu.synchronize()
        start, end = (self.npu.Event(enable_timing=True) for _ in range(2))
        lead = self.npu.Event()
        samples: list[int] = []
        for _ in range(3 * count):
            if barrier is not None:
                barrier()

            if timing_basis == "host_wall":
                self.sink.copy_(self.eviction)
                self.npu.synchronize()
                begin = perf_counter_ns()
                operation()
                self.npu.synchronize()
                samples.append(perf_counter_ns() - begin)
            elif timing_basis == "fa3_api_envelope":
                # Pinned FA3 reads its device metadata synchronously inside the public API.
                self.sink.copy_(self.eviction)
                start.record()
                operation()
                end.record()
                end.synchronize()
                samples.append(round(start.elapsed_time(end) * 1_000_000))

            else:
                self.torch.mm(self.lead[0], self.lead[1], out=self.lead[2])
                self.torch.mm(self.lead[0], self.lead[1], out=self.lead[2])
                lead.record()
                self.sink.copy_(self.eviction)
                start.record()
                operation()
                end.record()
                queued = not lead.query()

                end.synchronize()
                if queued:
                    samples.append(round(start.elapsed_time(end) * 1_000_000))
            if barrier is not None:
                # Every physical peer must enter each timed collective.
                accepted = self.tensor((1,), "int32").fill_(len(samples))
                self.torch.distributed.all_reduce(accepted, op=self.torch.distributed.ReduceOp.MIN)
                del samples[int(accepted.item()):]
            if len(samples) == count:
                return samples

        raise RuntimeError("native queue did not supply enough lead-verified windows")

    def operation(self, plan: PrimitiveProbePlan) -> tuple[Callable[[], Any], dict[str, int]]:
        name, part, g = plan.primitive, plan.partition, plan.geometry
        torch, sdk = self.torch, self.sdk
        dtype = str(part.get("dtype", g.get("dtype", "bfloat16")))
        match name:
            case "dense_gemm":
                m, n, k = (g[key] for key in ("m", "n", "k"))
                x, w = self.tensor((m, k), dtype), self.tensor((n, k), dtype)
                if part["layout"] == "fractal_nz":
                    w = sdk.npu_format_cast(w, 29)
                call = partial(torch.nn.functional.linear, x, w)
                step = primitives.dense_gemm(dtype, str(part["layout"]), n, k, m)

            case "rmsnorm" | "add_rmsnorm":
                m, h, eps = g["m"], g["hidden"], float(part["eps_bucket"])
                x, w = self.tensor((m, h), dtype), self.tensor((h,), dtype).fill_(1)
                residual = name == "add_rmsnorm"
                call = (partial(sdk.npu_add_rms_norm, x, self.tensor((m, h), dtype), w, epsilon=eps)
                        if residual else partial(sdk.npu_rms_norm, x, w, epsilon=eps))
                step = primitives.rmsnorm(dtype, h, eps, m, residual=residual)

            case "swiglu":
                m, width = g["m"], g["intermediate"]
                call = partial(sdk.npu_swiglu, self.tensor((m, 2 * width), dtype), dim=-1)
                step = primitives.swiglu(dtype, width, m)

            case "rope":
                call, step = self.rope(plan, dtype)

            case "kv_cache_write":
                m, hkv, head = g["m"], g["kv_heads"], g["head_dim"]
                page = int(part["page_size"])
                rows = self.tensor((m, hkv, head), dtype)
                cache = self.tensor(((m + page - 1) // page, page, hkv, head), dtype)
                v_cache = torch.empty_like(cache)
                slots = torch.arange(m, device=self.device, dtype=torch.int32)
                call = partial(sdk._npu_reshape_and_cache, key=rows, value=rows, key_cache=cache,
                               value_cache=v_cache, slot_indices=slots)
                step = primitives.kv_cache_write(dtype, page, 2 * hkv * head * rows.element_size(), m)

            case "paged_attention":
                point = attention_point(plan)
                return self.attention(point, dtype), point.features(dtype)

            case "embedding":
                call, step = self.embedding(plan, dtype)

            case "moe_grouped_gemm":
                return self.moe(plan, dtype)

            case "local_d2d" | "host_transfer":
                return self.copy(plan)

            case _:
                return self.peer_operation(plan, dtype)

        return call, {key: primitives.evaluate(value, {}) for key, value in step["features"].items()}

    def rope(self, plan: PrimitiveProbePlan, dtype: str) -> tuple[Callable[[], Any], primitives.PrimitiveStep]:
        g = plan.geometry
        m, hq, hkv, head = (g[key] for key in ("m", "query_heads", "kv_heads", "head_dim"))
        mode = str(plan.partition["fused_mode"])
        cos = self.tensor((m, 1, 1, head), dtype).fill_(1)
        sin = self.tensor((m, 1, 1, head), dtype)
        if mode == "separate":
            q, k = (self.tensor((m, 1, h, head), dtype) for h in (hq, hkv))

            def call() -> Any:
                return self.sdk.npu_rotary_mul(q, cos, sin), self.sdk.npu_rotary_mul(k, cos, sin)
        else:
            qkv = self.tensor((m, (hq + 2 * hkv) * head), dtype)
            weights = {}
            if mode == "fused_qk_norm":
                weights = {"q_weight": self.tensor((head,), dtype).fill_(1),
                           "k_weight": self.tensor((head,), dtype).fill_(1), "eps": g["epsilon"]}
            call = partial(resolve(SYMBOLS.split_qkv_rmsnorm_rope), qkv, sin, cos, hq * head, hkv * head,
                           head, **weights)

        return call, primitives.rope(dtype, mode, hq, hkv, head, m)

    def attention(self, point: primitives.PagedAttentionProbePoint, dtype: str) -> Callable[[], Any]:
        torch, sdk = self.torch, self.sdk
        hq, hkv, head = point.head_geometry
        query = [m.query_tokens for m in point.members]
        lengths = [m.context_tokens + m.query_tokens for m in point.members]
        blocks = [(length + point.page_size - 1) // point.page_size for length in lengths]
        page_table = torch.zeros((len(blocks), max(blocks)), dtype=torch.int32)
        for i, (start, count) in enumerate(zip(accumulate(blocks, initial=0), blocks, strict=False)):
            page_table[i, :count] = torch.arange(start, start + count)
        table = page_table.to(self.device)
        keys = self.tensor((sum(blocks), point.page_size, hkv, head), dtype)
        values = torch.empty_like(keys).zero_()
        q = self.tensor((sum(query), hq, head), dtype)
        scale = head**-0.5
        decode = point.phase == "decode"
        if point.backend == "fa3":
            ctx = torch.tensor(lengths, dtype=torch.int32, device=self.device)
            options = {} if decode else {
                "cu_seqlens_q": torch.tensor(list(accumulate(query, initial=0)), dtype=torch.int32, device=self.device),
                "max_seqlen_q": max(query), "causal": True,
            }
            return partial(resolve(SYMBOLS.flash_attn_with_kvcache), q.unsqueeze(1) if decode else q, keys, values,
                           page_table=table, cache_seqlens=ctx, softmax_scale=scale, **options)

        mask_width = max(2048, max(lengths))
        mask = torch.ones((mask_width, mask_width), dtype=torch.bool, device=self.device).triu_(1)
        if point.backend == "fia":
            return partial(sdk.npu_fused_infer_attention_score_v2, q, keys.flatten(2), values.flatten(2),
                           num_query_heads=hq, num_key_value_heads=hkv, input_layout="TND",
                           block_table=table, block_size=point.page_size, softmax_scale=scale, atten_mask=mask,
                           sparse_mode=3, actual_seq_qlen=list(accumulate(query)), actual_seq_kvlen=lengths)
        if not decode:
            q = q.flatten(1)
        options = {
            "query": q, "key_cache": keys, "value_cache": values, "num_heads": hq, "num_kv_heads": hkv,
            "scale_value": scale, "block_table": table, "context_lens": torch.tensor(lengths, dtype=torch.int32),
            "out": torch.empty_like(q),
        }
        return (partial(sdk._npu_paged_attention, **options) if decode else
                partial(sdk._npu_flash_attention_qlens, **options, mask=mask.to(q.dtype),
                        seq_len=torch.tensor(query, dtype=torch.int32)))

    def embedding(self, plan: PrimitiveProbePlan, dtype: str) -> tuple[Callable[[], Any], primitives.PrimitiveStep]:
        g, torch = plan.geometry, self.torch
        vocab, width = g["vocab"], g["hidden"]
        tokens = g["tokens"]
        start = g.get("shard_start", 0)
        end = start + vocab
        ids = torch.tensor(tokens, dtype=torch.int64, device=self.device)
        weight = self.tensor((vocab, width), dtype)
        unique = {token for token in tokens if start <= token < end}
        tp_path, position = str(plan.partition["tp_path"]), str(plan.partition["shard_position"])
        if tp_path == "tp1":
            call = partial(torch.nn.functional.embedding, ids, weight)
        else:
            mask_tensor = resolve(SYMBOLS.get_masked_input_and_mask)

            def call() -> Any:
                masked, mask = mask_tensor(ids, start, end, 0, 0, 0)
                return torch.nn.functional.embedding(masked.long(), weight).masked_fill_(mask.unsqueeze(-1), 0)

        return call, primitives.embedding(width * weight.element_size(), len(tokens), len(unique), tp_path, position)

    def moe(self, plan: PrimitiveProbePlan, dtype: str) -> tuple[Callable[[], Any], dict[str, int]]:
        g, torch = plan.geometry, self.torch
        counts, hidden, intermediate = g["counts"], g["hidden"], g["intermediate"]
        rows = sum(counts)
        x = self.tensor((rows, hidden), dtype)
        groups = torch.tensor(counts, dtype=torch.int64, device=self.device)
        w13 = self.tensor((len(counts), hidden, 2 * intermediate), dtype)
        w2 = self.tensor((len(counts), intermediate, hidden), dtype)
        if plan.partition["weight_layout"] == "FRACTAL_NZ":
            w13, w2 = (self.sdk.npu_format_cast(w, 29) for w in (w13, w2))
        swiglu = resolve(SYMBOLS.swiglu_quant)

        def grouped(tensor: Any, weight: Any) -> Any:
            return torch.ops.npu.npu_grouped_matmul(
                x=[tensor], weight=[weight], split_item=2, group_list_type=1, group_type=0,
                group_list=groups, output_dtype=tensor.dtype,
            )[0]

        def call() -> Any:
            gate = grouped(x, w13)
            activated, _ = swiglu(gate, groups, 1, need_quant=False)
            return grouped(activated, w2)

        return call, {"active_experts": sum(count > 0 for count in counts),
                      "local_routes": rows, "max_expert_load": max(counts)}

    def copy(self, plan: PrimitiveProbePlan) -> tuple[Callable[[], Any], dict[str, int]]:
        size = plan.geometry["payload_bytes"]
        device = self.tensor((size,), "uint8")
        part = plan.partition
        if plan.primitive == "local_d2d":
            return partial(self.torch.empty_like(device).copy_, device), {"payload_bytes": size}

        pinned = part["memory_kind"] == "pinned"
        if not pinned and not self.numa_bound:
            raise RuntimeError("pageable copy calibration requires verified NUMA binding")
        host = self.torch.zeros(size, dtype=self.torch.uint8, pin_memory=pinned)
        source, target = (host, device) if part["direction"] == "host_to_device" else (device, host)
        call = partial(target.copy_, source, non_blocking=part["sync_mode"] == "nonblocking")
        return call, {"payload_bytes": size}

    def peer_operation(self, plan: PrimitiveProbePlan, dtype: str) -> tuple[Callable[[], Any], dict[str, int]]:
        torch, name, g = self.torch, plan.primitive, plan.geometry
        dist = torch.distributed
        if name == "ep_alltoall":
            matrix = g["peer_rows"]
            rank = self.rank
            send, receive = matrix[rank], [row[rank] for row in matrix]
            x = self.tensor((sum(send), g["hidden"]), dtype)
            y = self.tensor((sum(receive), g["hidden"]), dtype)
            outgoing = [sum(row) - row[i] for i, row in enumerate(matrix)]
            incoming = [sum(column) - column[i] for i, column in enumerate(zip(*matrix, strict=True))]
            if plan.partition["observation_scope"] == "rank_local":
                outgoing = [outgoing[rank]]
                incoming = [incoming[rank]]
                local = send[rank]
            else:
                local = sum(row[i] for i, row in enumerate(matrix))
            return partial(dist.all_to_all_single, y, x, receive, send), {
                "remote_total_rows": sum(outgoing) if len(outgoing) > 1 else sum(outgoing) + sum(incoming),
                "peak_remote_send_rows": max(outgoing) if len(outgoing) > 1 else max(
                    [n for i, n in enumerate(send) if i != rank], default=0),
                "peak_remote_recv_rows": max(incoming) if len(incoming) > 1 else max(
                    [n for i, n in enumerate(receive) if i != rank], default=0),
                "local_rows": local,
            }

        size = g["payload_bytes"]
        elements = size // primitives.dtype_bytes()[dtype]
        x = self.tensor((elements,), dtype)
        match name:
            case "hccl_allreduce":
                return partial(dist.all_reduce, x), {"rank_input_bytes": size}
            case "hccl_allgather":
                y = self.tensor((elements * plan.peers,), dtype)
                return partial(dist.all_gather_into_tensor, y, x), {"input_shard_bytes": size}
            case "hccl_reducescatter":
                source = self.tensor((elements * plan.peers,), dtype)
                return partial(dist.reduce_scatter_tensor, x, source), {"output_shard_bytes": size}
            case _:
                call = partial(dist.send, x, 1) if self.rank == 0 else partial(dist.recv, x, 0)
                return call, {"payload_bytes": size}


def _worker(rank: int, peers: int, plans: tuple[PrimitiveProbePlan, ...], output: Path, rendezvous: str) -> None:
    import torch.distributed as distributed

    numa_bound = WorkerPlacement.environment in os.environ
    if numa_bound:
        WorkerPlacement.bind_worker(rank)
    probe = NativeProbe(rank, numa_bound=numa_bound)
    barrier = None
    if peers > 1:
        distributed.init_process_group("hccl", init_method=rendezvous, rank=rank, world_size=peers)
        barrier = distributed.barrier

    records = []
    try:
        for index, plan in enumerate(plans):
            operation, features = probe.operation(plan)
            basis = str(plan.partition.get("timing_basis", "device_event"))
            observations = probe.measure(operation, plan.repeats, barrier=barrier, timing_basis=basis)
            protocol = {"host_wall": "operand_ready_wall", "fa3_api_envelope": "fa3_api_envelope"}.get(
                basis, "queued_single_v2"
            )
            records.append(sample_record(plan, features, observations, output / "primitive-samples.json",
                                         index, protocol))
        write_json(output / f"rank-{rank}.json", records, replace=False)
    finally:
        if peers > 1:
            distributed.destroy_process_group()


def run_probes(job: JsonObject, output: Path) -> None:
    from torch.multiprocessing import spawn

    plans = tuple(PrimitiveProbePlan.read(point) for point in job["points"])
    peers = int(job.get("physical_workers", 1))
    if not plans or any(plan.peers != peers for plan in plans):
        raise ValueError("probe plans must share one physical participant group")

    output.mkdir(parents=True, exist_ok=True)
    with TemporaryDirectory(dir=output) as temporary:
        scratch = Path(temporary)
        rendezvous = (scratch / "rendezvous").absolute().as_uri()
        if peers == 1:
            _worker(0, peers, plans, scratch, rendezvous)
        else:
            spawn(_worker, args=(peers, plans, scratch, rendezvous), nprocs=peers)
        per_rank = [read_json(scratch / f"rank-{rank}.json") for rank in range(peers)]

    records = []
    name = "primitive-samples.json"
    for plan, rows in zip(plans, zip(*per_rank, strict=True), strict=True):
        for row in rows:
            row["provenance"]["file"] = str(output / name)
        if plan.partition.get("observation_scope") == "rank_local":
            records.extend(row | {"provenance": row["provenance"] | {"rank": rank}}
                           for rank, row in enumerate(rows))
        else:
            windows = zip(*(row["observations_ns"] for row in rows), strict=True)
            records.append(rows[0] | {"observations_ns": [max(window) for window in windows]})

    write_json(output / name, {"schema_version": load_catalog_document()["schema_version"], "records": records})
    publish_capture(output, image_revision(), 0, primitive_samples=name)
