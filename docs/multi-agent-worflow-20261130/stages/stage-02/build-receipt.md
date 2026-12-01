# Stage 2 Step 3R-4 build receipt v5

The checkout was `refactor/clean-architecture` at `f201084f3a7b192400c4d9ccda715006491735f3`. The SGLang checkout was clean at `4e155ecc31af486c2878af4943a41c8378f69525`. All runs used 0 NPU card-seconds.

## Release binaries and embedded assets

| ELF | Mode | Bytes | Byte delta vs. v4 | SHA-256 | SGLang contract occurrences | Cost family occurrences |
| --- | --- | ---: | ---: | --- | ---: | ---: |
| `prologue` | `0555` | 6,230,008 | +1,304 | `bbd42d0191aa2a410bb3d8790857f318acab72473c0df84bbeb2be4facf7ac58` | 1 | 1 |
| `prologue_local_graphs` | `0555` | 4,943,120 | +67,208 | `e71384c8bff9446514a40f526009c38a1c26687e929b76a32d2234955edf297e` | 1 | 0 |

The embedded byte counts were `(1, 1, 1, 0)`, in contract-first order across the two ELFs. The SGLang contract is 14,585 bytes with raw SHA-256 `9cf2cd05396f2e3fc82e6d9f9807cae4a46a4d5b71526ce5c8a861dfbe1462da` and shared digest `c9e468f0c6ad31338fc33e0c7809d2184e308da0f1474bd3185cad1ce4e22c7e`. The cost catalog is 521 bytes with SHA-256 `671453e4faad5240c268606666fd61295527c3386cf5cf0165b8c94900298199`.
The local-graphs ELF grew by 67,208 bytes. Its writable LOAD segment moved by one 64 KiB alignment boundary, as recorded in the v4 and v5 host readelf outputs.

The Release container, UID 65534, and openEuler copies matched byte for byte. `LC_ALL=C readelf -h -l -d -V` identified both as AArch64 and reported zero `PT_INTERP`, `DT_NEEDED`, dynamic sections, and symbol version dependencies. Both `--version-json` responses reported ABI revision 1, contract revision 2, and build `Linux-aarch64-GNU-13.3.0-Release-44130f10d32a8ffff39e270f835d10da8ec128309d54ccb8ccc05d60c82d29ad`.

## Offline Release and host verification

`prologue-modeling:ubuntu24.04` (`sha256:714f7f2cf777a60c2f1e5e9db3574b7435d72856253afe93d30204629e6a7326`) supplied GCC 13.3.0 and Python 3.12.3. The clean Release build ran with `--runtime runc --network none` from `/workspace/prologue` and wrote to `/home/prologue/build/clean-stage2` on the host.

| Gate | Exit | Observed result |
| --- | ---: | --- |
| Release configure and `--clean-first --parallel 12` build | 0 | Configure 0.288 s, 68 build steps in 149.822 s. Zero warnings and errors. All 55 C++ commands carried `-Wall -Wextra -Wpedantic -Wconversion -Wshadow -Werror`. `service_model.cpp` carried `-ffp-contract=off`. OpenSSL link references 0. |
| Standalone `-fsyntax-only -H` | 0 | 25 public headers and 27 translation units. Zero warnings, zero `nlohmann/` includes, and zero `core/legacy/` includes. |
| Standalone C++ executables | 0 | `stage1_contracts_test`, `stage2_templates_consumer`, and `stage2_sglang_consumer` passed in 0.021 s combined. Neither Stage 2 consumer links `prologue_core`. |
| `ctest --show-only=json-v1` | 0 | Exactly one registration for each of `stage1_codec_digest`, `stage1_graph_trace`, `stage1_native_runner`, `stage2_template_closure`, and `stage2_sglang_contract`. |
| `ctest --parallel 5 --output-on-failure` | 0 | 5/5 passed in 1.929 s external wall time. CTest reported 1.92 s. |
| Installed `prologue-cli self-check --build-dir /workspace/prologue/build/clean-stage2` | 0 | 2.464 s external monotonic wall time. Its CTest run passed 5/5 in 1.90 s. |
| UID 65534 incremental build and relink | 0 | Build 16.328 s. The injected linker failure exited 1 in 0.064 s and preserved both hashes and inodes. Recovery 0.482 s, both republished as `0555`. |
| Bare-metal openEuler 22.03 LTS, glibc 2.34, Python 3.10.2 | 0 | Stage 1 smoke 1.471 s, Stage 2 smoke 4.559 s. `supplement-template`, `template-evidence`, and `join-observation` returned `unknown command`. |
| Hygiene | 0 | Ruff and `git diff --check` passed. Zero `.pyc` or `__pycache__` paths under `src` and `example`, zero leftover CPU fixture containers. The import graph remained acyclic and the runtime AST scan had zero hits. |

