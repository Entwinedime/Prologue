"""Describe model geometry, worker roles and the observed state of native resources."""

from __future__ import annotations

from prologue.common.io import read_json, write_json
from prologue.integrations.frameworks.sglang.observation.kv_evidence import NativeKvFacts
from prologue.integrations.frameworks.sglang.shared.lowering import AttentionCatalog, SourceLayout, stream_declarations
from prologue.integrations.platforms.ascend.analysis.commands import ScopedTasks, tensor_layouts
from prologue.integrations.platforms.ascend.analysis.observation import AscendObservation


def observed_graph(directory, rank, recording, trace, *, evidence):
    recording["scopes"] = SourceLayout(recording["environment"], tensor_layouts).lower(recording["scopes"])
    return AscendObservation(directory, rank, recording, trace, evidence=evidence)


def serving_facts(directory, rank, trace, *, evidence):
    native = NativeKvFacts(directory, rank)
    recording = native.document()
    observation = observed_graph(directory, rank, recording, trace, evidence=evidence)
    observation.name_streams(*stream_declarations(recording))
    facts = observation.document()
    facts["resources"] = SourceLayout.resource_bindings(facts)
    native.connect_metadata(facts)
    if evidence and (timing := native.protocol_timings()) is not None:
        facts["measurements"]["pd_protocol"] = timing
    return facts


def publish_cuts(source, work, rank, identities, runner, output):
    catalog = AttentionCatalog.extract(
        source, work, rank, identities, read_json(runner), ScopedTasks.source
    )
    write_json(output, catalog)
