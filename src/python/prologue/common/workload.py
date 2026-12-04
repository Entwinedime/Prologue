"""Resolve request content, expert assignments and routing-dependent cache identities."""

from array import array
from collections import defaultdict, deque
from collections.abc import Iterator, Sequence
from itertools import pairwise
from typing import Any, NotRequired, TypeAlias, TypedDict, TypeGuard

Record: TypeAlias = dict[str, Any]
RouteSegment: TypeAlias = tuple[int, int, list[int]]


def is_integer(value: object) -> TypeGuard[int]:
    match value:
        case bool():
            return False
        case int():
            return True
        case _:
            return False


def is_nonnegative_int64(value: object) -> bool:
    return is_integer(value) and 0 <= value < 2**63


class Prefix(TypedDict):
    id: str
    tokens: int
    parent: NotRequired[str | None]


class ExpertLayer(TypedDict):
    layer: int
    top_k: int
    experts: int


class WorkloadContent:
    """Normalize the public workload once before request translation and simulation. Request identity survives
    preparation of the native token inputs.
    """

    def __init__(self, requests: Sequence[Record], prefixes: Sequence[Prefix] = ()) -> None:
        self.requests = {request["id"]: request for request in requests}
        self.prefixes: dict[str, Prefix] = {}
        branches: dict[str | None, list[tuple[bool, str]]] = defaultdict(list)
        for prefix in prefixes:
            identity = prefix["id"]
            if not isinstance(identity, str) or not identity or identity in self.prefixes:
                raise ValueError("prefix IDs must be nonempty strings and unique")
            if not is_integer(prefix["tokens"]) or prefix["tokens"] <= 0:
                raise ValueError("prefix tokens must be a positive integer")
            self.prefixes[identity] = prefix
            branches[prefix.get("parent")].append((False, identity))

        for identity, request in self.requests.items():
            branches[request.get("prefix_id")].append((True, identity))
        if missing := branches.keys() - self.prefixes.keys() - {None}:
            raise ValueError(f"unknown prefix IDs: {missing}")

        # Distinct token IDs are needed only where paths diverge.
        self.prefix_tokens: dict[str, int] = {}
        self.private_tokens: dict[str, int] = {}
        self.lengths: dict[str | None, int] = {None: 0}
        self.vocabulary = max(map(len, branches.values()), default=0)
        pending: deque[str | None] = deque([None])
        while pending:
            parent = pending.popleft()
            length = self.lengths[parent]
            for token, (request, identity) in enumerate(sorted(branches[parent])):
                if request:
                    if length > self.requests[identity]["prompt_tokens"]:
                        raise ValueError(f"shared prefix exceeds request prompt: {identity}")
                    self.private_tokens[identity] = token
                else:
                    self.prefix_tokens[identity] = token
                    self.lengths[identity] = length + self.prefixes[identity]["tokens"]
                    pending.append(identity)

        if len(self.lengths) != len(self.prefixes) + 1:
            raise ValueError("prefix parent relationships contain a cycle")

    def check_vocabulary(self, size: int) -> None:
        if self.vocabulary > size:
            raise ValueError(f"content needs {self.vocabulary} distinct sibling tokens, model vocabulary has {size}")

    def prompt_runs(self, identity: str) -> list[tuple[int, int]]:
        request = self.requests[identity]
        path = []
        parent = request.get("prefix_id")

        while parent is not None:
            prefix = self.prefixes[parent]
            path.append((self.prefix_tokens[parent], prefix["tokens"]))
            parent = prefix.get("parent")

        path.reverse()
        private = request["prompt_tokens"] - self.lengths[request.get("prefix_id")]
        if private:
            path.append((self.output_token(identity), private))

        return path

    def prompt(self, identity: str) -> list[int]:
        return [token for token, length in self.prompt_runs(identity) for _ in range(length)]

    def output_token(self, identity: str) -> int:
        # A private continuation also separates requests whose entire prompt is shared.
        return self.private_tokens[identity]


