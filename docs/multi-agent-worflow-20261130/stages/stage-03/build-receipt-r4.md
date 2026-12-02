# Stage 3 Round 4 build receipt

Implemented on 2026-12-02 in `/home/prologue` on `refactor/clean-architecture`, at HEAD `2ff6b63131c84cdf6a318b83c48b4ee3d605df93`. [Build brief](brief-build-r4.md) · [Round 3 rulings](rulings-r3.md)

## Ruling closure

| Ruling | Change and regression evidence |
| --- | --- |
| R3-MF-01 | Projection rejects explicit self-dependencies and projected non-Order self-edges with the existing `cycle` diagnostic. The Stage 1 CLI fixture also verifies that a distinct pair of zero-length Order anchors can share one event. |
| R3-MF-02 | Native and coarse graph codecs enforce closed port schemas and qualify sibling graph rows. The port fixture reverses wire scope order and checks the original scope and port ordinals and RFC 6901 escaping at `/scopes/0/ports/1/extra~1~0`. |
| R3-MF-03 | Cached children execute the parent-pinned inode through `/proc/<parent_pid>/fd/<fd>`. The descriptor test checks live descriptors beyond standard I/O for both launch modes. |
| R3-MF-04 | Member maps reject equal names and prefix overlap in both directions. Expansion checks binding insertion. The pure template consumer exercises all three overlaps. |
| R3-MF-05 | `link-templates` validates nonempty resources and unique first-resource ranks before creating the output directory. CLI regressions verify `invalid_value` at `/resources`, `conflict` at `/resources/0/rank`, and absence of the destination. |
| R3-MF-06 | Reset and teardown reject unsettled turns, use three-second acknowledgements, and allow a confirmed reset half a second for rank exit. Tests cover cancellation mid-hello, a wrong nonce followed by teardown, and warm reuse after reset. |
| R3-MF-07 | Publications guard closed and latched-error states, invalidate the prior footer position on append, and latch truncation or seek errors. Tests exercise footer replacement, digest and byte accounting, and rejection of writes after transactional rename. |
| R3-MF-08 | Point-to-point collective sequences and exchanges use directed membership. A two-rank fixture completes both directions at sequence zero in one turn. |
| R3-MF-09 | Whole-turn admission qualifies invocation bindings and requires a valid PD transition for transport queries. Structural gaps stay typed through session and CLI handling. Rejected mixed turns preserve live KV ownership, generations and free-list order, the bound slot lease and availability, and field declarations. |
| R3-MF-10 | Measured v2 streams use the 64 MiB JSON record cap inside the 256 MiB stream cap. Measured export uses actor and ingress ordinals and preserves empty ingress rounds. Tests round-trip a 9 MiB step source with value equality and exercise the record-size limit. |
| R3-MF-11 | Ordinary results, collective post acknowledgements, collective wait results, PD inbox deliveries and stop replies share the rank-aware send path. Closed-pipe fixtures verify rank and exit code correlation. |
| R3-MF-12 | Resolve and advance qualify time additions before committing event, queue or observer effects. Tests retry the same completion window after overflow and verify that repeated outgoing-edge overflow leaves all three events and observer counts intact. |
| R3-SI-01 | The template consumer links against `prologue_templates` and its graph and codec dependencies. Seeded malformed SGLang tests run in the SGLang consumer. |
| R3-SI-02 | Removed the scoped postponed annotation imports, corrected the pipeline iterator annotation, and added tests rejecting zero-operand linear expressions. Ruff passes on the full Python source and engine test trees. |
| R3-SI-03 | The typed core `execute_fixed_graph` runner owns insertion and timeline drain. The CLI decodes timing, formats the result and publishes the trace. Stage 1 graph and timing regressions run through that command. |
| R3-SI-04 | Management validates the stalled diagnostic code, pointer and closed witness. Prediction resolves the immutable image ID before Broker reuse or creation. Tests exercise malformed witnesses, same-image reuse and a retargeted tag. |
| R3-SI-05 | Applied the requested C++ arrays, spans, bit casts, clone ownership, thread-safe system error messages and `[[nodiscard]]` declarations. Both Release variants use fortification level 3, and the dedicated dynamic ASan+UBSan build passes the complete suite. |

## Offline Release gates

Both images used GCC 13.3.0 and ran with `--runtime runc --network none -e PYTHONDONTWRITEBYTECODE=1`, the repository at `/workspace` and a tmpfs at `/tmp`. The Ubuntu 22.04 image used the offline GCC 13.3 sysroot mounted at `/toolchain`, a second workspace bind at `/toolchain/workspace`, and a writable `/toolchain/tmp`. The runs used zero accelerator card-seconds.

| Image | Python | Build directory | Requested target build | Parallel CTest default | CTest `0x33A1` | CTest `0x33B2` | CLI self-check |
| --- | --- | --- | ---: | ---: | ---: | ---: | ---: |
| `prologue-modeling:ubuntu24.04` | 3.12.3 | `build/engine-rel` | 0.190 s | 7/7 in 1.82 s | 7/7 in 1.85 s | 7/7 in 1.73 s | 7/7 in 2.532 s |
| `prologue-sglang-env:ubuntu22.04` | 3.11.15 | `build/engine-rel-py311` | 70.993 s | 7/7 in 1.89 s | 7/7 in 1.89 s | 7/7 in 1.80 s | 7/7 in 2.563 s |

