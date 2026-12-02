# Stage 3 Wave 4 build receipt

Wave 4 was built on `refactor/clean-architecture` at `2ff6b63131c84cdf6a318b83c48b4ee3d605df93`, using the Wave 3 working tree as its baseline. Both offline Release builds and cleanroom audits passed. All six parallel CTest runs completed 7/7 within 2.0 s, and both CLI self-checks completed 7/7 within 5.0 s. Verification used zero accelerator card-seconds.

## Implementation

- `prologue serve --socket` uses credential-checked, length-prefixed Unix sockets. A poll reactor handles Management v2 handshakes and ownership while one job thread owns Worker turns, timeline state and publication. Owner cancellation captures PollMargins before revocation and produces one terminal response. Business output publication is claimed after the staged data is synced.
- Worker turns qualify calls by epoch and rank, coalesce replies, and preflight resource, transport and collective batches. Rank bootstrap uses both readiness phases. The Broker distinguishes waiting from quiescence and clears or retires the old world before acknowledging reset. Fork requires both Python and kernel single-thread checks.
- Resident simulation uses the typed graph and timing core. The modeled basis reports pricing diagnostics before timeline insertion, and the nominal basis charges one nanosecond per work occurrence. The structural handoff carries current operands, ordered member lengths and page geometry. Scheduler preparation uses current native state and independently qualified recipe inputs.
- `ResidentClient` demultiplexes responses by request ID. Host prediction aligns Docker UID/GID and stages zero-quota jobs on verified `/dev/shm` with the cached native binary. Structural acquisition retains independently qualified projections and reports a qualification gap when scheduler history would be needed.

## Wave 4 file inventory

Engine paths are relative to `src/engine/`.

| Area | Modified files | Added files |
| --- | --- | --- |
| Engine build and audit | `CMakeLists.txt`, `tests/header_audit.cmake` | |
| Contracts and adapter | `core/contracts/json.{hpp,cpp}`, `core/legacy/json_io.hpp`, `adapters/sglang/actions.{hpp,cpp}`, `core/templates/{instance.cpp,library.hpp,selection.cpp,selection.hpp}` | |
| Controller | `core/serving/controller/{control_peer.hpp,cpu_messages.hpp,cpu_messages.cpp,delivery.hpp,delivery.cpp,native.hpp,native.cpp}` | `core/serving/controller/{control_peer.cpp,worker_protocol.hpp,worker_protocol.cpp}` |
| Serving | `core/serving/{action_graphs.hpp,control.hpp,execution_inputs.hpp,execution_inputs.cpp,expand_action.cpp,service_times.hpp,service_times.cpp,session.hpp,session.cpp,sglang_session.hpp,sglang_session.cpp}`, `core/serving/execution/{communication.hpp,communication.cpp,timeline.hpp,timeline.cpp}`, `core/serving/resources/{kv_pool.hpp,slot_pool.hpp,service.hpp,service.cpp}` | |
| Native tools | `tools/{command_io.hpp,commands.cpp,execution_trace.hpp,publication.hpp,publication.cpp,serving.hpp,serving.cpp}` | `tools/job_protocol.{hpp,cpp}` |
| Test fixtures and suites | `tests/{stage1.py,stage2.py,stage_fixtures.py,stage3_timeline.cpp}` | `tests/{stage3.py,stage3_io_barrier.c}` |

Python paths are relative to `src/python/prologue/`.

| Area | Modified files |
| --- | --- |
| Common and worker entry | `common/{control_peer,diagnostic}.py`, `workers/control.py` |
| Host | `host/workflow/{prediction,exploration,targets,options}.py`, `host/runtime/{native,limits}.py`, `host/cli/{cli,self_check}.py`, `host/cli/commands/predict.py`, `host/acquisition/{replenishment,rules}.py` |
| SGLang | `integrations/frameworks/sglang/control/{broker,entry,flow,pd,pipeline_signals,scheduler,workers}.py`, `integrations/frameworks/sglang/shared/{batches,calls,metadata_calls,selection}.py`, `integrations/frameworks/sglang/acquisition/recipes/scheduler.py`, `integrations/frameworks/sglang/observation/scheduler_samples.py` |
| Runtime and verification | `integrations/runtimes/pytorch/control.py`, `verification/{autonomous/autonomous,structure/structure,core/envelope}.py` |

