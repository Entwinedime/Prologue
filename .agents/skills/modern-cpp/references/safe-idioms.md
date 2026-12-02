# Safe C++23 Idioms (GCC 13.3 / libstdc++)

Concrete patterns verified for GCC 13.3.0 with `-std=c++23`.

## Ownership & Value Semantics

Prefer value types by default. Reach for smart pointers only when polymorphism, stability of address, or genuine shared lifetime requires heap allocation.

```cpp
// Default: direct value ownership
struct FeatureSummary {
    double query_tokens{};
    double context_tokens{};
};

// Exclusive heap ownership (only when needed)
auto state = std::make_unique<SessionState>(args...);
run(*state);  // borrow by reference, never transfer raw owning pointers
```

## Non-Owning Views

```cpp
// Non-owning slices and strings
double dot(std::span<const double> left, std::span<const double> right);
WorkKind parse_work_kind(std::string_view name);
```

- Take `std::span` / `std::string_view` as parameters; return owned types (`std::vector`, `std::string`).
- Never return a view bound to a local temporary.

## Closed-Set Polymorphism: `std::variant` + `std::visit`

```cpp
struct ConstantModel { std::int64_t duration_ns{}; };
struct LinearModel { double startup_ns{}; std::array<double, kMaxAxes> rates{}; };

using CostModel = std::variant<ConstantModel, LinearModel>;

template <class... Ts> struct Overloaded : Ts... { using Ts::operator()...; };

[[nodiscard]] std::int64_t evaluate(const CostModel& model, const Features& f) {
    return std::visit(Overloaded{
        [](const ConstantModel& m) { return m.duration_ns; },
        [&](const LinearModel& m) { return eval_linear(m, f); },
    }, model);
}
```

Adding a new alternative to `CostModel` causes a compile error at every `std::visit` until handled — no runtime `"unknown family"` defense needed.

## Expected Outcomes: `std::expected` and `std::optional`

```cpp
enum class GapKind : std::uint8_t { MissingModel, OutOfSupport };

[[nodiscard]] std::expected<std::int64_t, GapKind>
estimate(const CostModel& model, const Features& features);

// Monadic std::optional (C++23)
auto duration = lookup_model(key)
    .transform([&](const CostModel& m) { return evaluate(m, features); });
```

## Integer & Initialization Safety

```cpp
// Check representability at external numeric boundaries
if (!std::in_range<std::int64_t>(raw_unsigned)) {
    return std::unexpected(ParseError::IntegerOverflow);
}

// Always initialize members and locals
std::int64_t total_ns = 0;
```

## Concurrency & Probes

```cpp
// Exception-safe locking (when sharing is unavoidable)
{
    std::scoped_lock lock(mutex_);
    flush_locked();
}

// Prefer thread_local buffers on hot probe paths to avoid global mutex contention
thread_local std::vector<TimingSample> tls_samples;

// Atomics with explicit memory ordering (never volatile for concurrency)
std::atomic<bool> active{false};
if (active.load(std::memory_order_relaxed)) { /* ... */ }
```

- At `extern "C"` boundaries: guard nullable C pointers before creating `std::string_view`, handle `EINTR` loops on POSIX read/write, and catch all C++ exceptions before returning across C frames.
