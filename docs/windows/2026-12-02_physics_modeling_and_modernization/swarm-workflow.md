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
│   ├── phase-5-verification-examples-rebuild.md
│   ├── phase-6-cpp-engine-probes-diet.md
│   ├── phase-7a-python-core-platform-control-rebuild.md
│   ├── phase-7b-sglang-observation-acquisition-rebuild.md
│   ├── phase-8-host-orchestration-docs-closure.md
│   └── phase-9-large-scale-validation.md
├── phase1/
│   ├── plan.md                # Phase 1 详细执行计划（Gemini 起草 → GPT 独立建议文档 → Gemini 精选合入并删建议文档）
│   └── reviews/               # Phase 1 各轮定稿审查报告（review-rN.md；GPT 临时建议 review-rN.gpt-suggestions.md 吸收后即删）
├── phase2/ .. phase9/         # 每个 Phase 独立子目录（plan.md + reviews/），含 phase7a/ 与 phase7b/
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
| **`pX-impl-gemini-rN`** | `gemini-4-neon-xhigh` | 单轮短命，完即 `kill` | 严格按定稿 `phaseX/plan.md`（及重做轮次的定稿审查报告 `phaseX/reviews/review-r(N-1).md`）与四层宪法完成实现、构建与实证自检（自 Phase 5 起改为原生 `gemini-4-neon-xhigh` 实施） | 仓库源码/实验资产（**严禁自行 `git commit`/`push`**） |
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
Step 4 [Gemini: pX-impl-gemini-rN]          按定稿 phaseX/plan.md（重做时结合终版 review-r(N-1).md）与四层宪法实施、构建与自检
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

## 四、关键质量守门规则（四层审查与规划宪法）

所有规划（Step 1–3）、实现（Step 4）与审查（Step 5–7）一律围绕以下**四层优先级**开展。**严禁把高/低层审查异化成“网络安全审计”**——不要在任何层次把“穷举人为畸形边界反例、防恶意输入、保历史兼容”当成中心；真正的核心是主线立得住、支线砍得狠、实现极干净、代码够现代优雅。

### 0. 四大核心评判维度（Plan & Review 共用，按优先级从高到低）

1. **第一层（高层概念）：顶层架构与物理/业务主线正确性**
   - 站在资深系统软件工程师 + LLM 推理/仿真领域学者视角，先立 Big Picture 再落细节：我们要构造的东西从整体抽象逻辑看对不对、模块边界与依赖方向是否清晰、真实端到端物理/业务主线是否成立。
   - 只审真实运行路径上的正确性与物理诚实性，不针对脱离真实调用路径的假想极端场景做过度设计。
2. **第二层（高层概念）：功能冗余性与高门槛必要性（坚决不要历史兼容）**
   - 除开第一层的核心主线外，逐一追问当前维护的各种支线、历史兼容路径、可选功能与对外接口**是否真的有必要存在**——必要性门槛必须拉高。
   - **Prologue 当前不是在做对外版本升级，不需要任何向后兼容**：旧格式、旧匿名样本、旧双轨验证、单实现动态路由、无用配置开关与多余接口一律整块删除，绝不保留兼容壳或死支线。
3. **第三层（底层实现，最易出问题的重灾区）：代码精简度与工程干净度**
   - 严查一切游离在核心抽象逻辑之外的工程噪音：多余运行时校验、防御性代码（`throw` / `raise` / `isinstance` / 逐字段类型盘查）、同仓兄弟猜忌、无效兜底链路，以及人为凭空捏造的畸形反例与负例测试。
   - **反向硬阻塞规则**：不仅“缺核心逻辑”是阻塞，**“没有实质瘦身、残留大量冗余防御/无效校验/机械样板代码、或为了迎合假想反例平添防御”本身就应判为 `Must Fix`**。
4. **第四层（底层实现）：现代代码质量、设计感与视觉呼吸感**
   - 在剥光杂乱冗余之后，审视留下的核心代码本身是否具备现代 C++23 / Python 3.11 工程美感：深模块与清晰数据建模、直白优雅的控制流、命名克制准确、零碎薄壳合深压平；
   - **排版与空行可读性**：逻辑段落之间必须保留充分、恰当的空行分隔（导入/类型定义/步骤段落/返回前），杜绝大段密不透风挤成一团的代码。

