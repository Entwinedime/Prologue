"""Own the Broker-side native collective and point-to-point payloads."""

from collections import defaultdict
from collections.abc import Callable
from itertools import count

from prologue.integrations.runtimes.pytorch.shared import CpuTransfer


class CollectiveCall:
    def __init__(self, header: dict) -> None:
        self.header = header
        self.values = {}
        self.waiting: dict[int, None] = {}
        self.consumed = set()
        self.result: list | None = None


class CollectiveCalls:
    def __init__(self, send: Callable[[int, object], None]) -> None:
        self.send = send
        self.pending = {}
        self.positions = {}

    def post(self, rank: int, message: dict) -> None:
        members = message["members"]
        if rank not in members:
            raise ValueError("Native CPU collective has an invalid participant")

        # Participants can enter the next broadcast while another receiver is still in the preceding call.
        group = members, message["group"]
        participant = group, rank
        position = self.positions.get(participant, 0)
        key = (*group, position)
        header = {name: value for name, value in message.items() if name not in {"values", "shape", "bytes"}}
        call = self.pending.setdefault(key, CollectiveCall(header))

        if call.header != header:
            raise ValueError("Native CPU collective participants disagree on the operation")
        if call.values and len(next(iter(call.values.values()))) != len(message["values"]):
            raise ValueError("Native CPU collective participants disagree on tensor extent")

        self.positions[participant] = position + 1
        call.values[rank] = message["values"]
        kind = message["kind"]
        if kind == "broadcast":
            source = message["source"]
            if source not in members:
                raise ValueError("Native CPU broadcast source is not a group member")

            # A root can enter another broadcast while late receivers still need this payload.
            if source in call.values:
                call.result = call.values[source]
        elif len(call.values) == len(members):
            if kind == "gather":
                call.result = [value for member in members for value in call.values[member]]
            elif kind == "minimum":
                import torch

                dtype = getattr(torch, message["dtype"].removeprefix("torch."))
                tensors = torch.tensor([call.values[member] for member in members], dtype=dtype)
                call.result = tensors.amin(dim=0).tolist()
            else:
                raise ValueError(f"Unknown native metadata collective: {kind}")

        # Acknowledge submission independently of result readiness, so every actor can submit its graph.
        self.send(rank, key)
        self.complete(key, call)

    def wait(self, rank: int, handle) -> None:
        key = tuple(handle)
        call = self.pending[key]
        if rank not in call.values or rank in call.consumed:
            raise ValueError("Native CPU collective wait has no outstanding local operation")
        call.waiting[rank] = None
        self.complete(key, call)

    def complete(self, key, call) -> None:
        if call.result is None:
            return
        for rank in call.waiting:
            self.send(rank, call.result)
            call.consumed.add(rank)
        call.waiting.clear()

        # Completion of one actor never reclaims data still owned by another actor's native Work.
        if len(call.consumed) == len(call.header["members"]):
            del self.pending[key]

    def blocked(self):
        return {rank for call in self.pending.values() for rank in call.waiting}


class MetadataTransfer:
    def __init__(self) -> None:
        self.values: list | None = None
        self.consumed = set()


class PointToPointCalls:
    """Keep payloads and native channel positions; the core owns readiness and suspended consumers."""

    def __init__(self) -> None:
        self.positions = defaultdict(count)
        self.pending = {}

    def post(self, rank, message):
        source, target = message["source"], message["target"]
        receiving = message["receiving"]
        if source == target or rank != (target if receiving else source):
            raise ValueError("native metadata transfer has an invalid endpoint")
        route = CpuTransfer.route(message)
        key = (*route, next(self.positions[route, rank]))
        transfer = self.pending.setdefault(key, MetadataTransfer())
        if not receiving:
            transfer.values = message["values"]
        return key

    def consume(self, rank, handle):
        key = tuple(handle)
        transfer = self.pending[key]
        if rank not in key[1:3] or rank in transfer.consumed or transfer.values is None:
            raise ValueError("core released a metadata consumer without a live matching payload")
        transfer.consumed.add(rank)
        values = transfer.values if rank == key[2] else None
        if len(transfer.consumed) == 2:
            del self.pending[key]
        return values
