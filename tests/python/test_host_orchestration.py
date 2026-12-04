"""Exercise host orchestration contracts without native devices."""

import io
import json
import os
import subprocess
import unittest
from collections.abc import Sequence
from contextlib import redirect_stderr, redirect_stdout
from dataclasses import replace
from pathlib import Path
from tempfile import TemporaryDirectory
from types import SimpleNamespace
from unittest.mock import patch

from prologue.common.catalog import load_catalog_document
from prologue.common.io import content_id, read_json, write_json
from prologue.common.timing import ThreadService
from prologue.host.acquisition.budget import AcquisitionBudget
from prologue.host.acquisition.options import QualificationOptions, ReplenishmentOptions
from prologue.host.acquisition.replenishment import Replenishment
from prologue.host.acquisition.rules import AcquisitionContext, EvidenceGap
from prologue.host.cli import main
from prologue.host.libraries.increment import LocalLibraryIncrement
from prologue.host.libraries.release import BoundTemplates, LibraryRelease, TemplateCatalog
from prologue.host.libraries.store import LibraryStore
from prologue.host.performance import CostRequirements, ShareTier, load_catalog, merge_fitted_costs, plan_tiered_gaps
from prologue.host.performance.catalog import service_ns
from prologue.host.performance.fitting import cost_asset
from prologue.host.performance.requirements import select_residual_frontier, unpack_gap_report
from prologue.host.performance.solver import fit_service, measurements, predict
from prologue.host.workflow.exploration import ExplorationTask
from prologue.host.workflow.options import ExplorationOptions, PredictionOptions
from prologue.host.workflow.prediction import PredictionProcess
from prologue.integrations.frameworks.sglang.acquisition.contracts import LocalCut, LocalRule, SGLangPlacement
from prologue.integrations.frameworks.sglang.acquisition.local_recipes import LocalSchedulerBatch
from prologue.integrations.frameworks.sglang.acquisition.primitive_recipes import LocalPrimitive
from prologue.integrations.frameworks.sglang.observation import primitives
from prologue.verification.common import ReferenceRecording, VerificationStatus

HARDWARE = {"hardware": "910B3"}
D2D = {**HARDWARE, "cache_regime": "cold"}
PEER = {**HARDWARE, "group_size": 2, "topology_link": "hccs", "dtype": "float16"}
EMBEDDING = {**HARDWARE, "config_id": "test", "tp_path": "tp_masked", "shard_position": "first"}
DOMAIN = {
    "framework": "sglang",
    "implementation": {
        "dtype": "torch.float16",
        "model": {
            "hidden_size": 16,
            "head_dim": 4,
            "intermediate_size": 64,
            "num_attention_heads": 4,
            "rms_norm_eps": 1e-6,
            "vocab_size": 256,
        },
    },
    "parallel": {"logical_tp": 2, "logical_ep": 2, "tp_rank": 0},
    "kv_layout": {"head_num": 1},
    "expert_layers": [{"experts": 8}],
}


def query(
    name: str, partition: dict, axes: dict, *, kind: str = "device", reason: str = "out_of_support", **extras: dict
) -> dict:
    definition = {"work": [{"kind": kind}]}
    step = {"primitive": name, "partition": partition, "features": axes}
    return {
        "status": "outside_sample_ranges",
        "domain": DOMAIN,
        "definition": definition,
        "interval": 0,
        "work": kind,
        "features": {"phase": "decode", "axes": {}, "steps": [step]},
        "failure": {"primitive": name, "partition": partition, "reason": reason, "step": 0},
        **extras,
    }


def report(queries: Sequence[dict], hits: int) -> dict:
    domains, definitions, gaps = [], [], []
    for row in queries:
        gaps.append(
            {k: v for k, v in row.items() if k not in {"domain", "definition"}}
            | {"domain_index": len(domains), "definition_index": len(definitions), "count": hits}
        )
        domains.append(row["domain"])
        definitions.append(row["definition"])
    return {"schema_version": 1, "status": "gaps_found", "domains": domains, "definitions": definitions, "gaps": gaps}


def primitive_points(size: int) -> list[tuple[str, dict, dict]]:
    return [
        ("local_d2d", D2D, {"payload_bytes": size}),
        ("hccl_allreduce", PEER, {"rank_input_bytes": size}),
        ("embedding", EMBEDDING, {"output_bytes": size, "row_bytes": size}),
    ]


