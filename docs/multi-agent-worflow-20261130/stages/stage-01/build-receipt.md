# Stage 1 Step 3R-3 build receipt v4

- Builder session `01a22ce8-9680-7062-9e2a-267037beb3d5`, verified on 2026-12-01 UTC
- Baseline HEAD `f296662384c4bc4ca3b12bb28bf26311c29310a2`
- Build directory `/home/prologue/build/clean-stage1`, mounted at `/workspace/prologue/build/clean-stage1`
- Offline image `prologue-modeling:ubuntu24.04`, ID `sha256:714f7f2cf777a60c2f1e5e9db3574b7435d72856253afe93d30204629e6a7326`, GCC/G++ 13.3.0, Python 3.12.3
- Bare-metal host openEuler 22.03 LTS, AArch64, glibc 2.34, Python 3.10.2
- NPU use 0 card-seconds. Independent final review and coordinator sign-off are pending.

## Release artifacts

Container, UID 65534 and bare-metal SHA-256 values match. Both executables have mode `0555`.

| ELF | Bytes | SHA-256 |
| --- | ---: | --- |
| `prologue` | 5,954,704 | `ae784b338a0bdf23695c1a4506f8ce47b62c28b394ef7df353e17e94eeefbc11` |
| `prologue_local_graphs` | 5,516,984 | `80585a9954f03f8ae1c4f281ab912c56c6e1de967493776de91b3d401a44b213` |

Container and bare-metal `--version-json` agreed.

```json
{"binary":"prologue","abi_revision":1,"contract_revision":2,"build":"Linux-aarch64-GNU-13.3.0-Release-24db018cdcb81e51707ad3526c7f61a7428ceaf6a355e31179624a343614c6a3"}
{"binary":"prologue_local_graphs","abi_revision":1,"contract_revision":2,"build":"Linux-aarch64-GNU-13.3.0-Release-24db018cdcb81e51707ad3526c7f61a7428ceaf6a355e31179624a343614c6a3"}
```

## Offline Release and timing

```bash
docker run --rm --runtime runc --network none -i \
  -v /home/prologue:/workspace/prologue -w /workspace/prologue \
  prologue-modeling:ubuntu24.04 bash -s < /tmp/prologue-codex/stage1r3-offline.sh

docker run --rm --runtime runc --network none --user 65534:65534 -i \
  -v /home/prologue:/workspace/prologue -w /workspace/prologue \
  prologue-modeling:ubuntu24.04 bash -s < /tmp/prologue-codex/stage1r-nonroot.sh
```

The Release script used `LC_ALL=C`, `PYTHONDONTWRITEBYTECODE=1` and the build directory as `TMPDIR`. Its full output is in `/tmp/prologue-codex/stage1r3-offline-final.log`.

| Command | Exit | Observed result |
| --- | ---: | --- |
| `cmake -S . -B /workspace/prologue/build/clean-stage1 -DCMAKE_BUILD_TYPE=Release -DBUILD_TESTING=ON` | 0 | 0.236 s. |
| `cmake --build /workspace/prologue/build/clean-stage1 --clean-first --parallel 12` | 0 | 58.348 s. 61 steps, 0 compiler warnings and 0 compiler or linker errors. |
| `ctest --test-dir /workspace/prologue/build/clean-stage1 --show-only=json-v1` | 0 | One entry each for `stage1_codec_digest`, `stage1_graph_trace` and `stage1_native_runner`. |
| `/workspace/prologue/build/clean-stage1/stage1_contracts_test` | 0 | 0.002 s. |
| `ctest --test-dir /workspace/prologue/build/clean-stage1 --parallel 3 --output-on-failure` | 0 | 1.775 s wall, 1.76 s reported by CTest. All three passed. |
| `python3 -m pip install --no-index --no-cache-dir --no-build-isolation --no-deps --no-compile --target /workspace/prologue/build/clean-stage1/cli-package.52paYd44/installed /workspace/prologue/build/clean-stage1/cli-package.52paYd44` | 0 | 1.584 s. Installed the wheel into an isolated target directory. |
| `prologue-cli self-check --build-dir /workspace/prologue/build/clean-stage1` | 0 | 2.273 s. `PYTHONPATH` and `PATH` pointed at the isolated install. All three passed. |
| `env PYTHONPATH=src/python python3 -m prologue self-check --build-dir /workspace/prologue/build/clean-stage1` | 0 | 2.233 s. All three passed. |

All 51 C++ compile commands used `-Wall -Wextra -Wpedantic -Wconversion -Wshadow`. `service_model.cpp` used `-ffp-contract=off`. Generated link rules showed zero OpenSSL dependencies. All 14 first-party graph and contracts headers passed standalone `-fsyntax-only -H` with zero `nlohmann/` includes, warnings or errors. The include log is `build/clean-stage1/stage1_headers.hpp.includes`.

The UID 65534 configuration completed in 0.060 s. `cmake --build /workspace/prologue/build/clean-stage1/uid65534 --parallel 10 --target prologue prologue_local_graphs` completed in 19.992 s. Corrupting the isolated `libprologue_sglang.a` produced the expected incremental linker exit 1 in 0.057 s and preserved both published SHA-256 values and inodes. After restoring the archive, the incremental `cmake --build /workspace/prologue/build/clean-stage1/uid65534 --parallel 2 --target prologue prologue_local_graphs` succeeded in 0.454 s. It republished both ELFs as `0555` with the Release hashes and new inodes. Commands and output are in `/tmp/prologue-codex/stage1r3-nonroot.log`.

