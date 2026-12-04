# 双模协作与多 Agent 工作流规程（`2026-12-02_physics_modeling_and_modernization`）

本文件定义本窗口同时支持 **无人值守多 Agent 协作（`AUTONOMOUS`）** 与 **用户主导强动态敏捷开发（`AGILE`）** 的协同执行协议、动态模型编排规则与双向切换衔接契约。所有参与规划、实现、诊断与审查的 Agent 均须遵守仓库根目录 [AGENTS.md](../../../AGENTS.md) 与 [`.agents/skills/`](../../../.agents/skills)（按需加载，禁止全量硬塞）。

---

## 一、目录契约（双模统一、扁平无冗余）

本窗口采用**“不变纲领 + 单一活体控制面板 + 双模兼容阶段子目录”**三层扁平结构，一处维护一个问题，不建平行账本：

```text
docs/windows/2026-12-02_physics_modeling_and_modernization/
├── outline.md                 # [稳定宪章] 窗口长期战略、四层宪法、红线、宏观阶段目标（不写死动态模型或单次模式）
├── status.md                  # [唯一活体控制面板] 当前模式、实时模型编制、提交策略、工作区/镜像/数据快照、活跃冲刺与阶段总表
├── swarm-workflow.md          # [本规程] 双模执行协议、模型热切换、模式切换衔接与 §4 四层质量宪法
├── log.md                     # [不可变时间事实日志] 阶段里程碑、关键诊断、模式/模型切换与决策记录
├── phases/                    # [宏观阶段基准] 仅定义阶段目标、轨道性质与出口门禁（不写死模型名）
│   ├── phase-1..9-*.md        # 已完成历史（原样保留）
│   └── phase-10..14-*.md      # 活动/后续动态实证阶段宏观基准
├── phase1/ .. phase9/         # 已完成历史执行目录（原样保留）
└── phase10/ .. phase14/       # 活动阶段双模执行目录：
    ├── plan.md                #   - AGILE：活体计划（允许原地修订 v1/v2/...，标注生效范围与变更原因）
    │                          #   - AUTONOMOUS：冻结可执行合同（含合同版本、验收门禁、排除项、预算与停机护栏）
    ├── sprints/               #   - [按需创建，不预建空目录] AGILE 敏捷短冲刺记录（S01-*.md, S02-*.md, ...）
    ├── reviews/               #   - 质量审查定稿（review-rN.md；临时 *.a.md / *.b.md 草稿仲裁后即删）
    └── report.md              #   - 阶段最终收口报告（验收通过后定稿）
```

> **历史兼容说明**：Phase 10 首个敏捷审计产物 [phase10/agile-audit.md](phase10/agile-audit.md) 登记为 Sprint `S01` 原位保留；自 `S02` 起所有敏捷短冲刺产物统一落盘于 `phaseX/sprints/SNN-<topic>.md`。

---

## 二、动态角色编制、模型解耦与热切换协议

### 1. 唯一生效源（模型与流程彻底解耦）

- **严禁在 `outline.md`、`phases/*.md` 或流程正文里写死某阶段的永久模型**。
- **全部角色的实时模型绑定与推理档位唯一由 [status.md](status.md)「实时运行配置」表裁定**。用户可随时用一句话热切换任意角色（Coordinator / Plan / Impl / Review / Wrapper）的模型，修改 `status.md` 即全局生效。

### 2. 角色职责、生命周期与写权限边界

所有执行、规划与审查 Worker 均遵循**短命用完即毁（Use-and-Destroy）**原则，确保零上下文污染、零个人会话残留：

