"""Read a fixed, portable pair of template and service-cost publications."""

from collections import Counter
from collections.abc import Iterator, Mapping, Sequence
from copy import deepcopy
from dataclasses import dataclass, fields, is_dataclass
from functools import cached_property
from hashlib import sha256
from pathlib import Path
from tempfile import TemporaryDirectory
from types import MappingProxyType
from typing import Annotated, Any, Literal
from uuid import uuid4

from prologue.common.cost import cost_identity
from prologue.common.diagnostic import ContractError, ErrorCode
from prologue.common.io import (
    MAX_JSON_BYTES,
    DigestDomain,
    content_id,
    decode_json,
    fsync_directory,
    fsync_tree,
    read_json,
    write_json,
)
from prologue.common.schema import (
    JsonValue,
    NonEmptyStr,
    NonNegInt,
    OpaqueJson,
    PosInt,
    Sha256Hex,
    child_pointer,
    index_rows,
    parse_as,
    to_wire,
)
from prologue.common.sglang_contract import sglang_contract


def asset_path(directory: Path, name: str | Path) -> Path:
    path = Path(name)
    resolved = (directory / path).resolve()
    if path.is_absolute() or not resolved.is_relative_to(directory):
        raise ValueError(f"asset reference escapes its library: {name}")
    return resolved


_Object = Mapping[str, JsonValue]
_IntMap = Mapping[str, int]
_MemberExtent = Annotated[tuple[NonNegInt, ...], lambda pair: len(pair) == 2]


@dataclass(frozen=True, slots=True, kw_only=True)
class _ImplementationDomain:
    framework_revision: NonEmptyStr


@dataclass(frozen=True, slots=True, kw_only=True)
class _WorkerRole:
    representative: NonNegInt
    parallel: _Object


@dataclass(frozen=True, slots=True, kw_only=True)
class _DomainFields:
    implementation: _Object
    worker_roles: Mapping[str, _Object]


@dataclass(frozen=True, slots=True, kw_only=True)
class _TemplateResource:
    kind: Literal["thread", "stream", "service"]
    role: NonEmptyStr
    serial: bool
    rank: NonNegInt
    identity: NonEmptyStr
    binding: NonEmptyStr | None = None

    def document(self) -> dict:
        value = to_wire(self)
        if self.binding is None:
            del value["binding"]
        return value


@dataclass(frozen=True, slots=True, kw_only=True)
class _TemplateHeader:
    domain: _Object
    local_domain: _Object
    resources: tuple[_TemplateResource, ...]

    @property
    def rank(self) -> int:
        if not self.resources:
            raise ContractError(ErrorCode.INVALID_VALUE, "worker requires a resource", "/header/resources")
        return self.resources[0].rank

    def document(self) -> dict:
        return {"domain": to_wire(self.domain), "local_domain": to_wire(self.local_domain),
                "resources": [resource.document() for resource in self.resources]}


@dataclass(frozen=True, slots=True, kw_only=True)
class _Endpoint:
    event: NonNegInt
    child: NonNegInt | None
    imported: bool


@dataclass(frozen=True, slots=True, kw_only=True)
class _Interval:
    start: _Endpoint
    finish: _Endpoint


@dataclass(frozen=True, slots=True, kw_only=True)
class _Work(_Interval):
    resource: NonNegInt
    kind: str
    copy: OpaqueJson | None = None
    repeat_count: PosInt | None = None
    repeat: OpaqueJson | None = None


@dataclass(frozen=True, slots=True, kw_only=True)
class _SlotAccess(_Interval):
    field: str
    access: str
    members: str
    publication: str | None = None


@dataclass(frozen=True, slots=True, kw_only=True)
class _KvAccess(_Interval):
    access: str
    rule: OpaqueJson


@dataclass(frozen=True, slots=True, kw_only=True)
class _Edge:
    source: _Endpoint
    target: _Endpoint
    kind: str


@dataclass(frozen=True, slots=True, kw_only=True)
class _MemberEdge(_Edge):
    adjacent: bool


@dataclass(frozen=True, slots=True, kw_only=True)
class _Wait:
    resource: NonNegInt
    begin: _Endpoint


@dataclass(frozen=True, slots=True, kw_only=True)
class _Port:
    name: str
    direction: str
    use: str
    relation: str
    tensor: OpaqueJson
    event: _Endpoint
    rendezvous: _Endpoint | None = None
    wait: _Wait | None = None


@dataclass(frozen=True, slots=True, kw_only=True)
class _ChildInterface:
    role: str
    implementation: str
    parameters: tuple[str, ...]
    fixed: tuple[str, ...]
    imports: tuple[NonNegInt, ...]
    exports: tuple[NonNegInt, ...]
    boundaries: tuple[NonNegInt, ...]
    resources: tuple[_Object, ...]
    ports: tuple[_Object, ...]
    causality: tuple[tuple[NonNegInt, NonNegInt], ...]


@dataclass(frozen=True, slots=True, kw_only=True)
class _Child:
    contract: _ChildInterface
    arguments: _Object
    imports: tuple[_Endpoint, ...]
    row_call: OpaqueJson | None = None


@dataclass(frozen=True, slots=True, kw_only=True)
class _MemberBranch:
    child_slot: NonNegInt | None
    guard: OpaqueJson
    results: _Object


@dataclass(frozen=True, slots=True, kw_only=True)
class _MemberMap:
    input: NonEmptyStr
    member_slot: NonEmptyStr
    index_slot: NonEmptyStr
    body: tuple[_MemberBranch, ...]
    results: _Object
    reductions: _Object


