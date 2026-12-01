# Stage 1 Step 4R-3 独立快速终审报告 — `reviewer-gemini-b`

> **审查员**：`reviewer-gemini-b`（语义健全度与验证检察官，主审 `D5 / D6 / D7 / D9`）  
> **终审基线**：`stages/stage-01/rulings-r3.md`、`stages/stage-01/review-debate-r3.md` §四、`stages/stage-01/build-receipt.md`（v4）及 `build/clean-stage1` 新双静态 Release 制品  
> **盲审声明**：未读取任何同行 `review-r4-*.md` 报告；严格只读，零业务源码修改，零 `.pyc`/`__pycache__` 污染，零 NPU 卡时。  
> **终审结论**：**评级 `A`｜`Must Fix = 0`｜`Should Improve = 0`｜`Nice to Have = 0`｜同意正式封板 Stage 1 并进入 Stage 2**

---

## 一、Step 3R-3 微补丁逐项实证核验

| 项目 | 语义定级 | 源码核验落点 | 独立对抗实证结果 |
| :--- | :---: | :--- | :--- |
| **`MF-05`** | **Sound** | `src/python/prologue/verification/core/graph_contents.py:143-177, 286-397`（`paths()` 与 `snapshot()` 共用 `_contents()` 两趟无序不变量锚定）<br>`src/engine/core/graph/graph.cpp:320-354`（`scope_anchors` 纳入去 `owner_scope` 的规范 `state_slots` 与配对 `state.access` 端点锚点） | **Python 侧**：`paths()` 通过 `_contents()` 完整对齐 `snapshot()` 比对的所有无 wire-ID 局部字段（`role/site/implementation/parameters/row_call/weights/ports/kv_accesses/slot_accesses/communication/work`）与跨作用域别名锚点，从构造上杜绝排序键弱于比对字段；裸机实测同 `site` 异 `parameters.tokens`（`2` vs `3`）、异 `weights`（`w0` vs `w1`）互换 ID `2↔3` + 倒序后 **0 差异**。<br>**C++ 侧**：裸机 `build/clean-stage1/prologue action-layouts` 实测此前翻转的 `kv:0 read` / `kv:1 write` 同 `site` 换号+倒序用例，`LayoutId` 保持完全一致（`a97e5728c99d3e3f...`）；同槽四端点不同配对 `(2,4)/(3,5)` vs `(2,5)/(3,4)` 置换+重编号保持 `LayoutId` 一致（`daea37095985a112...`），改变配对后 `LayoutId` 正确区分（`62c120c4cacce709...`）。 |
| **`MF-07`** | **Sound** | `src/python/prologue/host/runtime/docker.py:95-108`（`OwnedContainers.stop()` 核查 `returncode != 0` 与 `self.running()`，至多一次有界重试，持续失败抛 `RuntimeError`，外层 `finally: close()` 保留） | 宿主机实测三条分支全部闭环：<br>① **瞬态失败**：`stop` 返回 `1` 且容器存活 → 重查 `ps` (`5.0s`) 后执行第二次 `stop --time 7` (`12.0s`) 成功恢复返回 `True`；<br>② **持续失败**：两次 `stop` 均返回 `1` 且容器仍存活 → 抛出含容器名与 `stderr` 的 `RuntimeError`，且外层 `PredictionPeers.close()` `finally` 仍执行有界 `docker rm --force` (`5.0s`)，零孤儿泄漏；<br>③ **竞态自然退出**：`stop` 返回 `1` 后 `running()` 为空 → 跳过重试直接返回 `False`。 |
| **`SI-02`** | **Sound** | `src/python/prologue/host/runtime/native.py:95-122`（保留 `WNOWAIT` 占位 + `try/finally` 宽限循环 + `waitid` 二次核验防 PGID 复用 + `ChildProcessError` 保护） | 宿主机实测组长提前退出、子进程忽略 `SIGTERM` 且在 `5.0s` 宽限循环内注入二次 `KeyboardInterrupt`：在组长仍可等待时立即发 `SIGKILL` 并于 `0.002s` 内回收组长与孤儿子进程，两 PID 均从 `/proc` 消失且原中断正确向上传播；源码核对组长已外部回收（`ChildProcessError`）时置 `kill = False`、不再对数值 PGID 发信号并安全排空后代。 |

---

## 二、构建、门禁、v4 双静态 ELF 与卫生独立复测

| 检查项 | 执行环境 | 独立实测结果 | 判定 |
| :--- | :--- | :--- | :---: |
| `ctest --show-only=json-v1` | `prologue-modeling:ubuntu24.04` (`runc`, `--network none`) | 精确 3 个套件（`stage1_codec_digest`、`stage1_graph_trace`、`stage1_native_runner`），各注册 1 次 | **PASS** |
| `ctest --parallel 3 --output-on-failure` | 同上 | **3/3 PASS**，实测 **`1.728s`**（`< 2.0s`） | **PASS** |
| `python3 -m prologue self-check --build-dir /workspace/prologue/build/clean-stage1` | 同上 | **rc=0**，实测 **`2.273s`**（`< 5.0s`） | **PASS** |
| `stage1_headers.hpp.includes` | 同上 | **14/14** 自研头独立审计，**`0`** `nlohmann` 泄露，**`0`** warning | **PASS** |
| `compile_commands.json` | 同上 | **51/51** C++ TU 全含五项告警；`service_model.cpp` 含 `-ffp-contract=off`；OpenSSL **0** | **PASS** |
| v4 双静态 AArch64 ELF 核对 | openEuler 22.03 裸机 | `prologue`（`5,954,704 B`，`0555`，`ae784b338a0bdf23695c1a4506f8ce47b62c28b394ef7df353e17e94eeefbc11`）与 `prologue_local_graphs`（`5,516,984 B`，`0555`，`80585a9954f03f8ae1c4f281ab912c56c6e1de967493776de91b3d401a44b213`）：均 `0 PT_INTERP` / `0 DT_NEEDED` / 无动态段，`--version-json`（ABI `1`、契约 `2`、后缀 `24db018c...14c6a3`）与 `build-receipt.md` v4 及 `engine-manifest.json` 逐位一致 | **PASS** |
| 卫生检查 | openEuler 22.03 裸机 | `/root/.local/bin/ruff check --no-cache src example` 全绿；`HEAD == f296662384c4bc4ca3b12bb28bf26311c29310a2`；暂存区空；`git diff --check` 洁净；`src/`、`example/` 零 `__pycache__`/`*.pyc`；`build/clean-stage1/` 零残留 `.prologue-native-*`；零残留夹具容器；`0` NPU 卡时 | **PASS** |

---

## 三、最终结论

- **全阶段 Stage 1 遗留问题数**：`Must Fix = 0`、`Should Improve = 0`、`Nice to Have = 0`（9/9 `MF`、8/8 `SI`、`NH-01`、`LA-01..LA-03` 全部闭环，零回归）。
- **综合评级**：**`A`**。
- **裁定建议**：建议汇总写入 `stages/stage-01/review-debate-r4.md` 呈交协调者签发 `verdict.md` 封板 Stage 1，并进入 Stage 2。
