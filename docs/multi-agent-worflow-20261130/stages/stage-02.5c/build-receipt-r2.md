# Stage 2.5(c) Round 2 build receipt

Verified on 2026-12-02 at Git HEAD `1c49106d48cf0f9d080f30471ea900e8fe26d911`. The clean Release build passed with zero warnings. All six timed CTest runs passed 5/5 on the two requested Python versions, with a maximum wall time of 1.634034 s on the tmpfs-backed test workspace described below.

## Rulings and regression coverage

| Ruling | Verified behavior |
| --- | --- |
| MF-R2-01 | A fixed-child cut suppresses map ambiguity. The sole candidate produces a selection gap, and a viable sibling is selected and identified by the query. |
| MF-R2-02 | A frame's guard fault stops its body evaluation. The four probes cover a false fixed child, a zero symbolic repeat, a false child inside a mapped member, and an overlapping map next to a viable sibling. |
| MF-R2-03 | Fixed and mapped row calls use the same member and slice geometry checks as graph validation. A two-element row against a one-element slice fails during selection. The nested mapped fixture yields identical query and instantiation diagnostics, and the valid sibling instantiates with one element. The old Release CLI reproduced the erroneous covered query. |
| MF-R2-04 | Binary `eq`, `add` and `mul` canonicalize operands at construction. Swaps and serialization round-trips preserve values and full diagnostics for dual-overflowing operands. Longer arithmetic retains its checked fold order. |
| MF-R2-05 | C++ and Python reject `[0]` and `[0, 1, 567]` at the indexed causality row in legacy, split and addressed inputs. |
| MF-R2-06 | Digestless replay checks each query's primary asset and support set. Tests reject separate primary and support swaps that preserve the aggregate product names and accept a support reorder. |
| SI-R2-01 | The 36 seeded DAG cases generate touching host and shared-submission stream runs. The oracle checks actual merges, retained cuts, per-lane repeat counts, projected and extracted work intervals, and reachability over edges and work. The default seed is `0x25C020` and `PROLOGUE_PBT_SEED` overrides it. |
| SI-R2-02 | A proof for an explicitly empty member table cannot be reused with a missing member table. Instantiation with `{}` produces the same `/work/members` diagnostic with and without the proof. The empty diagnostic string initializes inside its accessor. |
| SI-R2-03 | Shard publication normalizes validated immutable inputs at the write boundary. The deeply immutable addressed fixture round-trips through the shard and manifest readers and matches the mutable publication. |

## Release rebuild

The checkout was mounted at `/workspace/prologue` in `prologue-modeling:ubuntu24.04` with `--runtime runc --network none`. GCC 13.3.0 and Ninja completed all 69 steps in 175 s with zero warnings. The standalone `stage1_header_check` target exited 0 after the build generated the audit for 26 headers.

```sh
cmake -S . -B build/clean-stage2 -G Ninja -DCMAKE_BUILD_TYPE=Release -DBUILD_TESTING=ON -DCMAKE_CXX_FLAGS=-Werror
cmake --build build/clean-stage2 --clean-first --parallel 16
cmake --build build/clean-stage2 --target stage1_header_check
```

| Static AArch64 ELF | Mode | Bytes | Delta from R1 | SHA-256 |
| --- | --- | ---: | ---: | --- |
| `prologue` | `0555` | 6,554,912 | +976 | `58b9483c97ce7949cb15528795d9f6790e0bc907f676e4143fa23a33b57a25fa` |
| `prologue_local_graphs` | `0555` | 5,194,848 | +720 | `3cbb64ae00352706ad0942f73e22eb87d386da45daf5d45a4ea035b5ee728067` |

Both ELF headers report AArch64. Each executable has zero `PT_INTERP` segments, zero `DT_NEEDED` entries and zero version dependencies. The raw byte counts for `prologue × cost families`, `prologue × SGLang declaration`, `prologue_local_graphs × SGLang declaration` and `prologue_local_graphs × cost families` are `(1, 1, 1, 0)`. Both executables report ABI revision 1, contract revision 2 and build ID `Linux-aarch64-GNU-13.3.0-Release-1851fed2212e2fb665d86b6ce3786af758eaf911a2945d8d40e748db38c92b8d`.

