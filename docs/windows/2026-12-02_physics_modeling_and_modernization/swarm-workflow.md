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
│   ├── plan.md                # Phase 1 详细执行计划（Gemini 起草 → GPT 独立建议文档 → Gemini 精选合入并删建议文档）
│   └── reviews/               # Phase 1 各轮定稿审查报告（review-rN.md；GPT 临时建议 review-rN.gpt-suggestions.md 吸收后即删）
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
| **`coordinator`**（权威 Agent） | `gemini-4-neon-xhigh` | **长期常驻** | 长期维护窗口 `outline.md` / `status.md` / `log.md`，中立调度每步短命 Worker（**派单严禁夹带自身对项目的技术看法或引导结论**）、汇总裁决 PASS / REDO、执行阶段显式 `git commit` 与 `git push` 并决定进入下一 Phase | 窗口治理文档与 `git commit`/`push`（不直接代写大段业务代码） |
| **`pX-plan-gemini`** | `gemini-4-neon-xhigh` | 单步短命，完即 `kill` | 基于宏观指导 `phases/phase-X-*.md`、当前源码/环境与前序事实，起草详尽可落地的 `phaseX/plan.md` | 仅写 `phaseX/plan.md` |
| **`pX-plan-suggest-gpt`** | `gpt-6.2-sol` (`xhigh`) | 单步短命，完即 `kill` | 只读核对源码调用链、接口细节与实测路径，审阅 `phaseX/plan.md` 并将具体修改建议写入独立临时文档 `phaseX/plan.gpt-suggestions.md`（不改主文档） | 仅写 `phaseX/plan.gpt-suggestions.md` |
| **`pX-plan-merge-gemini`** | `gemini-4-neon-xhigh` | 单步短命，完即 `kill` | 独立核验 `phaseX/plan.gpt-suggestions.md`，只将真正有价值的建议补充整合进 `phaseX/plan.md` 定稿（拦截兄弟猜忌防御、过早抽象、硬指标绑架与范围蔓延），完成后**删除 `phaseX/plan.gpt-suggestions.md`** | 改 `phaseX/plan.md` 并删 `phaseX/plan.gpt-suggestions.md` |
| **`pX-impl-gpt-rN`** | `gpt-6.2-sol` (`xhigh`) | 单轮短命，完即 `kill` | 严格按定稿 `phaseX/plan.md`（及重做轮次的定稿审查报告 `phaseX/reviews/review-r(N-1).md`）完成实现、构建与实证自检 | 仓库源码/实验资产（**严禁自行 `git commit`/`push`**） |
| **`pX-review-gemini-rN`** | `gemini-4-neon-xhigh` | 单轮短命，完即 `kill` | 独立穿透审查代码改动、物理诚实性与验证证据，撰写详尽的 `phaseX/reviews/review-rN.md` | 源码只读；仅写 `phaseX/reviews/review-rN.md` |
| **`pX-review-suggest-gpt-rN`** | `gpt-6.2-sol` (`xhigh`) | 单轮短命，完即 `kill` | 全新独立无盘会话，核验代码/实证与 `review-rN.md`，将补充漏审、误判纠偏与精修建议写入独立临时文档 `phaseX/reviews/review-rN.gpt-suggestions.md`（不改 `review-rN.md`） | 源码与 `review-rN.md` 只读；仅写 `phaseX/reviews/review-rN.gpt-suggestions.md` |
| **`pX-review-merge-gemini-rN`** | `gemini-4-neon-xhigh` | 单轮短命，完即 `kill` | 独立核验 `review-rN.gpt-suggestions.md` 中每条建议（对照源码/实证、剔除臆断与兄弟猜忌防御），将真正有用的建议整合进 `phaseX/reviews/review-rN.md` 定稿，随后**删除 `phaseX/reviews/review-rN.gpt-suggestions.md`** | 源码只读；改 `phaseX/reviews/review-rN.md` 并删 `phaseX/reviews/review-rN.gpt-suggestions.md` |

