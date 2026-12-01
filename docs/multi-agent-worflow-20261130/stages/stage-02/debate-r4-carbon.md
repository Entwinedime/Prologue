# Stage 2 Step 4R-3 四方交叉质证与收敛裁定书 · `reviewer-carbon`

- **审查员代号**：`reviewer-carbon`（专职视角：`D5` 逻辑与语义正确性、`D6` 代码实现质量、`D7` 非功能性质量、`D9` 验证与可信度 `L1–L8`）
- **交叉质证对象**：
  - [review-r4-neon.md](file:///home/prologue/docs/multi-agent-worflow-20261130/stages/stage-02/review-r4-neon.md)（`Grade: A`，`0 MF / 0 SI / 0 NH / 2 LA`）
  - [review-r4-carbon.md](file:///home/prologue/docs/multi-agent-worflow-20261130/stages/stage-02/review-r4-carbon.md)（`Grade: A`，`0 MF / 0 SI / 0 NH / 2 LA`）
  - [review-r4-sol.md](file:///home/prologue/docs/multi-agent-worflow-20261130/stages/stage-02/review-r4-sol.md)（`Grade: D`，`2 MF / 1 SI / 0 NH / 1 LA`）
  - [review-r4-astra.md](file:///home/prologue/docs/multi-agent-worflow-20261130/stages/stage-02/review-r4-astra.md)（`Grade: D`，`4 MF / 0 SI / 0 NH / 2 LA`）
- **裁决准绳**：[docs/review-contract.md](file:///home/prologue/docs/review-contract.md)、[rulings-r3.md](file:///home/prologue/docs/multi-agent-worflow-20261130/stages/stage-02/rulings-r3.md)、[build-receipt.md](file:///home/prologue/docs/multi-agent-worflow-20261130/stages/stage-02/build-receipt.md)（v4）及 Stage 2.5(b) 代数重构边界（严禁在内部可信路径或即将重构的选择器中堆叠防御性样板与通用求解器）。

---

## 一、合议总表与 `reviewer-carbon` 质证后定级结论

本轮交叉质证中，我在离线 `prologue-modeling:ubuntu24.04` 容器内直接链接 `/home/prologue/build/clean-stage2/src/engine/libprologue_{templates,graph,contracts}.a` 编写独立 C++23 探针，对 `reviewer-sol` 与 `reviewer-astra` 提出的全部新反例逐一实证复核：

1. **修正盲审结论，确认 2 项真实 `Must Fix`（暂缓签发 `verdict.md`）**：
   - **`U4-MF-01`（对应 `Sol-MF-2`，裁决 ④ 收口回归）**：`selection.cpp:443–444` 在固定子调用守卫（`selection.cpp:495`）判定候选可用性**之前**直接对根 `body` 调用未捕获 `DiagnosticError(ErrorCode::overflow)` 的 `require_copy_geometry`，导致已被子守卫淘汰的候选 `A` 在大参数点抛出未捕获溢出，不仅阻断合法备选候选 `B`，更在 `TemplateLibrary::read`（`validation.cpp:315` 验证 `B` 的合法观测点 `width = 2^60`）阶段直接炸毁整份模板库，连 `width = 4` 的合法查询都无法读入。这是相对 Step 3R-2 基线的真实功能回归（`Broken`）。
   - **`U4-MF-02`（归并 `Sol-MF-1` + `Astra-MF-1a / 1b`，裁决 ② 残余语义缺口，2/4 独立收敛）**：`interface.cpp:263–356` 在构造 `map_members` 根可见因果闭包时存在两处公开契约失真：（a）忽略 `index_slot` 位置守卫的可达性，对永不可发射的分支转移（如 `i==0 -> A, i>=1 -> B` 下的 `[B, A]`）以 `legal = true` 抛出确定性 `ErrorCode::cycle` 而非 `unproven_template`；（b）`interface.cpp:319` 在默认 `empty_members_no_effects == false` 时遗漏 `K = 0` 空序列根图比对，导致 `query-template(members=[])`（`selection.cpp:631`）返回声称 `in -> out` 成立的非空 `interface_id`，而 `instantiate(members=[])` 实际不发射该路径（`Broken`）。
2. **驳回 / 降级 `reviewer-astra` 其余 3 项 `Must Fix` 主张（严防防御性膨胀与推翻既判裁决）**：
   - **`Astra-MF-2`（⑤ 手写四事件串行菱形 `{H, P, Q, T}`）→ 降级为 `Should Improve`（若开 Step 3R-4 可顺手 ~6 行合入，不单独构成封板阻塞）**：`TemplateCompiler` 源图已经 `CoarseGraph::validate()` 拦截串行分叉，编译产物不可达；手写 JSON 即使通过 `serial_lanes` 亦在 `instantiate` 出口被 `CoarseGraph::validate()`（`instance.cpp:135`）fail-closed 拒绝，零错误图流出。
   - **`Astra-MF-3`（⑥ `TemplatePublication` 支持分片未二次回读）→ 驳回为 `Leave Alone`（测试替身人为制造的伪缺口）**：`astra` 自述其复现依赖“用替身承接编译和文件 I/O”，即 mock 掉了 `TemplatePublication.compile`（`templates.py:79`）。真实运行中，`observe` 在私有临时事务目录内刚刚调用原生 C++ `prologue compile-templates` 产出该 v2 manifest，并由 `write_shard`（`release.py:318–320`）原封不动按内容寻址写入 `manifests/{key}.json`。在同一次内部事务里让 C++ 5 毫秒后再重读一遍自己刚写出的字节，纯属违背窄边界原则的冗余自检样板。
   - **`Astra-MF-4`（⑦ `[0, new_tokens)` 与 `[1, new_tokens)` 缺少共同 `work` 见证报 `ambiguous_template`）→ 驳回为 `Leave Alone`（维持 `rulings-r3.md` §一.3 既判裁决，归入 Stage 2.5(b)）**：`ambiguous_template` 属于严格 fail-closed（绝不产生伪 `equivalent` 或伪 `covered`），且 `rulings-r3.md:11–12` 已明文裁定不在 Stage 2.5(b) 前往 `selection.cpp` 堆叠存在性成员求解器。

| 汇总编号 | 来源报告 | 关联裁决 | 质证后定级 | 归属与销号规模 |
|---|---|---|---|---|
| **`U4-MF-01`** | `Sol-MF-2` | ④ `R3-ASTRA-04` | **`Must Fix`**（真回归） | `selection.cpp:428–508`，约 10–14 行 |
| **`U4-MF-02`** | `Sol-MF-1` + `Astra-MF-1a/1b` | ② `R3-ASTRA-02` + `R3-MF-04` | **`Must Fix`**（2/4 收敛） | `interface.cpp:261–356`，`1b` 仅 1 行 + `1a` 约 10–15 行 |
| `C4-SI-01` | `Astra-MF-2` | ⑤ `R3-MF-03` | **`Should Improve`**（可顺手合入） | `interface.cpp:128–165`，约 6 行串行全序计数检查（或归 Stage 2.5(b)） |
| `C4-SI-02` | 四方共识 | ⑩ `R3-ASTRA-06` | **`Should Improve`（按裁决延期）** | 维持 `rulings-r3.md:15` 归 Stage 2.5(b) |
| `C4-LA-01` | `Astra-MF-3`（驳回） | ⑥ `R3-MF-02` + `R3-ASTRA-01` | **`Leave Alone`** | 内部刚经 C++ `compile-templates` 产出，零外部篡改面 |
| `C4-LA-02` | `Astra-MF-4`（驳回） | ⑦ `R3-MF-01` | **`Leave Alone`（按裁决延期）** | 维持 `rulings-r3.md:11–12` 归 Stage 2.5(b) |
| `C4-LA-03` | 四方共识 | ①③⑧⑨⑪⑫ | **`Closed` / `Carried Forward`** | 四方 4/4 零分歧确认闭合（①③⑧⑨⑪）及跨阶段结转（⑫） |

---

## 二、四方共识基线（无分歧闭合项）

1. **v4 制品身份与构建门控 4/4 一致**：
   - `build/clean-stage2/prologue`（`0555`，`6,228,704` B，SHA-256 `220d90ca559889f335363b051c61cedf9103c02d8eb8f823bcae875a3caf25da`，嵌入计数 `(1, 1)`）与 `build/clean-stage2/prologue_local_graphs`（`0555`，`4,875,912` B，SHA-256 `f9cf976dc533eab71a09e5dbeb1e818d679357dac6f21f1da3625dd9bd85db7a`，嵌入计数 `(1, 0)`）经四方独立核验完全一致；构建指纹均为 `Linux-aarch64-GNU-13.3.0-Release-44bf9dcc84bc9f7300f088a6c7af6e7e801250c8cb47b3bd877b83b6766643bc`。
2. **裁决 ①、③、⑧、⑨、⑪ 全部 4/4 `CLOSED`**：
   - **① Docker 根上下文离线无缓存冷建**：`.dockerignore` 排除 `**/.git` 与 `.personal`，`docker/images/sglang/Dockerfile` 令最终镜像直接 `FROM sglang-patched`，离线 `--network none --no-cache` 冷建实测通过（`carbon` 亦在盲审中独立实跑根上下文无缓存冷建并清零临时镜像）。
   - **③ 多跳 KV 持证中继收紧**：`bindings.cpp:127–144, 201–242` 在换入新授权前执行 `constrain()`，无坐标中继传递祖先上限。
   - **⑧ ABI 原地属性漂移快照**、**⑨ 双 PP rank 初始化回读**、**⑪ 空候选桶前校验 `admitted_members(work)`**：四方代码审计与回归复核零异议闭合。
3. **裁决 ⑩、⑫ 全部 4/4 维持既定阶段边界**。

---

## 三、争议项逐条交叉举证与定级裁量

### 3.1 `U4-MF-01`（`Sol-MF-2` · 裁决 ④ 收口回归）：**确认 `Must Fix`**

- **独立 C++ 实证结果**：
  在 `prologue-modeling:ubuntu24.04` 中构造同一 `(action="output_skip", condition={})` 下的双候选 `TemplateLibrary`：
  - 候选 `A`（`def=1`）：根含 `TensorCopy` `fp16[4, width]`，根守卫 `0 <= width`，固定子调用 `gate`（`def=0`）守卫 `width <= 16`，观测点 `{width: 4}`；
  - 候选 `B`（`def=2`）：无 `copy`，根守卫 `17 <= width`，观测点 `{width: 2^60}`。
  实跑输出：
  - `sel.select(..., {width: 4})` 返回 `def=1`；
  - `sel.select(..., {width: 2^60})` 在 [selection.cpp](file:///home/prologue/src/engine/core/templates/selection.cpp#L443-L444) 抛出 `DiagnosticError(ErrorCode::overflow, "/copy/operand_bytes", "multiplication exceeds int64")`，未能落入合法候选 `B`（`def=2`）；
  - `TemplateLibrary::read(library.document())` 在 `validate_selection()` 验证 `B` 的观测点 `{width: 2^60}` 时同样抛出未捕获 `ErrorCode::overflow`，导致**整份模板库在公开读入阶段即告失败**，连 `width = 4` 的查询与实例化均被连带阻断。
- **根因定位**：
  [selection.cpp](file:///home/prologue/src/engine/core/templates/selection.cpp#L443-L448) 将 `require_copy_geometry(body, parameters)` 放在候选收集循环中，不仅早于 [selection.cpp](file:///home/prologue/src/engine/core/templates/selection.cpp#L495) 的固定子调用递归守卫判定，而且对 `DiagnosticError(ErrorCode::overflow)` 未作候选级作用域隔离（[selection.cpp](file:///home/prologue/src/engine/core/templates/selection.cpp#L430-L436) 对 `expand_members` 内部 [selection.cpp](file:///home/prologue/src/engine/core/templates/selection.cpp#L530) 抛出的 `overflow` 同样在 `L432` 直接重抛）。
- **最小闭合建议（~12 行，零架构侵入）**：
  1. 将固定候选根部的 `require_copy_geometry(body, parameters)` 移至其全部固定子调用 `resolve(...)` 通过**之后**（即 [selection.cpp](file:///home/prologue/src/engine/core/templates/selection.cpp#L505) `!chosen.ambiguity && chosen.frame` 成立时），使任何被子守卫淘汰的候选绝不在定义域外计算根 `copy` 字节数；
  2. 对该处及 [selection.cpp](file:///home/prologue/src/engine/core/templates/selection.cpp#L430-L436) `expand_members` 抛出的 `ErrorCode::overflow`（`/copy/operand_bytes`）按候选局部捕获并记录溢出诊断：若同桶存在其他合法候选胜出（或形成歧义），则该溢出候选仅视为不可用备选而不阻断胜出者；仅当最终 `!chosen.frame && !chosen.ambiguity` 且存在因 copy 字节溢出被拒的候选时，在 `select_result` 出口重抛该结构化 `DiagnosticError(ErrorCode::overflow, "/copy/operand_bytes", ...)`。如此同时满足：单候选 `2^60` 继续报结构化 `overflow`（保留 `stage2.py:806`）、多候选备选 `B` 正常胜出、`TemplateLibrary::read` 观测验证通过。

---

### 3.2 `U4-MF-02`（`Sol-MF-1` + `Astra-MF-1a / 1b` · 裁决 ② 多成员根因果）：**确认 `Must Fix`**

- **独立 C++ 实证结果**：
  1. **不可达序列误报 `cycle`（`Sol-MF-1` + `Astra-MF-1a`）**：设 `index_slot = "i"`，分支 `0` 守卫 `["eq", "i", 0]`，分支 `1` 守卫 `["le", 1, "i"]`（任何 `K >= 1` 的合法序列恒为 `0 1*`，相邻对 `[1, 0]` 永不可达），配合根边 `out -> in`、`A.return -> out`、`in -> B.enter` 与不可达相邻边 `B.return -> A.enter`。实跑 `library.call_interface(root)` 在 [interface.cpp](file:///home/prologue/src/engine/core/templates/interface.cpp#L346) 抛出确定性 `ErrorCode::cycle`（`/causality`）。
  2. **`empty_members_no_effects == false` 漏检 `K = 0` 空序列（`Astra-MF-1b`）**：设单分支 `guard = 1`、`empty_members_no_effects = false`（[library.cpp](file:///home/prologue/src/engine/core/templates/library.cpp#L216) 默认值），无根内边，仅以 `Control` 连接 `in -> A.enter` 与 `A.return -> out`。实跑 `library.call_interface(root)` 返回 `causality.size() == 1`（含 `in -> out`），而 `K = 0` 真实空根图 `library.call_interface(root, true)` 为 `causality.size() == 0`；公开 `query-template`（[selection.cpp](file:///home/prologue/src/engine/core/templates/selection.cpp#L631)）在 `members = []` 时错误返回非空 `interface_id`。
- **最小闭合建议（避免引入通用算术/序列求解器）**：
  1. **修复 `1b`（仅 1 行，[interface.cpp](file:///home/prologue/src/engine/core/templates/interface.cpp#L319)）**：
     将 `if (no_member || branches.empty())` 改为：
     ```cpp
     if (!body.empty_members_no_effects || no_member || branches.empty())
         compare(checked(visible_reachability(successors_, visible)));
     ```
     当 `empty_members_no_effects == true` 时（`TemplateCompiler` 全部编译产物的设定，`production.cpp:238`），空序列走独立的 `empty_interface_id`（`selection.cpp:631`），不受影响；当 `empty_members_no_effects == false` 时，单一 `interface_id` 必须同时覆盖 `K = 0` 与 `K >= 1`，若 `K = 0` 根因果与 `K >= 1` 不一致则自动置 `proven = false` 并以 `ErrorCode::unproven_template` 安全拒绝。
  2. **修复 `1a`（约 10–15 行，[interface.cpp](file:///home/prologue/src/engine/core/templates/interface.cpp#L261-L356)）**：
     注意 `TemplateCompiler::lower_member_calls`（`production.cpp:397`）生成的分支守卫只可能是常量 `1` 或 `["eq", "member.<field>", tag]`（仅依赖各位置相互独立的 `member_slot`，绝不引用 `index_slot`），因此编译产物的任意非零分支序列均可通过独立构造 `members[k]` 实现。反例仅在守卫引用了 `index_slot`（或存在同位置互斥外的跨位置约束）时出现。闭合时无需写重型求解器：
     - 要么对仅含 `index_slot`/常量的守卫按位置区间（`i == 0` 首元素 vs `i >= 1` 后续元素）过滤起始 frontier 与后继转移，并对一般含 `index_slot` 复合守卫将无法直接见证可达的序列标记为 `legal = false`（使 `!full` / `!next` 降级为 `proven = false` → `ErrorCode::unproven_template`，严格符合 `sol:42` 与 `astra:63`“只对可达序列报确定 `cycle`，无法证明序列可行时返回 `unproven_template`”的共同销号标准）；
     - 同时保留既有无位置守卫时 `[A, B]` 真实成环报 `ErrorCode::cycle` 的回归（`stage2_templates.cpp:408`）。

---

### 3.3 `C4-SI-01`（`Astra-MF-2` · 裁决 ⑤ 手写四事件串行菱形 `{H, P, Q, T}`）：**降级为 `Should Improve`**

- **独立 C++ 实证结果**：
  构造单串行资源四事件 `{H=0, P=1, Q=2, T=3}` 及 `Order` 边 `0->1, 0->2, 1->3, 2->3`，实跑 `library.serial_member_lanes(frame)` 确得 `heads[0].size() == 1 && tails[0].size() == 1`（[interface.cpp](file:///home/prologue/src/engine/core/templates/interface.cpp#L161-L162)）。
- **定级降为 `Should Improve` 的依据**：
  1. **正常编译链路不可达**：`TemplateCompiler` 的输入 `CoarseGraph` 已强制通过 [graph.cpp](file:///home/prologue/src/engine/core/graph/graph.cpp#L780) 的串行全序校验，无法产出内部菱形串行定义；
  2. **实例化出口已 fail-closed**：即便喂入手写畸形模板，`instantiate` 在返回前必调 `CoarseGraph::validate()`（[instance.cpp](file:///home/prologue/src/engine/core/templates/instance.cpp#L135)）拦截，绝无非法执行图流出；
  3. **顺手收敛建议**：若因 `U4-MF-01/02` 开启 Step 3R-4，可在 `serial_lanes`（[interface.cpp](file:///home/prologue/src/engine/core/templates/interface.cpp#L141-L164)）对每个串行 `lane` 上的 $m$ 个事件复用 `visible_reachability` 检查正长度可达对数是否恰好等于 $m(m-1)/2$（若含环或不连通/分叉则不导出 `head/tail`），仅 ~6 行即可将拦截点前移至查询/展开前；若不改亦不构成独立封板阻塞，可自然归入 Stage 2.5(b) 定义边界窄校验。

---

### 3.4 `C4-LA-01`（`Astra-MF-3` · 裁决 ⑥ 支持分片回读）：**驳回 `Must Fix` → `Leave Alone`**

- **代码链路与 `D9` 验证可信度举证**：
  1. **区分外部不可信输入与内部同事务产物**：`LibraryRelease.publish`（[release.py](file:///home/prologue/src/python/prologue/host/libraries/release.py#L388)）面向归档导入（`prologue library publish`），读取的是外部磁盘上未经当前进程 C++ 编译的 JSON 清单，故必须经 C++ `sglang::read_library` 原生验真（v4 已闭合）。
  2. **`LocalLibraryIncrement` 支持分片全链路均在私有临时目录内由原生 C++ 直接生成**：
     - [increment.py](file:///home/prologue/src/python/prologue/host/libraries/increment.py#L100-L105) 先校验本地采集产物摘要等于 `self.receipt["assets"][name]`；
     - [increment.py](file:///home/prologue/src/python/prologue/host/libraries/increment.py#L123-L145) 在 `TemporaryDirectory(dir=candidate)` 内调用 `TemplatePublication.observe`；
     - [templates.py](file:///home/prologue/src/python/prologue/host/libraries/templates.py#L32-L34) 与 [templates.py](file:///home/prologue/src/python/prologue/host/libraries/templates.py#L76-L80) **当场调用原生 C++ `prologue project` 与 `prologue compile-templates`** 生成 `template`，随后 `TemplateCatalog.write_shard`（[release.py](file:///home/prologue/src/python/prologue/host/libraries/release.py#L317-L320)）**未对 `template` 作任何字段改写**，直接计算 `DigestDomain.MANIFEST` 哈希并落盘至 `manifests/{key}.json`（`sampling` 独立写往 `*-sampling.json`）。
  3. **为何 `astra` 的测试观测到“0 次原生核验”**：如 [review-r4-astra.md](file:///home/prologue/docs/multi-agent-worflow-20261130/stages/stage-02/review-r4-astra.md#L67) 原文所述，该实验“用替身承接编译和文件 I/O”，即人为把调用原生 C++ `compile-templates` 的 `TemplatePublication.compile` 换成了 Python mock！在真实系统中，该文件本就是 C++ `sglang::write_library` 在同一事务几毫秒前亲手写出的字节；为防御“单测把 `compile` mock 成假数据”而在 `publish()` 里再调一次 C++ 重读同一份刚产出的文件，属于典型的内部重复自检样板，应予 **`Leave Alone`**。

---

### 3.5 `C4-LA-02`（`Astra-MF-4` · 裁决 ⑦ 打包范围共同 `work` 见证）：**驳回 `Must Fix` → `Leave Alone`（维持 `rulings-r3.md`）**

- **既判裁决与契约边界**：
  1. [rulings-r3.md](file:///home/prologue/docs/multi-agent-worflow-20261130/stages/stage-02/rulings-r3.md#L11-L12) §一.3 已明确裁定：Stage 2 仅补齐无溢出必要容量界 `shape[0] <= member_count * row_extent`，“**无需在即将于 Stage 2.5(b) 代数重构的 `selection.cpp` 中堆叠额外复杂见证器**”。
  2. 在 `shape[0]=16, member_count=1, row_extent=32` 下，手写 `[0, new_tokens)` 与 `[1, new_tokens)` 两个同守卫候选在库校验阶段报 `ErrorCode::ambiguous_template` 属于**严格 fail-closed 拒绝**——既未放行伪 `equivalent`，亦未在查询端产生伪 `covered`，且 `TemplateCompiler` 不会在同一条件下合成此类无守卫区分的冲突偏移规则。要求在此刻为 `RowPacking` 求解跨候选联合整数 `work["members"]` 见证直接违背 `rulings-r3.md:12`，定级 **`Leave Alone`（归入 Stage 2.5(b)）**。

---

## 四、`reviewer-carbon` 终局裁定建议

- **当前封板结论**：**暂缓签发 `stages/stage-02/verdict.md`**（合议收敛 **`Must Fix = 2`**：`U4-MF-01` [④ `selection.cpp` 候选级 copy 几何时序/异常隔离回归] 与 `U4-MF-02` [② `interface.cpp` 位置守卫序列可达性与 `empty_members_no_effects=false` 的 `K=0` 根图纳入]）。
- **收口建议**：进入极窄范围的定点收口（仅改 `selection.cpp` 与 `interface.cpp` 合计约 25–30 行及对应 `stage2_templates.cpp` / `stage2.py` 回归；`C4-SI-01` 串行菱形 ~6 行可由作者视顺手程度一并折入，严禁触碰 `templates.py` 与 `RowPacking` 联合见证求解），重建静态 Release 双二进制并复验新增反例与原门控后即可封板准入 Stage 2.5(b) / Stage 3。
