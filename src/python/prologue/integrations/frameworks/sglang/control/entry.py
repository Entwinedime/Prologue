"""Listen for a resident engine and broker its SGLang worker epochs."""

import argparse
import os
import sys
from functools import partial
from pathlib import Path

from prologue.common.control_peer import FramedUdsPeer
from prologue.common.diagnostic import ContractError, ErrorCode
from prologue.common.sglang_contract import sglang_contract

from .broker import Broker


def main() -> None:
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("--kernel-python", type=Path, required=True)
    parser.add_argument("--platform-domain", required=True)
    parser.add_argument("--socket", type=Path, required=True)
    arguments = parser.parse_args()
    os.environ["PROLOGUE_PLATFORM_DOMAIN"] = arguments.platform_domain
    os.environ["SGLANG_USE_CPU_ENGINE"] = "1"
    for variable in ("OMP_NUM_THREADS", "MKL_NUM_THREADS", "OPENBLAS_NUM_THREADS"):
        os.environ[variable] = "1"

    from .native_declarations import CpuDeclarations

    CpuDeclarations.install(arguments.kernel_python)

    from .workers import NativeWorkers

    fork_blocker = NativeWorkers.preload()
    with FramedUdsPeer.listen(arguments.socket) as listener:
        while True:
            try:
                peer = FramedUdsPeer.accept(listener)
            except ContractError as error:
                if error.code != ErrorCode.UNAUTHORIZED_PEER:
                    raise
                continue
            with peer:
                start_world = partial(NativeWorkers.serve_job, arguments.kernel_python, fork_blocker,
                                      arguments.socket.parent, (peer.socket, listener))
                # Native libraries may write directly to stdout. The socket owns the Worker protocol.
                print("Prologue Worker broker connected", file=sys.stderr, flush=True)
                Broker(peer, sglang_contract().raw_sha256, start_world).run()
            return
