"""Deterministic CPU-only checks for the Stage 1 codec, graph and native subprocess."""

import errno
import hashlib
import json
import math
import os
import random
import re
import signal
import socket
import struct
import subprocess
import sys
import time
from collections.abc import Mapping
from concurrent.futures import CancelledError, ThreadPoolExecutor
from copy import deepcopy
from dataclasses import dataclass
from dataclasses import field as dataclass_field
from enum import StrEnum
from fractions import Fraction
from pathlib import Path
from tempfile import TemporaryDirectory
from threading import Event
from types import SimpleNamespace
from typing import Annotated, Literal
from unittest.mock import Mock, patch
from uuid import uuid4

from prologue.common.cost import whole_span_ranges
from prologue.common.diagnostic import ContractError, ErrorCode
from prologue.common.io import (
    DigestDomain,
    canonical_utf8,
    content_id,
    decode_json,
    encode_json,
    read_json,
    validate_release,
    write_json,
)
from prologue.common.observation import ScopeParameters, SemanticCapture
from prologue.common.schema import Discriminator, Sha256Hex, index_rows, parse_as, to_wire
from prologue.host.runtime import docker
from prologue.host.runtime.limits import OperationLimit
from prologue.host.runtime.native import NativeEngineRunner, reap_process_group
from stage_fixtures import observation

FINGERPRINT = "67b7ff7a400d02ad320cd9b281115ca63e37b073e97bb0b7d9ae7958284152ae"
ROOT = Path(__file__).resolve().parents[3]
ENGINE = ROOT / "src/engine"


class _WireChoice(StrEnum):
    FIRST = "first"


@dataclass(frozen=True, slots=True, kw_only=True)
class _WireOne:
    kind: Literal["one"]
    number: int


@dataclass(frozen=True, slots=True, kw_only=True)
class _WireTwo:
    kind: Literal["two"]
    number: Literal[1]


_factory_calls = []


def _default_wire_values():
    _factory_calls.append(None)
    return frozenset({"z", "a"})


@dataclass(frozen=True, slots=True, kw_only=True)
class _WireRecord:
    required: bool | None
    row: Annotated[_WireOne | _WireTwo, Discriminator()]
    choice: _WireChoice
    digests: Mapping[str, Sha256Hex]
    values: frozenset[str] = dataclass_field(default_factory=_default_wire_values)
    local: int = dataclass_field(init=False, default=0)


class _DictSlot:
    __slots__ = ("__dict__",)


@dataclass(frozen=True, slots=True, kw_only=True)
class _WireWithDict(_DictSlot):
    number: int


def schema_contract():
    good = {"required": None, "row": {"kind": "one", "number": 1}, "choice": "first", "digests": {}}
    record = parse_as(_WireRecord, good)
    assert record.choice is _WireChoice.FIRST and record.required is None
    assert to_wire(record) == good | {"values": ["a", "z"]} and len(_factory_calls) == 1
    assert list(index_rows((record.row,), lambda row: row.kind, "/rows")) == ["one"]
    assert str(ErrorCode.INVALID_VALUE) == "ErrorCode.INVALID_VALUE"

    cases = (
        ({key: value for key, value in good.items() if key != "required"}, ErrorCode.INVALID_VALUE, "/required"),
        (good | {"required": 0}, ErrorCode.INVALID_VALUE, "/required"),
        (good | {"row": {"kind": "one", "number": True}}, ErrorCode.INVALID_VALUE, "/row/number"),
        (good | {"row": {"kind": "one", "number": 1 << 63}}, ErrorCode.OVERFLOW, "/row/number"),
        (good | {"row": {"kind": "two", "number": True}}, ErrorCode.INVALID_VALUE, "/row/number"),
        (good | {"row": {"kind": "three"}}, ErrorCode.INVALID_VALUE, "/row/kind"),
        (good | {"digests": {"a/~": "a" * 64 + "\n"}}, ErrorCode.INVALID_VALUE, "/digests/a~1~0"),
        (good | {"values": ["a", "a"]}, ErrorCode.CONFLICT, "/values/1"),
    )
    for raw, code, pointer in cases:
        try:
            parse_as(_WireRecord, raw, "/schema")
        except ContractError as error:
            assert (error.code, error.pointer) == (code, "/schema" + pointer)
        else:
            raise AssertionError(raw)
    try:
        index_rows((record.row, record.row), lambda row: row.kind, "/rows")
    except ContractError as error:
        assert (error.code, error.pointer) == (ErrorCode.CONFLICT, "/rows/1")
    else:
        raise AssertionError("duplicate row")
    try:
        parse_as(_WireWithDict, {"number": 1})
    except TypeError:
        pass
    else:
        raise AssertionError("wire model has an instance dictionary")


def publication_recovery(root):
    from prologue.host.libraries.store import LibraryStore

    module = "prologue.host.libraries.store"
    store = LibraryStore(root)
    increment = SimpleNamespace(applied=lambda _: False, apply=lambda *_: None)
    failure = OSError("directory fsync failed")

    def fail_after(name):
        def publish(path, value, **kwargs):
            write_json(path, value, **kwargs)
            if path.name == name:
                raise failure
        return publish

    costs_module = "prologue.host.performance.fitting"
    costs = SimpleNamespace(FittedCosts=SimpleNamespace(
        publish=lambda directory, _: write_json(directory / "costs.json", {"domains": []}),
    ))
    for name in (".pending.json", "current.json"):
        with (
            patch.dict(sys.modules, {costs_module: costs}),
            patch(f"{module}.write_json", side_effect=fail_after(name)),
        ):
            try:
                store.publish(increment)
            except OSError as error:
                assert error is failure
            else:
                raise AssertionError("fsync failure was suppressed")
        assert not (root / ".pending.json").exists()
    selected = store.open()
    assert selected.identity and (selected.directory / "release.json").is_file()
    pending = root / ".pending.json"
    candidate = root / "releases" / ("f" * 32)
    candidate.mkdir()
    write_json(pending, {"release": str(candidate.relative_to(root)), "base": selected.identity})
    assert store.open().identity == selected.identity and not candidate.exists()

    secondary = RuntimeError("recovery failed")
    with (
        patch.object(store, "recover", side_effect=(None, secondary)),
        patch(f"{module}.write_json", side_effect=failure),
    ):
        try:
            store.publish(increment)
        except BaseExceptionGroup as group:
            assert group.exceptions == (failure, secondary)
        else:
            raise AssertionError("publication and recovery failures were suppressed")


def observation_expressions():
    scope = {"parent": 0, "parameters": {"n": 1}, "constants": {"fixed": True},
             "arguments": {"bound": ["add", 1, False]}}
    resolver = ScopeParameters([scope])
    for value in (True, ["add", 1, True], "fixed", "bound"):
        rejects(resolver.resolve, value, 0)
    capture = SemanticCapture(None)
    rejects(capture.call, "role", "site", "impl", parameters={"n": True})
    rejects(capture.call, "role", "site", "impl", constants={"n": True})
    rejects(capture.call, "role", "site", "impl", arguments={"n": ["add", 1, False]})
    assert resolver.resolve(["mul", "n", 2], 0)[0] == "mul"


def pipeline_slot_lifecycle():
    from prologue.integrations.frameworks.sglang.abi import native_callbacks as native

    scheduler = SimpleNamespace(ps=SimpleNamespace(pp_size=2), server_args=SimpleNamespace(pp_async_batch_depth=0))
    events = []

    def end(slot):
        assert native.current_slot(scheduler) is slot
        events.append(("end", slot))

    listener = SimpleNamespace(slot_begin=lambda slot: events.append(("begin", slot)),
                               slot_selected=lambda slot: events.append(("select", slot)), slot_end=end)
    token = native.pp_callbacks.set(listener)
    try:
        with native.pp_slot(scheduler, 0, 0, 2):
            state = events[0][1]
            assert state.has_batch is None and state.is_empty_sync is None
            native.slot_retired(1)
            native.slot_selected(None)
            assert state.has_batch is False and state.is_empty_sync is False and state.retired_slot == 1
            native.slot_selected(SimpleNamespace(is_empty=lambda: True))
            assert state.has_batch is True and state.is_empty_sync is True and state.retired_slot == 1
        assert events[-1] == ("end", state) and native.current_slot(scheduler) is None

        error = RuntimeError("begin failed")

        def begin(slot):
            assert native.current_slot(scheduler) is slot
            raise error

        listener.slot_begin = begin
        try:
            with native.pp_slot(scheduler, 1, 1, 2):
                raise AssertionError("entered a failed slot")
        except RuntimeError as failure:
            assert failure is error and events[-1][1].round == 1
        assert native.current_slot(scheduler) is None
    finally:
        native.pp_callbacks.reset(token)


def native_snapshot():
    from prologue.integrations.frameworks.sglang.abi import native_patch

    original = object()

    def watched(*, mode=original):
        return mode

    module = "prologue_stage25b_native_fixture"
    owner = SimpleNamespace(watched=watched)

    def check():
        native_patch.require(watched.__kwdefaults__ == {"mode": original}, "native kwdefault changed")

    with (
        patch.dict(sys.modules, {module: owner}),
        patch.object(native_patch, "_watched", ((module, "watched"),)),
        patch.object(native_patch, "_verification", native_patch._Verification()),
        patch.object(native_patch, "_verify_loaded", side_effect=check) as verified,
    ):
        native_patch.verify_loaded()
        native_patch.verify_loaded()
        assert verified.call_count == 1
        watched.__kwdefaults__["mode"] = object()
        rejects(native_patch.verify_loaded)
        watched.__kwdefaults__["mode"] = original
        rejects(native_patch.verify_loaded)
        assert verified.call_count == 2


def rejects(function, *args, **options):
    try:
        function(*args, **options)
    except (ValueError, OSError):
        return
    raise AssertionError("accepted an invalid input")


def failed_command(runner, operation, output, *inputs, code="invalid_value", options=()):
    before = set(output.parent.iterdir())
    process = subprocess.run([runner.binary, operation, *inputs, output, *options],
                             capture_output=True, timeout=3, check=False)
    assert process.returncode, operation
    detail = decode_json(process.stderr)
    assert detail["code"] == code, (operation, detail)
    assert set(output.parent.iterdir()) == before and not output.exists()
    return detail


def power(exponent):
    return Fraction(10**exponent) if exponent >= 0 else Fraction(1, 10**-exponent)


def rational_oracle(value):
    if value.is_integer() and -(1 << 63) <= value < 1 << 63:
        return str(int(value))
    sign = "-" if value < 0 else ""
    value = abs(value)
    exact = Fraction(value)
    previous = Fraction(math.nextafter(value, 0))
    candidate = math.nextafter(value, math.inf)
    following = Fraction(candidate) if math.isfinite(candidate) else exact + (exact - previous)
    low, high = (exact + previous) / 2, (exact + following) / 2
    ties_included = not (int.from_bytes(struct.pack(">d", value), "big") & 1)
    magnitude = len(str(exact.numerator)) - len(str(exact.denominator))
    if exact < power(magnitude):
        magnitude -= 1

    for length in range(1, 18):
        choices = []
        for point in range(magnitude - 1, magnitude + 2):
            exponent = point - length + 1
            unit = power(exponent)
            low_floor, low_remainder = divmod(low.numerator * unit.denominator, low.denominator * unit.numerator)
            high_floor, high_remainder = divmod(high.numerator * unit.denominator, high.denominator * unit.numerator)
            first = max(10 ** (length - 1), low_floor + int(bool(low_remainder) or not ties_included))
            last = min(10**length - 1, high_floor - int(not high_remainder and not ties_included))
            if first <= last:
                coefficient = min(last, max(first, round(exact / unit)))
                choices.append((abs(exact - coefficient * unit), coefficient % 2, coefficient, point))
        if choices:
            _, _, coefficient, point = min(choices)
            digits = str(coefficient)
            if not -4 <= point < 16:
                return sign + digits[0] + ("." + digits[1:] if length > 1 else "") + f"e{point}"
            boundary = point + 1
            if boundary <= 0:
                return sign + "0." + "0" * -boundary + digits
            if boundary >= length:
                return sign + digits + "0" * (boundary - length)
            return sign + digits[:boundary] + "." + digits[boundary:]
    raise AssertionError(value)


