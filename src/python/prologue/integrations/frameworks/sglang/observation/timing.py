"""Observe host-only services, requests and completed token publications."""

from collections.abc import Callable, Iterable, Iterator, Sequence
from contextlib import AbstractContextManager, ExitStack, contextmanager, nullcontext
from contextvars import ContextVar
from functools import partial, update_wrapper
from inspect import Signature, signature
from pathlib import Path
from threading import get_native_id
from time import CLOCK_MONOTONIC_RAW, clock_gettime_ns, process_time_ns, thread_time_ns
from typing import TYPE_CHECKING, Any

from prologue.common.capture import JsonObject
from prologue.common.io import write_json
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


class NativeHostSamples(ServingCuts):
    def __init__(self, aliases: dict[str, str], description: JsonObject, host_profile: type[AscendHostProfile]) -> None:
        super().__init__(aliases, description["mode"])
        self.rank_offset = description["rank_offset"]
        self.ep_size = description["ep_size"]
        self.enabled = False
        self.request_state = RequestStateCalls(observe=False)
        self.parent = ContextVar("timed_host_scope", default=0)
        self.scopes = [
            {"id": 0, "parent": None, "role": "window", "site": "", "implementation": "", "work": {}, "bindings": {}}
        ]
        self.auxiliary_intervals = []
        self.host_profile = host_profile
        self.profile = None
        self.dtype_bytes = primitives.dtype_bytes()
        self.batch_phase: str | None = None
        self.batch_dimensions: dict[str, int] = {}
        self.attention_layer: Any = None
        self.pre_collective_leaf: ExitStack | None = None
        self.leaf_end: int | None = None
        self.communications = DeviceCollectiveCuts(self, self.record_auxiliary)
        self.state_transfer = NativeKvScopes(self) if self.mode != "null" else None
        self.protocol = None
        self.pipeline = None

        if description["pp_size"] > 1:
            self.protocol = CpuProtocol(
                description["native_participants"], self.communicating, self.parent, self.protocol_service,
                transport_timing=True,
            )
            self.pipeline = HostPipelineScopes(self)

    def reset(self) -> None:
        self.scopes[:] = [
            {"id": 0, "parent": None, "role": "window", "site": "", "implementation": "", "work": {}, "bindings": {}}
        ]
        self.auxiliary_intervals.clear()
        self.profile = None
        self.batch_phase = None
        self.batch_dimensions.clear()
        self.attention_layer = None
        self.pre_collective_leaf = None
        self.leaf_end = None

    def start(self, scheduler: Any, rank: int, directory: Path) -> None:
        self.scheduler = scheduler
        self.rank = rank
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
        occurrence = {
            "id": len(self.scopes), "parent": self.parent.get(), "role": role, "site": site,
            "implementation": implementation, "work": {} if work is None else dict(work),
            "bindings": {} if bindings is None else dict(bindings), "thread": get_native_id(),
        }

        if condition is not None:
            occurrence["bindings"]["condition"] = condition
        if parameters is not None:
            occurrence["parameters"] = parameters

        if dimensions is not None:
            occurrence["dimensions"] = dimensions
        self.scopes.append(occurrence)
        previous = self.parent.set(occurrence["id"])
        begin = clock_gettime_ns(CLOCK_MONOTONIC_RAW)

        try:
            yield occurrence
        finally:
            end = clock_gettime_ns(CLOCK_MONOTONIC_RAW) if self.leaf_end is None else self.leaf_end
            self.leaf_end = None
            occurrence.setdefault("raw_interval", [begin, end])
            self.parent.reset(previous)
            self.record_auxiliary(observed_begin, occurrence)

    def record_auxiliary(self, entered: int, occurrence: JsonObject | None = None) -> None:
        if occurrence is None:
            self.auxiliary_intervals.append([get_native_id(), entered, clock_gettime_ns(CLOCK_MONOTONIC_RAW)])
            return
        native_begin, native_end = occurrence["raw_interval"]
        thread = occurrence["thread"]
        self.auxiliary_intervals.append([thread, entered, native_begin])
        self.auxiliary_intervals.append([thread, native_end, clock_gettime_ns(CLOCK_MONOTONIC_RAW)])

    def native_call(
        self, role: str, original: Callable[..., Any], *, implementation: str | None = None, **facts: Any,
    ) -> AbstractContextManager[JsonObject]:
        implementation = implementation or native_implementation(original)
        return self.scope(role, original.__qualname__, implementation, **facts)

    @property
    def collective_at_root(self) -> bool:
        return self.parent.get() == 0

    @contextmanager
    def local_exchange(
        self, operation: str, source: "torch.Tensor", _outputs: Sequence["torch.Tensor"],
    ) -> Iterator[None]:
        owner = self.parent.get()
        if self.enabled and owner:
            stamp = clock_gettime_ns(CLOCK_MONOTONIC_RAW)
            with self.auxiliary():
                self.scopes[owner].setdefault("local_submissions", []).append({
                    "operation": operation, "dtype": str(source.dtype), "bytes": source.numel() * source.element_size(),
                    "thread": get_native_id(), "submitted_raw_ns": stamp,
                })
        yield

    def close_pre_collective_leaf(self, closed_at: int | None = None) -> None:
        leaf = self.pre_collective_leaf
        if leaf is not None:
            self.pre_collective_leaf = None
            self.leaf_end = closed_at
            leaf.close()

    def observe_exchange(
        self, original: Callable[..., Any], role: str, group: "distributed.ProcessGroup", root_rank: int | None,
        operand: CollectiveOperand | None, run: Callable[[], Any], *, entered: int | None = None,
    ) -> Any:
        if self.pre_collective_leaf is not None:
            self.close_pre_collective_leaf(entered)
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
        with self.native_call("communication", original) as scope:
            return self.timed_call(scope, original, dispatcher, *args, **kwargs)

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
        LogitsProcessor = resolve(SYMBOLS.logits_processor)

        modules = dict(model.named_modules())
        for module in modules.values():
            if isinstance(module, LogitsProcessor):
                original = module._compute_lm_head
                module._compute_lm_head = update_wrapper(partial(self.logits, original), original)

        for site, role in ModelScopes.selected(modules).items():
            self.attach(site, role, modules[site])

    def attach(self, site: str, role: str, module: Any, method: str = "forward") -> None:
        original = getattr(module, method)
        identity = type(module) if method == "forward" else original
        implementation = f"{identity.__module__}.{identity.__qualname__}"
        body = signature(original) if role == "model_body" else None
        wrapped = partial(self.module, role, site, implementation, body, module, original)
        setattr(module, method, update_wrapper(wrapped, original))

    def observe_expert_layers(self, experts: dict[str, Any]) -> None:
        for site, module in experts.items():
            self.attach(site, "experts", module)
            self.attach(module.run_moe_core.__qualname__, "expert_compute", module, "run_moe_core")

    def timed_embedding(
        self, module: Any, scope: JsonObject, original: Callable[..., Any], *args: Any, **kwargs: Any,
    ) -> Any:
        weight = getattr(module, "weight", None)
        if module.tp_size == 1 or weight is None or str(weight.dtype).removeprefix("torch.") not in self.dtype_bytes:
            return self.timed_call(scope, original, *args, **kwargs)

        begin = clock_gettime_ns(CLOCK_MONOTONIC_RAW)
        leaf = self.scope("embedding.local", original.__qualname__, type(module).__qualname__, entered=begin)
        with ExitStack() as boundary:
            boundary.enter_context(leaf)
            self.pre_collective_leaf = boundary
            try:
                result = original(*args, **kwargs)
            finally:
                self.pre_collective_leaf = None

        scope["raw_interval"] = [begin, clock_gettime_ns(CLOCK_MONOTONIC_RAW)]
        return result

    def module(
        self, role: str, site: str, implementation: str, body_signature: Signature | None, module_obj: Any,
        original: Callable[..., Any], *args: Any, **kwargs: Any,
    ) -> Any:
        if not self.enabled:
            return original(*args, **kwargs)

        enter_ns = clock_gettime_ns(CLOCK_MONOTONIC_RAW)
        dimensions = None
        previous_dimensions = self.batch_dimensions
        if body_signature is not None:
            # Read the tensors passed to the model after the native backend has applied padding.
            arguments = ModelScopes.bound_arguments(body_signature, args, kwargs)
            dimensions = ModelScopes.model_dimensions(arguments)
            self.batch_dimensions = previous_dimensions | dimensions
        elif role == "experts":
            tokens = previous_dimensions["model_tokens"] // module_obj.moe_ep_size
            self.batch_dimensions = previous_dimensions | {"expert_input_tokens": tokens}
        elif role == "expert_compute":
            received = int(args[0].hidden_states.shape[0])
            self.batch_dimensions = previous_dimensions | {"expert_received_tokens": received}

        try:
            with self.scope(role, site, implementation, dimensions=dimensions, entered=enter_ns) as scope:
                if role == "embedding":
                    return self.timed_embedding(module_obj, scope, original, *args, **kwargs)
                if role != "attention":
                    return self.timed_call(scope, original, *args, **kwargs)

                previous_attention = self.attention_layer
                self.attention_layer = module_obj
                try:
                    return self.timed_call(scope, original, *args, **kwargs)
                finally:
                    self.attention_layer = previous_attention
        finally:
            self.batch_dimensions = previous_dimensions

    def install_leaves(self) -> None:
        hooks: dict[str, Callable[..., Any]] = {
            f"{SYMBOLS.unquantized_linear_method}.apply": self.linear,
            f"{SYMBOLS.rms_norm}.forward_npu": self.norm,
            f"{SYMBOLS.silu_and_mul}.forward_npu": partial(self.dtype_leaf, "swiglu", 1),
            f"{SYMBOLS.rotary_embedding}.forward_npu": partial(self.dtype_leaf, "rope", 2),
            SYMBOLS.split_qkv_rmsnorm_rope: partial(self.dtype_leaf, "rope", 0),
            f"{SYMBOLS.mha_pool}.set_kv_buffer": self.kv_write,
        }
        for kernel, backend in ModelScopes.attention_kernels:
            hooks[kernel] = partial(self.attention_kernel, backend)

        HookTable.group({target: self.selected_leaf(callback) for target, callback in hooks.items()}).install()

    def selected_leaf(self, callback: Callable[..., Any]) -> Callable[..., Any]:
        def invoke(original: Callable[..., Any], *args: Any, **kwargs: Any) -> Any:
            if self.enabled and self.parent.get():
                return callback(original, *args, **kwargs)
            return original(*args, **kwargs)
        return invoke

    def has_symbolic_rows(self, tensor: "torch.Tensor") -> bool:
        if not tensor.shape:
            return False
        match self.scopes[self.parent.get()]["role"]:
            case "expert_compute":
                names = ("expert_received_tokens", "expert_input_tokens")
            case "experts":
                names = ("expert_input_tokens",)
            case _:
                names = ("model_tokens", "input_tokens")
        rows = tensor.shape[0]
        return any(self.batch_dimensions.get(name) == rows for name in names)

    def timed_leaf(
        self, role: str | None, entered: int, original: Callable[..., Any], *args: Any, **kwargs: Any,
    ) -> Any:
        if role is None:
            self.record_auxiliary(entered)
            return original(*args, **kwargs)
        with self.native_call(role, original, entered=entered) as scope:
            return self.timed_call(scope, original, *args, **kwargs)

    def linear(
        self, original: Callable[..., Any], method: Any, layer: Any, x: "torch.Tensor",
        bias: "torch.Tensor | None" = None,
    ) -> Any:
        enter_ns = clock_gettime_ns(CLOCK_MONOTONIC_RAW)
        ok = self.has_symbolic_rows(x) and ModelScopes.gemm_layout(layer.weight, x, self.dtype_bytes) is not None
        return self.timed_leaf("dense_gemm" if ok else None, enter_ns, original, method, layer, x, bias)

    def logits(
        self, original: Callable[..., Any], hidden_states: "torch.Tensor", lm_head: Any, *args: Any, **kwargs: Any,
    ) -> Any:
        if not self.enabled or not self.parent.get():
            return original(hidden_states, lm_head, *args, **kwargs)
        enter_ns = clock_gettime_ns(CLOCK_MONOTONIC_RAW)
        has_rows = (hidden_states.shape[0] == self.batch_dimensions.get("model_members")
                    or self.has_symbolic_rows(hidden_states))
        ok = (has_rows and ModelScopes.logits_supported(original, lm_head)
              and ModelScopes.gemm_layout(lm_head.weight, hidden_states, self.dtype_bytes) is not None)
        return self.timed_leaf("dense_gemm" if ok else None, enter_ns, original, hidden_states, lm_head,
                               *args, **kwargs)

    def norm(
        self, original: Callable[..., Any], module: Any, x: "torch.Tensor", residual: "torch.Tensor | None" = None,
        post_residual_addition: "torch.Tensor | None" = None,
    ) -> Any:
        enter_ns = clock_gettime_ns(CLOCK_MONOTONIC_RAW)
        dtype = str(x.dtype).removeprefix("torch.")
        tokens = self.batch_dimensions.get("model_tokens", 0)
        has_rows = self.has_symbolic_rows(x) or (x.ndim == 2 and tokens > 0 and x.shape[0] % tokens == 0)
        ok = post_residual_addition is None and dtype in self.dtype_bytes and has_rows
        role = ("add_rmsnorm" if residual is not None else "rmsnorm") if ok else None
        return self.timed_leaf(role, enter_ns, original, module, x, residual, post_residual_addition)

    def dtype_leaf(self, role: str, index: int, original: Callable[..., Any], *args: Any, **kwargs: Any) -> Any:
        enter_ns = clock_gettime_ns(CLOCK_MONOTONIC_RAW)
        tensor = args[index]
        dtype = str(tensor.dtype).removeprefix("torch.")
        ok = self.has_symbolic_rows(tensor) and dtype in self.dtype_bytes
        return self.timed_leaf(role if ok else None, enter_ns, original, *args, **kwargs)

    def kv_write(
        self, original: Callable[..., Any], pool: Any, layer: Any, loc_info: Any,
        cache_k: "torch.Tensor", cache_v: "torch.Tensor", *args: Any, **kwargs: Any,
    ) -> Any:
        enter_ns = clock_gettime_ns(CLOCK_MONOTONIC_RAW)
        ok = (self.attention_layer is not None and self.batch_phase in {"prefill", "decode"}
              and cache_k.dtype == pool.dtype == pool.store_dtype
              and self.has_symbolic_rows(cache_k)
              and str(pool.dtype).removeprefix("torch.") in self.dtype_bytes)
        return self.timed_leaf("kv_cache_write" if ok else None, enter_ns, original, pool, layer, loc_info,
                               cache_k, cache_v, *args, **kwargs)

    def attention_kernel(
        self, backend: str, original: Callable[..., Any], *args: Any, **kwargs: Any,
    ) -> Any:
        enter_ns = clock_gettime_ns(CLOCK_MONOTONIC_RAW)
        layer = self.attention_layer
        ok = (layer is not None and self.batch_phase in {"prefill", "decode"}
              and ModelScopes.attention_supported(layer, backend, kwargs))
        return self.timed_leaf("paged_attention" if ok else None, enter_ns, original, *args, **kwargs)

    def run_batch(self, original: Callable[..., Any], scheduler: Any, batch: Any, *args: Any, **kwargs: Any) -> Any:
        enter_ns = clock_gettime_ns(CLOCK_MONOTONIC_RAW)
        work = self.batch_work(batch)
        members = work["members"]
        dimensions = BatchTensors.input_dimensions(sum(member["new_tokens"] for member in members), len(members))
        dimensions.update(BatchTensors.model_parameters(batch, dimensions["input_tokens"]))
        layout = dimensions | {"page_size": batch.token_to_kv_pool_allocator.page_size}
        dimensions.update(BatchTensors.attention_layout(scheduler.server_args.attention_backend, layout, members))

        previous_phase, previous_dimensions = self.batch_phase, self.batch_dimensions
        self.batch_phase = work["phase"]
        self.batch_dimensions = dict(dimensions)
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
            self.batch_phase, self.batch_dimensions = previous_phase, previous_dimensions

    def forward(self, original: Callable[..., Any], runner: Any, batch: Any, *args: Any, **kwargs: Any) -> Any:
        enter_ns = clock_gettime_ns(CLOCK_MONOTONIC_RAW)
        dimensions = BatchTensors.input_dimensions(batch.input_ids.numel(), batch.batch_size)
        with self.native_call("model", original, dimensions=dimensions, entered=enter_ns) as scope:
            return self.timed_call(scope, original, runner, batch, *args, **kwargs)

    def sample(self, original: Callable[..., Any], runner: Any, *args: Any, **kwargs: Any) -> Any:
        enter_ns = clock_gettime_ns(CLOCK_MONOTONIC_RAW)
        with self.native_call("sample", original, entered=enter_ns) as scope:
            return self.timed_call(scope, original, runner, *args, **kwargs)

    @contextmanager
    def auxiliary(self) -> Iterator[None]:
        if not self.enabled:
            yield
            return
        begin = clock_gettime_ns(CLOCK_MONOTONIC_RAW)
        try:
            yield
        finally:
            self.auxiliary_intervals.append([get_native_id(), begin, clock_gettime_ns(CLOCK_MONOTONIC_RAW)])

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
            "clock": "monotonic_raw_ns", "scopes": self.scopes,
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
            if self.host is not None:
                self.host.start(scheduler, rank, directory)
            else:
                self.specializations.start()
                if self.lightweight_profile is not None:
                    self.performance = self.lightweight_profile(directory)
                    self.performance.start()
        elif self.window.phase == "source":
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
        self.calls = []

    @property
    def active(self) -> bool:
        return self.window.phase == "source" and not self.window.drained

    def work(self, batch: Any) -> JsonObject | None:
        if batch is None or not batch.reqs:
            return None

        members = BatchTensors.members(batch)
        for member in members:
            member["id"] = self.aliases[member["id"]]
            del member["slot"]
        return {"phase": BatchTensors.phase(batch), "members": members}

    @staticmethod
    def measure(original: Callable[..., Any], *args: Any, **kwargs: Any) -> tuple[Any, dict[str, int]]:
        begin = clock_gettime_ns(CLOCK_MONOTONIC_RAW)
        process_begin = process_time_ns()
        thread_begin = thread_time_ns()
        result = original(*args, **kwargs)
        thread_cpu = thread_time_ns() - thread_begin
        process_cpu = process_time_ns() - process_begin
        return result, {
            "begin_raw_ns": begin, "end_raw_ns": clock_gettime_ns(CLOCK_MONOTONIC_RAW),
            "thread_cpu_ns": thread_cpu, "process_cpu_ns": process_cpu,
        }

    def select(self, original: Callable[..., Any], scheduler: Any) -> Any:
        if not self.active:
            return original(scheduler)

        batch, timing = self.measure(original, scheduler)
        self.calls.append({"call": "select", **timing, "work": self.work(batch)})
        return batch

    def invoke(
        self, call: str, original: Callable[..., Any], scheduler: Any, batch: Any, *args: Any, **kwargs: Any,
    ) -> Any:
        if not self.active:
            return original(scheduler, batch, *args, **kwargs)

        # Result processing can release native slots. Identify the batch before starting the clock.
        work = self.work(batch)
        result, timing = self.measure(original, scheduler, batch, *args, **kwargs)
        self.calls.append({"call": call, **timing, "work": work})
        return result

    def install(self) -> None:
        HookTable.group({
            SYMBOLS.scheduler_get_next_batch_to_run: self.select,
            SYMBOLS.scheduler_run_batch: partial(self.invoke, "run_batch"),
            SYMBOLS.scheduler_process_batch_result: partial(self.invoke, "process_result"),
        }).install()

    def document(self) -> JsonObject:
        return {"clock": "monotonic_raw_ns", "calls": self.calls}
