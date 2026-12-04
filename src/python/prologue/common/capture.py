"""Record semantic calls and identify their worker observation windows."""

import threading
from collections.abc import Sequence
from contextvars import ContextVar, Token
from dataclasses import dataclass
from enum import StrEnum
from pathlib import Path
from types import TracebackType
from typing import Any, Self, TypeAlias

JsonObject: TypeAlias = dict[str, Any]
ShapeRule: TypeAlias = int | str | list["ShapeRule"]


class PortDirection(StrEnum):
    INPUT = "input"
    OUTPUT = "output"


class PortUse(StrEnum):
    HOST = "host"
    DEVICE = "device"
    METADATA = "metadata"
    STATE = "state"
    SIGNAL = "signal"


@dataclass(frozen=True, slots=True)
class Parameter:
    scope: int
    name: str
    member: int | None = None


BoundAxis: TypeAlias = int | Parameter | tuple["BoundAxis | str", ...]


class ScopeParameters:
    def __init__(self, scopes: Sequence[JsonObject]) -> None:
        self.scopes = scopes

    def resolve(self, expression: ShapeRule, scope: int, member: int | None = None) -> BoundAxis:
        match expression:
            case int():
                return expression
            case str() if member is not None:
                return Parameter(scope, expression, member)
            case str():
                record = self.scopes[scope]
                if expression in record["constants"]:
                    return record["constants"][expression]
                if expression in record["arguments"]:
                    return self.resolve(
                        record["arguments"][expression], record["parent"], record.get("row_call", {}).get("member")
                    )
                return Parameter(scope, expression)
            case [operator, *values]:
                return operator, *(self.resolve(value, scope, member) for value in values)

    def bind(self, rule: Sequence[ShapeRule], scope: int) -> tuple[BoundAxis, ...]:
        return tuple(self.resolve(axis, scope) for axis in rule)

    def local(self, rule: Sequence[BoundAxis], scope: int) -> list[ShapeRule]:
        names: dict[BoundAxis, str] = {}
        for name in self.scopes[scope]["parameters"]:
            expression = self.resolve(name, scope)
            match expression:
                case Parameter() | tuple():
                    names.setdefault(expression, name)
        return [self.render(axis, names) for axis in rule]

    def render(self, expression: BoundAxis, names: dict[BoundAxis, str]) -> ShapeRule:
        match expression:
            case int():
                return expression
            case _ if expression in names:
                return names[expression]
            case Parameter():
                # A symbol outside the current scope fails at lookup.
                return names[expression]
            case (operator, *values):
                return [operator, *(self.render(value, names) for value in values)]


class CapturedCall:
    """Keep native call declarations and per-invocation evidence together until the recorder emits their shared
    identity.
    """

    def __init__(
        self, capture: "SemanticCapture", record: dict[str, Any], device: bool, stream: Any, *,
        device_only: bool = False,
    ) -> None:
        self.capture = capture
        self.record = record
        self.identity = record["id"]
        self.device = device
        self.stream = stream
        self.device_only = device_only

    def __enter__(self) -> Self:
        if self.device_only:
            self.record["device_entry"] = self.capture.runtime.point(self.identity, "entry", self.stream)
            return self

        self.parent: Token[int] = self.capture.current.set(self.identity)
        try:
            if self.device:
                self.record["device_entry"] = self.capture.runtime.point(self.identity, "entry", self.stream)
            if "service" in self.record:
                self.record["host_interval"] = {}
                self.native = self.capture.runtime.service_scope(self.record["host_interval"])
            else:
                self.native = self.capture.runtime.scope(f"prologue.scope/{self.identity}")

            self.native.__enter__()
        except BaseException:
            self.capture.current.reset(self.parent)
            raise

        return self

    def __exit__(
        self, kind: type[BaseException] | None, error: BaseException | None, traceback: TracebackType | None,
    ) -> None:
        if self.device_only:
            if error is None:
                self.record["device_return"] = self.capture.runtime.point(self.identity, "return", self.stream)
            self.record["complete"] = error is None
            return

        try:
            self.native.__exit__(kind, error, traceback)
            if error is None and self.device:
                self.record["device_return"] = self.capture.runtime.point(self.identity, "return", self.stream)
            self.record["complete"] = error is None
        finally:
            self.capture.current.reset(self.parent)

    def port(
        self, name: str, direction: str, tensor: dict[str, Any] | None, *, use: str, at_return: bool = False,
    ) -> None:
        port = {"name": name, "direction": PortDirection(direction), "tensor": tensor, "use": PortUse(use)}
        if at_return:
            port["at_return"] = True
        self.record["ports"].append(port)

    def output(self, name: str, tensor: dict[str, Any], *, use: str, preceding: list[int]) -> None:
        writer = tensor["writer"]
        if writer in preceding and not any(
            port["direction"] == "input" and port["use"] in {"host", "device"} and port["tensor"] is not None
            and (port["tensor"]["storage"], port["tensor"]["version"]) == (tensor["storage"], tensor["version"])
            for port in self.record["ports"]
        ):
            # Deferred values need their actual producer; an explicit continuation input already supplies it.
            if tensor["allocation"] != writer:
                raise ValueError("a deferred mutation needs an explicit input/output boundary at its writer")
            self.capture.scopes[writer]["ports"].append({
                "name": name, "direction": "output", "tensor": tensor, "use": PortUse(use),
            })
            self.port(name, "input", tensor, use=use)

        self.port(name, "output", tensor, use=use)

    def signal(self, name: str, direction: str, point: int) -> None:
        self.record["ports"].append({
            "name": name, "direction": PortDirection(direction), "use": PortUse.SIGNAL, "point": point,
        })

    def work_signal(self, name: str, direction: str, producer: int) -> None:
        # The runtime resolves the Work's actual end event from its native wait, not from Python return time.
        self.record["ports"].append({
            "name": name, "direction": PortDirection(direction), "use": PortUse.SIGNAL, "producer": producer,
        })


