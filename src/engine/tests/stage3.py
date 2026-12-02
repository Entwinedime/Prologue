"""Exercise the resident engine, atomic Worker turns and seeded transport oracles."""

import hashlib
import os
import random
import socket
import struct
import subprocess
import sys
from concurrent.futures import ThreadPoolExecutor
from contextlib import ExitStack, contextmanager, nullcontext, redirect_stdout, suppress
from io import StringIO
from multiprocessing import get_context
from pathlib import Path
from select import select
from tempfile import TemporaryDirectory
from threading import Event
from types import SimpleNamespace
from unittest.mock import patch

from prologue.common.control_peer import MAX_FRAME_BYTES, FramedUdsPeer, ManagementOp, ProtocolError, ResidentClient
from prologue.common.diagnostic import ContractError, ErrorCode
from prologue.common.io import DigestDomain, content_id, decode_json, encode_json, read_json, write_json
from prologue.host.libraries.release import template_projection
from prologue.host.runtime.docker import DockerImage
from prologue.host.runtime.limits import OperationLimit, ram_scratch_root
from prologue.host.runtime.native import NativeEngineRunner
from prologue.host.workflow.options import PredictionOptions
from prologue.host.workflow.prediction import PredictionSession, ResidentPrediction
from prologue.integrations.frameworks.sglang.control.broker import (
    Broker,
    NativeCalls,
    NativeStopped,
    RankFailure,
    WorkerCall,
    terminal,
)
from stage_fixtures import (
    CONTRACT_SHA256,
    RankProgram,
    broker,
    observation,
    rank_program,
    resident,
    simulate_input,
    simulate_resident,
)

DEFAULT_SEED = 0x535441474533


def seeded() -> tuple[int, random.Random]:
    seed = int(os.environ.get("PROLOGUE_PBT_SEED", hex(DEFAULT_SEED)), 0)
    return seed, random.Random(seed)


def raises(code, operation, *args, **kwargs):
    try:
        operation(*args, **kwargs)
    except ContractError as error:
        assert error.code == code, (code, error.code, error.pointer, str(error))
        return error
    raise AssertionError(f"expected {code}")


def receive_raw(peer: socket.socket) -> tuple[int, dict]:
    def read_exact(n):
        data = bytearray()
        while len(data) < n:
            part = peer.recv(n - len(data))
            assert part, (n, data)
            data.extend(part)
        return bytes(data)
    (length,) = struct.unpack(">I", read_exact(4))
    return length, decode_json(read_exact(length))


def frame(row: dict) -> bytes:
    payload = encode_json(row).encode("utf-8")
    return struct.pack(">I", len(payload)) + payload


def hello(nonce="测试", limit=MAX_FRAME_BYTES, identity=1):
    return {"v": 2, "id": identity, "op": "hello", "body": {"role": "host", "nonce": nonce, "max_frame": limit}}


def raw_client(address: Path) -> socket.socket:
    peer = socket.socket(socket.AF_UNIX, socket.SOCK_STREAM)
    peer.settimeout(3)
    peer.connect(str(address))
    return peer


def framing_oracle(address, digest):
    seed, rng = seeded()
    for case in range(224):
        with raw_client(address) as peer:
            variant = case % 7
            nonce = "".join(rng.choices(["a", "c", "é", "中", "🚀", "\t"], k=rng.randrange(1, 12)))
            row = hello(nonce, limit=rng.choice((256, 512, MAX_FRAME_BYTES)))
            if variant == 0:
                row["body"]["max_frame"] = rng.choice((255, MAX_FRAME_BYTES + 1, True, 256.0))
            elif variant == 1:
                row["extra"] = True
            encoded = frame(row)
            if variant == 2:
                encoded = encoded[:rng.randrange(1, len(encoded))]
            elif variant == 3:
                encoded = struct.pack(">I", rng.choice((0, MAX_FRAME_BYTES + 1, 0xFFFFFFFF)))
            elif variant == 4:
                encoded = struct.pack(">I", 2) + b"\xff\xff"
            position = 0
            while position < len(encoded):
                step = rng.randrange(1, 12)
                peer.sendall(encoded[position:position + step])
                position += step
            if variant in (2, 3, 4):
                peer.shutdown(socket.SHUT_WR)
                assert peer.recv(1) == b"", (seed, case)
                continue
            size, answer = receive_raw(peer)
            assert size <= MAX_FRAME_BYTES and answer["id"] == row["id"], (seed, case, answer)
            if variant in (0, 1):
                assert answer["ok"] is False
            else:
                assert answer["body"] == {"role": "engine", "nonce": nonce, "engine_sha256": digest,
                                          "max_frame": row["body"]["max_frame"]}
    print(f"stage3 framing oracle PASS seed={seed} cases=224")


def worker_vectors(path):
    with broker(path, lambda *_: nullcontext(None)):
        with FramedUdsPeer.connect(path) as peer:
            def turn(number, command, epoch=3, job="epoch-vector"):
                peer.send({"v": 2, "job_id": job, "world_epoch": epoch, "turn": number, "kind": "turn",
                           "body": {"command": command, "replies": []}})
                return peer.receive()

            command = {"op": "hello", "abi_id": "sglang", "sglang_contract_digest": CONTRACT_SHA256,
                       "rank_roles": [], "plan_nonce": "fixture"}
            assert turn(1, command)["body"]["ack"] == {"op": "hello", "ok": True, "plan_nonce": "fixture"}
            reset = turn(2, {"op": "reset", "next_epoch": 4})
            assert reset["world_epoch"] == 3 and reset["body"]["ack"] == {"op": "reset", "ok": True, "next_epoch": 4}
            assert turn(1, command, epoch=4, job="next")["body"]["ack"]["ok"]
            assert turn(2, {"op": "teardown", "reason": "fixture"}, epoch=4, job="next")["body"]["ack"]["ok"]

    with broker(path, lambda *_: nullcontext(None)):
        with FramedUdsPeer.connect(path) as peer:
            turn(1, command | {"rank_roles": [{"rank": 0, "role": "fixture/0"}]})
            assert turn(2, {"op": "advance"})["body"]["calls"][0]["args"] == {"phase": "bootstrap"}
            result = turn(3, {"op": "reset", "next_epoch": 4})
            assert result["world_epoch"] == 3
            assert result["body"]["ack"]["error"] == {
                "code": "control_reset_failed", "pointer": "/world_epoch", "detail": "live bootstrap calls at reset"}
            try:
                peer.receive()
            except EOFError:
                pass
            else:
                raise AssertionError("failed reset did not close the Broker")

    value = {"call_id": [3, 0, 7], "ok": True, "result": {"type": "unit", "value": None}}
    assert terminal(value, 3)[0] == (3, 0, 7)
    failure = {"code": "invalid_reference", "pointer": "/ticket", "detail": "unknown ticket"}
    assert terminal({"call_id": [3, 0, 7], "ok": False, "error": failure}, 3)[1].code == ErrorCode.INVALID_REFERENCE
    for bad in (value | {"error": failure}, value | {"result": {"type": "unit", "value": 0}}):
        try:
            terminal(bad, 3)
        except ValueError:
            pass
        else:
            raise AssertionError("invalid terminal reply was accepted")


def management_response_vectors(digest):
    witness = {"gate": "input", "margin_ns": 0, "pending_count": 0, "poll_action_id": 3, "poll_ns": 0,
               "readiness_id": "instance/ingress/0", "ready_ns": 0}
    gates = [{"gate": name, "poll_count": int(name == "input"), "exact_ties": int(name == "input"),
              "ready_min_nonnegative": witness if name == "input" else None,
              "miss_max_negative": None, "terminal_pending_count": 0}
             for name in ("input", "completed", "pd_ready")]
    output = {"role": "result", "path": "/result.json", "bytes": 1, "sha256": digest, "complete": True}
    result = {"now_ns": 1, "summary": {}, "gap_count": 0, "outputs": [output], "poll_margins": {"by_gate": gates}}
    job = {"job_id": "receipt", "kind": "simulate", "input": {
        "poll_margins": True, "outputs": {"result_path": "/result.json"},
    }}
    malformed = [
        result | {"poll_margins": {"by_gate": [gates[1], gates[0], gates[2]]}},
        result | {"poll_margins": {"by_gate": [gates[0] | {"miss_max_negative": witness | {
            "ready_ns": 1, "margin_ns": -1, "pending_count": 0}}, *gates[1:]]}},
        result | {"outputs": [output | {"path": "/elsewhere.json"}]},
        result | {"outputs": [output, output]},
        result | {"outputs": [output | {"bytes": True}]},
        {key: value for key, value in result.items() if key != "poll_margins"},
        result | {"poll_margins": {"by_gate": [gates[0] | {"ready_min_nonnegative": witness | {"extra": 1}},
                                                *gates[1:]]}},
        result | {"gaps": []},
    ]
    trace = output | {"role": "trace", "path": "/trace.jsonl"}
    inputs = output | {"role": "execution_inputs", "path": "/inputs.jsonl"}
    extra = [
        (job | {"input": {"poll_margins": True,
                          "outputs": {"result_path": output["path"], "trace_path": trace["path"]}}},
         "done", result | {"outputs": [trace, output]}),
        (job | {"input": {"poll_margins": False, "outputs": {"trace_path": trace["path"],
                                                           "execution_inputs_path": inputs["path"]}}},
         "cancelled", {"diagnostic": {"code": "cancelled", "pointer": "", "detail": "cancelled"},
                       "cleanup_confirmed": True, "partial_outputs": [
                           inputs | {"complete": False}, trace | {"complete": False}]}),
        (job | {"kind": "expand_action", "input": {}}, "done", {"layout_id": "g" * 64, "graph": {}}),
        (job | {"input": {"poll_margins": False, "outputs": {}}}, "gap",
         {"now_ns": 0, "summary": {}, "gap_count": 1, "outputs": [], "gaps": [
             {"kind": "structural", "action_id": 0, "reason": "unmatched_conditions", "body": {}}]}),
    ]
    stall_witness = {"t": 0, "consumed_budget": 1, "reason": "no_progress_cycle", "frontier": [0]}
    stall_error = {"code": "timeline_stalled", "pointer": "/limits/max_same_ns_events",
                   "detail": encode_json(stall_witness)}
    stalled = {"diagnostic": stall_error, "cleanup_confirmed": True, "partial_outputs": [],
               "poll_margins": result["poll_margins"]}
    extra.extend((job, "stalled", stalled | {"diagnostic": stall_error | change}) for change in (
        {"code": "cancelled"}, {"pointer": ""}, {"detail": "invalid JSON"},
        *({"detail": encode_json(stall_witness | change)} for change in (
            {"extra": 0}, {"t": -1}, {"consumed_budget": 0}, {"reason": "timeout"}, {"frontier": {}},
        )),
    ))
    with ThreadPoolExecutor(max_workers=1) as executor:
        for request_job, status, body in [(job, "done", row) for row in [result, *malformed]] + [
            (job, "stalled", stalled), *extra,
        ]:
            client_socket, server_socket = socket.socketpair()
            with FramedUdsPeer(client_socket) as client_peer, FramedUdsPeer(server_socket) as server:
                connecting = executor.submit(ResidentClient, client_peer, digest)
                hello = server.receive()
                server.send({"v": 2, "id": hello["id"], "ok": True, "body": {
                    "role": "engine", "nonce": hello["body"]["nonce"], "engine_sha256": digest, "max_frame": 4096,
                }})
                with connecting.result(timeout=2) as client:
                    assert client_peer.max_frame == 4096
                    request = client.submit(ManagementOp.RUN_JOB, request_job)
                    incoming = server.receive()
                    server.send({"v": 2, "id": incoming["id"], "ok": True,
                                 "body": {"job_id": job["job_id"], "status": status, "result": body}})
                    if body is result or body is stalled:
                        assert request.result(timeout=2)["result"] == body
                        continue
                    try:
                        request.result(timeout=2)
                    except ProtocolError:
                        pass
                    else:
                        raise AssertionError(f"accepted malformed simulation response {body}")