class GapPlanningTests(unittest.TestCase):
    def test_unpack_and_plan_shared_coordinates(self) -> None:
        physical = [
            *primitive_points(128),
            ("dense_gemm", {**HARDWARE, "dtype": "float16", "layout": "dense_nd"}, {"m": 4}),
            ("rmsnorm", HARDWARE, {"logical_bytes": 64}),
            ("host_transfer", HARDWARE, {"payload_bytes": 128}),
            ("moe_grouped_gemm", {"config_id": "test"}, {"active_experts": 3}),
            ("paged_attention", {"config_id": "test", "distribution_regime": "skew"}, {"kv_bytes": 128}),
        ]
        rows = [query(*point) for point in physical]
        rows.extend([query("host_interval", {}, {}, kind="host"), query("config_residual", {}, {})])
        rows.append(query("dense_gemm", HARDWARE, {}, reason="duration_overflow"))

        batch = report(rows, 3)
        self.assertEqual(unpack_gap_report(batch), [(row, 3) for row in rows])
        demand = CostRequirements()
        points = demand.gap_report("b", batch)
        self.assertEqual(len(points), len(rows))
        self.assertEqual(demand.points[points[0]]["b"], 3)

        plan = plan_tiered_gaps({"a": report(rows, 2), "b": batch, "c": {"status": "complete"}}, load_catalog())
        self.assertEqual(
            [row.tier for row in plan.primitives],
            [*([ShareTier.HARDWARE_GLOBAL] * 3), *([ShareTier.TOPOLOGY_LINK] * 2), *([ShareTier.CONFIG_PRIVATE] * 3)],
        )
        self.assertEqual([(row.hits, row.targets) for row in plan.primitives], [(5, ("a", "b"))] * 8)
        self.assertEqual([row.primitive for row in plan.residuals], ["host_interval", "config_residual"])
        self.assertEqual([(row.reason, row.hits) for row in plan.unplanned], [("duration_overflow", 5)])

    def test_default_catalog_cache_and_explicit_path_isolation(self) -> None:
        cached = load_catalog_document()
        self.assertIs(load_catalog_document(), cached)
        self.assertIs(load_catalog(), load_catalog())
        with TemporaryDirectory() as temp:
            custom = Path(temp) / "catalog.json"
            write_json(custom, cached)
            loaded = load_catalog_document(custom)
            self.assertEqual(loaded, cached)
            self.assertIsNot(loaded, cached)

    def test_select_residual_frontier_picks_multi_axis_extrema_and_unseen_work(self) -> None:
        bounds = {"batch.query_tokens": [64.0, 256.0], "batch.members": [4.0, 4.0]}

        def residual(key: str, tokens: float, members: float, inv_id: str, *, unseen: bool = False) -> tuple[str, dict]:
            row: dict = {
                "status": "unseen_work" if unseen else "outside_sample_ranges",
                "failure": {"primitive": "host_interval"} if unseen else {"primitive": "host_interval", "model_ref": 7},
                "sample_bounds": {} if unseen else bounds,
                "features": {"phase": "prefill", "axes": {"batch.query_tokens": tokens, "batch.members": members}},
                "invocation": {"id": inv_id},
            }
            return key, row

        residuals = dict(
            [
                residual("unseen", 128.0, 2.0, "inv-unseen", unseen=True),
                residual("interior", 512.0, 3.0, "inv-mid"),
                residual("high-tok", 4119.0, 3.0, "inv-hi"),
                residual("low-mem", 320.0, 1.0, "inv-lo"),
                residual("both-ext", 4119.0, 1.0, "inv-both"),
            ]
        )

        # Shared invocation covering both (query_tokens, high) and (members, low) minimizes cuts; interior is deferred.
        selected, deferred = select_residual_frontier(residuals)
        self.assertEqual(set(selected), {"unseen", "both-ext"})
        self.assertEqual(set(deferred), {"interior", "high-tok", "low-mem"})

        # Excluding a failed extreme promotes the remaining extrema cleanly without pinning the frontier.
        promoted, still_deferred = select_residual_frontier(residuals, excluded={"both-ext"})
        self.assertEqual(set(promoted), {"unseen", "high-tok", "low-mem"})
        self.assertEqual(still_deferred, ("interior",))


