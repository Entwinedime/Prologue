"""Publish virtual pipeline transfers and their completion signals."""

from collections.abc import Callable, Iterator, Sequence
from contextlib import contextmanager
from dataclasses import dataclass
from typing import TYPE_CHECKING, Any
from weakref import WeakValueDictionary

import torch

from prologue.integrations.frameworks.sglang.abi.hooks import HookTable
from prologue.integrations.frameworks.sglang.abi.symbols import SYMBOLS
from prologue.integrations.frameworks.sglang.shared.configuration import ParallelGroups
from prologue.integrations.frameworks.sglang.shared.transport import PipelineABI
from prologue.integrations.runtimes.pytorch.control import CpuPointToPoint, MetadataWork

if TYPE_CHECKING:
    from .scheduler import NativeScheduler


@dataclass
class ControlSignal:
    identity: str
    context: dict


class PipelineSignals:
    def __init__(self, scheduler: "NativeScheduler") -> None:
        self.scheduler = scheduler
        self.live = WeakValueDictionary()
        self.sequence = 0
        self.enclosing = 0

    @contextmanager
    def producing(self) -> Iterator[None]:
        self.enclosing += 1
        try:
            yield
        finally:
            self.enclosing -= 1

    def record(self, original: Callable[..., Any], event: Any, stream: Any = None) -> Any:
        result = original(event, stream)
        if not self.scheduler.calls.enabled:
            return result
        work = self.scheduler.pipeline_messages.signal_work(stream)
        identity = self.publish(event, work["context"])
        if not self.enclosing:
            work["signals"] = {"completion": identity}
            self.scheduler.action("signal_record", {}, work, condition={"stream": work["context"]["record_stream"]})
        return result

    def publish(self, event: Any, context: dict) -> str:
        # Re-recording a handle creates a fresh generation; old waits retain their already submitted graph edge.
        identity = f"{self.scheduler.group}/signal/{self.sequence}"
        self.sequence += 1
        signal = ControlSignal(identity, context)
        event._prologue_signal = signal

        # Observe Python signal lifetimes, so the core retains completions only while native events own them.
        self.live[identity] = signal
        return identity

    def wait(self, event: Any, *, device: bool, stream: Any = None) -> None:
        signal = event._prologue_signal
        work = self.scheduler.pipeline_messages.wait_work(signal.context, device=device, stream=stream)
        work["signals"] = {"completion": signal.identity}
        condition = {"device_wait": device}
        if device:
            condition["stream"] = work["context"]["wait_stream"]
        self.scheduler.action("signal_wait", {}, work, condition=condition)

    def wait_stream(self, original: Callable[..., Any], stream: Any, other: Any) -> Any:
        result = original(stream, other)
        if self.scheduler.calls.enabled and not self.enclosing:
            streams = PipelineABI.streams(self.scheduler, stream, other)
            work = self.scheduler.pipeline_messages.work()
            work["context"]["streams"] = streams
            self.scheduler.action("stream_wait", {}, work, condition={"streams": streams})
        return result

    def query(self, original: Callable[..., Any], event: Any) -> bool:
        signal = getattr(event, "_prologue_signal", None)
        if not self.scheduler.calls.enabled or signal is None:
            return original(event)
        work = self.scheduler.pipeline_messages.work()
        work["context"]["producer"] = signal.context
        with self.scheduler.calls.read("event", original, work) as query:
            result = self.scheduler.peer.call("completed", signal=signal.identity, boundary=query["boundary"])
            query["result"] = result
            return result

    def synchronize(self, original: Callable[..., Any], event: Any) -> Any:
        if not self.scheduler.calls.enabled or not hasattr(event, "_prologue_signal"):
            return original(event)
        self.wait(event, device=False)
        return None

    def wait_event(self, original: Callable[..., Any], stream: Any, event: Any) -> Any:
        if not self.scheduler.calls.enabled or not hasattr(event, "_prologue_signal"):
            return original(stream, event)
        self.wait(event, device=True, stream=stream)
        return None

    def install(self) -> None:
        HookTable.around("torch.cpu.Event.query", self.query)
        HookTable.around("torch.cpu.Event.synchronize", self.synchronize)
        HookTable.around("torch.cpu.Event.record", self.record)
        HookTable.around("torch.cpu.Stream.wait_event", self.wait_event)
        HookTable.around("torch.cpu.Stream.wait_stream", self.wait_stream)


class TransferWork:
    def __init__(self, scheduler: "NativeScheduler", direction: str, context: dict) -> None:
        self.scheduler = scheduler
        self.direction = direction
        self.context = context
        self.completion = scheduler.signals.publish(self, context)

    def wait(self) -> bool:
        work = self.scheduler.pipeline_messages.wait_work(self.context, device=False)
        work["signals"] = {"completion": self.completion}
        self.scheduler.action(f"transfer_{self.direction}_wait", {}, work)
        return True


