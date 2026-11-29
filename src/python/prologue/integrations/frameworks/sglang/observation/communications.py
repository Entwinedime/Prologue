"""Record collectives and pipeline transfers at their native completion boundaries."""

from __future__ import annotations

import inspect
from contextlib import contextmanager
from contextvars import ContextVar
from dataclasses import dataclass
from functools import partial
from time import CLOCK_MONOTONIC_RAW, clock_gettime_ns
from typing import Any

import torch.distributed as distributed

from prologue.common.observation import ScopeParameters
from prologue.integrations.bindings import platform_domain
from prologue.integrations.frameworks.sglang.abi.hooks import HookTable
from prologue.integrations.frameworks.sglang.abi.registry import resolve, symbols
from prologue.integrations.frameworks.sglang.observation.call_ports import tensor_ports
from prologue.integrations.frameworks.sglang.shared.pipeline_calls import PipelineABI
from prologue.integrations.runtimes.pytorch.capture import GatherLayout


@dataclass
class CollectiveOperand:
    coordinator: Any
    tensor: Any
    gather_dim: int | None = None
    output: Any | None = None

    def implementation(self):
        communicator = getattr(self.coordinator, symbols().communicator_attribute)
        if communicator is None or communicator.disabled or not self.tensor.is_contiguous():
            return None

        operation = {"dimension": self.gather_dim} if self.gather_dim is not None else {"reduction": "sum"}
        return {
            "backend": f"{type(communicator).__module__}.{type(communicator).__qualname__}",
            "input_layout": "contiguous", **operation,
        }


class DeviceCollectiveCuts:
    """Keep structural and CPU-only observations on the same native call boundaries."""

    def __init__(self, scopes, record_auxiliary=None) -> None:
        self.scopes = scopes
        self.record_auxiliary = record_auxiliary
        self.enclosing = ContextVar("native_communication", default=False)

    def invoke(self, signature, original, group, *args, **kwargs):
        if not self.scopes.enabled or group.world_size == 1 or self.enclosing.get():
            return original(group, *args, **kwargs)

        enter_ns = clock_gettime_ns(CLOCK_MONOTONIC_RAW) if self.record_auxiliary is not None else None
        exchange = self.group_operands(signature, original, group, args, kwargs)
        return self.exchange(original, exchange, enter_ns, group, *args, **kwargs)

    def group_operands(self, signature, original, group, args, kwargs):

        # The native all_reduce hot path has one positional tensor and no optional arguments to bind.
        if original.__name__ == "all_reduce" and len(args) == 1 and not kwargs:
            arguments = {"input_": args[0]}
        else:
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
        elif original.__name__ in {"all_gather_into_tensor", "reduce_scatter_tensor"}:
            operand = CollectiveOperand(group, arguments["input"], output=arguments["output"])

        return role, group.device_group, root_rank, operand

    def distributed(self, signature, original, *args, **kwargs):
        if not self.scopes.enabled or self.enclosing.get():
            return original(*args, **kwargs)

        enter_ns = clock_gettime_ns(CLOCK_MONOTONIC_RAW) if self.record_auxiliary is not None else None
        exchange = self.distributed_operands(signature, original, args, kwargs)
        return self.exchange(original, exchange, enter_ns, *args, **kwargs)

    def distributed_operands(self, signature, original, args, kwargs):
        arguments = signature.bind(*args, **kwargs)
        arguments.apply_defaults()
        tensors = tensor_ports(arguments.arguments, "arguments", self.proxy_type)
        if not any(tensor.device.type == self.device_type for _, tensor in tensors):
            return None

        if arguments.arguments["async_op"]:
            raise ValueError("asynchronous native collectives need an explicit work-completion boundary")

        group = arguments.arguments["group"]
        if group is None:
            group = distributed.group.WORLD
        if distributed.get_world_size(group) == 1:
            return None

        root_rank = arguments.arguments.get("src")
        if arguments.arguments.get("group_src") is not None:
            root_rank = distributed.get_global_rank(group, arguments.arguments["group_src"])
        operand = None

        if original.__name__ == "all_gather_into_tensor":
            operand = CollectiveOperand(
                None, arguments.arguments["input_tensor"], output=arguments.arguments["output_tensor"]
            )

        return "communication", group, root_rank, operand

    def exchange(self, original, exchange, entered, *args, **kwargs):
        if exchange is None:
            if entered is not None:
                self.record_auxiliary(entered)
            return original(*args, **kwargs)

        # Public group methods may call each other; record one scope for each native exchange.
        run = partial(original, *args, **kwargs)
        token = self.enclosing.set(True)
        try:
            if entered is None:
                return self.scopes.observe_exchange(original, *exchange, run)
            return self.scopes.observe_exchange(original, *exchange, run, entered=entered)
        finally:
            self.enclosing.reset(token)

    def install(self, expert_exchange=None) -> None:
        GroupCoordinator = resolve(symbols().group_coordinator)

        # All calls in this observer share one deployment and native ABI.
        self.device_type = platform_domain().device_type
        self.proxy_type = resolve(symbols().pp_proxy_tensors)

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
            target = f"{symbols().group_coordinator}.{name}"
            HookTable.around(target, partial(self.invoke, inspect.signature(getattr(GroupCoordinator, name))))

        for name in ("all_gather_into_tensor", "all_gather", "all_reduce", "broadcast"):
            target = f"torch.distributed.{name}"
            HookTable.around(target, partial(self.distributed, inspect.signature(getattr(distributed, name))))

        if expert_exchange is not None:
            for name in ("dispatch", "combine"):
                target = f"{symbols().deep_ep_dispatcher}.{name}"
                HookTable.around(target, expert_exchange)


