"""Shared CPU-only wire fixtures for the Stage 1 and Stage 2 consumer suites."""

import hashlib
import os
import subprocess
from concurrent.futures import ThreadPoolExecutor
from contextlib import contextmanager, nullcontext
from pathlib import Path
from select import select
from tempfile import TemporaryDirectory

from prologue.common.control_peer import MAX_FRAME_BYTES, FramedUdsPeer, ManagementOp, ResidentClient
from prologue.common.diagnostic import ContractError
from prologue.integrations.frameworks.sglang.control.broker import Broker, WorkerCall, rank_reply

CONTRACT_SHA256 = "9cf2cd05396f2e3fc82e6d9f9807cae4a46a4d5b71526ce5c8a861dfbe1462da"


def fixture_timeout(seconds: float) -> float:
    # Sanitized executables take longer to hash and run.
    return 4 * seconds if os.environ.get("PROLOGUE_TEST_ASAN_PRELOAD") else seconds


def observation() -> dict:
    def scope(parent: int | None, role: str, ports: list[dict]) -> dict:
        return {"parent": parent, "role": role, "site": role, "implementation": "fixture",
                "parameters": {}, "constants": {}, "bindings": {},
                "work": {"phase": "idle", "context": {"source": -0.0, "raw": {"context_ref": 99}}},
                "ports": ports, "kv_accesses": [], "slot_accesses": []}

    kv_layout = {"start_layer": 0, "end_layer": 1}
    parallel = dict.fromkeys(("rank", "tp_rank", "pp_rank", "ep_rank"), 0)
    parallel.update(logical_tp=1, logical_pp=1, logical_ep=1)
    implementation = {
        "framework_revision": "4e155ecc31af486c2878af4943a41c8378f69525",
        "model": {}, "dtype": "float32", "load_format": "fixture",
        "page_size": 1, "allocator": "fixture", "attention_backend": "fixture", "disaggregation_mode": "none",
        "cache": {"disabled": True}, "scheduling": {"chunked_prefill": False, "mixed_batches": False},
    }
    environment = {
        "framework": "sglang", "implementation": implementation, "parallel": parallel,
        "device": "cpu", "torch": "fixture", "torch_cpu_fixture": "fixture", "kv_layout": kv_layout,
        "worker_roles": {"0": {"representative": 0, "modules": [], "kv_layout": kv_layout, "parallel": parallel}},
    }
    ports = [{"at": {"span": 0, "order": order}, "name": name, "direction": direction,
              "use": "control", "relation": "control"}
             for order, name, direction in ((0, "call.enter", "input"), (10, "call.return", "output"))]
    result = {
        "environment": environment,
        "resources": [{"kind": "thread", "role": "control", "identity": "host.0", "rank": 0,
                       "serial": True, "observed": True, "payload": []}],
        "scopes": [scope(None, "window", []), scope(0, "output_skip", ports)],
        "spans": [{"scope": 1, "resource": 0, "begin": 0, "end": 10, "kind": "host"}],
        "dependencies": [],
    }
    result["scopes"][1]["work"].update(
        members=[], live_batches=[], live_values=[], values={}, allocations={}, batch=None,
    )
    for field in ("resources", "scopes", "spans"):
        for identity, row in enumerate(result[field]):
            row["id"] = identity
    return result


