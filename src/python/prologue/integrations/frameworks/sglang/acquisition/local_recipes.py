"""Acquire native scheduler, model and receiver configuration-private evidence."""

from collections import defaultdict
from collections.abc import Iterator, Sequence
from dataclasses import replace
from itertools import pairwise
from pathlib import Path
from tempfile import TemporaryDirectory

from prologue.common.capture import JsonObject
from prologue.common.cost import cost_identity
from prologue.common.io import read_json, write_json
from prologue.host.acquisition.options import LocalAcquisitionOptions
from prologue.host.acquisition.recording import PublishedCapture, SessionCapture
from prologue.host.acquisition.rules import EvidenceGap, missing_root
from prologue.host.libraries.release import asset_path
from prologue.host.performance.requirements import CostRequirements, MeasuredWork
from prologue.host.runtime.docker import DockerImage, ModelingProcess
from prologue.integrations.frameworks.sglang.abi.symbols import SYMBOLS
from prologue.integrations.frameworks.sglang.shared.configuration import NativeConfiguration
from prologue.integrations.frameworks.sglang.shared.lowering import BatchOperands, bind_location_rows
from prologue.integrations.platforms.ascend.spec import ASCEND

from .contracts import LocalCut, LocalRule, WorkerDomain, scheduler_batch_rule
from .evidence import BatchReadback, CostSamples, WorkerCapture
from .host_samples import HostCostSamples

PrebuiltSession = tuple[JsonObject, dict[str, int]]
SchedulerSession = tuple[
    JsonObject, tuple[str, Sequence[JsonObject]] | None, list[JsonObject], JsonObject | None, bool, JsonObject | None,
]
PeerSession = tuple[JsonObject, tuple[str, Sequence[JsonObject]] | None, JsonObject]
Qualification = tuple[dict[str, JsonObject], list[JsonObject]]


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
        instance, = first["instances"]
        structure = first["domain"]["instances"]["null"]

        settings = instance["settings"]
        configuration = NativeConfiguration({
            **settings, **{k: structure[k] for k in ("tp", "pp", "attention_backend", "prefix_cache", "mixed_batches")},
        })

        if settings["max_total_tokens"] < 2:
            raise EvidenceGap("insufficient_warmup_capacity", required_tokens=2)

        model = first["domain"]["model"]
        job = {"model": model, "configuration": configuration.values}
        return LocalCut.workers(job, deployment, structure["tp"])

    def qualify(
        self, queries: list[JsonObject], recording: PublishedCapture, timeout: float | None = None,
    ) -> Qualification:
        assets = [worker.read("facts") | worker.read("binding") for worker in WorkerCapture.observed(recording)]
        name = "workers/binding.json"
        product = assets[0] if len(assets) == 1 else {"participants": assets}

        return {name: product}, [{"status": "qualified", "asset": name} for _ in queries]


