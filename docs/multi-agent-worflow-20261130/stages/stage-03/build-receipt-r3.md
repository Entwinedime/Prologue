# Stage 3 Round 3 build receipt

Implemented and verified on 2026-12-02 in `/home/prologue` on `refactor/clean-architecture` at HEAD `2ff6b63131c84cdf6a318b83c48b4ee3d605df93`. [Build brief](brief-build-r3.md) · [Round 2 rulings](rulings-r2.md) · [Stage 3 specification](spec.md)

## Implementation

- **R2-MF-01.** Every rank enters a blocking idle park after local drain. The CPU metadata adapter waits unfinished out-of-flow async sends before the park. The PD adapter exchanges packets before parking and after resuming. The Broker gives parked ranks 500 ms to confirm local scheduler, PP, and PD drain. It verifies the Broker queues and rank exits before acknowledging reset in the old epoch.
- **R2-MF-02.** Already-committed misses contribute a negative witness when their readiness is later in virtual time. A same-ns later microstep contributes neither a tie nor a pending candidate. Completion margins use the originating query ID and sample. PD queries name the transition from the native polling phase, and candidate selection excludes notices registered after the sample.
- **R2-MF-03.** Task and participant qualification precede Broker connection. A Worker connection that has yet to complete its first handshake closes without a reset or teardown turn. Cancelling an expansion reports successful cleanup while preserving the warm Broker for the next simulation.
- **R2-MF-04.** Whole-turn qualification covers SGLang action conditions, typed parameters and work operands, and distinct completion producers. Priming uses an explicit operation allowlist and charges Worker reply microsteps to the same-ns budget.
- **R2-MF-05.** Collective operations and transport channels are qualified against observed parallel group roles, declared membership, and PP or PD routes. Resident structural gaps derive page coverage from the live KV pool and validate request identities, slot ordinals and allocated extents. Measured gap scans use the next matching step's bindings for eligible actors without advancing their measured cursors. Execution input detection uses parsed JSON fields and supports dictionary records through 64 MiB, other records through 8 MiB, and streams through 256 MiB.
- **R2-MF-06.** The Python client enforces canonical output and gate order, positive miss counts, lowercase layout digests, and the closed structural and cost gap bodies. Rank crashes return a correlated Worker diagnostic that preserves the rank and exit code through Management. Warm reuse checks the target against the control image. Exploration recovers attempt and per-session container ledgers under its lock. Footer replacement invalidates the prepared publication before truncating it.

## Regression evidence

- **R2-SI-01.** CPU rank fixtures run TP=2 and PP=2 with a metadata broadcast and out-of-flow async send, and run Prefill/Decode with a consumed acknowledgement. Each fixture reaches `done` in epochs 1 and 2, with resets acknowledged in their old epochs. A parked rank reporting a live PD publication causes `control_reset_failed`. A post-priming rank exit retains the rank and exit code in the Management diagnostic.
- The C++ timeline samples a callback committed at `{0, 1}` from `{0, 0}` and observes zero ties and zero unresolved misses. The resident query fixture reads two completed signals at one virtual nanosecond. Its witness identifies query action 1 and excludes the signal committed in an intervening microstep.
- Deterministic I/O barriers cancel a connected pre-hello simulation and a stateless expansion with a warm Broker. The former closes cleanly and a new Broker serves the next job. The latter leaves the warm Broker available at epoch 2.
- Mixed resource/action and resource/priming-wake turns emit correlated errors with no resource change trace or published business output. An unbounded priming clock loop stalls at the configured budget. The quota fixture leaves enough space for the result after early trace records and then fails final trace sealing without publishing either file.
- The Python decoder rejects noncanonical final and partial output ordering, noncanonical gate ordering, a zero pending miss count, a nonhex layout ID, and an empty structural gap body. Live KV fixtures reject a wrong slot and a token extent beyond allocation even with caller-supplied page geometry.
- Both images imported an exact 67,108,864-byte monolithic measured input with an escaped `actors` key, exported a 67,108,329-byte context dictionary record, and replayed the JSONL stream successfully.

## Container gates

