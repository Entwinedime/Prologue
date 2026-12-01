# Stage 2.5(c) Wave 1 build receipt

Verified on 2026-12-02 for `refactor/clean-architecture`. This build covers `MF-25C-01` through `MF-25C-05` and the C++ half of `MF-25C-10`.

The build ran in `prologue-modeling:ubuntu24.04` with `--runtime runc --network none`, using GCC 13.3.0 on AArch64 and Python 3.12.3 for CTest. The build directory was `/workspace/prologue/build/clean-stage2`. All 56 C++ translation units used `-std=c++23 -O3 -DNDEBUG -Wall -Wextra -Wpedantic -Wconversion -Wshadow -Werror`. The clean build emitted **0 warnings** and used **0 NPU card-seconds**.

| Verification | Result | Wall time |
| --- | --- | ---: |
| Release configure | PASS | 0.277 s |
| Clean Release build of both CLI and Stage 2 test binaries | PASS | 56.532 s |
| `stage1_header_check` and Stage 1 test build | PASS | 146.836 s |
| `stage1_contracts_test` | PASS | 0.014 s |
| `stage2_templates_consumer` | PASS | 0.442 s |
| `stage2_sglang_consumer` | PASS | 0.032 s |
| `ctest --test-dir build/clean-stage2 --output-on-failure --parallel 5` | **5/5 PASS (100%)** | 2.294 s |

The header audit checked 26 standalone headers and 28 cleanroom translation units. It found 0 `<format>`, `<print>`, `nlohmann`, or legacy header leaks and 0 orphan headers among the six remaining `core/contracts` headers. The cleanroom source scan found 0 matches for `throw`, `try`, `catch`, `.local_document()`, or `.members().erase`.

The seeded suites exercised 192 JSON trees, 42 SHA-256 input lengths, 48 selection triples, 128 reachability DAGs, 36 native projection and extraction DAGs, and 48 specialization cases. All three binaries passed again with `PROLOGUE_PBT_SEED=0x25C999`. SGLang single-file and multi-file invocations passed, including a mixed batch that reported all three per-file results and returned exit status 1.

| Static ELF | Before | After | Delta |
| --- | ---: | ---: | ---: |
| `prologue` | 6,545,368 B | 6,553,936 B | +8,568 B |
| `prologue_local_graphs` | 5,116,536 B | 5,194,128 B | +77,592 B |

Both rebuilt executables had 0 `PT_INTERP` segments and 0 `DT_NEEDED` entries.

| ELF | Baseline SHA-256 | Rebuilt SHA-256 |
| --- | --- | --- |
| `prologue` | `1f823fdf8ff57c8c2834026c19a7166073579c35e4ce37b2b9906404a95edcd5` | `06fd410b0cfce46e8bec6c0887472aee5fda0a576a439a2c04404869c641d7d4` |
| `prologue_local_graphs` | `53e2bb4bff5f3bcf14af3a693600ffa7bb298f0ab7b632d3d0ff6b5a664ab945` | `10e196217b056127f3b0303441a123953cf9ed1accf0714ad6fd61e951850667` |
