# Stage 3 Wave 3 build receipt

Wave 3 was built on `refactor/clean-architecture` at `2ff6b63131c84cdf6a318b83c48b4ee3d605df93`, with the Wave 2 working tree as the baseline. Both offline Release builds and cleanroom audits passed. Each image passed the deterministic vectors, all four property-based test families on all three seeds, the Python stream trace check, and all five Stage 1–2 CTests on three runs.

## Implementation

Paths in the table are relative to `src/engine/`.

| Area | Modified | Added |
| --- | --- | --- |
| Timeline and communication | `core/serving/execution/{communication,dependencies,timeline,timing}.{hpp,cpp}` | `core/serving/execution/poll_margins.{hpp,cpp}` |
| Action selection and gaps | `core/templates/{library.hpp,selection.cpp}`, `adapters/sglang/actions.cpp`, `tools/commands.cpp` | `core/serving/{evidence_gaps,expand_action}.{hpp,cpp}` |
| Measured inputs and service time | `core/serving/{execution_inputs,service_times}.{hpp,cpp}`, `core/performance/legacy_cost_bridge.{hpp,cpp}` | |
| Serving integration | `core/serving/{session,sglang_session}.{hpp,cpp}`, `core/serving/controller/{cpu_messages.cpp,delivery.hpp,native.cpp,native.hpp}`, `tools/serving.cpp` | |
| Build and tests | `CMakeLists.txt`, `tests/header_audit.cmake`, `tests/stage3_timeline.cpp` | |

- The timeline qualifies seven lease owner kinds against a slot generation and owner. Pending returns and caller returns hold separate leases when they share a boundary. Serial-lane and stream-command completion records hold scalar timestamps and trace IDs. Internal completions drain in seven-key order before serving publishes replies, and each same-time microstep shares the registration and completion budget. Fixed execution continues through `Timeline::replay`.
- Communication rendezvous uses world, epoch, channel, sequence, and operation. Pending peers hold leases, with checks for incompatible operations, uniform layouts, split byte closure and transpose, expert payloads, and point-to-point direction and geometry. Poll witnesses use committed microstep visibility and preserve the selected poll's pending count. Terminal snapshots precede lease and readiness cleanup.
- Structural misses produce the nested evidence envelope, preserving ordered member lengths and page fragments. The bounded scan qualifies only probes whose prerequisites are committed. CLI instantiation uses the shared `expand_action` helper. Modeled lookup uses `LegacyCostBridge` and returns a diagnostic before event insertion. The legacy serving entry points retain their cost sidecar for Stage 1–2 compatibility. The Stage 5 cost-evidence variant has a codec and no Stage 3 producer. Nominal timing charges one nanosecond per work occurrence.
- Measured input accepts monolithic documents and complete measured v2 JSONL streams. The writer uses one bounded record at a time and publishes through `Publication` and `StorageBudget`. A failed record prevents a complete file from being published.

## Release builds and cleanroom audit

Both launches used `docker run --rm --runtime runc --network none --entrypoint /bin/bash -e PYTHONDONTWRITEBYTECODE=1 -v /home/prologue:/workspace -w /workspace` and used zero accelerator card-seconds. Ubuntu 22.04 used the Wave 1 GCC 13.3.0 wrappers and read-only sysroot at `/toolchain`, the workspace mount at `/toolchain/workspace`, and a writable tmpfs at `/toolchain/tmp`.

| Gate | Ubuntu 24.04 · Python 3.12.3 | Ubuntu 22.04 · Python 3.11.15 |
| --- | ---: | ---: |
| `cmake --build "$B" -j 24` | 246.405 s | 271.565 s |
| Fresh compilation and scan in `header_audit.cmake`, measured by Ninja | 246.106 s | 244.688 s |
| Explicit `cmake --build "$B" --target stage1_header_check` after generation | 0.036 s | 0.042 s |
| Standalone headers and cleanroom sources | 51 headers, 47 sources | 51 headers, 47 sources |

`B` was `build/engine-rel` in `prologue-modeling:ubuntu24.04` and `build/engine-rel-py311` in `prologue-sglang-env:ubuntu22.04`. The builds included `prologue`, `prologue_static`, `prologue_local_graphs_static`, `stage1_header_check`, and `stage3_timeline`. Both used GCC 13.3.0 with `-Werror -fstack-protector-strong -ftrivial-auto-var-init=zero`. An independent scan of every audited file found zero occurrences of `nlohmann`, `core/legacy`, or the words `throw`, `try`, and `catch`.

## Deterministic vectors and seeded oracles

The deterministic vectors covered dual return and observation leases, stale generations, cancellation, zero-lease completed frontiers, all 14 communication operations, operation conflicts and tuple isolation, split transpose and byte closure, blocked and fresh-ID cycles, poll ties and overflow, structural geometry, nominal timing, and the measured JSONL publication and import paths. The unmodified Python `StreamSynchronization` verifier checked the emitted JSON trace after slot reuse in both images. It observed both activations, matched the single required completed-frontier signal dependency, and reported zero findings or extra dependencies.

