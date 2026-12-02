"""Predict serving behavior, maintain evidence libraries, and verify results."""

import argparse
from pathlib import Path

from prologue.host.cli.arguments import routing
from prologue.host.cli.commands import capture, cost, library, predict, verify
from prologue.host.cli.self_check import self_check
from prologue.host.registry import AdapterRegistry


def main(argv=None):
    parser = argparse.ArgumentParser(prog="prologue", description=__doc__, allow_abbrev=False)
    routing(parser)
    groups = parser.add_subparsers(required=True, metavar="DOMAIN")

    for name, module in (("predict", predict), ("library", library), ("capture", capture),
                         ("cost", cost), ("verify", verify)):
        group = groups.add_parser(name, help=module.__doc__, description=module.__doc__)
        routing(group)
        module.register(group.add_subparsers(required=True, metavar="COMMAND"))

    check = groups.add_parser("self-check", help="run the seven-suite CTest gate")
    check.add_argument("--build-dir", type=Path, required=True)
    check.set_defaults(run=self_check, portable_library=True)

    args, remaining = parser.parse_known_args(argv)
    handler = args.run
    if hasattr(args, "configure"):

        # Parse only the selected mode's operands. A flag for a different mode is an error.
        handler = args.configure(args.parser, args)
        args.parser.add_argument("-h", "--help", action="help", help="show this help message and exit")
        args = args.parser.parse_args(remaining, namespace=args)
    elif remaining:
        parser.error("unrecognized arguments: " + " ".join(remaining))

    if getattr(args, "portable_library", False) and not any(
        hasattr(args, key) for key in ("framework", "platform", "framework_version")
    ):
        return handler(args)

    with AdapterRegistry.command(args) as (selection, args.adapters):
        for field, image in args.adapters.images(selection).items():
            if hasattr(args, field) and getattr(args, field) is None:
                setattr(args, field, image)

        return handler(args)
