# Stage 2.5(c) Improvement Build — Wave 2 Task Specification (`Python 3.11+ Deepening, Dual-Python <1.65s CTest, Python PBTs & Paradigm v2.0`)

## 0. Context, Ground Rules & Skill Activation

You are executing **Wave 2 of 2** of the Stage 2.5(c) retroactive 9-skill improvement build on `/home/prologue` (`refactor/clean-architecture`), directly atop Wave 1's completed C++23 improvements and `build/clean-stage2` binaries.
Before editing, load the matching global skills from `/root/.codex/skills/` (`codebase-design` + `DEEPENING.md`, `ponytail`, `python-dev` + `references/{patterns,external-io}.md`, `modern-python`, `property-based-testing`, `systematic-debugging`, `verification-before-completion`) alongside `/home/prologue/.agents/skills/modern-code-paradigm/SKILL.md`, and read:
- `/home/prologue/docs/multi-agent-worflow-20261130/stages/stage-02.5c/review-debate-r1.md`
- `/home/prologue/docs/multi-agent-worflow-20261130/stages/stage-02.5c/build-receipt-r1-wave1.md`
- `/home/prologue/docs/multi-agent-worflow-20261130/stages/stage-02.5c/debate-r1-sol.md` (Q4–Q6)
- `/home/prologue/docs/multi-agent-worflow-20261130/stages/stage-02.5c/debate-r1-carbon.md` (Q4–Q6)
- `/home/prologue/docs/multi-agent-worflow-20261130/stages/stage-02.5c/debate-r1-neon.md` (Q4–Q6)

### Strict Boundaries
- **NEVER read or touch**: `.personal/`, `docs/note.md`.
- **READ-ALLOWED, WRITE-FORBIDDEN**: `third_party/sglang` (`4e155ecc`), `src/shared/cost_families.json`, `docs/windows/`, `data/`.
- **NEVER run `git commit` or `git push`**, and use **0 NPU card-seconds** (`--runtime runc --network none`).

---

## 1. Mandatory Implementations (`MF-25C-06` through `MF-25C-11`)

### 1.1 `MF-25C-06` — `common/schema.py`, `common/sglang_contract.py` & Stage 1–2 Python Boundary Purity
1. **`src/python/prologue/common/schema.py`**:
   - Delete bare `if schema is object:` (`object` remains valid as the input parameter annotation of `parse_as(schema, raw: object, ...)`). Provide an explicit closed recursive `JsonValue` schema plan and an explicit validated immutable `OpaqueJson` marker ONLY for genuinely uninterpreted subdocuments.
   - Fix `to_wire`: check `is_dataclass(value) and not isinstance(value, type)` (raise `TypeError` if given a `type`), recurse into both `list` and `tuple` (`isinstance(value, (list, tuple))`), handle `Enum` before `str`, and extract canonical byte sorting into a cycle-free leaf helper shared by `io.py` & `schema.py` (no lazy circular import inside `frozenset` serialization).
   - Accept `type(raw) in (dict, MappingProxyType)` in mapping/dataclass decoders.
   - Add `allow_extra: bool = False` to `parse_as` for documented additive wire envelopes (`--version-json`, `increment.py` receipts), deleting the 3 manual dict-slicing workarounds (`increment.py`, `native.py`, `templates.py`).
   - Enforce **unknown-keys -> missing-required-keys (in declaration order) -> field-values** precedence in dataclass/record compilation.
   - Keep `ErrorCode(str, Enum)` in `common/diagnostic.py` (`str(ErrorCode.INVALID_VALUE) == "ErrorCode.INVALID_VALUE"`).
   - Remove `from __future__ import annotations` from Stage 1–2 touched Python files (`common/observation.py`, `sglang/shared/calls.py`, `sglang/shared/pipeline_calls.py`, etc., quoting forward refs if needed) and ensure public/modified Zone 1–2 functions have parameter & return type annotations.
