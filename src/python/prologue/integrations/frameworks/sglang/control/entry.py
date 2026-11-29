"""Native control endpoint; standard streams carry the shared control protocol."""

import argparse
import os
import sys
from pathlib import Path

from prologue.common.control_peer import ControlPeer


def main() -> None:
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("--kernel-python", type=Path, required=True)
    parser.add_argument("--platform-domain", required=True)
    arguments = parser.parse_args()
    os.environ["PROLOGUE_PLATFORM_DOMAIN"] = arguments.platform_domain

    # Native libraries also write directly to fd 1; reserve a separate descriptor for the protocol.
    with os.fdopen(os.dup(sys.stdout.fileno()), "w", buffering=1) as protocol:
        os.dup2(sys.stderr.fileno(), sys.stdout.fileno())
        os.environ["SGLANG_USE_CPU_ENGINE"] = "1"
        for variable in ("OMP_NUM_THREADS", "MKL_NUM_THREADS", "OPENBLAS_NUM_THREADS"):
            os.environ[variable] = "1"

        from .native_declarations import CpuDeclarations

        CpuDeclarations.install(arguments.kernel_python)

        from prologue.integrations.frameworks.sglang.control.workers import NativeWorkers

        NativeWorkers.run(ControlPeer(sys.stdin, protocol), arguments.kernel_python)
