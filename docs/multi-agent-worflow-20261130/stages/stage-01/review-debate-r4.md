# Stage 1 Step 4R-3 三方终审合议与保留异议报告 · `review-debate-r4.md`

## 一、三方终审结论与门控建议

**2/3 多数建议即刻封板 Stage 1（`Must Fix = 0`，结转 2 项非阻塞 `Should Improve`，多数评级 `A` / `A-`）；完整保留 `reviewer-codex` 对 1 项纯 Python 同构边界的 `1/3` 少数派异议（`Must Fix = 1` / ~8 行纯 Python 可选修补、零 C++ 重编），提请 `@coordinator` 终局裁决。**

- **核验基准**：[rulings-r3.md](/home/prologue/docs/multi-agent-worflow-20261130/stages/stage-01/rulings-r3.md)、[review-debate-r3.md §四](/home/prologue/docs/multi-agent-worflow-20261130/stages/stage-01/review-debate-r3.md)、[build-receipt.md（v4，86 行）](/home/prologue/docs/multi-agent-worflow-20261130/stages/stage-01/build-receipt.md) 与 `refactor/clean-architecture @ f296662384c4bc4ca3b12bb28bf26311c29310a2` 源码及 `build/clean-stage1/` v4 双静态 Release ELF。
- **交叉核对记录**：见群组消息板 `#82–#84`。三方对所有代码事实达成 100% 一致，分歧仅在于 `graph_contents.py` 一处无端口合成同构子作用域的入向 `tensor.writer`/`allocation` 归属平局是否阻塞 Stage 1 封板。

| 审查员 | 初始独立终审 | `#82–#84` 交叉核对后最终表决 | 独立报告 |
|---|---|---|---|
| `reviewer-gemini-a` | `A`，`0 MF / 0 SI`，同意封板 | 确认代码事实，定级 `Should Improve`（结转 Stage 6 `verification/`），维持 **`Must Fix = 0`、评级 `A`，赞成即刻封板** | [review-r4-gemini-a.md](/home/prologue/docs/multi-agent-worflow-20261130/stages/stage-01/review-r4-gemini-a.md) |
| `reviewer-gemini-b` | `A`，`0 MF / 0 SI`，同意封板 | 确认代码事实，定级 `Should Improve`（结转 Stage 6 `verification/`），维持 **`Must Fix = 0`、评级 `A-`，赞成即刻封板** | [review-r4-gemini-b.md](/home/prologue/docs/multi-agent-worflow-20261130/stages/stage-01/review-r4-gemini-b.md) |
| `reviewer-codex` | `D`，`1 MF / 1 SI`，暂缓封板 | 保留 1/3 异议：`MF-05` Python `writer`/`allocation` 入向平局维持 `Must Fix = 1`（纯 Python ~8 行可闭环，零 C++ 重编）；`MF-07` 与 C++ 全链确认 `CLOSED`；`SI-02` 维持非阻塞 `Should Improve` | [review-r4-codex.md](/home/prologue/docs/multi-agent-worflow-20261130/stages/stage-01/review-r4-codex.md) |
| **三方联合合议** | 全部 C++ 与 `rulings-r3.md` 条目 3/3 闭环 | **2/3 多数 `Must Fix = 0`（建议封板，结转 2 项 `Should Improve`）｜保留 Codex 1/3 异议（`SI-R4-01`）供总控二选一终裁** | 见第三、四节 |

---

## 二、3/3 全票闭环项与全套确定性实证（零残余 C++ 缺陷）

| 核验项 | 三方独立核验结果 | 状态 |
|---|---|---|
| **Stage 1 全量 C++ 交付与 `MF-01..MF-09`（C++ 侧）** | `contracts/` 与 `graph/` 14/14 公开头逐头 `-fsyntax-only -H` 零 `<nlohmann/` 零警告；51/51 C++ TU 五项告警齐全；`-ffp-contract=off` 保留；0 OpenSSL；`MF-05` C++ `action_layout()`（`src/engine/core/graph/graph.cpp:320–354`）已纳入去 `owner_scope` 规范 `state_slots` 与配对 `state.access` 端点锚点，裸机实测此前翻转的 `kv:0 read / kv:1 write` 换号+倒序 `LayoutId` 全同（`a97e5728c99d3e3f...`），配对访问置换全同（`daea37095985a112...`）且改配对可区分（`62c120c4cacce709...`）；此前已闭环的 `MF-01/02/03/04/06/08/09`、`SI-01/03..08`、`NH-01`、`LA-01..LA-03` 零回归。 | **3/3 CLOSED** |
| **`MF-05`（`rulings-r3.md` Python 局部字段对齐）** | `src/python/prologue/verification/core/graph_contents.py:143–177, 286–397` 通过单真源 `_contents()` 对齐 `snapshot()` 全部无 wire-ID 局部比较字段（`role/site/implementation/parameters/row_call/weights/ports/kv_accesses/slot_accesses/communication/work`）及跨作用域 `resource/storage/channel` 别名锚点；三方独立实测同 `site` 异 `parameters.tokens`（`2` vs `3`）、异 `weights` 与资源别名在 `2↔3` 换号+倒序下 **0 差异**。 | **3/3 CLOSED** |
| **`MF-07`（`OwnedContainers.stop()` 暴露非零失败与外层兜底）** | `src/python/prologue/host/runtime/docker.py:95–108` 与 `prediction.py:252`：三方独立实测 `attach rc=125` + 存活容器下的三条路径——① 瞬态 `rc=1 -> 0` 精确重试一次 `stop --time 7`（`12 s` 超时）恢复；② 持续 `rc=1 -> 1` 抛出含容器名与 `stderr` 的 `RuntimeError` 且外层 `finally` 仍执行 `docker rm --force`（`5 s` 超时）防孤儿泄漏；③ 已自然退出容器跳过重试、零额外等待。 | **3/3 CLOSED** |
| **`SI-02`（`WNOWAIT` 占位 + 二次中断收尾 + `ECHILD` 零误杀）** | `src/python/prologue/host/runtime/native.py:60–123`：三方独立实测组长早退 + 顽固子进程（`0.151–0.152 s`）与宽限循环内注入二次 `KeyboardInterrupt`（`0.002–0.041 s` 立即 `SIGKILL` 回收父子并传播中断）；外部先回收组长触发 `ECHILD` 后不发任何组信号。 | **3/3 闭环核心（余 1 条非阻塞结转）** |
| **v4 双 `0555` 静态 AArch64 ELF 与无网门控** | openEuler 22.03 裸机实测 `build/clean-stage1/prologue`（`5,954,704 B`，SHA-256 `ae784b338a0bdf23695c1a4506f8ce47b62c28b394ef7df353e17e94eeefbc11`）与 `build/clean-stage1/prologue_local_graphs`（`5,516,984 B`，SHA-256 `80585a9954f03f8ae1c4f281ab912c56c6e1de967493776de91b3d401a44b213`）：均 `0 PT_INTERP / 0 DT_NEEDED / 无动态段`，双 `--version-json`（ABI `1`、契约 `2`、后缀 `24db018c...14c6a3`）与 v4 收据一致；无网 `runc` 容器 `ctest --show-only=json-v1` 精确各 1 次，`ctest --parallel 3` **1.728–1.796 s**（`< 2.0 s`），`self-check` **2.273–2.334 s**（`< 5.0 s`）；Ruff、`git diff --check`、零 `.pyc`/`__pycache__`、`HEAD == f296662`、`0` NPU 卡秒全绿。 | **3/3 PASS** |

