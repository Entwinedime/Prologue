# Stage 1 Step 4R-3 最终微补丁盲审报告 · `reviewer-gemini-a`（原理与最小性检察官）

- **审查员**：`reviewer-gemini-a`（模型锁定 `gemini-4-neon-xhigh`，严格只读盲审，撰写前未阅读任何同行 `review-r4-*.md`）
- **审查基准**：`stages/stage-01/rulings-r3.md`、`stages/stage-01/review-debate-r3.md` §四、`stages/stage-01/build-receipt.md`（v4）、Step 3R-3 微补丁 diff 及 `build/clean-stage1/` 最新双静态 ELF
- **终审结论**：**`A` 级 · 通过（`Must Fix = 0`，`Should Improve = 0`）**，建议汇总 `stages/stage-01/review-debate-r4.md` 后由 `@coordinator` 签发 `verdict.md` 封板 Stage 1 并进入 Stage 2。

---

## 一、Step 3R-3 三项收口逐项穿透核验（源码 + 裸机独立实测）

| 门控 | 源码落点与原理/最小性核验 | openEuler 22.03 裸机独立实测 | 结论 |
| :--- | :--- | :--- | :---: |
| **`MF-05`** | **Python（`graph_contents.py:143-177,286-397`）**：抽象统一单真源 `_contents()` 同时驱动 `paths()` 与 `snapshot()`，先以局域归一化内容与语义锚点标注跨作用域/资源/存储/通道别名，再据此构造无 wire-ID 依赖的完整子树排序键，零重复代码且覆盖 `snapshot()` 全部比对字段（`parameters`/`row_call`/`weights`/`ports`/`kv_accesses`/`slot_accesses`/`communication`/`work`）；**C++（`graph.cpp:331-345`）**：将去 `owner_scope` 的规范 `state_slots` 声明与配对状态访问语义端点锚点 `state.access` 纳入 `scope_anchors`/`subtree` 排序键 | 构造同 `site`（`layer`）同级子作用域 `2/3`，仅 `parameters.tokens`（`2` vs `3`）与 `state_slots`（`kv:0 read` vs `kv:1 write`）不同；互换 `2↔3` 并反转 `scopes` 数组后，真实 `prologue action-layouts` 输出逐字节相等的 `layout_id` 与 `identity`，Python `GraphContents.differences()` 报告 **0 差异** | **CLOSED** |
| **`MF-07`** | `docker.py:95-108`：`OwnedContainers.stop()` 最多两次尝试有界 `docker stop --time 7`（`timeout=12s`），`rc==0` 返回 `True`；非零时重查 `self.running()`（已自然退出直接返回 `False` 零额外等待，仍运行则重试一次）；持续失败抛出携带容器名与 `stderr` 的 `RuntimeError`，且外层 `PredictionPeers.close()` 保留 `finally: OwnedContainers([self.name]).close()` 兜底清理防孤儿泄漏 | 注入 `attach rc=125` + 运行中容器：① 瞬态 `stop rc=1 -> 0` 触发一次有界重试并恢复（`ps -> stop -> ps -> stop -> ps -> rm`）；② 持续 `stop rc=1 -> 1` 抛出含容器名与 `daemon busy` 的 `RuntimeError` 且外层仍执行 `docker rm --force` 防泄漏 | **CLOSED** |
| **`SI-02`** | `native.py:95-123`：`reap_process_group()` 保留 `waitid(P_PID, WEXITED \| WNOWAIT \| WNOHANG)` 组长僵尸态占位，以 `try/except ChildProcessError/finally` 包裹宽限循环：二次中断时复检组长仍受控才发 `SIGKILL` 并回收父子进程；遇 `ECHILD` 不再对数值 PGID 发信号并安全排空后代 | 裸机实测组长早退 + 忽略 `SIGTERM` 的子进程，在 `5.0s` 宽限循环注入 `KeyboardInterrupt`：`< 1.0s` 内触发 `SIGKILL`、双进程彻底消失且准确传播 `KeyboardInterrupt`；向已不存在的组长 PID 调用 `reap_process_group` 安全退出无异常 | **CLOSED** |

---

## 二、构建、双静态 ELF、计时门与卫生独立复核

- **无网容器门（`prologue-modeling:ubuntu24.04`，`--runtime runc --network none`）**：
  - `ctest --show-only=json-v1`：精确 `['stage1_codec_digest', 'stage1_graph_trace', 'stage1_native_runner']` 各注册 1 次。
  - `ctest --parallel 3 --output-on-failure`：**3/3 Passed**，CTest `1.76 s` / 墙钟 **`1.796 s`**（`< 2.0 s`）。
  - `python3 -m prologue self-check --build-dir /workspace/prologue/build/clean-stage1`：**3/3 Passed**，墙钟 **`2.334 s`**（`< 5.0 s`）。
  - `build/clean-stage1/stage1_headers.hpp.includes`：**14/14** 独立公开头 `-fsyntax-only -H` 全绿，零 `nlohmann/`、零 `warning:`。
- **openEuler 22.03 LTS AArch64 裸机核验（与 `build-receipt.md` v4 逐位一致）**：
  - `build/clean-stage1/prologue`：`mode=0555`，`5,954,704` B，SHA-256 `ae784b338a0bdf23695c1a4506f8ce47b62c28b394ef7df353e17e94eeefbc11`，静态 AArch64 ELF（0 `PT_INTERP` / 0 `DT_NEEDED` / 0 动态库及版本依赖）。
  - `build/clean-stage1/prologue_local_graphs`：`mode=0555`，`5,516,984` B，SHA-256 `80585a9954f03f8ae1c4f281ab912c56c6e1de967493776de91b3d401a44b213`，静态 AArch64 ELF。
  - 双 `--version-json`：`abi_revision=1`、`contract_revision=2`、`build="Linux-aarch64-GNU-13.3.0-Release-24db018cdcb81e51707ad3526c7f61a7428ceaf6a355e31179624a343614c6a3"`。
- **代码与仓库卫生**：`/root/.local/bin/ruff check --no-cache src example`（`All checks passed!`）、`git --no-optional-locks diff --check`（exit 0）、`HEAD == f296662384c4bc4ca3b12bb28bf26311c29310a2`（0 提交）、`src/` 与 `example/` 零 `__pycache__`/`.pyc`、`0` NPU 卡秒、`.personal/` 与 `docs/note.md` 零触碰。

---

## 三、终审结论

- **残余 `Must Fix`**：**0**（全部 9/9 原 `MF-01..MF-09` 完整闭环）
- **残余 `Should Improve`**：**0**（全部 8/8 `SI-01..SI-08` 与 `NH-01` 完整闭环，`LA-01..LA-03` 保持完好）
- **终审评级**：**`A`** — 同意即刻汇总 `review-debate-r4.md` 呈交 `@coordinator` 封板 Stage 1，正式推进 Stage 2。
