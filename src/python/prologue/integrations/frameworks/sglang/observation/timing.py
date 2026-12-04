"""Observe host-only services, requests and completed token publications."""

from collections.abc import Callable, Iterable, Iterator, Sequence
from contextlib import AbstractContextManager, contextmanager, nullcontext
from contextvars import ContextVar
from functools import partial, update_wrapper
from inspect import Signature, signature
from pathlib import Path
from threading import get_native_id
from time import CLOCK_MONOTONIC_RAW, clock_gettime_ns, process_time_ns, thread_time_ns
from typing import TYPE_CHECKING, Any

from prologue.common.capture import JsonObject
from prologue.common.io import write_json
from prologue.common.timing import GcIsolation
from prologue.integrations.frameworks.sglang.abi.hooks import HookTable
from prologue.integrations.frameworks.sglang.abi.symbols import SYMBOLS, resolve
from prologue.integrations.frameworks.sglang.observation import primitives
from prologue.integrations.frameworks.sglang.observation.communications import (
    CollectiveOperand,
    DeviceCollectiveCuts,
)
from prologue.integrations.frameworks.sglang.observation.experts import NativeContent, NativeExpertRoutes
from prologue.integrations.frameworks.sglang.observation.kv_scopes import NativeKvScopes
from prologue.integrations.frameworks.sglang.observation.model import ModelScopes
from prologue.integrations.frameworks.sglang.observation.pipeline import HostPipelineScopes
from prologue.integrations.frameworks.sglang.observation.serving import ReceiverTableCopies, ServingCuts
from prologue.integrations.frameworks.sglang.observation.window import ObservationWindow
from prologue.integrations.frameworks.sglang.shared.batches import BatchTensors, RequestStateCalls
from prologue.integrations.frameworks.sglang.shared.calls import ActionCall, CallFrame, native_implementation
from prologue.integrations.frameworks.sglang.shared.configuration import ParallelGroups
from prologue.integrations.frameworks.sglang.shared.transport import MetadataTransfers, PipelineABI
from prologue.integrations.platforms.ascend.runtime.profiling import (
    AscendHostProfile,
    AscendLightweightProfile,
    AscendSpecializations,
)
from prologue.integrations.runtimes.pytorch.capture import CpuProtocol

if TYPE_CHECKING:
    import torch
    import torch.distributed as distributed


class _AuxiliaryInterval:
    __slots__ = ("_owner", "_begin")

    def __init__(self, owner: "NativeHostSamples") -> None:
        self._owner = owner
        self._begin = 0

    def __enter__(self) -> None:
        if self._owner.enabled:
            self._begin = clock_gettime_ns(CLOCK_MONOTONIC_RAW)

    def __exit__(self, *_: object) -> None:
        begin = self._begin
        if begin:
            owner = self._owner
            tid = owner._thread_id or get_native_id()
            owner.auxiliary_intervals.append((tid, begin, clock_gettime_ns(CLOCK_MONOTONIC_RAW)))