class PrimitiveInversionTests(unittest.TestCase):
    def test_forward_features_reproduce_all_invertible_primitives(self) -> None:
        dtype, layout = "float16", "dense_nd"
        model_steps = (
            primitives.dense_gemm(dtype, layout, 32, 16, 3),
            primitives.rmsnorm(dtype, 4, 1e-6, 3, residual=False),
            primitives.rmsnorm(dtype, 16, 1e-6, 3, residual=True),
            primitives.swiglu(dtype, 32, 3),
            primitives.rope(dtype, "fused_qk_norm", 2, 1, 4, 3),
            primitives.kv_cache_write(dtype, 16, 16, 3),
        )

        members = (primitives.AttentionMember(4, 1), primitives.AttentionMember(9, 1))
        attention = primitives.PagedAttentionProbePoint(members, "decode", "fa3", 16, (2, 1, 4))
        invocation = {"members": [{"context_tokens": m.context_tokens, "new_tokens": m.query_tokens} for m in members]}
        rows = [
            query(
                step["primitive"],
                HARDWARE | step["partition"] | ({"phase": "decode"} if step["primitive"] == "kv_cache_write" else {}),
                {key: primitives.evaluate(value, {}) for key, value in step["features"].items()},
            )
            for step in model_steps
        ]

        rows.extend(
            [
                *[query(*point) for point in primitive_points(128)],
                query("hccl_allgather", PEER, {"input_shard_bytes": 128}),
                query("hccl_reducescatter", PEER, {"output_shard_bytes": 128}),
                query("p2p_transfer", {**HARDWARE, "link_class": "hccs", "dtype": dtype}, {"payload_bytes": 128}),
                query(
                    "host_transfer",
                    {
                        **HARDWARE,
                        "memory_kind": "pinned",
                        "direction": "host_to_device",
                        "numa_locality": "unknown_pinned",
                        "sync_mode": "nonblocking",
                        "timing_basis": "device_event",
                    },
                    {"payload_bytes": 128},
                ),
            ]
        )

        rows.extend(
            [
                query(
                    "paged_attention",
                    HARDWARE | attention.partition | {"config_id": "test"},
                    attention.features(dtype),
                    invocation=invocation,
                ),
                query(
                    "moe_grouped_gemm",
                    {
                        **HARDWARE,
                        "config_id": "test",
                        "weight_layout": "ND",
                        "expert_shape": "[16, 64]/[32, 16]",
                        "distribution_regime": "skew",
                    },
                    {"active_experts": 3, "local_routes": 8, "max_expert_load": 4},
                ),
            ]
        )

        for row in rows:
            with self.subTest(primitive=row["failure"]["primitive"]):
                self.assertTrue(LocalPrimitive.matches(row))
                plan = LocalPrimitive.point(row)
                self.assertEqual(plan.partition, row["failure"]["partition"])
                self.assertIsNone(plan.input_problem())
                if plan.primitive in {"embedding", "moe_grouped_gemm"}:
                    self.assertEqual(plan.geometry["dtype"], dtype)
                if plan.primitive == "rmsnorm":
                    self.assertEqual(plan.geometry, {"m": 3, "hidden": 4})

        self.assertEqual(len(rows), 15)
        with self.assertRaisesRegex(EvidenceGap, "unbound_primitive_geometry"):
            LocalPrimitive.point(query("ep_alltoall", {}, {"remote_total_rows": 128}))

    def test_qk_norm_inverts_implicit_head_dim(self) -> None:
        step = primitives.rmsnorm("float16", 4, 1e-6, 3, residual=False)
        model = {k: v for k, v in DOMAIN["implementation"]["model"].items() if k != "head_dim"}
        domain = {**DOMAIN, "implementation": {**DOMAIN["implementation"], "model": model}}
        row = query(
            "rmsnorm",
            HARDWARE | step["partition"],
            {key: primitives.evaluate(value, {}) for key, value in step["features"].items()},
            domain=domain,
        )
        self.assertEqual(LocalPrimitive.point(row).geometry, {"m": 3, "hidden": 4})

    def test_cross_config_physical_primitive_placement_and_fallback_guard(self) -> None:
        deployment = {"acquisition_mode": "full", "physical_devices": [0, 1]}
        domain = DOMAIN | {
            "parallel": {**DOMAIN["parallel"], "rank": 0},
            "worker_roles": {str(r): {} for r in range(4)},
        }
        SGLangPlacement.check_local_placement(
            query("dense_gemm", {**HARDWARE, "dtype": "float16", "layout": "dense_nd"}, {"m": 4}, domain=domain),
            deployment,
        )
        two_peer = query("hccl_allreduce", PEER, {"rank_input_bytes": 128}, kind="collective", domain=domain)
        two_peer["features"]["transport"] = {"required": [0, 1], "members": [0, 1]}
        SGLangPlacement.check_local_placement(two_peer, deployment)

        with self.assertRaises(EvidenceGap) as residual_gap:
            SGLangPlacement.check_local_placement(query("config_residual", {}, {}, domain=domain), deployment)
        self.assertEqual(residual_gap.exception.report["status"], "missing_physical_workers")

        four_peer = query("hccl_allreduce", PEER, {"rank_input_bytes": 128}, kind="collective", domain=domain)
        four_peer["features"]["transport"] = {"required": [0, 1, 2, 3], "members": [0, 1, 2, 3]}
        with self.assertRaises(EvidenceGap) as peer_gap:
            SGLangPlacement.check_local_placement(four_peer, deployment)
        self.assertEqual(peer_gap.exception.report["status"], "missing_physical_peers")

        for fallback in (
            lambda: LocalCut.workers({"model": {"path": "m"}, "batch": {}}, deployment, 4),
            lambda: LocalRule.physical_card(domain, deployment),
        ):
            with self.assertRaises(EvidenceGap) as caught:
                fallback()
            self.assertEqual(caught.exception.report["status"], "missing_physical_workers")

    def test_qualification_preserves_native_recording(self) -> None:
        with TemporaryDirectory() as temp:
            directory = Path(temp)
            product = {"records": [{"provenance": {"campaign": "test"}}]}
            write_json(directory / "samples.json", product)
            native = SimpleNamespace(
                source=directory, manifest={"primitive_samples": "samples.json"}, attempt_id="independent-recording"
            )
            rule = LocalPrimitive(AcquisitionContext(QualificationOptions(binary=None, modeling_image="", timeout=1)))
            products, answers = rule.qualify([{"primitive": "local_d2d"}], native)
            self.assertEqual(answers[0]["status"], "qualified")
            self.assertEqual(
                products["primitive-samples.json"]["records"][0]["provenance"]["native_recording"], native.attempt_id
            )


class LocalProducts:
    def __init__(self, output: Path) -> None:
        self.output = output

    def increment(
        self,
        batch: int,
        records: list[dict],
        *,
        residual: bool = False,
        question: dict | None = None,
    ) -> LocalLibraryIncrement:
        session = self.output / f"session-{batch}"
        origin = f"recording-{batch}"
        name = "rows.json"
        question = question if question is not None else {"primitive": f"batch-{batch}"}
        if residual:
            product = {
                "domain": {"worker": "test"},
                "definitions": [{"work": [{"kind": "host"}]}],
                "samples": [
                    {
                        "definition": 0,
                        "interval": 0,
                        "features": {"phase": "decode", "axes": {}},
                        "observations_ns": [42],
                    }
                ],
            }
        else:
            product = {"schema_version": 2, "records": records}

        write_json(session / name, product | {"native_recordings": [origin]})
        recording = SimpleNamespace(
            session=session,
            attempt_id=origin,
            inputs={"deployment": {}, "physical_devices": [0], "image": "test"},
            receipt={
                "queries": [content_id(question)],
                "answers": [{"asset": name, "status": "qualified"}],
                "rule": "native",
            },
        )
        return LocalLibraryIncrement(recording, [question], None, None, None)


def sample_batch(batch: int, size: int) -> list[dict]:
    return [
        {
            "primitive": name,
            "partition": part,
            "features": axes,
            "observations_ns": [size + 10],
            "split": "train",
            "provenance": {"campaign": "test", "file": "fixture", "row": i, "native_recording": f"recording-{batch}"},
        }
        for i, (name, part, axes) in enumerate(primitive_points(size))
    ]


def allowances(path: Path, storage_bytes: int = 1_000_000) -> ReplenishmentOptions:
    return ReplenishmentOptions(
        deployment=path,
        source_image="unused",
        timeout=5,
        card_budget_seconds=5,
        postprocessing_budget_seconds=5,
        attempt_limit=10,
        storage_bytes=storage_bytes,
    )


