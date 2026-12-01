"""Strict JSON decoding, canonical digests and atomic publication."""

import json
import math
import os
import shutil
import stat
import tempfile
from collections.abc import Iterable, Iterator
from enum import Enum
from hashlib import sha256
from pathlib import Path
from types import MappingProxyType
from typing import Any

from prologue.common._canonical import I64_LIMIT
from prologue.common._canonical import MAX_JSON_BYTES as MAX_JSON_BYTES
from prologue.common._canonical import MAX_JSON_DEPTH as MAX_JSON_DEPTH
from prologue.common._canonical import MAX_JSON_NODES as MAX_JSON_NODES
from prologue.common._canonical import canonical_utf8 as canonical_utf8


class DigestDomain(Enum):
    TEMPLATE = "template"
    TEMPLATE_FRAME = "template-frame"
    INTERFACE = "interface"
    LAYOUT = "layout"
    ACTION = "action"
    PRIMITIVE = "primitive"
    WORK = "work"
    MANIFEST = "manifest"
    RELEASE = "release"
    BUILD_STEP = "build-step"
    SHARED = "shared"


def _integer(token: str) -> int:
    value = int(token)
    if not -I64_LIMIT <= value < I64_LIMIT:
        raise ValueError("JSON integer is outside int64")
    return value


def _real(token: str) -> float:
    value = float(token)
    if not math.isfinite(value):
        raise ValueError("nonfinite JSON number")
    if value == 0 and any(char in "123456789" for char in token.lower().partition("e")[0]):
        raise ValueError("nonzero JSON number underflow")
    return value


def _string(value: str) -> None:
    if "\0" in value:
        raise ValueError("NUL in JSON string")
    if not value.isascii():
        value.encode("utf-8", "strict")


def _pairs(entries: list[tuple[str, Any]]) -> dict[str, Any]:
    result = {}
    for key, value in entries:
        _string(key)
        if key in result:
            raise ValueError(f"duplicate JSON key {key!r}")
        result[key] = value
    return result


def _validate(value: Any) -> None:
    remaining = MAX_JSON_NODES

    def visit(item: Any, depth: int) -> None:
        nonlocal remaining
        remaining -= 1
        if depth > MAX_JSON_DEPTH or remaining < 0:
            raise ValueError("JSON exceeds depth or node budget")
        kind = type(item)
        if kind is str:
            _string(item)
        elif kind is int:
            if not -I64_LIMIT <= item < I64_LIMIT:
                raise ValueError("JSON integer is outside int64")
        elif item is None or kind is bool:
            return
        elif kind is dict or isinstance(item, dict):
            for key, child in item.items():
                if not isinstance(key, str):
                    raise ValueError("JSON object key must be a string")
                visit(key, depth + 1)
                visit(child, depth + 1)
        elif kind in (list, tuple) or isinstance(item, (list, tuple)):
            for child in item:
                visit(child, depth + 1)
        elif isinstance(item, float):
            if not math.isfinite(item):
                raise ValueError("nonfinite JSON number")
        elif isinstance(item, str):
            _string(item)
        elif issubclass(kind, int):
            if not -I64_LIMIT <= item < I64_LIMIT:
                raise ValueError("JSON integer is outside int64")
        else:
            raise TypeError(f"unsupported JSON type {kind.__name__}")

    visit(value, 0)


def decode_json(data: str | bytes | bytearray, *, limit: int = MAX_JSON_BYTES) -> Any:
    encoded = data.encode("utf-8") if isinstance(data, str) else data
    if len(encoded) > limit:
        raise ValueError("JSON exceeds byte budget")
    try:
        value = json.loads(encoded.decode("utf-8", "strict"), object_pairs_hook=_pairs,
                           parse_int=_integer, parse_float=_real, parse_constant=_real)
    except RecursionError as error:
        raise ValueError("JSON exceeds depth budget") from error
    _validate(value)
    return value


def encode_json(value: Any, *, indent: int | None = None) -> str:
    _validate(value)
    encoded = json.dumps(value, indent=indent, separators=(",", ":") if indent is None else None,
                         ensure_ascii=False, allow_nan=False)
    if len(encoded.encode("utf-8")) > MAX_JSON_BYTES:
        raise ValueError("JSON exceeds byte budget")
    return encoded


def read_json(path: Path) -> Any:
    with path.open("rb") as stream:
        return decode_json(stream.read(MAX_JSON_BYTES + 1))


