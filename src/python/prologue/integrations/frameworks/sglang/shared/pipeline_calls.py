"""Describe pipeline messages and the native tensor, stream and signature contract."""

from collections.abc import Callable, Iterable, Iterator, Mapping
from contextvars import ContextVar
from dataclasses import dataclass
from functools import partial
from typing import Any, Literal

from prologue.integrations.frameworks.sglang.abi.hooks import HookTable
from prologue.integrations.frameworks.sglang.abi.native_callbacks import current_slot
from prologue.integrations.frameworks.sglang.abi.registry import resolve, symbols


@dataclass(slots=True)
class _Message:
    direction: Literal["send", "receive"]
    kind: str | None = None
    field: str | None = None

    def document(self) -> dict[str, str]:
        return {"direction": self.direction, "kind": self.kind, "field": self.field}


class PipelineMessages:
    def __init__(self, calls, *, wire_device=None):
        self.calls = calls
        self.wire_device = wire_device
        self.message: ContextVar[_Message | None] = ContextVar("pipeline_message", default=None)

    def work(self):
        work = self.calls.work(None)
        message = self.message.get()
        work["context"] = {
            "pipeline": PipelineABI.control_context(self.calls),
            "message": None if message is None else message.document(),
        }
        return work

    def signal_work(self, stream):
        work = self.work()
        work["context"]["record_stream"] = PipelineABI.stream_role(self.calls.scheduler, stream)
        return work

    def wait_work(self, producer, *, device, stream=None):
        work = self.work()

        # Waiting consumes the recorded producer; the current scheduler state locates this occurrence.
        work["observation_context"] = work["context"]
        work["context"] = {"producer": producer, "device_wait": device}
        if device:
            work["context"]["wait_stream"] = PipelineABI.stream_role(self.calls.scheduler, stream)
        return work

    def dictionary(self, direction: Literal["send", "receive"], original: Callable[..., Any],
                   group: Any, *args: Any, **kwargs: Any) -> Any:
        if not self.calls.enabled or group.world_size == 1:
            return original(group, *args, **kwargs)
        previous = self.message.set(_Message(direction))
        try:
            return original(group, *args, **kwargs)
        finally:
            self.message.reset(previous)

    def split(self, original: Callable[..., Any], tensor_dict: Mapping[str, Any]) -> Any:
        metadata, tensors = original(tensor_dict)
        message = self.message.get()
        if message is None or message.direction != "send":
            return metadata, tensors

        TensorMetadata = resolve(symbols().tensor_metadata)

        message.kind = tensor_dict.get("__msg_type__")
        names = [name for name, value in metadata if isinstance(value, TensorMetadata)]
        if self.wire_device is not None:
            metadata = self.devices(metadata, "meta", self.wire_device)

        return metadata, self.fields(message, zip(names, tensors, strict=True), paired=False)

    def receive_metadata(self, original: Callable[..., Any], group: Any, *args: Any, **kwargs: Any) -> Any:
        metadata = original(group, *args, **kwargs)
        message = self.message.get()
        if message is None or message.direction != "receive":
            return metadata
        message.kind = dict(metadata).get("__msg_type__")
        if self.wire_device is not None:
            metadata = self.devices(metadata, self.wire_device, "meta")
        return self.fields(message, metadata, paired=True)

    @staticmethod
    def devices(metadata, source, target):
        TensorMetadata = resolve(symbols().tensor_metadata)

        translated = []
        for name, value in metadata:
            if isinstance(value, TensorMetadata) and value.device == source:

                # Native device.type gives each descriptor its own string for pickle's memo table.
                value = value._replace(device=target.encode().decode())
            translated.append((name, value))
        return translated

    @staticmethod
    def fields(message: _Message, entries: Iterable[Any], *, paired: bool) -> Iterator[dict[str, Any]]:

        # Attribute the native loop's current field, including equal-shaped tensors and sliced views.
        for name, value in entries:
            message.field = name
            yield (name, value) if paired else value

    def install(self):
        module = symbols().parallel_state + "."
        for target, hook in (
            (module + "GroupCoordinator.send_tensor_dict", partial(self.dictionary, "send")),
            (module + "GroupCoordinator.recv_tensor_dict", partial(self.dictionary, "receive")),
            (module + "_split_tensor_dict", self.split),
            (module + "GroupCoordinator.recv_object", self.receive_metadata),
        ):
            HookTable.around(target, hook)


