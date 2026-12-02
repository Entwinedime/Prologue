"""Framed, credential-checked Unix control connections."""

import os
import socket
import stat
from concurrent.futures import Future
from contextlib import contextmanager
from dataclasses import dataclass
from enum import StrEnum
from pathlib import Path
from re import fullmatch
from secrets import token_hex
from struct import Struct
from threading import Lock, Thread
from typing import TypeAlias

from prologue.common.diagnostic import ContractError, ErrorCode
from prologue.common.io import decode_json, encode_json
from prologue.common.schema import JsonValue

MIN_FRAME_BYTES = 256
MAX_FRAME_BYTES = 8_388_608
_PREFIX = Struct(">I")
_CREDENTIALS = Struct("=iII")
Object: TypeAlias = dict[str, JsonValue]


class ProtocolError(ValueError):
    """An invalid frame or control envelope."""


def closed(raw: object, required: set[str], optional: set[str] | None = None) -> Object:
    if type(raw) is not dict or not required <= raw.keys() or raw.keys() - required - (optional or set()):
        raise ProtocolError(f"invalid control object, expected fields {sorted(required)}")
    return raw


def integer(raw: object, *, minimum: int = 0) -> int:
    if type(raw) is not int or not minimum <= raw < 1 << 63:
        raise ProtocolError("invalid control integer")
    return raw


def text(raw: object) -> str:
    if type(raw) is not str or not raw:
        raise ProtocolError("expected nonempty control string")
    return raw


def diagnostic(raw: object) -> ContractError:
    row = closed(raw, {"code", "pointer", "detail"})
    if not all(type(value) is str for value in row.values()):
        raise ProtocolError("invalid diagnostic")
    try:
        code = ErrorCode(row["code"])
    except ValueError as error:
        raise ProtocolError("unknown diagnostic code") from error
    return ContractError(code, row["detail"], row["pointer"])


def _private_parent(path: Path) -> None:
    parent = path.parent.lstat()
    if not stat.S_ISDIR(parent.st_mode) or stat.S_IMODE(parent.st_mode) != 0o700 or parent.st_uid != os.geteuid():
        raise ContractError(ErrorCode.UNAUTHORIZED_PEER, "control socket requires a private owner-only directory")


class FramedUdsPeer:
    def __init__(self, connection: socket.socket) -> None:
        _, uid, _ = _CREDENTIALS.unpack(connection.getsockopt(socket.SOL_SOCKET, socket.SO_PEERCRED, _CREDENTIALS.size))
        if uid != os.geteuid():
            raise ContractError(ErrorCode.UNAUTHORIZED_PEER, "control peer UID differs from effective UID")
        self.socket = connection
        self.max_frame = MAX_FRAME_BYTES

    @classmethod
    def connect(cls, path: Path) -> "FramedUdsPeer":
        _private_parent(path)
        connection = socket.socket(socket.AF_UNIX, socket.SOCK_STREAM)
        try:
            connection.connect(os.fspath(path))
            return cls(connection)
        except (OSError, ContractError):
            connection.close()
            raise

    @classmethod
    @contextmanager
    def listen(cls, path: Path):
        _private_parent(path)
        with socket.socket(socket.AF_UNIX, socket.SOCK_STREAM) as listener:
            listener.bind(os.fspath(path))
            try:
                listener.listen()
                yield listener
            finally:
                path.unlink(missing_ok=True)

    @classmethod
    def accept(cls, listener: socket.socket) -> "FramedUdsPeer":
        connection, _ = listener.accept()
        try:
            return cls(connection)
        except (OSError, ContractError):
            connection.close()
            raise

    def fileno(self) -> int:
        return self.socket.fileno()

    def close(self) -> None:
        self.socket.close()

    def __enter__(self) -> "FramedUdsPeer":
        return self

    def __exit__(self, *_: object) -> None:
        self.close()

    def _read(self, count: int) -> bytearray:
        data = bytearray(count)
        remaining = memoryview(data)
        while remaining:
            received = self.socket.recv_into(remaining)
            if not received:
                raise EOFError("control connection closed")
            remaining = remaining[received:]
        return data

    def receive(self) -> JsonValue:
        try:
            (size,) = _PREFIX.unpack(self._read(_PREFIX.size))
            if not 0 < size <= self.max_frame:
                raise ProtocolError("invalid control frame size")
            data = self._read(size)
        except (EOFError, OSError, ProtocolError):
            self.close()
            raise
        try:
            return decode_json(data, limit=self.max_frame)
        except ValueError as error:
            self.close()
            raise ProtocolError("invalid control JSON") from error

    def send(self, message: Object) -> None:
        payload = encode_json(message).encode("utf-8")
        if not 0 < len(payload) <= self.max_frame:
            raise ContractError(ErrorCode.FRAME_TOO_LARGE, "request exceeds negotiated max_frame")
        self.socket.sendall(_PREFIX.pack(len(payload)) + payload)


