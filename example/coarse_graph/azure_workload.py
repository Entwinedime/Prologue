"""Convert consecutive rows of the Azure 2024 inference trace to a Prologue workload."""

import argparse
import csv
import json
import re
from datetime import datetime, timedelta
from itertools import islice
from pathlib import Path
from typing import TypedDict


class Workload(TypedDict):
    id: str
    prefixes: list[dict[str, int | str | None]]
    requests: list[dict[str, int | str]]


def trace_time(value: str) -> tuple[datetime, int]:
    seconds, dot, tail = value.partition(".")
    if not dot:
        return datetime.fromisoformat(seconds), 0
    fraction = re.match(r"[0-9]{1,9}(?![0-9])", tail)
    if fraction is None:
        raise ValueError("trace timestamp requires one to nine fractional digits")
    return datetime.fromisoformat(seconds + tail[fraction.end():]), int(fraction[0].ljust(9, "0"))


def convert(path: Path, first_row: int, count: int) -> Workload:
    requests: list[dict[str, int | str]] = []
    origin = None
    previous_ns = 0
    with path.open(encoding="utf-8", newline="") as stream:
        rows = csv.DictReader(stream)
        if rows.fieldnames != ["TIMESTAMP", "ContextTokens", "GeneratedTokens"]:
            raise ValueError("expected the Azure 2024 inference trace columns")

        for index, row in enumerate(islice(rows, first_row - 1, first_row - 1 + count), first_row):
            arrival, fraction = trace_time(row["TIMESTAMP"])
            origin = origin or (arrival, fraction)
            start, start_fraction = origin
            elapsed = ((arrival - start) // timedelta(microseconds=1)) * 1000 + fraction - start_fraction
            prompt, output = int(row["ContextTokens"]), int(row["GeneratedTokens"])
            if elapsed < previous_ns or min(prompt, output) <= 0:
                raise ValueError(f"Azure row {index} requires ordered timestamps and positive token counts")
            requests.append({"id": f"azure-{index}", "arrival_ns": elapsed,
                             "prompt_tokens": prompt, "output_tokens": output})
            previous_ns = elapsed

    if len(requests) != count:
        raise ValueError(f"the trace has fewer than {count} rows starting at {first_row}")
    return {"id": f"azure-{first_row}-{count}", "prefixes": [], "requests": requests}


def main() -> None:
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("trace", type=Path)
    parser.add_argument("output", type=Path)
    parser.add_argument("--first-row", type=int, required=True)
    parser.add_argument("--requests", type=int, required=True)
    args = parser.parse_args()
    if min(args.first_row, args.requests) <= 0:
        parser.error("the first data row and request count must be positive")

    workload = convert(args.trace, args.first_row, args.requests)
    args.output.parent.mkdir(parents=True, exist_ok=True)
    with args.output.open("x", encoding="utf-8") as stream:
        json.dump(workload, stream)
        stream.write("\n")


if __name__ == "__main__":
    main()
