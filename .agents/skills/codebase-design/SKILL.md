---
name: codebase-design
description: Shared vocabulary and design discipline for deep modules in Prologue. Use when designing or improving a module's interface, consolidating shallow modules, choosing seam placement, or comparing alternative designs.
---

# Codebase Design (Prologue)

Design **deep modules** rooted in **real end-to-end workflows**: substantial cohesive capability behind a small, clear interface placed at a clean logical seam. Good design must hold together across all three levels — macro architecture, mid-level mechanism, and low-level execution — giving leverage to callers, locality to maintainers, and clean runtime behavior without defensive scaffolding.

## Design Mindset (Before Choosing Seams)

- **Design from real workflows, not static boxes**: Trace how a real user workflow actually executes end-to-end (lifecycles, ownership transitions, runtime frequency/cost, and cross-layer side effects) before settling on abstractions. Static tidiness that breaks down at runtime is bad design.
- **Coherence across macro, mid-level, and low-level**: Never let convenient reuse of an unrelated abstraction or a quick one-off exception corrupt a mid-level boundary. When low-level implementation feels awkward, repetitive, or tightly coupled, treat it as a signal that the mid-level seam is wrong — redesign the seam instead of patching around it.
- **Purpose over checklist compliance**: Every module, interface, and refactoring must serve a clear system purpose; do not design defensively around hypothetical edge cases or mechanical rules.

## Shared Vocabulary

- **Module**: any cohesive unit with an interface and an implementation (function, class, file, or package).
- **Interface**: everything a caller must know to use the module correctly — type signature, owned invariants, ordering guarantees, expected outcomes, and performance characteristics.
- **Implementation**: the hidden body inside the module.
- **Depth**: leverage at the interface — how much capability callers and tests get per unit of interface complexity they must learn.
- **Seam**: the logical place where a module's interface lives and where behavior can be substituted or tested cleanly.
- **Adapter**: a concrete implementation filling a seam (e.g., an I/O or container runtime adapter vs an in-memory test stand-in).
- **Leverage**: one implementation paying back across many callers and tests.
- **Locality**: change, bugs, and domain knowledge stay concentrated in one owner instead of leaking across callers.

## Deep vs Shallow Modules

- **Deep module** (prefer): small interface (few entry points, simple typed inputs/outputs) hiding substantial logic (e.g., host coarsening, NNLS cost fitting, KV pool accounting).
- **Shallow module** (avoid / merge): large or pass-through interface wrapping thin forwarding code, creating hops across 5–6 tiny files just to trace one data flow.

When shaping an interface, ask:
1. Can I shrink the number of entry points or parameters?
2. Can I hide intermediate representation details inside the module?
3. If I delete this module, does complexity vanish (**pass-through — delete it**) or reappear across callers (**earning its keep**)?

## Principles

1. **Logical responsibility seam, not defensive checkpoint**: A seam defines *who owns which invariant*. Once an owner establishes an invariant, sibling modules behind or across internal seams trust it unconditionally — do not erect duplicate validation checkpoints between siblings.
2. **One adapter means a hypothetical seam; two adapters means a real one**: Do not create plugin discovery, `ABC`s, or dynamic `import_module` indirection for a single concrete implementation (e.g., when only `sglang` or `ascend` exists). Add a seam when a second real adapter (or a concrete test/offline stand-in) justifies it.
3. **Pure core, thin shell**: Keep computation, modeling, and graph transforms pure (accept typed inputs, return typed results, no global state or hidden I/O). Push Docker, filesystem, CLI, and hardware probes to thin outer adapters.
4. **Accept dependencies explicitly**: Pass config/storage/clock dependencies via arguments instead of reading ambient `ContextVar`s or `os.environ` inside domain logic.
5. **The interface is the test surface**: Test observable contracts through the module's interface so tests survive internal refactoring.

## Concise Examples (Python / C++)

```python
# Testable, pure core: explicit inputs -> typed output
def fit_domain_models(samples: list[ServiceSample], policy: FitPolicy) -> DomainModels: ...

# Hard to test: hidden global state + disk side effects inside modeling logic
def fit_domain_models(directory: Path) -> None:
    cfg = route()  # hidden ambient ContextVar / os.environ
    ...
```

```cpp
// Deep interface: hides model representation & math behind one value-semantic call
[[nodiscard]] std::expected<std::int64_t, CostGap>
estimate_cost(const CostModel& model, const WorkFeatures& features);
```

## Going Deeper

- [DEEPENING.md](./DEEPENING.md) — Classifying dependencies, merging shallow modules, and replace-don't-layer test discipline.
- [DESIGN-IT-TWICE.md](./DESIGN-IT-TWICE.md) — Comparing 2–3 genuinely different interfaces before committing to a major seam redesign.
