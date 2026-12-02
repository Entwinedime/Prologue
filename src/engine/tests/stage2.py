"""Deterministic CPU checks for the Stage 2 contract and clean-room libraries."""

import importlib.util
import io
import operator
import os
import random
import subprocess
import sys
from array import array
from base64 import urlsafe_b64encode
from collections import Counter
from concurrent.futures import Future, ThreadPoolExecutor
from contextlib import contextmanager, nullcontext, redirect_stdout
from copy import deepcopy
from dataclasses import dataclass
from hashlib import sha256
from itertools import accumulate, pairwise
from pathlib import Path
from shutil import copyfile
from tempfile import TemporaryDirectory
from types import MappingProxyType, ModuleType, SimpleNamespace
from unittest.mock import patch

from prologue.common import io as publication_io
from prologue.common.diagnostic import ContractError, ErrorCode
from prologue.common.io import DigestDomain, content_id, decode_json, encode_json, read_json
from prologue.common.schema import JsonValue, NonNegInt, OpaqueJson, parse_as, to_wire
from prologue.common.sglang_contract import parse_contract, sglang_contract
from prologue.host.acquisition.rules import missing_root
from prologue.host.libraries.increment import LocalLibraryIncrement, _EvidenceContribution
from prologue.host.libraries.release import LibraryRelease, TemplateCatalog, template_projection
from prologue.host.libraries.store import LibraryStore
from prologue.host.libraries.templates import TemplatePublication
from prologue.host.performance.requirements import CostRequirements
from prologue.host.runtime.native import NativeEngineRunner
from prologue.integrations.frameworks.sglang.shared.resources import SourceLayout
from stage_fixtures import broker, fixture_timeout, rank_program, resident, simulate_input, simulate_resident
from stage_fixtures import observation as fixture_observation

ROOT = Path(__file__).resolve().parents[3]


def write_json(path, value):
    path.parent.mkdir(parents=True, exist_ok=True)
    path.write_text(encode_json(value) + "\n", encoding="utf-8")


class FixtureCommands(NativeEngineRunner):
    def run_model(self, operation, output, *inputs, options=()):
        argv = [self.binary, operation, *inputs, output, *options]
        result = subprocess.run(argv, stdout=subprocess.PIPE, close_fds=False, timeout=4, check=False)
        result.check_returncode()


def rejected(function, *args, **kwargs):
    try:
        function(*args, **kwargs)
    except (ContractError, ValueError):
        return
    raise AssertionError("invalid input was accepted")


class StopLoop(Exception):
    pass


class Batches:
    regular = SimpleNamespace(is_empty=lambda: False, forward_mode=SimpleNamespace(is_prebuilt=lambda: False), reqs=[])
    sync = SimpleNamespace(is_empty=lambda: True, forward_mode=SimpleNamespace(is_prebuilt=lambda: False), reqs=[])


class SlotObserver:
    def __init__(self, batches):
        self.batches = batches
        self.began, self.selected, self.ended = [], [], []

    def slot_begin(self, row):
        self.began.append((row.round, row.slot))
        assert row.has_batch is None and row.is_empty_sync is None

    def slot_selected(self, row):
        self.selected.append((row.round, row.slot, row.has_batch, row.is_empty_sync))

    def slot_end(self, row):
        self.ended.append((row.round, row.slot, row.retired_slot))
        if len(self.ended) == len(self.batches):
            raise StopLoop


def scheduler_fixture(mixin, depth, batches):
    def noop(*args, **kwargs):
        return None

    def consensus(*args):
        return None, None

    class Scheduler(mixin):
        ps = SimpleNamespace(pp_size=2)
        server_args = SimpleNamespace(pp_async_batch_depth=depth, disaggregation_decode_enable_offload_kvcache=False)
        pp_group = SimpleNamespace(is_last_rank=True)
        waiting_queue = []
        disagg_prefill_inflight_queue = []
        disagg_decode_prealloc_queue = SimpleNamespace(queue=[])
        disagg_decode_transfer_queue = SimpleNamespace(queue=[])
        dp_attn_adapter = SimpleNamespace(maybe_prepare_mlp_sync_batch=lambda batch: batch)
        process_prefill_chunk = process_input_requests = on_idle = noop
        _pp_commit_comm_work = _pp_recv_proxy_tensors = _pp_pd_get_bootstrapped_ids = noop
        _pp_pd_get_prefill_transferred_ids = _pp_pd_get_retract_ids = _pp_pd_get_prealloc_ids = noop
        _pp_pd_get_decode_transferred_ids = _pp_process_batch_result = noop
        _pp_pd_send_consensus_bootstrapped_ids = _pp_pd_send_consensus_release_ids = consensus

        def _pp_commit_send_output_work_and_preprocess_output_tensors(self, *args):
            return None, None, SimpleNamespace(synchronize=noop)

        def init_pp_loop_state(self):
            self.pp_loop_size = self.ps.pp_size + self.server_args.pp_async_batch_depth
            self.mbs = [None] * self.pp_loop_size
            self.running_mbs = [SimpleNamespace() for _ in self.mbs]
            self.last_mbs = self.mbs.copy()
            self.send_req_work = self.send_proxy_work = self.mb_metadata = self.last_rank_comm_queue = None
            self.cursor = 0
            self.receiver_slots = []
            self.launches = []
            self.request_receiver = SimpleNamespace(recv_requests=self.receive)
            self.forward_stream_ctx = nullcontext()
            self.forward_stream = SimpleNamespace(wait_stream=noop)
            self.schedule_stream = None
            self.mb_metadata = [None] * self.pp_loop_size
            self.last_rank_comm_queue = []
            self.device_module = SimpleNamespace(Event=lambda: SimpleNamespace(record=noop), current_stream=noop)

        def run_batch(self, batch, _):
            self.launches.append((callbacks.current_slot(self).slot, batch))
            return SimpleNamespace(can_run_cuda_graph=False)

        _pp_prepare_tensor_dict = noop

        def receive(self):
            slot = callbacks.current_slot(self)
            assert slot.has_batch is None
            self.receiver_slots.append((slot.round, slot.slot))
            return []

        def get_next_batch_to_run(self):
            batch = batches[self.cursor]
            self.cursor += 1
            return batch

        get_new_batch_prefill = get_next_disagg_decode_batch_to_run = get_next_batch_to_run

        def _pp_launch_batch(self, mb_id, *args):
            # The original function must reject before touching any device objects.
            rejected(super()._pp_launch_batch, (mb_id + 1) % self.pp_loop_size, *args)
            return super()._pp_launch_batch(mb_id, *args)

    return Scheduler()


def load_native(path, configure=lambda module: None):
    modules = {}

    def module(name):
        if name not in modules:
            modules[name] = ModuleType(name)
            if "." in name:
                owner, entry = name.rsplit(".", 1)
                setattr(module(owner), entry, modules[name])
        return modules[name]

    # Stub the imports used to define the class. The three methods themselves come from the patched file.
    from ast import Import, ImportFrom, parse

    for row in parse(path.read_text()).body:
        if isinstance(row, Import):
            for alias in row.names:
                if alias.name.split(".")[0] in {"torch", "numpy", "tqdm"}:
                    module(alias.name)
        if isinstance(row, ImportFrom) and row.module.startswith(("sglang.", "tqdm")):
            owner = module(row.module)
            for alias in row.names:
                setattr(owner, alias.name, object())
    module("sglang.srt.utils").DynamicGradMode = lambda: lambda function: function
    module("torch").profiler = SimpleNamespace(record_function=lambda name: nullcontext())
    configure(module)
    spec = importlib.util.spec_from_file_location("stage2_native_" + path.stem, path)
    native_module = importlib.util.module_from_spec(spec)
    with patch.dict(sys.modules, modules | {spec.name: native_module}):
        spec.loader.exec_module(native_module)
    return native_module


class Vector:
    def __init__(self, values):
        self.values = list(values)

    def __len__(self):
        return len(self.values)

    @property
    def shape(self):
        return (len(self),)

    def __getitem__(self, key):
        value = self.values[key]
        return Vector(value) if isinstance(key, slice) else value

    def __setitem__(self, key, value):
        self.values[key] = value.values if isinstance(value, Vector) else value

    def arithmetic(self, other, combine):
        if isinstance(other, Vector):
            return Vector(combine(a, b) for a, b in zip(self.values, other.values, strict=True))
        return Vector(combine(a, other) for a in self.values)

    def __add__(self, other):
        return self.arithmetic(other, operator.add)

    __radd__ = __add__

    def __sub__(self, other):
        return self.arithmetic(other, operator.sub)

    def __mul__(self, other):
        return self.arithmetic(other, operator.mul)

    def __floordiv__(self, other):
        return self.arithmetic(other, operator.floordiv)

    def view(self, *shape):
        if shape == (-1, 1):
            return Column(self.values)
        return self

    def to(self, *args, **kwargs):
        return self

    def int(self):
        return self


class Column:
    def __init__(self, values):
        self.values = values

    def __add__(self, row):
        return Vector(base + offset for base in self.values for offset in row.values)


class AllocationObserver:
    def __init__(self):
        self.prefixes, self.members, self.choices = [], [], []
        self.active = None

    def prefix(self, native_value, index, prefix, batch):
        self.prefixes.append((index, len(prefix)))
        return native_value()

    @contextmanager
    def member(self, index, output):
        assert self.active is None
        self.active = []
        try:
            yield
        finally:
            self.members.append((index, self.active))
            self.active = None

    def part(self, name):
        self.active.append(name)

    def choice(self, pages):
        self.choices.append(pages)


def allocator_fixtures(copy):
    torch = {
        "Tensor": Vector, "dtype": object, "int64": object(), "int32": object(),
        "tensor": lambda values, **kwargs: Vector(values),
        "cumsum": lambda values, dim: Vector(accumulate(values.values)),
        "arange": lambda size, **kwargs: Vector(range(size)),
        "cat": lambda vectors: Vector(value for vector in vectors for value in vector.values),
        "empty": lambda shape, **kwargs: Vector([0] * shape[0]),
    }

    def setup(module):
        module("sglang.srt.mem_cache.allocator.base").BaseTokenToKVPoolAllocator = object
        module("torch").__dict__.update(torch)
        utils = module("sglang.srt.utils")
        utils.is_npu = utils.is_hip = utils.support_triton = lambda: False
        utils.next_power_of_2 = lambda value: 1 << (value - 1).bit_length()

    native_paged = load_native(copy / native.PREFIX / "mem_cache/allocator/paged.py", setup)
    native_common = load_native(copy / native.PREFIX / "mem_cache/common.py", setup)
    native_common.alloc_req_slots = lambda *args: [0, 1]
    native_common._compute_dsv4_state_lens = lambda *args, **kwargs: None
    native_common.alloc_paged_token_slots_extend = lambda **args: args["last_loc"]
    native_common.write_cache_indices = lambda *args: None
    batch = SimpleNamespace(maybe_evict_swa=lambda: None, reqs=[
        SimpleNamespace(prefix_indices=Vector([4, 5])), SimpleNamespace(prefix_indices=Vector([])),
    ], prefix_lens=[2, 0], extend_lens=[1, 1], device="cpu", req_to_token_pool=None, extend_num_tokens=2,
        tree_cache=SimpleNamespace(page_size=4), seq_lens=Vector([3, 1]), seq_lens_cpu=Vector([3, 1]))

    class Kernel:
        def __getitem__(self, launch):
            return lambda *args: native_paged.alloc_extend_naive(*args[:5], args[6], "cpu")

    def npu_setup(module):
        setup(module)
        allocator = module("sglang.srt.mem_cache.allocator")
        allocator.alloc_extend_naive = native_paged.alloc_extend_naive
        allocator.PagedTokenToKVPoolAllocator = native_paged.PagedTokenToKVPoolAllocator
        module("sgl_kernel_npu.mem_cache.allocator").alloc_extend_kernel = Kernel()

    native_npu = load_native(copy / native.PREFIX / "hardware_backend/npu/allocator_npu.py", npu_setup)
    observer = AllocationObserver()
    token = callbacks.allocation_callbacks.set(observer)
    try:
        assert native_common.alloc_for_extend(batch)[0].values == [5, -1]
        assert observer.prefixes == [(0, 2), (1, 0)]
        out = Vector([0] * 12)
        native_paged.alloc_extend_naive(Vector([1, 0, 0]), Vector([2, 8, 3]), Vector([8, -1, -1]),
                                       Vector([10, 11, 12]), out, 4, "cpu")
        assert out.values == [9, 40, 41, 42, 43, 44, 45, 46, 47, 48, 49, 50]
        assert observer.members == [(0, ["existing_page"]), (1, ["full_pages"]), (2, ["last_page"])]
        for pages in (199, 200):
            allocator = object.__new__(native_npu.NPUPagedTokenToKVPoolAllocator)
            allocator.debug_mode = allocator.need_sort = False
            allocator.page_size = 4
            allocator.device = "cpu"
            allocator.free_pages = Vector(range(10, 10 + pages))
            entry = ModuleType("sgl_kernel_npu.mem_cache.allocator")
            entry.alloc_extend_kernel = Kernel()
            with patch.dict(sys.modules, {entry.__name__: entry}):
                result = allocator.alloc_extend(Vector([0]), Vector([0]), Vector([1]), Vector([1]),
                                                Vector([-1]), 1, num_new_pages=pages)
            assert result.values == [40]
        assert observer.choices == [199, 200] and observer.active is None
    finally:
        callbacks.allocation_callbacks.reset(token)


