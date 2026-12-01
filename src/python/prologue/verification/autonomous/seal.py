"""Bind an autonomous result to its input, placement and immutable release."""

from dataclasses import dataclass
from hashlib import sha256
from pathlib import Path
from typing import Literal

from prologue.common.io import DigestDomain, content_id, decode_json, read_json
from prologue.common.schema import NonEmptyStr, Sha256Hex, parse_as
from prologue.host.libraries.release import LibraryRelease
from prologue.host.runtime.workspace import file_digest


@dataclass(frozen=True, slots=True, kw_only=True)
class _Seal:
    input_sha256: Sha256Hex
    deployment_sha256: Sha256Hex
    release_id: NonEmptyStr
    release_sha256: Sha256Hex
    result: NonEmptyStr
    result_sha256: Sha256Hex


@dataclass(frozen=True, slots=True, kw_only=True)
class _Prediction:
    duration_basis: Literal["independent_service_costs"]


class PredictionSeal:
    @staticmethod
    def inputs(source, deployment, release):
        if release.identity is None:
            raise ValueError("sealing requires a published library release")

        assets = {
            str(path.relative_to(release.directory)): file_digest(path)
            for path in release.directory.rglob("*") if path.is_file()
        }
        return {
            "input_sha256": file_digest(source),
            "deployment_sha256": content_id(DigestDomain.BUILD_STEP, deployment),
            "release_id": release.identity,
            "release_sha256": content_id(DigestDomain.BUILD_STEP, assets),
        }

    @classmethod
    def create(cls, source, deployment, release, result):
        result = result.resolve(strict=True)
        return cls.inputs(source, deployment, release) | {
            "result": str(result), "result_sha256": file_digest(result),
        }

    @classmethod
    def read(cls, path: Path, source: Path, deployment: dict, release: LibraryRelease) -> tuple[Path, dict]:
        seal = parse_as(_Seal, read_json(path))
        expected = cls.inputs(source, deployment, release)
        if any(getattr(seal, field) != value for field, value in expected.items()):
            raise ValueError("sealed prediction input, deployment or library release differs")

        result = Path(seal.result).resolve(strict=True)
        data = result.read_bytes()
        if sha256(data).hexdigest() != seal.result_sha256:
            raise ValueError("sealed prediction result digest differs")

        document = decode_json(data)
        parse_as(_Prediction, document, allow_extra=True)
        return result, document
