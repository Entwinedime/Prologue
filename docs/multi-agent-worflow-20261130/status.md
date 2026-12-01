# 多智能体对抗重构工作流状态（Status）

- **更新日期**：2026-12-01
- **活动分支**：`refactor/clean-architecture`（起点基线：`4bd4bca`）
- **历史封存分支**：`archive/pre-clean-refactor`（完整快照：`864bfa6`）；`docs/windows/` 与历史 `data/` 已冻结冷存
- **常驻编制（1 总控 + 4 规划 + 1 构建 + 4 审查 + 1 巡检 = 11 常驻智能体，全对称命名）**：
  - **总控 `coordinator`** / **巡检 `monitor`**：`gemini-4-carbon-high`
  - **四核规划庭（4 Planners）**：`planner-neon`（`gemini-4-neon-xhigh`）· `planner-carbon`（`gemini-4-carbon-high`）· `planner-sol`（`gpt-6.2-sol xhigh`）· `planner-astra`（`gpt-6.2-astra xhigh`）
  - **隔离构建师（1 Builder）**：`builder-sol`（`gpt-6.2-sol xhigh`）
  - **四方审查庭（4 Reviewers）**：`reviewer-neon`（`gemini-4-neon-xhigh`）· `reviewer-carbon`（`gemini-4-carbon-high`）· `reviewer-sol`（`gpt-6.2-sol xhigh`）· `reviewer-astra`（`gpt-6.2-astra xhigh`）

## 全仓全量重构阶段总表（Stage 0 → Stage 2.5(a/b/c) → Stage 7）

| 阶段 | 核心覆盖范围与主题 | 硬件消耗 | 当前状态 |
| :--- | :--- | :---: | :--- |
| **Stage 0** | 全仓 370 文件逐模块去留盘点与全局目标架构总契约锁死（`global-blueprint.md`） | `0 卡秒` | **已封板（`A` 级，`Must Fix = 0`，提交 `f296662`）** |
| **Stage 1** | C++23 基础契约（`contracts/`）、因果粗图投影与统一原子粗化内核（`graph/`）全量重构 | `0 卡秒` | **已封板（`A-` 级，`Must Fix = 0`，提交 `f201084`）** |
| **Stage 2** | 参数化模板引擎（`templates/`）与框架结构降维层（`adapters/` + `sglang/{abi,shared}/`）功能闭环 | `0 卡秒` | **已封板（`A-` 级，v5 门控全绿，提交 `b6fe7cc`）** |
| **Stage 2.5(a)** | 四异构智能体独立研习 `USTC-ADA/gipsim`，提炼并发布英文版 **C++23 & Python 3.11+ 现代构建范式 Skill**（`.agents/skills/modern-code-paradigm/` v1.0）及 `review-contract.md` §3.3 门禁 | `0 卡秒` | **已封板（4 论著 + 4 交叉实证归纳 + 标准英文 Skill v1.0 落盘）** |
| **Stage 2.5(b)** | 依据 `modern-code-paradigm` v1.0 对 **Stage 1 + Stage 2 全量存量代码**执行深度代数化/去防御化重塑（并原生根治 `01a/01b/02a/02b`） | `0 卡秒` | **执行中（Step 2 四核异构重塑方案规划）** |
| **Stage 2.5(c)** | 四方审查庭对 2.5(b) 执行语义 + 范式纯度双重审计、彻底清除 Codex 防御性疤痕并反向强化 Skill（`v1.1`） | `0 卡秒` | 待做 |
| **Stage 3** | 无卡控制运行时、资源状态机与常驻时间线仿真引擎（`serving/` + `tools/` + `control/`，全程遵循新范式 Skill） | `0 卡秒` | 待做 |
| **Stage 4** | C++ 原生探针、统一分段仿射时钟与平台观测层（`probes/` + `ascend/` + `observation/`，全程遵循新范式 Skill） | `0 卡秒` | 待做 |
| **Stage 5** | “结构 ↔ 性能”物理签名窄契约与物理多元性能建模（`shared/` + `performance/`，全程遵循新范式 Skill） | `0 卡秒` | 待做 |
| **Stage 6** | 宿主编排、声明式四层发布包、轻量原语直驱采集、验证体系（`verification/`）与镜像/设计文档收口 | `0 卡秒` | 待做 |
| **Stage 7** | 新架构从零真机锚点采集与多并行拓扑 / Azure 真实长流端到端诚实对账 | 启动前暂停汇报 | 待做 |
