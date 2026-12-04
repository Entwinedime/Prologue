"""Unit tests for the four-stage orthogonal acquisition workflow, batched cuts, and init watchdog."""

import importlib.util
import io
import json
import multiprocessing
import signal
import time
import unittest
from contextlib import redirect_stdout
from pathlib import Path
from tempfile import TemporaryDirectory
from types import SimpleNamespace
from unittest.mock import Mock, patch

from prologue.common.capture import SemanticCapture
from prologue.common.io import read_json, write_json
from prologue.host import cli
from prologue.host.acquisition.options import LocalAcquisitionOptions
from prologue.host.acquisition.recording import PublishedCapture
from prologue.host.acquisition.rules import AcquisitionContext
from prologue.host.libraries.release import TemplateCatalog
from prologue.host.libraries.templates import TemplatePublication
from prologue.host.runtime.docker import ModelingProcess
from prologue.integrations.frameworks.sglang.acquisition import local_recipes
from prologue.integrations.frameworks.sglang.acquisition.evidence import CostSamples, WorkerCapture
from prologue.integrations.frameworks.sglang.acquisition.local_recipes import (
    LocalSchedulerBatch,
    LocalWorkerBinding,
    bootstrap_episodes,
)
from prologue.integrations.frameworks.sglang.shared.configuration import NativeConfiguration

HAS_WORKER_RUNTIME = bool(importlib.util.find_spec("torch") and importlib.util.find_spec("zmq"))


def _dense_domain(rank: int = 0) -> dict:
    role0 = {
        "parallel": {"logical_tp": 2, "logical_pp": 1, "logical_ep": 1, "tp_rank": 0, "pp_rank": 0, "rank": 0},
        "groups": {},
        "modules": {},
        "kv_layout": {},
        "expert_layers": [],
        "representative": 0,
    }
    role1 = {
        "parallel": {"logical_tp": 2, "logical_pp": 1, "logical_ep": 1, "tp_rank": 1, "pp_rank": 0, "rank": 1},
        "groups": {},
        "modules": {},
        "kv_layout": {},
        "expert_layers": [],
        "representative": 1,
    }
    return {
        "framework": "sglang",
        "torch": "2.10.0",
        "torch_npu": "2.10.0",
        "device": "Ascend910B3",
        "expert_layers": [],
        "implementation": {
            "framework_revision": "rev-1",
            "model": {"_name_or_path": "/models/Qwen3-8B"},
            "dtype": "torch.bfloat16",
            "attention_backend": "ascend",
            "load_format": "auto",
            "disaggregation_mode": "null",
            "page_size": 16,
            "allocator": "paged",
            "cache": {"disabled": True},
            "scheduling": {"chunked_prefill": False, "mixed_batches": False},
        },
        "parallel": {"logical_tp": 2, "logical_pp": 1, "logical_ep": 1, "rank": rank},
        "worker_roles": {"0": role0, "1": role1},
    }


def _hung_worker(ready_flag_ignored: str, stack_log_path: str) -> None:
    import faulthandler

    path = Path(stack_log_path)
    path.parent.mkdir(parents=True, exist_ok=True)
    with path.open("w", encoding="utf-8") as handle:
        faulthandler.register(signal.SIGUSR1, file=handle, all_threads=True)
        try:
            while True:
                time.sleep(0.2)
        finally:
            faulthandler.unregister(signal.SIGUSR1)