class ManagementOp(StrEnum):
    HELLO = "hello"
    RUN_JOB = "run_job"
    CANCEL_JOB = "cancel_job"
    SHUTDOWN = "shutdown"


@dataclass(slots=True, frozen=True)
class _Pending:
    operation: ManagementOp
    future: Future[Object]
    job: JsonValue
    kind: JsonValue
    poll_margins: bool
    outputs: tuple[tuple[str, str], ...]


class ResidentClient:
    """One reader demultiplexes concurrent requests by their ascending wire IDs."""

    def __init__(self, peer: FramedUdsPeer, expected_binary_sha256: str, *,
                 max_frame: int = MAX_FRAME_BYTES, timeout: float = 5.0) -> None:
        self._peer = peer
        self._sending = Lock()
        self._state = Lock()
        self._pending: dict[int, _Pending] = {}
        self._next = 0
        self._failure: Exception | None = None
        self._reader = Thread(target=self._read, name="prologue-management", daemon=True)
        self._reader.start()
        nonce = token_hex(16)
        try:
            hello = self.request(ManagementOp.HELLO, {"role": "host", "nonce": nonce, "max_frame": max_frame},
                                 timeout=timeout)
            if (hello["role"] != "engine" or hello["nonce"] != nonce
                    or hello["engine_sha256"] != expected_binary_sha256
                    or not MIN_FRAME_BYTES <= hello["max_frame"] <= min(max_frame, MAX_FRAME_BYTES)):
                raise ProtocolError("management peer identity or negotiation mismatch")
            peer.max_frame = hello["max_frame"]
        except (OSError, EOFError, ValueError, TimeoutError):
            self.close()
            raise

    @classmethod
    def connect(cls, path: Path, expected_binary_sha256: str, **options) -> "ResidentClient":
        return cls(FramedUdsPeer.connect(path), expected_binary_sha256, **options)

    def __enter__(self) -> "ResidentClient":
        return self

    def __exit__(self, *_: object) -> None:
        self.close()

    @property
    def connected(self) -> bool:
        with self._state:
            return self._failure is None

    def close(self) -> None:
        try:
            self._peer.socket.shutdown(socket.SHUT_RDWR)
        except OSError:
            pass
        self._reader.join()
        self._peer.close()

    def submit(self, operation: ManagementOp, body: Object) -> Future[Object]:
        inputs = body.get("input")
        inputs = inputs if type(inputs) is dict else {}
        kind = body.get("kind")
        requested = inputs if kind == "expand_action" else inputs.get("outputs")
        roles = ("result",) if kind == "expand_action" else ("result", "trace", "execution_inputs", "gaps")
        outputs = tuple((role, requested[f"{role}_path"]) for role in roles
                        if type(requested) is dict and type(requested.get(f"{role}_path")) is str)
        with self._sending:
            with self._state:
                if self._failure is not None:
                    raise self._failure
                self._next += 1
                identity = self._next
                future: Future[Object] = Future()
                future.set_running_or_notify_cancel()
                self._pending[identity] = _Pending(
                    operation, future, body.get("job_id"), kind, inputs.get("poll_margins") is True, outputs,
                )
            try:
                self._peer.send({"v": 2, "id": identity, "op": operation, "body": body})
            except (OSError, ValueError):
                with self._state:
                    self._pending.pop(identity, None)
                raise
        return future

    def request(self, operation: ManagementOp, body: Object, *, timeout: float) -> Object:
        return self.submit(operation, body).result(timeout)

    def _read(self) -> None:
        try:
            while True:
                raw = self._peer.receive()
                row = closed(raw, {"v", "id", "ok"}, {"body", "error"})
                identity = integer(row["id"], minimum=1)
                if integer(row["v"]) != 2 or type(row["ok"]) is not bool:
                    raise ProtocolError("invalid management response version or result tag")
                with self._state:
                    pending = self._pending.get(identity)
                if pending is None:
                    raise ProtocolError("unsolicited management response")
                if row["ok"]:
                    closed(row, {"v", "id", "ok", "body"})
                    body = _read_body(pending, row["body"])
                else:
                    closed(row, {"v", "id", "ok", "error"})
                    body = diagnostic(row["error"])
                with self._state:
                    del self._pending[identity]
                if isinstance(body, ContractError):
                    pending.future.set_exception(body)
                else:
                    pending.future.set_result(body)
        except (OSError, EOFError, ValueError) as error:
            with self._state:
                self._failure = error
                pending_requests = self._pending
                self._pending = {}
            for request in pending_requests.values():
                request.future.set_exception(error)


