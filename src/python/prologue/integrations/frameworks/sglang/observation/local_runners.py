"""Run isolated native scheduler, batch or PD receiver cuts."""

import json
import os
import subprocess
import sys
from array import array
from collections.abc import Callable, Iterator, Sequence
from contextlib import AbstractContextManager, ExitStack, contextmanager, nullcontext
from dataclasses import dataclass
from pathlib import Path
from tempfile import TemporaryDirectory
from time import monotonic_ns
from typing import Any

import torch
import zmq

from prologue.common.capture import JsonObject
from prologue.common.io import read_json, write_json

# isort: split
from prologue.integrations.frameworks.sglang.abi.hooks import HookSpec, HookTable
from prologue.integrations.frameworks.sglang.abi.symbols import SYMBOLS, resolve
from prologue.integrations.frameworks.sglang.observation.call_ports import (
    LocalModel,
    NativeCallObservation,
    NativeModelObservation,
)
from prologue.integrations.frameworks.sglang.observation.communications import NativeCommunications
from prologue.integrations.frameworks.sglang.observation.model import ModelScopes
from prologue.integrations.frameworks.sglang.observation.serving import FlowScopes, ServingCuts
from prologue.integrations.frameworks.sglang.observation.timing import NativeHostSamples
from prologue.integrations.frameworks.sglang.observation.window import (
    LocalProbe,
    NativeProfiles,
    activate_device,
    publish_capture,
    publish_facts,
)
from prologue.integrations.frameworks.sglang.observation.worker_layout import NativeWorkerLayout
from prologue.integrations.frameworks.sglang.shared.batches import BatchTensors, RequestSubmissions
from prologue.integrations.frameworks.sglang.shared.configuration import NativeConfiguration
from prologue.integrations.frameworks.sglang.shared.disaggregated_calls import DisaggregatedCalls
from prologue.integrations.frameworks.sglang.shared.layouts import MhaKvLayout

# isort: split
from prologue.integrations.platforms.ascend.runtime.profiling import (
    AscendHostProfile,
    AscendMarkers,
    npu_api,
    scoped_profile,
)
from prologue.integrations.platforms.ascend.spec import ASCEND

StagingCallbacks = tuple[
    Callable[[], AbstractContextManager[None]],
    Callable[[str, torch.Tensor, Sequence[torch.Tensor]], AbstractContextManager[None]],
]
ReceiverBatch = tuple[list[JsonObject], Any, list[list[int]]]


def install_batch_observer(
    probe: "SchedulerBatchObservation | SchedulerBatchHostTiming",
    model: NativeModelObservation | NativeHostSamples,
    scheduler: ServingCuts,
) -> None:
    if probe.model:
        ModelScopes.install_batch_hooks(model)
        if probe.description["worker_count"] > 1:
            model.communications.install()
    else:
        scheduler.install_calls()
    model.request_state.install()


class SchedulerBatchObservation(NativeModelObservation):
    def __init__(self, output: Path, description: JsonObject, *, model: bool) -> None:
        super().__init__(AscendMarkers(), "null")
        self.output, self.description, self.model = output, description, model
        self.aliases, self.routing = {}, None
        self.calls = FlowScopes(self)
        self.communications = NativeCommunications(self)
        self.modules = ModelScopes(self) if model else None

    def install(self) -> None:
        install_batch_observer(self, self, self.calls)
        if self.modules is not None:
            self.modules.install_leaves()

    def staging(self) -> StagingCallbacks:
        return self.tensors.auxiliary, self.communications.local_exchange

    def bind(self, scheduler: Any, layout: NativeWorkerLayout, env: JsonObject) -> None:
        self.scheduler, self.environment = scheduler, env
        self.parallel, self.groups, self.worker_roles = layout.parallel, layout.groups, env["worker_roles"]
        self.tensors.namespace = f"rank/{self.parallel['rank']}/"
        self.kv_layout = layout.kv_layout
        if self.modules is not None:
            self.modules.attach_model(layout.model)
        else:
            self.calls.bind(scheduler)

    @contextmanager
    def recording(self) -> Iterator[None]:
        runtime = self.capture.runtime
        runtime.synchronize()
        with scoped_profile(self.output, self.parallel["rank"]), runtime.window():
            self.active = True
            try:
                yield
            finally:
                self.active = False
        runtime.synchronize()

    def export(self) -> None:
        rank = self.parallel["rank"]
        runtime = self.capture.runtime
        self.communications.bind_returned_operands()
        raw = self.document(self.environment, self.calls.queries)
        write_json(self.output / f"rank-{rank}.json", raw)
        runtime.release()
        publish_facts(self.output, rank, raw, self.output / "sdk", "facts.json")


