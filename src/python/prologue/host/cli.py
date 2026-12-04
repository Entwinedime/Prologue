"""Predict serving behavior, maintain evidence libraries, and verify results."""

import json
from argparse import ArgumentParser, Namespace, _SubParsersAction
from collections.abc import Callable, Sequence
from dataclasses import fields, replace
from functools import partial
from pathlib import Path
from typing import TypeVar

from prologue.common.io import read_json
from prologue.host.acquisition import options as acquisition_options
from prologue.host.acquisition.fitting import FitCosts
from prologue.host.acquisition.production import CaptureProduction
from prologue.host.acquisition.recording import PublishedCapture, SessionCapture
from prologue.host.acquisition.replenishment import Replenishment
from prologue.host.libraries.increment import LocalLibraryIncrement
from prologue.host.libraries.release import LibraryRelease
from prologue.host.libraries.store import LibraryStore
from prologue.host.performance.requirements import iter_gap_records
from prologue.host.runtime.docker import ModelingProcess
from prologue.host.workflow.exploration import ExplorationTask
from prologue.host.workflow.options import ExplorationOptions, PredictionOptions
from prologue.host.workflow.prediction import PredictionProcess
from prologue.integrations.frameworks.sglang.acquisition.bindings import HostAdapter
from prologue.integrations.frameworks.sglang.acquisition.contracts import WorkerDomain
from prologue.verification import AutonomousVerification, StructureVerification, VerificationStatus, compare_structure
from prologue.verification.case import NativeCase

Options = TypeVar("Options")
MODELING_IMAGE = "prologue-modeling:ubuntu24.04"


def command(group: _SubParsersAction, name: str, description: str, run: Callable[[Namespace], int]) -> ArgumentParser:
    parser = group.add_parser(name, help=description, description=description, allow_abbrev=False)
    parser.set_defaults(parser=parser, run=run)
    return parser


def paths(parser: ArgumentParser, *names: str) -> None:
    for name in names:
        parser.add_argument("--" + name, type=Path, required=True)


def modeling(parser: ArgumentParser, *, required: bool = True) -> None:
    parser.add_argument("--binary", type=Path, required=required, help="Docker-built C++ simulation engine")
    parser.add_argument("--modeling-image", default=MODELING_IMAGE)


def native(parser: ArgumentParser) -> None:
    paths(parser, "deployment", "output")
    parser.add_argument("--timeout", type=float, required=True)
    parser.add_argument("--budget-seconds", type=float, required=True, help="cumulative native allowance")
    parser.add_argument("--attempt-limit", type=int, required=True)
    parser.add_argument("--source-image", default=HostAdapter.images()["source_image"])


def cost_policy(parser: ArgumentParser, *, topology: bool = False) -> None:
    parser.add_argument("--extrapolation", choices=("strict", "controlled"))
    parser.add_argument("--max-extrapolation-ratio", type=float)
    if topology:
        parser.add_argument("--topology-context", type=Path)


def options(contract: type[Options], args: Namespace) -> Options:
    return contract(**{f.name: getattr(args, f.name) for f in fields(contract) if hasattr(args, f.name)})


def require(args: Namespace, *names: str) -> None:
    missing = ["--" + name.replace("_", "-") for name in names if getattr(args, name) is None]
    if missing:
        args.parser.error("the selected mode requires " + ", ".join(missing))


def register_predict(group: _SubParsersAction) -> None:
    single = command(group, "run", "predict one target from a fixed release", predict_run)
    matrix = command(group, "explore", "compare configurations and workloads", predict_explore)
    for parser in (single, matrix):
        paths(parser, "input", "libraries")
        parser.add_argument("--timeout", type=float, required=True)
        modeling(parser)
        cost_policy(parser, topology=True)
        parser.add_argument("--control-image", default=HostAdapter.images()["control_image"])
        parser.add_argument("--gap-fallback-ns", type=int, help="placeholder duration on the gap collection trajectory")

    paths(single, "output")
    timing = single.add_mutually_exclusive_group()
    timing.add_argument("--execution-trace", action="store_true", help="retain expanded graphs and timeline events")
    timing.add_argument("--collect-gaps", action="store_true", help="collect all visited cost gaps")
    single.add_argument("--execution-inputs", type=Path, help="use measured execution conditions")
    matrix.add_argument("--output", type=Path, help="task directory, defaults to a new UTC-stamped directory")

    evidence = matrix.add_mutually_exclusive_group()
    evidence.add_argument("--details", action="store_true", help="retain per-target execution traces")
    evidence.add_argument("--collect-gaps", action="store_true", help="collect all visited cost gaps per target")
    matrix.add_argument("--prediction-workers", type=int, default=1)
    matrix.add_argument("--storage-bytes", type=int)
    matrix.add_argument("--deployment", type=Path, help="enable bounded acquisition at this placement")
    matrix.add_argument("--card-budget-seconds", type=float)
    matrix.add_argument("--postprocessing-budget-seconds", type=float)
    matrix.add_argument("--attempt-limit", type=int)
    matrix.add_argument("--source-image", default=HostAdapter.images()["source_image"])