class AcquisitionWorkflowTests(unittest.TestCase):
    def test_calibration_cuts_and_legacy_host_rules_removed(self) -> None:
        self.assertFalse(hasattr(LocalSchedulerBatch, "calibration_cuts"))
        self.assertFalse(hasattr(LocalSchedulerBatch, "calibration_products"))
        self.assertFalse(hasattr(local_recipes, "LocalHostWork"))
        self.assertFalse(hasattr(local_recipes, "PairedHostService"))
        self.assertFalse(hasattr(local_recipes, "LocalDeviceWork"))

    def test_bootstrap_episodes_config_driven(self) -> None:
        base_cfg = NativeConfiguration(
            {
                "tp": 2,
                "page_size": 16,
                "attention_backend": "ascend",
                "max_running_requests": 4,
                "max_total_tokens": 8192,
                "max_prefill_tokens": 512,
                "prefill_chunk_tokens": 0,
            }
        )
        episodes = bootstrap_episodes(base_cfg)
        self.assertEqual([ep["name"] for ep in episodes], ["episode-c1", "episode-c4"])
        self.assertEqual(len(episodes[0]["requests"]), 1)
        self.assertEqual(episodes[0]["requests"][0]["prompt"], [[101, 64]])
        self.assertEqual(episodes[0]["requests"][0]["output_tokens"], 4)
        self.assertEqual(len(episodes[1]["requests"]), 4)
        self.assertTrue(all(ep["cut"] == "episode" for ep in episodes))

        rich_cfg = NativeConfiguration(
            {
                **base_cfg.values,
                "prefill_chunk_tokens": 128,
                "prefix_cache": True,
            }
        )
        rich = bootstrap_episodes(rich_cfg)
        self.assertEqual([ep["name"] for ep in rich], ["episode-c1", "episode-c4", "episode-chunk", "episode-prefix"])
        self.assertEqual(rich[2]["requests"][0]["prompt"], [[101, 144]])
        self.assertEqual(len(rich[3]["groups"]), 2)
        self.assertEqual(rich[3]["requests"][0]["prompt"], rich[3]["requests"][1]["prompt"])

    def test_local_worker_binding_produces_paired_batched_episodes(self) -> None:
        with TemporaryDirectory() as temp:
            binary = Path(temp) / "prologue"
            binary.write_text("", encoding="utf-8")
            options = LocalAcquisitionOptions(
                output=Path(temp) / "out",
                timeout=60,
                budget_seconds=600,
                attempt_limit=2,
                source_image="prologue-sglang:test",
                binary=binary,
                modeling_image="prologue-modeling:ubuntu24.04",
            )
            rule = LocalWorkerBinding(AcquisitionContext(options))
            query = {
                "status": "missing_worker_binding",
                "action": "initialize_workers",
                "domain": {
                    "model": {"path": "/models/Qwen3-8B", "dtype": "bfloat16"},
                    "instances": {
                        "null": {
                            "tp": 2,
                            "pp": 1,
                            "ep": 1,
                            "attention_backend": "ascend",
                            "page_size": 16,
                            "prefix_cache": False,
                            "chunked_prefill": False,
                            "mixed_batches": False,
                        }
                    },
                },
                "instances": [
                    {
                        "id": "serving",
                        "mode": "null",
                        "rank_begin": 0,
                        "rank_end": 2,
                        "settings": {
                            "page_size": 16,
                            "max_running_requests": 4,
                            "max_total_tokens": 8192,
                            "max_prefill_tokens": 512,
                            "prefill_chunk_tokens": 0,
                        },
                        "readback": {"implementation": []},
                    }
                ],
            }
            self.assertTrue(rule.matches(query))
            cut = rule.cut([query], query, {"acquisition_mode": "full", "physical_devices": [0, 1]}, options)
            self.assertEqual(cut.worker, "--local-host-pair")
            self.assertTrue(cut.host_timing)
            self.assertEqual([b["name"] for b in cut.job["batches"]], ["episode-c1", "episode-c4"])

    def test_step3b_batches_deduplicates_per_config_across_ranks_and_kinds(self) -> None:
        with TemporaryDirectory() as temp:
            binary = Path(temp) / "prologue"
            binary.write_text("", encoding="utf-8")
            options = LocalAcquisitionOptions(
                output=Path(temp) / "out",
                timeout=60,
                budget_seconds=600,
                attempt_limit=2,
                source_image="prologue-sglang:test",
                binary=binary,
                modeling_image="prologue-modeling:ubuntu24.04",
            )
            rule = LocalSchedulerBatch(AcquisitionContext(options))
            deployment = {"acquisition_mode": "full", "physical_devices": [0, 1]}
            cfg = {
                "tp": 2,
                "page_size": 16,
                "attention_backend": "ascend",
                "max_running_requests": 4,
                "max_total_tokens": 8192,
                "max_prefill_tokens": 512,
                "prefill_chunk_tokens": 0,
            }
            req_row = {"id": "r1", "prompt": [[101, 64]], "next_token": 201, "output_tokens": 4}
            members = [{"id": "r1", "phase": "prefill", "context_tokens": 0, "new_tokens": 64}]
            base_inv = {
                "action": "segment",
                "condition": {"owner": "result", "phase": "prefill"},
                "members": members,
                "parameters": {},
                "native_inputs": {"configuration": cfg, "requests": [req_row]},
            }
            q_host_r0 = {
                "domain": _dense_domain(0),
                "work": "host",
                "definition": {"role": "result", "work": [{"kind": "host"}]},
                "interval": 0,
                "features": {"phase": "prefill", "axes": {}},
                "invocation": base_inv,
            }
            q_host_r1 = {**q_host_r0, "domain": _dense_domain(1)}
            q_model = {
                "domain": _dense_domain(0),
                "work": "device",
                "definition": {"role": "run_batch", "work": [{"kind": "device"}]},
                "interval": 0,
                "features": {"phase": "prefill", "axes": {}},
                "invocation": {**base_inv, "action": "run_batch", "condition": {}},
            }

            self.assertTrue(all(rule.matches(q) for q in (q_host_r0, q_host_r1, q_model)))
            keys = {
                json.dumps(rule.session_key(q, deployment), sort_keys=True) for q in (q_host_r0, q_host_r1, q_model)
            }
            self.assertEqual(len(keys), 1)

            cut = rule.cut(
                [q_host_r0, q_host_r1, q_model], rule.session_key(q_host_r0, deployment), deployment, options
            )
            self.assertEqual(cut.worker, "--local-host-pair")
            self.assertTrue(cut.host_timing)
            self.assertEqual(len(cut.job["batches"]), 2)
            self.assertEqual([b["cut"] for b in cut.job["batches"]], ["host", "model"])
            self.assertEqual(cut.job["batches"][0]["peer_ranks"], [0, 1])

    def test_local_samples_filters_physical_primitives_and_keeps_residuals(self) -> None:
        definitions = [
            {"role": "dense_gemm", "work": [{"kind": "device", "primitives": [{"primitive": "dense_gemm"}]}]},
            {"role": "paged_attention", "work": [{"kind": "device"}]},
            {"role": "sample", "work": [{"kind": "device"}]},
        ]
        entries = [
            ({"kind": "device"}, 0, 0, {"phase": "prefill", "axes": {"m": 64}}),
            (
                {"kind": "device"},
                1,
                0,
                {"phase": "prefill", "axes": {"m": 64}, "steps": [{"primitive": "paged_attention"}]},
            ),
            ({"kind": "device"}, 2, 0, {"phase": "prefill", "axes": {"batch.members": 1}}),
        ]

        class FakeCatalog:
            domain = {"framework": "sglang"}

            def __init__(self) -> None:
                self.definitions = definitions

            def __iter__(self):
                return iter(entries)

        class FakeServices:
            def service(self, piece: dict):
                return 1234, None, None

        samples, absent = CostSamples.local_samples(FakeCatalog(), FakeServices())
        self.assertEqual(absent["covered_by_physical_primitive"], 2)
        doc = samples.document(absent)
        self.assertEqual(len(doc["samples"]), 1)
        self.assertEqual(doc["samples"][0]["definition"], 2)
        self.assertEqual(doc["samples"][0]["observations_ns"], [1234])

    def test_worker_capture_descends_probes_workers_and_cuts(self) -> None:
        with TemporaryDirectory() as temp:
            root = Path(temp)
            write_json(root / "capture.json", {"probes": {"structure": "structure", "timing": "timing"}})
            write_json(root / "structure/capture.json", {"workers": {"0": "workers/0", "1": "workers/1"}})
            write_json(
                root / "structure/workers/0/capture.json",
                {"binding": "binding.json", "cuts": {"episode-c1": "cuts/episode-c1"}},
            )
            write_json(root / "structure/workers/0/binding.json", {"capacity": {"kv_pages": 64}})
            write_json(
                root / "structure/workers/0/cuts/episode-c1/capture.json",
                {"boundary": "boundary.json", "facts": "facts.json"},
            )
            write_json(root / "structure/workers/0/cuts/episode-c1/boundary.json", {"phase": "episode", "steps": 4})
            write_json(root / "structure/workers/1/capture.json", {"binding": "binding.json", "cuts": {}})

            recording = Mock(
                spec=PublishedCapture,
                directory=root,
                source=root,
                inputs={"job": {"batches": [{"name": "episode-c1", "cut": "episode"}]}},
                manifest=read_json(root / "capture.json"),
            )
            observed = WorkerCapture.observed(recording, "structure")
            self.assertEqual([w.rank for w in observed], [0, 1])
            self.assertEqual(observed[0].read("binding")["capacity"]["kv_pages"], 64)

            cut_worker = WorkerCapture(recording, 0, "structure", cut="episode-c1")
            self.assertEqual(cut_worker.read("boundary")["steps"], 4)
            self.assertEqual(cut_worker.job["batch"]["name"], "episode-c1")

    def test_template_publication_assembles_same_origin_bootstrap_fragments(self) -> None:
        with TemporaryDirectory() as temp:
            root = Path(temp)
            templates_dir = root / "templates"
            scratch = root / "scratch"
            scratch.mkdir()
            write_json(templates_dir / "index.json", {"bindings": [], "observations": {}})

            joined_calls: list[tuple[Path, Path]] = []

            def fake_model(operation: str, output: Path, *inputs: Path, options: tuple = ()) -> None:
                if operation == "project":
                    write_json(output, read_json(inputs[0]))
                elif operation == "templates":
                    facts = read_json(inputs[0])
                    rank = facts["environment"]["parallel"]["rank"]
                    write_json(
                        output,
                        {
                            "domain": {"framework": "sglang"},
                            "local_domain": {"rank": rank},
                            "resources": [{"rank": rank}],
                            "definitions": [{"role": facts["tag"], "work": []}],
                        },
                    )
                elif operation == "join-observation":
                    joined_calls.append((inputs[0], inputs[1]))
                    left, right = read_json(inputs[0]), read_json(inputs[1])
                    merged = {**left, "definitions": [*left["definitions"], *right["definitions"]]}
                    write_json(output, merged)

            model = Mock(spec=ModelingProcess)
            model.run_model.side_effect = fake_model
            pub = TemplatePublication(
                templates_dir,
                scratch,
                model,
                "rec-boot",
                {"acquisition_mode": "full"},
                lambda facts: [{"rank": facts["environment"]["parallel"]["rank"]}],
            )
            binding_domain = {"model": {"path": "/m", "dtype": "bfloat16"}, "instances": {"null": {"tp": 2}}}
            init_query = {"status": "missing_worker_binding", "domain": binding_domain}

            def worker_facts(rank: int, tag: str, *, with_init: bool = False) -> dict:
                base = {"environment": {"parallel": {"rank": rank}}, "tag": tag}
                if with_init:
                    base.update(initial_state={}, capacity={}, configured_settings={})
                return base

            pub.observe(
                "id-binding",
                {"participants": [worker_facts(0, "c1", with_init=True), worker_facts(1, "c1", with_init=True)]},
                [init_query],
            )
            pub.observe("id-c4-r0", worker_facts(0, "c4"), [])
            pub.observe("id-c4-r1", worker_facts(1, "c4"), [])
            pub.publish()

            index = read_json(templates_dir / "index.json")
            self.assertEqual(len(joined_calls), 2)
            self.assertEqual(len(index["observations"]["rec-boot"]["shards"]), 2)
            self.assertEqual(len(index["observations"]["rec-boot"]["fragments"]), 2)
            self.assertNotIn("sources", index["bindings"][0])

            catalog = TemplateCatalog(templates_dir, index)
            bound = catalog.select(binding_domain)
            self.assertIsNotNone(bound)
            self.assertEqual(bound.worker_count, 2)
            self.assertEqual(bound.recordings, ("rec-boot",))

    def test_semantic_capture_reset_clears_scopes_in_place(self) -> None:
        class FakeRuntime:
            points: list = []

            def scope(self, name: str):
                from contextlib import nullcontext

                return nullcontext()

        capture = SemanticCapture(FakeRuntime())
        scopes_ref = capture.scopes
        with capture.call("run_batch", "site", "impl"):
            pass
        self.assertEqual(len(capture.scopes), 2)
        capture.document({})
        self.assertTrue(capture.closed)

        capture.reset()
        self.assertIs(capture.scopes, scopes_ref)
        self.assertEqual(len(capture.scopes), 1)
        self.assertFalse(capture.closed)

    def test_cli_library_bootstrap_skips_already_bound_config(self) -> None:
        with TemporaryDirectory() as temp:
            root = Path(temp)
            binary = root / "prologue"
            binary.write_text("", encoding="utf-8")
            explore_input = root / "explore.json"
            deployment = root / "deployment.json"
            store = root / "store"
            output = root / "out"
            write_json(deployment, {"acquisition_mode": "full", "physical_devices": [0, 1]})
            write_json(
                explore_input,
                {
                    "framework": "sglang",
                    "model": {"path": "/models/Qwen3-8B", "dtype": "bfloat16"},
                    "configurations": [
                        {
                            "id": "cfg-1",
                            "instances": [
                                {
                                    "id": "serving",
                                    "mode": "null",
                                    "configuration": {
                                        "tp": 2,
                                        "page_size": 16,
                                        "attention_backend": "ascend",
                                        "max_running_requests": 4,
                                        "max_total_tokens": 8192,
                                        "max_prefill_tokens": 512,
                                        "prefill_chunk_tokens": 0,
                                    },
                                }
                            ],
                        }
                    ],
                },
            )
            fake_task = SimpleNamespace(binding=object())
            buf = io.StringIO()
            with (
                patch.object(cli.HostAdapter, "prediction", return_value=fake_task),
                redirect_stdout(buf),
            ):
                rc = cli.main(
                    [
                        "library",
                        "bootstrap",
                        "--input",
                        str(explore_input),
                        "--libraries",
                        str(store),
                        "--deployment",
                        str(deployment),
                        "--output",
                        str(output),
                        "--binary",
                        str(binary),
                        "--timeout",
                        "60",
                        "--budget-seconds",
                        "600",
                        "--attempt-limit",
                        "2",
                    ]
                )
            self.assertEqual(rc, 0)
            payload = json.loads(buf.getvalue())
            self.assertEqual(payload["bootstrapped"], [])
            self.assertEqual(payload["skipped"], ["cfg-1"])

    @unittest.skipUnless(HAS_WORKER_RUNTIME, "requires worker runtime (torch + zmq)")
    def test_distributed_init_watchdog_dumps_diagnostics_and_kills_hung_workers(self) -> None:
        from prologue.integrations.frameworks.sglang.observation.local_runners import SchedulerRunner

        with TemporaryDirectory() as temp:
            out = Path(temp)
            job = {
                "model": {"path": "/models/Qwen3-8B", "dtype": "bfloat16"},
                "configuration": {
                    "tp": 2,
                    "page_size": 16,
                    "attention_backend": "ascend",
                    "max_running_requests": 4,
                    "max_total_tokens": 8192,
                    "max_prefill_tokens": 512,
                    "prefill_chunk_tokens": 0,
                },
                "single_device": False,
                "batches": [{"name": "episode-c1", "cut": "episode", "phase": "episode", "requests": []}],
            }
            runner = SchedulerRunner(job, out)
            self.assertEqual(runner._hook_mode(), "full")

            ctx = multiprocessing.get_context("spawn")
            procs = [
                ctx.Process(target=_hung_worker, args=("", str(runner._faulthandler_log(rank)))) for rank in range(2)
            ]
            for proc in procs:
                proc.start()

            class FakeSpawnContext:
                def __init__(self, processes: list) -> None:
                    self.processes = processes

                def join(self, timeout: float | None = None) -> bool:
                    time.sleep(min(timeout or 0.1, 0.1))
                    return all(not p.is_alive() for p in self.processes)

            try:
                with self.assertRaises(TimeoutError):
                    runner._wait_distributed_init(FakeSpawnContext(procs), world=2, timeout_seconds=0.8)
            finally:
                for proc in procs:
                    if proc.is_alive():
                        proc.kill()
                        proc.join(timeout=2.0)

            self.assertTrue(all(not proc.is_alive() for proc in procs))
            diag_path = out / "init-hang-diagnostic.log"
            self.assertTrue(diag_path.is_file())
            content = diag_path.read_text(encoding="utf-8")
            self.assertIn("Distributed initialization watchdog expired", content)
            self.assertIn("Python faulthandler stack", content)
            self.assertIn("_hung_worker", content)
            self.assertIn("/proc/", content)
            self.assertIn("Local TCP sockets", content)
            self.assertIn("Local Unix/ZMQ sockets", content)

    @unittest.skipUnless(HAS_WORKER_RUNTIME, "requires worker runtime (torch + zmq)")
    def test_scheduler_batch_episode_loop_runs_deterministically_to_pure_idle(self) -> None:
        from prologue.integrations.frameworks.sglang.observation.local_runners import SchedulerBatch

        events: list[str] = []

        class FakeScheduler:
            def __init__(self) -> None:
                self.cur_batch = None
                self.last_batch = None
                self.remaining = 0
                self.ipc_channels = SimpleNamespace(send_to_detokenizer=SimpleNamespace(socket=None))

            def process_input_requests(self, reqs: list) -> None:
                events.append(f"admit:{len(reqs)}")
                self.remaining += len(reqs)

            def get_next_batch_to_run(self):
                if self.remaining > 0:
                    events.append("select:batch")
                    return SimpleNamespace(reqs=["r"])
                events.append("select:none")
                return None

            def run_batch(self, batch):
                events.append("run_batch")
                return SimpleNamespace(next_token_ids=[1])

            def process_batch_result(self, batch, result) -> None:
                events.append("process_result")
                self.remaining -= 1

            def on_idle(self) -> None:
                events.append("on_idle")

            def is_fully_idle(self) -> bool:
                return self.remaining == 0

        scheduler = FakeScheduler()
        observer = SimpleNamespace(aliases={}, recording=lambda: None)
        batch = SchedulerBatch(scheduler, observer, cut_kind="episode", observed=False)
        steps = batch._run_episode_loop([["req-0", "req-1"]])
        self.assertEqual(steps, 2)
        self.assertEqual(
            events,
            [
                "admit:2",
                "select:batch",
                "run_batch",
                "process_result",
                "select:batch",
                "run_batch",
                "process_result",
                "select:none",
                "on_idle",
                "select:none",
                "on_idle",
            ],
        )

    def test_stateless_model_cut_prefers_priming_while_host_and_stateful_keep_replay(self) -> None:
        from prologue.integrations.frameworks.sglang.acquisition.local_recipes import LocalSchedulerBatch

        deployment = {"physical_devices": [0, 1]}
        base_config = {
            "tp": 2,
            "pp": 1,
            "page_size": 16,
            "attention_backend": "ascend",
            "max_running_requests": 4,
            "max_total_tokens": 8192,
            "max_prefill_tokens": 512,
            "prefill_chunk_tokens": 0,
            "mixed_batches": False,
            "prefix_cache": False,
        }
        domain = {
            "parallel": {"tp_rank": 0, "pp_rank": 0, "ep_rank": 0},
            "worker_roles": {"0": {"parallel": {"rank": 0}}, "1": {"parallel": {"rank": 1}}},
            "implementation": {
                "cache": {"disabled": True},
                "scheduling": {"chunked_prefill": False, "mixed_batches": False},
            },
        }
        replay = {"steps": 163, "admissions": [["r1", 0], ["r9", 163]]}
        members = [{"id": "r9", "phase": "prefill", "context_tokens": 0, "new_tokens": 4119}]
        req_row = {"id": "r9", "prompt": [[0, 4119]], "next_token": 0, "output_tokens": 16}

        model_action = {
            "action": "run_batch",
            "domain": domain,
            "condition": {"phase": "prefill"},
            "members": members,
            "preparation": {"replay": replay},
            "native_inputs": {"configuration": base_config, "requests": [req_row], "prior_requests": []},
        }
        batch, _ = LocalSchedulerBatch.cut_spec(model_action, deployment)
        self.assertEqual(batch["cut"], "model")
        self.assertNotIn("replay", batch)
        self.assertEqual(batch["priming"], [])

        # Stateful configs (prefix_cache=True) must keep native replay even on model cuts.
        stateful_action = {
            **model_action,
            "native_inputs": {
                **model_action["native_inputs"],
                "configuration": {**base_config, "prefix_cache": True},
            },
        }
        stateful_batch, _ = LocalSchedulerBatch.cut_spec(stateful_action, deployment)
        self.assertIn("replay", stateful_batch)
        self.assertEqual(stateful_batch["replay"]["steps"], 163)

        # Host cuts keep replay so scheduler state (e.g. new_token_ratio) stays faithful.
        host_action = {**model_action, "action": "segment", "condition": {"owner": "result", "phase": "prefill"}}
        host_batch, _ = LocalSchedulerBatch.cut_spec(host_action, deployment)
        self.assertEqual(host_batch["cut"], "host")
        self.assertIn("replay", host_batch)

    def test_stateless_decode_priming_splits_multi_step_prefill_cohorts(self) -> None:
        deployment = {"physical_devices": [0, 1]}
        config = {
            "tp": 2,
            "pp": 1,
            "page_size": 16,
            "attention_backend": "ascend",
            "max_running_requests": 4,
            "max_total_tokens": 8192,
            "max_prefill_tokens": 512,
            "prefill_chunk_tokens": 0,
            "mixed_batches": False,
            "prefix_cache": False,
        }
        domain = _dense_domain(0)

        def decode_action(specs: list[tuple[str, int, int]]) -> dict:
            members = [
                {"id": rid, "phase": "decode", "context_tokens": prompt + produced - 1, "new_tokens": 1}
                for rid, prompt, produced in specs
            ]
            rows = [
                {"id": rid, "prompt": [[101, prompt]], "next_token": 201, "output_tokens": produced + 4}
                for rid, prompt, produced in specs
            ]
            return {
                "action": "run_batch",
                "domain": domain,
                "condition": {"phase": "decode"},
                "members": members,
                "preparation": {"replay": {"steps": 120, "admissions": []}},
                "native_inputs": {"configuration": config, "requests": rows, "prior_requests": []},
            }

        # p11-var-queue Wave 1: 96 + 160 + 256 == 512 closes step 1, forcing 384 into step 2 with decode_steps=4.
        wave1, _ = LocalSchedulerBatch.cut_spec(
            decode_action([("r1", 96, 5), ("r2", 160, 5), ("r3", 256, 5), ("r4", 384, 5)]),
            deployment,
        )
        self.assertNotIn("replay", wave1)
        self.assertEqual(
            wave1["priming"],
            [
                {"admit": ["r1", "r2", "r3"], "decode_steps": 0},
                {"admit": ["r4"], "decode_steps": 4},
            ],
        )

        # Unaligned 500-token prompt rounds up to 512 paged tokens, splitting [500, 20] even at produced == 1.
        boundary, _ = LocalSchedulerBatch.cut_spec(
            decode_action([("u1", 500, 1), ("u2", 20, 1)]),
            deployment,
        )
        self.assertEqual(
            boundary["priming"],
            [
                {"admit": ["u1"], "decode_steps": 0},
                {"admit": ["u2"], "decode_steps": 0},
            ],
        )

        # Mixed cohorts: PrefillAdder deducts after admitting each req, so [300, 300] (304+304 > 512) share step 1.
        mixed, _ = LocalSchedulerBatch.cut_spec(
            decode_action([("a1", 300, 10), ("a2", 300, 10), ("a3", 300, 10), ("b1", 128, 4)]),
            deployment,
        )
        self.assertEqual(
            mixed["priming"],
            [
                {"admit": ["a1", "a2"], "decode_steps": 0},
                {"admit": ["a3"], "decode_steps": 6},
                {"admit": ["b1"], "decode_steps": 3},
            ],
        )


if __name__ == "__main__":
    unittest.main()
