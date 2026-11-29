"""Native control endpoint; standard streams carry the shared control protocol."""

import argparse
import os
import socket
import sys
from contextlib import ExitStack
from pathlib import Path

from prologue.common.control_peer import ControlPeer


def connect(path, resources):
    with socket.socket(socket.AF_UNIX, socket.SOCK_STREAM) as listener:
        listener.bind(str(path))
        listener.listen(1)
        connection, _ = listener.accept()

    with connection:
        reader = resources.enter_context(os.fdopen(os.dup(connection.fileno()), "rb", buffering=0))
        writer = resources.enter_context(os.fdopen(os.dup(connection.fileno()), "wb"))
    return ControlPeer(reader, writer)


def main() -> None:
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("--kernel-python", type=Path, required=True)
    parser.add_argument("--platform-domain", required=True)
    parser.add_argument("--socket", type=Path)
    parser.add_argument("--batch", action="store_true")
    arguments = parser.parse_args()
    os.environ["PROLOGUE_PLATFORM_DOMAIN"] = arguments.platform_domain

    # Native libraries also write directly to fd 1; reserve a separate descriptor for the protocol.
    with ExitStack() as resources:
        protocol = (None if arguments.socket else
                    resources.enter_context(os.fdopen(os.dup(sys.stdout.fileno()), "wb")))
        os.dup2(sys.stderr.fileno(), sys.stdout.fileno())
        peer = connect(arguments.socket, resources) if arguments.socket else ControlPeer(sys.stdin.buffer, protocol)

        os.environ["SGLANG_USE_CPU_ENGINE"] = "1"
        for variable in ("OMP_NUM_THREADS", "MKL_NUM_THREADS", "OPENBLAS_NUM_THREADS"):
            os.environ[variable] = "1"

        from .native_declarations import CpuDeclarations

        CpuDeclarations.install(arguments.kernel_python)

        from prologue.integrations.frameworks.sglang.control.workers import NativeWorkers

        NativeWorkers.run(peer, arguments.kernel_python, batch=arguments.batch)
