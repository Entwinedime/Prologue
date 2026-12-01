"""Identify normalized work and associate measured services with its intervals."""

from dataclasses import dataclass
from itertools import groupby

from prologue.common.io import canonical_utf8, read_json


def cost_identity(value):
    return canonical_utf8(value).decode("utf-8")


def cost_features(axes, *, phase="", transport=None):
    result = {"phase": phase, "axes": axes}
    if transport is not None:
        result["transport"] = transport
    return result


@dataclass(frozen=True, slots=True)
class RendezvousService:
    lower_ns: int
    upper_ns: int

    @classmethod
    def after_peers(cls, spans):

        # Starting at the last ready endpoint gives the shortest of the measured finish-minus-ready spans.
        lower = min(first for first, _ in spans)
        upper = min(last for _, last in spans)
        if lower > 0 or lower == upper == 0:
            return cls(lower, upper)
        return None

    @property
    def duration_ns(self):
        return (self.lower_ns + self.upper_ns) // 2


def whole_span_ranges(ranges, count):
    """Validate and return one measured interval per distinct whole native span."""
    spans, intervals = set(), []
    for span, group in groupby(ranges, key=lambda row: row["span"]):
        pieces = list(group)
        begin, end = pieces[0]["begin"], pieces[-1]["end"]
        same_bounds = all((piece.get("span_begin"), piece.get("span_end")) == (begin, end)
                          and piece["begin"] < piece["end"] for piece in pieces)
        contiguous = all(left["end"] == right["begin"] for left, right in zip(pieces, pieces[1:], strict=False))
        if span in spans or not same_bounds or not contiguous or (intervals and intervals[-1][1] != begin):
            raise ValueError("repeated work requires distinct contiguous whole native spans")
        spans.add(span)
        intervals.append((begin, end))
    if len(intervals) != count:
        raise ValueError("repeated work has incomplete native measurements")
    return intervals


class WorkCatalog:
    def __init__(self, graph_path, identities_path):
        self.graph = read_json(graph_path)
        identities = read_json(identities_path)
        self.domain, self.definitions = identities["domain"], identities["definitions"]
        self.features = identities["features"]
        evidence = self.graph["evidence"]
        self.window = evidence["window_ns"]
        self.events = {point["event_id"]: point for point in evidence["events"]}
        self.work_proofs = {proof["work_id"]: proof for proof in evidence["work"]}

        if self.window != identities["window_ns"]:
            raise ValueError("work identities and coarse graph come from different native observations")
        self.positions = {
            (start, finish): (definition, interval, point)
            for start, finish, definition, interval, point in identities["intervals"]
        }
        expected = {(piece["start"], piece["finish"]) for piece in self.graph["work"]}

        if (len(expected) != len(self.graph["work"]) or expected != self.positions.keys()
                or len(self.positions) != len(identities["intervals"])):
            raise ValueError("work identities must cover each coarse graph interval once")

    def __iter__(self):
        for piece in self.graph["work"]:
            definition, interval, point = self.positions[piece["start"], piece["finish"]]
            declared = self.definitions[definition]["work"][interval]
            if (declared["kind"] != piece["kind"]
                    or declared.get("repeat_count", 1) != piece.get("repeat_count", 1)):
                raise ValueError("normalized work identity changes the measured primitive or its repeat count")
            yield piece, definition, interval, self.features[point]


    def service_ranges(self, work):
        """Read independently measurable primitive intervals for a projected work item."""
        count = work.get("repeat_count", 1)
        if type(count) is not int or count < 1:
            raise ValueError("work repeat count must be a positive int64")
        if count == 1:
            yield tuple(self.events[work[side]]["order"] for side in ("start", "finish"))
            return
        proof = self.work_proofs[work["id"]]
        if proof["work_id"] != work["id"] or proof["repeat_count"] != count:
            raise ValueError("repeated work has incomplete native measurements")
        yield from whole_span_ranges(proof["ranges"], count)


class ServiceSamples:
    def __init__(self, domain, definitions=()):
        self.domain = domain
        self.definitions = list(definitions)
        self.rows = {}
        self.external = {}

    def add(self, definition, interval, features, duration_ns, copy=None, collective=None, *, direct_native_call=False):
        key = definition, interval, cost_identity([features, copy, collective]), direct_native_call
        row = self.rows.setdefault(key, {
            "definition": definition, "interval": interval, "features": features, "observations_ns": [],
        })

        if direct_native_call:
            row["direct_native_call"] = True
        if copy is not None:
            row["copy"] = {"bytes": copy[0], "direction": copy[1]}
        if collective is not None:
            payload = row.setdefault("collective", {"dtype": collective[0], "algorithm": collective[1],
                                                      "elements": collective[2], "max_clock_radius_ns": 0})
            radius = duration_ns.upper_ns - duration_ns.duration_ns
            payload["max_clock_radius_ns"] = max(payload["max_clock_radius_ns"], radius)
            duration_ns = duration_ns.duration_ns

        row["observations_ns"].append(duration_ns)

    def add_external(self, identity, kind, features, duration_ns, *, collective=None):
        key = cost_identity(identity)
        if key not in self.external:
            self.external[key] = len(self.definitions)
            self.definitions.append({"external": identity, "work": [{"kind": kind}]})
        self.add(self.external[key], 0, features, duration_ns, collective=collective)

    @staticmethod
    def state_transfer(definition, interval):
        work = definition["work"][interval]
        if work["kind"] != "transfer" or "resource" not in work:
            return False
        resource = definition["resources"][work["resource"]]
        if resource["kind"] != "service":
            return False

        # The service owns both state accesses on the same measured interval.
        return {row["access"] for row in definition["kv_accesses"] + definition["slot_accesses"]
                if (row["start"], row["finish"]) == (work["start"], work["finish"])} == {"read", "write"}

    def document(self, unmeasured):
        return {
            "domain": self.domain, "definitions": self.definitions,
            "samples": list(self.rows.values()), "unmeasured": dict(unmeasured),
        }
