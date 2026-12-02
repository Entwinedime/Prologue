"""Run one prediction or compare a set of targets."""

from pathlib import Path

from prologue.common.io import encode_json
from prologue.host.acquisition.options import ReplenishmentOptions
from prologue.host.acquisition.replenishment import Replenishment
from prologue.host.cli.arguments import command, control, modeling, options, paths, source_image, timeout
from prologue.host.workflow.exploration import ExplorationTask
from prologue.host.workflow.options import ExplorationOptions, PredictionOptions
from prologue.host.workflow.prediction import ResidentPrediction


def register(group):
    single = command(group, "run", "predict one target from a fixed release", run)
    matrix = command(group, "explore", "compare configurations and workloads from a fixed release", explore)
    for parser in (single, matrix):
        paths(parser, "input", "libraries")
        timeout(parser)
        modeling(parser)
        control(parser)

    paths(single, "output")
    single.add_argument("--execution-trace", action="store_true", help="retain expanded graphs and timeline events")
    single.add_argument("--execution-inputs", type=Path, help="use measured execution conditions")
    single.add_argument("--storage-bytes", type=int)
    single.add_argument("--nominal", action="store_true")
    single.add_argument("--poll-margins", action="store_true")
    single.add_argument("--scan-gaps", action="store_true")
    matrix.add_argument("--output", type=Path, help="task directory, defaults to a new UTC-stamped directory")
    matrix.add_argument("--details", action="store_true", help="retain per-target execution traces")
    matrix.add_argument("--prediction-workers", type=int, default=1)
    matrix.add_argument("--storage-bytes", type=int)
    matrix.add_argument("--deployment", type=Path, help="enable bounded acquisition at this placement")
    matrix.add_argument("--card-budget-seconds", type=float)
    matrix.add_argument("--postprocessing-budget-seconds", type=float)
    matrix.add_argument("--attempt-limit", type=int)
    source_image(matrix)


def run(args):
    process = ResidentPrediction(options(PredictionOptions, args), args.release,
                                args.source, args.adapters.prediction)
    succeeded = process.run()
    if process.zero_quota:
        print(encode_json(process.outcome))
    return 0 if succeeded else 1


def explore(args):
    source = args.source
    framework = source["framework"]
    adapters = args.adapters
    task = ExplorationTask(options(ExplorationOptions, args), adapters.prediction, framework, source)
    acquisition = None

    if args.deployment:
        acquisition = Replenishment(task, options(ReplenishmentOptions, args), adapters.native.local_acquisition,
                                    adapters.samples)
    elif any(x is not None for x in (args.card_budget_seconds, args.postprocessing_budget_seconds, args.attempt_limit)):
        args.parser.error("acquisition allowances require --deployment")

    return 0 if task.run(acquisition) else 1
