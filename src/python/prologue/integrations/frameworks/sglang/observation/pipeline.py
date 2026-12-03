"""Observe pipeline host and device streams with their native signal generations."""

import inspect
from collections.abc import Callable, Iterator
from contextlib import AbstractContextManager, contextmanager
from contextvars import ContextVar
from functools import partial
from typing import TYPE_CHECKING, Any

import torch.distributed as distributed

from prologue.common.capture import CapturedCall, JsonObject
from prologue.integrations.frameworks.sglang.abi.hooks import HookTable
from prologue.integrations.frameworks.sglang.abi.symbols import SYMBOLS
from prologue.integrations.frameworks.sglang.observation.call_ports import enabled_hook
from prologue.integrations.frameworks.sglang.shared.batches import BatchTensors
from prologue.integrations.frameworks.sglang.shared.transport import PipelineABI, PipelineMessages
from prologue.integrations.platforms.ascend.spec import ASCEND
from prologue.integrations.runtimes.pytorch.capture import NativeSignals

if TYPE_CHECKING:
    import torch

    from prologue.integrations.frameworks.sglang.observation.call_ports import NativeModelObservation
    from prologue.integrations.frameworks.sglang.observation.observers import SGLangObservation
    from prologue.integrations.frameworks.sglang.observation.timing import NativeHostSamples


class PipelineCuts:
    def __init__(
        self, calls: "NativeModelObservation | NativeHostSamples", current: ContextVar[int], runtime: Any = None,
    ) -> None:
        self.calls = calls
        self.current = current
        self.messages = PipelineMessages(calls)
        self.signals = NativeSignals(current, self.site_scope, self.messages, runtime)

    def wait_stream(self, original: Callable[..., Any], stream: "torch.Stream", other: "torch.Stream") -> Any:
        if not self.calls.enabled or self.current.get() != 0:
            return original(stream, other)
        streams = PipelineABI.streams(self.calls.scheduler, stream, other)
        work = self.messages.work()
        work["context"]["streams"] = streams
        with self.site_scope(
            "stream_wait", original, work=work, bindings={"streams": streams}, device=True, stream=stream
        ):
            return original(stream, other)

    def install(self, device_api: Any) -> None:
        self.messages.install()
        self.transfers.install()
        scheduler = SYMBOLS.scheduler + "."
        hooks = {"_pp_launch_batch": self.launch, "_pp_prep_batch_result": self.prepare,
                 "_pp_make_skip_output_result": self.skip_output}
        HookTable.group({
            scheduler + name: enabled_hook(self.observation, hook) for name, hook in hooks.items()
        }).install()

        for name in ("record", "wait", "synchronize", "query"):
            HookTable.around(f"{device_api}.Event.{name}", getattr(self.signals, name))
        HookTable.around(f"{device_api}.Stream.wait_stream", self.wait_stream)