Both images ran with `--runtime runc --network none -e PYTHONDONTWRITEBYTECODE=1`, the repository mounted at `/workspace`, and GCC 13.3.0. Ubuntu 22.04 used the offline GCC 13.3 sysroot at `/toolchain` with a second workspace mount and a writable `/toolchain/tmp`. Verification used zero accelerator card-seconds.

| Image | Python | Release build directory | Full Release rebuild | Header audit | Compiler warnings |
| --- | --- | --- | ---: | --- | ---: |
| `prologue-modeling:ubuntu24.04` | 3.12.3 | `build/engine-rel` | 33.807 s | 62 headers and 56 sources | 0 |
| `prologue-sglang-env:ubuntu22.04` | 3.11.15 | `build/engine-rel-py311` | 65.527 s | 62 headers and 56 sources | 0 |

Each full rebuild and explicit build of `prologue`, `prologue_static`, `prologue_local_graphs_static`, `stage3_timeline` and `stage1_header_check` exited 0. The standalone `stage1_header_check` also exited 0 in both images with zero forbidden-construct findings.

| Image | Standalone timeline default | Timeline `0x33A1` | Timeline `0x33B2` | Parallel CTest default | CTest `0x33A1` | CTest `0x33B2` | CLI self-check |
| --- | ---: | ---: | ---: | ---: | ---: | ---: | ---: |
| Modeling | 0.337 s | 0.334 s | 0.336 s | 7/7 in 1.75 s | 7/7 in 1.78 s | 7/7 in 1.75 s | 7/7 in 2.546 s |
| SGLang | 0.335 s | 0.333 s | 0.334 s | 7/7 in 1.90 s | 7/7 in 1.91 s | 7/7 in 1.89 s | 7/7 in 2.719 s |

Each image ran the three CTest seeds consecutively. The default seed was `0x535441474533`. All standalone runs were below 1.0 s, all CTest runs were below the 2.0 s hard limit, and both CLI gates were below 5.0 s. The modeling image exceeded the 1.65 s target on its regular filesystem. A separate modeling run with `/tmp` on tmpfs reported 1.65 s, 1.70 s and 1.56 s for the same three seeds.

```bash
cmake --build "$B" -j 24
cmake --build "$B" --target prologue prologue_static prologue_local_graphs_static stage3_timeline stage1_header_check -j 24
cmake --build "$B" --target stage1_header_check
env -u PROLOGUE_PBT_SEED "./$B/stage3_timeline"
PROLOGUE_PBT_SEED=0x33A1 "./$B/stage3_timeline"
PROLOGUE_PBT_SEED=0x33B2 "./$B/stage3_timeline"
env -u PROLOGUE_PBT_SEED ctest --test-dir "$B" --output-on-failure --parallel 7
PROLOGUE_PBT_SEED=0x33A1 ctest --test-dir "$B" --output-on-failure --parallel 7
PROLOGUE_PBT_SEED=0x33B2 ctest --test-dir "$B" --output-on-failure --parallel 7
PYTHONPATH=/workspace/src/python python3 -m prologue self-check --build-dir "$B"
```

## Source and artifact checks

- Ruff 0.15.20 passed on all 10 Round 3 Python files in both images. The audit found zero future annotation imports across 41 Stage 3 Python files and zero `__pycache__` or `.pyc` artifacts under `src/`. `git diff --check` passed in both containers and on the host.
- Both static targets are ELF64 AArch64 executables with zero `PT_INTERP`, `PT_DYNAMIC`, and `DT_NEEDED` entries. Each binary is byte-identical across the images.
- `prologue_static` is 7,286,760 bytes with SHA-256 `7c98859ef092926c747cdd654932b2a9c251bf2e02329552695db352c909276a`.
- `prologue_local_graphs_static` is 5,148,016 bytes with SHA-256 `6d130b2b6b518eadffb9f10fb0fa44f6e931b5c3fe1d9f54870fbd0c556b9a9e`.
- `src/shared/sglang_contract.json` has the required SHA-256 `9cf2cd05396f2e3fc82e6d9f9807cae4a46a4d5b71526ce5c8a861dfbe1462da`. `src/shared/cost_families.json` has SHA-256 `671453e4faad5240c268606666fd61295527c3386cf5cf0165b8c94900298199`.