class LibraryStoreAndIncrementTests(unittest.TestCase):
    def test_pooling_provenance_quota_and_atomic_pointer(self) -> None:
        with TemporaryDirectory() as temp:
            directory = Path(temp)
            products, store = LocalProducts(directory), LibraryStore(directory / "library")
            budget = AcquisitionBudget(directory / "task", store, allowances(directory / "deployment.json"))
            budget.open()

            class ImportedCost:
                def applied(self, receipts: dict) -> bool:
                    return False

                def apply(self, candidate: Path, receipts: dict) -> None:
                    write_json(candidate / "performance/primitive-samples/0.json", {"schema_version": 2, "records": []})
                    costs = cost_asset()
                    costs["shared_models"]["hardware_global"] = [
                        {
                            "primitive": "local_d2d",
                            "partition": {**D2D, "hardware": "other"},
                            "form": "constant",
                            "startup_ns": 21,
                            "axis_free": True,
                            "primitive_training": [
                                {"source": "primitive-samples/0.json", "provenance": {"native_recording": "imported-0"}}
                            ],
                        }
                    ]
                    write_json(candidate / "performance/costs.json", costs)

            store.publish(ImportedCost())
            first = store.publish(products.increment(1, sample_batch(1, 128)), budget.before_commit)
            pointer = read_json(store.root / "current.json")

            def reject(candidate: Path, identity: str) -> None:
                self.assertEqual(candidate.name, ".staging-" + identity)
                raise RuntimeError("publication interrupted")

            next_batch = products.increment(2, sample_batch(2, 256))
            with self.assertRaisesRegex(RuntimeError, "publication interrupted"):
                store.publish(next_batch, reject)
            self.assertEqual(read_json(store.root / "current.json"), pointer)
            self.assertEqual(list((store.root / "releases").glob(".staging-*")), [])

            second = store.publish(next_batch, budget.before_commit)
            third = store.publish(products.increment(3, [], residual=True), budget.before_commit)
            before = read_json(first.costs)
            after = read_json(third.costs)
            self.assertEqual(len(after["shared_models"]["hardware_global"]), 2)
            self.assertEqual(len(after["domains"]), 2)
            self.assertEqual(len(after["primitive_sources"]), 3)
            self.assertIn("primitive-samples/0.json", after["primitive_sources"])
            model = after["domains"][0]["models"][0]
            self.assertEqual(len(model["primitive_training"]), 2)
            self.assertTrue(all(row["source"].startswith("primitive-samples/") for row in model["primitive_training"]))
            self.assertEqual(
                [before["domains"][0]["models"][0]["primitive_training"][0]["provenance"]["native_recording"]],
                ["recording-1"],
            )
            self.assertGreater((first.directory / "templates/index.json").stat().st_nlink, 1)
            self.assertEqual(budget.published_bytes(), sum(budget.state["published"].values()))
            self.assertGreater(budget.published_bytes(), 0)
            self.assertEqual(second.routed_cost_identity("test"), third.routed_cost_identity("test"))
            self.assertNotEqual(first.routed_cost_identity("test"), second.routed_cost_identity("test"))

            reference = ReferenceRecording.__new__(ReferenceRecording)
            reference.attempt_id = "recording-2"
            self.assertEqual(
                reference.training(costs=third.costs)["status"], VerificationStatus.TRAINING_USED_REFERENCE
            )

            basis = PredictionOptions(
                output=directory, binary=directory, control_image="", modeling_image="", timeout=1
            )
            self.assertNotEqual(
                PredictionProcess.basis({}, first, StubTask, basis),
                PredictionProcess.basis({}, second, StubTask, basis),
            )
            self.assertNotEqual(
                PredictionProcess.basis({}, second, StubTask, basis),
                PredictionProcess.basis({}, second, StubTask, replace(basis, collect_gaps=True)),
            )

    def test_publish_fixed_production(self) -> None:
        with TemporaryDirectory() as temp:
            directory = Path(temp)
            production = directory / "production"
            write_json(
                production / "production.json",
                {"inputs": {"product": "templates", "recording": "native", "deployment": {}}},
            )
            write_json(production / "result.json", {"templates": ["assets/0.json"]})
            write_json(
                production / "assets/0.json", {"domain": {}, "local_domain": {}, "resources": [], "definitions": []}
            )
            fixed = LibraryRelease.publish_from_production(
                directory / "fixed", production, lambda rows: rows[0]["domain"]
            )
            self.assertTrue(fixed.costs.is_file())
            self.assertEqual(fixed.templates.select({}).recordings, ("native",))
            self.assertEqual(list(directory.glob(".publish-*")), [])

    def test_merge_fitted_costs_retains_prior_primitive_sources(self) -> None:
        previous = cost_asset() | {"primitive_sources": ["primitive-samples/holdout-only.json"]}
        merged = merge_fitted_costs(previous)
        self.assertEqual(merged["primitive_sources"], ["primitive-samples/holdout-only.json"])


class StubTask:
    domain: dict = {}
    control_command: tuple[str, ...] = ()

    def __init__(self, source: dict, catalog: TemplateCatalog) -> None:
        self.binding = BoundTemplates([], None, [], 0, {}, ())

    def execution_domains(self) -> list[dict]:
        return []

    def bind_gap(self, action: dict, domain: dict) -> bool:
        action["native_inputs"] = {"domain": domain}
        return True


