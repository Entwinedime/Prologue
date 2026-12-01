# 多智能体对抗重构工作流宪章（Charter — 短命零残留三方异构架构）

## 一、定位与权威基准

本目录（`docs/multi-agent-worflow-20261130/`）是 `refactor/clean-architecture` 分支上全仓去过拟合与现代编码范式重构的**唯一活动工作流目录**。原 `docs/windows/` 与历史 `data/` 全量封存冻结，不再写入新进度。

所有规划、编码与对抗审查智能体均严格受 [项目深度质量审查契约](../review-contract.md)、工作区英文编码范式技能 [`.agents/skills/modern-code-paradigm/SKILL.md`](../../.agents/skills/modern-code-paradigm/SKILL.md) 以及全局工程技能路由手册 [`docs/engineering-skills.md`](../engineering-skills.md)（按任务性质按需激活 `codebase-design`、`ponytail`、`modern-cpp`、`python-dev`、`modern-python`、`property-based-testing`、`writing-plans`、`systematic-debugging`、`verification-before-completion`，严禁强制全量同时加载）约束。

---

## 二、三方异构 + 隔离构建编制与短命模型绑定（无常驻保活、无 Astra 席位）

自 Stage 2.5(b) 起，工作流永久撤销全部 `astra` 席位，固定为 **1 权威总控 + 三方异构规划/审查庭（`neon` + `carbon` + `sol`）+ 1 隔离构建师（`builder-sol`）**，并**彻底取消跨轮/跨阶段常驻保活 Agent**，全面采用**按轮即用即毁（Use-and-Destroy）短命新会话**架构：

| 逻辑角色（按轮派生短命代号，如 `*-25b` / `*-r1`） | 角色职责 | AGY 侧绑定模型 | 底层执行引擎与工作区约束 |
| :--- | :--- | :--- | :--- |
| **`coordinator`** | **权威总控 Agent**：掌控阶段路线、直接落盘共享任务书（`brief-*.md` / `rulings-rN.md`）、主持三方收敛、签发 `spec.md` / `verdict.md` 并执行阶段 `git commit` | 当前主对话模型 | 全局调度与阶段提交裁决权；**每个新 Stage（自 Stage 3 起）另开全新主对话启动** |
| **`planner-neon-*`** | **架构规划师（Neon）**：负责 `D1–D4` 全局抽象一致性、最小性裁剪与跨层解耦设计 | `gemini-4-neon-xhigh` | **严格只读**（输出 `plan-neon.md` / `critique-by-neon.md`，本阶段规划毕即销毁） |
| **`planner-carbon-*`** | **系统架构规划师（Carbon）**：负责跨阶段不变量、边界完备性与演进平衡 | `gemini-4-carbon-high` | **严格只读**（输出 `plan-carbon.md` / `critique-by-carbon.md`，本阶段规划毕即销毁） |
| **`planner-sol-*`** | **工程规划师（Sol · 极薄 Wrapper）**：薄壳调用一次性无盘 Codex 规划 C++23 / Python 实现路径、签名与调用链 | **`gemini-4-hydrogen-low`**（`flash_lite` 最低档） | 薄壳调用 `codex exec --ephemeral -s read-only -m gpt-6.2-sol -c model_reasoning_effort=xhigh`（**严格只读**，完即销毁） |
| **`builder-sol-*`** | **隔离构建师（Sol · 极薄 Wrapper）**：唯一代码修改者；薄壳调用一次性无盘 Codex 按 `spec.md` / `rulings-rN.md` 完成实现、编译与确定性自检 | **`gemini-4-hydrogen-low`**（`flash_lite` 最低档） | 薄壳调用 `codex exec --ephemeral --dangerously-bypass-approvals-and-sandbox -m gpt-6.2-sol -c model_reasoning_effort=xhigh`（严禁自行 `git commit`/`push`，每轮构建毕即销毁） |
| **`reviewer-neon-*`** | **原理与范式检察官（Neon）**：全量穿透审查 `D1–D4`、`D8` 与 `modern-code-paradigm` 反防御疤痕纯度，支持独立复跑构建与测试 | `gemini-4-neon-xhigh` | **严格只读源码**（输出 `review-rN-neon.md` / `debate-rN-neon.md`，每轮审毕即销毁） |
| **`reviewer-carbon-*`** | **语义健全度与验证检察官（Carbon）**：全量穿透审查 `D5–D7`、`D9`，支持独立复跑离线构建、冷建与容器/裸机实测 | `gemini-4-carbon-high` | **严格只读源码**（输出 `review-rN-carbon.md` / `debate-rN-carbon.md`，每轮审毕即销毁） |
| **`reviewer-sol-*`** | **代码穿透检察官兼合议主笔（Sol · 极薄 Wrapper）**：薄壳调用一次性无盘 Codex 逐行穿透审查 C++23 / Python 并汇总三方合议 | **`gemini-4-hydrogen-low`**（`flash_lite` 最低档） | 薄壳调用 `codex exec --ephemeral --dangerously-bypass-approvals-and-sandbox -m gpt-6.2-sol -c model_reasoning_effort=xhigh`（只读仓库源码，允许运行只读构建/容器复验，每轮审毕即销毁） |
| **`monitor-*`（按需）** | **无人值守防停摆巡检员**：**非无人值守期间直接 `swarm kill` 不保留**；仅在长时无人值守运行时按需挂载 | **`gemini-4-hydrogen-low`**（`flash_lite` 最低档） | **严格只读**，阶段暂停或结束时立即销毁并清理会话 |

