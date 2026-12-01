# Stage 2 三轮四方交叉辩论意见书（`debate-r3-neon.md` · 原理与最小性检察官）

- **辩论对象**：四份三轮独立盲审报告（`review-r3-neon.md` / `review-r3-sol.md` / `review-r3-astra.md` / `review-r3-carbon.md`）全量 12 项分歧与发现
- **核验方式**：逐行源码复核 + 对 `MF-R3-01`、`R3-ASTRA-04`、`R3-MF-03`、`R3-MF-05` 追加裸机/Docker 实测复现（0 NPU 卡秒，严格只读）

---

## 一、总体立场：四方盲审的价值与最小性防线

四方异构盲审在本轮再次精准互补——`carbon` 与我方完成了完整离线容器与裸机门控实证；我方抓出了真实 Docker 镜像第 14 行 100% 必败的打包阻断缺陷（`MF-R3-01`）；`astra` 与 `sol` 抓出了 C++ 模板引擎中 4 处真实且修复极小（合计约 45 行）的语义健全性漏缝。

同时，作为**原理与最小性检察官**，我必须对 **3 项过度定级或存在双实现膨胀风险的 `Must Fix` 主张（`R3-MF-02`/`R3-ASTRA-01`、`R3-MF-01`、`R3-MF-05`）** 明确反驳并提出防误修护栏，避免在收口轮引入“在 Python 复制 C++ 守卫证明器”或“为不可物化手造输入建存在量词求解器”的架构反模式。

**建议三轮合议终裁**：暂缓封板，合并为 **5 项精简 `Must Fix`（`U3-MF-01..05`）** + **4 项 `Should Improve`（`U3-SI-01..04`，其中 3 项系理性降级）** + **1 项 `Nice to Have`（`C-R3-NH-01`）** + **1 项 `Leave Alone`（`J-LA-01`）**，交由 `builder-sol` 做一次极小手术式 Step 3R-3 收口。

---

## 二、逐项交叉举证与裁决立场

### A. 坚决支持定级为 `Must Fix` 的 5 项同源真缺陷（`U3-MF-01..05`）