class ReplenishmentAndBudgetTests(unittest.TestCase):
    def test_zero_storage_is_read_only(self) -> None:
        with TemporaryDirectory() as temp:
            root = Path(temp)
            deployment = root / "dep.json"
            write_json(deployment, {})
            release = LibraryRelease(root / "library")
            task = SimpleNamespace(root=root / "task", release=release, runtime={"modeling_image": ""}, binary=root)
            replenishment = Replenishment(task, allowances(deployment, 0), None, None)
            replenishment.open()
            row = {"status": "cost_gap", "evidence": "cost-gaps.json"}
            self.assertIsNone(replenishment.advance([row], release))
            self.assertEqual(row["acquisition"]["status"], "allowance_exhausted")
            self.assertFalse((task.root / "acquisition").exists())
            self.assertFalse(release.root.exists())

            args = ExplorationOptions(
                input=root,
                output=task.root,
                libraries=release.root,
                binary=root,
                control_image="",
                modeling_image="",
                timeout=1,
                details=False,
                prediction_workers=1,
                storage_bytes=0,
                deployment=None,
            )
            with self.assertRaisesRegex(ValueError, "storage allowance"):
                ExplorationTask(
                    args,
                    StubTask,
                    "sglang",
                    {"framework": "sglang", "model": {}, "configurations": [], "workloads": []},
                )

    def test_shared_waves_publish_in_one_advance(self) -> None:
        with (
            TemporaryDirectory() as temp,
            patch("prologue.host.acquisition.replenishment.DockerImage.id", return_value="id"),
        ):
            root = Path(temp)
            deployment = root / "deployment.json"
            write_json(deployment, {})
            release = LibraryRelease(root / "store")
            task = SimpleNamespace(root=root, release=release, runtime={"modeling_image": ""}, binary=root)
            points = [query(*point) for point in reversed(primitive_points(128))]
            targets = [{"status": "cost_gap", "evidence": f"gaps-{i}.json"} for i in range(2)]
            for target in targets:
                write_json(root / target["evidence"], report(points, 2))

            class BatchRules:
                def session_key(self, row: dict, placement: dict) -> tuple[str, str]:
                    return "primitive", "one-device"

            products, observed = LocalProducts(root), []

            def measure(folder: Path, demand: dict, base: LibraryRelease) -> tuple[dict, LibraryRelease, bool]:
                (row,) = demand["queries"]
                name = row["failure"]["primitive"]
                observed.append(name)
                if row["features"]["steps"][0]["features"] == {"payload_bytes": 256}:
                    return {"status": "native_failed"}, base, False

                (sample,) = [record for record in sample_batch(len(observed), 128) if record["primitive"] == name]
                increment = products.increment(len(observed), [sample], question=row)
                published = entry.store.publish(increment, expected=base)
                return {"status": "qualified", "answers": [{"status": "qualified"}]}, published, False

            entry = Replenishment(task, allowances(deployment), lambda *args: BatchRules(), None)
            entry.open()
            with patch.object(entry, "measure", side_effect=measure):
                published = entry.advance(targets, release)
                self.assertEqual(observed, ["local_d2d", "hccl_allreduce", "embedding"])
                self.assertIsNone(entry.advance(targets, published))
                self.assertEqual(len(observed), 3)
                self.assertTrue(all(target["acquisition"]["status"] == "unresolved" for target in targets))

                target = {"status": "cost_gap", "evidence": "new-gap.json"}
                write_json(root / target["evidence"], report([query(*primitive_points(256)[0])], 1))
                self.assertIsNone(entry.advance([target], published))
                self.assertEqual(target["acquisition"]["status"], "native_failed")
                self.assertIsNone(entry.advance([target], published))
                self.assertEqual(len(observed), 4)

    def test_thread_service_measures_zero_switch_active_window(self) -> None:
        activity = [{"thread": 94, "window_ns": (1000, 3000), "lost": False, "switches": []}]
        service = ThreadService(activity, dequeues=[(94, 1500, 1900)], excluded=[(94, 1600, 1700)])
        self.assertEqual(service.duration(94, 1200, 2000, False), 700)
        self.assertEqual(service.duration(94, 1200, 2000, True), 300)

        idle_submission = ThreadService(activity, dequeues=[], excluded=[])
        self.assertEqual(idle_submission.duration(94, 1200, 2000, True), 0)

    def test_residual_wave_coalesces_batch_cuts_and_prunes_covered_peers(self) -> None:
        dense_domain = {
            **DOMAIN,
            "torch_npu": "2.10.0",
            "expert_layers": [],
            "implementation": {
                **DOMAIN["implementation"],
                "disaggregation_mode": "null",
                "cache": {"disabled": True},
                "scheduling": {"chunked_prefill": False, "mixed_batches": False},
            },
            "parallel": {"logical_tp": 2, "logical_pp": 1, "logical_ep": 1, "rank": 0},
        }
        members = [{"id": "r1", "phase": "prefill", "context_tokens": 0, "new_tokens": 64, "slot": 1}]
        base_inv = {"parameters": {}, "native_inputs": {"configuration": {}, "requests": []}}
        q_prep = {
            "domain": dense_domain,
            "definition": {"role": "segment", "work": [{"kind": "host"}]},
            "interval": 0,
            "work": "host",
            "features": {"phase": "prefill", "axes": {}},
            "invocation": {
                **base_inv,
                "action": "segment",
                "condition": {"owner": "preparation", "phase": "prefill"},
                "members": members,
            },
        }
        q_result = {
            **q_prep,
            "definition": {"role": "result", "work": [{"kind": "host"}]},
            "invocation": {
                **base_inv,
                "action": "segment",
                "condition": {"owner": "result", "phase": "prefill"},
                "members": members,
            },
        }
        self.assertEqual(LocalSchedulerBatch.session_key(q_prep, {}), LocalSchedulerBatch.session_key(q_result, {}))

        peer_domain = {**dense_domain, "parallel": {**dense_domain["parallel"], "rank": 1}}
        q_peer = {**q_prep, "domain": peer_domain}
        self.assertEqual(LocalSchedulerBatch.session_key(q_prep, {}), LocalSchedulerBatch.session_key(q_peer, {}))

        with (
            TemporaryDirectory() as temp,
            patch("prologue.host.acquisition.replenishment.DockerImage.id", return_value="id"),
        ):
            root = Path(temp)
            deployment = root / "deployment.json"
            write_json(deployment, {})
            release = LibraryRelease(root / "store")
            task = SimpleNamespace(root=root, release=release, runtime={"modeling_image": ""}, binary=root)
            targets = [{"status": "cost_gap", "evidence": "gaps.json"}]
            write_json(root / "gaps.json", report([q_prep, q_peer], 1))

            class RankRules:
                def session_key(self, row: dict, placement: dict) -> tuple[str, str]:
                    return "host", str(row["domain"]["parallel"]["rank"])

            calls: list[int] = []

            def measure(folder: Path, demand: dict, base: LibraryRelease) -> tuple[dict, LibraryRelease, bool]:
                (row,) = demand["queries"]
                calls.append(row["domain"]["parallel"]["rank"])
                session = root / "host-session"
                for name, dom in (("host-0.json", dense_domain), ("host-1.json", peer_domain)):
                    sample = {
                        "domain": dom,
                        "definitions": [q_prep["definition"]],
                        "samples": [
                            {
                                "definition": 0,
                                "interval": 0,
                                "features": q_prep["features"],
                                "observations_ns": [500],
                            }
                        ],
                        "native_recordings": ["rec-1"],
                    }
                    write_json(session / name, sample)

                recording = SimpleNamespace(
                    session=session,
                    attempt_id="rec-1",
                    inputs={"deployment": {}, "physical_devices": [0, 1], "image": "id"},
                    receipt={
                        "queries": [content_id(row)],
                        "answers": [{"asset": "host-0.json", "status": "qualified", "support": ["host-1.json"]}],
                        "rule": "host",
                    },
                )
                increment = LocalLibraryIncrement(recording, [row], None, None, None)
                published = entry.store.publish(increment, expected=base)
                return {"status": "qualified", "answers": [{"status": "qualified"}]}, published, False

            entry = Replenishment(task, allowances(deployment), lambda *args: RankRules(), None)
            entry.open()
            with patch.object(entry, "measure", side_effect=measure):
                published = entry.advance(targets, release)
                self.assertIsNotNone(published)
                self.assertEqual(calls, [0])

    def test_advance_promotes_fallback_residual_extrema_and_handles_exhaustion(self) -> None:
        bounds = {"batch.query_tokens": [64.0, 256.0], "batch.members": [4.0, 4.0]}

        def residual_row(label: str, tokens: float, members: float) -> dict:
            return {
                "status": "outside_sample_ranges",
                "domain": DOMAIN,
                "definition": {"work": [{"kind": "host"}]},
                "interval": 0,
                "work": "host",
                "features": {"phase": "prefill", "axes": {"batch.query_tokens": tokens, "batch.members": members}},
                "failure": {"primitive": "host_interval", "model_ref": 7, "reason": "out_of_support"},
                "sample_bounds": bounds,
                "invocation": {"id": label},
            }

        rows = [
            residual_row("both-ext", 4119.0, 1.0),
            residual_row("high-tok", 4119.0, 3.0),
            residual_row("low-mem", 320.0, 1.0),
            residual_row("interior", 512.0, 3.0),
        ]

        class SingleSessionRules:
            def session_key(self, row: dict, placement: dict) -> tuple[str, str]:
                return "residual", "shared"

        with (
            TemporaryDirectory() as temp,
            patch("prologue.host.acquisition.replenishment.DockerImage.id", return_value="id"),
        ):
            root = Path(temp)
            deployment = root / "deployment.json"
            write_json(deployment, {})
            write_json(root / "gaps.json", report(rows, 1))

            # First extreme fails without publishing -> advance() loops and promotes fallback extrema.
            release = LibraryRelease(root / "store-promote")
            task = SimpleNamespace(
                root=root / "task-promote", release=release, runtime={"modeling_image": ""}, binary=root
            )
            write_json(task.root / "gaps.json", report(rows, 1))
            products = LocalProducts(task.root)
            waves: list[list[str]] = []

            def measure_promote(folder: Path, demand: dict, base: LibraryRelease) -> tuple[dict, LibraryRelease, bool]:
                labels = sorted(q["invocation"]["id"] for q in demand["queries"])
                waves.append(labels)
                if labels == ["both-ext"]:
                    return {"status": "native_failed"}, base, False
                published = entry.store.publish(
                    products.increment(len(waves), [], residual=True, question=demand["queries"][0]), expected=base
                )
                return (
                    {"status": "qualified", "answers": [{"status": "qualified"} for _ in demand["queries"]]},
                    published,
                    False,
                )

            entry = Replenishment(task, allowances(deployment), lambda *args: SingleSessionRules(), None)
            entry.open()
            targets = [{"status": "cost_gap", "evidence": "gaps.json"}]
            with patch.object(entry, "measure", side_effect=measure_promote):
                updated = entry.advance(targets, release)
            self.assertIsNotNone(updated)
            self.assertEqual(waves, [["both-ext"], ["high-tok", "low-mem"]])

            # Allowance exhaustion stops promotion and backfills deferred keys cleanly without KeyError.
            release_ex = LibraryRelease(root / "store-exhaust")
            task_ex = SimpleNamespace(
                root=root / "task-exhaust", release=release_ex, runtime={"modeling_image": ""}, binary=root
            )
            write_json(task_ex.root / "gaps.json", report(rows, 1))
            exhaust_waves: list[list[str]] = []

            def measure_exhaust(folder: Path, demand: dict, base: LibraryRelease) -> tuple[dict, LibraryRelease, bool]:
                exhaust_waves.append([q["invocation"]["id"] for q in demand["queries"]])
                return {"status": "allowance_exhausted", "detail": "budget exhausted"}, base, False

            entry_ex = Replenishment(task_ex, allowances(deployment), lambda *args: SingleSessionRules(), None)
            entry_ex.open()
            targets_ex = [{"status": "cost_gap", "evidence": "gaps.json"}]
            with patch.object(entry_ex, "measure", side_effect=measure_exhaust):
                self.assertIsNone(entry_ex.advance(targets_ex, release_ex))
            self.assertEqual(exhaust_waves, [["both-ext"]])
            self.assertEqual(targets_ex[0]["acquisition"]["status"], "unresolved")
            self.assertEqual(
                {item["status"] for item in targets_ex[0]["acquisition"]["gaps"]},
                {"allowance_exhausted"},
            )

    def test_incomplete_residual_receipt_records_untriggered_query_for_next_advance(self) -> None:
        bounds = {"batch.query_tokens": [64.0, 256.0], "batch.members": [4.0, 4.0]}

        def residual_row(label: str, tokens: float, members: float) -> dict:
            return {
                "status": "outside_sample_ranges",
                "domain": DOMAIN,
                "definition": {"work": [{"kind": "host"}]},
                "interval": 0,
                "work": "host",
                "features": {"phase": "prefill", "axes": {"batch.query_tokens": tokens, "batch.members": members}},
                "failure": {"primitive": "host_interval", "model_ref": 9, "reason": "out_of_support"},
                "sample_bounds": bounds,
                "invocation": {"id": label},
            }

        high_tok = residual_row("high-tok", 4119.0, 3.0)
        low_mem = residual_row("low-mem", 320.0, 1.0)
        fallback_mem = residual_row("fallback-mem", 320.0, 2.0)

        class SharedRules:
            def session_key(self, row: dict, placement: dict) -> tuple[str, str]:
                return "residual", "shared"

        with (
            TemporaryDirectory() as temp,
            patch("prologue.host.acquisition.replenishment.DockerImage.id", return_value="id"),
        ):
            root = Path(temp)
            deployment = root / "deployment.json"
            write_json(deployment, {})
            release = LibraryRelease(root / "store")
            task = SimpleNamespace(root=root, release=release, runtime={"modeling_image": ""}, binary=root)
            products = LocalProducts(root)
            measured_waves: list[list[str]] = []

            def measure(folder: Path, demand: dict, base: LibraryRelease) -> tuple[dict, LibraryRelease, bool]:
                labels = [q["invocation"]["id"] for q in demand["queries"]]
                measured_waves.append(sorted(labels))
                if "high-tok" in labels:
                    answers = [
                        {"status": "qualified"} if q["invocation"]["id"] == "high-tok" else {"status": "untriggered"}
                        for q in demand["queries"]
                    ]
                    published = entry.store.publish(
                        products.increment(len(measured_waves), [], residual=True, question=high_tok), expected=base
                    )
                    return {"status": "incomplete", "answers": answers}, published, False

                published = entry.store.publish(
                    products.increment(len(measured_waves), [], residual=True, question=demand["queries"][0]),
                    expected=base,
                )
                return (
                    {"status": "qualified", "answers": [{"status": "qualified"} for _ in demand["queries"]]},
                    published,
                    False,
                )

            entry = Replenishment(task, allowances(deployment), lambda *args: SharedRules(), None)
            entry.open()

            # Round 1: high-tok qualifies while low-mem is untriggered in an "incomplete" receipt.
            write_json(root / "gaps-r1.json", report([high_tok, low_mem, fallback_mem], 1))
            with patch.object(entry, "measure", side_effect=measure):
                r1 = entry.advance([{"status": "cost_gap", "evidence": "gaps-r1.json"}], release)
                self.assertIsNotNone(r1)
                self.assertIn(content_id(low_mem), entry.failed)
                self.assertNotIn(content_id(high_tok), entry.failed)

                # Round 2: low-mem stays excluded via self.failed so fallback-mem is promoted instead of re-pinning.
                write_json(root / "gaps-r2.json", report([low_mem, fallback_mem], 1))
                r2 = entry.advance([{"status": "cost_gap", "evidence": "gaps-r2.json"}], r1)
                self.assertIsNotNone(r2)

            self.assertEqual(measured_waves, [["high-tok", "low-mem"], ["fallback-mem"]])


