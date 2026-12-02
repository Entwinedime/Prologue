"""Broker native rank activity at one framed Worker turn per epoch."""

import sys
from collections import deque
from dataclasses import dataclass
from selectors import EVENT_READ, PollSelector
from time import monotonic, time_ns
from typing import TypeAlias

from prologue.common.control_peer import Object, ProtocolError, closed, diagnostic, integer, text
from prologue.common.diagnostic import ContractError
from prologue.integrations.runtimes.pytorch.control_calls import CollectiveCalls, PointToPointCalls

CallId: TypeAlias = tuple[int, int, int]
UNIT = {"type": "unit", "value": None}
RESOURCE_CALLS = frozenset({
    "declare_resources", "free_slots", "capacity", "slots", "allocate", "bind_prefix",
    "release_request", "release_pages", "state_slots", "prefix",
})


class NativeStopped(Exception):
    """The core ended serving at a suspended native control boundary."""

    def __init__(self, confirm: bool = False) -> None:
        super().__init__(confirm)
        self.confirm = confirm


class RankFailure(ProtocolError):
    """A rank exited before acknowledging a clean shutdown."""


@dataclass(slots=True, frozen=True)
class WorkerCall:
    operation: str
    message: dict
    rank: int
    channel: object = None
    deliveries: tuple = ()


@dataclass(slots=True, frozen=True)
class Turn:
    job: str
    epoch: int
    number: int
    command: Object
    replies: list


def decode_turn(frame: object) -> Turn:
    row = closed(frame, {"v", "job_id", "world_epoch", "turn", "kind", "body"})
    if integer(row["v"]) != 2 or row["kind"] != "turn":
        raise ProtocolError("invalid Worker turn kind or version")
    body = closed(row["body"], {"command", "replies"})
    command = closed(body["command"], {"op"}, {"abi_id", "sglang_contract_digest", "rank_roles",
                                                    "plan_nonce", "next_epoch", "reason"})
    opcode = text(command["op"])
    if opcode == "hello":
        closed(command, {"op", "abi_id", "sglang_contract_digest", "rank_roles", "plan_nonce"})
        for field in ("abi_id", "sglang_contract_digest", "plan_nonce"):
            text(command[field])
        if type(command["rank_roles"]) is not list:
            raise ProtocolError("rank_roles must be an array")
    elif opcode == "reset":
        integer(closed(command, {"op", "next_epoch"})["next_epoch"], minimum=1)
    elif opcode == "teardown":
        text(closed(command, {"op", "reason"})["reason"])
    elif opcode in ("advance", "await_progress"):
        closed(command, {"op"})
    else:
        raise ProtocolError("unknown Worker command")
    if type(body["replies"]) is not list:
        raise ProtocolError("terminal replies must be an array")
    return Turn(text(row["job_id"]), integer(row["world_epoch"], minimum=1),
                integer(row["turn"], minimum=1), command, body["replies"])


def terminal(raw: object, epoch: int) -> tuple[CallId, Object | ContractError]:
    row = closed(raw, {"call_id", "ok"}, {"result", "error"})
    call_id = row["call_id"]
    if type(call_id) is not list or len(call_id) != 3 or integer(call_id[0], minimum=1) != epoch:
        raise ProtocolError("terminal reply has invalid call identity")
    identity = (epoch, integer(call_id[1]), integer(call_id[2]))
    if row["ok"] is True:
        result = closed(closed(row, {"call_id", "ok", "result"})["result"], {"type", "value"})
        match text(result["type"]):
            case "unit":
                if result["value"] is not None:
                    raise ProtocolError("unit must carry null")
            case "rank_plan":
                plan = closed(result["value"], {"source", "settings", "workload"})
                if any(type(plan[field]) is not dict for field in plan):
                    raise ProtocolError("rank plan sections must be objects")
            case "value":
                if result["value"] is None:
                    raise ProtocolError("null requires a unit reply")
            case "ticket":
                ticket = closed(result["value"], {"world_epoch", "rank", "key"})
                if integer(ticket["world_epoch"], minimum=1) != epoch or integer(ticket["rank"]) != identity[1]:
                    raise ProtocolError("transport ticket does not belong to the rank call")
                key = ticket["key"]
                if type(key) is not list or len(key) != 6:
                    raise ProtocolError("invalid transport ticket key")
                text(key[0])
                for number in key[1:5]:
                    integer(number)
                _integers(key[5])
            case _:
                raise ProtocolError("unknown terminal reply type")
        return identity, result
    if row["ok"] is not False:
        raise ProtocolError("expected boolean terminal reply tag")
    return identity, diagnostic(closed(row, {"call_id", "ok", "error"})["error"])


