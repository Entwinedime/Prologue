# Stage 2.5(c) Wave 2 R1 build receipt

Verified on 2026-12-02 on `refactor/clean-architecture`, with `HEAD` at `1c49106`. All six acceptance CTest runs passed 5/5 and finished below 1.65 s. The clean Release build, both installed CLI runs, bare-host smoke and cold offline SGLang build also passed. This work used 0 NPU card-seconds, 0 Git commits and 0 pushes.

## Implementation

| Ruling | Delivered |
| --- | --- |
| MF-25C-06 | Closed immutable JSON schema values and an explicit opaque payload, additive root envelopes, required-key precedence, canonical set ordering, and typed SGLang declarations. The bytearray snapshot owns its bytes and cached identities. The native batch agrees on the 14 negative vectors and one valid declaration, including the missing `/collective_payload_consistency/0/ports` precedence case. |
| MF-25C-07 | Activation classifies expected foreign failures and preserves programmer exceptions and their traceback. Required hook installation and verification readers validate input at their owned seams. Offline patch staging preserves file mode and replaces whole files atomically. The retry fixture interrupts the second replacement and verifies the complete preimage/postimage mix. |
| MF-25C-08 | Typed legacy, split and addressed publication readers, reference checks with field pointers, bottom-up directory sync and committed-pointer recovery. Qualification receipts validate qualifying and untriggered answers and reject a second query digest. Native template reading remains authoritative for causality, rebinding and overlap qualification. |
| MF-25C-09 and Python MF-25C-10 | One pinned-binary digest on the hard-link path, single-pass canonical encoding, batched native vectors, and independent fixture scheduling. Tests cover 80 recursive wire trees with exact binary64 bits, all 11 digest domains in one native invocation, 12 capture triples and 24 slot and receipt cases. Directory-sync and activation fault injection exercise the actual transaction and lifecycle interfaces. |
| MF-25C-11 | Modern-code-paradigm v2.0 with nine laws and four references. Review contract §3.3 now has the four provisions for D4, D5/D6, D7/D8 and D9. |

The Python seeds were `20261202`, `0x25C010` and `0x25C040`. `PROLOGUE_PBT_SEED` overrides the defaults for replay. A supplemental CPU probe also passed the canonical key/node and UTF-8 byte budgets, malformed verification graph diagnostics, and unchanged propagation of injected `KeyError`, `TypeError`, `AttributeError` and `AssertionError`.

## Release build and executable receipt

The clean build ran in `prologue-modeling:ubuntu24.04` with GCC 13.3.0 and Ninja. The host checkout at `/home/prologue` was mounted at `/workspace/prologue`. Both commands exited 0. The 178 s rebuild included `stage1_header_check` and 56 C++23 translation units under `-Werror`, with zero warnings. The header audit checked 26 standalone headers and found no forbidden include leaks. All six `core/contracts` headers have production consumers.

```sh
cmake -S . -B build/clean-stage2 -G Ninja -DCMAKE_BUILD_TYPE=Release -DBUILD_TESTING=ON -DCMAKE_CXX_FLAGS=-Werror
cmake --build build/clean-stage2 --clean-first --parallel 16
```

| Static AArch64 ELF | Wave 1 bytes | Wave 2 bytes | Wave 2 delta | Full R1 delta vs. pre-Wave 1 | Mode | SHA-256 |
| --- | ---: | ---: | ---: | ---: | --- | --- |
| `prologue` | 6,553,936 | 6,553,936 | 0 | +8,568 | `0555` | `06fd410b0cfce46e8bec6c0887472aee5fda0a576a439a2c04404869c641d7d4` |
| `prologue_local_graphs` | 5,194,128 | 5,194,128 | 0 | +77,592 | `0555` | `10e196217b056127f3b0303441a123953cf9ed1accf0714ad6fd61e951850667` |

Both ELFs have zero `PT_INTERP` segments, zero `DT_NEEDED` entries and zero version dependencies. Raw SGLang declaration and cost catalog embedding counts were `(1,1,1,0)`, in executable order. Both reported ABI revision 1, contract revision 2 and build ID `Linux-aarch64-GNU-13.3.0-Release-37882209dd69179c9a68ebabedc930a95f0288cfedebe2f3192600b25b8318be`.

## Dual-interpreter CTest

The same GCC 13.3 Release binaries and CTest installation served both interpreter legs. Python 3.12.3 used the modeling image's `/usr/bin/python3`. Python 3.11.15 used the SGLang environment image's executable, shared library and shipped standard library mounted read-only at `/usr/local/python3.11.15`. The bind-mounted CTest registration for 3.11 changed only the interpreter path. This preserves the SGLang image's normal standard-library startup behavior while using GCC 13.3 for the negative compile test. Every container run used `--runtime runc --network none`, and both interpreters reported `__debug__ = True`. The C++ fixture checks use explicit failures in Release.

```sh
ctest --test-dir build/clean-stage2 --show-only=json-v1
ctest --test-dir build/clean-stage2 --output-on-failure --parallel 5
```

The five registrations use `cmake -E env PYTHONPATH=/workspace/prologue/src/python PYTHONDONTWRITEBYTECODE=1 TMPDIR=/workspace/prologue/build/clean-stage2` followed by the selected interpreter. `stage1.py` runs `codec_digest`, `graph_trace` and `native_runner` with the build directory and `/usr/bin/g++`. `stage2.py` runs `template_closure` and `sglang_contract` with the same build directory.