def patched_native(build):
    with TemporaryDirectory(dir=build) as directory:
        copy = Path(directory)
        for name in native.FILES:
            target = copy / native.PREFIX / name
            target.parent.mkdir(parents=True, exist_ok=True)
            copyfile(ROOT / "third_party/sglang" / native.PREFIX / name, target)
        targets = [copy / native.PREFIX / name for name in native.FILES]
        for target in targets:
            target.chmod(0o640)
        replace = native.os.replace
        interrupted = OSError("second replacement interrupted")
        first, second, *_ = targets

        def stop_at_second(staged, destination):
            if destination == second:
                raise interrupted
            replace(staged, destination)

        with patch.object(native.os, "replace", side_effect=stop_at_second):
            try:
                native.apply(copy, revision=native.REVISION)
            except OSError as error:
                assert error is interrupted
            else:
                raise AssertionError("patch staging did not stop at the second replacement")
        for target, (before, after) in zip(targets, native.FILES.values(), strict=True):
            assert sha256(target.read_bytes()).hexdigest() == (after if target == first else before)
        assert set(targets) == {path for path in copy.rglob("*") if path.is_file()}
        subprocess.run([sys.executable, native.__file__, copy, "--repository", ROOT], check=True, timeout=4)
        assert all(target.stat().st_mode & 0o777 == 0o640 for target in targets)
        for name, (_, expected) in native.FILES.items():
            assert sha256((copy / native.PREFIX / name).read_bytes()).hexdigest() == expected
        native.apply(copy, revision=native.REVISION)
        protected = copy / ".git" / "staged"
        protected.mkdir(parents=True)
        rejected(native.apply, protected, revision=native.REVISION)

        scheduler_module = load_native(copy / native.PREFIX / "managers/scheduler_pp_mixin.py")
        scheduler_module.set_time_batch = lambda *args, **kwargs: None
        scheduler_module.PPProxyTensors = lambda value: value
        scheduler_module.PPBatchMetadata = SimpleNamespace
        module = scheduler_module.SchedulerPPMixin
        for name in ("event_loop_pp", "event_loop_pp_disagg_prefill", "event_loop_pp_disagg_decode"):
            for depth in (0, 1):
                size = 2 + depth
                for occupied in range(size):
                    batches = [None] * (3 * size)
                    batches[occupied] = Batches.sync if occupied % 2 else Batches.regular
                    scheduler = scheduler_fixture(module, depth, batches)
                    expected = batches.copy()
                    if name == "event_loop_pp_disagg_prefill":
                        def replace_with_sync(batch):
                            return Batches.sync if batch is Batches.regular else batch

                        scheduler.dp_attn_adapter = SimpleNamespace(maybe_prepare_mlp_sync_batch=replace_with_sync)
                        if expected[occupied] is Batches.regular:
                            expected[occupied] = Batches.sync
                    observer = SlotObserver(batches)
                    token = callbacks.pp_callbacks.set(observer)
                    try:
                        getattr(scheduler, name)()
                    except StopLoop:
                        pass
                    finally:
                        callbacks.pp_callbacks.reset(token)
                    keys = [divmod(index, size) for index in range(len(batches))]
                    assert keys == observer.began == scheduler.receiver_slots
                    assert observer.selected == [
                        (*key, batch is not None, batch is Batches.sync)
                        for key, batch in zip(keys, expected, strict=True)
                    ]
                    assert scheduler.launches == [(occupied, expected[occupied])]
                    assert [row[:2] for row in observer.ended] == keys
                    assert callbacks.current_slot(scheduler) is None
                    if occupied:
                        assert any(retired == occupied and batches[round_number * size + slot] is None
                                   for round_number, slot, retired in observer.ended)
        allocator_fixtures(copy)
        native_prebuilt_branches(copy)
        paged = copy / native.PREFIX / "mem_cache/allocator/paged.py"
        paged.write_bytes(paged.read_bytes() + b"\n")
        rejected(native.apply, copy, revision=native.REVISION)


def native_prebuilt_branches(copy):
    seen, released = [], []

    def setup(module):
        module("torch").tensor = lambda values, **kwargs: values
        module("torch").int64 = "int64"
        module("torch").int32 = "int32"
        module("torch").empty = lambda count, **kwargs: Vector([0] * count)
        module("sglang.srt.disaggregation.utils").DisaggregationMode = SimpleNamespace(DECODE="decode")
        module("sglang.srt.model_executor.forward_batch_info").ForwardMode = SimpleNamespace(PREBUILT="prebuilt")
        module("sglang.srt.sampling.sampling_batch_info").SamplingBatchInfo = SimpleNamespace(
            from_schedule_batch=lambda batch, vocab_size: None,
        )

    prepared = load_native(copy / native.PREFIX / "disaggregation/decode_schedule_batch_mixin.py", setup)
    processed = load_native(copy / native.PREFIX / "managers/scheduler_components/batch_result_processor.py", setup)
    prepared.maybe_cache_unfinished_req = lambda *args: None
    processed.release_kv_cache = lambda request, _: released.append(request.rid)

    class Observer:
        @staticmethod
        @contextmanager
        def prebuilt_member(operation, request):
            member = {"branch": 0}
            yield member
            seen.append((operation, request.rid, member["branch"]))

    class Request:
        def __init__(self, index, fails, accepts):
            self.rid = str(index)
            self.output_ids = [index]
            self.req_pool_idx = index
            self.prefix_indices = []
            self.extend_range = SimpleNamespace(length=1)
            self.origin_input_ids = [index]
            self.multimodal_inputs = None
            self.retracted_stain = False
            self.already_computed = self.cached_tokens = self.cached_tokens_device = 0
            self.to_finish = self.finished_reason = None
            self.time_stats = SimpleNamespace(set_decode_prebuilt_finish_time=lambda: None,
                                              set_quick_finish_time=lambda: None)

            def accept(_):
                if fails:
                    raise ValueError("invalid fixture token")

            self.grammar = SimpleNamespace(current_token=None, accept_token=accept) if accepts else None

        def finished(self):
            return self.finished_reason is not None

        def update_finish_state(self):
            self.finished_reason = self.to_finish

        def get_fill_ids(self):
            return array("q", self.origin_input_ids)

    class Slots:
        def __getitem__(self, row):
            return Vector([row])

    def abort(message, status):
        return message, status

    aliases = {"sglang.srt.managers.schedule_batch": SimpleNamespace(FINISH_ABORT=abort)}
    for tags in ([], [0], [2, 1], [1, 0, 2, 1]):
        seen.clear()
        released.clear()
        requests = [Request(index, tag == 2, tag != 0) for index, tag in enumerate(tags)]
        batch = SimpleNamespace(reqs=requests, device="cpu", tree_cache=None, return_logprob=False,
                                req_to_token_pool=SimpleNamespace(req_to_token=Slots()),
                                model_config=SimpleNamespace(vocab_size=5),
                                spec_algorithm=SimpleNamespace(build_disagg_draft_input=lambda *args: object()))
        processor = SimpleNamespace(disaggregation_mode="decode",
                                    server_args=SimpleNamespace(disaggregation_decode_enable_radix_cache=False,
                                                                enable_hisparse=False),
                                    tree_cache=None, output_streamer=SimpleNamespace(stream_output=lambda *args: None))
        token = callbacks.prebuilt_callbacks.set(Observer())
        try:
            with patch.dict(sys.modules, aliases):
                prepared.ScheduleBatchDisaggregationDecodeMixin.prepare_for_prebuilt(batch)
                prepared.ScheduleBatchDisaggregationDecodeMixin.process_prebuilt(batch, None, None)
                processed.SchedulerBatchResultProcessor.process_batch_result_prebuilt(processor, batch)
        finally:
            callbacks.prebuilt_callbacks.reset(token)
        assert seen == (
            [("prebuilt_prepare", req.rid, 0) for req in requests]
            + [("prebuilt_commit", req.rid, tag) for req, tag in zip(requests, tags, strict=True)]
            + [("prebuilt_result", req.rid, int(tag == 2)) for req, tag in zip(requests, tags, strict=True)]
        )
        assert batch.out_cache_loc.values == list(range(len(requests)))
        assert released == [req.rid for req, tag in zip(requests, tags, strict=True) if tag == 2]


def contract_error(call, code: ErrorCode, pointer: str) -> None:
    try:
        call()
    except ContractError as error:
        assert (error.code, error.pointer) == (code, pointer), (error.code, error.pointer, str(error))
    else:
        raise AssertionError((code, pointer))


def transaction_properties(root: Path) -> None:
    seed = int(os.environ.get("PROLOGUE_PBT_SEED", "0x25C040"), 0)
    rng = random.Random(seed)

    @dataclass(frozen=True, slots=True, kw_only=True)
    class Payload:
        first: NonNegInt
        second: bool
        data: OpaqueJson

    def exercise_slot(ordinal: int) -> tuple:
        size = rng.randrange(2, 6)
        number = rng.randrange(size)
        kind = ordinal % 4
        retired = rng.choice((False, True))
        failure_at = ("begin", "select", "body", None)[rng.randrange(4)]
        if kind == 0 and failure_at == "select":
            failure_at = "body"
        cleanup_fails = rng.choice((False, True))
        primary, cleanup = KeyError("listener"), AssertionError("cleanup")
        scheduler = SimpleNamespace(ps=SimpleNamespace(pp_size=size),
                                    server_args=SimpleNamespace(pp_async_batch_depth=0))
        events = []
        fixture = seed, ordinal, size, number, kind, retired, failure_at, cleanup_fails

        def begin(state):
            assert state.has_batch is None and callbacks.current_slot(scheduler) is state, fixture
            events.append(("begin", state))
            if failure_at == "begin":
                raise primary

        def select(state):
            events.append(("select", state))
            if failure_at == "select":
                raise primary

        def end(state):
            assert callbacks.current_slot(scheduler) is state, fixture
            events.append(("end", state))
            if cleanup_fails:
                raise cleanup

        token = callbacks.pp_callbacks.set(SimpleNamespace(slot_begin=begin, slot_selected=select, slot_end=end))
        try:
            error = None
            try:
                with callbacks.pp_slot(scheduler, ordinal, number, size):
                    if retired:
                        callbacks.slot_retired((number + 1) % size)
                    if kind:
                        batch = None if kind == 1 else SimpleNamespace(is_empty=lambda: kind == 3)
                        callbacks.slot_selected(batch)
                    if failure_at == "body":
                        raise primary
            except BaseException as caught:
                error = caught
            if failure_at and cleanup_fails:
                assert isinstance(error, BaseExceptionGroup) and error.exceptions == (primary, cleanup), fixture
            else:
                assert error is (primary if failure_at else cleanup if cleanup_fails else None), fixture
            chosen = kind != 0 and failure_at != "begin"
            assert [event for event, _ in events] == ["begin", *(["select"] if chosen else []), "end"], fixture
            state = events[0][1]
            assert all(slot is state for _, slot in events), fixture
            assert callbacks.current_slot(scheduler) is None, fixture
            assert state.has_batch is (None if not chosen else kind > 1), fixture
            assert state.is_empty_sync is (None if not chosen else kind == 3), fixture
            assert state.retired_slot == ((number + 1) % size if retired and failure_at != "begin" else None), fixture
        finally:
            callbacks.pp_callbacks.reset(token)

        return number, kind, fixture

    for ordinal in range(24):
        number, kind, fixture = exercise_slot(ordinal)
        wire = {"first": ordinal, "second": bool(kind), "data": {"~/": [number]}}
        parsed = parse_as(Payload, MappingProxyType(wire))
        wire["data"]["~/"][:] = [-1]
        assert to_wire(parsed.data) == {"~/": [number]}, fixture
        contract_error(lambda: parse_as(Payload, {"first": ""}), ErrorCode.INVALID_VALUE, "/second")
        contract_error(lambda: parse_as(Payload, {"first": "", "~/": 0}), ErrorCode.INVALID_VALUE, "/~0~1")
        contract_error(lambda: parse_as(JsonValue, {"~/": [object()]}), ErrorCode.INVALID_VALUE, "/~0~1/0")

        population = [rng.randbytes(32).hex() for _ in range(5)]
        parts = [_EvidenceContribution(
            queries=frozenset(value for value in population if rng.getrandbits(1)),
            supports=frozenset(value for value in population if rng.getrandbits(1)),
        ) for _ in range(3)]
        a, b, c = parts
        result = a.join(b).join(c)
        assert result == a.join(b.join(c)) == c.join(a).join(b) == result.join(result), fixture
        for field in ("queries", "supports"):
            assert getattr(result, field) == {key for key in population if any(key in getattr(p, field) for p in parts)}
        query = {"work": ordinal}
        digest = content_id(DigestDomain.WORK, query)
        answer = {"status": "qualified", "asset": "asset.json"}
        recording = SimpleNamespace(session=root, attempt_id="fixture",
                                    receipt={"rule": "fixture", "queries": [digest], "answers": [answer]})
        increment = LocalLibraryIncrement(recording, [query], None, None, None)
        identity = increment.identities["asset.json"]
        assert not increment.applied({identity: {"queries": []}})
        assert increment.applied({identity: {"queries": [digest, population[0]], "supports": [population[1]]}})
        recording.receipt.update(queries=[digest, digest], answers=[answer, answer])
        contract_error(
            lambda recording=recording, query=query: LocalLibraryIncrement(recording, [query], None, None, None),
            ErrorCode.CONFLICT, "/queries/1",
        )
        recording.receipt.update(queries=[digest, population[0]],
                                 answers=[answer, {"status": "untriggered", "missing": "condition"}])
        LocalLibraryIncrement(recording, [query], None, None, None)
        recording.receipt["answers"][1]["missing"] = []
        contract_error(
            lambda recording=recording, query=query: LocalLibraryIncrement(recording, [query], None, None, None),
            ErrorCode.INVALID_VALUE, "/answers/1/missing",
        )

    queries = [{"action": action} for action in ("a", "b")]
    answers = [{"status": "qualified", "asset": name, "support": support}
               for name, support in (("a.json", ["x.json", "y.json"]), ("b.json", ["x.json"]))]
    recording = SimpleNamespace(session=root, attempt_id="replay", receipt={
        "rule": "fixture", "queries": [content_id(DigestDomain.WORK, query) for query in queries],
        "answers": answers,
    })
    products = dict.fromkeys(("a.json", "b.json", "x.json", "y.json"), {})
    qualifier = SimpleNamespace()
    increment = LocalLibraryIncrement(recording, queries, qualifier, None, None)
    qualifier.requalify = lambda *_: (products, [answers[0] | {"support": ["y.json", "x.json"]}, answers[1]])
    assert increment.products(root) == products
    swapped_supports = [answers[0] | {"support": answers[1]["support"]},
                        answers[1] | {"support": answers[0]["support"]}]
    for replayed in (list(reversed(answers)), swapped_supports):
        qualifier.requalify = lambda *_, replayed=replayed: (products, replayed)
        rejected(increment.products, root)

    owner = sglang_contract()
    buffer = bytearray(owner.raw)
    immutable = parse_contract(buffer)
    for _ in range(12):
        buffer[rng.randrange(len(buffer))] ^= 1
        assert immutable.raw == owner.raw and immutable.identity == owner.identity
        assert immutable.raw_sha256 == sha256(immutable.raw).hexdigest()

    for error_type in (KeyError, TypeError, AttributeError, AssertionError):
        error = error_type("unexpected")
        with patch.object(native_patch, "_verification", native_patch._Verification()):
            try:
                with native_patch.activation():
                    raise error
            except error_type as original:
                assert original is error and original.__traceback__.tb_frame.f_code is transaction_properties.__code__
            else:
                raise AssertionError(error_type)
            try:
                native_patch.raise_if_failed()
            except native_patch.ActivationFailed as failure:
                assert failure.__cause__ is error
            else:
                raise AssertionError("activation restarted")

    store = LibraryStore(root / "store")
    observed = []
    increment = SimpleNamespace(applied=lambda _: False, apply=lambda folder, _: publication_io.write_json(
        folder / "templates/nested/deep/value.json", 1,
    ))
    path_before = store.root / "releases"
    fail_before = OSError("generation parent sync")
    fsync = publication_io.fsync_directory

    def before(path):
        if path == path_before and any(path.iterdir()):
            raise fail_before
        fsync(path)

    with patch.object(publication_io, "fsync_directory", side_effect=before):
        try:
            store.publish(increment)
        except OSError as original:
            assert original is fail_before
        else:
            raise AssertionError("pre-swap directory sync failure was suppressed")
    assert store.open().identity is None and not list(path_before.iterdir())
    sync_directory = publication_io.fsync_directory
    sync_error = OSError("pointer sync")

    def sync(path):
        if path.is_relative_to(store.root):
            observed.append(path)
        if path == store.root and (path / "current.json").exists():
            raise sync_error
        sync_directory(path)

    with patch.object(publication_io, "fsync_directory", side_effect=sync):
        try:
            store.publish(increment)
        except OSError as original:
            assert original is sync_error
        else:
            raise AssertionError("post-swap directory sync failure was suppressed")
    selected = store.open()
    generation = selected.directory
    barrier = observed.index(generation.parent)
    ordered = observed[:barrier]
    assert ordered.index(generation / "templates/nested/deep") < ordered.index(generation / "templates/nested")
    assert ordered.index(generation / "templates/nested") < max(
        i for i, path in enumerate(ordered) if path == generation / "templates"
    ) < max(i for i, path in enumerate(ordered) if path == generation)
    assert observed[barrier + 1] == store.root and (generation / "templates/nested/deep/value.json").is_file()