def _integers(raw: object) -> None:
    if type(raw) is not list:
        raise ProtocolError("expected an array of control ordinals")
    for ordinal in raw:
        integer(ordinal)


def rank_reply(call: WorkerCall, result: Object) -> None:
    kind, value = call.message["kind"], result["value"]
    operation = call.message.get("operation")
    expected = "value"
    if kind == "transport.post":
        expected = "ticket"
    elif (call.operation == "send" or kind in {
        "ready", "idle", "stopped", "wake", "collective", "protocol", "transport.wait", "action_values",
        "observed_completion", "read_result", "declare_resources", "bind_prefix", "release_request",
    } or (kind == "state_slots" and operation in {"declare", "bind", "release"})):
        expected = "unit"
    elif kind == "state_slots" and operation == "allocate" and value is None:
        expected = "unit"
    if result["type"] != expected:
        raise ProtocolError(f"{kind} requires a {expected} reply")
    if expected != "value":
        return

    match kind:
        case "input":
            row = closed(value, {"kind", "now_ns", "arrivals"})
            if row["kind"] != "advance":
                raise ProtocolError("input reply must advance the native rank")
            integer(row["now_ns"])
            _integers(row["arrivals"])
        case "completion_notice":
            integer(closed(value, {"event"})["event"])
        case "completed":
            if type(value) is not bool:
                raise ProtocolError("completion reply must be a boolean")
        case "action":
            row = closed(value, {"completed_ns", "values"}, {"observation", "read_boundary"})
            for name in row.keys() - {"values"}:
                integer(row[name])
            if ("read_boundary" in row) != (call.message["action"] == "query") or type(row["values"]) is not dict:
                raise ProtocolError("invalid action reply")
            for binding in row["values"].values():
                reference = closed(binding, {"identity", "version"})
                text(reference["identity"])
                integer(reference["version"])
        case "describe":
            if type(value) is not dict:
                raise ProtocolError("description reply must be an object")
        case "allocate" | "slots":
            members = value
            if kind == "allocate":
                row = closed(value, {"members", "ordering"})
                if row["ordering"] is not None:
                    order = closed(row["ordering"], {"ready_pages", "released_pages"})
                    for count in order.values():
                        integer(count)
                members = row["members"]
            if type(members) is not list or len(members) != len(call.message["members"]):
                raise ProtocolError("resource reply must bind each requested member")
            for member in members:
                binding = closed(member, {"slot", "new_pages", "indices"})
                integer(binding["slot"])
                _integers(binding["new_pages"])
                _integers(binding["indices"])
        case "free_slots":
            _integers(value)
        case "prefix" if operation == "match" or operation == "insert":
            field = "pages" if operation == "match" else "existing_tokens"
            row = closed(value, {"node", "split", field})
            integer(row["node"])
            _integers(row["split"])
            if len(row["split"]) != 2:
                raise ProtocolError("prefix split requires two lengths")
            if operation == "match":
                _integers(row[field])
            else:
                integer(row[field])
        case "prefix" if operation == "evict":
            if type(value) is not list:
                raise ProtocolError("prefix eviction requires an array of page groups")
            for pages in value:
                _integers(pages)
        case "prefix" if operation == "lock":
            integer(value, minimum=-(1 << 63))
        case "capacity" | "state_slots" | "clock" | "release_pages":
            integer(value)
        case _:
            raise ProtocolError(f"unexpected reply to {kind}")


