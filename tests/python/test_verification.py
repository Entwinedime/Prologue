"""Fast tests of the verification algorithms and isolation contracts."""

import json
from itertools import pairwise
from pathlib import Path
from runpy import run_path
from tempfile import TemporaryDirectory
from unittest import TestCase

from prologue.common.io import write_json
from prologue.common.timing import DeviceCalibration
from prologue.host.libraries.release import LibraryRelease
from prologue.verification.autonomous import PredictionSeal, compare_request_metrics
from prologue.verification.case import NativeCase, NativeRank
from prologue.verification.causal import CausalIndex, Relation, TimingUnavailable, realize_clocks
from prologue.verification.common import FindingLedger, JsonObject, ReferenceRecording, VerificationStatus
from prologue.verification.contents import (
    ActionBoundaries,
    ActionIdentity,
    GraphContents,
    RankedBoundaries,
    compare_boundary_order,
)
from prologue.verification.structure import compare_structure

ROOT = Path(__file__).resolve().parents[2]


def graph(storage: int, version: int) -> JsonObject:
    tensor = {
        "storage": storage,
        "version": version,
        "dtype": "int32",
        "shape": [2],
        "writer": 0,
        "allocation": 0,
        "buffer": {},
    }
    ports = [
        {"name": "call.enter", "direction": "input", "event": 0, "use": "control", "relation": "control"},
        {"name": "data", "direction": "output", "event": 2, "use": "data", "relation": "data", "tensor": tensor},
        {"name": "call.return", "direction": "output", "event": 3, "use": "control", "relation": "control"},
    ]

    return {
        "scopes": [
            {
                "parent": None,
                "role": "segment",
                "site": "scheduler",
                "implementation": "scheduler",
                "parameters": {},
                "ports": ports,
                "bindings": {},
                "kv_accesses": [],
                "slot_accesses": [],
            }
        ],
        "resources": [{"kind": "thread", "role": "control", "rank": 0, "serial": True}],
        "events": [{"scope": 0, "resource": 0} for _ in range(4)],
        "work": [{"scope": 0, "kind": "host", "resource": 0, "start": 1, "finish": 2}],
        "edges": [{"source": 0, "target": 1, "kind": "control"}, {"source": 2, "target": 3, "kind": "order"}],
    }