class HostCliAndWorkflowTests(unittest.TestCase):
    def test_full_help_and_deleted_commands(self) -> None:
        commands = {
            "predict": ("run", "explore"),
            "library": ("inspect", "acquire", "bootstrap", "publish"),
            "capture": ("run", "project"),
            "cost": ("extract-device", "extract-host", "fit"),
            "verify": ("structure", "autonomous"),
        }
        with redirect_stdout(io.StringIO()), redirect_stderr(io.StringIO()):
            for path in [(), *((d,) for d in commands), *((d, c) for d, cs in commands.items() for c in cs)]:
                with self.assertRaises(SystemExit) as raised:
                    main([*path, "--help"])
                self.assertEqual(raised.exception.code, 0)

            explore = [
                "predict",
                "explore",
                "--input",
                "/nonexistent.json",
                "--libraries",
                "/tmp/l",
                "--binary",
                "/tmp/b",
                "--timeout",
                "1",
            ]
            for arguments in (
                ["--framework", "sglang"],
                ["--platform", "ascend"],
                ["--framework-version", "test"],
                ["cost", "acquire"],
                ["cost", "extract"],
                ["cost", "fit", "--output", "costs", "--transport-samples", "s"],
                ["library", "publish", "--libraries", "lib", "--from-collection", "p"],
                ["verify", "fixed-graph"],
                [*explore, "--card-budget-seconds", "1"],
                [*explore, "--deployment", "/tmp/d"],
            ):
                with self.assertRaises(SystemExit) as raised:
                    main(arguments)
                self.assertEqual(raised.exception.code, 2)

    def test_collect_flags_and_incompatible_timing(self) -> None:
        with TemporaryDirectory() as temp:
            root = Path(temp)
            release = LibraryStore(root / "store").publish(LocalProducts(root).increment(1, sample_batch(1, 128)))
            args = PredictionOptions(
                output=root,
                binary=root,
                control_image="",
                modeling_image="",
                timeout=1,
                collect_gaps=True,
                gap_fallback_ns=0,
                extrapolation="controlled",
                max_extrapolation_ratio=2.0,
                topology_context=root,
            )
            process = PredictionProcess(args, release, {}, StubTask)

            for batch in (False, True):
                _, operands, _ = process.core_arguments(root, root, batch)
                index = operands.index("--collect-gaps")
                expected = ["--gap-fallback-ns", "0"] if batch else ["/output/cost-gaps.json", "--gap-fallback-ns", "0"]
                self.assertEqual(operands[index + 1 : index + 1 + len(expected)], expected)
                self.assertEqual(
                    operands[-6:],
                    [
                        "--extrapolation",
                        "controlled",
                        "--max-extrapolation-ratio",
                        "2.0",
                        "--topology-context",
                        "/inputs/topology.json",
                    ],
                )

            for changes in (
                {"execution_trace": True},
                {"execution_inputs": root},
                {"gap_fallback_ns": True},
                {"collect_gaps": False},
            ):
                with self.assertRaises(ValueError):
                    replace(args, **changes)

            gap = report([query(*primitive_points(128)[0], invocation={})], 1)
            write_json(root / "cost-gaps.json", gap)
            self.assertEqual(process.gap(), ("cost_gap", root / "cost-gaps.json"))
            self.assertEqual(
                read_json(root / "cost-gaps.json")["gaps"][0]["invocation"]["native_inputs"]["domain"], DOMAIN
            )

    def test_bootstrap_rejects_fixed_release_and_merges_concurrent_publish(self) -> None:
        with TemporaryDirectory() as temp:
            root = Path(temp)
            task_path, deploy_path, binary_path = root / "input.json", root / "deployment.json", root / "prologue"
            write_json(
                task_path,
                {"model": {"path": "/m", "dtype": "bfloat16"}, "configurations": [{"id": "c1", "instances": []}]},
            )
            write_json(deploy_path, {"acquisition_mode": "full", "physical_devices": [0]})
            binary_path.write_text("", encoding="utf-8")

            fixed = root / "fixed"
            write_json(
                fixed / "release.json",
                {"id": "fixed", "templates": "templates/index.json", "costs": "performance/costs.json"},
            )
            cli_args = [
                "library",
                "bootstrap",
                "--input",
                str(task_path),
                "--deployment",
                str(deploy_path),
                "--output",
                str(root / "out"),
                "--binary",
                str(binary_path),
                "--timeout",
                "10",
                "--budget-seconds",
                "60",
                "--attempt-limit",
                "1",
            ]
            with patch("prologue.host.cli.HostAdapter.native") as native:
                with self.assertRaisesRegex(ValueError, "immutable"):
                    main([*cli_args, "--libraries", str(fixed)])
                native.local_acquisition.assert_not_called()

            store_root = root / "store"
            store = LibraryStore(store_root)
            applied: list[str] = []

            class MarkerIncrement:
                def __init__(self, key: str) -> None:
                    self.key = key

                def applied(self, receipts: dict) -> bool:
                    return self.key in receipts

                def apply(self, candidate: Path, receipts: dict) -> None:
                    receipts[self.key] = True
                    applied.append(self.key)

            class ConcurrentAcquisition:
                def run(self, *_args: object) -> dict:
                    store.publish(MarkerIncrement("concurrent"))
                    return {"status": "qualified"}

            fake_task = SimpleNamespace(binding=None, missing_workers=lambda: {"action": "initialize_workers"})
            output = io.StringIO()
            with (
                patch("prologue.host.cli.HostAdapter.prediction", return_value=fake_task),
                patch("prologue.host.cli.HostAdapter.native") as native,
                patch("prologue.host.cli.ModelingProcess"),
                patch("prologue.host.cli.SessionCapture"),
                patch("prologue.host.cli.LocalLibraryIncrement", return_value=MarkerIncrement("bootstrap")),
                redirect_stdout(output),
            ):
                native.local_acquisition.return_value = ConcurrentAcquisition()
                code = main([*cli_args, "--libraries", str(store_root)])

            self.assertEqual(code, 0)
            self.assertEqual(applied, ["concurrent", "bootstrap"])
            final = store.open()
            self.assertEqual(json.loads(output.getvalue())["release"], final.identity)
            self.assertEqual(read_json(final.directory / "evidence.json"), {"concurrent": True, "bootstrap": True})