def _receipt(raw: object, path: str, *, complete: bool, role: bool = True) -> None:
    fields = {"path", "sha256", "bytes", "complete"}
    row = closed(raw, fields | {"role"} if role else fields)
    if text(row["path"]) != path or row["complete"] is not complete:
        raise ProtocolError("output receipt differs from the requested output")
    if not fullmatch(r"[0-9a-f]{64}", text(row["sha256"])):
        raise ProtocolError("invalid output digest")
    integer(row["bytes"])


def _receipts(raw: object, expected: dict[str, str], *, complete: bool) -> None:
    if type(raw) is not list:
        raise ProtocolError("output receipts must be an array")
    order = ("result", "trace", "execution_inputs", "gaps") if complete else ("trace", "execution_inputs")
    remaining = expected.copy()
    previous = -1
    for receipt in raw:
        row = closed(receipt, {"role", "path", "sha256", "bytes", "complete"})
        role = text(row["role"])
        if role not in remaining or role not in order:
            raise ProtocolError("unexpected or duplicate output role")
        index = order.index(role)
        if index <= previous:
            raise ProtocolError("output receipts are out of canonical order")
        previous = index
        _receipt(row, remaining.pop(role), complete=complete)
    if complete and remaining:
        raise ProtocolError("missing requested output receipts")


def _poll_margins(raw: object) -> None:
    gates = closed(raw, {"by_gate"})["by_gate"]
    order = ("input", "completed", "pd_ready")
    if type(gates) is not list or len(gates) != len(order):
        raise ProtocolError("expected one poll margin summary per gate")
    for name, item in zip(order, gates, strict=True):
        gate = closed(item, {"gate", "ready_min_nonnegative", "miss_max_negative",
                             "poll_count", "exact_ties", "terminal_pending_count"})
        if gate["gate"] != name:
            raise ProtocolError("poll margin gates are out of canonical order")
        for field in ("poll_count", "exact_ties", "terminal_pending_count"):
            integer(gate[field])
        for field in ("ready_min_nonnegative", "miss_max_negative"):
            if gate[field] is None:
                continue
            witness = closed(gate[field], {"poll_action_id", "readiness_id", "gate", "poll_ns",
                                           "ready_ns", "margin_ns", "pending_count"})
            for key in ("poll_action_id", "poll_ns", "ready_ns"):
                integer(witness[key])
            integer(witness["pending_count"], minimum=int(field == "miss_max_negative"))
            text(witness["readiness_id"])
            margin = integer(witness["margin_ns"], minimum=-(1 << 63))
            if (witness["gate"] != name or margin != witness["poll_ns"] - witness["ready_ns"]
                    or (margin < 0) != (field == "miss_max_negative")):
                raise ProtocolError("invalid poll margin witness")


def _gap(raw: object) -> None:
    gap = closed(raw, {"kind", "action_id", "reason", "body"})
    integer(gap["action_id"])
    if gap["kind"] == "structural" and gap["reason"] in ("no_declared_candidates", "unmatched_conditions"):
        body = closed(gap["body"], {"abi_id", "action_kind", "branch_tag_hint", "role", "topology",
                                   "member_lengths_vector", "page_table_geometry", "mask_kind", "state_summary"})
        for field in ("abi_id", "action_kind", "role"):
            text(body[field])
        for field in ("branch_tag_hint", "mask_kind"):
            if body[field] is not None:
                text(body[field])
        objects = ("topology", "state_summary")
        arrays = ("member_lengths_vector", "page_table_geometry")
    elif gap["kind"] == "cost" and gap["reason"] in ("unmodeled", "outside_sample_ranges"):
        body = closed(gap["body"], {"work_key", "primitive_signature", "dynamic_axes_point",
                                   "bounded_member_operand_vectors"})
        text(body["work_key"])
        if not body["primitive_signature"]:
            raise ProtocolError("cost gap requires a primitive signature")
        objects = ("primitive_signature", "dynamic_axes_point")
        arrays = ("bounded_member_operand_vectors",)
    else:
        raise ProtocolError("unknown evidence gap kind or reason")
    if any(type(body[field]) is not dict for field in objects) or any(
        type(body[field]) is not list or len(body[field]) > 65_536 or any(type(row) is not dict for row in body[field])
        for field in arrays
    ):
        raise ProtocolError("invalid evidence gap body")


