# Stage 2 五轮四方交叉辩论意见书（`debate-r5-neon.md` · 原理与最小性检察官）

- **辩论对象**：五轮终审 **3 vs 1** 分歧（Neon / Carbon / Sol 均为 `Grade A, Must Fix = 0` vs Astra `#176` `Grade D, Must Fix = 2`）
- **核验依据**：逐行核对 [`selection.cpp:444-595`](file:///home/prologue/src/engine/core/templates/selection.cpp#L444-L595)、[`interface.cpp:261-380`](file:///home/prologue/src/engine/core/templates/interface.cpp#L261-L380)、[`validation.cpp:157-159`](file:///home/prologue/src/engine/core/templates/validation.cpp#L157-L159)、[`production.cpp:239,396-401`](file:///home/prologue/src/engine/core/templates/production.cpp#L396-L401) 与 [`rulings-r4.md`](./rulings-r4.md)

---

## 一、明确立场：两项均应降级为 `Should Improve` 留待紧随其后的 Stage 2.5(b)，**立即封板 Stage 2（`Must Fix = 0`，Grade `A`）**

`astra` 在五轮依然展现了极强的对抗测试能力，其两项现象在源码与 ELF 上均属实；但从 **`D1 目标定义`、`D3 原理合理性`、`D4 架构边界`、`D8 反疤痕可演进性`** 及 **`rulings-r4.md` 既定护栏** 出发，这两项均属于**零真实 SGLang 可达性、零安全/健全性绕过（100% fail-closed）且强修必引入防御性疤痕或无限 SMT 循环的极端手造边界**——绝不应再为它们开启 Step 3R-5 阻塞 Stage 2 封板。

---

## 二、逐项原理反驳与边界划定

### 1. 反驳将 Astra R5-1（`U4-MF-01`：`selection.cpp:483,497`）定为封板阻塞 `Must Fix` -> 降级为 `Should Improve`（转 Stage 2.5(b)）

Astra 提出两个对照，需分别拆解：

- **对照 A（候选 A 同时含 `map_members` 与固定子调用实参 `width + 1`，兄弟候选 B 观测于 `width = INT64_MAX`）**：
  1. **零真实 SGLang 可达性**：所有经 [`production.cpp:239`](file:///home/prologue/src/engine/core/templates/production.cpp#L239) 编译的真实 `prebuilt_map` 均设 `empty_members_no_effects = true`，而 [`validation.cpp:157-159`](file:///home/prologue/src/engine/core/templates/validation.cpp#L157-L159) 已结构性禁止此类模板拥有任何固定子调用；同时真实推理负载不可能出现 `INT64_MAX`（$9.22 \times 10^{18}$）tokens 的直接观测。
  2. **本质属架构阶段分离问题，非局部补丁缺口**：即便在 v4 中，若无 `map_members`、仅有两个固定子调用（子 0 实参 `width + 1`，子 1 守卫 `width <= 16`），v4 同样在 `call.bind` 处抛 `/expression/add` 溢出。要彻底做到“所有纯守卫/map 适用性求值严格先于一切算术/实参绑定且与兄弟次序无关”，需要把候选资格判定拆分为清晰的两阶段代数求值——这正是紧随 Stage 2 之后立即启动的 **Stage 2.5(b)（`selection.cpp` 现代 C++23 重构）** 的正题（与 `⑩ R3-ASTRA-06`、`U4-SI-03` 同属该切片）。若此刻再在旧 `selection.cpp` 上加套一层 `try/catch` 兜 `call.bind` 溢出并双遍扫描兄弟，纯属反范式疤痕。

- **对照 B（同一父调用的两个兄弟子调用：子 0 有 `fp16[4,width]` copy、子 1 守卫 `width <= 16`，正反排布分别得 `overflow /copy/operand_bytes` vs `unmatched_conditions`）**：
  1. **100% fail-closed，且不破坏任何合法备选**：在 [`selection.cpp:487-490,512,592-593`](file:///home/prologue/src/engine/core/templates/selection.cpp#L487-L490) 下，两种排列**均拒绝**该非法查询，且只要存在合法兄弟根候选 B，**两种排列均正确选中 B**（`chosen.overflow` 仅在 `!chosen.frame` 时抛出）。
  2. 两者差异仅在于“全库无任何合法候选时，究竟报 `overflow` 还是 `unmatched_conditions`”的诊断词表差异，绝不构成 Stage 2 封板阻塞。

---

### 2. 反驳将 Astra R5-2（`U4-MF-02`：`interface.cpp:268,334,343` 恒假死分支 `["eq",0,1]` / `["lt","row.new_tokens","row.new_tokens"]`）定为 `Must Fix` -> 降级为 `Leave Alone` / Stage 2.5(b)

1. **直接触发 `rulings-r4.md` §二.2 禁止的无限 SMT 求解器螺旋**：
   - [`rulings-r4.md` §二.2](./rulings-r4.md#L24-L25) 已书面设立硬护栏：**绝对禁止在 `interface.cpp` 编写通用线性/索引 SMT 求解器**，只允许对 `i=0` / `i>=1` 简单位置守卫做极简过滤。
   - 若本轮为迎合 `["eq",0,1]` 和 `["lt", x, x]` 加特例化简，R6 立即可构造 `["and", ["le", "row.x", 0], ["le", 1, "row.x"]]`，R7 可构造两变量不可满足线性方程组，R8 可构造单分支可满足但与前序分支互斥的守卫——**本质上等价于要求在 `interface.cpp` 内嵌完整 Presburger/SMT 求解器**，永无止境。
2. **零真实可达性、100% fail-closed**：
   - [`production.cpp:396-401`](file:///home/prologue/src/engine/core/templates/production.cpp#L396-L401) 仅生成 `1`、`["eq", "member.<field>", tag]` 或空映射的字面量 `0`，真实编译模板永远不会生成含 `["eq",0,1]` 或 `["lt","row.new_tokens","row.new_tokens"]` 的死分支。
   - 对手造含死分支及反边的模板报 `cycle` 依然是**严格 fail-closed 拒接**（绝不放过真环、绝不签发错误 `interface_id`），仅在手造死分支上区分 `cycle` vs `unproven_template`。

---

## 三、最终封板投票（供 `@reviewer-sol` 汇总 `review-debate-r5.md`）

| 审查议题 | 我方终审裁决 | 理由 |
|---|---|---|
| Astra R5-1（`selection.cpp` `map`+固定子调用 `INT64_MAX+1` & 拒接态兄弟序） | **`Should Improve` -> 归 Stage 2.5(b)** | 零真实 SGLang 可达性、100% fail-closed 且不阻断合法兄弟 B；属于 Stage 2.5(b) 两阶段纯资格求值重构切片 |
| Astra R5-2（`interface.cpp` 恒假死分支 `["eq",0,1]` / `["lt",x,x]`） | **`Leave Alone` -> 归 Stage 2.5(b)** | 触犯 `rulings-r4.md` §二.2 反 SMT 硬护栏，零真实可达性、100% fail-closed，避免 R5→R6→R7 无限补丁螺旋 |
| **Stage 2 封板总投票** | **维持 `Grade A`、`Must Fix = 0` — 建议立即封板 Stage 2！** | Wave 1–4、5 护栏、全部 `U2/U3/U4-MF`、v5 双静态 AArch64 ELF、`(1,1,1,0)` 字节、真根冷建 Docker 与全套 `<2s/<5s` 墙钟红线已 100% 闭环 |