class RankProgram:
    """A deterministic CPU rank parked at each of the engine-visible calls it emits."""

    def __init__(self, actions, *, context=None, hold=None, arrival_poll=False, rank=0):
        self.actions = list(actions)
        self.context = {} if context is None else context
        self.hold = hold
        self.arrival_poll = arrival_poll
        self.rank = rank
        self.waiting = None
        self.stage = "initialized"
        self.position = 0
        self.awaiting = {}

    def preflight_reply(self, identity, result):
        assert identity in self.awaiting, (identity, self.awaiting)
        if not isinstance(result, ContractError):
            rank_reply(self.awaiting[identity], result)

    def prepare_reset(self):
        assert all(call.message["kind"] in {"idle", "input"} and call.message["waiting"]
                   for call in self.awaiting.values()), self.awaiting
        self.awaiting.clear()

    def reply(self, identity, result):
        self.awaiting.pop(identity)
        assert self.waiting == identity, (self.waiting, identity, result)
        self.waiting = None
        if self.pending_operation == "input":
            assert result["value"]["arrivals"] == [0], result

    def advance(self, register, *, wait):
        if self.waiting is not None:
            if self.hold is not None and self.pending_operation == "input":
                if wait:
                    self.hold[0].set()
                    self.hold[1].wait(0.025)
                return "waiting", []
            return "quiescent", []
        if self.stage == "initialized":
            operation, args = "ready", {"phase": "initialized"}
            self.stage = "idle"
        elif self.stage == "idle":
            operation, args = "idle", {"waiting": not self.arrival_poll}
            self.stage = "input"
        elif self.stage == "input":
            if self.hold is not None and not self.arrival_poll:
                if wait:
                    self.hold[0].set()
                    self.hold[1].wait(0.025)
                return "waiting", []
            operation, args = "input", {"waiting": self.arrival_poll, "in_flow": False, "context": self.context,
                                        "poll_deadline_ns": None}
            self.stage = "actions"
        elif self.position < len(self.actions):
            operation, args = "action", self.actions[self.position].copy()
            self.position += 1
            args.setdefault("outputs", [{"request": 0, "finished": True, "emits_output": False, "generated_tokens": 0}]
                            if self.position == len(self.actions) else [])
        else:
            operation, args = "idle", {"waiting": True}
        call = register(self.rank, operation, args)
        self.waiting = tuple(call["call_id"])
        self.awaiting[self.waiting] = WorkerCall("call", {"kind": operation, **args}, self.rank)
        self.pending_operation = operation
        return "ready", [call]


@contextmanager
def resident(binary, parent=None, *, max_frame=MAX_FRAME_BYTES, launcher=(), executable_identity=None,
             env=None, pass_fds=()):
    with TemporaryDirectory(dir=parent, prefix="plg-") as directory:
        address = Path(directory) / "m.sock"
        digest = hashlib.sha256((executable_identity or binary).read_bytes()).hexdigest()
        with subprocess.Popen([*launcher, binary, "serve", "--socket", address], stdout=subprocess.PIPE,
                              stderr=subprocess.PIPE, stdin=subprocess.DEVNULL, env=env, pass_fds=pass_fds) as process:
            try:
                assert select([process.stdout], [], [], 5)[0], "resident startup timeout"
                line = process.stdout.readline()
                assert line == b"ready\n", (line, process.stderr.read())
                with ResidentClient.connect(address, digest, max_frame=max_frame) as client:
                    yield client, address, digest, process
                    try:
                        client.request(ManagementOp.SHUTDOWN, {}, timeout=2)
                    except (EOFError, OSError):
                        pass
                assert process.wait(timeout=3) == 0, process.stderr.read()
            finally:
                if process.poll() is None:
                    process.terminate()


@contextmanager
def broker(path, start, *, broker_type=Broker):
    def serve(listener):
        with FramedUdsPeer.accept(listener) as peer:
            peer.socket.settimeout(5)
            broker_type(peer, CONTRACT_SHA256, start).run()

    with FramedUdsPeer.listen(path) as listener, ThreadPoolExecutor(max_workers=1) as executor:
        listener.settimeout(5)
        future = executor.submit(serve, listener)
        yield
        future.result(timeout=5)


@contextmanager
def rank_program(actions, *, context=None, hold=None, arrival_poll=False):
    def factory(plan, roles, epoch):
        assert len(roles) == 1
        program = RankProgram(actions, context=context, hold=hold, arrival_poll=arrival_poll, rank=next(iter(roles)))
        return nullcontext(program)
    yield factory


def simulate_input(task, structure, endpoint, basis, *, outputs=None, storage=2**63 - 1, margins=False, scan=False):
    socket_path = str(endpoint) if endpoint else ""
    return {"task_path": str(task), "structure_path": str(structure), "broker_socket": socket_path,
            "basis": basis, "limits": {"storage_bytes": storage, "max_same_ns_events": 1_000_000},
            "scan_gaps": scan, "poll_margins": margins, "outputs": {} if outputs is None else outputs}


def simulate_resident(client, inputs, *, identity="fixture"):
    return client.request(ManagementOp.RUN_JOB, {"job_id": identity, "kind": "simulate", "input": inputs}, timeout=5)
