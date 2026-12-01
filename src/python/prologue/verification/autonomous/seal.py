"""Bind an autonomous result to its input, placement and immutable release."""

from hashlib import sha256
from pathlib import Path

from prologue.common.io import DigestDomain, content_id, decode_json, read_json
from prologue.host.runtime.workspace import file_digest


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
    def read(cls, path, source, deployment, release):
        seal = read_json(path)
        expected = cls.inputs(source, deployment, release)
        if any(seal.get(field) != value for field, value in expected.items()):
            raise ValueError("sealed prediction input, deployment or library release differs")

        result = Path(seal["result"]).resolve(strict=True)
        data = result.read_bytes()
        if sha256(data).hexdigest() != seal["result_sha256"]:
            raise ValueError("sealed prediction result digest differs")

        document = decode_json(data)
        if document["duration_basis"] != "independent_service_costs":
            raise ValueError("sealed prediction requires independently modeled service costs")
        return result, document