def seeded_codec(contracts: Path, release: dict) -> None:
    seed = int(os.environ.get("PROLOGUE_PBT_SEED", "20261202"), 0)
    randomizer = random.Random(seed)
    floats = (-0.0, 0.0, 5e-324, -5e-324, 1e-4, 1e15, float(1 << 53), float(1 << 63), sys.float_info.max)
    integers = (-(1 << 63), (1 << 63) - 1, -(1 << 53) - 1, (1 << 53) + 1, 0)

    def tree(depth: int):
        leaves = (None, True, False, randomizer.choice(integers), randomizer.choice(floats),
                  f"~/é中{chr(randomizer.randrange(1, 32))}")
        kind = randomizer.randrange(4) if depth else 0
        if kind == 1:
            return [tree(depth - 1) for _ in range(randomizer.randrange(5))]
        if kind >= 2:
            keys = [f"~/{index}é{chr(randomizer.randrange(1, 32))}" for index in range(randomizer.randrange(5))]
            randomizer.shuffle(keys)
            return {key: tree(depth - 1) for key in keys}
        return randomizer.choice(leaves)

    def exact(value):
        if type(value) is float:
            return struct.pack(">d", value)
        if type(value) is dict:
            return {key: exact(item) for key, item in value.items()}
        if type(value) is list:
            return [exact(item) for item in value]
        return type(value), value

    trees = [{"tree": tree(4), "number": floats[index % len(floats)]} for index in range(80)]
    rows = subprocess.check_output(
        [contracts, "codec"], input="".join(json.dumps(tree, ensure_ascii=False) + "\n" for tree in trees), text=True,
    ).splitlines()
    for index, (value, row) in enumerate(zip(trees, rows, strict=True)):
        canonical, wire, digest, _ = row.split("\t")
        fixture = seed, index, value
        assert exact(decode_json(wire)) == exact(value), fixture
        assert canonical.encode() == canonical_utf8(value), fixture
        digest_oracle = hashlib.sha256(b"prologue.template.v2:" + canonical.encode()).hexdigest()
        assert digest == content_id(DigestDomain.TEMPLATE, value) == digest_oracle, fixture

    domains = tuple(DigestDomain)
    documents = [release if domain is DigestDomain.RELEASE else {"kind": "seeded", "value": tree(3)}
                 for domain in domains]
    cpp = subprocess.check_output(
        [contracts, "digests"], input="".join(encode_json(value) + "\n" for value in documents), text=True,
    ).splitlines()
    python = [content_id(domain, value) for domain, value in zip(domains, documents, strict=True)]
    assert cpp == python, (seed, documents)

    capture_seed = int(os.environ.get("PROLOGUE_PBT_SEED", "0x25C010"), 0)
    captures = random.Random(capture_seed)
    for index in range(12):
        universe = [captures.randbytes(32).hex() for _ in range(6)]
        a, b, c = ({value for value in universe if captures.getrandbits(1)} for _ in range(3))
        result = sorted(value for value in universe if value in a or value in b or value in c)
        expected = release | {"capture_ids": result}
        envelope = {"release_id": content_id(DigestDomain.RELEASE, expected), "preimage": expected}
        fixture = capture_seed, index, a, b, c
        for order in ((a, b, c), (b, c, a), (c, a, b), (c, b, a)):
            first, second, last = order
            assert sorted((first | second) | last) == sorted(first | (second | last)) == result, fixture
            validate_release(envelope, sorted(first | second | last | first))
        rejects(validate_release, envelope, [*result, "0" * 64])


def codec_digest(build: Path, compiler: str) -> None:
    with ThreadPoolExecutor(max_workers=1) as workers:
        checked = workers.submit(negative_codec_compile, build, compiler)
        codec_vectors(build)
        checked.result()


def negative_codec_compile(build: Path, compiler: str) -> None:
    includes = (build / "stage1_headers.hpp.includes").read_text()
    assert "nlohmann/" not in includes and "warning:" not in includes
    for root in ("core/contracts", "core/graph"):
        for header in (ENGINE / root).glob("*.hpp"):
            assert f"{root}/{header.name}" in includes
    command = [compiler, "-std=c++23", "-fsyntax-only", "-I", ENGINE,
               "-include", build / "stage1_headers.hpp", "-x", "c++", "-"]
    negative = '''#include "core/contracts/json.hpp"
using namespace prologue;
void test(JsonDocument & owner) {
    root_view(JsonDocument{std::move(owner)});
    root_view(*JsonDocument::parse("null"));
}
'''
    failure = subprocess.run([*command, "-H"], input=negative,
                             capture_output=True, text=True, check=False)
    assert "nlohmann/" not in failure.stderr
    errors = [line for line in failure.stderr.splitlines() if "error:" in line]
    assert failure.returncode and len(errors) == 2 and all("use of deleted function" in line for line in errors), errors

def codec_vectors(build: Path) -> None:
    schema_contract()
    observation_expressions()
    pipeline_slot_lifecycle()
    native_snapshot()
    contracts = build / "stage1_contracts_test"
    blueprint = (ROOT / "docs/multi-agent-worflow-20261130/global-blueprint.md").read_text()
    vectors = re.findall(r"^\| `([^`]+)` \| `([^`]+)` \| `([a-f0-9]{64})` \|$", blueprint, re.M)
    assert len(vectors) == 5
    release = dict(zip(
        ("capture_ids", "structure_id", "performance_id", "sglang_contract_digest",
         "cost_families_digest", "engine_binary_digest", "abi_revision"),
        [["1" * 64, "2" * 64], *[str(n) * 64 for n in range(3, 8)], "r2-fixture"],
        strict=True,
    ))
    seeded_codec(contracts, release)
    assert len(b"prologue.release.v2:" + canonical_utf8(release)) == 637
    assert content_id(DigestDomain.RELEASE, release) == FINGERPRINT
    wrong_domain = hashlib.sha256(b"prologue.manifest.v2:" + canonical_utf8(release)).hexdigest()
    assert wrong_domain == "bf4a0f93f33f710a84e827a4807f976960706b45fb814d8aedf7a2961be96fec"
    manifests = [{}, None, [], "test", {"x": 0}, {"kind": ""}, {"kind": 0}, release,
                 {"kind": "stage1", "version": 2}]
    for manifest in manifests[:-1]:
        rejects(content_id, DigestDomain.MANIFEST, manifest)
    expected_manifest = content_id(DigestDomain.MANIFEST, manifests[-1])
    rows = subprocess.check_output([contracts, "manifest"],
                                   input="".join(encode_json(item) + "\n" for item in manifests), text=True)
    assert rows.splitlines() == ["ERROR"] * (len(manifests) - 1) + [expected_manifest]
    envelope = {"release_id": FINGERPRINT, "preimage": release}
    validate_release(envelope, release["capture_ids"])
    rejects(validate_release, envelope | {"release_id": wrong_domain}, release["capture_ids"])
    rejects(validate_release, envelope, release["capture_ids"][:1])
    rejects(validate_release, envelope | {"capture_ids": release["capture_ids"]}, release["capture_ids"])
    releases = [{"release": envelope, "captures": release["capture_ids"]}]
    releases.extend([{"release": envelope | {"release_id": wrong_domain}, "captures": release["capture_ids"]},
                     {"release": envelope, "captures": release["capture_ids"][:1]}])
    for extra in ({"kind": "release"}, {"post_release_receipt": {"release_id": FINGERPRINT}}):
        rejects(content_id, DigestDomain.RELEASE, release | extra)
        releases.append({"release": envelope | {"preimage": release | extra}, "captures": release["capture_ids"]})
    checked = subprocess.check_output([contracts, "release"],
                                      input="".join(encode_json(case) + "\n" for case in releases), text=True)
    assert checked.splitlines() == ["valid", "invalid", "invalid", "invalid", "invalid"]
    random_values = random.Random(20261201).randbytes(96 * 8)
    cases = [-0.0, 0.0, 1.0, 1e16, float(2**63), 5e-324, sys.float_info.max]
    cases += [value for (value,) in struct.iter_unpack(">d", random_values) if math.isfinite(value)]
    inputs = [raw for raw, _, _ in vectors] + [encode_json(release)] + [repr(value) for value in cases]
    invalid = ['{"x":0,"\\u0078":1}', '"\\u0000"', '"\\ud800"', "9223372036854775808", "1e-999", "1e309", "NaN"]
    invalid += ["[" * 130 + "0" + "]" * 130]
    for raw in invalid:
        rejects(decode_json, raw)
    lines = subprocess.check_output([contracts, "codec"], input="\n".join(inputs + invalid) + "\n", text=True)
    rows = lines.splitlines()
    for row, (raw, canonical, digest) in zip(rows[:5], vectors, strict=True):
        cpp, wire, template_id, _ = row.split("\t")
        assert cpp == canonical and template_id == digest
        assert content_id(DigestDomain.TEMPLATE, decode_json(raw)) == digest
        assert decode_json(wire) == decode_json(raw)
    assert rows[5].split("\t")[3] == FINGERPRINT
    for row, value in zip(rows[6:6 + len(cases)], cases, strict=True):
        cpp, wire, *_ = row.split("\t")
        assert cpp == rational_oracle(value) == canonical_utf8(value).decode()
        decoded = decode_json(wire)
        assert type(decoded) is float and struct.pack(">d", decoded) == struct.pack(">d", value)
    assert rows[-len(invalid):] == ["ERROR"] * len(invalid)
    rejects(decode_json, b"0 " * 9, limit=16)
    assert decode_json("9007199254740993") == 9007199254740993
    assert canonical_utf8({"é": "中", "a": 1.0}) == '{"a":1,"é":"中"}'.encode()

    controls = "".join(map(chr, range(1, 32))) + '"\\'
    values = [{chr(code): chr(code)} for code in range(1, 32)] + [controls, {controls: controls}, "\x0e"]
    encoded = b"".join(encode_json(item).encode() + b"\n" for item in values)
    rows = subprocess.check_output([contracts, "codec"], input=encoded).splitlines()
    for raw, row in zip(values, rows, strict=True):
        canonical, wire, digest, _ = row.split(b"\t")
        assert decode_json(wire) == raw and canonical == canonical_utf8(raw)
        assert digest.decode() == content_id(DigestDomain.TEMPLATE, raw)
    assert rows[-1].split(b"\t")[0] == b'"\\u000e"'
    assert rows[-1].split(b"\t")[2].decode() == hashlib.sha256(b'prologue.template.v2:"\\u000e"').hexdigest()
    invalid_strings = [b'"\xff"', b'{"\xff":0}', b'{"\\u0000":0}', b'"\\u0000"']
    for raw in invalid_strings:
        rejects(decode_json, raw)
    for raw in ("a\x00b", {chr(0): 0}, "\ud800", {"\ud800": 0}):
        rejects(canonical_utf8, raw)
    assert subprocess.check_output([contracts, "codec"], input=b"\n".join(invalid_strings) + b"\n").splitlines() == [
        b"ERROR"
    ] * len(invalid_strings)

    vectors_sha = ["", "abc", *["a" * size for size in (55, 56, 63, 64, 65, 1024, 1_000_000)]]
    hashes = subprocess.check_output([contracts, "sha"], input="\n".join(vectors_sha) + "\n", text=True).splitlines()
    assert hashes == [hashlib.sha256(raw.encode()).hexdigest() for raw in vectors_sha]
    with TemporaryDirectory() as directory:
        parent = Path(directory)
        path = parent / "publish.json"
        write_json(path, {"x": 1}, replace=False)
        write_json(path, {"x": 1}, replace=False)
        rejects(write_json, path, {"x": 2}, replace=False)
        link = parent / "link.json"
        link.symlink_to(path)
        rejects(write_json, link, {"x": 1}, replace=False)
        assert read_json(path) == {"x": 1}
    print("31 control bytes in keys/values, UTF-8/NUL negatives, five template vectors, Fraction/SHA, "
          "manifest kind and release-domain/link/field/capture negatives passed")


