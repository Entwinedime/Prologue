"""Identify native CPU transfers and their measured service intervals."""

import inspect
from collections import defaultdict
from collections.abc import Iterator
from dataclasses import dataclass
from functools import partial
from operator import itemgetter

from prologue.common.cost import cost_features


class CpuTransfer:
    """Read the original native operands before the backend serializes them."""

    operations = {"send": "dst", "recv": "src", "isend": "dst", "irecv": "src"}
    route = staticmethod(itemgetter("group", "source", "target", "tag"))

    def __init__(self, world=None) -> None:
        self.world = world

    @staticmethod
    def identity(description):

        # Private object serialization can change byte counts without changing the native control operation.
        return {name: description[name] for name in ("group", "source", "target", "tag", "receiving", "dtype")}

    @classmethod
    def hooks(cls, invoke):
        import torch.distributed as distributed

        for name in cls.operations:
            hook = partial(invoke, name, inspect.signature(getattr(distributed, name)))
            for module in ("torch.distributed", "torch.distributed.distributed_c10d"):
                yield f"{module}.{name}", hook

    def native(self, name, signature, args, kwargs):
        import torch.distributed as distributed

        bound = signature.bind(*args, **kwargs)
        bound.apply_defaults()
        values = bound.arguments
        tensor = values["tensor"]

        if tensor.device.type != "cpu":
            return None

        group = distributed.group.WORLD if values["group"] is None else values["group"]
        endpoint = self.operations[name]
        return self.describe(tensor, group, values["tag"], values[endpoint], values.get("group_" + endpoint),
                             endpoint == "src"), group

    def describe(self, tensor, group, tag, endpoint, group_endpoint, receiving):
        import torch.distributed as distributed

        group = distributed.group.WORLD if group is None else group
        if group_endpoint is not None:
            endpoint = distributed.get_global_rank(group, group_endpoint)
        if endpoint is None:
            raise ValueError("Native metadata receive requires an explicit sender")

        world = self.world if self.world is not None else range(distributed.get_world_size())
        local = distributed.get_rank()
        source, target = (endpoint, local) if receiving else (local, endpoint)
        return {
            "group": group.group_name, "source": world[source], "target": world[target],
            "tag": tag, "receiving": receiving, "dtype": str(tensor.dtype), "shape": list(tensor.shape),
            "elements": tensor.numel(), "element_bytes": tensor.element_size(),
        }


@dataclass(frozen=True, slots=True)
class CpuTransferSpec:
    source: int
    target: int
    receiving: bool
    dtype: str
    elements: int
    element_bytes: int

    @classmethod
    def read(cls, row: dict) -> "CpuTransferSpec":
        return cls(*(row[name] for name in ("source", "target", "receiving", "dtype", "elements", "element_bytes")))

    @property
    def geometry(self) -> tuple[str, int, int]:
        return self.dtype, self.elements, self.element_bytes

    def service(self, channel: str, operation: str) -> tuple[dict, dict]:
        return {"source": self.source, "target": self.target, "dtype": self.dtype,
                "channel": channel, "operation": operation}, cost_features({
                    "parameter.elements": self.elements, "parameter.element_bytes": self.element_bytes,
                })


@dataclass(frozen=True, slots=True)
class ProtocolInterval:
    thread: int
    begin: int
    end: int
    operation: str
    channel: str | None

    @classmethod
    def read(cls, row: dict) -> "ProtocolInterval":
        execution = row["execution"]
        channel = execution["work"]["context"]["cpu_transfer"]["group"] if execution["in_flow"] else None
        return cls(row["thread"], row["begin_raw_ns"], row["end_raw_ns"], execution["operation"], channel)