def contract_suite(build):
    subprocess.run([build / "stage2_sglang_consumer"], check=True, timeout=4)
    contract = sglang_contract()
    assert Counter(contract.collective_rules.values()) == {"uniform": 8, "split": 3, "expert": 2, "p2p": 1}
    assert contract.collective_rules["transfer"] == "p2p"
    for signal, interval, side in (("reservation.ready", "call", "begin"), ("transfer.complete", "service", "end")):
        assert contract.signal_boundary(signal, scope=4, interval=interval, side=side)["name"] == signal
        rejected(contract.signal_boundary, signal, scope=4, interval=interval, side="begin" if side == "end" else "end")
    amended = parse_contract(contract.raw + b"\n")
    assert amended.shared_digest == contract.shared_digest
    assert amended.identity["raw_sha256"] != contract.identity["raw_sha256"]
    for name in ("transfer_send", "transfer_receive", "transfer_send_wait", "transfer_receive_wait",
                 "cache_match", "cache_insert"):
        contract.require_action(name)
    rejected(contract.require_action, "unknown_action")
    for failure in ("undefined", "tensor", "list", "collectives"):
        document = decode_json(contract.raw)
        port = document["control_ports"][0]
        if failure == "undefined":
            port.update(use="undefined", payload=None)
        elif failure == "tensor":
            port.update(use="control", payload="tensor")
        elif failure == "list":
            port["use"] = []
        else:
            document["collective_payload_consistency"] = document["collective_payload_consistency"][-1:]
        try:
            parse_contract(encode_json(document))
        except ContractError as error:
            assert error.code == ErrorCode.INVALID_VALUE
        else:
            raise AssertionError(f"accepted contract mutation {failure}")
    with TemporaryDirectory(dir=build) as directory:
        cwd = Path(directory)
        vectors = []
        observed = cwd / "contract.json"
        subprocess.run([build / "prologue", "sglang-contract", observed], cwd=cwd, check=True, timeout=4)
        assert read_json(observed) == contract.identity

        for table, field, value, code in (
            ("action_kinds", "id", "", "invalid_value"), ("control_ports", "id", [], "invalid_value"),
            ("control_ports", "use", [], "invalid_value"), ("control_ports", "payload", "tensor", "invalid_value"),
            ("signals", "port_id", [], "invalid_value"), ("signals", "port_id", "unknown", "invalid_reference"),
            ("resource_calls", "op", "", "invalid_value"), ("resource_calls", "operation", "", "invalid_value"),
        ):
            document = decode_json(contract.raw)
            document[table][0][field] = value
            raw = encode_json(document).encode()
            pointer = f"/{table}/{field}"
            try:
                parse_contract(raw)
            except ContractError as error:
                assert (error.code.value, error.pointer) == (code, pointer)
            else:
                raise AssertionError(f"accepted {pointer}")
            vectors.append((raw, code, pointer))
        cases = [
            (b'{"a/~":{"x":9223372036854775808}}', "overflow", "/a~1~0/x"),
            (b'{"a/~":{"x":0,"x":1}}', "invalid_value", "/a~1~0/x"),
        ]
        for table, fields, pointer in (
            ("control_ports", {"id": [], "use": []}, "/control_ports/use"),
            ("control_ports", {"id": [], "use": "control", "payload": "tensor"}, "/control_ports/payload"),
            ("resource_calls", {"op": "", "operation": ""}, "/resource_calls/operation"),
        ):
            document = decode_json(contract.raw)
            document[table][0].update(fields)
            cases.append((encode_json(document).encode(), "invalid_value", pointer))
        missing = decode_json(contract.raw)
        missing["collective_payload_consistency"][0]["operation"] = ""
        del missing["collective_payload_consistency"][0]["ports"]
        cases.append((encode_json(missing).encode(), "invalid_value", "/collective_payload_consistency/0/ports"))
        for raw, code, pointer in cases:
            try:
                parse_contract(raw)
            except ContractError as error:
                assert (error.code.value, error.pointer) == (code, pointer)
            else:
                raise AssertionError(f"accepted {pointer}")
            vectors.append((raw, code, pointer))
        paths = []
        for index, (raw, _, _) in enumerate(vectors):
            path = cwd / f"mutation-{index}.json"
            path.write_bytes(raw)
            paths.append(path)
        paths.append(cwd / "valid-contract.json")
        paths[-1].write_bytes(contract.raw)
        result = subprocess.run([build / "stage2_sglang_consumer", *paths], capture_output=True, text=True,
                                timeout=4, check=False)
        assert result.returncode == 1
        assert result.stdout.splitlines() == [f"1 {code} {pointer}" for _, code, pointer in vectors] + ["0"]
        module = importlib.import_module("prologue.common.sglang_contract")
        checksum = urlsafe_b64encode(sha256(contract.raw).digest()).decode("ascii").rstrip("=")
        for layout in ("regular", "site-packages", "dist-packages"):
            prefix = cwd / layout
            target = prefix / "lib/python3.12" / layout
            local, stale = (root / "share/prologue/sglang_contract.json" for root in (target, prefix))
            for resource, raw in ((local, contract.raw), (stale, b" " * 14151)):
                resource.parent.mkdir(parents=True)
                resource.write_bytes(raw)
            (target / "prologue").mkdir()
            (target / "prologue/__init__.py").touch()
            metadata = target / "prologue_collection-0.0.0.dist-info"
            metadata.mkdir()
            (metadata / "METADATA").write_text("Name: prologue-collection\nVersion: 0.0.0\n")
            (metadata / "RECORD").write_text(
                "prologue/__init__.py,,\n"
                f"../../../share/prologue/sglang_contract.json,sha256={checksum},{len(contract.raw)}\n"
            )
            with patch.object(module, "__file__", str(target / "prologue/common/sglang_contract.py")):
                assert module.contract_path() == local

    frozen = ROOT / "src/shared/cost_families.json"
    assert frozen.stat().st_size == 521
    assert sha256(frozen.read_bytes()).hexdigest() == "671453e4faad5240c268606666fd61295527c3386cf5cf0165b8c94900298199"
    assert CacheInputs.aligned(11, 4) == (8, 3)
    rejected(CacheInputs.aligned, 1 << 63, 1)
    rejected(CacheInputs.aligned, 7, 0)
    dim, rule = gather_copy_predicate((2, 3), ["outer", "inner"], -1, 2)
    assert dim == 1 and ["or", 0, ["le", 2, "outer"]] in rule and ["le", 1, "inner"] in rule
    try:
        gather_copy_predicate((1 << 62, 2), ["outer", "inner"], 1, 2)
    except OverflowError:
        pass
    else:
        raise AssertionError("overflowing gather geometry was accepted")
    with TemporaryDirectory(dir=build) as directory, ThreadPoolExecutor(max_workers=2) as workers:
        path = Path(directory)
        dual_path = path / "dual"
        dual_path.mkdir()
        independent = workers.submit(dual_worker_publication, build, dual_path)
        other_path = path / "independent"
        other_path.mkdir()

        def cost_and_copy() -> None:
            legacy_cost(build, other_path)
            copy_guard(build, other_path)
            overlap_publication(build, other_path)
            pipeline_configure(build)

        other = workers.submit(cost_and_copy)
        patched_native(build)
        native_guards()
        abi_reloads(build)
        transaction_properties(path)
        pp_wait_publication(build, path)
        independent.result()
        other.result()


def pipeline_configure(build):
    fixture = fixture_observation
    with TemporaryDirectory(dir=build) as directory:
        path = Path(directory)
        runner = FixtureCommands(build / "prologue", 8)
        roles = {}
        environments = []
        for rank in range(2):
            facts = fixture()
            environment = facts["environment"]
            environment["parallel"].update(logical_pp=2, rank=rank, pp_rank=rank)
            roles[str(rank)] = environment["worker_roles"]["0"] | {
                "representative": rank, "parallel": environment["parallel"],
            }
            environment["worker_roles"] = roles
            facts["resources"][0]["rank"] = rank
            environments.append(facts)

        headers, participants = [], []
        for rank, facts in enumerate(environments):
            source, graph, library = path / "source.json", path / f"graph-{rank}.json", path / f"{rank}.json"
            write_json(source, facts)
            runner.run_model("project", graph, source)
            runner.run_model("compile-templates", library, graph)
            projection = template_projection(read_json(library))
            headers.append({key: projection[key] for key in ("resources", "domain", "local_domain")})
            participants.append({"id": f"instance/{rank}", "template": rank, "rank": rank,
                                 "environment": facts["environment"]})

        for depth in (0, 1):
            task, output = path / "task.json", path / "served.json"
            costs = path / "costs.json"
            write_json(costs, {"domains": []})
            settings = {"max_running_requests": 1, "max_total_tokens": 4, "page_size": 1,
                        "max_prefill_tokens": 4, "prefill_chunk_tokens": 0}
            if depth:
                settings["pp_async_batch_depth"] = depth
            write_json(task, {
                "template_sources": headers,
                "instances": [{"id": "instance", "mode": "none", "expert_routes": [], "settings": settings,
                               "participants": participants, "control": {
                                   "mixed_batches": False, "disable_radix_cache": True,
                                   "moe_a2a_backend": "none", "deepep_mode": "none",
                               }}],
                "workload": {"prefixes": {}, "requests": [
                    {"id": "request", "arrival_ns": 0, "prompt_tokens": 1, "output_tokens": 1},
                ]},
            })
            class ConfigureProbe:
                def advance(self, register, *, wait):
                    return "quiescent", []

            def configuration(plan, roles, epoch, *, depth=depth):
                [instance] = plan["settings"]["instances"]
                assert instance["settings"]["pp_async_batch_depth"] == depth and len(instance["groups"]) == 2
                return nullcontext(ConfigureProbe())

            with TemporaryDirectory(prefix="plg-") as scratch:
                endpoint = Path(scratch) / "worker.sock"
                with broker(endpoint, configuration), resident(runner.binary) as (client, *_):
                    try:
                        simulate_resident(client, simulate_input(task, path, endpoint,
                            {"mode": "modeled", "performance_path": str(costs)}, outputs={"result_path": str(output)}))
                    except ContractError as failure:
                        assert "priming" in str(failure), failure
                    else:
                        raise AssertionError("expected early fixture rank exit")
            assert not output.exists()
        legacy = template_projection(read_json(path / "0.json"))
        TemplateCatalog.write_shard(path, "0.json", legacy)
        split = read_json(path / "0.json")
        split["entries"][0]["action"] = "not_registered"
        write_json(path / "0.json", split)
        with resident(runner.binary) as (client, *_):
            try:
                simulate_resident(client, simulate_input(task, path, None, {"mode": "nominal"}))
            except ContractError as failure:
                assert (failure.code.value, failure.pointer) == ("invalid_reference", "/action")
            else:
                raise AssertionError("unregistered action was accepted")


def pp_wait_publication(build, path):
    from prologue.common.observation import CapturedCall

    torch, distributed = ModuleType("torch"), ModuleType("torch.distributed")
    distributed.Work = type("Work", (), {})
    torch.distributed = distributed
    with patch.dict(sys.modules, {"torch": torch, "torch.distributed": distributed}):
        module = importlib.import_module("prologue.integrations.frameworks.sglang.observation.tensor_transfers")

    seen = []

    @contextmanager
    def capture_call(role, _, implementation, **fields):
        record = {"id": 17 + len(seen), "role": role, "implementation": implementation, "ports": [], "bindings": {},
                  **fields}
        yield CapturedCall(None, record, device=True, stream=None)
        seen.append(record)

    messages = SimpleNamespace(calls=SimpleNamespace(enabled=True), wait_work=lambda *args, **kwargs: {"phase": "idle"})
    transfers = module.NativeTransfers.__new__(module.NativeTransfers)
    transfers.calls, transfers.messages = messages.calls, messages
    tensors = SimpleNamespace(observe=lambda *args: {}, written=lambda *args: None, retire=lambda: None)
    transfers.observation = SimpleNamespace(capture=SimpleNamespace(call=capture_call), tensors=tensors)
    with patch.dict(sys.modules, {"torch": torch, "torch.distributed": distributed}):
        for direction in ("send", "receive"):
            tensor = SimpleNamespace(dtype="float16")
            with transfers.submit(capture_call, direction, tensor, {}, {"phase": "idle"}, {}) as producer:
                pass
            native_work = SimpleNamespace(wait=lambda: True)
            assert module.TransferWork(transfers, native_work, producer, direction, {}).wait()
    submits, waits = seen[::2], seen[1::2]
    assert [row["role"] for row in waits] == ["transfer_send_wait", "transfer_receive_wait"]
    runner = FixtureCommands(build / "prologue", 8)
    source, graph_path = path / "source.json", path / "graph.json"
    facts = fixture_observation()
    write_json(source, facts)
    runner.run_model("project", graph_path, source)
    graph = read_json(graph_path)
    observations = []
    signals = {}
    for submit, row in zip(submits, waits, strict=True):
        [port] = row["ports"]
        [sent] = [item for item in submit["ports"] if item["use"] == "signal"]
        assert (sent["name"], sent["direction"], sent["producer"]) == ("completion", "output", submit["id"])
        assert (port["name"], port["direction"], port["producer"]) == ("completion", "input", submit["id"])
        signals[row["role"]] = f"pp/work/{port['producer']}"
        root = graph["scopes"][1]
        root.update(role=row["role"], implementation=row["implementation"], work=row["work"])
        root["ports"] = root["ports"][:2] + [
            {"name": "completion", "direction": "input", "use": "signal", "relation": "signal",
             "event": root["ports"][0]["event"], "signal": signals[row["role"]]},
        ]
        write_json(graph_path, graph)
        assigned = path / (row["role"] + ".json")
        runner.run_model("compile-templates", assigned, graph_path)
        observations.append((assigned, None))
    domain = template_projection(read_json(observations[0][0]))["domain"]
    release = LibraryRelease.publish(path / "pp-waits", {"pp": ({}, observations)},
                                     [{"domain": domain, "workers": "pp", "imports": []}], None, model=runner)
    for library in release.templates.select(domain).paths:
        projection = template_projection(read_json(library))
        [entry] = projection["entries"]
        completion = signals[entry["action"]]
        query = {"domain": domain, "action": entry["action"], "condition": entry["condition"], "parameters": {},
                 "work": {"phase": "idle"}}
        call = query | {"environment": facts["environment"], "resources": projection["resources"],
                        "identity": "pp/wait", "storage": {}, "pools": {}, "signals": {"completion": completion}}
        write_json(source, call)
        for operation in ("query-template", "instantiate"):
            output = path / f"{entry['action']}-{operation}.json"
            runner.run_model(operation, output, library, source)
            if operation == "query-template":
                assert read_json(output)["status"] == "covered"
            else:
                [signal] = [row for row in read_json(output)["scopes"][0]["ports"] if row["use"] == "signal"]
                assert (signal["name"], signal["direction"], signal["signal"]) == ("completion", "input", completion)