class NativeCommunications:
    def __init__(self, observation: Any) -> None:
        self.observation = observation
        self.cuts = DeviceCollectiveCuts(self)
        self.orders = {}
        self.action = None
        self.pending_reductions = []

    @property
    def enabled(self):
        return self.observation.active and self.observation.selected

    @property
    def collective_at_root(self):
        return self.observation.capture.current.get() == 0

    @contextmanager
    def local_exchange(self, operation, source, outputs):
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
            owner.capture.scopes[scope].setdefault("local_exchanges", []).append({
                "operation": operation, "begin": begin, "end": end, "bytes": source.numel() * source.element_size(),
                "dtype": str(source.dtype),
            })

            for tensor in outputs:
                owner.tensors.written(tensor)

    def observe_exchange(self, original, role, group, root_rank, operand, run):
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
                call.port(
                    f"input{suffix}", "input", {**owner.tensors.observe(tensor, None), "shape_rule": shape}, use=use
                )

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

    def buffer_exchange(self, original, group, operand, run):
        owner = self.observation
        parent = owner.capture.scopes[owner.capture.current.get()]
        with self.exchange(original, group) as call:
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
    def buffer_shapes(parent, operation, operand, peers):
        source, target = list(operand.tensor.shape), list(operand.output.shape)
        if parent["role"] == "layer":

            # TP scatter and gather exchange the same hidden width across whole or sharded batch rows.
            full = parent["parameters"]["model_tokens"]
            local = full // peers
            scatter = operation == "reduce_scatter_tensor"
            wide, narrow = (source, target) if scatter else (target, source)

            if full % peers != 0 or wide[0] != full or narrow[0] != local or wide[1:] != narrow[1:]:
                raise ValueError("collective buffer differs from the declared TP row layout")
            wide[0], narrow[0] = "model_tokens", ["floor_div", "model_tokens", peers]
            return source, target

        # Scheduler metadata and the native expert histogram have a fixed ABI for this domain.
        if (parent["implementation"] == symbols().mlp_sync_batch_info_all_gather
                or parent.get("communication", {}).get("operation") == "dispatch"):
            return source, target
        return None

    def reduce(self, original, group, operand, run):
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
            with tensors.metadata():

                # A native reduction can write its aliased result below PyTorch dispatch. Publish that change exactly
                # once.
                if tensors.storage(result) is storage and storage.version == source["version"]:
                    tensors.written(result)

            if parent_shape is None:
                returned = tensors.observe(result, None)
                self.pending_reductions.append((call, parameters, source, implementation, returned["value"]))
            else:
                self.bind_reduction(call, parameters, source, implementation, parent_shape)

            return result

    @staticmethod
    def bind_reduction(call, parameters, source, implementation, parent_shape):
        call.record["parameters"] = parameters
        call.record["arguments"] = dict(zip(parameters, parent_shape, strict=True))
        if implementation is not None:
            call.record["bindings"]["local_implementation"] = implementation
        call.port("input.layout", "input", {**source, "shape_rule": list(parameters)}, use="metadata")

    def row_projection(self, original, layer, input_, *args, **kwargs):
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

    def bind_returned_reduction(self, pending, outputs):
        call, parameters, source, implementation, value = pending
        rule = None

        # Only a declaration for the exact tensor version can identify the operand's layout.
        for tensor in outputs:
            if not tensor or tensor["value"] != value or "shape_rule" not in tensor:
                continue
            if (tensor["dtype"], tensor["shape"]) != (source["dtype"], source["shape"]):
                raise ValueError("native all-reduce changed the dtype or shape of its operand")
            if rule is not None and rule != tensor["shape_rule"]:
                raise ValueError("the same returned reduction has conflicting shape declarations")

            rule = tensor["shape_rule"]

        if rule is None:
            return False
        self.bind_reduction(call, parameters, source, implementation, rule)
        return True

    def bind_returned_operands(self):
        scopes = self.observation.capture.scopes
        for pending in self.pending_reductions:
            call, *_ = pending
            parent = scopes[call.record["parent"]]
            self.bind_returned_reduction(
                pending, (port.get("tensor") for port in parent["ports"] if port["direction"] == "output")
            )
        self.pending_reductions.clear()

    @contextmanager
    def exchange(self, original, group, *, root_rank=None, role="communication", parameters=None, arguments=None):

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
                "channel": channel, "operation": original.__name__, "members": members,
                "required": members if root_rank is None else [offset + root_rank],
                "rank": offset + distributed.get_rank(), "order": order,
            }
            yield call

    def experts(self, original, dispatcher, *args, **kwargs):
        owner = self.observation
        if not owner.active or not owner.selected:
            return original(dispatcher, *args, **kwargs)

        # SGLang supplies this process group to DeepEP; dispatch/combine include their local preparation and
        # completion waits.
        group = resolve(symbols().get_tp_group)()
        implementation = dispatcher._get_impl()
        if implementation.group is not group.device_group:
            raise ValueError("DeepEP dispatcher uses a different native communication group")

        bound = inspect.signature(original).bind(dispatcher, *args, **kwargs)
        dispatch = original.__name__ == "dispatch"
        tensor = bound.arguments["hidden_states"] if dispatch else bound.arguments["combine_input"].hidden_states

        # The layout all-gather owns its own rendezvous inside dispatch; the enclosing call owns AllToAllV and local
        # work.
        with self.exchange(original, implementation.group) as call:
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
                rank for rank, send, receive in zip(exchange["members"], sent, received, strict=True)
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
        HookTable.around(symbols().row_parallel_linear_forward, self.row_projection)
