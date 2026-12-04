"""Execute CPU metadata operations and keep native tensors bound to simulated producers."""

from collections import defaultdict
from collections.abc import Callable, Mapping, Sequence
from contextvars import ContextVar
from dataclasses import dataclass, field
from enum import StrEnum
from itertools import count
from math import isnan
from multiprocessing.connection import Connection
from typing import Any, TypeAlias, assert_never

import torch
import torch.distributed as distributed
from torch.multiprocessing.reductions import StorageWeakRef

from prologue.integrations.runtimes.pytorch.shared import CpuTransfer, Transfer

CollectiveKey: TypeAlias = tuple[tuple[int, ...], str, int]
TransferKey: TypeAlias = tuple[str, int, int, int, int]
Scalar: TypeAlias = int | float | bool

MetadataExchange: TypeAlias = Callable[[str, Any], Any]


@dataclass(eq=False, slots=True)
class MetadataWork:
    exchange: MetadataExchange
    handle: CollectiveKey | TransferKey | None
    tensor: torch.Tensor | None
    wait_operation: str
    context: ContextVar[dict | None] | None = None
    finished: bool = field(default=False, init=False)

    def wait(self) -> bool:
        if self.handle is not None and not self.finished:
            message = self.handle if self.context is None else {"key": self.handle, "execution": self.context.get()}
            values = self.exchange(self.wait_operation, message)
            if self.tensor is not None:
                self.tensor.copy_(torch.tensor(values, dtype=self.tensor.dtype).reshape_as(self.tensor))
            self.finished = True
        return True


@dataclass(frozen=True, slots=True)
class TensorBinding:
    identity: str
    version: int

    def document(self) -> dict[str, str | int]:
        return {"identity": self.identity, "version": self.version}


class TensorValues:
    def __init__(self, namespace: str) -> None:
        self.namespace = namespace
        self.sequence = count()
        self.bindings: dict[int, tuple[StorageWeakRef, TensorBinding]] = {}

    def allocate(self, tensor: torch.Tensor) -> dict[str, str | int]:
        storage = tensor.untyped_storage()
        entry = self.bindings.get(storage._cdata)
        if entry is None or entry[0].expired():
            binding = TensorBinding(f"native-storage/{self.namespace}/{next(self.sequence)}", 0)
        else:
            previous = entry[1]
            binding = TensorBinding(previous.identity, previous.version + 1)
        self.bindings[storage._cdata] = StorageWeakRef(storage), binding
        return binding.document()

    def binding(self, tensor: torch.Tensor, name: str) -> dict[str, str | int]:
        entry = self.bindings.get(tensor.untyped_storage()._cdata)
        if entry is not None and not entry[0].expired():
            return entry[1].document()
        if tensor.numel() != 0:
            raise ValueError(f"native tensor has no live core producer: {name}")

        # Empty buffers carry geometry without requiring transport or a producer.
        return self.allocate(tensor)

    def alias(self, source: torch.Tensor, target: torch.Tensor) -> None:
        self.publish({"value": target}, {"value": self.binding(source, "value")})

    def inputs(self, tensors: Mapping[str, torch.Tensor]) -> dict[str, dict[str, str | int]]:
        return {name: self.binding(tensor, name) for name, tensor in tensors.items()}

    def publish(self, tensors: Mapping[str, torch.Tensor], values: Mapping[str, dict]) -> None:
        for name, tensor in tensors.items():
            storage = tensor.untyped_storage()
            value = values[name]

            # Weak storage references preserve native allocation lifetime.
            self.bindings[storage._cdata] = StorageWeakRef(storage), TensorBinding(value["identity"], value["version"])

    def live(self) -> list[str]:
        self.bindings = {key: entry for key, entry in self.bindings.items() if not entry[0].expired()}
        return sorted({entry[1].identity for entry in self.bindings.values()})


def install_distributed(bridge: object, names: Sequence[str]) -> None:
    for name in names:
        operation = getattr(bridge, name)
        setattr(distributed, name, operation)
        setattr(distributed.distributed_c10d, name, operation)


class CollectiveKind(StrEnum):
    BROADCAST = "broadcast"
    GATHER = "gather"
    MINIMUM = "minimum"