class PipelineScopes(PipelineCuts):
    def __init__(self, observation: "SGLangObservation") -> None:
        super().__init__(observation.calls, observation.capture.current, observation.capture.runtime)
        self.observation = observation
        self.transfers = NativeTransfers(observation, self.messages)

    def site_scope(
        self, role: str, original: Callable[..., Any], *, work: JsonObject, device: bool,
        stream: "torch.Stream | None", bindings: JsonObject | None = None,
    ) -> CapturedCall:
        return self.observation.capture.call(
            role, original.__qualname__, f"{original.__module__}.{original.__qualname__}", parameters={},
            work=work, bindings=bindings, device=device, stream=stream,
        )

    def launch(
        self, original: Callable[..., Any], scheduler: Any, mb_id: int, pp_proxy_tensors: Any, mb_metadata: Any,
        last_rank_comm_queue: Any,
    ) -> tuple[Any, Any]:
        owner = self.observation

        with (
            owner.model_call("launch", original, scheduler.cur_batch, stream=scheduler.forward_stream) as call,
            self.signals.observe(),
        ):
            if pp_proxy_tensors is not None:
                for name, tensor in PipelineABI.proxy_tensors(pp_proxy_tensors).items():

                    # Launch forwards handles before its stream wait; the model body owns the actual device read.
                    call.port(
                        f"proxy.{name}",
                        "input",
                        owner.tensors.observe(tensor, owner.modules.proxy_shape(tensor)),
                        use="metadata",
                    )

            result, event = original(scheduler, mb_id, pp_proxy_tensors, mb_metadata, last_rank_comm_queue)
            self.signals.publish(call, event, "completion")
            owner.result_outputs(call, result)
            return result, event

    def prepare(
        self, original: Callable[..., Any], scheduler: Any, batch: Any, mb_metadata: Any, pp_outputs: Any,
    ) -> Any:
        owner = self.observation
        work = owner.batch_work(batch)
        parameters = BatchTensors.parameters(batch, sum(member["new_tokens"] for member in work["members"]))

        with (
            owner.request_state.members(batch),
            owner.call(
                "output_prepare", original, parameters=parameters, work=work, device=True, stream=scheduler.copy_stream
            ) as call,
        ):
            call.port(
                "next_token_ids",
                "input",
                owner.tensors.observe(pp_outputs["next_token_ids"], ["members"]),
                use="device",
            )
            result = original(scheduler, batch, mb_metadata, pp_outputs)
            owner.result_outputs(call, result)

            return result

    def skip_output(
        self, original: Callable[..., Any], scheduler: Any, batch: Any, mb_metadata: Any,
    ) -> tuple[Any, Any, Any]:
        owner = self.observation
        work = owner.batch_work(batch)
        parameters = BatchTensors.parameters(batch, sum(member["new_tokens"] for member in work["members"]))

        with (
            owner.call("output_skip", original, parameters=parameters, work=work, device=True) as call,
            self.signals.observe(),
        ):
            outputs, result, event = original(scheduler, batch, mb_metadata)
            owner.result_outputs(call, result)
            self.signals.publish(call, event, "completion")
            return outputs, result, event


class HostPipelineScopes(PipelineCuts):
    def __init__(self, host: "NativeHostSamples") -> None:
        super().__init__(host, host.parent)
        self.observation = host
        self.transfers = HostTransfers(host, self.messages)

    def site_scope(
        self, role: str, original: Callable[..., Any], *, work: JsonObject, device: bool,
        stream: "torch.Stream | None", bindings: JsonObject | None = None,
    ) -> AbstractContextManager[JsonObject]:
        return self.calls.native_call(role, original, work=work, bindings=bindings)

    def launch(
        self, original: Callable[..., Any], scheduler: Any, mb_id: int, pp_proxy_tensors: Any, mb_metadata: Any,
        last_rank_comm_queue: Any,
    ) -> tuple[Any, Any]:
        args = scheduler, mb_id, pp_proxy_tensors, mb_metadata, last_rank_comm_queue
        work = self.calls.batch_work(scheduler.cur_batch)
        with self.calls.native_call("launch", original, work=work) as call, self.signals.observe():
            result, event = original(*args)
            self.signals.publish(call, event, "completion")
            return result, event

    def prepare(
        self, original: Callable[..., Any], scheduler: Any, batch: Any, mb_metadata: Any, pp_outputs: Any,
    ) -> Any:
        with self.calls.native_call("output_prepare", original, work=self.calls.batch_work(batch)):
            return original(scheduler, batch, mb_metadata, pp_outputs)

    def skip_output(
        self, original: Callable[..., Any], scheduler: Any, batch: Any, mb_metadata: Any,
    ) -> tuple[Any, Any, Any]:
        work = self.calls.batch_work(batch)
        with self.calls.native_call("output_skip", original, work=work) as call, self.signals.observe():
            outputs, result, event = original(scheduler, batch, mb_metadata)
            self.signals.publish(call, event, "completion")
            return outputs, result, event


class TransferWork:
    def __init__(
        self, transfers: "TensorTransfers", native: distributed.Work, producer: int, direction: str,
        context: JsonObject,
    ) -> None:
        self.transfers = transfers
        self.native = native
        self.producer = producer
        self.direction = direction
        self.context = context

    def wait(self, *args: Any, **kwargs: Any) -> bool:
        from torch.distributed import Work

        transfers = self.transfers
        if not transfers.calls.enabled:
            return self.native.wait(*args, **kwargs)
        work = transfers.messages.wait_work(self.context, device=False)
        implementation = f"{Work.__module__}.{Work.__qualname__}.wait"
        with transfers.consume(f"transfer_{self.direction}_wait", implementation, work, self.producer):
            return self.native.wait(*args, **kwargs)