2. **`src/python/prologue/common/sglang_contract.py`**:
   - Freeze `raw = bytes(raw)` at `_decode` ingress before hashing/decoding (closing `bytearray` mutation drift) and cache `raw_sha256` / `identity` on the immutable contract owner.
   - Replace the 9 `object`-typed ceremony DTO shells (`20/29` `object` fields) with concrete typed dataclasses + `StrEnum` domains (`ActionRole`, `Direction`, `PortUse`, `SignalGate`, `CollectiveRule`, `OpcodeRole`), matching C++ `adapters/sglang/contract.cpp` per-row diagnostic precedence (`ports` absent + `operation=""` MUST report `/collective_payload_consistency/0/ports` in both languages!) while preserving the 8 historic aggregate pointers.

### 1.2 `MF-25C-07` — Python Containment vs. Masking & Atomic `patch_4e155ecc.py` Staging
1. **`src/python/prologue/integrations/frameworks/sglang/abi/native_patch.py` (`activation()`)**:
   - Latch incomplete activation fail-closed on ANY error (`remember_failure`), translate *only* expected foreign ABI/module/signature/I/O failures to `ContractError(ErrorCode.UNSUPPORTED_ABI, ...)`, and **bare-`raise` unexpected programmer exceptions (`KeyError`, `TypeError`, `AttributeError`, `AssertionError`)** preserving their original type and traceback! Distinguish latched `UNSUPPORTED_ABI` from latched unexpected failure on subsequent calls.
2. **`abi/hooks.py` & `src/python/prologue/verification/`**:
   - In `abi/hooks.py:184-197`, stage required target validation cleanly and narrow alias `setattr` exception handling strictly to documented read-only foreign module aliases (never swallowing programmer bugs in hook installation), preserving primary + cleanup errors if both fail.
   - Narrow all **9 broad `except (OSError, ValueError, KeyError, [IndexError,] TypeError)`** blocks across `src/python/prologue/verification/` (`core/source.py` ×5, `structure/local_graphs.py` ×2, `structure/execution_inputs.py` ×1, `autonomous/autonomous.py` ×1) by validating input structures via `read_worker` / `parse_as` at ingress and catching only declared I/O/decode/contract errors so internal `KeyError`/`TypeError`/`AttributeError`/`AssertionError` propagate!
3. **`abi/patch_4e155ecc.py`**:
   - Stage each patched file into an adjacent temporary file with preserved permissions, flush, and `os.replace(...)` atomically so an interrupted offline run leaves a clean mix of whole preimages/postimages admitted on retry; bound `git` subprocess calls with timeouts.

### 1.3 `MF-25C-08` — Release Tree Durability, Single-Owner Typed Publication Envelope & Receipt Deduplication
1. **Bottom-Up Directory `fsync` Durability (`common/io.py`, `host/libraries/store.py`, `host/libraries/release.py`)**:
   - Before swapping `current.json` in `store.py`, `fsync` newly created/modified staging directories bottom-up ending at the generation directory and `releases/` (and `fsync` the destination parent directory after fixed-release rename in `release.py`, plus parent directory sync on journal cleanup). Retain selected candidate if post-swap parent sync fails, and add fault-injection ordering tests.
2. **Complete Typed Envelope in `host/libraries/release.py` & `templates.py`**:
   - Validate all Python-consumed legacy, split-shard, and addressed v2 fields (`legacy_projection`, `objects.{definitions,interfaces,frames,entries}`, `bindings`, `member_interfaces`, `sources`, `overlaps`, `import_receipts`) through typed frozen `slots` schemas at ingress so malformed legacy (`{"entries":[{"action":"output_skip"}]}`) or rehashed malformed addressed documents ALWAYS raise `ContractError` with exact RFC 6901 pointers (zero raw `KeyError`/`TypeError`!).
   - Consume the parsed immutable objects directly (delete dead code at `release.py:98`, eliminate `.document() -> parse_as` double round-tripping in `write_shard`/`publish`/`TemplateCatalog`, delete the `_Initialization` `object`-typed no-op round-trip in `templates.py`, and keep native `sglang::read_library` authoritative for causal/rebind/overlap semantics).
