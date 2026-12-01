# Stage 2.5(c) Round 3 build receipt

Verified on 2026-12-02 at Git HEAD `1c49106d48cf0f9d080f30471ea900e8fe26d911`. The clean Release build and header audit passed with zero compiler warnings. All six acceptance CTest runs passed 5/5, with a maximum wall time of 1.646592 s.

## Rulings and regressions

| Ruling | Verified behavior |
| --- | --- |
| MF-R3-01 | A faulting ancestor bypasses descendant memoization. Depth-two row calls produce identical diagnostics in `[cap=0, cap=1]` and `[cap=1, cap=0]` order with memoization on, memoization off, and `query()`. A root repeat fault surfaces when the same candidate also has overlapping map branches. |
| MF-R3-02 | A false fixed child guard below a two-element row copy produces `SelectionGap` in selection and `unmatched_conditions` in query for both fixed and mapped calls. |
| MF-R3-03 | Selection checks fixed writer paths and destination storage, shared source storage, duplicate writes, and complete slice coverage for each packed output with row writers. The native regressions cover absent, empty, and wrong writer paths, wrong destination storage, split source storage, duplicate writers, and missing writers. Each faulty candidate produces matching selection, query, and instantiation diagnostics alone, and its viable sibling wins when paired. The Python CLI regressions also exercise missing and duplicate mapped writers alone and alongside a valid sibling. |
| MF-R3-04 | C++ and Python reject `[0]` and `[0, 1, 567]` with `invalid_value` at `/objects/definitions/<id>/child_slots/0/contract/causality/0`. The existing legacy, split, and addressed projection probes still pass. |
| MF-R3-05 | Mutable and deeply immutable inputs reuse an unsorted published definition with byte-identical definitions, shard body, and sampling data. A probe with the previous mapping sort reproduced `FileExistsError` on the existing definition. The current conversion passed the same probe. |
| §1.6 | Binary `eq`, `add`, and `mul` independently produce `0`, `7`, and `12`. The 36-case coarsening oracle at seed `0x25C020` verifies that a state dependency alone retains an interior junction in both projection and action extraction. |

## Release rebuild

The container used `prologue-modeling:ubuntu24.04` (image ID `sha256:714f7f2cf777a60c2f1e5e9db3574b7435d72856253afe93d30204629e6a7326`) with `--runtime runc --network none --cpuset-cpus=144-167 --cpuset-mems=6`. The checkout was mounted at `/workspace/prologue`, with a writable mount for `build/clean-stage2`. GCC 13.3.0 and Ninja 1.11.1 completed all 69 clean build steps in 181 s. The standalone `stage1_header_check` exited 0 and covered 26 header inputs. The follow-up Release build compiled and linked the final native test fixture, and `stage2_templates_consumer` exited 0.

```sh
cmake -S . -B build/clean-stage2 -G Ninja -DCMAKE_BUILD_TYPE=Release -DBUILD_TESTING=ON -DCMAKE_CXX_FLAGS=-Werror
cmake --build build/clean-stage2 --clean-first --parallel 16
cmake --build build/clean-stage2 --target stage1_header_check
cmake --build build/clean-stage2 --parallel 16
build/clean-stage2/stage2_templates_consumer
```

| Static AArch64 ELF | Mode | Bytes | Delta from R2 | SHA-256 |
| --- | --- | ---: | ---: | --- |
| `prologue` | `0555` | 6,555,680 | +768 | `e7dbc8f13fc2d1bebfa8555eac775724b535f7d1187b03cac7c7beb5a561e4b6` |
| `prologue_local_graphs` | `0555` | 5,195,320 | +472 | `c6350807a0c0859ca3ef221dcd98da004404790ba04477a87bda11e844d1053b` |

Each ELF had 0 `PT_INTERP` segments, 0 `DT_NEEDED` entries, and 0 version dependencies. The raw counts for `prologue × cost families`, `prologue × SGLang declaration`, `prologue_local_graphs × SGLang declaration`, and `prologue_local_graphs × cost families` were `(1, 1, 1, 0)`. Both binaries reported ABI revision 1, contract revision 2, and build ID `Linux-aarch64-GNU-13.3.0-Release-f8cdcde178df52770dad389ddc46df71357fec54b23fbd2eb86152499d4ea3fa`.

## Dual-interpreter CTest

Each interpreter ran `ctest --output-on-failure --parallel 5` three consecutive times. Python 3.12.3 used the modeling image's `/usr/bin/python3`. Python 3.11.15 used the executable, shared library, and shipped standard library from `prologue-sglang-env:ubuntu22.04`, mounted read-only. The registration differed only in the interpreter path. Both interpreters reported `__debug__ = True`.

