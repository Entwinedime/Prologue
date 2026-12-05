"""Record collectives and pipeline transfers at their native completion boundaries."""

import inspect
from collections.abc import Callable, Iterable, Iterator, Sequence
from contextlib import contextmanager
from contextvars import ContextVar
from dataclasses import dataclass
from functools import partial
from time import CLOCK_MONOTONIC_RAW, clock_gettime_ns
from typing import TYPE_CHECKING, Any

import torch
import torch.distributed as distributed

from prologue.common.capture import CapturedCall, JsonObject, ScopeParameters, ShapeRule
from prologue.integrations.frameworks.sglang.abi.hooks import HookTable
from prologue.integrations.frameworks.sglang.abi.symbols import SYMBOLS, resolve
from prologue.integrations.frameworks.sglang.observation.call_ports import tensor_ports
from prologue.integrations.frameworks.sglang.shared.transport import PipelineABI
from prologue.integrations.platforms.ascend.spec import ASCEND
from prologue.integrations.runtimes.pytorch.capture import GatherLayout


@dataclass(frozen=True, slots=True)
class CollectiveOperand:
    coordinator: Any
    tensor: Any
    gather_dim: int | None = None
    output: Any | None = None
    peer_rows: dict[str, list[int]] | None = None

    def implementation(self) -> JsonObject | None:
        communicator = getattr(self.coordinator, SYMBOLS.communicator_attribute, None)
        if self.coordinator is not None and (communicator is None or communicator.disabled):
            return None
        if not self.tensor.is_contiguous():
            return None

        operation = {"dimension": self.gather_dim} if self.gather_dim is not None else {"reduction": "sum"}
        return {
            "backend": ASCEND.collective_backend,
            "input_layout": "contiguous",
            **operation,
        }


if TYPE_CHECKING:
    import torch

    from prologue.integrations.frameworks.sglang.observation.timing import NativeHostSamples


CollectiveExchange = tuple[str, distributed.ProcessGroup, int | None, CollectiveOperand]
PendingReduction = tuple[CapturedCall, dict[str, int], JsonObject, JsonObject, int]