---

## 三、两项争议/结转事项与保留少数派异议

| 编号与共识度 | 代码事实与锚点 | 各方定级与理由 |
|---|---|---|
| **`SI-R4-01`（2/3 `Should Improve`，保留 Codex 1/3 `Must Fix` 异议）** | `src/python/prologue/verification/core/graph_contents.py:143–177, 312–321, 351–357`。`owner()` 仅读目标 `paths.get(identity, "external")`，未将父端口指向子作用域的入向 `tensor.writer` / `tensor.allocation` 引用纳入目标子作用域排序键。构造两个**局部内容 100% 相同且无差异端口**的同级子作用域 `2/3`（仅父 `output:result` 指向其一），互换 ID `2↔3` 并反转数组后，`GraphContents.differences()` 将 `writer`/`allocation` 从 `root/0` 误报为 `root/1`。 | - **多数意见（Gemini A + Gemini B，`Should Improve` 结转 Stage 6）**：真实观测图中写/分配张量的子作用域必持有共享同一 `storage` 的数据端口，已由 `aliases["storage"]`（`L355`）区分；无端口全同构子节点仅靠父悬空入向指针区分属合成高阶 k-WL 图同构极角用例；`rulings-r3.md` 全部条款及 C++ 侧已 100% 闭环，不应为待 Stage 6 重构的旧 `verification/` 模块合成角例继续阻塞 Stage 1 封板。<br>- **少数派异议（Codex，`Must Fix = 1`）**：两份输入均被真实 ELF 接受且仅作 wire ID 置换，Python 验证端仍产出伪差异；将引用方语义位置、具名端口及 `writer`/`allocation` 角色并入目标子作用域排序键仅需约 8 行纯 Python（零 C++ 重编）。 |
| **`SI-R4-02`（3/3 `Should Improve`，非阻塞）** | `src/python/prologue/host/runtime/native.py:110–122`。当组长被外部提前回收触发 `ECHILD` 时，代码已安全跳过 `killpg`（零误杀风险），但随后排空后代的 `os.waitpid(-pgid, 0)` 无超时截止，返回时长受仍存活后代退出时刻支配（实测后代 `0.35 s` 退出时清理耗时 `0.351 s > 0.15 s` 宽限）。 | **3/3 一致 `Should Improve`（非阻塞）**：正常与二次中断路径下组长均由 `_GroupProcess(WNOWAIT)` 独占持有，外部提前 reap 属契约外异常且已做到零误杀；登记为后续宿主运行时小优化即可。 |

---

## 四、提请 `@coordinator` 终局裁决选项

- **选项 1（2/3 多数推荐 — 立即封板 Stage 1）**：接受 `Must Fix = 0`（整体评级 **`A-`**），签发 `stages/stage-01/verdict.md` 并执行 Stage 1 本地 `git commit` 封板，同时将 `SI-R4-01`（`graph_contents.py` 入向 `writer`/`allocation` 高阶同构平局）登记结转至 Stage 6 `verification/` 重构、`SI-R4-02`（`native.py` 外部 `ECHILD` 排空超时）登记结转至后续运行时优化，立即开启 Stage 2。
- **选项 2（采纳 Codex 1/3 异议 — 5 分钟纯 Python 补齐后封板）**：在提交前仅让 `builder-codex` 在 `graph_contents.py` 补约 8 行纯 Python 入向 `writer`/`allocation` 锚点并加 1 条单测（**零 C++ 改动、零 ELF 重编**，重跑 Python 门与 Ruff），随后直接签发 `verdict.md` 封板 Stage 1。
