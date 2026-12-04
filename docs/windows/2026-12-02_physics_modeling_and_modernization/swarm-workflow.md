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
│   ├── phase-9-repo-quality-polish.md
│   ├── phase-10-cold-start-closure-diagnosis.md
│   ├── phase-11-complex-scheduling-stress-diagnosis.md
│   ├── phase-12-single-config-extrapolation-blind-test.md
│   ├── phase-13-multi-topology-shared-library-blind-test.md
│   └── phase-14-baseline-ledger-and-closure.md
├── phase1/
│   ├── plan.md                # 各 Phase 详细执行计划（双独立 Gemini 起草 → 第三独立 Gemini 仲裁合入并删草稿）
│   └── reviews/               # 各轮定稿审查报告（review-rN.md；双独立 Gemini 审查草稿仲裁合入后即删）
├── phase2/ .. phase14/        # 每个 Phase 独立子目录（含 phase7a/、phase7b/ 及 phase9/iter-{1,2,3}/）
```

---

## 二、角色编制、模型绑定与权限边界

本工作流采用清晰的**职责分工 + 短命用完即毁（Use-and-Destroy）**生命周期，确保零上下文污染、零个人会话残留：

- **Gemini 引擎（`gemini-4-neon-xhigh`，原生 AGY Swarm Worker）**：全权负责**所有规划（双独立起草 + 仲裁合入）**、**所有审查（双独立审查 + 仲裁合入）**与长期 `coordinator` 调度裁决；
- **GPT 引擎（`gpt-6.2-sol`，`model_reasoning_effort=xhigh`）**：**历史常规闭包 Phase 1–8 的代码实现（Step 3）**，已移出 Plan 与 Review。由 AGY 最低档轻量壳 `gemini-4-hydrogen-low` 薄壳调用一次性无盘 Codex CLI：
  - `codex exec --ephemeral --dangerously-bypass-approvals-and-sandbox -m gpt-6.2-sol -c model_reasoning_effort=xhigh ...`
  - **严禁 `codex exec resume`**；跨步上下文一律通过仓库权威文件（`plan.md`、`reviews/*.md`、`git diff`）交接。
- **Carbon 引擎（`gemini-4-carbon-high`，原生 AGY Swarm Worker）**：**专职 Phase 9（≥3 轮全仓质量优化）及 Phase 10–14（动态递进验证与收官）的 Step 3 实现（`p9-k-impl-rN` / `p10..14-impl-rN`）**，替代 GPT；Plan / Review 仍沿用双独立 `gemini-4-neon-xhigh` + 第三独立 `gemini-4-neon-xhigh` 仲裁。

| 角色（Swarm 命名约定） | 所属引擎 | 生命周期 | 核心职责 | 写权限边界 |
| :--- | :--- | :--- | :--- | :--- |
| **`coordinator`**（权威 Agent） | `gemini-4-neon-xhigh` | **长期常驻** | 长期维护窗口 `outline.md` / `status.md` / `log.md`，中立调度每步短命 Worker（**派单严禁夹带自身对项目的技术看法或引导结论**）、汇总裁决 PASS / REDO、执行阶段显式 `git commit` 与 `git push` 并决定进入下一 Phase | 窗口治理文档与 `git commit`/`push`（不直接代写大段业务代码） |
| **`pX-plan-a` / `pX-plan-b`** | `gemini-4-neon-xhigh` | 并行短命，完即 `kill` | 两个**相互独立**的规划 Agent 并行基于宏观指导 `phases/phase-X-*.md`、当前实时源码与四层宪法，互不偷看对方草稿，各自起草 `phaseX/plan.a.md` 与 `phaseX/plan.b.md` | 仅写各自草稿 `plan.a.md` / `plan.b.md` |
| **`pX-plan-merge`** | `gemini-4-neon-xhigh` | 单步短命，完即 `kill` | 第三位独立仲裁者：对照实时源码与四层宪法核验并仲裁 `plan.a.md` 与 `plan.b.md` 的方案分歧，取长补短合成定稿 `phaseX/plan.md`，随后**删除临时草稿 `plan.a.md` 与 `plan.b.md`** | 写 `phaseX/plan.md` 并删临时草稿 |
| **`pX-impl-rN`**（Phase 1–8 为 `pX-impl-gpt-rN`） | **Phase 9–14：`gemini-4-carbon-high`**（Phase 1–8：`gpt-6.2-sol xhigh`） | 单轮短命，完即 `kill` | 严格按定稿 `phaseX/plan.md`（Phase 9 为 `phase9/iter-k/plan.md`，重做结合终版 `review-r(N-1).md`）与四层宪法完成实现、构建、实验与自检 | 仓库源码/实验资产（**严禁自行 `git commit`/`push`**） |
| **`pX-rev-a-rN` / `pX-rev-b-rN`** | `gemini-4-neon-xhigh` | 并行短命，完即 `kill` | 两个**相互独立**的审查 Agent 并行按四层宪法穿透审查代码改动与验证证据，互不偷看对方稿件，各自输出 `phaseX/reviews/review-rN.a.md` 与 `phaseX/reviews/review-rN.b.md` | 源码只读；仅写各自草稿 `review-rN.{a,b}.md` |
| **`pX-rev-merge-rN`** | `gemini-4-neon-xhigh` | 单轮短命，完即 `kill` | 第三位独立仲裁者：对照源码与四层宪法逐条核验并仲裁两份审查草稿（剔除安全审计式反例、历史兼容与多余防御要求），产出权威定稿 `phaseX/reviews/review-rN.md`，随后**删除 `review-rN.a.md` 与 `review-rN.b.md`** | 源码只读；写 `review-rN.md` 并删临时草稿 |

---

## 三、单 Phase 闭环状态机（Plan / Review 双独立 Gemini + 仲裁合并；GPT 专职 Impl）

每个 Phase 严格按以下闭环推进，每步结束由 `coordinator` 立即销毁该步 Worker 再启动下一步，且所有临时 `*.a.md` / `*.b.md` 草稿在仲裁定稿后立刻删除、不留仓库残留：

```text
[Plan 制定：双独立 Gemini 并行起草 → 第三 Gemini 仲裁合并]
Step 1 [并行 Gemini: pX-plan-a || pX-plan-b] 各自独立读取 phases/phase-X-*.md + 源码 ──▶ 撰写 phaseX/plan.{a,b}.md
  │
  ▼
Step 2 [仲裁 Gemini: pX-plan-merge]          独立核验并仲裁两份方案，合入定稿 phaseX/plan.md ──▶ 删除 plan.{a,b}.md
  │
  ▼
[实现与审查循环（N = 1, 2, ...）]
Step 3 [GPT: pX-impl-gpt-rN]                 按定稿 phaseX/plan.md（重做时结合终版 review-r(N-1).md）与四层宪法实施、构建与自检
  │
  ▼
Step 4 [并行 Gemini: pX-rev-a-rN || pX-rev-b-rN] 各自独立按四层宪法审查改动与实证 ──▶ 撰写 review-rN.{a,b}.md
  │
  ▼
Step 5 [仲裁 Gemini: pX-rev-merge-rN]        独立核验并仲裁两份审查，定稿 review-rN.md ──▶ 删除 review-rN.{a,b}.md
  │
  ▼
Step 6 [权威 Coordinator (Gemini)]           依据终版 phaseX/reviews/review-rN.md + 全局视野做最终裁决：
                                             ├── PASS ──▶ 更新 status.md / log.md，显式 git commit + git push ──▶ 进入 phase(X+1)
                                             └── REDO ──▶ 携带确认须修项回到 Step 3（rN+1）
```

---

## 四、关键质量守门规则（四层审查与规划宪法）

所有规划（Step 1–2）、实现（Step 3）与审查（Step 4–5）一律围绕以下**四层优先级**开展。**严禁把高/低层审查异化成“网络安全审计”**——不要在任何层次把“穷举人为畸形边界反例、防恶意输入、保历史兼容”当成中心；真正的核心是主线立得住、支线砍得狠、实现极干净、代码够现代优雅。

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
   - **正式测试统一治理与源码树洁净（`tests/` vs `src/`）**：**严禁把测试文件散落在 `src/` 生产源码目录下**，更严禁以临时阶段名（如 `tests_phase7b.py`）命名测试入库。开发期一次性验证脚本跑完即删；凡值得长期维护的单元测试必须统一收拢于仓库根目录 `tests/`（如 `tests/engine/`、`tests/probes/`、`tests/python/`），按功能领域命名，并作为正式工程代码**同等遵守上述四层宪法**（高信噪比、不写防御性负例废桩、现代类型/惯用法、清晰空行，统一纳管于 `ctest` / `clang-format` / `ruff`）。

### 1. Step 1–2（双独立规划 `pX-plan-{a,b}` 与仲裁合并 `pX-plan-merge`）
- **独立双案 + Top-Down First**：`pX-plan-a` 与 `pX-plan-b` 严格相互隔离、互不读取对方产物，各自基于实时源码从 Big Picture（第一层）与**“砍什么功能/支线/兼容/接口”的高门槛删除清单**（第二层）出发，制定去防御瘦身目标（第三层）与现代优雅设计及空行规范（第四层），覆盖闭包内 100% 文件。
- **仲裁合并与防膨胀守门**：`pX-plan-merge` 独立核验两份草案中的架构选型与源码锚点，择优合成一份高度凝练、可执行、无矛盾的 `phaseX/plan.md` 后立刻删除临时草案，直接淘汰以下四类负向膨胀：
  - **防御与负例膨胀**：新增或保留非必需运行时校验、逐字段盘查、防畸形 JSON 负例测试或兄弟猜忌防御；
  - **假兼容与支线续命**：以“防止破坏旧路径/旧脚本/旧负例”为由保留已被替代的兼容壳、支线功能或多余接口；
  - **过早抽象与造轮子**：为单一实现引入插件机制、注册表、额外配置开关或平行脚手架；
  - **指标绑架与钻牛角尖**：脱离宏观主线的局部补丁、无关范围蔓延或微不足道的边角苛求。

### 2. Step 4–5（双独立审查 `pX-rev-{a,b}-rN` 与仲裁合并 `pX-rev-merge-rN`）
- **独立双审 + 四层审计结构**：两份独立审查草案与终版 `review-rN.md` 均须按四层维度给出实质结论：
  1. **总体结论**：`PASS` 或 `REDO`；
  2. **四层质量审计摘要**：① 顶层架构与主线正确性；② 功能/支线/兼容/接口删减彻底度；③ 代码精简度与防御噪音清理（含文件/行数与 `throw`/`raise`/`isinstance` 净变化事实）；④ 现代设计感与空行可读性；
  3. **Must Fix（阻塞项）**：只允许列出上述四层中的真实阻塞（主线错误、未砍干净的冗余支线/兼容、残留大量无用防御/样板膨胀、核心代码质量粗糙难读），每条写清文件/行号、影响与最小改法；
  4. **Suggestions（非阻塞建议）**：不触发重做的改进项；
  5. **验证复核**：实际运行过的核心主线构建、lint 与端到端验证结果摘要（及双审仲裁吸收/驳回摘要）。
- **`pX-rev-merge-rN` 仲裁守门纪律**：
  - 对两份独立审查的共识与分歧均直接对照源码独立核验；
  - **保留为 `Must Fix`**：经证实的主线正确性缺陷、漏删的冗余功能/兼容/死支线、未清净的防御/样板膨胀，或核心设计/可读性（含严重代码墙）硬伤；
  - **直接驳回或降级为非阻塞 `Suggestions`（严禁触发无意义 `REDO`）**：
    - **安全审计式边界反例**：手造畸形/非法输入、脱离真实触发路径的极端反例、要求补“如果有人传坏数据怎么办”的防呆校验；
    - **历史兼容苛求**：要求兼容旧格式、旧接口或老负例报错行为；
    - **冗余防御与兄弟猜忌**：要求在内部模块或受控边增补 `throw`/`raise`/`isinstance`/重复校验；
    - **未核实臆断与细枝末节吹毛求疵**。
  - 定稿 `review-rN.md` 后立即删除 `phaseX/reviews/review-rN.a.md` 与 `phaseX/reviews/review-rN.b.md`。

### 3. 协调中立、极薄 Wrapper 与止损纪律
- **Coordinator 派单严格中立（防锚定污染）**：`coordinator` 向任何 Worker 下发 `brief` 时，**严禁夹带自身对项目的技术看法、设计偏好、疑似问题猜测、预设结论或引导性提示**。`brief` 只传递四类客观信息：① 角色与读写权限边界；② 权威输入文件路径；③ 客观基线或 diff 范围；④ 产物落盘路径与格式契约。让每位 Worker 独立阅读源码与权威文档、形成独立判断。
- **GPT Impl Wrapper 极薄规则**：`gemini-4-hydrogen-low` 壳只负责执行单条 `codex exec --ephemeral` 命令，严禁自己在壳内二次改写长任务书，严禁把大篇幅输出全文读回 AGY 上下文；检查退出码后仅在留言板回报 3 行摘要。
- **重做止损上限**：同一 Phase 连续 `REDO` 超过 **2 轮**（即第 3 轮仍未收敛）或暴露架构前提不成立时，`coordinator` 立即停机向用户汇报根因与备选方案。
- **阶段边界与提交推送**：仅由权威 `coordinator` 在每个 Phase `PASS` 后显式暂存修改文件执行 `git commit`，并立即 `git push` 同步当前非 `main` 开发分支（绝不 `git add -A`/`.`，绝不强推或直推 `main`，绝不触碰 `.personal/` 与 `docs/note.md`）。

---

## 五、权威 Agent 启动单个 Phase 的标准操作序列

1. 调用 `swarm title` 命名当前协作主题；
2. **并行** `swarm add` 派生 `pX-plan-a` 与 `pX-plan-b`（均为 `gemini-4-neon-xhigh`），各自独立输出 `phaseX/plan.a.md` 与 `phaseX/plan.b.md`；两者均完成后立即 `swarm kill`；
3. `swarm add` 派生 `pX-plan-merge`（`gemini-4-neon-xhigh`），独立核验并仲裁合入定稿 `phaseX/plan.md`，然后删除临时草稿；完成后 `swarm kill`；
4. 进入实现-审查循环（`N = 1, 2, ...`）：
   - 派生 `pX-impl-rN`（Phase 9–14 原生 `gemini-4-carbon-high`；Phase 1–8 曾用 `gpt-6.2-sol xhigh` 薄壳）按定稿 `plan.md`（及重做时终版 `review-r(N-1).md`）实施并自检 → 完成后 `swarm kill`；
   - **并行**派生 `pX-rev-a-rN` 与 `pX-rev-b-rN`（均为 `gemini-4-neon-xhigh`）各自独立审查并输出 `phaseX/reviews/review-rN.{a,b}.md` → 两者均完成后 `swarm kill`；
   - 派生 `pX-rev-merge-rN`（`gemini-4-neon-xhigh`）独立核验并仲裁定稿 `phaseX/reviews/review-rN.md`，然后删除两份临时草稿 → 完成后 `swarm kill`；
5. `coordinator` 核验无残留临时草稿，审阅终版 `phaseX/reviews/review-rN.md`：若 `REDO` 则递增 `N` 回到第 4 步（触发止损则停机汇报）；若 `PASS` 则更新 `status.md` 与 `log.md`，执行阶段显式 `git commit` 与 `git push`，推进至 `phase(X+1)`。