def serving_assets(root, binary):
    facts = observation()
    native, graph, library = (root / name for name in ("native.json", "graph.json", "0.json"))
    write_json(native, facts)
    for verb, source, target in (("project", native, graph), ("compile-templates", graph, library)):
        subprocess.run([binary, verb, source, target], check=True, capture_output=True, timeout=3)
    template = template_projection(read_json(library))
    [entry] = template["entries"]
    action = {"action": entry["action"], "condition": entry["condition"], "work": facts["scopes"][1]["work"],
              "parameters": {}}
    task = root / "task.json"
    write_json(task, {
        "template_sources": [{key: template[key] for key in ("domain", "local_domain", "resources")}],
        "instances": [{"id": "instance", "mode": "none", "expert_routes": [], "settings": {
            "max_running_requests": 1, "max_total_tokens": 16, "page_size": 1, "max_prefill_tokens": 16,
            "prefill_chunk_tokens": 0}, "participants": [{"id": "instance/0", "rank": 0, "template": 0,
                                                         "environment": facts["environment"]}],
            "control": {"disable_radix_cache": True, "mixed_batches": False,
                        "moe_a2a_backend": "none", "deepep_mode": "none"}}],
        "workload": {"prefixes": {}, "requests": [{"id": "request", "arrival_ns": 0,
                                                  "prompt_tokens": 1, "output_tokens": 1}]},
    })
    return task, library, action, template


def no_rank_inputs(root):
    task = root / "empty.json"
    write_json(task, {"template_sources": [], "instances": [], "workload": {"prefixes": {}, "requests": []}})
    return simulate_input(task, root, None, {"mode": "nominal"}, storage=0, margins=True)


def limits_vectors(client, address, digest, root):
    for limit in (256, MAX_FRAME_BYTES):
        with ResidentClient.connect(address, digest, max_frame=limit):
            pass
    for limit in (255, MAX_FRAME_BYTES + 1):
        raises(ErrorCode.INVALID_VALUE, ResidentClient.connect, address, digest, max_frame=limit)

    with raw_client(address) as peer:
        peer.sendall(frame(hello(nonce="\x01" * 64, limit=256)))
        _, rejected = receive_raw(peer)
        assert rejected["id"] == 1 and rejected["ok"] is False and rejected["error"]["pointer"] == "/body/nonce"
        peer.sendall(frame(hello(nonce="\x01" * 10 + "abcd", limit=256, identity=2)))
        _, accepted = receive_raw(peer)
        assert accepted["ok"] and accepted["body"]["nonce"] == "\x01" * 10 + "abcd"
        samples = (
            (b'{"v":2,"id":3,"op":"shutdown","body":{"nested":{"a":0,"a":1}}}', "invalid_value", "/body/nested/a"),
            (b'{"v":2,"id":4,"op":"shutdown","body":{"number":9223372036854775808}}', "overflow", "/body/number"),
        )
        for request_id, (payload, code, pointer) in enumerate(samples, start=3):
            peer.sendall(struct.pack(">I", len(payload)) + payload)
            _, rejected = receive_raw(peer)
            assert rejected["id"] == request_id and rejected["ok"] is False
            assert (rejected["error"]["code"], rejected["error"]["pointer"]) == (code, pointer)
        peer.sendall(frame(hello(limit=256, identity=4)))
        assert receive_raw(peer)[1]["error"]["pointer"] == "/id"

    with raw_client(address) as peer:
        payload = b'{"v":2,"id":1,"id":2,"op":"shutdown","body":{}}'
        peer.sendall(struct.pack(">I", len(payload)) + payload)
        assert peer.recv(1) == b""

    inputs = no_rank_inputs(root)
    job = {"job_id": "结果🌔", "kind": "simulate", "input": inputs}
    with raw_client(address) as peer:
        peer.sendall(frame(hello()))
        receive_raw(peer)
        peer.sendall(frame({"v": 2, "id": 2, "op": "run_job", "body": job}))
        exact, answer = receive_raw(peer)
        assert answer["ok"], answer
        assert answer["body"]["result"]["poll_margins"]["by_gate"][0]["gate"] == "input"

    for offered in (exact, exact - 1):
        with raw_client(address) as peer:
            peer.sendall(frame(hello(limit=offered)))
            assert receive_raw(peer)[1]["ok"]
            peer.sendall(frame({"v": 2, "id": 2, "op": "run_job", "body": job}))
            size, response = receive_raw(peer)
            if offered == exact:
                assert (size, response) == (exact, answer)
            else:
                assert size <= 140 and response == {"v": 2, "id": 2, "ok": False, "error": {
                    "code": "frame_too_large", "pointer": "", "detail": "response exceeds negotiated max_frame"}}
            peer.sendall(frame({"v": 2, "id": 3, "op": "cancel_job", "body": {"job_id": job["job_id"]}}))
            assert receive_raw(peer)[1]["body"]["state"] == "already_finished"
    with raw_client(address) as peer:
        peer.sendall(frame(hello(limit=256)))
        assert receive_raw(peer)[1]["ok"]
        malformed = {"v": 2, "id": 2, "op": "shutdown", "body": {"é" * 98: 0}}
        peer.sendall(frame(malformed))
        size, response = receive_raw(peer)
        assert size <= 140 and response["error"]["code"] == "frame_too_large"
        peer.sendall(frame({"v": 2, "id": 3, "op": "cancel_job", "body": {"job_id": "absent"}}))
        assert receive_raw(peer)[1]["error"]["code"] == "invalid_reference"
    path = root / "forbidden-output"
    rejected = inputs | {"outputs": {"result_path": str(path / "result.json")}}
    failure = raises(ErrorCode.ALLOWANCE_EXHAUSTED, simulate_resident, client, rejected, identity="reject")
    assert failure.pointer == "/body/input/limits/storage_bytes"
    assert not path.exists()


def expansion_vectors(client, binary, root, library, action, template):
    invocation = root / "expand.json"
    offline = root / "offline.json"
    write_json(invocation, action | {"environment": observation()["environment"],
        "resources": template["resources"], "identity": "resident/expand", "storage": {}, "pools": {}})
    subprocess.run([binary, "instantiate", library, invocation, offline], check=True, capture_output=True, timeout=3)
    inputs = {"structure_path": str(library), "action_path": str(invocation), "storage_bytes": 0}
    job = {"job_id": "expand", "kind": "expand_action", "input": inputs}
    inline = client.request(ManagementOp.RUN_JOB, job, timeout=3)
    assert inline["status"] == "done" and inline["result"]["graph"] == read_json(offline)
    path = root / "new-output" / "graph.json"
    rejected = job | {"job_id": "expand-rejected", "input": inputs | {"result_path": str(path)}}
    failure = raises(ErrorCode.ALLOWANCE_EXHAUSTED, client.request, ManagementOp.RUN_JOB, rejected, timeout=3)
    assert failure.pointer == "/body/input/storage_bytes"
    assert not path.parent.exists()
    stored = client.request(ManagementOp.RUN_JOB, rejected | {"job_id": "expand-stored",
        "input": rejected["input"] | {"storage_bytes": 1_000_000}}, timeout=3)
    receipt = stored["result"]["output"]
    assert stored["result"]["layout_id"] == inline["result"]["layout_id"] and receipt["complete"] is True
    assert receipt["bytes"] == path.stat().st_size
    assert receipt["sha256"] == hashlib.sha256(path.read_bytes()).hexdigest()


def ownership_oracle(owner, other, inputs, hold):
    seed, rng = seeded()
    job = {"job_id": "owned", "kind": "simulate", "input": inputs}
    future = owner.submit(ManagementOp.RUN_JOB, job)
    assert hold[0].wait(3), "worker did not reach waiting"
    operations = [
        (ManagementOp.RUN_JOB, job | {"job_id": "anonymous"}),
        (ManagementOp.CANCEL_JOB, {"job_id": "owned"}), (ManagementOp.SHUTDOWN, {}),
    ]
    for case in range(88):
        operation, body = rng.choice(operations)
        try:
            raises(ErrorCode.CONFLICT, other.request, operation, body, timeout=2)
        except AssertionError as failure:
            raise AssertionError((seed, case, operation)) from failure
    assert owner.request(ManagementOp.CANCEL_JOB, {"job_id": "owned"}, timeout=2)["state"] == "cancelling"
    hold[1].set()
    outcome = future.result(timeout=2)
    assert outcome["status"] == "cancelled" and outcome["result"]["cleanup_confirmed"] is False
    assert owner.request(ManagementOp.CANCEL_JOB, {"job_id": "owned"}, timeout=2)["state"] == "already_finished"
    print(f"stage3 ownership oracle PASS seed={seed} transitions=90")


def credential_vectors(address, binary, root, digest):
    if os.geteuid() != 0:
        with ResidentClient.connect(address, digest):
            pass
        return
    # Make only this disposable socket reachable so the accepted credentials decide the test.
    address.parent.chmod(0o711)
    address.chmod(0o777)
    try:
        script = """import socket,sys
p=socket.socket(socket.AF_UNIX); p.settimeout(2); p.connect(sys.argv[1])
assert p.recv(1)==b''
"""
        subprocess.run([sys.executable, "-c", script, address], user=65534, group=65534,
                       check=True, timeout=3)
    finally:
        address.parent.chmod(0o700)
    directory = root / "uid"
    directory.mkdir(mode=0o700)
    root.chmod(0o711)
    os.chown(directory, 65534, 65534)
    script = """import os, subprocess, sys
from pathlib import Path
from select import select
from prologue.common.control_peer import ManagementOp, ResidentClient
assert os.geteuid()==65534
with subprocess.Popen([sys.argv[1],'serve','--socket',sys.argv[2]],stdout=subprocess.PIPE) as engine:
    try:
        assert engine.stdout.readline()==b'ready\\n'
        with ResidentClient.connect(Path(sys.argv[2]),sys.argv[3]) as client:
            assert client.request(ManagementOp.SHUTDOWN,{},timeout=2)=={'state':'closed'}
        assert engine.wait(timeout=2)==0
    finally:
        if engine.poll() is None: engine.terminate()
"""
    subprocess.run([sys.executable, "-c", script, binary, directory / "owner.sock", digest],
                   user=65534, group=65534, check=True, timeout=4)
    root.chmod(0o700)