class Broker:
    """Own all state between hello and reset, closing the old world before its acknowledgement."""

    def __init__(self, peer, contract_digest: str, start_world) -> None:
        self.peer = peer
        self.contract_digest = contract_digest
        self.start_world = start_world
        self.world = None
        self.context = None
        self.epoch: int | None = None
        self.job: str | None = None
        self.number = 0
        self.roles: dict[int, str] = {}
        self.sequences: dict[int, int] = {}
        self.bootstrap: set[CallId] = set()
        self.plan: Object | None = None

    def _response(self, turn: Turn, progress: str, calls: list, ack: Object | None = None) -> None:
        body = {"progress": progress, "calls": calls}
        if ack is not None:
            body["ack"] = ack
        self.peer.send({"v": 2, "job_id": turn.job, "world_epoch": turn.epoch, "turn": turn.number,
                        "kind": "reply", "body": body})

    def _rank_failure(self, turn: Turn, error: RankFailure) -> None:
        self.peer.send({"v": 2, "job_id": turn.job, "world_epoch": turn.epoch, "turn": turn.number,
                        "kind": "reply", "body": {"error": {"code": "io", "pointer": "/rank", "detail": str(error)}}})

    def register(self, rank: int, op: str, args: Object) -> Object:
        sequence = self.sequences[rank]
        self.sequences[rank] = sequence + 1
        return {"call_id": [self.epoch, rank, sequence], "rank": rank, "seq": sequence, "op": op, "args": args}

    def _hello(self, turn: Turn) -> None:
        if self.job is not None or turn.replies or turn.number != 1:
            raise ProtocolError("Worker hello is only valid at the start of an epoch")
        command = turn.command
        if command["abi_id"] != "sglang" or command["sglang_contract_digest"] != self.contract_digest:
            raise ProtocolError("Worker ABI or SGLang contract digest differs")
        roles = {}
        for item in command["rank_roles"]:
            role = closed(item, {"rank", "role"})
            rank = integer(role["rank"])
            if rank in roles:
                raise ProtocolError("duplicate Worker rank")
            roles[rank] = text(role["role"])
        self.roles = roles
        self.sequences = dict.fromkeys(roles, 0)
        self.job = turn.job
        self._response(turn, "quiescent", [], {"op": "hello", "ok": True, "plan_nonce": command["plan_nonce"]})

    def _close_world(self) -> None:
        context = self.context
        self.context = None
        self.world = None
        self.bootstrap.clear()
        self.sequences.clear()
        self.roles.clear()
        self.plan = None
        if context is not None:
            context.__exit__(None, None, None)

    def _finish(self, turn: Turn) -> bool:
        command = turn.command
        op = command["op"]
        try:
            replies, plan = self._preflight(turn)
            if op == "reset":
                if turn.epoch + 1 != command["next_epoch"]:
                    raise ProtocolError("next_epoch must be the next consecutive world")
                self._apply_replies(replies, plan)
                if self.bootstrap:
                    raise ProtocolError("live bootstrap calls at reset")
                if self.world is not None:
                    self.world.prepare_reset()
            self._close_world()
        except (OSError, RuntimeError, ProtocolError, ContractError, EOFError) as error:
            try:
                self._close_world()
            except (OSError, RuntimeError, ProtocolError, ContractError, EOFError) as cleanup:
                error.add_note(str(cleanup))
            code = "control_reset_failed" if op == "reset" else "control_teardown_failed"
            self._response(turn, "quiescent", [], {"op": op, "ok": False,
                           "error": {"code": code, "pointer": "/world_epoch", "detail": str(error)}})
            return False
        ack = {"op": op, "ok": True}
        if op == "reset":
            ack["next_epoch"] = command["next_epoch"]
        self._response(turn, "quiescent", [], ack)
        if op == "reset":
            self.epoch = command["next_epoch"]
            self.number = 0
            self.job = None
            return True
        return False

    def _preflight(self, turn: Turn) -> tuple[list[tuple[CallId, Object | ContractError]], Object | None]:
        replies = [terminal(item, turn.epoch) for item in turn.replies]
        if len({identity for identity, _ in replies}) != len(replies):
            raise ProtocolError("duplicate terminal reply")
        plan = self.plan
        for identity, result in replies:
            if self.world is not None:
                self.world.preflight_reply(identity, result)
            else:
                if identity not in self.bootstrap:
                    raise ProtocolError("terminal reply has no outstanding bootstrap call")
                if not isinstance(result, ContractError):
                    if result["type"] != "rank_plan":
                        raise ProtocolError("bootstrap must return a rank plan")
                    if plan is not None and result["value"] != plan:
                        raise ProtocolError("ranks disagree on the bootstrap plan")
                    plan = result["value"]
        return replies, plan

    def _apply_replies(self, replies: list[tuple[CallId, Object | ContractError]], plan: Object | None) -> None:
        for _, result in replies:
            if isinstance(result, ContractError):
                raise result
        for identity, result in replies:
            if self.world is not None:
                self.world.reply(identity, result)
            else:
                self.bootstrap.remove(identity)
        if self.world is None:
            self.plan = plan

    def _advance(self, turn: Turn) -> None:
        self._apply_replies(*self._preflight(turn))

        if self.world is None:
            if self.plan is None:
                if self.bootstrap:
                    self._response(turn, "waiting", [])
                    return
                calls = [self.register(rank, "ready", {"phase": "bootstrap"}) for rank in sorted(self.roles)]
                self.bootstrap.update(tuple(call["call_id"]) for call in calls)
                self._response(turn, "ready" if calls else "quiescent", calls)
                return
            if self.bootstrap:
                self._response(turn, "waiting", [])
                return
            context = self.start_world(self.plan, self.roles, turn.epoch)
            self.world = context.__enter__()
            self.context = context
        progress, calls = self.world.advance(self.register, wait=turn.command["op"] == "await_progress")
        self._response(turn, progress, calls)

    def run(self) -> None:
        try:
            while True:
                turn = decode_turn(self.peer.receive())
                op = turn.command["op"]
                if self.epoch is None:
                    if op != "hello":
                        raise ProtocolError("first Worker turn must be hello")
                    self.epoch = turn.epoch
                if turn.epoch != self.epoch or turn.number != self.number + 1:
                    raise ProtocolError("stale epoch or nonconsecutive Worker turn")
                if self.job is not None and turn.job != self.job:
                    raise ProtocolError("Worker job changed within an epoch")
                self.number = turn.number
                if op == "hello":
                    self._hello(turn)
                elif op in ("reset", "teardown"):
                    if not self._finish(turn):
                        return
                elif self.job is None:
                    raise ProtocolError("Worker epoch must begin with hello")
                else:
                    try:
                        self._advance(turn)
                    except RankFailure as error:
                        self._rank_failure(turn, error)
                        raise
        except (EOFError, ConnectionError):
            return
        except (OSError, RuntimeError, ProtocolError, ContractError) as error:
            try:
                self._close_world()
            except (OSError, RuntimeError, ProtocolError, ContractError, EOFError) as cleanup:
                error.add_note(str(cleanup))
            raise
        finally:
            self._close_world()


