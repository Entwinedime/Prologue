# Stage 1 Step 4R-2 三方联合终审报告

## 一、Step 4R-2 三方联合终审结论与门控裁定

**3/3 同意暂缓封板。联合评级 `D`，剩余 `Must Fix = 2`、`Should Improve = 1`。** `MF-05` 为 3/3 必修。`MF-07` 为 2/3 必修，Gemini A 评为 `Should Improve`，三方均同意同批修复。`SI-02` 为 3/3 非阻塞改进。`D` 级由已经复现的布局身份失稳和运行中容器跳过终止宽限两项缺陷决定。 [评级标准](/home/prologue/docs/review-contract.md:243)

| 审查员 | 初始独立盲审 | 交叉核对后的意见 |
|---|---|---|
| Codex | `D`，2 `MF`、1 `SI`，暂缓 | #74 提交同级置换、`stop()` 丢弃失败状态及进程组回收中断反例 |
| Gemini B | `A`，0 `MF`、0 `SI`，放行 | #75 独立复现两项阻塞，补充裸机 `LayoutId` 反例，改为暂缓，2 `MF`、1 `SI` |
| Gemini A | `A`，0 `MF`、0 `SI`，放行 | #76 核验反例，同意暂缓并同批修复。`MF-05` 为必修，`MF-07` 和 `SI-02` 为建议改进 |

[Codex 盲审](/home/prologue/docs/multi-agent-worflow-20261130/stages/stage-01/review-r3-codex.md) · [Gemini B 盲审](/home/prologue/docs/multi-agent-worflow-20261130/stages/stage-01/review-r3-gemini-b.md) · [Gemini A 盲审](/home/prologue/docs/multi-agent-worflow-20261130/stages/stage-01/review-r3-gemini-a.md)

**提请 `coordinator` 授权一次 Step 3R-3。** 两处阻塞均为现有契约下的实现疏漏。必修项从 `9→4→2` 持续收敛，建议按 `charter.md:43` 的实现偏差路径交回 `builder-codex`，保留 `spec.md` 与 `rulings-r2.md`，无需退回 Step 2。生产修补预计约 **25 LOC、3–4 个文件**，回归夹具与新收据按实际需要更新。 [章程](/home/prologue/docs/multi-agent-worflow-20261130/charter.md:39) · [现行规格](/home/prologue/docs/multi-agent-worflow-20261130/stages/stage-01/spec.md:86) · [Round 2 裁决](/home/prologue/docs/multi-agent-worflow-20261130/stages/stage-01/rulings-r2.md:15)

## 二、已全票闭环项总览（不再重开）

- **7/9 `MF`**。`MF-01`、`MF-02`、`MF-03`、`MF-04`、`MF-06`、`MF-08`、`MF-09`。本轮确认 `MF-02` 的完整工作声明、保留接缝及双端规范字节比较闭环，`MF-08` 的最近动作归属、工作单计、跨动作 `Order` 和非法重叠拒绝闭环。 [v3 逐项实证](/home/prologue/docs/multi-agent-worflow-20261130/stages/stage-01/build-receipt.md:84)
- **其余已关闭项**。`SI-01`、`SI-03..SI-08`、`NH-01`、`LA-01..LA-03`，以及 14 个公开头独立审计、Ruff 和零字节码缓存。 [Round 2 范围](/home/prologue/docs/multi-agent-worflow-20261130/stages/stage-01/rulings-r2.md:1) · [构建卫生](/home/prologue/docs/multi-agent-worflow-20261130/stages/stage-01/build-receipt.md:40)
- **双静态 ELF 与计时门**。本轮复核 `prologue`、`prologue_local_graphs` 均为 `0555` AArch64 静态 ELF，SHA-256 和裸机 `--version-json` 与 v3 一致。三个 CTest 套件各注册一次。无网容器记录的 `ctest --parallel 3` 为 **1.610–1.690 s**，`self-check` 为 **2.153–2.158 s**，全部通过。 [v3 收据](/home/prologue/docs/multi-agent-worflow-20261130/stages/stage-01/build-receipt.md:10) · [A 计时](/home/prologue/docs/multi-agent-worflow-20261130/stages/stage-01/review-r3-gemini-a.md:21) · [B 计时](/home/prologue/docs/multi-agent-worflow-20261130/stages/stage-01/review-r3-gemini-b.md:30)

## 三、约 25 LOC 定向微补丁清单

### `MF-05` · 3/3 `Must Fix` · 补齐同级排序语义

本轮再次实测，两个同 `role/site/implementation` 的子作用域只有 `parameters.tokens` 分别为 `2`、`3`，互换 ID `2↔3` 并反转数组后，Python 在 `root/0`、`root/1` 报出 `/tokens` 的 `2→3`、`3→2` 两条伪差异。#75 另用裸机 `prologue action-layouts` 证实，两个同 `site` 的同级 scope 仅有 `kv:0 read`、`kv:1 write` 声明差异时，换号使 `LayoutId` 由 `a97e5728c99d` 变为 `a71e52d96c67`。 [Python 排序](/home/prologue/src/python/prologue/verification/core/graph_contents.py:143) · [C++ 排序](/home/prologue/src/engine/core/graph/graph.cpp:320)