class LocalSchedulerBatch(LocalRule):
    name = scheduler_batch_rule
    compiler_gap = "missing_template_compiler"
    conditions = ("worker", "batch_operands")

    def calibration_cuts(self, job: JsonObject, sequence_capacity: int) -> dict[str, JsonObject]:
        batch = job["batch"]
        rows = batch["requests"]
        config = job["configuration"]
        if (batch["cut"] != "model" or batch["phase"] != "prefill" or len(rows) < 2
                or config["prefill_chunk_tokens"]):
            return {}

        sizes = [sum(n for _, n in row["prompt"]) for row in rows]
        length = max(sizes)
        longest = rows[sizes.index(length)]
        page = config["page_size"]

        # The longest member may be admitted alone. Bound the measured endpoint by the original batch and native limits.
        room = sequence_capacity - longest["output_tokens"] if sequence_capacity is not None else length
        upper = min((length + page - 1) // page * page, sum(sizes), room,
                    config["max_prefill_tokens"], config["max_total_tokens"])
        prompt = longest["prompt"].copy()
        token, count = prompt[-1]
        prompt[-1] = [token, count + max(0, upper - length)]

        # Calibration starts with its own empty pool. Target replay and queue state cannot carry over.
        calibration = {"cut": "model", "phase": "prefill", "priming": []}
        if "rank" in batch:
            calibration["rank"] = batch["rank"]
        result = {"single-prefill": calibration | {"requests": [longest | {"prompt": prompt}]}}

        # Two live cohorts can join on Decode. One step of progress distinguishes the cohorts without replaying long
        # requests.
        active = [row for row in rows if row["output_tokens"] > 1]
        if len(active) < 2:
            return result
        left, right = active[:-1], active[-1]
        lead = int(all(row["output_tokens"] > 2 for row in left))
        priming = [{"admit": [r["id"] for r in left], "decode_steps": lead},
                   {"admit": [right["id"]], "decode_steps": 0}]
        final = [r | {"output_tokens": 2 + lead} for r in left] + [right | {"output_tokens": 2}]
        joined = calibration | {"phase": "decode", "requests": final, "priming": priming}

        return result | {"joined-forward": joined, "joined-result": joined | {"cut": "host"}}

    def calibration_products(
        self, recording: PublishedCapture, rank: int, model: ModelingProcess,
    ) -> tuple[dict[str, JsonObject], dict[str, JsonObject]]:
        batches = recording.inputs["job"]["calibration"]

        products, rejected = {}, {}
        for name, batch in batches.items():
            worker, timed = (WorkerCapture(recording, rank, part, cut=name) for part in ("structure", "timing"))
            boundary = worker.read("boundary")
            expected = []
            for row in batch["requests"]:
                length = sum(n for _, n in row["prompt"])
                context, count = (0, length) if batch["phase"] == "prefill" else (length + row["output_tokens"] - 2, 1)
                expected.append({
                    "id": row["id"], "phase": batch["phase"], "context_tokens": context, "new_tokens": count,
                })

            observed = BatchReadback.geometry(boundary["members"])
            if observed != expected:
                rejected[name] = {
                    "status": "unobserved_calibration_geometry", "expected": expected, "observed": observed,
                }
                continue

            facts, catalog = worker.measure(model, recording.directory.parent)
            host = HostCostSamples.local(worker, timed, catalog)
            device = CostSamples.worker_table(facts, catalog)

            # Copies in serving may wait for an input. The ready-buffer sampler owns their durations.
            if copies := [[d, i, f] for work, d, i, f in catalog if "copy" in work]:
                device["required_work"] = copies
            for kind, table, parts in (("host", host, ["structure", "timing"]), ("device", device, ["structure"])):
                probe = {"cut": name, "rank": rank, "parts": parts}
                products[f"samples/{name}-{kind}.json"] = table | {"native_probe": probe}

            if batch["cut"] == "host":
                merges = [scope for scope in facts["scopes"] if scope["role"] == "batch_transform"
                          and scope["work"]["context"]["operation"] == "merge"]
                merge, = merges

                products[f"structure/{name}.json"] = worker.read("facts") | {"export_site": merge["site"]}

        return products, rejected

    def matches(self, query: JsonObject) -> bool:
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

    @staticmethod
    def session_key(query: JsonObject, deployment: JsonObject) -> SchedulerSession:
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
        phase: str, members: list[JsonObject], separate: list[JsonObject], rows: list[JsonObject],
    ) -> list[JsonObject]:
        arrivals = defaultdict(list)
        right = {member["id"] for member in separate}
        for member, row in zip(members, rows, strict=True):
            if phase in {"admission", "selection", "scheduler"}:
                produced = member["generated_tokens"]
                if phase == "admission" and (produced or member["committed_tokens"]):
                    raise EvidenceGap("unbound_batch_progress", required="cold_waiting_queue")
            else:
                prompt = sum(count for _, count in row["prompt"])
                produced = 0 if phase == "prefill" else member["context_tokens"] - prompt + 1
                if (member["phase"] != phase or (phase == "decode" and (member["new_tokens"] != 1 or produced < 1))
                        or (phase == "prefill" and (member["context_tokens"], member["new_tokens"]) != (0, prompt))):
                    raise EvidenceGap("unbound_batch_progress", required="native_prompt_and_context")

            if not 0 <= produced <= row["output_tokens"] or phase == "decode" and produced == row["output_tokens"]:
                raise EvidenceGap("unbound_batch_progress", required="reachable_local_generation")
            if produced:
                arrivals[produced, member["id"] in right].append(member["id"])

        # Prefill advances only its entrants. Decode advances all active members in this non-mixed scheduler.
        cohorts = sorted(arrivals, key=lambda entry: (-entry[0], entry[1]))
        return [{"admit": arrivals[current], "decode_steps": current[0] - following[0]}
                for current, following in pairwise([*cohorts, (1, False)])]

    @classmethod
    def job(cls, session: SchedulerSession, deployment: JsonObject) -> LocalCut:
        domain, cut, separate, inputs, model, queues = session
        if inputs is None:
            raise EvidenceGap("unbound_scheduler_inputs", required=["configuration", "requests"])

        phase, members = cut
        configuration = NativeConfiguration(inputs["configuration"])
        requested = WorkerDomain.observed([{"domain": domain}])

        values, rows = configuration.values, inputs["requests"]
        replay = queues.get("replay") if queues is not None else None
        if replay is None and (values["prefix_cache"] or values["prefill_chunk_tokens"] or values["mixed_batches"]):
            raise EvidenceGap("requires_native_replay", required="scheduler_preparation_replay")

        prefix = [] if replay is not None else cls.priming(phase, members, separate, rows)
        batch = {"cut": "model" if model else "host", "phase": phase, "requests": rows, "priming": prefix}
        if replay is not None:
            batch["replay"] = {**replay, "prior_requests": inputs["prior_requests"]}
        if phase == "scheduler":
            batch["waiting"] = [m["id"] for m in queues["waiting"]]

        job = {"configuration": values, "model": requested["model"], "batch": batch}
        return LocalCut.workers(job, deployment, configuration.tp, domain=domain)

    @classmethod
    def work_job(cls, queries: list[JsonObject], deployment: JsonObject) -> LocalCut:
        actions = cls.invocations(queries)
        if not all("native_inputs" in action and cls.supports(action) for action in actions):
            raise EvidenceGap("unbound_native_work", required="supported_native_invocation_and_request_operands")
        return cls.job(cls.common_session(actions, deployment), deployment)

    @staticmethod
    def invocations(queries: list[JsonObject]) -> list[JsonObject]:
        return [q.get("invocation", {}) | {"domain": q["domain"]} for q in queries]

    def cut(
        self, queries: list[JsonObject], session: SchedulerSession, deployment: JsonObject,
        arguments: LocalAcquisitionOptions,
    ) -> LocalCut:
        self.binary()
        cut = self.job(session, deployment)
        batch = cut.job["batch"]
        if "rank" in batch and not cut.job["single_device"]:
            roles = queries[0]["domain"]["worker_roles"].values()
            batch["peer_ranks"] = sorted({batch["rank"], *(role["representative"] for role in roles)})

        calibration = self.calibration_cuts(cut.job, queries[0]["parameters"].get("sequence_capacity"))
        if calibration:
            cut.job["calibration"] = calibration
            cut = replace(cut, host_timing=True)
        return cut

    @classmethod
    def readback(cls, queries: list[JsonObject], worker: WorkerCapture) -> tuple[JsonObject, str, str]:
        facts, bounds = worker.read("facts"), worker.read("boundary")
        batch = worker.job["batch"]

        asset = BatchReadback.observed_asset(bounds)

        if batch["phase"] == "scheduler":
            if any(bounds["queues"] != BatchOperands.queue_input(query) for query in queries):
                raise EvidenceGap("unobserved_scheduler_input", observed=bounds["queues"])
        elif batch["phase"] not in {"admission", "selection"}:
            observed = BatchReadback.geometry(bounds["members"])
            for query in queries:
                expected = BatchReadback.geometry(BatchOperands.cut(query)[1])
                if observed != expected:
                    raise EvidenceGap("unobserved_batch_geometry", expected=expected, observed=observed)

        transitions = [query["context"] for query in queries if query["action"] == "batch_transform"]
        if transitions:
            observed = [scope["work"]["context"] for scope in facts["scopes"] if scope["role"] == "batch_transform"]
            if any(context not in observed for context in transitions):
                raise EvidenceGap("unobserved_batch_transition", observed=observed)

        return facts, bounds["phase"], asset

    def qualify(
        self, queries: list[JsonObject], recording: PublishedCapture, timeout: float | None = None,
    ) -> Qualification:
        worker = WorkerCapture(recording, WorkerDomain.rank(queries[0]["domain"]))
        facts, phase, asset = self.readback(queries, worker)
        model = self.compiler(timeout)
        products, answers = self.select(queries, worker, facts, phase, asset, model)
        if products:
            self.attach_support(products, answers, self.peer_products(queries, recording, worker.rank, model))

        if products and "calibration" in recording.inputs["job"]:
            support, rejected = self.calibration_products(recording, worker.rank, model)
            self.attach_support(products, answers, support)
            if rejected:
                for answer in answers:
                    if answer["status"] == "qualified":
                        answer["rejected_calibration"] = rejected

        return products, answers

    def peer_products(
        self, queries: list[JsonObject], recording: PublishedCapture, rank: int, model: ModelingProcess,
    ) -> dict[str, JsonObject]:
        products = {}
        origin = queries[0]["domain"]
        for worker in WorkerCapture.observed(recording):
            if worker.rank == rank:
                continue
            role = origin["worker_roles"][str(worker.rank)]
            domain = WorkerDomain.execution_domain(WorkerDomain.bind_worker(origin, role))
            requests = [query | {"domain": domain} for query in queries]

            # A companion contributes only a real observation of the same demand on its own worker.
            facts, phase, asset = self.readback(requests, worker)
            observed, _ = self.select(requests, worker, facts, phase, asset, model)
            for name, value in observed.items():
                products[f"{name.removesuffix('.json')}-rank-{worker.rank}.json"] = value

        return products

    @staticmethod
    def attach_support(
        products: dict[str, JsonObject], answers: list[JsonObject], support: dict[str, JsonObject],
    ) -> None:
        if support:
            products.update(support)
            for answer in answers:
                if answer["status"] == "qualified":
                    answer.setdefault("support", []).extend(sorted(support))

    def select(
        self, queries: list[JsonObject], worker: WorkerCapture, facts: JsonObject, phase: str, asset: str,
        modeling: ModelingProcess,
    ) -> Qualification:

        # Reuse production selection, including guards and ambiguity. Only a directly observed input can fill a gap.
        answers, catalog = [], None
        with TemporaryDirectory(dir=worker.recording.directory.parent) as scratch:
            root = Path(scratch)
            graph, library = root / "graph.json", root / "templates.json"
            if any(span["kind"] in {"device", "transfer"} for span in facts["spans"]):
                evidence, catalog = worker.catalog(modeling, root)
            else:
                modeling.run_model("project", graph, asset_path(worker.source, worker.manifest["facts"]))
            modeling.run_model("templates", library, graph)
            for i, query in enumerate(queries):
                demand, answer = root / "query.json", root / f"answer-{i}.json"
                write_json(demand, query)
                modeling.run_model("query-template", answer, library, demand)
                selection = read_json(answer)
                covered = selection["status"] == "covered" and "observation" in selection
                answers.append({"status": "qualified", "asset": asset} if covered
                               else {"status": "untriggered", "selection": selection})

        products, answers = LocalRule.asset(asset, facts, answers)
        if products and catalog is not None:
            self.attach_support(products, answers, CostSamples.device_support(evidence, catalog))

        return products, answers