---

## 三、质量零缩水与会话零残留执行规程

### 3.1 完整保留的四大硬核质量机制（严禁缩水）
1. **三方异构会审 + 物理隔离构建**：坚持三方独立盲规/盲审（`neon` + `carbon` + `sol`）+ 三方交叉质询/举证辩论 + 独立 `builder-sol` 构建，严禁自己审自己写的代码。
2. **完整多轮全量深度审查**：**绝不搞“仅增量审 diff”**；允许并鼓励三位审查员在任意轮次（含 R2+）继续通读全量相关代码、深挖结构病灶并开新坑。
3. **不设文档篇幅硬上限**：规划书、审查报告与辩论书以说清证据链与反例为准，不设人为字数/行数上限。
4. **独立全量实测复验权**：三位审查员完整保留独立复跑全量离线构建、容器测试、Docker 冷建与裸机烟测的权力。
5. **九大全局工程 Skill 全量回溯赋能（含 Stage 2.5 已产出的范式与代码）**：`engineering-skills.md` 所列 9 项全局 Skill 不仅约束 Stage 3–6，还必须在 **Stage 2.5(c)** 中对 **Stage 2.5(a) 已产出的 `.agents/skills/modern-code-paradigm/`（升级至 `v2.0`）与 `docs/review-contract.md`** 以及 **Stage 2.5(b) 重构的全部 Stage 1/2 C++23 & Python 代码与测试**执行回溯式深审与实质性改进（深模块合并、`ponytail` 去过度工程化裁剪、`modern-cpp`/`python-dev` 惯用法提纯、零依赖代数属性测试补强）。

### 3.2 短命生命周期、极薄 Wrapper 与会话零残留铁律
1. **AGY Worker 用完即毁 + 子会话彻底删除**：
   - 每次规划阶段、每次构建轮次、每轮审查与辩论一结束，`coordinator` 立即对已完成本轮任务的 worker 执行 `swarm kill`，并紧接调用 `ConversationService/DeleteConversation`（严格限定 `parentConversationId == $ANTIGRAVITY_CONVERSATION_ID`）彻底删除该子会话，确保 AGY 可恢复会话列表零残留；下一轮重新 `swarm add` 干净短命 worker。
2. **AGY 主对话连续推进与按需换新**：
   - 依用户最新授权，当前主对话按短命即毁 worker 规程连续无人值守推进 **Stage 2.5(b) → Stage 2.5(c) → Stage 3 → Stage 4 → Stage 5 → Stage 6**（每阶段独立 `git commit` 且每轮销毁清理全部子会话），在完成 **Stage 6 封板提交后、进入 Stage 7 真机采集前停下汇报**（后续或中途亦支持随时按 Stage 另开新主对话）。
