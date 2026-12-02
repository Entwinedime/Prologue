---
name: modern-cpp
description: Guides C++23 code in Prologue toward modern, safe, low-boilerplate idioms compatible with GCC 13.3 and libstdc++. Use when writing, modernizing, or reviewing C++ in src/engine or src/probes.
---

# Modern C++ (Prologue — C++23 / GCC 13.3)

Write clear, value-oriented C++23 that eliminates memory/type bug classes and reduces boilerplate while respecting our real toolchain (**GCC 13.3.0 + libstdc++**, `-std=c++23 -Wall -Wextra -Wpedantic -Wconversion -Wshadow`, no C++26, no libc++).

## Toolchain Ground Truth (GCC 13.3 / libstdc++)

- **Available and preferred**: Concepts & `requires`, Ranges & views, `std::span`, `std::string_view`, `std::format`, `<=>`, `std::jthread`, designated initializers, `std::expected`, monadic `std::optional` (`and_then`, `transform`, `or_else`), `std::variant` + `std::visit`, `std::bit_cast`, `std::in_range`, `[[nodiscard]]`.
- **Do NOT use (missing or incomplete in GCC 13.3 libstdc++)**: `std::print` / `std::println`, `std::flat_map`, `std::mdspan`, deducing `this`, C++26 Reflection / Contracts / `std::add_sat` / `= delete("reason")`, Clang-only flags (`-Wunsafe-buffer-usage`, `_LIBCPP_HARDENING_MODE`).

## Prologue Architectural Idioms

1. **Keep `nlohmann::json` at the I/O edge**: Core domain headers (`core/graph/`, `core/performance/`, `core/serving/`) should express pure C++ types and not `#include <nlohmann/json.hpp>`. Parse once at the I/O boundary; do not pass raw JSON into hot loops.
2. **Closed sets use `std::variant` + `std::visit`**: Prefer value-semantic `std::variant` over heap-allocated virtual hierarchies (`std::unique_ptr<Base>`) when the variant set is small and closed (e.g., cost model families). Exhaustive visitation lets the compiler enforce completeness with zero `"unknown evaluator"` fallback throws.
3. **Compact typed keys over string maps on hot paths**: Prefer `enum class` + fixed arrays / small structs over `std::map<std::string, double>` in simulation hot paths.
4. **Separate error semantics cleanly**:
   - **Expected non-exceptional outcomes** (e.g., `cost_gap`, unidentifiable fit) → `std::optional` or `std::expected<T, E>`.
   - **External input / OS / hardware failures** (CLI, user files, `EINTR`, disk I/O) → propagate explicit errors at the boundary.
   - **Internal sibling contract bugs** → fail fast (`assert` / contract) and fix the producer. Do not add defensive re-validation between internal modules.

## Anti-Patterns to Replace

| Avoid | Use Instead | Why |
|-------|-------------|-----|
| `new` / `delete`, raw owning pointers | Value types, `std::unique_ptr` (only if indirection is needed) | RAII ownership, zero leaks |
| C arrays (`T arr[N]`) | `std::array<T, N>` | Bounds-aware, value semantics |
| Pointer + length parameters | `std::span<const T>` / `std::span<T>` | Non-owning, carries extent |
| `const char*` where length matters | `std::string_view` | No null-termination assumption |
| `sprintf` / tangled `iostream` chains | `std::format` | Type-safe, readable |
| C-style casts `(int)x` | `static_cast<int>(x)` (+ `std::in_range` at boundaries) | Explicit, auditable |
| `reinterpret_cast` type punning | `std::bit_cast` | Well-defined, `constexpr` |
| `#define` constants | `constexpr` variables | Scoped, typed |
| SFINAE / `enable_if` | Concepts + `requires` | Clear constraints & diagnostics |
| `union` / small virtual hierarchies | `std::variant` + `std::visit` | Type-safe, exhaustive, no heap |
| Plain `enum` | `enum class : std::uint8_t` | Scoped, no implicit int |
| Manual `mutex.lock()` / `unlock()` | `std::scoped_lock` (or `thread_local` to avoid contention) | Exception-safe, lower overhead |
| `std::thread` | `std::jthread` | Auto-join, cooperative stop |
| Error codes + out-parameters | `std::expected<T, E>` / `std::optional<T>` | Composable, explicit |

## Probes & C-Interop (`src/probes/`)

Probes intercept C/NPU runtime symbols and run inside real serving processes:
- Guard C ABI entry points strictly (e.g., check `name == nullptr` before passing to `dlsym` or `std::string_view`, handle `EINTR` on POSIX I/O instead of `std::abort()`).
- Keep the hot hook path lock-free or `thread_local`-buffered; defer formatting and disk writes to flush/stop time.
- Wrap OS resources (file descriptors, dlopen handles) in tiny RAII guards; never let C++ exceptions cross `extern "C"` boundaries.

## Verification & Hardening

- Build cleanly with existing flags (`-Wall -Wextra -Wpedantic -Wconversion -Wshadow`) and treat new warnings as errors.
- Test risky memory/concurrency/probe changes with `-fsanitize=address,undefined` (and `-fsanitize=thread` for concurrent probe/controller paths).
- Include `src/probes/` in compile/warning verification whenever probe code changes.

## Reference

- [safe-idioms.md](./references/safe-idioms.md) — Concise GCC 13.3 / C++23 code patterns for ownership, views, `std::variant`, `std::expected`, integer safety, and concurrency.
