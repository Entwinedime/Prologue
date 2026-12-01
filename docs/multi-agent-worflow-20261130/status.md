# 多智能体对抗重构工作流状态（Status）

- **更新日期**：2026-12-01
- **活动分支**：`refactor/clean-architecture`（起点基线：`4bd4bca`）
- **历史封存分支**：`archive/pre-clean-refactor`（完整快照：`864bfa6`）；`docs/windows/` 与历史 `data/` 已冻结冷存
- **常驻编制**：
  - `coordinator`：`gemini-4-carbon-high`
  - `planner-gemini` / `reviewer-gemini-a` / `reviewer-gemini-b`：`gemini-4-neon-xhigh`
  - `planner-codex` / `builder-codex` / `reviewer-codex`：常驻驱动本机 `codex` CLI（`gpt-6.2-sol` · `reasoning_effort=xhigh`）

## 全仓全量重构阶段总表（Stage 0 → Stage 7）

| 阶段 | 核心覆盖范围与主题 | 硬件消耗 | 当前状态 |
| :--- | :--- | :---: | :--- |
| **Stage 0** | 全仓 357+ 文件逐模块去留盘点与全局目标架构总契约锁死（`global-blueprint.md`） | `0 卡秒` | **已封板（`A` 级，`Must Fix = 0`，见 `stages/stage-00/verdict.md`）** |
| **Stage 1** | C++23 基础契约（`contracts/`）、因果粗图投影与统一原子粗化内核（`graph/`）全量重构 | `0 卡秒` | **已封板（`A-` 级，`Must Fix = 0`，见 `stages/stage-01/verdict.md`）** |
| **Stage 2** | 参数化模板引擎（`templates/`）与框架结构降维层（`adapters/` + `sglang/{abi,shared}/`）全量重构 | `0 卡秒` | 实施中（双核盲规与交叉质询启动） |
| **Stage 3** | 无卡控制运行时、资源状态机与常驻时间线仿真引擎（`serving/` + `tools/` + `control/`）全量重构 | `0 卡秒` | 待做 |
| **Stage 4** | C++ 原生探针、统一分段仿射时钟与平台观测层（`probes/` + `ascend/` + `observation/`）全量重构 | `0 卡秒` | 待做 |
| **Stage 5** | “结构 ↔ 性能”物理签名窄契约与物理多元性能建模（`shared/` + `performance/`）全量重构 | `0 卡秒` | 待做 |
| **Stage 6** | 宿主编排、声明式双库构建、轻量原语直驱采集、验证体系（`verification/`）与镜像/设计文档全量收口 | `0 卡秒` | 待做 |
| **Stage 7** | 新架构从零真机锚点采集与多并行拓扑 / Azure 真实长流端到端诚实对账 | 启动前确认 | 待做 |