The acceptance container used `--runtime runc --network none --cpuset-cpus=48-71 --cpuset-mems=2`. The build and test working directory was backed by tmpfs. `cmp` verified all five copied executables against the Release build. Tests read the workspace source and ran with `PYTHONDONTWRITEBYTECODE=1`. Wall time was measured with a monotonic clock around the CTest subprocess, including startup and exit. Individual suite times are CTest's reported values.

| Python | Run | Exit | Result | Wall (s) | CTest real (s) | Codec (s) | Graph (s) | Runner (s) | Templates (s) | SGLang (s) |
| --- | ---: | ---: | --- | ---: | ---: | ---: | ---: | ---: | ---: | ---: |
| 3.12.3 | 1 | 0 | 5/5 | 1.509558 | 1.50 | 1.15 | 1.19 | 1.14 | 1.49 | 1.29 |
| 3.12.3 | 2 | 0 | 5/5 | 1.504603 | 1.49 | 1.17 | 1.20 | 1.16 | 1.49 | 1.29 |
| 3.12.3 | 3 | 0 | 5/5 | 1.480790 | 1.47 | 1.15 | 1.20 | 1.14 | 1.47 | 1.28 |
| 3.11.15 | 1 | 0 | 5/5 | 1.646592 | 1.63 | 1.16 | 1.28 | 1.18 | 1.63 | 1.44 |
| 3.11.15 | 2 | 0 | 5/5 | 1.643659 | 1.63 | 1.15 | 1.28 | 1.18 | 1.63 | 1.44 |
| 3.11.15 | 3 | 0 | 5/5 | 1.636620 | 1.62 | 1.15 | 1.27 | 1.18 | 1.62 | 1.43 |

The initial Python 3.11.15 series passed 5/5 at 1.694554 s, 1.661246 s, and 1.668547 s. The final suite reused publication fixtures and mapped-row library inputs, and ran independent retired-command probes through the existing test pool. The acceptance series above was pinned to a single NUMA node and met the 1.65 s target and 2.0 s hard ceiling.

## Installed CLI and bare-host smoke

The offline wheel `prologue_collection-0.0.0-py3-none-any.whl` was 652,110 bytes with SHA-256 `730719366322914e79af909159f33e5122cd839cb978ae71fb482d3a0655f55a`. The build used `pip wheel --no-index --no-deps --no-build-isolation --no-cache-dir`. Both target installs used `pip install --no-index --no-deps --no-compile`, reported `Requires-Python: >=3.11`, and resolved the bundled SGLang declaration. Portable imports loaded 0 modules from `torch`, `torch_npu`, `sglang`, and `acl`.

| Command | Python | Exit | Result | Wall (s) |
| --- | --- | ---: | --- | ---: |
| `prologue-cli self-check --build-dir /workspace/prologue/build/clean-stage2` | 3.12.3 | 0 | 5/5 | 2.182911 |
| `prologue-cli self-check --build-dir /workspace/prologue/build/clean-stage2` | 3.11.15 | 0 | 5/5 | 2.353167 |

On bare-host openEuler 22.03 LTS, AArch64, with glibc 2.34, both `--version-json` calls, `prologue project`, `prologue compile-templates`, `prologue_local_graphs actions`, and `prologue_local_graphs expand` exited 0. The CPU fixture expansion reported 1 attempted action, 1 built action, and 1 work interval.

## Hygiene

- `ruff check --no-cache src example` exited 0 with 0 issues. `git diff --check` exited 0 with the protected paths excluded. `src/` and `example/` contained 0 `.pyc` files and 0 `__pycache__` directories.
- `src/shared/cost_families.json` SHA-256 was `671453e4faad5240c268606666fd61295527c3386cf5cf0165b8c94900298199`. `src/shared/sglang_contract.json` SHA-256 was `9cf2cd05396f2e3fc82e6d9f9807cae4a46a4d5b71526ce5c8a861dfbe1462da`. Both matched their pre-work digests. The SGLang checkout was clean at `4e155ecc31af486c2878af4943a41c8378f69525` before and after the work.
- The task used 0 NPU card-seconds, 0 Git commits, and 0 pushes. Git HEAD and refs matched their pre-work values. `.personal/` and `docs/note.md` were excluded. The task's `/tmp/prologue-stage25c-r3.HwcngQdw` scratch directory was removed.
