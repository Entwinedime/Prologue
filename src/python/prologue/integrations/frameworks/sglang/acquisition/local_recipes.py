"""Acquire native scheduler, model and receiver configuration-private evidence."""

from collections import defaultdict
from collections.abc import Sequence
from dataclasses import replace
from itertools import pairwise
from pathlib import Path
from tempfile import TemporaryDirectory

from prologue.common.capture import JsonObject
from prologue.common.cost import cost_identity
from prologue.common.io import read_json, write_json
from prologue.host.acquisition.options import LocalAcquisitionOptions
from prologue.host.acquisition.recording import PublishedCapture
from prologue.host.acquisition.rules import EvidenceGap, missing_root
from prologue.host.libraries.release import asset_path
from prologue.host.performance.requirements import MeasuredWork
from prologue.host.runtime.docker import ModelingProcess
from prologue.integrations.frameworks.sglang.abi.symbols import SYMBOLS
from prologue.integrations.frameworks.sglang.shared.configuration import NativeConfiguration
from prologue.integrations.frameworks.sglang.shared.lowering import BatchOperands, bind_location_rows
from prologue.integrations.platforms.ascend.host.deployment import AscendDeployment
from prologue.integrations.platforms.ascend.spec import ASCEND

from .contracts import LocalCut, LocalRule, WorkerDomain
from .evidence import BatchReadback, CostSamples, WorkerCapture
from .host_samples import HostCostSamples

PrebuiltSession = tuple[JsonObject, dict[str, int]]
SchedulerSession = tuple[JsonObject, JsonObject | None, JsonObject]
SingleCutKey = tuple[
    JsonObject, tuple[str, Sequence[JsonObject]] | None, list[JsonObject], JsonObject | None, bool, JsonObject | None,
]
PeerSession = tuple[JsonObject, list, JsonObject]
Qualification = tuple[dict[str, JsonObject], list[JsonObject]]