class NativeHostSamples(ServingCuts):
    _window_scope: JsonObject = {
        "id": 0, "parent": None, "role": "window", "site": "", "implementation": "", "work": {}, "bindings": {},
    }

    def __init__(self, aliases: dict[str, str], description: JsonObject, host_profile: type[AscendHostProfile]) -> None:
        super().__init__(aliases, description["mode"])
        self.rank_offset = description["rank_offset"]
        self.ep_size = description["ep_size"]
        self.enabled = False
        self.request_state = RequestStateCalls(observe=False)
        self.parent: ContextVar[int] = ContextVar("timed_host_scope", default=0)
        self._parent_id = 0
        self._sync_parent = description["pp_size"] > 1
        self._thread_id = 0
        self._records: list[tuple[Any, ...] | None] = []
        self._local_submissions: dict[int, list[JsonObject]] = {}
        self._site_cache: dict[Callable[..., Any], tuple[str, str]] = {}
        self.auxiliary_intervals: list[tuple[int, int, int]] = []
        self.host_profile = host_profile
        self.profile = None
        self.dtype_bytes = primitives.dtype_bytes()
        self.batch_phase: str | None = None
        self.attention_layer: Any = None
        self._supported_attention: dict[int, bool] = {}
        self._open_leaf: tuple[int, int, str, str, int, int, int, Any] | None = None
        self.communications = DeviceCollectiveCuts(
            self,
            self.record_auxiliary,
            observe_all_reduce=self.observe_all_reduce,
            single_thread=not self._sync_parent,
        )
        self.state_transfer = NativeKvScopes(self) if self.mode != "null" else None
        self.protocol = None
        self.pipeline = None

        if description["pp_size"] > 1:
            self.protocol = CpuProtocol(
                description["native_participants"], self.communicating, self.parent, self.protocol_service,
                transport_timing=True,
            )
            self.pipeline = HostPipelineScopes(self)

    @property
    def scopes(self) -> list[JsonObject]:
        return self._materialize_scopes()

    def _materialize_scopes(self) -> list[JsonObject]:
        scopes: list[JsonObject] = [dict(self._window_scope)]
        local_submissions = self._local_submissions
        for scope_id, entry in enumerate(self._records, start=1):
            if entry is None:
                continue
            parent_id, role, site, implementation, tid, begin, end, extra = entry
            scope: JsonObject = {
                "id": scope_id, "parent": parent_id, "role": role, "site": site,
                "implementation": implementation, "work": {}, "bindings": {}, "thread": tid,
                "raw_interval": [begin, end],
            }
            if extra is not None:
                if isinstance(extra, tuple):
                    scope["parameters"] = {f"extent_{axis}": size for axis, size in enumerate(extra)}
                else:
                    if work := extra.get("work"):
                        scope["work"] = work
                    if bindings := extra.get("bindings"):
                        scope["bindings"] = bindings
                    for key in ("parameters", "dimensions", "group", "direct_native_call", "slot_operands",
                                "raw_interval"):
                        if key in extra:
                            scope[key] = extra[key]
            if scope_id in local_submissions:
                scope["local_submissions"] = local_submissions[scope_id]
            scopes.append(scope)
        return scopes

    def _site_info(self, original: Callable[..., Any]) -> tuple[str, str]:
        info = self._site_cache.get(original)
        if info is None:
            info = original.__qualname__, native_implementation(original)
            self._site_cache[original] = info
        return info

    def reset(self) -> None:
        self._records.clear()
        self._local_submissions.clear()
        self.auxiliary_intervals.clear()
        self._parent_id = 0
        self._thread_id = 0
        self.profile = None
        self.batch_phase = None
        self.attention_layer = None
        self._supported_attention.clear()
        self._open_leaf = None

    def _current_parent(self) -> int:
        return self.parent.get() if self._sync_parent else self._parent_id

    def _timed_call(
        self, role: str, site: str, implementation: str, enter_ns: int, extra: Any,
        original: Callable[..., Any], args: tuple[Any, ...], kwargs: dict[str, Any] | None = None,
    ) -> Any:
        records = self._records
        scope_id = len(records) + 1
        records.append(None)

        if self._sync_parent:
            prev = self.parent.get()
            token = self.parent.set(scope_id)
        else:
            prev = self._parent_id
            self._parent_id = scope_id
            token = None

        tid = self._thread_id or get_native_id()
        begin = clock_gettime_ns(CLOCK_MONOTONIC_RAW)
        try:
            return original(*args) if kwargs is None else original(*args, **kwargs)
        finally:
            end = clock_gettime_ns(CLOCK_MONOTONIC_RAW)
            records[scope_id - 1] = (prev, role, site, implementation, tid, begin, end, extra)
            if token is not None:
                self.parent.reset(token)
            else:
                self._parent_id = prev
            aux = self.auxiliary_intervals
            aux.append((tid, enter_ns, begin))
            aux.append((tid, end, clock_gettime_ns(CLOCK_MONOTONIC_RAW)))

    def start(self, scheduler: Any, rank: int, directory: Path) -> None:
        self.scheduler = scheduler
        self.rank = rank
        self._thread_id = 0 if self._sync_parent else get_native_id()
        self.groups = ParallelGroups()
        self.collective_groups = self.groups.document(self.rank_offset)
        self.profile = self.host_profile(directory)
        self.profile.start()
        if self.protocol is not None:
            self.protocol.begin()

    @staticmethod
    @contextmanager
    def protocol_service(interval: dict[str, int]) -> Iterator[None]:
        interval["begin_raw_ns"] = clock_gettime_ns(CLOCK_MONOTONIC_RAW)
        try:
            yield
        finally:
            interval["end_raw_ns"] = clock_gettime_ns(CLOCK_MONOTONIC_RAW)

    @contextmanager
    def scope(
        self, role: str, site: str, implementation: str, *, work: JsonObject | None = None,
        condition: JsonObject | None = None, parameters: dict[str, int] | None = None,
        bindings: JsonObject | None = None, dimensions: dict[str, int] | None = None, entered: int | None = None,
    ) -> Iterator[JsonObject]:
        observed_begin = clock_gettime_ns(CLOCK_MONOTONIC_RAW) if entered is None else entered
        extra: JsonObject = {
            "work": {} if work is None else dict(work),
            "bindings": {} if bindings is None else dict(bindings),
        }
        if condition is not None:
            extra["bindings"]["condition"] = condition
        if parameters is not None:
            extra["parameters"] = parameters
        if dimensions is not None:
            extra["dimensions"] = dimensions

        records = self._records
        scope_id = len(records) + 1
        records.append(None)

        if self._sync_parent:
            prev = self.parent.get()
            token = self.parent.set(scope_id)
        else:
            prev = self._parent_id
            self._parent_id = scope_id
            token = None

        tid = self._thread_id or get_native_id()
        begin = clock_gettime_ns(CLOCK_MONOTONIC_RAW)

        try:
            yield extra
        finally:
            interval = extra.get("raw_interval")
            if interval is not None:
                native_begin, native_end = interval
            else:
                native_begin, native_end = begin, clock_gettime_ns(CLOCK_MONOTONIC_RAW)
            records[scope_id - 1] = (prev, role, site, implementation, tid, native_begin, native_end, extra)
            if token is not None:
                self.parent.reset(token)
            else:
                self._parent_id = prev
            aux = self.auxiliary_intervals
            aux.append((tid, observed_begin, native_begin))
            aux.append((tid, native_end, clock_gettime_ns(CLOCK_MONOTONIC_RAW)))

    def record_auxiliary(self, entered: int) -> None:
        tid = self._thread_id or get_native_id()
        self.auxiliary_intervals.append((tid, entered, clock_gettime_ns(CLOCK_MONOTONIC_RAW)))

    def native_call(
        self, role: str, original: Callable[..., Any], *, implementation: str | None = None, **facts: Any,
    ) -> AbstractContextManager[JsonObject]:
        site, default_impl = self._site_info(original)
        return self.scope(role, site, implementation or default_impl, **facts)

    @property
    def collective_at_root(self) -> bool:
        return self._current_parent() == 0

    @contextmanager
    def local_exchange(
        self, operation: str, source: "torch.Tensor", _outputs: Sequence["torch.Tensor"],
    ) -> Iterator[None]:
        owner = self._current_parent()
        if self.enabled and owner:
            stamp = clock_gettime_ns(CLOCK_MONOTONIC_RAW)
            with self.auxiliary():
                self._local_submissions.setdefault(owner, []).append({
                    "operation": operation, "dtype": str(source.dtype), "bytes": source.numel() * source.element_size(),
                    "thread": self._thread_id or get_native_id(), "submitted_raw_ns": stamp,
                })
        yield

    def _close_open_leaf(self, closed_at: int) -> None:
        leaf = self._open_leaf
        if leaf is None:
            return
        self._open_leaf = None
        leaf_id, prev, site, implementation, tid, entered, begin, token = leaf
        self._records[leaf_id - 1] = (prev, "embedding.local", site, implementation, tid, begin, closed_at, None)
        if token is not None:
            self.parent.reset(token)
        else:
            self._parent_id = prev
        aux = self.auxiliary_intervals
        aux.append((tid, entered, begin))
        aux.append((tid, closed_at, clock_gettime_ns(CLOCK_MONOTONIC_RAW)))

    def observe_all_reduce(
        self, original: Callable[..., Any], group: Any, tensor: "torch.Tensor", entered: int,
    ) -> Any:
        if self._open_leaf is not None:
            self._close_open_leaf(entered)
            entered = clock_gettime_ns(CLOCK_MONOTONIC_RAW)

        site, implementation = self._site_info(original)
        extra: tuple[int, ...] | None = None if self.collective_at_root else tuple(tensor.shape)
        return self._timed_call(
            "communication", site, implementation, entered, extra, original, (group, tensor),
        )

    def observe_exchange(
        self, original: Callable[..., Any], role: str, group: "distributed.ProcessGroup", root_rank: int | None,
        operand: CollectiveOperand | None, run: Callable[[], Any], *, entered: int | None = None,
    ) -> Any:
        if self._open_leaf is not None:
            self._close_open_leaf(clock_gettime_ns(CLOCK_MONOTONIC_RAW) if entered is None else entered)
            entered = clock_gettime_ns(CLOCK_MONOTONIC_RAW)

        work, parameters, bindings = None, None, None
        if operand is not None and operand.output is None:
            parameters = PipelineABI.tensor_parameters(operand.tensor)
        if role == "gather":
            group_role = self.groups.name(group)
            bindings = {"collective": PipelineABI.gather_condition(operand.tensor, operand.gather_dim, group_role)}
            if self.pipeline is not None:
                work = self.pipeline.messages.work()

        with self.native_call(
            role, original, work=work, parameters=parameters, bindings=bindings, entered=entered
        ) as scope:
            return self.timed_call(scope, run)

    def observe_expert_exchange(self, original: Callable[..., Any], dispatcher: Any, *args: Any, **kwargs: Any) -> Any:
        if not self.enabled:
            return original(dispatcher, *args, **kwargs)

        enter_ns = clock_gettime_ns(CLOCK_MONOTONIC_RAW)
        site, implementation = self._site_info(original)
        return self._timed_call(
            "communication", site, implementation, enter_ns, None, original, (dispatcher, *args), kwargs,
        )

    def collective(self, original: Callable[..., Any], boundary: ActionCall, arguments: dict[str, Any]) -> Any:
        role = boundary.condition["collective"]["group"]
        with self.native_call(boundary.operation, original, work=boundary.work, condition=boundary.condition) as scope:
            scope["group"] = self.collective_groups[role]
            scope["parameters"] = boundary.parameters
            return self.timed_call(scope, original, **arguments)

    def enclosing(self, frame: CallFrame) -> AbstractContextManager[JsonObject] | AbstractContextManager[None]:
        entered = clock_gettime_ns(CLOCK_MONOTONIC_RAW)
        call = self.native_call("invocation", frame.original, work=frame.work, parameters=frame.parameters,
                                entered=entered)
        table = self.receiver_rows(frame)
        return call if table is None else self.receiver_invocation(call, table)

    @contextmanager
    def receiver_invocation(
        self, call: AbstractContextManager[JsonObject], table: ReceiverTableCopies,
    ) -> Iterator[None]:
        with call, table:
            yield

    def receiver_row(
        self, operation: Callable[..., Any], args: tuple[Any, ...], kwargs: dict[str, Any], work: JsonObject,
        parameters: dict[str, int], _position: int,
    ) -> Any:
        with self.scope(*ReceiverTableCopies.cut, work=work, parameters=parameters) as scope:
            return self.timed_call(scope, operation, *args, **kwargs)

    @contextmanager
    def fragment(self, frame: CallFrame) -> Iterator[None]:
        entered = clock_gettime_ns(CLOCK_MONOTONIC_RAW)
        with self.native_call(
            "segment", frame.original, parameters=frame.parameters, entered=entered
        ) as occurrence:
            yield
        occurrence["bindings"]["condition"] = frame.observed_condition
        occurrence["work"]["continuation"] = frame.continuation

    @contextmanager
    def boundary(self, original: Callable[..., Any], boundary: ActionCall) -> Iterator[None]:
        with self.native_call(boundary.operation, original, work=boundary.work,
                              condition=boundary.condition, implementation=boundary.implementation) as occurrence:
            yield
        occurrence["work"]["context"] = boundary.work["context"]
        occurrence["parameters"] = boundary.parameters

    @contextmanager
    def read_boundary(
        self, kind: str, original: Callable[..., Any], work: JsonObject, condition: JsonObject,
    ) -> Iterator[JsonObject]:
        with self.native_call("query", original, work=work, condition=condition) as occurrence:
            yield {"native_read": original, "scope": occurrence}

    def native_read(self, query: JsonObject | None, original: Callable[..., Any], *args: Any, **kwargs: Any) -> Any:
        if query is None or query["native_read"] is not original:
            return original(*args, **kwargs)

        # Only the outer native read owns the service interval, including any internal clock calls.
        occurrence = query["scope"]
        occurrence["direct_native_call"] = True
        return self.timed_call(occurrence, original, *args, **kwargs)

    @staticmethod
    def timed_call(occurrence: JsonObject, original: Callable[..., Any], *args: Any, **kwargs: Any) -> Any:
        begin = clock_gettime_ns(CLOCK_MONOTONIC_RAW)
        result = original(*args, **kwargs)
        occurrence["raw_interval"] = [begin, clock_gettime_ns(CLOCK_MONOTONIC_RAW)]
        return result

    def load_model(self, original: Callable[..., Any], runner: Any) -> Any:
        result = original(runner)
        self.attach_model(runner.model)
        return result

    def attach_model(self, model: Any) -> None:
        modules = dict(model.named_modules())
        for site, role in ModelScopes.selected(modules).items():
            self.attach(site, role, modules[site])

    def attach(self, site: str, role: str, module: Any, method: str = "forward") -> None:
        original = getattr(module, method)
        identity = type(module) if method == "forward" else original
        implementation = f"{identity.__module__}.{identity.__qualname__}"

        if role in {"layer", "experts", "expert_compute"}:
            def wrapped(*args: Any, **kwargs: Any) -> Any:
                if not self.enabled:
                    return original(*args, **kwargs)
                enter_ns = clock_gettime_ns(CLOCK_MONOTONIC_RAW)
                return self._timed_call(role, site, implementation, enter_ns, None, original, args, kwargs)

        elif role == "attention":
            def wrapped(*args: Any, **kwargs: Any) -> Any:
                if not self.enabled:
                    return original(*args, **kwargs)

                enter_ns = clock_gettime_ns(CLOCK_MONOTONIC_RAW)
                previous_attention = self.attention_layer
                self.attention_layer = module
                try:
                    return self._timed_call("attention", site, implementation, enter_ns, None, original, args, kwargs)
                finally:
                    self.attention_layer = previous_attention

        elif role == "embedding":
            leaf_site = original.__qualname__
            leaf_impl = type(module).__qualname__

            def run_local(*args: Any, **kwargs: Any) -> Any:
                return self._run_embedding_local(leaf_site, leaf_impl, original, *args, **kwargs)

            def wrapped(*args: Any, **kwargs: Any) -> Any:
                if not self.enabled:
                    return original(*args, **kwargs)

                enter_ns = clock_gettime_ns(CLOCK_MONOTONIC_RAW)
                weight = getattr(module, "weight", None)
                split_local = (
                    module.tp_size != 1
                    and weight is not None
                    and str(weight.dtype).removeprefix("torch.") in self.dtype_bytes
                )
                target = run_local if split_local else original
                return self._timed_call("embedding", site, implementation, enter_ns, None, target, args, kwargs)

        else:
            body_signature = signature(original) if role == "model_body" else None
            wrapped = partial(self._body_module, role, site, implementation, body_signature, original)

        setattr(module, method, update_wrapper(wrapped, original))

    def _run_embedding_local(
        self, site: str, implementation: str, original: Callable[..., Any], *args: Any, **kwargs: Any,
    ) -> Any:
        entered = clock_gettime_ns(CLOCK_MONOTONIC_RAW)
        records = self._records
        leaf_id = len(records) + 1
        records.append(None)

        if self._sync_parent:
            prev = self.parent.get()
            token = self.parent.set(leaf_id)
        else:
            prev = self._parent_id
            self._parent_id = leaf_id
            token = None

        tid = self._thread_id or get_native_id()
        begin = clock_gettime_ns(CLOCK_MONOTONIC_RAW)
        self._open_leaf = (leaf_id, prev, site, implementation, tid, entered, begin, token)
        try:
            return original(*args, **kwargs)
        finally:
            if self._open_leaf is not None:
                self._close_open_leaf(clock_gettime_ns(CLOCK_MONOTONIC_RAW))

    def observe_expert_layers(self, experts: dict[str, Any]) -> None:
        for site, module in experts.items():
            self.attach(site, "experts", module)
            self.attach(module.run_moe_core.__qualname__, "expert_compute", module, "run_moe_core")

    def _body_module(
        self, role: str, site: str, implementation: str, body_signature: Signature | None,
        original: Callable[..., Any], *args: Any, **kwargs: Any,
    ) -> Any:
        if not self.enabled:
            return original(*args, **kwargs)

        enter_ns = clock_gettime_ns(CLOCK_MONOTONIC_RAW)
        extra: JsonObject | None = None
        if body_signature is not None:
            # Read the tensors passed to the model after the native backend has applied padding.
            arguments = ModelScopes.bound_arguments(body_signature, args, kwargs)
            extra = {"dimensions": ModelScopes.model_dimensions(arguments)}

        return self._timed_call(role, site, implementation, enter_ns, extra, original, args, kwargs)

    def install_leaves(self) -> None:
        # Pure-async NPU primitive leaves are device-only; host timing hooks only paged_attention kernels.
        hooks: dict[str, Callable[..., Any]] = {
            kernel: self._attention_kernel_hook(backend) for kernel, backend in ModelScopes.attention_kernels
        }
        HookTable.group(hooks).install()

    def _attention_kernel_hook(self, backend: str) -> Callable[..., Any]:
        def invoke(original: Callable[..., Any], *args: Any, **kwargs: Any) -> Any:
            if not self.enabled or not self._current_parent():
                return original(*args, **kwargs)

            enter_ns = clock_gettime_ns(CLOCK_MONOTONIC_RAW)
            layer = self.attention_layer
            if layer is None or self.batch_phase not in {"prefill", "decode"}:
                self.record_auxiliary(enter_ns)
                return original(*args, **kwargs)

            layer_key = id(layer)
            supported = self._supported_attention.get(layer_key)
            if supported is None:
                supported = ModelScopes.attention_layer_supported(layer)
                self._supported_attention[layer_key] = supported
            if not supported or not ModelScopes.attention_call_supported(backend, kwargs):
                self.record_auxiliary(enter_ns)
                return original(*args, **kwargs)

            site, implementation = self._site_info(original)
            return self._timed_call(
                "paged_attention", site, implementation, enter_ns, None, original, args, kwargs,
            )

        return invoke

    def run_batch(self, original: Callable[..., Any], scheduler: Any, batch: Any, *args: Any, **kwargs: Any) -> Any:
        enter_ns = clock_gettime_ns(CLOCK_MONOTONIC_RAW)
        if not self._sync_parent:
            self._thread_id = get_native_id()
        work = self.batch_work(batch)
        members = work["members"]
        dimensions = BatchTensors.input_dimensions(sum(member["new_tokens"] for member in members), len(members))
        dimensions.update(BatchTensors.model_parameters(batch, dimensions["input_tokens"]))
        layout = dimensions | {"page_size": batch.token_to_kv_pool_allocator.page_size}
        dimensions.update(BatchTensors.attention_layout(scheduler.server_args.attention_backend, layout, members))

        previous_phase = self.batch_phase
        self.batch_phase = work["phase"]
        try:
            with (
                self.request_state.members(batch),
                self.request_state.record() as accesses,
                self.native_call("run_batch", original, work=work, dimensions=dimensions, entered=enter_ns) as scope,
            ):
                result = self.timed_call(scope, original, scheduler, batch, *args, **kwargs)
                scope["slot_operands"] = accesses.bindings(self.aliases)
                return result
        finally:
            self.batch_phase = previous_phase

    def forward(self, original: Callable[..., Any], runner: Any, batch: Any, *args: Any, **kwargs: Any) -> Any:
        enter_ns = clock_gettime_ns(CLOCK_MONOTONIC_RAW)
        site, implementation = self._site_info(original)
        extra: JsonObject = {"dimensions": BatchTensors.input_dimensions(batch.input_ids.numel(), batch.batch_size)}
        return self._timed_call(
            "model", site, implementation, enter_ns, extra, original, (runner, batch, *args), kwargs
        )

    def sample(self, original: Callable[..., Any], runner: Any, *args: Any, **kwargs: Any) -> Any:
        enter_ns = clock_gettime_ns(CLOCK_MONOTONIC_RAW)
        site, implementation = self._site_info(original)
        return self._timed_call("sample", site, implementation, enter_ns, None, original, (runner, *args), kwargs)

    def auxiliary(self) -> AbstractContextManager[None]:
        return _AuxiliaryInterval(self)

    def install(self, device_api: str) -> None:
        if self.protocol is not None:
            MetadataTransfers(self, self.protocol).install()
        HookTable.around(SYMBOLS.model_runner_load_model, self.load_model)
        ModelScopes.install_batch_hooks(self)
        self.install_leaves()
        self.request_state.install()
        self.communications.install(self.observe_expert_exchange if self.ep_size > 1 else None)
        if self.state_transfer is not None:
            self.state_transfer.install()
        super().install()
        if self.pipeline is not None:
            self.pipeline.install(device_api)

    def document(self) -> JsonObject:
        document = {
            "clock": "monotonic_raw_ns", "scopes": self._materialize_scopes(),
            "auxiliary_intervals": self.auxiliary_intervals, "timing": self.profile.finish(),
        }
        if self.protocol is not None:
            document["protocol"] = self.protocol.document()
        if self.state_transfer is not None and (transport := self.state_transfer.timing_document()) is not None:
            document["state_transfer"] = transport
        return document