@dataclass(frozen=True, slots=True, kw_only=True)
class _Graph:
    role: str
    implementation: str
    fixed: tuple[str, ...]
    events: tuple[NonNegInt, ...]
    imports: tuple[NonNegInt, ...]
    exports: tuple[_Endpoint, ...]
    resources: tuple[_Object, ...]
    work: tuple[_Work, ...]
    edges: tuple[_Edge, ...]
    ports: tuple[_Port, ...]
    slot_accesses: tuple[_SlotAccess, ...]
    kv_accesses: tuple[_KvAccess, ...]
    map_members: _MemberMap | None = None
    empty_members_no_effects: bool = False
    member_edges: tuple[_MemberEdge, ...] = ()


@dataclass(frozen=True, slots=True, kw_only=True)
class _ProjectedDefinition(_Graph):
    parameters: tuple[str, ...]
    children: tuple[_Child, ...]


@dataclass(frozen=True, slots=True, kw_only=True)
class _Guard:
    branches: tuple[JsonValue, ...]
    extents: JsonValue


@dataclass(frozen=True, slots=True, kw_only=True)
class _Placement:
    guard: _Guard
    site: str
    bindings: _Object
    constants: _IntMap
    resources: tuple[NonNegInt, ...]
    tensors: tuple[OpaqueJson, ...]
    state: _Object
    state_input: str | None = None
    state_slots: tuple[_Object, ...] = ()
    allocations: tuple[str, ...] = ()
    pool_generations: _IntMap | None = None
    rebinding: _Object | None = None


@dataclass(frozen=True, slots=True, kw_only=True)
class _ProjectedFrame(_Placement):
    definition: NonNegInt
    children: tuple["_ProjectedFrame", ...]
    communication: _Object | None = None


@dataclass(frozen=True, slots=True, kw_only=True)
class _ObservedMembers:
    member_extents: tuple[_MemberExtent, ...] = ()
    member_inputs: Mapping[str, tuple[_IntMap, ...]] | None = None


@dataclass(frozen=True, slots=True, kw_only=True)
class _ProjectedEntry:
    action: NonEmptyStr
    condition: _Object
    frame: _ProjectedFrame
    observations: tuple[_Object, ...]


@dataclass(frozen=True, slots=True, kw_only=True)
class _Implementation:
    contract: OpaqueJson
    definition: NonNegInt
    guard: _Guard


@dataclass(frozen=True, slots=True, kw_only=True)
class _ProjectedLibrary(_TemplateHeader):
    definitions: tuple[_ProjectedDefinition, ...]
    entries: tuple[_ProjectedEntry, ...]
    implementations: tuple[_Implementation, ...]


@dataclass(frozen=True, slots=True, kw_only=True)
class _ChildSlot:
    name: NonEmptyStr
    interface_id: Sha256Hex
    arguments: _Object
    imports: tuple[_Endpoint, ...]
    contract: _ChildInterface
    member: OpaqueJson | None = None


@dataclass(frozen=True, slots=True, kw_only=True)
class _AddressedDefinition:
    schema_version: Literal[2]
    interface_id: Sha256Hex
    parameters: tuple[str, ...]
    graph: _Graph
    child_slots: tuple[_ChildSlot, ...]


@dataclass(frozen=True, slots=True, kw_only=True)
class _AddressedInterface:
    schema_version: Literal[2]
    parameters: tuple[str, ...]
    ports: tuple[_Object, ...]
    resource_slots: tuple[_Object, ...]
    state_slots: tuple[_Object, ...]
    comm_groups: tuple[_Object, ...]
    boundary_effects: tuple[_Object, ...]
    boundary_aliases: tuple[_Object, ...]
    causality: tuple[_Object, ...]


@dataclass(frozen=True, slots=True, kw_only=True)
class _ChildBinding:
    name: NonEmptyStr
    frame_id: Sha256Hex
    rebinding: _Object | None = None


@dataclass(frozen=True, slots=True, kw_only=True)
class _AddressedFrame:
    schema_version: Literal[2]
    definition_id: Sha256Hex
    interface_id: Sha256Hex
    resource_slots: tuple[NonNegInt, ...]
    pool_slots: _Placement
    group_slots: _Object
    child_bindings: tuple[_ChildBinding, ...]


@dataclass(frozen=True, slots=True, kw_only=True)
class _AddressedEntry:
    kind: Literal["template_entry"]
    abi_id: NonEmptyStr
    action_kind: NonEmptyStr
    branch_tag: _Object
    interface_id: Sha256Hex
    guard: _Guard
    frame_id: Sha256Hex


@dataclass(frozen=True, slots=True, kw_only=True)
class _ObjectTables:
    definitions: Mapping[Sha256Hex, _AddressedDefinition]
    interfaces: Mapping[Sha256Hex, _AddressedInterface]
    frames: Mapping[Sha256Hex, _AddressedFrame]
    entries: Mapping[Sha256Hex, _AddressedEntry]


@dataclass(frozen=True, slots=True, kw_only=True)
class _MemberInterface:
    input: NonEmptyStr
    empty: bool
    interface_id: Sha256Hex


@dataclass(frozen=True, slots=True, kw_only=True)
class _OverlapPair:
    first: Sha256Hex
    second: Sha256Hex
    status: Literal["equivalent", "disjoint", "unproven_template"]