def bootstrap_episodes(configuration: NativeConfiguration) -> list[JsonObject]:
    """Construct tiny config-driven episodes covering regular lifecycles without touching target workloads."""
    values = configuration.values
    page = values["page_size"]
    max_running = values["max_running_requests"]
    max_prefill = values["max_prefill_tokens"]
    max_total = values["max_total_tokens"]

    # Default 64 prompt -> 4 decode hits page-aligned extend and multi-page release (5 pages/req at page_size=16).
    c4_width = min(4, max_running)
    prompt_len = min(64, max(page, max_prefill // max(1, c4_width)))
    prompt_len = min(prompt_len, max(1, max_total // max(1, c4_width) - 4))
    decode_steps = min(4, max(1, max_total // max(1, c4_width) - prompt_len))

    def requests(prefix: str, count: int, length: int, outputs: int, *, shared: bool = False) -> list[JsonObject]:
        return [
            {
                "id": f"{prefix}-{index}",
                "prompt": [[101 if shared else 101 + index, length]],
                "next_token": 201 + index,
                "output_tokens": outputs,
            }
            for index in range(count)
        ]

    episodes: list[JsonObject] = [
        {
            "name": "episode-c1",
            "cut": "episode",
            "phase": "episode",
            "requests": requests("boot-c1", 1, prompt_len, decode_steps),
        }
    ]
    if c4_width > 1:
        episodes.append({
            "name": f"episode-c{c4_width}",
            "cut": "episode",
            "phase": "episode",
            "requests": requests(f"boot-c{c4_width}", c4_width, prompt_len, decode_steps),
        })

    chunk = values["prefill_chunk_tokens"]
    if chunk > 0 and max_total >= chunk + page + 2:
        episodes.append({
            "name": "episode-chunk",
            "cut": "episode",
            "phase": "episode",
            "requests": requests("boot-chunk", 1, chunk + page, 2),
        })

    if values["prefix_cache"] and max_total >= prompt_len + 4:
        prefix_reqs = requests("boot-pfx", 2, prompt_len, 2, shared=True)
        episodes.append({
            "name": "episode-prefix",
            "cut": "episode",
            "phase": "episode",
            "requests": prefix_reqs,
            "groups": [[prefix_reqs[0]["id"]], [prefix_reqs[1]["id"]]],
        })

    return episodes


class LocalPrebuilt(LocalRule):
    name = "sglang.pd_receiver_prebuilt_table"
    worker = "--local-prebuilt"
    conditions = ("worker", "pool_geometry")
    condition = {"owner": "prebuilt_prepare", "entry": "call.enter", "exit": "call.return",
                 "phase": "prefill", "state_accesses": []}
    capacity = ("page_size", "kv_pages", "slot_capacity", "sequence_capacity")

    def matches(self, query: JsonObject) -> bool:
        return (self.missing_action(query, "segment") and query["condition"] == self.condition
                and query["domain"]["implementation"]["disaggregation_mode"] == "decode")

    def operands(self, query: JsonObject) -> list[JsonObject]:
        members = query.get("members", [])
        params = query["parameters"]
        lengths = [m["new_tokens"] for m in members]

        if (not members or len({m["id"] for m in members}) != len(members)
                or any(m["context_tokens"] != 0 for m in members)
                or any(n <= 0 for n in lengths)):
            raise EvidenceGap("unbound_admitted_members", required="ordered_distinct_members_with_cold_local_kv")
        if ((len(lengths), sum(lengths)) != (params["members"], params["input_tokens"])
                or max(lengths) > params["sequence_capacity"] or len(lengths) > params["slot_capacity"]
                or sum((n + params["page_size"] - 1) // params["page_size"] for n in lengths) > params["kv_pages"]):
            raise EvidenceGap("incompatible_receiver_geometry", lengths=lengths, parameters=params)

        return members

    @classmethod
    def session_key(cls, query: JsonObject, deployment: JsonObject) -> PrebuiltSession:
        return query["domain"], {k: query["parameters"][k] for k in cls.capacity}

    def cut(
        self, queries: list[JsonObject], session: PrebuiltSession, deployment: JsonObject,
        arguments: LocalAcquisitionOptions,
    ) -> LocalCut:
        domain, capacity = session

        impl = domain["implementation"]
        if (not impl["cache"]["disabled"] or capacity["page_size"] != impl["page_size"]
                or impl["allocator"] != SYMBOLS.paged_allocator
                or impl["cache"]["type"] != SYMBOLS.chunk_cache):
            raise EvidenceGap("unsupported_receiver_pool", allocator=impl["allocator"], cache=impl["cache"])

        batches = [self.operands(q) for q in queries]
        page = capacity["page_size"]
        sizes = [m["new_tokens"] for batch in batches for m in batch]
        if len(sizes) > capacity["slot_capacity"] or sum((s + page - 1) // page for s in sizes) > capacity["kv_pages"]:
            raise EvidenceGap("different_sessions_required", conditions=["live_receiver_slots_and_pages"])

        job = {"domain": domain, "rank": WorkerDomain.rank(domain), "capacity": capacity, "batches": batches}
        return LocalCut(job, [self.physical_card(domain, deployment)], impl["framework_revision"],
                        impl["model"]["_name_or_path"])

    def qualify(
        self, queries: list[JsonObject], recording: PublishedCapture, timeout: float | None = None,
    ) -> Qualification:
        facts, measurements = (self.recording_part(recording, part) for part in ("facts", "boundary"))
        answers = self.qualify_rows(queries, facts, measurements["rows"])
        return self.asset("structure/receiver.json", facts, answers)

    def qualify_rows(
        self, queries: list[JsonObject], facts: JsonObject, measurements: Sequence[JsonObject],
    ) -> list[JsonObject]:
        answers = []
        calls = [scope for scope in facts["scopes"] if scope["role"] == "segment"
                 and scope["bindings"]["segment"]["owner"] == self.condition["owner"]]
        for query, row, call in zip(queries, measurements, calls, strict=True):
            if row["members"] != self.operands(query) or not row["verified_kv"]:
                answers.append({"status": "untriggered", "missing": "matching_receiver_writes_and_readable_kv"})
                continue

            bind_location_rows(call, row["request_slots"], row["writes"])
            answers.append({"status": "qualified", "asset": "structure/receiver.json"})

        # One observation contains all calls. A failed readback would make a shared source unsafe to import.
        if any(answer["status"] != "qualified" for answer in answers):
            incomplete = {"status": "untriggered", "missing": "verified_session"}
            return [answer if answer["status"] != "qualified" else incomplete for answer in answers]
        return answers


class LocalPrebuiltHost(LocalPrebuilt):
    name = "sglang.pd_receiver_host_service"
    priority = 20
    compiler_gap = "missing_work_compiler"

    def matches(self, query: JsonObject) -> bool:
        if query.get("work") not in {"host", "device", "transfer"}:
            return False

        work = query["definition"]["work"][query["interval"]]
        invocation = query.get("invocation", {})
        domain = query["domain"]
        return ("copy" not in work and invocation.get("condition") == self.condition
                and WorkerDomain.native_domain(domain) and domain["implementation"]["disaggregation_mode"] == "decode")

    @staticmethod
    def invocation(query: JsonObject) -> JsonObject:
        return query["invocation"] | {"domain": query["domain"]}

    @classmethod
    def invocations(cls, queries: list[JsonObject]) -> dict[str, JsonObject]:
        batches = {}
        for query in queries:
            invocation = cls.invocation(query)
            batches.setdefault(cost_identity(invocation), invocation)

        return batches

    @classmethod
    def session_key(cls, query: JsonObject, deployment: JsonObject) -> PrebuiltSession:
        return super().session_key(cls.invocation(query), deployment)

    def cut(
        self, queries: list[JsonObject], session: PrebuiltSession, deployment: JsonObject,
        arguments: LocalAcquisitionOptions,
    ) -> LocalCut:
        cut = super().cut(list(self.invocations(queries).values()), session, deployment, arguments)
        return replace(cut, worker="--local-prebuilt-pair", host_timing=True)

    def qualify(
        self, queries: list[JsonObject], recording: PublishedCapture, timeout: float | None = None,
    ) -> Qualification:
        rank = WorkerDomain.rank(queries[0]["domain"])
        structure, timing = (WorkerCapture(recording, rank, part) for part in ("structure", "timing"))
        trace = structure.source / "sdk/trace.json"
        facts = structure.observed_facts(structure.source, rank, trace)
        batches = self.invocations(queries)
        results = self.qualify_rows(list(batches.values()), facts, structure.read("boundary")["rows"])
        if any(result["status"] != "qualified" for result in results):
            by_batch = dict(zip(batches, results, strict=True))
            answers = [by_batch[cost_identity(self.invocation(query))] for query in queries]
            return {}, answers

        model = self.compiler(timeout)
        with TemporaryDirectory(dir=recording.directory.parent) as scratch:
            catalog = structure.project_work(facts, model, Path(scratch))
            host = HostCostSamples.local(structure, timing, catalog)

            # The structural run also measures device work and transfers owned by this receiver cut.
            products = CostSamples.device_support(facts, catalog)
            if host["samples"]:
                products["samples/receiver-host.json"] = host

        uncovered = {asset: MeasuredWork(table).uncovered(queries, None, None) for asset, table in products.items()}
        answers = []
        for index in range(len(queries)):
            asset = next((name for name, missing in uncovered.items() if index not in missing), None)
            if asset is None:
                answers.append({"status": "untriggered", "detail": "requested_work_interval_was_not_measured"})
                continue

            answers.append({"status": "qualified", "asset": asset,
                            "support": [name for name in products if name != asset]})

        return (products if any(answer["status"] == "qualified" for answer in answers) else {}), answers


class LocalWorkerBinding(LocalRule):
    name = "sglang.ascend.worker_initialization"
    compiler_gap = "missing_template_compiler"
    conditions = ("worker_initial_state",)

    def matches(self, query: JsonObject) -> bool:
        if query.get("status") != "missing_worker_binding" or query.get("action") != "initialize_workers":
            return False
        structures = query["domain"]["instances"]
        structure = structures.get("null", {})
        return (structures.keys() == {"null"} and len(query["instances"]) == 1
                and structure["attention_backend"] in ASCEND.strided_attention
                and structure["pp"] == structure["ep"] == 1
                and "expert_layout" not in query["instances"][0]["readback"]["implementation"])

    def cut(
        self, queries: list[JsonObject], first: JsonObject, deployment: JsonObject,
        arguments: LocalAcquisitionOptions,
    ) -> LocalCut:
        self.binary()
        instance, = first["instances"]
        structure = first["domain"]["instances"]["null"]

        settings = instance["settings"]
        configuration = NativeConfiguration({
            **settings, **{k: structure[k] for k in ("tp", "pp", "attention_backend", "prefix_cache", "mixed_batches")},
        })

        if settings["max_total_tokens"] < 2:
            raise EvidenceGap("insufficient_warmup_capacity", required_tokens=2)

        model = first["domain"]["model"]
        job = {"model": model, "configuration": configuration.values, "batches": bootstrap_episodes(configuration)}
        cut = LocalCut.workers(job, deployment, structure["tp"])
        return replace(cut, worker="--local-host-pair", host_timing=True)

    def qualify(
        self, queries: list[JsonObject], recording: PublishedCapture, timeout: float | None = None,
    ) -> Qualification:
        episode_names = [batch["name"] for batch in recording.inputs["job"]["batches"]]
        first_cut = episode_names[0]
        ranks = [worker.rank for worker in WorkerCapture.observed(recording, "structure")]

        assets = [
            WorkerCapture(recording, rank, "structure", cut=first_cut).read("facts")
            | WorkerCapture(recording, rank, "structure").read("binding")
            for rank in ranks
        ]
        name = "workers/binding.json"
        binding_product = assets[0] if len(assets) == 1 else {"participants": assets}

        model = self.compiler(timeout)
        support: dict[str, JsonObject] = {}
        for cut_name in episode_names:
            peers = {r: WorkerCapture(recording, r, "timing", cut=cut_name).read("host") for r in ranks}
            for rank in ranks:
                original = WorkerCapture(recording, rank, "structure", cut=cut_name)
                timed = WorkerCapture(recording, rank, "timing", cut=cut_name)
                if cut_name != first_cut:
                    support[f"structure/{cut_name}-rank-{rank}.json"] = original.read("facts")

                evidence, catalog = original.measure(model, recording.directory.parent)
                host = HostCostSamples.local(original, timed, catalog, peers=peers)
                if host["samples"]:
                    support[f"samples/{cut_name}-host-rank-{rank}.json"] = host

                device = CostSamples.worker_table(evidence, catalog)
                if device["samples"]:
                    support[f"samples/{cut_name}-device-rank-{rank}.json"] = device

        products = {name: binding_product, **support}
        answer: JsonObject = {"status": "qualified", "asset": name}
        if support:
            answer["support"] = sorted(support)
        return products, [dict(answer) for _ in queries]


class LocalSchedulerBatch(LocalRule):
    name = "sglang.ascend.scheduler_batch"
    compiler_gap = "missing_template_compiler"
    conditions = ("config", "deployment")

    @staticmethod
    def action(query: JsonObject) -> JsonObject:
        return query["invocation"] | {"domain": query["domain"]} if "work" in query else query

    @classmethod
    def native_invocation(cls, query: JsonObject) -> bool:
        return "invocation" in query and cls.supports(cls.action(query))

    def matches(self, query: JsonObject) -> bool:
        if "work" in query:
            return query["work"] in {"host", "device", "transfer"} and self.native_invocation(query)

        model_guard = (query.get("action") == "run_batch" and query.get("status") == "unmatched_conditions"
                       and query.get("cut", {}).get("cause") == "guard")
        return (missing_root(query) or model_guard) and self.supports(query)

    @staticmethod
    def supports(query: JsonObject) -> bool:
        cut = BatchOperands.cut(query)
        if cut is None or not WorkerDomain.dense_worker(query["domain"]):
            return False

        # Stateful scheduling cuts (cache, chunking, mixed batches) rely on native replay, never synthetic seeding.
        impl = query["domain"]["implementation"]
        stateful = not impl["cache"]["disabled"] or any(impl["scheduling"].values())
        return not stateful or bool(query.get("preparation", {}).get("replay"))

    @classmethod
    def session_key(cls, query: JsonObject, deployment: JsonObject) -> SchedulerSession:
        act = cls.action(query)
        inputs = act.get("native_inputs")
        configuration = inputs["configuration"] if inputs is not None else None
        return WorkerDomain.role_plan(query["domain"]), configuration, deployment

    @staticmethod
    def cut_key(query: JsonObject) -> SingleCutKey:
        cut = BatchOperands.cut(query)
        phase = cut[0] if cut else None
        queues = query.get("preparation") if phase in BatchOperands.replay_phases else None
        if queues is None and phase == "scheduler":
            queues = BatchOperands.queue_input(query)

        separate = query.get("context", {}).get("right", []) if phase == "selection" else []
        if phase == "scheduler" and queues is not None:
            running = {m["id"] for m in queues["running"]}
            separate = [m for m in queues["previous"] if m["id"] not in running]

        return query["domain"], cut, separate, query.get("native_inputs"), query["action"] == "run_batch", queues

    @staticmethod
    def priming(
        phase: str,
        members: list[JsonObject],
        separate: list[JsonObject],
        rows: list[JsonObject],
        max_prefill_tokens: int,
        page_size: int,
    ) -> list[JsonObject]:
        arrivals: dict[tuple[int, bool], list[str]] = defaultdict(list)
        prompts: dict[str, int] = {}
        right = {member["id"] for member in separate}
        for member, row in zip(members, rows, strict=True):
            prompt = sum(count for _, count in row["prompt"])
            prompts[member["id"]] = prompt
            if phase in {"admission", "selection", "scheduler"}:
                produced = member["generated_tokens"]
                if phase == "admission" and (produced or member["committed_tokens"]):
                    raise EvidenceGap("unbound_batch_progress", required="cold_waiting_queue")
            else:
                produced = 0 if phase == "prefill" else member["context_tokens"] - prompt + 1
                if (member["phase"] != phase or (phase == "decode" and (member["new_tokens"] != 1 or produced < 1))
                        or (phase == "prefill" and (member["context_tokens"], member["new_tokens"]) != (0, prompt))):
                    raise EvidenceGap("unbound_batch_progress", required="native_prompt_and_context")

            if not 0 <= produced <= row["output_tokens"] or (phase == "decode" and produced == row["output_tokens"]):
                raise EvidenceGap("unbound_batch_progress", required="reachable_local_generation")
            if produced:
                arrivals[produced, member["id"] in right].append(member["id"])

        # Prefill advances only its entrants; decode advances all active members in this non-mixed scheduler.
        # Split each cohort along PrefillAdder's single-step budget so prepare_cohort() always prefills in one step.
        cohorts = sorted(arrivals, key=lambda entry: (-entry[0], entry[1]))
        plan: list[JsonObject] = []
        for current, following in pairwise([*cohorts, (1, False)]):
            sub_batches: list[list[str]] = []
            batch: list[str] = []
            remaining = max_prefill_tokens
            for member_id in arrivals[current]:
                batch.append(member_id)
                remaining -= -(-prompts[member_id] // page_size) * page_size
                if remaining <= 0:
                    sub_batches.append(batch)
                    batch = []
                    remaining = max_prefill_tokens
            if batch:
                sub_batches.append(batch)

            decode_steps = current[0] - following[0]
            for index, admit in enumerate(sub_batches):
                plan.append({"admit": admit, "decode_steps": decode_steps if index == len(sub_batches) - 1 else 0})
        return plan

    @classmethod
    def cut_spec(cls, action: JsonObject, deployment: JsonObject) -> tuple[JsonObject, NativeConfiguration]:
        domain, cut, separate, inputs, model, queues = cls.cut_key(action)
        if inputs is None:
            raise EvidenceGap("unbound_scheduler_inputs", required=["configuration", "requests"])

        phase, members = cut
        configuration = NativeConfiguration(inputs["configuration"])
        values, rows = configuration.values, inputs["requests"]
        stateful = bool(values["prefix_cache"] or values["prefill_chunk_tokens"] or values["mixed_batches"])
        replay = queues.get("replay") if queues is not None else None
        if replay is None and stateful:
            raise EvidenceGap("requires_native_replay", required="scheduler_preparation_replay")

        prefix: list[JsonObject] = []
        use_replay = replay is not None
        if not stateful and (model or not use_replay):
            try:
                prefix = cls.priming(phase, members, separate, rows, values["max_prefill_tokens"], values["page_size"])
                use_replay = False
            except EvidenceGap:
                if not use_replay:
                    raise

        batch: JsonObject = {"cut": "model" if model else "host", "phase": phase, "requests": rows, "priming": prefix}
        if use_replay:
            batch["replay"] = {**replay, "prior_requests": inputs["prior_requests"]}
        if phase == "scheduler":
            batch["waiting"] = [m["id"] for m in queues["waiting"]]
        if configuration.tp > 1:
            if AscendDeployment.is_single_device(deployment):
                batch["rank"] = WorkerDomain.rank(domain)
            else:
                batch["peer_ranks"] = sorted(map(int, domain["worker_roles"]))

        return batch, configuration

    @classmethod
    def single_job(cls, query: JsonObject, deployment: JsonObject) -> LocalCut:
        action = cls.action(query)
        batch, configuration = cls.cut_spec(action, deployment)
        batch.pop("peer_ranks", None)
        domain = action["domain"]
        requested = WorkerDomain.observed([{"domain": domain}])
        job = {"configuration": configuration.values, "model": requested["model"], "batch": batch}
        return LocalCut.workers(job, deployment, configuration.tp, domain=domain)

    def cut(
        self, queries: list[JsonObject], session: SchedulerSession, deployment: JsonObject,
        arguments: LocalAcquisitionOptions,
    ) -> LocalCut:
        self.binary()
        specs = [self.cut_spec(self.action(query), deployment) for query in queries]
        configuration = specs[0][1]
        unique: dict[str, JsonObject] = {}
        for batch, _ in specs:
            key = cost_identity(batch)
            if key not in unique:
                unique[key] = batch | {"name": f"cut-{len(unique)}"}

        domain = queries[0]["domain"]
        requested = WorkerDomain.observed([{"domain": domain}])
        job = {"configuration": configuration.values, "model": requested["model"], "batches": list(unique.values())}
        cut = LocalCut.workers(job, deployment, configuration.tp)
        return replace(
            cut,
            revision=domain["implementation"]["framework_revision"],
            worker="--local-host-pair",
            host_timing=True,
        )

    @classmethod
    def verify_readback(
        cls, actions: Sequence[JsonObject], facts: JsonObject, bounds: JsonObject, batch: JsonObject,
    ) -> None:
        if batch["phase"] == "scheduler":
            if any(bounds["queues"] != BatchOperands.queue_input(act) for act in actions):
                raise EvidenceGap("unobserved_scheduler_input", observed=bounds["queues"])
        elif batch["phase"] not in {"admission", "selection", "episode"}:
            observed = BatchReadback.geometry(bounds["members"])
            for act in actions:
                expected = BatchReadback.geometry(BatchOperands.cut(act)[1])
                if observed != expected:
                    raise EvidenceGap("unobserved_batch_geometry", expected=expected, observed=observed)

        transitions = [act["context"] for act in actions if act["action"] == "batch_transform"]
        if transitions:
            observed = [scope["work"]["context"] for scope in facts["scopes"] if scope["role"] == "batch_transform"]
            if any(context not in observed for context in transitions):
                raise EvidenceGap("unobserved_batch_transition", observed=observed)

    def qualify(
        self, queries: list[JsonObject], recording: PublishedCapture, timeout: float | None = None,
    ) -> Qualification:
        deployment = recording.inputs["deployment"]
        batches = recording.inputs["job"]["batches"]
        by_spec = {cost_identity({k: v for k, v in batch.items() if k != "name"}): batch["name"] for batch in batches}

        by_cut_rank: dict[tuple[str, int], list[tuple[int, JsonObject]]] = defaultdict(list)
        for index, query in enumerate(queries):
            spec, _ = self.cut_spec(self.action(query), deployment)
            cut_name = by_spec[cost_identity(spec)]
            rank = WorkerDomain.rank(query["domain"])
            by_cut_rank[cut_name, rank].append((index, query))

        model = self.compiler(timeout)
        observed_workers = WorkerCapture.observed(recording, "structure")
        products: dict[str, JsonObject] = {}
        answers: list[JsonObject | None] = [None] * len(queries)

        with TemporaryDirectory(dir=recording.directory.parent) as scratch:
            scratch_dir = Path(scratch)
            for batch_spec in batches:
                cut_name = batch_spec["name"]
                cut_ranks = sorted(
                    worker.rank for worker in observed_workers if cut_name in worker.manifest.get("cuts", {})
                )
                cut_assets: dict[str, JsonObject] = {}
                cut_query_indices: list[int] = []

                peers = {r: WorkerCapture(recording, r, "timing", cut=cut_name).read("host") for r in cut_ranks}

                for rank in cut_ranks:
                    original = WorkerCapture(recording, rank, "structure", cut=cut_name)
                    timed = WorkerCapture(recording, rank, "timing", cut=cut_name)
                    facts, bounds = original.read("facts"), original.read("boundary")

                    targeted = by_cut_rank.get((cut_name, rank), ())
                    if targeted:
                        self.verify_readback([self.action(q) for _, q in targeted], facts, bounds, batch_spec)

                    evidence, catalog = original.measure(model, scratch_dir)
                    host_report = HostCostSamples.local(original, timed, catalog, peers=peers)
                    device_table = CostSamples.worker_table(evidence, catalog)

                    struct_asset = f"structure/{cut_name}-rank-{rank}.json"
                    host_asset = f"samples/{cut_name}-host-rank-{rank}.json"
                    device_asset = f"samples/{cut_name}-device-rank-{rank}.json"

                    cut_assets[struct_asset] = facts
                    if host_report["samples"]:
                        cut_assets[host_asset] = host_report
                    if device_table["samples"]:
                        cut_assets[device_asset] = device_table

                    template_items = [(i, q) for i, q in targeted if "work" not in q]
                    host_items = [(i, q) for i, q in targeted if q.get("work") == "host"]
                    device_items = [(i, q) for i, q in targeted if q.get("work") in {"device", "transfer"}]

                    if template_items:
                        tpl_answers = self.select([q for _, q in template_items], original, struct_asset, model)
                        for (i, _), ans in zip(template_items, tpl_answers, strict=True):
                            answers[i] = ans
                            cut_query_indices.append(i)

                    if host_items:
                        host_qs = [q for _, q in host_items]
                        missing = MeasuredWork(host_report).uncovered(host_qs, model, scratch_dir)
                        for pos, (i, _) in enumerate(host_items):
                            answers[i] = (
                                {"status": "untriggered", "detail": missing[pos]}
                                if pos in missing
                                else {"status": "qualified", "asset": host_asset}
                            )
                            cut_query_indices.append(i)

                    if device_items:
                        dev_qs = [q for _, q in device_items]
                        missing = MeasuredWork(device_table).uncovered(dev_qs, model, scratch_dir)
                        for pos, (i, _) in enumerate(device_items):
                            answers[i] = (
                                {"status": "untriggered", "detail": missing[pos]}
                                if pos in missing
                                else {"status": "qualified", "asset": device_asset}
                            )
                            cut_query_indices.append(i)

                qualified_on_cut = [i for i in cut_query_indices if answers[i]["status"] == "qualified"]
                if qualified_on_cut:
                    products.update(cut_assets)
                    for i in qualified_on_cut:
                        asset = answers[i]["asset"]
                        support = sorted(name for name in cut_assets if name != asset)
                        if support:
                            answers[i]["support"] = support

        return products, answers

    def select(
        self, queries: list[JsonObject], worker: WorkerCapture, asset: str, modeling: ModelingProcess,
    ) -> list[JsonObject]:
        # Reuse production selection, including guards and ambiguity. Only a directly observed input can fill a gap.
        answers: list[JsonObject] = []
        with TemporaryDirectory(dir=worker.recording.directory.parent) as scratch:
            root = Path(scratch)
            graph, library = root / "graph.json", root / "templates.json"
            modeling.run_model("project", graph, asset_path(worker.source, worker.manifest["facts"]))
            modeling.run_model("templates", library, graph)

            for i, query in enumerate(queries):
                demand, answer = root / "query.json", root / f"answer-{i}.json"
                write_json(demand, query)
                modeling.run_model("query-template", answer, library, demand)
                selection = read_json(answer)
                covered = selection["status"] == "covered" and "observation" in selection
                answers.append(
                    {"status": "qualified", "asset": asset}
                    if covered
                    else {"status": "untriggered", "selection": selection}
                )

        return answers


class LocalPeerWork(LocalRule):
    name = "sglang.ascend.peer_service"
    compiler_gap = "missing_work_compiler"
    conditions = ("native_batch", "physical_peer_operands")

    def matches(self, query: JsonObject) -> bool:
        operand = query.get("features", {}).get("transport")
        return (query.get("work") == "collective" and operand and len(operand["members"]) > 1
                and LocalSchedulerBatch.native_invocation(query))

    @staticmethod
    def session_key(query: JsonObject, deployment: JsonObject) -> PeerSession:
        action = LocalSchedulerBatch.action(query)
        domain, *batch = LocalSchedulerBatch.cut_key(action)
        operand = {name: value for name, value in query["features"]["transport"].items() if name != "rank"}

        # The probe observes the whole participating group in the same native batch.
        return WorkerDomain.role_plan(domain), batch, operand

    def cut(
        self, queries: list[JsonObject], session: PeerSession, deployment: JsonObject,
        arguments: LocalAcquisitionOptions,
    ) -> LocalCut:
        cut = LocalSchedulerBatch.single_job(queries[0], deployment)
        peers = session[2]["members"]
        if cut.job.get("single_device"):
            raise EvidenceGap("missing_physical_peers", required_ranks=peers, physical_devices=cut.cards)

        # Service after rendezvous requires simultaneous arrivals from every peer.
        cut.job["batch"]["peer_ranks"] = peers
        return cut

    def qualify(
        self, queries: list[JsonObject], recording: PublishedCapture, timeout: float | None = None,
    ) -> Qualification:
        model = self.compiler(timeout)
        by_rank = {}
        for index, query in enumerate(queries):
            by_rank.setdefault(WorkerDomain.rank(query["domain"]), {})[index] = query

        products, answers = {}, {}
        with TemporaryDirectory(dir=recording.directory.parent) as scratch:
            directory = Path(scratch)
            for rank, report in CostSamples.transport(recording, queries, model, directory):
                group = by_rank[rank]
                asset = f"samples/transport-{rank}.json"
                missing = MeasuredWork(report).uncovered(list(group.values()), model, directory)
                result = [{"status": "untriggered", "detail": missing[i]} if i in missing
                          else {"status": "qualified", "asset": asset} for i in range(len(group))]
                assets, result = LocalRule.asset(asset, report, result)
                products.update(assets)
                answers.update(zip(group, result, strict=True))

        return products, [answers[index] for index in range(len(queries))]


rules = (LocalPrebuilt, LocalPrebuiltHost, LocalWorkerBinding, LocalSchedulerBatch, LocalPeerWork)