---

## 三、单 Phase 闭环状态机（Plan / Review 均采用 Gemini → GPT 独立建议 → Gemini 吸收删稿）

每个 Phase（自 Phase 1 Round 2 审查及 Phase 2–7 全流程起）严格按以下闭环推进，每步结束由 `coordinator` 立即销毁该步 Worker 再启动下一步，且所有临时 `*.gpt-suggestions.md` 在合入定稿后立刻删除、不留仓库残留：

```text
[Plan 制定]
Step 1 [Gemini: pX-plan-gemini]             读取 phases/phase-X-*.md + 源码/环境/前序结果 ──▶ 撰写详细 phaseX/plan.md
  │
  ▼
Step 2 [GPT: pX-plan-suggest-gpt]           核对源码/细节，提出独立建议 ──▶ phaseX/plan.gpt-suggestions.md（不改 plan.md）
  │
  ▼
Step 3 [Gemini: pX-plan-merge-gemini]       核验建议，仅吸收真正有用的内容进 phaseX/plan.md 定稿 ──▶ 删除 plan.gpt-suggestions.md
  │
  ▼
[实现与审查循环（N = 1, 2, ...）]
Step 4 [GPT: pX-impl-gpt-rN]                按定稿 phaseX/plan.md（重做时结合终版 review-r(N-1).md）实施、构建与自检
  │
  ▼
Step 5 [Gemini: pX-review-gemini-rN]        独立穿透审查代码、物理诚实性与验证证据 ──▶ 撰写详细 phaseX/reviews/review-rN.md
  │
  ▼
Step 6 [GPT: pX-review-suggest-gpt-rN]      独立核验并提出补充/纠偏建议 ──▶ phaseX/reviews/review-rN.gpt-suggestions.md（不改 review-rN.md）
  │
  ▼
Step 7 [Gemini: pX-review-merge-gemini-rN]  核验建议，仅吸收真正有用的内容进 phaseX/reviews/review-rN.md 定稿 ──▶ 删除 review-rN.gpt-suggestions.md
  │
  ▼
Step 8 [权威 Coordinator (Gemini)]           依据终版 phaseX/reviews/review-rN.md + 全局视野做最终裁决：
                                            ├── PASS ──▶ 更新 status.md / log.md，显式 git commit + git push ──▶ 进入 phase(X+1)
                                            └── REDO ──▶ 携带确认须修项回到 Step 4（rN+1）
```

---

## 四、关键质量守门规则

### 1. Step 1 & Step 3（`pX-plan-gemini` 与 `pX-plan-merge-gemini`：自顶向下顶层设计、高质量代码契约与防乱完善清单）
- **自顶向下（Top-Down First，先立 Big Picture 再落细节，Phase 2/3 第一重心尤须严守）**：所有 Plan / Impl / Review Agent 必须站在**资深系统软件工程师 + LLM 推理与仿真领域学者**的全局视角工作——先从第一性原理与真实物理规律出发，把整体架构 Big Picture、抽象分层、跨 Phase 全链路衔接和深模块边界彻底想透，再向下推演跨语言契约、数据结构与逐文件重构方案；严禁对着旧代码零敲碎打、倒着从底层局部补丁往外拼凑。
- **起草必含“第二重点：全闭包高质量现代代码”**（Phase 2–6 全部代码闭包适用，Phase 2 尤须立下全仓标杆）：`pX-plan-gemini` 起草 `phaseX/plan.md` 时，必须按 [outline.md](outline.md)、[AGENTS.md](../../../AGENTS.md) 与 `.agents/skills/{modern-cpp,python-dev,codebase-design,ponytail}`，将**全闭包逐文件现代化重构、深模块合并瘦身、去旧轨与兼容壳、纯核心与外部 I/O 序列化外壳彻底分离（领域类型替代裸数据透传），以及大刀阔斧裁撤大部分冗余防御代码（不只裁兄弟猜忌，而是只保留极少量真正必要的底线校验）**列为与业务能力并重的必交付项，确保闭包内 100% 文件逐一收口、不留死角。
- **合并筛选与防乱完善**：`pX-plan-merge-gemini` 核验 `phaseX/plan.gpt-suggestions.md` 并向 `phaseX/plan.md` 吸收建议时，只采纳经源码/环境核实且推进双主线的内容，重点拦截以下四类“负向膨胀”并直接舍弃，完成后务必删除临时建议文件：
  - **防御性代码膨胀**：在核心逻辑或内部模块间新增或保留非必需的运行时校验、重复字段/类型盘查与防呆兜底；
  - **过早抽象与造轮子**：为单一具体实现引入插件框架、额外配置开关、平行测试/门禁脚手架；
  - **偏离宏观目标与硬指标绑架**：把高层期望值偷换成僵硬的数字红线、为凑局部指标引入特殊分支或兼容旧轨的双轨胶水；
  - **范围蔓延与钻牛角尖**：夹带不属于本 Phase 职责的无关大改，或对不影响主线的极细枝末节无限加码。