class SchedulerBatchHostTiming:
    def __init__(self, output: Path, description: JsonObject, *, model: bool) -> None:
        self.output, self.description, self.model = output, description, model
        self.aliases = {}
        self.calls = NativeHostSamples(self.aliases, description, AscendHostProfile)

    def install(self) -> None:
        install_batch_observer(self, self.calls, self.calls)

    def staging(self) -> StagingCallbacks:
        return self.calls.auxiliary, self.calls.local_exchange

    def bind(self, scheduler: Any, layout: NativeWorkerLayout, env: JsonObject) -> None:
        self.scheduler = self.calls.scheduler = scheduler
        self.rank, self.environment = layout.parallel["rank"], env
        if self.model:
            self.calls.attach_model(layout.model)
        else:
            self.calls.bind(scheduler)

    @contextmanager
    def recording(self) -> Iterator[None]:
        self.calls.start(self.scheduler, self.rank, self.output)
        self.calls.enabled = True
        try:
            yield
        finally:
            self.calls.enabled = False

    def export(self) -> None:
        write_json(
            self.output / "host.json", self.calls.document() | {"rank": self.rank, "environment": self.environment}
        )


class SchedulerBatch:
    def __init__(
        self, scheduler: Any, observer: SchedulerBatchObservation | SchedulerBatchHostTiming, *, model: bool,
        observed: bool,
    ) -> None:
        self.scheduler, self.observer = scheduler, observer
        self.aliases, self.model_cut = observer.aliases, model
        self.record = observer.recording if observed else nullcontext
        self.publishes = scheduler.ipc_channels.send_to_detokenizer.socket is not None
        self.preparation = None

    def receive(self, receiver: zmq.Socket | None) -> list[JsonObject]:
        if not self.publishes:
            return []
        if not receiver.poll(5000):
            raise ValueError("native result did not publish a token message to the local receiver")
        message = resolve(SYMBOLS.sock_recv)(receiver)
        return [{"id": rid, "tokens": list(ids), "generated_tokens": count, "finished": reason is not None}
                for rid, ids, count, reason in zip(message.rids, message.output_ids, message.completion_tokens,
                                                   message.finished_reasons, strict=True)]

    def step(
        self, tokens: dict[str, int], receiver: zmq.Socket | None, *, skip_model: bool = False,
    ) -> list[JsonObject] | None:
        scheduler = self.scheduler
        batch = scheduler.cur_batch = scheduler.get_next_batch_to_run()
        if batch is not None:
            return self.advance(batch, tokens, receiver, skip_model=skip_model)

        scheduler.on_idle()
        scheduler.last_batch = None
        return None

    def advance(
        self, batch: Any, tokens: dict[str, int], receiver: zmq.Socket | None, *, skip_model: bool = False,
    ) -> list[JsonObject]:
        scheduler = self.scheduler
        supplied = torch.tensor([tokens[req.rid] for req in batch.reqs], dtype=torch.int64, device=scheduler.device)
        worker = scheduler.model_worker
        forward = worker.forward_batch_generation

        def supply(batch: Any, **kwargs: Any) -> Any:
            if skip_model or not self.model_cut:
                return resolve(SYMBOLS.generation_batch_result)(next_token_ids=supplied)

            # Future model work reads real KV. Let the native forward fill it before publishing the input token.
            output = forward(batch, **kwargs)
            output.next_token_ids.copy_(supplied)
            return output

        with HookTable.scoped(worker, HookSpec("forward_batch_generation", supply, "replace")):
            scheduler.process_batch_result(batch, scheduler.run_batch(batch))
        scheduler.last_batch = batch
        return self.receive(receiver)

    def operands(
        self, rows: Sequence[JsonObject], output_tokens: int | None = None,
    ) -> tuple[dict[str, Any], dict[str, int]]:
        scheduler = self.scheduler
        requests, tokens = {}, {}
        for row in rows:
            identity = row["id"]
            prompt = (token for token, length in row["prompt"] for _ in range(length))
            requests[identity] = RequestSubmissions.tokenized(
                identity, prompt, {"max_new_tokens": row["output_tokens"] if output_tokens is None else output_tokens,
                                   "temperature": 0, "ignore_eos": True},
                scheduler.model_config.vocab_size, scheduler.disaggregation_mode,
            )
            tokens[identity] = row["next_token"]
            self.aliases[identity] = identity

        return requests, tokens

    def warm_cost(self, inputs: JsonObject, receiver: zmq.Socket | None) -> None:
        started = monotonic_ns()
        scheduler = self.scheduler
        allocator, slots = scheduler.token_to_kv_pool_allocator, scheduler.req_to_token_pool
        free = allocator.available_size(), slots.available_size()

        if self.model_cut:

            # Specializations depend on the selected batch, including its membership after native priming.
            ingress, tokens = self.prepare(inputs, receiver)
            batch = self.select(inputs["phase"], ingress)
            warmed = BatchTensors.members(batch)
            self.advance(batch, tokens, receiver)
            batches = 1
        else:
            requests, tokens = self.operands(inputs["requests"], output_tokens=2)
            scheduler.process_input_requests(list(requests.values()))
            warmed, batches = None, 0

        # Finish warmup through native result processing without running unrelated model work.
        productive = True
        while True:
            published = self.step(tokens, receiver, skip_model=True)
            if published is None:
                if scheduler.is_fully_idle():
                    break
                if not productive:
                    raise ValueError("native warmup could not admit or advance its remaining requests")

                # Filtering a full but finished Decode batch can free slots for the following selection.
                productive = False
                continue

            productive = True
            batches += 1

        npu_api().synchronize()
        if not scheduler.flush_cache(empty_cache=False) or (allocator.available_size(), slots.available_size()) != free:
            raise ValueError("native warmup did not restore the original free slots and KV capacity")

        self.preparation = {
            "requests": len(inputs["requests"]),
            "native_batches": batches,
            "free_tokens": free[0],
            "free_slots": free[1],
            "elapsed_ns": monotonic_ns() - started,
        }
        if warmed is not None:
            self.preparation["model_batch"] = warmed

    def prepare_cohort(
        self, cohort: JsonObject, requests: dict[str, Any], tokens: dict[str, int], receiver: zmq.Socket | None,
    ) -> None:
        self.scheduler.process_input_requests([requests[identity] for identity in cohort["admit"]])
        for _ in range(1 + cohort["decode_steps"]):
            self.step(tokens, receiver)

    def replay(
        self, plan: JsonObject, inputs: JsonObject, receiver: zmq.Socket | None,
    ) -> tuple[list[Any], dict[str, int]]:
        requests, tokens = self.operands([*plan["prior_requests"], *inputs["requests"]])
        arrivals = {}
        for identity, step in plan["admissions"]:
            arrivals.setdefault(step, []).append(requests[identity])

        # Empty selections also update native scheduler state. Only the demanded cut contributes evidence.
        for step in range(plan["steps"]):
            if incoming := arrivals.get(step):
                self.scheduler.process_input_requests(incoming)
            self.step(tokens, receiver)
        return arrivals.get(plan["steps"], []), tokens

    def prepare(self, inputs: JsonObject, receiver: zmq.Socket | None) -> tuple[list[Any], dict[str, int]]:
        scheduler = self.scheduler
        if plan := inputs.get("replay"):
            ingress, tokens = self.replay(plan, inputs, receiver)
            if ingress:
                scheduler.process_input_requests(ingress)
            ingress = []
        else:
            requests, tokens = self.operands(inputs["requests"])
            admitted = set()

            for cohort in inputs["priming"]:
                self.prepare_cohort(cohort, requests, tokens, receiver)
                admitted.update(cohort["admit"])

            if inputs["phase"] == "scheduler" and inputs["waiting"]:
                scheduler.process_input_requests([requests[rid] for rid in inputs["waiting"]])
            ingress = [request for identity, request in requests.items() if identity not in admitted]

        return ingress, tokens

    def select(self, phase: str, ingress: list[Any]) -> Any:
        scheduler = self.scheduler
        if phase in {"admission", "prefill", "mixed"}:
            scheduler.process_input_requests(ingress)

        if phase == "admission":
            return None

        batch = scheduler.get_next_batch_to_run()
        scheduler.cur_batch = batch
        return batch

    def observe_host(self, phase: str, ingress: list[Any], result: Any, receiver: zmq.Socket | None) -> JsonObject:
        with self.record():
            if phase == "scheduler":
                queues = self.observer.calls.scheduler_work()["context"]
                batch = self.select(phase, ingress)

                # The serving loop runs the native idle path after a selection without a batch.
                if batch is None:
                    self.scheduler.on_idle()

                return {"phase": phase, "queues": queues, "selected": [req.rid for req in batch.reqs] if batch else []}

            batch = self.select(phase, ingress)
            if phase == "admission":
                return {"phase": phase, "waiting": [req.rid for req in self.scheduler.waiting_queue]}
            if phase == "idle":
                return {"phase": phase, "members": []}
            if phase == "selection":
                return {"phase": phase, "selected": [req.rid for req in batch.reqs] if batch is not None else []}

            members = BatchTensors.members(batch)
            self.scheduler.process_batch_result(batch, result)

        return {"phase": phase, "members": members, "effects": self.observer.calls.completed(batch.reqs),
                "publication": self.receive(receiver)}

    def observe_model(self, phase: str, ingress: list[Any]) -> JsonObject:
        scheduler = self.scheduler
        batch = self.select(phase, ingress)
        members = BatchTensors.members(batch)

        with self.record():
            output = scheduler.run_batch(batch)

        # Both adapter checks run after profiling. The next native iteration reads its tokens from these request slots.
        tokens = output.next_token_ids
        relay = scheduler.future_map.output_tokens_buf[batch.req_pool_indices]
        return {"phase": phase, "members": members, "output": {"tokens": tokens.tolist(), "relayed": relay.tolist(),
                "dtype": str(tokens.dtype), "device": tokens.device.type}}

    def observe(self, ports: Any, batch_input: JsonObject | None = None, *, warm_cost: bool = False) -> JsonObject:
        scheduler = self.scheduler
        with ExitStack() as stack:
            stack.enter_context(resolve(SYMBOLS.dynamic_grad_mode)())
            scheduler.schedule_stream = scheduler.device_module.Stream(priority=0)
            stack.enter_context(scheduler.device_module.StreamContext(scheduler.schedule_stream))
            phase, ingress, result, receiver = "idle", [], None, None

            if batch_input is not None:
                phase = batch_input["phase"]
                warm = warm_cost and batch_input["requests"] and phase != "admission"
                needs_output = phase in {"prefill", "mixed"} and not self.model_cut
                prepares_requests = bool(batch_input.get("priming") or batch_input.get("replay"))
                if self.publishes and (warm or prepares_requests or needs_output):
                    ctx = stack.enter_context(zmq.Context())
                    receiver = stack.enter_context(ctx.socket(zmq.PULL))
                    receiver.bind(ports.tokenizer_ipc_name)

                if warm:
                    self.warm_cost(batch_input, receiver)
                ingress, tokens = self.prepare(batch_input, receiver)

                if not self.model_cut and phase in {"prefill", "decode", "mixed"}:
                    result = resolve(SYMBOLS.generation_batch_result)(next_token_ids=torch.tensor(
                        [tokens[request["id"]] for request in batch_input["requests"]],
                        dtype=torch.int64, device=scheduler.device,
                    ))

            if self.model_cut:
                return self.observe_model(phase, ingress)
            return self.observe_host(phase, ingress, result, receiver)