### 1. Step 1 & Step 3（`pX-plan-gemini` 与 `pX-plan-merge-gemini`：自顶向下与防膨胀守门）
- **Top-Down First + 四层全覆盖**：`pX-plan-gemini` 起草 `phaseX/plan.md` 时，必须先明确本闭包的 Big Picture（第一层）与**“砍什么功能/支线/兼容/接口”的高门槛删除清单**（第二层），再逐文件制定去防御瘦身目标（第三层）与现代优雅实现及空行排版规范（第四层），确保闭包内 100% 文件逐一收口。
- **合并筛选与防乱完善**：`pX-plan-merge-gemini` 核验 `phaseX/plan.gpt-suggestions.md` 并吸收进 `phaseX/plan.md` 定稿后立刻删除临时建议文件，重点直接舍弃四类负向膨胀：
  - **防御与负例膨胀**：新增或保留非必需运行时校验、逐字段盘查、防畸形 JSON 负例测试或兄弟猜忌防御；
  - **假兼容与支线续命**：以“防止破坏旧路径/旧脚本/旧负例”为由要求保留已被替代的兼容壳、支线功能或多余接口；
  - **过早抽象与造轮子**：为单一实现引入插件机制、注册表、额外配置开关或平行脚手架；
  - **指标绑架与钻牛角尖**：脱离宏观主线的局部补丁、无关范围蔓延或微不足道的边角苛求。

### 2. Step 5–7（`review-rN.md` 与临时 `review-rN.gpt-suggestions.md` 契约）
- **终版 `review-rN.md` 必须按四层维度逐项给出实质审视结论**，并包含：
  1. **总体结论**：`PASS` 或 `REDO`；
  2. **四层质量审计摘要**：① 顶层架构与主线正确性；② 功能/支线/兼容/接口删减彻底度；③ 代码精简度与防御噪音清理（含文件/行数与 `throw`/`raise`/`isinstance` 净变化事实）；④ 现代设计感与空行可读性；
  3. **Must Fix（阻塞项）**：只允许列出上述四层中的真实阻塞（主线错误、未砍干净的冗余支线/兼容、残留大量无用防御/样板膨胀、核心代码质量粗糙难读），每条写清文件/行号、影响与最小改法；
  4. **Suggestions（非阻塞建议）**：不触发重做的改进项；
  5. **验证复核**：实际运行过的核心主线构建、lint 与端到端验证结果摘要（及独立核验吸收/驳回摘要）。
- **`pX-review-suggest-gpt-rN` 与 `pX-review-merge-gemini-rN` 必须遵守**：
  1. GPT 建议聚焦四层主线，禁止充当“找畸形边界反例的安全审计员”；每条须给出源码/数据证据；
  2. `merge` 步对每条建议独立核验后严格守门：
     - **吸收进 `review-rN.md`**：真实主线正确性缺陷、漏删的冗余功能/兼容/死支线、未清净的防御/样板膨胀，或核心设计/可读性硬伤；
     - **直接舍弃或降级为非阻塞 `Suggestions`（严禁放入 `Must Fix` 触发无意义 `REDO`）**：
       - **安全审计式边界反例**：手造畸形/非法输入、脱离真实触发路径的极端反例、要求补“如果有人传坏数据怎么办”的防呆校验；
       - **历史兼容苛求**：要求兼容旧格式、旧接口或老负例报错行为；
       - **冗余防御与兄弟猜忌**：要求在内部模块或受控边增补 `throw`/`raise`/`isinstance`/重复校验；
       - **未核实臆断与细枝末节吹毛求疵**。
  3. 定稿 `review-rN.md` 后立即删除 `phaseX/reviews/review-rN.gpt-suggestions.md`。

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
   - 派生 `pX-impl-gemini-rN`（model: `gemini-4-neon-xhigh`）实施并自检 → 完成后 `swarm kill`；
   - 派生 `pX-review-gemini-rN`（model: `gemini-4-neon-xhigh`）独立审查并产出 `phaseX/reviews/review-rN.md` → 完成后 `swarm kill`；
   - 派生 `pX-review-suggest-gpt-rN`（薄壳调用 `gpt-6.2-sol xhigh`）独立核验并把补充/纠偏建议写入临时文档 `phaseX/reviews/review-rN.gpt-suggestions.md` → 完成后 `swarm kill`；
   - 派生 `pX-review-merge-gemini-rN`（model: `gemini-4-neon-xhigh`）核验建议、将真正有用的内容整合进 `phaseX/reviews/review-rN.md` 定稿并删除 `phaseX/reviews/review-rN.gpt-suggestions.md` → 完成后 `swarm kill`；
6. `coordinator` 核验无残留临时建议文档，审阅终版 `phaseX/reviews/review-rN.md` 与最终状态：若 `REDO` 则递增 `N` 回到第 5 步（触发止损则停机汇报用户）；若 `PASS` 则更新 `status.md` 与 `log.md`，执行阶段显式 `git commit` 与 `git push`，准备或推进至 `phase(X+1)`。