@dataclass(frozen=True, slots=True, kw_only=True)
class _OverlapBudget:
    status: Literal["unproven_template"]
    reason: Literal["candidate pair budget"]


@dataclass(frozen=True, slots=True, kw_only=True)
class _AddressedBindings:
    sources: Mapping[Sha256Hex, tuple[_Object, ...]]
    overlaps: tuple[_Object, ...]
    member_interfaces: Mapping[Sha256Hex, tuple[_MemberInterface, ...]]
    projection_entries: tuple[Sha256Hex, ...]
    projection_digest: Sha256Hex
    legacy_projection: _ProjectedLibrary


@dataclass(frozen=True, slots=True, kw_only=True)
class _ImportReceipt:
    schema_version: Literal[2]
    source_library_digest: Sha256Hex
    source_entry_id: Sha256Hex
    target_binding_id: Sha256Hex
    interface_id: Sha256Hex
    certificate_digest: Sha256Hex
    imported_entry_id: Sha256Hex


@dataclass(frozen=True, slots=True, kw_only=True)
class _AddressedLibrary:
    kind: Literal["template_library"]
    schema_version: Literal[2]
    sglang_contract_digest: Sha256Hex
    objects: _ObjectTables
    entry_index: tuple[Sha256Hex, ...]
    bindings: _AddressedBindings
    import_receipts: tuple[_ImportReceipt, ...]


@dataclass(frozen=True, slots=True, kw_only=True)
class _DefinitionRef:
    id: NonNegInt
    object: Sha256Hex


@dataclass(frozen=True, slots=True, kw_only=True)
class _InlineDefinition(_ProjectedDefinition):
    id: NonNegInt


@dataclass(frozen=True, slots=True, kw_only=True)
class _SplitBody:
    definitions: tuple[_Object, ...]
    entries: tuple[_ProjectedEntry, ...]
    implementations: tuple[_Implementation, ...]


@dataclass(frozen=True, slots=True, kw_only=True)
class _Deployment:
    acquisition_mode: NonEmptyStr | None = None


def _require(condition: bool, detail: str, pointer: str, code: ErrorCode = ErrorCode.INVALID_VALUE) -> None:
    if not condition:
        raise ContractError(code, detail, pointer)


def _reference(table: Mapping, key: str | int, pointer: str) -> Any:
    _require(key in table, "unknown template object", pointer, ErrorCode.INVALID_REFERENCE)
    return table[key]


def _index(value: int, count: int, pointer: str) -> None:
    _require(value < count, "template index is outside its local table", pointer, ErrorCode.INVALID_REFERENCE)


def _source_members(row: _Object, pointer: str) -> _ObservedMembers:
    result = parse_as(_ObservedMembers, row, pointer, allow_extra=True)
    for key, value in row.items():
        if key not in ("member_extents", "member_inputs"):
            parse_as(int, value, child_pointer(pointer, key))
    return result


def _check_guard(guard: _Guard, pointer: str) -> None:
    def expression(value: JsonValue, at: str) -> None:
        if type(value) is tuple:
            for index, token in enumerate(value):
                expression(token, child_pointer(at, index))
        else:
            _require(type(value) in (int, str), "template guard requires integer expressions", at)

    expression(guard.extents, pointer + "/extents")
    for index, rule in enumerate(guard.branches):
        expression(rule, f"{pointer}/branches/{index}")


def _check_definition(definition: _ProjectedDefinition, pointer: str) -> None:
    def endpoint(row: _Endpoint, at: str) -> None:
        if row.child is None:
            count = len(definition.imports if row.imported else definition.events)
        else:
            _require(not row.imported, "an imported endpoint cannot name a child", at + "/child")
            _index(row.child, len(definition.children), at + "/child")
            count = len(definition.children[row.child].contract.exports)
        _index(row.event, count, at + "/event")

    lanes = len(definition.resources)
    for name in ("events", "imports"):
        for index, resource in enumerate(getattr(definition, name)):
            _index(resource, lanes, f"{pointer}/{name}/{index}")
    for index, row in enumerate(definition.exports):
        endpoint(row, f"{pointer}/exports/{index}")
    for index, row in enumerate(definition.work):
        _index(row.resource, lanes, f"{pointer}/work/{index}/resource")
    for table, start, finish in (("work", "start", "finish"), ("kv_accesses", "start", "finish"),
                                 ("slot_accesses", "start", "finish"), ("edges", "source", "target"),
                                 ("member_edges", "source", "target")):
        for index, row in enumerate(getattr(definition, table)):
            endpoint(getattr(row, start), f"{pointer}/{table}/{index}/{start}")
            endpoint(getattr(row, finish), f"{pointer}/{table}/{index}/{finish}")
    for index, port in enumerate(definition.ports):
        at = f"{pointer}/ports/{index}"
        endpoint(port.event, at + "/event")
        if port.rendezvous is not None:
            endpoint(port.rendezvous, at + "/rendezvous")
        if port.wait is not None:
            _index(port.wait.resource, lanes, at + "/wait/resource")
            endpoint(port.wait.begin, at + "/wait/begin")
    for index, call in enumerate(definition.children):
        for ordinal, row in enumerate(call.imports):
            endpoint(row, f"{pointer}/children/{index}/imports/{ordinal}")
    slots = set()
    if definition.map_members is not None:
        for index, row in enumerate(definition.map_members.body):
            if row.child_slot is not None:
                _index(row.child_slot, len(definition.children), f"{pointer}/map_members/body/{index}/child_slot")
                slots.add(row.child_slot)
    if definition.empty_members_no_effects:
        _require(definition.map_members is not None and len(slots) == len(definition.children),
                 "empty member semantics require a map without fixed children", pointer + "/empty_members_no_effects")


