# Swarm 多 Agent 协作工作流规程（`2026-12-02_physics_modeling_and_modernization`）

本文件定义当前窗口下基于 **Swarm** 的多 Agent 协同执行协议。所有参与规划、实现与审查的 Agent 均须遵守仓库根目录 [AGENTS.md](../../../AGENTS.md) 与 [`.agents/skills/`](../../../.agents/skills)（按需加载，禁止全量硬塞）。

---

## 一、目录契约

本窗口采用**“宏观精简规划（只读指导）+ 分 Phase 执行子目录（动态演进）”**双层结构：

```text
docs/windows/2026-12-02_physics_modeling_and_modernization/
├── outline.md                 # 窗口宏观纲领（权威 Agent 长期维护）
├── status.md                  # 全局实时状态（权威 Agent 长期维护）
├── log.md                     # 阶段事实与决策日志（权威 Agent 长期维护）
├── swarm-workflow.md          # 本工作流规程
├── phases/                    # 各阶段宏观指导（每个 Phase 启动规划的输入基准）
│   ├── phase-1-ascend-physics-probing.md
│   ├── phase-2-performance-layer-closure.md
│   ├── phase-3-graph-probes-platform-closure.md
│   ├── phase-4-cpp-engine-core-closure.md
│   ├── phase-5-sglang-framework-common-closure.md
│   ├── phase-6-host-verification-examples-closure.md
│   └── phase-7-large-scale-validation.md
├── phase1/
│   ├── plan.md                # Phase 1 详细执行计划（Step 1 起草 → Step 2 完善 → Step 3 把关定稿）
│   └── reviews/               # Phase 1 各轮审查与审查核验报告（review-rN.md / review-audit-rN.md）
├── phase2/ .. phase7/         # 每个 Phase 独立子目录（plan.md + reviews/），Phase 2–6 各对应一块全仓逻辑代码闭包
```

---

## 二、角色编制、模型绑定与权限边界

本工作流仅使用两套高阶模型，配合极薄 Wrapper 与**短命用完即毁（Use-and-Destroy）**生命周期，确保零上下文污染、零个人会话残留：

- **Gemini 引擎**：`gemini-4-neon-xhigh`（原生 AGY Swarm Worker）
- **GPT 引擎**：`gpt-6.2-sol`（`model_reasoning_effort=xhigh`），由 AGY 最低档轻量壳 `gemini-4-hydrogen-low` 薄壳调用一次性无盘 Codex CLI：
  - 只读任务：`codex exec --ephemeral -s read-only -m gpt-6.2-sol -c model_reasoning_effort=xhigh ...`
  - 写文件/构建/实测任务：`codex exec --ephemeral --dangerously-bypass-approvals-and-sandbox -m gpt-6.2-sol -c model_reasoning_effort=xhigh ...`
  - **严禁 `codex exec resume`**；跨步上下文一律通过仓库权威文件（`plan.md`、`reviews/*.md`、`git diff`）交接。

| 角色（Swarm 命名约定） | 所属引擎 | 生命周期 | 核心职责 | 写权限边界 |
| :--- | :--- | :--- | :--- | :--- |
| **`coordinator`**（权威 Agent） | `gemini-4-neon-xhigh` | **长期常驻** | 长期维护窗口 `outline.md` / `status.md` / `log.md`，中立调度每步短命 Worker（**派单严禁夹带自身对项目的技术看法或引导结论**）、汇总裁决 PASS / REDO、执行阶段 `git commit` 并决定进入下一 Phase | 窗口治理文档与 `git commit`（不直接代写大段业务代码） |
| **`pX-plan-gemini`** | `gemini-4-neon-xhigh` | 单步短命，完即 `kill` | 基于宏观指导 `phases/phase-X-*.md`、当前源码与前序事实，制定详尽可落地的 `phaseX/plan.md` | 仅写 `phaseX/plan.md` |
| **`pX-refine-gpt`** | `gpt-6.2-sol` (`xhigh`) | 单步短命，完即 `kill` | 穿透源码核对调用链、接口细节与实测路径，**直接修改完善** `phaseX/plan.md` | 仅改 `phaseX/plan.md` |
| **`pX-guard-gemini`** | `gemini-4-neon-xhigh` | 单步短命，完即 `kill` | 审阅 `pX-refine-gpt` 对 `phaseX/plan.md` 的改动，**防止乱完善**（砍掉兄弟猜忌防御、过度抽象、硬指标绑架或偏离主线的扩张），直接定稿 | 仅改 `phaseX/plan.md` |
| **`pX-impl-gpt-rN`** | `gpt-6.2-sol` (`xhigh`) | 单轮短命，完即 `kill` | 严格按定稿 `phaseX/plan.md`（及重做轮次的 `review-audit-r(N-1).md`）完成实现、构建与实证自检 | 仓库源码/实验资产（**严禁自行 `git commit`/`push`**） |
| **`pX-review-gpt-rN`** | `gpt-6.2-sol` (`xhigh`) | 单轮短命，完即 `kill` | 全新独立无盘会话，对照 `AGENTS.md`、`phaseX/plan.md` 与实际代码/运行证据穿透审查 | 源码只读；仅写 `phaseX/reviews/review-rN.md` |
| **`pX-audit-gpt-rN`** | `gpt-6.2-sol` (`xhigh`) | 单轮短命，完即 `kill` | 全新独立无盘会话，专门审计 `review-rN.md` 本身是否准确、合理、无误判与无反范式建议 | 源码与 review 只读；仅写 `phaseX/reviews/review-audit-rN.md` |