def copy_guard(build, path):
    runner = FixtureCommands(build / "prologue", 5)
    files = (path / f"copy-{name}.json" for name in ("source", "graph", "library", "query"))
    source, graph_path, library, query_path = files
    facts = fixture_observation()
    write_json(source, facts)
    runner.run_model("project", graph_path, source)
    graph = read_json(graph_path)
    graph["scopes"][1]["parameters"] = {"width": 4}
    graph["work"][0].update(kind="transfer", copy={"operand": "payload", "element_bytes": 2, "caller": "runner",
            "implementation": "fixture", "direction": "h2d", "tensor": {"dtype": "fp16", "shape": [4, "width"]}})
    write_json(graph_path, graph)
    runner.run_model("compile-templates", library, graph_path)
    projection = template_projection(read_json(library))
    [entry] = projection["entries"]
    guard = entry["frame"]["guard"]["extents"]
    predicate = ["le", 0, "width"]
    assert guard == predicate or (guard[0] == "and" and predicate in guard[1:])
    for width, status in ((0, "covered"), ((1 << 60) - 1, "covered"), (1 << 60, "overflow"),
                          (-1, "unmatched_conditions"), (-(1 << 63), "unmatched_conditions")):
        query = {"domain": projection["domain"], "action": entry["action"], "condition": entry["condition"],
                 "parameters": {"width": width}}
        invocation = query | {"environment": facts["environment"], "resources": projection["resources"],
                              "identity": "copy", "pools": {}, "storage": {}, "work": {}}
        write_json(query_path, invocation)
        for command in ("query-template", "instantiate"):
            output = path / f"copy-{width}-{command}.json"
            result = subprocess.run([runner.binary, command, library, query_path, output], capture_output=True,
                                    timeout=4, check=False)
            if status == "overflow":
                reply = decode_json(result.stderr)
                assert (reply["code"], reply["pointer"]) == ("overflow", "/copy/operand_bytes")
            elif command == "query-template":
                assert result.returncode == 0 and read_json(output)["status"] == status
                if width == -1:
                    write_json(query_path, invocation | {"action": "missing", "work": {"members": {}}})
                    malformed = subprocess.run([runner.binary, command, library, query_path, output],
                                               capture_output=True, timeout=4, check=False)
                    assert decode_json(malformed.stderr)["pointer"] == "/work/members"
                    write_json(query_path, invocation)
            else:
                assert (result.returncode == 0) == (status == "covered"), result.stderr


def overlap_publication(build, path):
    runner = FixtureCommands(build / "prologue", 8)
    root = path / "overlap-store"
    releases = root / "releases"
    releases.mkdir(parents=True)
    source, graph, compiled = (root / f"{part}.json" for part in ("source", "graph", "compiled"))
    write_json(source, fixture_observation())
    runner.run_model("project", graph, source)
    runner.run_model("compile-templates", compiled, graph)
    projection = template_projection(read_json(compiled))
    [entry] = projection["entries"]
    projection["definitions"][entry["frame"]["definition"]]["parameters"] = ["x"]
    projection["entries"].append(deepcopy(entry))
    other = projection["entries"][1]
    entry["frame"]["guard"]["extents"] = ["eq", "x", 1]
    entry["observations"] = [{"x": 1}]
    bindings = [{"domain": projection["domain"], "workers": "worker", "imports": []}]
    legacy, sources = root / "legacy.json", root / "sources.json"
    write_json(sources, [str(legacy)])

    def native_validate(operation, output, *inputs, options=()):
        arguments = [runner.binary, operation, *inputs, output, *options]
        subprocess.run(arguments, capture_output=True, timeout=4, check=True)

    with patch.object(runner, "run_model", side_effect=native_validate):
        for original, flipped, value, guard in (
            ("disjoint", "equivalent", 2, ["eq", "x", 2]),
            ("equivalent", "disjoint", 1, ["and", ["eq", "x", 1], ["le", 0, "x"]]),
        ):
            other["frame"]["guard"]["extents"] = guard
            other["observations"] = [{"x": value}]
            write_json(legacy, projection)
            linked = root / original
            runner.run_model("link-templates", linked, sources)
            manifest = read_json(linked / "0.json")
            [overlap] = manifest["bindings"]["overlaps"]
            assert overlap["status"] == original
            observations = {"worker": ({}, [(linked / "0.json", None)])}
            prior = LibraryRelease.publish(releases / original, observations, bindings, None, model=runner)
            active, = prior.templates.select(projection["domain"]).paths
            assert read_json(active) == manifest
            pointer = root / "current.json"
            write_json(pointer, {"release": str(prior.directory.relative_to(root))})
            shared = root / f"{original}-link.json"
            shared.hardlink_to(active)
            before = sorted(releases.iterdir()), pointer.read_bytes(), active.read_bytes(), shared.stat().st_ino
            overlap["status"] = flipped
            write_json(linked / "0.json", manifest)
            try:
                LibraryRelease.publish(releases / "candidate", observations, bindings, None, model=runner)
            except subprocess.CalledProcessError as error:
                assert decode_json(error.stderr)["pointer"] == "/objects"
            else:
                raise AssertionError("native semantic validation accepted a forged overlap")
            after = sorted(releases.iterdir()), pointer.read_bytes(), active.read_bytes(), active.stat().st_ino
            assert before == after
            assert LibraryRelease(root).identity == prior.identity and not list(releases.glob(".publish-*"))


def native_guards():
    operations = {"add": operator.add, "mul": operator.mul, "eq": operator.eq, "le": operator.le, "lt": operator.lt}

    def evaluate(row, values):
        if isinstance(row, str):
            return values[row]
        if isinstance(row, list):
            return operations[row[0]](*(evaluate(part, values) for part in row[1:]))
        return row

    source = CacheInputs.coordinates({"page_size": 16, "cache_tokens": 20, "protected_tokens": 0})
    for operation in ("cache.finished", "cache.unfinished"):
        guards = CacheInputs.guards(operation, source)
        assert all(evaluate(row, source) for row in guards)
        assert not all(evaluate(row, source | {"cache_aligned_tokens": 15, "cache_tail_tokens": 5}) for row in guards)
    query = {key.replace("cache_", "query_"): value for key, value in source.items()}
    guards = CacheInputs.paging_guard("query", 16)
    assert all(evaluate(row, query) for row in guards)
    assert not all(evaluate(row, query | {"query_aligned_tokens": 15, "query_tail_tokens": 5}) for row in guards)

    class Visits(list):
        visited = 0

        def __iter__(self):
            for item in super().__iter__():
                self.visited += 1
                yield item

    class Segments(CallSegments):
        def request_id(self, native_id):
            return native_id

    calls = Segments()
    for count in (1, 2, 4, 64):
        rows = Visits({"id": str(index)} for index in range(count))
        frame = CallFrame("prebuilt_commit", None, {}, {"members": rows})
        calls.current.set(frame)
        for index in range(count):
            with calls.prebuilt_member(frame.operation, SimpleNamespace(rid=str(index))) as member:
                assert member["id"] == str(index)
        assert rows.visited == count
    for invalid in ([{"id": "0"}, {"id": "0"}], [{"id": "1"}, {"id": "0"}], []):
        calls.current.set(CallFrame("prebuilt_commit", None, {}, {"members": invalid}))
        try:
            with calls.prebuilt_member("prebuilt_commit", SimpleNamespace(rid="0")):
                raise AssertionError("invalid batch callback was accepted")
        except ValueError:
            pass

    class AllocationSegments(Segments):
        def fragment(self, frame):
            return nullcontext()

    cuts = AllocationSegments()
    rows = [{"id": "a"}, {"id": "b"}]
    with cuts.call("prebuilt_commit", None, parameters={}, work={"members": []}):
        pass
    with cuts.call("prebuilt_commit", None, parameters={}, work={"members": rows}) as frame:
        for index, row in enumerate(rows):
            if index:
                for _ in range(2):
                    cuts.suspend(frame, "between")
                    cuts.resume(frame, "between")
            with cuts.prebuilt_member(frame.operation, SimpleNamespace(rid=row["id"])):
                pass
    try:
        with cuts.call("prebuilt_commit", None, parameters={}, work={"members": rows}) as frame:
            with cuts.prebuilt_member(frame.operation, SimpleNamespace(rid="a")):
                pass
    except ValueError as error:
        assert "visiting every member" in str(error) and frame.exit == "call.error"
    else:
        raise AssertionError("an incomplete prebuilt call returned successfully")
    for pp_size, depth in ((0, 1), (2, -1)):
        scheduler = SimpleNamespace(ps=SimpleNamespace(pp_size=pp_size),
                                    server_args=SimpleNamespace(pp_async_batch_depth=depth))
        rejected(callbacks.pp_slot(scheduler, 0, 0, 1).__enter__)

    segment = CallFrame("allocation", None, {}, {})
    cuts = AllocationSegments()
    allocator = AllocationABI.__new__(AllocationABI)
    with patch("prologue.integrations.frameworks.sglang.shared.selection.platform_domain",
               return_value=SimpleNamespace(paged_extend_kernel_limit=200)):
        for page_count in (199, 200):
            AllocationCapture(cuts, segment).choice(page_count)
            control = allocator.branch([{"context_tokens": 0, "new_tokens": page_count * 16}], 16, False)
            assert segment.observed_condition == {"allocation": control}
            cuts.resume(segment)
            assert segment.observed_condition == {}
            cuts.suspend(segment, "call.return")

    def incompatible(arg, /):
        return arg

    def defaulted(arg=None):
        return arg

    owner = SimpleNamespace(__file__=__file__, __name__=__name__)
    for variant in incompatible, defaulted:
        rejected(native_patch.native_function, owner, variant, ("arg",))
    seen = []
    guarded = HookTable.gated(lambda: seen.append(True))
    with patch.object(native_patch, "_verification", native_patch._Verification()):
        failure = AttributeError("native owner missing")
        with patch.object(native_patch, "_verify_loaded", side_effect=failure):
            try:
                guarded()
            except AttributeError as error:
                assert error is failure
            else:
                raise AssertionError("unexpected activation failure was masked")
        for entrypoint in (guarded, HookTable.apply):
            try:
                entrypoint()
            except native_patch.ActivationFailed as error:
                assert error.__cause__ is failure
            else:
                raise AssertionError("failed ABI gate was cleared")
    assert not seen

    class Registry:
        _patched = set()

        @staticmethod
        def apply_hooks():
            pass

    with patch.object(native_patch, "_verification", native_patch._Verification()):
        HookTable.gate_registry(Registry)
        Registry._prologue_targets.add("sglang.missing.Target")
        with patch.object(native_patch, "_verify_loaded", return_value=None):
            rejected(Registry.apply_hooks)
        try:
            guarded()
        except ContractError as error:
            assert error.code == ErrorCode.UNSUPPORTED_ABI
        else:
            raise AssertionError("an upstream hook installation error was ignored")
    assert not seen


