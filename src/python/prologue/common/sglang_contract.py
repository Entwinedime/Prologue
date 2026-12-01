"""Read the SGLang declaration that belongs to the imported Prologue package."""

import json
from base64 import urlsafe_b64encode
from collections.abc import Iterator, Mapping
from csv import reader
from dataclasses import dataclass
from enum import StrEnum
from functools import lru_cache
from hashlib import sha256
from importlib.metadata import distributions
from pathlib import Path
from types import MappingProxyType
from typing import Any, Literal

from prologue.common.diagnostic import ContractError, ErrorCode
from prologue.common.io import MAX_JSON_BYTES, MAX_JSON_DEPTH, MAX_JSON_NODES, DigestDomain, content_id, decode_json
from prologue.common.schema import NonEmptyStr, check_record, child_pointer, parse_as

NAME = "sglang_contract.json"
SHARE = Path("share/prologue") / NAME


def contract_path() -> Path:
    package = Path(__file__).resolve().parents[1]
    package_root = package.parent
    if (package_root.name, package_root.parent.name) == ("python", "src"):
        return package_root.parent / "shared" / NAME
    if package_root == Path("/opt/prologue/control"):
        return package_root / SHARE

    installed = set()
    for dist in distributions(path=[str(package_root)]):
        if dist.metadata["Name"] != "prologue-collection":
            continue
        files = dist.files or ()
        if not any(item.as_posix() == "prologue/__init__.py"
                   and dist.locate_file(item).resolve() == package / "__init__.py" for item in files):
            continue
        for record, digest, size in reader((dist.read_text("RECORD") or "").splitlines()):
            if Path(record).parts[-len(SHARE.parts):] != SHARE.parts or not digest.startswith("sha256="):
                continue
            for path in (package_root / SHARE, dist.locate_file(record).resolve()):
                if path.is_file():
                    raw = path.read_bytes()
                    actual = urlsafe_b64encode(sha256(raw).digest()).decode("ascii").rstrip("=")
                    if str(len(raw)) == size and digest == f"sha256={actual}":
                        installed.add(path)
                        break
    if len(installed) != 1:
        raise ContractError(ErrorCode.INVALID_REFERENCE, "cannot locate the imported distribution's SGLang declaration")
    return installed.pop()


class _Pairs(tuple):
    pass


@dataclass(frozen=True, slots=True)
class _Number:
    token: str


def _invalid_constant(token: str) -> None:
    raise ContractError(ErrorCode.INVALID_JSON, f"invalid JSON constant {token}")


def _lexical_error(encoded: bytes) -> None:
    if len(encoded) > MAX_JSON_BYTES:
        raise ContractError(ErrorCode.LIMIT, "JSON exceeds byte budget")
    try:
        root = json.loads(encoded.decode("utf-8", "strict"), object_pairs_hook=_Pairs,
                          parse_int=_Number, parse_float=_Number, parse_constant=_invalid_constant)
    except (UnicodeError, json.JSONDecodeError) as error:
        raise ContractError(ErrorCode.INVALID_JSON, str(error)) from error
    except RecursionError as error:
        raise ContractError(ErrorCode.LIMIT, "JSON exceeds depth budget") from error

    pending = [root]
    while pending:
        value = pending.pop()
        if isinstance(value, _Pairs):
            for key, item in value:
                pending.extend((key, item))
        elif type(value) is list:
            pending.extend(value)
        elif type(value) is str:
            try:
                value.encode("utf-8", "strict")
            except UnicodeError as error:
                raise ContractError(ErrorCode.INVALID_JSON, str(error)) from error

    remaining = MAX_JSON_NODES

    def verify(value: object, depth: int, pointer: str) -> None:
        nonlocal remaining
        if depth > MAX_JSON_DEPTH or remaining == 0:
            raise ContractError(ErrorCode.LIMIT, "JSON exceeds depth or node budget", pointer)
        remaining -= 1
        if isinstance(value, _Pairs):
            seen = set()
            for key, item in value:
                at = child_pointer(pointer, key)
                if depth >= MAX_JSON_DEPTH or remaining == 0:
                    raise ContractError(ErrorCode.LIMIT, "JSON exceeds depth or node budget", at)
                remaining -= 1
                if "\0" in key or key in seen:
                    raise ContractError(ErrorCode.INVALID_VALUE, "duplicate or NUL JSON key", at)
                seen.add(key)
                verify(item, depth + 1, at)
        elif type(value) is list:
            if len(value) > remaining:
                raise ContractError(ErrorCode.LIMIT, "JSON exceeds node budget", pointer)
            for index, item in enumerate(value):
                verify(item, depth + 1, child_pointer(pointer, index))
        elif isinstance(value, _Number):
            try:
                decode_json(value.token)
            except ValueError as error:
                raise ContractError(ErrorCode.OVERFLOW, str(error), pointer) from error
        elif type(value) is str and "\0" in value:
            raise ContractError(ErrorCode.INVALID_VALUE, "NUL in JSON string", pointer)

    verify(root, 0, "")