class SchedulerRunner(LocalProbe):
    def __init__(self, job: JsonObject, output: Path) -> None:
        self.model = job["model"]
        self.configuration = NativeConfiguration(job["configuration"])
        self.batch = job.get("batch")
        self.staged = self.configuration.tp > 1 and job["single_device"]
        self.output = output

    def prepare_pools(self, scheduler: Any, args: Any) -> JsonObject:
        one_batch = resolve(SYMBOLS.one_batch)

        # The control loop starts with empty request and KV pools after one real native forward in each phase.
        runner = scheduler.tp_worker.model_runner
        reqs = one_batch.prepare_synthetic_inputs_for_latency_test(1, 1, [[0]])
        tokens, _, batch = one_batch.extend(reqs, runner)
        one_batch.decode(tokens, batch, runner)
        one_batch.synchronize(runner.device)

        if not scheduler.flush_cache(empty_cache=False):
            raise ValueError("native scheduler refused to reset its idle pools after the local warmup")
        one_batch.synchronize(runner.device)

        allocator, slots = scheduler.token_to_kv_pool_allocator, scheduler.req_to_token_pool
        readback = {
            "logical_kv": "empty_after_native_flush", "free_tokens": allocator.available_size(),
            "free_slots": slots.available_size(),
            "workspace": {"prefill_tokens": [len(req.origin_input_ids) for req in batch.reqs], "decode_steps": 1,
                          "device_drained": True, "device_cache_emptied": False},
        }
        settings = {key: getattr(args, key) for key in self.configuration.settings()
                    if key not in {"prefill_chunk_tokens", "microbatch_requests"}}
        settings["prefill_chunk_tokens"] = scheduler.chunked_prefill_size or 0

        if "microbatch_requests" in self.configuration.settings():
            settings["microbatch_requests"] = args.pp_max_micro_batch_size
        return {
            "capacity": BatchTensors.capacity(allocator, slots),
            "configured_settings": settings,
            "initial_state": readback,
        }

    def _init_runtime(
        self, rank: int, args: Any, ports: Any, host_timing: bool,
    ) -> tuple[Any, SchedulerBatchObservation | SchedulerBatchHostTiming, Path, bool, int]:
        world = self.configuration.tp
        directory = self.output if world == 1 else self.output / "workers" / str(rank)
        (directory / "runtime").mkdir(parents=True, exist_ok=True)
        os.environ["PROLOGUE_NATIVE_RUNTIME_DIR"] = str(directory / "runtime")
        device = activate_device(rank, world, self.staged)

        model_cut = self.batch is not None and self.batch["cut"] == "model"
        description = {"mode": "null", "rank_offset": 0, "pp_size": args.pp_size, "ep_size": args.ep_size,
                       "worker_count": world, "instance_directory": str(self.output)}
        probe = SchedulerBatchHostTiming if host_timing else SchedulerBatchObservation
        observer = probe(directory, description, model=model_cut)
        started = monotonic_ns()

        if self.staged:
            from prologue.integrations.frameworks.sglang.observation.staging import ShardTransport

            ShardTransport.world(world, rank, (self.output / "rendezvous").as_uri())
            ShardTransport(self.output, *observer.staging()).install(description)

        observer.install()

        # Upstream applies all hooks for a target once. Install observation and transport together before model loading.
        HookTable.apply()
        scheduler = resolve(SYMBOLS.scheduler)(args, ports, gpu_id=device, tp_rank=rank, moe_ep_rank=0,
                              pp_rank=0, attn_cp_rank=0, moe_dp_rank=0, dp_rank=None)
        return scheduler, observer, directory, model_cut, started

    def _build_batch(self, scheduler: Any, observer: Any, revision: str, args: Any, directory: Path) -> list[int]:
        runner = scheduler.tp_worker.model_runner
        layout = NativeWorkerLayout(runner, revision, 0)
        layout.pools(scheduler, args)
        modules = dict(runner.model.named_modules())
        _, experts = ModelScopes.expert_structure(modules)

        roles = layout.roles(ModelScopes.selected(modules), experts, ()).document(None)
        environment = layout.environment(scheduler, roles["workers"], AscendMarkers.environment())
        write_json(directory / "binding.json", self.prepare_pools(scheduler, args))
        observer.bind(scheduler, layout, environment)
        return roles["observed_roles"]

    def _record_window(
        self, scheduler: Any, observer: Any, rank: int, ports: Any, directory: Path,
        model_cut: bool, observed: list[int], host_timing: bool,
    ) -> tuple[list[int], SchedulerBatch]:
        import torch.distributed as distributed

        world = self.configuration.tp
        get_world_group = resolve(SYMBOLS.get_world_group)
        if world > 1 and self.batch is not None:
            observed = self.batch.get("peer_ranks", [self.batch["rank"]])
            if "peer_ranks" in self.batch and self.staged:
                raise ValueError("peer service requires simultaneous observation on distinct physical devices")

        for window in NativeProfiles.windows(self.output, observed, self.staged, 1):
            selected = rank in window.observed
            if world > 1:
                distributed.barrier(group=get_world_group().cpu_group)

            cut = SchedulerBatch(scheduler, observer, model=model_cut, observed=selected)
            boundary = cut.observe(ports, self.batch, warm_cost=host_timing)
            if selected:
                observer.export()
                write_json(directory / "boundary.json", boundary)

            if world > 1:
                distributed.barrier(group=get_world_group().cpu_group)
        return observed, cut

    def worker(self, rank: int, revision: str, args: Any, ports: Any, host_timing: bool) -> None:
        scheduler, observer, directory, model_cut, started = self._init_runtime(rank, args, ports, host_timing)
        initialized = monotonic_ns()
        parallel_state = resolve(SYMBOLS.parallel_state)
        try:
            observed = self._build_batch(scheduler, observer, revision, args, directory)
            prepared = monotonic_ns()
            observed, cut = self._record_window(scheduler, observer, rank, ports, directory,
                                                model_cut, observed, host_timing)
        finally:
            scheduler.release_host_resources()
            parallel_state.destroy_model_parallel()
            parallel_state.destroy_distributed_environment()

        self._write_record(directory, rank, revision, observed, host_timing, started, initialized, prepared, cut)

    @staticmethod
    def _write_record(
        directory: Path, rank: int, revision: str, observed: list[int], host_timing: bool,
        started: int, initialized: int, prepared: int, cut: SchedulerBatch,
    ) -> None:
        publish_capture(
            directory,
            revision,
            1,
            rank=rank,
            observed=rank in observed,
            binding='binding.json',
            boundary='boundary.json',
            **({'host': 'host.json'} if host_timing else {'facts': 'facts.json'}),
            initialization_ns=initialized - started,
            preparation_and_readback_ns=prepared - initialized,
            capture_and_export_ns=monotonic_ns() - prepared,
            **({'timing_warmup': cut.preparation} if cut.preparation is not None else {}),
        )

    def run(self, revision: str, *, host_timing: bool = False) -> None:
        one_batch = resolve(SYMBOLS.one_batch)
        from torch.multiprocessing import spawn

        args = self.runner_args(one_batch, self.configuration, self.model)
        ports = one_batch.PortArgs.init_new(args)
        world = self.configuration.tp
        inputs = (revision, args, ports, host_timing)

        if world == 1:
            self.worker(0, *inputs)
            return

        # Every rank receives the same native group and ports, including peers that only supply operands.
        spawn(self.worker, args=inputs, nprocs=world, join=True)
        paths = {str(rank): f"workers/{rank}" for rank in range(world)}
        workers = {rank: path for rank, path in paths.items()
                   if json.loads((self.output / path / "capture.json").read_bytes())["observed"]}
        self.publish(
            revision, world,
            workers=workers,
            native_participants=list(range(world)),
        )


