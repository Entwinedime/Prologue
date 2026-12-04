"""Intercept native pipeline messages, metadata transfers and host reads."""

import inspect
from collections.abc import Callable, Iterable, Iterator
from contextlib import contextmanager
from contextvars import ContextVar
from functools import partial
from typing import Any

from prologue.integrations.frameworks.sglang.abi.hooks import HookTable
from prologue.integrations.frameworks.sglang.abi.symbols import SYMBOLS, resolve
from prologue.integrations.runtimes.pytorch.shared import CpuTransfer, Transfer

from .calls import ActionCall, CallSegments


class PipelineMessages:
    def __init__(self, calls: CallSegments, *, wire_device: str | None = None) -> None:
        self.calls = calls
        self.wire_device = wire_device
        self.message = ContextVar("pipeline_message", default=None)

    def work(self) -> dict:
        work = self.calls.work(None)
        work["context"] = {
            "pipeline": self.calls.pipeline_context(),
            "message": None if self.message.get() is None else dict(self.message.get()),
        }
        return work

    def signal_work(self, stream: Any) -> dict:
        work = self.work()
        work["context"]["record_stream"] = PipelineABI.stream_role(self.calls.scheduler, stream)
        return work

    def wait_work(self, producer: dict, *, device: bool, stream: Any = None) -> dict:
        work = self.work()

        # Waiting consumes the recorded producer; the current scheduler state locates this occurrence.
        work["observation_context"] = work["context"]
        work["context"] = {"producer": producer, "device_wait": device}
        if device:
            work["context"]["wait_stream"] = PipelineABI.stream_role(self.calls.scheduler, stream)
        return work

    def dictionary(self, direction: str, original: Callable[..., Any], group: Any, *args: Any, **kwargs: Any) -> Any:
        if not self.calls.enabled or group.world_size == 1:
            return original(group, *args, **kwargs)
        previous = self.message.set({"direction": direction, "kind": None, "field": None})
        try:
            return original(group, *args, **kwargs)
        finally:
            self.message.reset(previous)

    def split(self, original: Callable[..., Any], tensor_dict: dict[str, Any]) -> tuple:
        metadata, tensors = original(tensor_dict)
        message = self.message.get()
        if message is None or message["direction"] != "send":
            return metadata, tensors

        TensorMetadata = resolve(SYMBOLS.tensor_metadata)

        message["kind"] = tensor_dict.get("__msg_type__")
        names = [name for name, value in metadata if isinstance(value, TensorMetadata)]
        if self.wire_device is not None:
            metadata = self.devices(metadata, "meta", self.wire_device)

        return metadata, self.fields(zip(names, tensors, strict=True), paired=False)

    def receive_metadata(self, original: Callable[..., Any], group: Any, *args: Any, **kwargs: Any) -> Any:
        metadata = original(group, *args, **kwargs)
        message = self.message.get()
        if message is None or message["direction"] != "receive":
            return metadata
        message["kind"] = dict(metadata).get("__msg_type__")
        if self.wire_device is not None:
            metadata = self.devices(metadata, self.wire_device, "meta")
        return self.fields(metadata, paired=True)

    @staticmethod
    def devices(metadata: list[tuple[str, Any]], source: str, target: str) -> list[tuple[str, Any]]:
        TensorMetadata = resolve(SYMBOLS.tensor_metadata)

        translated = []
        for name, value in metadata:
            if isinstance(value, TensorMetadata) and value.device == source:
                # Native device.type gives each descriptor its own string for pickle's memo table.
                value = value._replace(device=target.encode().decode())
            translated.append((name, value))
        return translated

    def fields(self, entries: Iterable[tuple[str, Any]], *, paired: bool) -> Iterator[Any]:
        # Attribute the native loop's current field, including equal-shaped tensors and sliced views.
        for name, value in entries:
            self.message.get()["field"] = name
            yield (name, value) if paired else value

    def install(self) -> None:
        module = SYMBOLS.parallel_state + "."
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
    def pending_model_sends(scheduler: Any) -> bool:
        # Empty request forwarding continues while idle; proxy/output sends still retain model work.
        return scheduler.ps.pp_size > 1 and bool(scheduler.send_proxy_work or scheduler.send_output_work)

    @staticmethod
    def proxy_tensors(proxy: Any) -> dict[str, Any]:
        import torch

        # Native PP dictionaries also retain routing metadata such as the message kind.
        return {name: value for name, value in proxy.tensors.items() if isinstance(value, torch.Tensor)}

    @staticmethod
    def tensor_parameters(tensor: Any) -> dict[str, int]:
        return {f"extent_{axis}": size for axis, size in enumerate(tensor.shape)}

    @staticmethod
    def gather_condition(tensor: Any, dim: int, group: Any) -> dict:
        return {"dtype": str(tensor.dtype), "dim": dim % tensor.ndim, "group": group}

    @staticmethod
    def streams(scheduler: Any, target: Any, source: Any) -> dict[str, str]:
        return {
            direction: PipelineABI.stream_role(scheduler, stream)
            for direction, stream in (("source", source), ("target", target))
        }

    @staticmethod
    def stream_role(scheduler: Any, stream: Any) -> str:
        stream = scheduler.device_module.current_stream() if stream is None else stream
        return next(role for role in PipelineABI.stream_roles if stream == getattr(scheduler, f"{role}_stream"))