| 角色（Swarm 命名约定） | 引擎绑定 | 生命周期 | 核心职责 | 写权限边界 |
| :--- | :--- | :--- | :--- | :--- |
| **`coordinator`**（权威调度） | 见 `status.md` 实时编制 | **长期常驻** | 维护 `status.md` / `log.md` / `outline.md`；管控 `AUTONOMOUS ⇄ AGILE` 切换与模型热切换；在 `AUTONOMOUS` 中立派单（**严禁夹带个人技术猜测或引导结论**）、汇总裁决 `PASS/REDO`；在 `AGILE` 与用户高频对齐、按需执行轻量排查或派发冲刺 Worker | 窗口治理文档与按策略授权的 `git` 操作（不越权大段代写复杂实现） |
| **`pX-plan-a` / `pX-plan-b`** | 见 `status.md` `Plan` 编制 | 并行短命，完即 `kill` | 两个**相互独立**的规划 Agent 互不偷看对方草稿，各自基于宏观指导、当前源码与 §4 四层宪法起草 `phaseX/plan.{a,b}.md` | 仅写各自草稿 `plan.{a,b}.md` |
| **`pX-plan-merge`** | 见 `status.md` `Plan` 编制 | 单步短命，完即 `kill` | 第三位独立仲裁者：核验两份草稿与实时源码，合成定稿合同 `phaseX/plan.md` 后**立刻删除 `plan.{a,b}.md`** | 写 `phaseX/plan.md` 并删草稿 |
| **`pX-impl-rN` / `pX-sNN-<tag>`** | 见 `status.md` `Impl` 编制（支持原生 Worker 或无盘外部 CLI） | 单轮/单冲刺短命，完即 `kill` | `AUTONOMOUS` 按冻结合同 `plan.md`（及重做时 `review-r(N-1).md`）实现与验证；`AGILE` 按本轮冲刺目标完成诊断/改造/复测并落盘 `sprints/SNN-*.md` | 仓库源码/测试/实验资产与本轮冲刺报告（**严禁自行 `git commit`/`push`**） |
| **`pX-rev-a-rN` / `pX-rev-b-rN`** | 见 `status.md` `Review` 编制 | 并行短命，完即 `kill` | 两个**相互独立**的审查 Agent 互不偷看对方草稿，按 §4 四层宪法穿透审查改动与实证，输出 `phaseX/reviews/review-rN.{a,b}.md` | 源码只读；仅写各自草稿 |
| **`pX-rev-merge-rN`** | 见 `status.md` `Review` 编制 | 单轮短命，完即 `kill` | 第三位独立仲裁者：逐条对照源码与 §4 宪法仲裁两份草稿（剔除安全审计式反例、历史兼容与多余防御），定稿 `review-rN.md` 后**立刻删除临时草稿** | 源码只读；写 `review-rN.md` 并删草稿 |
| **外部 CLI 薄壳（按需）** | 见 `status.md` `Wrapper` 编制（选低配额消耗/满配额轻量模型） | 随单轮任务同生共死 | 仅当 `Impl`（或其它角色）使用外部 CLI（如 `codex exec --ephemeral --dangerously-bypass-approvals-and-sandbox -m <model> -c model_reasoning_effort=<level>`）时启用；严禁二次改写长提示词、严禁 `resume`、严禁把巨量终端日志读回上下文，仅检查退出码并回报 ≤6 行摘要 | 仅作为命令调度薄壳 |

### 3. 模型热切换衔接协议（Model Hot-Swap）

当用户指定更换模型，或某个模型池触发低配额/容量告警时，按四步无缝切换：

1. **安全收尾**：若目标角色正在跑任务，按用户指令等其完成当前最小原子步或立即 `swarm kill`；若切换的是 `coordinator` 自身模型，使用 `swarm{action:"model"}` 保留上下文切换（绝不重开新窗口丢上下文）。
2. **文件态交接**：新派出的短命 Worker 一律从零启动（外部 CLI 必带 `--ephemeral`，严禁 `resume`），通过仓库权威文件（`status.md`、`phaseX/plan.md`、最新 `sprints/*.md`、`reviews/*.md`、`git diff`）承接全部上下文。
3. **核验资产完整性**：确认未提交工作区、本地 Docker 镜像与 `data/` 受保护 store 未受中断影响。
4. **单点记账**：更新 [status.md](status.md) 实时模型编制表，并在 [log.md](log.md) 追加一行模型切换事实（含原因，如用户指令或配额切换）。

---

## 三、双模执行协议与双向切换衔接

### 1. 模式一：`AUTONOMOUS`（多 Agent 无人值守闭环）

适用场景：目标、范围与验收门槛清晰，用户希望离手让多 Agent 完整闭环实现并双审把关。

```text
[入口判别：以 status.md 登记的入口步为准]
├── 完整 Phase / 需独立规划 ──▶ Step 1 [并行 Plan-a || Plan-b] ──▶ Step 2 [Plan-merge 定稿 plan.md，删草稿]
└── 用户已在 AGILE 拍板冻结 plan.md 合同（Skip-Plan）────────────────────────────┐
                                                                                 ▼
[实现与审查循环（N = 1, 2, ...）]
Step 3 [Impl: pX-impl-rN]                        严格按冻结 plan.md（重做加 review-r(N-1).md）实施、构建与验证
  │
  ▼
Step 4 [并行 Review: pX-rev-a-rN || pX-rev-b-rN] 各自独立按 §4 四层宪法穿透审查 ──▶ review-rN.{a,b}.md
  │
  ▼
Step 5 [仲裁 Review: pX-rev-merge-rN]            独立核验仲裁定稿 review-rN.md ──▶ 删除临时草稿
  │
  ▼
Step 6 [Coordinator 终裁]
  ├── PASS ──▶ 更新 status.md / log.md：
  │             ├── Commit Policy = MANUAL_ONLY  ──▶ 停机保留工作区，向用户完整汇报，等待明确指令
  │             └── Commit Policy = AUTO_ON_PASS ──▶ 显式 git commit + push ──▶ 按授权决定是否进下一 Phase
  └── REDO ──▶ N ≤ 2 携带确认阻塞项回 Step 3；N > 2 触发止损停机汇报
```