| Seed | Resource and hazard traces × steps | Fixed-point DAG and fresh-ID cycle pairs | Lease traces × steps | Poll history traces | Ubuntu 24.04 wall | Ubuntu 22.04 wall |
| --- | ---: | ---: | ---: | ---: | ---: | ---: |
| Default `0x535441474533` | 256 × 96 PASS | 240 PASS | 224 × 140 PASS | 280 PASS | 0.299 s | 0.301 s |
| `0x33A1` | 256 × 96 PASS | 240 PASS | 224 × 140 PASS | 280 PASS | 0.301 s | 0.301 s |
| `0x33B2` | 256 × 96 PASS | 240 PASS | 224 × 140 PASS | 280 PASS | 0.299 s | 0.303 s |

Each run checked another 3,000 sequential stream commands and randomized waits for bounded slot reuse. The fixed-point oracle compared against a list scan with shuffled registration orders. The poll oracle recomputed outcomes from full history and checked signed differences with decimal arithmetic. All six `stage3_timeline` invocations exited 0 and met the 1.0 s limit.

```bash
env -u PROLOGUE_PBT_SEED "./$B/stage3_timeline"
env PROLOGUE_PBT_SEED=0x33A1 "./$B/stage3_timeline"
env PROLOGUE_PBT_SEED=0x33B2 "./$B/stage3_timeline"
```

## CTest

All six invocations of `ctest --test-dir "$B" --output-on-failure --parallel 5` exited 0 and met the 2.0 s limit. The seed environment followed the same sequence as the timeline runs. Individual suite times are CTest's reported seconds. The wall column is measured by the shell.

| Python | Seed | `stage1_codec_digest` | `stage1_graph_trace` | `stage1_native_runner` | `stage2_template_closure` | `stage2_sglang_contract` | Result | Wall |
| --- | --- | ---: | ---: | ---: | ---: | ---: | --- | ---: |
| 3.12.3 | Default | 1.18 | 1.32 | 1.38 | 1.50 | 1.51 | 5/5 PASS | 1.527 s |
| 3.12.3 | `0x33A1` | 1.07 | 1.31 | 1.28 | 1.55 | 1.40 | 5/5 PASS | 1.563 s |
| 3.12.3 | `0x33B2` | 1.08 | 1.31 | 1.28 | 1.57 | 1.34 | 5/5 PASS | 1.593 s |
| 3.11.15 | Default | 1.21 | 1.41 | 1.41 | 1.69 | 1.61 | 5/5 PASS | 1.709 s |
| 3.11.15 | `0x33A1` | 1.16 | 1.43 | 1.43 | 1.72 | 1.58 | 5/5 PASS | 1.742 s |
| 3.11.15 | `0x33B2` | 1.17 | 1.42 | 1.43 | 1.75 | 1.57 | 5/5 PASS | 1.768 s |

## Static ELF and frozen assets

`readelf -W -h -l -d -V` identified three ELF64 AArch64 `EXEC` files with zero `PT_INTERP`, `PT_DYNAMIC`, or `DT_NEEDED` entries. All three were byte-identical across the two images. Link outputs had mode `0755`. The published `prologue` and `prologue_local_graphs` copies had mode `0555`, matched the link outputs, and reported their actual SHA-256 in `--version-json`.

| Executable | Bytes | Delta from Wave 2 | SHA-256 |
| --- | ---: | ---: | --- |
| `prologue_static` | 6,970,848 | +280,912 | `69ec0b5b9de8a60927d901ff10cc32a4459a8d1bb54df4940b4e742a4664dcfe` |
| `prologue_local_graphs_static` | 5,077,360 | +68,656 | `d9f084fd44652eaac3b0acdb3b8e7786cf358dec5363d560f37b1e97ff4cb0d9` |
| `stage3_timeline` | 6,037,344 | +2,179,992 | `0259992ddc8bb18b640a8b577cc42fc624b4851c7423679ad9603d41ff28c34f` |

The published build ID was `Linux-aarch64-GNU-13.3.0-Release-e5ef12a569758ae2458e5188b716ca9424bfc98f12cd49d9d0c8be57a55be941`. Each published binary embeds one SGLang contract, and `prologue_static` embeds one cost catalog.

- `src/shared/sglang_contract.json` verified as `9cf2cd05396f2e3fc82e6d9f9807cae4a46a4d5b71526ce5c8a861dfbe1462da`.
- `src/shared/cost_families.json` verified as `671453e4faad5240c268606666fd61295527c3386cf5cf0165b8c94900298199`.
- Both images found zero `__pycache__` directories and `.pyc` files under `src/`.
- `git diff --check` passed. `HEAD` remains at `2ff6b63`.
