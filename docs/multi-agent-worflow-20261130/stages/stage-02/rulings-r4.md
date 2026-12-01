# Stage 2 四轮四方联合审查终裁与极简封板令（`rulings-r4.md` — Step 3R-4 终极收口）

## 一、总裁决与两项少数派票书面终裁

依据 `#171` [`stages/stage-02/review-debate-r4.md`](./review-debate-r4.md) 四方联审报告（Batch D v4 双 `0555` `-static` AArch64 ELF、`(1,1,1,0)` 逐目标字节、真实仓库根无网冷建 `sglang-patched` `rc=0`、C++ 测试 `0.0195s–21.59ms`、CTest `5/5 1.89s–1.94s`、`self-check` `2.437s–2.461s` 及 ①③⑤⑦⑧⑨⑪ 均已 4/4 闭环），`coordinator` 做出书面终裁并下达**仅限 2 个 C++ 生产文件（约 15–25 行代码）的极小 Step 3R-4 收口令**：

1. **核准三项多数/全票 `Must Fix`（`U4-MF-01`、`U4-MF-02`、`U4-MF-03`）在 Step 3R-4 一次性定点闭合**，**严禁改动任何 Python、Docker、构建配置或共享契约文件**。
2. **三项非阻塞与两张 `1/4` 少数派票书面终裁（全部采纳 3/4 及 4/4 多数意见）**：
   - **`U4-SI-01`（串行菱形内链，4/4 非阻塞）**：维持⑤已关闭，内部串行全序链结构体化表达并入紧随其后的 **Stage 2.5(b)** 模板/粗图现代 C++23 重构。
   - **`U4-SI-02`（`support`-only 会话增量，3/4 非阻塞 vs Sol `1/4 MF`）—— 终裁：`Leave Alone / 递延`**：采纳 3/4 多数意见（正式会话路径已在同一私有事务内经 C++ `compile-templates` 生成未经字段篡改的 v2 manifest，⑥归档双向篡改回归已闭环；会话与归档发布管线的统一合并本就属于 Stage 6 `libraries/build.py` 范畴），本轮零 Python 改动。
   - **`U4-SI-03`（packing 共同见证诊断细化，3/4 非阻塞 vs Astra `1/4 MF`）—— 终裁：`Leave Alone / 递延 Stage 2.5(b)`**：采纳 3/4 多数意见（遵守 `rulings-r3.md` §一.3 既判边界，现状 `ambiguous_template` 已严格 fail-closed，避免在即将于 Stage 2.5(b) 代数重塑的 `selection.cpp` 上叠加临时见证分支）。
   - **`⑩ R3-ASTRA-06`** 维持递延 **Stage 2.5(b)**；**`⑫ J-LA-01`** 维持既有跨阶段结转。

---

## 二、Step 3R-4 唯一允许的定点变更面（`selection.cpp` + `interface.cpp` + `stage2_templates.cpp`）

**同时遵守刚落盘的 `.agents/skills/modern-code-paradigm/SKILL.md` 反疤痕纪律（从求值阶段归属根源修，不堆冗余样板）**：

1. **`U4-MF-01`（`src/engine/core/templates/selection.cpp` · 将根与映射成员 `require_copy_geometry` 归属于子守卫筛选之后并按候选隔离溢出）**：
   - 将根 `require_copy_geometry` 后置至固定/映射子调用选择完成且存在 `chosen.frame` 后、正式归并前（约 `selection.cpp:505`）；映射递归同样先完成子守卫筛选。
   - 固定与映射路径对 `/copy/operand_bytes` 的 `overflow` 按当前候选隔离记录并继续评估同族及其他根家族，仅在最终无合法赢家或存在真实歧义时按既有结构化诊断对外返回（消除被子守卫 `width<=16` 淘汰的候选 A 在读库或 `width=4` 查询时阻断合法兄弟候选 B 的回归，同时保留单候选 `width=2^60` 报 `/copy/operand_bytes` `overflow`）。
2. **`U4-MF-02`（`src/engine/core/templates/interface.cpp` · `O(|B|)` 有限闭包内过滤可判定位置守卫，未证抽象环降级 `unproven_template`）**：
   - **硬护栏**：**绝对禁止**编写通用索引 SMT 求解器、任意 `K` 展开枚举或朴素可达关系交集。
   - 在既有 `O(|B|)` 首/中/末前沿摘要内，对可直接判定的首位（`i = 0`）与后续位（`i >= 1`）`index_slot` 位置守卫作极简过滤（按原始输入索引妥善处理可跳过不发射分支）：使简单位置守卫正例（如 `i=0 -> A, i>=1 -> B`，合法序列 `AB*`，不可达 `[B,A]` 不误报确定 `cycle`）在 `K = 1/2/3` 正常通过；其余含 `index_slot` 且序列可行性未证的抽象环统一走既有 `unproven_template`；保留可达 `[A,B]` 加根反边报 `cycle` 及单分支可达不一致时的拒绝。
3. **`U4-MF-03`（`src/engine/core/templates/interface.cpp:319` · 普通 map 共享接口覆盖 `K = 0` 裸根图）**：
   - 在 `interface.cpp:319` 裸根图纳入条件补入 1 个布尔条件 `!body.empty_members_no_effects ||`，使默认 `empty_members_no_effects=false` 的普通 map 将 `K=0` 裸根图纳入接口因果一致性核验（`K=0` 与 `K>=1` 根可见因果分歧时报 `unproven_template`，一致时正常通过，显式 `empty_members_no_effects=true` 专用空接口保持原路径）。
4. **补齐 3 项 C++ 回归测试（`src/engine/tests/stage2_templates.cpp` / `stage2.py`）并生成 `build-receipt.md` v5**：
   - 无网 `prologue-modeling:ubuntu24.04` 零警告重编 `prologue` 与 `prologue_local_graphs` 双 `0555` `-static` AArch64 ELF，复核 `0 PT_INTERP / 0 DT_NEEDED`、`(1,1,1,0)` 逐目标原始嵌入字节计数、C++ 测试累计 `< 2.0 s`、5 套 CTest `5/5 < 2.0 s`、`prologue-cli self-check < 5.0 s`、openEuler 裸机 smoke 与零 `.pyc`（`0` NPU 卡秒，零 `git commit`，不触碰 `.agents/`、`stages/stage-02.5a/` 及任何禁区）。
   - 落盘 `stages/stage-02/build-receipt.md` v5 后，同时唤醒四位审查员执行 **Step 4R-4 快速销号**（仅核验本轮 2 个 C++ 文件 diff、3 项新回归与 v5 双 ELF 门槛：落盘 `review-r5-{neon,carbon,sol,astra}.md` -> `reviewer-sol` 汇总 `review-debate-r5.md` 确认 `Must Fix == 0` 后唤醒协调者立即封板 Stage 2！）。