def zero_quota_host(binary, root, task, library, action):
    from prologue.host.cli.cli import main
    from prologue.host.registry import AdapterRegistry

    scratch_paths = []

    def start_broker(self, scratch, output, deadline, resources, *, image_id, control_command, persistent, ledger=None):
        assert (image_id, control_command) == ("fixture", ("fixture",))
        assert scratch.parent == ram_scratch_root() and scratch.stat().st_mode & 0o777 == 0o700
        scratch_paths.append(scratch)
        endpoint = scratch / "worker.sock"
        program = resources.enter_context(rank_program([action]))
        resources.enter_context(broker(endpoint, program))
        return endpoint

    document = read_json(task)
    costs = root / "host-costs.json"
    write_json(costs, {"domains": []})
    release = SimpleNamespace(root=root / "release", templates=object(), costs=costs)

    @contextmanager
    def command(args):
        args.release, args.source = release, document
        yield None, SimpleNamespace(images=lambda _: {}, prediction=lambda *_: source)

    source = SimpleNamespace(
        binding=SimpleNamespace(paths=[library], definitions=None), document=lambda: document,
        control_command=("fixture",), require_control=lambda image: image["Id"],
    )
    output = root / "zero-quota"
    arguments = ["predict", "run", "--input", str(task), "--libraries", str(release.root),
                 "--output", str(output), "--binary", str(binary), "--timeout", "4",
                 "--storage-bytes", "0", "--poll-margins"]
    with (
        patch.object(AdapterRegistry, "command", command),
        patch.object(DockerImage, "inspect", return_value={"Id": "fixture"}),
        patch.object(ResidentPrediction, "start_broker", start_broker),
    ):
        with redirect_stdout(StringIO()) as captured:
            assert main([*arguments, "--nominal"]) == 0
        assert decode_json(captured.getvalue())["result"]["now_ns"] == 1
        with redirect_stdout(StringIO()) as captured:
            assert main(arguments) == 1
        outcome = decode_json(captured.getvalue())
        assert outcome["status"] == "cost_diagnostic" and outcome["error"]["code"] == "unmodeled"
    assert not output.exists() and len(scratch_paths) == 2 and all(not path.exists() for path in scratch_paths)


def invalid_turns(binary, root, task, action):
    unit = {"type": "unit", "value": None}

    class InvalidProgram(RankProgram):
        def reply(self, identity, result):
            assert self.stage != "actions" or self.waiting == identity, (identity, result)
            super().reply(identity, result)

        def advance(self, register, *, wait):
            stage = "idle" if self.priming else "actions"
            if self.stage == stage and self.waiting is None:
                if self.reject == "ready":
                    return "ready", []
                calls = []
                if self.mixed:
                    calls.append(register(0, "resource", {"call": "state_slots", "operation": "declare",
                        "args": {"field": "fixture", "capacity": 1}}))
                if self.reject == "clock":
                    calls.append(register(0, "clock", {}))
                    self.waiting = tuple(calls[-1]["call_id"])
                    self.pending_operation = "clock"
                else:
                    calls.append(register(0, *self.reject))
                for call in calls:
                    self.awaiting[tuple(call["call_id"])] = WorkerCall(
                        "call", {"kind": call["op"], **call["args"]}, 0,
                    )
                return "ready", calls
            return super().advance(register, wait=wait)

    release = ("resource", {"call": "release_pages", "operation": unit, "args": {"pages": [999]}})
    samples = (
        ("ready", ErrorCode.INVALID_VALUE, False),
        (release, ErrorCode.INVALID_REFERENCE, False),
        (release, ErrorCode.INVALID_REFERENCE, True),
        (("wake", {"groups": ["absent"]}), ErrorCode.INVALID_VALUE, True),
        (("action", action | {"parameters": {"rows": "invalid"}, "outputs": []}), ErrorCode.INVALID_VALUE, True),
        (("collective", {"operation": "all_reduce", "group": [0], "sequence": 0,
           "operand": {"dtype": "int64", "shape": [2], "bytes": 8, "binding": "x"}}), ErrorCode.INVALID_VALUE, True),
        (("transport.wait", {"ticket": {"world_epoch": 1, "rank": 0, "key": ["unknown", 0, 1, 0, 0]}}),
         ErrorCode.INVALID_REFERENCE, True),
        (("action", action | {"action": "segment", "condition": {}, "outputs": []}), ErrorCode.INVALID_VALUE, True),
        (("action", action | {"work": action["work"] | {"bindings": []}}), ErrorCode.INVALID_VALUE, True),
        (("action", action | {"work": action["work"] | {"bindings": {"transport_order": [True]}}}),
         ErrorCode.INVALID_VALUE, True),
        (("action", action | {"action": "query", "condition": {"query": "transport"}}), ErrorCode.INVALID_VALUE, True),
        (("wake", {"groups": ["instance/0"]}), ErrorCode.INVALID_VALUE, True),
        ("clock", ErrorCode.TIMELINE_STALLED, False),
    )
    with resident(binary) as (client, *_):
        for index, (reject, code, mixed) in enumerate(samples):
            path = root / f"invalid-{index}.sock"
            rejected = []

            class RecordingBroker(Broker):
                def _finish(self, turn, rejected=rejected):
                    [pending_trace] = root.glob(".prologue-*.tmp")
                    assert b'"kind":"resource"' not in pending_trace.read_bytes()
                    rejected.extend(turn.replies)
                    return super()._finish(turn)

            priming = index >= len(samples) - 2

            def factory(plan, roles, epoch, reject=reject, mixed=mixed, priming=priming):
                world = InvalidProgram([action])
                world.reject = reject
                world.mixed = mixed
                world.priming = priming
                return nullcontext(world)
            with broker(path, factory, broker_type=RecordingBroker):
                output = root / f"invalid-{index}.json"
                trace = output.with_suffix(".jsonl")
                inputs = simulate_input(task, root, path, {"mode": "nominal"},
                    outputs={"result_path": str(output), "trace_path": str(trace)})
                if reject == "clock":
                    inputs["limits"]["max_same_ns_events"] = 8
                    terminal = simulate_resident(client, inputs, identity="priming-loop")
                    assert terminal["status"] == "stalled" and not output.exists()
                    diagnostic = terminal["result"]["diagnostic"]
                    assert diagnostic["code"] == code.value
                    assert decode_json(diagnostic["detail"])["consumed_budget"] == 8
                    continue
                failure = raises(code, simulate_resident, client, inputs, identity=f"invalid-{index}")
                assert not output.exists() and not trace.exists() and not list(root.glob(".prologue-*.tmp"))
                first_sequence = 2 if priming else 4
                rejected_count = 0 if reject == "ready" else 2 if mixed else 1
                expected = [{"call_id": [1, 0, sequence], "ok": False, "error": failure.document()}
                            for sequence in range(first_sequence, first_sequence + rejected_count)]
                assert rejected == expected, (reject, rejected)


@contextmanager
def rank_pipes(program, groups, *, drain_check=lambda rank: None):
    context = get_context("fork")
    pipes = [context.Pipe() for _ in groups]

    def run(rank):
        for index, (parent, child) in enumerate(pipes):
            parent.close()
            if index != rank:
                child.close()
        connection = pipes[rank][1]

        def exchange(operation, message):
            connection.send((operation, message))
            value = connection.recv()
            if isinstance(value, NativeStopped):
                raise value
            return value

        try:
            program(rank, exchange)
        except NativeStopped as stop:
            if stop.confirm:
                connection.send(("stopped", drain_check(rank)))
        except EOFError:
            pass
        finally:
            connection.close()

    processes = [context.Process(target=run, args=(rank,)) for rank in range(len(groups))]
    for process in processes:
        process.start()
    for _, child in pipes:
        child.close()
    world = NativeCalls([parent for parent, _ in pipes], SimpleNamespace(processes=processes), groups)
    try:
        yield world
    finally:
        world.close()
        for parent, _ in pipes:
            parent.close()
        for process in processes:
            process.join(0.05)
            if process.is_alive():
                process.terminate()
                process.join(1)
            process.close()


def rank_send_failures():
    groups = [{"rank": 7, "id": "instance/0", "members": (0,), "ingress": True}]
    for phase in ("collective_post", "collective_wait", "messages"):
        parent, child = get_context("fork").Pipe()
        sentinel, writer = os.pipe()
        with parent, child, ExitStack() as resources:
            resources.callback(os.close, sentinel)
            resources.callback(os.close, writer)
            process = SimpleNamespace(sentinel=sentinel, join=lambda **_: None, pid=123, exitcode=17)
            world = NativeCalls([parent], SimpleNamespace(processes=[process]), groups)
            resources.callback(world.close)
            message = {"kind": "broadcast", "members": (0,), "group": "tp_cpu",
                       "source": 0, "values": [1], "dtype": "int64", "shape": [1], "bytes": 8}
            if phase == "collective_wait":
                world.collectives.post(0, message)
                handle = child.recv()
            child.close()
            try:
                if phase == "collective_post":
                    world.collectives.post(0, message)
                elif phase == "collective_wait":
                    world.receive_worker(parent, 0, phase, handle)
                else:
                    world.receive_worker(parent, 0, phase, {"deliveries": [], "completion": None})
            except RankFailure as error:
                assert "rank 7" in str(error) and "exitcode=17" in str(error), (phase, error)
            else:
                raise AssertionError(f"{phase} hid a rank exit")


