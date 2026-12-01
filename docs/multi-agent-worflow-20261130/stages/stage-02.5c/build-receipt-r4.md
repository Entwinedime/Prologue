# Stage 2.5(c) Round 4 build receipt

Verified on 2026-12-02 at Git HEAD `1c49106d48cf0f9d080f30471ea900e8fe26d911`. The Release build, header audit, and both regressions passed. The final six CTest runs passed 5/5 and met the 2.0 s hard ceiling. The Python 3.11.15 series exceeded the 1.65 s timing target.

## Ruling verification

| Ruling | Verified behavior |
| --- | --- |
| MF-R4-01 | Selection and graph instantiation derive packed-output coverage from declared row calls at the matching packing depth, including descendants of unexpanded map branches. Two slices with zero writers return `invalid_value` at the root pointer with detail `packed output has a member without a row writer`. The C++ regression covers `select_result`, `query`, and direct instantiation. The Python CLI fixture exercises a nested row call through `query-template` and `instantiate`. The valid sibling wins in both entry orders. The native positive cases cover a two-slice monolithic output and a declared row-written output with zero slices. |
| SI-R4-01 | A malformed addressed causality pair takes precedence over an undefined definition in the legacy projection. The native reader and Python projection check return `invalid_value` at `/objects/definitions/<id>/child_slots/0/contract/causality/0` for the combined fault. The standalone malformed-pair cases also pass. |

Before the fix, the zero-writer CLI query exited 0 and published a result. The combined-fault CLI query returned a selection gap, and the new native combined-fault assertion failed against the pre-fix library. The rebuilt native consumer and the CLI regression fixtures passed.

## Release rebuild

The build used `prologue-modeling:ubuntu24.04` (image ID `sha256:714f7f2cf777a60c2f1e5e9db3574b7435d72856253afe93d30204629e6a7326`), GCC 13.3.0, Ninja 1.11.1, and Docker `--runtime runc --network none --cpuset-cpus=144-167 --cpuset-mems=6`. The checkout was mounted read-only at `/workspace/prologue` with a writable mount for `build/clean-stage2`. The clean build completed 69 steps in 181 s. The header audit covered 26 header inputs and its standalone target exited 0. A follow-up two-step rebuild compiled and linked the final native fixture, and `stage2_templates_consumer` exited 0. The build logs contained zero compiler warnings.

```sh
cmake -S . -B build/clean-stage2 -G Ninja -DCMAKE_BUILD_TYPE=Release -DBUILD_TESTING=ON -DCMAKE_CXX_FLAGS=-Werror
cmake --build build/clean-stage2 --clean-first --parallel 16
cmake --build build/clean-stage2 --target stage1_header_check
cmake --build build/clean-stage2 --parallel 16
build/clean-stage2/stage2_templates_consumer
```

| Static AArch64 ELF | Mode | Bytes | Delta from R3 | SHA-256 |
| --- | --- | ---: | ---: | --- |
| `prologue` | `0555` | 6,622,968 | +67,288 | `b1f578559b34f3eb292624047d5b8ac87fb7a8e80040e3e7092bee1c4288f5e3` |
| `prologue_local_graphs` | `0555` | 5,196,816 | +1,496 | `c8c148f0fc55f9924799ddc6da258839763654ca40a50b739cdeb53f045b0582` |

Both executables had zero `PT_INTERP` segments, `DT_NEEDED` entries, and version dependencies. Raw declaration counts were `(1, 1, 1, 0)` for `prologue × cost families`, `prologue × SGLang declaration`, `prologue_local_graphs × SGLang declaration`, and `prologue_local_graphs × cost families` respectively. Both reported ABI revision 1, contract revision 2, and build ID `Linux-aarch64-GNU-13.3.0-Release-551bc05608bd70ce6d60248a071b00851093918b2bd59dc6feaa32a1fb20df3e`. The compiler enforced the 8-byte `Diagnostic` and at-most-16-byte `Result<int64_t>` assertions on AArch64. The R3 receipt provided the prior ELF sizes. Section-level attribution of the size changes was unavailable.

## Dual-interpreter CTest

Each interpreter ran `ctest --output-on-failure --parallel 5` three consecutive times. Python 3.12.3 used `/usr/bin/python3` from the modeling image. Python 3.11.15 used the executable, shared library, and shipped standard library from `prologue-sglang-env:ubuntu22.04`, mounted read-only. Both reported `__debug__ = True`. The suites used their checked-in default seeds, including `0x25C011` and `0x25C030` for selection and specialization.

