"""Verify native physical work declarations across worker and engine boundaries."""

import os
import sqlite3
import subprocess
import sys
from contextlib import closing, nullcontext
from importlib.util import find_spec
from pathlib import Path
from tempfile import TemporaryDirectory
from types import SimpleNamespace
from unittest import TestCase, skipUnless
from unittest.mock import Mock, patch

from prologue.common.capture import JsonObject, SemanticCapture
from prologue.common.catalog import load_catalog_document
from prologue.common.io import read_json, read_jsonl, write_json
from prologue.host.acquisition.options import QualificationOptions
from prologue.host.acquisition.recording import PublishedCapture
from prologue.host.acquisition.rules import AcquisitionContext, EvidenceGap
from prologue.host.performance.catalog import load_catalog
from prologue.host.performance.fitting import load_primitive_records
from prologue.host.runtime.docker import ModelingProcess
from prologue.integrations.frameworks.sglang.abi.hooks import HookTable
from prologue.integrations.frameworks.sglang.abi.symbols import SYMBOLS
from prologue.integrations.frameworks.sglang.acquisition.evidence import WorkerCapture
from prologue.integrations.frameworks.sglang.acquisition.local_recipes import LocalSchedulerBatch
from prologue.integrations.frameworks.sglang.acquisition.primitive_recipes import LocalPrimitive
from prologue.integrations.frameworks.sglang.observation import plugin, primitives
from prologue.integrations.frameworks.sglang.observation.primitive_probes import (
    DeviceKernelSpan,
    DeviceKernelWindow,
    attention_point,
    extract_fa3_kernel_durations,
    read_fa3_profiler_db,
    sample_record,
)
from prologue.integrations.platforms.ascend.analysis.commands import NativeStreamCall, StreamCommand
from prologue.integrations.platforms.ascend.analysis.observation import trim_device_boundaries
from prologue.integrations.platforms.ascend.analysis.queue_dependencies import QueueDependencies
from prologue.integrations.platforms.ascend.analysis.spans import ObservedSpans
from prologue.integrations.platforms.ascend.analysis.trace import AscendTrace
from prologue.integrations.platforms.ascend.trace_store import Interval, NativeCall, SdkApi, ThreadIntervals

ROOT = Path(__file__).resolve().parents[2]
PHYSICS = ROOT / "data/physics-probing"
SGLANG = ROOT / "src/python/prologue/integrations/frameworks/sglang"
BF16 = "bfloat16"


def attention_query(contexts: list[int], queries: list[int], phase: primitives.AttentionPhase) -> JsonObject:
    return {
        "primitive": "paged_attention",
        "partition": {
            "hardware": "Ascend910B3",
            "config_id": "attention-16-4",
            "backend": "fa3",
            "phase": phase,
            "page_size": 16,
            "head_geometry": "16:4:128",
            "distribution_regime": "uniform" if len(set(zip(contexts, queries, strict=True))) == 1 else "skew",
        },
        "geometry": {
            "dtype": BF16,
            "members": [{"context_tokens": c, "query_tokens": q} for c, q in zip(contexts, queries, strict=True)],
        },
    }


