"""Local JSON framing shared by core transport and native worker call interfaces."""

import json
import os
from typing import BinaryIO

try:
    from orjson import dumps, loads
except ImportError:
    loads = json.loads

    def dumps(value):
        return json.dumps(value, separators=(",", ":"), allow_nan=False).encode()


class ControlPeer:
    def __init__(self, reader: BinaryIO, writer: BinaryIO) -> None:
        self.reader = reader
        self.writer = writer
        self.buffer = b""

    def buffered(self) -> bool:
        return b"\n" in self.buffer

    def receive(self):
        while not self.buffered():
            data = os.read(self.reader.fileno(), 65536)
            if not data:
                raise EOFError("Core execution disconnected")
            self.buffer += data
        line, self.buffer = self.buffer.split(b"\n", 1)
        return loads(line)

    def send(self, message) -> None:
        self.writer.write(dumps(message) + b"\n")
        self.writer.flush()

    def call(self, kind: str, **parameters):
        self.send({"kind": kind, **parameters})
        return self.receive()
