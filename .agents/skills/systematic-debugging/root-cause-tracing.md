# Root Cause Tracing

When a bug surfaces deep in execution (e.g., C++ `ServiceModel::estimate()` returns a `cost_gap`, a timeline deadlocks, or a probe aborts), the crash site is usually a **victim**, not the culprit.

## Backward Tracing Steps

1. **Record the exact symptom at the crash/failure site** (exact values, axes, bounds, event index, error code).
2. **Ask: what directly fed this bad value or state?** Inspect the immediate caller or upstream artifact (e.g., `costs.json` entry, graph work node, trace span).
3. **Walk backward stage by stage** until you find the **first** place where valid input became invalid or semantically wrong:
   - Example: Simulation fails with `cost_gap` on `LinearRegression` → check `costs.json` (model was actually emitted as `bounded_curve`!) → check `ModelChoice.fit()` (dropped linear because `coordinates < 3` or unconstrained OLS gave `startup < 0`) → **root cause is in the fitter/selector, NOT in C++ `estimate()`**.
4. **Verify ownership**: identify which module's logical responsibility was broken.
5. **Fix once at the source**:
   - Repair the owning producer so it cannot emit the broken state.
   - Add one focused regression test at that owner's interface.
   - **Do NOT add redundant multi-layer defensive validation in downstream internal consumers** — fixing the owner keeps the whole pipeline clean and eliminates the bug class without cluttering siblings.

## Temporary Instrumentation Tips

- When debugging C++/Python pipelines, print exact inputs/outputs right before the suspected transition (to `stderr`, not buffered loggers), inspect once, and remove all debug prints before finishing.
- For C++ memory/UB bugs or probe crashes, run under `-fsanitize=address,undefined` before guessing.