def raw_features(campaign: str, row: JsonObject) -> primitives.PrimitiveStep | None:
    if campaign in {"dense", "logits"}:
        return primitives.dense_gemm(BF16, "dense_nd", row["n"], row["k"], row["m"])

    if campaign in {"r2-ew", "r2-rope"}:
        match row["op"]:
            case "rms" | "add_rms":
                return primitives.rmsnorm(BF16, row["h"], row["epsilon"], row["m"], residual=row["op"] == "add_rms")
            case "swiglu":
                return primitives.swiglu(BF16, row["layout"]["shape"][-1] // 2, row["m"])
            case _:
                return primitives.rope(BF16, row["op"], row["hq"], row["hkv"], 128, row["m"])

    if row.get("component") == "kv_write":
        return primitives.kv_cache_write(BF16, 16, 4 * row["hkv"] * 128, row["b"] * row["q"])
    if campaign.startswith("r2-embedding"):
        width = row["layout"]["shape"][1] * 2
        return primitives.embedding(width, row["m"], row["unique_rows"], "tp1", "first")
    if campaign in {"attention", "attention-extend", "r2-cann"}:
        members = tuple(primitives.AttentionMember(length - row["q"], row["q"]) for length in row["lens"])
        point = primitives.PagedAttentionProbePoint(
            members, row["phase"], row["api"], row.get("page_size", 16), (row["hq"], row["hkv"], 128)
        )
        return {"primitive": "paged_attention", "partition": point.partition, "features": point.features(BF16)}

    if campaign == "moe-direct":
        return {
            "primitive": "moe_grouped_gemm",
            "partition": {},
            "features": {
                "active_experts": sum(n > 0 for n in row["counts"]),
                "local_routes": sum(row["counts"]),
                "max_expert_load": max(row["counts"]),
            },
        }

    if campaign.startswith(("r2-d2d-", "copy-", "p2p-")):
        name = (
            "local_d2d"
            if campaign.startswith("r2-d2d-")
            else "host_transfer"
            if campaign.startswith("copy-")
            else "p2p_transfer"
        )
        return {"primitive": name, "partition": {}, "features": {"payload_bytes": row["payload_bytes"]}}

    if campaign.startswith("hccl-"):
        name, axis = {
            "all_reduce": ("hccl_allreduce", "rank_input_bytes"),
            "all_gather": ("hccl_allgather", "input_shard_bytes"),
            "reduce_scatter": ("hccl_reducescatter", "output_shard_bytes"),
        }[row["group"]]
        bundle = row["cards"].split(",")
        width = row["input_bytes"] // (len(bundle) if row["group"] == "reduce_scatter" else 1)
        return {"primitive": name, "partition": {}, "features": {axis: width}}

    if campaign.startswith("ep-"):
        matrix = row["matrix"]
        sent = [sum(row) - row[index] for index, row in enumerate(matrix)]
        received = [sum(column) - column[index] for index, column in enumerate(zip(*matrix, strict=True))]
        return {
            "primitive": "ep_alltoall",
            "partition": {},
            "features": {
                "remote_total_rows": sum(sent),
                "peak_remote_send_rows": max(sent),
                "peak_remote_recv_rows": max(received),
                "local_rows": sum(row[index] for index, row in enumerate(matrix)),
            },
        }

    return None


class PrimitiveObservationTests(TestCase):
    @skipUnless(
        (PHYSICS / "phase2/primitive-samples.json").is_file() and (PHYSICS / "phase1/raw").is_dir(),
        "requires physics-probing Phase 1 and Phase 2 artifacts",
    )
    def test_physical_bytes_match_phase1_conversion(self) -> None:
        samples = read_json(PHYSICS / "phase2/primitive-samples.json")["records"]
        sources = {}
        compared = set()
        for sample in samples:
            provenance = sample["provenance"]
            campaign = provenance["campaign"]
            raw_path = PHYSICS / "phase1/raw" / campaign / Path(provenance["file"]).name
            if raw_path not in sources:
                sources[raw_path] = list(read_jsonl(raw_path))
            row = sources[raw_path][provenance["row"]]
            step = raw_features(campaign, row)
            if step is None:
                continue
            with self.subTest(primitive=sample["primitive"], campaign=campaign, row=provenance["row"]):
                self.assertEqual(step["primitive"], sample["primitive"])
                self.assertEqual(step["features"], sample["features"])
            compared.add(step["primitive"])

        self.assertEqual(len(compared), 16)

    def test_unequal_attention_v2_roundtrip(self) -> None:
        rows = []
        with TemporaryDirectory() as scratch:
            path = Path(scratch) / "primitive-samples.json"
            for contexts, queries, phase in (
                ([64, 256, 1024], [1, 1, 1], "decode"),
                ([64, 256, 512, 1024], [1, 3, 7, 16], "extend"),
                (list(range(64, 576, 64)), [8] * 8, "extend"),
            ):
                query = attention_query(contexts, queries, phase)
                plan = LocalPrimitive.point(query)
                point = attention_point(plan)
                features = point.features(BF16)
                self.assertEqual(features["kv_bytes"], 2048 * (sum(contexts) + sum(queries)))
                self.assertEqual(point.partition["distribution_regime"], "skew")
                rows.append(sample_record(plan, features, [1001, 1002], path, len(rows), "test"))
            write_json(path, {"schema_version": 2, "records": rows})
            self.assertEqual(len(load_primitive_records([path], load_catalog())), 3)

    def test_fa3_pure_kernel_extraction_and_validation(self) -> None:
        windows = [
            DeviceKernelWindow("fa3:0:0", stream=3, start_ns=1_000, end_ns=2_500),
            DeviceKernelWindow("fa3:0:1", stream=3, start_ns=3_000, end_ns=4_500),
            DeviceKernelWindow("fa3:2:0", stream=3, start_ns=6_000, end_ns=8_000),
        ]
        kernels = [
            # Warmup kernel before first window must be ignored.
            DeviceKernelSpan("_ZN9SplitFuse7FAInferWarmup", stream=3, start_ns=100, end_ns=250),
            # Prep kernel inside window must be ignored; CPU gap before FAInfer must not enter duration.
            DeviceKernelSpan("aclnnInplaceFillScalar_FillAiCore_Fill", stream=3, start_ns=1_050, end_ns=1_080),
            DeviceKernelSpan("_ZN9SplitFuse7FAInferDecode", stream=3, start_ns=2_100, end_ns=2_112),
            DeviceKernelSpan("_ZN9SplitFuse7FAInferDecode", stream=3, start_ns=4_200, end_ns=4_215),
            # Split-KV repeat with two FAInfer kernels sums only pure kernel durations, excluding inter-kernel gap.
            DeviceKernelSpan("_ZN9SplitFuse7FAInferExtendA", stream=3, start_ns=6_200, end_ns=6_240),
            DeviceKernelSpan("_ZN9SplitFuse7FAInferExtendB", stream=3, start_ns=7_100, end_ns=7_125),
        ]
        self.assertEqual(
            extract_fa3_kernel_durations({0: 2, 2: 1}, windows, kernels),
            {0: [12, 15], 2: [65]},
        )

        # Missing repeat count must fail fast.
        with self.assertRaises(RuntimeError):
            extract_fa3_kernel_durations({0: 2, 2: 2}, windows, kernels)

        # Repeat without any FAInfer kernel must fail fast.
        with self.assertRaises(RuntimeError):
            extract_fa3_kernel_durations(
                {0: 1},
                [DeviceKernelWindow("fa3:0:0", stream=3, start_ns=1_000, end_ns=2_500)],
                [DeviceKernelSpan("aclnnInplaceFillScalar_FillAiCore_Fill", stream=3, start_ns=1_050, end_ns=1_080)],
            )

        # Straddling kernel or overlapping windows must fail fast.
        with self.assertRaises(RuntimeError):
            extract_fa3_kernel_durations(
                {0: 1},
                [DeviceKernelWindow("fa3:0:0", stream=3, start_ns=1_000, end_ns=2_000)],
                [DeviceKernelSpan("_ZN9SplitFuse7FAInferDecode", stream=3, start_ns=1_990, end_ns=2_010)],
            )

    def test_read_fa3_profiler_db_roundtrip(self) -> None:
        with TemporaryDirectory() as scratch:
            database = Path(scratch) / "ascend_pytorch_profiler.db"
            with closing(sqlite3.connect(database)) as connection:
                connection.executescript(
                    """
                    CREATE TABLE STRING_IDS (id INTEGER PRIMARY KEY, value TEXT);
                    CREATE TABLE MSTX_EVENTS (message INTEGER, connectionId INTEGER);
                    CREATE TABLE TASK (
                        globalTaskId INTEGER PRIMARY KEY, streamId INTEGER,
                        startNs INTEGER, endNs INTEGER, connectionId INTEGER
                    );
                    CREATE TABLE COMPUTE_TASK_INFO (globalTaskId INTEGER, name INTEGER);
                    INSERT INTO STRING_IDS VALUES
                        (1, 'fa3:0:0'),
                        (2, 'aclnnInplaceCopy_TensorMoveAiCore_TensorMove'),
                        (3, '_ZN9SplitFuse7FAInferDecode');
                    INSERT INTO MSTX_EVENTS VALUES (1, 4000000002);
                    INSERT INTO TASK VALUES
                        (10, 5, 1000, 1500, 4000000002),
                        (11, 5, 500, 900, 100),
                        (12, 5, 1300, 1313, 101);
                    INSERT INTO COMPUTE_TASK_INFO VALUES (11, 2), (12, 3);
                    """
                )
            windows, kernels = read_fa3_profiler_db(database)
            self.assertEqual(extract_fa3_kernel_durations({0: 1}, windows, kernels), {0: [13]})

    def test_primitive_leaf_keeps_one_native_queue_release(self) -> None:
        step = primitives.swiglu(BF16, 768, 1)
        raw = SemanticCapture(None)
        leaf = raw.call("swiglu", "activation", "swiglu").record
        leaf.update(device_entry=0, device_return=1, primitives=[step])
        scope = {"scopes": raw.scopes, "points": []}

        tasks = [
            StreamCommand(
                SimpleNamespace(stream=1, record=SimpleNamespace(task_type="AI_CORE", name="swiglu"), service=None),
                begin,
                end,
            )
            for begin, end in ((10, 14), (16, 22))
        ]
        points = {i: SimpleNamespace(stream=1, task=SimpleNamespace(end=end)) for i, end in enumerate((4, 24))}
        trace = SimpleNamespace(
            scopes={},
            device_points=points,
            auxiliary=lambda _: False,
            outside_window=lambda _: False,
            origin=lambda api: api,
        )
        streams = SimpleNamespace(
            task=lambda task: task,
            commands=[],
            native_calls=[],
            payload=tasks,
            posting=lambda task: ("halSqTaskSend", Interval(task.begin + 30, task.end + 30, 7, {})),
        )
        with patch("prologue.integrations.platforms.ascend.analysis.spans.StreamCommands", return_value=streams):
            graph = ObservedSpans(0, scope, trace, evidence=False)

        graph.device_spans()
        thread = graph.resource("thread", 7, "submission")
        host_span = graph.span(0, thread, 30, 60, "host")
        graph.host_index = graph.span_index("thread")
        QueueDependencies(graph).submissions()
        self.assertEqual(
            graph.dependencies,
            [
                {
                    "kind": "submission",
                    "source": {"span": host_span, "order": 40},
                    "target": {"span": graph.device[1], "order": 10},
                }
            ],
        )
        result = {
            "scopes": graph.scopes,
            "resources": [resource.document() for resource in graph.resources],
            "spans": [span.document() for span in graph.spans],
            "dependencies": graph.dependencies,
        }
        trim_device_boundaries(result, graph.device)
        owner = result["spans"][graph.device[1]]
        self.assertEqual((owner["begin"], owner["end"], owner["primitives"]), (10, 22, [step]))
        self.assertEqual([(s["begin"], s["end"]) for s in result["spans"] if s["kind"] == "boundary"], [(22, 22)])

    @skipUnless(find_spec("torch"), "requires the SGLang worker's PyTorch")
    def test_symbolic_rows_resolve_only_observed_geometry(self) -> None:
        from prologue.integrations.frameworks.sglang.observation.call_ports import NativeCallObservation
        from prologue.integrations.frameworks.sglang.observation.model import ModelScopes

        observer = NativeCallObservation(Mock(scope=lambda _: nullcontext()), "null")
        capture = observer.capture
        parameters = {"input_tokens": 6, "model_tokens": 8, "expert_received_tokens": 8}
        with patch.object(observer.tensors, "declared_shape", return_value=None):
            with capture.call("layer", "layer", "layer", parameters=parameters):
                self.assertEqual(observer.symbolic_dim(Mock(shape=(8, 128))), "model_tokens")
                self.assertEqual(observer.symbolic_dim(Mock(shape=(6, 128))), "input_tokens")
                self.assertIsNone(observer.symbolic_dim(Mock(shape=(12, 128))))

            parameters = parameters | {"expert_received_tokens": 32}
            layer = ModelScopes(observer)
            with capture.call("layer", "layer", "layer", parameters=parameters), patch.object(layer, "leaf") as leaf:
                layer.norm(Mock(), Mock(variance_epsilon=1e-6), Mock(shape=(32, 128), ndim=2, dtype=BF16))
                self.assertEqual(
                    leaf.call_args.args[0]["features"]["logical_bytes"],
                    ["add", ["mul", 516, ["mul", 4, "model_tokens"]], 256],
                )

            parameters = parameters | {"expert_input_tokens": 4}
            with capture.call("experts", "experts", "experts", parameters=parameters):
                self.assertEqual(observer.symbolic_dim(Mock(shape=(4, 128))), "expert_input_tokens")
                self.assertIsNone(observer.symbolic_dim(Mock(shape=(32, 128))))
                with capture.call("expert_compute", "expert_compute", "expert_compute"):
                    self.assertEqual(observer.symbolic_dim(Mock(shape=(32, 128))), "expert_received_tokens")
                    self.assertEqual(observer.symbolic_dim(Mock(shape=(4, 128))), "expert_input_tokens")

    @skipUnless(find_spec("torch"), "requires the SGLang worker's PyTorch")
    def test_fia_requires_whole_batch_mha(self) -> None:
        from prologue.integrations.frameworks.sglang.observation.model import ModelScopes

        layer = ModelScopes(Mock())
        native = Mock(
            is_cross_attention=False,
            alibi_slopes=None,
            qk_head_dim=128,
            v_head_dim=128,
            tp_q_head_num=16,
            tp_k_head_num=4,
            tp_v_head_num=4,
            head_dim=128,
        )
        layer.attention = native, Mock(page_size=16, layout=Mock(dtype=BF16))
        original = Mock()
        with patch.object(layer, "phase", return_value="extend"), patch.object(layer, "leaf") as leaf:
            layer.attention_kernel("fia", original, input_layout="BSND")
            layer.attention_kernel("fia", original, input_layout="TND", query_rope=object())
            native.tp_v_head_num = 1
            layer.attention_kernel("fia", original, input_layout="TND")
            leaf.assert_not_called()
            self.assertEqual(original.call_count, 3)

            native.tp_v_head_num = 4
            layer.attention_kernel("fia", original, input_layout="TND")
            self.assertEqual(leaf.call_args.args[0]["primitive"], "paged_attention")

    def test_light_modes_never_install_structural_observation(self) -> None:
        timing = SimpleNamespace(install=lambda _: None)
        for mode in (primitives.ObservationMode.LATENCY_ONLY, primitives.ObservationMode.PERFORMANCE_TIMING):
            with (
                self.subTest(mode=mode),
                patch.object(plugin.ctypes, "CDLL", return_value=object()),
                patch.object(plugin, "_install_structural") as structural,
                patch.object(plugin, "AscendSpecializations"),
                patch.dict(
                    sys.modules,
                    {
                        "prologue.integrations.frameworks.sglang.observation.timing": SimpleNamespace(
                            NativeTiming=lambda *a, **kw: timing
                        )
                    },
                ),
            ):
                plugin.install({"observation_mode": mode, "local_shards": False})
                structural.assert_not_called()

    @skipUnless(find_spec("torch"), "requires the SGLang worker's PyTorch")
    def test_expert_routes_install_with_real_light_timing(self) -> None:
        from prologue.integrations.frameworks.sglang.observation.model import ModelScopes
        from prologue.integrations.frameworks.sglang.observation.observers import SGLangObservation
        from prologue.integrations.frameworks.sglang.observation.timing import BatchTiming

        description = {
            "local_shards": False,
            "output": ".",
            "instance_directory": ".",
            "rank_offset": 0,
            "pp_size": 1,
            "native_participants": [0],
            "request_groups": {"source": [["native"]]},
            "source_requests": ["native"],
            "content": {"requests": [{"id": "request", "prompt_tokens": 4, "output_tokens": 2}], "prefixes": []},
            "serving_input": {"configuration": {"ep": {"id": "test", "size": 1}}, "ep_routes": {"test": {}}},
        }

        for mode in (primitives.ObservationMode.LATENCY_ONLY, primitives.ObservationMode.PERFORMANCE_TIMING):
            with (
                self.subTest(mode=mode),
                patch.object(plugin.ctypes, "CDLL", return_value=object()),
                patch.object(plugin, "AscendSpecializations"),
                patch.object(SGLangObservation, "__init__") as structural,
                patch.object(ModelScopes, "install_leaves") as leaves,
                patch.object(HookTable, "around") as around,
                patch.object(HookTable, "install", autospec=True) as hook_group,
            ):
                plugin.install(description | {"observation_mode": mode})
                structural.assert_not_called()
                leaves.assert_not_called()
                self.assertIn(SYMBOLS.model_runner_load_model, [call.args[0] for call in around.call_args_list])

                if mode == primitives.ObservationMode.LATENCY_ONLY:
                    hook_group.assert_not_called()
                else:
                    hooks = {spec.target: spec.callback for spec in hook_group.call_args.args[0].specs}
                    self.assertEqual(
                        set(hooks),
                        {
                            SYMBOLS.scheduler_get_next_batch_to_run,
                            SYMBOLS.scheduler_run_batch,
                            SYMBOLS.scheduler_process_batch_result,
                        },
                    )
                    self.assertIsInstance(hooks[SYMBOLS.scheduler_get_next_batch_to_run].__self__, BatchTiming)

    def test_multicard_primitive_cut_uses_physical_peers(self) -> None:
        query = {
            "primitive": "hccl_allgather",
            "partition": {"hardware": "Ascend910B3", "topology_link": "same_numa", "group_size": 2, "dtype": BF16},
            "geometry": {"payload_bytes": 4096},
        }
        deployment = {"acquisition_mode": "full", "physical_devices": [2, 3]}
        options = QualificationOptions(binary=None, modeling_image="", timeout=1)
        rule = LocalPrimitive(AcquisitionContext(options))
        key = rule.session_key(query, deployment)
        self.assertEqual(key, ((2, 3), "Ascend910B3"))
        cut = rule.cut([query], key, deployment, options)
        self.assertEqual(cut.cards, [2, 3])
        self.assertEqual(cut.job["physical_workers"], 2)

    def test_host_scheduler_cut_projects_facts_before_selecting(self) -> None:
        options = QualificationOptions(binary=None, modeling_image="", timeout=1)
        rule = LocalSchedulerBatch(AcquisitionContext(options))
        facts = {"spans": [{"kind": "host"}]}
        query = {"action": "select"}

        def model(operation: str, output: Path, *inputs: Path) -> None:
            self.assertTrue(all(path.exists() for path in inputs))
            write_json(output, facts if operation != "query-template" else {"status": "covered", "observation": {}})

        with TemporaryDirectory() as scratch:
            directory = Path(scratch)
            recording = Mock(
                spec=PublishedCapture,
                directory=directory,
                source=directory,
                inputs={"job": {}},
                manifest={"facts": "facts.json"},
            )
            write_json(directory / "facts.json", facts)
            modeling = Mock(spec=ModelingProcess)
            modeling.run_model.side_effect = model
            worker = WorkerCapture(recording, 0)
            answers = rule.select([query], worker, "host.json", modeling)
            self.assertEqual(answers, [{"status": "qualified", "asset": "host.json"}])
            self.assertEqual(
                [call.args[0] for call in modeling.run_model.call_args_list], ["project", "templates", "query-template"]
            )

    def test_local_shards_requires_physical_peers_for_communication(self) -> None:
        query = {
            "primitive": "hccl_allgather",
            "partition": {"hardware": "Ascend910B3", "topology_link": "same_numa", "group_size": 2, "dtype": BF16},
            "geometry": {"payload_bytes": 4096},
        }
        deployment = {"acquisition_mode": "single_device", "physical_devices": [0]}
        with self.assertRaises(EvidenceGap) as caught:
            LocalPrimitive.session_key(query, deployment)
        self.assertEqual(caught.exception.report["status"], "missing_physical_peers")
        self.assertEqual(LocalPrimitive.session_key(attention_query([64], [1], "decode"), deployment)[0], (0,))

        for mode in ("latency-only", "performance-timing"):
            result = subprocess.run(
                [
                    sys.executable,
                    "-m",
                    "prologue.integrations.frameworks.sglang.observation.entry",
                    "capture",
                    "--input",
                    "unused.json",
                    "--output",
                    "unused",
                    "--local-shards",
                    f"--{mode}",
                ],
                check=False,
                capture_output=True,
                text=True,
            )
            self.assertEqual(result.returncode, 2, result.stderr)
            self.assertIn("--local-shards requires structure or host timing", result.stderr)

    def test_offline_imports_and_removed_entrypoints(self) -> None:
        for family in ("observation/probes", "acquisition/recipes"):
            self.assertFalse((SGLANG / family).exists())
        modules = [
            f"prologue.integrations.frameworks.sglang.acquisition.{path.stem}"
            for path in (SGLANG / "acquisition").glob("*.py")
        ]
        subprocess.run(
            [
                sys.executable,
                "-c",
                """
import importlib
import sys
for name in sys.argv[1:]:
    importlib.import_module(name)
assert not {"torch", "torch_npu"} & sys.modules.keys()
""",
                *modules,
            ],
            check=True,
        )
        obsolete = r"AttentionCatalog|ScopedTasks|--attention-sites|--batch-timing|sampling-cuts"
        for path in SGLANG.rglob("*.py"):
            self.assertNotRegex(path.read_text(encoding="utf-8"), obsolete)

    @skipUnless(find_spec("torch"), "requires the SGLang worker's PyTorch")
    def test_host_timing_retains_native_release_output_dimensions(self) -> None:
        import inspect

        import torch
        from prologue.integrations.frameworks.sglang.observation.timing import NativeHostSamples
        from prologue.integrations.frameworks.sglang.shared.calls import CallFrame
        from prologue.integrations.frameworks.sglang.shared.resources import ResourceCalls
        from prologue.integrations.platforms.ascend.runtime.profiling import AscendHostProfile

        samples = NativeHostSamples(
            {}, {"mode": "null", "rank_offset": 0, "ep_size": 1, "pp_size": 1}, AscendHostProfile
        )
        samples.enabled = True
        owner = SimpleNamespace(page_size=16, is_not_in_free_group=True, need_sort=False, free_pages=torch.empty(2))

        def release(indices: torch.Tensor) -> None:
            owner.free_pages = torch.empty(7)

        parent = CallFrame("result", release, {}, {})
        token = samples.current.set(parent)
        try:
            ResourceCalls(samples).release(owner, release, inspect.signature(release), True, torch.empty(79))
            samples.suspend(parent, "call.return")
        finally:
            samples.current.reset(token)

        recorded = [scope for scope in samples.scopes if scope.get("parameters", {}).get("release_tokens") == 79]
        self.assertEqual({scope["role"] for scope in recorded}, {"invocation", "segment"})
        self.assertTrue(all(scope["parameters"]["released_pages"] == 5 for scope in recorded))

    @skipUnless(find_spec("torch"), "requires the SGLang worker's PyTorch")
    def test_host_timing_records_leaf_and_embedding_local_scopes(self) -> None:
        import gc

        import torch
        from prologue.common.timing import GcIsolation
        from prologue.integrations.frameworks.sglang.observation.model import ModelScopes
        from prologue.integrations.frameworks.sglang.observation.timing import BatchTiming, NativeHostSamples
        from prologue.integrations.platforms.ascend.runtime.profiling import AscendHostProfile

        samples = NativeHostSamples(
            {},
            {"mode": "null", "rank_offset": 0, "ep_size": 1, "pp_size": 1},
            AscendHostProfile,
        )
        samples.enabled = True
        samples.groups = SimpleNamespace(name=lambda _group: "tp")

        # Pass B hooks only paged_attention kernels; the 6 pure-async NPU primitive leaves are device-only.
        with patch.object(HookTable, "install", autospec=True) as hook_group:
            samples.install_leaves()
            targets = {spec.target for spec in hook_group.call_args.args[0].specs}
            self.assertEqual(targets, set(dict(ModelScopes.attention_kernels)))
            self.assertNotIn(f"{SYMBOLS.unquantized_linear_method}.apply", targets)
            self.assertNotIn(f"{SYMBOLS.rms_norm}.forward_npu", targets)
            self.assertNotIn(f"{SYMBOLS.silu_and_mul}.forward_npu", targets)
            self.assertNotIn(f"{SYMBOLS.rotary_embedding}.forward_npu", targets)
            self.assertNotIn(f"{SYMBOLS.mha_pool}.set_kv_buffer", targets)

        class VocabParallelEmbedding:
            tp_size = 2
            weight = torch.zeros((8, 4), dtype=torch.bfloat16)

            def forward(self, x: torch.Tensor) -> torch.Tensor:
                samples.observe_all_reduce(self.all_reduce, object(), x, 10)
                return x

            def all_reduce(self, _group: object, tensor: torch.Tensor) -> torch.Tensor:
                return tensor

        emb = VocabParallelEmbedding()
        original_forward = emb.forward
        samples.attach("model.embed_tokens", "embedding", emb)
        emb.forward(torch.zeros((4, 8), dtype=torch.bfloat16))

        materialized = samples.scopes
        recorded = [(s["parent"], s["role"], s["site"], s["implementation"]) for s in materialized[1:]]
        self.assertEqual(
            recorded,
            [
                (0, "embedding", "model.embed_tokens", f"{type(emb).__module__}.{type(emb).__qualname__}"),
                (1, "embedding.local", original_forward.__qualname__, type(emb).__qualname__),
                (
                    1,
                    "communication",
                    emb.all_reduce.__qualname__,
                    f"{emb.all_reduce.__module__}.{emb.all_reduce.__qualname__}",
                ),
            ],
        )
        self.assertEqual(materialized[3]["parameters"], {"extent_0": 4, "extent_1": 8})
        self.assertLessEqual(materialized[2]["raw_interval"][1], materialized[3]["raw_interval"][0])
        self.assertTrue(all(isinstance(item, tuple) and len(item) == 3 for item in samples.auxiliary_intervals))

        # BatchTiming records compact tuples on the hot path and materializes standard dicts in document().
        window = SimpleNamespace(phase="source", drained=False)
        batch_timing = BatchTiming(window, {"r0": "req-0"})
        mode = SimpleNamespace(
            is_mixed=lambda: False, is_extend=lambda: False, is_prebuilt=lambda: False, is_decode=lambda: True
        )
        batch = SimpleNamespace(
            reqs=[SimpleNamespace(rid="r0", req_pool_idx=1)],
            seq_lens_cpu=torch.tensor([17]),
            forward_mode=mode,
            decoding_reqs=(),
        )
        batch_timing.invoke("run_batch", lambda _s, _b: "ok", object(), batch)
        doc = batch_timing.document()
        self.assertEqual(doc["clock"], "monotonic_raw_ns")
        self.assertEqual(len(doc["calls"]), 1)
        self.assertEqual(
            doc["calls"][0]["work"],
            {"phase": "decode", "members": [{"id": "req-0", "new_tokens": 1, "context_tokens": 16, "phase": "decode"}]},
        )

        # GcIsolation disables cyclic GC inside a live window and restores prior state even across exceptions.
        was_enabled = gc.isenabled()
        try:
            gc.enable()
            with self.assertRaises(RuntimeError), GcIsolation():
                self.assertFalse(gc.isenabled())
                raise RuntimeError("boom")
            self.assertTrue(gc.isenabled())
            gc.disable()
            with GcIsolation():
                self.assertFalse(gc.isenabled())
            self.assertFalse(gc.isenabled())
        finally:
            if was_enabled:
                gc.enable()
            else:
                gc.disable()

    @skipUnless(find_spec("torch"), "requires the SGLang worker's PyTorch")
    def test_host_timing_sync_parent_context_and_single_source_contracts(self) -> None:
        import inspect
        import threading

        import torch
        from prologue.integrations.frameworks.sglang.observation.communications import DeviceCollectiveCuts
        from prologue.integrations.frameworks.sglang.observation.model import ModelScopes
        from prologue.integrations.frameworks.sglang.observation.timing import BatchTiming, NativeHostSamples
        from prologue.integrations.platforms.ascend.runtime.profiling import AscendHostProfile

        # pp_size > 1 routes all parent reads/writes through ContextVar and always records real OS thread IDs.
        with patch("prologue.integrations.frameworks.sglang.observation.timing.CpuProtocol"):
            samples = NativeHostSamples(
                {},
                {"mode": "null", "rank_offset": 0, "ep_size": 1, "pp_size": 2, "native_participants": [0, 1]},
                AscendHostProfile,
            )
        samples.enabled = True
        samples._thread_id = 0
        main_tid = threading.get_native_id()
        peer_observed: dict[str, object] = {}

        class Layer:
            is_cross_attention = False
            qk_head_dim = 128
            v_head_dim = 128
            tp_k_head_num = 4
            tp_v_head_num = 4

            def forward(self, fn: object) -> object:
                return fn()

        layer = Layer()
        samples.attach("model.layers.0.self_attn", "attention", layer)

        def peer_probe() -> None:
            peer_observed["parent"] = samples.parent.get()
            peer_observed["at_root"] = samples.collective_at_root
            peer_observed["tid"] = threading.get_native_id()
            samples.record_auxiliary(100)
            with samples.scope("peer_scope", "peer", "peer.impl"):
                peer_observed["nested_parent"] = samples.parent.get()

        def inside_attention() -> None:
            self.assertEqual(samples.parent.get(), 1)
            self.assertFalse(samples.collective_at_root)
            worker = threading.Thread(target=peer_probe)
            worker.start()
            worker.join()
            self.assertEqual(samples.parent.get(), 1)

        layer.forward(inside_attention)
        self.assertEqual(samples.parent.get(), 0)
        self.assertTrue(samples.collective_at_root)
        self.assertEqual(peer_observed["parent"], 0)
        self.assertTrue(peer_observed["at_root"])
        self.assertEqual(peer_observed["nested_parent"], 2)
        self.assertNotEqual(peer_observed["tid"], main_tid)
        self.assertEqual(samples.scopes[1]["thread"], main_tid)
        self.assertEqual(samples.scopes[2]["parent"], 0)
        self.assertEqual(samples.scopes[2]["thread"], peer_observed["tid"])
        self.assertTrue(
            any(tid == peer_observed["tid"] and begin == 100 for tid, begin, _ in samples.auxiliary_intervals)
        )

        # Single-source attention_layer_supported / attention_call_supported drives Pass B hooks with layer caching.
        samples.reset()
        samples.batch_phase = "decode"
        kernel_hook = samples._attention_kernel_hook("fia")

        def fake_fia(*_args: object, **_kwargs: object) -> str:
            return "ran"

        with patch.object(
            ModelScopes, "attention_layer_supported", wraps=ModelScopes.attention_layer_supported
        ) as layer_check:

            def run_kernels() -> None:
                self.assertEqual(kernel_hook(fake_fia, input_layout="TND"), "ran")
                self.assertEqual(kernel_hook(fake_fia, input_layout="TND"), "ran")
                self.assertEqual(kernel_hook(fake_fia, input_layout="BNSD"), "ran")
                self.assertEqual(kernel_hook(fake_fia, input_layout="TND", query_rope=object()), "ran")

            layer.forward(run_kernels)
            self.assertEqual(layer_check.call_count, 1)

        kernel_roles = [scope["role"] for scope in samples.scopes[1:]]
        self.assertEqual(kernel_roles, ["attention", "paged_attention", "paged_attention"])

        # DeviceCollectiveCuts routes single-tensor all_reduce via an explicit callback (no private _site_info).
        observed_calls: list[tuple[object, object, int]] = []
        fake_scopes = SimpleNamespace(enabled=True, collective_at_root=False)

        def record_all_reduce(orig: object, grp: object, tensor_arg: torch.Tensor, entered: int) -> torch.Tensor:
            observed_calls.append((orig, grp, entered))
            return orig(grp, tensor_arg)

        cuts = DeviceCollectiveCuts(
            fake_scopes,
            lambda _entered: None,
            observe_all_reduce=record_all_reduce,
            single_thread=True,
        )
        cuts.device_type = "cpu"
        cuts.proxy_type = ()

        def fake_all_reduce(group: object, input_: torch.Tensor) -> torch.Tensor:
            return input_

        group = SimpleNamespace(world_size=2)
        tensor = torch.zeros((2, 4))
        result = cuts.invoke_all_reduce(inspect.signature(fake_all_reduce), fake_all_reduce, group, tensor)
        self.assertIs(result, tensor)
        self.assertEqual(len(observed_calls), 1)
        self.assertFalse(cuts._enclosing)

        # BatchTiming delegates member extraction to BatchTensors.members() (mixed prefill + decode single source).
        window = SimpleNamespace(phase="source", drained=False)
        batch_timing = BatchTiming(window, {"r0": "req-0", "r1": "req-1"})
        mixed_mode = SimpleNamespace(
            is_mixed=lambda: True, is_extend=lambda: True, is_prebuilt=lambda: False, is_decode=lambda: False
        )
        req0 = SimpleNamespace(rid="r0", req_pool_idx=0)
        req1 = SimpleNamespace(rid="r1", req_pool_idx=1)
        mixed_batch = SimpleNamespace(
            reqs=[req0, req1],
            seq_lens_cpu=torch.tensor([64, 21]),
            extend_lens=[64, 1],
            forward_mode=mixed_mode,
            decoding_reqs=[req1],
        )
        batch_timing.invoke("run_batch", lambda _s, _b: "ok", object(), mixed_batch)
        self.assertEqual(
            batch_timing.document()["calls"][0]["work"],
            {
                "phase": "mixed",
                "members": [
                    {"id": "req-0", "new_tokens": 64, "context_tokens": 0, "phase": "prefill"},
                    {"id": "req-1", "new_tokens": 1, "context_tokens": 20, "phase": "decode"},
                ],
            },
        )

    def test_ascend_thread_activity_excludes_clock_thread_by_native_id(self) -> None:
        import threading

        from prologue.integrations.platforms.ascend.runtime.profiling import AscendThreadActivity

        self.assertEqual(AscendThreadActivity.observer_threads, frozenset({"NPUProfiler"}))
        ready = threading.Event()
        stop = threading.Event()

        def run() -> None:
            ready.set()
            stop.wait(5.0)

        thread = threading.Thread(target=run, name="prologue-clock", daemon=True)
        thread.start()
        try:
            self.assertTrue(ready.wait(5.0))
            clock_tid = thread.native_id
            self.assertIsNotNone(clock_tid)
            self.assertIn(clock_tid, AscendThreadActivity._observed_threads())
            self.assertNotIn(clock_tid, AscendThreadActivity._observed_threads(exclude={clock_tid}))
        finally:
            stop.set()
            thread.join(timeout=5.0)

    def test_device_only_leaf_decouples_host_billing_and_pairs_with_pass_b(self) -> None:
        from prologue.integrations.frameworks.sglang.acquisition.host_calls import NativeHostCalls
        from prologue.integrations.platforms.ascend.analysis.observation import ObservedPorts

        events: list[str] = []

        class StubRuntime:
            def __init__(self) -> None:
                self.points: list[dict[str, object]] = []

            def point(self, scope: int, side: str, _stream: object = None) -> int:
                idx = len(self.points)
                self.points.append({"scope": scope, "side": side})
                events.append(f"point:{scope}:{side}")
                return idx

            def scope(self, name: str) -> object:
                events.append(f"scope:{name}")
                return nullcontext()

        runtime = StubRuntime()
        capture = SemanticCapture(runtime)
        step = primitives.dense_gemm(BF16, "dense_nd", 16, 16, "model_tokens")
        with capture.call("layer", "model.layers.0", "DecoderLayer", parameters={"model_tokens": 4}, device=True):
            parent_before = capture.current.get()
            with capture.call("dense_gemm", "Linear.apply", "Linear.apply", device=True, device_only=True) as leaf:
                leaf.record["primitives"] = [step]
                # Device-only leaf must not steal capture.current or emit a host prologue.scope marker.
                self.assertEqual(capture.current.get(), parent_before)

        self.assertEqual(capture.scopes[2]["device_only"], True)
        self.assertEqual(capture.scopes[2]["parent"], 1)
        self.assertEqual(
            events,
            ["point:1:entry", "scope:prologue.scope/1", "point:2:entry", "point:2:return", "point:1:return"],
        )

        # Pass A (with device_only leaf) pairs cleanly against Pass B (without the leaf).
        pass_b_scopes = [
            {"id": 0, "parent": None, "role": "window", "site": "", "implementation": "", "work": {}, "bindings": {}},
            {
                "id": 1,
                "parent": 0,
                "role": "layer",
                "site": "model.layers.0",
                "implementation": "DecoderLayer",
                "work": {},
                "bindings": {},
            },
        ]
        pairs, unmatched = NativeHostCalls(capture.scopes).exact_pairs(NativeHostCalls(pass_b_scopes))
        self.assertEqual((pairs, unmatched), ({1: 1}, 0))

        # ObservedSpans + ObservedPorts omits call.enter/call.return for device_only leaf while keeping device spans.
        tasks = [
            StreamCommand(
                SimpleNamespace(stream=1, record=SimpleNamespace(task_type="AI_CORE", name="gemm"), service=None),
                10,
                16,
            )
        ]
        points = {
            0: SimpleNamespace(stream=1, task=SimpleNamespace(end=2)),
            1: SimpleNamespace(stream=1, task=SimpleNamespace(end=8)),
            2: SimpleNamespace(stream=1, task=SimpleNamespace(end=18)),
            3: SimpleNamespace(stream=1, task=SimpleNamespace(end=20)),
        }
        trace = SimpleNamespace(
            scopes={1: Interval(100, 200, 7, SimpleNamespace(name="prologue.scope/1"))},
            dequeue={},
            enqueue={},
            runtime=[],
            device_points=points,
            auxiliary=lambda _: False,
            outside_window=lambda _: False,
            origin=lambda api: api,
        )
        streams = SimpleNamespace(
            task=lambda task: task,
            commands=[],
            native_calls=[],
            payload=tasks,
            posting=lambda _task: ("halSqTaskSend", Interval(120, 125, 7, {})),
        )
        raw = {"scopes": capture.scopes, "points": runtime.points, "state_queries": []}
        with patch("prologue.integrations.platforms.ascend.analysis.spans.StreamCommands", return_value=streams):
            graph = ObservedSpans(0, raw, trace, evidence=False)
        graph.host_spans()
        graph.device_spans()
        queues = QueueDependencies(graph)
        ports = ObservedPorts(graph, queues)
        ports.call_ports()
        queues.submissions()

        self.assertIn(1, graph.host)
        self.assertNotIn(2, graph.host)
        self.assertIn(2, graph.device)
        leaf_port_names = {port["name"] for port in graph.scopes[2]["ports"]}
        self.assertEqual(leaf_port_names, {"device.enter", "device.complete"})
        self.assertEqual(
            graph.dependencies,
            [
                {
                    "kind": "submission",
                    "source": {"span": graph.host[1], "order": 120},
                    "target": {"span": graph.device[2], "order": 10},
                }
            ],
        )

    def test_load_profiler_config_resets_sdk_singleton_between_cuts(self) -> None:
        import sys
        import types

        from prologue.integrations.platforms.ascend.runtime.export import load_profiler_config

        class FakeSingleton:
            def __init__(self, cls: type) -> None:
                self._cls = cls
                self._instance: dict[type, object] = {}

            def __call__(self) -> object:
                if self._cls not in self._instance:
                    self._instance[self._cls] = self._cls()
                return self._instance[self._cls]

        @FakeSingleton
        class FakeProfilerConfig:
            def __init__(self) -> None:
                self._is_load = False
                self.loaded_path: str | None = None

            def load_info(self, path: str) -> None:
                if self._is_load:
                    return
                self.loaded_path = path
                self._is_load = True

        config_mod = types.ModuleType("torch_npu.profiler.analysis._profiler_config")
        config_mod.ProfilerConfig = FakeProfilerConfig  # type: ignore[attr-defined]
        stubs = {
            "torch_npu": types.ModuleType("torch_npu"),
            "torch_npu.profiler": types.ModuleType("torch_npu.profiler"),
            "torch_npu.profiler.analysis": types.ModuleType("torch_npu.profiler.analysis"),
            "torch_npu.profiler.analysis._profiler_config": config_mod,
        }
        with patch.dict(sys.modules, stubs):
            first = load_profiler_config(Path("/tmp/cut-0"))
            second = load_profiler_config(Path("/tmp/cut-1"))
            self.assertIsNot(first, second)
            self.assertEqual(first.loaded_path, "/tmp/cut-0")
            self.assertEqual(second.loaded_path, "/tmp/cut-1")


def roundtrip_facts(samples: dict[str, JsonObject]) -> JsonObject:
    environment = {
        "framework": "sglang",
        "device": "npu",
        "torch": "test",
        "torch_npu": "test",
        "implementation": {"model": {}, "framework_revision": "test", "load_format": "dummy", "dtype": BF16},
        "parallel": {"rank": 0, "logical_tp": 1, "logical_pp": 1, "logical_ep": 1},
    }
    root: JsonObject = {
        "role": "window",
        "parent": None,
        "site": "",
        "implementation": "",
        "parameters": {},
        "work": {},
        "ports": [],
        "kv_accesses": [],
        "slot_accesses": [],
    }

    scopes = [root]
    spans = []
    for index, (name, row) in enumerate(samples.items()):
        scope = root | {"role": name, "site": name, "implementation": name, "parent": 0}
        begin, end = index * 10, (index + 1) * 10
        span = {"scope": len(scopes), "kind": "device", "resource": 0, "begin": begin, "end": end}
        if row:
            step = {key: row[key] for key in ("primitive", "partition", "features")}
            step["features"] = {name: int(value) for name, value in row["features"].items()}
            span["primitives"] = [step]
        scopes.append(scope)
        spans.append(span)

    resources = [
        {
            "rank": 0,
            "identity": "stream/0",
            "kind": "stream",
            "role": "execution",
            "serial": True,
            "observed": True,
            "payload": [[span["begin"], span["end"]] for span in spans],
        }
    ]
    stop = 10 * len(spans)
    return {
        "environment": environment,
        "scopes": scopes,
        "resources": resources,
        "spans": spans,
        "dependencies": [],
        "measurements": {
            "window_ns": [0, stop],
            "clock": "test",
            "coordinates": [{"resource": 0, "order": order, "time_ns": order} for order in range(0, stop + 1, 10)],
        },
    }


def bind_communication(facts: JsonObject, name: str, operation: str, feature: str, *, output: bool = False) -> None:
    index, scope = next((i, scope) for i, scope in enumerate(facts["scopes"]) if scope["role"] == name)
    span_id, span = next((i, span) for i, span in enumerate(facts["spans"]) if span["scope"] == index)
    (step,) = span.pop("primitives")
    part = step["partition"]
    peers = part.get("group_size", 2)
    size = step["features"][feature] * (peers if name == "hccl_reducescatter" else 1)
    span["kind"] = "communication" if name == "p2p_transfer" else "collective"

    scope["communication"] = {
        "channel": "test",
        "operation": operation,
        "members": list(range(peers)),
        "required": list(range(peers)),
        "rank": 0,
        "order": 0,
    }
    scope["bindings"] = {"local_implementation": {"backend": "p2p" if name == "p2p_transfer" else "hccl"}}

    count = size // 2
    scope["ports"] = [
        {
            "name": "payload",
            "direction": "output" if output else "input",
            "use": "data",
            "relation": "data",
            "at": {"span": span_id, "order": span["end" if output else "begin"]},
            "tensor": {
                "value": f"value/{index}",
                "storage": f"storage/{index}",
                "version": 0,
                "dtype": part["dtype"],
                "shape": [count],
                "shape_rule": [count],
                "allocation": None,
                "writer": None,
                "buffer": "",
            },
        }
    ]


class MultiTopologyObservationTests(TestCase):
    @skipUnless(find_spec("torch"), "requires the SGLang worker's PyTorch")
    def test_vocab_shard_position_and_module_structure_distinguish_tp4_roles(self) -> None:
        from prologue.integrations.frameworks.sglang.observation.worker_layout import (
            LayerCommunication,
            ModuleStructure,
            vocab_shard_position,
        )

        class FakeShard:
            def __init__(self, start: int, end: int, added: int = 0) -> None:
                self.org_vocab_start_index = start
                self.org_vocab_end_index = end
                self.num_org_elements = end - start
                self.num_added_elements = added

        class FakeEmbedding:
            def __init__(self, start: int, end: int, org_size: int) -> None:
                self.org_vocab_size = org_size
                self.shard_indices = FakeShard(start, end)

        ranks = [
            FakeEmbedding(0, 32, 128),
            FakeEmbedding(32, 64, 128),
            FakeEmbedding(64, 96, 128),
            FakeEmbedding(96, 128, 128),
        ]
        self.assertEqual([vocab_shard_position(m) for m in ranks], ["first", "middle", "middle", "last"])

        with patch.object(LayerCommunication, "read", return_value=None):
            fields = [ModuleStructure._module_fields(m, {}) for m in ranks]
        self.assertEqual(fields[1], fields[2])
        self.assertNotEqual(fields[0], fields[1])
        self.assertNotEqual(fields[1], fields[3])
        self.assertEqual(fields[3]["shard_indices"], ("last", 32, 0))

    @skipUnless(find_spec("torch"), "requires the SGLang worker's PyTorch")
    def test_device_collective_cuts_async_alltoall_allowed_only_in_expert_exchange(self) -> None:
        import inspect

        import torch
        from prologue.integrations.frameworks.sglang.observation.communications import DeviceCollectiveCuts

        class FakeWork:
            def __init__(self) -> None:
                self.waited = 0

            def wait(self) -> bool:
                self.waited += 1
                return True

        events: list[str] = []

        class FakeScopes:
            enabled = True

            def observe_exchange(
                self, original: object, role: str, group: object, root: object, operand: object, run: object
            ) -> object:
                events.append("enter")
                result = run()
                events.append("exit")
                return result

        def all_to_all_single(
            output: object,
            input: object,
            output_split_sizes: list[int] | None = None,
            input_split_sizes: list[int] | None = None,
            group: object = None,
            async_op: bool = False,
        ) -> FakeWork:
            events.append("submit")
            return FakeWork()

        cuts = DeviceCollectiveCuts(FakeScopes(), single_thread=True)
        cuts.device_type = "cpu"
        cuts.proxy_type = tuple
        sig = inspect.signature(all_to_all_single)
        out_t, in_t = torch.zeros((8, 16)), torch.zeros((8, 16))
        group = object()

        with (
            patch("torch.distributed.get_world_size", return_value=2),
            self.assertRaisesRegex(ValueError, "work-completion boundary"),
        ):
            cuts.distributed(sig, all_to_all_single, out_t, in_t, [4, 4], [4, 4], group, True)

        with patch("torch.distributed.get_world_size", return_value=2):
            work = cuts._guard_expert_exchange(
                cuts.distributed, sig, all_to_all_single, out_t, in_t, [4, 4], [4, 4], group, True
            )
        self.assertEqual(work.waited, 1)
        self.assertEqual(events, ["enter", "submit", "exit"])

        from prologue.integrations.frameworks.sglang.observation.communications import (
            CollectiveOperand,
            NativeCommunications,
        )

        dispatch_parent = {
            "communication": {"operation": "dispatch"},
            "parameters": {"expert_input_tokens": 32, "expert_received_tokens": 192},
        }
        combine_parent = {
            "communication": {"operation": "combine"},
            "parameters": {"expert_input_tokens": 32, "expert_received_tokens": 192},
        }
        d_op = CollectiveOperand(
            None,
            torch.zeros((128, 2048)),
            output=torch.zeros((192, 2048)),
            peer_rows={"send": [64, 64], "receive": [128, 64]},
        )
        c_op = CollectiveOperand(
            None,
            torch.zeros((192, 2048)),
            output=torch.zeros((128, 2048)),
            peer_rows={"send": [128, 64], "receive": [64, 64]},
        )
        self.assertEqual(
            NativeCommunications.buffer_shapes(dispatch_parent, "all_to_all_single", d_op, 2),
            ([["mul", 4, "expert_input_tokens"], 2048], ["expert_received_tokens", 2048]),
        )
        self.assertEqual(
            NativeCommunications.buffer_shapes(combine_parent, "all_to_all_single", c_op, 2),
            (["expert_received_tokens", 2048], [["mul", 4, "expert_input_tokens"], 2048]),
        )

    def test_host_calls_pair_stateless_queries_across_queue_drift(self) -> None:
        from prologue.integrations.frameworks.sglang.acquisition.host_calls import NativeHostCalls

        read = {"kind": "state_slots", "field": "metadata", "operation": "available"}
        det_scopes = [
            {"id": 0, "parent": None, "role": "root", "site": "root", "implementation": "root", "work": {}},
            {
                "id": 1,
                "parent": 0,
                "role": "query",
                "site": "ReqToMetadataIdxAllocator.available_size",
                "implementation": "alloc.available_size",
                "work": {"context": {"bootstrap": [{"id": "a"}, {"id": "b"}], "query": "resource", "read": read}},
                "parameters": {},
            },
        ]
        host_scopes = [
            {"id": 0, "parent": None, "role": "root", "site": "root", "implementation": "root", "work": {}},
            {
                "id": 1,
                "parent": 0,
                "role": "query",
                "site": "ReqToMetadataIdxAllocator.available_size",
                "implementation": "alloc.available_size",
                "work": {"context": {"bootstrap": [{"id": "a"}], "query": "resource", "read": read}},
            },
        ]
        source = NativeHostCalls(det_scopes)
        observed = NativeHostCalls(host_scopes)
        exact, _ = source.exact_pairs(observed)
        self.assertEqual(exact, {})

        local = source.local_pairs(observed, exact)
        self.assertEqual(local, {1: 1})

        graph_scope = {"bindings": {"source_scopes": [1]}, "slot_accesses": [], "kv_accesses": []}
        features = {"axes": {}, "phase": ""}
        self.assertEqual(source.local_features(graph_scope, features, observed, local), features)

    def test_composite_communication_parent_demotes_local_stream_spans_to_device(self) -> None:
        from prologue.integrations.platforms.ascend.analysis.spans import ObservedSpans, ResourceSlot, SpanDraft

        builder = ObservedSpans.__new__(ObservedSpans)
        builder.raw = {
            "scopes": [
                {"parent": None},
                {"parent": 0, "communication": {"operation": "dispatch"}},
                {"parent": 1, "communication": {"operation": "all_to_all_single"}},
            ]
        }
        builder.payload = []
        builder.resources = [ResourceSlot("stream", 0, "execution", "stream/0", True)]
        builder.spans = [
            SpanDraft(1, 0, 10, 20, "communication"),
            SpanDraft(1, 0, 30, 40, "communication"),
            SpanDraft(2, 0, 20, 30, "collective"),
        ]
        builder.waited_work = {}
        builder.peer_services = {}
        builder.collectives = {2: (0, 20, 30, None)}
        builder.collective_notifications = {}
        builder.device = {1: 0, 2: 2}
        builder.collective_spans()

        self.assertEqual([span.kind for span in builder.spans], ["device", "device", "collective"])


@skipUnless(os.environ.get("PROLOGUE_BINARY"), "requires the Prologue Release binary")
class EngineRoundtripTests(TestCase):
    def test_fa3_projection_preserves_attention_across_a_metadata_fence(self) -> None:
        step = primitives.paged_attention(BF16, "decode", "fa3", 16, 16, 4, 128)
        raw = SemanticCapture(None)
        leaf = raw.call("paged_attention", "flash_attn_with_kvcache", "fa3").record
        leaf.update(device_entry=0, device_return=1, primitives=[step])

        def native(api: str, begin: int, end: int, *, direction: int = -1) -> Interval[NativeCall]:
            return Interval(
                begin,
                end,
                7,
                NativeCall(
                    api,
                    0,
                    7,
                    begin,
                    end,
                    begin,
                    end,
                    stream=1,
                    stream_status=0,
                    direction=direction,
                ),
            )

        sync = native("aclrtSynchronizeStream", 48, 49)
        copy = native("aclrtMemcpy", 50, 51, direction=2)
        copied = NativeStreamCall(Interval(50, 51, 7, SdkApi(1, "aclrtMemcpy")), 1, 1, copy, copy)
        tasks = [
            StreamCommand(
                SimpleNamespace(stream=1, service=None, record=SimpleNamespace(task_type=kind, name=name)), begin, end
            )
            for kind, name, begin, end in (
                ("AI_VECTOR_CORE", "aclnnInplaceFillScalar_FillAiCore_Fill", 10, 14),
                ("MIX_AIC", "_ZN9SplitFuse7FAInfer", 16, 22),
            )
        ]

        trace = SimpleNamespace(
            scopes={},
            stream_waits=set(),
            apis={},
            closed_scopes=set(),
            excluded_ranges=ThreadIntervals(()),
            device_points={
                index: SimpleNamespace(stream=1, task=SimpleNamespace(end=end)) for index, end in enumerate((4, 24))
            },
            auxiliary=lambda _: False,
            outside_window=lambda _: False,
            origin=lambda api: api,
            owner=lambda _: 1,
            synchronizations=[(sync, None)],
            native_api=lambda _: Interval(48, 49, 7, SdkApi(2, "aclrtSynchronizeStream")),
        )
        trace.active_owner = lambda interval: AscendTrace.active_owner(trace, interval)

        streams = SimpleNamespace(
            task=lambda task: task,
            commands=[],
            native_calls=[copied],
            payload=tasks,
            posting=lambda task: ("halSqTaskSend", Interval(task.begin + 30 if task is tasks[0] else 54, 55, 7, {})),
            submission_frontiers=lambda _: None,
            submitted=lambda *_: tasks[:1],
        )
        with patch("prologue.integrations.platforms.ascend.analysis.spans.StreamCommands", return_value=streams):
            graph = ObservedSpans(0, {"scopes": raw.scopes, "points": []}, trace, evidence=False)

        graph.device_spans()
        thread = graph.resource("thread", 7, "submission")
        graph.span(1, thread, 30, 60, "host")
        graph.host_index = graph.span_index("thread")
        queues = QueueDependencies(graph)
        queues.synchronization({})
        queues.submissions()
        facts = {
            "environment": roundtrip_facts({})["environment"],
            "scopes": graph.scopes,
            "resources": [resource.document() for resource in graph.resources],
            "spans": [span.document() for span in graph.spans],
            "dependencies": graph.dependencies,
        }
        trim_device_boundaries(facts, graph.device)
        (attention,) = [span for span in facts["spans"] if span.get("primitives")]
        self.assertEqual((attention["begin"], attention["end"]), (16, 22))
        self.assertEqual(facts["spans"][graph.device[1]]["end"], 24)

        with TemporaryDirectory() as scratch:
            directory = Path(scratch)
            write_json(directory / "facts.json", facts)
            self.engine(directory, "project", "facts.json", "graph.json")
            work = read_json(directory / "graph.json")["work"]
            (projected,) = [p for piece in work for p in piece.get("primitives", ())]
            self.assertEqual(projected["primitive"], step["primitive"])
            self.assertEqual(projected["partition"], step["partition"])

    def test_projection_assigns_complete_payload_once(self) -> None:
        step = primitives.swiglu(BF16, 768, 1)
        facts = roundtrip_facts({"empty_tail": step, "split_payload": step})
        facts["resources"][0]["payload"] = [[0, 5], [11, 14], [16, 19]]
        facts["spans"].extend(
            {"scope": scope, "resource": 0, "kind": "boundary", "begin": order, "end": order}
            for scope, order in ((1, 5), (2, 15))
        )
        with TemporaryDirectory() as scratch:
            directory = Path(scratch)
            write_json(directory / "facts.json", facts)
            self.engine(directory, "project", "facts.json", "graph.json")
            graph = read_json(directory / "graph.json")
            self.assertEqual([piece["scope"] for piece in graph["work"] if piece.get("primitives")], [1])

    def test_symbolic_templates_route_runtime_geometry_and_ep_rows(self) -> None:
        labels = ("rmsnorm", "attention_uniform", "attention_skew", "moe_uniform", "moe_skew", "ep_alltoall")
        facts = roundtrip_facts({label: {} for label in labels})
        norm = primitives.rmsnorm(BF16, 128, 1e-6, "model_tokens", residual=False)
        attention = primitives.paged_attention(BF16, "decode", "fa3", 16, 16, 4, 128)
        moe = primitives.moe_grouped_gemm("FRACTAL_NZ", "[2048, 1536]/[768, 2048]")
        facts["scopes"][1].update(parameters={"model_tokens": 2})
        facts["spans"][0]["primitives"] = [norm]

        for i, contexts in enumerate(((64, 64), (64, 256)), start=2):
            facts["scopes"][i].update(
                role="paged_attention",
                site="attention",
                implementation="fa3",
                work={
                    "phase": "decode",
                    "members": [
                        {"id": str(j), "new_tokens": 1, "context_tokens": context} for j, context in enumerate(contexts)
                    ],
                },
            )
            facts["spans"][i - 1]["primitives"] = [attention]

        for i, maximum in enumerate((4, 6), start=4):
            facts["scopes"][i].update(
                role="experts",
                site="experts",
                implementation="grouped_gemm",
                parameters={
                    "expert_active_count": 2,
                    "expert_received_tokens": 8,
                    "expert_max_load": maximum,
                },
            )
            facts["spans"][i - 1]["primitives"] = [moe]

        facts["spans"][-1]["primitives"] = [
            {
                "primitive": "ep_alltoall",
                "partition": {"dtype": BF16, "group_size": 2},
                "features": {"payload_bytes": 16},
            }
        ]
        bind_communication(facts, "ep_alltoall", "all_to_all_single", "payload_bytes")
        facts["scopes"][-1]["communication"]["peer_rows"] = {"send": [4, 3], "receive": [4, 5]}
        facts["scopes"][-1]["bindings"]["local_implementation"]["backend"] = "hccl_a2a"
        context = {
            "topology_links": [{"members": [0, 1], "topology_link": "same_numa"}],
            "attributes": {"hardware": "Ascend910B3", "config_id": "attention-16-4"},
        }

        with TemporaryDirectory() as scratch:
            path = Path(scratch)
            write_json(path / "facts.json", facts)
            write_json(path / "context.json", context)
            self.engine(path, "project", "facts.json", "graph.json", "--evidence")
            self.engine(path, "templates", "graph.json", "templates.json")
            self.engine(path, "work-identities", "graph.json", "ids.json", "--topology-context", "context.json")
            ids = read_json(path / "ids.json")
            steps = [
                (definition, ids["features"][coordinate]["steps"][0])
                for _, _, definition, _, coordinate in ids["intervals"]
            ]
            self.assertEqual(steps[0][1]["features"]["logical_bytes"], 1288)
            for first in (1, 3):
                pair = steps[first : first + 2]
                self.assertEqual(pair[0][0], pair[1][0])
                self.assertEqual([step["partition"]["distribution_regime"] for _, step in pair], ["uniform", "skew"])
            self.assertEqual(steps[-1][1]["primitive"], "ep_alltoall")
            self.assertEqual(
                steps[-1][1]["features"],
                {
                    "remote_total_rows": 8,
                    "peak_remote_send_rows": 3,
                    "peak_remote_recv_rows": 5,
                    "local_rows": 4,
                },
            )

    @skipUnless(
        (PHYSICS / "phase2/primitive-samples.json").is_file()
        and (PHYSICS / "phase2/ascend910b3-shared-costs.json").is_file(),
        "requires physics-probing Phase 2 sample and cost artifacts",
    )
    def test_physical_steps_survive_projection_templates_and_costing(self) -> None:
        samples = {}
        for row in read_json(PHYSICS / "phase2/primitive-samples.json")["records"]:
            if row["split"] == "train":
                samples.setdefault(row["primitive"], row)
        catalog = load_catalog_document()
        self.assertEqual(samples.keys(), catalog["primitives"].keys() - {"host_interval", "config_residual"})

        facts = roundtrip_facts(samples | {"unclassified_device": {}, "unclassified_host": {}})
        bind_communication(facts, "hccl_allgather", "all_gather_into_tensor", "input_shard_bytes")
        bind_communication(facts, "hccl_reducescatter", "reduce_scatter_tensor", "output_shard_bytes")
        bind_communication(facts, "p2p_transfer", "transfer", "payload_bytes", output=True)
        facts["resources"].append(
            {
                "rank": 0,
                "identity": "thread/0",
                "kind": "thread",
                "role": "control",
                "serial": True,
                "observed": True,
                "payload": [],
            }
        )

        host = facts["spans"][-1]
        host.update(kind="host", resource=1)
        facts["measurements"]["coordinates"].extend(
            {"resource": 1, "order": host[key], "time_ns": host[key]} for key in ("begin", "end")
        )
        declared = {row["primitive"] for span in facts["spans"] for row in span.get("primitives", [])}
        context = {
            "topology_links": [{"members": [0, 1], "topology_link": "same_numa"}],
            "attributes": {"hardware": "Ascend910B3"},
        }

        with TemporaryDirectory() as scratch:
            path = Path(scratch)
            write_json(path / "facts.json", facts)
            write_json(path / "context.json", context)
            self.engine(path, "project", "facts.json", "graph.json", "--evidence")
            graph = read_json(path / "graph.json")
            retained = {row["primitive"] for work in graph["work"] for row in work.get("primitives", [])}
            self.assertEqual(retained, declared)
            self.engine(path, "templates", "graph.json", "templates.json")
            self.engine(path, "work-identities", "graph.json", "ids.json", "--topology-context", "context.json")
            identities = read_json(path / "ids.json")
            features = identities["features"]
            routed = {row["primitive"] for point in features for row in point.get("steps", [])}
            self.assertEqual(routed, samples.keys())
            points = [
                [definition, interval, features[coordinate]]
                for _, _, definition, interval, coordinate in identities["intervals"]
            ]
            write_json(path / "points.json", [{**identities, "points": points}])
            costs = PHYSICS / "phase2/ascend910b3-shared-costs.json"
            self.engine(path, "cost-points", "points.json", str(costs), "estimates.json", "--bindings")
            (estimates,) = read_json(path / "estimates.json")["groups"]
            for estimate in estimates[: len(samples)]:
                self.assertEqual(estimate["status"], "covered", estimate)
                self.assertGreater(estimate["service_ns"], 0)
            self.assertEqual(
                {e["failure"]["primitive"] for e in estimates[len(samples) :]}, {"config_residual", "host_interval"}
            )

    def test_device_only_leaf_roundtrips_through_engine_projection_and_templates(self) -> None:
        step = primitives.dense_gemm(BF16, "dense_nd", 16, 16, "model_tokens")
        facts = roundtrip_facts({})
        facts["resources"] = [
            {
                "rank": 0,
                "identity": "thread/1",
                "kind": "thread",
                "role": "control",
                "serial": True,
                "observed": True,
                "payload": [],
            },
            {
                "rank": 0,
                "identity": "thread/2",
                "kind": "thread",
                "role": "submission",
                "serial": True,
                "observed": True,
                "payload": [],
            },
            {
                "rank": 0,
                "identity": "stream/0",
                "kind": "stream",
                "role": "execution",
                "serial": True,
                "observed": True,
                "payload": [[10, 20]],
            },
        ]
        layer_scope = facts["scopes"][0] | {
            "role": "layer",
            "site": "model.layers.0",
            "implementation": "DecoderLayer",
            "parent": 0,
            "parameters": {"model_tokens": 4},
            "ports": [
                {
                    "name": "call.enter",
                    "direction": "input",
                    "use": "control",
                    "relation": "control",
                    "at": {"span": 0, "order": 100},
                },
                {
                    "name": "call.return",
                    "direction": "output",
                    "use": "control",
                    "relation": "control",
                    "at": {"span": 0, "order": 150},
                },
                {
                    "name": "device.enter",
                    "direction": "input",
                    "use": "control",
                    "relation": "control",
                    "at": {"span": 2, "order": 10},
                },
                {
                    "name": "device.complete",
                    "direction": "output",
                    "use": "control",
                    "relation": "control",
                    "at": {"span": 2, "order": 20},
                },
            ],
        }
        leaf_scope = facts["scopes"][0] | {
            "role": "dense_gemm",
            "site": "Linear.apply",
            "implementation": "Linear.apply",
            "parent": 1,
            "parameters": {"model_tokens": 4},
            "arguments": {"model_tokens": "model_tokens"},
            "ports": [
                {
                    "name": "device.enter",
                    "direction": "input",
                    "use": "control",
                    "relation": "control",
                    "at": {"span": 3, "order": 10},
                },
                {
                    "name": "device.complete",
                    "direction": "output",
                    "use": "control",
                    "relation": "control",
                    "at": {"span": 3, "order": 20},
                },
            ],
        }
        facts["scopes"].extend((layer_scope, leaf_scope))
        facts["spans"] = [
            {"scope": 1, "resource": 0, "kind": "host", "begin": 100, "end": 150},
            {"scope": 1, "resource": 1, "kind": "host", "begin": 110, "end": 140},
            {"scope": 1, "resource": 2, "kind": "device", "begin": 10, "end": 20},
            {"scope": 2, "resource": 2, "kind": "device", "begin": 10, "end": 20, "primitives": [step]},
        ]
        facts["dependencies"] = [
            {"kind": "submission", "source": {"span": 0, "order": 105}, "target": {"span": 1, "order": 110}},
            {"kind": "submission", "source": {"span": 1, "order": 120}, "target": {"span": 3, "order": 10}},
        ]
        facts["measurements"] = {
            "window_ns": [100, 150],
            "clock": "test",
            "coordinates": [{"resource": 0, "order": order, "time_ns": order} for order in (100, 105, 150)]
            + [{"resource": 1, "order": order, "time_ns": order} for order in (110, 120, 140)]
            + [{"resource": 2, "order": order, "time_ns": order} for order in (10, 20)],
        }
        with TemporaryDirectory() as scratch:
            path = Path(scratch)
            write_json(path / "facts.json", facts)
            self.engine(path, "project", "facts.json", "graph.json", "--evidence")
            graph = read_json(path / "graph.json")
            self.assertEqual([w["scope"] for w in graph["work"] if w["kind"] == "host"], [1, 1, 1, 1])
            self.assertEqual([w["scope"] for w in graph["work"] if w.get("primitives")], [2])
            self.engine(path, "templates", "graph.json", "templates.json")
            templates = read_json(path / "templates.json")
            self.assertEqual(len(templates["entries"]), 1)

    @staticmethod
    def engine(directory: Path, *args: str) -> None:
        subprocess.run([os.environ["PROLOGUE_BINARY"], *args], cwd=directory, check=True)
