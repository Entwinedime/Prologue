# 多智能体对抗重构工作流宪章（Charter）

## 一、定位与权威基准

本目录（`docs/multi-agent-worflow-20261130/`）是 `refactor/clean-architecture` 分支上全仓去过拟合重构的**唯一活动工作流目录**。原 `docs/windows/` 全量封存冻结，不再写入新进度。

所有规划、编码与对抗审查智能体均严格受 [项目深度质量审查契约](../review-contract.md) 约束，并以全景病灶剖析（`archive/pre-clean-refactor` 分支及本地保留的 `overview-2026-11-30-2110.md`）作为问题背景参考。

---

## 二、常驻智能体编制与模型绑定

工作流自 Stage 2 起升级为 **1 权威总控 + 9 常驻专职智能体（4 异构规划师 + 1 隔离构建师 + 4 异构审查员 + 1 巡检守护）** 编制。各成员在各自对话上下文与独立持久化 Codex 会话中保持常驻（空闲时休眠零消耗，点名唤醒时完整继承前序阶段记忆），且**构建者与规划/审查者物理隔离**，严禁“自己审自己写的代码”：

| 常驻代号 | 角色职责 | 绑定模型 | 权限与工作区约束 |
| :--- | :--- | :--- | :--- |
| **`coordinator`** | **权威总控 Agent**：掌控全局路线、下发阶段命题、主持收敛、作出终局裁决并执行阶段 `git commit` 封板 | `gemini-4-carbon-high` | 全局调度与阶段提交裁决权 |
| **`planner-neon`** | **架构规划师（Neon）**：负责 `D1–D4` 全局抽象一致性、最小性裁剪与跨层解耦设计 | `gemini-4-neon-xhigh` | **严格只读**（输出 `plan-neon.md` / `critique-by-neon.md`） |
| **`planner-carbon`** | **系统架构规划师（Carbon）**：负责全局跨阶段不变量、边界完备性与架构演进平衡 | `gemini-4-carbon-high` | **严格只读**（输出 `plan-carbon.md` / `critique-by-carbon.md`） |
| **`planner-sol`** | **工程规划师（Sol）**：负责 C++23 / Python 实现路径、跨语言接口签名、构建与调用链盘点 | `gpt-6.2-sol xhigh` | **严格只读**（输出 `plan-sol.md` / `critique-by-sol.md`） |
| **`planner-astra`** | **形式化与边缘规划师（Astra）**：负责代数不变量、状态机可达性与跨端协议等价设计 | `gpt-6.2-astra xhigh` | **严格只读**（输出 `plan-astra.md` / `critique-by-astra.md`） |
| **`builder-sol`** | **隔离构建师（Sol）**：唯一代码修改者；严格按核准的阶段 `spec.md` 实施重构、删旧、Release 编译与契约自检 | `gpt-6.2-sol xhigh` | 读写代码工作区（严禁自行 `git commit`/`push`） |
| **`reviewer-neon`** | **原理与最小性检察官（Neon）**：专审 `D1–D4` 与 `D8`，严打指标过拟合特例、双轨兼容残留与计费反污染 | `gemini-4-neon-xhigh` | **严格只读**（输出 `review-*-neon.md` / `debate-neon.md`） |
| **`reviewer-carbon`** | **语义健全度与验证检察官（Carbon）**：专审 `D5–D7` 与 `D9`，严查生命周期、时钟边界、空包络漏门与循环自证 | `gemini-4-carbon-high` | **严格只读**（输出 `review-*-carbon.md` / `debate-carbon.md`） |
| **`reviewer-sol`** | **代码穿透检察官（Sol）**：逐行审查 C++23 内存/溢出/类型安全、Python 异常传播、协议一致性并汇总四方合议 | `gpt-6.2-sol xhigh` | **严格只读**（输出 `review-*-sol.md` / `debate-sol.md` / `review-debate*.md`） |
| **`reviewer-astra`** | **形式化与预言机检察官（Astra）**：穿透审查跨层数学不变量、状态机死锁/重入边界与测试预言机独立性 | `gpt-6.2-astra xhigh` | **严格只读**（输出 `review-*-astra.md` / `debate-astra.md`） |
| **`monitor`** | **全自动防停摆巡检员**：后台监控留言板状态，在全员意外停摆时定点唤醒责任角色 | `gemini-4-carbon-high` | **严格只读** |