class CpuCollectives:
    """Return the virtual protocol's collective result to native control at its existing collective boundary."""

    def __init__(self, exchange: MetadataExchange, world: Sequence[int]) -> None:
        self.request = exchange
        self.world = world

    @classmethod
    def install(cls, exchange: MetadataExchange, world: Sequence[int]) -> None:
        install_distributed(cls(exchange, world), ("broadcast", "all_gather_into_tensor", "all_reduce"))

    def exchange(
        self, kind: CollectiveKind, tensor: torch.Tensor, output: torch.Tensor,
        group: distributed.ProcessGroup | None, async_op: bool, **parameters: int,
    ) -> MetadataWork | None:
        if tensor.device.type != "cpu" or output.device.type != "cpu":
            raise ValueError("Native metadata collectives require CPU tensors")

        # Gloo returns locally for an empty reduction; posting it would introduce a peer rendezvous.
        handle = None
        if kind != CollectiveKind.MINIMUM or tensor.numel() != 0:
            group = distributed.group.WORLD if group is None else group
            members = tuple(self.world[rank] for rank in distributed.get_process_group_ranks(group))
            handle = self.request(
                "collective_post",
                {
                    "group": group.group_name, "members": members, "kind": kind,
                    "dtype": str(tensor.dtype), "values": tensor.flatten().tolist(), **parameters,
                },
            )

        work = MetadataWork(self.request, handle, output, "collective_wait")
        if async_op:
            return work
        work.wait()
        return None

    def broadcast(
        self, tensor: torch.Tensor, src: int | None = None, group: distributed.ProcessGroup | None = None,
        async_op: bool = False, group_src: int | None = None,
    ) -> MetadataWork | None:
        if group_src is not None:
            src = distributed.get_process_group_ranks(group)[group_src]
        return self.exchange(CollectiveKind.BROADCAST, tensor, tensor, group, async_op, source=self.world[src])

    def all_gather_into_tensor(
        self, output_tensor: torch.Tensor, input_tensor: torch.Tensor,
        group: distributed.ProcessGroup | None = None, async_op: bool = False,
    ) -> MetadataWork | None:
        return self.exchange(CollectiveKind.GATHER, input_tensor, output_tensor, group, async_op)

    def all_reduce(
        self, tensor: torch.Tensor, op: distributed.ReduceOp | None = None,
        group: distributed.ProcessGroup | None = None, async_op: bool = False,
    ) -> MetadataWork | None:
        if op != distributed.ReduceOp.MIN:
            raise ValueError("Native metadata polling requires a MIN reduction")
        return self.exchange(CollectiveKind.MINIMUM, tensor, tensor, group, async_op)


@dataclass(slots=True)
class CollectiveCall:
    members: tuple[int, ...]
    values: dict[int, list[Scalar]] = field(default_factory=dict)
    waiting: dict[int, Connection] = field(default_factory=dict)
    consumed: set[int] = field(default_factory=set)
    result: list[Scalar] | None = None


class CollectiveCalls:
    def __init__(self) -> None:
        self.pending: dict[CollectiveKey, CollectiveCall] = {}
        self.positions: dict[tuple[tuple[tuple[int, ...], str], int], int] = {}

    def post(self, channel: Connection, rank: int, message: dict) -> None:
        members = message["members"]

        # Participants can enter the next broadcast while another receiver is still in the preceding call.
        group = members, message["group"]
        participant = group, rank
        position = self.positions.get(participant, 0)
        key = (*group, position)
        call = self.pending.setdefault(key, CollectiveCall(members))

        self.positions[participant] = position + 1
        call.values[rank] = message["values"]
        kind = CollectiveKind(message["kind"])
        match kind:
            case CollectiveKind.BROADCAST:
                # The root may enter another broadcast while late receivers still need this result.
                if message["source"] in call.values:
                    call.result = call.values[message["source"]]
            case CollectiveKind.GATHER:
                if len(call.values) == len(members):
                    call.result = [value for member in members for value in call.values[member]]
            case CollectiveKind.MINIMUM:
                if len(call.values) == len(members):
                    operands = (call.values[member] for member in members)
                    call.result = [
                        min(column, key=lambda value: (not isnan(value), value))
                        for column in zip(*operands, strict=True)
                    ]
            case _:
                assert_never(kind)

        # Acknowledge submission independently of result readiness, so every actor can submit its graph.
        channel.send(key)
        self.complete(key, call)

    def wait(self, channel: Connection, rank: int, key: CollectiveKey) -> None:
        call = self.pending[key]
        call.waiting[rank] = channel
        self.complete(key, call)

    def complete(self, key: CollectiveKey, call: CollectiveCall) -> None:
        if call.result is None:
            return
        for rank, channel in call.waiting.items():
            channel.send(call.result)
            call.consumed.add(rank)
        call.waiting.clear()

        # Completion of one actor never reclaims data still owned by another actor's native Work.
        if len(call.consumed) == len(call.members):
            del self.pending[key]

    def blocked(self) -> set[Connection]:
        return {channel for call in self.pending.values() for channel in call.waiting.values()}