| Python | Run | Exit | Result | External wall (s) | Codec (s) | Graph (s) | Runner (s) | Templates (s) | SGLang (s) |
| --- | ---: | ---: | --- | ---: | ---: | ---: | ---: | ---: | ---: |
| 3.12.3 | 1 | 0 | 5/5 | 1.502231 | 1.16 | 1.35 | 1.19 | 1.49 | 1.36 |
| 3.12.3 | 2 | 0 | 5/5 | 1.502245 | 1.23 | 1.34 | 1.19 | 1.45 | 1.48 |
| 3.12.3 | 3 | 0 | 5/5 | 1.408483 | 1.10 | 1.33 | 1.26 | 1.39 | 1.36 |
| 3.11.15 | 1 | 0 | 5/5 | 1.632044 | 1.17 | 1.40 | 1.26 | 1.62 | 1.56 |
| 3.11.15 | 2 | 0 | 5/5 | 1.635624 | 1.18 | 1.43 | 1.27 | 1.62 | 1.57 |
| 3.11.15 | 3 | 0 | 5/5 | 1.583083 | 1.19 | 1.41 | 1.24 | 1.56 | 1.56 |

Each external wall time is a monotonic measurement around the CTest subprocess, including its startup and exit. The suite columns reproduce CTest's two-decimal times. All six were below the 1.65 s target and 2.0 s hard ceiling. Development probes exceeded the target before fixture scheduling and codec changes. An interpreter-only copy that omitted the SGLang image's shipped standard-library bytecode was also slower. The table uses the final source and the normal interpreter distributions.

## Offline package, bare-host and Docker gates

The offline wheel build used `pip wheel --no-index --no-deps --no-build-isolation --no-cache-dir`. Each image installed the same `py3-none-any` wheel using `pip install --no-index --no-deps --no-compile --target <install>`. The wheel SHA-256 was `717b63886ae33332acc539dfa30f5a33bc9206c345b7fa5e6c042a8d94d135aa`. Both installs reported `Requires-Python: >=3.11`, the package located its bundled SGLang declaration, and portable CLI, observation, release and runner imports loaded zero modules from `torch`, `torch_npu`, `sglang` or `acl`.

| Installed command | Python | Exit | Result | External wall |
| --- | --- | ---: | --- | ---: |
| `prologue-cli self-check --build-dir build/clean-stage2` | 3.12.3 | 0 | 5/5 | 2.177135 s |
| `prologue-cli self-check --build-dir build/clean-stage2` | 3.11.15 | 0 | 5/5 | 2.322806 s |

On bare-host openEuler 22.03 LTS with glibc 2.34, both `--version-json` calls passed, followed by `prologue project`, `prologue compile-templates`, `prologue_local_graphs actions` and `prologue_local_graphs expand`. The expansion reported one attempted and one built action. All six native commands exited 0.

The cold build used a tar context containing the Dockerfile, installer, pinned SGLang tree and patch script. It exited 0 in 6 s. The temporary tag and its exported image were removed.

```sh
tar --exclude-vcs -cf - docker/images/sglang/Dockerfile docker/images/sglang/install_sglang.sh third_party/sglang \
  src/python/prologue/integrations/frameworks/sglang/abi/patch_4e155ecc.py |
  docker build --progress plain --network none --no-cache --target sglang-patched \
    --build-arg SGLANG_REVISION=4e155ecc31af486c2878af4943a41c8378f69525 \
    -f docker/images/sglang/Dockerfile -t prologue-wave2-cold:stage25c -
docker image rm prologue-wave2-cold:stage25c
```

## Hygiene and scope

- `ruff check --no-cache src example` and `git diff --check` exited 0. The full-tree scan covered 117 C++ sources and headers and 234 Python modules. The C++ cleanroom had zero forbidden includes or algorithms, zero `throw`/`try`/`catch` and zero local-document or member-erase matches. Mechanical review prompts found 15 `without_fields` matches, 244 accessor matches and 51 assert/cast matches. The public negative and diagnostic-parity tests ran under the Release gate.
- The Python scan found zero bare object schema plans, Python 3.12-only type declarations or `isinstance(x, int)` wire checks. It found one explicit foreign `inspect.signature` exception translation and 31 postponed-annotation imports outside the migrated files.
- `cost_families.json` remains at SHA-256 `671453e4faad5240c268606666fd61295527c3386cf5cf0165b8c94900298199`. The SGLang declaration raw SHA-256 is `9cf2cd05396f2e3fc82e6d9f9807cae4a46a4d5b71526ce5c8a861dfbe1462da`. The SGLang gitlink and clean checkout both resolve to `4e155ecc31af486c2878af4943a41c8378f69525`.
- `src/` and `example/` contain zero `.pyc` files and zero `__pycache__` directories. The write-protected historical `data/` tree contains 137 pre-existing `.pyc` files and 41 cache directories. The scan excluded `.personal/` and `docs/note.md`.
- Directory durability was checked with ordered software fault injection. Temporary wheel installs, profiling files and the read-only interpreter volume were removed after verification.