## Dual-interpreter CTest

Each interpreter ran `ctest --output-on-failure --parallel 5` three consecutive times. Python 3.12.3 used the modeling image's `/usr/bin/python3`. Python 3.11.15 used the executable, shared library and shipped standard library from `prologue-sglang-env:ubuntu22.04`, mounted read-only. Its CTest registration differed only in the interpreter path. Both reported `__debug__ = True`.

The timing containers used `--runtime runc --network none --cpuset-cpus=144-167 --cpuset-mems=6`. The build path was backed by tmpfs for these runs. The five executables and the header audit artifacts came from the Release rebuild, and `cmp` verified all five executables byte for byte before testing. CTest retained the five registrations and ran against the workspace source with `PYTHONDONTWRITEBYTECODE=1`. External wall time includes CTest startup and exit. Suite times come from CTest.

| Python | Run | Exit | Result | Wall (s) | Codec (s) | Graph (s) | Runner (s) | Templates (s) | SGLang (s) |
| --- | ---: | ---: | --- | ---: | ---: | ---: | ---: | ---: | ---: |
| 3.12.3 | 1 | 0 | 5/5 | 1.478655 | 1.22 | 1.21 | 1.16 | 1.46 | 1.30 |
| 3.12.3 | 2 | 0 | 5/5 | 1.476168 | 1.22 | 1.21 | 1.16 | 1.46 | 1.29 |
| 3.12.3 | 3 | 0 | 5/5 | 1.481995 | 1.22 | 1.21 | 1.16 | 1.47 | 1.30 |
| 3.11.15 | 1 | 0 | 5/5 | 1.633304 | 1.24 | 1.30 | 1.21 | 1.61 | 1.46 |
| 3.11.15 | 2 | 0 | 5/5 | 1.634034 | 1.22 | 1.50 | 1.20 | 1.62 | 1.46 |
| 3.11.15 | 3 | 0 | 5/5 | 1.627259 | 1.23 | 1.29 | 1.21 | 1.61 | 1.44 |

The initial ext4-backed runs passed 5/5 on both interpreters. Python 3.12.3 took 1.548304–1.598017 s. Python 3.11.15 took 1.725491–1.772742 s, above the 1.65 s target and below the 2.0 s hard ceiling. The tmpfs-backed runs above met both limits.

## Installed CLI and bare-host smoke

The offline wheel had SHA-256 `f79b8cc5a13f2a803af72c6249d1bdcfa3ff9351715a229fa576d222dc25a9c3`. The installed `prologue-cli self-check --build-dir build/clean-stage2` used the original ext4-backed Release build and exited 0 with 5/5 suites on both interpreters. External wall time was 2.177441 s on Python 3.12.3 and 2.431383 s on Python 3.11.15, within the 5.0 s limit.

On bare-host openEuler 22.03 LTS, AArch64, with glibc 2.34, both `--version-json` calls succeeded. A CPU fixture passed `prologue project`, `prologue compile-templates`, `prologue_local_graphs actions` and `prologue_local_graphs expand`. Expansion emitted a graph with work and reported one attempted and one built action. All six native commands exited 0.

## Hygiene

- `ruff check --no-cache src example` and `git diff --check` exited 0. The source and example trees contain zero `.pyc` files and zero `__pycache__` directories.
- The cost catalog SHA-256 is `671453e4faad5240c268606666fd61295527c3386cf5cf0165b8c94900298199`. The SGLang declaration SHA-256 is `9cf2cd05396f2e3fc82e6d9f9807cae4a46a4d5b71526ce5c8a861dfbe1462da`. The SGLang checkout is clean at `4e155ecc31af486c2878af4943a41c8378f69525`.
- This work used 0 NPU card-seconds, 0 Git commits and 0 pushes. The protected paths `.personal/` and `docs/note.md` were excluded. The task's `/tmp/` scratch directory, including the interpreter copy, timings, wheel, install and smoke fixtures, was removed.