class HostReads:
    method = "torch.Tensor.tolist"

    def __init__(self, calls: CallSegments) -> None:
        self.calls = calls

    @staticmethod
    def result_inputs(result: Any) -> dict:
        tensor = result.next_token_ids
        return {} if tensor is None else {"next_token_ids": (tensor, ["members"])}

    def invoke(self, original: Callable[..., Any], tensor: Any, *args: Any, **kwargs: Any) -> Any:
        calls = self.calls
        if not calls._frame_depth or not calls.enabled:
            return original(tensor, *args, **kwargs)
        frame = calls.current.get()
        if frame is None:
            return original(tensor, *args, **kwargs)

        for name, (value, shape) in frame.host_inputs.items():
            if value is not tensor:
                continue
            work = {**frame.work, "context": {**frame.work["context"], "host_input": name}}
            boundary = ActionCall(
                "host_read",
                dict(frame.parameters),
                work,
                inputs={name: (tensor, shape)},
                condition={"input": name, "method": "tolist"},
                input_use="host",
                materializer=self.method,

                # This adapter-owned call has a published identity independent of its Python package layout.
                implementation="prologue.integrations.frameworks.sglang.host_reads.HostReads.invoke",
            )

            # Only this actual read owns readiness and waiting; unrelated tolist calls remain native.
            with calls.separate(boundary.operation, work), calls.boundary(self.invoke, boundary):
                return original(tensor, *args, **kwargs)

        return original(tensor, *args, **kwargs)

    def install(self) -> None:
        HookTable.around(self.method, self.invoke)