def graph_trace(build, compiler):
    from prologue.verification.engine import TraceReader

    subprocess.run([build / "stage1_contracts_test"], check=True)
    with TemporaryDirectory() as directory:
        path = Path(directory)
        names = ("source.json", "graph.json", "timing.json", "trace.jsonl", "result.json")
        source, graph, timing, trace, result = (path / filename for filename in names)
        write_json(source, observation())
        runner = NativeEngineRunner(build / "prologue", 5)
        runner.run_model("project", graph, source)
        document = read_json(graph)
        assert len(document["work"]) == 1
        document["work"][0]["repeat_count"] = 2
        write_json(graph, document)
        write_json(timing, {"work_ns": [20], "initial_inputs": "ready", "boundaries": []})
        runner.run_model("execute", result, graph, timing, options=("--trace", trace))
        assert read_json(result)["completed_ns"] == 20
        rows = list(TraceReader(trace))
        assert rows[-1] == {"kind": "end"}
        [work] = rows[0]["work_ns"]
        assert work == 20
        value = rows[0]["graph"]["scopes"][1]["work"]["context"]
        assert math.copysign(1, value["source"]) == -1 and value["raw"] == {"context_ref": 99}

        graph_body = read_json(graph)
        ids = {event["id"]: 150 - event["id"] * 7 for event in graph_body["events"]}
        for event in graph_body["events"]:
            event["id"] = ids[event["id"]]
        for piece in graph_body["work"]:
            for side in ("start", "finish"):
                piece[side] = ids[piece[side]]
        for scope in graph_body["scopes"]:
            for port in scope["ports"]:
                port["event"] = ids[port["event"]]
        write_json(graph, graph_body)
        write_json(timing, {"work_ns": [20], "initial_inputs": "ready",
                            "boundaries": [{"event": ids[1], "begin_ns": 20, "end_ns": 20}]})
        permuted_output = path / "permuted-result.json"
        runner.run_model("execute", permuted_output, graph, timing)
        assert read_json(permuted_output)["completed_ns"] == 20

        def run_records(records):
            trace.write_text("".join(encode_json(record) + "\n" for record in records))
            return list(TraceReader(trace))

        end = {"kind": "end"}
        first = {"kind": "context_def", "id": 0, "generation": 0, "value": 123}
        retire = {"kind": "context_retire", "generation": 0}
        second = first | {"id": 1, "generation": 1, "value": -1}
        graph_row = {"kind": "graph", "graph": {"scopes": [{"work": {"context": {"x": {"context_ref": 1}}}}]}}
        decoded = run_records([first, retire, second, graph_row, end])[0]
        assert decoded["graph"]["scopes"][0]["work"]["context"]["x"] == -1
        retired = deepcopy(graph_row)
        retired["graph"]["scopes"][0]["work"]["context"]["x"]["context_ref"] = 0
        for records in ([first, first, end], [first, retire, retired, end], [graph_row, end], [end, end],
                        [{"kind": "unknown"}, end],
                        [first], [first, retire, first | {"generation": 1}, end]):
            rejects(run_records, records)
        graph_row["graph"]["scopes"][0]["work"]["context"]["x"] = 0
        rejects(run_records, [first, graph_row, end])
        with ThreadPoolExecutor(max_workers=2) as workers:
            (path / "layout-cases").mkdir()
            layout = workers.submit(layout_cases, build, path / "layout-cases")
            coarsening = workers.submit(project_coarsening, build, path)
            (path / "serving").mkdir()
            serving_fixture(build, path / "serving")
            layout.result()
            coarsening.result()


def layout_cases(build, path):
    from prologue.verification.core.action_order import ActionBoundaries
    from prologue.verification.core.graph_contents import GraphContents
    from prologue.verification.engine import CausalIndex, TraceReader
    from prologue.verification.structure.execution_inputs import NativeInputs

    runner = NativeEngineRunner(build / "prologue", 8)
    local = NativeEngineRunner(build / "prologue_local_graphs", 5, tool="prologue_local_graphs")
    source, graph_file, timing, output = (path / filename for filename in
                                          ("observation.json", "graph.json", "timing.json", "rejected.json"))
    write_json(source, observation())
    runner.run_model("project", graph_file, source)
    base = read_json(graph_file)
    normal = deepcopy(base)
    normal["work"][0]["repeat_count"] = 1

    def signatures(graph):
        contents = GraphContents(graph)
        return contents.snapshot(1, "g"), CausalIndex.observed(graph).signature(ActionBoundaries(contents, 1))

    snapshot, order = signatures(base)
    explicit_snapshot, explicit_order = signatures(normal)
    assert not list(GraphContents.differences(snapshot, explicit_snapshot))
    assert not list(order.differences(explicit_order))
    for count in (2, 3):
        normal["work"][0]["repeat_count"] = count
        edited_snapshot, edited_order = signatures(normal)
        assert list(GraphContents.differences(snapshot, edited_snapshot))
        assert list(order.differences(edited_order))

    lanes = deepcopy(base)
    lanes["resources"].append({"id": 1, "kind": "service", "role": "fixture", "rank": 0,
                                "identity": "service", "serial": False})
    ports = lanes["scopes"][1]["ports"]
    for event, label in ((2, "left"), (3, "right")):
        lanes["events"].append({"id": event, "scope": 1, "resource": 1})
        ports.append(ports[0] | {"event": event, "name": label})
        lanes["edges"].append({"source": event, "target": 1, "kind": "control"})

    for scope, site, event in ((2, "alpha-child", 2), (3, "beta-child", 3)):
        lanes["scopes"].append(lanes["scopes"][0] | {
            "id": scope, "parent": 1, "site": site,
            "ports": [ports[0] | {"event": event, "name": "child.anchor"}],
        })
        lanes["events"][event]["scope"] = scope

    def check_layout(label, graph, ids, root):
        write_json(graph_file, graph)
        layout_file, result, trace = (
            path / f"{label}-{suffix}" for suffix in ("layout.json", "result.json", "trace.jsonl")
        )
        runner.run_model("action-layouts", layout_file, graph_file)
        published = read_json(layout_file)
        assert set(published) == {str(root)}
        layout = published[str(root)]
        bindings = {row["event_slot"]: row["event_id"] for row in layout["event_bindings"]}
        assert set(bindings.values()) == set(ids.values())
        contents = GraphContents(graph)
        for port in layout["identity"]["ports"]:
            if port["scope_slot"] == 0:
                assert bindings[port["event_slot"]] == contents.boundary_event(
                    root, {"port": port["name"], "direction": port["direction"]})
            else:
                site = layout["identity"]["scopes"][port["scope_slot"]]["site"]
                assert bindings[port["event_slot"]] == next(
                    scope["ports"][0]["event"] for scope in graph["scopes"] if scope["site"] == site
                )
        write_json(timing, {"initial_inputs": "ready", "work_ns": [10],
                            "boundaries": [{"event": ids[event], "begin_ns": value, "end_ns": value}
                                           for event, value in ((2, 4), (3, 7))]})
        runner.run_model("execute", result, graph_file, timing, options=("--trace", trace))
        rows = list(TraceReader(trace))
        native = dict(zip(sorted(ids.values()), rows[0]["event_ids"], strict=True))
        completed = {row["event"]: row["time_ns"] for row in rows if row["kind"] == "completion"}
        at = {port["name"]: completed[native[bindings[port["event_slot"]]]]
              for port in layout["identity"]["ports"] if port["scope_slot"] == 0}
        assert at == {"call.enter": 0, "call.return": 10, "left": 4, "right": 7}
        if root == 5:
            fixture = path / "sparse-inputs"
            fixture.mkdir()
            write_json(fixture / "0-layouts.json", published)
            times = {ids[event]: timestamp for event, timestamp in enumerate((0, 10, 4, 7))}
            graph_with_evidence = graph | {"evidence": {"clock": "monotonic_raw_ns", "events": [
                {"event_id": event, "time_ns": ns} for event, ns in times.items()
            ]}}
            source = GraphContents(graph_with_evidence)
            scope = source.scope_by_id[root]
            identities = {root: {"action": scope["role"], "parameters": {}, "work": scope["work"]}}
            case = SimpleNamespace(groups={0: "worker"}, sources={0: (source, {}, identities)},
                                   clocks={0: SimpleNamespace(window=lambda event: [times[event]] * 2)},
                                   measured_service_pairs=lambda *_: {(10, 11)})
            inputs = NativeInputs(None, None, fixture, fixture)
            inputs.actions(case, 0, SimpleNamespace(timestamp=lambda rank, event: times[event]), 0)
            [(_, record, _)] = inputs.steps["worker"]
            assert record["source"] == {"scope": 5} and dict(record["endpoints"]) == times
        return layout

    first = check_layout("canonical", lanes, {i: i for i in range(4)}, 1)
    ids = {0: 10, 1: 11, 2: 200, 3: 100}
    scopes = {0: 17, 1: 5, 2: 3, 3: 2}
    resources = {0: 20, 1: 10}
    sparse = deepcopy(lanes)
    for event in sparse["events"]:
        event.update(id=ids[event["id"]], scope=scopes[event["scope"]], resource=resources[event["resource"]])
    for lane in sparse["resources"]:
        lane["id"] = resources[lane["id"]]
    for scope in sparse["scopes"]:
        scope.update(id=scopes[scope["id"]], parent=scopes[scope["parent"]] if scope["parent"] is not None else None)
        scope["ports"].reverse()
        for port in scope["ports"]:
            port["event"] = ids[port["event"]]
    for work in sparse["work"]:
        work.update(scope=scopes[work["scope"]], resource=resources[work["resource"]],
                    start=ids[work["start"]], finish=ids[work["finish"]])
    for edge in sparse["edges"]:
        edge.update(source=ids[edge["source"]], target=ids[edge["target"]])
    for field in ("events", "edges", "scopes", "resources", "work"):
        sparse[field].reverse()
    second = check_layout("sparse-permuted", sparse, ids, 5)
    assert second["layout_id"] == first["layout_id"] and second["identity"] == first["identity"]
    assert not list(GraphContents.differences(GraphContents(lanes).snapshot(1, "g"),
                                             GraphContents(sparse).snapshot(5, "g")))
    sibling_semantics(runner, path, base)
    nested_layout_case(runner, path, base)

    # Same shape and site, different action occurrence in the same native window.
    twice = observation()
    repeated_scope = deepcopy(twice["scopes"][1])
    repeated_scope["id"] = 2
    for port in repeated_scope["ports"]:
        port["at"] = {"span": 1, "order": port["at"]["order"] + 20}
    twice["scopes"].append(repeated_scope)
    twice["spans"].append(twice["spans"][0] | {"id": 1, "scope": 2, "begin": 20, "end": 30})
    write_json(source, twice)
    runner.run_model("project", path / "twice.json", source)
    runner.run_model("action-layouts", path / "twice-layout.json", path / "twice.json")
    left, right = read_json(path / "twice-layout.json").values()
    assert left["action_id"] != right["action_id"] and left["layout_id"] == right["layout_id"]
    assert "action_id" not in left["identity"]

    # The same slot name under two separate semantic owners grants different permissions.
    stateful = observation()
    stateful["scopes"].append(stateful["scopes"][1] | {"id": 2, "parent": 1, "role": "child", "ports": []})
    for scope, access in ((1, "read"), (2, "write")):
        stateful["scopes"][scope]["kv_accesses"] = [
            {"space": "kv", "pool": "local", "layer": 0, "access": access,
             "slice": {"token_bytes": 16, "begin": 0, "end": 16}, "regions": [],
             "start": {"span": 0, "order": 0}, "finish": {"span": 0, "order": 10}},
        ]
        stateful["scopes"][scope]["state_slots"] = [
            {"owner_scope": scope, "state_domain": "local", "slot_name": "kv:0", "permissions": [access]},
        ]
    stateful["spans"].append(stateful["spans"][0] | {"id": 1, "scope": 2, "begin": 2, "end": 8})
    child = stateful["scopes"][2]["kv_accesses"][0]
    child.update(start={"span": 1, "order": 2}, finish={"span": 1, "order": 8})
    write_json(source, stateful)
    runner.run_model("project", path / "state.json", source)
    runner.run_model("action-layouts", path / "state-layout.json", path / "state.json")
    declarations = read_json(path / "state-layout.json")["1"]["identity"]["state_slots"]
    assert {(row["owner_scope"], row["slot_name"], tuple(row["permissions"])) for row in declarations} == {
        (0, "kv:0", ("read",)), (1, "kv:0", ("write",)),
    }
    for permissions in ([], ["read"]):
        denied = deepcopy(stateful)
        if permissions:
            denied["scopes"][2]["state_slots"][0]["permissions"] = permissions
        else:
            denied["scopes"][2]["state_slots"] = []
        write_json(source, denied)
        failed_command(runner, "project", output, source, code="invalid_reference")
    edited = read_json(path / "state.json")
    edited["scopes"][2].pop("state_slots")
    write_json(graph_file, edited)
    failed_command(runner, "action-layouts", output, graph_file, code="invalid_reference")

    # Timing and graph parsing reject migrated fields and mistyped counts before publishing anything.
    for key in ("parts", "parts_ns", "secondary_coarsening"):
        bad = deepcopy(base)
        bad["work"][0][key] = []
        write_json(graph_file, bad)
        write_json(timing, {"initial_inputs": "ready", "work_ns": [10]})
        failed_command(runner, "execute", output, graph_file, timing)
        write_json(graph_file, base)
        write_json(timing, {"initial_inputs": "ready", "work_ns": [10], key: []})
        failed_command(runner, "execute", output, graph_file, timing)
        bad_source = observation()
        bad_source["spans"][0][key] = []
        write_json(source, bad_source)
        failed_command(runner, "project", output, source)

    for count in (0, True, False, 1.0, 1.5):
        bad = deepcopy(base)
        bad["work"][0]["repeat_count"] = count
        write_json(graph_file, bad)
        write_json(timing, {"initial_inputs": "ready", "work_ns": [10]})
        failed_command(runner, "execute", output, graph_file, timing)
        bad_source = observation()
        bad_source["spans"][0]["repeat_count"] = count
        write_json(source, bad_source)
        failed_command(runner, "project", output, source)

    maximum = (1 << 63) - 1
    two_works = observation()
    two_works["spans"].append(two_works["spans"][0] | {"id": 1, "begin": 5})
    two_works["spans"][0]["end"] = 5
    two_works["scopes"][1]["ports"][-1]["at"]["span"] = 1
    two_works["spans"][1]["work_point"] = {"operation": "other", "dtype": "uint8", "shape": []}
    write_json(source, two_works)
    runner.run_model("project", path / "two-works.json", source)
    write_json(timing, {"initial_inputs": "ready", "work_ns": [1, 1],
                        "boundaries": [{"event": 0, "begin_ns": maximum - 1, "end_ns": maximum - 1}]})
    assert failed_command(runner, "execute", output, path / "two-works.json", timing, code="overflow",
                          options=("--trace", path / "rejected.jsonl"))["pointer"]
    plan = path / "plan.json"
    write_json(plan, {"releases_ns": [maximum - 1, 0], "dependencies": [], "work": [[0, 1, 0]]})
    write_json(timing, {"overflow": [2]})
    assert failed_command(runner, "replay", output, plan, timing, code="overflow")["pointer"]

    for operation in ("floor_div", "mod", "mul"):
        for divisor in ((-1, 0) if operation != "mul" else (2,)):
            lhs = -maximum - 1 if operation != "mul" else maximum
            expected_code = "overflow" if divisor else "invalid_value"
            bad = deepcopy(base)
            bad["work"][0].update(kind="transfer", copy={
                "operand": "input", "caller": "fixture", "implementation": "fixture", "direction": "host_to_device",
                "element_bytes": 1, "tensor": {"dtype": "uint8", "shape": [[operation, lhs, divisor]]},
            })
            write_json(graph_file, bad)
            assert failed_command(local, "actions", output, graph_file, code=expected_code)["pointer"]
    print("layout sparse/permutation/name swaps, scope permissions and ActionId, repeat parity, closed graph/timing, "
          "checked execute/replay/local arithmetic and no outputs")


