# Prologue (`AGENTS.md`)

Prologue is one cohesive system: native SGLang control + C++23 coarse-graph timeline engine + physics-grounded performance modeling.

## 1. Engineering & Design Philosophy

High-quality engineering rests on two intertwined pillars: **coherent logic & design** (from real user workflows down to low-level runtime behavior) and **modern implementation craft**. Neither can substitute for the other.

### A. Logic & Design Discipline (Macro, Mid-Level, and Runtime Reality)
- **Purpose and real workflows first**: Understand what a change is meant to achieve in real user workflows before touching code. Never reduce engineering or review to mechanical task-ticket compliance or checklist ticking; finite rules cannot anticipate every situation, so exercise genuine first-principles judgment.
- **Think in living runtime systems, not static text**: Good macro architecture still collapses into a mess if mid-level mechanisms and low-level details are improvised locally. Mentally run the code along real end-to-end execution paths — lifecycles, state ownership, runtime frequency/cost, and cross-layer interactions — instead of settling for static type-checking or green offline unit tests.
- **Architectural coherence and taste**: Treat awkward mid/low-level seams, convenient cross-purpose reuse of unrelated abstractions, or one-off special cases as design alarms. When a mechanism does not generalize, scales poorly, or fights the rest of the system, step back and fix the design rather than patching around it or chasing narrow metrics.

### B. Modern Implementation Craft (Intertwined with Design)
- **Logical responsibility, not sibling distrust**: Every invariant has one owner. Validate only at real external boundaries (user inputs, OS/hardware/C-ABI edges, untyped cross-process wire edges). Internal sibling modules trust each other unconditionally — if a producer emits bad state, fix the producer, never armor the consumer, and reject hypothetical sibling-distrust review findings.
- **Make intent and invariants structural, not defensive**: Convert untyped inputs into explicit domain types once at the boundary; let types and ownership make illegal states unrepresentable rather than scattering runtime checks or passing raw JSON/maps through core logic.
- **Deep, flat, explicit modules**: Favor fewer cohesive modules with small interfaces over shallow forwarding wrappers and deep directory trees. Make dependencies and control flow explicit — avoid hidden global state, import-time side effects, and speculative abstractions for a single implementation.
- **Pure core, thin shell**: Keep domain algorithms (graph transforms, features, fitting, simulation, metrics) pure and decoupled from I/O, filesystem orchestration, Docker, and CLI shells.
- **Clean code craft & honest contracts**: Keep control flow readable top-down with restrained, accurate naming and natural blank-line breathing room between logical blocks. Separate expected domain outcomes (`cost_gap`, unidentifiable fit) from external failures and internal bugs (which fail fast). Maintain a single current contract — delete obsolete paths completely rather than keeping legacy shims or dual tracks.

## 2. Language, Toolchain & Single Source of Truth

- **English code**: All source code, identifiers, comments, logs, errors, and machine schemas are English; `docs/` may be Chinese.
- **Single source of truth**: Shared cross-language contracts, enums, and catalogs (`src/shared/`) live in one canonical place — never duplicate and hand-sync across Python and C++.
- **Baseline**: C++23 (GCC 13.3 / libstdc++, `.clang-format` untouched) and Python 3.11 (stdlib-first).
- **Tests as first-class code under `tests/`**: Never scatter test files inside `src/` or commit temporary phase-named test scripts (delete one-off dev checks after running). All maintained tests live together under root `tests/` (`tests/engine/`, `tests/probes/`, `tests/python/`), named by domain, and meet the same engineering quality, typing, formatting, and anti-bloat standards as production code.

## 3. Modeling & Experiment Honesty

- **Zero fudging**: Never hardcode multipliers, residual compensation tables, workload/config tags, or fit on holdout residuals. Cost models must reflect physical work mechanisms and fit strictly on independent training data.
- **Transparent extrapolation**: Explicitly distinguish in-support interpolation from physical extrapolation; never allow silent unbounded fallback.
- **Environment isolation**: CPU builds, linting, and pure prediction run with `--runtime runc --network none` (`prologue-modeling:ubuntu24.04`); physical NPU capture explicitly uses `--runtime ascend`.

## 4. Project Skills (`.agents/skills/`, load on demand)

- `modern-cpp` — GCC 13.3 C++23 idioms, I/O isolation, and probe safety.
- `python-dev` — Python 3.11 typed contracts, pure-core patterns, and zero internal defense.
- `codebase-design` — Deep modules, seam placement, and interface trade-offs.
- `systematic-debugging` — Root-cause backward tracing and single-owner fixes.
- `ponytail` — Anti-bloat discipline (smallest complete change).

## 5. Repository Hard Redlines

- **NEVER read, edit, stage, or commit `.personal/` or `docs/note.md`.**
- **NEVER run `git add -A` or `git add .`** — always stage explicit paths.
- Never commit `build/`, `data/`, or credentials; never force-push shared branches or commit directly to `main`.
- Commit messages use English imperative `type(scope): summary`.
