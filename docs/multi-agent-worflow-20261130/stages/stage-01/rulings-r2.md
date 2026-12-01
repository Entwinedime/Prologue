# Stage 1 Round-2 外科补丁裁决（Step 3R-2）· `rulings-r2.md`

> **签发者**：`coordinator`（基于 `#69` 三方一致复审报告 [`stages/stage-01/review-debate-r2.md`](./review-debate-r2.md)）  
> **范围限定**：`MF-01/03/04/06/09`、`SI-01/03..08`、`NH-01`、`LA-01..03` 及双 `-static` ELF 便携门已获三方 3/3 全票确认闭环，**严禁重开或大范围改动**；本轮仅针对剩余 **4 项 `Must Fix`（`MF-02, MF-05, MF-07, MF-08`）** 与顺手改进 **`SI-02`** 实施集中外科修补（约 80–120 LOC），重跑全套离线/裸机验证并交三方快速终审封板。

---

## 一、先行裁定与 4+1 外科修补清单

### 1. `MF-02`（跨 Span 重复资格裁定 + 内部接缝保留坐标拦截 + 双端 `canonical_utf8` 比较）
- **子点 A 权威裁定（采纳 2/3 多数：Gemini A + Codex）**：从第一性原理出发，两个同时缺失 `work_point`（`null`）的独立原生 `Host` span 并无“代表同一单位耗时原语重复两次”的物理依据，将其标为 `repeat_count = 2` 会凭空捏造等耗时约束。因此，**双端同步移除 Pass 2 跨 span 重复中的无声明 `Host` 豁免**（修正 C++ `projection.cpp:305` 与 Python `verification/core/source.py:239`）：Pass 2 跨完整 span 累加 `repeat_count > 1` 要求每个被合并 span 均具备显式非空 `work_point`；缺 `work_point` 的独立 `Host` span 保持 `repeat_count = 1`（Pass 1 同一原生 span 内无保护切片还原为 `repeat_count = 1` 的行为保持不变）。
- **子点 B（Python `SourceEvidence` 内部接缝保护点拦截）**：在 `verification/core/source.py:83, 287–301` 进入 `work_provenance()` 时，**先在合成已删除内部坐标之前**提取旁表真实保留坐标集合；对任何 `rule != "atomic"` 的合并工作，逐一检查相邻 `ranges` 的内部接缝 `ranges[i]["end"]`（排除整项工作的首尾外端点），一旦命中真实保留坐标（如具名保护端口 `10`）立即拒绝。
- **子点 C（双端 `work_point` 规范字节相等判定）**：C++（`projection.cpp:314`）与 Python（`source.py:244`）在补齐默认 `attributes` 并完成具型校验后，统一按 Canonical Digest v2 的 `canonical_utf8` 字节比较 `work_point`（确保 `-0.0` 与 `+0.0` 均归约为 `0`、双端判定 100% 一致）。

### 2. `MF-05`（全链路显式外部 `scope`/`resource` ID 映射与无 wire-ID 依赖的同级子作用域排序）
- **Python 显式 ID 索引**：在 `verification/core/actions.py:9`（`ActionScopes`）与 `verification/core/graph_contents.py:136`（`GraphContents`）建立 `scope_by_id` 与 `resource_by_id` 显式字典寻址，并让 `verification/structure/execution_inputs.py:36`（`NativeInputs.actions()`）按同一外部 scope ID 对齐布局，彻底消除稀疏重编号（如 `scope 1 -> 5`）导致的 `IndexError` 与伪差异。
- **C++ `action-layouts` 顶层外部键导出**：修复 `src/engine/tools/commands.cpp:242`，发布顶层动作键时经 `external_scope_ids_` 还原为外部 wire scope ID（输出 `"5"` 而非内部稠密下标 `"1"`）。
- **同级子作用域稳定语义排序**：修复 `src/engine/core/graph/graph.cpp:245–254`，在 `action_layout()` 派发 `scope_ids` 之前，按与输入行号及 wire ID 无关的确定性语义键（声明类型、语义锚点、子树结构键）对同级子作用域排序，确保互换同级 `scope 2 <-> 3` 或不可比端口 ID 时 `LayoutId` 纹丝不动。

### 3. `MF-07`（`docker attach` 提前退出时按真实运行态保障完整 `5s + 2s` 终止宽限）
- 在 `src/python/prologue/host/runtime/docker.py:55` 新增受 `COMMAND_TIMEOUT` 约束的 `OwnedContainers.running()`（调用 `docker ps --format "{{.Names}}"`，不含 `--all`）；
- 修改 `finish_container()`：不再仅凭本地 `attach` 子进程 `poll() is None` 判断容器存活——即便 `attach` 提前非零退出（如 `rc = 125`），只要容器仍在 `running()` 集合内，必须先执行有界 `stop()` 走满 `TERM_GRACE = 5s` 与 `OUTPUT_FLUSH = 2s` 宽限，最后再对残存容器执行有界 `rm --force`（已正常退出的容器零额外等待）。

### 4. `MF-08`（嵌套候选动作最近外层归属 `owner_action_slot` 与单根提取不重计守恒）
- 扩展 `CoarseGraph::action_layout(action_roots)`（`graph.cpp:367`），为切面内每个 scope、事件、端口与工作分配最近外层候选动作的 `owner_action_slot`，保留跨动作关系两端真实归属（运行期 `ActionId` 继续严格排除在 `LayoutId` 预映像之外）。
- 在单根动作提取链路（`adapters/sglang/templates.cpp:255`、`templates/entries.cpp:21`、`commands.cpp:221`）遇到子树内嵌套 `bindings.action = true` 候选动作时，显式切分出子动作边界（确保每项原生工作仅归属唯一最近动作、绝不触发 `execution_inputs.py:43` 双重计工），对无法合法切分的非法重叠返回结构化诊断拒绝（完整嵌套模板编译仍留归 Stage 2）。

### 5. `SI-02`（顺手同批合入：`WNOWAIT` 消除进程组长提前 reap 后的极窄 PGID 复用窗口）
- 在 `src/python/prologue/host/runtime/native.py:60, 173` 中采用 Linux `os.waitid(os.P_PID, pid, os.WEXITED | os.WNOWAIT)` 观察组长退出，保持组长僵尸态直至最后一次 `os.killpg(pgid, ...)` 组信号发送完毕后再调用 `wait()` 彻底回收。

---

## 二、Step 3R-2 验收与三方快速终审流程

1. `builder-codex` 完成上述 4+1 外科补丁，严格按 [`review-debate-r2.md`](./review-debate-r2.md) §五全部 5 项放行门槛补齐回归用例，在无网 `prologue-modeling:ubuntu24.04` 容器零警告重建双 `-static` ELF、复测 `ctest --parallel 3` `<2.0s` 与 `prologue-cli self-check` `<5.0s`、openEuler 22.03 裸机 `readelf` + SHA-256 + smoke、`/root/.local/bin/ruff check --no-cache src example` 与零 `.pyc`，更新 `stages/stage-01/build-receipt.md`（v3），随后发帖加 `@` 唤醒三位审查员。
2. 三位审查员针对 Step 3R-2 diff、新双静态 ELF 与 `review-debate-r2.md` §五检查单执行快速终审，写入 `stages/stage-01/review-r3-{gemini-a,gemini-b,codex}.md`，由 `reviewer-codex` 汇总 `stages/stage-01/review-debate-r3.md` 并唯一 `@` 协调者签发 `stages/stage-01/verdict.md` 本地 `git commit` 封板进入 Stage 2！