class TensorTransfers:
    def __init__(self, messages: PipelineMessages, rank_offset: int) -> None:
        self.messages = messages
        self.calls = messages.calls
        self.rank_offset = rank_offset

    def invoke(
        self, signature: inspect.Signature, original: Callable[..., Any], *args: Any, **kwargs: Any,
    ) -> distributed.Work | TransferWork | None:
        if not self.calls.enabled:
            return original(*args, **kwargs)
        arguments = signature.bind(*args, **kwargs)
        arguments.apply_defaults()
        values = arguments.arguments
        tensor = values["tensor"]

        if tensor.device.type != ASCEND.device_type:
            return original(*args, **kwargs)

        group = distributed.group.WORLD if values["group"] is None else values["group"]
        receiving = original.__name__ == "irecv"
        endpoint = "src" if receiving else "dst"
        peer = values[endpoint]

        if values.get(f"group_{endpoint}") is not None:
            peer = distributed.get_global_rank(group, values[f"group_{endpoint}"])

        rank = distributed.get_rank()
        source, target = (peer, rank) if receiving else (rank, peer)
        offset = self.rank_offset
        members = [offset + source, offset + target]
        direction = "receive" if receiving else "send"
        parameters = PipelineABI.tensor_parameters(tensor)
        work = self.messages.work()
        communication = {
            "channel": f"{group.group_name}/{members[0]}>{members[1]}/{values['tag']}",
            "operation": "transfer", "members": members, "required": members,
            "rank": offset + rank, "order": 0,
        }

        # This boundary sees the actual transmitted slice, after the native send-allgather transformation.
        with self.submit(original, direction, tensor, parameters, work, communication) as producer:
            result = original(*args, **kwargs)
        return TransferWork(self, result, producer, direction, work["context"])

    def install(self) -> None:

        for name in ("isend", "irecv"):
            HookTable.around(
                f"torch.distributed.{name}", partial(self.invoke, inspect.signature(getattr(distributed, name))),
            )


class NativeTransfers(TensorTransfers):
    def __init__(self, observation: "SGLangObservation", messages: PipelineMessages) -> None:
        super().__init__(messages, observation.description["rank_offset"])
        self.observation = observation

    @contextmanager
    def submit(
        self, original: Callable[..., Any], direction: str, tensor: "torch.Tensor", parameters: dict[str, int],
        work: JsonObject, communication: JsonObject,
    ) -> Iterator[int]:
        owner = self.observation
        with owner.capture.call(
            f"transfer_{direction}", original.__qualname__, f"{original.__module__}.{original.__qualname__}",
            parameters=parameters, work=work, device=True,
        ) as call:
            call.record["bindings"]["dtype"] = str(tensor.dtype)
            call.record["bindings"]["local_implementation"] = {"backend": "p2p"}
            call.record["asynchronous"] = True
            call.record["communication"] = communication

            if direction == "send":
                call.port("payload", "input", owner.tensors.observe(tensor, list(parameters)), use="device")
            yield call.identity
            if direction == "receive":
                owner.tensors.written(tensor)
                call.port("payload", "output", owner.tensors.observe(tensor, list(parameters)), use="device")

            call.work_signal("completion", "output", call.identity)

        owner.tensors.retire()

    @contextmanager
    def consume(self, role: str, implementation: str, work: JsonObject, producer: int) -> Iterator[None]:
        with self.observation.capture.call(
            role, "Work.wait", implementation, parameters={}, work=work, device=True
        ) as call:
            call.work_signal("completion", "input", producer)
            yield


class HostTransfers(TensorTransfers):
    def __init__(self, host: "NativeHostSamples", messages: PipelineMessages) -> None:
        super().__init__(messages, host.rank_offset)

    def submit(
        self, original: Callable[..., Any], direction: str, tensor: "torch.Tensor", parameters: dict[str, int],
        work: JsonObject, communication: JsonObject,
    ) -> AbstractContextManager[JsonObject]:
        return self.calls.native_call(
            f"transfer_{direction}", original, work=work, parameters=parameters, bindings={"dtype": str(tensor.dtype)},
        )

    def consume(
        self, role: str, implementation: str, work: JsonObject, producer: int,
    ) -> AbstractContextManager[JsonObject]:
        return self.calls.scope(role, "Work.wait", implementation, work=work)