class CausalityTests(TestCase):
    def test_unmeasured_boundary_propagates_causality(self) -> None:
        sample = DeviceCalibration(
            [
                {"device": 0, "counter": 0, "begin_raw_ns": 10, "end_raw_ns": 20},
                {"device": 0, "counter": 10, "begin_raw_ns": 110, "end_raw_ns": 120},
            ]
        )
        native = {
            "events": [{"resource": 0}, {"resource": 1}, {"resource": 1}, {"resource": 0}],
            "resources": [{"kind": "thread"}, {"kind": "stream"}],
            "evidence": {"events": [{"time_ns": t} for t in (66, None, 65, 69)]},
        }
        joint = CausalIndex()
        points = [(0, i) for i in range(4)]
        joint.add_events(points)
        for source, target in pairwise(points):
            joint.connect(source, target, Relation.ORDER)
        joint.prepare()

        result, summary = realize_clocks({0: sample}, {0: native}, joint)
        self.assertEqual(result, {(0, 0): 66, (0, 2): 66, (0, 3): 69})
        self.assertEqual((summary.logical_boundaries, summary.nudged, summary.max_nudge_ns), (1, 1, 1))

        native["evidence"]["events"][0]["time_ns"] = 71
        with self.assertRaises(TimingUnavailable):
            realize_clocks({0: sample}, {0: native}, joint)

    def test_minimal_projection_and_witness(self) -> None:
        actual, predicted = CausalIndex(), CausalIndex()
        for index in (actual, predicted):
            index.add_events(range(4))
            index.connect(0, 1, Relation.CONTROL)
            index.connect(1, 2, Relation.SIGNAL)
        actual.connect(2, 3, Relation.DATA)
        actual.connect(0, 3, Relation.ORDER)
        for index in (actual, predicted):
            index.prepare()

        view = actual.projected([0, 2, 3])
        self.assertEqual({source: set(targets) for source, targets in view.next.items()}, {0: {1}, 1: {2}, 2: set()})
        self.assertTrue(view.reaches(0, 2))
        boundaries = RankedBoundaries({"enter": 0, "data": 2, "leave": 3}, [], {})
        ledger = FindingLedger()
        compare_boundary_order(actual, predicted, [({}, boundaries, boundaries)], ledger)
        self.assertEqual(ledger.counts, {"missing_order": 1})
        self.assertEqual(ledger.examples()[0]["witness"]["first_edges"][0]["relations"], ["data"])

    def test_boundary_signature(self) -> None:
        native, predicted = graph(101, 4), graph(205, 31)
        actual = CausalIndex.observed(native)
        boundaries = ActionBoundaries(GraphContents(native), 0).ranked()
        signature = actual.signature(boundaries)
        self.assertEqual(list(signature.differences(CausalIndex.observed(predicted).signature(boundaries))), [])
        predicted["edges"].pop()
        changed = CausalIndex.observed(predicted).signature(boundaries)
        self.assertEqual({kind for kind, _ in signature.differences(changed)}, {"boundary_order", "work_placement"})

    def test_snapshot_compares_relative_storage_and_geometry(self) -> None:
        native, predicted = graph(101, 4), graph(205, 31)
        expected = GraphContents(native).snapshot(0, "serving/0")
        self.assertEqual(expected, GraphContents(predicted).snapshot(0, "serving/0"))
        predicted["scopes"][0]["ports"][1]["tensor"]["shape"] = [3]
        (difference,) = GraphContents.differences(expected, GraphContents(predicted).snapshot(0, "serving/0"))
        self.assertEqual(difference[0], "ports")

    def test_truncated_trace_distinguishes_pending_and_wrong_action_values(self) -> None:
        native = graph(101, 4)
        native["scopes"][0]["work"] = {}
        observed = CausalIndex.observed(native)
        contents = GraphContents(native)
        identity = ActionIdentity.record(native["scopes"][0], "serving/0")

        case = NativeCase.__new__(NativeCase)
        case.groups = {0: "serving/0"}
        case.sources = {0: NativeRank(contents, {0: identity}, observed)}
        case.joint_graph = CausalIndex.joined({0: observed}, ())
        case.native_outputs = {("serving/0", 0): {"progress": [], "publication": [{"id": "r0", "generated_tokens": 1}]}}
        case.native_queries = {}
        case.ingress_rounds = {}

        base_rows = [
            {"kind": "resources", "requests": [{"id": "r0"}]},
            {"kind": "condition_used", "operation": "action", "group": "serving/0", "source": {"scope": 0}},
            {"kind": "graph", "graph": native, "event_ids": [0, 1, 2, 3]},
            {"kind": "edge", "source": 0, "target": 1, "relation": "control"},
            {"kind": "edge", "source": 1, "target": 2, "relation": "order"},
            {"kind": "edge", "source": 2, "target": 3, "relation": "order"},
            *({"kind": "completion", "event": event} for event in range(4)),
        ]
        wrong_value = {
            "kind": "action_values",
            "group": "serving/0",
            "boundary": 3,
            "values": {"outputs": [{"request": 0, "generated_tokens": 2, "emits_output": True, "finished": False}]},
        }

        with TemporaryDirectory() as temporary:
            root = Path(temporary)
            for index, (rows, status, has_mismatch) in enumerate(
                (
                    (base_rows, VerificationStatus.INCOMPLETE, False),
                    ([*base_rows, {"kind": "end"}], VerificationStatus.DIFFERENCES, True),
                    ([*base_rows, wrong_value], VerificationStatus.DIFFERENCES, True),
                )
            ):
                trace_path = root / f"execution-{index}.jsonl"
                trace_path.write_text("".join(json.dumps(row) + "\n" for row in rows), encoding="utf-8")
                report = compare_structure(case, trace_path, root / f"out-{index}")
                self.assertEqual(report["status"], status)
                self.assertEqual("action_results" in report["counts"], has_mismatch)


