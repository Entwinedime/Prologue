# Stage 3 Wave 1 build receipt

Built on `refactor/clean-architecture` at `2ff6b63131c84cdf6a318b83c48b4ee3d605df93`. Both offline Release builds, header audits, ELF checks, and all five Stage 1–2 CTests passed. The parallel CTest runs took 1.534–1.622 s on Python 3.12.3 and 1.702–1.774 s on Python 3.11.15.

## Implementation

All source paths below are relative to `src/engine/`. Wave 1 modified 49 files and added six.

| Area | Modified files | Added files |
| --- | --- | --- |
| Build and tests | `CMakeLists.txt`, `tests/{header_audit.cmake,stage1_contracts.cpp,stage2_sglang.cpp,stage2_templates.cpp}` | |
| Value graphs and callers | `core/graph/{graph.hpp,graph.cpp,projection.cpp}`, `core/templates/{entries.cpp,production.cpp}`, `adapters/sglang/{actions.cpp,templates.cpp}` | |
| Contracts | `core/contracts/{checked_duration.hpp,diagnostic.hpp,json.cpp,json.hpp,serving.cpp,serving.hpp,sha256.cpp,sha256.hpp}` | `core/contracts/context_values.hpp` |
| Legacy cost integration | `core/legacy/{context_values.hpp,json_io.cpp,json_io.hpp,serving_io.cpp}`, `core/performance/{work_costs.cpp,work_features.cpp,work_features.hpp}` | `core/performance/legacy_cost_bridge.{hpp,cpp}` |
| Execution and serving callers | `core/serving/controller/{cpu_messages.cpp,native.cpp}`, `core/serving/execution/{communication.cpp,dependencies.cpp,timeline.cpp,timeline.hpp,timing.cpp,timing.hpp}`, `core/serving/{execution_inputs.cpp,observer.hpp,service_times.cpp,session.cpp}`, `core/serving/resources/observer.hpp` | |
| Native CLI and output | `tools/{commands.cpp,commands.hpp,execution_trace.cpp,execution_trace.hpp,local_graphs.cpp,main.cpp,serving.cpp,serving.hpp,version.hpp}` | `tools/{command_io.hpp,publication.cpp,publication.hpp}` |

- `CoarseGraph` stores one shared owner. The header asserts shared-pointer size and copy/move assignment, and the Stage 1 test asserts a 16-byte size and rejects a temporary borrow. A native probe in each container printed `CoarseGraph=16B copy_assignable=1 move_assignable=1`.
- Defining `checked_sub` and the Stage 3 error codes gives callers typed arithmetic and protocol diagnostics. The yyjson request reader validates fields and token bounds and preserves arrival order among ties. The clean context codec keeps trace JSON representations, including signed zero.
- `Publication` reserves complete records against `StorageBudget`, keeps an incremental digest, syncs the staged file before rename, and syncs the parent directory afterward. Zero allowance fails before directory creation, unused staging releases its reservation, and a partial receipt carries `complete=false`. Same-content retries and conflicting destinations preserve the existing CLI behavior.
- Offline tools return `Result<T>` through template selection, execution, replay, and publication. The CLI routes pricing through the private `prologue_performance_legacy` target. The modeled cost bridge returned `unmodeled` and `outside_sample_ranges` at `/basis/performance_path` with canonical legacy work-point details. The old `serve` and `serve-batch` wire paths remain functional through the typed CLI interface.
- A measured two-work fixture produced byte-identical graph, layout, template, work-identity, cost, execution, trace, local-action, and expanded-local-graph outputs against the verified baseline binaries. A separate publication probe produced the same graph after injecting one interrupted write, 85 short writes, and one interrupted `fsync`.

## Container commands and wall times

Both launches used `docker run --rm --runtime runc --network none --entrypoint /bin/bash -e PYTHONDONTWRITEBYTECODE=1 -v /home/prologue:/workspace -w /workspace`. Both used GCC 13.3.0 and zero NPU card-seconds. The SGLang image ships GCC 11, so its build and header audit used an offline, read-only copy of the modeling image's GCC 13.3 toolchain and sysroot mounted at `/toolchain`. Small compiler wrappers invoked GCC under that root with the same workspace path. The SGLang container ran CTest with its own Python 3.11.15.

```bash
# prologue-modeling:ubuntu24.04
cmake -S src/engine -B build/engine-rel -G Ninja -DCMAKE_BUILD_TYPE=Release
cmake --build build/engine-rel --clean-first -j 32
cmake --build build/engine-rel -j 32
cmake --build build/engine-rel --target stage1_header_check

# prologue-sglang-env:ubuntu22.04
cmake -S src/engine -B build/engine-rel-py311 -G Ninja -DCMAKE_BUILD_TYPE=Release \
  -DCMAKE_C_COMPILER=/toolchain/wrappers/gcc \
  -DCMAKE_CXX_COMPILER=/toolchain/wrappers/g++ \
  -Dnlohmann_json_DIR=/toolchain/usr/share/cmake/nlohmann_json
cmake --build build/engine-rel-py311 -j 32
cmake --build build/engine-rel-py311 --target stage1_header_check

# In each image, B is that image's build directory.
env -u PROLOGUE_PBT_SEED ctest --test-dir "$B" --output-on-failure
env -u PROLOGUE_PBT_SEED ctest --test-dir "$B" --output-on-failure --parallel 5
env PROLOGUE_PBT_SEED=0x25C0A1 ctest --test-dir "$B" --output-on-failure --parallel 5
env PROLOGUE_PBT_SEED=0x25C0B2 ctest --test-dir "$B" --output-on-failure --parallel 5
```