**无人值守强制停机护栏（命中任一条立即暂停并回报用户）**：
- 触发 **Class 2 物理/抽象分歧**（需用户拍板设计方向，严禁 Agent 自行魔改物理模型或降标）；
- 同一合同连续 **`REDO > 2` 轮**未收敛；
- 触及硬件/时间预算上限或当前模型配额耗尽；
- 合同未覆盖的新阻塞或外部环境故障。

### 2. 模式二：`AGILE`（用户主导强动态敏捷开发）

适用场景：真机探索、性能审计、根因定位、计划需要高频推翻、或用户深度参与实时决策。

```text
[微冲刺循环（S01, S02, ...）]
1. 对齐本轮短目标：用户与 Coordinator 确认 1–3 个具体问题/改动，按需当场修订 phaseX/plan.md（活体版）
2. 快速单轮执行：  按 status.md 当前 Impl 模型派生短命冲刺 Worker（pX-sNN-<tag>），复现/修复/实测并落盘 sprints/SNN-*.md
                   （纯只读排查、轻量文档或架构分析可直接由 Coordinator 快速完成）
3. 保护并复用资产：严禁清空已验证有效的 data/.../store/ 或重复做全量冷启动，尽量做到分钟级反馈
4. 人话汇报与转向：向用户用清晰直白的语言呈现事实与选项；用户可随时：
                   ├── 改计划 / 砍需求 / 开下一冲刺 S(NN+1)
                   ├── 热切换任意角色模型（改 status.md 即生效）
                   └── 拍板收口，触发「AGILE ──▶ AUTONOMOUS」交接协议进入无人值守或正式双审
```

**敏捷模式轻量审查规则**：
- 单次探索/局部小修**不强制**跑 3-Agent Plan 与 3-Agent Review，避免仪式耗时拖慢反馈；
- 但凡涉及**阶段收口验收、正式提交主线代码前、或较大跨模块重构完成后**，必须补跑独立审查（单审或双审由用户决定，阶段 `PASS` 默认双审仲裁）以守住 §4 四层宪法。

### 3. 核心：双向模式切换衔接协议（Mode Transition Protocol）

任何模式切换必须显式执行以下检查清单，确保**零信息丢失、零脏状态冲突、零过期计划误导**：

#### 方向 A：`AUTONOMOUS` ──▶ `AGILE`（用户随时接管 / 急停切敏捷）

| 步骤 | 动作 | 完成判据 |
| :--- | :--- | :--- |
| **1. 安全静默** | 停止派发新 Worker；按用户要求等当前原子步结束或立即 `swarm kill` 运行中 Worker 并检查无残留孤儿容器 | `swarm status` 无意外 `working` Worker；`store/.library.lock` 完整；无残留 `*.a.md` / `*.b.md` |
| **2. 保全现场** | 严禁回滚有效源码改动、严禁删除本地已重建镜像、严禁清空 `data/` 下已合格缓存/库 | 工作区与 `data/` 资产原样完整 |
| **3. 翻转面板** | 将 [status.md](status.md) 置为 `Mode = AGILE`，更新实时模型编制、未提交文件清单、本地镜像 Digest、受保护数据路径与待裁决项 | `status.md` 100% 反映当前硬盘真实状态 |
| **4. 计划降锁** | 在当前 `phaseX/plan.md` 顶部标注“活体修订态”及已失效/被纠偏的条款，不在正文中掩盖历史事实 | 读者一眼看出哪些旧计划条款已过时 |
| **5. 记账接续** | 在 [log.md](log.md) 记一行切换事实，用简洁自然语言向用户汇报现状，进入短冲刺循环 | 用户可直接基于清晰现状拍板下一步 |

#### 方向 B：`AGILE` ──▶ `AUTONOMOUS`（收口移交 / 放手无人值守）