def _read_body(pending: _Pending, raw: object) -> Object:
    operation = pending.operation
    if operation == ManagementOp.HELLO:
        row = closed(raw, {"role", "nonce", "engine_sha256", "max_frame"})
        integer(row["max_frame"], minimum=MIN_FRAME_BYTES)
        for name in ("role", "nonce", "engine_sha256"):
            text(row[name])
        return row
    if operation == ManagementOp.SHUTDOWN:
        row = closed(raw, {"state"})
        if row["state"] != "closed":
            raise ProtocolError("invalid shutdown state")
        return row
    if operation == ManagementOp.CANCEL_JOB:
        row = closed(raw, {"job_id", "state"})
        if text(row["job_id"]) != pending.job:
            raise ProtocolError("cancellation acknowledges a different job")
        if row["state"] not in ("cancelling", "already_finished"):
            raise ProtocolError("invalid cancellation state")
        return row
    row = closed(raw, {"job_id", "status", "result"})
    if text(row["job_id"]) != pending.job:
        raise ProtocolError("response belongs to a different job")
    status = row["status"]
    if pending.kind not in ("simulate", "expand_action"):
        raise ProtocolError("unknown job kind")
    outputs = dict(pending.outputs)
    margins = {"poll_margins"} if pending.poll_margins and pending.kind == "simulate" else set()
    if status in ("cancelled", "stalled"):
        if pending.kind == "expand_action" and status == "stalled":
            raise ProtocolError("expansion cannot stall")
        result = closed(row["result"], {"diagnostic", "cleanup_confirmed", "partial_outputs"} | margins)
        reason = diagnostic(result["diagnostic"])
        expected = ErrorCode.CANCELLED if status == "cancelled" else ErrorCode.TIMELINE_STALLED
        if type(result["cleanup_confirmed"]) is not bool or reason.code != expected:
            raise ProtocolError("invalid cleanup receipt")
        if status == "stalled":
            if reason.pointer != "/limits/max_same_ns_events":
                raise ProtocolError("invalid timeline stall pointer")
            try:
                detail = decode_json(str(reason))
            except ValueError as error:
                raise ProtocolError("invalid timeline stall detail") from error
            stalled = closed(detail, {"t", "consumed_budget", "reason", "frontier"})
            integer(stalled["t"])
            integer(stalled["consumed_budget"], minimum=1)
            if (stalled["reason"] not in ("budget_exceeded", "no_progress_cycle")
                    or type(stalled["frontier"]) is not list):
                raise ProtocolError("invalid timeline stall witness")
        _receipts(result["partial_outputs"], {role: path for role, path in outputs.items()
                                              if role in ("trace", "execution_inputs")}, complete=False)
    elif status in ("done", "gap"):
        if pending.kind == "expand_action":
            if status != "done":
                raise ProtocolError("expansion must report a graph or a diagnostic")
            result = closed(row["result"], {"layout_id", "output" if outputs else "graph"})
            if not fullmatch(r"[0-9a-f]{64}", text(result["layout_id"])):
                raise ProtocolError("invalid action layout digest")
            if outputs:
                _receipt(result["output"], outputs["result"], complete=True, role=False)
            elif type(result["graph"]) is not dict:
                raise ProtocolError("expanded graph must be an object")
        else:
            is_gap = status == "gap"
            inline = is_gap and "gaps" not in outputs
            fields = {"now_ns", "summary", "outputs", "gap_count"} | margins
            result = closed(row["result"], fields | ({"gaps"} if inline else set()))
            integer(result["now_ns"])
            count = integer(result["gap_count"])
            if bool(count) != is_gap or type(result["summary"]) is not dict:
                raise ProtocolError("invalid simulation summary")
            outputs.pop("result" if is_gap else "gaps", None)
            _receipts(result["outputs"], outputs, complete=True)
            if inline:
                gaps = result["gaps"]
                if type(gaps) is not list or len(gaps) != count:
                    raise ProtocolError("invalid inline gap count")
                for item in gaps:
                    _gap(item)
    else:
        raise ProtocolError("invalid terminal job status")
    if margins:
        _poll_margins(result["poll_margins"])
    return row