def interrupted_hello(binary, root, task):
    path = root / "hello.sock"
    inputs = simulate_input(task, root, path, {"mode": "nominal"}, storage=0)
    with FramedUdsPeer.listen(path) as listener, resident(binary) as (client, *_):
        request = client.submit(ManagementOp.RUN_JOB, {"job_id": "cancel-hello", "kind": "simulate", "input": inputs})
        listener.settimeout(2)
        with FramedUdsPeer.accept(listener) as worker:
            worker.socket.settimeout(2)
            assert worker.receive()["body"]["command"]["op"] == "hello"
            acknowledgement = client.request(ManagementOp.CANCEL_JOB, {"job_id": "cancel-hello"}, timeout=2)
            assert acknowledgement["state"] == "cancelling"
            cancelled = request.result(timeout=2)
            assert cancelled["status"] == "cancelled" and cancelled["result"]["cleanup_confirmed"] is False
            assert worker.socket.recv(1) == b""

    with FramedUdsPeer.listen(path) as listener, resident(binary) as (client, *_):
        request = client.submit(ManagementOp.RUN_JOB, {"job_id": "bad-nonce", "kind": "simulate", "input": inputs})
        listener.settimeout(2)
        with FramedUdsPeer.accept(listener) as worker:
            worker.socket.settimeout(2)
            incoming = worker.receive()
            worker.send(incoming | {"kind": "reply", "body": {"progress": "quiescent", "calls": [],
                        "ack": {"op": "hello", "ok": True, "plan_nonce": "wrong"}}})
            ending = worker.receive()
            assert ending["turn"] == 2 and ending["body"]["command"]["op"] == "teardown"
            worker.send(ending | {"kind": "reply", "body": {"progress": "quiescent", "calls": [],
                        "ack": {"op": "teardown", "ok": True}}})
            failure = raises(ErrorCode.INVALID_VALUE, request.result, timeout=2)
            assert failure.pointer == "/body/ack/plan_nonce"


def rank_crash_and_dirty_reset(binary, root, task):
    groups = [{"rank": 0, "instance": "instance", "id": "instance/0", "members": (0,), "ingress": True}]
    crashes = []

    def crash(rank, exchange):
        exchange("send", {"kind": "ready"})
        exchange("call", {"kind": "idle", "waiting": True})
        assert exchange("call", {"kind": "input", "waiting": False, "in_flow": False,
                                 "context": {}, "poll_deadline_ns": None})["arrivals"] == [0]
        os._exit(1)

    class RecordingBroker(Broker):
        def run(self):
            try:
                super().run()
            except ProtocolError as error:
                crashes.append(str(error))

    endpoint = root / "crash.sock"
    with (
        broker(endpoint, lambda *_: rank_pipes(crash, groups), broker_type=RecordingBroker),
        resident(binary) as (client, *_),
    ):
        inputs = simulate_input(task, root, endpoint, {"mode": "nominal"}, storage=0)
        failure = raises(ErrorCode.IO, simulate_resident, client, inputs, identity="rank-exit")
        assert "native rank 0" in str(failure) and "exitcode=1" in str(failure), failure
    [crash_detail] = crashes
    assert "native rank 0" in crash_detail and "exitcode=1" in crash_detail, crash_detail

    delivered = get_context("fork").Event()

    def initializing(rank, exchange):
        exchange("send", {"kind": "ready"})
        delivered.set()

    def turn(peer, number, command, replies=()):
        peer.send({"v": 2, "job_id": "dirty", "world_epoch": 3, "turn": number, "kind": "turn",
                   "body": {"command": command, "replies": list(replies)}})
        return peer.receive()

    def dirty_park(rank, exchange):
        exchange("send", {"kind": "ready"})
        exchange("call", {"kind": "idle", "waiting": True})

    for operation in ("reset", "teardown", "dirty_park"):
        program = dirty_park if operation == "dirty_park" else initializing
        def start(*_, program=program):
            return rank_pipes(program, groups, drain_check=lambda rank: "pending PD publication")

        with broker(endpoint, start), FramedUdsPeer.connect(endpoint) as peer:
            turn(peer, 1, {"op": "hello", "abi_id": "sglang", "sglang_contract_digest": CONTRACT_SHA256,
                           "rank_roles": [{"rank": 0, "role": "instance/0"}], "plan_nonce": "fixture"})
            [bootstrap] = turn(peer, 2, {"op": "advance"})["body"]["calls"]
            plan = {"type": "rank_plan", "value": {"source": {}, "settings": {}, "workload": {}}}
            reply = turn(peer, 3, {"op": "await_progress"}, [
                {"call_id": bootstrap["call_id"], "ok": True, "result": plan},
            ])
            [ready] = reply["body"]["calls"]
            assert ready["args"] == {"phase": "initialized"}
            if operation == "reset":
                reset = turn(peer, 4, {"op": "reset", "next_epoch": 4})
                assert reset["world_epoch"] == 3
                assert reset["body"]["ack"]["error"]["code"] == "control_reset_failed"
            elif operation == "dirty_park":
                replies = [{"call_id": ready["call_id"], "ok": True, "result": {"type": "unit", "value": None}}]
                for number in range(4, 12):
                    idle = turn(peer, number, {"op": "await_progress"}, replies)["body"]["calls"]
                    if idle:
                        assert idle[0]["op"] == "idle"
                        break
                    replies = []
                else:
                    raise AssertionError("rank failed to park")
                reset = turn(peer, number + 1, {"op": "reset", "next_epoch": 4})
                assert reset["world_epoch"] == 3
                assert reset["body"]["ack"]["error"]["code"] == "control_reset_failed"
                assert "pending PD publication" in reset["body"]["ack"]["error"]["detail"]
            else:
                teardown = turn(peer, 4, {"op": "teardown", "reason": "fixture"}, [
                    {"call_id": ready["call_id"], "ok": True, "result": {"type": "unit", "value": None}},
                ])
                assert teardown["body"]["ack"] == {"op": "teardown", "ok": True}
            assert peer.socket.recv(1) == b""
        assert not delivered.is_set()


def barrier_preload(build):
    shim = str(build / "libstage3_io_barrier.so")
    asan = os.getenv("PROLOGUE_TEST_ASAN_PRELOAD")
    return f"{asan}:{shim}" if asan else shim


def job_phase_vectors(build, root, task, action):
    binary = build / "engine-linked/dynamic/prologue"
    sysroot = Path("/toolchain/usr/lib/aarch64-linux-gnu")
    loader = sysroot / "ld-linux-aarch64.so.1"
    execution = {}
    if loader.exists():
        execution = {"launcher": [loader, "--library-path", sysroot], "executable_identity": loader}
    shim = build / "libstage3_io_barrier.so"
    assert shim.is_file(), shim
    costs = root / "phase-costs.json"
    write_json(costs, {"domains": []})

    for phase in ("cpu", "trace", "inputs", "publication"):
        arrived, report = os.pipe()
        proceed, release = os.pipe()
        arm, trigger = os.pipe2(os.O_NONBLOCK)
        fds = (arrived, report, proceed, release, arm, trigger)

        class PhaseRank(RankProgram):
            def advance(self, register, *, wait, phase=phase, trigger=trigger):
                progress, calls = super().advance(register, wait=wait)
                if phase == "cpu" and calls and calls[0]["op"] == "action":
                    os.write(trigger, b"!")
                return progress, calls

        @contextmanager
        def world(*_, phase=phase):
            yield PhaseRank([action])
            if phase == "trace":  # The active management job must report a negative teardown acknowledgement.
                raise RuntimeError("fixture could not confirm rank teardown")

        path = root / (phase + ".sock")
        env = os.environ | {"LD_PRELOAD": barrier_preload(build), "PROLOGUE_TEST_BARRIER": phase,
                            "PROLOGUE_TEST_ARRIVED": str(report), "PROLOGUE_TEST_PROCEED": str(proceed)}
        if phase == "cpu":
            env["PROLOGUE_TEST_ARM"] = str(arm)
        try:
            with (
                broker(path, world),
                resident(binary, env=env, pass_fds=(report, proceed, arm), **execution) as (owner, address, digest, _),
            ):
                try:
                    result = root / f"{phase}-result.json"
                    basis = {"mode": "nominal", "performance_path": str(costs)}
                    trace = root / f"{phase}-trace.jsonl"
                    execution_inputs = root / f"{phase}-inputs.jsonl"
                    outputs = {"result_path": str(result)}
                    if phase != "cpu":
                        outputs |= {"trace_path": str(trace), "execution_inputs_path": str(execution_inputs)}
                    inputs = simulate_input(task, root, path, basis, outputs=outputs, margins=True)
                    job = {"job_id": phase, "kind": "simulate", "input": inputs}
                    running = owner.submit(ManagementOp.RUN_JOB, job)
                    assert select([arrived], [], [], 2)[0], phase
                    assert os.read(arrived, 1) == b"!" and not result.exists()
                    with ResidentClient.connect(address, digest) as other:
                        raises(ErrorCode.CONFLICT, other.request, ManagementOp.RUN_JOB, job, timeout=2)
                        raises(ErrorCode.CONFLICT, other.request, ManagementOp.CANCEL_JOB, {"job_id": phase}, timeout=2)
                        raises(ErrorCode.CONFLICT, other.request, ManagementOp.SHUTDOWN, {}, timeout=2)
                    acknowledgement = owner.request(ManagementOp.CANCEL_JOB, {"job_id": phase}, timeout=2)
                    assert acknowledgement["state"] == "cancelling"
                    assert owner.request(ManagementOp.CANCEL_JOB, {"job_id": phase},
                                         timeout=2)["state"] == "cancelling"
                finally:
                    os.write(release, b"!")
                outcome = running.result(timeout=3)
                assert outcome["status"] == "cancelled" and not result.exists()
                if phase != "cpu":
                    interrupted = outcome["result"]
                    input_gate = interrupted["poll_margins"]["by_gate"][0]
                    assert input_gate["poll_count"] > 0
                    witness = input_gate["ready_min_nonnegative"]
                    assert witness is not None and witness["readiness_id"] == "instance/ingress/0", (phase, input_gate)
                    if phase in {"trace", "publication"}:
                        assert interrupted["cleanup_confirmed"] is (phase == "publication"), (phase, interrupted)
                    assert [row["role"] for row in interrupted["partial_outputs"]] == ["trace", "execution_inputs"]
                    for output in interrupted["partial_outputs"]:
                        assert output["complete"] is False
                        records = Path(output["path"]).read_bytes().splitlines()
                        assert decode_json(records[-1]) == {"kind": "end", "complete": False}
        finally:
            for descriptor in fds:
                os.close(descriptor)