| 步骤 | 动作 | 完成判据 |
| :--- | :--- | :--- |
| **1. 冻结执行合同** | 将敏捷期散落在对话与 `sprints/*.md` 中的已拍板共识，收口定稿到 `phaseX/plan.md`（注明 `合同版本 vN`、精确改动范围、明确不做项、可机审验收门禁、Class 2 停机边界与预算上限） | 无人值守 Worker 仅读 `plan.md` 即可无歧义执行，不被旧草稿或旧对话误导 |
| **2. 冻结起点基线** | 在 [status.md](status.md) 精确登记起点：当前 Git `HEAD`、已有未提交改动摘要（标明“继承保留，不得回滚”）、本地三镜像 Digest、以及必须复用的 `data/` 资产路径 | Worker 清楚自己从哪一版代码/镜像/数据出发 |
| **3. 锁定配置与入口** | 将 [status.md](status.md) 翻为 `Mode = AUTONOMOUS`，锁定本批角色模型编制、最大 REDO 上限（默认 2）、`Commit Policy`（如 `MANUAL_ONLY`）以及**入口步**（`from Plan` / `from Impl (Skip-Plan)` / `from Review`） | 配置单点清晰，无重复做 Plan 浪费 |
| **4. 清场与记账** | 确认无残留旧 Worker 与临时草稿；在 [log.md](log.md) 记一笔交接起点 | 环境干净可独立复现 |
| **5. 中立启动闭环** | 更新 `swarm title`，Coordinator 严格按中立派单原则启动多 Agent 闭环，直至达成出口门禁或触发停机护栏后停机汇报 | 全程无需人工干预，遇红线必停 |

---

## 四、关键质量守门规则（四层审查与规划宪法）

> 本节编号 `§4` 作为全窗口历史与活动阶段的统一宪法锚点永久保留。无论处于 `AUTONOMOUS` 还是 `AGILE` 模式，所有规划、实现与审查一律遵循以下四层优先级。**严禁把高/低层审查异化成“网络安全审计”**——核心永远是主线立得住、支线砍得狠、实现极干净、代码够现代优雅。

### 0. 四大核心评判维度（Plan & Review 共用，按优先级从高到低）

1. **第一层（高层概念）：顶层架构与物理/业务主线正确性**
   - 站在资深系统软件工程师 + LLM 推理/仿真领域学者视角，先立 Big Picture 再落细节：整体抽象逻辑对不对、模块边界与依赖方向是否清晰、真实端到端物理/业务主线是否成立。
   - 只审真实运行路径上的正确性与物理诚实性，不针对脱离真实调用路径的假想极端场景做过度设计。
2. **第二层（高层概念）：功能冗余性与高门槛必要性（坚决不要历史兼容）**
   - 除核心主线外，逐一追问支线、历史兼容路径、可选功能与对外接口是否真的有必要存在——必要性门槛必须拉高。
   - **Prologue 当前不做对外版本升级，不需要任何向后兼容**：旧格式、旧特例补丁（如违背 CPU/设备分离原则的临时包络壳）、旧双轨验证、单实现动态路由与多余接口一律整块删除，绝不保留兼容壳或死支线。
3. **第三层（底层实现，最易出问题的重灾区）：代码精简度与工程干净度**
   - 严查一切游离在核心抽象之外的工程噪音：多余运行时校验、防御性代码（`throw` / `raise` / `isinstance` / 逐字段类型盘查）、同仓兄弟猜忌、无效兜底链路，以及人为凭空捏造的畸形反例与负例测试。
   - **反向硬阻塞规则**：不仅“缺核心逻辑”是阻塞，**“没有实质瘦身、残留大量冗余防御/无效校验/机械样板代码、或为了迎合假想反例平添防御”本身就应判为 `Must Fix`**。
4. **第四层（底层实现）：现代代码质量、设计感与视觉呼吸感**
   - 在剥光杂乱冗余之后，审视留下的核心代码本身是否具备现代 C++23 / Python 3.11 工程美感：深模块与清晰数据建模、直白优雅的控制流、命名克制准确、零碎薄壳合深压平；
   - **排版与空行可读性**：逻辑段落之间保留充分、恰当的空行分隔，杜绝大段密不透风的代码墙；
   - **正式测试统一治理与源码树洁净（`tests/` vs `src/`）**：严禁把测试文件散落在 `src/` 生产源码目录下，严禁以临时阶段名命名测试入库。开发期一次性验证脚本跑完即删；长期维护的单元测试统一收拢于仓库根目录 `tests/`（`tests/engine/`、`tests/probes/`、`tests/python/`），按领域命名，同等遵守四层宪法。