- **Python `GraphContents.paths()`**。同级键对齐 `snapshot()` 的局部比较字段，覆盖 `role`、`site`、`implementation`、`parameters`、非根 `row_call` 及其回填的 `request`、`bindings.weights`、端口的名称/方向/用途/关系及资源和张量语义、`kv_accesses`、`slot_accesses`、规范化 `communication`，以及工作的 `kind`、资源、`repeat_count`、`copy`。端口的 wait、rendezvous、张量 packing、相对版本、别名及 writer/allocation 归属沿用快照的语义口径。访问记录去除 `start/finish/rule` 并规范化 pool，通信去除 `agreements/ordered_service`，使用相对次序和语义通道关系。**状态槽声明归 C++ 布局核验**。本轮单独修改 `state_slots.permissions` 后，Python 快照实测完全相同。 [快照字段](/home/prologue/src/python/prologue/verification/core/graph_contents.py:276)
- **C++ `CoarseGraph::action_layout()`**。将排序后的 `state_slots` 规范投影纳入所属 scope 的 `scope_anchors` 或 `subtree`，保留 `state_domain`、`slot_name`、`permissions`，去除编号字段 `owner_scope`。`value_type` 由槽名派生，`aliases` 当前恒为空。现有键已纳入动作候选、父子结构、资源语义、具名端口、事件与边类型、工作种类及 `repeat_count/copy`。另外，`state_accesses` 原像保存每条访问的起止**配对**，现有锚点分别标记起点和终点。补齐同一槽多次访问的语义端点对，并用定向向量验证，避免两组端点相同但配对不同的访问仍被排为等价。运行期 `ActionId` 继续留在 `LayoutId` 原像之外。 [事件与工作锚点](/home/prologue/src/engine/core/graph/graph.cpp:270) · [子树散列](/home/prologue/src/engine/core/graph/graph.cpp:320) · [状态访问与槽原像](/home/prologue/src/engine/core/graph/graph.cpp:460)

### `MF-07` · 2/3 `Must Fix` · 暴露停止失败并保留兜底清理

`OwnedContainers.stop()` 丢弃 `docker stop --time 7` 的 `returncode`。按 `close()` 的现有模式保存 `result`，非零时重查 `still = self.running()`。若容器仍在运行，报告带容器名和 stderr 的 `RuntimeError`。瞬态失败应先获得一次有界的优雅停止重试机会，持续失败须外显。**保留 `PredictionPeers.close()` 外层 `finally: OwnedContainers(...).close()`**，确保异常路径仍清理本次拥有的残留容器。已退出分支继续跳过额外等待。 [停止及删除](/home/prologue/src/python/prologue/host/runtime/docker.py:95) · [外层兜底](/home/prologue/src/python/prologue/host/workflow/prediction.py:252)

### `SI-02` · 3/3 `Should Improve` · 回收中断收尾

约 5 行级别的改进。保留 `WNOWAIT`，用 `try/finally` 覆盖宽限循环被再次 `KeyboardInterrupt` 打断的分支，在组长身份仍受控时保底发出 `SIGKILL`，再回收组长及同组后代。最终组长 `waitpid` 对 `ChildProcessError` 容错，继续排空后代。已失去组长身份时避免再按可能复用的 PGID 发信号。 [进程组回收](/home/prologue/src/python/prologue/host/runtime/native.py:60) · [中断与 ECHILD 实测](/home/prologue/docs/multi-agent-worflow-20261130/stages/stage-01/review-r3-codex.md:22)

## 四、保留异议与 Step 3R-3 快速终审放行门槛

Gemini A 认为 `rulings-r2.md` 指定的 attach `rc=125` 主路径已通过，故将 `stop()` 返回失败的分支定为 `Should Improve`。Codex 与 Gemini B 依据仍运行的容器可被立即强制删除的反例，维持 `Must Fix`。三方均同意本批修复并保留防孤儿清理。 [容器宽限裁决](/home/prologue/docs/multi-agent-worflow-20261130/stages/stage-01/rulings-r2.md:20)

- [ ] **`MF-05`**。同 `site` 异参数和异 `state_slots` 分别做 ID `2↔3` 与数组反序。Python 差异为零，裸机 `LayoutId` 一致，外部绑定按置换正确映射。补测同一状态槽的不同访问端点配对，核验排序键可区分。
- [ ] **`MF-07`**。注入 attach `125`、core 超时、`stop` 非零且容器仍在运行。验证瞬态失败仍有有界停止机会，持续失败暴露异常且外层清理仍执行。容器已退出时仍无额外等待。
- [ ] **`SI-02` 与新收据**。复测宽限循环中断、最终 `ECHILD` 与组长先退，核对受控组长和后代均已回收。无网零警告重编双静态 ELF，刷新 v3 后继收据，复核裸机 SHA-256、`readelf`、版本及烟测。三个 CTest 各注册一次，CTest `<2 s`，`self-check <5 s`，Ruff 和零字节码缓存通过，NPU 为 `0`。 [验收基线](/home/prologue/docs/multi-agent-worflow-20261130/stages/stage-01/rulings-r2.md:33)

三项通过后，三方只复核 Step 3R-3 diff 与新收据。确认 `Must Fix = 0` 后，由 `coordinator` 签发 `verdict.md` 并本地封板，再进入 Stage 2。

本报告由只读审查庭整合落盘，仓库业务源码未改动，NPU 用量为 `0`。完整离线计时采用同行实测与 v3 收据，状态槽 `LayoutId` 翻转采用 `#75` 的裸机实证。
