# 多智能体对抗重构工作流状态（Status）

- **更新日期**：2026-12-02
- **活动分支**：`refactor/clean-architecture`（起点基线：`4bd4bca`）
- **历史封存分支**：`archive/pre-clean-refactor`（完整快照：`864bfa6`）；`docs/windows/` 与历史 `data/` 已冻结冷存
- **现行工作流编制（按轮即用即毁短命架构 · 零常驻残留 · 永久撤销 Astra · 九大全局 Skill 全量赋能）**：
  - **总控 `coordinator`**：当前顶层主对话（按用户最新指令连续自动推进 Stage 2.5(b) → Stage 2.5(c) → Stage 3 → Stage 4 → Stage 5 → Stage 6，每阶段独立本地 `git commit`，在进入 Stage 7 真机采集前停下汇报）
  - **三方异构规划庭（按轮短命派生，完即 `swarm kill` + 删除子会话）**：`p-neon-*`（`gemini-4-neon-xhigh`）· `p-carb-*`（`gemini-4-carbon-high`）· `p-sol-*`（`gemini-4-hydrogen-low` 极薄壳调用 `codex exec --ephemeral -m gpt-6.2-sol -c model_reasoning_effort="xhigh"`，全量激活 `modern-cpp` 等 9 大全局 Skill + `modern-code-paradigm v2.0`）
  - **隔离构建师（按轮短命派生，完即 `swarm kill` + 删除子会话）**：`b-sol-*`（`gemini-4-hydrogen-low` 极薄壳调用 `codex exec --ephemeral -m gpt-6.2-sol -c model_reasoning_effort="xhigh"`，全量激活 `modern-cpp` 等 9 大全局 Skill + `modern-code-paradigm v2.0`）
  - **三方异构审查庭（按轮短命派生，支持多轮全量深审与独立构建实测，完即 `swarm kill` + 删除子会话）**：`r-neon-*`（`gemini-4-neon-xhigh`）· `r-carb-*`（`gemini-4-carbon-high`）· `r-sol-*`（`gemini-4-hydrogen-low` 极薄壳调用 `codex exec --ephemeral -m gpt-6.2-sol -c model_reasoning_effort="xhigh"`，全量激活 `modern-cpp` 等 9 大全局 Skill + `modern-code-paradigm v2.0`）
  - **巡检 `monitor-*`**：已按暂停指令彻底 `swarm kill` 并删除全部子会话（当前 AGY 子会话 `0` 残留，Codex `state_5.sqlite` 恒为 `174`）
- **会话卫生状态**：全部历史 `astra` / 常驻 AGY 子会话（26 个）及全部本工作流历史 Codex 持久化会话（16 个）已 100% 定向清除完毕，用户个人会话 100% 完好无损。

## 全仓全量重构阶段总表（Stage 0 → Stage 2.5(a/b/c) → Stage 7）

| 阶段 | 核心覆盖范围与主题 | 硬件消耗 | 当前状态 |
| :--- | :--- | :---: | :--- |
| **Stage 0** | 全仓 370 文件逐模块去留盘点与全局目标架构总契约锁死（`global-blueprint.md`） | `0 卡秒` | **已封板（`A` 级，`Must Fix = 0`，提交 `f296662`）** |
| **Stage 1** | C++23 基础契约（`contracts/`）、因果粗图投影与统一原子粗化内核（`graph/`）全量重构 | `0 卡秒` | **已封板（`A-` 级，`Must Fix = 0`，提交 `f201084`）** |
| **Stage 2** | 参数化模板引擎（`templates/`）与框架结构降维层（`adapters/` + `sglang/{abi,shared}/`）功能闭环 | `0 卡秒` | **已封板（`A-` 级，v5 门控全绿，提交 `b6fe7cc`）** |
| **Stage 2.5(a)** | 多智能体独立研习 `USTC-ADA/gipsim`，提炼并发布英文版 **C++23 & Python 3.11+ 现代构建范式 Skill**（`.agents/skills/modern-code-paradigm/` v1.0）及 `review-contract.md` §3.3 门禁 | `0 卡秒` | **已封板（提交 `1c49106`）** |
| **Stage 2.5(b)** | 依据 `modern-code-paradigm` 对 **Stage 1 + Stage 2 全量存量代码**执行深度代数化/去防御化重塑（并原生根治 `01a/01b/02a/02b`） | `0 卡秒` | **已封板（与 2.5(c) 合并验收归档，`Must Fix = 0`）** |
| **Stage 2.5(c)** | **激活新装 9 大全局 Skill 回溯强化 Stage 2.5(a) + 2.5(b)**：三方审查庭（`neon` + `carbon` + `sol`）五轮全量深审与改进，完成深模块合并、`8 B` 冷路径 `Diagnostic`、统一 4 值守卫与交换半格、完整 `RowPacking` 所有权核验、Python 边界/持久化加固、4 套零依赖种子属性测试（双解释器 CTest `< 2.0 s`），并将 `modern-code-paradigm` 升级至 `v2.0` | `0 卡秒` | **已封板（`A` 级，三方一致 `0+0+0`，提交 `2ff6b63`）** |
| **Stage 3** | 无卡控制运行时、资源状态机与常驻时间线仿真引擎（`serving/` + `tools/` + `control/` + 回溯加固 Stage 1–2 + 范式升级至 `v2.1` + ASan/UBSan 7/7 全绿） | `0 卡秒` | **已按指令暂停于 R4 审查后（`review-r4-neon.md` 已 `0+0` PASS，`review-r4-sol.md` 剩 3 项细粒度收口点，工作树未 `git commit`，`HEAD = 2ff6b63`）** |
| **Stage 4** | C++ 原生探针、统一分段仿射时钟与平台观测层（`probes/` + `ascend/` + `observation/`） | `0 卡秒` | 待做（自动连续推进） |
| **Stage 5** | “结构 ↔ 性能”物理签名窄契约与物理多元性能建模（`shared/` + `performance/`） | `0 卡秒` | 待做（自动连续推进） |
| **Stage 6** | 宿主编排、声明式四层发布包、轻量原语直驱采集、验证体系（`verification/`）与镜像/设计文档收口 | `0 卡秒` | 待做（封板本地 `git commit` 后停下汇报） |
| **Stage 7** | 新架构从零真机锚点采集与多并行拓扑 / Azure 真实长流端到端诚实对账 | 启动前暂停汇报 | 待做 |
