"""Observe live scheduler, model and CPU timing at the native serving boundaries."""

import threading
import time
from collections.abc import Callable, Iterable, Iterator, Sequence
from contextlib import contextmanager
from dataclasses import dataclass
from functools import partial, update_wrapper
from pathlib import Path
from typing import TYPE_CHECKING, Any

from prologue.common.capture import JsonObject
from prologue.common.io import read_json, write_json
from prologue.integrations.frameworks.sglang.abi.hooks import HookTable
from prologue.integrations.frameworks.sglang.abi.symbols import SYMBOLS, image_revision
from prologue.integrations.frameworks.sglang.observation.call_ports import NativeModelObservation
from prologue.integrations.frameworks.sglang.observation.communications import (
    NativeCommunications,
)
from prologue.integrations.frameworks.sglang.observation.experts import ExpertScopes, NativeContent, NativeExpertRoutes
from prologue.integrations.frameworks.sglang.observation.kv_scopes import NativeKvScopes
from prologue.integrations.frameworks.sglang.observation.model import ModelScopes
from prologue.integrations.frameworks.sglang.observation.pipeline import PipelineScopes
from prologue.integrations.frameworks.sglang.observation.primitives import ObservationMode
from prologue.integrations.frameworks.sglang.observation.serving import FlowScopes
from prologue.integrations.frameworks.sglang.observation.timing import received_requests
from prologue.integrations.frameworks.sglang.observation.window import NativeProfiles, ObservationWindow
from prologue.integrations.frameworks.sglang.observation.worker_layout import NativeWorkerLayout
from prologue.integrations.frameworks.sglang.shared.resources import PoolCoordinates
from prologue.integrations.frameworks.sglang.shared.transport import MetadataTransfers, PipelineABI
from prologue.integrations.platforms.ascend.runtime.profiling import AscendMarkers

if TYPE_CHECKING:
    import torch

    from prologue.integrations.frameworks.sglang.observation.staging import ShardTransport