def broker_isolation(build, root, task, library, action, template):
    binary = build / "engine-linked/dynamic/prologue"
    loader = Path("/toolchain/usr/lib/aarch64-linux-gnu/ld-linux-aarch64.so.1")
    execution = {}
    if loader.exists():
        execution = {"launcher": [loader, "--library-path", loader.parent], "executable_identity": loader}
    endpoint = root / "isolate.sock"
    invalid_task = root / "invalid-task.json"
    write_json(invalid_task, read_json(task) | {"instances": [{"id": "incomplete"}]})
    expand = root / "isolated-expansion.json"
    write_json(expand, action | {"environment": observation()["environment"], "resources": template["resources"],
                                 "identity": "fixture/expand", "storage": {}, "pools": {}})
    output = root / "isolated-result.json"

    for phase in ("connected", "publication"):
        with ExitStack() as resources:
            arrived, report = os.pipe()
            proceed, release = os.pipe()
            for fd in (arrived, report, proceed, release):
                resources.callback(os.close, fd)
            env = os.environ | {"LD_PRELOAD": barrier_preload(build), "PROLOGUE_TEST_BARRIER": phase,
                                "PROLOGUE_TEST_ARRIVED": str(report), "PROLOGUE_TEST_PROCEED": str(proceed)}
            epochs = []

            def world(plan, roles, epoch, epochs=epochs):
                epochs.append(epoch)
                return nullcontext(RankProgram([action]))

            with (
                broker(endpoint, world),
                resident(binary, env=env, pass_fds=(report, proceed), **execution) as (client, *_),
            ):
                inputs = simulate_input(task, root, endpoint, {"mode": "nominal"}, storage=0)
                if phase == "connected":
                    raises(ErrorCode.INVALID_VALUE, simulate_resident, client,
                           inputs | {"task_path": str(invalid_task)}, identity="invalid-before-hello")
                    job = {"job_id": phase, "kind": "simulate", "input": inputs}
                else:
                    assert simulate_resident(client, inputs, identity="warm")["status"] == "done"
                    job = {"job_id": phase, "kind": "expand_action", "input": {
                        "structure_path": str(library), "action_path": str(expand), "storage_bytes": 100_000,
                        "result_path": str(output),
                    }}
                running = client.submit(ManagementOp.RUN_JOB, job)
                try:
                    assert select([arrived], [], [], 2)[0] and os.read(arrived, 1) == b"!", (
                        phase, running.result(timeout=0) if running.done() else "barrier pending",
                    )
                    cancelled = client.request(ManagementOp.CANCEL_JOB, {"job_id": phase}, timeout=2)
                    assert cancelled["state"] == "cancelling"
                finally:
                    os.write(release, b"!")
                terminal = running.result(timeout=2)
                assert terminal["status"] == "cancelled" and terminal["result"]["cleanup_confirmed"], terminal
                assert not output.exists()
                if phase == "publication":
                    assert simulate_resident(client, inputs, identity="still-warm")["status"] == "done"
            assert epochs == ([] if phase == "connected" else [1, 2]), epochs
        if phase == "connected":
            with broker(endpoint, world), resident(build / "prologue") as (client, *_):
                assert simulate_resident(client, inputs, identity="new-broker")["status"] == "done"
            assert epochs == [1]


def resident_jobs(build):
    binary = build / "prologue"
    with TemporaryDirectory(prefix="plg-") as directory:
        root = Path(directory)
        endpoint = root / "worker.sock"
        task, library, action, template = serving_assets(root, binary)
        with resident(binary) as (client, address, digest, _):
            expansion_vectors(client, binary, root, library, action, template)
            limits_vectors(client, address, digest, root)
            management_response_vectors(digest)
            framing_oracle(address, digest)
            credential_vectors(address, binary, root, digest)
            hold = Event(), Event()
            inputs = simulate_input(task, root, endpoint, {"mode": "nominal"}, storage=0)
            with rank_program([action], hold=hold) as program, broker(endpoint, program):
                with ResidentClient.connect(address, digest) as other:
                    ownership_oracle(client, other, inputs, hold)
            hold = Event(), Event()
            cleaned = Event()

            @contextmanager
            def disconnect_program(plan, roles, epoch):
                try:
                    yield RankProgram([action], hold=hold)
                finally:
                    cleaned.set()

            with broker(endpoint, disconnect_program):
                with ResidentClient.connect(address, digest) as owner:
                    owner.submit(ManagementOp.RUN_JOB, {"job_id": "eof", "kind": "simulate", "input": inputs})
                    assert hold[0].wait(2)
                hold[1].set()
                assert cleaned.wait(2)
            with rank_program([action]) as program, broker(endpoint, program):
                first = simulate_resident(client, inputs, identity="epoch-1")
                second = simulate_resident(client, inputs, identity="epoch-2")
                assert first["status"] == second["status"] == "done"
                assert first["result"]["now_ns"] == second["result"]["now_ns"] == 1
                assert first["result"]["summary"]["actions"] == second["result"]["summary"]["actions"]
                with ResidentClient.connect(address, digest) as other:
                    seed, rng = seeded()
                    peers = (client, other)
                    known = [set(), set()]
                    for ordinal in range(6):
                        owner = rng.randrange(2)
                        identity = f"completed-{ordinal}"
                        result = simulate_resident(peers[owner], inputs, identity=identity)
                        assert result["status"] == "done", (seed, ordinal, result)
                        known[owner].add(identity)
                        for caller, peer in enumerate(peers):
                            if identity in known[caller]:
                                assert peer.request(ManagementOp.CANCEL_JOB, {"job_id": identity},
                                                    timeout=2)["state"] == "already_finished"
                            else:
                                raises(ErrorCode.INVALID_REFERENCE, peer.request, ManagementOp.CANCEL_JOB,
                                       {"job_id": identity}, timeout=2)
                    print(f"stage3 epoch ownership oracle PASS seed={seed} epochs=6 transitions=18")
                # The socket context exits after the daemon retires the idle broker.
                client.request(ManagementOp.SHUTDOWN, {}, timeout=2)
        with rank_program([action]) as program, broker(endpoint, program), resident(binary) as (fresh, *_):
            fresh_run = simulate_resident(fresh, inputs, identity="fresh")
            assert second["result"] == fresh_run["result"]
        with rank_program([action]) as program, broker(endpoint, program), resident(binary) as (client, *_):
            baseline = root / "baseline-result.json"
            output = root / "quota-output" / "result.json"
            trace = output.with_name("trace.jsonl")
            nominal = {"mode": "nominal"}
            baseline_trace = root / "baseline-trace.jsonl"
            successful = simulate_input(task, root, endpoint, nominal,
                outputs={"result_path": str(baseline), "trace_path": str(baseline_trace)})
            assert simulate_resident(client, successful, identity="result-size")["status"] == "done"
            trace_bytes = baseline_trace.read_bytes()
            footer = trace_bytes.splitlines(keepends=True)[-1]
            assert decode_json(footer) == {"complete": True, "kind": "end"}
            quota = baseline.stat().st_size + len(trace_bytes) - 1
            assert baseline.stat().st_size <= quota - (len(trace_bytes) - len(footer))
            limited = simulate_input(task, root, endpoint, nominal, storage=quota,
                outputs={"result_path": str(output), "trace_path": str(trace)})
            failure = raises(ErrorCode.ALLOWANCE_EXHAUSTED, simulate_resident, client, limited, identity="trace-quota")
            assert failure.pointer == "/body/input/limits/storage_bytes"
            assert not output.exists() and not trace.exists() and not output.parent.exists()

        worker_vectors(endpoint)
        invalid_turns(binary, root, task, action)
        interrupted_hello(binary, root, task)
        rank_send_failures()
        rank_crash_and_dirty_reset(binary, root, task)
        job_phase_vectors(build, root, task, action)
        broker_isolation(build, root, task, library, action, template)
        rank_drain_round_trip(binary, root, task)
        with TemporaryDirectory(dir=ram_scratch_root(), prefix="plg-") as scratch:
            runner = NativeEngineRunner(binary, 3)
            with runner.start("--version-json", cached=True, stdout=subprocess.PIPE) as process:
                assert decode_json(process.stdout.read())["binary"] == "prologue"
            assert not list(Path(scratch).iterdir())


def exploration_reuse(binary, root, task, library, action):
    from prologue.host.workflow.exploration import ExplorationTask
    from prologue.host.workflow.latency import RequestLatency

    output = root / "exploration"
    old_attempt = output / "targets/retired/attempts/0/containers.json"
    old_session = output / "sessions/7/containers.json"
    write_json(old_attempt, ["attempt-broker"])
    write_json(old_session, ["session-broker"])
    document = read_json(task)
    pids, worlds, candidates, scratch_paths = [], [], [], []
    gap = action | {"condition": {"unknown_branch": True}}
    publish = action | {"outputs": [{"request": 0, "finished": True, "emits_output": True, "generated_tokens": 1}]}
    started = PredictionSession.connect
    latency = RequestLatency.predicted
    checked = []

    def assert_control(image):
        checked.append(image["Id"])
        return image["Id"]

    def connect(session, prediction, destination, deadline):
        client = started(session, prediction, destination, deadline)
        pids.append(session.engine.pid)
        return client

    def start_broker(self, scratch, destination, deadline, resources, *, image_id, control_command,
                     persistent, ledger=None):
        assert persistent and image_id in {"fixture", "retargeted"} and control_command == ("fixture",)
        scratch_paths.append(scratch)
        endpoint = scratch / "control.sock"

        def world(plan, roles, epoch):
            worlds.append((endpoint, epoch))
            return nullcontext(RankProgram(candidates.pop(0)))

        connected = []

        class OwnedBroker(Broker):
            def run(self):
                connected.append(self.peer.socket)
                super().run()

        def stop():
            for connection in connected:
                with suppress(OSError):
                    connection.shutdown(socket.SHUT_RDWR)

        resources.enter_context(broker(endpoint, world, broker_type=OwnedBroker))
        resources.callback(stop)
        return endpoint

    def adapter(source, templates):
        candidates.append([gap] if source["workload"]["id"] == "gap" else [publish, action])
        return SimpleNamespace(
            binding=SimpleNamespace(paths=[library], definitions=None),
            control_command=("fixture",), document=lambda: document, bind_gap=lambda *_: False,
            require_control=assert_control,
        )

    exploration = object.__new__(ExplorationTask)
    exploration.root = output
    exploration.source = {"model": {}}
    exploration.configurations = [{"id": "config", "instances": document["instances"]}]
    exploration.workloads = [document["workload"] | {"id": name} for name in ("first", "second", "gap", "after-gap")]
    exploration.release = SimpleNamespace(root=root / "release", directory=root / "release",
                                           templates=object(), identity="fixture")
    exploration.adapter = adapter
    exploration.prediction_workers = 1
    exploration.limit = OperationLimit()
    exploration.run_options = PredictionOptions(output=output, binary=binary, control_image="", timeout=4, nominal=True)
    # Lifecycle fixtures use nominal service times and the same token evidence as a modeled prediction.
    with (
        patch.object(ResidentPrediction, "start_broker", start_broker),
        patch.object(PredictionSession, "connect", connect),
        patch.object(DockerImage, "inspect", side_effect=[{"Id": value} for value in
                                                        ("fixture", "fixture", "retargeted", "retargeted")]),
        patch.object(ResidentPrediction, "recover") as recovered,
        patch.object(
            RequestLatency, "predicted",
            lambda result, requests: latency(result | {"duration_basis": "independent_service_costs"}, requests),
        ),
    ):
        report = exploration.explore(None)
        assert old_attempt.parent in [call.args[0] for call in recovered.call_args_list]
        assert old_session.parent in [call.args[0] for call in recovered.call_args_list]
        assert not old_session.exists()
    assert [row["status"] for row in report.targets] == ["predicted", "predicted", "template_gap", "predicted"], (
        report.targets
    )
    assert len(pids) == 4 and len(set(pids)) == 1
    assert checked == ["fixture", "fixture", "retargeted", "retargeted"]
    assert [epoch for _, epoch in worlds] == [1, 2, 1, 1]
    assert worlds[0][0] == worlds[1][0] and len({endpoint for endpoint, _ in worlds}) == 3
    assert len(scratch_paths) == 3 and all(not path.exists() for path in scratch_paths)