### 2. Step 5–7（`review-rN.md` 与临时 `review-rN.gpt-suggestions.md` 契约）
- **终版 `review-rN.md` 必须包含**：
  1. **总体结论**：`PASS` 或 `REDO`；
  2. **Must Fix（阻塞项）**：每条必须给出**具体文件与行号、真实触发路径或实测反例、影响范围、归属生产者与最小修复边界**；
  3. **Suggestions（非阻塞建议）**：不触发重做的改进项；
  4. **验证复核**：实际运行或核验过的构建、lint、实验/实测结果摘要（及独立核验吸收/驳回摘要）。
- **`pX-review-suggest-gpt-rN`（写入临时 `review-rN.gpt-suggestions.md`）与 `pX-review-merge-gemini-rN`（吸收定稿并删临时文件）必须遵守**：
  1. 建议须逐条给出源码/数据证据（漏审真阻塞、现有 Must Fix 的误判/降级依据或修复边界收窄建议）；
  2. `merge` 步对每条建议独立核验后处置（**严防 GPT 钻牛角尖**）：
     - **吸收进 `review-rN.md`**：经独立读源码/实证确认的真实漏审阻塞（影响正确性、物理诚实性、核心架构/代码质量主线或关键交接）、精准证据修正或合理范围收窄；
     - **直接舍弃或降级为非阻塞 `Suggestions`（严禁放入 `Must Fix` 触发无意义 `REDO`）**：
       - 未核实源码的臆断或幻觉缺陷；
       - 违反极简防线原则的冗余防御要求（包括同仓兄弟猜忌防御、非必需的防呆校验与重复兜底；若真有坏生产者应修生产者而非在下游套盾）；
       - **钻牛角尖 / 吹毛求疵**：不影响主线正确性、物理结论或代码整洁度的极微小边角细节、措辞/排版洁癖、脱离实际触发路径的假想极端场景，或为细枝末节要求大动干戈重采/堆砌额外防御代码的建议；
  3. 定稿 `review-rN.md` 给出最终 `PASS` 或 `REDO` 建议后，立即删除 `phaseX/reviews/review-rN.gpt-suggestions.md`。