@unittest.skipUnless(os.environ.get("PROLOGUE_BINARY"), "requires the Prologue Release binary")
class EngineCostParityTests(unittest.TestCase):
    def test_pooled_expansion_matches_engine_nanoseconds(self) -> None:
        with TemporaryDirectory() as temp:
            root = Path(temp)
            products, store = LocalProducts(root), LibraryStore(root / "store")
            points = root / "points.json"
            name_and_axes = []
            rows = []
            for name, part, axes in primitive_points(256):
                name_and_axes.append((name, axes))
                rows.append({"steps": [{"primitive": name, "partition": part, "features": axes}]})
            write_json(points, [{"domain": {}, "points": rows}])

            def estimates(release: LibraryRelease) -> list[dict]:
                result = root / f"estimates-{release.identity}.json"
                subprocess.run(
                    [os.environ["PROLOGUE_BINARY"], "cost-points", points, release.costs, result],
                    check=True,
                    capture_output=True,
                )
                return read_json(result)["groups"][0]

            initial = store.publish(products.increment(1, sample_batch(1, 128)))
            self.assertEqual([row["status"] for row in estimates(initial)], ["outside_sample_ranges"] * 3)
            expanded = store.publish(products.increment(2, sample_batch(2, 256)))
            actual = estimates(expanded)
            catalog = load_catalog()
            for i, (name, axes) in enumerate(name_and_axes):
                observations = [
                    (batch[i]["features"], tuple(batch[i]["observations_ns"]))
                    for batch in (sample_batch(1, 128), sample_batch(2, 256))
                ]
                fit = fit_service(measurements(observations), catalog.primitives[name].axes)
                assert fit is not None
                predicted = service_ns(predict(fit.model, axes))
                self.assertEqual(actual[i]["status"], "covered")
                self.assertEqual(actual[i]["service_ns"], predicted)