@dataclass(frozen=True, slots=True)
class ReceiverScheduler:
    server_args: object
    enable_hisparse: bool = False


class ReceiverPools:
    def __init__(self, job: JsonObject) -> None:
        DecodePreallocQueue = resolve(SYMBOLS.decode_prealloc_queue)
        ChunkCache = resolve(SYMBOLS.chunk_cache)

        domain, cap = job["domain"], job["capacity"]
        impl = domain["implementation"]
        page = cap["page_size"]
        size = cap["kv_pages"] * page
        loaded = LocalModel(domain, page, disaggregation_mode="decode",
                            disaggregation_transfer_backend=ASCEND.pd_transfer, disable_radix_cache=True)
        settings, self.model = loaded.args, loaded.config

        if not loaded.matches:
            model = loaded.document
            differences = [key for key in model.keys() | impl["model"].keys()
                           if model.get(key) != impl["model"].get(key)]
            raise ValueError(f"receiver model mismatch: fields {sorted(differences)}, dtype {self.model.dtype}")

        layout = MhaKvLayout.read(domain["kv_layout"])
        dtype = getattr(torch, layout.dtype.removeprefix("torch."))
        width = dtype.itemsize * layout.head_num
        self.kv = resolve(SYMBOLS.mha_pool)(size, page, dtype, layout.head_num, layout.key_token_bytes // width,
                                      layout.end_layer - layout.start_layer, ASCEND.device_type, False,
                                      v_head_dim=layout.value_token_bytes // width,
                                      start_layer=layout.start_layer, end_layer=layout.end_layer)

        self.allocator = resolve(SYMBOLS.paged_allocator)(
            size, page, torch.int64, ASCEND.device_type, self.kv, False
        )

        # The batch is already admitted. Preparation only sees the native table's total row count.
        self.slots = resolve(SYMBOLS.decode_req_to_token_pool)(
            cap["slot_capacity"], cap["sequence_capacity"], ASCEND.device_type, False, 0
        )
        self.cache = ChunkCache(resolve(SYMBOLS.cache_init_params)(True, self.slots, self.allocator, page))

        # Bind the production reservation operation without starting its transport queue or a remote scheduler.
        self.reserve = DecodePreallocQueue.__new__(DecodePreallocQueue)
        self.reserve.scheduler = ReceiverScheduler(settings)
        self.reserve.req_to_token_pool = self.slots
        self.reserve.token_to_kv_pool_allocator = self.allocator
        self.reserve.token_to_kv_pool = self.kv

    def batch(self, members: Sequence[JsonObject]) -> tuple[Any, list[list[int]]]:
        Req = resolve(SYMBOLS.req)
        ScheduleBatch = resolve(SYMBOLS.schedule_batch)
        SamplingParams = resolve(SYMBOLS.sampling_params)
        SpeculativeAlgorithm = resolve(SYMBOLS.speculative_algorithm)

        requests, locations = [], []
        for i, member in enumerate(members, start=1):
            ids = array("q", (n % self.model.vocab_size for n in range(member["new_tokens"])))
            request = Req(member["id"], "", ids, SamplingParams(temperature=0, max_new_tokens=2))
            loc = self.reserve._pre_alloc(request)

            # KV delivery precedes this cut. Seed distinct real bytes so the final table can be checked by a consumer.
            self.kv.k_buffer.flatten(1, 2).index_fill_(1, loc, i)
            self.kv.v_buffer.flatten(1, 2).index_fill_(1, loc, -i)
            request.output_ids.append(ids[-1])
            request.init_next_round_input(self.cache)
            request.set_extend_range(len(request.prefix_indices), request.kv_committed_len)
            requests.append(request)
            locations.append(loc.tolist())

        batch = ScheduleBatch.init_new(requests, self.slots, self.allocator, self.cache, self.model,
                                       False, SpeculativeAlgorithm.NONE)
        return batch, locations

    def readable(self, batch: Any, locations: list[list[int]]) -> bool:
        flat = [loc for row in locations for loc in row]
        if batch.out_cache_loc.tolist() != flat or min(flat) <= 0 or len(set(flat)) != len(flat):
            return False
        for tag, loc in enumerate(batch.out_cache_loc.split([len(row) for row in locations]), start=1):
            for buffer, value in ((self.kv.k_buffer, tag), (self.kv.v_buffer, -tag)):
                if not (buffer.flatten(1, 2).index_select(1, loc) == value).all().item():
                    return False
        return True


