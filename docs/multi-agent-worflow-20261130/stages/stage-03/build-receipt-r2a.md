# Stage 3 Round 2 Sub-Wave 2A build receipt

Built and verified on 2026-12-02 in `/home/prologue` on `refactor/clean-architecture` at `2ff6b63131c84cdf6a318b83c48b4ee3d605df93`. The changes implement the 2A scope in [the build brief](brief-build-r2a.md) and [the Round 1 rulings](rulings-r1.md).

## Implementation

- **R1-MF-01, R1-MF-02, R1-SI-01.** Management checks the escaped nonce and serialized reply before accepting a handshake. The reactor reads while writes are queued, bounds each client's queue, and correlates DOM conversion failures when the JSON frame contains one valid request ID. It closes the connection when a reused ID aliases an outstanding reply. Unix socket connects handle interruptions and pending connects. Conflict and quota diagnostics point to the applicable request fields.
- **R1-MF-03.** Trace and execution-input streams seal and sync before the job takes the publication phase. Their files publish ahead of result or gap documents. A failed publication unwinds its new files and empty parents. Cancellation retains the pre-revocation poll snapshot, reseals available partial streams with `complete: false`, and reports whether Worker retirement was confirmed. The trace reader accepts both sealed complete traces and legacy end records.
- **R1-MF-04.** Asset digests and parsing use the same in-memory bytes, and lazy performance binding uses the retained parsed snapshot. Dense pools reject capacities above 16,777,216 units before allocation.
- **R1-MF-05, R1-MF-07, R1-MF-08, R1-SI-03.** Worker turns qualify typed action parameters, rank transitions, resources and communication before admission. Resource allocation and declaration use prepared plans. Coalesced operations that depend on earlier updates use isolated staged state. The controller reserves query reads at admission and queues success replies locally. Structural gaps retire the Broker while preserving the gap outcome. Wait context is qualified against its same-turn ticket. Communication checks declared membership, endpoint direction, receive byte arithmetic and split transpose. Internal transport pairing includes group membership, and the trace retains the original five-field key for existing measured verification.
- **R1-MF-09, R1-MF-10, R1-MF-11, R1-SI-04.** Rank-local resource authority records issued slot leases and single-use eviction grants. KV binding requires an explicit pin on a cached prefix. Event retention uses explicit leases. The session drains ready same-time work before publishing Worker replies and charges reply-driven microsteps to the shared budget. Ingress polling uses the sorted cursor and precomputed ties. PD PollMargins uses the originating query action, its sample position, and the transition being polled.
- **R1-MF-12, R1-MF-13, R1-MF-14, R1-SI-02, R1-SI-05, R1-SI-06.** Production and tests share frontier scanning and deduplication. Gap summaries include request progress, scan bounds and truncation. Build and probe share physical geometry and current-cut recipe qualification. Measured layout divergence carries a bounded diagnostic witness. Execution-input JSONL uses 8 MiB record bounds and per-entry dictionaries, with a 256 MiB aggregate measured-stream import budget. Template gap code lives below serving. The arithmetic header documents both overflow codes. PBT Family 1 now checks randomized multi-page radix splits against an independent shared-page oracle.

## Container gates

Both images used GCC 13.3.0, Release with `-Werror`, `--runtime runc --network none`, `PYTHONDONTWRITEBYTECODE=1`, and the workspace mounted at `/workspace`. Verification used zero accelerator card-seconds. Ubuntu 22.04 reused the offline Wave 1 GCC sysroot at `/toolchain`, with a workspace mount at `/toolchain/workspace` and writable tmpfs at `/toolchain/tmp`.

| Image | Python | Build directory | Full build wall (s) | CLI self-check wall (s) |
| --- | --- | --- | ---: | ---: |
| `prologue-modeling:ubuntu24.04` | 3.12.3 | `build/engine-rel` | 32.713 | 2.238 |
| `prologue-sglang-env:ubuntu22.04` | 3.11.15 | `build/engine-rel-py311` | 65.991 | 2.601 |