Modified example files were `example/coarse_graph/{run,holdout,matrix}.py`. Deleted files were `src/engine/core/legacy/{serving_io.cpp,context_values.hpp}` and `example/coarse_graph/{benchmark_speedup.py,benchmark_stage2.py}`. The legacy serving verb, stream transport, prediction process, session and peers were removed. The documentation addition is `build-receipt-w4.md`.

## Builds and audit

The images were `prologue-modeling:ubuntu24.04` and `prologue-sglang-env:ubuntu22.04`. Runs used `docker run --rm --runtime runc --network none --entrypoint /bin/bash -e PYTHONDONTWRITEBYTECODE=1 -v /home/prologue:/workspace -w /workspace`. Ubuntu 22.04 used the offline Wave 1 GCC 13.3.0 wrappers and sysroot under `/toolchain`, the workspace at `/toolchain/workspace`, writable tmpfs at `/toolchain/tmp`, and `/usr/local/python3.11.15/bin` first on its PATH.

The Release build directories were `build/engine-rel` and `build/engine-rel-py311`. Times are wall-clock seconds inside the containers.

| Gate | Python 3.12.3 | Python 3.11.15 |
| --- | ---: | ---: |
| `cmake --build "$B" -j 24` | 27.032 | 66.798 |
| `cmake --build "$B" --target stage1_header_check -j 24` | 0.052 | 0.051 |
| `prologue-cli self-check --build-dir "$B"` | 2.287 | 2.492 |

Both full builds ran the audit. Both explicit `stage1_header_check` invocations exited 0. The audit compiled **62 standalone headers and 56 cleanroom C++ sources**, covering all **34 headers and 27 C++ sources** under `core/serving/` and `tools/`. The audited scopes had zero `nlohmann`, `core/legacy/`, or `throw`/`try`/`catch` matches. Cleanroom compilation used GCC 13.3.0 with `-Werror -fstack-protector-strong -ftrivial-auto-var-init=zero`. The audit supplied `PROLOGUE_BUILD_ID="audit"` for standalone checks. GCC's transitive standard headers from `<thread>` were allowed in the daemon translation unit. The source scan checked direct `<format>` and `<print>` includes.

The CLI self-check used a temporary `prologue-cli` launcher that invoked `python3 -m prologue "$@"` with `PYTHONPATH=/workspace/src/python`. This calls the project's console-script `main` function.

## Parallel CTest

Each row is a run of `ctest --test-dir "$B" --output-on-failure --parallel 7` with assertions active. The default `PROLOGUE_PBT_SEED` was `0x535441474533`. Python 3.12.3 met the 1.65 s target, and Python 3.11.15 met the 2.0 s hard ceiling.

| Python | Seed | `stage1_codec_digest` | `stage1_graph_trace` | `stage1_native_runner` | `stage2_template_closure` | `stage2_sglang_contract` | `stage3_resident_jobs` | `stage3_timeline_and_gaps` | Result | Wall (s) |
| --- | --- | ---: | ---: | ---: | ---: | ---: | ---: | ---: | --- | ---: |
| 3.12.3 | Default | 1.29 | 1.44 | 1.35 | 1.54 | 1.43 | 0.91 | 1.09 | 7/7 | 1.548 |
| 3.12.3 | `0x33A1` | 1.22 | 1.43 | 1.33 | 1.57 | 1.35 | 0.92 | 1.11 | 7/7 | 1.580 |
| 3.12.3 | `0x33B2` | 1.21 | 1.45 | 1.33 | 1.53 | 1.45 | 0.89 | 1.09 | 7/7 | 1.540 |
| 3.11.15 | Default | 1.26 | 1.58 | 1.46 | 1.71 | 1.69 | 0.98 | 1.14 | 7/7 | 1.735 |
| 3.11.15 | `0x33A1` | 1.36 | 1.62 | 1.48 | 1.82 | 1.69 | 1.04 | 1.19 | 7/7 | 1.842 |
| 3.11.15 | `0x33B2` | 1.27 | 1.70 | 1.50 | 1.76 | 1.67 | 1.08 | 1.19 | 7/7 | 1.780 |