class LocalSchedulerWork(LocalRule):
    compiler_gap = "missing_work_compiler"

    @staticmethod
    def session_key(query: JsonObject, deployment: JsonObject) -> tuple[JsonObject, JsonObject | None]:
        return query["domain"], query.get("invocation")

    @staticmethod
    def answers(
        queries: list[JsonObject], report: JsonObject, asset: str, model: ModelingProcess | None = None,
        directory: Path | None = None,
    ) -> Qualification:
        missing = MeasuredWork(report).uncovered(queries, model, directory)
        answers = [{"status": "untriggered", "detail": missing[i]} if i in missing
                   else {"status": "qualified", "asset": asset} for i in range(len(queries))]
        return LocalRule.asset(asset, report, answers)

    @staticmethod
    def native_invocation(query: JsonObject) -> bool:
        return "invocation" in query and LocalSchedulerBatch.supports(query["invocation"] | {"domain": query["domain"]})


class LocalDeviceWork(LocalSchedulerWork):
    name = "sglang.ascend.scheduler_device_service"

    def matches(self, query: JsonObject) -> bool:
        return query.get("work") in {"device", "transfer"} and self.native_invocation(query)

    def cut(
        self, queries: list[JsonObject], session: object, deployment: JsonObject,
        arguments: LocalAcquisitionOptions,
    ) -> LocalCut:
        return LocalSchedulerBatch.work_job(queries, deployment)

    def qualify(
        self, queries: list[JsonObject], recording: PublishedCapture, timeout: float | None = None,
    ) -> Qualification:
        worker, = WorkerCapture.observed(recording)
        report, _ = CostSamples.worker_services(worker, self.compiler(timeout), recording.directory.parent)
        return self.answers(queries, report, "samples/device.json")