def abi_reloads(build):
    from prologue.workers import plugin, registry

    modules = {
        "common": ("sglang.srt.mem_cache.common", "alloc_for_extend", "def alloc_for_extend(batch): pass"),
        "schedule": ("sglang.srt.managers.schedule_batch", "alloc_for_extend", ""),
        "paged": ("sglang.srt.mem_cache.allocator.paged", "alloc_extend_naive",
                  "def alloc_extend_naive(prefix_lens, seq_lens, last_loc, free_pages, "
                  "out_indices, page_size, device): pass"),
        "allocator": ("sglang.srt.hardware_backend.npu.allocator_npu", "alloc_extend_naive",
                      "class NPUPagedTokenToKVPoolAllocator:\n"
                      " def alloc_extend(self, prefix_lens, prefix_lens_cpu, seq_lens, seq_lens_cpu, last_loc, "
                      "extend_num_tokens, num_new_pages=None): pass"),
    }

    def native_module(key):
        name, _, code = modules[key]
        module = ModuleType(name)
        module.__file__ = str(build / (name.removeprefix("sglang.srt.").replace(".", "/") + ".py"))
        module.__prologue_patch__ = native.PATCH_ID
        exec(compile(code, module.__file__, "exec"), vars(module))
        return module

    def unsupported(call):
        try:
            call()
        except ContractError as error:
            assert error.code == ErrorCode.UNSUPPORTED_ABI
        else:
            raise AssertionError("an invalid activation reached its business callback")

    for left, right in (("common", "schedule"), ("paged", "allocator")):
        for reverse in (False, True):
            for mutation in ("late", "module", "alias", "function", "owner", "defaults", "kwdefaults"):
                if mutation in {"owner", "defaults", "kwdefaults"} and right != "allocator":
                    continue
                first, second = native_module(left), native_module(right)
                if mutation == "kwdefaults":
                    second.NPUPagedTokenToKVPoolAllocator.alloc_extend.__kwdefaults__ = {}
                symbol = modules[left][1]
                setattr(second, symbol, getattr(first, symbol))
                early, late = (second, first) if reverse else (first, second)
                seen = []
                gated = HookTable.gated(lambda seen=seen: seen.append("hook"))
                with (patch.dict(sys.modules, {early.__name__: early}),
                      patch.object(native_patch, "_verification", native_patch._Verification()),
                      patch.object(native_patch, "patched_source_root", return_value=build)):
                    with patch.object(native_patch, "_verify_loaded", wraps=native_patch._verify_loaded) as verify:
                        gated()
                        gated()
                        assert verify.call_count == 1 and seen == ["hook", "hook"]
                    seen.clear()
                    if mutation == "late":
                        late.__prologue_patch__ = "unverified"
                        sys.modules[late.__name__] = late
                    else:
                        sys.modules[late.__name__] = late
                        native_patch.verify_loaded()
                        if mutation == "module":
                            sys.modules[second.__name__] = ModuleType(second.__name__)
                        elif mutation == "owner":
                            second.NPUPagedTokenToKVPoolAllocator = object
                        elif mutation == "defaults":
                            second.NPUPagedTokenToKVPoolAllocator.alloc_extend.__defaults__ = (7,)
                        elif mutation == "kwdefaults":
                            second.NPUPagedTokenToKVPoolAllocator.alloc_extend.__kwdefaults__["num_new_pages"] = 7
                        else:
                            broken = first if mutation == "function" else second
                            setattr(broken, symbol, lambda: None)
                    unsupported(lambda seen=seen: callbacks.prefix_value(lambda: seen.append("native"), 0, 0, None))
                    unsupported(gated)
                    assert not seen

    with (patch.dict(os.environ, {"PROLOGUE_GRAPH_SESSION": str(build / "unreadable-session")}),
          patch.object(registry, "_activation_failure", None),
          patch.object(native_patch, "_verification", native_patch._Verification()),
          patch.object(plugin, "read_json", side_effect=ValueError("pre-dispatch failure"))):
        rejected(plugin.install)
        unsupported(HookTable.apply)
        unsupported(lambda: HookTable.scoped(SimpleNamespace(), HookSpec("missing", lambda: None)).__enter__())
        unsupported(lambda: callbacks.prefix_value(lambda: seen.append("native"), 0, 0, None))
        assert not seen


def template_suite(build: Path) -> None:
    with TemporaryDirectory(dir=build) as cwd, ThreadPoolExecutor(max_workers=5) as pool:
        native_suite = pool.submit(
            subprocess.run, [build / "stage2_templates_consumer"], check=True, timeout=fixture_timeout(4),
        )
        cli = pool.submit(importlib.import_module, "prologue.host.cli.cli")
        delegated = Path(cwd) / "delegation"
        delegated.mkdir()
        access = pool.submit(verify_delegated_cli, FixtureCommands(build / "prologue", 8), delegated,
                             delegated_observation(fixture_observation()))
        directory = Path(cwd) / "prebuilt"
        directory.mkdir()
        independent = pool.submit(live_prebuilt_templates, build, directory)
        retired = [
            pool.submit(subprocess.run, [build / "prologue", command], cwd=cwd,
                        capture_output=True, text=True, check=False)
            for command in ("supplement-template", "template-evidence", "join-observation")
        ]
        directory = Path(cwd) / "publication"
        directory.mkdir()
        publication(build, directory, pool, cli)
        for probe in retired:
            result = probe.result()
            assert result.returncode and "unknown command" in result.stderr
        independent.result()
        access.result()
        native_suite.result()


def live_prebuilt_templates(build: Path, path: Path) -> None:
    runner = FixtureCommands(build / "prologue", 12)
    resources = [{"id": 0, "kind": "thread", "role": "control", "identity": "host", "rank": 0, "serial": True}]

    def members(tags):
        return [dict(id=f"request-{index}", new_tokens=1, context_tokens=index, branch=tag)
                for index, tag in enumerate(tags)]

    def scope(identity, parent, role, start, finish, **fields):
        ports = [{"name": name, "direction": direction, "event": event, "use": "control", "relation": "control"}
                 for name, direction, event in (("call.enter", "input", start), ("call.return", "output", finish))]
        return {"id": identity, "parent": parent, "role": role, "site": role, "implementation": "native_fixture",
                "work": {}, "bindings": {}, "parameters": {}, "arguments": {}, "constants": {},
                "ports": ports if identity else [], "kv_accesses": [], "slot_accesses": []} | fields

    def tensor(value, storage, size, rule, owner=None, allocation=None):
        return dict(dtype="int64", shape=[size], shape_rule=[rule], value=value, storage=storage, version=0,
                    writer=owner, allocation=allocation, buffer="")

    def trial(path: Path, owner: str, size: int) -> None:
        environment = fixture_observation()["environment"]
        environment["parallel"]["layer_range"] = [0, 1]
        preparing = owner == "prebuilt_prepare"
        tags = ([0, 0, 0, 0] if preparing else [0, 2, 1, 1] if owner == "prebuilt_commit" else [0, 1, 1, 0])[:size]
        admitted = members(tags)
        continuation = {"owner": owner, "entry": "call.enter", "exit": "call.return"}
        sample = {"members": admitted, "prebuilt_members": admitted, "phase": "prefill", "continuation": continuation,
                  "live_batches": [], "live_values": [], "values": {}, "allocations": {}, "batch": None}
        parameters = {"members": size, "input_tokens": size, "sequence_capacity": 16}
        scopes = [scope(0, None, "window", None, None), scope(
            1, 0, "segment", 0, 1, work=sample, bindings={"segment": {"owner": owner}},
            parameters=parameters, constants={"sequence_capacity": 16},
        )]
        if preparing:
            packed = tensor("packed", "packed", size, "input_tokens", 1, 1)
            scopes[1]["ports"].append(dict(name="cache_locations", direction="output", event=1, use="data",
                                           relation="data", tensor=packed))
            scopes[1]["page_table"] = {"slots": list(range(size)), "writes": [
                {"slot": index, "source": [index, index + 1], "target": [index, index + 1]} for index in range(size)
            ]}
        events = [{"id": index, "scope": 1, "resource": 0} for index in (0, 1)]
        intervals, edges = [], []
        for index, member in enumerate(admitted):
            width = 4 if preparing else 2
            child = len(scopes)
            first = index * width + 2
            last = first + width - 1
            child_work = {"members": [member], "phase": "prefill"}
            envelope = scope(child, 1, "prebuilt_member", first, last, work=child_work,
                             bindings={"prebuilt_member": index})
            scopes.append(envelope)
            if preparing:
                start, finish = first + 1, last - 1
                node = scope(child + 1, child, "row_copy", start, finish, work=child_work,
                             parameters={"elements": 1}, arguments={"elements": "new_tokens"},
                             row_call={"member": 0, "parent_port": "cache_locations", "source_port": "source",
                                       "destination_port": "destination", "packing_depth": 2})
                for name, direction, event, operand in (
                    ("source", "input", start, tensor(f"source-{index}", "request-table", 1, "elements")),
                    ("destination", "output", finish, tensor(f"row-{index}", "packed", 1, "elements", child + 1, 1)),
                ):
                    node["ports"].append(dict(name=name, direction=direction, event=event, use="data",
                                              relation="data", tensor=operand))
                scopes.append(node)
                events.extend({"id": event, "scope": child + 1, "resource": 0} for event in (start, finish))
                edges.extend([dict(source=first, target=start, kind="order"),
                              dict(source=finish, target=last, kind="order")])
            else:
                start, finish = first, last
                node = envelope
                key = "write" if member["branch"] else "read"
                child_work[key] = [member["id"]]
                node["state_slots"] = [{"owner_scope": child, "state_domain": "local",
                                        "slot_name": "slot:finish", "permissions": [key]}]
                node["slot_accesses"] = [{"space": "slot", "pool": "local", "field": "finish", "access": key,
                                          "members": key, "requests": [member["id"]], "start": start, "finish": finish}]
            events.extend({"id": event, "scope": child, "resource": 0} for event in (first, last))
            intervals.append(dict(id=index, scope=node["id"], resource=0, kind="host", start=start, finish=finish))
            edges.append(dict(source=0 if index == 0 else first - 1, target=first, kind="order"))
            if index == len(admitted) - 1:
                edges.append(dict(source=last, target=1, kind="order"))

        with patch("prologue.integrations.frameworks.sglang.shared.resources.symbols", return_value=SimpleNamespace(
            qwen3_decoder_layer="qwen3", qwen3_moe_decoder_layer="qwen3_moe", llama_decoder_layer="llama",
            qwen2_moe_decoder_layer="qwen2_moe", alloc_for_decode="alloc_for_decode",
        )):
            scopes = SourceLayout(environment, lambda _: {}).lower(scopes)
        for node in scopes:
            node.pop("page_table", None)
        label = owner if size == 4 else f"{owner}-{size}"
        source, library, call = (path / f"{label}-{name}.json" for name in ("source", "library", "call"))
        write_json(source, dict(environment=environment, resources=resources, scopes=scopes,
                                work=intervals, events=events, edges=edges))
        runner.run_model("compile-templates", library, source)
        addressed = read_json(library)
        projection = template_projection(addressed)
        [entry] = projection["entries"]
        body = projection["definitions"][entry["frame"]["definition"]]
        assert "map_members" in body and not entry["frame"]["guard"]["branches"]
        assert len(body["map_members"]["body"]) == len(set(tags))
        def external(frame):
            for binding in frame["tensors"]:
                if binding and binding["external"]:
                    yield binding["storage"]
            for child in frame["children"]:
                yield from external(child)

        storage = {identity: {"identity": "table", "version": 0} for identity in external(entry["frame"])}
        selections = ([], [0], [0, 0]) if size == 1 else ([], tags[:1], list(reversed(tags[:2])), list(reversed(tags)))
        for selection in selections:
            targets = members(selection)
            outer = targets or (admitted[:1] if not preparing else [])
            output = path / f"{label}-output-{len(targets)}.json"
            invocation = {"environment": environment, "resources": resources, "identity": f"{owner}/run",
                          "parameters": parameters | {"members": len(outer), "input_tokens": len(outer)},
                          "work": sample | {"members": outer, "prebuilt_members": targets},
                          "storage": storage, "pools": {} if preparing else {"local": "local"},
                          "action": entry["action"], "condition": entry["condition"]}
            write_json(call, invocation | {"domain": projection["domain"]})
            if size == 1:
                answer = path / f"{label}-{len(targets)}-answer.json"
                runner.run_model("query-template", answer, library, call)
                status = "unmatched_conditions" if len(targets) == 2 else "covered"
                assert read_json(answer)["status"] == status
                if status == "unmatched_conditions":
                    result = subprocess.run([runner.binary, "instantiate", library, call, output], capture_output=True,
                                            timeout=4, check=False)
                    assert result.returncode == 1 and b"unmatched_conditions" in result.stderr and not output.exists()
                    continue
                if preparing and targets:
                    packed_row_regressions(runner, path, projection, addressed, call, read_json(answer))
            if preparing and size > 1 and len(targets) == 1:
                packed_row_coverage(runner, path, projection, call)
            runner.run_model("instantiate", output, library, call)
            graph = read_json(output)
            assert len(graph["work"]) == len(targets)
            if not targets:
                assert not graph["edges"]
            else:
                order = {edge["source"]: edge["target"] for edge in graph["edges"] if edge["kind"] == "order"}
                for piece in graph["work"]:
                    order[piece["start"]] = piece["finish"]
                intervals = [(piece["start"], piece["finish"]) for piece in graph["work"]]
                cursor, sequence = 0, []
                while cursor != 1:
                    cursor = order[cursor]
                    sequence.append(cursor)
                assert sequence[-1] == 1 and all(
                    sequence.index(left[1]) < sequence.index(right[0]) for left, right in pairwise(intervals)
                )
            reductions = graph["scopes"][0]["work"]["map_reductions"]
            assert reductions == dict(count=len(targets), sum=len(targets), min=1 if targets else None,
                                      max=1 if targets else None, all=True, any=bool(targets))
            expanded = [node for node in graph["scopes"] if node["role"] == "prebuilt_member"]
            for node, member in zip(expanded, targets, strict=True):
                if not preparing:
                    [access] = node["slot_accesses"]
                    assert access["requests"] == [member["id"]]
                    assert access["access"] == ("write" if member["branch"] else "read")
            if owner == "prebuilt_commit":
                results = graph["scopes"][0]["work"]["map_results"]
                assert results["accepted_token"] == [member["branch"] == 1 for member in targets]
                assert results["aborted_grammar"] == [member["branch"] == 2 for member in targets]
            if preparing:
                rows = [node for node in graph["scopes"] if node["role"] == "row_copy"]
                assert len(rows) == len(targets) and all(node["row_call"]["packing_depth"] == 2 for node in rows)
        if size == 1:
            return
        if owner == "prebuilt_commit":
            inputs = {"domain": projection["domain"], **invocation}
            for name, value in (("missing", None), ("wrong-type", {}), ("outer-type", {})):
                invalid = dict(invocation["work"])
                if name == "missing":
                    del invalid["prebuilt_members"]
                elif name == "outer-type":
                    invalid["members"] = value
                else:
                    invalid["prebuilt_members"] = value
                write_json(call, inputs | {"work": invalid})
                for operation in ("query-template", "instantiate"):
                    target = path / f"{operation}-{name}.json"
                    rejected = subprocess.run([runner.binary, operation, library, call, target], text=True,
                                              capture_output=True, timeout=4, check=False)
                    assert rejected.returncode == 1 and not target.exists()
                    diagnostic = decode_json(rejected.stderr)
                    pointer = "/work/members" if name == "outer-type" else "/work/prebuilt_members"
                    assert (diagnostic["code"], diagnostic["pointer"]) == ("invalid_value", pointer)
            for name, selected in (("same", tags), ("swapped", [tags[1], tags[0], *tags[2:]])):
                write_json(call, inputs | {"work": sample | {"prebuilt_members": members(selected)}})
                answer = path / f"member-observation-{name}.json"
                runner.run_model("query-template", answer, library, call)
                report = read_json(answer)
                assert report["status"] == "covered" and ("observation" in report) == (name == "same")
            costs = Path(__file__).with_name("stage2_legacy_cost.json")
            gap = serving_cost_gap(build, path / "member-interval", environment, projection, {
                "action": entry["action"], "condition": entry["condition"], "parameters": parameters, "work": sample,
            }, costs)
            assert gap["scope"] == "prebuilt_member" and gap["interval"] == 0
        cases = addressed["bindings"]["member_interfaces"][addressed["entry_index"][0]]
        empty, full = (addressed["objects"]["interfaces"][row["interface_id"]] for row in cases)
        endpoints = ({"name": "call.enter", "direction": "input"}, {"name": "call.return", "direction": "output"})
        assert {"from_boundary": endpoints[0], "to_boundary": endpoints[1]} in full["causality"]
        assert not empty["causality"]
        assert any({row["port"]["name"], row["target_port"]["name"]} == {item["name"] for item in endpoints}
                   for row in empty["boundary_aliases"])
        if preparing:
            fixture_graph = read_json(source)
            for node in fixture_graph["scopes"]:
                if node["role"] == "row_copy":
                    node["guards"] = [["le", "elements", 1]]
            write_json(source, fixture_graph)
            revised = path / "prebuilt-readdressed.json"
            runner.run_model("compile-templates", revised, source)
            assert read_json(revised)["entry_index"] != addressed["entry_index"]
            assert read_json(revised)["objects"]["frames"] != addressed["objects"]["frames"]
            widened = [admitted[0] | {"new_tokens": 2}]
            write_json(call, {"domain": projection["domain"], "action": entry["action"],
                              "condition": entry["condition"],
                              "parameters": parameters | {"members": 1, "input_tokens": 2},
                              "work": sample | {"members": widened, "prebuilt_members": widened}})
            answer = path / "prebuilt-child-guard.json"
            runner.run_model("query-template", answer, revised, call)
            assert read_json(answer)["status"] == "unmatched_conditions"
            fixture_graph["scopes"][1]["parameters"]["new_tokens"] = 1
            prototypes = [node for node in fixture_graph["scopes"] if node["role"] == "prebuilt_member"]
            for index, node in enumerate(prototypes):
                node["parameters"]["width"] = 2 if index else 1
                node["arguments"]["width"] = ["mul", 2, "new_tokens"] if index else "new_tokens"
            write_json(source, fixture_graph)
            rejected_fold = subprocess.run(
                [runner.binary, "compile-templates", source, path / "different-member-arguments.json"],
                capture_output=True, text=True, timeout=4, check=False,
            )
            assert rejected_fold.returncode == 1
            assert decode_json(rejected_fold.stderr)["code"] == "unproven_template"

    owners = ("prebuilt_prepare", "prebuilt_commit", "prebuilt_result")
    trials = [(owner, 4) for owner in owners] + [(owner, 1) for owner in owners[:2]]
    with ThreadPoolExecutor(max_workers=3) as workers:
        results = []
        for index, (owner, size) in enumerate(trials):
            directory = path / str(index)
            directory.mkdir()
            results.append(workers.submit(trial, directory, owner, size))
        for result in results:
            result.result()