def sibling_semantics(runner, path, base):
    from prologue.verification.core.graph_contents import GraphContents

    siblings = deepcopy(base)
    siblings["scopes"].extend(
        siblings["scopes"][0] | {"id": scope, "parent": 1, "role": "child", "site": "same-site"}
        for scope in (2, 3)
    )

    def permute(graph):
        other = deepcopy(graph)
        ids = {event["id"]: 10 * (7 - event["id"]) for event in graph["events"]}
        for scope in other["scopes"]:
            if scope["id"] in (2, 3):
                scope["id"] = 5 - scope["id"]
            for declaration in scope.get("state_slots", []):
                declaration["owner_scope"] = scope["id"]
            for port in scope["ports"]:
                port["event"] = ids[port["event"]]
            scope["kv_accesses"].reverse()
        for event in other["events"]:
            event["id"] = ids[event["id"]]
        for edge in other["edges"]:
            edge.update(source=ids[edge["source"]], target=ids[edge["target"]])
        for interval in other["work"] + [access for scope in other["scopes"] for access in scope["kv_accesses"]]:
            interval.update(start=ids[interval["start"]], finish=ids[interval["finish"]])
        for field in ("scopes", "events", "edges", "work", "resources"):
            other[field].reverse()
        return other, ids

    def layout(label, graph):
        source, output = path / f"{label}-graph.json", path / f"{label}-layout.json"
        write_json(source, graph)
        runner.run_model("action-layouts", output, source)
        row = read_json(output)["1"]
        bindings = {item["event_slot"]: item["event_id"] for item in row["event_bindings"]}
        assert set(bindings.values()) == {event["id"] for event in graph["events"]}
        root_ports = {port["name"]: port["event"] for scope in graph["scopes"] if scope["id"] == 1
                      for port in scope["ports"]}
        for port in row["identity"]["ports"]:
            if port["scope_slot"] == 0:
                assert bindings[port["event_slot"]] == root_ports[port["name"]]
        return row, bindings

    def same_layout(label, graph):
        other, ids = permute(graph)
        first, first_bindings = layout(label, graph)
        second, second_bindings = layout(f"{label}-permuted", other)
        assert first["layout_id"] == second["layout_id"] and first["identity"] == second["identity"]
        assert second_bindings == {slot: ids[event] for slot, event in first_bindings.items()}
        return first, first_bindings

    parameters = deepcopy(siblings)
    for scope in parameters["scopes"][2:]:
        scope["parameters"] = {"tokens": scope["id"]}
    assert not list(GraphContents.differences(GraphContents(parameters).snapshot(1, "g"),
                                             GraphContents(permute(parameters)[0]).snapshot(1, "g")))

    aliases = deepcopy(siblings)
    aliases["resources"].append(aliases["resources"][0] | {"id": 1, "identity": "host.1"})
    for scope, resource in zip(aliases["scopes"][2:], (0, 1), strict=True):
        event = scope["id"]
        scope["ports"] = [aliases["scopes"][1]["ports"][0] | {"name": "anchor", "event": event}]
        aliases["events"].append({"id": event, "scope": 1, "resource": resource})
    assert not list(GraphContents.differences(GraphContents(aliases).snapshot(1, "g"),
                                             GraphContents(permute(aliases)[0]).snapshot(1, "g")))

    for scope, (slot, mode) in zip(siblings["scopes"][2:], (("kv:0", "read"), ("kv:1", "write")), strict=True):
        scope["state_slots"] = [
            {"owner_scope": scope["id"], "state_domain": "local", "slot_name": slot, "permissions": [mode]},
        ]
    declarations, _ = same_layout("sibling-state-slots", siblings)
    assert {(slot["slot_name"], tuple(slot["permissions"])) for slot in declarations["identity"]["state_slots"]} == {
        ("kv:0", ("read",)), ("kv:1", ("write",)),
    }

    siblings["events"].extend({"id": event, "scope": 1, "resource": 0} for event in (2, 3, 4, 5))
    siblings["work"][0]["start"] = 5
    siblings["edges"].extend({"source": start, "target": finish, "kind": "order"}
                             for start, finish in ((0, 2), (2, 3), (3, 4), (4, 5)))
    pairings = (((2, 4), (3, 5)), ((2, 5), (3, 4)))
    for scope, pairs in zip(siblings["scopes"][2:], pairings, strict=True):
        scope["state_slots"][0].update(slot_name="kv:0", permissions=["read"])
        scope["kv_accesses"] = [
            {"space": "kv", "pool": "local", "layer": 0, "access": "read",
             "slice": {"token_bytes": 16, "begin": 0, "end": 16}, "regions": [], "start": start, "finish": finish}
            for start, finish in pairs
        ]
    paired, bindings = same_layout("sibling-state-pairs", siblings)
    realized = {}
    for row in paired["identity"]["state_accesses"]:
        realized.setdefault(row["state_slot"]["owner_scope"], set()).add(
            (bindings[row["start_event_slot"]], bindings[row["finish_event_slot"]]))
    assert {frozenset(pairs) for pairs in realized.values()} == {frozenset(pairs) for pairs in pairings}
    siblings["scopes"][3]["kv_accesses"] = deepcopy(siblings["scopes"][2]["kv_accesses"])
    altered, _ = layout("sibling-state-pairs-altered", siblings)
    assert paired["layout_id"] != altered["layout_id"]
    print(f"same-site parameter, alias and binding checks passed; declarations {declarations['layout_id']}, "
          f"paired accesses {paired['layout_id']}, altered pairings {altered['layout_id']}")


