"""Verify measured execution structure or independently predicted latency."""

from argparse import Namespace, _SubParsersAction
from dataclasses import replace
from pathlib import Path

from prologue.host.cli.arguments import command, control, modeling, options, paths
from prologue.host.workflow.options import PredictionOptions
from prologue.verification import AutonomousVerification, StructureVerification, VerificationStatus, compare_structure
from prologue.verification.case import NativeCase


def register(group: _SubParsersAction) -> None:
    structure = command(group, "structure", "verify execution structure under measured timing", verify_structure)
    paths(structure, "capture", "output")
    structure.add_argument("--compare-only", action="store_true", help="compare an existing execution trace")
    for name in ("graphs", "execution", "reference", "libraries", "input"):
        structure.add_argument("--" + name, type=Path)

    autonomous = command(group, "autonomous", "compare independent prediction with native latency", verify_autonomous)
    paths(autonomous, "capture", "libraries", "input", "output")
    autonomous.add_argument("--sealed-prediction", type=Path, help="score a prediction bound to its input and release")
    autonomous.add_argument("--extrapolation", choices=("strict", "controlled"))
    autonomous.add_argument("--max-extrapolation-ratio", type=float)
    autonomous.add_argument("--topology-context", type=Path)

    for parser in (structure, autonomous):
        modeling(parser, required=False)
        control(parser)
        parser.add_argument("--timeout", type=float, help="time allowance in seconds")


def require(args: Namespace, *fields: str) -> None:
    missing = ["--" + name for name in fields if getattr(args, name) is None]
    if missing:
        args.parser.error("the selected mode requires " + ", ".join(missing))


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
    prediction = replace(options(PredictionOptions, args), output=args.output / "prediction",
                         execution_inputs=args.output / "timing/execution-inputs.json", execution_trace=True)
    check = StructureVerification(args.capture, args.reference, args.source, args.release, args.adapters.prediction)
    return int(not check.run(prediction))


def verify_autonomous(args: Namespace) -> int:
    prediction = None
    if args.sealed_prediction is None:
        require(args, "binary", "timeout")
        prediction = replace(options(PredictionOptions, args), output=args.output / "prediction")
    check = AutonomousVerification(args.capture, args.source, args.release, args.adapters.prediction)
    return int(not check.run(args.output, args.input, options=prediction, seal=args.sealed_prediction))