## Bare-metal verification and hygiene

```bash
bash /tmp/prologue-codex/stage1r3-host.sh
```

The host script used `LC_ALL=C`, `PYTHONDONTWRITEBYTECODE=1`, `PYTHONPATH=/home/prologue/src/python`, `LD_LIBRARY_PATH=/opt/fusionstorage/python3.10/lib` and `TMPDIR=/tmp/prologue-codex`. Python commands below used `/opt/fusionstorage/python3.10/bin/python3.10`. Full output is in `/tmp/prologue-codex/stage1r3-host.log`.

| Command | Exit | Observed result |
| --- | ---: | --- |
| `sha256sum` and `--version-json` for both Release ELFs | 0 | Container and host values matched. The UID 65534 build matched both hashes. |
| `LC_ALL=C readelf -h -l -d -V build/clean-stage1/prologue build/clean-stage1/prologue_local_graphs` | 0 | Both AArch64 with zero `PT_INTERP`, `DT_NEEDED`, dynamic sections or version dependencies. Container and host reports matched after normalizing paths. See `/tmp/prologue-codex/stage1r3-host-readelf.log`. |
| `python src/engine/tests/stage1.py host_smoke /home/prologue/build/clean-stage1 unused` | 0 | 1.311 s. Native `project`, `action-layouts`, template compilation and linking, `prologue_local_graphs actions` and `expand`, measured and modeled CPU `AF_UNIX serve`, and `serve-batch` passed. |
| `python src/engine/tests/stage1.py stubborn /home/prologue/build/clean-stage1 5.0` | 0 | 5.614 s overall. The TERM-ignoring leader and descendant were reaped after 5.001 s of grace. |
| `python /tmp/prologue-codex/stage1r3-siblings.py` | 0 | 0.722 s. The same-site parameter, alias, and state-access permutation regressions passed on the host. |
| `python src/engine/tests/stage1.py container_grace /home/prologue/build/clean-stage1 unused` | 0 | 6.303 s overall. The real CPU container took 0.416 s to create and 5.200 s to attach and stop. It returned 124 and printed `flushed after TERM`. |
| `python /tmp/prologue-codex/stage1r-imports.py` | 0 | Parsed 227 modules. The eager import graph was acyclic across 115 reachable modules. Imported 111 modules with Torch, SGLang, and device SDK imports blocked. No blocked imports were attempted or loaded. |
| `/root/.local/bin/ruff check --no-cache src example` | 0 | All checks passed. |
| `git --no-optional-locks diff --check` on authorized Stage 1 paths | 0 | Clean. HEAD matched the baseline. |
| `find src example \( -name __pycache__ -o -name '*.pyc' \) -print` | 0 | Zero bytecode paths. |
| `timeout 8s docker ps --all --filter name=prologue-stage1-cpu --format '{{.Names}}'` | 0 | Zero CPU fixture containers remained. |

## Step 3R-3 closure

Evidence for [rulings-r3.md](./rulings-r3.md) and §四 of [review-debate-r3.md](./review-debate-r3.md).

| Gate | Change and observed evidence |
| --- | --- |
| **MF-05** | Python sibling sorting uses the normalized snapshot contents and labels semantic references before assigning paths. Same-site siblings with `parameters.tokens` 2 and 3, and siblings with distinct resource alias relations, had zero snapshot differences after IDs `2↔3` and array reversal. C++ sibling sorting includes owner-independent state-slot declarations and paired state-access endpoint anchors. Bare-metal declaration-only siblings (`kv:0 read` and `kv:1 write`) retained LayoutId `98b50e9ff4668c32f46f263b55251b8e2121e3f2eb3b687e8f39b52282bf879a`. Same-slot pairings `(2,4)/(3,5)` and `(2,5)/(3,4)` retained LayoutId `ccd61422ddb6d6a6a6289051b40742a019e436212c828e59c7ef38c51c5364d1` under permutation and event renumbering. Both fixtures verified external event bindings. Changing the pairings changed LayoutId. The existing ActionId exclusion test passed. |
| **MF-07** | With attach exit 125 and a core timeout, a failed Docker stop triggered one retry while the owned container stayed running. Each `stop --time 7` had a 12 s timeout. Persistent failure surfaced the container name and stderr, and the outer cleanup ran `rm --force` with a 5 s timeout. Transient failure recovered without invoking removal on a running container. An already-exited container skipped stop, and natural exit after a failed stop skipped the retry. |
| **SI-02** | `waitid` with `WNOWAIT` kept the leader waitable through signaling. The early-exit leader and stubborn descendant were reaped after 0.151 s under 0.15 s grace. Injected `KeyboardInterrupt` during the 5 s grace caused SIGKILL while the leader was still waitable, reaped both processes in 0.002 s and propagated the interrupt. Injected final leader `ECHILD` drained the remaining descendant without another signal. The separate bare-metal production grace probe passed. |
| **Build & Publish** | Clean offline Release passed with zero compiler warnings and 14/14 header audits. The three CTest suites registered exactly once and passed in 1.775 s. The installed CLI passed in 2.273 s. The UID 65534 run preserved and republished both `0555` ELF artifacts. Bare-metal hashes, ELF metadata, versions, CPU smoke, import checks, Ruff and workspace hygiene passed. |