The final container used `--runtime runc --network none --cpuset-cpus=48-71,120-143 --cpuset-mems=2,5`. The test build directory was backed by tmpfs and included the generated header-audit artifacts. `cmp` verified all five executables against the Release build. The two CTest registrations differed only in the interpreter path. Tests ran against the checkout with `PYTHONDONTWRITEBYTECODE=1`. Wall time used a monotonic clock around the complete CTest subprocess.

| Python | Run | Exit | Result | Wall (s) | CTest real (s) | Codec (s) | Graph (s) | Runner (s) | Templates (s) | SGLang (s) |
| --- | ---: | ---: | --- | ---: | ---: | ---: | ---: | ---: | ---: | ---: |
| 3.12.3 | 1 | 0 | 5/5 | 1.582592 | 1.57 | 1.14 | 1.22 | 1.14 | 1.57 | 1.28 |
| 3.12.3 | 2 | 0 | 5/5 | 1.497641 | 1.48 | 1.14 | 1.22 | 1.15 | 1.48 | 1.28 |
| 3.12.3 | 3 | 0 | 5/5 | 1.507876 | 1.49 | 1.25 | 1.23 | 1.19 | 1.49 | 1.31 |
| 3.11.15 | 1 | 0 | 5/5 | 1.702779 | 1.69 | 1.25 | 1.31 | 1.23 | 1.69 | 1.45 |
| 3.11.15 | 2 | 0 | 5/5 | 1.683807 | 1.67 | 1.25 | 1.32 | 1.27 | 1.67 | 1.46 |
| 3.11.15 | 3 | 0 | 5/5 | 1.668253 | 1.65 | 1.25 | 1.31 | 1.23 | 1.65 | 1.52 |

The initial staging copy omitted the generated header-audit inputs, which caused the codec suite to fail. The full staging copy corrected that failure. An unpinned series on the final fixtures passed 5/5 on Python 3.11.15 at 1.636594 s, 1.627261 s, and 1.661913 s. No verified Python 3.11.15 series met the target on all three consecutive runs. The final timing wrapper exited 1 for that target miss. Each CTest subprocess exited 0.

## Installed CLI and bare-host smoke

The offline wheel `prologue_collection-0.0.0-py3-none-any.whl` was 652,110 bytes with SHA-256 `ec4361f7320ab3ca93c3eab68d4c5dfb332a9df69d07b5d837a4d31002112b95`. It was built with `pip wheel --no-index --no-deps --no-build-isolation --no-cache-dir`. Both target installs used `pip install --no-index --no-deps --no-compile`, reported `Requires-Python: >=3.11`, and resolved the bundled SGLang declaration. Portable imports loaded zero modules from `torch`, `torch_npu`, `sglang`, and `acl`.

| Command | Python | Exit | Result | Wall (s) |
| --- | --- | ---: | --- | ---: |
| `prologue-cli self-check --build-dir /workspace/prologue/build/clean-stage2` | 3.12.3 | 0 | 5/5 | 2.405511 |
| `prologue-cli self-check --build-dir /workspace/prologue/build/clean-stage2` | 3.11.15 | 0 | 5/5 | 2.415952 |

On bare-host openEuler 22.03 LTS, AArch64, with glibc 2.34, both `--version-json` calls, `prologue project`, `prologue compile-templates`, `prologue_local_graphs actions`, and `prologue_local_graphs expand` exited 0. The CPU fixture expansion reported one attempted action, one built action, and one work interval.

## Hygiene

- `ruff check --no-cache src example` and `git diff --check` exited 0. The Git check excluded the protected paths. `src/` and `example/` contained zero `.pyc` files and zero `__pycache__` directories.
- `src/shared/cost_families.json` SHA-256 was `671453e4faad5240c268606666fd61295527c3386cf5cf0165b8c94900298199`. `src/shared/sglang_contract.json` SHA-256 was `9cf2cd05396f2e3fc82e6d9f9807cae4a46a4d5b71526ce5c8a861dfbe1462da`. Both matched their pre-work digests. The SGLang checkout was clean at `4e155ecc31af486c2878af4943a41c8378f69525`.
- The task used zero NPU card-seconds, zero Git commits, and zero pushes. Git HEAD and refs matched their pre-work values. The task removed `/tmp/prologue-stage25c-r4.oQhsbuIh` and verified its absence.