@dataclass(frozen=True, slots=True)
class TransportPost:
    stamp: int
    slot: int
    completion: tuple[int, int] | None

    @classmethod
    def read(cls, row: dict, interval: ProtocolInterval, consumed: ProtocolInterval | None) -> "TransportPost":
        stamp, completion = row["post_raw_ns"], row["completion_raw_ns"]
        if (any(type(row[name]) is not int or row[name] < 0 for name in ("slot", "peer", "post_raw_ns"))
                or not interval.begin <= stamp <= interval.end):
            raise ValueError("Gloo transport post lies outside its native point-to-point call")
        if completion is not None:
            begin, end = completion
            thread = row["completion_thread"]
            if (type(begin) is not int or type(end) is not int or type(thread) is not int or thread <= 0
                    or not stamp <= begin <= end or consumed is not None and begin > consumed.end):
                raise ValueError("Gloo completion contradicts its native post or successful consumption")
            completion = begin, end
        return cls(stamp, row["slot"], completion)

    def readiness(self, last_post: int, consumed: ProtocolInterval | None) -> int | None:
        if self.completion is None:
            return None
        begin, end = self.completion
        begin = max(begin, last_post)
        if consumed is not None:
            end = min(end, consumed.end)
        return begin - last_post if begin <= end else None


@dataclass(frozen=True, slots=True)
class ProtocolWorkRecord:
    key: tuple
    operation: str
    spec: CpuTransferSpec
    posted: ProtocolInterval
    consumed: ProtocolInterval | None
    transport: TransportPost | None

    @classmethod
    def read(cls, row: dict) -> "ProtocolWorkRecord":
        posted = ProtocolInterval.read(row["interval"])
        consumed = ProtocolInterval.read(row["consumed"]) if row["consumed"] is not None else None
        transport = TransportPost.read(raw, posted, consumed) if (raw := row.get("transport")) is not None else None
        return cls(
            tuple(row["key"]), row["operation"], CpuTransferSpec.read(row["descriptor"]), posted, consumed, transport,
        )


class CpuProtocolWork:
    """Use the same native message geometry for demands and measurements."""

    def __init__(self, records: dict[int, dict]) -> None:
        self.records = records

    @staticmethod
    def posts(record: dict) -> Iterator[ProtocolWorkRecord]:
        if record.get("transport_clock", "monotonic_raw_ns") != "monotonic_raw_ns":
            raise ValueError("CPU transport requires a shared RAW clock")
        for row in record["posts"]:
            yield ProtocolWorkRecord.read(row)

    @classmethod
    def local(cls, record: dict) -> Iterator[tuple[dict, dict, int, tuple[int, int] | None]]:
        for post in cls.posts(record):
            interval = post.posted
            if interval.channel is not None:
                stamp = post.transport.stamp if post.transport is not None else None
                before = (interval.begin, stamp) if stamp is not None else None
                after = (stamp, interval.end) if stamp is not None else None
                for suffix, bounds in (("_before_post", before), ("_after_post", after)):
                    identity, features = post.spec.service(interval.channel, interval.operation + suffix)
                    yield identity, features, interval.thread, bounds

            consumed = post.consumed
            if post.operation in {"isend", "irecv"} and consumed is not None and consumed.channel is not None:
                identity, features = post.spec.service(consumed.channel, consumed.operation)
                yield identity, features, consumed.thread, (consumed.begin, consumed.end)

    def transfers(self) -> Iterator[tuple[int, dict, dict, int | None]]:
        messages: dict[tuple, dict[int, ProtocolWorkRecord]] = defaultdict(dict)
        for rank, record in self.records.items():
            for post in self.posts(record):
                roles = messages[post.key]
                if rank in roles:
                    raise ValueError("CPU transport repeats an observed endpoint")
                roles[rank] = post

        for peers in messages.values():
            if len(peers) != 2:
                continue
            left, right = peers.values()
            channel = left.posted.channel or right.posted.channel
            if channel is None:
                continue
            if (left.spec.geometry != right.spec.geometry or left.spec.receiving == right.spec.receiving
                    or (left.spec.source, left.spec.target) != (right.spec.source, right.spec.target)):
                raise ValueError("native CPU message endpoints disagree on transfer geometry or direction")

            last_post = None
            if left.transport is not None and right.transport is not None:
                if left.transport.slot != right.transport.slot:
                    raise ValueError("CPU transport pairs different native slots")
                last_post = max(left.transport.stamp, right.transport.stamp)

            for rank, post in peers.items():
                operation = "cpu_receive_ready" if post.spec.receiving else "cpu_send_ready"
                identity, features = post.spec.service(post.posted.channel or channel, operation)
                duration = post.transport.readiness(last_post, post.consumed) if last_post is not None else None
                yield rank, identity, features, duration
