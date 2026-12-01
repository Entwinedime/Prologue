"""Export native profiler records and measure individual copy operations."""

import json
import os
import shutil
import sys
from collections import defaultdict
from pathlib import Path
from subprocess import CalledProcessError, Popen
from tempfile import TemporaryDirectory
from threading import get_native_id
from time import CLOCK_MONOTONIC_RAW, clock_gettime_ns

from prologue.common.io import decode_json, write_json
from prologue.integrations.platforms.ascend.analysis.trace import SynchronousCopy
from prologue.integrations.platforms.ascend.trace_store import DeviceTaskIntervals


class AscendExport:
    @staticmethod
    def command(rank: int, output: str) -> list[str]:
        return [
            "/opt/prologue/export-profile.sh", "--input", "/source", "--rank", str(rank),
            "--output", output,
        ]

    @staticmethod
    def framework_rows(profile, activities):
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
    def write_trace(cls, profile, timeline, output):
        from torch_npu.profiler.analysis._profiler_config import ProfilerConfig
        from torch_npu.profiler.analysis.prof_parse._cann_file_parser import CANNDataEnum, CANNFileParser

        config = ProfilerConfig()
        config.load_info(str(profile))
        rows = cls.framework_rows(profile, config.activities)
        if code := timeline.wait():
            raise CalledProcessError(code, timeline.args)

        # Keep the SDK arrays verbatim so readers can select evidence without a second JSON encode.
        files = CANNFileParser(str(profile)).get_file_list_by_type(CANNDataEnum.MSPROF_TIMELINE)
        with os.fdopen(os.open(output, os.O_WRONLY | os.O_CREAT | os.O_EXCL, 0o600), "wb") as stream:
            stream.write(b'{"prune":')
            stream.write(json.dumps(config.get_prune_config() or []).encode())
            stream.write(b',"framework":')
            stream.write(json.dumps(rows, separators=(",", ":"), allow_nan=False).encode())
            stream.write(b',"device":[')
            for index, path in enumerate(files):
                if index:
                    stream.write(b",")
                with open(path, "rb") as source:
                    shutil.copyfileobj(source, stream, length=8 << 20)
            stream.write(b"]}\n")

    @classmethod
    def run(cls, source: Path, rank: int, output: Path) -> None:
        profile, = (source / "native" / f"rank-{rank}").glob("*_ascend_pt")
        cann, = profile.glob("PROF_*")
        output.mkdir()

        with TemporaryDirectory(dir=output) as scratch:
            working = Path(scratch) / profile.name
            working.mkdir()
            collection = working / cann.name

            # SDK analysis writes alongside its inputs; copy raw framework/CANN records, not prior exports.
            for metadata in profile.glob("profiler_*.json"):
                shutil.copyfile(metadata, working / metadata.name)
            shutil.copytree(profile / "FRAMEWORK", working / "FRAMEWORK")
            for directory in (cann / "host", *cann.glob("device_*")):
                shutil.copytree(directory, collection / directory.name)

            # The SDK builds the integer TASK database during timeline export.
            msprof = Path(shutil.which("msprof")).resolve()
            sdk = msprof.parents[1] / "profiler_tool/analysis/msprof/msprof.py"
            timeline = [sys.executable, str(sdk), "export", "timeline", "--collection-dir", str(collection)]
            packet = working.parent / "trace.json"
            with Popen(timeline) as trace:
                try:
                    cls.write_trace(working, trace, packet)
                finally:
                    if trace.poll() is None:
                        trace.kill()

            database, = collection.glob("msprof_*.db")
            DeviceTaskIntervals.export(database, output)
            os.link(packet, output / packet.name)