---

## 三、单 Phase 七步闭环状态机

每个 Phase（`phase1` → `phase7`）严格按以下七步推进，每步结束由 `coordinator` 立即销毁该步 Worker 再启动下一步：

```text
Step 1 [Gemini: pX-plan-gemini]      读取 phases/phase-X-*.md + 源码/前序结果 ──▶ 起草 phaseX/plan.md
  │
  ▼
Step 2 [GPT: pX-refine-gpt]          核对源码细节与可行性 ──▶ 直接修改完善 phaseX/plan.md
  │
  ▼
Step 3 [Gemini: pX-guard-gemini]     审查 Step 2 的修改 diff ──▶ 剔除乱完善与过度设计，定稿 phaseX/plan.md
  │
  ▼
Step 4 [GPT: pX-impl-gpt-rN]         按定稿 phaseX/plan.md 实施（重做时结合 review-audit-r(N-1).md）+ 构建自检
  │
  ▼
Step 5 [GPT: pX-review-gpt-rN]       独立审查代码改动、物理诚实性与验证证据 ──▶ phaseX/reviews/review-rN.md
  │
  ▼
Step 6 [GPT: pX-audit-gpt-rN]        独立核验 review-rN.md 本身有无误判/漏判/防卫膨胀 ──▶ phaseX/reviews/review-audit-rN.md
  │
  ▼
Step 7 [权威 Coordinator (Gemini)]    依据 review-audit-rN.md + 全局视野做最终裁决：
                                     ├── PASS ──▶ 更新 status.md / log.md，阶段 git commit ──▶ 进入 phase(X+1)
                                     └── REDO ──▶ 携带确认须修项回到 Step 4（rN+1）
```

---

## 四、关键质量守门规则

### 1. Step 3（`pX-guard-gemini` 防乱完善清单）
审查 `pX-refine-gpt` 对 `phaseX/plan.md` 的改动时，重点拦截以下四类“负向完善”并直接回退/裁剪：
- **兄弟猜忌膨胀**：在同仓内部模块间新增重复类型/schema/一致性检查或防卫性兜底方案；
- **过早抽象与造轮子**：为单一具体实现引入插件框架、额外配置开关、平行测试/门禁脚手架；
- **偏离宏观目标与硬指标绑架**：把高层期望值偷换成僵硬的数字红线、为凑局部指标引入特殊分支或兼容旧轨的双轨胶水；
- **范围蔓延**：夹带不属于本 Phase 职责的无关大改。

### 2. Step 5（`review-rN.md`）与 Step 6（`review-audit-rN.md`）的文档契约
- **`review-rN.md` 必须包含**：
  1. **总体结论**：`PASS` 或 `REDO`；
  2. **Must Fix（阻塞项）**：每条必须给出**具体文件与行号、真实触发路径或实测反例、影响范围与归属生产者**；
  3. **Suggestions（非阻塞建议）**：不触发重做的改进项；
  4. **验证复核**：实际运行或核验过的构建、lint、实验/实测结果摘要。