### 1. 独立规划与防膨胀守门（`AUTONOMOUS` Step 1–2）

- **独立双案 + Top-Down First**：`pX-plan-a` 与 `pX-plan-b` 严格隔离、互不读取对方产物，各自基于实时源码按四层维度起草方案；
- **`pX-plan-merge` 仲裁淘汰四类负向膨胀**：① 防御与负例膨胀；② 假兼容与支线续命；③ 过早抽象与单实现造轮子；④ 指标绑架与局部补丁。合入定稿 `phaseX/plan.md` 后立刻删除 `plan.{a,b}.md`。

### 2. 独立审查与仲裁守门（Step 4–5）

- **四层审计结构**：审查定稿 `review-rN.md` 须包含：① 总体结论（`PASS` / `REDO`）；② 四层质量审计摘要；③ `Must Fix`（仅含真实四层阻塞，写清文件/行号、影响与最小改法）；④ `Suggestions`（非阻塞）；⑤ 验证复核与双审仲裁摘要。
- **`pX-rev-merge-rN` 直接驳回或降级**：安全审计式假想畸形输入反例、历史兼容苛求、内部兄弟猜忌防御要求、未核实臆断与细枝末节吹毛求疵。定稿后立刻删除 `review-rN.{a,b}.md`。

### 3. 中立派单、极薄壳、止损与提交红线

- **Coordinator 派单严格中立（`AUTONOMOUS` 铁律）**：向规划/审查 Worker 下发 `brief` 时，严禁夹带自身技术看法、猜测或预设结论，只传递客观角色边界、权威输入文件、基线范围与产物路径；
- **外部 CLI 极薄包装**：Wrapper 壳只执行单条 `--ephemeral` 命令，严禁二次改写长提示词或回灌巨量日志，回报 ≤6 行客观摘要；
- **止损上限**：同一合同连续 `REDO > 2` 轮或暴露物理/架构前提不成立时，立即停机回报；
- **提交与推送策略**：唯一服从 [status.md](status.md) 的 `Commit Policy`。当前 Phase 10–14 锁定为 **`MANUAL_ONLY`**——无论处于 `AUTONOMOUS` 还是 `AGILE` 模式，**任何 Worker 与 Coordinator 一律严禁自动执行 `git commit` 或 `git push`**，必须保留工作区并经用户明确指令后方可显式暂存提交（严禁 `git add -A`/`.`，严禁强推或直推 `main`，严禁触碰 `.personal/` 与 `docs/note.md`）。

---

## 五、标准操作速查

### A. 启动一次无人值守批次（`AUTONOMOUS`）
1. 核对已完成「`AGILE` ──▶ `AUTONOMOUS`」5 步交接（合同已锁、基线已记、`status.md` 编制与入口步已定）；
2. 若入口为 `from Plan`：并行派生 `pX-plan-{a,b}` → 完即 `kill` → 派生 `pX-plan-merge` 定稿 `plan.md` 并删草稿 → 完即 `kill`；若入口为 `from Impl (Skip-Plan)` 直接跳至第 3 步；
3. 按 `status.md` `Impl` 编制派生 `pX-impl-rN` 实施并自检 → 完即 `kill`；
4. 并行派生 `pX-rev-{a,b}-rN` 审查 → 完即 `kill` → 派生 `pX-rev-merge-rN` 定稿 `review-rN.md` 并删草稿 → 完即 `kill`；
5. Coordinator 核验无残留草稿并裁决：`REDO`（`N ≤ 2`）回第 3 步；`PASS` 则刷新 `status.md` 与 `log.md`，并严格按 `Commit Policy` 决定停机汇报（`MANUAL_ONLY`）或显式提交推送（`AUTO_ON_PASS`）。

### B. 执行一次敏捷短冲刺（`AGILE`）
1. 与用户对齐本轮 1–3 个具体目标与成功判据（必要时原地修订 `phaseX/plan.md` 活体版）；
2. 按 `status.md` `Impl` 编制派生单个短命 Worker `pX-sNN-<tag>`（或在纯只读/轻文档场景由 Coordinator 直接完成），复用受保护 `data/` 资产，产出 `phaseX/sprints/SNN-<topic>.md` → 完即 `kill`；
3. 更新 `status.md` 现场快照与待裁决队列，用清晰人话向用户汇报实证结果，等待用户拍板下一冲刺、热换模型或切入 `AUTONOMOUS`。
