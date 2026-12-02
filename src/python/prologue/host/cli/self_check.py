"""Run the deterministic CTest gate against an existing Release build."""

import subprocess
from collections import Counter

from prologue.common.io import decode_json

SUITES = {"stage1_codec_digest", "stage1_graph_trace", "stage1_native_runner",
          "stage2_template_closure", "stage2_sglang_contract", "stage3_resident_jobs", "stage3_timeline_and_gaps"}


def self_check(args):
    directory = args.build_dir.absolute()
    registration = subprocess.check_output(["ctest", "--test-dir", directory, "--show-only=json-v1"])
    known = Counter(test["name"] for test in decode_json(registration)["tests"])
    invalid = {name: known[name] for name in sorted(SUITES) if known[name] != 1}
    if invalid:
        raise ValueError(f"expected one registration for each required CTest, found {invalid}")
    tests = "^(" + "|".join(sorted(SUITES)) + ")$"
    command = ["ctest", "--test-dir", directory, "--output-on-failure", "--parallel", str(len(SUITES)), "-R", tests]
    return subprocess.run(command, check=False).returncode
