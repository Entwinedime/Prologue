"""Pair captured CPU work and derive host and transport service samples."""

from collections import defaultdict
from collections.abc import Iterator
from dataclasses import dataclass

from prologue.common.cost import cost_features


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
    completion: tuple[int, int] | None

    @classmethod
    def read(cls, row: dict) -> "TransportPost":
        completion = row["completion_raw_ns"]
        return cls(row["post_raw_ns"], tuple(completion) if completion is not None else None)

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
        transport = TransportPost.read(raw) if (raw := row.get("transport")) is not None else None
        return cls(
            tuple(row["key"]), row["operation"], CpuTransferSpec.read(row["descriptor"]), posted, consumed, transport,
        )


class CpuProtocolWork:
    """Use the same native message geometry for demands and measurements."""

    def __init__(self, records: dict[int, dict]) -> None:
        self.records = records

    @staticmethod
    def posts(record: dict) -> Iterator[ProtocolWorkRecord]:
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
                roles[rank] = post

        for peers in messages.values():
            if len(peers) != 2:
                continue
            left, right = peers.values()
            channel = left.posted.channel or right.posted.channel
            if channel is None:
                continue

            last_post = None
            if left.transport is not None and right.transport is not None:
                last_post = max(left.transport.stamp, right.transport.stamp)

            for rank, post in peers.items():
                operation = "cpu_receive_ready" if post.spec.receiving else "cpu_send_ready"
                identity, features = post.spec.service(post.posted.channel or channel, operation)
                duration = post.transport.readiness(last_post, post.consumed) if last_post is not None else None
                yield rank, identity, features, duration
