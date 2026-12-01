# Stage 2.5(b) final build receipt

Wave 2 completed on `refactor/clean-architecture` at `1c49106`. The final Release build and all prescribed acceptance checks used CPU-only execution. Docker checks used `runc` and `--network none`. Accelerator use was **0 NPU card-seconds**. Git recorded **0 commits**.

## Implementation and regression checks

- Cleanroom C++ contracts, graphs, templates and adapters propagate `Result<T>`, including the six registry callbacks and `TemplateLibrary::DefinitionLoader`. The legacy bridge raises `DiagnosticError` and `TemplateGap` at consumer boundaries. The graph suite verified that local expansion emits an error for a bad action, builds the following good action, and exits 1 with the expected summary.
- Template selection compares typed family and realization projections. The tests mutate one field at a time in both candidate orders and check the projected state and required-peer rules, mapped prototypes, and preserved `MapWirePreimage`. A six-level recursive fixture compared memo-on and memo-off output and frame addresses. It observed 6 hits, 7 misses, and 7 retained entries. The memo charges retained vector capacity against its 128-entry and 512 KiB limits. Separate fixtures compare the full gap details and diagnostic ordering.
- Python publication uses typed release, increment and version records and delegates semantic overlap checks to native `sglang::read_library`. Recovery tests cover first publication, a post-swap directory `fsync` failure, and grouped publication and recovery failures. The ABI tests cover stable pipeline slots, cleanup after a listener failure, mutable keyword defaults, and the fail-closed latch.

## Offline Release build

CMake configured the repository mount at `/workspace/prologue` and built `build/clean-stage2` with `--clean-first` in **157.016027 s**. The image was `prologue-modeling:ubuntu24.04` at `sha256:714f7f2cf777a60c2f1e5e9db3574b7435d72856253afe93d30204629e6a7326`. GCC 13.3.0 compiled all 55 C++ commands with `-std=c++23 -O3 -DNDEBUG -Wall -Wextra -Wpedantic -Wconversion -Wshadow -Werror`. `service_model.cpp` also used `-ffp-contract=off`. The build emitted **0 warnings**. [Build log](/home/prologue/build/stage25b-wave2/release-build.log)

| Gate | Result |
| --- | --- |
| `stage1_header_check` | 28 standalone headers and 27 cleanroom translation units passed. The include trace contained no legacy, nlohmann, `<print>` or `<format>` headers. |
| Standalone links | `stage2_templates_consumer` and `stage2_sglang_consumer` linked using cleanroom archives. |
| Compiled C++ tests | 3/3 passed in **0.052717 s** external monotonic time. |
| `ctest --test-dir build/clean-stage2 --output-on-failure --parallel 5` | 5/5 passed in **1.974192 s** external monotonic time. |
| Installed `prologue-cli self-check --build-dir build/clean-stage2` | The offline wheel install succeeded. The installed entry point passed all 5 suites in **2.621007 s** external monotonic time. |

The first three runs passed all five suites with external CTest times of 2.009320 s, 2.024260 s, and 2.061490 s. The measured timing margin varies with the runner. [First run](/home/prologue/build/stage25b-wave2/release-gates-attempt-1.log) · [Second run](/home/prologue/build/stage25b-wave2/release-gates-attempt-2.log) · [Third run](/home/prologue/build/stage25b-wave2/release-gates-attempt-3.log)

The same five registered suites also passed in **3.224610 s** with Python 3.11.15. This run used the SGLang image interpreter and the same GCC 13.3 build. [Python 3.11 CTest](/home/prologue/build/stage25b-wave2/ctest311.log)

The five suites were `stage1_codec_digest`, `stage1_graph_trace`, `stage1_native_runner`, `stage2_template_closure`, and `stage2_sglang_contract`. [Release acceptance log](/home/prologue/build/stage25b-wave2/release-gates.log)

## Static AArch64 executables

| Executable | Mode | Bytes | Delta vs. v5 | SHA-256 | SGLang contract | Cost catalog |
| --- | --- | ---: | ---: | --- | ---: | ---: |
| `prologue` | `0555` | 6,545,368 | +315,360 | `1f823fdf8ff57c8c2834026c19a7166073579c35e4ce37b2b9906404a95edcd5` | 1 | 1 |
| `prologue_local_graphs` | `0555` | 5,116,536 | +173,416 | `53e2bb4bff5f3bcf14af3a693600ffa7bb298f0ab7b632d3d0ff6b5a664ab945` | 1 | 0 |

The v5 sizes were 6,230,008 B and 4,943,120 B respectively. Both files have 0 `PT_INTERP` and 0 `DT_NEEDED` entries. The embedded byte counts are `(1,1,1,0)`. Both executables reported ABI revision 1, contract revision 2, and build ID `Linux-aarch64-GNU-13.3.0-Release-4334a0a98aa4055c8d7afd121f35b169e4ff44e72e0302c7287c96caaa49bc48`. [ELF inspection](/home/prologue/build/stage25b-wave2/host-readelf.log)

Offline link failure under UID/GID `65534` returned 1 for each executable. Both destinations retained their exact inodes, SHA-256 digests and `0555` modes after each failed link. Retrying with the valid archive published new inodes at the same digests and modes in **0.869042 s** combined. [Link failure and recovery log](/home/prologue/build/stage25b-wave2/uid-link.log)

Bare-host version, project and local expansion smoke passed on openEuler 22.03 LTS AArch64 with glibc 2.34 in **0.028 s**. The local expansion published one graph from one action. [Bare-host smoke log](/home/prologue/build/stage25b-wave2/host-smoke.log)

## Python, Docker and repository checks

- Python **3.11.15** in `prologue-sglang-env:ubuntu22.04` and **3.12.3** in `prologue-modeling:ubuntu24.04` passed the schema, codec, publication recovery, observation, native version and lifecycle probes. Both ran one valid and 13 negative cross-language SGLang contract vectors with matching code and pointer results. The portable imports loaded zero `torch`, `torch_npu`, `sglang` or `acl` modules. [Python verification log](/home/prologue/build/stage25b-wave2/python-gates.log)
- The installed CLI also ran under Python 3.11.15. Its `Requires-Python` metadata was `>=3.11` and its `self-check` passed all five suites using that interpreter. [Python 3.11 CLI log](/home/prologue/build/stage25b-wave2/self-check311.log)
- The repository-root `docker build --network none --no-cache --target sglang-patched` with the pinned `SGLANG_REVISION` exited 0. The temporary image tag was removed. [Cold Docker build log](/home/prologue/build/stage25b-wave2/docker-cold.log)
- Both prescribed source scans returned zero matches, including zero C++ `try` matches in the cleanroom. `ruff check --no-cache src example` reported zero issues and `git diff --check` passed. The bytecode scan found zero `.pyc` or `__pycache__` entries. [Hygiene log](/home/prologue/build/stage25b-wave2/hygiene.log)
- The frozen cost catalog is 521 B with SHA-256 `671453e4faad5240c268606666fd61295527c3386cf5cf0165b8c94900298199`. The SGLang worktree is clean at `4e155ecc31af486c2878af4943a41c8378f69525`. Git status reported no changes in the frozen archives. [Frozen input verification](/home/prologue/build/stage25b-wave2/hygiene.log)

Historical per-slice link evidence remains incomplete. This receipt records the final working-tree acceptance run.