def received_requests(messages: Iterable[Any] | None) -> Iterator[Any]:
    batch_type = resolve(SYMBOLS.batch_tokenized_generate_req_input)
    request_type = resolve(SYMBOLS.tokenized_generate_req_input)
    for message in messages or ():
        if isinstance(message, batch_type):
            yield from message
        elif isinstance(message, request_type):
            yield message


class RequestTiming:
    """Measure the same scheduler ingress and publication boundaries in every serving mode."""

    def __init__(self, aliases: dict[str, str]) -> None:
        self.aliases = aliases
        self.reset()

    def reset(self) -> None:
        self.requests = {native: {"id": identity} for native, identity in self.aliases.items()}

    def document(self) -> list[JsonObject]:
        return [row for row in self.requests.values() if len(row) > 1]

    def install(self) -> None:
        HookTable.around(SYMBOLS.pull_raw_reqs, self.receive)
        HookTable.around(SYMBOLS.sender_wrapper_send_output, self.publish)

    def receive(self, original: Callable[..., Any], receiver: Any) -> Any:
        messages = original(receiver)
        if not messages or receiver.ps.pp_rank != 0:
            return messages
        received_ns = clock_gettime_ns(CLOCK_MONOTONIC_RAW)
        for request in received_requests(messages):
            if request.rid in self.requests:
                self.requests[request.rid].setdefault("ingress_raw_ns", received_ns)
        return messages

    def publish(self, original: Callable[..., Any], sender: Any, output: Any, *args: Any, **kwargs: Any) -> Any:
        BatchTokenIDOutput = resolve(SYMBOLS.batch_token_id_output)

        result = original(sender, output, *args, **kwargs)
        if sender.socket is None or not isinstance(output, BatchTokenIDOutput) or not output.rids:
            return result

        # Only the actual sending worker has a socket. Record before any serialization of measurements.
        published_ns = clock_gettime_ns(CLOCK_MONOTONIC_RAW)
        for rid, count, finished in zip(output.rids, output.completion_tokens, output.finished_reasons, strict=True):
            if rid not in self.requests or count <= 0:
                continue
            row = self.requests[rid]

            if "output_tokens" in row:
                raise ValueError(f"invalid native token publication for {rid}")
            row.setdefault("first_publication_raw_ns", published_ns)
            if finished is not None:
                row.update(last_publication_raw_ns=published_ns, output_tokens=count)

        return result