class TensorCopySamples:
    directions = {"torch.Tensor.tolist": "device_to_host", "torch.Tensor.cpu": "device_to_host",
                  "torch.Tensor.to": "host_to_device"}
    implementation = "aclrtMemcpy"

    @classmethod
    def service(cls, caller):
        return {"operation": "local_copy", "caller": caller, "implementation": cls.implementation,
                "direction": cls.directions[caller], "resource": ["thread", "control"]}

    @staticmethod
    def now():
        return clock_gettime_ns(CLOCK_MONOTONIC_RAW)

    def prepare_operands(self, torch, requests):
        # All operands are contiguous views of a preallocated buffer. Allocation and first use precede timing.
        operands = []
        for operand in requests:
            caller = operand["caller"]
            direction = self.directions[caller]
            copy = getattr(torch.Tensor, caller.rsplit(".", 1)[1])
            name, width = operand["dtype"], operand["element_bytes"]
            sizes = [point["bytes"] for point in operand["points"]]

            if width <= 0 or not sizes or any(type(size) is not int or size <= 0 or size % width for size in sizes):
                raise ValueError("copy sizes must be positive whole numbers of tensor elements")
            dtype = getattr(torch, name.removeprefix("torch."))
            upload = direction == "host_to_device"
            buffer = torch.ones(max(sizes) // width, dtype=dtype, device="cpu" if upload else "npu")
            buffer[1::2] = 0

            if buffer.element_size() != width or str(buffer.dtype) != name:
                raise ValueError("isolated operand differs from its observed dtype or element width")
            for size in sizes:
                row = {"caller": caller, "dtype": name, "bytes": size, "observations_ns": [], "plain_call_ns": [],
                       "timed_call_ns": [], "unmatched_calls": 0}
                tensor = buffer[:size // width]
                args = (tensor, "npu") if upload else (tensor,)
                operands.append((copy, args, row))

        return operands

    def qualify_observations(self, torch, path, windows, readbacks):
        # Read the actual destination after timing stops, including the return value of Tensor.tolist.
        for row, source, result in readbacks:
            if isinstance(result, torch.Tensor):
                destination = "npu" if source.device.type == "cpu" else "cpu"
                row["verified_operand"] = (result.device.type == destination and result.dtype == source.dtype
                                           and torch.equal(result.cpu(), source.cpu()))
            else:
                row["verified_operand"] = row["caller"] == "torch.Tensor.tolist" and result == source.tolist()

        transfers = defaultdict(list)
        with path.open() as stream:
            for line in stream:
                record = decode_json(line)
                if (record["api"] == self.implementation and record["result"] == 0
                        and record["thread"] == get_native_id()):
                    transfers[record["source"], record["bytes"]].append(record)

        for row, address, begin, end in windows:
            matches = [call for call in transfers[address, row["bytes"]]
                       if begin <= call["begin_raw_ns"] <= call["end_raw_ns"] <= end
                       and SynchronousCopy.matches(call, address, row["bytes"], self.directions[row["caller"]])]

            if len(matches) == 1:
                row["observations_ns"].append(matches[0]["end_raw_ns"] - matches[0]["begin_raw_ns"])
            else:
                row["unmatched_calls"] += 1


    def sample(self, job, directory, revision):
        import torch

        from prologue.integrations.platforms.ascend.runtime.profiling import AscendMarkers, AscendRuntimeTiming

        directory.mkdir(parents=True)
        start = self.now()
        actual = AscendMarkers.environment()
        if torch.npu.device_count() != 1 or any(actual[key] != value for key, value in job["runtime"].items()):
            raise ValueError("isolated copy requires the recorded runtime and exactly one visible NPU")

        operands = self.prepare_operands(torch, job["operands"])

        AscendMarkers.synchronize()
        prepared = self.now()
        for copy, args, _ in operands:
            copy(*args)

        AscendMarkers.synchronize()
        warmed = self.now()

        windows = []
        readbacks = []
        path = directory / "runtime-timing.jsonl"
        timing = AscendRuntimeTiming()

        for enabled in (False, True):
            if enabled:
                timing.start()
            try:
                for repeat in range(7):
                    for copy, args, row in operands:
                        begin = self.now()
                        result = copy(*args)
                        end = self.now()
                        row["timed_call_ns" if enabled else "plain_call_ns"].append(end - begin)

                        if enabled:
                            windows.append((row, format(args[0].data_ptr(), "x"), begin, end))
                            if repeat == 6:
                                readbacks.append((row, args[0], result))

                        del result
            finally:
                if enabled:
                    timing.finish(path, os.devnull)

        observed = self.now()

        self.qualify_observations(torch, path, windows, readbacks)

        rows = [row for _, _, row in operands]
        write_json(directory / "services.json", rows, replace=False)
        write_json(directory / "capture.json", {
            "framework_revision": revision, "runtime": actual,
            "services": {row["caller"]: self.service(row["caller"]) for row in rows},
            "completion": "successful_synchronous_acl_return", "engine_starts": 0, "model_runner_starts": 0,
            "preparation_ns": prepared - start, "warmup_ns": warmed - prepared, "observation_ns": observed - warmed,
            "readback_ns": self.now() - observed,
            "measurements": "services.json",
        }, replace=False)
