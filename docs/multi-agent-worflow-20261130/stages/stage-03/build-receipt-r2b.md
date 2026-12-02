# Stage 3 Round 2 Sub-Wave 2B build receipt

Implemented and verified on 2026-12-02 in `/home/prologue` on `refactor/clean-architecture`, whose HEAD was `2ff6b63131c84cdf6a318b83c48b4ee3d605df93`. The implementation builds on Sub-Wave 2A. [Build brief](brief-build-r2b.md) · [Round 1 rulings](rulings-r1.md) · [Sub-Wave 2A receipt](build-receipt-r2a.md)

## Implementation

- **R1-MF-02.** `ResidentClient` accepts server-clamped frame limits within the advertised range. Pending calls retain the requested job kind, outputs and PollMargins flag. The client checks closed, operation-specific terminals, requested output roles and paths, receipt types, inline structural gaps, partial outputs, gate summaries and seven-field margin witnesses.
- **R1-MF-05 and R1-MF-06.** The Broker checks whole reply batches for unique live call IDs, expected result types and payloads, and bootstrap plan agreement before applying any reply. Teardown never delivers successes to rank pipes. Reset settles terminal idle/input parks, rejects outstanding work or undelivered state in the old epoch, and retires the world on failure. Unexpected pipe EOF or child exit produces a Broker error with rank and exit status and a Management error diagnostic. Native worker cleanup checks spontaneous exits and allows a shared 250 ms grace window between termination and forced kill.
- **R1-MF-07 and R1-MF-11.** Async metadata waits capture the active wait context and send its frozen `protocol` record immediately before the unchanged `transport.wait` call. Blocking send and receive consume the service interval declared at post. The PD adapter and controller agree on the initial sender `kv_ready` transition at `WaitingForInput`, the sender's subsequent `kv_success` phase, and the receiver's `kv_success` gate. The controller associates samples with the originating query action.
- **R1-MF-14.** Prediction targets classify allowance and control timeouts, and both target evidence and autonomous verification read `cost_diagnostic.error`. Structure verification reports the native bounded `rejected_layout` as the first rejected action. Exploration assigns successive targets to worker slots with independently owned resident sessions. Each slot reuses its cached engine and compatible Broker across completed epochs and replaces the Broker after retirement. Session shutdown and temporary resource cleanup are managed by `ExitStack`.

## Production-path acceptance

- The real Management connection rejects the oversized escaped nonce and accepts a valid hello on the same socket. A framed peer fixture checks clamped negotiation and rejects malformed and mismatched results.
- Single-call invalid resource turns and mixed resource/action or resource/wake turns return the exact correlated failure terminals. The staged trace has no resource mutation record, publication leaves no visible artifact, and a separate live-rank teardown probe confirms that a supplied success is withheld.
- The real Broker observes a post-priming `os._exit(1)` and Management returns a structured `io` diagnostic. A dirty reset returns `control_reset_failed` in the old epoch and closes the connection.
- The measured result size fits the test allowance. Adding a trace produces `allowance_exhausted`, and the result, trace and new staging parent are absent.
- Deterministic I/O barriers cancel jobs during trace writes, execution-input writes and post-simulation sealing. The terminals retain the actual ingress witness and incomplete stream receipts. A failing Broker teardown produces `cleanup_confirmed: false`.
- Two ranks consume action, input, async CPU post/wait, notification and transfer conditions from the monolithic fixture and replay them from `prologue.execution_inputs.v2` with the same 37 ns result. Distinct post and wait contexts are required by the measured fixture. A rejected layout reaches the production structure verifier with both layout IDs.
- Exploration records one engine PID and Broker epochs `1 → 2 → 3`, then epoch `1` on a replacement Broker after a gap. The cardless CLI exercises `--storage-bytes 0` for both a completed job and a cost diagnostic. A separate host smoke uses the production Docker launcher with deterministic rank fixtures and checks zero-quota tmpfs cleanup, resident reuse and Broker replacement. The PyTorch wait-site smoke passed in the SGLang image with device-backend autoload disabled.

The acceptance cases use CPU rank fixtures. The PD phase check compares the adapter and controller implementations. All verification used zero accelerator card-seconds.

## Container gates

Both containers ran with `--runtime runc --network none`, `PYTHONDONTWRITEBYTECODE=1`, GCC 13.3.0 and Release flags. The workspace was mounted at `/workspace`. Ubuntu 22.04 used the offline Wave 1 GCC sysroot at `/toolchain`, a second workspace mount at `/toolchain/workspace`, and a writable tmpfs at `/toolchain/tmp`.

| Image | Python | Build directory | Release rebuild | Header audit | CLI self-check |
| --- | --- | --- | ---: | --- | ---: |
| `prologue-modeling:ubuntu24.04` | 3.12.3 | `build/engine-rel` | 5.331 s incremental | 62 headers, 56 cleanroom sources | 7/7 in 2.328 s |
| `prologue-sglang-env:ubuntu22.04` | 3.11.15 | `build/engine-rel-py311` | 62.701 s | 62 headers, 56 cleanroom sources | 7/7 in 2.547 s |

The Release builds reran the audit, and the explicit `stage1_header_check` targets exited 0. The logs contained zero compiler warnings and zero forbidden-construct findings.

| Python | Default seed `0x535441474533` | `0x33A1` | `0x33B2` |
| --- | ---: | ---: | ---: |
| 3.12.3 | 7/7 in 1.55 s | 7/7 in 1.60 s | 7/7 in 1.55 s |
| 3.11.15 | 7/7 in 1.73 s | 7/7 in 1.87 s | 7/7 in 1.80 s |

```bash
cmake --build "$B" -j 24
cmake --build "$B" --target stage1_header_check -j 24
ctest --test-dir "$B" --output-on-failure --parallel 7
PROLOGUE_PBT_SEED=0x33A1 ctest --test-dir "$B" --output-on-failure --parallel 7
PROLOGUE_PBT_SEED=0x33B2 ctest --test-dir "$B" --output-on-failure --parallel 7
PYTHONPATH=/workspace/src/python python3 -m prologue self-check --build-dir "$B"
```

## Source and artifact checks

- Ruff and syntax checks passed for all 13 Python files touched by 2B in both containers. Those files contain zero `from __future__ import annotations` imports, and there were zero `__pycache__` or `.pyc` artifacts under `src/`. `git diff --check` passed.
- Both static binaries are byte-identical across the two builds. `readelf` found zero `PT_INTERP`, `PT_DYNAMIC` and `DT_NEEDED` entries. `prologue_static` remains 7,279,400 bytes with SHA-256 `684bdff2caba084fcc90843e1755bb194482a90cec0262dbe7379d75f7a4960c`. `prologue_local_graphs_static` remains 5,081,488 bytes with SHA-256 `3938b442b69bb77792601f2ee4a9d2ba680152bd11448e5dc6b20e5458f9c8d8`.
- `src/shared/sglang_contract.json` SHA-256 `9cf2cd05396f2e3fc82e6d9f9807cae4a46a4d5b71526ce5c8a861dfbe1462da`.
- `src/shared/cost_families.json` SHA-256 `671453e4faad5240c268606666fd61295527c3386cf5cf0165b8c94900298199`.