class DeviceCollectiveCuts:
    """Keep structural and CPU-only observations on the same native call boundaries."""

    def __init__(
        self,
        scopes: "NativeCommunications | NativeHostSamples",
        record_auxiliary: Callable[[int], None] | None = None,
        *,
        observe_all_reduce: Callable[[Callable[..., Any], Any, "torch.Tensor", int], Any] | None = None,
        single_thread: bool = False,
    ) -> None:
        self.scopes = scopes
        self.record_auxiliary = record_auxiliary
        self._observe_all_reduce = observe_all_reduce
        self.enclosing = ContextVar("native_communication", default=False)
        self.in_expert_exchange = ContextVar("native_expert_exchange", default=False)
        self._single_thread = single_thread
        self._enclosing = False
        self._in_expert_exchange = False

    def _guard_enclosing(self, call: Callable[..., Any], *args: Any, **kwargs: Any) -> Any:
        if self._single_thread:
            self._enclosing = True
            try:
                return call(*args, **kwargs)
            finally:
                self._enclosing = False

        token = self.enclosing.set(True)
        try:
            return call(*args, **kwargs)
        finally:
            self.enclosing.reset(token)

    def _guard_expert_exchange(self, call: Callable[..., Any], *args: Any, **kwargs: Any) -> Any:
        if self._single_thread:
            self._in_expert_exchange = True
            try:
                return call(*args, **kwargs)
            finally:
                self._in_expert_exchange = False

        token = self.in_expert_exchange.set(True)
        try:
            return call(*args, **kwargs)
        finally:
            self.in_expert_exchange.reset(token)

    def invoke_all_reduce(
        self,
        signature: inspect.Signature,
        original: Callable[..., Any],
        group: Any,
        *args: Any,
        **kwargs: Any,
    ) -> Any:
        scopes = self.scopes
        if (
            not scopes.enabled
            or group.world_size == 1
            or (self._enclosing if self._single_thread else self.enclosing.get())
        ):
            return original(group, *args, **kwargs)

        record_auxiliary = self.record_auxiliary
        enter_ns = clock_gettime_ns(CLOCK_MONOTONIC_RAW) if record_auxiliary is not None else None
        if len(args) == 1 and not kwargs and isinstance(args[0], torch.Tensor):
            tensor = args[0]
            wrong_device = tensor.is_cpu if self.device_type == "npu" else tensor.device.type != self.device_type
            if wrong_device:
                if enter_ns is not None:
                    record_auxiliary(enter_ns)
                return original(group, tensor)

            if self._observe_all_reduce is not None:
                entered = clock_gettime_ns(CLOCK_MONOTONIC_RAW) if enter_ns is None else enter_ns
                return self._guard_enclosing(self._observe_all_reduce, original, group, tensor, entered)

            operand = None if scopes.collective_at_root else CollectiveOperand(group, tensor)
            return self.exchange(
                original, ("communication", group.device_group, None, operand), enter_ns, group, tensor
            )

        exchange = self.group_operands(signature, original, group, args, kwargs)
        return self.exchange(original, exchange, enter_ns, group, *args, **kwargs)

    def invoke(
        self,
        signature: inspect.Signature,
        original: Callable[..., Any],
        group: Any,
        *args: Any,
        **kwargs: Any,
    ) -> Any:
        if (
            not self.scopes.enabled
            or group.world_size == 1
            or (self._enclosing if self._single_thread else self.enclosing.get())
        ):
            return original(group, *args, **kwargs)

        enter_ns = clock_gettime_ns(CLOCK_MONOTONIC_RAW) if self.record_auxiliary is not None else None
        exchange = self.group_operands(signature, original, group, args, kwargs)
        return self.exchange(original, exchange, enter_ns, group, *args, **kwargs)

    def group_operands(
        self,
        signature: inspect.Signature,
        original: Callable[..., Any],
        group: Any,
        args: tuple[Any, ...],
        kwargs: dict[str, Any],
    ) -> CollectiveExchange | None:
        bound = signature.bind(group, *args, **kwargs)
        bound.apply_defaults()
        arguments = bound.arguments

        tensors = tensor_ports(arguments, "arguments", self.proxy_type)
        if not any(tensor.device.type == self.device_type for _, tensor in tensors):
            return None

        root_rank = group.ranks[arguments["src"]] if original.__name__ == "broadcast" else None
        operand = None
        role = "communication"
        if original.__name__ == "all_gather" and arguments["output_tensor_list"] is None:
            tensor = arguments["input_"]
            operand = CollectiveOperand(group, tensor, arguments["dim"] % tensor.ndim)
            if self.scopes.collective_at_root:
                role = "gather"
        elif original.__name__ == "all_reduce" and not self.scopes.collective_at_root:
            operand = CollectiveOperand(group, arguments["input_"])
        elif original.__name__ in {"all_gather_into_tensor", "reduce_scatter_tensor", "all_to_all_single"}:
            source, target = arguments["input"], arguments["output"]
            rows = None
            if original.__name__ == "all_to_all_single":
                rows = {
                    "send": [source.shape[0] // group.world_size] * group.world_size,
                    "receive": [target.shape[0] // group.world_size] * group.world_size,
                }
            operand = CollectiveOperand(group, source, output=target, peer_rows=rows)

        return role, group.device_group, root_rank, operand

    def distributed(self, signature: inspect.Signature, original: Callable[..., Any], *args: Any, **kwargs: Any) -> Any:
        if (self._enclosing if self._single_thread else self.enclosing.get()) or not self.scopes.enabled:
            return original(*args, **kwargs)

        enter_ns = clock_gettime_ns(CLOCK_MONOTONIC_RAW) if self.record_auxiliary is not None else None
        exchange, wait_work = self.distributed_operands(signature, original, args, kwargs)
        return self.exchange(original, exchange, enter_ns, *args, wait_work=wait_work, **kwargs)

    def distributed_operands(
        self,
        signature: inspect.Signature,
        original: Callable[..., Any],
        args: tuple[Any, ...],
        kwargs: dict[str, Any],
    ) -> tuple[CollectiveExchange | None, bool]:
        arguments = signature.bind(*args, **kwargs)
        arguments.apply_defaults()
        tensors = tensor_ports(arguments.arguments, "arguments", self.proxy_type)
        if not any(tensor.device.type == self.device_type for _, tensor in tensors):
            return None, False

        wait_work = bool(arguments.arguments["async_op"])
        if wait_work:
            in_expert = self._in_expert_exchange if self._single_thread else self.in_expert_exchange.get()
            if not (in_expert and original.__name__ == "all_to_all_single"):
                raise ValueError("asynchronous native collectives need an explicit work-completion boundary")

        group = arguments.arguments["group"]
        if group is None:
            group = distributed.group.WORLD
        if distributed.get_world_size(group) == 1:
            return None, False

        root_rank = arguments.arguments.get("src")
        if arguments.arguments.get("group_src") is not None:
            root_rank = distributed.get_global_rank(group, arguments.arguments["group_src"])
        operand = None

        match original.__name__:
            case "reduce_scatter_tensor":
                operand = CollectiveOperand(None, arguments.arguments["input"], output=arguments.arguments["output"])
            case "all_gather_into_tensor":
                operand = CollectiveOperand(
                    None, arguments.arguments["input_tensor"], output=arguments.arguments["output_tensor"]
                )
            case "all_to_all_single":
                source, target = (arguments.arguments[name] for name in ("input", "output"))
                peers = distributed.get_world_size(group)
                rows = {
                    "send": list(arguments.arguments["input_split_sizes"] or [source.shape[0] // peers] * peers),
                    "receive": list(arguments.arguments["output_split_sizes"] or [target.shape[0] // peers] * peers),
                }
                operand = CollectiveOperand(None, source, output=target, peer_rows=rows)
            case "all_reduce":
                operand = CollectiveOperand(None, arguments.arguments["tensor"])

        return ("communication", group, root_rank, operand), wait_work

    def exchange(
        self,
        original: Callable[..., Any],
        exchange: CollectiveExchange | None,
        entered: int | None,
        *args: Any,
        wait_work: bool = False,
        **kwargs: Any,
    ) -> Any:
        if exchange is None:
            if entered is not None:
                self.record_auxiliary(entered)
            return original(*args, **kwargs)

        # Public group methods may call each other; record one scope for each native exchange.
        if wait_work:

            def run() -> Any:
                work = original(*args, **kwargs)
                work.wait()
                return work
        else:
            run = partial(original, *args, **kwargs)

        if entered is None:
            return self._guard_enclosing(self.scopes.observe_exchange, original, *exchange, run)
        return self._guard_enclosing(self.scopes.observe_exchange, original, *exchange, run, entered=entered)

    def install(self, expert_exchange: Callable[..., Any] | None = None) -> None:
        GroupCoordinator = resolve(SYMBOLS.group_coordinator)

        # All calls in this observer share one deployment and native ABI.
        self.device_type = ASCEND.device_type
        self.proxy_type = resolve(SYMBOLS.pp_proxy_tensors)

        for name in (
            "all_reduce",
            "quant_all_reduce",
            "all_gather",
            "all_gather_into_tensor",
            "reduce_scatter",
            "reduce_scatter_tensor",
            "all_to_all_single",
            "broadcast",
        ):
            target = f"{SYMBOLS.group_coordinator}.{name}"
            sig = inspect.signature(getattr(GroupCoordinator, name))
            handler = self.invoke_all_reduce if name == "all_reduce" else self.invoke
            HookTable.around(target, partial(handler, sig))

        for name in (
            "all_gather_into_tensor",
            "reduce_scatter_tensor",
            "all_to_all_single",
            "all_gather",
            "all_reduce",
            "broadcast",
        ):
            target = f"torch.distributed.{name}"
            HookTable.around(target, partial(self.distributed, inspect.signature(getattr(distributed, name))))

        if expert_exchange is not None:
            guarded = partial(self._guard_expert_exchange, expert_exchange)
            for name in ("dispatch", "combine"):
                target = f"{SYMBOLS.deep_ep_dispatcher}.{name}"
                HookTable.around(target, guarded)


class NativeCommunications:
    def __init__(self, observation: Any) -> None:
        self.observation = observation
        self.cuts = DeviceCollectiveCuts(self)
        self.orders = {}
        self.action = None
        self.pending_reductions = []

    def reset(self) -> None:
        self.orders.clear()
        self.action = None
        self.pending_reductions.clear()

    @property
    def enabled(self) -> bool:
        return self.observation.active and self.observation.selected

    @property
    def collective_at_root(self) -> bool:
        return self.observation.capture.current.get() == 0

    @contextmanager
    def local_exchange(
        self,
        operation: str,
        source: "torch.Tensor",
        outputs: Sequence["torch.Tensor"],
    ) -> Iterator[None]:
        owner = self.observation
        scope = owner.capture.current.get()
        if not self.enabled or "communication" not in owner.capture.scopes[scope]:
            yield
            return

        # These markers locate the target protocol service. Elapsed time between them belongs to acquisition.
        runtime = owner.capture.runtime
        begin = runtime.point(scope, "exchange_begin")
        yield
        end = runtime.point(scope, "exchange_end")

        with owner.tensors.metadata():
            owner.capture.scopes[scope].setdefault("local_exchanges", []).append(
                {
                    "operation": operation,
                    "begin": begin,
                    "end": end,
                    "bytes": source.numel() * source.element_size(),
                    "dtype": str(source.dtype),
                }
            )

            for tensor in outputs:
                owner.tensors.written(tensor)

    def observe_exchange(
        self,
        original: Callable[..., Any],
        role: str,
        group: distributed.ProcessGroup,
        root_rank: int | None,
        operand: CollectiveOperand | None,
        run: Callable[[], Any],
    ) -> Any:
        self.observation.close_pre_collective_leaf()
        if operand is None:
            with self.exchange(original, group, root_rank=root_rank, role=role):
                return run()

        if operand.output is not None:
            return self.buffer_exchange(original, group, operand, run)
        if operand.gather_dim is None:
            return self.reduce(original, group, operand, run)

        owner = self.observation
        standalone = role == "gather"
        tensor, dim, peers = operand.tensor, operand.gather_dim, operand.coordinator.world_size
        with owner.tensors.metadata():
            parameters = PipelineABI.tensor_parameters(tensor)
            shape = list(parameters)
            parent_shape = shape if standalone else owner.tensors.shape_rule(tensor)
            relations = {} if standalone else dict(zip(shape, parent_shape, strict=True))

        suffix, use = ("", "device") if standalone else (".layout", "metadata")
        with self.exchange(
            original, group, root_rank=root_rank, role=role, parameters=parameters, arguments=relations
        ) as call:
            with owner.tensors.metadata():
                implementation = operand.implementation()
                if implementation is not None:
                    call.record["bindings"]["local_implementation"] = implementation

                call.record["guards"] = [GatherLayout.guard(tuple(tensor.shape), shape, dim, peers)]
                descriptor = owner.tensors.observe(tensor, None) | {"shape_rule": shape}
                call.port(f"input{suffix}", "input", descriptor, use=use)

                if standalone:
                    call.record["bindings"]["collective"] = PipelineABI.gather_condition(
                        tensor, dim, call.record["bindings"]["collective_group"]
                    )

            result = run()
            output_shape = list(shape)
            output_shape[dim] = ["mul", peers, shape[dim]]
            call.port(
                f"output{suffix}",
                "output",
                {**owner.tensors.observe(result, None), "shape_rule": output_shape},
                use=use,
            )

            # Local axis names belong to this call; later callers see the producer's enclosing expressions.
            with owner.tensors.metadata():
                parent_output = list(parent_shape)
                parent_output[dim] = ["mul", peers, parent_shape[dim]]
                owner.tensors.declare_shape(
                    result, parent_output, scope=call.identity if standalone else call.record["parent"]
                )

            return result

    def buffer_exchange(
        self,
        original: Callable[..., Any],
        group: distributed.ProcessGroup,
        operand: CollectiveOperand,
        run: Callable[[], Any],
    ) -> Any:
        owner = self.observation
        parent = owner.capture.scopes[owner.capture.current.get()]
        with self.exchange(original, group) as call:
            backend = "hccl_a2a" if operand.peer_rows is not None else "hccl"
            call.record["bindings"]["local_implementation"] = {"backend": backend}
            if operand.peer_rows is not None:
                call.record["peer_rows"] = operand.peer_rows

            with owner.tensors.metadata():
                peers = len(call.record["communication"]["members"])
                shapes = self.buffer_shapes(parent, original.__name__, operand, peers)
                if shapes is not None:
                    source = owner.tensors.observe(operand.tensor, None)
                    call.port("input.layout", "input", {**source, "shape_rule": shapes[0]}, use="metadata")

            result = run()
            if shapes is not None:
                target = owner.tensors.observe(operand.output, None)
                call.port("output.layout", "output", {**target, "shape_rule": shapes[1]}, use="metadata")

            return result

    @staticmethod
    def buffer_shapes(
        parent: JsonObject,
        operation: str,
        operand: CollectiveOperand,
        peers: int,
    ) -> tuple[list[ShapeRule], list[ShapeRule]] | None:
        source, target = list(operand.tensor.shape), list(operand.output.shape)
        if operand.peer_rows is not None:
            parent_op = parent.get("communication", {}).get("operation")
            if parent_op in {"dispatch", "combine"}:
                params = parent["parameters"]
                local_tokens = params["expert_input_tokens"]
                received_tokens = params["expert_received_tokens"]
                routed, received = (source, target) if parent_op == "dispatch" else (target, source)
                if local_tokens > 0 and routed[0] % local_tokens == 0 and received[0] == received_tokens:
                    top_k = routed[0] // local_tokens
                    routed[0] = "expert_input_tokens" if top_k == 1 else ["mul", top_k, "expert_input_tokens"]
                    received[0] = "expert_received_tokens"
            return source, target
        if parent["role"] == "layer":
            # TP scatter and gather exchange the same hidden width across whole or sharded batch rows.
            full = parent["parameters"]["model_tokens"]
            local = full // peers
            scatter = operation == "reduce_scatter_tensor"
            wide, narrow = (source, target) if scatter else (target, source)

            if full % peers != 0 or wide[0] != full or narrow[0] != local or wide[1:] != narrow[1:]:
                return None
            wide[0], narrow[0] = "model_tokens", ["floor_div", "model_tokens", peers]
            return source, target

        # Scheduler metadata and the native expert histogram have a fixed ABI for this domain.
        if (
            parent["implementation"] == SYMBOLS.mlp_sync_batch_info_all_gather
            or parent.get("communication", {}).get("operation") == "dispatch"
        ):
            return source, target
        return None

    def reduce(
        self,
        original: Callable[..., Any],
        group: distributed.ProcessGroup,
        operand: CollectiveOperand,
        run: Callable[[], Any],
    ) -> Any:
        tensors = self.observation.tensors
        with tensors.metadata():
            parent_shape = tensors.declared_shape(operand.tensor)
            parameters = PipelineABI.tensor_parameters(operand.tensor)
            storage = tensors.storage(operand.tensor)
            source = tensors.observe(operand.tensor, None)
            implementation = operand.implementation()

        # The collective preserves geometry even when its backend mutates the input storage.
        with self.exchange(original, group, parameters={}, arguments={}) as call:
            result = run()
            output = operand.tensor if operand.coordinator is None else result
            with tensors.metadata():
                # A native reduction can write its aliased result below PyTorch dispatch. Publish that change exactly
                # once.
                if tensors.storage(output) is storage and storage.version == source["version"]:
                    tensors.written(output)

            if parent_shape is None:
                returned = tensors.observe(output, None)
                self.pending_reductions.append((call, parameters, source, implementation, returned["value"]))
            else:
                self.bind_reduction(call, parameters, source, implementation, parent_shape)

            return result

    @staticmethod
    def bind_reduction(
        call: CapturedCall,
        parameters: dict[str, int],
        source: JsonObject,
        implementation: JsonObject | None,
        parent_shape: list[ShapeRule],
    ) -> None:
        call.record["parameters"] = parameters
        call.record["arguments"] = dict(zip(parameters, parent_shape, strict=True))
        if implementation is not None:
            call.record["bindings"]["local_implementation"] = implementation
        call.port("input.layout", "input", {**source, "shape_rule": list(parameters)}, use="metadata")

    def row_projection(
        self,
        original: Callable[..., Any],
        layer: Any,
        input_: "torch.Tensor",
        *args: Any,
        **kwargs: Any,
    ) -> Any:
        if not self.enabled or layer.tp_size == 1:
            return original(layer, input_, *args, **kwargs)
        first = len(self.pending_reductions)
        result = original(layer, input_, *args, **kwargs)

        if first == len(self.pending_reductions):
            return result

        tensors = self.observation.tensors
        output, _ = result
        with tensors.metadata():
            input_rule = tensors.declared_shape(input_)
            if input_rule is None or tuple(output.shape) != (*input_.shape[:-1], layer.output_size):
                return result

        # The native projection preserves leading axes and owns the output feature width.
        returned = tensors.observe(output, [*input_rule[:-1], layer.output_size])
        for index in reversed(range(first, len(self.pending_reductions))):
            if self.bind_returned_reduction(self.pending_reductions[index], (returned,)):
                del self.pending_reductions[index]

        return result

    def bind_returned_reduction(self, pending: PendingReduction, outputs: Iterable[JsonObject | None]) -> bool:
        call, parameters, source, implementation, value = pending
        # Only a declaration for the exact tensor version can identify the operand's layout.
        for tensor in outputs:
            if tensor and tensor["value"] == value and "shape_rule" in tensor:
                self.bind_reduction(call, parameters, source, implementation, tensor["shape_rule"])
                return True
        return False

    def bind_returned_operands(self) -> None:
        scopes = self.observation.capture.scopes
        for pending in self.pending_reductions:
            call, *_ = pending
            parent = scopes[call.record["parent"]]
            self.bind_returned_reduction(
                pending, (port.get("tensor") for port in parent["ports"] if port["direction"] == "output")
            )
        self.pending_reductions.clear()

    @contextmanager
    def exchange(
        self,
        original: Callable[..., Any],
        group: distributed.ProcessGroup,
        *,
        root_rank: int | None = None,
        role: str = "communication",
        parameters: dict[str, int] | None = None,
        arguments: dict[str, ShapeRule] | None = None,
    ) -> Iterator[CapturedCall]:
        owner = self.observation
        root = owner.capture.current.get()
        while owner.capture.scopes[root]["parent"] not in (None, 0):
            root = owner.capture.scopes[root]["parent"]

        if root != self.action:
            self.action = root
            self.orders.clear()
        offset = owner.description["rank_offset"]
        group_role = owner.groups.name(group)
        descriptor = owner.worker_roles[str(owner.parallel["rank"])]["groups"][group_role]
        members, channel = descriptor["members"], descriptor["channel"]
        order = self.orders.get(channel, 0)
        self.orders[channel] = order + 1

        work = owner.pipeline.messages.work() if role == "gather" and owner.description["pp_size"] > 1 else None
        with owner.call(role, original, parameters=parameters, arguments=arguments, work=work, device=True) as call:
            call.record["bindings"]["collective_group"] = group_role
            call.record["communication"] = {
                "channel": channel,
                "operation": original.__name__,
                "members": members,
                "required": members if root_rank is None else [offset + root_rank],
                "rank": offset + distributed.get_rank(),
                "order": order,
            }
            yield call

    def experts(self, original: Callable[..., Any], dispatcher: Any, *args: Any, **kwargs: Any) -> Any:
        owner = self.observation
        if not owner.active or not owner.selected:
            return original(dispatcher, *args, **kwargs)

        # SGLang supplies this process group to DeepEP; dispatch/combine include their local preparation and
        # completion waits.
        group = resolve(SYMBOLS.get_tp_group)()
        implementation = dispatcher._get_impl()
        if implementation.group is not group.device_group:
            raise ValueError("DeepEP dispatcher uses a different native communication group")

        bound = inspect.signature(original).bind(dispatcher, *args, **kwargs)
        dispatch = original.__name__ == "dispatch"
        tensor = bound.arguments["hidden_states"] if dispatch else bound.arguments["combine_input"].hidden_states

        # The layout all-gather owns its own rendezvous inside dispatch; the enclosing call owns AllToAllV and local
        # work.
        with self.exchange(original, implementation.group) as call:
            call.record["bindings"]["local_implementation"] = {"backend": "deepep"}
            handle = None if dispatch else implementation.handle
            rows = "expert_input_tokens" if dispatch else "expert_received_tokens"
            owner.experts.port(call, "hidden_states", "input", tensor, rows)
            result = original(dispatcher, *args, **kwargs)

            if dispatch:
                handle = implementation.handle
            sent, received = list(handle["input_splits"]), list(handle["output_splits"])
            if not dispatch:
                sent, received = received, sent

            exchange = call.record["communication"]
            exchange["required"] = [
                rank
                for rank, send, receive in zip(exchange["members"], sent, received, strict=True)
                if rank == exchange["rank"] or send or receive
            ]
            parameter = ScopeParameters(owner.capture.scopes).resolve("expert_received_tokens", call.identity)
            call.record["bindings"]["required_peers"] = parameter.name
            call.record["peer_rows"] = {"send": sent, "receive": received}

            rows = "expert_received_tokens" if dispatch else "expert_input_tokens"
            owner.experts.port(call, "hidden_states", "output", result.hidden_states if dispatch else result, rows)
            if dispatch and result.hidden_states_scale is not None:
                owner.experts.port(call, "scales", "output", result.hidden_states_scale, rows)

            return result

    def install(self) -> None:
        self.cuts.install(self.experts)
        HookTable.around(SYMBOLS.row_parallel_linear_forward, self.row_projection)
