# Stage 2 Step 4R-4 五轮聚焦交叉质证与封板裁定书 · `reviewer-carbon`

- **审查员代号**：`reviewer-carbon`（专职视角：`D5` 逻辑与语义正确性、`D6` 代码实现质量、`D7` 非功能性质量、`D9` 验证与可信度 `L1–L8`）
- **交叉质证对象**：
  - [review-r5-neon.md](file:///home/prologue/docs/multi-agent-worflow-20261130/stages/stage-02/review-r5-neon.md)（`Grade: A`，`Must Fix = 0`，批准封板）
  - [review-r5-carbon.md](file:///home/prologue/docs/multi-agent-worflow-20261130/stages/stage-02/review-r5-carbon.md)（`Grade: A`，`Must Fix = 0`，批准封板）
  - [review-r5-sol.md](file:///home/prologue/docs/multi-agent-worflow-20261130/stages/stage-02/review-r5-sol.md)（`Grade: A`，`Must Fix = 0`，批准封板）
  - [review-r5-astra.md](file:///home/prologue/docs/multi-agent-worflow-20261130/stages/stage-02/review-r5-astra.md)（`Grade: D`，`Must Fix = 2`：`Astra-R5-1` 于 `selection.cpp:483,497`，`Astra-R5-2` 于 `interface.cpp:268,334,343`）
- **裁决准绳**：[docs/review-contract.md](file:///home/prologue/docs/review-contract.md)、[rulings-r4.md](file:///home/prologue/docs/multi-agent-worflow-20261130/stages/stage-02/rulings-r4.md) 与刚生效的 [.agents/skills/modern-code-paradigm/SKILL.md](file:///home/prologue/.agents/skills/modern-code-paradigm/SKILL.md)（特别是 **Law 1/2/4** 与 **§4 反防御性疤痕纪律**）。

---

## 一、合议总裁定：**维持 `Grade: A`（`Must Fix == 0`），立即封板 Stage 2**

四方对 Step 3R-4 的变更面隔离（仅 `selection.cpp` +22/-15、`interface.cpp` +45/-23、`stage2_templates.cpp` +144）、v5 双 `0555` 静态 AArch64 ELF、`(1, 1, 1, 0)` 逐目标嵌入字节、全套离线构建/CTest/`self-check`/裸机 smoke 门控以及 `U4-MF-03` 闭合已达成 **4/4 全票一致**；`neon`、`carbon`、`sol` 三方独立给出 **`Grade: A`（`Must Fix = 0`）**。

针对 `reviewer-astra` 在 [review-r5-astra.md](file:///home/prologue/docs/multi-agent-worflow-20261130/stages/stage-02/review-r5-astra.md#L26-L49) 提出的 2 项合成边缘反例，经逐行核对 `selection.cpp`、`interface.cpp`、`production.cpp` 与 `modern-code-paradigm`，我的质证结论明确如下：

- **两项反例在现象上属实，但按审查契约、`rulings-r4.md` 硬护栏与 `modern-code-paradigm` §4 均属于典型的 `Fragile -> Should Improve`（全数归入紧随其后立即启动的 Stage 2.5(b) 代数重构），绝不构成阻断 Stage 2 封板的 `Must Fix`**。
- 若为迁就这两类手工合成反例而在 Stage 2 强开 Step 3R-5，在 `selection.cpp` 内继续挪动 `try/catch` 顺序或在 `interface.cpp` 内堆叠局部代数恒假式模式匹配，将**直接违反 `.agents/skills/modern-code-paradigm/SKILL.md` §4 反疤痕纪律与 `rulings-r4.md:24` 反求解器硬护栏**，且所有局部补丁都将在下一步 Stage 2.5(b) 中被整体替换。

| 争议条目 | `astra` 评级 | `carbon` 质证裁定 | 处置路径 |
|---|---|---|---|
| **`Astra-R5-1`** · 固定子调用实参 `width + 1` 在 `INT64_MAX` 先于 `map_members` 守卫抛溢出及兄弟子调用求值序依赖 | `Must Fix` | **驳回阻塞 → `Should Improve`（归 Stage 2.5(b)）** | 在 Stage 2.5(b) 实施 `modern-code-paradigm` **Law 4** 非异常候选求值格（`Disqualified` 支配同候选 `Overflow`）一次性根治 |
| **`Astra-R5-2`** · 向合法位置守卫追加非字面量恒假分支 `["eq",0,1]` / `["lt",x,x]` 触发 `cycle` | `Must Fix` | **驳回阻塞 → `Should Improve`（归 Stage 2.5(b)）** | 遵守 `rulings-r4.md:24` 硬护栏不在 `interface.cpp` 叠求解器；在 Stage 2.5(b) **Law 1/2** `MapMembers::read` 窄边界统一做常量/区间规范化 |

---

## 二、逐项技术质证与根因归属论证

### 2.1 对 `Astra-R5-1`（`selection.cpp:483, 497, 535` 求值序与异常通道冲突）的质证

1. **为什么局部调整求值顺序是永无止境的“打地鼠”循环**：
   - `Astra-R5-1a` 指出：当手写根候选 `A` **同时**含 `map_members`（守卫 `row.new_tokens == 1`）与固定子调用（实参表达式 `width + 1`），且兄弟候选 `B` 的观测点恰为 `(width = INT64_MAX, new_tokens = 2)` 时，v5 先执行 [selection.cpp](file:///home/prologue/src/engine/core/templates/selection.cpp#L483) 的 `call.bind` 触发 `/expression/add` 溢出，早于 `L497` 的 `expand_members`。
   - 然而反过来，在 **v4 原顺序**（先跑 `expand_members` 再跑固定子调用）下，只需将对偶例子翻转为“`A` 的映射子调用实参含 `row.new_tokens + 1`、固定子调用含守卫 `flag == 0`，而 `B` 观测 `(flag = 1, new_tokens = INT64_MAX)`”，v4 同样会在固定子守卫淘汰 `A` 之前先在 `expand_members`（`selection.cpp:550`）抛出 `/expression/add` 溢出！同理，同一父节点下两个固定子调用（即使早在 v1–v4 无 `copy` 时，子 0 实参 `width + 1` vs 子 1 守卫 `width <= 16`）也一直存在左到右短路抛异常顺序。
2. **真实生产路径不可达，且 `U4-MF-01` 裁决要求已 100% 满足**：
   - `TemplateCompiler`（[production.cpp](file:///home/prologue/src/engine/core/templates/production.cpp)）从真实执行图提取的调用实参是观测到的作用域参数与成员字段投影，不会在同一候选上合成“`INT64_MAX` 越界算术实参 + 靠另一分支守卫淘汰”的畸形组合；
   - [rulings-r4.md](file:///home/prologue/docs/multi-agent-worflow-20261130/stages/stage-02/rulings-r4.md#L20-L22) 对 `U4-MF-01` 要求的全部场景（根与映射 `/copy/operand_bytes` 后置至子守卫后、同族/跨族合法回退、单候选 `2^60` 保全 `/copy/operand_bytes`）均已严密闭环。
3. **唯一正确的根治归属是紧随其后的 Stage 2.5(b)（`modern-code-paradigm` Law 4 & §4）**：
   - 正如 [.agents/skills/modern-code-paradigm/SKILL.md](file:///home/prologue/.agents/skills/modern-code-paradigm/SKILL.md#L59-L60) **Law 4** 所指出的，此类顺序依赖的总根源是用 `throw DiagnosticError` + `try/catch` 充当算术与候选筛选控制流。
   - 在紧接着启动的 **Stage 2.5(b)** 重构 `selection.cpp` 时，将单候选求值结果建模为非抛异常的代数半格（候选内部全子树求值中，任何守卫/参数不匹配的 `Disqualified` 严格支配算术或 copy 的 `Overflow(Diagnostic)`，无视固定/映射及兄弟子调用顺序；跨候选归并时，`Matched` / `Ambiguous` 支配 `Overflow`），即可零疤痕一次性消除全部顺序敏感性，绝不应在此时再往 `selection.cpp` 塞入两遍预扫或更大的 `try/catch` 块。

---

### 2.2 对 `Astra-R5-2`（`interface.cpp:268, 334, 343` 手写非字面量恒假分支 `["eq",0,1]` / `["lt",x,x]`）的质证

1. **直接触碰 `rulings-r4.md:24` 的反求解器硬护栏**：
   - `Astra-R5-2` 在已通过的 `i==0 -> A, i>=1 -> B` 模板上人为追加一条非字面量 `0` 的恒假死分支（如 `["eq", 0, 1]` 或 `["lt", "row.new_tokens", "row.new_tokens"]`）。
   - 一旦要求 `interface.cpp` 判定一般 `row.*` 守卫表达式是否“对所有输入恒为假”（从 `0 == 1` 到 `x < x`，再到 `x <= 3 && 4 <= x`、`x + 1 < x` 乃至跨分支蕴含覆盖），在数学上即等价于要求**线性整数算术（Presburger / SMT）可满足性求解器**——而这正是 [rulings-r4.md](file:///home/prologue/docs/multi-agent-worflow-20261130/stages/stage-02/rulings-r4.md#L24) 明令**绝对禁止**的越界膨胀！
2. **真实编译产物不可达，且代数归属清晰位于 Stage 2.5(b) Zone 1 边界**：
   - `TemplateCompiler::lower_member_calls`（[production.cpp](file:///home/prologue/src/engine/core/templates/production.cpp#L397)）仅对真实观测到的成员分支发射常量 `1` 或 `["eq", "member.<field>", tag]`，绝不会生成 `["eq", 0, 1]` 或 `["lt", x, x]` 死分支；
   - 按 [.agents/skills/modern-code-paradigm/SKILL.md](file:///home/prologue/.agents/skills/modern-code-paradigm/SKILL.md#L50-L55) **Law 1 & Law 2**，`interface.cpp`（Zone 2 核心算法）本就不应直接检视原始 `StructuredValue` JSON 守卫树；在 **Stage 2.5(b)** 将 `MapMembers` 收口为窄边界（Zone 1 `MapMembers::read`）强类型分区结构并复用 `guard.cpp` 常量/区间规范化折叠死分支后，该问题在构造期即自然消失。

---

## 三、`reviewer-carbon` 最终封板表决

- **最终定级**：**`Grade: A`（`Must Fix == 0`）**
- **封板意见**：**全票/多数条件均已成熟，强烈建议立即签发 `stages/stage-02/verdict.md` 正式封板 Stage 2**，并将 `Astra-R5-1`（候选求值非异常半格化，对应 `modern-code-paradigm` Law 4）与 `Astra-R5-2`（`MapMembers` Zone 1 守卫规范化与强类型位置分区，对应 Law 1/2）作为清晰的设计输入并入紧随其后的 **Stage 2.5(b)**！