class SemanticCapture:
    def __init__(self, runtime: Any) -> None:
        self.runtime = runtime
        self.current: ContextVar[int] = ContextVar("semantic_call", default=0)
        self.lock = threading.Lock()
        self.closed = False
        self.scopes: list[dict[str, Any]] = [{
            "id": 0, "parent": None, "role": "window", "site": "", "implementation": "",
            "parameters": {}, "constants": {}, "arguments": {}, "work": {}, "bindings": {},
            "ports": [], "complete": True,
        }]

    def call(
        self, role: str, site: str, implementation: str, *,
        parameters: dict[str, int] | None = None,
        constants: dict[str, int] | None = None,
        arguments: dict[str, Any] | None = None,
        work: dict[str, Any] | None = None,
        bindings: dict[str, Any] | None = None,
        device: bool = False,
        stream: Any = None,
        parent: int | None = None,
        service: dict[str, Any] | None = None,
        device_only: bool = False,
    ) -> CapturedCall:
        if device_only:
            device = True
        parent = self.current.get() if parent is None else parent
        enclosing = self.scopes[parent]

        # Inheritance is by declared parameter name; no observed dimension is matched by its numeric value.
        inherited = parameters is None
        fixed = (enclosing["constants"] if inherited else {}) if constants is None else constants
        supplied = (enclosing["parameters"] if inherited else parameters) | fixed
        if arguments is None:
            arguments = {name: name for name in supplied if name not in fixed} if inherited else {}

        with self.lock:
            record = {
                "id": len(self.scopes), "parent": parent, "role": role, "site": site,
                "implementation": implementation, "parameters": supplied, "constants": dict(fixed),
                "arguments": dict(arguments), "work": dict(enclosing["work"] if work is None else work),
                "bindings": {} if bindings is None else dict(bindings), "ports": [], "complete": False,
                "thread": threading.get_native_id(),
            }

            if device_only:
                record["device_only"] = True
            if service is not None:
                record["service"] = service
            self.scopes.append(record)

        return CapturedCall(self, record, device, stream, device_only=device_only)

    def reset(self) -> None:
        with self.lock:
            self.closed = False
            self.scopes[:] = [{
                "id": 0, "parent": None, "role": "window", "site": "", "implementation": "",
                "parameters": {}, "constants": {}, "arguments": {}, "work": {}, "bindings": {},
                "ports": [], "complete": True,
            }]

    def document(self, environment: dict[str, Any]) -> dict[str, Any]:
        with self.lock:
            self.closed = True
            return {"environment": environment, "scopes": self.scopes, "points": self.runtime.points}


@dataclass(frozen=True, slots=True)
class ProfileWindow:
    observed: tuple[int, ...]
    replay: bool = False

    def protocol_directory(self, capture: Path) -> Path:
        root = capture / "protocol"
        return root / f"worker-{self.observed[0]}" if self.replay else root


class CapturedWorkers:
    def __init__(self, instances: Sequence[JsonObject]) -> None:
        self.owners: dict[int, str] = {}
        self.observed: list[int] = []
        self.windows: dict[str, list[ProfileWindow]] = {}
        self.joint_execution = True

        for instance in instances:
            owner = instance["id"]
            observed = instance["observed_roles"]
            self.owners.update(dict.fromkeys(instance["native_participants"], owner))
            self.observed.extend(observed)

            replays = instance.get("profile_windows")
            if replays is not None:
                self.windows[owner] = [ProfileWindow(tuple(row), replay=True) for row in replays]
            else:
                self.windows[owner] = [ProfileWindow(tuple(observed))] if observed else []

            self.joint_execution &= instance.get("placement", "full") == "full" and replays is None
