"""Resolve and qualify local evidence without giving an acquisition rule ownership of its budget."""

import subprocess
from collections.abc import Callable, Iterable
from contextlib import AbstractContextManager, nullcontext
from dataclasses import dataclass, replace
from typing import Protocol

from prologue.common.io import content_id, read_json, write_json
from prologue.host.acquisition.capture import NativeAttempt
from prologue.host.acquisition.options import LocalAcquisitionOptions, QualificationOptions
from prologue.host.acquisition.recording import LocalSession, PublishedCapture
from prologue.host.performance.requirements import require_work_interval
from prologue.host.runtime.limits import AllowanceExhausted, OperationLimit
from prologue.host.runtime.workspace import claim_workspace, file_lock


class EvidenceGap(Exception):
    """A valid query that this method cannot prove. Invalid evidence is a separate error."""

    def __init__(self, status: str, **details: object) -> None:
        super().__init__(status)
        self.report = {"status": status, **details}


@dataclass(frozen=True, slots=True)
class AcquisitionContext:
    """Read-only inputs for constructing and independently qualifying a native recipe."""

    options: LocalAcquisitionOptions | QualificationOptions
    release_id: str | None = None


Processing = Callable[[], AbstractContextManager[float | None]]


class EvidenceRule(Protocol):
    """A recipe contributes a match, a compatible batch key, a native job, and its own evidence qualification."""

    name: str
    priority: int

    def matches(self, query: dict) -> bool: ...
    def session_key(self, query: dict, deployment: dict) -> object: ...
    def prepare(
        self, queries: list[dict], deployment: dict, arguments: LocalAcquisitionOptions, limit: OperationLimit
    ) -> NativeAttempt: ...
    def qualify(
        self, queries: list[dict], recording: PublishedCapture, timeout: float | None = None
    ) -> tuple[dict, list[dict]]: ...


def missing_root(query: dict) -> bool:
    cut = query.get("cut", {})
    return query.get("status") == "no_declared_candidates" or (
        query.get("status") == "unmatched_conditions" and cut.get("cause") == "guard" and cut["path"] == []
    )