class AutonomousTests(TestCase):
    def test_request_accuracy_excludes_zero_denominators_and_single_tokens(self) -> None:
        reference = {
            "p95_ttft_ns": 40,
            "tokens_per_second": 5,
            "requests": [
                {"id": "single", "ttft_ns": 0, "tpot_ns": None},
                {"id": "long", "ttft_ns": 40, "tpot_ns": 10},
            ],
        }
        predicted = {
            "p95_ttft_ns": 50,
            "tokens_per_second": 8,
            "requests": [
                {"id": "single", "ttft_ns": 2, "tpot_ns": None},
                {"id": "long", "ttft_ns": 50, "tpot_ns": 12},
            ],
        }
        report = compare_request_metrics(reference, predicted)
        self.assertEqual(report["accuracy"]["ttft_ns"]["mape_percent"], 25)
        self.assertEqual(report["accuracy"]["ttft_ns"]["zero_denominators"], 1)
        self.assertEqual(report["accuracy"]["tpot_ns"]["not_applicable"], 1)
        self.assertEqual(report["delta_from_baseline"]["tokens_per_second"], 3)

    def test_seal_binds_input_release_deployment_and_result(self) -> None:
        with TemporaryDirectory() as temporary:
            root = Path(temporary)
            source, path, seal = (root / name for name in ("input.json", "result.json", "seal.json"))
            release_path = root / "release"
            manifest = {"id": "training", "templates": "index.json", "costs": "costs.json"}
            write_json(release_path / "release.json", manifest)
            for name in ("index.json", "costs.json"):
                write_json(release_path / name, {})
            release = LibraryRelease(release_path)
            document = {"duration_basis": "independent_service_costs", "requests": 1}
            deployment = {"physical_devices": [0]}
            write_json(source, {"workload": {"id": "one"}})
            write_json(path, document)
            write_json(seal, PredictionSeal.create(source, deployment, release, path))
            self.assertEqual(PredictionSeal.read(seal, source, deployment, release).document, document)

            write_json(path, {**document, "requests": 2})
            with self.assertRaises(ValueError):
                PredictionSeal.read(seal, source, deployment, release)

    def test_primitive_only_training_checks_all_model_tiers(self) -> None:
        recording = ReferenceRecording.__new__(ReferenceRecording)
        recording.attempt_id = "held-out"
        model = {"primitive_training": [{"provenance": {"native_recording": "training"}}]}
        asset = {
            "schema_version": 2,
            "primitive_sources": ["sample"],
            "sources": [],
            "sample_recordings": [],
            "shared_models": {"hardware_global": [model], "topology_link": []},
            "domains": [{"models": [model]}],
        }

        with TemporaryDirectory() as temporary:
            costs = Path(temporary) / "costs.json"
            write_json(costs, asset)
            self.assertEqual(recording.training(costs=costs)["status"], "separate")
            held_out = {"primitive_training": [{"provenance": {"native_recording": "held-out"}}]}
            asset["domains"] = [{"models": [held_out]}]
            write_json(costs, asset)
            self.assertEqual(recording.training(costs=costs)["status"], VerificationStatus.TRAINING_USED_REFERENCE)

            write_json(costs, {**asset, "domains": [], "primitive_sources": []})
            status = recording.training(costs=costs)["status"]
            self.assertEqual(status, VerificationStatus.TRAINING_ORIGIN_UNVERIFIED)


class ExampleTests(TestCase):
    def test_azure_converter_preserves_nanoseconds(self) -> None:
        convert = run_path(str(ROOT / "example/coarse_graph/azure_workload.py"))["convert"]
        with TemporaryDirectory() as temporary:
            trace = Path(temporary) / "trace.csv"
            trace.write_text(
                "TIMESTAMP,ContextTokens,GeneratedTokens\n"
                "2024-05-16 00:00:00.123456789+00:00,64,16\n"
                "2024-05-16 00:00:01.223456791+00:00,128,32\n",
                encoding="utf-8",
            )
            result = convert(trace, 1, 2)
        self.assertEqual(result["prefixes"], [])
        self.assertEqual([row["arrival_ns"] for row in result["requests"]], [0, 1_100_000_002])