def predict_run(args: Namespace) -> int:
    if args.collect_gaps and args.execution_inputs is not None:
        args.parser.error("--execution-inputs is incompatible with --collect-gaps")
    process = PredictionProcess(
        options(PredictionOptions, args),
        LibraryRelease(args.libraries),
        read_json(args.input),
        HostAdapter.prediction,
    )
    return int(not process.run())


def predict_explore(args: Namespace) -> int:
    if args.deployment is not None:
        require(args, "card_budget_seconds", "postprocessing_budget_seconds", "attempt_limit", "storage_bytes")
    elif any(
        value is not None
        for value in (args.card_budget_seconds, args.postprocessing_budget_seconds, args.attempt_limit)
    ):
        args.parser.error("acquisition allowances require --deployment")
    task = ExplorationTask(options(ExplorationOptions, args), HostAdapter.prediction, "sglang", read_json(args.input))
    acquisition = (
        None
        if args.deployment is None
        else Replenishment(
            task,
            options(acquisition_options.ReplenishmentOptions, args),
            HostAdapter.native.local_acquisition,
            HostAdapter.samples,
        )
    )
    return int(not task.run(acquisition))


def register_library(group: _SubParsersAction) -> None:
    inspect = command(group, "inspect", "print a read-only summary of a release or store", inspect_library)
    paths(inspect, "libraries")

    acquire = command(group, "acquire", "collect compatible queries in one bounded native session", acquire_local)
    native(acquire)
    modeling(acquire, required=False)
    acquire.add_argument("--libraries", type=Path, help="fixed release supplying native cuts")
    acquire.add_argument("--storage-bytes", type=int)
    acquire.add_argument("--query", type=Path, nargs="+", action="extend", required=True)

    bootstrap = command(
        group,
        "bootstrap",
        "bootstrap config worker bindings, regular templates and paired host/residual costs",
        bootstrap_library,
    )
    paths(bootstrap, "input", "libraries")
    native(bootstrap)
    modeling(bootstrap)
    bootstrap.add_argument("--storage-bytes", type=int)

    publish = command(group, "publish", "publish a qualified session or a fixed release", publish_library)
    paths(publish, "libraries")
    source = publish.add_mutually_exclusive_group(required=True)
    source.add_argument("--from-session", type=Path, help="publish an increment to a store")
    source.add_argument("--from-release", type=Path, help="publish new costs with frozen templates")
    source.add_argument("--from-production", type=Path, help="publish a compiled template production")
    publish.add_argument("--costs", type=Path)
    publish.add_argument("--query", type=Path, nargs="+", action="extend")
    publish.add_argument("--timeout", type=float)
    modeling(publish, required=False)


def inspect_library(args: Namespace) -> int:
    print(json.dumps(LibraryRelease(args.libraries).summarize(), indent=2))
    return 0


def queries(paths: Sequence[Path]) -> list[dict]:
    return [query for path in paths for query in iter_gap_records(read_json(path))]


def acquire_local(args: Namespace) -> int:
    release = LibraryRelease(args.libraries) if args.libraries is not None else None
    configuration = options(acquisition_options.LocalAcquisitionOptions, args)
    acquisition = HostAdapter.native.local_acquisition(release, configuration)
    result = acquisition.run(configuration, queries(args.query), read_json(args.deployment))
    print(json.dumps(result))
    return int(result["status"] != "qualified")