class SGLangObservation(NativeModelObservation):
    def __init__(self, description: dict[str, Any], markers: AscendMarkers) -> None:
        self.description = description
        self.framework_revision = image_revision()
        self.directory = Path(description["output"])
        self.kv_pools = self.directory / "kv-pools"
        self.window = ObservationWindow(self.directory, description)
        resource_trace = ObservationMode(description["observation_mode"]) == ObservationMode.RESOURCE_TRACE
        super().__init__(markers, description["mode"], resource_trace=resource_trace)
        self.content = NativeContent(description, self.tensors.auxiliary)
        self.aliases = self.content.aliases

        if resource_trace:
            self.resource_history = NativeResourceHistory(self)
        self.modules = ModelScopes(self)
        self.parallel = {}
        self.routing = None

        if "ep" in description["serving_input"]["configuration"]:
            self.routing = NativeExpertRoutes(
                description,
                self.content.execution_aliases,
                metadata=self.tensors.metadata,
                auxiliary=self.tensors.auxiliary,
            )

    @property
    def protocol_enabled(self) -> bool:

        # Nonrepresentative workers still supply protocol evidence until the source group drains.
        return self.window.phase == "source" and not self.window.drained

    def load_model(self, original: Any, runner: Any) -> Any:
        result = original(runner)
        self.content.content.check_vocabulary(runner.model_config.vocab_size)
        self.worker = NativeWorkerLayout(runner, self.framework_revision, self.description["rank_offset"])
        self.parallel, self.groups = self.worker.parallel, self.worker.groups
        self.implementation = self.worker.implementation
        self.tensors.namespace = f"rank/{self.parallel['rank']}/"
        self.modules.attach_model(runner.model)

        if self.routing is not None:
            self.routing.configure(
                self.modules.experts, self.modules.expert_layers, runner.model_config.hf_config.num_hidden_layers
            )
            self.experts = ExpertScopes(self, self.modules.experts)

        return result

    def prepare_roles(self) -> None:

        # All model stages are initialized together; a later scheduler request cannot run a world collective.
        sites = set(self.modules.bindings)
        if self.routing is not None:
            sites.update(self.experts.sites)

        conditions = (
            () if self.routing is None else self.routing.geometry.observation_conditions(self.routing.input["requests"])
        )
        self.roles = self.worker.roles(sites, self.modules.expert_layers, conditions)

        self.content.configure(self.roles.workers)

    def plan_roles(self) -> list[int]:
        peers = None
        if self.description["mode"] != "null":
            from prologue.integrations.frameworks.sglang.shared.disaggregated_calls import PdPeerBindings

            workers = {}
            for path in self.kv_pools.glob("*.json"):
                worker = read_json(path)
                workers[worker["parallel"]["rank"]] = worker

            peers = PdPeerBindings(workers)

        # The shared warmup barrier already published every endpoint; final selection needs no native collective.
        plan = self.roles.document(peers)
        self.worker_roles = plan["workers"]
        if self.description["observe_all_workers"]:
            plan["observed_roles"] = self.description["native_participants"]

        if self.parallel["pp_rank"] == 0 and self.parallel["tp_rank"] == 0:
            write_json(Path(self.description["instance_directory"]) / "role-plan.json", plan, indent=2)
        return plan["observed_roles"]

    def request(self, original: Any, scheduler: Any, request: Any) -> Any:
        self.window.begin(request.rid)
        if self.window.phase == "source" and self.selected and not self.active:
            self.window_scope = self.capture.runtime.window()
            self.window_scope.__enter__()
            self.active = True
            if self.resource_history is not None:
                self.resource_history.begin()

        return original(scheduler, request)

    def receive(self, original: Any, receiver: Any, *, ingress: bool = False) -> Any:
        attempt = None
        if (ingress and self.resource_history is not None and self.selected
                and receiver.ps.pp_rank == 0 and receiver.ps.attn_tp_rank == 0 and receiver.ps.attn_cp_rank == 0):

            # The first source pull precedes profiler activation; warmup requests have no source identities.
            context = self.calls.scheduler_work()["context"] if self.window.phase in (None, "source") else None
            attempt = {"context": context, "begin_raw_ns": time.clock_gettime_ns(time.CLOCK_MONOTONIC_RAW)}

        requests = original(receiver)
        received_ns = time.clock_gettime_ns(time.CLOCK_MONOTONIC_RAW)
        if ingress and receiver.ps.pp_rank != 0:
            return requests

        identities = [request.rid for request in received_requests(requests)]
        if attempt is not None:
            attempt["message_count"] = len(requests or ())
        self.window.receive(identities, received_ns, ingress=ingress, attempt=attempt)
        return requests

    def can_flush(self) -> bool:
        if not self.scheduler.is_fully_idle() or PipelineABI.pending_model_sends(self.scheduler):
            return False

        # Input dispatch may be mid-pipeline round; only on_idle closes the observed control flow.
        return self.window.phase is None or self.window.drained

    def flush_wrapper(
        self, original: Any, wrapper: Any, *, flush_cache: Any, is_fully_idle: Any, ipc_channels: Any
    ) -> None:
        self.scheduler = flush_cache.__self__
        original(wrapper, flush_cache=flush_cache, is_fully_idle=self.can_flush, ipc_channels=ipc_channels)

    def drain(self, scheduler: Any) -> None:
        if PipelineABI.pending_model_sends(scheduler):
            return
        if not scheduler.is_fully_idle() or self.capture.current.get() != 0:
            return

        self.window.group_idle(self.parallel["rank"])
        if not self.window.inputs_complete() or self.window.drained:
            return

        # Drain the observed device tails before native flush changes logical KV state.
        self.capture.runtime.synchronize()
        if self.active:
            self.window_scope.__exit__(None, None, None)
            self.active = False
            if self.resource_history is not None:
                self.resource_history.close()

        self.window.drain(self.parallel["rank"])

    def flush(self, original: Any, scheduler: Any, empty_cache: bool = True) -> Any:
        result = original(scheduler, empty_cache=False)
        if result and self.window.drained:
            registration = self.kv_transfers.registration()
            if registration is not None:

                # Every endpoint supplies layout evidence even when its computation is represented by another worker.
                write_json(self.kv_pools / f"{self.parallel['rank']}.json", {
                    "mode": self.description["mode"], "parallel": self.parallel, "layout": self.kv_layout.document(),
                    "page_size": self.implementation["page_size"], "registration": registration,
                })

            if self.window.phase == "source" and self.selected:
                self.active = False
                self.communications.bind_returned_operands()
                recording = self.document({
                    **self.worker.environment(scheduler, self.worker_roles, self.capture.runtime.environment()),
                    "initial_state": {"logical_kv": "empty_after_native_flush", "workspace": "uniform_native_warmup"},
                    "closure": {"native_idle": True, "device_drained": True, "pending_native_transfers": 0},
                }, self.calls.queries)
                recording["request_receipts"] = self.window.receipts
                recording["request_receive_rounds"] = self.window.receive_rounds
                recording["request_ingress"] = self.window.ingress
                recording["protocol_states"] = self.kv_transfers.states
                recording["reservation_receipts"] = self.kv_transfers.receipts
                recording["kv_session"] = None if registration is None else registration["session"]
                recording["kv_endpoint"] = None if registration is None else registration["control_endpoint"]

                if registration is not None and self.description["local_shards"]:
                    recording["kv_pool_directory"] = str(self.kv_pools.relative_to(self.directory))
                if self.resource_history is not None:
                    recording["request_input_attempts"] = self.window.input_attempts
                    recording["action_values"] = self.action_values
                    write_json(
                        self.directory / "resources" / f"rank-{self.parallel['rank']}.json",
                        self.resource_history.document(),
                    )

                write_json(self.directory / f"rank-{self.parallel['rank']}.json", recording)

            self.window.prepared_phase = self.window.phase

        return result

    def idle(self, original: Any, scheduler: Any) -> Any:
        if scheduler.is_fully_idle():
            self.drain(scheduler)
            if self.window.prepared_phase is not None:
                self.window.complete(self.parallel["rank"], scheduler.idle_sleeper is not None)
        return original(scheduler)

    def install(self, device_api: Any, shard_transport: "type[ShardTransport] | None") -> None:
        receiver = SYMBOLS.scheduler_request_receiver
        HookTable.group({
            SYMBOLS.model_runner_load_model: self.load_model,
            SYMBOLS.scheduler_handle_generate_request: self.request,
            f"{receiver}.recv_requests": self.receive,
            f"{receiver}._pull_raw_reqs": partial(self.receive, ingress=True),
            SYMBOLS.scheduler_flush_cache: self.flush,
            SYMBOLS.scheduler_on_idle: self.idle,
            SYMBOLS.scheduler_flush_wrapper_init: self.flush_wrapper,
        }).install()
        ModelScopes.install_batch_hooks(self)
        self.modules.install_leaves()
        self.request_state.install()
        self.calls = FlowScopes(self)
        self.communications = NativeCommunications(self)

        if shard_transport is not None:

            # CPU protocol observers must see the original device operand, before staging changes its device.
            shard_transport(self.directory, self.tensors.auxiliary, self.communications.local_exchange).install(
                self.description
            )

        profiles = NativeProfiles(self)
        profiles.install()

        # Keep metadata timing inside the device dispatch hooks and outside the caller's template work.
        MetadataTransfers(self.calls, profiles.protocol).install()
        self.communications.install()
        self.kv_transfers = NativeKvScopes(self.calls, self)
        self.kv_transfers.install()
        self.calls.install()

        if self.description["pp_size"] > 1:
            self.pipeline = PipelineScopes(self)
            self.pipeline.install(device_api)

        self.content.install()
        if self.routing is not None:
            self.routing.install()


