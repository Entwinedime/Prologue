# Codex Anti-Scar Guardrails & Verification Gates

## 1. Why Iterative Agents Accrete "Scar Tissue" (And How to Stop It)

Under adversarial review, automated builders (especially Codex) optimize for minimal local diff risk: when a fuzzer exposes `port_id=[]`, `schema_version=True`, or an out-of-bounds index, the path of least resistance is keeping the existing loose `dict` / struct and adding `if type(x) is not int:` or `if (...) throw` right where the crash occurred. Repeating this across 3 rounds produces brittle, defensive-looking code.

**Mandatory Antidote**: Reviewers and builders must reject **symptom-site guards** whenever a **boundary-type upgrade** eliminates the entire bug class.

| Smell Trigger in Diff | Typical Root Cause | Mandatory Structural Fix |
| :--- | :--- | :--- |
| `Expression::read(...)` or `parse_*(...)` called inside a per-member / per-event loop | Wire DOM (`StructuredValue`) was stored on a domain struct instead of compiled ASTs | Parse `Expression` / sub-programs once in Zone 1 `read`/`parse`; store immutable ASTs alongside any preserved wire preimage |
| `obj.document()` / `local_document()` followed by `.erase(...)` to compare two C++ objects | Missing semantic projection or value-equality type | Define an explicit `RealizationKey` / `FamilyKey` struct with `bool operator==(const Key&) const = default;` |
| `try { ... } catch (const DiagnosticError&)` inside domain logic | Using exceptions as internal control flow | Return `Result<T>` (`std::expected<T, Diagnostic>`) and compose with `.and_then(...)` or explicit `if (!res)` early returns |
| Correlated `bool` + `std::optional<T>` or multiple nullable fields checked together (`if (a && b) throw`) | Illegal states representable in product type | Replace with `std::variant<...>` + `Overloaded` (C++) or frozen `slots` dataclass union + `match/case` + `assert_never` (Python) |
| `except (KeyError, IndexError, AttributeError, TypeError):` around Python validation | Raw `dict` traversal hiding real bugs and erasing RFC 6901 field pointers | Decode through `parse_as(Model, raw)` which emits exact `ContractError(code, detail, pointer)` |
| `isinstance(x, int)` or `row.keys() != {...}` inside domain helpers | Untyped `dict` crossed module boundary | Move field/type constraints into a module-scope `@dataclass(frozen=True, slots=True, kw_only=True)` schema |
| Raw `std::size_t` passed across 3+ functions with repeated `.at()` / `>= size()` checks | Missing index domain proof | Mint `Id<Tag, uint32_t>` once via `IndexedTable::resolve` and pass typed IDs inside the owning aggregate |

---

## 2. Fast Diff-Scoped Inspection Commands (`< 1s`)

Run these targeted checks on touched cleanroom directories before submitting for review (treat hits as prompts to verify boundary ownership):

```bash
# 1. C++ cleanroom check: banned GCC 14+/bloat headers, internal throw/catch, DOM erase-compare
rg -n '#include <(print|format)>|ranges::to|flat_map|\bthrow\b|\bcatch\s*\(|\.local_document\(\)|\.members\(\)\.erase' \
  src/engine/core/{contracts,graph,templates} src/engine/adapters

# 2. Python cleanroom check: 3.12-only syntax, bool-accepting int checks, bug-swallowing catches
rg -n '^type [A-Za-z_]|except\s*\([^)]*KeyError|\bisinstance\([^,]+,\s*int\)' \
  src/python/prologue

# 3. Portable Python entry-point isolation (must NOT import torch / torch_npu / sglang / acl)
PYTHONDONTWRITEBYTECODE=1 python3 -c '
import sys
for mod in ("prologue.common.io", "prologue.host.cli.cli", "prologue.workers.plugin"):
    __import__(mod)
forbidden = [m for m in sys.modules if m == "torch" or m.startswith(("torch.", "torch_npu", "sglang", "acl"))]
assert not forbidden, f"eager heavy import leaked into portable path: {forbidden}"
'
```

---

## 3. Per-Slice Verification Checklist

Every paradigm refactoring slice must prove **semantic equivalence + structural improvement** with measured facts (never unmeasured LOC/speed forecasts):

1. **Python Floor Consistency**: When using Python 3.11 features (`StrEnum`, `Self`, `assert_never`, `BaseExceptionGroup`, `except*`), verify `requires-python = ">=3.11"`, Ruff `target-version = "py311"`, and CMake Python discovery are aligned across workspace and image `pyproject.toml` files.
2. **Compiler & Header Isolation**:
   - Build Release with `-std=c++23 -Wall -Wextra -Wpedantic -Wconversion -Wshadow -Werror`.
   - Pass standalone `-fsyntax-only` header and cleanroom TU audits (zero legacy/forbidden header leaks).
3. **Binary & Asset Integrity**:
   - Record before/after byte sizes and SHA-256 of static executables; explain any significant growth (especially accidental `<format>` or template bloat).
   - Verify `0 PT_INTERP` / `0 DT_NEEDED` on `-static` targets and exact embedded contract/catalog occurrences.
4. **Cross-Language Diagnostic Parity**:
   - Run shared valid + adversarial vectors (missing required-nullable key, `True` in `int` slot, `2**63` overflow, trailing-newline hex digest, duplicate row/set ordinal, `a/~` escaped pointer) through both C++ and Python readers and assert matching error codes and RFC 6901 pointers.
5. **Deterministic Wall-Clock Budgets**:
   - Measure built C++ test binaries (`< 2.0s`), parallel CTest suite (`< 2.0s`), and end-to-end CLI `self-check` (`< 5.0s`), with `0` accelerator card-seconds and `0` `.pyc`/`__pycache__` residue.