def _decode(raw: str | bytes | bytearray) -> tuple[bytes, Any]:
    try:
        encoded = raw.encode("utf-8", "strict") if isinstance(raw, str) else bytes(raw)
    except UnicodeError as error:
        raise ContractError(ErrorCode.INVALID_JSON, str(error)) from error
    try:
        return encoded, decode_json(encoded)
    except ValueError as error:
        _lexical_error(encoded)
        raise ContractError(ErrorCode.INVALID_JSON, str(error)) from error


class ActionRole(StrEnum):
    SCHEDULER = "scheduler"
    WORKER = "worker"
    RESOURCE = "resource"
    COMMUNICATION = "communication"


class Direction(StrEnum):
    INPUT = "input"
    OUTPUT = "output"


class PortUse(StrEnum):
    CONTROL = "control"
    DATA = "data"
    METADATA = "metadata"
    SIGNAL = "signal"
    STATE = "state"


class SignalGate(StrEnum):
    INPUT = "input"
    COMPLETED = "completed"
    PD_READY = "pd_ready"


class CollectiveRule(StrEnum):
    UNIFORM = "uniform"
    SPLIT = "split"
    EXPERT = "expert"
    P2P = "p2p"


class OpcodeRole(StrEnum):
    ENGINE_TO_BROKER = "engine_to_broker"
    BROKER_TO_ENGINE = "broker_to_engine"
    RANK_CALL = "rank_call"


@dataclass(frozen=True, slots=True, kw_only=True)
class _Action:
    id: NonEmptyStr
    role: ActionRole


@dataclass(frozen=True, slots=True, kw_only=True)
class _Port:
    direction: Direction
    use: PortUse
    payload: str
    id: NonEmptyStr


@dataclass(frozen=True, slots=True, kw_only=True)
class _Signal:
    id: NonEmptyStr
    gate: SignalGate
    port_id: NonEmptyStr


class ResourceKind(StrEnum):
    SLOTS = "slots"
    PAGES = "pages"
    EVICTABLE_TOKENS = "evictable_tokens"
    PROTECTED_TOKENS = "protected_tokens"
    PREFIX = "prefix"
    WORKER = "worker"


@dataclass(frozen=True, slots=True, kw_only=True)
class _ResourceCall:
    resource_kind: ResourceKind
    operation: NonEmptyStr | None
    op: NonEmptyStr


@dataclass(frozen=True, slots=True, kw_only=True)
class _Operand:
    id: NonEmptyStr
    direction: NonEmptyStr


@dataclass(frozen=True, slots=True, kw_only=True)
class _Collective:
    operation: NonEmptyStr
    rule: CollectiveRule
    ports: tuple[_Operand, ...]


@dataclass(frozen=True, slots=True, kw_only=True)
class _Opcode:
    role: OpcodeRole
    op: NonEmptyStr
    body_tag: str