def bootstrap_library(args: Namespace) -> int:
    source = read_json(args.input)
    deployment = read_json(args.deployment)
    if "configurations" in source:
        configurations = [(row["id"], row["instances"]) for row in source["configurations"]]
    else:
        configurations = [("default", source["instances"])]

    placeholder_workload = {
        "id": "bootstrap",
        "prefixes": [],
        "requests": [{"id": "bootstrap", "arrival_ns": 0, "prompt_tokens": 1, "output_tokens": 1}],
    }
    store = LibraryStore(args.libraries)
    if (store.root / "release.json").exists():
        raise ValueError("a fixed release is immutable; bootstrap requires a library store")
    release = store.open()
    model: ModelingProcess | None = None
    base_options = options(acquisition_options.LocalAcquisitionOptions, args)
    bootstrapped: list[str] = []
    skipped: list[str] = []

    for config_id, instances in configurations:
        task_source = {"model": source["model"], "instances": instances, "workload": placeholder_workload}
        task = HostAdapter.prediction(task_source, release.templates)
        if task.binding is not None:
            skipped.append(config_id)
            continue

        if model is None:
            model = ModelingProcess(args.binary, args.modeling_image, args.timeout)

        query = task.missing_workers()
        session_dir = args.output / config_id
        session_options = replace(base_options, output=session_dir)
        acquisition = HostAdapter.native.local_acquisition(release, session_options)
        receipt = acquisition.run(session_options, [query], deployment)
        if receipt["status"] != "qualified":
            print(json.dumps({"status": receipt["status"], "configuration": config_id, "receipt": receipt}))
            return 1

        increment = LocalLibraryIncrement(
            SessionCapture(session_dir, receipt),
            [query],
            acquisition,
            model,
            HostAdapter.samples,
        )
        release = store.publish(increment)
        bootstrapped.append(config_id)

    print(
        json.dumps(
            {
                "release": release.identity,
                "directory": str(release.directory),
                "bootstrapped": bootstrapped,
                "skipped": skipped,
            }
        )
    )
    return 0


def publish_library(args: Namespace) -> int:
    if args.from_session is not None:
        require(args, "query", "binary", "timeout")
        if args.costs is not None:
            args.parser.error("--costs cannot be used with --from-session")

        model = ModelingProcess(args.binary, args.modeling_image, args.timeout)
        acquisition = HostAdapter.native.local_acquisition(
            None, options(acquisition_options.QualificationOptions, args)
        )
        increment = LocalLibraryIncrement(
            SessionCapture(args.from_session),
            queries(args.query),
            acquisition,
            model,
            HostAdapter.samples,
        )
        published = LibraryStore(args.libraries).publish(increment)

    else:
        if any(value is not None for value in (args.query, args.binary, args.timeout)):
            args.parser.error("--query, --binary and --timeout require --from-session")
        if args.from_release is not None:
            require(args, "costs")
            published = LibraryRelease.publish_from_release(
                args.libraries, LibraryRelease(args.from_release), args.costs
            )
        else:
            published = LibraryRelease.publish_from_production(
                args.libraries, args.from_production, WorkerDomain.observed, args.costs
            )

    print(json.dumps({"release": published.identity, "directory": str(published.directory)}))
    return 0


def register_capture(group: _SubParsersAction) -> None:
    capture = command(group, "run", "run or resume a bounded native capture", capture_run)
    paths(capture, "input")
    native(capture)
    observation = capture.add_mutually_exclusive_group()
    for flag, description in (
        ("resource-trace", "record resource and input-read evidence"),
        ("latency-only", "record scheduler latency without profiling"),
        ("host-timing", "measure CPU work and queue cuts"),
        ("performance-timing", "record scheduler and NPU-only device timing"),
    ):
        observation.add_argument("--" + flag, action="store_true", help=description)

    project = command(group, "project", "project a completed capture into graphs or templates", project_capture)
    paths(project, "capture", "output")
    modeling(project)
    project.add_argument("--source-image", default=HostAdapter.images()["source_image"])
    project.add_argument("--product", choices=("graphs", "templates"), default="templates")
    project.add_argument("--keep-intermediates", action="store_true")
    project.add_argument("--budget-seconds", type=float, required=True, help="cumulative postprocessing allowance")


def capture_run(args: Namespace) -> int:
    launch = HostAdapter.native(read_json(args.input), read_json(args.deployment))
    launch.capture(
        options(acquisition_options.CaptureOptions, args),
        latency_only=args.latency_only,
        host_timing=args.host_timing,
        performance_timing=args.performance_timing,
    ).run()
    return 0


def project_capture(args: Namespace) -> int:
    native = HostAdapter.native
    CaptureProduction(
        options(acquisition_options.ProductionOptions, args),
        PublishedCapture(args.capture),
        export_profile=native.export_profile,
        interpret=partial(native.interpret, evidence=args.keep_intermediates),
        image_revision=native.image_revision,
    ).run()
    return 0