def nested_layout_case(runner, path, base):
    from prologue.verification.core.graph_contents import GraphContents
    from prologue.verification.structure.execution_inputs import NativeInputs

    graph = deepcopy(base)
    parent = graph["scopes"][1]
    child = deepcopy(parent)
    child.update(id=2, parent=1, role="output_prepare", site="nested-action", bindings={"action": True})
    for port in child["ports"]:
        port["event"] += 2
    graph["scopes"].append(child)
    graph["events"].extend([{"id": event, "scope": 2, "resource": 0} for event in (2, 3)])
    graph["work"].append(graph["work"][0] | {"id": 1, "scope": 2, "start": 2, "finish": 3})
    graph["edges"].append({"source": 1, "target": 2, "kind": "order"})
    body, output = path / "nested-graph.json", path / "0-layouts.json"
    write_json(body, graph)
    runner.run_model("action-layouts", output, body)
    layouts = read_json(output)
    assert set(layouts) == {"1", "2"}
    assert all(len(layout["identity"]["work"]) == 1 for layout in layouts.values())

    combined = layouts["1"]["nested_layout"]
    identity = combined["identity"]
    assert combined["layout_id"] == content_id(DigestDomain.LAYOUT, identity)
    assert identity["actions"] == [
        {"action_kind": parent["role"], "action_slot": 0},
        {"action_kind": child["role"], "action_slot": 1, "parent_action_slot": 0},
    ]
    for field in ("scopes", "events", "ports", "work"):
        assert {row["owner_action_slot"] for row in identity[field]} == {0, 1}
    bindings = NativeInputs.layout_events(combined)
    event_owners = {bindings[row["event_slot"]]: row["owner_action_slot"] for row in identity["events"]}
    assert event_owners == {0: 0, 1: 0, 2: 1, 3: 1}
    assert (1, 2, "order") in {
        (bindings[edge["from_slot"]], bindings[edge["to_slot"]], edge["relation"]) for edge in identity["relations"]
    }

    times = {0: 0, 1: 10, 2: 20, 3: 30}
    graph["evidence"] = {"clock": "monotonic_raw_ns", "events": [
        {"event_id": event, "time_ns": ns} for event, ns in times.items()
    ]}
    identities = {scope["id"]: {"action": scope["role"], "parameters": {}, "work": scope["work"]}
                  for scope in (parent, child)}
    source = GraphContents(graph)
    services = {(0, 1), (2, 3)}
    case = SimpleNamespace(groups={0: "worker"}, sources={0: (source, {}, identities)},
                           clocks={0: SimpleNamespace(window=lambda event: [times[event]] * 2)},
                           measured_service_pairs=lambda *_: services)
    realization = SimpleNamespace(timestamp=lambda rank, event: times[event])
    inputs = NativeInputs(None, None, path, path)
    inputs.actions(case, 0, realization, 0)
    assert [(record["source"]["scope"], record["endpoints"]) for _, record, _ in inputs.steps["worker"]] == [
        (1, [[0, 0], [1, 10]]), (2, [[2, 20], [3, 30]]),
    ]
    assert inputs.counts["measured_work"] == 2
    layouts["1"]["action_id"] = "0" * 64
    write_json(output, layouts)
    changed = NativeInputs(None, None, path, path)
    changed.actions(case, 0, realization, 0)
    assert changed.layout_values.values == inputs.layout_values.values
    layouts["1"]["event_bindings"] = layouts["2"]["event_bindings"]
    write_json(output, layouts)
    rejects(changed.actions, case, 0, realization, 0)

    graph.pop("evidence")
    graph["edges"].append({"source": 1, "target": 2, "kind": "control"})
    write_json(body, graph)
    failure = failed_command(runner, "action-layouts", path / "uncuttable-layout.json", body, code="invalid_reference")
    assert failure["pointer"] == "/actions" and "nested action cut" in failure["detail"]
    print("nested owners and cross-action Order preserved, work counted once, illegal overlap rejected")


def project_coarsening(build, path):
    from prologue.verification.core.source import SourceEvidence

    binary = build / "prologue"

    def coordinates(facts):
        for identity, span in enumerate(facts["spans"]):
            span["id"] = identity
        events = {(span["resource"], span[field]) for span in facts["spans"] for field in ("begin", "end")}
        anchors = [edge[side] for edge in facts["dependencies"] for side in ("source", "target")]
        anchors.extend(port["at"] for scope in facts["scopes"] for port in scope["ports"])
        events.update((facts["spans"][at["span"]]["resource"], at["order"]) for at in anchors)
        events = sorted(events)
        facts["measurements"] = {"clock": "monotonic_raw_ns", "window_ns": [0, 1000],
                                 "coordinates": [{"resource": lane, "order": event, "time_ns": event}
                                                 for lane, event in events]}
        return facts

    def projected(name, facts):
        source, output = path / f"{name}-native.json", path / f"{name}-graph.json"
        write_json(source, coordinates(facts))
        subprocess.run([binary, "project", source, output, "--evidence"], timeout=3, check=True)
        result = read_json(output)
        SourceEvidence(facts, result, None, set()).validate_mapping()
        return result

    def host_work(second, *, same_point=True, state=False):
        facts = observation()
        facts["scopes"][1]["ports"][-1]["at"] = {"span": 1, "order": second + 10}
        span = facts["spans"][0]
        span["work_point"] = {"operation": "fixture_host", "dtype": "uint8", "shape": []}
        peer = deepcopy(span) | {"id": 1, "begin": second, "end": second + 10}
        if not same_point:
            facts["scopes"].append(facts["scopes"][1] | {"id": 2, "ports": [], "parameters": {"tokens": 2}})
            peer["scope"] = 2
            facts["scopes"][1]["ports"].pop()
        facts["spans"].append(peer)
        if state:
            facts["dependencies"].append({"source": {"span": 0, "order": 0},
                                          "target": {"span": 1, "order": 10}, "kind": "state"})
        return facts

    collapsed = projected("host-repeat", host_work(10))
    [repeat] = collapsed["work"]
    assert repeat["repeat_count"] == 2
    assert collapsed["evidence"]["work"][0]["rule"] == "host_repeat"

    missing_point = host_work(10)
    for span in missing_point["spans"]:
        span["work_point"] = None
    assert [work.get("repeat_count", 1) for work in projected("null-host-point", missing_point)["work"]] == [1, 1]
    rejects(SourceEvidence(missing_point, collapsed, None, set()).validate_mapping)
    for span in missing_point["spans"]:
        del span["work_point"]
    assert len(projected("missing-host-point", missing_point)["work"]) == 2

    protected = host_work(10)
    protected["scopes"][1]["ports"].append(
        protected["scopes"][1]["ports"][0] | {"name": "protected", "at": {"span": 0, "order": 10}}
    )
    forged_joint = projected("retained-host-seam", protected)
    left, right = forged_joint["work"]
    forged_joint["work"] = [left | {"finish": right["finish"], "repeat_count": 2}]
    first, second = forged_joint["evidence"]["work"]
    forged_joint["evidence"]["work"] = [first | {
        "rule": "host_repeat", "repeat_count": 2, "ranges": first["ranges"] + second["ranges"],
    }]
    try:
        SourceEvidence(protected, forged_joint, None, set()).validate_mapping()
    except ValueError as error:
        assert "retained native coordinate" in str(error)
    else:
        raise AssertionError("accepted forged repeat across retained port at order 10")

    signed_zero = host_work(10)
    for span, offset in zip(signed_zero["spans"], (-0.0, 0.0), strict=True):
        span["work_point"]["attributes"] = {"offset": offset}
    [work] = projected("signed-zero-point", signed_zero)["work"]
    assert work["repeat_count"] == 2

    primitive = observation()
    primitive["spans"].append({"id": 1, "scope": 1, "resource": 0, "begin": 5, "end": 5, "kind": "boundary"})
    closed = projected("host-primitive", primitive)
    assert len(closed["work"]) == 1 and closed["work"][0].get("repeat_count", 1) == 1
    assert closed["evidence"]["work"][0]["rule"] == "host_primitive"
    restored = host_work(10)
    restored["spans"].append({"id": 2, "scope": 1, "resource": 0, "begin": 5, "end": 5, "kind": "boundary"})
    repeated = projected("restored-whole-repeat", restored)
    proof, = repeated["evidence"]["work"]
    assert proof["repeat_count"] == 2 and whole_span_ranges(proof["ranges"], 2) == [(0, 10), (10, 20)]
    gap = projected("dequeue-gap", host_work(20))
    assert len(gap["work"]) == 2 and any(edge["kind"] == "order" for edge in gap["edges"])
    for name, facts in (("state-cut", host_work(10, state=True)), ("different-point", host_work(10, same_point=False))):
        assert len(projected(name, facts)["work"]) == 2

    def device_work(releases, *, cross_cut=False, repeated_submission=False):
        facts = observation()
        facts["scopes"][1]["ports"] = []
        facts["resources"].append({"id": 1, "kind": "stream", "role": "compute", "identity": "stream",
                                   "rank": 0, "serial": True, "observed": True, "payload": [[0, len(releases) * 10]]})
        host_coordinates = sorted(set(releases))
        facts["spans"] = [{"scope": 1, "resource": 0, "kind": "host", "begin": begin, "end": end}
                          for begin, end in zip(host_coordinates, host_coordinates[1:], strict=False)]
        if not facts["spans"]:
            facts["spans"].append({"scope": 1, "resource": 0, "kind": "boundary", "begin": 0, "end": 0})
        first = len(facts["spans"])
        facts["spans"].extend({"scope": 1, "resource": 1, "kind": "device", "begin": n * 10, "end": (n + 1) * 10,
                               "work_point": {"operation": "fixture_kernel", "dtype": "float32", "shape": [1]}}
                              for n in range(len(releases)))
        for index, release in enumerate(releases):
            if index and release == releases[index - 1] and not repeated_submission:
                continue
            span = min(host_coordinates.index(release), first - 1)
            facts["dependencies"].append({"source": {"span": span, "order": release},
                                          "target": {"span": first + index, "order": index * 10},
                                          "kind": "submission"})
        if cross_cut:
            facts["resources"].append({"id": 2, "kind": "stream", "role": "other", "identity": "other",
                                       "rank": 0, "serial": True, "observed": True, "payload": [[0, 1]]})
            target = len(facts["spans"])
            other = deepcopy(facts["scopes"][1])
            other.update(id=2, ports=[], site="other-action")
            facts["scopes"].append(other)
            facts["spans"].append({"scope": 2, "resource": 2, "kind": "device", "begin": 0, "end": 1})
            facts["dependencies"].append({"source": {"span": first, "order": 10},
                                          "target": {"span": target, "order": 0}, "kind": "submission"})
        return facts

    merged = projected("same-release", device_work([0, 0], repeated_submission=True))
    [work] = merged["work"]
    assert work["repeat_count"] == 2 and merged["evidence"]["work"][0]["rule"] == "stream_repeat"

    def timed(name, facts, ns, expected):
        result = projected(name, facts)
        assert len(result["work"]) == len(ns)
        timing, output = path / f"{name}-timing.json", path / f"{name}-result.json"
        write_json(timing, {"initial_inputs": "ready", "work_ns": ns})
        subprocess.run([binary, "execute", path / f"{name}-graph.json", timing, output], timeout=3, check=True)
        assert read_json(output)["completed_ns"] == expected

    timed("same-release-timing", device_work([0, 0]), [12], 12)
    asynchronous = device_work([0, 5])
    asynchronous["dependencies"].append({"source": {"span": 0, "order": 0},
                                          "target": {"span": 0, "order": 5}, "kind": "submission"})
    timed("shared-ancestor-different-release", asynchronous, [5, 2, 10], 15)
    timed("F04", device_work([0, 20, 21]), [20, 1, 1, 1, 100], 121)
    timed("F04-counterexample", device_work([0, 0, 0]), [102], 102)
    f05 = projected("F05", device_work([0, 0], cross_cut=True))
    first, second, other = f05["work"]
    cut = first["finish"]
    assert cut == second["start"] and f05["evidence"]["events"][cut]["order"] == 10
    assert {"source": cut, "target": other["start"], "kind": "submission"} in f05["edges"]
    assert other["scope"] != first["scope"] and all(row.get("repeat_count", 1) == 1 for row in f05["work"])

    for side, order in ((0, 5), (1, 15)):
        for cut_kind in ("port", "state"):
            facts = host_work(10)
            anchor = {"span": side, "order": order}
            if cut_kind == "port":
                facts["scopes"][1]["ports"].append(facts["scopes"][1]["ports"][0] | {"name": "cut", "at": anchor})
            else:
                facts["dependencies"].append({"source": {"span": 0, "order": 0}, "target": anchor, "kind": "state"})
            partial = projected(f"host-{cut_kind}-{side}", facts)
            assert len(partial["work"]) == 3 and all(piece.get("repeat_count", 1) == 1 for piece in partial["work"])
            if side == 1:
                forged = deepcopy(partial)
                left, right = forged["work"][:2]
                left.update(finish=right["finish"], repeat_count=2)
                proof, second_proof = forged["evidence"]["work"][:2]
                proof.update(rule="host_repeat", repeat_count=2, ranges=proof["ranges"] + second_proof["ranges"])
                del forged["work"][1], forged["evidence"]["work"][1]
                forged["work"][1]["id"] = forged["evidence"]["work"][1]["work_id"] = 1
                rejects(SourceEvidence(facts, forged, None, set()).validate_mapping)
                rejects(whole_span_ranges, proof["ranges"], 2)
                proof["ranges"][1]["span_end"] = 15
                rejects(SourceEvidence(facts, forged, None, set()).validate_mapping)

    facts = device_work([0, 0])
    facts["dependencies"].append({"source": {"span": 0, "order": 0},
                                  "target": {"span": 2, "order": 15}, "kind": "submission"})
    cut_stream = projected("stream-protected-submission", facts)
    assert len(cut_stream["work"]) == 3 and all(piece.get("repeat_count", 1) == 1 for piece in cut_stream["work"])
    changed = device_work([0, 0])
    changed["spans"][-1]["work_point"]["shape"] = [2]
    assert len(projected("different-device-point", changed)["work"]) == 2
    forged = deepcopy(merged)
    proof = forged["evidence"]["work"][0]["ranges"]
    proof[1]["begin"] = proof[1]["span_begin"] = 9
    rejects(whole_span_ranges, proof, 2)
    observed = coordinates(device_work([0, 0], repeated_submission=True))
    rejects(SourceEvidence(observed, forged, None, set()).validate_mapping)
    facts = device_work([0, 0])
    facts["dependencies"].clear()
    missing = projected("missing-device-release", facts)
    assert len(missing["work"]) == 2
    rejects(SourceEvidence(facts, merged, None, set()).validate_mapping)
    write_json(path / "permuted.json", {
        key: list(reversed(values)) if key in {"resources", "scopes", "spans"} else values
        for key, values in coordinates(host_work(10)).items()
    })
    subprocess.run([binary, "project", path / "permuted.json", path / "permuted-graph.json", "--evidence"],
                   timeout=3, check=True)
    assert read_json(path / "permuted-graph.json") == collapsed
    print("null Host points and forged retained seam rejected, same-span restoration and signed-zero points verified; "
          "shared ancestor with distinct releases stayed separate; same-release 12 ns, F04 121/102 ns, F05 edge kept")