3. **Duplicate Receipt Query Rejection (`host/libraries/increment.py`)**:
   - Reject duplicate query digests at ingress (even with identical answers) with `ContractError(ErrorCode.CONFLICT, ..., f"/queries/{index}")`, and strictly validate every supported answer variant (`selected`, `unselected`, etc.) at ingress.

### 1.4 `MF-25C-09` + Python Half of `MF-25C-10` — Dual-Python `< 1.65 s` CTest Optimization & Seeded Python PBTs
1. **Wall-Clock Optimizations**:
   - `host/runtime/native.py`: On the hard-link path in `_slot()`, check `os.lstat(self.binary)` (`S_ISREG` + `(st_dev, st_ino) == self.inode`), call `os.link(self.binary, path, follow_symlinks=False)`, and perform the single `O_NOFOLLOW` + `LOCK_SH` + `_identity(pinned) == (self.inode, self.sha256)` verification on `pinned` (keeping full `_open_binary` + verified copy fallback on `EXDEV`/`EACCES`/`EPERM`), and delete the dead Python 3.10 `_digest` fallback!
   - `common/io.py`: Fuse `_validate` + `encode` inside `canonical_utf8` into a **single recursive pass** preserving exact depth/node/byte limits, `bool` vs `int64` range checks, `_canonical_real` binary64 formatting, `encode_basestring` + strict UTF-8 NUL/surrogate rejection, and sorted key order.
   - `src/engine/tests/stage2.py` (`sglang_contract` & `template_closure`): Batch the 14 `stage2_sglang_consumer` contract vectors into a single multi-arg process invocation (using Wave 1's multi-file support) and run `dual_worker_publication` concurrently via `ThreadPoolExecutor(max_workers=2)`. Also note Wave 1's `stage2_templates_consumer` binary now runs in `0.442 s` with the new C++ PBTs (`ctest` was `2.294 s` before Python optimizations): launch `stage2_templates_consumer` concurrently alongside the independent Python fixtures in `template_closure` (and if needed, trim redundant inner-loop setup in `stage2_templates.cpp` without removing any regime) so **every** suite in `ctest --parallel 5` finishes `< 1.65 s` on BOTH Python 3.12.3 and Python 3.11.15!
2. **Python Seeded Property-Based Tests (`stage1.py` & `stage2.py`, zero subprocess sprawl)**:
   - Fix `stage1.py:399-401` (`N-03`) to verify exact float **magnitude/bits** (`struct.pack`) in wire roundtrips, add 64+ seeded recursive trees (`random.Random(20261202)`) + 1 batched C++/Python `content_id` parity check across all 11 `DigestDomain`s + 12 seeded release-capture triples (`0x25C010`).
   - Add in-process seeded state/transaction properties (`random.Random(0x25C040)`) in `stage2.py` covering `PipelineSlot` (`pending`/`no_batch`/`selected`/`empty_sync` + independent retirement + listener/cleanup failure LIFO teardown), schema field/bytearray mutations, `increment.py` receipt joins & duplicate-query conflicts, and publication directory-`fsync` ordering / programmer-exception propagation in `native_patch.activation()`.

### 1.5 `MF-25C-11` — Upgrade `.agents/skills/modern-code-paradigm/` (`v2.0`) & `docs/review-contract.md` §3.3
Apply the reconciled Q6 `v2.0` upgrades across:
1. `/home/prologue/.agents/skills/modern-code-paradigm/SKILL.md` (`Revision: 2.0`, updated Section 2 GCC 13.3 / Python 3.11 matrix removing `collect_vector` prescription and adding 8 B boxed `Diagnostic` + `from __future__` / `schema is object` bans; tightened Laws 1, 3, 4, 6; **Law 7: Module Depth, Deletion Test & Two-Adapter Seams**; **Law 8: Proof Lifetime & Failure Atomicity**; **Law 9: Zero-Dependency Seeded Algebraic Verification**).
2. `/home/prologue/.agents/skills/modern-code-paradigm/references/cpp23-boundaries.md` (8 B copyable cold-boxed `Diagnostic`, value-domain `SelectionGap`, sequential dependent reads, checked narrowing, opt-in `IndexedTable` `>= 2` callers, `expected::operator->` temporary borrow pitfall, single-owner dynamic qualification & concrete witness cycle certification).
3. `/home/prologue/.agents/skills/modern-code-paradigm/references/python311-boundaries.md` (**remove `from __future__ import annotations`** and **remove single-implementer `SlotState(Protocol)` / `with_selection`**, replacing with mutable-identity `@dataclass(slots=True)` `PipelineSlot` + frozen `Selection` variants; corrected `to_wire`, `dict | MappingProxyType`, required-key-before-value precedence, `JsonValue`/`OpaqueJson`, fail-closed latch + bare `raise`, bottom-up dir `fsync`, single-pass `canonical_utf8`).
4. `/home/prologue/.agents/skills/modern-code-paradigm/references/codex-guardrails-and-gates.md` + **new `/home/prologue/.agents/skills/modern-code-paradigm/references/algebraic-verification.md`** (linked from `SKILL.md` §5; full-tree Python scan over all of `src/python/prologue`, cleanroom accessor/narrowing/orphan-header checks as review prompts paired with public negative tests, dual-interpreter timing & ELF size receipt rules, and `edges ∪ work` DAG reachability / constructive PBT patterns).
5. `/home/prologue/docs/review-contract.md` §3.3 (4 crisp clauses aligned strictly to **`D4`**, **`D5/D6`**, **`D7/D8`**, and **`D9`**, NEVER inventing `D10`).

---

## 2. Full Stage 2.5(c) R1 Acceptance Verification & Receipt (`stages/stage-02.5c/build-receipt-r1.md`)

Run fresh end-to-end verification (`--runtime runc --network none`, `0` NPU card-seconds, assertions ON):
1. Rebuild `/workspace/prologue/build/clean-stage2` if any C++/CMake file changed (`0` warnings under `-Werror`, `stage1_header_check` PASS, `0` orphan headers in `core/contracts/`, static AArch64 ELFs `0555` `(1,1,1,0)` with before/after byte delta recorded).
2. Run **3 consecutive `ctest --output-on-failure --parallel 5` runs on Python 3.12.3** (`prologue-modeling:ubuntu24.04`) AND **3 consecutive runs on Python 3.11.15** (`prologue-sglang-env:ubuntu22.04` interpreter against the same GCC 13.3 build): confirm **5/5 PASS and `< 1.65 s` target (`< 2.0 s` hard ceiling)** on **both** interpreters, recording all 6 raw wall times!
3. Verify offline wheel install + `prologue-cli self-check --build-dir build/clean-stage2` (`< 5.0 s`) on **both** Python 3.12.3 and Python 3.11.15, portable import isolation (`0` `torch`/`torch_npu`/`sglang`/`acl`), bare-host smoke on openEuler 22.03, and cold `docker build --network none --no-cache --target sglang-patched --build-arg SGLANG_REVISION=4e155ecc31af486c2878af4943a41c8378f69525` (`rc = 0`, removing temp tag after check).
4. Run `ruff check --no-cache src example`, `git diff --check`, full-tree mechanical hygiene scans across `src/engine/` and **all of `src/python/prologue/`**, verify frozen `cost_families.json` SHA-256 (`671453e4...`) & clean `third_party/sglang` (`4e155ecc`), confirm `0` `.pyc`/`__pycache__`, and write `/home/prologue/docs/multi-agent-worflow-20261130/stages/stage-02.5c/build-receipt-r1.md`.
