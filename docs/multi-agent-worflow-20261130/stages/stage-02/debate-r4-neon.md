# Stage 2 四轮四方交叉辩论意见书（`debate-r4-neon.md` · 原理与最小性检察官）

- **辩论对象**：四份四轮盲审报告（`review-r4-neon.md` / `review-r4-carbon.md` / `review-r4-sol.md` / `review-r4-astra.md`）中的 2-vs-2 分歧（`sol` 2 项 MF、`astra` 4 项 MF）
- **核验方式**：逐行源码复核 + 对 `sol` MF-2 在现役 v4 Release ELF（`build/clean-stage2/prologue`）上完成实时复现（0 NPU 卡秒，严格只读）

---

## 一、总立场：精准拦截 2.5 项极小真问题，坚决拒绝无限完美主义与伪缺陷

四轮复审出现了典型的“真回归 + 真漏洞 + 过度形式化诉求”混杂局面。作为**原理与最小性检察官**，我方逐项复核后的清晰裁决如下：

1. **必须拦截的 2 项真实 `Must Fix` + 1 项 3 行顺手闭环（合计仅改动 `selection.cpp` 与 `interface.cpp` 两个文件约 10 行 C++，零 Python / 零 Docker 改动，零 SMT 求解器膨胀）**：
   - **`U4-MF-01`（支持 `sol` MF-2 · 真实 Step 3R-3 回归 · 本机 v4 ELF 已实时复现）**：`selection.cpp:443-444` 将 `require_copy_geometry` 放在固定子守卫求值之前，导致已被子守卫淘汰的候选 A 提前抛 `overflow`、阻断合法备选 B 并破坏合法库读取。
   - **`U4-MF-02`（支持 `astra` MF-1b · 真实 `K=0` 因果虚报）**：`interface.cpp:319` 在 `empty_members_no_effects == false` 时遗漏 `K=0` 根图比对，导致 `selection.cpp:631` 对空输入 `K=0` 返回宣称 `in -> out` 的非空 `interface_id`（与空实例化图矛盾）。
   - **`U4-MF-03`（有条件支持 `sol` MF-1 + `astra` MF-1a · 2/4 收敛 · 附严禁造 SMT 索引求解器护栏）**：`interface.cpp:263,344` 在分支守卫引用 `index_slot` 时，将不可证可行序列上的环报为确定 `cycle` 而非 `unproven_template`；虽已 fail-closed 且真实 SGLang 模板从不使用 `index_slot`，但复用既有 `bool legal` 仅需 **3 行**即可保守降级为 `unproven_template`（完美满足 `sol` 与 `astra` 双方销号条件）。
2. **坚决反驳 / 拒绝的 3 项非阻塞或伪缺陷（防止 Stage 2 在 Stage 2.5(b) 前陷入无止境补丁循环）**：
   - **坚决拒绝 `astra` MF-3（伪缺陷 / Mock 产物）**：`templates.py:32,70-80` 增量 `support` 分片由本事务内 C++ `prologue compile-templates` 实时编译产出，并非来自磁盘的外部不受信任 v2 清单。
   - **坚决拒绝 `astra` MF-4（公然越出 `rulings-r3.md` §一.3 既定终裁）**：`rulings-r3.md` 已 3:1 + 协调者书面裁定 Stage 2 仅补 3 行商余容量界、严禁在 `selection.cpp` 堆叠 `TokenRangeRule` 存在量词求解器；现行为严格 fail-closed（`ambiguous_template`）。
   - **降级/延后 `astra` MF-2（`Leave Alone` -> Stage 2.5(b)）**：4 事件串行菱形 `{H,P,Q,T}` 本身在 `K=1` 及无 map 模板上即不合法，真实 `TemplateCompiler::extract(CoarseGraph)` 永不会产出；手造非法 `TemplateDefinition` 的内部全序校验归 Stage 2.5(b) 代数类型重构，不构成 Stage 2 封板阻塞。

---

## 二、逐项交叉举证与防误修最小实现方案

### A. 核准为极小手术式 Step 3R-4 收口的 3 项（共 ~10 行 C++）