def register_cost(group: _SubParsersAction) -> None:
    device = command(group, "extract-device", "extract measured device services", extract_device)
    paths(device, "production")
    device.add_argument("--projection", type=Path)
    for name, value in (("rank", int), ("work-identities", Path), ("output", Path)):
        device.add_argument("--" + name, type=value, action="append", required=True)
    device.add_argument("--transport-only", action="store_true")

    host = command(group, "extract-host", "extract measured host services", extract_host)
    paths(host, "detailed", "host", "facts", "trace", "graph", "work-identities", "output")

    fit = command(group, "fit", "fit registered models and optionally check their coverage", fit_costs)
    paths(fit, "output")
    modeling(fit, required=False)
    cost_policy(fit)
    for name in ("samples", "primitive-samples", "shared"):
        fit.add_argument("--" + name, type=Path, nargs="+", action="extend", default=[])

    fit.add_argument("--gap", type=Path, action="append", default=[])
    fit.add_argument("--demand", type=Path, nargs=2, action="append", default=[], metavar=("GRAPH", "WORK"))
    fit.add_argument("--check", type=Path, action="append", default=[])
    fit.add_argument("--timeout", type=float, default=300, help="cumulative modeling allowance")


def extract_device(args: Namespace) -> int:
    HostAdapter.device_samples(options(acquisition_options.DeviceSampleOptions, args))
    return 0


def extract_host(args: Namespace) -> int:
    HostAdapter.host_samples(options(acquisition_options.HostSampleOptions, args))
    return 0


def fit_costs(args: Namespace) -> int:
    paths = dict.fromkeys(path.resolve(strict=True) for path in args.samples)
    samples = {path: read_json(path) for path in paths}
    reuse = HostAdapter.reuse.match if args.demand or args.gap else None
    FitCosts(replace(options(acquisition_options.FitCostsOptions, args), samples=samples), reuse).run()
    return 0


def register_verify(group: _SubParsersAction) -> None:
    structure = command(group, "structure", "verify execution structure under measured timing", verify_structure)
    paths(structure, "capture", "output")
    structure.add_argument("--compare-only", action="store_true", help="compare an existing execution trace")
    for name in ("graphs", "execution", "reference", "libraries", "input"):
        structure.add_argument("--" + name, type=Path)

    autonomous = command(group, "autonomous", "compare independent prediction with native latency", verify_autonomous)
    paths(autonomous, "capture", "libraries", "input", "output")
    autonomous.add_argument("--sealed-prediction", type=Path, help="score a prediction bound to its input and release")
    cost_policy(autonomous, topology=True)

    for parser in (structure, autonomous):
        modeling(parser, required=False)
        parser.add_argument("--control-image", default=HostAdapter.images()["control_image"])
        parser.add_argument("--timeout", type=float, help="time allowance in seconds")


def verify_structure(args: Namespace) -> int:
    if args.compare_only:
        require(args, "graphs", "execution")
        if any(getattr(args, name) is not None for name in ("reference", "libraries", "input", "binary", "timeout")):
            args.parser.error("--compare-only uses --graphs and --execution")
        report = compare_structure(NativeCase.load(args.capture, args.graphs), args.execution, args.output)
        return int(report["status"] != VerificationStatus.ACTIONS_MATCHED)

    require(args, "reference", "libraries", "input", "binary", "timeout")
    if args.graphs is not None or args.execution is not None:
        args.parser.error("--graphs and --execution require --compare-only")
    prediction = replace(
        options(PredictionOptions, args),
        output=args.output / "prediction",
        execution_inputs=args.output / "timing/execution-inputs.json",
        execution_trace=True,
    )
    check = StructureVerification(
        args.capture, args.reference, read_json(args.input), LibraryRelease(args.libraries), HostAdapter.prediction
    )
    return int(not check.run(prediction))


def verify_autonomous(args: Namespace) -> int:
    prediction = None
    if args.sealed_prediction is None:
        require(args, "binary", "timeout")
        prediction = replace(options(PredictionOptions, args), output=args.output / "prediction")
    check = AutonomousVerification(
        args.capture, read_json(args.input), LibraryRelease(args.libraries), HostAdapter.prediction
    )
    return int(not check.run(args.output, args.input, options=prediction, seal=args.sealed_prediction))


def main(argv: Sequence[str] | None = None) -> int:
    parser = ArgumentParser(prog="prologue", description=__doc__, allow_abbrev=False)
    domains = parser.add_subparsers(required=True, metavar="DOMAIN")
    for name, register in (
        ("predict", register_predict),
        ("library", register_library),
        ("capture", register_capture),
        ("cost", register_cost),
        ("verify", register_verify),
    ):
        group = domains.add_parser(name, allow_abbrev=False)
        register(group.add_subparsers(required=True, metavar="COMMAND"))

    args = parser.parse_args(argv)
    return args.run(args)