@dataclass
class IndexValues:
    tensor: object
    offset: int

    def document(self) -> list[int]:
        return [PoolCoordinates.logical(int(value), self.offset) for value in self.tensor.tolist()]


class NativeResourceHistory:
    def __init__(self, observation: SGLangObservation) -> None:
        self.observation = observation
        self.events = []
        self.reads = []
        self.bindings = []
        self.initial = None
        self.final = None
        self.fields = {}
        self.state_events = []
        self.state_free = {}

    @property
    def enabled(self) -> bool:
        return self.observation.active and self.observation.selected

    def indices(self, values: "torch.Tensor | None", offset: int) -> IndexValues | None:
        if values is None:
            return None

        # Freeze mutable device views asynchronously; CPU materialization happens only after the window drains.
        with self.observation.tensors.metadata():
            return IndexValues(values.detach().clone(), offset)

    @staticmethod
    def node(value: Any) -> int | None:
        return None if value is None else value.id

    def available(self) -> dict[str, int]:

        # Diagnostic snapshots call the original readers, never the hooks for real control observations.
        return {name: int(original()) // unit for name, (original, unit) in self.capacity_readers.items()}

    def begin(self) -> None:
        self.initial = {
            "page_size": self.page_size,
            "page_capacity": self.allocator.size // self.page_size,
            "free_slots": [PoolCoordinates.logical(int(slot)) for slot in self.slots.free_slots],
            "free_pages": self.indices(self.allocator.free_pages, 1),
            "released_pages": self.indices(self.allocator.release_pages, 1),
            "available": self.available(),
            "state_slots": {
                field: {"capacity": pool.size, "free": list(pool.free_slots)} for field, pool in self.fields.items()
            },
        }

    def wrap(self, owner: Any, method: str, hook: Callable[..., Any], *bound: object) -> Callable[..., Any]:
        original = getattr(owner, method)

        def observed(*args: Any, **kwargs: Any) -> Any:
            if self.enabled:
                return hook(*bound, original, *args, **kwargs)
            return original(*args, **kwargs)

        setattr(owner, method, update_wrapper(observed, original))
        return original

    def bind_field(self, field: str, allocator: Any) -> None:
        self.fields[field] = allocator
        operation = {"kind": "state_slots", "field": field, "operation": "available"}
        self.wrap(allocator, "available_size", self.read_capacity, operation, 1)
        for name, operation in (("alloc", "allocate"), ("free", "release")):
            self.wrap(allocator, name, self.state_operation, field, operation)

    def state_operation(self, field: str, operation: str, original: Callable[..., Any], *args: Any) -> Any:
        record = {"field": field, "operation": operation}
        if operation == "release":
            record["slot"], = args
        self.state_events.append(record)
        record["begin_raw_ns"] = time.clock_gettime_ns(time.CLOCK_MONOTONIC_RAW)
        result = original(*args)
        record["end_raw_ns"] = time.clock_gettime_ns(time.CLOCK_MONOTONIC_RAW)
        if operation == "allocate":
            record["slot"] = result
        return result

    def state_binding(self, field: str, request: Any, slot: int) -> None:
        if self.enabled:
            self.state_events.append(
                {
                    "field": field,
                    "operation": "bind",
                    "request": self.observation.content.aliases[request.rid],
                    "slot": slot,
                }
            )

    def batch(self, scope: int, batch: Any) -> None:
        if not self.enabled:
            return

        # Read the table consumed by attention, including cached prefixes, rather than replaying allocator results.
        with self.observation.tensors.metadata():
            for req, slot, length in zip(
                batch.reqs, batch.req_pool_indices_cpu.tolist(), batch.seq_lens_cpu.tolist(), strict=True
            ):
                self.bindings.append({
                    "scope": scope, "request": self.observation.content.aliases[req.rid],
                    "slot": PoolCoordinates.logical(int(slot)), "begin": 0,
                    "indices": self.indices(self.slots.req_to_token[slot, :length], self.page_size),
                })

    @staticmethod
    def page_ranges(indices: Iterable[int], page_size: int) -> list[list[int]]:
        ranges = []
        for index in indices:
            page, offset = divmod(index, page_size)
            if ranges and ranges[-1][0] == page and ranges[-1][2] == offset:
                ranges[-1][2] += 1
            else:
                ranges.append([page, offset, offset + 1])
        return ranges

    @contextmanager
    def event(self, operation: JsonObject, *, query: bool = False) -> Iterator[JsonObject]:
        capture = self.observation.capture
        scope = capture.current.get()

        # Resource wrappers can suspend the current segment; its invocation still encloses the whole operation.
        if capture.scopes[scope]["role"] == "segment":
            scope = capture.scopes[scope]["parent"]
        record = {
            "scope": scope, "thread": threading.get_native_id(),
            "operation": operation, "begin_raw_ns": time.clock_gettime_ns(time.CLOCK_MONOTONIC_RAW),
        }
        (self.reads if query else self.events).append(record)
        yield record
        record["end_raw_ns"] = time.clock_gettime_ns(time.CLOCK_MONOTONIC_RAW)

        if not query:
            record["available"] = self.available()

    def read_capacity(
        self, operation: JsonObject, unit: int, original: Callable[..., Any], *args: Any, **kwargs: Any,
    ) -> Any:
        with self.event(operation, query=True) as record:
            record["control"] = not self.observation.calls.resources.in_resource.get()
            result = original(*args, **kwargs)
        record["result"] = int(result) // unit
        return result

    def allocate_slots(self, original: Callable[..., Any], reqs: Sequence[Any]) -> Any:
        requests = [self.observation.content.aliases[req.rid] for req in reqs]
        with self.event({"kind": "slots", "requests": requests}) as record:
            result = original(reqs)
        record["result"] = None if result is None else [PoolCoordinates.logical(int(slot)) for slot in result]
        return result

    def release_slot(self, original: Callable[..., Any], req: Any) -> Any:
        operation = {
            "kind": "release_request", "request": self.observation.content.aliases[req.rid],
            "slot": PoolCoordinates.logical(int(req.req_pool_idx)),
        }
        with self.event(operation):
            return original(req)

    def allocate_pages(self, original: Callable[..., Any], *args: Any, **kwargs: Any) -> Any:
        with self.event({"kind": "allocate", "entry": original.__name__}) as record:
            result = original(*args, **kwargs)
        record["indices"] = self.indices(result, self.page_size)
        return result

    def release_pages(self, original: Callable[..., Any], free_index: "torch.Tensor") -> Any:
        operation = {
            "kind": "release_pages", "grouped": not self.allocator.is_not_in_free_group,
            "indices": self.indices(free_index, self.page_size),
        }
        with self.event(operation):
            return original(free_index)

    def match(self, original: Callable[..., Any], params: Any) -> Any:
        operation = {"kind": "prefix", "operation": "match", "key_tokens": list(params.key.raw_token_ids())}
        with self.event(operation) as record:
            result = original(params)
        record["result"] = {
            "node": self.node(result.last_device_node),
            "indices": self.indices(result.device_indices, self.page_size),
        }
        return result

    def insert(self, original: Callable[..., Any], params: Any) -> Any:
        operation = {
            "kind": "prefix", "operation": "insert", "key_tokens": list(params.key.raw_token_ids()),
            "indices": self.indices(params.value, self.page_size),
        }
        with self.event(operation) as record:
            result = original(params)
        record["result"] = {"node": self.node(result.last_device_node), "existing_tokens": result.prefix_len}
        return result

    def lock(self, acquire: bool, original: Callable[..., Any], node: Any, *args: Any, **kwargs: Any) -> Any:
        with self.event({"kind": "prefix", "operation": "lock", "node": self.node(node), "acquire": acquire}) as record:
            result = original(node, *args, **kwargs)
        record["result"] = result.delta
        return result

    def evict(self, original: Callable[..., Any], params: Any) -> Any:
        with self.event({"kind": "prefix", "operation": "evict", "tokens": params.num_tokens}) as record:
            result = original(params)
        record["result"] = result.num_tokens_evicted
        return result

    def bind(self, cache: Any, allocator: Any, slots: Any) -> None:
        self.cache, self.allocator, self.slots = cache, allocator, slots
        self.page_size = allocator.page_size
        self.capacity_readers = {}

        for owner, method, resource, unit in (
            (slots, "available_size", "slots", 1),
            (allocator, "available_size", "pages", self.page_size),
            (cache, "evictable_size", "evictable_tokens", 1),
            (cache, "protected_size", "protected_tokens", 1),
        ):
            operation = {"kind": "capacity", "resource": resource}
            self.capacity_readers[resource] = self.wrap(owner, method, self.read_capacity, operation, unit), unit

        for owner, methods in (
            (slots, {"alloc": self.allocate_slots, "free": self.release_slot}),
            (allocator, {"alloc": self.allocate_pages, "alloc_extend": self.allocate_pages,
                         "alloc_decode": self.allocate_pages, "free": self.release_pages}),
            (cache, {"match_prefix": self.match, "insert": self.insert, "inc_lock_ref": partial(self.lock, True),
                     "dec_lock_ref": partial(self.lock, False), "evict": self.evict}),
        ):
            for name, hook in methods.items():
                self.wrap(owner, name, hook)

    @classmethod
    def materialize(cls, value: Any) -> Any:
        match value:
            case IndexValues():
                return value.document()
            case dict():
                return {key: cls.materialize(item) for key, item in value.items()}
            case list():
                return [cls.materialize(item) for item in value]
            case _:
                return value

    def close(self) -> None:

        # Native flush resets the pools next; preserve the end-of-serving state before it runs.
        self.final = self.available()
        self.state_free = {field: list(pool.free_slots) for field, pool in self.fields.items()}
        self.initial = self.materialize(self.initial)
        self.events = self.materialize(self.events)
        self.bindings = self.materialize(self.bindings)
        for binding in self.bindings:
            binding["ranges"] = self.page_ranges(binding.pop("indices"), self.page_size)

    def document(self) -> JsonObject:
        return {
            "rank": self.observation.parallel["rank"], "clock": "monotonic_raw_ns",
            "initial": self.initial, "final": self.final, "events": self.events, "bindings": self.bindings,
            "state_events": self.state_events,
            "state_free": self.state_free,
            "reads": self.reads,
        }