def packed_row_regressions(runner: FixtureCommands, path: Path, projection: dict, addressed: dict,
                          call: Path, good_answer: dict) -> None:
    wrong = deepcopy(projection)
    [entry] = wrong["entries"]
    root_id = entry["frame"]["definition"]
    [member_frame] = entry["frame"]["children"]
    member_id = member_frame["definition"]
    [row] = wrong["definitions"][member_id]["children"]
    row["arguments"]["elements"] = ["add", "new_tokens", 1]
    entry["observations"] = []
    legacy, output = path / "row-legacy.json", path / "row-regression.json"
    write_json(legacy, wrong)
    diagnostics = []
    for operation in ("query-template", "instantiate"):
        process = subprocess.run([runner.binary, operation, legacy, call, output], capture_output=True, check=False,
                                 close_fds=False, timeout=4)
        assert process.returncode == 1 and not output.exists()
        diagnostics.append(decode_json(process.stderr))
    assert diagnostics[0] == diagnostics[1]
    assert diagnostics[0]["code"] == "invalid_value"
    assert diagnostics[0]["detail"] == "row call does not own the declared member and destination slice"

    wrong["definitions"].extend([projection["definitions"][root_id], projection["definitions"][member_id]])
    sibling = deepcopy(projection["entries"][0])
    sibling["frame"]["definition"] = len(wrong["definitions"]) - 2
    sibling["frame"]["children"][0]["definition"] = len(wrong["definitions"]) - 1
    wrong["entries"].append(sibling)
    write_json(legacy, wrong)
    runner.run_model("query-template", output, legacy, call)
    answer = read_json(output)
    assert (answer["status"], answer["interface_id"]) == ("covered", good_answer["interface_id"])
    graph = path / "row-regression-graph.json"
    runner.run_model("instantiate", graph, legacy, call)
    [copied] = [scope for scope in read_json(graph)["scopes"] if scope["role"] == "row_copy"]
    assert copied["parameters"]["elements"] == 1

    shards = path / "causality"
    shard = TemplateCatalog.write_shard(shards, "body.json", projection)
    catalog = TemplateCatalog(shards, {"observations": {}, "bindings": []})
    for malformed in ([0], [0, 1, 567]):
        wrong = deepcopy(projection)
        causal = wrong["definitions"][member_id]["children"][0]["contract"]["causality"]
        causal.append(malformed)
        pointer = f"/definitions/{member_id}/children/0/contract/causality/{len(causal) - 1}"
        contract_error(lambda wrong=wrong: template_projection(wrong), ErrorCode.INVALID_VALUE, pointer)
        wrong_addressed = addressed | {"bindings": addressed["bindings"] | {"legacy_projection": wrong}}
        contract_error(lambda wrong_addressed=wrong_addressed: template_projection(wrong_addressed),
                       ErrorCode.INVALID_VALUE, "/bindings/legacy_projection" + pointer)
        wrong["definitions"] = [definition | {"id": index} for index, definition in enumerate(wrong["definitions"])]
        write_json(shards / shard.body, {key: wrong[key] for key in ("definitions", "entries", "implementations")})
        contract_error(lambda: catalog.read_shard(shard), ErrorCode.INVALID_VALUE, pointer)

        object_slots = deepcopy(addressed)
        definitions = object_slots["objects"]["definitions"]
        address = next(key for key, body in definitions.items()
                       if body["child_slots"] and "member" in body["child_slots"][0])
        definitions[address]["child_slots"][0]["contract"]["causality"] = [malformed]
        pointer = f"/objects/definitions/{address}/child_slots/0/contract/causality/0"
        contract_error(lambda object_slots=object_slots: template_projection(object_slots),
                       ErrorCode.INVALID_VALUE, pointer)
        if malformed == [0]:
            projected = object_slots["bindings"]["legacy_projection"]
            projected["entries"][0]["frame"]["definition"] = len(projected["definitions"])
            contract_error(lambda object_slots=object_slots: template_projection(object_slots),
                           ErrorCode.INVALID_VALUE, pointer)


def packed_row_coverage(runner: FixtureCommands, path: Path, projection: dict, call: Path) -> None:
    root_id = projection["entries"][0]["frame"]["definition"]
    legacy, paired = path / "coverage-library.json", path / "coverage-with-sibling.json"
    wrong = deepcopy(projection)
    wrong["entries"][0]["observations"] = []
    wrong["definitions"][root_id]["map_members"]["input"] = "prebuilt_members"
    write_json(legacy, wrong)

    sibling = deepcopy(wrong["entries"][0])
    sibling["frame"]["definition"] = len(wrong["definitions"])
    good = deepcopy(projection["definitions"][root_id])
    good["map_members"]["input"] = "members"
    wrong["definitions"].append(good)
    wrong["entries"].append(sibling)
    write_json(paired, wrong)
    reversed_pair = path / "coverage-with-sibling-first.json"
    write_json(reversed_pair, wrong | {"entries": list(reversed(wrong["entries"]))})

    demand = read_json(call)
    [first] = demand["work"]["members"]
    second = first | {"id": first["id"] + "-second"}
    parameters = demand["parameters"] | {"members": 2, "input_tokens": 2}

    for kind, emitted, detail in (
        ("duplicate", [first, first], "row call does not own the declared member and destination slice"),
        ("missing", [first], "packed output has a member without a row writer"),
        ("zero", [], "packed output has a member without a row writer"),
    ):
        work = demand["work"] | {"members": [first, second], "prebuilt_members": emitted}
        probe = path / f"{kind}-call.json"
        write_json(probe, demand | {"work": work, "parameters": parameters})
        failures = []
        for operation in ("query-template", "instantiate"):
            failed = subprocess.run([runner.binary, operation, legacy, probe, path / f"invalid-{kind}.json"],
                                    capture_output=True, check=False, close_fds=False, timeout=4)
            assert failed.returncode == 1, (operation, failed.stdout, failed.stderr)
            failures.append(decode_json(failed.stderr))
        assert failures[0] == failures[1] == {"code": "invalid_value", "pointer": "", "detail": detail}

        libraries = (paired, reversed_pair) if kind == "zero" else (paired,)
        for order, library in enumerate(libraries):
            output, graph = path / f"{kind}-{order}-answer.json", path / f"{kind}-{order}-graph.json"
            runner.run_model("query-template", output, library, probe)
            assert read_json(output)["status"] == "covered"
            runner.run_model("instantiate", graph, library, probe)
            assert sum(scope["role"] == "row_copy" for scope in read_json(graph)["scopes"]) == 2


def legacy_cost(build, path):
    fixture = fixture_observation
    facts = fixture()
    first = facts["spans"][0]
    first.update(end=3, work_point={"operation": "first", "dtype": "uint8", "shape": []})
    facts["spans"].extend([first | {"id": 1, "begin": 3, "end": 6},
                          first | {"id": 2, "begin": 6, "end": 10,
                                   "work_point": {"operation": "second", "dtype": "uint8", "shape": []}}])
    facts["scopes"][1]["ports"][-1]["at"]["span"] = 2
    runner = FixtureCommands(build / "prologue", 5)
    observation, graph, identities, points, output = (path / f"legacy-{name}.json" for name in (
        "observation", "graph", "identities", "points", "costs",
    ))
    costs = Path(__file__).with_name("stage2_legacy_cost.json")
    assert sha256(costs.read_bytes()).hexdigest() == "3bb88540844a0eed72bd9dc97e75daa71a444005146049371a671a624ad77b3e"
    write_json(observation, facts)
    runner.run_model("project", graph, observation)
    runner.run_model("compile-templates", identities, graph)
    current = template_projection(read_json(identities))
    [expected] = read_json(costs)["domains"]
    definitions = [body for body in current["definitions"] if body["work"]]
    assert current["domain"] == expected["domain"] and definitions == expected["definitions"]
    write_json(points, [dict(domain=current["domain"], definitions=definitions, points=[
        [0, interval, {"phase": "", "axes": {}}] for interval in (0, 1)
    ])])
    runner.run_model("cost-points", output, points, costs)
    assert read_json(output) == [[["covered", 20], ["covered", 17]]]
    requirements = CostRequirements()
    symbolic_repeat = deepcopy(definitions[0])
    symbolic_repeat["work"][0].pop("repeat_count", None)
    symbolic_repeat["work"][0]["repeat"] = ["add", 1, 1]
    unsampled = requirements.gap("symbolic", {"domain": current["domain"], "definition": symbolic_repeat,
                                "legacy_origin": False, "interval": 0, "work": "host",
                                "features": {"phase": "", "axes": {}}})
    symbolic_map = deepcopy(definitions[0])
    symbolic_map["empty_members_no_effects"] = True
    symbolic_map["map_members"] = {"input": "members", "member_slot": "row", "index_slot": "i",
                                   "body": [{"child_slot": None, "guard": 0, "results": {}}],
                                   "results": {}, "reductions": {}}
    mapped = requirements.gap("mapped", {"domain": current["domain"], "definition": symbolic_map,
                              "legacy_origin": False, "interval": 0, "work": "host",
                              "features": {"phase": "", "axes": {}}})
    estimates = requirements.query(runner, [expected], path, nullcontext, None)
    assert estimates[unsampled] == estimates[mapped] == ["unseen_work", None]
    for name, definition in (("repeat", symbolic_repeat), ("map", symbolic_map)):
        candidate = deepcopy(current)
        [entry] = candidate["entries"]
        candidate["definitions"][entry["frame"]["definition"]] = definition
        work = facts["scopes"][1]["work"] | {"members": [{"id": "request", "new_tokens": 1, "context_tokens": 0}]}
        if name == "map":
            definition["map_members"]["body"][0]["guard"] = 1
        invocation = {"action": entry["action"], "condition": entry["condition"], "work": work, "parameters": {}}
        gap = serving_cost_gap(build, path / name, facts["environment"], candidate, invocation, costs)
        assert gap["site"] == entry["frame"]["site"] and gap["definition"] == definition


def serving_cost_gap(build, path, environment, projection, action, costs):
    path.mkdir()
    runner = FixtureCommands(build / "prologue", 5)
    header = {key: projection[key] for key in ("domain", "local_domain", "resources")}
    TemplateCatalog.write_shard(path, "0.json", projection)
    task, output, endpoint = path / "task.json", path / "served.json", path / "control.sock"
    write_json(task, {"template_sources": [header], "instances": [{
        "id": "instance", "mode": "none", "expert_routes": [],
        "settings": {"max_running_requests": 1, "max_total_tokens": 4, "page_size": 1,
                     "max_prefill_tokens": 4, "prefill_chunk_tokens": 0},
        "participants": [{"id": "instance/0", "template": 0, "rank": 0, "environment": environment}],
        "control": {"mixed_batches": False, "disable_radix_cache": True,
                    "moe_a2a_backend": "none", "deepep_mode": "none"},
    }], "workload": {"prefixes": {}, "requests": [
        {"id": "request", "arrival_ns": 0, "prompt_tokens": 1, "output_tokens": 1},
    ]}})
    with TemporaryDirectory(prefix="plg-") as scratch:
        endpoint = Path(scratch) / "worker.sock"
        with rank_program([action | {"outputs": []}]) as program, broker(endpoint, program):
            with resident(runner.binary) as (client, *_):
                try:
                    simulate_resident(client, simulate_input(task, path, endpoint,
                        {"mode": "modeled", "performance_path": str(costs)}, outputs={"result_path": str(output)}))
                except ContractError as failure:
                    assert failure.code.value == "unmodeled" and failure.pointer == "/basis/performance_path"
                    gap = decode_json(str(failure))
                else:
                    raise AssertionError("unmodeled runtime work was accepted")
    assert not output.exists()
    assert gap["status"] == "unseen_work" and gap["legacy_origin"] is False
    requirements = CostRequirements()
    point = requirements.gap("runtime", gap)
    estimates = requirements.query(runner, read_json(costs)["domains"], path, nullcontext, None)
    assert estimates[point] == ["unseen_work", None]
    return gap


