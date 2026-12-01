"""Local JSON framing shared by core transport and native worker call interfaces."""

import os
from typing import BinaryIO

from prologue.common.io import decode_json, encode_json

MAX_FRAME_BYTES = 8 * 1024 * 1024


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
            if self.buffer.find(b"\n", 0, MAX_FRAME_BYTES + 1) < 0 and len(self.buffer) > MAX_FRAME_BYTES:
                raise ValueError("control frame exceeds byte budget")
        line, self.buffer = self.buffer.split(b"\n", 1)
        return decode_json(line, limit=MAX_FRAME_BYTES)

    def send(self, message) -> None:
        frame = encode_json(message).encode("utf-8")
        if len(frame) > MAX_FRAME_BYTES:
            raise ValueError("control frame exceeds byte budget")
        self.writer.write(frame + b"\n")
        self.writer.flush()

    def call(self, kind: str, **parameters):
        self.send({"kind": kind, **parameters})
        return self.receive()