def _check_projected(header: _TemplateHeader, definitions: Mapping[int, _ProjectedDefinition],
                     entries: tuple[_ProjectedEntry, ...], implementations: tuple[_Implementation, ...],
                     pointer: str) -> None:
    def check_frame(frame: _ProjectedFrame, at: str, *, root: bool = False) -> None:
        body = _reference(definitions, frame.definition, at + "/definition")
        _require(root or body.map_members is None, "member maps are supported only at the root", at + "/definition")
        _require(len(frame.children) == len(body.children), "frame children differ from its definition",
                 at + "/children")
        for index, resource in enumerate(frame.resources):
            _index(resource, len(header.resources), f"{at}/resources/{index}")
        _check_guard(frame.guard, at + "/guard")
        for index, child in enumerate(frame.children):
            check_frame(child, f"{at}/children/{index}")

    for index, definition in enumerate(definitions.values()):
        _check_definition(definition, f"{pointer}/definitions/{index}")
    actions = sglang_contract().actions
    for ordinal, entry in enumerate(entries):
        at = f"{pointer}/entries/{ordinal}"
        _require(entry.action in actions, "unknown SGLang structural action", at + "/action",
                 ErrorCode.INVALID_REFERENCE)
        check_frame(entry.frame, at + "/frame", root=True)
        for index, row in enumerate(entry.observations):
            _source_members(row, f"{at}/observations/{index}")
    for index, implementation in enumerate(implementations):
        at = f"{pointer}/implementations/{index}"
        _reference(definitions, implementation.definition, at + "/definition")
        _check_guard(implementation.guard, at + "/guard")


def _check_projection(manifest: _AddressedLibrary) -> None:
    objects, bindings = manifest.objects, manifest.bindings
    projection = bindings.legacy_projection
    base = "/bindings/legacy_projection"
    domain = parse_as(_DomainFields, projection.domain, base + "/domain", allow_extra=True)
    abi = parse_as(_ImplementationDomain, domain.implementation, base + "/domain/implementation", allow_extra=True)
    _require(len(projection.entries) == len(bindings.projection_entries), "projection index length differs",
             "/bindings/projection_entries")

    def check_frame(projected: _ProjectedFrame, address: str) -> None:
        frame = objects.frames[address]
        definition = projection.definitions[projected.definition]
        definition_object = objects.definitions[frame.definition_id]
        at = f"/objects/frames/{address}"
        for record, left, right, path in (
            (_Placement, frame.pool_slots, projected, at + "/pool_slots"),
            (_Graph, definition_object.graph, definition, f"/objects/definitions/{frame.definition_id}/graph"),
        ):
            for field in fields(record):
                _require(_strict_equal(getattr(left, field.name), getattr(right, field.name)),
                         "value differs from its projection", child_pointer(path, field.name))
        for left, right, path in (
            (frame.resource_slots, projected.resources, at + "/resource_slots"),
            (frame.group_slots, projected.communication or {}, at + "/group_slots"),
            (definition_object.parameters, definition.parameters,
             f"/objects/definitions/{frame.definition_id}/parameters"),
        ):
            _require(left == right, "value differs from its projection", path)

        _require(len(projected.children) == len(frame.child_bindings) == len(definition_object.child_slots),
                 "child bindings differ from the projection", at + "/child_bindings")
        for index, (child, bound, call, declared) in enumerate(zip(
            projected.children, frame.child_bindings, definition.children, definition_object.child_slots, strict=True,
        )):
            name = f"child/{index}"
            child_object = objects.frames[bound.frame_id]
            expected = _ChildSlot(name=name, interface_id=child_object.interface_id, arguments=call.arguments,
                                  imports=call.imports, contract=call.contract, member=call.row_call)
            _require(declared == expected, "child slot differs from the projection",
                     f"/objects/definitions/{frame.definition_id}/child_slots/{index}")
            _require(bound.name == name and _strict_equal(bound.rebinding, child.rebinding),
                     "child binding differs from the projection", f"{at}/child_bindings/{index}")
            check_frame(child, bound.frame_id)

    sources = {}
    member_cases = {}
    for ordinal, (projected, address) in enumerate(zip(projection.entries, bindings.projection_entries, strict=True)):
        entry = _reference(objects.entries, address, f"/bindings/projection_entries/{ordinal}")
        for field, left, right in (
            ("abi_id", entry.abi_id, abi.framework_revision), ("action_kind", entry.action_kind, projected.action),
            ("branch_tag", entry.branch_tag, projected.condition), ("guard", entry.guard, projected.frame.guard),
        ):
            _require(_strict_equal(left, right), "entry differs from its projection",
                     f"/objects/entries/{address}/{field}")
        check_frame(projected.frame, entry.frame_id)
        definition = projection.definitions[projected.frame.definition]
        if definition.empty_members_no_effects:
            member_cases[address] = definition.map_members.input, entry.interface_id
        digests = (content_id(DigestDomain.SHARED, row) for row in projected.observations)
        sources.setdefault(address, set()).update(digests)
    for address, rows in bindings.sources.items():
        pointer = f"/bindings/sources/{address}"
        for index, row in enumerate(rows):
            _source_members(row, f"{pointer}/{index}")
        _require({content_id(DigestDomain.SHARED, row) for row in rows} == sources.get(address),
                 "addressed sources differ from the projection", pointer)
    _require(sources.keys() == bindings.sources.keys() == objects.entries.keys(),
             "addressed source index differs from the projection", "/bindings/sources")
    cases = bindings.member_interfaces
    _require(cases.keys() == member_cases.keys(), "member interfaces differ from projected entries",
             "/bindings/member_interfaces")
    for address, (input_name, interface) in member_cases.items():
        at = f"/bindings/member_interfaces/{address}"
        rows = cases[address]
        _require(len(rows) == 2, "expected empty and populated member interfaces", at)
        for index, row in enumerate(rows):
            _require(row.empty is (index == 0), "incorrect empty member flag", f"{at}/{index}/empty")
            _require(row.input == input_name, "incorrect member input", f"{at}/{index}/input")
            _reference(objects.interfaces, row.interface_id, f"{at}/{index}/interface_id")
        _require(rows[1].interface_id == interface, "member interface differs from the entry", f"{at}/1/interface_id")


