"""Shared CPU-only wire fixtures for the Stage 1 and Stage 2 consumer suites."""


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
