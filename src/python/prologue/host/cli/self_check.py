"""Run the deterministic Stage 1 gate against an existing Release build."""

import subprocess
from collections import Counter

from prologue.common.io import decode_json

SUITES = {"stage1_codec_digest", "stage1_graph_trace", "stage1_native_runner"}


def self_check(args):
    directory = args.build_dir.absolute()
    registration = subprocess.check_output(["ctest", "--test-dir", directory, "--show-only=json-v1"])
    known = Counter(test["name"] for test in decode_json(registration)["tests"])
    invalid = {name: known[name] for name in sorted(SUITES) if known[name] != 1}
    if invalid:
        raise ValueError(f"expected one registration for each Stage 1 CTest, found {invalid}")
    tests = "^(" + "|".join(sorted(SUITES)) + ")$"
    command = ["ctest", "--test-dir", directory, "--output-on-failure", "--parallel", "3", "-R", tests]
    return subprocess.run(command, check=False).returncode