def _strict_equal(left: object, right: object) -> bool:
    if type(left) is not type(right):
        return False
    if type(left) in (str, int, float, bool, type(None)):
        return left == right
    if type(left) is MappingProxyType:
        return left.keys() == right.keys() and all(_strict_equal(value, right[key]) for key, value in left.items())
    if isinstance(left, tuple):
        return len(left) == len(right) and all(_strict_equal(a, b) for a, b in zip(left, right, strict=True))
    if is_dataclass(left):
        return all(_strict_equal(getattr(left, field.name), getattr(right, field.name)) for field in fields(left))
    return left == right


def _parse_library(template: Any) -> tuple[_ProjectedLibrary, Mapping[str, Any]]:
    _require(type(template) in (dict, MappingProxyType), "expected a template library", "")
    addressed = "schema_version" in template
    manifest = parse_as(_AddressedLibrary, template) if addressed else None
    base = "/bindings/legacy_projection" if addressed else ""
    projection = manifest.bindings.legacy_projection if manifest else parse_as(_ProjectedLibrary, template)
    _check_projected(
        projection, dict(enumerate(projection.definitions)), projection.entries, projection.implementations, base,
    )
    if manifest is None:
        return projection, template
    _require(manifest.sglang_contract_digest == sglang_contract().shared_digest, "unsupported SGLang declaration",
             "/sglang_contract_digest", ErrorCode.UNSUPPORTED_VERSION)
    objects = manifest.objects
    for table, domain in (
        ("definitions", DigestDomain.TEMPLATE), ("interfaces", DigestDomain.INTERFACE),
        ("frames", DigestDomain.TEMPLATE_FRAME), ("entries", DigestDomain.MANIFEST),
    ):
        for address, raw in template["objects"][table].items():
            _require(content_id(domain, raw) == address, "template object differs from its content address",
                     f"/objects/{table}/{address}")
    _require(manifest.entry_index == tuple(sorted(objects.entries)),
             "template entry index differs from its object table", "/entry_index")
    for address, definition in objects.definitions.items():
        _reference(objects.interfaces, definition.interface_id, f"/objects/definitions/{address}/interface_id")
    for address, frame in objects.frames.items():
        at = f"/objects/frames/{address}"
        definition = _reference(objects.definitions, frame.definition_id, at + "/definition_id")
        _require(definition.interface_id == frame.interface_id, "frame and definition have different interfaces",
                 at + "/interface_id")
        for index, child in enumerate(frame.child_bindings):
            _reference(objects.frames, child.frame_id, f"{at}/child_bindings/{index}/frame_id")
    for address, entry in objects.entries.items():
        at = f"/objects/entries/{address}"
        frame = _reference(objects.frames, entry.frame_id, at + "/frame_id")
        _require(frame.interface_id == entry.interface_id, "entry and frame have different interfaces",
                 at + "/interface_id")
    raw_projection = template["bindings"]["legacy_projection"]
    _require(content_id(DigestDomain.SHARED, raw_projection) == manifest.bindings.projection_digest,
             "template projection differs from its content digest", "/bindings/projection_digest")
    _check_projection(manifest)

    for ordinal, receipt in enumerate(manifest.import_receipts):
        at = f"/import_receipts/{ordinal}"
        entry = _reference(objects.entries, receipt.imported_entry_id, at + "/imported_entry_id")
        frame = _reference(objects.frames, receipt.target_binding_id, at + "/target_binding_id")
        _require(entry.frame_id == receipt.target_binding_id and entry.interface_id == receipt.interface_id
                 and frame.pool_slots.rebinding is not None, "import receipt has no local certified entry", at,
                 ErrorCode.INVALID_REFERENCE)

    budget = False
    for ordinal, row in enumerate(manifest.bindings.overlaps):
        pointer = f"/bindings/overlaps/{ordinal}"
        if "reason" in row:
            parse_as(_OverlapBudget, row, pointer)
            _require(not budget, "repeated overlap budget", pointer, ErrorCode.CONFLICT)
            budget = True
        else:
            pair = parse_as(_OverlapPair, row, pointer)
            _reference(objects.entries, pair.first, pointer + "/first")
            _reference(objects.entries, pair.second, pointer + "/second")
            _require(pair.first < pair.second, "overlap pair must use canonical address order", pointer)
    return projection, raw_projection


def template_projection(template: object) -> Mapping[str, Any]:
    """Validate a template library and return its existing wire projection."""
    return _parse_library(template)[1]


