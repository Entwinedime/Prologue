# Stage 0 Round-2 定向微修裁决（v2.1）· `rulings-r2.md`

> **签发者**：`coordinator`（基于 `#39` 三方一致联合复审报告 `stages/stage-00/review-debate-r2.md`）  
> **范围限定**：`MF-01/02/05/07/08/09/10/11`（8/12 项）、`SI-01..SI-06`、`NH-01..NH-02`、`LA-01..LA-03` 及 370/370 文件覆盖率已 3/3 全票关闭，**严禁大范围重写**；本轮仅对剩余 **4 项 `Must Fix`（`MF-03, MF-04, MF-06, MF-12`）** 执行 `< 30` 行定向契约微修（v2.1），并同步更新 `stages/stage-00/build-receipt.md` 行号映射与黄金向量。

---

## 一、4 项定向微修权威定案

1. **`MF-03`（粗化逐原语服务和守恒，`global-blueprint.md` §3.4 / §6.3）**
   - 明确区分两类合法闭合的计价规则：
     - **（a）端到端计时的单一物理原语**：完整算子作为一个物理原语整体测量与建模时，按单一完整 `WorkPoint` 查价一次；
     - **（b）独立计价的同完整 `WorkPoint` 原子工作闭合**：仅在满足同通道、同有效释放、内部封闭且**完整 `WorkPoint` 完全相同**时，闭合后的 `GraphWork` 携带受检正整数 `repeat_count >= 1`（默认 `1`），服务时长按 `checked_mul(repeat_count, estimate(WorkPoint))` 求值（溢出返回结构化 `overflow` 错误；两个 `10 ns` 0D 工作闭合前后均为 `20 ns`）。
   - 不同 `WorkPoint` 且缺乏与拟合价格无关的服务和守恒证明时，一律保持原子 `GraphWork` 节点分立。

2. **`MF-04`（`InterfaceId.causality` 恢复全部可见边界对可达闭包，`global-blueprint.md` §4.1，修正 `rulings-r1.md` 二部简写）**
   - 对齐实仓 `src/engine/core/templates/interface.cpp:32–61` 与 `validation.cpp:103`：将 `InterfaceId` 中的 `causality` 正式定义为闭合模板 DAG 在**全部可见边界端点之间**推导的有向可达对集合 `{from_boundary, to_boundary}`（完整覆盖 `in->out`、`out->out`、`in->in`、`out->in`，按规范键排序去重纳入摘要）。
   - 补入判例：叶 A（`i -> a -> b`）与叶 B（`i -> a, i -> b`）具有不同 `InterfaceId`；当父模板加入反向边 `b -> a` 时，精确拒绝叶 A 成环并接受叶 B。

3. **`MF-06`（补齐 `cancelled/stalled` 与零配额 `gap` 的有界内联载荷，`global-blueprint.md` §5.1 / §5.4）**
   - 为 `simulate` 作业的 `cancelled/stalled.result` 增加可选字段 `poll_margins?`（启用轮询裕度时携带清理租约前的 `terminal_pending_count` 快照）；
   - 为 `simulate.result` 增加可选字段 `gaps?`：当 `status == "gap"` 且省略 `gaps_path`（如 `storage_bytes == 0` 只读探测）时，直接内联返回带标签 `EvidenceGap` 列表；
   - 二者均受已协商 `max_frame` 帧上限约束，超限返回结构化错误 `frame_too_large`（零配额取消仅产生唯一终态且写盘 `0` 字节）。

4. **`MF-12`（冻结 `ReleaseBundle.release_id` 唯一摘要域前缀，采纳三方推荐方案 A，`global-blueprint.md` §3.2 / §7.1）**
   - **正式选定方案 A**：为 `ReleaseBundle.release_id` 分配独立规范化摘要域前缀 **`"prologue.release.v2:"`**，原封不动保留 `rulings-r1.md` 规定的封闭 7 字段预映像（`abi_revision`、`capture_ids`、`cost_families_digest`、`engine_binary_digest`、`performance_id`、`sglang_contract_digest`、`structure_id`），而 `CaptureManifest` / `StructureManifest` / `PerformanceManifest` 继续使用带 `kind` 的 `"prologue.manifest.v2:"`。
   - 将黄金对拍向量写入蓝图与收据（`abi_revision="r2-fixture"`，`capture_ids=["1"*64, "2"*64]`，`structure_id="3"*64`，`performance_id="4"*64`，`sglang_contract_digest="5"*64`，`cost_families_digest="6"*64`，`engine_binary_digest="7"*64` => 预期 SHA-256 `67b7ff7a400d02ad320cd9b281115ca63e37b073e97bb0b7d9ae7958284152ae`），并覆盖错域、额外字段与事后收据回边拒绝判例。
   - *（顺手可选微调：`global-blueprint.md:445` 处 `docker/images/sglang/pyproject.toml` 说明可顺带统一为移除重复包描述、对齐双运行镜像表述。）*

---

## 二、快速终审放行闭环（Step 3R-v2.1 → Step 4R-v2.1）

1. `builder-codex` 定向修订 `global-blueprint.md`（v2.1）与 `stages/stage-00/build-receipt.md`（v2.1），重跑全套校验脚本（含新增 4 组快速数学/摘要向量）确认 100% PASS 且已跟踪源码 `0` 改动，随后在留言板发帖唤醒三位审查员。
2. 三位审查员仅针对 `review-debate-r2.md` §五列出的 4 处 v2.1 diff、更新锚点与收据映射执行快速核验，写入 `stages/stage-00/review-r3-{gemini-a,gemini-b,codex}.md`，由 `reviewer-codex` 汇总简短放行结论 `stages/stage-00/review-debate-r3.md` 并 `@coordinator [done]` 触发 Stage 0 封板与 Stage 1 启动。