- **`review-audit-rN.md` 必须逐条复核 `review-rN.md`**：
  1. **核实保留（Confirmed Must Fix）**：经独立读源码/实证确认真实存在且必须修复的问题；
  2. **驳回降级（Rejected / Downgraded）**：以下情形一律驳回——
     - 没核实源码的臆断或幻觉缺陷；
     - 违反 `AGENTS.md` 的“假设内部兄弟模块传入脏数据”的猜忌式防御要求（若真有坏生产者，应指向修生产者而非给消费者套盾）；
     - 属于风格洁癖或非阻塞建议却被误标为 `Must Fix`；
  3. **漏审补充（Missed Blockers）**：若 `review-rN.md` 漏掉了真实的正确性、物理诚实性、编译/安全或未完成计划项，直接补列；
  4. **最终建议裁决**：基于核实后的 `Confirmed Must Fix + Missed Blockers` 给出明确 `PASS` 或 `REDO` 建议供 `coordinator` 拍板。

### 3. 协调中立、极薄 Wrapper 与止损纪律
- **Coordinator 派单严格中立（防锚定污染）**：`coordinator` 向任何 Worker（规划、完善、把关、实现、审查、审查复核）下发 `brief` 时，**严禁夹带自身对项目的技术看法、设计偏好、疑似问题猜测、预设结论或引导性提示**。`brief` 只传递四类客观信息：① 角色与读写权限边界；② 权威输入文件路径（如 `AGENTS.md`、`outline.md`、`phases/phase-X-*.md`、`phaseX/plan.md`、`phaseX/reviews/*.md`）；③ 客观基线或 diff 范围（commit hash / 目录闭包）；④ 产物落盘路径与格式契约。让每位 Worker 独立阅读源码与权威文档、形成独立判断。
- **GPT Wrapper 极薄规则**：`gemini-4-hydrogen-low` 壳只负责执行单条 `codex exec --ephemeral` 命令，严禁自己在壳内二次改写长任务书，严禁把大篇幅输出全文读回 AGY 上下文；检查退出码与目标文件落盘后，仅在留言板回报 3 行摘要（产物路径、行数、结论摘要）。
- **重做止损上限**：同一 Phase 连续 `REDO` 超过 **2 轮**（即第 3 轮仍未收敛）或暴露架构前提不成立时，`coordinator` 立即停机向用户汇报根因与备选方案，严禁无休止原地打转。
- **阶段边界与提交**：仅由权威 `coordinator` 在 `PASS` 后显式暂存修改文件执行 `git commit`（绝不 `git add -A`/`.`，绝不触碰 `.personal/` 与 `docs/note.md`，未经用户指令不擅自 `git push`）。

---

## 五、权威 Agent 启动单个 Phase 的标准操作序列

当用户通过 `/swarm` 启动当前窗口并指定开始 `phaseX` 时，`coordinator` 严格遵守中立派单纪律（所有 `brief` 仅含角色边界、权威文件路径、客观基线与产物路径，绝不注入个人看法），按以下固定顺序执行：

1. 调用 `swarm title` 命名当前协作主题（如 `Prologue Phase X: <主题>`）；
2. `swarm add` 派生 `pX-plan-gemini`（model: `gemini-4-neon-xhigh`），brief 指向 `outline.md`、`phases/phase-X-*.md` 与 `phaseX/plan.md`；收到完成回执后 `swarm kill pX-plan-gemini`；
3. `swarm add` 派生 `pX-refine-gpt`（model: `gemini-4-hydrogen-low`，薄壳调用 `codex exec --ephemeral ... -m gpt-6.2-sol -c model_reasoning_effort=xhigh`），直接完善 `phaseX/plan.md`；完成后 `swarm kill pX-refine-gpt`；
4. `swarm add` 派生 `pX-guard-gemini`（model: `gemini-4-neon-xhigh`），对照 `git diff` 审核并定稿 `phaseX/plan.md`；完成后 `swarm kill pX-guard-gemini`；
5. 进入实现-审查循环（`N = 1, 2, ...`）：
   - 派生 `pX-impl-gpt-rN`（薄壳调用 `gpt-6.2-sol xhigh`）实施并自检 → 完成后 `swarm kill`；
   - 派生 `pX-review-gpt-rN`（薄壳调用 `gpt-6.2-sol xhigh`）产出 `phaseX/reviews/review-rN.md` → 完成后 `swarm kill`；
   - 派生 `pX-audit-gpt-rN`（薄壳调用 `gpt-6.2-sol xhigh`）核验并产出 `phaseX/reviews/review-audit-rN.md` → 完成后 `swarm kill`；
6. `coordinator` 审阅 `phaseX/reviews/review-audit-rN.md` 与最终状态：若 `REDO` 则递增 `N` 回到第 5 步（触发止损则停机汇报用户）；若 `PASS` 则更新 `status.md` 与 `log.md`，执行阶段 `git commit`，准备或推进至 `phase(X+1)`。
