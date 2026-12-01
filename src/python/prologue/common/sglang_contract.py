"""Read the SGLang declaration that belongs to the imported Prologue package."""

from base64 import urlsafe_b64encode
from csv import reader
from dataclasses import dataclass
from functools import lru_cache
from hashlib import sha256
from importlib.metadata import distributions
from pathlib import Path
from types import MappingProxyType

from prologue.common.diagnostic import ContractError, ErrorCode
from prologue.common.io import DigestDomain, content_id, decode_json

NAME = "sglang_contract.json"
SHARE = Path("share/prologue") / NAME


def contract_path():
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


def _fields(row, fields):
    if not isinstance(row, dict) or row.keys() != set(fields.split()):
        raise ContractError(ErrorCode.INVALID_VALUE, f"expected fields {fields}")


def _identifier(value, pointer):
    _require(isinstance(value, str) and bool(value), "expected a nonempty identifier", pointer=pointer)
    return value


def _index(rows, fields, *key, pointer="/sglang_contract"):
    if not isinstance(rows, list):
        raise ContractError(ErrorCode.INVALID_VALUE, "expected an array of declarations")
    result = {}
    for row in rows:
        _fields(row, fields)
        parts = tuple(_identifier(row[field], f"{pointer}/{field}") for field in key)
        name = parts[0] if len(parts) == 1 else parts
        if name in result:
            raise ContractError(ErrorCode.CONFLICT, f"repeated declaration {name}")
        result[name] = row
    return result


def _require(condition, detail, code=ErrorCode.INVALID_VALUE, pointer="/sglang_contract"):
    if not condition:
        raise ContractError(code, detail, pointer)


@dataclass(frozen=True)
class SGLangContract:
    raw: bytes
    shared_digest: str
    collective_rules: MappingProxyType
    signal_ports: MappingProxyType
    actions: frozenset[str]

    @property
    def identity(self):
        return {"bytes": len(self.raw), "raw_sha256": sha256(self.raw).hexdigest(), "shared_digest": self.shared_digest}

    def signal_boundary(self, signal, *, scope, interval, side):
        name, gate = self.signal_ports[signal]
        expected = {"pd_ready": ("call", "begin"), "completed": ("service", "end"), "input": ("call", "begin")}
        _require((interval, side) == expected[gate], f"wrong native boundary for {signal}")
        return {"name": name, "direction": "input" if gate == "input" else "output", "use": "signal",
                "boundary": {"scope": scope, "interval": interval, "side": side}}

    def require_action(self, action):
        _require(isinstance(action, str) and action in self.actions, "unknown SGLang structural action",
                 ErrorCode.INVALID_REFERENCE, "/action")


def parse_contract(raw):
    doc = decode_json(raw)
    _fields(doc, "schema_version framework framework_protocol_version action_kinds control_ports "
                 "signals resource_calls "
                 "collective_payload_consistency ipc")
    _require(type(doc["schema_version"]) is int and type(doc["framework_protocol_version"]) is int
             and (doc["schema_version"], doc["framework_protocol_version"], doc["framework"]) == (2, 2, "sglang"),
             "unsupported SGLang declaration", ErrorCode.UNSUPPORTED_VERSION)

    actions = _index(doc["action_kinds"], "id role", "id", pointer="/action_kinds")
    for row in actions.values():
        _require(row["role"] in ("scheduler", "worker", "resource", "communication"), "unknown action role")
    ports = _index(doc["control_ports"], "id direction use payload", "id", "direction", pointer="/control_ports")
    for (_, direction), row in ports.items():
        payloads = {"control": "unit", "data": "tensor", "metadata": "metadata", "signal": "signal_ref",
                    "state": "state_ref"}
        use = row["use"]
        _require(direction in ("input", "output"), "invalid port direction", pointer="/control_ports/direction")
        _require(isinstance(use, str) and use in payloads, "invalid port use", pointer="/control_ports/use")
        _require(payloads[use] == row["payload"], "invalid port payload", pointer="/control_ports/payload")
    signals = {}
    for name, row in _index(doc["signals"], "id port_id gate", "id", pointer="/signals").items():
        gate = row["gate"]
        _require(gate in ("input", "completed", "pd_ready"), "unknown signal gate", pointer="/signals/gate")
        port_id = _identifier(row["port_id"], "/signals/port_id")
        port = ports.get((port_id, "input" if gate == "input" else "output"))
        _require(port and port["use"] == "signal", "signal requires a matching port", ErrorCode.INVALID_REFERENCE,
                 "/signals/port_id")
        signals[name] = row["port_id"], gate

    resources = set()
    _require(isinstance(doc["resource_calls"], list), "expected resource call rows")
    for row in doc["resource_calls"]:
        _fields(row, "op operation resource_kind")
        op, action, kind = row["op"], row["operation"], row["resource_kind"]
        _identifier(op, "/resource_calls/op")
        if action is not None:
            _identifier(action, "/resource_calls/operation")
        _require(kind in ("slots", "pages", "evictable_tokens", "protected_tokens", "prefix", "worker"),
                 "invalid resource kind", pointer="/resource_calls/resource_kind")
        _require((op, action, kind) not in resources, "repeated resource call", ErrorCode.CONFLICT)
        resources.add((op, action, kind))

    collectives = {}
    for operation, row in _index(doc["collective_payload_consistency"], "operation rule ports", "operation",
                                 pointer="/collective_payload_consistency").items():
        rule = row["rule"]
        _require(rule in ("uniform", "split", "expert", "p2p") and (operation == "transfer") == (rule == "p2p"),
                 "invalid payload rule", pointer="/collective_payload_consistency/rule")
        declared = _index(row["ports"], "id direction", "id", "direction",
                          pointer="/collective_payload_consistency/ports")
        _require(all(key in ports and ports[key]["use"] in ("data", "metadata") for key in declared),
                 "unknown collective operand", ErrorCode.INVALID_REFERENCE, "/collective_payload_consistency/ports")
        _require({direction for _, direction in declared} == {"input", "output"}, "missing operand direction",
                 ErrorCode.INVALID_REFERENCE, "/collective_payload_consistency/ports")
        collectives[operation] = rule
    expected = {
        "uniform": ("all_gather", "all_gather_into_tensor", "all_reduce", "broadcast", "quant_all_reduce", "reduce",
                    "reduce_scatter", "reduce_scatter_tensor"),
        "split": ("all_to_all", "all_to_all_single", "all_to_all_v"),
        "expert": ("combine", "dispatch"),
        "p2p": ("transfer",),
    }
    _require(collectives == {name: rule for rule, names in expected.items() for name in names},
             "collective operations differ from the supported set", pointer="/collective_payload_consistency")
    ipc = doc["ipc"]
    _fields(ipc, "management_opcodes worker_opcodes")
    management = ipc["management_opcodes"]
    _require(isinstance(management, list) and len(management) == 4 and all(isinstance(item, str) for item in management)
             and set(management) == {"hello", "run_job", "cancel_job", "shutdown"},
             "management opcodes differ from the engine")
    for (role, op), row in _index(ipc["worker_opcodes"], "op role body_tag", "role", "op",
                                 pointer="/ipc/worker_opcodes").items():
        _require(role in ("engine_to_broker", "broker_to_engine", "rank_call") and row["body_tag"] == f"{role}.{op}",
                 "invalid worker opcode")
    return SGLangContract(raw, content_id(DigestDomain.SHARED, doc), MappingProxyType(collectives),
                          MappingProxyType(signals), frozenset(actions))


@lru_cache(maxsize=1)
def sglang_contract():
    return parse_contract(contract_path().read_bytes())