3. **Codex 全面禁用 `resume` 并强制 `--ephemeral` 无盘运行**：
   - 彻底禁止 `codex exec resume` 与 `/tmp/prologue-codex/*.session_id` 状态文件；所有跨轮上下文一律通过仓库权威文件（`global-blueprint.md`、`spec.md`、`rulings-rN.md`、`build-receipt.md` 及 `git` 状态）传递。
   - 每次调用一律执行全新 `/root/.local/bin/codex exec --ephemeral ...`（已实测本地 Codex `v0.172.0` 原生支持 `--ephemeral` 不落盘会话）；万一未来版本不支持 `--ephemeral`，wrapper 必须在拿到输出后立即从 `$CODEX_HOME` 定向清除本次 session ID 的 rollout 与 SQLite 记录。
4. **Codex Wrapper 极薄化（零二次改写、零大文件回读）**：
   - `coordinator` 直接将共享任务书落盘（如 `stages/stage-XX/brief-*.md` 或 `rulings-rN.md`）；
   - AGY 侧 `*-sol-*` wrapper **严禁**自己在 AGY 上下文重写长 prompt，**严禁**将 Codex 产出的大 Markdown 用 `read_file` 读回 AGY 上下文；
   - Wrapper 仅执行单条薄壳命令调用 `codex exec --ephemeral ... -o <目标归档路径>`，核验退出码为 `0` 且目标文件非空（最多 `head -n 15` 扫标题/结论与 `wc -l`），在留言板发出 **3 行简短回执**（输出路径 + 行数/字节数 + 一句话结论摘要）后等待被 `kill`。

---

## 四、单阶段五步对抗闭环协议（三方异构版）

1. **权威下发命题（`mandate.md` / `brief-*.md`）**：`coordinator` 直接落盘本阶段共享任务书。
2. **三方独立盲规 → 三方交叉对抗质询 → 权威核准契约（`spec.md`）**：
   - 派生短命 `planner-{neon,carbon,sol}-*` 盲出 `plan-{neon,carbon,sol}.md` -> 互审输出 `critique-by-{neon,carbon,sol}.md` -> 立即销毁三名规划 worker 并清理子会话 -> `coordinator` 仲裁签发 `spec.md`。
3. **短命隔离构建与确定性自检（`build-receipt.md`）**：
   - 派生短命极薄 `builder-sol-*`（`gemini-4-hydrogen-low` + `codex exec --ephemeral`）按 `spec.md` / `rulings-rN.md` 实现并登记 `build-receipt.md` -> 发 3 行回执 -> 立即销毁 `builder-sol-*` 并清理子会话。
4. **三方独立全量盲审 → 举证交叉辩论 → 联合合议报告（`review-debate*.md`）**：
   - 派生短命 `reviewer-{neon,carbon,sol}-*` 独立全量审查并实测输出 `review-rN-{neon,carbon,sol}.md` -> 交叉辩论输出 `debate-rN-{neon,carbon,sol}.md` -> 由 `reviewer-sol-*` 经一次性 `codex exec --ephemeral` 整合输出 `review-debate*.md` -> 立即销毁三名审查 worker 并清理子会话。
5. **权威终裁与阶段封板（`verdict.md`）**：
   - 若 `Must Fix > 0`：`coordinator` 落盘 `rulings-rN.md`，派生全新短命 `builder-sol-*` 与下一轮 `reviewer-*-*` 迭代直至 `Must Fix == 0`；
   - 达成 **`Must Fix == 0`** 后，由 `coordinator` 落盘 `verdict.md`、更新 `status.md` 并执行本地 `git commit`（绝不执行 `git push`）。

---

## 五、不可逾越的禁区与硬件红线

1. **禁区保护**：严禁读取或修改 `.personal/`、`docs/note.md`；`docs/windows/`、`third_party/sglang` 工作树与历史 `data/` 保持冻结。
2. **纯 CPU 阶段红线**：Stage 0 至 Stage 6（含 Stage 2.5）全程消耗 **`0` NPU 卡秒**，在进入 Stage 7 真机采集前必须暂停向用户确认。
3. **零个人会话误伤铁律**：任何会话清理脚本必须严格按当前工作流精确产生的子会话 ID / `exec` session ID 定向删除，严禁触碰任何用户个人 AGY 对话或 VSCode Codex 会话。