def control_peer(listener, native_action, *, batch=False, failed=False):
    with listener.accept()[0] as connection, connection.makefile("rwb") as stream:
        connection.settimeout(5)

        def expect(kind):
            row = decode_json(stream.readline())
            assert row["kind"] == kind, row
            return row

        def send(row):
            stream.write((encode_json(row) + "\n").encode())
            stream.flush()

        def call(identity, kind, **fields):
            assert expect("turn")["next"]
            send({"kind": "call", "id": identity, "message": {"kind": kind, "group": "instance/0", **fields}})

        expect("source")
        expect("configure")
        assert expect("turn")["next"]
        send({"kind": "call", "message": {"kind": "ready"}})
        call(0, "idle", waiting=True)
        assert expect("turn")["reply"] == 0
        send({"kind": "call", "id": 1, "message": {
            "kind": "input", "group": "instance/0", "waiting": False, "in_flow": False,
            "context": {"phase": "fixture"}, "poll_deadline_ns": None,
        }})
        turn = expect("turn")
        assert turn["reply"] == 1 and turn["result"]["arrivals"] == [0]
        sequence = native_action if isinstance(native_action, list) else [native_action]
        for position, action in enumerate(sequence):
            call_id = position + 2
            outputs = ([{"request": 0, "finished": True, "emits_output": False}]
                       if position + 1 == len(sequence) else [])
            send({"kind": "call", "id": call_id,
                  "message": {"kind": "action", "group": "instance/0", **action, "outputs": outputs},
                  "waiting": True})
            if failed:
                expect("reset")
                send({"kind": "reset_done"})
                expect("close")
                return
            assert expect("turn")["reply"] == call_id
        idle = len(sequence) + 2
        send({"kind": "call", "id": idle, "message": {"kind": "idle", "group": "instance/0", "waiting": True}})
        assert expect("turn")["reply"] == idle
        send({"kind": "call", "id": idle + 1, "message": {"kind": "idle", "group": "instance/0", "waiting": True},
              "waiting": True})
        expect("shutdown")
        call(idle + 2, "stopped")
        if batch:
            expect("reset")
            send({"kind": "reset_done"})
            expect("close")