def _rows(model: type, raw: object, pointer: str) -> Iterator[tuple[str, Mapping[str, Any]]]:
    if type(raw) is not list:
        raise ContractError(ErrorCode.INVALID_VALUE, "expected an array of declarations", pointer)
    for index, row in enumerate(raw):
        at = child_pointer(pointer, index)
        yield at, check_record(model, row, at)


def _require(condition: bool, detail: str, code: ErrorCode = ErrorCode.INVALID_VALUE,
             pointer: str = "/sglang_contract") -> None:
    if not condition:
        raise ContractError(code, detail, pointer)


def _unique(present: bool, pointer: str) -> None:
    _require(not present, "repeated declaration", ErrorCode.CONFLICT, pointer)


@dataclass(frozen=True, slots=True)
class SGLangContract:
    raw: bytes
    raw_sha256: str
    shared_digest: str
    identity: Mapping[str, str | int]
    collective_rules: Mapping[str, CollectiveRule]
    signal_ports: Mapping[str, tuple[str, SignalGate]]
    actions: frozenset[str]

    def signal_boundary(self, signal: str, *, scope: int, interval: str, side: str) -> dict[str, Any]:
        name, gate = self.signal_ports[signal]
        expected = {SignalGate.PD_READY: ("call", "begin"), SignalGate.COMPLETED: ("service", "end"),
                    SignalGate.INPUT: ("call", "begin")}
        _require((interval, side) == expected[gate], f"wrong native boundary for {signal}")
        return {"name": name, "direction": "input" if gate is SignalGate.INPUT else "output", "use": "signal",
                "boundary": {"scope": scope, "interval": interval, "side": side}}

    def require_action(self, action: str) -> None:
        _require(isinstance(action, str) and action in self.actions, "unknown SGLang structural action",
                 ErrorCode.INVALID_REFERENCE, "/action")


def _operands(raw: object, pointer: str, ports: Mapping[tuple[str, str], _Port]) -> tuple[_Operand, ...]:
    declared = set()
    operands = []
    for at, row in _rows(_Operand, raw, pointer):
        operand = parse_as(_Operand, row, at)
        key = (operand.id, operand.direction)
        port = ports.get(key)
        _require(port is not None and port.use in (PortUse.DATA, PortUse.METADATA), "unknown collective operand",
                 ErrorCode.INVALID_REFERENCE, at)
        _unique(key in declared, at)
        declared.add(key)
        operands.append(operand)
    _require({direction for _, direction in declared} == {"input", "output"}, "missing operand direction",
             ErrorCode.INVALID_REFERENCE, pointer)
    return tuple(operands)