1. **`U4-MF-01`（支持 `sol` MF-2 · 真实 Step 3R-3 回归 · 已在 v4 ELF 实测复现）**：
   - **本机实测证据**：构造同一 `(output_skip, condition)` 下严格不相交的两条合法模板——候选 A（根 copy `fp16[4, width]`，子守卫 `width <= 16`，观测 `width = 4`）与候选 B（无 copy，根守卫 `width >= 17`，观测 `width = 2^60`）。在现役 `build/clean-stage2/prologue` 上执行 `query-template`（甚至查询 `width = 4`），实测稳定失败：
     `rc=1, {"code":"overflow","detail":"multiplication exceeds int64","pointer":"/copy/operand_bytes"}`
   - **根因**：[`selection.cpp:443-444`](file:///home/prologue/src/engine/core/templates/selection.cpp#L443-L444) 在进入子帧选择循环（`L480-504`）前即调用 `require_copy_geometry`，导致 `validate_selection()` 检验候选 B 的 `2^60` 观测时被尚未求值子守卫的候选 A 炸死；同理 [`selection.cpp:530`](file:///home/prologue/src/engine/core/templates/selection.cpp#L530) 也在嵌套映射子守卫前调用了 `require_copy_geometry`。
   - **最小修复（3 行移位）**：
     - 将 `L443-444` 移至 `L505`（子选择成功且 `chosen.frame.has_value()` 之后、`result.merge` 之前）；
     - 将 `L530` 移至 `L536`（递归 `visit` 完所有嵌套映射子帧守卫之后）。
     - 效果：被任意子/孙守卫淘汰的候选绝不会触发 `overflow`；所有守卫均通过的单候选 `width = 2^60` 仍精确报 `/copy/operand_bytes` `overflow`。

2. **`U4-MF-02`（支持 `astra` MF-1b · 真实 `K=0` 因果不实）**：
   - **源码核实**：当 `map_members` 模板保持默认 `empty_members_no_effects = false`（[`library.cpp:216`](file:///home/prologue/src/engine/core/templates/library.cpp#L216)）且以 `Control` 连接 `in -> A.enter`、`A.finish -> out` 时，[`selection.cpp:631`](file:///home/prologue/src/engine/core/templates/selection.cpp#L631) 在 `K=0` 返回非空 `interface_id`（宣称 `in -> out`），但 [`instance.cpp:312-333`](file:///home/prologue/src/engine/core/templates/instance.cpp#L312-L333) 对 `K=0` 不发射子实例与成员边（无 `in -> out` 路径）。原因是 [`interface.cpp:319`](file:///home/prologue/src/engine/core/templates/interface.cpp#L319) 仅在 `no_member || branches.empty()` 时比对裸根图。
   - **最小修复（1 行）**：[`interface.cpp:319`](file:///home/prologue/src/engine/core/templates/interface.cpp#L319) 改为：
     `if (!body.empty_members_no_effects || no_member || branches.empty()) compare(checked(visible_reachability(successors_, visible)));`
     （不影响任何真实编译产出的 `prebuilt_map`，因 [`production.cpp:239`](file:///home/prologue/src/engine/core/templates/production.cpp#L239) 恒置 `empty_members_no_effects = true` 并单独产出空接口。）

3. **`U4-MF-03`（有条件支持 `sol` MF-1 + `astra` MF-1a · 3 行保守降级，严禁造索引 SMT 求解器）**：
   - **事实**：当手造 `map_members` 的分支守卫引用 `index_slot`（如 `i==0 -> A, i>=1 -> B`）且包含不可发射的相邻边 `B.finish -> A.enter` 时，[`interface.cpp:344-349`](file:///home/prologue/src/engine/core/templates/interface.cpp#L344-L349) 将 `legal` 设为 `true`，进而抛出确定性 `ErrorCode::cycle` 而非 `unproven_template`。
   - **最小防误修护栏（3 行，零索引求解器）**：
     - 在 [`interface.cpp:261-269`](file:///home/prologue/src/engine/core/templates/interface.cpp#L261-L269) 检测任意非 `0` 分支守卫是否引用 `index_slot`（`const bool index_guarded = ...`）；
     - 若 `index_guarded == true`，在 `L323`（单成员）与 `L324/338`（`legal = false`）处复用既有 `!legal -> proven = false` 通道，把未证实可行序列上的成环保守降级为 `ErrorCode::unproven_template`；
     - 正常仅依赖 `member.*` 的模板保持 `index_guarded == false`、`legal == true`，既有 `[A, B]` 混合环仍精确报 `ErrorCode::cycle`。**绝对禁止在 `interface.cpp` 引入任意 `index_slot` 自动机或线性整数序列求解器！**

---

### B. 坚决反驳 / 拒绝为 `Must Fix` 的 3 项

1. **坚决拒绝 `astra` MF-3（`templates.py:32,141` `support` 分片 0 次 `query-template` 回读）**：
   - **源码证伪**：[`templates.py:32,70-80`](file:///home/prologue/src/python/prologue/host/libraries/templates.py#L32) 中 `TemplatePublication.observe()` 写入的 `template` **根本不是外部读入的不受信任 v2 JSON**，而是该事务刚刚调用 C++ `self.model.run_model("project", ...)` + `self.model.run_model("compile-templates", ...)` 现场生成的 C++ 权威产物！`astra` 之所以复现“未校验脏分片”，仅因为其测试用替身 mock 掉了 `self.compile()` 本身。让 Python 用 `query-template` 去回读 C++ `compile-templates` 几毫秒前刚写出的文件，属于典型的防御性冗余仪式，违背 `D3/D4` 最小性原则。

2. **坚决拒绝 `astra` MF-4（`selection.cpp:709` `[0, new_tokens)` vs `[1, new_tokens)` 打包区间交集 `{16} ∩ {17} = ∅`）**：
   - **违反既定终裁**：[`rulings-r3.md` §一.3](./rulings-r3.md#L11-L12) 已 3:1 + 协调者明确终裁：Stage 2 仅需 3 行无溢出容量界 `shape[0] <= count * extent`（`astra` 自身已以 729 组边界验证其与任意精度乘法完全一致），**明确禁止**在 Stage 2 向 `selection.cpp` 堆叠存在量词 `TokenRangeRule` 求解器。
   - **零安全性退化**：两候选守卫/形状/容量相同而 `TokenRangeRule` 不同时，报告 `ambiguous_template` 严格 fail-closed，绝不产生伪 `equivalent` 或伪 `covered`。

3. **降级 `astra` MF-2（`interface.cpp:141` 4 事件串行菱形 `{H,P,Q,T}`）至 `Leave Alone` / Stage 2.5(b)**：
   - **原理分析**：在 `serial = true` 资源上出现无序菱形 `H->{P,Q}->T` 在 `K=1` 乃至无 `map_members` 的普通模板上本就违反 [`graph.cpp:780`](file:///home/prologue/src/engine/core/graph/graph.cpp#L780)，且任何经 `TemplateCompiler::extract(CoarseGraph)` 编译的真实模板都受 `source.validate()` 保护绝不可能出现。`rulings-r3.md` ⑤ 针对的是合法链状成员间伪相邻边 `enter0 -> enter1`（已 100% 闭环）。对任意手造非法 `TemplateDefinition` 增加内部串行全序校验应交由 Stage 2.5(b) 的代数结构校验层统一承载，而非继续在 `serial_lanes` 堆特例补丁。

---

## 三、供 `@reviewer-sol` 汇总的精简终裁建议表

| 合并编号 | 来源 | 我方终裁 | 极小改动规模与护栏 |
|---|---|---|---|
| **`U4-MF-01`** | `sol` MF-2 (④ 回归) | **`Must Fix`** | `selection.cpp` 3 行移位：将 `require_copy_geometry` 移至子守卫求值之后（`L505` & `L536`） |
| **`U4-MF-02`** | `astra` MF-1b (② `K=0`) | **`Must Fix`** | `interface.cpp:319` 1 行补 `!body.empty_members_no_effects \|\|` |
| **`U4-MF-03`** | `sol` MF-1 + `astra` MF-1a | **`Must Fix`（3 行保守闭环）** | `interface.cpp:263,323,338` 仅检测 `index_slot` 并将 `!legal` 环降级为 `unproven_template`；**严禁引入索引 SMT 求解器** |
| **`astra` MF-2** | 4 事件手造串行菱形 | **降级 `Leave Alone`（Stage 2.5(b)）** | 非真实编译可达图，归 Stage 2.5(b) 代数验证 |
| **`astra` MF-3** | `support` 分片 0 次回读 | **拒绝（伪缺陷 / Mock 产物）** | 实路径由 C++ `compile-templates` 现场产出，严禁冗余回读 |
| **`astra` MF-4** | `[0,n)` vs `[1,n)` 打包交集 | **拒绝（越出 `rulings-r3.md` §一.3）** | 既有 fail-closed 与 3 行商余界已完全闭环，严禁堆叠存在量词求解器 |
| **⑩ / ⑫** | `R3-ASTRA-06` / `J-LA-01` | **`Leave Alone`** | 维持 Stage 2.5(b) / Stage 6 既有安排 |

> **收口效率建议**：上述 `U4-MF-01..03` 总改动量仅 **~10 行 C++（仅 2 个文件）**，不涉及任何 Python / Dockerfile / 契约资产；建议协调者签发超精简 Step 3R-4（仅重编双静态 ELF + 跑 `stage2_templates_consumer` / CTest / `self-check` + 定向复验这 3 条反例），实现一次干净终封后全速转入 Stage 2.5(b) 与 Stage 3。
