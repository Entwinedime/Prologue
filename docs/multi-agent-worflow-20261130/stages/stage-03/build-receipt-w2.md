# Stage 3 Wave 2 build receipt

Built on `refactor/clean-architecture` at `2ff6b63131c84cdf6a318b83c48b4ee3d605df93`, with the Wave 1 worktree as the baseline. Both offline Release builds and header audits passed. Each container passed the deterministic vectors, all three required PBT seeds, and all five CTests on each of three runs.

## Implementation

Wave 2 modified 18 engine files and added one test source. Paths in this table are relative to `src/engine/`.

| Area | Modified files | Added files |
| --- | --- | --- |
| Resources | `core/serving/resources/{changes.hpp,observer.hpp,kv_pool.hpp,kv_pool.cpp,prefix_index.hpp,prefix_index.cpp,slot_pool.hpp,slot_pool.cpp,service.hpp,service.cpp}` | |
| Dependencies and checked intervals | `core/serving/execution/dependencies.{hpp,cpp}`, `core/graph/state.cpp` | |
| Serving and trace integration | `core/serving/controller/native.cpp`, `core/serving/session.cpp`, `tools/execution_trace.cpp` | |
| Build and tests | `CMakeLists.txt`, `tests/header_audit.cmake` | `tests/stage3_timeline.cpp` |

- `KvPool` uses two bits per physical page and a separate metadata table for ownership, generations, borrow counts, and eviction grants. Allocation preflights the whole batch and merges deferred pages only when the valid total demand exceeds the ordered queue. Explicit flush uses the same merge. An eviction grant keeps the physical page unavailable until the matching release succeeds.
- `PrefixIndex` stages radix splits and leaf ordering updates before commit. Split nodes preserve the original page bindings and inherited pin counts. `SlotPool` qualifies leases by pool and generation and checks reserved and bound lifetimes. The resource boundary checks delivered requests, role, references, and closed payloads before batch commit.
- `GraphDependencies` scopes initialization to live generations. Its physical address and byte-interval histories retain in-flight readers and writers across logical returns. RAW follows the latest writer for each covered interval, and WAR and WAW follow all overlapping in-flight readers and writers. A delayed return notification preserves initialization from a later generation.
- The per-rank SGLang session uses the checked APIs through `NativeController` and `ServingSession`. The compatibility boundary resolves the worker's numeric page and slot IDs within that rank's pool. The trace keeps its numeric resource coordinates while internal notifications carry generations.

## Release builds and header audits

Both launches used `docker run --rm --runtime runc --network none --entrypoint /bin/bash -e PYTHONDONTWRITEBYTECODE=1 -v /home/prologue:/workspace -w /workspace`, with zero accelerator card-seconds. The Ubuntu 22.04 build used the Wave 1 GCC 13.3.0 sysroot and wrappers at `/toolchain`. Its initial build exited at the wrapper's `cd /workspace/build/engine-rel-py311`. The successful rerun mounted the workspace at `/toolchain/workspace` as well and mounted a writable tmpfs at `/toolchain/tmp`.

```bash
# prologue-modeling:ubuntu24.04
cmake -S src/engine -B build/engine-rel -G Ninja -DCMAKE_BUILD_TYPE=Release
cmake --build build/engine-rel -j 24
cmake --build build/engine-rel --target stage1_header_check

# prologue-sglang-env:ubuntu22.04
cmake -S src/engine -B build/engine-rel-py311 -G Ninja -DCMAKE_BUILD_TYPE=Release \
  -DCMAKE_C_COMPILER=/toolchain/wrappers/gcc \
  -DCMAKE_CXX_COMPILER=/toolchain/wrappers/g++ \
  -Dnlohmann_json_DIR=/toolchain/usr/share/cmake/nlohmann_json
cmake --build build/engine-rel-py311 -j 24
cmake --build build/engine-rel-py311 --target stage1_header_check
```

| Gate | Ubuntu 24.04 · Python 3.12.3 | Ubuntu 22.04 · Python 3.11.15 |
| --- | ---: | ---: |
| CMake configure | 0.280 s | 0.224 s |
| All Release targets | 213.181 s | 235.947 s |
| Header and source audit within the build, measured by Ninja | 212.882 s | 208.523 s |
| Explicit `stage1_header_check` after generation | 0.041 s | 0.042 s |
| ELF, identity, compiler flags, and asset checks | 0.138 s | 0.205 s |

Each `header_audit.cmake` run compiled **45 standalone headers and 41 cleanroom sources**, including the Wave 1 files and every resource and dependency file from Wave 2. The build and audit both used GCC 13.3.0 and `-Werror -fstack-protector-strong -ftrivial-auto-var-init=zero`. The `stage3_timeline` link contains the cleanroom execution, graph, contract, and yyjson libraries.

## Deterministic vectors and seeded oracle

The deterministic vectors exercised the exact ordered and deferred queues, rollback with an invalid final batch member, radix splits with pinned pages, grant replay and cross-pool rejection, generational slot reuse, and delayed return notifications. The graph vectors verified exact RAW, WAR, and WAW edges during physical reuse, disjoint byte intervals, checked overflow, and a valid byte interval ending at `INT64_MAX`.

