# Design It Twice

For major architectural seams (e.g., performance model representation, host coarsening contract, offline library rebuild), your first interface idea is rarely the cleanest. Compare 2–3 genuinely distinct designs before writing code.

## Process

### 1. Frame the Constraints
Write a short brief stating:
- The logical responsibilities the module owns (and what it explicitly does *not* own).
- Dependency categories (from [DEEPENING.md](./DEEPENING.md)).
- Key call sites and invariants the interface must make effortless.

### 2. Draft 2–3 Distinct Designs
Generate alternatives with genuinely different trade-offs (inline for medium seams; optional parallel subagents only for high-impact core seams):
- **Minimalist**: 1–2 entry points max; push maximum complexity behind the seam.
- **Caller-ergonomic**: optimize for the hottest or most common call site (zero boilerplate at use).
- **Composable / extensible**: only if a concrete second variant is already planned (e.g., multiple physical cost model families).

For each design, state:
1. Exact interface (types, entry points, invariants, failure/outcome mode).
2. One concrete call-site snippet.
3. What complexity it hides and what existing code it deletes.
4. Where leverage is high and where friction remains.

### 3. Pick One Clearly
Compare on **depth** (caller leverage), **locality** (where future changes land), and **deletion count** (how much indirection disappears). Give a single opinionated recommendation (or crisp hybrid) rather than an open-ended menu.