def condition_round_trip(binary, root, base_task):
    from prologue.verification.structure.structure import StructureVerification

    root.mkdir(mode=0o700)
    layouts, headers, participants, actions, groups, libraries = [], [], [], [], [], []
    roles = {}
    facts_by_rank = [observation(), observation()]
    for rank, facts in enumerate(facts_by_rank):
        environment = facts["environment"]
        environment["parallel"].update(logical_pp=2, rank=rank, pp_rank=rank)
        roles[str(rank)] = environment["worker_roles"]["0"] | {"representative": rank,
                                                              "parallel": environment["parallel"]}
        environment["worker_roles"] = roles
        facts["resources"][0]["rank"] = rank

    for rank, facts in enumerate(facts_by_rank):
        source = root / f"native-{rank}.json"
        graph = root / f"graph-{rank}.json"
        library = root / f"{rank}.json"
        layout = root / f"layouts-{rank}.json"
        write_json(source, facts)
        for operation, src, dst in (("project", source, graph), ("compile-templates", graph, library),
                                    ("action-layouts", graph, layout)):
            subprocess.run([binary, operation, src, dst], check=True, capture_output=True, timeout=3)
        shape = read_json(layout)["1"]
        layouts.append({key: shape[key] for key in ("identity", "layout_id")})
        libraries.append(library)
        template = template_projection(read_json(library))
        headers.append({key: template[key] for key in ("domain", "local_domain", "resources")})
        group = f"instance/{rank}"
        participants.append({"id": group, "rank": rank, "template": rank, "environment": facts["environment"]})
        groups.append({"id": group, "rank": rank, "instance": "instance", "members": (rank,), "ingress": rank == 0})
        [entry] = template["entries"]
        actions.append({"kind": "action", "action": entry["action"], "condition": entry["condition"], "parameters": {},
                        "work": facts["scopes"][1]["work"], "outputs": [
                            {"request": 0, "finished": True, "emits_output": False, "generated_tokens": 0},
                        ]})

    document = read_json(base_task)
    document["instances"][0]["participants"] = participants
    document["template_sources"] = headers
    task = root / "task.json"
    write_json(task, document)

    def window(begin=0, end=100):
        return {"begin_ns": begin, "end_ns": end}

    context_values = []

    def work_identity(work):
        context = {}
        for key, value in work["context"].items():
            context[key] = {"context_ref": len(context_values)}
            context_values.append(value)
        return {"members": [], "context": context, "callers": [],
                "continuation": None, "observation_context": None}

    def execution(rank, waiting):
        name = ("isend", "irecv")[rank]
        work = {"context": {"cpu_transfer": {"group": "fixture"}, "caller": "wait" if waiting else "post"}}
        return {"operation": name + ("_wait" if waiting else ""), "in_flow": True, "work": work}

    def cpu_step(rank, waiting):
        sample = execution(rank, waiting)
        return {"operation": "cpu", "identity": {"operation": sample["operation"],
                "work": work_identity(sample["work"])}, "source": {"fixture": "cpu"}, "service_ns": 1,
                "boundaries": [{"at": {"port": f"call.{port}", "direction": direction}, "window": window()}
                               for port, direction in (("enter", "input"), ("return", "output"))]}

    input_step = {"operation": "input", "identity": {"instance": "instance", "context": {}, "received": []},
                  "source": {"fixture": "input"}, "window": window()}
    actors = {}
    for rank, action in enumerate(actions):
        steps = [input_step] if rank == 0 else []
        steps.extend((cpu_step(rank, False), cpu_step(rank, True)))
        steps.append({"operation": "action", "identity": {"action": action["action"], "parameters": {},
                      "work": work_identity(action["work"])}, "source": {"scope": 1}, "layout": rank,
                      "endpoints": [[0, 20 + rank * 10], [1, 27 + rank * 10]], "services": [[0, 1]]})
        actors[f"instance/{rank}"] = {"steps": steps}

    notice = {"group": "instance/0", "name": "kv_success", "work": {"request": "request"}}
    measured = root / "measured.json"
    supplied = {"context_values": context_values, "actors": actors,
                "layouts": layouts, "ingress": {"instance": [{"time_ns": 0, "requests": ["request"]}]},
                "notifications": [{"identity": notice, "window": window(7, 20)}],
                "transfers": [{"posts": [{"group": "instance/0", "step": 1}, {"group": "instance/1", "step": 0}],
                               "ready": {"send": window(), "receive": window()}}]}
    write_json(measured, supplied)

    def program(rank, exchange):
        exchange("send", {"kind": "ready"})
        exchange("call", {"kind": "idle", "waiting": True})
        if rank == 0:
            arrival = exchange("call", {"kind": "input", "waiting": False, "in_flow": False,
                                        "context": {}, "poll_deadline_ns": None})
            assert arrival["arrivals"] == [0]
        metadata = {"group": "pp_cpu", "members": (0, 1), "source": 0, "target": 1, "tag": 0, "receiving": rank == 1,
                    "dtype": "torch.int64", "shape": [1], "elements": 1, "element_bytes": 8,
                    "execution": execution(rank, False)}
        if rank == 0:
            metadata["values"] = [42]
        handle = exchange("metadata_post", metadata)
        value = exchange("metadata_wait", {"key": handle, "execution": execution(rank, True)})
        assert value == ([42] if rank else None)
        if rank == 0:
            completion = exchange("call", {"kind": "completion_notice", "request": 0,
                                          "notification": notice, "after": [], "signals": []})
            assert type(completion["event"]) is int
        exchange("call", actions[rank])
        while True:
            exchange("call", {"kind": "idle", "waiting": True})

    def world(*_):
        return rank_pipes(program, groups)

    endpoint = root / "worker.sock"
    stream = root / "measured.jsonl"
    with broker(endpoint, world), resident(binary) as (client, *_):
        basis = {"mode": "measured", "measured_input_path": str(measured)}
        first = simulate_resident(client, simulate_input(task, root, endpoint, basis,
            outputs={"execution_inputs_path": str(stream)}), identity="all-conditions-source")
        records = [decode_json(line) for line in stream.read_bytes().splitlines()]
        assert records[0]["schema_version"] == "prologue.execution_inputs.v2"
        assert records[-1] == {"kind": "end", "complete": True}
        assert {row["kind"] for row in records} == {
            "header", "context_value", "layout", "ingress", "step", "notification", "transfer", "end",
        }
        operations = {row["record"]["operation"] for row in records if row["kind"] == "step"}
        assert operations == {"action", "input", "cpu"}
        assert [row["id"] for row in records if row["kind"] == "context_value"] == list(range(len(context_values)))
        assert [row["id"] for row in records if row["kind"] == "layout"] == [0, 1]
        basis["measured_input_path"] = str(stream)
        replay = simulate_input(task, root, endpoint, basis)
        second = simulate_resident(client, replay, identity="all-conditions-stream")
        assert first["status"] == second["status"] == "done"
        for outcome in (first, second):
            summary = outcome["result"]["summary"]
            assert summary["timed_invocations"] == 6 and summary["timed_input_reads"] == 1
            assert summary["timed_notifications"] == summary["timed_cpu_transfers"] == 1
            assert outcome["result"]["now_ns"] == 37

    layout_id = layouts[0]["layout_id"]
    layouts[0]["identity"]["scopes"][0]["site"] = "fixture.rejected"
    layouts[0]["layout_id"] = content_id(DigestDomain.LAYOUT, layouts[0]["identity"])
    write_json(measured, supplied)
    verification_root = root / "verification"
    prediction_root = verification_root / "prediction"
    options = PredictionOptions(output=prediction_root, binary=binary, control_image="", timeout=4,
                                execution_inputs=measured, execution_trace=True)
    release = SimpleNamespace(root=root / "release", templates=object())
    scoped = SimpleNamespace(binding=SimpleNamespace(paths=libraries, definitions=None),
                             document=lambda: document, control_command=("fixture",),
                             require_control=lambda image: image["Id"])
    prediction = ResidentPrediction(options, release, {}, lambda *_: scoped)
    verifier = StructureVerification(SimpleNamespace(output=verification_root), None)
    verifier.report = {"wall_ns": {}}

    def launch(self, scratch, output, deadline, resources, *, image_id, control_command, persistent, ledger=None):
        assert (image_id, control_command) == ("fixture", ("fixture",))
        address = scratch / "worker.sock"
        resources.enter_context(broker(address, world))
        return address

    with (
        patch.object(DockerImage, "inspect", return_value={"Id": "fixture"}),
        patch.object(ResidentPrediction, "start_broker", launch),
    ):
        assert not verifier.check_prediction(prediction, prediction_root, None, None)
    report = read_json(verification_root / "result.json")
    assert report["status"] == "measured_layout_difference", report
    witness = report["first_rejected_action"]
    assert witness["actual_layout_id"] == layout_id and witness["expected_layout_id"] == layouts[0]["layout_id"]
    assert witness["group"] == "instance/0" and witness["step"] == 3
    assert not (prediction_root / "execution.jsonl").exists()