class NativeTiming:
    def __init__(
        self, description: JsonObject, *, host_profile: type[AscendHostProfile] | None = None,
        specializations: AscendSpecializations | None = None,
        lightweight_profile: type[AscendLightweightProfile] | None = None,
    ) -> None:
        self.directory = Path(description["instance_directory"]) / "timing"
        self.rank_offset = description["rank_offset"]
        self.pipeline_stages = description["pp_size"]
        self.window = ObservationWindow(Path(description["output"]), description)
        self.content = NativeContent(description)
        self.host = None
        self.lightweight_profile = lightweight_profile
        self.batch_timing = BatchTiming(self.window, self.content.aliases) if lightweight_profile else None
        self.routing = None
        self.requests = RequestTiming(self.content.aliases)
        self._gc = GcIsolation()

        if host_profile is not None:
            self.host = NativeHostSamples(self.content.aliases, description, host_profile)
            self.content.auxiliary = self.host.auxiliary
        else:
            self.specializations = specializations

        if "ep" in description["serving_input"]["configuration"]:
            auxiliary = nullcontext if self.host is None else self.host.auxiliary
            self.routing = NativeExpertRoutes(
                description, self.content.execution_aliases, metadata=auxiliary, auxiliary=auxiliary
            )

    def load_routed_model(self, original: Callable[..., Any], runner: Any) -> Any:
        result = original(runner)
        experts, layers = ModelScopes.expert_structure(dict(runner.model.named_modules()))
        self.routing.configure(experts, layers, runner.model_config.hf_config.num_hidden_layers)

        if self.host is not None:
            self.host.observe_expert_layers(experts)
        if self.content.route_assignments is not None:
            workers = [{"expert_layers": layers}]
            if self.pipeline_stages > 1:
                import torch.distributed as distributed
                get_world_group = resolve(SYMBOLS.get_world_group)

                # Every stage loads its model before serving; cache keys need all expert layer identities.
                group = get_world_group().cpu_group
                workers = [None] * distributed.get_world_size(group)
                distributed.all_gather_object(workers, {"expert_layers": layers}, group=group)

            self.content.configure(workers)

        return result

    def rank(self, scheduler: Any) -> int:
        coordinates = scheduler.ps
        return self.rank_offset + coordinates.pp_rank * coordinates.tp_size + coordinates.tp_rank

    def request(self, original: Callable[..., Any], scheduler: Any, request: Any) -> Any:
        self.window.begin(request.rid)
        if self.host is not None and request.rid in self.window.requests["source"]:
            self.host.enabled = True
        return original(scheduler, request)

    def flush(self, original: Callable[..., Any], scheduler: Any, empty_cache: bool = True) -> Any:
        result = original(scheduler, empty_cache=False)
        if not result or not self.window.drained:
            return result

        rank = self.rank(scheduler)
        directory = self.directory / f"rank-{rank}"
        if self.window.phase == "warmup":
            directory.mkdir(parents=True)
            self._gc.enter()
            try:
                if self.host is not None:
                    self.host.start(scheduler, rank, directory)
                else:
                    self.specializations.start()
                    if self.lightweight_profile is not None:
                        self.performance = self.lightweight_profile(directory)
                        self.performance.start()
            except BaseException:
                self._gc.exit()
                raise
        elif self.window.phase == "source":
            try:
                if self.host is not None:
                    record = self.host.document()
                    record["requests"] = self.requests.document()
                    record["specialization_loads"] = record["timing"]["specialization_loads"]
                else:
                    requests = self.requests.document()
                    record = {"requests": requests, "specialization_loads": self.specializations.finish()}
                    if self.lightweight_profile is not None:
                        record["performance_profile"] = self.performance.finish()
                    if self.batch_timing is not None:
                        record["batch_timing"] = self.batch_timing.document()
            finally:
                self._gc.exit()

            write_json(directory / "record.json", {**record, "rank": rank}, replace=False)

        self.window.prepared_phase = self.window.phase
        return result

    def idle(self, original: Callable[..., Any], scheduler: Any) -> Any:
        if scheduler.is_fully_idle() and not PipelineABI.pending_model_sends(scheduler):
            rank = self.rank(scheduler)
            self.window.group_idle(rank)
            if self.window.inputs_complete() and not self.window.drained:
                if self.host is not None:
                    self.host.enabled = False
                self.window.drain(rank)
            if self.window.prepared_phase is not None:
                self.window.complete(rank, scheduler.idle_sleeper is not None)
        return original(scheduler)

    def install(self, device_api: str) -> None:
        if self.host is not None:
            self.host.install(device_api)
        self.requests.install()

        self.content.install(relay_tokens=self.host is None)
        if self.batch_timing is not None:
            self.batch_timing.install()
        if self.routing is not None:
            HookTable.around(SYMBOLS.model_runner_load_model, self.load_routed_model)
            self.routing.install()

        HookTable.around(SYMBOLS.scheduler_handle_generate_request, self.request)
        HookTable.around(SYMBOLS.scheduler_flush_cache, self.flush)
        HookTable.around(SYMBOLS.scheduler_on_idle, self.idle)


