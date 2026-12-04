"""Export CANN profiler traces and calibrated device service intervals."""

import json
import os
import shutil
import sys
from collections.abc import Collection, Iterable, Iterator
from contextlib import contextmanager
from decimal import Decimal
from pathlib import Path
from subprocess import run
from tempfile import TemporaryDirectory
from typing import Any

from prologue.common.io import read_json

from ..clock import AscendClock
from ..trace_store import DeviceTaskIntervals, read_ascend_clock


def load_profiler_config(profile: Path) -> Any:
    from torch_npu.profiler.analysis._profiler_config import ProfilerConfig

    # torch_npu caches ProfilerConfig as a process-wide Singleton with an _is_load guard;
    # multi-cut in-process exports must reset it so each profile reads its own clock offset.
    ProfilerConfig._instance.clear()
    config = ProfilerConfig()
    config.load_info(str(profile))
    return config


class AscendExport:
    @staticmethod
    def command(rank: int, output: str) -> list[str]:
        return [
            "/opt/prologue/export-profile.sh", "--input", "/source", "--rank", str(rank),
            "--output", output,
        ]

    @staticmethod
    def framework_rows(profile: Path, activities: Collection[str]) -> list[dict]:
        from torch_npu.profiler.analysis.prof_common_func._constant import Constant
        from torch_npu.profiler.analysis.prof_common_func._file_tag import FileTag
        from torch_npu.profiler.analysis.prof_common_func._trace_event_manager import TraceEventManager
        from torch_npu.profiler.analysis.prof_parse._fwk_file_parser import FwkFileParser

        if Constant.CPU_ACTIVITIES not in activities:
            return []

        # Framework operations have no CANN connection IDs. Only explicit sample cuts and queue marks are used.
        framework = FwkFileParser(str(profile))
        event = TraceEventManager.create_x_event
        rows = [event(op, "cpu_op") for op in framework.get_file_data_by_tag(FileTag.TORCH_OP)
                if op.name.startswith("prologue.sample/") or op.name in {"Notify_Record", "Notify_Wait"}]
        enqueues, dequeues = framework.get_task_queue_data()
        names = {mark.corr_id: mark.origin_name for mark in dequeues}
        rows.extend(event(mark, "dequeue") for mark in dequeues)
        for mark in enqueues:
            row = event(mark, "enqueue")
            if mark.corr_id in names:
                row["name"] += f"@{names[mark.corr_id]}"
            rows.append(row)
        return rows

    @classmethod
    def write_trace(cls, profile: Path, output: Path) -> None:
        from torch_npu.profiler.analysis.prof_parse._cann_file_parser import CANNDataEnum, CANNFileParser

        config = load_profiler_config(profile)
        rows = cls.framework_rows(profile, config.activities)

        # Keep the SDK arrays verbatim so readers can select evidence without a second JSON encode.
        files = CANNFileParser(str(profile)).get_file_list_by_type(CANNDataEnum.MSPROF_TIMELINE)
        with os.fdopen(os.open(output, os.O_WRONLY | os.O_CREAT | os.O_EXCL, 0o600), "wb") as stream:
            stream.write(b'{"prune":')
            stream.write(json.dumps(config.get_prune_config() or []).encode())
            stream.write(b',"framework":')
            stream.write(json.dumps(rows, separators=(",", ":"), allow_nan=False).encode())
            stream.write(b',"device":[')
            for index, path in enumerate(sorted(files)):
                if index:
                    stream.write(b",")
                with open(path, "rb") as source:
                    shutil.copyfileobj(source, stream, length=8 << 20)
            stream.write(b"]}\n")

    @classmethod
    def run(cls, source: Path, rank: int, output: Path) -> None:
        native = source / "native" / f"rank-{rank}"
        if native.is_dir():
            profile, = native.glob("*_ascend_pt")
            cls.export_profile(profile, output)
            return

        manifest = read_json(source / "capture.json")
        recording, = (
            instance["performance_profiles"][str(rank)]
            for instance in manifest["instances"] if str(rank) in instance.get("performance_profiles", {})
        )
        cls.performance(source / recording["profile"], source / recording["clocks"], output)

    @classmethod
    def performance(cls, profile: Path, clocks: Path, output: Path) -> None:
        from torch_npu.profiler.analysis.prof_parse._cann_file_parser import CANNDataEnum, CANNFileParser

        with cls.sdk_workspace(profile, output) as (working, collection):
            device, = collection.glob("device_*")
            calibration = read_ascend_clock(device, read_json(clocks)["device_clock"])
            times = DeviceTaskIntervals(output)
            files = CANNFileParser(str(working)).get_file_list_by_type(CANNDataEnum.MSPROF_TIMELINE)
            with TemporaryDirectory(dir=output) as directory:
                temporary = Path(directory) / "device-services.json"
                with temporary.open("w", encoding="utf-8") as stream:
                    stream.write('{"tasks":[')
                    separator = ""
                    rows = (
                        row for file in sorted(files) for row in json.loads(Path(file).read_bytes(), parse_float=str)
                    )
                    for interval in cls.device_services(rows, times, calibration):
                        stream.write(separator)
                        stream.write(json.dumps(interval, separators=(",", ":"), allow_nan=False))
                        separator = ","
                    stream.write("]}\n")
                os.link(temporary, output / temporary.name)

    @staticmethod
    def device_services(
        rows: Iterable[dict], times: DeviceTaskIntervals, calibration: AscendClock,
    ) -> Iterator[dict]:
        task_fields = {"Physic Stream Id", "Task Id", "Subtask Id", "Task Type"}
        collective_fields = {"alg_type", "data_type", "count", "connection_id"}

        for row in rows:
            if row.get("ph") != "X":
                continue
            args = row.get("args", {})
            if task_fields <= args.keys():
                lane = int(args["Physic Stream Id"])
                bounds = times.lookup(lane, int(args["Task Id"]), int(args["Subtask Id"]), Decimal(row["ts"]))
                interval = {"task_type": args["Task Type"], "stream": lane}
            elif collective_fields <= args.keys():
                start = Decimal(row["ts"]) * 1000
                finish = start + Decimal(row["dur"]) * 1000
                bounds = round(start), round(finish)
                interval = {
                    "task_type": "HCCL",
                    "collective": {key: args[key] for key in sorted(collective_fields)},
                }
            else:
                continue

            begin, end = calibration.interval(bounds)
            if calibration.begin_ns <= begin <= end <= calibration.end_ns:
                yield {**interval, "name": row["name"], "begin_raw_ns": begin,
                       "end_raw_ns": end, "duration_ns": end - begin}

    @classmethod
    def export_profile(cls, profile: Path, output: Path) -> None:
        with cls.sdk_workspace(profile, output) as (working, _):
            packet = working.parent / "trace.json"
            cls.write_trace(working, packet)
            os.link(packet, output / packet.name)

    @staticmethod
    @contextmanager
    def sdk_workspace(profile: Path, output: Path) -> Iterator[tuple[Path, Path]]:
        cann, = profile.glob("PROF_*")
        output.mkdir()

        with TemporaryDirectory(dir=output) as scratch:
            working = Path(scratch) / profile.name
            working.mkdir()
            collection = working / cann.name

            # SDK analysis writes alongside its inputs. Copy raw framework and CANN records into the export workspace.
            for metadata in profile.glob("profiler_*.json"):
                shutil.copyfile(metadata, working / metadata.name)
            if (profile / "FRAMEWORK").exists():
                shutil.copytree(profile / "FRAMEWORK", working / "FRAMEWORK")
            for directory in (cann / "host", *cann.glob("device_*")):
                shutil.copytree(directory, collection / directory.name)

            msprof = Path(shutil.which("msprof")).resolve()
            sdk = msprof.parents[1] / "profiler_tool/analysis/msprof/msprof.py"
            run([sys.executable, str(sdk), "export", "timeline", "--collection-dir", str(collection)], check=True)
            database, = collection.glob("msprof_*.db")
            DeviceTaskIntervals.export(database, output)
            yield working, collection