class ExpertRoutes:
    """Validate route coordinates against each native layer's declared expert geometry."""

    def __init__(
        self, source: Record, requests: Sequence[Record], layers: Sequence[ExpertLayer],
        model_layers: int, padding_limit: int,
    ) -> None:
        self.layers = {layer["layer"]: layer for layer in layers}
        self.model_layers = model_layers
        self.padding_limit = padding_limit
        tokens = {request["id"]: request["prompt_tokens"] + request["output_tokens"] - 1 for request in requests}
        segments = {name: {} for name in tokens}
        for assignment in source["assignments"]:
            name = assignment["request"]
            if name not in tokens:
                raise ValueError(f"EP route refers to an unknown request: {name}")

            self.insert(assignment, segments[name], tokens[name])

        for name, length in tokens.items():
            self.coverage(segments[name], length, name)
        self.assignments = segments

        padding = source.get("padding", [])
        for assignment in padding:
            self.interval(assignment["tokens"], (1 << 63) - 1, "padding tokens")
        segments = {}
        self.padding = max((assignment["tokens"][1] for assignment in padding), default=0)
        for assignment in padding:
            self.insert(assignment, segments, self.padding)

        # A shared route table may cover several TP layouts; unused positions do not create padded work.
        if self.padding:
            self.coverage(segments, self.padding, "padding")
        self.padding_routes = segments

    def insert(
        self, source: dict[str, Any], segments: dict[int, list[RouteSegment]], tokens: int
    ) -> None:
        layers = self.interval(source["layers"], self.model_layers, "layers")
        interval = self.interval(source["tokens"], tokens, "tokens")
        experts = source["experts"]
        if (
            not experts
            or any(not is_integer(expert) or expert < 0 for expert in experts)
            or len(set(experts)) != len(experts)
        ):
            raise ValueError("route experts must be distinct model expert IDs matching top-k")

        for layer, geometry in self.layers.items():
            if not layers[0] <= layer < layers[1]:
                continue
            if len(experts) != geometry["top_k"] or any(expert >= geometry["experts"] for expert in experts):
                raise ValueError(f"route experts do not match native layer {layer}")

            segments.setdefault(layer, []).append((*interval, experts))

    def coverage(self, segments: dict[int, list[RouteSegment]], tokens: int, context: str) -> None:
        # Each worker validates the actual expert layers it owns, including sparse model and PP layouts.
        for layer in self.layers:
            ranges = segments.get(layer, [])
            ranges.sort(key=lambda item: item[0])
            if (not ranges or ranges[0][0] != 0 or ranges[-1][1] != tokens
                    or any(a[1] != b[0] for a, b in pairwise(ranges))):
                raise ValueError(f"incomplete or overlapping routes for {context}, layer {layer}")

    def check_batch(self, members: Sequence[Record], padded_tokens: int) -> int:
        tokens = sum(member["new_tokens"] for member in members)
        if not tokens <= padded_tokens <= tokens + min(self.padding, self.padding_limit):
            raise ValueError("native token padding exceeds its TP alignment or supplied route coverage")
        return tokens

    def batch_segments(
        self, members: Sequence[Record], layer: int, padded_tokens: int,
    ) -> Iterator[tuple[int, list[int]]]:
        tokens = self.check_batch(members, padded_tokens)
        ranges = [
            (
                self.assignments[member["id"]][layer],
                member["context_tokens"],
                member["context_tokens"] + member["new_tokens"],
            )
            for member in members
        ]

        if padded_tokens > tokens:
            ranges.append((self.padding_routes[layer], 0, padded_tokens - tokens))
        for segments, begin, end in ranges:
            for first, last, experts in segments:
                count = max(0, min(end, last) - max(begin, first))
                if count:
                    yield count, experts

    def batch_rows(self, members: Sequence[Record], layer: int, padded_tokens: int) -> list[list[int]]:
        return [experts for count, experts in self.batch_segments(members, layer, padded_tokens)
                for _ in range(count)]

    @staticmethod
    def interval(source: list[int], limit: int, field: str) -> tuple[int, int]:
        if (
            len(source) != 2
            or any(not is_integer(value) for value in source)
            or not 0 <= source[0] < source[1] <= limit
        ):
            raise ValueError(f"route {field} needs an integer [begin, end) range within its logical bounds")
        return source[0], source[1]


class RoutedContent:
    def __init__(self, content: WorkloadContent, assignments: Sequence[Record], layers: set[int]) -> None:
        changes = {identity: defaultdict(dict, {0: {}}) for identity in content.requests}
        for assignment in assignments:
            begin, _ = assignment["tokens"]
            first, last = assignment["layers"]
            for layer in layers:
                if first <= layer < last:
                    changes[assignment["request"]][begin][layer] = tuple(assignment["experts"])

        signatures = {}
        self.segments = {}
        for identity in sorted(content.requests):
            request = content.requests[identity]
            length = request["prompt_tokens"] + request["output_tokens"] - 1
            events = changes[identity]
            events[length] = {}
            positions = sorted(events)
            active = {}
            segments = []

            for begin, end in pairwise(positions):
                active.update(events[begin])

                # Equal conditions have the same identity even when input intervals are split differently.
                signature = tuple(sorted(active.items()))
                symbol = signatures.setdefault(signature, len(signatures))
                segments.append((end, symbol * content.vocabulary))

            self.segments[identity] = segments

    def key(self, identity: str, tokens: Sequence[int]) -> array:
        segments = self.segments[identity]

        # Negative symbols separate conditional keys from ordinary native warmup tokens.
        # A radix path retains earlier differences, so later equal routes cannot rejoin it.
        result = array("q")
        begin = 0
        for end, offset in segments:
            result.extend(-offset - token - 1 for token in tokens[begin : min(end, len(tokens))])
            if end >= len(tokens):
                break

            begin = end

        return result
