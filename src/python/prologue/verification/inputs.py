"""Extract strict measured execution conditions for the timeline engine."""

from collections import defaultdict
from dataclasses import asdict
from pathlib import Path
from tempfile import TemporaryDirectory
from typing import TypeAlias

from prologue.common.io import read_json, write_json
from prologue.host.runtime.docker import ModelingProcess

from .case import CpuKey, NativeCase, port_event
from .causal import ContextValues, TimingUnavailable, realize_clocks
from .common import JsonObject

Step: TypeAlias = tuple[int, JsonObject, CpuKey | None]


def window(begin: int, end: int, origin: int) -> dict[str, int]:
    if begin > end or end < origin:
        raise TimingUnavailable("native condition has a reversed or pre-workload interval")
    return {"begin_ns": max(begin - origin, 0), "end_ns": end - origin}


def build_execution_inputs(case: NativeCase, layouts_by_rank: dict[int, JsonObject]) -> tuple[JsonObject, JsonObject]:
    graphs = {rank: entry.contents.graph for rank, entry in case.sources.items()}
    realized, summary = realize_clocks(case.clocks, graphs, case.joint_graph, case.cpu_times)
    contexts, layout_values = ContextValues(), ContextValues()
    origin = case.origin_ns
    steps: dict[str, list[Step]] = defaultdict(list)
    consumers: dict[CpuKey, set[int]] = defaultdict(set)
    relative = {event: max(stamp - origin, 0) for event, stamp in realized.items()}
    for rank, entry in case.sources.items():
        group, graph = case.groups[rank], graphs[rank]
        for index, identity in entry.identities.items():
            layout = layouts_by_rank[rank][str(index)]
            entered = port_event(graph["scopes"][index], "call.enter")
            step = {"operation": "action", "source": {"scope": index}, "services": [],
                    "identity": contexts.encode({k: v for k, v in identity.items() if k != "group"}),
                    "layout": layout_values.intern(layout["identity"]),
                    "endpoints": [[event, relative.get((rank, event))] for event in layout["events"]]}
            steps[group].append((realized[rank, entered], step, None))

        for number, read in enumerate(case.native_input_reads[group]):
            steps[group].append((read.begin, {
                "operation": "input", "identity": contexts.encode(read.identity), "source": {"input": number},
                "window": window(read.end, read.end, origin),
            }, None))

        for call in case.cpu_calls[rank]:
            points = [("call.enter", "input", call.entered), ("call.return", "output", call.returned)]
            if call.posted is not None:
                points.append(("transport.post", "output", call.posted))
            elif call.phase == "post":
                raise TimingUnavailable(f"serving CPU post {call.key} lacks a measured transport boundary")
            if call.phase == "wait" or call.execution["operation"] in {"send", "recv"}:
                consumers[call.key].add(rank)
            boundaries = [{"at": {"port": name, "direction": direction}, "window": window(stamp, stamp, origin)}
                          for name, direction, point in points for stamp in (realized[point],)]
            steps[group].append((realized[call.entered], {
                "operation": "cpu", "identity": contexts.encode(call.identity()), "source": call.source(),
                "service_ns": None, "boundaries": boundaries,
            }, call.key if call.phase == "post" else None))

    actors: dict[str, JsonObject] = {}
    posts: dict[CpuKey, list[JsonObject]] = defaultdict(list)
    for group, entries in steps.items():
        ordered = sorted(entries, key=lambda step: step[0])
        actors[group] = {"steps": [step for _, step, _ in ordered]}
        for index, (_, _, key) in enumerate(ordered):
            if key is not None:
                posts[key].append({"group": group, "step": index})

    transfers = []
    for key in posts.keys() | consumers.keys():
        peers = case.cpu_messages[key]
        if len(peers) != 2 or any(peer.completion is None for peer in peers.values()):
            raise TimingUnavailable(f"CPU transfer {key} lacks measured peer readiness")
        last_post = max(realized[peer.posted] for peer in peers.values())
        ready = {}
        for side, rank in zip(("send", "receive"), key[1:3], strict=True):
            peer = peers[rank]
            assert peer.completion is not None
            begin, end = peer.completion
            if peer.consumed is not None:
                end = min(end, realized[peer.consumed])
            if key in posts:
                ready[side] = window(max(begin, last_post), end, origin)
            elif rank in consumers[key] and end > origin:
                raise TimingUnavailable(f"CPU transfer {key} completes during serving without a timed post")
        if key in posts:
            transfers.append({"posts": posts[key], "ready": ready})

    notifications = [{"identity": row.identity, "window": window(row.begin, row.end, origin)}
                     for row in case.pd_notifications]
    document = {"context_values": contexts.values, "layouts": layout_values.values, "actors": actors,
                "ingress": case.ingress_rounds, "notifications": notifications, "transfers": transfers}
    return document, {"status": "extracted", "clock_realization": asdict(summary),
                      "steps": {group: len(actor["steps"]) for group, actor in actors.items()}}


def extract_execution_inputs(case: NativeCase, output: Path, modeling: ModelingProcess) -> JsonObject:
    output.mkdir(parents=True)
    with TemporaryDirectory(dir=output, prefix=".action-layouts-") as temporary:
        layouts = {}
        for rank in case.sources:
            path = Path(temporary) / f"{rank}-layouts.json"
            modeling.run_model("action-layouts", path, case.graphs / f"{rank}-graph.json")
            layouts[rank] = read_json(path)
        document, report = build_execution_inputs(case, layouts)

    write_json(output / "execution-inputs.json", document, replace=False)
    write_json(output / "execution-inputs-report.json", report, indent=2, replace=False)
    return report