def serving_fixture(build, path, *, host=False):
    from prologue.host.acquisition.production import CaptureProduction
    from prologue.host.libraries.release import TemplateCatalog, template_projection
    from prologue.verification.engine import TraceReader
    from prologue.verification.structure.execution_inputs import NativeInputs

    facts = observation()
    first = facts["spans"][0]
    first["end"] = 5
    first["work_point"] = {"operation": "fixture_host", "dtype": "uint8", "shape": []}
    facts["spans"].append(first | {"begin": 5, "end": 10, "id": 1})
    facts["scopes"][1]["ports"][-1]["at"]["span"] = 1
    prefix = path / "template"
    prefix.mkdir()
    names = ("native.json", "projected.json", "layouts.json", "actions.json",
             "task.json", "timing-inputs.json", "result.json", "served.jsonl")
    source, graph, layouts, actions, task, timing, result, trace = (path / name for name in names)
    write_json(source, facts)
    runner = NativeEngineRunner(build / "prologue", 15)
    runner.run_model("project", graph, source)
    runner.run_model("action-layouts", layouts, graph)
    production = CaptureProduction.__new__(CaptureProduction)
    production.ranks = [0]
    production.output = path / "production"
    production.inputs = {}
    production.sampling_input = None
    production.arguments = SimpleNamespace(product="templates")
    production.output.mkdir()
    production.prepare()
    library = production.output / "work/0-templates.json"
    runner.run_model("templates", library, graph)
    linked, inputs = path / "linked", production.output / "inputs/templates.json"
    assert read_json(inputs) == [str(library.absolute())]
    runner.run_model("link-templates", linked, inputs)
    assert (linked / "0.json").is_file()

    local = NativeEngineRunner(build / "prologue_local_graphs", 5, tool="prologue_local_graphs")
    local.run_model("actions", actions, graph)
    extracted = read_json(actions)["actions"][0]
    expanded = path / "expanded.jsonl"
    local.run_model("expand", expanded, inputs, actions)
    # The production command expands exactly one native action.
    records = [decode_json(line) for line in expanded.read_bytes().splitlines()]
    assert records[-1]["built"] == 1
    inputs_with_failure = path / "invalid-local-actions.json"
    bad = deepcopy(extracted)
    bad["work"]["members"] = {}
    write_json(inputs_with_failure, read_json(actions) | {"actions": [bad, extracted]})
    partial = path / "partial-local-graphs.jsonl"
    expansion_status = subprocess.run(
        [local.binary, "expand", inputs, inputs_with_failure, partial], check=False, timeout=4,
    )
    assert expansion_status.returncode == 1
    first, second, summary = (decode_json(row) for row in partial.read_bytes().splitlines())
    assert "error" in first and "graph" in second
    assert summary == {"kind": "local_summary", "attempted": 2, "built": 1}

    native_action = {key: extracted[key] for key in ("action", "condition", "parameters", "work")}
    header = template_projection(read_json(library))
    definition = next(item for item in header["definitions"] if item["work"])
    assert definition["work"][0]["repeat_count"] == 2
    points, costs = path / "points.json", path / "costs.json"
    domain = header["domain"]
    write_json(points, [{"domain": domain, "definitions": [definition],
                         "points": [[0, 0, {"phase": "", "axes": {}}]]}])
    model = {"family": "bounded_curve", "definition": 0, "interval": 0, "phase": "",
             "bounds": {}, "axis": None, "knots": [[0, 10]]}
    write_json(costs, {"domains": [{"domain": domain, "definitions": [definition], "models": [model]}]})
    evaluated = path / "estimates.json"
    runner.run_model("cost-points", evaluated, points, costs)
    assert read_json(evaluated) == [[["covered", 20]]]
    invalid_body = path / "invalid-template.json"
    invalid_inputs = path / "invalid-inputs.json"
    write_json(invalid_inputs, [str(invalid_body)])
    for field, value in [("parts", []), ("parts_ns", []), ("secondary_coarsening", False),
                         *[("repeat_count", count) for count in (0, True, False, 1.0, 1.5)]]:
        invalid = deepcopy(definition)
        invalid["work"][0][field] = value
        write_json(invalid_body, header | {"definitions": [*header["definitions"], invalid]})
        failed_command(runner, "link-templates", path / "bad-linked", invalid_inputs)
        write_json(points, [{"domain": domain, "definitions": [invalid], "points": []}])
        failed_command(runner, "cost-points", path / "bad-estimate.json", points, costs)
    write_json(points, [{"domain": domain, "definitions": [definition], "points": []}])
    runner.run_model("cost-points", path / "empty-estimates.json", points, costs)
    assert read_json(path / "empty-estimates.json") == [[]]
    write_json(points, [{"domain": domain, "definitions": [definition],
                         "points": [[0, 0, {"phase": "", "axes": {}}]]}])
    model["knots"] = [[0, (1 << 63) - 1]]
    write_json(costs, {"domains": [{"domain": domain, "definitions": [definition], "models": [model]}]})
    overflow = path / "overflow.json"
    with runner.start("cost-points", points, costs, overflow, stderr=subprocess.PIPE) as process:
        _, diagnostic = process.communicate(timeout=3)
        assert process.returncode and decode_json(diagnostic)["code"] == "overflow"
    assert not overflow.exists()
    TemplateCatalog.write_shard(prefix, "0.json", header)
    environment = facts["environment"]
    serving_task = {
        "template_sources": [{key: header[key] for key in ("domain", "local_domain", "resources")}],
        "instances": [{
            "id": "instance", "mode": "none", "expert_routes": [],
            "control": {"mixed_batches": False, "disable_radix_cache": True,
                        "moe_a2a_backend": "none", "deepep_mode": "none"},
            "settings": {"max_running_requests": 1, "max_total_tokens": 4, "page_size": 1,
                         "max_prefill_tokens": 4, "prefill_chunk_tokens": 0},
            "participants": [{"id": "instance/0", "template": 0, "rank": 0, "environment": environment}],
        }],
        "workload": {"prefixes": {}, "requests": [{"id": "request", "arrival_ns": 0,
                                                 "prompt_tokens": 1, "output_tokens": 1}]},
    }
    write_json(task, serving_task)
    extractor = NativeInputs(None, None, path)
    no_callers = {"callers": [], "continuation": None, "observation_context": None}
    context = native_action["work"]["context"]
    action_identity = {"action": extracted["action"], "parameters": {}, "work": no_callers | {
        "members": [], "context": context,
    }}
    expected_layout = read_json(layouts)["1"]
    # The raw single-thread source has exactly one closed run from orders 0 to 10.
    begin, end = 0, 1
    native_times = {begin: facts["spans"][0]["begin"], end: facts["spans"][1]["end"]}
    assert expected_layout["event_bindings"] == [{"event_slot": 0, "event_id": begin},
                                                  {"event_slot": 1, "event_id": end}]
    [work] = expected_layout["identity"]["work"]
    assert (work["start_event_slot"], work["finish_event_slot"], work["physical_work"]["repeat_count"]) == (0, 1, 2)
    clock = SimpleNamespace(window=lambda event: [native_times[event]] * 2)
    realization = SimpleNamespace(timestamp=lambda rank, event: native_times[event])
    evidence = SimpleNamespace(clocks={0: clock})
    action_record = {"operation": "action", "identity": extractor.contexts.encode(action_identity),
                     "source": {"scope": 1}}
    extractor.layout_conditions(action_record, expected_layout, evidence, 0, 1, realization, 0, {(begin, end)})
    assert action_record["endpoints"] == [[0, 0], [1, 10]] and action_record["services"] == [[0, 1]]
    input_identity = {"instance": "instance", "context": {"phase": "fixture"}, "received": []}
    input_record = {"operation": "input", "identity": extractor.contexts.encode(input_identity),
                    "source": {"read": 0}, "window": {"begin_ns": 0, "end_ns": 0}}
    measured = {"context_values": extractor.contexts.values, "layouts": extractor.layout_values.values,
                "actors": {"instance/0": {"steps": [input_record, action_record]}},
                "ingress": None, "notifications": [], "transfers": []}
    write_json(timing, measured)
    address = path / "control.sock"
    with socket.socket(socket.AF_UNIX) as listener, ThreadPoolExecutor(max_workers=1) as pool:
        listener.bind(str(address))
        listener.listen(1)
        listener.settimeout(5)
        peer = pool.submit(control_peer, listener, native_action)
        runner.run_model("serve", result, prefix, task, options=("--control-socket", address,
                                                               "--execution-inputs", timing, "--trace", trace))
        peer.result()
    assert read_json(result)["actions"] == {native_action["action"]: 1}
    rows = list(TraceReader(trace))
    assert next(row for row in rows if row["kind"] == "graph")["work_ns"] == [10]

    model["knots"] = [[0, 6]]
    write_json(costs, {"domains": [{"domain": domain, "definitions": [definition], "models": [model]}]})
    phases = [
        {str(index): index for index in range(4094)},
        {"new-a": 5000, "new-b": 5001, "new-c": 5002},
    ]
    modeled_actions = [native_action | {"work": native_action["work"] | {"context": phase}} for phase in phases]
    modeled, modeled_trace = path / "modeled.json", path / "modeled.jsonl"
    address.unlink()
    with socket.socket(socket.AF_UNIX) as listener, ThreadPoolExecutor(max_workers=1) as pool:
        listener.bind(str(address))
        listener.listen(1)
        listener.settimeout(5)
        peer = pool.submit(control_peer, listener, modeled_actions)
        runner.run_model("serve", modeled, prefix, task,
                         options=("--control-socket", address, "--costs", costs, "--trace", modeled_trace))
        peer.result()
    assert read_json(modeled)["completed_ns"] == 24
    modeled_rows = list(TraceReader(modeled_trace))
    assert [row["work_ns"] for row in modeled_rows if row["kind"] == "graph"] == [[12], [12]]
    assert b'{"generation":0,"kind":"context_retire"}' in modeled_trace.read_bytes()
    state_slot = {"owner_scope": 0, "state_domain": "local", "slot_name": "kv:1"}
    access = {"state_slot": state_slot, "kind": "write", "permission": "write",
              "start_event_slot": 0, "finish_event_slot": 1}
    original = measured["layouts"][0]["identity"]
    missing_slot = original | {"state_accesses": [access]}
    readonly = missing_slot | {"state_slots": [state_slot | {"permissions": ["read"]}]}
    for invalid in (missing_slot, readonly):
        digest = content_id(DigestDomain.LAYOUT, invalid)
        write_json(timing, measured | {"layouts": [{"identity": invalid, "layout_id": digest}]})
        address.unlink()
        rejected = path / "rejected.json"
        with socket.socket(socket.AF_UNIX) as listener:
            listener.bind(str(address))
            listener.listen(1)
            with runner.start("serve", prefix, task, rejected, "--control-socket", address,
                              "--execution-inputs", timing, stderr=subprocess.PIPE) as process:
                _, diagnostic = process.communicate(timeout=3)
                assert process.returncode and decode_json(diagnostic)["code"] == "invalid_reference"
        assert not rejected.exists()

    address.unlink()
    jobs = path / "jobs"
    (jobs / "0").mkdir(parents=True)
    (jobs / "1").mkdir()
    task_body = serving_task | {"given_work_ns": 5}
    task_body.pop("template_sources")
    write_json(jobs / "0/task.json", task_body)
    write_json(task, serving_task | {"given_work_ns": 5})
    with socket.socket(socket.AF_UNIX) as listener, ThreadPoolExecutor(max_workers=1) as pool:
        listener.bind(str(address))
        listener.listen(1)
        listener.settimeout(5)
        peer = pool.submit(control_peer, listener, native_action, batch=True)
        command = ("serve-batch", prefix, task, jobs, "--control-socket", address)
        with runner.start(*command, stdin=subprocess.PIPE, stdout=subprocess.PIPE) as process:
            output, _ = process.communicate(b"0\n", timeout=5)
            assert process.returncode == 0 and decode_json(output)["status"] == "complete"
        peer.result()
    assert read_json(jobs / "0/result.json")["completed_ns"] == 10
    if not host:
        failed_jobs = path / "failed-jobs"
        (failed_jobs / "0").mkdir(parents=True)
        write_json(failed_jobs / "0/task.json", task_body | {"given_work_ns": (1 << 63) - 1})
        failing_command = ("serve-batch", prefix, task, failed_jobs, "--control-socket", address)
        address.unlink()
        with socket.socket(socket.AF_UNIX) as listener, ThreadPoolExecutor(max_workers=1) as pool:
            listener.bind(str(address))
            listener.listen(1)
            listener.settimeout(3)
            peer = pool.submit(control_peer, listener, native_action, batch=True, failed=True)
            with runner.start(*failing_command, stdin=subprocess.PIPE, stdout=subprocess.PIPE) as process:
                output, _ = process.communicate(b"0\n", timeout=3)
                status = decode_json(output)
                assert process.returncode == 0 and status["error"]["code"] == "overflow" and status["error"]["pointer"]
            peer.result()
        assert {item.name for item in (failed_jobs / "0").iterdir()} == {"task.json"}
        print("template and unreferenced cost schema negatives, 2 × INT64_MAX cost/batch errors, "
              "10 + 10 = 20 ns, measured 10 ns, UDS serve and serve-batch")
    if host:
        print("project, action-layouts, templates, link-templates, local actions and expand, "
              "measured and modeled UDS serve, serve-batch")


def stubborn(binary, *, grace, leader_exits=False, interrupted=False):
    with TemporaryDirectory() as directory:
        path = Path(directory)
        script = path / "helper"
        script.write_text(f"""#!{sys.executable}
import os, signal, sys
if sys.argv[1] == "--version-json":
    print('{{"binary":"prologue","abi_revision":1,"contract_revision":2,"build":"fixture"}}')
    raise SystemExit
assert not os.path.exists("/proc/self/fd/" + sys.argv[3])
signal.signal(signal.SIGTERM, signal.SIG_IGN)
child = os.fork()
if child:
    with open(sys.argv[1], "w") as out:
        out.write(str(child))
    if {leader_exits!r}:
        raise SystemExit
while True:
    signal.pause()
""")
        script.chmod(0o500)
        descriptor = os.open(binary, os.O_RDONLY)
        os.set_inheritable(descriptor, True)
        ready = path / "ready"
        try:
            runner = NativeEngineRunner(script, 10, grace=grace)
            killpg = os.killpg
            sleep = time.sleep
            killed = []
            interrupt_grace = False

            def observe_signal(pgid, signal_number):
                if leader_exits and signal_number == signal.SIGKILL:
                    leader_stat = (Path("/proc") / str(pgid) / "stat").read_text()
                    assert leader_stat.rsplit(")", 1)[1].split()[0] == "Z"
                    killed.append(pgid)
                killpg(pgid, signal_number)

            def interrupt_sleep(delay):
                if interrupt_grace:
                    raise KeyboardInterrupt("grace loop")
                sleep(delay)

            with (
                patch("prologue.host.runtime.native.os.killpg", side_effect=observe_signal),
                patch("prologue.host.runtime.native.time.sleep", side_effect=interrupt_sleep),
            ):
                try:
                    with runner.start(ready, "unused", descriptor) as process:
                        deadline = time.monotonic() + 2
                        while (not ready.is_file() or not ready.stat().st_size) and time.monotonic() < deadline:
                            time.sleep(0.005)
                        child = int(ready.read_text())
                        if leader_exits:
                            assert process.wait(timeout=2) == process.poll() == 0
                        started = time.monotonic()
                        interrupt_grace = interrupted
                except KeyboardInterrupt as error:
                    assert interrupted and str(error) == "grace loop"
                else:
                    assert not interrupted
            if leader_exits:
                assert killed == [process.pid]
            elapsed = time.monotonic() - started
            if interrupted:
                assert elapsed < grace, elapsed
            else:
                assert grace <= elapsed < grace + 1.5, elapsed
            assert process.returncode == (0 if leader_exits else -signal.SIGKILL)
            for pid in (process.pid, child):
                assert not (Path("/proc") / str(pid)).exists()
            print(f"stubborn process group reaped after {elapsed:.3f}s, "
                  f"leader exited early={leader_exits}, grace interrupted={interrupted}")
        finally:
            os.close(descriptor)


def receipt_runner(path, binaries):
    receipt = path / "engine-receipt.json"
    write_json(receipt, {"binaries": binaries})
    with patch.dict(os.environ, {"PROLOGUE_BUILD_RECEIPT": str(receipt)}):
        for tool, record in binaries.items():
            runner = NativeEngineRunner(None, 5, tool=tool)
            assert runner.binary == Path(record["path"]) and runner.sha256 == record["sha256"]
            with patch.object(runner, "_version", wraps=runner._version) as probe:
                for _ in range(2):
                    with runner.start("--version-json", stdout=subprocess.PIPE) as process:
                        assert decode_json(process.stdout.read()) == record["version"]
                assert probe.call_count == 1
            with runner._slot() as pinned:
                assert pinned.parent.parent == runner.binary.parent
                assert pinned.stat().st_ino == runner.binary.stat().st_ino
            assert not pinned.exists()
            with patch("prologue.host.runtime.native.os.link", side_effect=OSError(errno.EXDEV, "cross-device")):
                with runner._slot() as copied:
                    assert copied.stat().st_ino != runner.binary.stat().st_ino
                    assert hashlib.sha256(copied.read_bytes()).hexdigest() == record["sha256"]
                assert not copied.exists()
        local = binaries["prologue_local_graphs"]
        invalid = [local | {"sha256": "0" * 64},
                   local | {"version": local["version"] | {"build": "different"}},
                   local | {"version": local["version"] | {"abi_revision": 1.0}},
                   local | {"version": local["version"] | {"extra": "unknown"}}]
        for record in invalid:
            write_json(receipt, {"binaries": binaries | {"prologue_local_graphs": record}})
            rejects(lambda: NativeEngineRunner(None, 5, tool="prologue_local_graphs").run("--version-json"))