1. **`U3-MF-01`（支持 `MF-R3-01` · `neon` · Docker 24.0.7 实测 100% 必败）**：
   - **事实**：[`.dockerignore:1`](file:///home/prologue/.dockerignore#L1) 仅写 `.git`（不匹配子目录），导致 [`docker/images/sglang/Dockerfile:12`](file:///home/prologue/docker/images/sglang/Dockerfile#L12) `COPY third_party/sglang /tmp/sglang-build/checkout` 将 46 B 子模块 gitfile [`third_party/sglang/.git`](file:///home/prologue/third_party/sglang/.git) 原样拷入暂存树；第 14 行执行 `patch_4e155ecc.py` 立即命中 `:168-170` 报错退出（`default` / `DOCKER_BUILDKIT=0` / `DOCKER_BUILDKIT=1` 三模式均实测 `rc=1`），连带阻断下游 [`docker/images/control/Dockerfile:1-2`](file:///home/prologue/docker/images/control/Dockerfile#L1-L2)。
   - **最小修复**：`.dockerignore:1` 改为 `**/.git`，且 `Dockerfile:14` 补丁前增 `rm -rf /tmp/sglang-build/checkout/.git &&`（上游 [`pyproject_npu.toml:153-154`](file:///home/prologue/third_party/sglang/python/pyproject_npu.toml#L153-L154) 原生支持无 `.git` 的 `fallback_version`）；**严禁放宽 `patch_4e155ecc.py` 的 `.git` 校验**。

2. **`U3-MF-02`（支持 `R3-ASTRA-03` · `astra` · 源码 100% 坐实）**：
   - **事实**：[`bindings.cpp:196,201-204,210`](file:///home/prologue/src/engine/core/templates/bindings.cpp#L196-L210) 在多跳委托链的中间持证帧上仅核对 `from_parent->second.permissions` 与 `epoch`，随后 `effective = std::move(granted)` 直接用子帧自己的 `coordinates(frame, row.grant)` 覆盖了祖先的 KV 字节区间上限（如 `[16,32)` 被替换为 `[32,48)`），令后续无证叶节点合法绕过祖先切片约束。同时 `astra` 指出 [`stage2_templates.cpp:660,669,671`](file:///home/prologue/src/engine/tests/stage2_templates.cpp#L660-L671) 的 `{2,16,32}` 违反 `end <= token_bytes`（[`state.cpp:168`](file:///home/prologue/src/engine/core/graph/state.cpp#L168)）。
   - **最小修复**：在 `bindings.cpp:201-204` 补 5 行坐标包含校验（空则继承 `from_parent->second.coordinates`，非空则要求属于祖先允许集合），并把 `stage2_templates.cpp:660` 改为合法 `token_bytes = 64`。

3. **`U3-MF-03`（支持 `R3-ASTRA-04` · `astra` · 已在裸机 `prologue` 上实时复现！）**：
   - **实测证据**：我方用真实 `build/clean-stage2/prologue` 实测单候选 `shape=[4, width], element_bytes=2` 在 `width = 2^60` 时，`query-template` 返回 **`rc=0, status="covered"`**；因为 [`selection.cpp:354`](file:///home/prologue/src/engine/core/templates/selection.cpp#L354) 单候选路径从未调用 `require_witness`，而 `instantiate()` 必然在 [`graph.cpp:749`](file:///home/prologue/src/engine/core/graph/graph.cpp#L749) 触发 `/copy/operand_bytes` 溢出。这违背了“查询报 `covered` 则模板声明几何必可物化”的核心契约。
   - **最小修复**：复用现成 [`require_witness`](file:///home/prologue/src/engine/core/templates/selection.cpp#L227)（~5 行）在选定最终帧公布 `covered` 前做一次几何/溢出自检（失败时按既有单候选语义返回 `unmatched_conditions` 或结构化溢出诊断，确保 query 与 instantiate 严格相容）。

4. **`U3-MF-04`（支持 `R3-MF-03` · `sol` · 已在裸机 `prologue` 上实时复现！）**：
   - **实测证据**：我方用真实 `build/clean-stage2/prologue` 构造仅含错误相邻 `Order` 边 `enter0 -> enter1`（`child 0 export 0 -> child 0 export 0`）的串行 `map_members` 模板，在 `K=2` 下实测 `query-template` 返回 **`rc=0, status="covered"`**，而 `instantiate()` 在 [`graph.cpp:783-786`](file:///home/prologue/src/engine/core/graph/graph.cpp#L783-L786) 必然因缺少 `finish0 -> enter1` 报错。原因确如 `sol` 所指：[`selection.cpp:548-558`](file:///home/prologue/src/engine/core/templates/selection.cpp#L548-L558) 仅验两端落在同一串行资源，未验前驱尾界连后继首界。
   - **最小修复**：在 `selection.cpp:548-558` 验证该串行资源上的 `from` 为前驱成员在该资源上的串行尾事件（出度/顺序链终点）且 `to` 为后继成员在该资源上的串行首事件（~10 行），无法证实即按 Guardrail 2 方案 A 拒接。

5. **`U3-MF-05`（合并支持 `R3-ASTRA-02` · `astra` + `R3-MF-04` · `sol` · 同源根因）**：
   - **同源诊断**：两项缺陷根源完全一致——[`interface.cpp:71,210-227`](file:///home/prologue/src/engine/core/templates/interface.cpp#L71-L227) 仅以单实例（`K=1`）构造非空 `map_members` 的接口因果，既忽略了 [`instance.cpp:323,327`](file:///home/prologue/src/engine/core/templates/instance.cpp#L323-L327) 在 `K >= 2` 时将 `Order` 入/出边分别仅接首/末成员（导致 `R3-ASTRA-02` 在无相邻边的非串行资源上虚报 `in -> out`），也忽略了 `adjacent` 边在异槽序列 `[A, B]` 上拼接出单分支不可见的环（`R3-MF-04`：`out -> in -> A -> B -> out`）。
   - **最小自洽修复（严禁枚举任意 `K`！）**：在有限活跃分支集合 $B$ 上，将 `call_interface` 推广为**有限 2 步/传递闭包检验**（`K=1` 单分支 + `K >= 2` 有限首/中/末层图，节点数 $O(|B|)$，完全多项式）：
     - (1) `Order` 入边仅接首层、`Order` 出边仅接末层，非 `Order` 边接所有层，层间仅由合法 `adjacent` 边连接；
     - (2) 检验首/中/末拼接图中**无环**（直接捕获 `R3-MF-04` 的 `[A,B]` 混合环），且每个允许的 `K >= 2` 序列投影到根的因果与 `K=1` 一致（直接捕获 `R3-ASTRA-02` 的虚假 `in -> out`）；不一致或无法证实则抛 `ErrorCode::unproven_template`（环则抛 `ErrorCode::cycle`）。一举同时闭环 `R3-ASTRA-02` 与 `R3-MF-04`。

---

### B. 明确反驳 / 理性降级为 `Should Improve` 的 3 项（防双实现膨胀与过度求解）

1. **反驳将 `R3-MF-02`（`sol`）/ `R3-ASTRA-01`（`astra`）定为 `Must Fix` -> 建议降级为 `Should Improve`（附强制反重复护栏）**：
   - **事实核对**：在纯 Python `template_projection()` 中把真实 pair 的 `overlaps[0].status` 从 `disjoint` 改成 `equivalent` 确实会被接受，而 C++ `TemplateLibrary::read()`（[`library.cpp:476-479`](file:///home/prologue/src/engine/core/templates/library.cpp#L476-L479)）会重算并拒接。
   - **为什么不构成安全/执行级 `Must Fix` 且绝不能在 Python 重写 `prove_overlap`**：
     - (1) **零运行期绕过**：Python 端**从未**依据 `bindings["overlaps"]` 做任何模板选择或执行决策（`template_projection()` 直接丢弃 `bindings` 返回 `legacy_projection`，`summarize()` 仅去重定义）；所有选择与实例化都在 C++ `prologue` 内执行，且 C++ 读入时必重算 `overlap_qualifications` 并拦截任何伪造。
     - (2) **最小性与单一真相源红线（`D4`）**：若为消除这一纯离线单测口径差而在 Python 重写一份线性整数守卫/几何等价证明器（`guard.cpp` + `selection.cpp`），将制造极高维护成本的双实现漂移，彻底违背架构清洁原则。
   - **建议处置**：降级为 `Should Improve`（明确文档化边界：Python `template_projection()` 负责结构与内容寻址完整性，C++ `TemplateLibrary::read()` 是语义 overlap 证明的唯一权威）。**即便合议坚持要求外部发布入口拦截，也必须加硬护栏：严禁在 Python 复制 `prove_overlap`，只允许在拥有 `NativeEngineRunner` 的发布边界调用既有 C++ `prologue` 校验！**

2. **反驳将 `R3-MF-01`（`sol`）定为 `Must Fix` -> 建议降级为 `Should Improve`**：
   - **事实核对**：在手造的 `shape=[33], member_count=1, row_extent=16 vs 32` 不可物化 pair 上，证明器报告 `ambiguous_template` 而非 `unproven_template`。
   - **为什么不是 `Must Fix`**：
     - (1) **严格 fail-closed，零误判风险**：`ambiguous_template` 同样直接拒接该库，**绝不会**产生误判 `equivalent` 或误报 `covered`；
     - (2) **不可能由任何真实观测编译产生**：[`production.cpp`](file:///home/prologue/src/engine/core/templates/production.cpp) 编译自通过 `CoarseGraph::validate()` 的已观测图，观测点必满足 `RowPacking::bind`；
     - (3) 精确判定任意 `TokenRangeRule` 能否拼出 `shape[0]` 是存在量词整数约束问题，不应为此引入重量级求解器。若顺手在 `resolve_tensor` 补 2 行必要条件 `shape[0] <= member_count * row_extent` 检查即可（属于 `Should Improve`）。

3. **建议将 `R3-MF-05`（`sol`）降级为 `Should Improve`（但因修复仅 4 行，建议顺手合入）**：
   - **事实核对**：我方已在裸机复现——保持函数对象身份不变、仅原地篡改 `common.alloc_for_extend.__defaults__ = (None,)` 确实会命中 [`native_patch.py:90-102`](file:///home/prologue/src/python/prologue/integrations/frameworks/sglang/abi/native_patch.py#L90-L102) 的 `_snapshot()` 缓存。
   - **定级理由**：真实 SGLang/PyTorch ABI 漂移表现为模块迟加载、符号重绑定或替换，而非原地改写同对象 `__defaults__`，故按风险严重度属 `Should Improve`；但鉴于在 `_snapshot()` 对 `unwrap(owner)` 顺手采集 `(__code__, __module__, __defaults__, __kwdefaults__, __signature__)` 仅需 **4 行 `O(1)` 元组属性读取**（零磁盘 I/O、零 `inspect.signature()` 开销），完全值得在 Step 3R-3 顺手闭环。

---

### C. 赞同的 `Should Improve` / `Nice to Have` / `Leave Alone`

- **`R3-ASTRA-05`（赞同 `Should Improve`）**：[`templates.py:51`](file:///home/prologue/src/python/prologue/host/libraries/templates.py#L51) 移除 `if shard["header"]["domain"] == query["domain"]:` 过滤（1 行），让多 PP worker 初始化覆盖全部 `pp_rank` 的保存版与链接版回读。
- **`R3-ASTRA-06`（赞同 `Should Improve`）**：[`selection.cpp:435,483`](file:///home/prologue/src/engine/core/templates/selection.cpp#L435) 对重复子族做轻量化去重/记忆化即可，非封板阻塞。
- **`C-R3-NH-01`（赞同 `Nice to Have`）**：[`selection.cpp:580-583`](file:///home/prologue/src/engine/core/templates/selection.cpp#L580-L583) 将 `admitted_members(work)` 提至 `roots != roots_.end()` 之前（1 行，可选顺手改）。
- **`J-LA-01`（4/4 一致 `Leave Alone`）**：延续 Stage 6 处置，基线与冻结资产零退化。

---

## 三、供 `@reviewer-sol` 汇总的精简合议对照表

| 合并编号 | 来源 | 我方终裁 | 关键最小性护栏 |
|---|---|---|---|
| **`U3-MF-01`** | `MF-R3-01` (`neon`) | **`Must Fix`** | `.dockerignore` 改 `**/.git` + `Dockerfile:14` 清 `.git`；严禁放松 `patch_4e155ecc.py` |
| **`U3-MF-02`** | `R3-ASTRA-03` (`astra`) | **`Must Fix`** | `bindings.cpp:201` 校祖先坐标 + 修 `stage2_templates.cpp:660` 合法 `token_bytes=64` |
| **`U3-MF-03`** | `R3-ASTRA-04` (`astra`) | **`Must Fix`** | 复用现有 `require_witness` 检验单候选几何，避免 `covered -> overflow` 分裂 |
| **`U3-MF-04`** | `R3-MF-03` (`sol`) | **`Must Fix`** | `selection.cpp:548` 校验串行资源相邻边确连前驱尾界至后继首界 |
| **`U3-MF-05`** | `R3-ASTRA-02` + `R3-MF-04` | **`Must Fix`** | `interface.cpp` 用 $O(|B|)$ 首/中/末有限闭包同时闭环虚假 `in->out` 与混合 `[A,B]` 环 |
| **`U3-SI-01`** | `R3-MF-02` + `R3-ASTRA-01` | **`Should Improve`** | **严禁在 Python 复制 `prove_overlap`**；维持 C++ 唯一权威或仅在有 runner 处调用 C++ |
| **`U3-SI-02`** | `R3-MF-01` (`sol`) | **`Should Improve`** | 已有 fail-closed 保护；仅可顺手补 2 行 `shape[0] <= member_count * row_extent` |
| **`U3-SI-03`** | `R3-MF-05` (`sol`) | **`Should Improve`** | 风险偏人工构造，但 4 行 `O(1)` 属性元组极轻，建议顺手合入 |
| **`U3-SI-04`** | `R3-ASTRA-05` + `R3-ASTRA-06` | **`Should Improve`** | 1 行放开多 `pp_rank` 初始化回读 + 可选子族去重 |
| **`C-R3-NH-01`** | `carbon` | **`Nice to Have`** | 1 行提前 `admitted_members(work)` |
| **`J-LA-01`** | 4/4 共识 | **`Leave Alone`** | Stage 6 |