def delegated_observation(facts, access="read"):
    facts["environment"]["pool_generations"] = {"request-pool": 3}
    [lane] = facts["resources"]
    lane = {key: lane[key] for key in ("kind", "role", "serial", "rank", "identity")}
    caller = facts["scopes"][1]
    caller["work"]["request-slot"] = ["request"]
    caller["bindings"]["condition"] = {"probe": "delegation"}
    for identity, permission in ((2, "read"), (3, access)):
        begin, end, span = (identity - 1) * 10, identity * 10, identity - 1
        slot = {"owner_scope": identity, "state_domain": "request-pool", "slot_name": "slot:token",
                "permissions": ["read", "write"]}
        slot["permissions"] = [permission]
        grant = slot | {"owner_scope": 0}
        certificate = {
            "source_resources": [lane], "target_resources": [lane], "pool_generations": {"request-pool": 3},
            "state_permissions": [{"grant": grant, "source_delegable": ["read", "write"],
                                   "target_grant": ["read", "write"]}],
            "communication": None,
        }
        ports = [port | {"at": {"span": span, "order": order}}
                 for port, order in zip(caller["ports"], (begin, end), strict=True)]
        effects = [] if identity == 2 else [
            {"space": "slot", "pool": "request-pool", "field": "token", "access": access, "members": "request-slot",
             "requests": ["request"], "start": ports[0]["at"], "finish": ports[1]["at"]}
        ]
        facts["scopes"].append(caller | {
            "id": identity, "parent": identity - 1, "role": "member", "site": f"member-{identity}",
            "ports": ports, "state_slots": [slot], "slot_accesses": effects, "bindings": {"rebinding": certificate},
        })
        facts["spans"].append({"id": span, "scope": identity, "resource": 0,
                               "kind": "host", "begin": begin, "end": end})
    return facts


def slot_observation(facts, permission, *, effect=False):
    caller = facts["scopes"][1]
    caller["state_slots"] = [{"owner_scope": 1, "state_domain": "request-pool", "slot_name": "slot:token",
                             "permissions": [permission]}]
    if effect:
        caller["work"]["request-slot"] = ["request"]
        caller["slot_accesses"] = [{"space": "slot", "pool": "request-pool", "field": "token",
                                    "access": permission, "members": "request-slot", "requests": ["request"],
                                    "start": caller["ports"][0]["at"], "finish": caller["ports"][1]["at"]}]
    return facts


def verify_delegated_cli(runner, path, facts):
    names = ("delegated-source", "delegated-graph", "delegated-library", "delegated-call", "delegated-result")
    source, graph, library, call, result = (path / f"{name}.json" for name in names)
    write_json(source, facts)
    runner.run_model("project", graph, source)
    runner.run_model("compile-templates", library, graph)
    projection = template_projection(read_json(library))
    [entry] = projection["entries"]
    request = {"environment": facts["environment"], "resources": projection["resources"], "identity": "delegated/run",
               "parameters": {}, "work": facts["scopes"][1]["work"], "storage": {},
               "pools": {"request-pool": "request-pool"}, "action": entry["action"], "condition": entry["condition"]}
    write_json(call, request)
    runner.run_model("instantiate", result, library, call)
    [access] = read_json(result)["scopes"][-1]["slot_accesses"]
    assert access["access"] == "read"
    sources, linked = path / "delegated-link.json", path / "delegated-linked"
    write_json(sources, [str(library)])
    runner.run_model("link-templates", linked, sources)
    assert (linked / "0.json").exists()
    empty = path / "empty-template.json"
    definition = {key: [] for key in (
        "parameters", "fixed", "resources", "events", "imports", "exports", "work", "edges", "ports",
        "children", "kv_accesses", "slot_accesses",
    )} | {"role": "output_skip", "implementation": "fixture"}
    frame = {"definition": 0, "site": "fixture", "guard": {"branches": [], "extents": 1},
             "bindings": {}, "constants": {}, "resources": [], "state": {"kv": [], "slots": []},
             "tensors": [], "children": []}
    write_json(empty, {"domain": projection["domain"], "local_domain": projection["local_domain"],
                       "resources": [], "definitions": [definition], "implementations": [],
                       "entries": [{"action": "output_skip", "condition": {}, "frame": frame, "observations": []}]})
    for filenames, code, pointer in (
        ([empty], "invalid_value", "/resources"),
        ([library, library], "conflict", "/resources/0/rank"),
    ):
        write_json(sources, list(map(str, filenames)))
        output = path / "rejected-linked"
        process = subprocess.run([runner.binary, "link-templates", sources, output], capture_output=True,
                                 timeout=4, check=False)
        diagnostic = decode_json(process.stderr)
        assert process.returncode == 1 and (diagnostic["code"], diagnostic["pointer"]) == (code, pointer), diagnostic
        assert not output.exists()

    def deny(operation, destination, *inputs):
        process = subprocess.run([runner.binary, operation, *inputs, destination], text=True,
                                 capture_output=True, timeout=4, check=False)
        assert process.returncode and decode_json(process.stderr)["code"] == "unauthorized_rebinding", process.stderr
        assert not destination.exists()

    environment = facts["environment"] | {"pool_generations": {"request-pool": 4}}
    write_json(call, request | {"environment": environment})
    deny("instantiate", path / "stale-generation.json", library, call)
    write_json(call, request)
    for mismatch in ("write", "1A", "1B", "1C", "1D", "omission", "aliases", "generation",
                     "members", "role", "direction"):
        candidate = deepcopy(projection)
        root = candidate["entries"][0]["frame"]
        [middle] = root["children"]
        [leaf] = middle["children"]
        certificate = leaf["rebinding"]
        definition = candidate["definitions"][leaf["definition"]]
        if mismatch in {"write", "1A", "1B", "1C", "omission"}:
            certificate["state_permissions"][0]["grant"]["permissions"] = ["write"]
            leaf["state_slots"][0]["permissions"] = ["write"]
            definition["slot_accesses"][0]["access"] = "write"
            if mismatch in {"1A", "1B", "omission"}:
                middle["rebinding"]["state_permissions"] = []
                middle["state_slots"] = []
            if mismatch == "1A":
                del leaf["rebinding"]
            if mismatch in {"1C", "omission"}:
                root["state_slots"] = [leaf["state_slots"][0] | {"permissions": ["read"]}]
                root["pool_generations"] = {"request-pool": 3}
            if mismatch == "1C":
                middle["state_slots"][0]["permissions"] = ["read", "write"]
                middle["rebinding"]["state_permissions"][0]["grant"]["permissions"] = ["read", "write"]
        elif mismatch == "1D":
            del leaf["rebinding"]
            leaf["state_slots"][0]["permissions"] = ["read", "write"]
        elif mismatch == "aliases":
            lane = certificate["source_resources"][0]
            certificate["source_resources"].append(lane | {"identity": "another"})
            certificate["target_resources"].append(certificate["target_resources"][0])
            leaf["resources"].append(0)
            definition["resources"].append(definition["resources"][0])
        elif mismatch == "generation":
            leaf["pool_generations"]["request-pool"] += 1
        else:
            group = {"channel": "transfer", "operation": "transfer", "members": [0, 1],
                     "required": [0, 1], "rank": 0, "order": 0}
            binding = {"participant_role": "sender", "direction": "send"}
            leaf["communication"] = group
            leaf["bindings"] = binding
            certificate["communication"] = group | binding | {"ports": []}
            if mismatch == "members":
                leaf["communication"] = group | {"members": [0, 2], "required": [0, 2]}
            else:
                name = "participant_role" if mismatch == "role" else "direction"
                leaf["bindings"] = binding | {name: "receive"}
        bad = path / f"bad-delegation-{mismatch}.json"
        write_json(bad, candidate)
        write_json(sources, [str(bad)])
        deny("link-templates", path / f"bad-linked-{mismatch}", sources)
        deny("instantiate", path / f"bad-instance-{mismatch}.json", bad, call)
    return entry


def recorded_increment(path, runner, origin, queries, products):
    rule = "stage2-fixture"
    qualifier = SimpleNamespace(template_resources=lambda observation: observation["resources"])
    pairs = [(name, content_id(DigestDomain.WORK, question)) for name, question in queries.items()]
    receipt = {"queries": [key for _, key in pairs], "rule": rule,
               "answers": [{"status": "qualified", "asset": name} for name, _ in pairs],
               "assets": {name: content_id(DigestDomain.BUILD_STEP, product) for name, product in products.items()}}
    session = path / "session"
    for name, product in products.items():
        write_json(session / name, product)
    recording = SimpleNamespace(attempt_id=origin, session=session, receipt=receipt,
                                inputs={"deployment": {"acquisition_mode": "cpu-fixture"},
                                        "physical_devices": {}, "image": "cpu"})
    return LocalLibraryIncrement(recording, list(queries.values()), qualifier, runner, None)


def publication(build: Path, path: Path, workers: ThreadPoolExecutor, cli: Future[ModuleType]) -> None:
    fixture = fixture_observation
    runner = FixtureCommands(build / "prologue", 8)
    source, graph, library = (path / name for name in ("observation.json", "graph.json", "library.json"))
    stage = "stage2-observation"
    rule = "stage2-fixture"
    observed = slot_observation(fixture(), "read")
    facts = observed | {"native_recordings": [stage], "acquisition_rule": rule}
    write_json(source, observed)
    runner.run_model("project", graph, source)
    runner.run_model("compile-templates", library, graph)
    document = read_json(library)
    projection = template_projection(document)
    [entry] = projection["entries"]
    contract_error(lambda: template_projection({"entries": [{"action": "output_skip"}]}),
                   ErrorCode.INVALID_VALUE, "/domain")
    malformed = deepcopy(document)
    address, frame = next(iter(malformed["objects"]["frames"].items()))
    del frame["definition_id"]
    readdressed = content_id(DigestDomain.TEMPLATE_FRAME, frame)
    malformed["objects"]["frames"][readdressed] = malformed["objects"]["frames"].pop(address)
    contract_error(lambda: template_projection(malformed), ErrorCode.INVALID_VALUE,
                   f"/objects/frames/{readdressed}/definition_id")
    invocation = {"domain": projection["domain"], "action": entry["action"], "condition": entry["condition"],
                  "parameters": {}, "work": facts["scopes"][1]["work"]}
    delegated = path / "delegated"
    delegated.mkdir()
    authority = workers.submit(delegated_publication, build, delegated, invocation, rule)
    archives = path / "archives"
    archives.mkdir()
    archived = workers.submit(publication_formats, build, archives, library, projection, document)
    query, answer, linked = (path / name for name in ("query.json", "answer.json", "linked"))
    write_json(query, invocation)
    runner.run_model("query-template", answer, library, query)
    assert read_json(answer)["status"] == "covered"
    write_json(path / "missing-query.json", invocation | {"action": "signal_wait"})
    runner.run_model("query-template", path / "missing-answer.json", library, path / "missing-query.json")
    assert missing_root(read_json(path / "missing-answer.json"))
    call = invocation | {"environment": facts["environment"], "resources": projection["resources"],
                         "identity": "stage2/run", "storage": {}, "pools": {"request-pool": "request-pool"}}
    write_json(path / "call.json", call)
    invalid_dir = path / "negatives"
    invalid_dir.mkdir()
    malformed = workers.submit(
        publication_negatives, build, invalid_dir, document, projection, query, path / "call.json",
    )
    runner.run_model("instantiate", path / "instance.json", library, path / "call.json")
    assert len(read_json(path / "instance.json")["work"]) == 1
    write_json(path / "link-input.json", [str(library)])
    runner.run_model("link-templates", linked, path / "link-input.json")
    linked_document = read_json(linked / "0.json")
    assert linked_document == document
    structure = {"status": "missing_worker_binding", **invocation}
    cost = {"work": "host", "purpose": "exercise cost validation failure"}
    store = LibraryStore(path / "store")


    initialization = facts | {"initial_state": {}, "capacity": {}, "configured_settings": {}}
    initial = recorded_increment(path, runner, stage, {"one.json": structure}, {"one.json": initialization})
    empty = store.open()
    before = store.publish(initial, expected=empty)
    assert before.identity
    def inspect(root):
        with redirect_stdout(io.StringIO()) as result:
            cli.result().main(["library", "inspect", "--libraries", str(root)])
        return decode_json(result.getvalue())

    assert inspect(store.root)["template_count"] == 1
    [immutable] = list((before.catalog.parent / "definitions").glob("*.json"))
    before_asset = immutable.read_bytes(), immutable.stat().st_ino
    current = (store.root / "current.json").read_bytes()
    incoming = "stage2-candidate"
    additional = fixture() | {"native_recordings": [incoming], "acquisition_rule": rule}
    additional["scopes"][1]["bindings"]["condition"] = {"probe": "additional"}
    condition = entry["condition"] | {"probe": "additional"}
    request = {"status": "no_declared_candidates", **invocation, "condition": condition}
    costs = {"native_recordings": [incoming], "acquisition_rule": rule, "samples": []}
    failing = recorded_increment(path, runner, incoming, {"two.json": request, "cost.json": cost},
                        {"two.json": additional, "cost.json": costs})
    with patch.object(failing, "apply") as apply:
        assert store.publish(failing, expected=empty).identity == before.identity
        apply.assert_not_called()
    real_costs = failing.costs

    def cost_step(directory, *arguments):
        staged = read_json(directory.parent / "templates/index.json")
        [binding] = staged["bindings"]
        assert binding["sources"] == [incoming]
        [compiled] = binding["compiled"]
        imported = read_json(directory.parent / "templates" / compiled["manifest"])
        [receipt] = imported["import_receipts"]
        assert receipt["imported_entry_id"] in imported["objects"]["entries"]
        same_asset = directory.parent / "templates/definitions" / immutable.name
        assert before_asset == (same_asset.read_bytes(), same_asset.stat().st_ino)
        real_costs(directory, *arguments)

    with patch.object(failing, "costs", side_effect=cost_step) as cost_call:
        try:
            store.publish(failing, expected=before)
        except (ValueError, KeyError):
            pass
        else:
            raise AssertionError("malformed cost product was published")
        cost_call.assert_called_once()
    assert store.open().identity == before.identity and current == (store.root / "current.json").read_bytes()
    assert before_asset == (immutable.read_bytes(), immutable.stat().st_ino)
    assert list((store.root / "releases").iterdir()) == [before.directory]

    authority.result()
    archived.result()
    malformed.result()
    assert (store.root / "current.json").read_bytes() == current
    assert before_asset == (immutable.read_bytes(), immutable.stat().st_ino)
    assert list((store.root / "releases").iterdir()) == [before.directory]