def rank_assets(binary, root, document, topologies, *, configure=None):
    root.mkdir(mode=0o700)
    actions, groups, headers, instances = [], [], [], []
    for name, mode, tp, pp in topologies:
        first = len(groups)
        facts_by_rank = [observation() for _ in range(tp * pp)]
        roles = {}
        for local, facts in enumerate(facts_by_rank):
            rank = first + local
            environment = facts["environment"]
            parallel = environment["parallel"]
            parallel.update(logical_tp=tp, logical_pp=pp, rank=rank, tp_rank=local % tp, pp_rank=local // tp)
            roles[str(rank)] = environment["worker_roles"]["0"] | {"representative": rank, "parallel": parallel}
            environment["worker_roles"] = roles
            environment["implementation"]["disaggregation_mode"] = mode
            facts["resources"][0]["rank"] = rank
            if configure is not None:
                configure(rank, facts)
        bindings = []
        for local, facts in enumerate(facts_by_rank):
            rank = first + local
            group = f"{name}/{local}"
            source, graph, library = (root / f"{rank}{suffix}.json" for suffix in ("-native", "-graph", ""))
            write_json(source, facts)
            for command, origin, target in (("project", source, graph), ("compile-templates", graph, library)):
                built = subprocess.run([binary, command, origin, target], capture_output=True, timeout=3)
                assert built.returncode == 0, (built.args, built.stderr.decode())
            template = template_projection(read_json(library))
            headers.append({key: template[key] for key in ("domain", "local_domain", "resources")})
            bindings.append({"id": group, "rank": rank, "template": rank, "environment": facts["environment"]})
            groups.append({"id": group, "rank": rank, "instance": name, "members": (rank,), "ingress": local == 0})
            work = {scope["role"]: scope["work"] for scope in facts["scopes"]}
            actions.append({
                entry["action"]: {"kind": "action", "action": entry["action"], "condition": entry["condition"],
                    "parameters": {}, "work": work[entry["action"]],
                    "outputs": []}
                for entry in template["entries"]
            })
        instances.append(document["instances"][0] | {"id": name, "mode": mode, "participants": bindings})
    task = root / "task.json"
    write_json(task, document | {"instances": instances, "template_sources": headers})
    return task, groups, actions


def rank_drain_round_trip(binary, root, base_task):
    from collections import defaultdict
    from contextvars import ContextVar
    from runpy import run_path

    from prologue.integrations.frameworks.sglang.abi import registry

    package = "prologue.integrations.frameworks.sglang"
    source = Path(__file__).resolve().parents[2] / "python/prologue/integrations"
    distributed = SimpleNamespace(
        get_process_group_ranks=lambda group: group.ranks, ReduceOp=SimpleNamespace(SUM=0),
    )
    torch = SimpleNamespace(Tensor=object, distributed=distributed)
    native_modules = {
        "torch": torch, "torch.distributed": distributed,
        "torch.multiprocessing.reductions": SimpleNamespace(StorageWeakRef=object),
        "zmq": SimpleNamespace(),
        f"{package}.control.resources": SimpleNamespace(StateSlots=object),
        f"{package}.shared.disaggregated_calls": SimpleNamespace(PdPeerBindings=object),
    }
    def native_symbol(symbol):
        return type(symbol.rsplit(".", 1)[-1], (), {"check_status": None, "update_status": None})

    with (
        patch.dict(sys.modules, native_modules),
        patch.object(registry, "symbols", return_value=registry.select().symbols),
        patch.object(registry, "resolve", side_effect=native_symbol),
    ):
        receiver = run_path(str(source / "frameworks/sglang/control/requests.py"))
        transport_type = run_path(str(source / "runtimes/pytorch/control.py"))["CpuPointToPoint"]
        pd_type = run_path(str(source / "frameworks/sglang/control/pd.py"))["NativePdBackend"]
    receiver_type = receiver["NativeRequestReceiver"]
    receiver_type.recv_requests.__globals__["current_slot"] = lambda scheduler: SimpleNamespace(slot=0)
    outputs = [{"request": 0, "finished": True, "emits_output": False, "generated_tokens": 0}]
    document = read_json(base_task)

    def park(exchange, topology, transport, pd=None):
        peer = SimpleNamespace(call=lambda kind, **args: exchange("call", {"kind": kind, **args}))
        scheduler = SimpleNamespace(
            ps=topology, calls=SimpleNamespace(started=False, scheduler_work=lambda: {"context": {}}),
            request_input=SimpleNamespace(), is_fully_idle=lambda: True, metadata_transport=transport, peer=peer, pd=pd,
            send_proxy_work=[], send_output_work=[], waiting_queue=[], chunked_req=None,
        )
        native = receiver_type(SimpleNamespace(recv_requests=lambda: []), scheduler)
        while True:
            native.idle_reported = True
            native.recv_requests()

    def exercise(case, topologies, program_factory, client):
        case_root = root / case
        task, groups, actions = rank_assets(binary, case_root, document, topologies)
        endpoint = case_root / "worker.sock"
        epochs = []

        class CheckedReset(Broker):
            def _response(self, turn, progress, calls, ack=None):
                if ack and ack["op"] == "reset":
                    assert ack["ok"], ack
                    epochs.append((turn.epoch, ack["next_epoch"]))
                super()._response(turn, progress, calls, ack)

        def world(plan, roles, epoch):
            return program_factory(groups, actions, epoch)

        with broker(endpoint, world, broker_type=CheckedReset):
            inputs = simulate_input(task, case_root, endpoint, {"mode": "nominal"}, storage=0)
            for index in range(2):
                outcome = simulate_resident(client, inputs, identity=f"{case}-{index}")
                assert outcome["status"] == "done", outcome
            assert epochs == [(1, 2), (2, 3)], epochs
            client.request(ManagementOp.SHUTDOWN, {}, timeout=2)

    def pipeline(groups, actions, epoch):
        checks = {}
        world = tuple(range(4))
        native_group = SimpleNamespace(group_name="0", ranks=world)

        def run(rank, exchange):
            distributed.get_rank = lambda: rank
            peer = SimpleNamespace(exchange=exchange)
            execution = {"operation": "isend", "in_flow": False, "work": {}}
            context = ContextVar("pipeline-test", default=None)
            transport = transport_type(peer, world, context, SimpleNamespace(name=lambda group: "world_cpu"))
            checks[rank] = transport.drained
            exchange("send", {"kind": "ready"})
            exchange("call", {"kind": "idle", "waiting": True})
            if rank == 0:
                assert exchange("call", {"kind": "input", "waiting": False, "in_flow": False,
                                         "context": {}, "poll_deadline_ns": None})["arrivals"] == [0]
            source = rank - rank % 2
            collective = {"group": "tp_cpu", "members": (source, source + 1), "kind": "broadcast",
                          "source": source, "dtype": "torch.int64", "shape": [1], "bytes": 8, "values": [rank]}
            handle = exchange("collective_post", collective)
            assert exchange("collective_wait", handle) == [source]
            exchange("call", actions[rank]["output_skip"] | {"outputs": outputs})
            if rank in (0, 2):
                tensor = SimpleNamespace(device=SimpleNamespace(type="cpu"), dtype="torch.int64", shape=(1,),
                                         flatten=lambda: SimpleNamespace(tolist=lambda: [42]),
                                         numel=lambda: 1, element_size=lambda: 8)
                token = context.set(execution)
                with patch.dict(sys.modules, native_modules):
                    work = transport.isend(tensor, dst=2, group=native_group) if rank == 0 else None
                context.reset(token)
                if rank == 0:
                    assert not work.finished and not transport.drained()
                else:
                    metadata = {"group": "world_cpu", "members": world, "source": 0, "target": 2,
                                "tag": 0, "receiving": True, "dtype": "torch.int64", "shape": [1], "elements": 1,
                                "element_bytes": 8, "execution": execution | {"operation": "irecv"}}
                    handle = exchange("metadata_post", metadata)
                    assert exchange("metadata_wait", {"key": handle, "execution": None}) == [42]
            park(exchange, SimpleNamespace(tp_rank=rank % 2, pp_rank=rank // 2, pp_size=2), transport)

        return rank_pipes(run, groups, drain_check=lambda rank: None if checks[rank]() else "pending PP send")

    def disaggregated(groups, actions, epoch):
        backends = {}

        def run(rank, exchange):
            backend = object.__new__(pd_type)
            backends[rank] = backend
            backend.scheduler = SimpleNamespace(world_epoch=epoch, peer=SimpleNamespace(exchange=exchange))
            backend.topology = SimpleNamespace(peers={1 - rank: {}})
            backend.local = rank
            backend.published = {}
            backend.reservations = defaultdict(dict)
            backend.receivers = {1: SimpleNamespace(pending={})} if rank else {}
            exchange("send", {"kind": "ready"})
            exchange("call", {"kind": "idle", "waiting": True})
            assert exchange("call", {"kind": "input", "waiting": False, "in_flow": False,
                                     "context": {}, "poll_deadline_ns": None})["arrivals"] == [0]
            if rank == 0:
                backend.published[1] = {"pending": {1}}
                backend.exchange([{"target": 1, "value": {"kind": "transfer", "room": 1, "publication": 1}}])
            else:
                backend.exchange()
                while not backend.receivers[1].pending:
                    exchange("call", {"kind": "idle", "waiting": True})
                    backend.exchange()
                packet = backend.receivers.pop(1).pending[0]
                backend.exchange([{"target": 0, "value": {"kind": "consumed", "publication": packet["publication"]}}])
            exchange("call", actions[rank]["output_skip"] | {"outputs": outputs})
            topology = SimpleNamespace(tp_rank=0, pp_rank=0, pp_size=1)
            park(exchange, topology, SimpleNamespace(drain=lambda: None), backend)

        def drain_check(rank):
            backend = backends[rank]
            return "pending PD transfer" if backend.published or backend.receivers else None

        return rank_pipes(run, groups, drain_check=drain_check)

    for case, topology, factory in (
        ("pp", [("pipeline", "none", 2, 2)], pipeline),
        ("pd", [("prefill", "prefill", 1, 1), ("decode", "decode", 1, 1)], disaggregated),
    ):
        with resident(binary) as (client, *_):
            exercise(case, topology, factory, client)


def completed_query_margins(binary, root, document):
    early_signal, late_signal = "early-signal", "late-signal"

    def configure(rank, facts):
        producer = facts["scopes"][1]
        producer["work"]["context"] = {}
        ports = producer["ports"]
        ports.append(ports[-1] | {"name": "device.complete", "use": "signal", "relation": "signal",
                                  "signal": early_signal if rank == 0 else late_signal})
        if rank == 0:
            query = producer | {"id": 2, "role": "query", "site": "query",
                                "bindings": {"condition": {"query": "event"}}}
            query["ports"] = [port | {"at": {"span": 1, "order": port["at"]["order"] + 10}} for port in ports[:2]]
            query["ports"].append(query["ports"][-1] | {"name": "caller.return"})
            facts["scopes"].append(query)
            facts["spans"].append(facts["spans"][0] | {"id": 1, "scope": 2, "begin": 10, "end": 20})

    task, groups, by_rank = rank_assets(binary, root, document, [("instance", "none", 1, 2)], configure=configure)
    output = {"request": 0, "finished": True, "emits_output": False, "generated_tokens": 0}
    early = by_rank[0]["output_skip"]
    query = by_rank[0]["query"]
    late = by_rank[1]["output_skip"]
    early_work = {"signals": {"device.complete": early_signal}, "live_signals": [early_signal]}
    early = early | {"work": early["work"] | early_work}
    late = late | {"work": late["work"] | {"signals": {"device.complete": late_signal}, "live_signals": [late_signal]},
                   "outputs": [output]}
    query = query | {"work": query["work"] | {"live_signals": [early_signal]}, "outputs": [output]}

    class QueryProgram:
        def __init__(self):
            self.steps = self.program()
            self.awaiting = {}
            self.returned = {}

        def preflight_reply(self, identity, result):
            assert identity in self.awaiting

        def reply(self, identity, result):
            self.awaiting.pop(identity)
            self.returned[identity[1]] = result["value"]

        def prepare_reset(self):
            assert len(self.awaiting) == len(groups)
            assert all(call.message == {"kind": "idle", "waiting": True} for call in self.awaiting.values())

        def advance(self, register, *, wait):
            assert not wait
            calls = []
            for rank, message in next(self.steps, []):
                op = message["kind"]
                args = {key: value for key, value in message.items() if key != "kind"}
                call = register(rank, op, args)
                self.awaiting[tuple(call["call_id"])] = WorkerCall("call", message, rank)
                calls.append(call)
            return ("ready" if calls else "quiescent"), calls

        def program(self):
            yield [(rank, {"kind": "ready", "phase": "initialized"}) for rank in range(2)]
            idle = {"kind": "idle", "waiting": True}
            yield [(rank, idle) for rank in range(2)]
            yield [(0, {"kind": "input", "waiting": False, "in_flow": False, "context": {}, "poll_deadline_ns": None})]
            yield [(0, early)]
            yield [(0, query)]
            boundary = self.returned[0]["read_boundary"]
            yield [(1, late)]
            yield [(0, {"kind": "completed", "boundary": boundary, "signal": late_signal})]
            assert self.returned[0] is True
            yield [(0, {"kind": "completed", "boundary": boundary, "signal": early_signal})]
            assert self.returned[0] is True
            yield [(0, {"kind": "read_result", "boundary": boundary, "result": True, "clocks": []})]
            while True:
                parked = {identity[1] for identity, call in self.awaiting.items() if call.message == idle}
                yield [(rank, idle) for rank in range(2) if rank not in parked]

    window = {"begin_ns": 0, "end_ns": 0}
    input_step = {"operation": "input", "identity": {"instance": "instance", "context": {}, "received": []},
                  "source": {"fixture": "input"}, "window": window}

    def step(action):
        work = {"context": {}, "members": [], "callers": [], "continuation": None, "observation_context": None}
        return {"operation": "action", "identity": {"action": action["action"], "parameters": {}, "work": work},
                "source": {"fixture": "invocation"}, "service_ns": 0,
                "boundaries": [{"at": {"port": f"call.{port}", "direction": direction}, "window": window}
                               for port, direction in (("enter", "input"), ("return", "output"))]}

    measured = root / "measured.json"
    write_json(measured, {"context_values": [], "notifications": [], "transfers": [],
                         "actors": {"instance/0": {"steps": [input_step, step(early), step(query)]},
                                    "instance/1": {"steps": [step(late)]}},
                         "ingress": {"instance": [{"time_ns": 0, "requests": ["request"]}]}})
    endpoint = root / "worker.sock"
    with broker(endpoint, lambda *_: nullcontext(QueryProgram())), resident(binary) as (client, *_):
        outcome = simulate_resident(client, simulate_input(task, root, endpoint,
            {"mode": "measured", "measured_input_path": str(measured)}, storage=0, margins=True),
            identity="completion-query")
    result = outcome["result"]
    assert outcome["status"] == "done" and result["now_ns"] == 0, outcome
    gate = result["poll_margins"]["by_gate"][1]
    assert gate["ready_min_nonnegative"]["poll_action_id"] == 1, gate
    assert gate["ready_min_nonnegative"]["readiness_id"] == early_signal, gate
    assert gate["exact_ties"] == 1 and gate["poll_count"] == 2
    assert gate["terminal_pending_count"] == 0 and gate["miss_max_negative"] is None


class GeometryProgram(RankProgram):
    def __init__(self, actions):
        super().__init__(actions)
        self.resources = {
            "idle": {"call": "declare_resources", "operation": {"type": "unit", "value": None},
                     "args": {"slots": 1, "page_reuse": "prepend", "fields": []}},
            "actions": {"call": "allocate", "operation": {"type": "unit", "value": None},
                        "args": {"members": [{"request": 0, "tokens": 8}]}},
        }

    def advance(self, register, *, wait):
        if self.waiting is None and self.stage in {"idle", "actions"}:
            args = self.resources.pop(self.stage, None)
            if args is not None:
                call = register(0, "resource", args)
                self.waiting = tuple(call["call_id"])
                self.pending_operation = args["call"]
                self.awaiting[self.waiting] = WorkerCall("call", {"kind": args["call"], **args["args"]}, 0)
                return "ready", [call]
        return super().advance(register, wait=wait)


def timeline_and_gaps(build):
    from prologue.verification.structure.stream_queues import StreamSynchronization

    with TemporaryDirectory(prefix="plg-") as directory, ExitStack() as resources:
        root = Path(directory)
        trace = root / "frontier.jsonl"
        oracle = resources.enter_context(subprocess.Popen(
            [build / "stage3_timeline"], env=os.environ | {"PROLOGUE_TIMELINE_TRACE_PATH": str(trace)},
        ))
        binary = build / "prologue"
        task, _, action, _ = serving_assets(root, binary)
        original = read_json(task)
        costs = root / "no-prices.json"
        write_json(costs, {"domains": []})
        priced_endpoint = root / "prices.sock"
        with rank_program([action]) as program, broker(priced_endpoint, program), resident(binary) as (client, *_):
            nominal = {"mode": "nominal", "performance_path": str(costs)}
            result = simulate_resident(client, simulate_input(task, root, priced_endpoint, nominal, storage=0),
                                       identity="nominal-summary")
            assert result["result"]["now_ns"] == 1 and result["result"]["summary"]["cost_misses"] == 1
            output = root / "diagnostic-result.json"
            modeled = {"mode": "modeled", "performance_path": str(costs)}
            failure = raises(ErrorCode.UNMODELED, simulate_resident, client, simulate_input(
                task, root, priced_endpoint, modeled, outputs={"result_path": str(output)}), identity="modeled")
            assert failure.pointer == "/basis/performance_path" and not output.exists()

        endpoint = root / "worker.sock"
        later = original["workload"]["requests"][0] | {"arrival_ns": 9}
        write_json(task, original | {"workload": {"prefixes": {}, "requests": [later]}})
        with resident(binary) as (client, *_):
            hold = Event(), Event()
            with rank_program([action], hold=hold, arrival_poll=True) as program, broker(endpoint, program):
                inputs = simulate_input(task, root, endpoint, {"mode": "nominal"}, storage=0, margins=True)
                future = client.submit(ManagementOp.RUN_JOB, {"job_id": "wait", "kind": "simulate", "input": inputs})
                assert hold[0].wait(3)
                assert client.request(ManagementOp.CANCEL_JOB, {"job_id": "wait"}, timeout=2)["state"] == "cancelling"
                hold[1].set()
                terminal_body = future.result(timeout=2)
                margins = terminal_body["result"]["poll_margins"]
                assert margins["by_gate"][0]["terminal_pending_count"] == 1, terminal_body
                assert terminal_body["result"]["partial_outputs"] == []
            write_json(task, original)
            sizes = {}

            def with_geometry(actions):
                return broker(endpoint, lambda *_: nullcontext(GeometryProgram(actions)))

            for step in (1, 32, 512):
                gap = action | {"condition": {"unknown_branch": True}, "work": action["work"] | {
                    "members": [{"id": "request", "context_tokens": 4, "new_tokens": 4, "slot": 0}],
                    "page_table_geometry": [{"page": 2, "fragment": [1, 3]}]}}
                actions = [action] * step + [gap]
                with with_geometry(actions):
                    inputs = simulate_input(task, root, endpoint, {"mode": "nominal"}, storage=0, scan=True)
                    outcome = simulate_resident(client, inputs, identity=f"gap-{step}")
                    assert outcome["status"] == "gap", outcome
                    [evidence] = outcome["result"]["gaps"]
                    summary = outcome["result"]["summary"]
                    assert summary["requests"] == 1 and summary["completed_requests"] == 0
                    assert summary["scan_truncated"] is False and summary["remaining_frontier"] == []
                    assert evidence["body"]["state_summary"]["recipe"]["context"] == gap["work"]["context"]
                    pages = evidence["body"]["page_table_geometry"]
                    assert len({page["page"] for page in pages}) == 8
                    assert all((page["begin"], page["end"]) == (0, 1) for page in pages)
                    sizes[step] = len(encode_json(evidence["body"]).encode())
            assert len(set(sizes.values())) == 1, sizes
            for lengths in ((4, 4), (1, 7), (4, 3)):
                gap = action | {"condition": {"unknown_branch": True}, "work": action["work"] | {
                    "members": [{"id": "request", "context_tokens": lengths[0], "new_tokens": lengths[1], "slot": 0}],
                    "page_table_geometry": [{"page": 2, "fragment": [1, 3]}]}}
                with with_geometry([gap]):
                    outcome = simulate_resident(client, simulate_input(task, root, endpoint, {"mode": "nominal"},
                        storage=0, scan=True), identity=f"geometry-{lengths}")
                    [evidence] = outcome["result"]["gaps"]
                    [member] = evidence["body"]["member_lengths_vector"]
                    assert (member["context_tokens"], member["new_tokens"]) == lengths
                    assert len(evidence["body"]["page_table_geometry"]) == sum(lengths)

            member = gap["work"]["members"][0]
            for ordinal, (changes, code) in enumerate((
                ({"slot": 1}, ErrorCode.INVALID_REFERENCE), ({"new_tokens": 5}, ErrorCode.INVALID_VALUE),
            )):
                invalid = gap | {"work": gap["work"] | {"members": [member | changes]}}
                with with_geometry([invalid]):
                    raises(code, simulate_resident, client, simulate_input(task, root, endpoint, {"mode": "nominal"},
                        storage=0, scan=True), identity=f"invalid-geometry-{ordinal}")
        exploration_reuse(binary, root, task, root / "0.json", action)
        condition_round_trip(binary, root / "conditions", task)
        completed_query_margins(binary, root / "completed-query", original)
        zero_quota_host(binary, root, task, root / "0.json", action)

        assert oracle.wait(timeout=3) == 0
        checker = StreamSynchronization()
        for line in trace.read_bytes().splitlines():
            checker.observe(decode_json(line))
        report = checker.finish()
        assert report["waits_with_completed_frontier"] == report["matched_dependencies"] == 1
        assert report["activations_missing"] == report["extra_dependencies"] == 0


if __name__ == "__main__":
    suite, directory = sys.argv[1:]
    routines = {"resident_jobs": resident_jobs, "timeline_and_gaps": timeline_and_gaps}
    routines[suite](Path(directory))
