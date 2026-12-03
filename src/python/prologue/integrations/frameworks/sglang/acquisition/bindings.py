"""Bind one SGLang ABI and placement to native host operations."""

from pathlib import Path

from prologue.host.acquisition.capture import NativeAttempt
from prologue.host.acquisition.options import CaptureOptions, LocalAcquisitionOptions, QualificationOptions
from prologue.host.acquisition.rules import AcquisitionContext, LocalAcquisition
from prologue.host.libraries.release import LibraryRelease
from prologue.host.runtime.docker import DockerImage
from prologue.host.runtime.limits import OperationLimit
from prologue.integrations.frameworks.sglang.shared.lowering import SourceLayout
from prologue.integrations.platforms.ascend.host.deployment import AscendDeployment
from prologue.integrations.platforms.ascend.runtime.export import AscendExport
from prologue.integrations.platforms.ascend.spec import ASCEND

from . import local_recipes, primitive_recipes
from .contracts import SGLangPlacement
from .evidence import CostSamples
from .host_samples import HostCostSamples
from .sampling import BatchHostReuse
from .target import SGLangTask


class SGLangLaunch(SGLangPlacement):
    """Resolve the logical workload and rank placement before assigning any concrete device invocation."""

    @staticmethod
    def export_profile(rank: int, output: str) -> list[str]:
        return AscendExport.command(rank, output)

    @staticmethod
    def interpret(rank: int, trace: str, output: str, *, evidence: bool) -> list[str]:
        return ["python3", "-m", "prologue.workers.capture", "interpret", "--input", "/source", "--rank", str(rank),
                "--trace", trace, "--output", output, *(["--evidence"] if evidence else [])]

    @classmethod
    def local_acquisition(
        cls, release: LibraryRelease | None, arguments: LocalAcquisitionOptions | QualificationOptions,
    ) -> LocalAcquisition:
        context = AcquisitionContext(arguments, release.identity if release else None)
        rules = (kind(context) for kind in (*primitive_recipes.rules, *local_recipes.rules))
        return LocalAcquisition(rules, context, cls.check_local_placement, SourceLayout.resource_bindings)

    def capture(
        self, arguments: CaptureOptions, limit: OperationLimit | None = None, *,
        latency_only: bool = False, host_timing: bool = False, performance_timing: bool = False,
    ) -> NativeAttempt:
        worker = self.worker_options(reference=latency_only or performance_timing)
        destination = Path(self.serving.model["path"]).absolute()
        mounts = self.model_mount(destination, arguments.output)
        image = DockerImage.inspect(arguments.source_image)
        inputs = {
            "job": self.job, "deployment": self.platform.source, "image": image["Id"],
            "framework_revision": self.image_revision(image), "model_path": str(destination.resolve(strict=True)),
            "model_destination": str(destination), "resource_trace": arguments.resource_trace,
        }
        flags = {"resource_trace": arguments.resource_trace, "latency_only": latency_only,
                 "host_timing": host_timing, "performance_timing": performance_timing}
        inputs.update({key: True for key in ("host_timing", "performance_timing") if flags[key]})
        if latency_only or host_timing or performance_timing:
            inputs["latency_only"] = True

        runtime = self.platform.options(latency_only=latency_only,
                                        host_timing=host_timing, performance_timing=performance_timing)
        worker.extend("--" + key.replace("_", "-") for key, active in flags.items() if active)
        return NativeAttempt(arguments, inputs, runtime, worker, mounts, AscendDeployment, limit)


class HostAdapter:
    """Expose the SGLang host operations used by the CLI."""

    prediction = SGLangTask
    native = SGLangLaunch
    samples = CostSamples
    host_samples = staticmethod(HostCostSamples.export)
    device_samples = staticmethod(CostSamples.export)
    reuse = BatchHostReuse

    @staticmethod
    def images() -> dict[str, str]:
        return {"source_image": f"prologue-sglang:{ASCEND.image_tag}",
                "control_image": f"prologue-control:{ASCEND.image_tag}"}