class MetadataCollectives:
    def __init__(self, calls: CallSegments) -> None:
        self.calls = calls

    @staticmethod
    def snapshot(arguments: dict[str, Any], root: int | None) -> tuple[dict[str, list[Any]], Any]:
        import torch.distributed as distributed

        if "input_tensor" in arguments:
            inputs, outputs = arguments["input_tensor"], arguments["output_tensor"]
        else:
            inputs = outputs = arguments["tensor"]

        # A broadcast receiver's pre-call buffer is uninitialized storage, not an operand.
        values = (
            [] if root is not None and distributed.get_rank(arguments["group"]) != root else inputs.flatten().tolist()
        )
        return {"input": values}, outputs

    def invoke(
        self, name: str, signature: inspect.Signature, original: Callable[..., Any], *args: Any,
        **kwargs: Any,
    ) -> Any:
        calls = self.calls
        if not calls._frame_depth or not calls.enabled:
            return original(*args, **kwargs)
        parent = calls.current.get()
        if parent is None:
            return original(*args, **kwargs)

        import torch.distributed as distributed

        arguments = signature.bind(*args, **kwargs)
        arguments.apply_defaults()
        values = arguments.arguments
        tensor = values["input_tensor" if name == "all_gather_into_tensor" else "tensor"]
        group = distributed.group.WORLD if values["group"] is None else values["group"]

        if not calls.groups.is_cpu(group):
            return calls.device_collective(original, values)

        # Empty Gloo reductions and singleton groups do not impose a peer rendezvous.
        if distributed.get_world_size(group) == 1 or (name == "all_reduce" and tensor.numel() == 0):
            return original(*args, **kwargs)
        if values["async_op"]:
            raise ValueError("CPU metadata collectives require blocking completion")

        members = distributed.get_process_group_ranks(group)
        root = None
        if name == "broadcast":
            source = values.get("group_src")
            root = members.index(values["src"]) if source is None else source

        collective = {
            "group": calls.groups.name(group), "operation": name, "dtype": str(tensor.dtype), "root": root,
        }
        if name == "all_reduce":
            collective["reduction"] = str(values["op"])

        work = {**parent.work, "context": {**parent.work.get("context", {}), "collective": collective}}
        boundary = ActionCall(
            "metadata_collective", {"elements": tensor.numel()}, work, condition={"collective": collective},
        )

        # Submit preceding CPU work before rendezvous; the native call remains the sole owner of metadata values.
        with calls.separate(boundary.operation, work):
            return calls.collective(original, boundary, values)

    def install(self) -> None:
        import torch.distributed as distributed

        for name in ("broadcast", "all_gather_into_tensor", "all_reduce"):
            hook = partial(self.invoke, name, inspect.signature(getattr(distributed, name)))
            HookTable.around(f"torch.distributed.{name}", hook)


class MetadataWork:
    def __init__(self, owner: "MetadataTransfers", native: Any, operation: str, transfer: Transfer, group: Any) -> None:
        self.owner, self.native = owner, native
        self.operation, self.transfer, self.group = operation, transfer, group

    def wait(self, *args: Any, **kwargs: Any) -> Any:
        with self.owner.boundary(self.operation + "_wait", self.transfer, self.group):
            return self.native.wait(*args, **kwargs)


class MetadataTransfers:
    def __init__(self, calls: CallSegments, protocol: Any = None) -> None:
        self.calls = calls
        self.protocol = protocol
        self.transfer = CpuTransfer()
        self.in_transfer = ContextVar("native_metadata_transfer", default=False)

    @contextmanager
    def boundary(self, operation: str, transfer: Transfer, group: Any) -> Iterator[None]:
        calls = self.calls
        active = calls.protocol_enabled
        parent = calls.current.get()
        work = {}

        if active:
            work = calls.scheduler_work() if parent is None else dict(parent.work)
            transfer = {**transfer, "group": calls.groups.name(group)}
            work["context"] = {**work["context"], "cpu_transfer": CpuTransfer.identity(transfer)}

        # Runtime services own protocol time; the caller must neither overlap it nor expand it as template work.
        with calls.separate("cpu_" + operation, work):
            previous = self.in_transfer.set(True)
            context = calls.communicating.set({"operation": operation, "in_flow": active, "work": work})
            try:
                yield
            finally:
                calls.communicating.reset(context)
                self.in_transfer.reset(previous)

    def invoke(
        self, name: str, signature: inspect.Signature, original: Callable[..., Any], *args: Any,
        **kwargs: Any,
    ) -> Any:
        # Blocking send/recv can call their async counterpart. Observe the outer native call exactly once.
        if self.in_transfer.get():
            return original(*args, **kwargs)
        native = self.transfer.native(name, signature, args, kwargs)
        if native is None:
            return original(*args, **kwargs)
        transfer, group = native
        run = original if self.protocol is None else partial(self.protocol.invoke, name, transfer, group, original)
        with self.boundary(name, transfer, group):
            result = run(*args, **kwargs)
        return MetadataWork(self, result, name, transfer, group) if name in {"isend", "irecv"} else result

    def install(self) -> None:
        for path, hook in CpuTransfer.hooks(self.invoke):
            HookTable.around(path, hook)