class BatchTiming:
    def __init__(self, window: ObservationWindow, aliases: dict[str, str]) -> None:
        self.window = window
        self.aliases = aliases
        self._records: list[tuple[str, int, int, int, int, JsonObject | None]] = []

    @property
    def active(self) -> bool:
        return self.window.phase == "source" and not self.window.drained

    def _snapshot_work(self, batch: Any) -> JsonObject | None:
        if batch is None or not batch.reqs:
            return None

        members = BatchTensors.members(batch)
        for member in members:
            member["id"] = self.aliases[member["id"]]
            del member["slot"]
        return {"phase": BatchTensors.phase(batch), "members": members}

    @staticmethod
    def _measure(original: Callable[..., Any], *args: Any, **kwargs: Any) -> tuple[Any, int, int, int, int]:
        begin = clock_gettime_ns(CLOCK_MONOTONIC_RAW)
        process_begin = process_time_ns()
        thread_begin = thread_time_ns()
        result = original(*args, **kwargs)
        thread_cpu = thread_time_ns() - thread_begin
        process_cpu = process_time_ns() - process_begin
        return result, begin, clock_gettime_ns(CLOCK_MONOTONIC_RAW), thread_cpu, process_cpu

    def select(self, original: Callable[..., Any], scheduler: Any) -> Any:
        if not self.active:
            return original(scheduler)

        batch, begin, end, thread_cpu, process_cpu = self._measure(original, scheduler)
        self._records.append(("select", begin, end, thread_cpu, process_cpu, self._snapshot_work(batch)))
        return batch

    def invoke(
        self, call: str, original: Callable[..., Any], scheduler: Any, batch: Any, *args: Any, **kwargs: Any,
    ) -> Any:
        if not self.active:
            return original(scheduler, batch, *args, **kwargs)

        # Result processing can release native slots. Identify the batch before starting the clock.
        work = self._snapshot_work(batch)
        result, begin, end, thread_cpu, process_cpu = self._measure(original, scheduler, batch, *args, **kwargs)
        self._records.append((call, begin, end, thread_cpu, process_cpu, work))
        return result

    def install(self) -> None:
        HookTable.group({
            SYMBOLS.scheduler_get_next_batch_to_run: self.select,
            SYMBOLS.scheduler_run_batch: partial(self.invoke, "run_batch"),
            SYMBOLS.scheduler_process_batch_result: partial(self.invoke, "process_result"),
        }).install()

    def document(self) -> JsonObject:
        calls = [
            {
                "call": call,
                "begin_raw_ns": begin,
                "end_raw_ns": end,
                "thread_cpu_ns": thread_cpu,
                "process_cpu_ns": process_cpu,
                "work": work,
            }
            for call, begin, end, thread_cpu, process_cpu, work in self._records
        ]
        return {"clock": "monotonic_raw_ns", "calls": calls}