Each invocation ran **256 traces × 96 steps = 24,576 steps** with independent set/map resource state and a per-byte hazard oracle. The oracle checked returned values and diagnostic codes, the full page partition and ownership state, failure atomicity, and exact physical dependencies against emitted timeline edges. The modeling image also passed 20 additional runs with seeds `1` through `20`.

```bash
# B is build/engine-rel in Ubuntu 24.04 and build/engine-rel-py311 in Ubuntu 22.04.
env -u PROLOGUE_PBT_SEED "./$B/stage3_timeline"
PROLOGUE_PBT_SEED=0x32A1 "./$B/stage3_timeline"
PROLOGUE_PBT_SEED=0x32B2 "./$B/stage3_timeline"
```

| Seed | Rejected resource operations checked | Pages granted | Automatic merges | In-flight reuse conflicts checked | Ubuntu 24.04 wall | Ubuntu 22.04 wall |
| --- | ---: | ---: | ---: | ---: | ---: | ---: |
| Default `0x535441474533` | 10,236 | 219 | 169 | 261 | 0.229 s | 0.229 s |
| `0x32A1` | 10,141 | 209 | 159 | 262 | 0.229 s | 0.232 s |
| `0x32B2` | 10,191 | 218 | 175 | 263 | 0.228 s | 0.228 s |

All six invocations exited 0 and printed PASS for the deterministic vectors and seeded oracle.

## CTest

Each container registered the five Stage 1–2 suites. All six runs of `ctest --test-dir "$B" --output-on-failure --parallel 5` exited 0 with **5/5 PASS**. Python assertions were active. Suite times are CTest's reported seconds. The wall column is measured by the shell.

| Python | Seed | `stage1_codec_digest` | `stage1_graph_trace` | `stage1_native_runner` | `stage2_template_closure` | `stage2_sglang_contract` | Wall |
| --- | --- | ---: | ---: | ---: | ---: | ---: | ---: |
| 3.12.3 | default | 1.22 | 1.23 | 1.32 | 1.56 | 1.44 | 1.573 s |
| 3.12.3 | `0x32A1` | 1.14 | 1.35 | 1.30 | 1.52 | 1.37 | 1.540 s |
| 3.12.3 | `0x32B2` | 1.20 | 1.33 | 1.30 | 1.52 | 1.43 | 1.539 s |
| 3.11.15 | default | 1.24 | 1.44 | 1.42 | 1.73 | 1.60 | 1.771 s |
| 3.11.15 | `0x32A1` | 1.20 | 1.42 | 1.42 | 1.74 | 1.55 | 1.755 s |
| 3.11.15 | `0x32B2` | 1.23 | 1.50 | 1.43 | 1.69 | 1.54 | 1.719 s |

All runs met the 2.0 s ceiling. Ubuntu 24.04 also met the 1.65 s target on all three runs.

## Static ELFs and frozen assets

In both containers, `readelf -W -h -l -d -V` identified all three files as ELF64 AArch64 `EXEC`, with zero `PT_INTERP`, `PT_DYNAMIC`, or `DT_NEEDED` entries. The files were byte-identical across the two builds. Link outputs had mode `0755`, and the published `prologue` and `prologue_local_graphs` copies had mode `0555` and matched the link outputs byte for byte.

| Executable | Bytes | Delta from Wave 1 | SHA-256 |
| --- | ---: | ---: | --- |
| `prologue_static` | 6,689,936 | −3,024 | `a6161fdb5e17da41c10e6e8b6e89c115d00b57d3443a8d4ce86a4c9a679cf373` |
| `prologue_local_graphs_static` | 5,008,704 | +40 | `864c5d4436d1ba968cb98c3ad3c942dac8dad6aea74c3c1e8b3695408cb713e6` |
| `stage3_timeline` | 3,857,352 | New target | `17d21a3925268c25adc14580f643b36ad65cacc93d7dd688e221e80471ba1818` |

- The published binaries reported build ID `Linux-aarch64-GNU-13.3.0-Release-140715c1d62fdae290df69b831b1b17b1ebd38c3c65feb07d723322b31978a04`. Their `--version-json` executable digests matched `sha256sum`. Each embeds one SGLang contract, and `prologue_static` embeds the one cost catalog.
- The audited Wave 1 and Wave 2 files had zero `nlohmann`, `core/legacy/`, `throw`, `try`, or `catch` matches. Both containers found zero `__pycache__` directories and `.pyc` files under `src/`.
- `src/shared/sglang_contract.json` verified as `9cf2cd05396f2e3fc82e6d9f9807cae4a46a4d5b71526ce5c8a861dfbe1462da`. `src/shared/cost_families.json` verified as `671453e4faad5240c268606666fd61295527c3386cf5cf0165b8c94900298199`.
- `git diff --check` passed. `HEAD` remains at `2ff6b63`.