class LocalPeerWork(LocalSchedulerWork):
    name = "sglang.ascend.peer_service"
    conditions = ("native_batch", "physical_peer_operands")

    def matches(self, query: JsonObject) -> bool:
        operand = query.get("features", {}).get("transport")
        return (query.get("work") == "collective" and operand and len(operand["members"]) > 1
                and self.native_invocation(query))

    @staticmethod
    def session_key(query: JsonObject, deployment: JsonObject) -> PeerSession:
        action, = LocalSchedulerBatch.invocations([query])
        domain, *batch = LocalSchedulerBatch.session_key(action, deployment)
        operand = {name: value for name, value in query["features"]["transport"].items() if name != "rank"}

        # The probe observes the whole participating group in the same native batch.
        return WorkerDomain.role_plan(domain), batch, operand

    def cut(
        self, queries: list[JsonObject], session: PeerSession, deployment: JsonObject,
        arguments: LocalAcquisitionOptions,
    ) -> LocalCut:
        cut = LocalSchedulerBatch.work_job(queries[:1], deployment)
        peers = session[2]["members"]
        if cut.job["single_device"]:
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
                assets, result = self.answers(list(group.values()), report, asset, model, directory)
                products.update(assets)
                answers.update(zip(group, result, strict=True))

        return products, [answers[index] for index in range(len(queries))]