class PipelineTransfers(CpuPointToPoint):
    def __init__(self, scheduler: "NativeScheduler", world: Sequence[int], ranks: Sequence[int]) -> None:
        super().__init__(scheduler.peer.exchange, world, scheduler.calls.communicating)
        self.scheduler = scheduler
        self.groups = ParallelGroups()
        self.ranks = dict(zip(world, ranks, strict=True))
        self.consensus = {}

    def post(
        self, tensor: torch.Tensor, group: Any, tag: int, endpoint: int | None, group_endpoint: int | None,
        receiving: bool,
    ) -> MetadataWork | TransferWork:
        if not tensor.is_meta:
            return super().post(tensor, group, tag, endpoint, group_endpoint, receiving)
        message = self.describe(tensor, group, tag, endpoint, group_endpoint, receiving)
        members = [self.ranks[message["source"]], self.ranks[message["target"]]]
        direction = "receive" if receiving else "send"
        work = self.scheduler.pipeline_messages.work()
        handle = TransferWork(self.scheduler, direction, work["context"])
        work["signals"] = {"completion": handle.completion}
        work["transfer"] = {
            "channel": f"{self.scheduler.instance_id}/{message['group']}/{members[0]}>{members[1]}/{tag}",
            "members": members,
        }
        parameters = PipelineABI.tensor_parameters(tensor)
        payload = {"payload": tensor}

        # Posting releases the native actor at CPU return; Work.wait and data readers retain device dependencies.
        self.scheduler.action(
            f"transfer_{direction}", parameters, work,
            condition={"dtype": str(tensor.dtype)},
            tensor_inputs={} if receiving else payload,
            tensor_outputs=payload if receiving else {},
            allocations=payload if receiving else {},
        )

        return handle

    def gather(
        self, original: Callable[..., Any], group: Any, input_: torch.Tensor, dim: int = -1,
        output_tensor_list: list[torch.Tensor] | None = None,
    ) -> torch.Tensor:
        if not input_.is_meta or group.world_size == 1:
            return original(group, input_, dim, output_tensor_list)
        if output_tensor_list is not None:
            raise ValueError("pipeline gather requires a single returned tensor")

        condition = {"collective": PipelineABI.gather_condition(input_, dim, self.groups.name(group.device_group))}
        parameters = PipelineABI.tensor_parameters(input_)
        layouts = self.scheduler.peer.call(
            "describe",
            action="gather",
            condition={"phase": "idle", "state_accesses": [], **condition},
            parameters=parameters,
        )
        layout = layouts["output"]
        result = torch.empty(
            layout["shape"], dtype=getattr(torch, layout["dtype"].removeprefix("torch.")), device="meta"
        )

        # The template owns gather geometry; native recv_tensor_dict keeps its final reshape and message lifecycle.
        self.scheduler.action(
            "gather", parameters, self.scheduler.pipeline_messages.work(), condition=condition,
            tensor_inputs={"input": input_}, tensor_outputs={"output": result},
        )
        return result

    def send_dict(
        self, original: Callable[..., Any], scheduler: "NativeScheduler", tensor_dict: dict[str, Any],
        *args: Any, **kwargs: Any,
    ) -> Any:
        transported = dict(tensor_dict)
        for name, tensor in tensor_dict.items():
            if not isinstance(tensor, torch.Tensor) or tensor.is_meta:
                continue

            # Logical token values stay on CPU for request bookkeeping; their PP payload uses a device view.
            view = torch.empty_like(tensor, device="meta")
            scheduler.values.alias(tensor, view)
            transported[name] = view
        return original(scheduler, transported, *args, **kwargs)

    def send_consensus(
        self, original: Callable[..., Any], scheduler: "NativeScheduler", batches: list, *args: Any,
        **kwargs: Any,
    ) -> tuple:
        works, data = original(scheduler, batches, *args, **kwargs)

        # Each native slot buffer owns one consensus channel for the lifetime of this event loop.
        if works and scheduler.pp_group.is_last_rank:
            channel = id(batches)
            payload = tuple(tuple(part) if isinstance(part, list) else part for part in data)
            previous = self.consensus.get(channel)
            self.consensus[channel] = payload

            # Queue before waking; an unchanged ready set cannot unblock failed resource admission.
            if payload != previous and any(payload):
                scheduler.peer.send({"kind": "wake", "groups": [scheduler.group]})

        return works, data

    def install(self) -> None:
        super().install()
        self.scheduler.pipeline_messages.install()
        HookTable.around(SYMBOLS.pp_send_dict_to_next_stage, self.send_dict)
        for name in ("_pp_pd_send_consensus_bootstrapped_ids", "_pp_pd_send_consensus_release_ids"):
            HookTable.around(SYMBOLS.scheduler + "." + name, self.send_consensus)
        HookTable.around(SYMBOLS.group_coordinator_all_gather, self.gather)