@dataclass(frozen=True, slots=True)
class BoundTemplates:
    """Keep the chosen template files and their action layouts together for one prediction."""

    paths: list[Path]
    definitions: Path | None
    headers: list[dict]
    worker_count: int
    worker_deployment: dict
    recordings: tuple[str, ...]


@dataclass(frozen=True, slots=True, kw_only=True)
class TemplateInitialization:
    initial_state: _Object
    capacity: _Object
    configured_settings: _Object


@dataclass(frozen=True, slots=True, kw_only=True)
class TemplateShard:
    body: NonEmptyStr
    header: _TemplateHeader
    manifest: NonEmptyStr | None = None
    sampling: NonEmptyStr | None = None
    product: NonEmptyStr | None = None
    initialization: TemplateInitialization | None = None

    def document(self) -> dict:
        value = {"body": self.body, "header": self.header.document()}
        for name in ("manifest", "sampling", "product", "initialization"):
            if (field := getattr(self, name)) is not None:
                value[name] = to_wire(field)
        return value


@dataclass(frozen=True, slots=True, kw_only=True)
class _TemplateObservation:
    deployment: _Object
    shards: tuple[TemplateShard, ...]

    def mode(self, pointer: str) -> str | None:
        return parse_as(_Deployment, self.deployment, pointer, allow_extra=True).acquisition_mode


@dataclass(frozen=True, slots=True, kw_only=True)
class _TemplateBinding:
    domain: _Object
    workers: NonEmptyStr
    imports: tuple[NonEmptyStr, ...]
    sources: tuple[NonEmptyStr, ...] = ()
    compiled: tuple[TemplateShard, ...] | None = None

    def document(self) -> dict:
        value = {"domain": to_wire(self.domain), "workers": self.workers, "imports": list(self.imports)}
        if self.sources:
            value["sources"] = list(self.sources)
        if self.compiled is not None:
            value["compiled"] = [shard.document() for shard in self.compiled]
        return value


@dataclass(frozen=True, slots=True, kw_only=True)
class _TemplateIndex:
    observations: Mapping[NonEmptyStr, _TemplateObservation]
    bindings: tuple[_TemplateBinding, ...]

    def document(self) -> dict:
        return {
            "bindings": [binding.document() for binding in self.bindings],
            "observations": {
                key: {"deployment": to_wire(record.deployment), "shards": [shard.document() for shard in record.shards]}
                for key, record in self.observations.items()
            },
        }