The following commands exited 0 in both containers. The two test commands ran with the default seed and with `PROLOGUE_PBT_SEED=0x33A1` and `0x33B2`.

```bash
cmake --build "$B" -j 24
cmake --build "$B" --target stage1_header_check -j 24
"./$B/stage3_timeline"
ctest --test-dir "$B" --output-on-failure --parallel 7
PYTHONPATH=/workspace/src/python python3 -m prologue self-check --build-dir "$B"
```

Both full builds produced `prologue`, `prologue_static`, `prologue_local_graphs_static` and `stage3_timeline`, and audited **62 standalone headers and 56 cleanroom source files**. The explicit header-audit target passed in each image. Both CLI self-checks reported 7/7.

## Seeded tests

| Python | Seed | Timeline wall (s) | Interior splits | CTest result | CTest wall (s) |
| --- | --- | ---: | ---: | --- | ---: |
| 3.12.3 | `0x535441474533` (default) | 0.324 | 156 | 7/7 passed | 1.517 |
| 3.12.3 | `0x33A1` | 0.325 | 152 | 7/7 passed | 1.624 |
| 3.12.3 | `0x33B2` | 0.324 | 162 | 7/7 passed | 1.521 |
| 3.11.15 | `0x535441474533` (default) | 0.326 | 156 | 7/7 passed | 1.731 |
| 3.11.15 | `0x33A1` | 0.325 | 152 | 7/7 passed | 1.725 |
| 3.11.15 | `0x33B2` | 0.326 | 162 | 7/7 passed | 1.740 |

The timeline runs passed the deterministic vectors and the resource/hazard, fixed-point/budget, lease/recycling and poll-margin oracles. Added vectors cover unpinned prefix binding, oversized input records, a timed wait with different execution context from its untimed post, and release of transport leases after both tickets are consumed. Resident tests cover escaped nonce rejection followed by successful handshake, correlated duplicate-key and integer-overflow diagnostics, invalid single-call and mixed Worker turns, quota rollback, post-simulation cancellation during trace sealing, measured dictionary round-trip, and gap summary and recipe data.

## Static binaries and source hygiene

Both containers produced byte-identical AArch64 ELF64 executables. `readelf` found zero `PT_INTERP`, `PT_DYNAMIC` and `DT_NEEDED` entries. The canonical copies had mode `0555` and matched their corresponding link outputs.

| Target | Bytes | Change from Wave 4 | SHA-256 | Embedded SGLang / cost catalogs |
| --- | ---: | ---: | --- | --- |
| `prologue_static` | 7,279,400 | +149,936 | `684bdff2caba084fcc90843e1755bb194482a90cec0262dbe7379d75f7a4960c` | 1 / 1 |
| `prologue_local_graphs_static` | 5,081,488 | +3,648 | `3938b442b69bb77792601f2ee4a9d2ba680152bd11448e5dc6b20e5458f9c8d8` | 1 / 0 |

Build ID `Linux-aarch64-GNU-13.3.0-Release-86c896461a02f8184e9a3736ce6cc72b4f41e8deb11bb3149096049570eb08a5`.

The source audit found zero `nlohmann`, `core/legacy/`, exception keywords, `without_fields` or post-hoc `.members().erase()` in the cleanroom scopes. The template tree had zero serving includes, and `prologue_templates` had zero serving sources. `git diff --check` passed. The final scan found zero `__pycache__` directories or `.pyc` files under `src/`.

- `src/shared/sglang_contract.json` SHA-256 `9cf2cd05396f2e3fc82e6d9f9807cae4a46a4d5b71526ce5c8a861dfbe1462da`.
- `src/shared/cost_families.json` SHA-256 `671453e4faad5240c268606666fd61295527c3386cf5cf0165b8c94900298199`.