class PipelineABI:
    stream_roles = ("schedule", "forward", "copy")

    @staticmethod
    def stream_declarations(recording):
        declarations, waits = [], {}
        for scope in recording["scopes"]:
            context = scope["work"].get("context", {})
            if scope["role"] == "signal_record":
                port, = (port for port in scope["ports"] if port["use"] == "signal" and port["direction"] == "output")
                declarations.append((port["point"], context["record_stream"]))
            elif scope["role"] == "signal_wait":
                port, = (port for port in scope["ports"] if port["use"] == "signal" and port["direction"] == "input")
                declarations.append((port["point"], context["producer"]["record_stream"]))
                if context["device_wait"]:
                    declarations.append((scope["device_entry"], context["wait_stream"]))
            elif scope["role"] == "stream_wait":
                waits[scope["id"]] = context["streams"]
                declarations.append((scope["device_entry"], context["streams"]["target"]))

        for query in recording["state_queries"]:
            if query["kind"] == "event":
                context = recording["scopes"][query["scope"]]["work"]["context"]
                declarations.append((query["point"], context["producer"]["record_stream"]))

        # Declarations name native streams; runtime evidence supplies their actual identities.
        points = {}
        for point, role in declarations:
            if role not in PipelineABI.stream_roles or points.setdefault(point, role) != role:
                raise ValueError("native event has an invalid or conflicting logical stream role")

        if any(role not in PipelineABI.stream_roles for streams in waits.values() for role in streams.values()):
            raise ValueError("native stream wait has an unknown logical stream role")
        return points, waits

    @staticmethod
    def pending_model_sends(scheduler):

        # Empty request forwarding continues while idle; proxy/output sends still retain model work.
        return scheduler.ps.pp_size > 1 and bool(scheduler.send_proxy_work or scheduler.send_output_work)

    @staticmethod
    def control_context(calls: Any) -> dict:
        scheduler = calls.scheduler
        slot = current_slot(scheduler)
        current = scheduler.cur_batch if slot is None or slot.has_batch else None

        result = {
            "current": None if current is None else calls.progress(current.reqs),
            "slots": [None if batch is None else calls.progress(batch.reqs) for batch in scheduler.mbs],
            "running_slots": [
                index for index, batch in enumerate(scheduler.running_mbs) if batch is scheduler.running_batch
            ],
        }
        if slot is not None:
            result.update(round=slot.round, slot=slot.slot, pp_loop_size=slot.pp_loop_size,
                          has_batch=slot.has_batch, is_empty_sync=slot.is_empty_sync)
        return result

    @staticmethod
    def proxy_tensors(proxy):
        import torch

        # Native PP dictionaries also retain routing metadata such as the message kind.
        return {name: value for name, value in proxy.tensors.items() if isinstance(value, torch.Tensor)}

    @staticmethod
    def tensor_parameters(tensor):
        return {f"extent_{axis}": size for axis, size in enumerate(tensor.shape)}

    @staticmethod
    def gather_condition(tensor, dim, group):
        return {"dtype": str(tensor.dtype), "dim": dim % tensor.ndim, "group": group}

    @staticmethod
    def streams(scheduler, target, source):
        return {
            direction: PipelineABI.stream_role(scheduler, stream)
            for direction, stream in (("source", source), ("target", target))
        }

    @staticmethod
    def stream_role(scheduler, stream):
        stream = scheduler.device_module.current_stream() if stream is None else stream
        return next(role for role in PipelineABI.stream_roles if stream == getattr(scheduler, f"{role}_stream"))