class TemplateCatalog:
    """Resolve worker bindings and compatible reusable templates against the released observation catalog."""

    def __init__(self, directory: Path, index: _TemplateIndex | dict) -> None:
        self.directory = directory
        records = index if isinstance(index, _TemplateIndex) else parse_as(_TemplateIndex, index)
        self.observations = records.observations
        self.body_digests = {}
        self._manifests: dict[Path, tuple[bytes, dict, _ProjectedLibrary, Mapping[str, Any]]] = {}
        self.bindings = index_rows(
            records.bindings, lambda binding: cost_identity(binding.domain), "/bindings",
        )

        self.modes = {
            name: observation.mode(child_pointer("/observations", name) + "/deployment")
            for name, observation in self.observations.items()
        }
        for ordinal, binding in enumerate(records.bindings):
            if {binding.workers, *binding.imports, *binding.sources} - self.observations.keys():
                raise ContractError(ErrorCode.INVALID_REFERENCE, "worker binding refers to an unpublished observation",
                                    f"/bindings/{ordinal}")

    @staticmethod
    def write_shard(directory: Path, name: str, template: object, *, sampling: JsonValue = None) -> TemplateShard:
        parsed, projection = _parse_library(template)
        wire = to_wire(template)
        projected_wire = wire if projection is template else wire["bindings"]["legacy_projection"]
        return TemplateCatalog._write_shard(directory, name, wire, parsed, projected_wire, sampling)

    @staticmethod
    def _write_shard(directory: Path, name: str, template: dict, parsed: _ProjectedLibrary,
                     projection: Mapping[str, Any], sampling: JsonValue) -> TemplateShard:
        manifest = None
        if projection is not template:
            key = content_id(DigestDomain.MANIFEST, template)
            manifest = f"manifests/{key}.json"
            write_json(directory / manifest, template, replace=False)
        template = projection
        header = _TemplateHeader(domain=parsed.domain, local_domain=parsed.local_domain, resources=parsed.resources)
        body = {"entries": template["entries"], "implementations": template["implementations"]}
        references = []

        for position, definition in enumerate(template["definitions"]):
            key = content_id(DigestDomain.TEMPLATE, definition)
            path = directory / "definitions" / (key + ".json")
            write_json(path, definition, replace=False)

            references.append({"id": position, "object": key})

        # Frames keep their observed positions; equivalent roles point to one immutable definition.
        write_json(directory / name, body | {"definitions": references})
        sample_file = None
        if sampling is not None:
            sample_file = str(Path(name).with_suffix("")) + "-sampling.json"
            write_json(directory / sample_file, to_wire(sampling), replace=False)
        return TemplateShard(body=name, header=header, manifest=manifest, sampling=sample_file)

    def _read_manifest(self, manifest: str | Path) -> tuple[bytes, dict, _ProjectedLibrary, Mapping[str, Any]]:
        path = asset_path(self.directory, manifest)
        with path.open("rb") as stream:
            raw = stream.read(MAX_JSON_BYTES + 1)
        cached = self._manifests.get(path)
        if cached is not None and cached[0] == raw:
            return cached
        try:
            document = decode_json(raw)
        except ValueError as error:
            raise ContractError(ErrorCode.INVALID_JSON, str(error)) from error
        parsed, wire = _parse_library(document)
        _require(content_id(DigestDomain.MANIFEST, document) == path.stem,
                 "published template library differs from its content address", "")
        result = (raw, document, parsed, wire)
        self._manifests[path] = result
        return result

    def read_manifest(self, manifest: str | Path, *, projection: bool = False) -> dict:
        _, document, _, wire = self._read_manifest(manifest)
        return deepcopy(wire if projection else document)

    def read_projection(self, manifest: str | Path) -> _ProjectedLibrary:
        return self._read_manifest(manifest)[2]

    def export_manifest(self, manifest: str | Path, destination: Path) -> None:
        raw, *_ = self._read_manifest(manifest)
        destination.write_bytes(raw)

    def read_shard(self, shard: TemplateShard) -> dict:
        body = read_json(asset_path(self.directory, shard.body))
        split = parse_as(_SplitBody, body)
        definitions = {}
        for position, definition in enumerate(split.definitions):
            at = f"/definitions/{position}"
            if "object" in definition:
                reference = parse_as(_DefinitionRef, definition, at)
                key = reference.object
                value = read_json(asset_path(self.directory / "definitions", key + ".json"))
                parsed = parse_as(_ProjectedDefinition, value, at)
                _require(content_id(DigestDomain.TEMPLATE, value) == key,
                         "published template definition differs from its content address", at + "/object")
                identity = reference.id
                body["definitions"][position] = value | {"id": identity}
            else:
                parsed = parse_as(_InlineDefinition, definition, at)
                identity = parsed.id
            _require(identity not in definitions, "duplicate published template definition id", at + "/id",
                     ErrorCode.CONFLICT)
            definitions[identity] = parsed
        _check_projected(shard.header, definitions, split.entries, split.implementations, "")
        return body

    @classmethod
    def publish(cls, directory: Path, observations: Mapping[str, tuple[dict, Sequence[tuple[Path, Path | None]]]],
                bindings: Sequence[dict], *, model: Any = None) -> None:
        records = {}
        manifests = {}
        sources = {}
        for ordinal, (identity, (deployment, paths)) in enumerate(observations.items()):
            shards = []
            for role, (path, sampling) in enumerate(paths):
                name = f"bodies/{ordinal}/{role}.json"
                recipe = read_json(sampling) if sampling is not None else None
                if path not in sources:
                    document = read_json(path)
                    sources[path] = document, *_parse_library(document)
                document, parsed, projection = sources[path]
                shard = cls._write_shard(directory, name, document, parsed, projection, recipe)
                shards.append(shard)
                if shard.manifest is not None:
                    manifests[shard.manifest] = to_wire(shard.header.domain)

            pointer = child_pointer("/observations", identity) + "/deployment"
            records[identity] = _TemplateObservation(deployment=parse_as(_Object, deployment, pointer),
                                                     shards=tuple(shards))

        if manifests:
            if model is None:
                from prologue.host.runtime.native import NativeEngineRunner

                model = NativeEngineRunner(None, 60)
            with TemporaryDirectory(dir=directory) as temporary:
                scratch = Path(temporary)
                demand = scratch / "query.json"
                for index, (manifest, domain) in enumerate(manifests.items()):
                    # The native read validates the entire document before selecting an action.
                    write_json(demand, {"domain": domain, "action": "", "condition": {}, "parameters": {}})
                    model.run_model("query-template", scratch / f"{index}.json", directory / manifest, demand)

        index = _TemplateIndex(bindings=parse_as(tuple[_TemplateBinding, ...], bindings, "/bindings"),
                               observations=MappingProxyType(records))
        cls(directory, index)
        write_json(directory / "index.json", index.document(), replace=False)

    def _shards(self, binding: _TemplateBinding) -> tuple[TemplateShard, ...]:
        primary = self.observations[binding.workers].shards if binding.compiled is None else binding.compiled
        return (*primary, *(shard for name in binding.imports for shard in self.observations[name].shards))

    def select(self, domain: Mapping[str, JsonValue]) -> BoundTemplates | None:
        binding = self.bindings.get(cost_identity(domain))
        if binding is None:
            return None

        workers = self.observations[binding.workers]
        recordings = tuple(dict.fromkeys((binding.workers, *binding.sources, *binding.imports)))

        # Only an initialized worker supplies participants. Local observations can extend its effective program.
        shards = self._shards(binding)
        definitions = self.directory / "definitions"
        return BoundTemplates(
            [asset_path(self.directory, shard.manifest or shard.body) for shard in shards],
            definitions if definitions.is_dir() else None, [shard.header.document() for shard in shards],
            len(workers.shards), to_wire(workers.deployment), recordings,
        )

    def sampling_sources(self) -> Iterator[tuple[str, dict]]:
        for identity, observation in self.observations.items():
            for shard in observation.shards:
                if shard.sampling is not None:
                    yield identity, read_json(asset_path(self.directory, shard.sampling))

    def program_identity(self, binding: BoundTemplates) -> list:
        for path in binding.paths:
            if path not in self.body_digests:
                self.body_digests[path] = sha256(path.read_bytes()).hexdigest()

        # The body includes the content addresses of its definitions. The header supplies the worker's initial state.
        return [
            binding.worker_count,
            binding.worker_deployment,
            binding.headers,
            [self.body_digests[path] for path in binding.paths],
        ]