class PrebuiltRunner(LocalProbe):
    def __init__(self, job: JsonObject, output: Path) -> None:
        super().__init__(job, output)
        self.rank = job["rank"]

    @staticmethod
    def prepare(cuts: ServingCuts, batches: Sequence[ReceiverBatch]) -> None:
        ScheduleBatch = resolve(SYMBOLS.schedule_batch)
        operation = DisaggregatedCalls(cuts)
        for _, batch, _ in batches:
            operation.prepare(ScheduleBatch.prepare_for_prebuilt, batch)

    @staticmethod
    def finish_device() -> None:
        finished = npu_api().Event()
        finished.record()
        finished.synchronize()

    def observe_structure(
        self, markers: AscendMarkers, batches: Sequence[ReceiverBatch], aliases: dict[str, str],
        environment: JsonObject,
    ) -> tuple[JsonObject, list[JsonObject]]:
        owner = NativeCallObservation(markers, "decode")
        owner.active = True
        owner.parallel = environment["parallel"]
        owner.aliases = aliases
        cuts = FlowScopes(owner)

        with scoped_profile(self.output, self.rank), markers.window():
            self.prepare(cuts, batches)

        self.finish_device()
        raw = owner.document(environment, cuts.queries)
        observed = [scope.pop("page_table") for scope in raw["scopes"] if "page_table" in scope]
        write_json(self.output / f"rank-{self.rank}.json", raw)
        markers.release()
        return raw, observed

    def observe_host(self, batches: Sequence[ReceiverBatch], aliases: dict[str, str], environment: JsonObject) -> None:
        profile = AscendHostProfile
        description = {"mode": "decode", "rank_offset": self.rank, "ep_size": 1, "pp_size": 1}
        cuts = NativeHostSamples(aliases, description, profile)
        cuts.rank = self.rank
        cuts.profile = profile(self.output)
        cuts.profile.start()
        cuts.enabled = True
        try:
            self.prepare(cuts, batches)
        finally:
            cuts.enabled = False
            host = cuts.document()

        self.finish_device()
        write_json(self.output / "host.json", host | {"rank": self.rank, "environment": environment})

    def readback(
        self, pools: ReceiverPools, batches: Sequence[ReceiverBatch], observed: list[JsonObject] | None,
    ) -> None:
        rows = []
        readback = observed if observed is not None else [None] * len(batches)
        for (members, batch, locations), captured in zip(batches, readback, strict=True):
            slots = batch.req_pool_indices.tolist()
            writes, offset = [], 0
            if captured is None:
                for slot, locations_row in zip(slots, locations, strict=True):
                    end = offset + len(locations_row)
                    writes.append({"slot": slot, "source": [0, len(locations_row)], "target": [offset, end]})
                    offset = end
            else:
                writes = captured["writes"]

            rows.append({"members": members, "request_slots": slots,
                         "parameters": BatchTensors.parameters(batch, batch.extend_num_tokens),
                         "writes": writes, "verified_kv": pools.readable(batch, locations),
                         "completion": "device_event_synchronized_before_consumer_read"})

        write_json(self.output / "receiver.json", {"rows": rows})

    def run(self, revision: str, *, host_timing: bool = False) -> None:
        ScheduleBatch = resolve(SYMBOLS.schedule_batch)

        started = monotonic_ns()
        # Publish the runtime directory before the first allocation so queue lifecycle records survive warmup.
        markers = AscendMarkers()
        activate_device(0, 1, staged=False)
        pools = ReceiverPools(self.job)
        initialized = monotonic_ns()
        warmup, _ = pools.batch(self.job["batches"][0])
        ScheduleBatch.prepare_for_prebuilt(warmup)
        AscendMarkers.synchronize()
        pools.allocator.clear()
        pools.slots.clear()
        warmed = monotonic_ns()
        batches = [(members, *pools.batch(members)) for members in self.job["batches"]]
        aliases = {m["id"]: m["id"] for members, _, _ in batches for m in members}
        parallel = {**self.job["domain"]["parallel"], "rank": self.rank}
        environment = {**self.job["domain"], **markers.environment(), "parallel": parallel}
        markers.synchronize()

        if host_timing:
            self.observe_host(batches, aliases, environment)
            observed, raw = None, None
        else:
            raw, observed = self.observe_structure(markers, batches, aliases, environment)
        self.readback(pools, batches, observed)

        exporting = monotonic_ns()
        if raw is not None:
            publish_facts(self.output, self.rank, raw, self.output / "sdk", "facts.json")

        self.publish(
            revision, 0, rank=self.rank, boundary="receiver.json",
            **({"facts": "facts.json"} if raw is not None else {"host": "host.json"}),
            initialization_ns=initialized - started,
            warmup_ns=warmed - initialized,
            capture_ns=exporting - warmed,
            postprocessing_ns=monotonic_ns() - exporting,
        )