def read_jsonl(path: Path) -> Iterator[Any]:
    with path.open("rb") as stream:
        while line := stream.readline(MAX_JSON_BYTES + 1):
            yield decode_json(line.removesuffix(b"\n"))


def discard_path(path: Path) -> None:
    if not path.is_symlink() and path.is_dir():
        shutil.rmtree(path)
    else:
        path.unlink(missing_ok=True)


_RELEASE_DIGESTS = {"structure_id", "performance_id", "sglang_contract_digest",
                    "cost_families_digest", "engine_binary_digest"}


def _valid_digest(value: object) -> bool:
    return isinstance(value, str) and len(value) == 64 and all(char in "0123456789abcdef" for char in value)


def _valid_release_preimage(value: object) -> bool:
    if not isinstance(value, dict) or value.keys() != _RELEASE_DIGESTS | {"abi_revision", "capture_ids"}:
        return False
    revision, captures = value["abi_revision"], value["capture_ids"]
    return (isinstance(revision, str) and bool(revision) and isinstance(captures, list)
            and all(_valid_digest(digest) for digest in captures) and captures == sorted(set(captures))
            and all(_valid_digest(value[name]) for name in _RELEASE_DIGESTS))


def content_id(domain: DigestDomain, value: Any) -> str:
    if not isinstance(domain, DigestDomain):
        raise TypeError("content_id requires a DigestDomain")
    if domain is DigestDomain.MANIFEST:
        kind = value.get("kind") if isinstance(value, (dict, MappingProxyType)) else None
        if not isinstance(kind, str) or not kind:
            raise ValueError("manifest requires a nonempty string kind")
    if domain is DigestDomain.RELEASE and not _valid_release_preimage(value):
        raise ValueError("invalid release digest preimage")
    return sha256(f"prologue.{domain.value}.v2:".encode("ascii") + canonical_utf8(value)).hexdigest()


def validate_release(release: object, capture_ids: Iterable[str]) -> None:
    if not isinstance(release, dict) or release.keys() != {"release_id", "preimage"}:
        raise ValueError("release requires release_id and preimage")
    preimage = release["preimage"]
    if content_id(DigestDomain.RELEASE, preimage) != release["release_id"]:
        raise ValueError("release digest mismatch")
    if preimage["capture_ids"] != list(capture_ids):
        raise ValueError("release capture closure differs")


def _verify_open_file(descriptor: int, contents: bytes, path: Path) -> None:
    with os.fdopen(descriptor, "rb") as existing:
        if not stat.S_ISREG(os.fstat(existing.fileno()).st_mode) or existing.read(len(contents) + 1) != contents:
            raise FileExistsError(f"publication content conflict at {path}")


def fsync_directory(path: Path) -> None:
    descriptor = os.open(path, os.O_RDONLY | os.O_DIRECTORY | os.O_CLOEXEC)
    try:
        os.fsync(descriptor)
    finally:
        os.close(descriptor)


def fsync_tree(root: Path) -> None:
    """Persist directory entries bottom-up after the staged files have been synced."""
    def fail(error: OSError) -> None:
        raise error

    for directory, _, _ in os.walk(root, topdown=False, onerror=fail):
        fsync_directory(Path(directory))
    fsync_directory(root.parent)


def write_json(path: Path, value: Any, *, indent: int | None = None, replace: bool = True) -> None:
    """Publish a complete document or leave the destination at its previous state."""

    contents = (encode_json(value, indent=indent) + "\n").encode("utf-8")
    if len(contents) > MAX_JSON_BYTES:
        raise ValueError("JSON document exceeds byte budget")
    path.parent.mkdir(parents=True, exist_ok=True)
    descriptor, name = tempfile.mkstemp(dir=path.parent, prefix=f".{path.name}.", suffix=".tmp")
    temporary = Path(name)
    try:
        with os.fdopen(descriptor, "w+b") as stream:
            stream.write(contents)
            stream.flush()
            stream.seek(0)
            if stream.read(len(contents) + 1) != contents:
                raise OSError(f"failed to verify publication at {temporary}")
            os.fsync(stream.fileno())
        if replace:
            temporary.replace(path)
        else:
            try:
                os.link(temporary, path)
            except FileExistsError:
                flags = os.O_RDONLY | os.O_NOFOLLOW | os.O_CLOEXEC | os.O_NONBLOCK
                try:
                    existing = os.open(path, flags)
                except OSError as error:
                    raise FileExistsError(f"publication path conflict at {path}") from error
                _verify_open_file(existing, contents, path)
        fsync_directory(path.parent)
    finally:
        temporary.unlink(missing_ok=True)