class LocalAcquisition:
    """Try applicable methods in priority order and publish evidence from one qualifying recording."""

    def __init__(
        self,
        rules: Iterable[EvidenceRule],
        context: AcquisitionContext,
        placement_check: Callable[[dict, dict], None],
        template_resources: Callable[[dict], list[dict]],
    ) -> None:
        ordered = sorted(rules, key=lambda rule: (-rule.priority, rule.name))
        self.rules = {rule.name: rule for rule in ordered}
        self.context = context
        self.placement_check = placement_check
        self.template_resources = template_resources

    def matching(self, query: dict, deployment: dict) -> list[EvidenceRule]:
        if "work" in query:
            require_work_interval(query)
        self.placement_check(query, deployment)

        matches = [rule for rule in self.rules.values() if rule.matches(query)]
        if not matches:
            raise EvidenceGap("no_matching_rule", query=content_id(query))
        return matches

    def session_key(self, query: dict, deployment: dict) -> tuple[str, str]:
        rule = self.matching(query, deployment)[0]
        return rule.name, content_id(rule.session_key(query, deployment))

    def run(
        self,
        arguments: LocalAcquisitionOptions,
        queries: list[dict],
        deployment: dict,
        limit: OperationLimit | None = None,
        processing: Processing = nullcontext,
    ) -> dict:
        if not queries:
            raise ValueError("local acquisition needs at least one evidence query")
        if arguments.storage_bytes is not None and arguments.storage_bytes < 0:
            raise ValueError("storage allowance must be nonnegative")
        if (limit.storage_bytes if limit is not None else arguments.storage_bytes) == 0:
            return {"status": "allowance_exhausted", "detail": "acquisition storage allowance exhausted"}

        session = LocalSession(arguments.output.resolve())
        with file_lock(session.directory / ".lock"):
            return self.observe(arguments, queries, deployment, session, limit, processing)

    @staticmethod
    def recording(
        rule: EvidenceRule,
        queries: list[dict],
        keys: list[str],
        deployment: dict,
        arguments: LocalAcquisitionOptions,
        session: LocalSession,
        limit: OperationLimit,
        processing: Processing,
    ) -> PublishedCapture:
        """Charge prior candidates before preparing this attempt. A completed raw recording can be requalified
        after a process restart.
        """

        directory = arguments.output
        if not (directory / "result.json").is_file():
            used, cards = session.charges(excluding=directory)
            remaining_cards = arguments.card_budget_ns
            if remaining_cards is not None:
                remaining_cards = max(0, remaining_cards - cards)

            remaining = replace(
                arguments,
                attempt_limit=max(0, arguments.attempt_limit - used.attempts),
                card_budget_ns=remaining_cards,
                budget_seconds=max(0.0, arguments.budget_seconds - used.native_ns / 1e9),
            )
            with processing() as seconds:
                attempt = rule.prepare(queries, deployment, replace(remaining, preparation_seconds=seconds), limit)

            attempt.inputs.update(rule=rule.name, queries=keys)
            if remaining_cards is not None:
                attempt.limit_ns = remaining_cards // len(attempt.inputs["physical_devices"])
            attempt.run()

        return PublishedCapture(directory, conditions={"rule": rule.name, "queries": keys, "deployment": deployment})

    @staticmethod
    def products(
        rule: EvidenceRule, queries: list[dict], recording: PublishedCapture, timeout: float | None = None
    ) -> tuple[dict, list[dict]]:
        products, answers = rule.qualify(queries, recording, timeout)
        sources = [recording.inputs["template_recording"]] if "template_recording" in recording.inputs else []
        for product in products.values():
            product.update(acquisition_rule=rule.name, native_recordings=[*sources, recording.attempt_id])
        return products, answers

    def candidates(self, queries: list[dict], deployment: dict) -> list[EvidenceRule]:
        choices = [self.matching(query, deployment) for query in queries]
        preferred = {group[0].name for group in choices}
        if len(preferred) != 1:
            raise EvidenceGap("different_sessions_required", rules=sorted(preferred))

        common = set.intersection(*({choice.name for choice in group} for group in choices))
        return [rule for rule in self.rules.values() if rule.name in common]

    def attempt(
        self,
        rule: EvidenceRule,
        queries: list[dict],
        keys: list[str],
        deployment: dict,
        options: LocalAcquisitionOptions,
        session: LocalSession,
        limit: OperationLimit,
        processing: Processing,
    ) -> dict:
        limit.check()
        try:
            recording = self.recording(rule, queries, keys, deployment, options, session, limit, processing)
        except (subprocess.CalledProcessError, subprocess.TimeoutExpired) as error:
            attempts = NativeAttempt.attempts(options.output)
            if not attempts or attempts[-1]["status"] != "failed":
                raise

            detail = (
                "native attempt exceeded its deadline"
                if isinstance(error, subprocess.TimeoutExpired)
                else f"native process exited with {error.returncode}"
            )

            return {"status": "native_failed", "detail": detail, "attempt": attempts[-1]["number"]}

        receipt = {}
        with processing() as seconds:
            products, answers = self.products(rule, queries, recording, seconds)
            for name, product in products.items():
                write_json(session.directory / name, product)

        status = "untriggered"
        if products:
            status = "qualified" if all(answer["status"] == "qualified" for answer in answers) else "incomplete"
        receipt.update(
            status=status,
            answers=answers,
            native_recording=recording.attempt_id,
            image=recording.inputs["image"],
            physical_devices=recording.inputs["physical_devices"],
            assets=list(products),
        )
        limit.check()

        return receipt

    def collect(
        self,
        queries: list[dict],
        keys: list[str],
        deployment: dict,
        arguments: LocalAcquisitionOptions,
        session: LocalSession,
        limit: OperationLimit,
        processing: Processing,
    ) -> dict:
        misses = []
        try:
            for index, rule in enumerate(self.candidates(queries, deployment)):
                native = session.native(rule.name, primary=index == 0)
                options = replace(arguments, output=native)
                try:
                    receipt = self.attempt(rule, queries, keys, deployment, options, session, limit, processing)
                except EvidenceGap as gap:
                    misses.append({"rule": rule.name, "priority": rule.priority, **gap.report})
                    continue

                receipt["rule"] = rule.name
                if index:
                    receipt["recording"] = str(native.relative_to(session.directory))
                break
            else:
                # Preserve the highest-priority method's explanation when none could reach the requested cut.
                receipt = dict(misses[0])
        except EvidenceGap as gap:
            receipt = gap.report
        except AllowanceExhausted as error:
            receipt = {"status": "allowance_exhausted", "detail": str(error)}

        if misses:
            receipt["fallback"] = misses
        return receipt

    def observe(
        self,
        arguments: LocalAcquisitionOptions,
        queries: list[dict],
        deployment: dict,
        session: LocalSession,
        limit: OperationLimit | None,
        processing: Processing,
    ) -> dict:
        keys = [content_id(query) for query in queries]
        request = {"queries": keys, "deployment": deployment, "source_image": arguments.source_image}
        if self.context.release_id is not None:
            request["release"] = self.context.release_id

        root = session.directory
        claim_workspace(root, "request.json", request)
        result = root / "result.json"
        if result.exists():
            receipt = read_json(result)
            if receipt["status"] not in {"allowance_exhausted", "native_failed", "untriggered"}:
                return receipt

        limit = limit if limit is not None else OperationLimit(root, arguments.storage_bytes)
        receipt = self.collect(queries, keys, deployment, arguments, session, limit, processing)
        usage, card_ns = session.charges()
        retained = limit.sample()
        peak = limit.sampled_peak_bytes

        for path in session.executions():
            execution = read_json(path)
            if not execution["attempts"]:
                continue

            receipt.setdefault("physical_devices", execution["inputs"]["physical_devices"])

            # A recovered attempt can lack the storage measurement made by a live supervisor.
            peaks = [attempt.get("sampled_collection_peak_bytes") for attempt in execution["attempts"]]
            peak = None if peak is None or None in peaks else max(peak, *peaks)

        receipt.update(
            queries=keys,
            native_attempts=usage.attempts,
            native_charged_ns=usage.native_ns,
            card_ns=card_ns,
            storage={"retained_bytes_before_receipt": retained, "sampled_peak_bytes": peak},
        )
        write_json(result, receipt, indent=2)
        return receipt