@dataclass(frozen=True, slots=True, kw_only=True)
class ReleasePointer:
    release: NonEmptyStr


@dataclass(frozen=True, slots=True, kw_only=True)
class _ReleaseManifest:
    id: NonEmptyStr
    templates: NonEmptyStr
    costs: NonEmptyStr


class LibraryRelease:
    """Pin a single release for the lifetime of a reader so a concurrent publication cannot change its assets."""

    @classmethod
    def publish(cls, directory: Path, observations: Mapping[str, tuple[dict, Sequence[tuple[Path, Path | None]]]],
                bindings: Sequence[dict], costs: Any, *, model: Any = None) -> "LibraryRelease":
        from prologue.host.performance.fitting import FittedCosts

        directory = directory.resolve()
        if directory.exists():
            raise FileExistsError(directory)
        directory.parent.mkdir(parents=True, exist_ok=True)

        # Make both libraries visible together. A failed import leaves no partially readable release.
        with TemporaryDirectory(dir=directory.parent, prefix=".publish-") as temporary:
            staged = Path(temporary) / "release"
            TemplateCatalog.publish(staged / "templates", observations, bindings, model=model)
            FittedCosts.publish(staged / "performance", costs)
            write_json(staged / "release.json", {
                "id": uuid4().hex, "templates": "templates/index.json", "costs": "performance/costs.json",
            })
            fsync_tree(staged)
            staged.rename(directory)
            fsync_directory(directory.parent)
            fsync_directory(Path(temporary))
        fsync_directory(directory.parent)

        return cls(directory)

    def __init__(self, directory: Path) -> None:
        self.root = directory.resolve()
        self.directory = self.root
        pointer = self.root / "current.json"

        if pointer.is_file():
            current = parse_as(ReleasePointer, read_json(pointer))
            self.directory = asset_path(self.root, current.release)
        manifest = self.directory / "release.json"

        if not manifest.exists() and self.directory == self.root and (not self.root.exists() or all(
            path.name in {".library.lock", ".pending.json", "releases"} for path in self.root.iterdir()
        )):
            self.identity = None
            self.catalog = None
            self.costs = None
            return

        published = parse_as(_ReleaseManifest, read_json(manifest))
        self.identity = published.id
        self.catalog = asset_path(self.directory, published.templates)
        self.costs = asset_path(self.directory, published.costs)

    @cached_property
    def templates(self) -> TemplateCatalog:
        if self.catalog is None:
            return TemplateCatalog(self.directory, {"bindings": [], "observations": {}})
        return TemplateCatalog(self.catalog.parent, read_json(self.catalog))

    @cached_property
    def cost_identities(self) -> dict[str, str]:
        if self.costs is None:
            return {}
        return {
            content_id(DigestDomain.WORK, group["domain"]):
            content_id(DigestDomain.BUILD_STEP, [group["definitions"], group["models"]])
            for group in read_json(self.costs)["domains"]
        }

    def summarize(self) -> dict:
        """Describe the templates a reader can select and the ranges of the published cost models."""
        templates = self.templates
        bindings = []
        definitions = set()

        for binding in templates.bindings.values():
            binding_domain = to_wire(binding.domain)
            selected = templates.select(binding_domain)
            active = set()
            for shard in templates._shards(binding):
                if shard.manifest is not None:
                    document = templates.read_manifest(shard.manifest, projection=True)
                    active.update(content_id(DigestDomain.TEMPLATE, definition)
                                  for definition in document["definitions"])
                else:
                    body = templates.read_shard(shard)
                    active.update(content_id(DigestDomain.TEMPLATE, {
                        key: value for key, value in definition.items() if key != "id"
                    }) for definition in body["definitions"])

            definitions.update(active)

            workers = []
            primary = templates.observations[binding.workers].shards if binding.compiled is None else binding.compiled
            for index, shard in enumerate(primary[:selected.worker_count]):
                rank = shard.header.rank
                pointer = f"/headers/{index}/domain"
                domain = parse_as(_DomainFields, shard.header.domain, pointer, allow_extra=True)
                roles = [parse_as(_WorkerRole, row, child_pointer(pointer + "/worker_roles", name), allow_extra=True)
                         for name, row in domain.worker_roles.items()]
                workers.append({"rank": rank, "roles": [to_wire(role.parallel) for role in roles
                                                       if role.representative == rank]})

            bindings.append({"domain": binding_domain, "workers": workers, "templates": len(active),
                             "recordings": list(selected.recordings)})

        costs = read_json(self.costs) if self.costs is not None else {"domains": [], "sample_recordings": []}
        coverage = []
        for domain in costs["domains"]:
            families = Counter()
            extents = {}
            for model in domain["models"]:
                families[model["family"]] += 1
                for axis, (low, high) in model["bounds"].items():
                    left, right = extents.get(axis, (low, high))
                    extents[axis] = [min(left, low), max(right, high)]

            # Extents describe the collection. Individual models retain their own possibly disjoint coverage.
            coverage.append({"domain": domain["domain"], "models": len(domain["models"]),
                             "families": dict(families), "feature_extents": extents})

        return {"release": self.identity, "template_count": len(definitions), "bindings": bindings,
                "cost_domains": coverage, "sample_tables": len(costs["sample_recordings"]),
                "cost_recordings": sorted({origin for origins in costs["sample_recordings"] for origin in origins})}