---

## 三、单阶段五步对抗闭环协议

每个重构阶段（`stages/stage-XX/`）必须严格走完以下五步闭环方可封板进入下一阶段：

1. **权威下发命题（`mandate.md`）**
   - `coordinator` 明确本阶段的核心目标、必须彻底斩除的历史包袱清单、跨层边界不变量与禁止触碰范围。
2. **四核独立盲规 → 四方交叉对抗质询 → 权威核准契约（`spec.md`）**
   - **第 1 轮（四方独立盲出）**：`planner-neon`、`planner-carbon`、`planner-sol`、`planner-astra` 互不看同行初稿，各自独立提交 `plan-{neon,carbon,sol,astra}.md`，彻底消除锚定从众；
   - **第 2 轮（四方交叉质询）**：四份初稿齐备后并行互审其余三方方案，输出 `critique-by-{neon,carbon,sol,astra}.md`，专门攻击三点：① 旧包袱是否砍彻底；② 是否引入新的附带复杂度或隐式假设；③ 上下游调用链是否有遗漏；
   - **核准收敛**：`coordinator` 裁决四方分歧，签发唯一的阶段执行契约 `spec.md`（明确文件增删改清单、数据结构/接口定义与确定性自检判据）。
3. **隔离构建与确定性自检（`build-receipt.md`）**
   - `builder-sol` 按 `spec.md` 完成实现与旧代码清理，确保 C++ Release `0 error / 0 warning`、`ruff` 与导入无环检查通过、本阶段纯 CPU 契约自检全部通过，登记 `build-receipt.md`。
4. **四方独立盲审 → 举证交叉辩论 → 联合合议报告（`review-debate.md`）**
   - **第 1 轮（四方独立盲审）**：`reviewer-neon`、`reviewer-carbon`、`reviewer-sol`、`reviewer-astra` 互不通气，各自独立审阅源码、`git diff` 并只读实测编译制品，提交 `review-r1-{neon,carbon,sol,astra}.md`；
   - **第 2 轮（四方对抗辩论）**：四方针对全量发现与分歧项开展交叉举证辩论（`debate-{neon,carbon,sol,astra}.md`）——所有指控与反驳**必须锚定精确 `file:line` 及具体触发链路/反例推导**，由 `reviewer-sol` 将四方共识与少数派保留意见整合为 `review-debate.md`（按 `Must Fix / Should Improve / Nice to Have / Leave Alone` 定级）。
5. **权威终裁与阶段封板（`verdict.md`）**
   - 若存在任何 `Must Fix` 或违背去过拟合架构原则：属于实现偏差则打回 `builder-sol` 返工并重走第 4 步；属于设计缺陷或连续 2 轮返工未收敛则退回第 2 步重设 `spec.md`；
   - 唯有 **`Must Fix = 0`、无双轨补丁残留且自检证据完备**，由 `coordinator` 执行干净的阶段 `git commit` 封固，推进下一阶段。

---

## 四、不可逾越的铁律与禁区

1. **全量重审铁律**：本次重构覆盖全仓 100% 业务与验证模块（`src/engine/`、`src/probes/`、`src/shared/`、`src/python/`、`docker/`、`example/`、`docs/design/`），严禁以“原有结构层/模板层尚可”为由豁免任何模块的第一性原理最小性与最优性重审。
2. **反过拟合铁律**：彻底抛弃旧 `data/` 跨代格式兼容包袱与僵硬百分比/行数 KPI 考核；实验指标仅作为诚实反映物理模型能力的读数，严禁为凑特定数字添加特例分支、空边界后门或启发式拼盘。
3. **禁区保护**：严禁读取或修改 `.personal/`、`docs/note.md`；`docs/windows/` 与现有 `data/` 保持冻结冷存，不删不改。
4. **零 `git push` 原则**：阶段封板仅在本地 `refactor/clean-architecture` 分支执行 `git commit`，未经用户明确指令绝不执行 `git push`。