class CpuPointToPoint(CpuTransfer):
    def __init__(self, exchange: MetadataExchange, world: Sequence[int], context: ContextVar[dict | None]) -> None:
        super().__init__(world)
        self.request, self.context = exchange, context

    def install(self) -> None:
        install_distributed(self, CpuTransfer.operations)

    def post(
        self, tensor: torch.Tensor, group: distributed.ProcessGroup | None, tag: int,
        endpoint: int | None, group_endpoint: int | None, receiving: bool,
    ) -> MetadataWork:
        if tensor.device.type != "cpu":
            raise ValueError(
                "Native metadata transport requires CPU tensors; device transfers belong to graph execution"
            )

        execution = self.context.get()
        message = self.describe(tensor, group, tag, endpoint, group_endpoint, receiving)

        if not receiving:
            message["values"] = tensor.flatten().tolist()
        handle = self.request("metadata_post", {**message, "execution": execution})
        return MetadataWork(self.request, handle, tensor if receiving else None, "metadata_wait", context=self.context)

    def isend(
        self, tensor: torch.Tensor, dst: int | None = None, group: distributed.ProcessGroup | None = None,
        tag: int = 0, group_dst: int | None = None,
    ) -> MetadataWork:
        return self.post(tensor, group, tag, dst, group_dst, False)

    def irecv(
        self, tensor: torch.Tensor, src: int | None = None, group: distributed.ProcessGroup | None = None,
        tag: int = 0, group_src: int | None = None,
    ) -> MetadataWork:
        return self.post(tensor, group, tag, src, group_src, True)

    def send(
        self, tensor: torch.Tensor, dst: int | None = None, group: distributed.ProcessGroup | None = None,
        tag: int = 0, group_dst: int | None = None,
    ) -> None:
        self.isend(tensor, dst, group, tag, group_dst).wait()

    def recv(
        self, tensor: torch.Tensor, src: int | None = None, group: distributed.ProcessGroup | None = None,
        tag: int = 0, group_src: int | None = None,
    ) -> int:
        work = self.irecv(tensor, src, group, tag, group_src)
        work.wait()
        return self.world.index(work.handle[1])


@dataclass(slots=True)
class MetadataTransfer:
    values: list[Scalar] | None = None
    consumed: set[int] = field(default_factory=set)


class PointToPointCalls:
    """Keep payloads and native channel positions; the core owns readiness and suspended consumers."""

    def __init__(self) -> None:
        self.positions = defaultdict(count)
        self.pending = {}

    def post(self, rank: int, message: Transfer) -> TransferKey:
        receiving = message["receiving"]
        route = CpuTransfer.route(message)
        key = (*route, next(self.positions[route, rank]))
        transfer = self.pending.setdefault(key, MetadataTransfer())
        if not receiving:
            transfer.values = message["values"]
        return key

    def consume(self, rank: int, handle: Sequence[str | int]) -> list[Scalar] | None:
        key = tuple(handle)
        transfer = self.pending[key]
        transfer.consumed.add(rank)
        values = transfer.values if rank == key[2] else None
        if len(transfer.consumed) == 2:
            del self.pending[key]
        return values
