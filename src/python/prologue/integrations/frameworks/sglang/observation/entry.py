"""Capture, export or interpret one native job from the worker CLI."""

import argparse
import gc
import os
from pathlib import Path

from prologue.common.capture import JsonObject
from prologue.common.io import read_json, write_json
from prologue.integrations.frameworks.sglang.abi.symbols import image_revision
from prologue.integrations.frameworks.sglang.observation.kv_scopes import NativeKvFacts
from prologue.integrations.frameworks.sglang.observation.primitives import ObservationMode
from prologue.integrations.frameworks.sglang.shared.lowering import SourceLayout, stream_declarations
from prologue.integrations.platforms.ascend.analysis.commands import tensor_layouts
from prologue.integrations.platforms.ascend.analysis.observation import AscendObservation
from prologue.integrations.platforms.ascend.runtime.export import AscendExport

PROBES = {
    "primitive-probe": "measure physical primitive calibration points",
    "local-worker": "observe the native scheduler, model and pools",
    "local-host": "time native scheduler CPU work",
    "local-host-pair": "observe and independently time a scheduler cut",
    "local-prebuilt": "observe a native PD receiver batch",
    "local-prebuilt-host": "time a native PD receiver cut",
    "local-prebuilt-pair": "observe and independently time a native PD receiver cut",
}


def run_capture(args: argparse.Namespace) -> None:
    job = read_json(args.input)
    probe = args.probe
    if probe == "primitive-probe":
        from .primitive_probes import run_probes

        run_probes(job, args.output)
    elif probe is not None:
        from .local_runners import PrebuiltRunner, SchedulerRunner, WorkerProbes

        revision = image_revision()
        if probe in ("local-host-pair", "local-prebuilt-pair"):
            structure, timing = {
                "local-host-pair": ("--local-worker", "--local-host"),
                "local-prebuilt-pair": ("--local-prebuilt", "--local-prebuilt-host"),
            }[probe]
            WorkerProbes(revision).pair(args.input, args.output, structure, timing)
        elif probe == "local-worker" and "calibration" in job:
            WorkerProbes(revision).calibration(job, args.output)
        else:
            runtime = args.output / "runtime"
            runtime.mkdir(parents=True, exist_ok=True)
            os.environ["PROLOGUE_NATIVE_RUNTIME_DIR"] = str(runtime)
            runner = PrebuiltRunner if probe.startswith("local-prebuilt") else SchedulerRunner
            runner(job, args.output).run(revision, host_timing=probe.endswith("-host"))
    else:
        from .native_session import NativeServingSession

        NativeServingSession(job, args.output, args.mode, args.local_shards).run()


def observed_graph(
    directory: Path, rank: int, recording: JsonObject, trace: Path, *, evidence: bool,
) -> AscendObservation:
    recording["scopes"] = SourceLayout(recording["environment"], tensor_layouts).lower(recording["scopes"])
    return AscendObservation(directory, rank, recording, trace, evidence=evidence)


def serving_facts(directory: Path, rank: int, trace: Path, *, evidence: bool) -> JsonObject:
    native = NativeKvFacts(directory, rank)
    recording = native.document()
    observation = observed_graph(directory, rank, recording, trace, evidence=evidence)
    observation.name_streams(*stream_declarations(recording))
    facts = observation.document()
    facts["resources"] = SourceLayout.resource_bindings(facts)
    native.connect_metadata(facts)
    if evidence and (timing := native.protocol_timings()) is not None:
        facts["measurements"]["pd_protocol"] = timing
    return facts


def export(args: argparse.Namespace) -> None:
    AscendExport.run(args.input, args.rank, args.output)


def interpret(args: argparse.Namespace) -> None:
    gc.disable()
    facts = serving_facts(args.input, args.rank, args.trace, evidence=args.evidence)
    write_json(args.output, facts, replace=False)


def main() -> None:
    parser = argparse.ArgumentParser(description=__doc__)
    commands = parser.add_subparsers(dest="command", required=True)
    capture = commands.add_parser("capture", help="run one normalized native observation job")
    capture.set_defaults(run=run_capture, mode=ObservationMode.STRUCTURAL, probe=None)
    capture.add_argument("--input", type=Path, required=True)
    capture.add_argument("--output", type=Path, required=True)
    capture.add_argument("--local-shards", action="store_true", help="execute logical shards on one device")
    modes = capture.add_mutually_exclusive_group()
    for mode in ObservationMode:
        if mode != ObservationMode.STRUCTURAL:
            modes.add_argument(f"--{mode}", dest="mode", action="store_const", const=mode)
    for probe, description in PROBES.items():
        modes.add_argument(f"--{probe}", dest="probe", action="store_const", const=probe, help=description)

    reader = commands.add_parser("interpret", help="interpret an SDK-exported worker recording")
    reader.set_defaults(run=interpret)
    reader.add_argument("--trace", type=Path, required=True)
    reader.add_argument("--evidence", action="store_true", help="retain measured boundary clocks")
    exporter = commands.add_parser("export", help="export one worker through an isolated SDK workspace")
    exporter.set_defaults(run=export)
    for command in (reader, exporter):
        command.add_argument("--input", type=Path, required=True)
        command.add_argument("--rank", type=int, required=True)
        command.add_argument("--output", type=Path, required=True)

    args = parser.parse_args()
    if args.command == "capture" and args.local_shards and args.mode.physical_timing:
        parser.error("--local-shards requires structure or host timing")
    args.run(args)


if __name__ == "__main__":
    main()
