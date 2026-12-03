"""Resolve the framework ABI and device platform from explicit options and recorded domains."""

from contextlib import contextmanager
from dataclasses import dataclass

from prologue.common.io import read_json
from prologue.host.libraries.release import LibraryRelease
from prologue.integrations.frameworks.sglang.acquisition.bindings import HostAdapter
from prologue.integrations.platforms.ascend.spec import ASCEND


@dataclass(frozen=True, slots=True)
class Selection:
    framework: str
    platform: str
    revision: str


def choose(label, explicit, observed, available):
    candidates = {explicit} if explicit else set(available)
    if observed:
        candidates.intersection_update(observed)
    candidates.intersection_update(available)
    if len(candidates) != 1:
        raise ValueError(f"cannot select one {label} from {sorted(candidates)}; specify --{label}")
    return candidates.pop()


class AdapterRegistry:
    """Compose the installed framework and platform using explicit or recorded identities."""

    @classmethod
    @contextmanager
    def bind(cls, *, source=None, release=None, domains=(), framework=None, platform=None, version=None):
        source = source or {}
        records = list(domains)
        if release and release.identity:
            records.extend(
                shard["header"]["domain"] for row in release.templates.observations.values() for shard in row["shards"]
            )

        if source.get("framework") and framework and source["framework"] != framework:
            raise ValueError("the explicit framework disagrees with the input")
        framework = choose(
            "framework",
            framework or source.get("framework"),
            {r["framework"] for r in records if "framework" in r},
            ("sglang",),
        )
        records = [r for r in records if r.get("framework", framework) == framework]
        def observed_platform(record):
            matches = {ASCEND.name} if ASCEND.runtime_domain_key in record else set()
            if label := record.get("platform"):
                if matches and label not in matches:
                    raise ValueError("recorded runtime key conflicts with its platform declaration")
                return {label}

            return matches

        if source.get("platform") and platform and source["platform"] != platform:
            raise ValueError("the explicit platform disagrees with the input")
        tagged = [(record, observed_platform(record)) for record in records]
        seen_platforms = {name for _, names in tagged for name in names}
        platform = choose("platform", platform or source.get("platform"), seen_platforms, (ASCEND.name,))
        adapter = HostAdapter
        versions = {
            adapter.revision(revision)
            for record, names in tagged
            if not names or names == {platform}
            if (
                revision := record.get("framework_revision")
                or record.get("implementation", {}).get("framework_revision")
            )
        }

        source_version = source.get("framework_revision")
        explicit = adapter.revision(version) if version else None
        if source_version:
            declared = adapter.revision(source_version)
            if explicit and explicit != declared:
                raise ValueError("the explicit framework revision disagrees with the input")

            explicit = declared

        if versions:
            explicit = choose("framework-version", explicit, versions, versions)
        yield Selection(framework, platform, adapter.revision(explicit)), adapter

    @staticmethod
    def needs_route(args) -> bool:
        return not getattr(args, "route_cost_fit", False) or bool(args.samples or args.demand or args.gap)

    @classmethod
    def command(cls, args):
        args.source = read_json(args.input) if getattr(args, "input", None) else None
        args.release = LibraryRelease(args.libraries) if getattr(args, "libraries", None) else None
        domains = []

        if hasattr(args, "samples"):
            samples = dict.fromkeys(path.resolve(strict=True) for path in args.samples)
            args.samples = {path: read_json(path) for path in samples}
            domains.extend(sample["domain"] for sample in args.samples.values() if "domain" in sample)

        production = getattr(args, "production", None)
        for directory in production if isinstance(production, list) else [production] if production else []:
            manifest = directory / "production.json"
            if manifest.is_file():
                domains.append(read_json(manifest)["inputs"]["capture"])

        captures = getattr(args, "capture", None)
        for directory in captures if isinstance(captures, list) else [captures] if captures else []:
            manifest = directory / "execution.json"
            if manifest.is_file():
                domains.append(read_json(manifest)["inputs"])

        return cls.bind(
            source=args.source,
            release=args.release,
            domains=domains,
            framework=getattr(args, "framework", None),
            platform=getattr(args, "platform", None),
            version=getattr(args, "framework_version", None),
        )
