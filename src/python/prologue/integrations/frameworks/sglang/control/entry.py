import argparse
import json
import os
import socket
import sys
import types
from collections.abc import Callable
from contextlib import ExitStack
from pathlib import Path
from typing import Any, BinaryIO, NoReturn

try:
    from orjson import dumps, loads
except ImportError:
    loads = json.loads

    def dumps(value: Any) -> bytes:
        return json.dumps(value, separators=(",", ":"), allow_nan=False).encode()


class ControlPeer:
    def __init__(self, reader: BinaryIO, writer: BinaryIO) -> None:
        self.reader = reader
        self.writer = writer
        self.buffer = b""

    def buffered(self) -> bool:
        return b"\n" in self.buffer

    def receive(self) -> dict[str, Any]:
        while not self.buffered():
            data = os.read(self.reader.fileno(), 65536)
            if not data:
                raise EOFError("Core execution disconnected")
            self.buffer += data
        line, self.buffer = self.buffer.split(b"\n", 1)
        return loads(line)

    def send(self, message: dict[str, Any]) -> None:
        self.writer.write(dumps(message) + b"\n")
        self.writer.flush()

    def call(self, kind: str, **parameters: Any) -> dict[str, Any]:
        self.send({"kind": kind, **parameters})
        return self.receive()


class DeclarationDriver:
    def get_benchmarker(self) -> Callable[..., NoReturn]:
        return self.reject

    @staticmethod
    def reject(*args: Any, **kwargs: Any) -> NoReturn:
        raise RuntimeError("Native control must submit physical work to Prologue execution")


class CpuDeclarations:
    @staticmethod
    def install(kernel_python: Path) -> None:
        import triton

        triton.runtime.driver.set_active(DeclarationDriver())

        # The fixed upstream Python declarations are retained; only their binary loader is replaced.
        sys.path.insert(0, str(kernel_python))
        loader = types.ModuleType("sgl_kernel.load_utils")
        loader.__package__ = "sgl_kernel"
        loader._load_architecture_specific_ops = CpuDeclarations.load_declarations
        loader._preload_cuda_library = CpuDeclarations.load_declarations
        sys.modules[loader.__name__] = loader

    @staticmethod
    def load_declarations() -> None:
        pass


def connect(path: Path, resources: ExitStack) -> ControlPeer:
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
    parser.add_argument("--socket", type=Path)
    parser.add_argument("--batch", action="store_true")
    arguments = parser.parse_args()

    # Native libraries also write directly to fd 1; reserve a separate descriptor for the protocol.
    with ExitStack() as resources:
        protocol = (None if arguments.socket else
                    resources.enter_context(os.fdopen(os.dup(sys.stdout.fileno()), "wb")))
        os.dup2(sys.stderr.fileno(), sys.stdout.fileno())
        peer = connect(arguments.socket, resources) if arguments.socket else ControlPeer(sys.stdin.buffer, protocol)

        os.environ["SGLANG_USE_CPU_ENGINE"] = "1"
        for variable in ("OMP_NUM_THREADS", "MKL_NUM_THREADS", "OPENBLAS_NUM_THREADS"):
            os.environ[variable] = "1"

        CpuDeclarations.install(arguments.kernel_python)

        from prologue.integrations.frameworks.sglang.control.workers import NativeWorkers

        NativeWorkers.run(peer, arguments.kernel_python, batch=arguments.batch)