def parse_contract(raw: str | bytes | bytearray) -> SGLangContract:
    raw, doc = _decode(raw)
    contract = check_record(("framework", "schema_version", "framework_protocol_version", "action_kinds",
                             "control_ports", "signals", "resource_calls", "collective_payload_consistency", "ipc"),
                            doc)
    parse_as(Literal["sglang"], contract["framework"], "/sglang_contract")
    _require(all(type(contract[name]) is int and contract[name] == 2
                 for name in ("schema_version", "framework_protocol_version")),
             "unsupported SGLang declaration", ErrorCode.UNSUPPORTED_VERSION)

    actions = {}
    for at, row in _rows(_Action, contract["action_kinds"], "/action_kinds"):
        name = parse_as(NonEmptyStr, row["id"], "/action_kinds/id")
        _unique(name in actions, at)
        actions[name] = _Action(id=name, role=parse_as(ActionRole, row["role"], at + "/role"))

    ports: dict[tuple[str, str], _Port] = {}
    payloads = {PortUse.CONTROL: "unit", PortUse.DATA: "tensor", PortUse.METADATA: "metadata",
                PortUse.SIGNAL: "signal_ref", PortUse.STATE: "state_ref"}
    for at, row in _rows(_Port, contract["control_ports"], "/control_ports"):
        direction = parse_as(Direction, row["direction"], "/control_ports/direction")
        use = parse_as(PortUse, row["use"], "/control_ports/use")
        _require(payloads[use] == row["payload"], "invalid port payload", pointer="/control_ports/payload")
        name = parse_as(NonEmptyStr, row["id"], "/control_ports/id")
        key = (name, direction)
        _unique(key in ports, at)
        ports[key] = _Port(direction=direction, use=use, payload=payloads[use], id=name)

    signals = {}
    for at, row in _rows(_Signal, contract["signals"], "/signals"):
        name = parse_as(NonEmptyStr, row["id"], at + "/id")
        _unique(name in signals, at)
        gate = parse_as(SignalGate, row["gate"], "/signals/gate")
        port_id = parse_as(NonEmptyStr, row["port_id"], "/signals/port_id")
        port = ports.get((port_id, Direction.INPUT if gate is SignalGate.INPUT else Direction.OUTPUT))
        _require(port is not None and port.use is PortUse.SIGNAL, "signal requires a matching port",
                 ErrorCode.INVALID_REFERENCE, "/signals/port_id")
        signals[name] = _Signal(id=name, gate=gate, port_id=port_id)

    resources = set()
    for at, row in _rows(_ResourceCall, contract["resource_calls"], "/resource_calls"):
        call = _ResourceCall(
            resource_kind=parse_as(ResourceKind, row["resource_kind"], "/resource_calls/resource_kind"),
            operation=parse_as(NonEmptyStr | None, row["operation"], "/resource_calls/operation"),
            op=parse_as(NonEmptyStr, row["op"], "/resource_calls/op"),
        )
        _unique(call in resources, at)
        resources.add(call)

    collectives = {}
    for at, row in _rows(_Collective, contract["collective_payload_consistency"], "/collective_payload_consistency"):
        operation = parse_as(NonEmptyStr, row["operation"], at + "/operation")
        rule = parse_as(CollectiveRule, row["rule"], at + "/rule")
        _require((operation == "transfer") == (rule is CollectiveRule.P2P),
                 "invalid payload rule", pointer=at + "/rule")
        _unique(operation in collectives, at)
        operands = _operands(row["ports"], at + "/ports", ports)
        collectives[operation] = _Collective(operation=operation, rule=rule, ports=operands)
    rules = {name: row.rule for name, row in collectives.items()}
    expected = {
        "uniform": ("all_gather", "all_gather_into_tensor", "all_reduce", "broadcast", "quant_all_reduce", "reduce",
                    "reduce_scatter", "reduce_scatter_tensor"),
        "split": ("all_to_all", "all_to_all_single", "all_to_all_v"),
        "expert": ("combine", "dispatch"),
        "p2p": ("transfer",),
    }
    _require(rules == {name: rule for rule, names in expected.items() for name in names},
             "collective operations differ from the supported set", pointer="/collective_payload_consistency")

    ipc = check_record(("management_opcodes", "worker_opcodes"), contract["ipc"], "/ipc")
    management = parse_as(tuple[str, ...], ipc["management_opcodes"], "/ipc/management_opcodes")
    _require(len(management) == 4 and set(management) == {"hello", "run_job", "cancel_job", "shutdown"},
             "management opcodes differ from the engine", pointer="/ipc/management_opcodes")
    workers = set()
    for at, row in _rows(_Opcode, ipc["worker_opcodes"], "/ipc/worker_opcodes"):
        opcode = parse_as(_Opcode, row, at)
        _require(opcode.body_tag == f"{opcode.role}.{opcode.op}", "invalid worker opcode", pointer=at + "/body_tag")
        key = (opcode.role, opcode.op)
        _unique(key in workers, at)
        workers.add(key)

    raw_sha256 = sha256(raw).hexdigest()
    digest = content_id(DigestDomain.SHARED, doc)
    identity = MappingProxyType({"bytes": len(raw), "raw_sha256": raw_sha256, "shared_digest": digest})
    signal_ports = MappingProxyType({name: (row.port_id, row.gate) for name, row in signals.items()})
    return SGLangContract(raw, raw_sha256, digest, identity, MappingProxyType(rules), signal_ports, frozenset(actions))


@lru_cache(maxsize=1)
def sglang_contract() -> SGLangContract:
    return parse_contract(contract_path().read_bytes())