class WorkerProbes:
    def __init__(self, revision: str) -> None:
        self.revision = revision

    def run(self, request: Path, output: Path, mode: str) -> JsonObject:
        subprocess.run([sys.executable, "-m", "prologue.workers.capture", "capture", "--input", str(request),
                        "--output", str(output), mode], check=True)
        manifest = read_json(output / "capture.json")
        return manifest

    def pair(
        self, request: Path, output: Path, structure: str = "--local-worker", timing: str = "--local-host",
    ) -> None:
        modes = {"structure": structure, "timing": timing}

        # Separate processes keep structure instrumentation outside the CPU service measurement.
        starts = sum(self.run(request, output / name, mode)["model_runner_starts"] for name, mode in modes.items())
        publish_capture(output, self.revision, starts, probes={name: name for name in modes})

    def calibration(self, job: JsonObject, output: Path) -> None:
        cuts = job.pop("calibration")
        output.mkdir(parents=True, exist_ok=True)
        with TemporaryDirectory(dir=output) as temporary:
            request = Path(temporary) / "job.json"
            write_json(request, job)
            primary = self.run(request, output, "--local-worker")
            paths = {}

            for name, batch in cuts.items():
                paths[name] = f"calibration/{name}"
                write_json(request, job | {"batch": batch})
                measured = self.run(request, output / paths[name], "--local-host-pair")
                primary["model_runner_starts"] += measured["model_runner_starts"]

        write_json(output / "capture.json", primary | {"calibration": paths})