[Offline build log](/tmp/prologue-codex/stage2-r4-offline-final.log) · [CTest log](/tmp/prologue-codex/stage2-r4-last-test.log) · [UID 65534 log](/tmp/prologue-codex/stage2-r4-nonroot.log) · [Bare-metal log](/tmp/prologue-codex/stage2-r4-host.log) · [ELF inspection](/tmp/prologue-codex/stage2-r4-host-readelf.log)

The v4 repository-root network-disabled SGLang patch and collector/control packaging evidence is retained in the v4 receipt. The source and build-configuration diff check below covers their inputs. [Build receipt v4 snapshot](/tmp/prologue-codex/stage2-r4-v4/docs/multi-agent-worflow-20261130/stages/stage-02/build-receipt.md)

## Step 3R-4 closure

| Ruling | Result | Permanent regression or assigned stage |
| --- | --- | --- |
| `U4-MF-01` | Closed | The full library read and selected B at `width=2^60`. Width 4 selected A. Root copy overflow preserved both same-family and other-family fallback. A mapped member's descendant guard ran before copy geometry, and a mapped copy overflow preserved the valid sibling. Sole candidate overflow kept the `/copy/operand_bytes` diagnostic. Existing CLI vectors covered 0, `2^60-1`, negative input and `INT64_MIN`. |
| `U4-MF-02` | Closed | The positional `i=0 → A, i>=1 → B` library read, selected and instantiated at K=1, 2 and 3. The reversed, reachable chain reported `cycle`. An index-dependent cycle outside the supported position forms reported `unproven_template`. The skipped index-zero test exercised the original input index of the first emission. |
| `U4-MF-03` | Closed | An ordinary map whose K=0 graph lacked a shared root path reported `unproven_template`. Matching empty and nonempty causality passed. Explicit `empty_members_no_effects=true` preserved the separate empty interface. |
| `U4-SI-01` | Deferred | Internal serial-chain representation goes to Stage 2.5(b). |
| `U4-SI-02` | Deferred | Session and archive publication unification goes to Stage 6. |
| `U4-SI-03` | Deferred | Common packing witness diagnostics go to Stage 2.5(b). |
| `⑩ R3-ASTRA-06` | Deferred | Equivalent subfamily memoization goes to Stage 2.5(b). |
| `⑫ J-LA-01` | Carryover | Stage 1 `SI-R4-01/02` go to Stage 6, with the permanent handshake assigned to Stage 3. The pinned SGLang checkout and frozen cost catalog passed verification. |

## Diff against v4

| Path | Added | Removed | Net |
| --- | ---: | ---: | ---: |
| `src/engine/core/templates/selection.cpp` | 22 | 15 | +7 |
| `src/engine/core/templates/interface.cpp` | 45 | 23 | +22 |
| `src/engine/tests/stage2_templates.cpp` | 144 | 0 | +144 |
| `docs/multi-agent-worflow-20261130/stages/stage-02/build-receipt.md` | 42 | 68 | -26 |

The two production C++ files account for +67/−38 lines (net +29). The v4 working-tree comparison covered tracked changes and untracked files across source, examples, Docker and build configuration. Python production, Docker, CMake, pyproject, and shared assets all matched v4.