def publication_negatives(build: Path, path: Path, document: dict, projection: dict,
                          query: Path, call_file: Path) -> None:
    runner = FixtureCommands(build / "prologue", 8)
    facts = fixture_observation()
    [entry] = projection["entries"]
    invalid = path / "invalid-frame.json"
    bad_sources, local_actions = path / "invalid-sources.json", path / "local-actions.json"
    write_json(bad_sources, [str(invalid)])
    write_json(local_actions, {"environment": facts["environment"], "actions": []})
    for field in ("site", "repeat_count"):
        modified = deepcopy(document)
        legacy = modified["bindings"]["legacy_projection"]
        if field == "site":
            legacy["entries"][0]["frame"]["site"] = "mutated"
        else:
            legacy["definitions"][0]["work"][0]["repeat_count"] = 7
        modified["bindings"]["projection_digest"] = content_id(DigestDomain.SHARED, legacy)
        rejected(template_projection, modified)
        write_json(invalid, modified)
        for argv in ([runner.binary, "query-template", invalid, query],
                     [build / "prologue_local_graphs", "expand", bad_sources, local_actions]):
            process = subprocess.run([*argv, path / "invalid-output.json"], capture_output=True, text=True, timeout=4,
                                     check=False)
            assert process.returncode == 1 and decode_json(process.stderr)["pointer"] == "/objects"
    for name in ("boolean_definition", "boolean_resource", "boolean_guard", "outside", "overlap", "bindings", "receipt",
                 "receipt_target"):
        mutated = deepcopy(document)
        bindings = mutated["bindings"]
        legacy = bindings["legacy_projection"]
        first_frame = legacy["entries"][0]["frame"]
        if name == "boolean_definition":
            first_frame["definition"] = False
        elif name == "boolean_resource":
            first_frame["resources"][0] = False
        elif name == "boolean_guard":
            first_frame["guard"]["extents"] = True
        elif name == "outside":
            first_frame["resources"][0] = len(legacy["resources"])
        bindings["projection_digest"] = content_id(DigestDomain.SHARED, legacy)
        if name == "overlap":
            bindings["overlaps"] = [{"first": "bad", "second": "worse", "status": "equivalent"}]
        elif name == "bindings":
            del bindings["overlaps"]
        elif name == "receipt":
            mutated["import_receipts"] = [None]
        elif name == "receipt_target":
            fields = ("source_library_digest", "source_entry_id", "target_binding_id", "interface_id",
                      "certificate_digest", "imported_entry_id")
            mutated["import_receipts"] = [{"schema_version": 2} | dict.fromkeys(fields, "0" * 64)]
        rejected(template_projection, mutated)
        write_json(invalid, mutated)
        result = subprocess.run([runner.binary, "query-template", invalid, query, path / "invalid-query.json"],
                                capture_output=True, text=True, check=False, timeout=4)
        assert result.returncode == 1 and decode_json(result.stderr)["code"]
    unobserved = deepcopy(projection)
    unobserved["entries"][0]["observations"] = []
    unobserved["definitions"][entry["frame"]["definition"]]["empty_members_no_effects"] = True
    with_empty_flag = deepcopy(document)
    with_empty_flag["bindings"]["legacy_projection"] = unobserved
    with_empty_flag["bindings"]["projection_digest"] = content_id(DigestDomain.SHARED, unobserved)
    for candidate in (unobserved, with_empty_flag):
        write_json(invalid, candidate)
        result = subprocess.run([runner.binary, "query-template", invalid, query, path / "invalid-query.json"],
                                capture_output=True, text=True, check=False, timeout=4)
        assert result.returncode == 1 and decode_json(result.stderr)["pointer"] == "/empty_members_no_effects"
    for field in ("communication", "allocations", "state_slots", "pool_generations"):
        mutated = deepcopy(projection)
        mutated["entries"][0]["frame"][field] = None
        write_json(invalid, mutated)
        process = subprocess.run([runner.binary, "instantiate", invalid, call_file, path / "invalid.json"],
                                 capture_output=True, text=True, timeout=4, check=False)
        assert process.returncode == 1
        assert decode_json(process.stderr)["pointer"] == f"/entries/0/frame/{field}"

    modified = deepcopy(document)
    modified["sglang_contract_digest"] = "0" * 64
    write_json(invalid, modified)
    process = subprocess.run([build / "prologue_local_graphs", "expand", bad_sources, local_actions,
                              path / "untrusted.jsonl"], capture_output=True, text=True, timeout=4, check=False)
    assert process.returncode == 1
    assert decode_json(process.stderr)["pointer"] == "/sglang_contract_digest"

def publication_formats(build: Path, path: Path, library: Path, projection: dict, document: dict) -> None:
    runner = FixtureCommands(build / "prologue", 8)
    legacy = path / "legacy-shard.json"
    unsorted = projection | {"definitions": [dict(reversed(body.items())) for body in projection["definitions"]]}
    assert any(list(body) != sorted(body) for body in unsorted["definitions"])
    write_json(legacy, unsorted)
    sampling = path / "sampling.json"
    recipe = {"z": {"last": [1], "first": 2}, "a": True}
    write_json(sampling, recipe)
    deployment = {"acquisition_mode": "cpu-fixture"}
    bindings = [{"domain": projection["domain"], "workers": "fixture", "imports": []}]
    legacy_sources = {"fixture": (deployment, [(legacy, sampling), (legacy, None)])}
    archived = LibraryRelease.publish(path / "legacy-release", legacy_sources, bindings, None)
    assert archived.summarize()["template_count"] == 1
    addressed = LibraryRelease.publish(path / "v2-release", {"fixture": (deployment, [(library, None)] * 2)},
                                       bindings, None, model=runner)
    assert addressed.summarize()["template_count"] == 1
    [manifest] = (addressed.catalog.parent / "manifests").glob("*.json")
    frozen = path / "frozen"
    frozen_shard = TemplateCatalog.write_shard(frozen, "body.json", parse_as(JsonValue, document))
    catalog = TemplateCatalog(frozen, {"observations": {}, "bindings": []})
    assert frozen_shard.manifest
    assert (frozen / frozen_shard.manifest).read_bytes() == manifest.read_bytes()
    assert read_json(frozen / frozen_shard.body) == read_json(addressed.catalog.parent / "bodies/0/0.json")
    assert catalog.read_shard(frozen_shard)["entries"] == projection["entries"]
    assert catalog.read_manifest(frozen_shard.manifest) == document

    reused = archived.catalog.parent
    definitions_before = {file: file.read_bytes() for file in (reused / "definitions").glob("*.json")}
    assert definitions_before
    original = reused / "bodies/0/0.json"
    body_before = original.read_bytes()
    sample_before = original.with_name("0-sampling.json").read_bytes()
    for wire, sample in ((unsorted, recipe), (parse_as(JsonValue, unsorted), parse_as(JsonValue, recipe))):
        shard = TemplateCatalog.write_shard(reused, "bodies/0/0.json", wire, sampling=sample)
        assert shard.sampling and (reused / shard.sampling).read_bytes() == sample_before
        assert (reused / shard.body).read_bytes() == body_before
        assert {file: file.read_bytes() for file in (reused / "definitions").glob("*.json")} == definitions_before

    write_json(manifest, document | {"import_receipts": [None]})
    rejected(addressed.summarize)
    unregistered = deepcopy(projection)
    unregistered["entries"][0]["action"] = "not_registered"
    rejected(TemplateCatalog.write_shard, path / "bad-legacy", "0.json", unregistered)


def delegated_publication(build: Path, path: Path, invocation: dict, rule: str) -> None:
    fixture = fixture_observation
    runner = FixtureCommands(build / "prologue", 8)
    read_origin = "stage2-read-delegation"
    authorized = slot_observation(fixture(), "read", effect=True)
    authorized["scopes"][1]["bindings"]["condition"] = {"probe": "read-authority"}
    initialization = authorized | {"native_recordings": [read_origin], "acquisition_rule": rule,
                                   "initial_state": {}, "capacity": {}, "configured_settings": {}}
    read_store = LibraryStore(path / "read-store")
    initialized = invocation | {"status": "missing_worker_binding", "action": "initialize_workers"}
    reader = recorded_increment(path, runner, read_origin, {"read.json": initialized}, {"read.json": initialization})
    verified = read_store.publish(reader, expected=read_store.open())
    assert verified.identity
    [read_template] = verified.templates.select(invocation["domain"]).paths
    [grant] = template_projection(read_json(read_template))["entries"][0]["frame"]["state_slots"]
    assert grant["permissions"] == ["read"]
    read_state = (read_store.root / "current.json").read_bytes()
    read_assets = {asset: (asset.read_bytes(), asset.stat().st_ino)
                   for asset in (verified.catalog.parent / "definitions").glob("*.json")}
    rejection_origin = "stage2-write-laundering"
    denied = slot_observation(fixture(), "write", effect=True) | {
        "native_recordings": [rejection_origin], "acquisition_rule": rule,
    }
    question = invocation | {"status": "no_declared_candidates"}
    linked = []
    original_run = runner.run_model

    def assert_authorization_step(operation, destination, *inputs, **options):
        if operation != "import-templates":
            return original_run(operation, destination, *inputs, **options)
        for product in inputs:
            assert template_projection(read_json(product))["entries"]
        process = subprocess.run([runner.binary, operation, *inputs, destination], capture_output=True,
                                 text=True, timeout=4, check=False)
        diagnostic = decode_json(process.stderr)
        assert process.returncode == 1 and diagnostic["code"] == "unauthorized_rebinding"
        assert not destination.exists()
        linked.append(operation)
        raise ContractError(ErrorCode.UNAUTHORIZED_REBINDING, diagnostic["detail"], diagnostic["pointer"])

    try:
        unauthorized = recorded_increment(path, runner, rejection_origin, {"denied.json": question},
                                          {"denied.json": denied})
        with patch.object(runner, "run_model", side_effect=assert_authorization_step):
            read_store.publish(unauthorized, expected=verified)
    except ContractError as error:
        assert error.code == ErrorCode.UNAUTHORIZED_REBINDING and linked == ["import-templates"]
    else:
        raise AssertionError("write laundering was published")
    assert (read_store.root / "current.json").read_bytes() == read_state
    assert all((asset.read_bytes(), asset.stat().st_ino) == identity for asset, identity in read_assets.items())
    assert list((read_store.root / "releases").iterdir()) == [verified.directory]


def dual_worker_publication(build, path):
    fixture = fixture_observation
    runner = FixtureCommands(build / "prologue", 8)
    rule = "stage2-fixture"
    pair_root = path / "dual-workers"
    pair_root.mkdir()
    roles = {}
    workers = []
    for rank in range(2):
        worker = fixture()
        environment = worker["environment"]
        environment["parallel"].update(logical_pp=2, pp_rank=rank, rank=rank)
        worker["resources"][0]["rank"] = rank
        roles[str(rank)] = environment["worker_roles"]["0"] | {
            "representative": rank, "parallel": environment["parallel"],
        }
        environment["worker_roles"] = roles
        workers.append(worker | {"initial_state": {}, "capacity": {}, "configured_settings": {}})
    raw = TemplatePublication.compile(runner, pair_root, "worker", workers[0], lambda worker: worker["resources"])
    pair_domain = template_projection(raw)["domain"]
    pair_store = LibraryStore(pair_root / "store")
    origin = "dual-worker-initial"
    initial_product = {"native_recordings": [origin], "acquisition_rule": rule, "participants": workers}
    initialized = {"domain": pair_domain, "action": "initialize_workers", "status": "missing_worker_binding"}
    first = recorded_increment(path, runner, origin, {"pair.json": initialized}, {"pair.json": initial_product})
    readback = []
    run = runner.run_model

    def track(operation, output, *inputs, options=()):
        if operation == "query-template" and inputs[0].name == "readback.json":
            view = template_projection(read_json(inputs[0]))
            demand = read_json(inputs[1])
            assert demand["domain"] == view["domain"]
            readback.append(view["resources"][0]["rank"])
        run(operation, output, *inputs, options=options)

    with patch.object(runner, "run_model", side_effect=track):
        base = pair_store.publish(first)
    assert Counter(readback) == {0: 2, 1: 2}
    assert base.templates.select(pair_domain).worker_count == 2
    stable_pointer = (pair_store.root / "current.json").read_bytes()
    stable_assets = {asset: (asset.read_bytes(), asset.stat().st_ino)
                     for asset in base.directory.rglob("*.json")}
    incoming = "dual-worker-subsequent"
    for worker in workers:
        worker["scopes"][1]["bindings"]["condition"] = {"probe": "second release"}
    next_product = initial_product | {"native_recordings": [incoming]}
    pending = recorded_increment(path, runner, incoming, {"next-pair.json": initialized},
                                 {"next-pair.json": next_product})
    stage_shard = TemplateCatalog.write_shard
    staged = []

    def stop_second(directory, name, shard, **kwargs):
        if name.startswith("workers/"):
            if name.endswith("/1.json"):
                assert len(staged) == 1 and staged[0].is_file()
                raise ContractError(ErrorCode.IO, "second worker staging failed")
            staged.append(directory / name)
        return stage_shard(directory, name, shard, **kwargs)

    with patch.object(TemplateCatalog, "write_shard", side_effect=stop_second):
        try:
            pair_store.publish(pending, expected=base)
        except ContractError as error:
            assert error.code == ErrorCode.IO and len(staged) == 1
        else:
            raise AssertionError("partially staged dual-worker update became visible")
    assert (pair_store.root / "current.json").read_bytes() == stable_pointer
    assert list((pair_store.root / "releases").iterdir()) == [base.directory]
    assert all((asset.read_bytes(), asset.stat().st_ino) == identity for asset, identity in stable_assets.items())


if __name__ == "__main__":
    suite, path = sys.argv[1:]
    if suite == "sglang_contract":
        from prologue.integrations.frameworks.sglang.abi import native_callbacks as callbacks
        from prologue.integrations.frameworks.sglang.abi import native_patch
        from prologue.integrations.frameworks.sglang.abi import patch_4e155ecc as native
        from prologue.integrations.frameworks.sglang.abi.hooks import HookSpec, HookTable
        from prologue.integrations.frameworks.sglang.shared.calls import CallFrame, CallSegments
        from prologue.integrations.frameworks.sglang.shared.resources import CacheInputs
        from prologue.integrations.frameworks.sglang.shared.selection import AllocationABI, AllocationCapture
        from prologue.integrations.runtimes.pytorch.shared import gather_copy_predicate

    {"template_closure": template_suite, "sglang_contract": contract_suite}[suite](Path(path).resolve())