| Gate | Ubuntu 24.04 · Python 3.12.3 | Ubuntu 22.04 · Python 3.11.15 |
| --- | ---: | ---: |
| Configure | 0.286 s | 1.332 s |
| Initial full Release build | 206.466 s | 206.720 s |
| Final Release build | 185.973 s | 206.010 s |
| Final standalone audit within build, measured by Ninja | 185.390 s | 186.216 s |
| Explicit `stage1_header_check` target after the audit | 0.030 s | 0.039 s |
| Static and dynamic ELF and identity checks | 0.124 s | 0.132 s |
| Cost bridge and graph ABI probe | 4.371 s | 4.452 s |
| Serial CTest, 5/5 | 6.491 s | 7.002 s |
| CLI `self-check` from the source entry point, 5/5 | 2.241 s | 2.433 s |

Each final audit compiled 39 standalone headers and 35 cleanroom source files with `-Werror`, including `tools/version.hpp`, `tools/publication.hpp`, and `core/performance/legacy_cost_bridge.hpp`. The compile databases show `-Werror -fstack-protector-strong -ftrivial-auto-var-init=zero` on all 55 production C++ compile entries and `-ffp-contract=off` on `service_model.cpp` in both builds.

### Final parallel CTest runs

All six runs exited 0 with 5/5 tests. Suite times are the CTest values in seconds. The last column is the outer shell wall time. Python assertions were active.

| Python | Seed | `stage1_codec_digest` | `stage1_graph_trace` | `stage1_native_runner` | `stage2_template_closure` | `stage2_sglang_contract` | Wall |
| --- | --- | ---: | ---: | ---: | ---: | ---: | ---: |
| 3.12.3 | default | 1.17 | 1.29 | 1.31 | 1.60 | 1.42 | 1.622 |
| 3.12.3 | `0x25C0A1` | 1.15 | 1.31 | 1.31 | 1.52 | 1.37 | 1.534 |
| 3.12.3 | `0x25C0B2` | 1.17 | 1.33 | 1.32 | 1.53 | 1.42 | 1.551 |
| 3.11.15 | default | 1.20 | 1.40 | 1.42 | 1.68 | 1.58 | 1.702 |
| 3.11.15 | `0x25C0A1` | 1.18 | 1.44 | 1.42 | 1.73 | 1.59 | 1.750 |
| 3.11.15 | `0x25C0B2` | 1.21 | 1.47 | 1.44 | 1.76 | 1.65 | 1.774 |

The Python 3.11.15 runs met the 2.0 s ceiling and exceeded the 1.65 s target. The Stage 1 contract vectors also covered both signed subtraction overflow directions, zero-quota rejection, partial output, exact receipt SHA-256, and malformed request fields.

## ELF and asset verification

`readelf -h -l -d -V` reported both `engine-linked/*_static` binaries as ELF64 AArch64 `EXEC`, with zero `PT_INTERP`, `PT_DYNAMIC`, or `DT_NEEDED` entries. The static executables were byte-identical across both builds. Their named link outputs had mode `0755`, and the canonical `prologue` and `prologue_local_graphs` copies had mode `0555`. Dynamic targets linked and loaded with the modeling glibc, using the offline toolchain loader for the Ubuntu 22.04 verification.

| Static target | Bytes | Change from baseline | SHA-256 | SGLang contract copies | Cost catalog copies |
| --- | ---: | ---: | --- | ---: | ---: |
| `prologue_static` | 6,692,960 | +69,992 | `8102fc571fea4ad676f5bd103c99a47990427460b5b772b16394ca45983f0621` | 1 | 1 |
| `prologue_local_graphs_static` | 5,008,664 | −188,152 | `774706af2e89791218b6a4a67869ef74c40e429da52b5962fd6e28b50e0a7cd8` | 1 | 0 |

Baseline sizes came from `build/clean-stage2` fingerprints verified against commit `2ff6b63`. The local tool links independently of the legacy serving and pricing targets. Both static binaries reported build ID `Linux-aarch64-GNU-13.3.0-Release-193559b1dfa77a94f979aa4cc721b9bf6ce8875b692705960b71c757ebe39b2f`, and their `--version-json` digests matched the executable bytes. The AArch64 SHA-256 path and the forced portable fallback both matched `sha256sum`. The executable hash scan uses the kernel's SHA-2 capability flag before calling the accelerated code.

## Cleanroom and workspace checks

- The audited source and include scan found zero references to `nlohmann` or `core/legacy/` and zero `throw`, `try`, or `catch` tokens in the purified Wave 1 files. The legacy implementation of the cost bridge lives in the private pricing target. The existing resident serving implementation supplies the compatibility interface in Wave 1.
- Both containers measured the frozen `src/shared/sglang_contract.json` SHA-256 as `9cf2cd05396f2e3fc82e6d9f9807cae4a46a4d5b71526ce5c8a861dfbe1462da`. The frozen cost catalog measured `671453e4faad5240c268606666fd61295527c3386cf5cf0165b8c94900298199`.
- Both `find src \( -name __pycache__ -o -name '*.pyc' \)` checks returned zero matches. A workspace scan excluding `.personal/` found 41 existing `__pycache__` directories and 137 `.pyc` files, all in protected `data/`. Their newest modification time predates this run. The workspace-wide zero-bytecode check therefore cannot pass within the brief's protected-path constraint.
- `git diff --check` passed. `HEAD` remains at `2ff6b63`.
