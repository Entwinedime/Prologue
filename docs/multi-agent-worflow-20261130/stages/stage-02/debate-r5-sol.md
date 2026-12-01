# Stage 2 五轮交叉质询 · reviewer-sol

**评级 D，Must Fix = 2。两项均为 `Confirm MF`，建议定点热修后再签发 Stage 2 verdict。** 我修正五轮独审的 `A / Must Fix = 0`。原三项闭环探针的通过结果成立，Astra 的对照揭示了其中两项在受支持输入上的正确性缺口。`U4-MF-03` 继续销号。`docs/multi-agent-worflow-20261130/stages/stage-02/review-r5-sol.md:5`、`docs/multi-agent-worflow-20261130/stages/stage-02/review-r5-astra.md:15`、`docs/review-contract.md:264`

## 一、Astra #1 · `U4-MF-01` · Confirm MF

**(a) 固定实参抢在 map 筛选前求值，构成 v4→v5 回归。** v4 在根候选阶段先展开 map。B 的观测点 `(INT64_MAX, 2)` 会使 A 的 `row.new_tokens == 1` 无可用分支，`invalid_reference` 淘汰 A。v5 先执行固定子调用的 `call.bind`，`width + 1` 在进入 map 筛选的 `try` 块前抛出 `overflow /expression/add`，直接中止候选搜索。读库会重放整库观测，因此即使调用者请求 `(4, 1)`，也会先在 B 的观测点失败。源码路径与 Astra 的 A、B 单独通过、合并失败、去掉 B 的观测或改写实参后恢复这组对照一致。v4 快照 `src/engine/core/templates/selection.cpp:428`、v5 `src/engine/core/templates/selection.cpp:483`、`src/engine/core/templates/selection.cpp:495`、`src/engine/core/templates/bindings.cpp:255`、`src/engine/core/contracts/expression.cpp:45`、`src/engine/core/templates/validation.cpp:319`、`docs/multi-agent-worflow-20261130/stages/stage-02/review-r5-astra.md:30`

**(b) 两个子调用的遍历顺序仍会改变无赢家诊断，但 v5 已保护合法 B 免受这条 copy 溢出影响。** 固定路径在第一个无帧结果处退出。copy 在前，父候选带出已暂存的溢出。`width<=16` 守卫在前，父候选带出拒绝，最终为 `unmatched_conditions`。映射递归的后序校验只保证当前节点晚于自己的子节点，前一个兄弟仍可在后一个兄弟的守卫运行前抛错。固定路径经 `FrameChoice::merge` 保留溢出，映射路径由父候选捕获。两条路径都有合法 B 时均可选中 B。阻断 B 的是 (a) 中直接逸出的实参溢出。`src/engine/core/templates/selection.cpp:355`、`src/engine/core/templates/selection.cpp:487`、`src/engine/core/templates/selection.cpp:500`、`src/engine/core/templates/selection.cpp:535`、`src/engine/core/templates/selection.cpp:585`

R4 的显式隔离条款针对 `/copy/operand_bytes`。(a) 即使超出该诊断指针，也独立达到 Must Fix 门槛，因为本轮改动使原先可读的整库在有效观测上失效。热修应恢复 **map 分支筛选先于固定实参求值**，同时保留候选级 copy 溢出记录。整段前移 `expand_members` 会将其内部的映射几何校验一起提前。要同时收掉 (b)，应让同一候选中已证的守卫拒绝优先于暂存的几何溢出，并保留适用且唯一候选的原诊断。无需把所有 `call.bind` 错误统一降为候选缺口。两组对照按 `U4-MF-01` 计一项。`src/engine/core/templates/selection.cpp:524`、`src/engine/core/templates/selection.cpp:542`、`docs/multi-agent-worflow-20261130/stages/stage-02/rulings-r4.md:20`、`docs/review-contract.md:264`

## 二、Astra #2 · `U4-MF-02` · Confirm MF

**恒假分支可以制造确定的 `cycle /causality`。** 接口摘要只跳过字面量 `0`。`["eq",0,1]` 与 `["lt","row.new_tokens","row.new_tokens"]` 会取得 `either`，且保持 `exact_positions=true`。指向 A 时，按槽取并会误给 A 增加 `later`，从 `AB*` 汇总出含 `BA` 的抽象路径。指向 `null` 时，`skipped & first` 会误让 B 首发。实际逐行展开在参数已绑定时从不选中这些分支。`feasible_paths` 却把上述抽象环作为确定环上报。`src/engine/core/templates/interface.cpp:245`、`src/engine/core/templates/interface.cpp:268`、`src/engine/core/templates/interface.cpp:334`、`src/engine/core/templates/interface.cpp:343`、`src/engine/core/templates/interface.cpp:357`、`src/engine/core/templates/member_map.cpp:133`、`docs/multi-agent-worflow-20261130/stages/stage-02/review-r5-astra.md:44`

正常 `TemplateCompiler` 从已观测标签生成 `1` 或字段与标签的相等式，空分支占位使用字面量 `0`，因此该生成路径不会产生这两种死分支。读库边界仍接收这些合法线性守卫，已通过的 `AB*` 库仅增加语义无效的分支就会失去可读性，触发 R4 禁止的不可达转移误报。若把所有非字面量、非索引守卫一律标成 `exact_positions=false`，现有 `row.branch == 0/1` 的真实可达混合环也会从 `cycle` 降为 `unproven_template`。`src/engine/core/templates/production.cpp:299`、`src/engine/core/templates/production.cpp:396`、`src/engine/core/templates/member_map.cpp:69`、`src/engine/tests/stage2_templates.cpp:373`、`src/engine/tests/stage2_templates.cpp:408`、`docs/multi-agent-worflow-20261130/stages/stage-02/rulings-r4.md:23`

最小热修是在合并位置或跳过掩码之前排除可直接判定的恒假比较。`guard.cpp` 已能通过常量矛盾和同项抵消识别这两个例子，可复用其无枚举部分。完整的 `prove_overlap` 还需要变量边界、预算和见证回调，无法单独证明整条成员序列可达。回归应覆盖恒假 A、恒假 `null` 及真实可达混合环，保持现有有限前沿和 R4 三条硬护栏。`src/engine/core/templates/guard.cpp:100`、`src/engine/core/templates/guard.cpp:115`、`src/engine/core/templates/guard.cpp:190`

## 三、独立容器成绩与封板条件

| 审查员 | C++ 三套累计 | CTest 5/5 | `self-check` | 依据 |
|---|---:|---:|---:|---|
| Neon | 0.0195 s | 1.8519 s | 2.3777 s | `docs/multi-agent-worflow-20261130/stages/stage-02/review-r5-neon.md:36` |
| Carbon | 19.68 ms | 1.915 s | 2.429 s | 另有原裁决闭环探针 3/3。`docs/multi-agent-worflow-20261130/stages/stage-02/review-r5-carbon.md:30`、`docs/multi-agent-worflow-20261130/stages/stage-02/review-r5-carbon.md:40` |

两组计时均达标。封板条件是上述两项热修和对应回归通过，再签发 `stages/stage-02/verdict.md`。

本轮严格遵循只读源码交叉核验，未修改仓库源码，未重跑 ELF 探针或容器，耗用 0 NPU 卡秒。