## Deterministic and seeded coverage

The resident vectors used framed socket peers and deterministic CPU rank programs. A test-only dynamic shim held the job thread at the pricing clock and staged-file fsync to exercise Management ownership during both phases. The vectors covered waiting Workers, owner cancellation and EOF, exact UTF-8 byte limits and constant overflow responses, old-epoch reset and dirty reset, non-root UID success and mismatched-UID rejection, turn preflight errors, and both sides of the zero-quota publication boundary. The timeline vectors covered pre-revocation PollMargins, structural member and fragment geometry, gap body size across 1, 32 and 512 steps, modeled diagnostics, nominal pricing, measured resident JSONL re-import, and StreamSynchronization after slot reuse.

| Family | Cases per seed per image | Verification |
| --- | ---: | --- |
| 1. Resources and hazards | 256 traces × 96 steps | Allocation, release, prefix state and physical hazards |
| 2. Fixed point and budget | 240 traces | Same-time expansion, fresh-ID cycles and stall witnesses |
| 3. Leases and recycling | 224 traces × 140 steps, plus 3,000 serial stream commands | Generations, zero-lease frontiers and exact stream signals |
| 4. Poll margins | 280 traces | Full-history oracle for signed margins, microsteps and terminal pending state |
| 5. Framed UDS | 224 cases | Independent big-endian framing, chunking, truncation, oversize and schema cases |
| 6. Ownership and epochs | 90 ownership transitions and 18 checks across 6 driven epochs | Same-UID connection ownership, duplicate cancellation and epoch isolation |

All six families passed on the default seed, `0x33A1` and `0x33B2` in each image. The three resource-oracle runs rejected 10,236, 10,191 and 10,304 operations respectively, with 169, 177 and 164 automatic merges.

## Static ELF and frozen assets

Both images produced byte-identical AArch64 ELF64 `EXEC` artifacts. `readelf -W -h -l -d -V` found zero `PT_INTERP`, `PT_DYNAMIC` and `DT_NEEDED` entries. Each canonical published binary had mode `0555` and its `--version-json` SHA-256 matched its link output.

| Target | Bytes | SHA-256 | SGLang contract copies | Cost catalog copies |
| --- | ---: | --- | ---: | ---: |
| `prologue_static` | 7,129,464 | `2250a38ab3a6f1798c65212277ad9b68bbe075f9d7abd8126005cccb561c8e9b` | 1 | 1 |
| `prologue_local_graphs_static` | 5,077,840 | `6498587105fc97afed1ceac49c210f77a6d4a695bceca0011c1f178d7ef5ee3d` | 1 | 0 |

Build ID `Linux-aarch64-GNU-13.3.0-Release-8ea798596419136522a71a408c56ec082d4060bda9fbd7a7f3f23e7c1b307f91`.

- `src/shared/sglang_contract.json` SHA-256 `9cf2cd05396f2e3fc82e6d9f9807cae4a46a4d5b71526ce5c8a861dfbe1462da`.
- `src/shared/cost_families.json` SHA-256 `671453e4faad5240c268606666fd61295527c3386cf5cf0165b8c94900298199`.
- Both container scans found zero `__pycache__` directories and `.pyc` files under `src/`. Ruff import, unused-import and undefined-name checks passed on the changed Python files. `git diff --check` passed and `HEAD` stayed at `2ff6b63`.