Build times are for the final incremental runs on the existing build directories. Both requested builds exited 0 with zero compiler warnings. Independent rebuilds of `stage1_header_check` audited 63 standalone headers and 57 clean-room sources in each image. The scan found zero forbidden includes, exception syntax, post-hoc field removal, raw allocation or template-to-serving includes. [Modeling Release log](/home/prologue/build/r4-logs/modeling-closure.log) · [SGLang Release log](/home/prologue/build/r4-logs/sglang-closure.log) · [Modeling header audit](/home/prologue/build/r4-logs/modeling-header-audit.log) · [SGLang header audit](/home/prologue/build/r4-logs/sglang-header-audit.log)

All four C++ consumers exited 0 at each of the three seeds. The table gives the maximum wall time over the three runs.

| Image | `stage1_contracts_test` | `stage2_templates_consumer` | `stage2_sglang_consumer` | `stage3_timeline` |
| --- | ---: | ---: | ---: | ---: |
| Modeling | 0.006 s | 0.346 s | 0.034 s | 0.679 s |
| SGLang | 0.006 s | 0.334 s | 0.033 s | 0.629 s |

```bash
cmake --build "$B" --target prologue prologue_static prologue_local_graphs_static \
    stage1_contracts_test stage2_templates_consumer stage2_sglang_consumer stage3_timeline \
    stage1_header_check -j 24
cmake --build "$B" --target stage1_header_check -j 24
env -u PROLOGUE_PBT_SEED ctest --test-dir "$B" --output-on-failure --parallel 7
PROLOGUE_PBT_SEED=0x33A1 ctest --test-dir "$B" --output-on-failure --parallel 7
PROLOGUE_PBT_SEED=0x33B2 ctest --test-dir "$B" --output-on-failure --parallel 7
PYTHONPATH=/workspace/src/python python3 -m prologue self-check --build-dir "$B"
```

## ASan + UBSan

The modeling image built `build/engine-asan` as dynamic `RelWithDebInfo` with `PROLOGUE_SANITIZE=ON` and `-fsanitize=address,undefined -fno-omit-frame-pointer` in both C and C++ flags. The executables link `libasan.so.8` and `libubsan.so.1`. The CLI runtime copies use separate debug files linked through `.gnu_debuglink` to reduce binary hashing time. The verification used `detect_leaks=1:halt_on_error=1:detect_stack_use_after_return=0:malloc_context_size=10` for ASan and `print_stacktrace=1:halt_on_error=1` for UBSan, with separate per-process report paths. The optional ASan stack-use-after-return mode was disabled after profiling found that fake-stack allocation dominated executable hashing.

ASan identified reentrant loader allocation in the test clock shim on the initial pass. The shim now calls the Linux clock syscall directly. Two fixture timeouts use a fourfold allowance in sanitizer mode to accommodate binary hashing and instrumented execution.

The final standalone tests exited 0 in 0.063 s, 3.674 s, 0.545 s and 6.011 s respectively in the binary order above. `ctest --test-dir build/engine-asan --output-on-failure --parallel 1` passed **7/7** in **117.05 s**. The final pass emitted zero ASan, leak or UBSan reports. [Sanitizer build and final suite](/home/prologue/build/r4-logs/asan-closure.log)

## Artifacts and source audits

| Canonical static artifact | Bytes | Delta from Round 3 | SHA-256 |
| --- | ---: | ---: | --- |
| `build/engine-rel/prologue` | 7,355,240 | +68,480 | `927f9958451274812bca38fc160420ed6484a4e7174d62026c864831ee8762d1` |
| `build/engine-rel/prologue_local_graphs` | 5,083,696 | −64,320 | `b954f147e542492d20deeb9d03c7dc6cc71e0575d67c4b3bdfc1a8024318814a` |

Both artifacts are mode `0555` AArch64 ELFs with zero `PT_INTERP`, `PT_DYNAMIC` and `DT_NEEDED` entries. They are byte-identical across the two Release builds and both passed a bare-host `--version-json` smoke check. Catalog byte counts are `(1, 1, 1, 0)` in the order `prologue × cost families`, `prologue × SGLang contract`, `prologue_local_graphs × SGLang contract`, `prologue_local_graphs × cost families`.

All 67 compile commands in each Release build contain the requested stack flags and fortification level 3. Both dynamic `prologue` binaries have RELRO, immediate binding, a non-executable stack and the fortified `__recv_chk@GLIBC_2.17` import. [ELF, catalog and compile-command checks](/home/prologue/build/r4-logs/artifacts.log)

- `sglang_contract.json` SHA-256 is `9cf2cd05396f2e3fc82e6d9f9807cae4a46a4d5b71526ce5c8a861dfbe1462da`.
- `cost_families.json` SHA-256 is `671453e4faad5240c268606666fd61295527c3386cf5cf0165b8c94900298199`.
- Ruff 0.15.20 passed on `src/python` and `src/engine/tests`. The modified and added Stage 1–3 Python files have zero postponed annotation imports. The source tree has zero `__pycache__` directories and `.pyc` files. `git diff --check` passed.
