"""Broker deterministic native turns between fresh workers and the core."""

import sys
from collections import deque
from dataclasses import dataclass
from selectors import EVENT_READ, PollSelector
from time import time_ns

from prologue.integrations.runtimes.pytorch.control import CollectiveCalls, PointToPointCalls


class NativeStopped(Exception):
    """The core ended drained serving at a suspended native control boundary."""


class SessionReset(Exception):
    """The core ended this run and is waiting for worker teardown."""


@dataclass
class WorkerCall:
    operation: str
    message: dict
    participants: tuple
    deliveries: tuple = ()


class NativeCalls:
    """Keep worker calls suspended independently until their core response arrives."""

    def __init__(self, peer, connections, context, groups, *, observe=False) -> None:
        self.peer = peer
        self.connections = connections
        self.ranks = {connection: rank for rank, connection in enumerate(connections)}
        self.context = context
        self.membership = {rank: group for group in groups for rank in group["members"]}
        self.collectives = CollectiveCalls()
        self.transfers = PointToPointCalls()
        self.messages = {rank: [] for rank in range(len(connections))}
        self.closing = False
        self.stopped = set()
        self.startup = set()
        self.ready = deque()
        self.awaiting = {}
        self.sequence = 0
        self.polled = False
        self.initialized = False
        self.next_rank = 0

        if observe:
            participants = [{"rank": rank, "group": group["id"]} for rank, group in self.membership.items()]
            record = {"phase": "scope", "backend": "gloo", "operations": ["send", "recv", "isend", "irecv"],
                      "participants": participants}
            self.enqueue("observe", {"kind": "protocol", "group": self.membership[0]["id"], "record": record})

    def enqueue(self, operation, message, participants=(), deliveries=()):
        self.ready.append(WorkerCall(operation, message, participants, deliveries))

    def receive_worker(self, channel, rank, operation, message) -> None:
        group = self.membership[rank]

        if self.closing and (operation != "send" or message.get("kind") != "stopped"):
            raise ValueError("Native worker requested work after drained shutdown")

        if operation == "messages":
            deliveries = tuple({"source": rank, **delivery} for delivery in message["deliveries"])
            if message["completion"] is not None:

                # Keep the caller free to run; only publication waits for the core's actual completion events.
                notice = {**message["completion"], "kind": "completion_notice", "group": group["id"]}
                self.enqueue("delivery", notice, deliveries=deliveries)
            else:
                self.deliver(deliveries)

            channel.send(self.messages[rank])
            self.messages[rank] = []
            return

        if operation == "collective_post":
            self.collectives.post(channel, rank, message)
            return

        if operation == "collective_wait":
            self.collectives.wait(channel, rank, message)
            return

        if operation == "metadata_post":
            key = self.transfers.post(rank, message)
            descriptor = {name: value for name, value in message.items() if name not in {"values", "execution"}}
            message = {
                "kind": "cpu_post", "group": group["id"], "key": key, "descriptor": descriptor,
                "execution": message["execution"],
                "source": self.membership[message["source"]]["id"], "target": self.membership[message["target"]]["id"],
            }
            self.enqueue("cpu_post", message, (channel,))

            return

        if operation == "metadata_wait":
            self.enqueue("cpu_wait", {
                "kind": "cpu_wait", "group": group["id"], "key": message["key"], "execution": message["execution"],
            }, (channel,))
            return

        message = {**message, "group": group["id"]}
        if message["kind"] == "input" and not group["ingress"]:
            raise ValueError("Only the native input rank receives core arrivals")

        if message["kind"] != "ready":
            self.enqueue(operation, message, (channel,))
            return

        # Only startup waits for the world; native CPU collectives own all later rank agreement.
        if operation != "send":
            raise ValueError("Native startup readiness must be a notification")
        self.startup.add(channel)
        if len(self.startup) == len(self.connections):
            print(f"Prologue native workers ready ns={time_ns()}", file=sys.stderr, flush=True)
            self.enqueue("send", {"kind": "ready"}, tuple(self.connections))
            self.startup.clear()

    def deliver(self, deliveries, completion=None):
        if not deliveries:
            return
        for packet in deliveries:
            self.messages[packet["target"]].append(
                {"source": packet["source"], "value": packet["value"], "completion": completion}
            )

        # Publish the wakeup after queuing metadata; a receiver must never miss that change while parking.
        source = self.membership[deliveries[0]["source"]]["id"]
        recipients = sorted({self.membership[packet["target"]]["id"] for packet in deliveries})
        self.enqueue("notify", {"kind": "wake", "group": source, "groups": recipients})

    def receive_core(self) -> None:
        message = self.peer.receive()
        if message["kind"] == "reset":
            raise SessionReset()
        if message["kind"] == "shutdown":
            self.shutdown()
            return
        if message["kind"] != "turn":
            raise ValueError(f"Unexpected native control frame: {message['kind']}")
        if "reply" in message:
            self.reply(message["reply"], message["result"])

        if message["next"]:
            if self.polled:
                raise ValueError("Core issued overlapping native turns")
            self.polled = True

    def reply(self, identity, result):
        call = self.awaiting.pop(identity)
        if call.operation == "delivery":
            self.deliver(call.deliveries, result["event"])
            return

        for channel in call.participants:
            if call.operation == "cpu_wait":
                channel.send(self.transfers.consume(self.ranks[channel], result["key"]))
            else:
                channel.send(result["key"] if call.operation == "cpu_post" else result)

    def unfinished(self):
        return self.awaiting or self.startup or self.ready or self.collectives.pending or self.transfers.pending

    def shutdown(self):
        if self.ready or self.startup or not self.quiescent() or any(
            call.message["kind"] not in {"input", "idle"}
            and not (call.message["kind"] == "cpu_wait" and not call.message["execution"]["in_flow"])
            for call in self.awaiting.values()
        ):
            raise ValueError("Native shutdown requires suspended participants and no unfinished serving calls")

        self.closing = True

        # The core drained serving and its execution graph; cancel private CPU waits without injecting PP messages.
        self.awaiting.clear()
        self.collectives.pending.clear()
        self.transfers.pending.clear()
        for channel in self.connections:
            if channel not in self.stopped:
                channel.send(NativeStopped())

    def quiescent(self) -> bool:
        blocked = self.stopped | self.startup | self.collectives.blocked()
        calls = [*self.ready, *self.awaiting.values()]
        for call in calls:
            blocked.update(call.participants)

        return len(blocked) == len(self.connections)

    def dispatch(self) -> None:
        if not self.polled:
            return
        if self.ready:
            parked = False
            if not self.initialized:
                call = self.ready.popleft()
            else:

                # Read-only replies and observations must not consume a native scheduling turn.
                call = next((item for item in self.ready if item.message["kind"] in {
                    "capacity", "free_slots", "describe", "completed", "completion_notice", "observed_completion",
                    "wake", "read_result", "action_values", "protocol", "clock",
                } or (item.message["kind"] == "state_slots" and item.message["operation"] == "available")), None)

                if call is None:
                    if not self.quiescent():
                        return
                    parked = True

                    # Resolve a stable logical turn after native actors reach their visible boundaries.
                    call = min(
                        self.ready,
                        key=lambda item: (
                            (self.ranks[item.participants[0]] - self.next_rank) % len(self.connections)
                        ),
                    )
                    self.next_rank = (self.ranks[call.participants[0]] + 1) % len(self.connections)

                self.ready.remove(call)

            identity = self.sequence
            self.sequence += 1
            acknowledge = call.operation in {"send", "notify"}
            frame = {"kind": "call", "id": identity, "message": call.message}

            # Dispatching a blocked actor without acknowledging it cannot make new work ready.
            if parked and not self.ready and not acknowledge:
                frame["waiting"] = True
            self.peer.send(frame)

            if acknowledge:
                if call.message["kind"] == "ready":
                    self.initialized = True
                if call.message["kind"] == "stopped":
                    self.stopped.update(call.participants)

                for channel in call.participants:
                    channel.send(None)
            else:
                self.awaiting[identity] = call

        else:
            if not self.quiescent():
                return
            self.peer.send({"kind": "waiting"})

        self.polled = False

    def run(self) -> None:
        channels = self.ranks.copy()
        live = {process.sentinel for process in self.context.processes}
        control = self.peer.reader

        # Keep the native polling order and reuse registrations for this worker world.
        with PollSelector() as selector:
            for reader in (*channels, *live, control):
                selector.register(reader, EVENT_READ)

            core_open = True
            while live:
                buffered = core_open and self.peer.buffered()
                readable = [key.fileobj for key, _ in selector.select(0 if buffered else None)]
                if buffered and control not in readable:
                    readable.append(control)

                for channel in readable:
                    if channel in live:
                        live.remove(channel)
                        selector.unregister(channel)
                        self.context.join(timeout=0)
                    elif channel is control:
                        try:
                            self.receive_core()
                        except EOFError:
                            if self.unfinished():
                                raise
                            selector.unregister(channel)
                            core_open = False
                            self.polled = False
                    else:
                        try:
                            request = channel.recv()
                        except EOFError:
                            del channels[channel]
                            selector.unregister(channel)
                            continue

                        if not core_open:
                            raise EOFError("Native worker requested work after core exit")
                        self.receive_worker(channel, channels[channel], *request)

                self.dispatch()

        if self.unfinished():
            raise RuntimeError("Native workers exited with unfinished calls or metadata transport")