### 3. 协调中立、极薄 Wrapper 与止损纪律
- **Coordinator 派单严格中立（防锚定污染）**：`coordinator` 向任何 Worker（规划、完善、把关、实现、审查、审查复核）下发 `brief` 时，**严禁夹带自身对项目的技术看法、设计偏好、疑似问题猜测、预设结论或引导性提示**。`brief` 只传递四类客观信息：① 角色与读写权限边界；② 权威输入文件路径（如 `AGENTS.md`、`outline.md`、`phases/phase-X-*.md`、`phaseX/plan.md`、`phaseX/reviews/*.md`）；③ 客观基线或 diff 范围（commit hash / 目录闭包）；④ 产物落盘路径与格式契约。让每位 Worker 独立阅读源码与权威文档、形成独立判断。
- **GPT Wrapper 极薄规则**：`gemini-4-hydrogen-low` 壳只负责执行单条 `codex exec --ephemeral` 命令，严禁自己在壳内二次改写长任务书，严禁把大篇幅输出全文读回 AGY 上下文；检查退出码与目标文件落盘后，仅在留言板回报 3 行摘要（产物路径、行数、结论摘要）。
- **重做止损上限**：同一 Phase 连续 `REDO` 超过 **2 轮**（即第 3 轮仍未收敛）或暴露架构前提不成立时，`coordinator` 立即停机向用户汇报根因与备选方案，严禁无休止原地打转。
- **阶段边界与提交推送**：仅由权威 `coordinator` 在每个 Phase `PASS` 后显式暂存修改文件执行 `git commit`，并立即 `git push` 同步当前非 `main` 开发分支（绝不 `git add -A`/`.`，绝不强推或直推 `main`，绝不触碰 `.personal/` 与 `docs/note.md`）。

---

## 五、权威 Agent 启动单个 Phase 的标准操作序列

当用户通过 `/swarm` 启动当前窗口并指定开始 `phaseX` 时，`coordinator` 严格遵守中立派单纪律（所有 `brief` 仅含角色边界、权威文件路径、客观基线与产物路径，绝不注入个人看法），按以下固定顺序执行：

1. 调用 `swarm title` 命名当前协作主题（如 `Prologue Phase X: <主题>`）；
2. `swarm add` 派生 `pX-plan-gemini`（model: `gemini-4-neon-xhigh`），brief 指向 `outline.md`、`phases/phase-X-*.md` 与 `phaseX/plan.md`，起草详细计划；完成后 `swarm kill pX-plan-gemini`；
3. `swarm add` 派生 `pX-plan-suggest-gpt`（model: `gemini-4-hydrogen-low`，薄壳调用 `codex exec --ephemeral --dangerously-bypass-approvals-and-sandbox -m gpt-6.2-sol -c model_reasoning_effort=xhigh`），只读核验源码与 `phaseX/plan.md`，把修改建议写入临时文档 `phaseX/plan.gpt-suggestions.md`；完成后 `swarm kill pX-plan-suggest-gpt`；
4. `swarm add` 派生 `pX-plan-merge-gemini`（model: `gemini-4-neon-xhigh`），核验临时建议并将真正有用的内容吸收补充进 `phaseX/plan.md` 定稿，然后删除 `phaseX/plan.gpt-suggestions.md`；完成后 `swarm kill pX-plan-merge-gemini`；
5. 进入实现-审查循环（`N = 1, 2, ...`）：
   - 派生 `pX-impl-gpt-rN`（薄壳调用 `gpt-6.2-sol xhigh`）实施并自检 → 完成后 `swarm kill`；
   - 派生 `pX-review-gemini-rN`（model: `gemini-4-neon-xhigh`）独立审查并产出 `phaseX/reviews/review-rN.md` → 完成后 `swarm kill`；
   - 派生 `pX-review-suggest-gpt-rN`（薄壳调用 `gpt-6.2-sol xhigh`）独立核验并把补充/纠偏建议写入临时文档 `phaseX/reviews/review-rN.gpt-suggestions.md` → 完成后 `swarm kill`；
   - 派生 `pX-review-merge-gemini-rN`（model: `gemini-4-neon-xhigh`）核验建议、将真正有用的内容整合进 `phaseX/reviews/review-rN.md` 定稿并删除 `phaseX/reviews/review-rN.gpt-suggestions.md` → 完成后 `swarm kill`；
6. `coordinator` 核验无残留临时建议文档，审阅终版 `phaseX/reviews/review-rN.md` 与最终状态：若 `REDO` 则递增 `N` 回到第 5 步（触发止损则停机汇报用户）；若 `PASS` 则更新 `status.md` 与 `log.md`，执行阶段显式 `git commit` 与 `git push`，准备或推进至 `phase(X+1)`。
