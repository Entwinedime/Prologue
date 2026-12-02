---
name: systematic-debugging
description: Use when encountering any bug, test failure, simulation mismatch, or unexpected behavior before proposing fixes. Enforces root-cause tracing and single-owner fixes without symptom patching.
---

# Systematic Debugging (Prologue)

**Core Iron Law:**
```text
NO FIXES WITHOUT ROOT CAUSE INVESTIGATION FIRST
```

Symptom fixes and downstream defensive patches are failures. Always trace to the responsible owner and fix the cause once.

## The Four Phases

Complete each phase before advancing.

### Phase 1: Root Cause Investigation
1. **Read errors and diagnostics completely**: stack traces, exit codes, exact `cost_gap` / `template_gap` fields, compiler/sanitizer output. Do not skim.
2. **Reproduce reliably**: isolate the smallest deterministic command or offline sample that triggers the failure.
3. **Check recent changes**: `git diff` / recent commits, toolchain or container image differences (`prologue-control` vs `prologue-modeling`), library release state.
4. **Locate the failing stage in multi-layer pipelines** (e.g., Probe → Trace Store → Graph/Coarsening → Fitting → C++ Engine):
   - Inspect the exact data entering and leaving each stage boundary with minimal one-shot diagnostics.
   - Identify the *first* stage where reality diverges from expectation.
5. **Trace backward to the origin**: see [root-cause-tracing.md](./root-cause-tracing.md). Keep walking up callers until you find the module that actually created the bad value or violated its invariant.

### Phase 2: Pattern & Contract Analysis
1. Compare against a working case in the same codebase (e.g., working domain/operator vs failing one).
2. Read the owning implementation completely — do not skim or infer behavior from names.
3. List every concrete difference (feature axes, phase, rank/transport, clock calibration, container Python version).

### Phase 3: Single Hypothesis & Minimal Test
1. State one falsifiable hypothesis: *"X fails because owner Y does Z under condition W."*
2. Verify with the smallest possible experiment (one variable at a time).
3. If falsified, discard it and return to Phase 1 — never stack speculative fixes.

### Phase 4: Single-Owner Fix & Verification
1. **Write a minimal failing reproduction** (a fast `< 5s` unit test or minimal offline check targeting the owning module's interface).
2. **Fix the root cause once at the responsible owner**:
   - **Do NOT spray defensive checks across downstream sibling modules.** If producer A emitted invalid state and consumer B crashed, fix A (and test A). Leave B clean.
   - Only add runtime boundary guards when the input genuinely comes from an external/untrusted/OS/hardware source (CLI, user files, POSIX `EINTR`, C ABI `dlsym` pointers).
3. **Verify end-to-end with real command output**: confirm the reproduction passes, existing checks/build stay green, and no warning/regression was introduced.
4. **Stop-loss at 3 failed fixes**: if 3 consecutive attempts fail or each fix shifts the symptom somewhere else, **STOP**. You are fighting an architectural flaw, not a local bug — step back and discuss redesigning the seam with the user.

## Red Flags — Stop Immediately

- "Quick workaround for now, clean up later."
- "Let me add a defensive `if` check in the consumer just in case."
- "Let me change 3 things at once and re-run."
- "I haven't reproduced it, but this probably fixes it."
- Attempting fix #4 after 3 failed attempts without questioning the design.

## Reference

- [root-cause-tracing.md](./root-cause-tracing.md) — Backward call-chain tracing technique for deep failures.