class LocalHostWork(LocalSchedulerWork):
    name = "sglang.ascend.scheduler_host_service"

    priority = 10

    selected_catalog = None

    def matches(self, query: JsonObject) -> bool:
        return query.get("work") == "host" and WorkerDomain.native_domain(query["domain"])

    def sources(self, deployment: JsonObject, rank: int) -> Iterator[WorkerCapture]:
        for directory in self.arguments.structure_session:
            receipt = read_json(directory / "result.json")
            if (receipt.get("rule") not in {LocalSchedulerBatch.name, LocalWorkerBinding.name}
                    or receipt["status"] not in {"qualified", "incomplete"}):
                continue
            original = SessionCapture(directory, receipt)
            if original.inputs["deployment"] == deployment:
                yield from (worker for worker in WorkerCapture.observed(original) if worker.rank == rank)

    def cut(
        self, queries: list[JsonObject], session: object, deployment: JsonObject,
        arguments: LocalAcquisitionOptions,
    ) -> LocalCut:
        domain = queries[0]["domain"]
        requirements = CostRequirements()
        needed = {requirements.gap("query", q) for q in queries}
        image = DockerImage.id(arguments.source_image)
        model = self.compiler(arguments.preparation_seconds)

        workers = self.sources(deployment, WorkerDomain.rank(domain))
        try:
            planned = LocalSchedulerBatch.work_job(queries, deployment).job
        except EvidenceGap:
            pass
        else:

            # Try the same native invocation before projecting other cuts that may share the work identity.
            workers = sorted(workers, key=lambda worker: any(
                worker.job.get(key) != value for key, value in planned.items()
            ))

        for worker in workers:
            source = worker.recording
            job = source.inputs["job"]
            if (source.inputs["image"] != image
                    or WorkerDomain.execution_domain(worker.read("facts")["environment"]) != domain):
                continue

            _, catalog = worker.measure(model, arguments.output.parent)
            points = {point for _, point in requirements.observe_graph("source", catalog)}
            if needed <= points:
                self.selected_catalog = source.attempt_id, worker.rank, catalog
                return LocalCut(job, source.inputs["physical_devices"], source.inputs["framework_revision"],
                                job["model"]["path"], {"template_recording": source.attempt_id},
                                worker="--local-host", host_timing=True)

        raise EvidenceGap("missing_local_structure_source", rank=WorkerDomain.rank(domain))

    def qualify(
        self, queries: list[JsonObject], recording: PublishedCapture, timeout: float | None = None,
    ) -> Qualification:
        inputs = recording.inputs
        rank = WorkerDomain.rank(queries[0]["domain"])
        original = next((w for w in self.sources(inputs["deployment"], rank)
                         if w.recording.attempt_id == inputs["template_recording"]), None)

        if original is None:
            raise EvidenceGap("missing_local_structure_source", required_recording=inputs["template_recording"])
        timed = WorkerCapture(recording, rank)
        if self.selected_catalog and self.selected_catalog[:2] == (original.recording.attempt_id, rank):
            catalog = self.selected_catalog[2]
        else:
            _, catalog = original.measure(self.compiler(timeout), recording.directory.parent)

        report = HostCostSamples.local(original, timed, catalog)
        return self.answers(queries, report, "samples/host.json")


