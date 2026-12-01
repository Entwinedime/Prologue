"""Reuse complete source reports for the same unmodified evidence."""

from gc import disable, enable, isenabled
from hashlib import sha256
from pathlib import Path

from prologue.common.io import DigestDomain, content_id, read_json, write_json
from prologue.host.libraries.release import asset_path
from prologue.host.runtime.workspace import file_digest
from prologue.integrations.bindings import route


class SourceEvidenceCache:
    def __init__(self, directory, checker, release):
        self.directory = directory.resolve() if directory is not None else None
        self.checker, self.release = checker, release

    @staticmethod
    def implementation():
        package = Path(__file__).resolve().parents[2]
        digest = sha256()
        for path in sorted(package.rglob("*.py")):
            digest.update(str(path.relative_to(package)).encode())
            digest.update(path.read_bytes())
        selection = route()
        return [digest.hexdigest(), selection.framework, selection.platform, selection.revision]

    @staticmethod
    def identities(paths):
        values = []
        for path in sorted(set(paths)):
            actual = path.resolve(strict=True)
            info = actual.stat()
            values.append([str(path), str(actual), info.st_dev, info.st_ino, info.st_size, info.st_ctime_ns])
        return values

    def key(self):
        production = self.checker.production.resolve(strict=True)
        capture = self.checker.capture.resolve(strict=True)
        result = production / "result.json"
        catalog = self.release.catalog if self.release is not None else None
        roots = [production / "work", capture]
        paths = [result, production / "production.json", capture / "capture.json"]

        if catalog is not None:
            roots.append(catalog.parent)
            owner = capture.parents[2]
            paths.extend(owner / name for name in ("execution.json", "input.json", "result.json"))
            paths.extend(asset_path(production, name) for name in read_json(result)["templates"])

        for root in roots:
            if self.directory.is_relative_to(root) or self.checker.output.resolve().is_relative_to(root):
                raise ValueError("source evidence cache and report must be outside the checked inputs")

            paths.extend(path for path in root.rglob("*") if path.is_file())
        templates = None if catalog is None else content_id(DigestDomain.BUILD_STEP, {
            str(path.relative_to(catalog.parent)): file_digest(path)
            for path in catalog.parent.rglob("*") if path.is_file()
        })
        keys = [file_digest(result), file_digest(capture / "capture.json"), templates]

        # The three publication digests address the report. File identities also cover raw inputs their manifests
        # do not hash, including changes to contents in place under the same name and size.
        identity = [keys, self.identities(paths), self.checker.details, self.implementation()]
        return content_id(DigestDomain.BUILD_STEP, identity)

    @staticmethod
    def read(path):
        entry = read_json(path)
        document = entry["report"]
        if entry["sha256"] != content_id(DigestDomain.BUILD_STEP, document):
            raise ValueError(f"source evidence cache checksum differs: {path}")
        return document

    def inspect(self):
        path = self.directory / (self.key() + ".json") if self.directory is not None else None
        if path is not None and path.is_file():
            return self.read(path)

        collecting = isenabled()
        try:
            # A CLI check owns its large acyclic indexes until the report is complete.
            disable()
            document = self.checker.inspect(keep_clocks=False)[1]
        finally:
            if collecting:
                enable()
        if self.release is not None:
            document["published_templates"] = self.checker.published_templates(self.release)

        if path is not None and self.checker.qualification(document)["local_templates"]:
            if path.stem != self.key():
                raise ValueError("source evidence changed during verification")
            try:
                checksum = content_id(DigestDomain.BUILD_STEP, document)
                write_json(path, {"sha256": checksum, "report": document}, replace=False)
            except FileExistsError:
                if self.read(path) != document:
                    raise ValueError(f"source evidence disagrees with the existing cache entry: {path}") from None
        return document