class NativeCalls:
    """Coalesce native calls while preserving the logical order of stateful scheduling turns."""

    def __init__(self, connections, context, groups, *, observe=False) -> None:
        self.connections = connections
        self.ranks = {connection: index for index, connection in enumerate(connections)}
        self.context = context
        self.membership = {rank: group for group in groups for rank in group["members"]}
        self.collectives = CollectiveCalls(self._send_to_rank)
        self.collective_positions = {}
        self.transfers = PointToPointCalls()
        self.messages = {rank: [] for rank in range(len(connections))}
        self.stopping = set()
        self.stopped = set()
        self.reset_confirmed = False
        self.ready = deque()
        self.awaiting = {}
        self.initialized = set()
        self.next_rank = 0
        self.selector = PollSelector()
        self.live = {process.sentinel: rank for rank, process in enumerate(context.processes)}
        for reader in (*connections, *self.live):
            self.selector.register(reader, EVENT_READ)

        if observe:
            participants = [{"rank": rank, "group": group["id"]} for rank, group in self.membership.items()]
            record = {"phase": "scope", "backend": "gloo", "operations": ["send", "recv", "isend", "irecv"],
                      "participants": participants}
            self.enqueue("observe", {"kind": "protocol", "record": record}, 0)

    def stop_ranks(self, *, confirm: bool = False) -> None:
        for identity, call in tuple(self.awaiting.items()):
            if (call.channel is not None and call.message["kind"] in {"idle", "input"}
                    and call.message["waiting"] is True):
                try:
                    self._send_to_rank(call.rank, NativeStopped(confirm))
                except RankFailure:
                    if confirm:
                        raise
                else:
                    if confirm:
                        self.stopping.add(call.channel)
                    del self.awaiting[identity]

    def prepare_reset(self) -> None:
        self._collect(0)
        self.stop_ranks(confirm=True)
        if (self.ready or self.awaiting or self.collectives.pending or self.transfers.pending
                or any(self.messages.values()) or len(self.stopped | self.stopping) != len(self.connections)):
            raise ProtocolError("native world has unfinished calls, transfers, or deliveries at reset")
        deadline = monotonic() + 0.5
        while self.stopping:
            remaining = deadline - monotonic()
            if remaining <= 0:
                missing = sorted(self.membership[self.ranks[channel]]["rank"] for channel in self.stopping)
                raise ProtocolError(f"ranks did not confirm clean stop at reset: {missing}")
            self._collect(remaining)
        if self.ready or any(self.messages.values()) or self.collectives.pending or self.transfers.pending:
            raise ProtocolError("native world changed while stopping ranks at reset")
        self.reset_confirmed = True

    def close(self) -> None:
        self.selector.close()
        self.ready.clear()
        self.awaiting.clear()
        self.messages.clear()
        self.collectives.pending.clear()
        self.collective_positions.clear()
        self.transfers.pending.clear()

    def enqueue(self, operation, message, rank, channel=None, deliveries=()):
        self.ready.append(WorkerCall(operation, message, rank, channel, deliveries))

    def receive_worker(self, channel, rank, operation, message) -> None:
        group = self.membership[rank]
        if channel in self.stopping:
            if operation != "stopped" or message is not None:
                raise ProtocolError(f"native rank {group['rank']} did not stop cleanly: {message}")
            self.stopping.remove(channel)
            self.stopped.add(channel)
            return
        if operation == "stopped":
            raise ProtocolError(f"unsolicited stop from native rank {group['rank']}")
        if operation == "messages":
            deliveries = tuple({"source": rank, **delivery} for delivery in message["deliveries"])
            if message["completion"] is not None:
                notice = {**message["completion"], "kind": "completion_notice"}
                self.enqueue("delivery", notice, rank, deliveries=deliveries)
            else:
                self.deliver(deliveries)
            self._send_to_rank(rank, self.messages[rank])
            self.messages[rank] = []
            return
        if operation == "collective_post":
            members = message["members"]
            ranks = [self.membership[member]["rank"] for member in members]
            group_owner = message["group"], tuple(ranks), rank
            position = self.collective_positions.get(group_owner, 0)
            self.collective_positions[group_owner] = position + 1
            operations = {"broadcast": "broadcast", "gather": "all_gather_into_tensor", "minimum": "all_reduce"}
            op = operations[message["kind"]]
            self.enqueue("collective_post", {"kind": "collective", "operation": op, "group": ranks,
                "sequence": position, "operand": {"dtype": message["dtype"], "shape": message["shape"],
                    "bytes": message["bytes"], "binding": message["group"]}}, rank, channel, (message,))
            return
        if operation == "collective_wait":
            self.collectives.wait(rank, message)
            return
        if operation == "metadata_post":
            key = self.transfers.post(rank, message)
            source, target = message["source"], message["target"]
            destination = source if message["receiving"] else target
            channel_name = message["group"]
            members = sorted(self.membership[member]["rank"] for member in message["members"])
            self.enqueue("metadata_post", {"kind": "transport.post", "channel": channel_name, "sequence": key[4],
                "group": members, "peer": self.membership[destination]["rank"], "tag": message["tag"],
                "direction": "recv" if message["receiving"] else "send", "operand": {"dtype": message["dtype"],
                    "shape": message["shape"], "bytes": message["elements"] * message["element_bytes"],
                    "binding": {"element_bytes": message["element_bytes"], "execution": message["execution"]}}},
                rank, channel, (key,))
            return
        if operation == "metadata_wait":
            handle = message["key"]
            self.enqueue("metadata_wait", {"kind": "transport.wait", "ticket": handle["ticket"]},
                         rank, channel, (handle["key"], message["execution"]))
            return
        if message["kind"] == "input" and not group["ingress"]:
            raise ProtocolError("only the native input rank receives core arrivals")
        if message["kind"] == "ready":
            message = {"kind": "ready", "phase": "initialized"}
        self.enqueue(operation, message, rank, channel)

    def deliver(self, deliveries, completion=None):
        if not deliveries:
            return
        for packet in deliveries:
            self.messages[packet["target"]].append(
                {"source": packet["source"], "value": packet["value"], "completion": completion}
            )
        recipients = sorted({self.membership[packet["target"]]["id"] for packet in deliveries})
        self.enqueue("notify", {"kind": "wake", "groups": recipients}, deliveries[0]["source"])

    def preflight_reply(self, identity: CallId, result: Object | ContractError) -> None:
        call = self.awaiting.get(identity)
        if call is None:
            raise ProtocolError("terminal response does not own an outstanding rank call")
        if not isinstance(result, ContractError):
            rank_reply(call, result)
            if call.operation == "metadata_post":
                channel, source, target, tag, sequence = call.deliveries[0]
                expected = [channel, self.membership[source]["rank"], self.membership[target]["rank"], tag,
                            sequence, call.message["group"]]
                if result["value"]["key"] != expected:
                    raise ProtocolError("transport ticket names a different route")

    def _send_to_rank(self, rank: int, value: object) -> None:
        try:
            self.connections[rank].send(value)
        except (EOFError, OSError) as error:
            process = self.context.processes[rank]
            process.join(timeout=0.025)
            raise RankFailure(f"native rank {self.membership[rank]['rank']} could not receive reply "
                              f"(pid={process.pid}, exitcode={process.exitcode})") from error

    def reply(self, identity: CallId, result: Object) -> None:
        call = self.awaiting.pop(identity)
        value = result["value"]
        kind = call.message["kind"]
        if call.operation == "delivery":
            self.deliver(call.deliveries, value["event"])
        elif call.operation == "collective_post":
            self.collectives.post(call.rank, call.deliveries[0])
        elif call.operation == "metadata_post":
            self._send_to_rank(call.rank, {"key": call.deliveries[0], "ticket": value})
        elif call.operation == "metadata_wait":
            self._send_to_rank(call.rank, self.transfers.consume(call.rank, call.deliveries[0]))
        elif call.channel is not None:
            if kind == "ready":
                self.initialized.add(call.rank)
                if len(self.initialized) == len(self.connections):
                    print(f"Prologue native workers ready ns={time_ns()}", file=sys.stderr, flush=True)
            self._send_to_rank(call.rank, value)
            if kind == "stopped":
                self.stopped.add(call.channel)

    def quiescent(self) -> bool:
        blocked = self.stopped | {self.connections[rank] for rank in self.collectives.blocked()}
        for call in (*self.ready, *self.awaiting.values()):
            if call.channel is not None:
                blocked.add(call.channel)
        return len(blocked) == len(self.connections)

    def _collect(self, timeout: float) -> None:
        events = self.selector.select(timeout)
        # Read rank pipes before inspecting process sentinels from the same poll.
        for key, _ in events:
            reader = key.fileobj
            if reader in self.live:
                continue
            try:
                request = reader.recv()
            except (EOFError, ConnectionResetError):
                self.selector.unregister(reader)
                if reader not in self.stopped:
                    self._rank_exit(self.ranks[reader])
                continue
            self.receive_worker(reader, self.ranks[reader], *request)
        for key, _ in events:
            sentinel = key.fileobj
            if sentinel in self.live:
                self.selector.unregister(sentinel)
                self._rank_exit(self.live.pop(sentinel))

    def _rank_exit(self, rank: int) -> None:
        # Inspect the child directly so PyTorch cannot terminate its siblings while joining the context.
        process = self.context.processes[rank]
        process.join(timeout=0.025)
        if self.connections[rank] not in self.stopped or process.exitcode not in (None, 0):
            raise RankFailure(f"native rank {self.membership[rank]['rank']} exited "
                                f"before clean shutdown (pid={process.pid}, exitcode={process.exitcode})")

    def advance(self, register, *, wait: bool):
        self._collect(0.05 if wait else 0.0)
        quiescent = self.quiescent()
        immediate = {"capacity", "free_slots", "describe", "completed", "completion_notice", "observed_completion",
                     "wake", "read_result", "action_values", "protocol", "clock", "ready", "collective", "stopped"}
        selected = [call for call in self.ready if call.message["kind"] in immediate]
        if len(self.initialized) < len(self.connections) or quiescent:
            scheduled = [call for call in self.ready if call.message["kind"] not in immediate]
            if scheduled:
                call = min(scheduled, key=lambda item: (item.rank - self.next_rank) % len(self.connections))
                self.next_rank = (call.rank + 1) % len(self.connections)
                selected.append(call)
        calls = []
        for call in selected:
            self.ready.remove(call)
            op = call.message["kind"]
            args = {name: value for name, value in call.message.items() if name != "kind"}
            rank = self.membership[call.rank]["rank"]
            if op == "transport.wait" and (execution := call.deliveries[1]) is not None:
                record = {"kind": "transport.wait_context", "ticket": args["ticket"], "execution": execution}
                context = register(rank, "protocol", {"record": record})
                self.awaiting[tuple(context["call_id"])] = WorkerCall("observe", {"kind": "protocol"}, call.rank)
                calls.append(context)
            if op in RESOURCE_CALLS:
                args = {"call": op, "operation": args.pop("operation", UNIT), "args": args}
                op = "resource"
            frame = register(rank, op, args)
            self.awaiting[tuple(frame["call_id"])] = call
            calls.append(frame)
        return ("ready" if calls else "quiescent" if quiescent else "waiting"), calls