class PairedHostService(LocalSchedulerWork):
    name = "sglang.ascend.paired_scheduler_host_service"

    def matches(self, query: JsonObject) -> bool:
        return query.get("work") == "host" and WorkerDomain.native_domain(query["domain"])

    def cut(
        self, queries: list[JsonObject], session: object, deployment: JsonObject,
        arguments: LocalAcquisitionOptions,
    ) -> LocalCut:
        cut = LocalSchedulerBatch.work_job(queries, deployment)
        batch = cut.job["batch"]
        if "rank" in batch and not cut.job["single_device"]:
            batch["peer_ranks"] = sorted(map(int, queries[0]["domain"]["worker_roles"]))
        return replace(cut, worker="--local-host-pair", host_timing=True)

    def qualify(
        self, queries: list[JsonObject], recording: PublishedCapture, timeout: float | None = None,
    ) -> Qualification:
        domain = queries[0]["domain"]
        requested = WorkerDomain.rank(domain)
        peers = recording.inputs["job"]["batch"].get("peer_ranks", ())
        invocations = LocalSchedulerBatch.invocations(queries)
        model = self.compiler(timeout)
        support = {}

        for rank in (requested, *(peer for peer in peers if peer != requested)):
            role = domain["worker_roles"][str(rank)]
            placed = WorkerDomain.execution_domain(WorkerDomain.bind_worker(domain, role))
            calls = [invocation | {"domain": placed} for invocation in invocations]
            original, timed = (WorkerCapture(recording, rank, name) for name in ("structure", "timing"))
            facts, _, structure = LocalSchedulerBatch.readback(calls, original)
            evidence, catalog = original.measure(model, recording.directory.parent)

            # Each rank contributes its own paired timings even when its schedule is shared.
            report = HostCostSamples.local(original, timed, catalog)
            if rank != requested:
                support[f"samples/host-rank-{rank}.json"] = report
                continue

            products, answers = self.answers(queries, report, "samples/host.json")
            if not products:
                return products, answers
            support.update({structure: facts, **CostSamples.device_support(evidence, catalog)})

        LocalSchedulerBatch.attach_support(products, answers, support)
        return products, answers


rules = (LocalPrebuilt, LocalPrebuiltHost, PairedHostService, LocalWorkerBinding, LocalSchedulerBatch,
         LocalHostWork, LocalDeviceWork, LocalPeerWork)