def runtime_lifecycle(path):
    from prologue.host.workflow.prediction import PredictionPeers

    limit = Mock()
    peers = PredictionPeers(None, [], [], "owned", path, path, limit, 102, False, 2)
    peers.core = object()
    peers.control = object()
    peers.control_deadline = 109
    limit.wait.side_effect = [12, 0]
    try:
        peers.wait()
    except RuntimeError as failure:
        assert "core exited with 12" in str(failure)
    else:
        raise AssertionError("early core failure was discarded")
    assert [call.args for call in limit.wait.call_args_list] == [(peers.core, 102), (peers.control, 109)]

    peers.control = Mock()
    peers.control.poll.return_value = 125
    limit.wait.side_effect = subprocess.TimeoutExpired("core", 1)
    with (
        patch.object(docker.subprocess, "check_output", side_effect=["owned\n", "owned\n"]) as ps,
        patch.object(docker.subprocess, "run", return_value=SimpleNamespace(returncode=0)) as command,
    ):
        calls = Mock()
        calls.attach_mock(ps, "ps")
        calls.attach_mock(command, "command")
        try:
            try:
                peers.wait()
            finally:
                peers.close()
        except subprocess.TimeoutExpired:
            pass
        else:
            raise AssertionError("core timeout was discarded")
        assert [(call.args[0], call.kwargs["timeout"]) for call in calls.mock_calls] == [
            (["docker", "ps", "--format", "{{.Names}}"], docker.COMMAND_TIMEOUT),
            (["docker", "stop", "--time", "7", "owned"], 7 + docker.COMMAND_TIMEOUT),
            (["docker", "ps", "--all", "--format", "{{.Names}}"], docker.COMMAND_TIMEOUT),
            (["docker", "rm", "--force", "owned"], docker.COMMAND_TIMEOUT),
        ]
        peers.control.kill.assert_not_called()

    okay = SimpleNamespace(returncode=0)
    failed = SimpleNamespace(returncode=1, stderr="daemon did not stop container")
    for listings, results, expected_error in (
        (["owned\n", "owned\n", ""], [failed, okay], subprocess.TimeoutExpired),
        (["owned\n", "owned\n", "owned\n", "owned\n"], [failed, failed, okay], RuntimeError),
        (["", "owned\n"], [okay], subprocess.TimeoutExpired),
        (["owned\n", "", ""], [failed], subprocess.TimeoutExpired),
    ):
        peers.control.reset_mock()
        with (
            patch.object(docker.subprocess, "check_output", side_effect=listings) as ps,
            patch.object(docker.subprocess, "run", side_effect=results) as command,
        ):
            try:
                try:
                    peers.wait()
                finally:
                    peers.close()
            except expected_error as error:
                if expected_error is RuntimeError:
                    assert "owned" in str(error) and failed.stderr in str(error)
            else:
                raise AssertionError("cleanup discarded the expected error")
            expected_commands = []
            if listings[0]:
                expected_commands.extend([(["docker", "stop", "--time", "7", "owned"], 7 + docker.COMMAND_TIMEOUT)]
                                         * (2 if listings[1] else 1))
            if listings[-1]:
                expected_commands.append((["docker", "rm", "--force", "owned"], docker.COMMAND_TIMEOUT))
            assert [(call.args[0], call.kwargs["timeout"]) for call in command.call_args_list] == expected_commands
            assert ps.call_count == len(listings)
            assert ps.call_args.args[0] == ["docker", "ps", "--all", "--format", "{{.Names}}"]
            peers.control.wait.assert_called_once_with()
            peers.control.kill.assert_not_called()
    print("attach rc=125 and core timeout: transient stop retried, persistent stop diagnosed then force-removed, "
          "exited containers skipped or cleared without extra wait")

    cancelled = Event()
    running = Mock()
    running.poll.side_effect = [None, None]
    limit.reset_mock()
    limit.wait.side_effect = CancelledError()
    with (
        patch.object(docker, "start_container", return_value=running),
        patch.object(docker, "OwnedContainers") as owned,
    ):
        try:
            docker.run_container("owned", limit, None, 1, cancelled=cancelled)
        except CancelledError:
            pass
        else:
            raise AssertionError("container cancellation ignored")
        owned.assert_called_once_with(["owned"])
        owned.return_value.stop.assert_called_once_with()
        assert running.wait.call_args_list[0].kwargs["timeout"] == docker.OUTPUT_FLUSH
        running.kill.assert_called_once_with()

    program = path / "docker"
    program.write_text(f"""#!{sys.executable}
import os, sys, time
if sys.argv[1] == "ps" and os.environ["HANG"] != "ps":
    print("owned")
else:
    time.sleep(1)
""")
    program.chmod(0o500)
    for operation in ("ps", "rm"):
        with (
            patch.dict(os.environ, {"PATH": str(path), "HANG": operation}),
            patch.object(docker, "COMMAND_TIMEOUT", 0.06),
        ):
            begin = time.monotonic()
            try:
                docker.OwnedContainers(["owned"]).close()
            except subprocess.TimeoutExpired as error:
                assert error.cmd[1] == operation and time.monotonic() - begin < 0.8
            else:
                raise AssertionError(f"unresponsive docker {operation} exceeded its wait budget")
    print("core early exit awaited control, cancelled control flushed before kill, and docker ps/rm bounded")


def container_grace(path):
    from prologue.host.acquisition.production import CaptureProduction

    path.mkdir(parents=True, exist_ok=True)
    name = "prologue-stage1-cpu-" + uuid4().hex
    attempt = CaptureProduction.__new__(CaptureProduction)
    attempt.capture = path
    attempt.output = path
    attempt.inputs = {"images": {"source": "prologue-modeling:ubuntu24.04"}}
    # A TERM handler keeps the container alive for almost the entire five-second grace.
    script = """trap 'sleep 4.65; printf "flushed after TERM\n"; exit 0' TERM
printf 'started\n'
while :; do sleep 0.1; done"""
    with (path / "container-grace.log").open("w+") as log:
        try:
            startup = time.monotonic()
            time.sleep(0.35)
            attempt.create(name, "source", ["bash", "-c", script], log, 0.20)
            created = time.monotonic()
            code = docker.run_container(name, OperationLimit(), log, 0.20)
            stopped = time.monotonic()
            log.seek(0)
            flushed = log.read()
            assert created - startup >= 0.35 and stopped - created >= 4.65, (startup, created, stopped)
            assert code == 124 and "started" in flushed and "flushed after TERM" in flushed, (code, flushed)
            print(f"CPU Docker create {created - startup:.3f}s, attach/run {stopped - created:.3f}s, exit={code}")
            print(flushed.strip())
        finally:
            docker.OwnedContainers([name]).close()
    assert not docker.OwnedContainers([name]).remaining()


def native_runner(build, compiler):
    with TemporaryDirectory(dir=build) as directory:
        publication_recovery(Path(directory))
    binary = build / "prologue"
    local = build / "prologue_local_graphs"
    binaries = {}
    for name in (binary, local):
        elf = subprocess.check_output(
            ["readelf", "-h", "-l", "-d", "-V", name], env=os.environ | {"LC_ALL": "C"}, text=True,
        )
        assert "AArch64" in elf and "INTERP" not in elf and "NEEDED" not in elf
        assert not re.search(r"libcrypto|libstdc\+\+\.so|libgcc_s\.so", elf)
        runner = NativeEngineRunner(name, 5, tool=name.name)
        with runner.start("--version-json", stdout=subprocess.PIPE) as process:
            version = decode_json(process.stdout.read())
        assert version["binary"] == name.name and process.returncode == 0
        rejects(NativeEngineRunner, name, 5, expected_sha256="0" * 64)
        binaries[name.name] = {"path": str(name.resolve()), "sha256": runner.sha256, "version": version}
    with TemporaryDirectory() as directory:
        path = Path(directory)
        receipt_runner(path, binaries)
        runtime_lifecycle(path)
        link = path / "prologue"
        os.link(binary, link)
        runner = NativeEngineRunner(link, 5)
        link.unlink()
        link.symlink_to(binary)
        rejects(runner.run, "--version-json")
        names = ("source.json", "graph.json", "layouts.json", "actions.json")
        source, graph, layouts, actions = (path / name for name in names)
        write_json(source, observation())
        runner = NativeEngineRunner(binary, 5)
        runner.run_model("project", graph, source)
        runner.run_model("project", graph, source)
        for destination in (path / "conflict.json", path / "link.json"):
            if destination.name == "conflict.json":
                write_json(destination, {})
            else:
                destination.symlink_to(graph)
            with runner.start("project", source, destination, stderr=subprocess.PIPE) as process:
                _, diagnostic = process.communicate(timeout=3)
                assert process.returncode and decode_json(diagnostic)["code"] == "conflict"
        runner.run_model("action-layouts", layouts, graph)
        assert read_json(layouts)["1"]["event_bindings"]
        local_runner = NativeEngineRunner(local, 5, tool=local.name)
        local_runner.run_model("actions", actions, graph)
        assert len(read_json(actions)["actions"]) == 1
    stubborn(binary, grace=0.15, leader_exits=True)
    stubborn(binary, grace=5.0, leader_exits=True, interrupted=True)
    process = Mock(pid=42, returncode=0)
    process.poll.return_value = 0
    no_child = ChildProcessError(errno.ECHILD, "no child processes")
    with (
        patch("prologue.host.runtime.native.os.waitid") as waitid,
        patch("prologue.host.runtime.native.os.killpg") as killpg,
        patch("prologue.host.runtime.native._group_children", return_value=False),
        patch("prologue.host.runtime.native.os.waitpid", side_effect=[no_child, (43, 0), no_child]) as waitpid,
    ):
        reap_process_group(process)
        waitid.assert_called_once_with(os.P_PID, 42, os.WEXITED | os.WNOWAIT | os.WNOHANG)
        killpg.assert_called_once_with(42, signal.SIGTERM)
        assert [call.args for call in waitpid.call_args_list] == [(42, 0), (-42, 0), (-42, 0)]
    print("final leader ECHILD tolerated, descendants drained, and no subsequent group signal sent")


if __name__ == "__main__":
    suite, build_dir, cxx = sys.argv[1:]
    if suite == "host_smoke":
        with TemporaryDirectory(prefix="s1-", dir=build_dir) as directory:
            serving_fixture(Path(build_dir), Path(directory), host=True)
        raise SystemExit
    if suite == "container_grace":
        with TemporaryDirectory(prefix="container-grace-", dir=build_dir) as directory:
            container_grace(Path(directory) / "output")
        raise SystemExit
    if suite == "stubborn":
        stubborn(Path(build_dir) / "prologue", grace=float(cxx))
        raise SystemExit
    suites = {"codec_digest": codec_digest, "graph_trace": graph_trace, "native_runner": native_runner}
    suites[suite](Path(build_dir), cxx)
