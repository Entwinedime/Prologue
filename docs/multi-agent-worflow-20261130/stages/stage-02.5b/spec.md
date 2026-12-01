# Stage 2.5(b) 权威架构重塑设计规格书（`spec.md` — 基于 `modern-code-paradigm` v1.0）

## 一、总控仲裁综述与封板基线

经三方异构规划庭独立设计与交叉质询（[`plan-neon.md`](./plan-neon.md)、[`plan-carbon.md`](./plan-carbon.md)、[`plan-sol.md`](./plan-sol.md) 及 [`critique-by-neon.md`](./critique-by-neon.md)、[`critique-by-carbon.md`](./critique-by-carbon.md)、[`critique-by-sol.md`](./critique-by-sol.md)；早期已落盘的 `plan-astra.md` 仅作历史参考，全部 `astra` 席位已永久撤销），`coordinator` 现整合最优代数设计并裁决全部 20 项潜藏陷阱，签发 **Stage 2.5(b) 唯一权威实施规格书**。

- **重塑起点基线**：`HEAD = 1c49106`（Stage 2 功能基线封板于 `b6fe7cc` v5：双 `0555` `-static` AArch64 ELF `prologue` `6,230,008 B` / `prologue_local_graphs` `4,943,120 B`，逐目标嵌入计数 `(1, 1, 1, 0)`，C++ 测试 `0.021 s`，5 套并行 CTest `1.929 s` [距 `< 2.0 s` 红线余量 `71 ms`]，`self-check` `2.464 s`）。
- **强制遵循范式**：[`.agents/skills/modern-code-paradigm/SKILL.md`](../../../../.agents/skills/modern-code-paradigm/SKILL.md) 及其三份参考规范与 [`docs/review-contract.md`](../../../review-contract.md) §3.3。
- **冻结不可变红线**：`src/shared/cost_families.json`（`521 B`，SHA-256 `671453e4faad5240c268606666fd61295527c3386cf5cf0165b8c94900298199`）与 `third_party/sglang`（`4e155ecc31af486c2878af4943a41c8378f69525`）严禁任何字节改动。

---

## 二、九大核心技术仲裁决议（100% 消除跨层与语义陷阱）

### 1. Python `>= 3.11` 原子底线对齐与双腿烟测（`Slice 0`）
- 原子同步更新根 `pyproject.toml:8,30`（`requires-python = ">=3.11"`，Ruff `target-version = "py311"`）、`docker/images/sglang/pyproject.toml:8`、`src/engine/CMakeLists.txt:134`（`find_package(Python3 3.11 REQUIRED COMPONENTS Interpreter)`）以及 `README.md:7` 版本说明。
- **双腿验证分离**：openEuler 22.03 裸机（`glibc 2.34`）仅执行零依赖 `-static` C++ ELF 烟测（`prologue`、`prologue_local_graphs`）；Python CLI、打包元数据、入口点与 5 套 CTest 统一在受支持的 `Python 3.11.15`（SGLang/Control/Collector）与 `Python 3.12.3`（Modeling/Host）解释器上实测记录。

### 2. C++23 边界原语、借用生命周期防线与窄消费侧兼容桥（`Slice 0 & Slice 3`）
- **GCC 13.3 严禁清单与头文件审计加固**：严禁 `<print>`/`std::println`、`std::ranges::to`、`std::flat_map`、range `std::format`、`deducing this`，以及在任何 cleanroom 头文件中 `#include <format>`；升级 `src/engine/tests/header_audit.cmake` 开启 `-Werror` 并逐行匹配 `-H` 轨迹末段 `/(format|print)$`（防多行漏检与子串误报）。
- **C++23 核心原语（`src/engine/core/contracts/`）**：
  - 提供单遍 `collect_vector`、唯一 RFC 6901 `append_json_pointer`、`Overloaded`、保持既有算术语义（含 `floor_div`/`mod` 负除数、`INT64_MIN / -1` 与零除检查，严禁擅改表达式语法或错误指针 `/repeat_count`、`/work_ns`、`/expression/divisor`、`/copy/operand_bytes`）的无异常受检算术函数（返回 `Result<std::int64_t>`）。
  - **`JsonCursor`**：删除 `JsonCursor(const StructuredValue&&, ...) = delete`（含 `const` 右值！），仅暴露返回 `Result` 的字段/元素读取器（禁抛异常 `.child()`），区分父节点非 object 与可选键缺席，同时保留 `const` 游标链式调用人体工学。
  - **私有构造 `Id<Tag, Rep>` + `IndexedTable<Key, T>`**：显式处理空表（禁 `rows.size() - 1` 无符号下溢！），在窄化转换前校验 `std::in_range<Rep>`，私有构造仅由所属表签发；所有返回借用视图/引用的容器（`JsonDocument`、`IndexedTable`、`EventAdjacency`、`SelectionIndex::build`）删除右值借用重载（`const && = delete`），并在调用侧严禁 `Factory::make(...)->borrow()` 临时 `expected` 悬垂写法！
- **Cleanroom 零异常与消费侧窄桥（`core/legacy/result_bridge.hpp`）**：
  - `src/engine/core/{contracts,graph,templates}`（含易漏的 `sha256.cpp`、`contracts/serving.cpp`）与 `src/engine/adapters/`（含 `registry.{hpp,cpp}` 6 个函数指针与 `DefinitionLoader` 回调）全面迁移至 `Result<T>`，彻底实现 **`0` `throw` / `0` `try-catch`**！
  - 将 `DiagnosticError`、`TemplateGap` 异常包装与 `unwrap_or_throw` 隔离在**仅消费侧（`serving/`、`performance/`、`tools/`）可包含**的 `core/legacy/result_bridge.hpp`；在 `core/serving/sglang_session.cpp` 内用极薄局部 `ActionGraphs` 适配器包装 cleanroom `sglang::NativeActionGraphs`（使 `core/serving/session.cpp` 等无需大改）；**严格保留 `tools/local_graphs.cpp` 逐 action 行级错误输出语义**（首条坏 action 写行级 `error`、次条好 action 正常产图并输出 `local_summary`、`rc=1`，严禁粗暴 `or_throw` 中止整批！）以及 `WorkerBindings::bind` 剥离 `expert_traffic` 后的合格 work 投影语义（消除原地 `.erase` 变异，改为构造式投影）。

### 3. 两层交换候选求值半格 —— 彻底根治 `R5-SPLIT-01`（`01a` / `01b`）（`Slice 2`）
- **必选内层合取（Intra-Candidate $\otimes$）**：`Disqualified > Fault > Matched(viable_child_alternatives)`：
  - **严禁提前提升子竞争歧义**：若父候选 A 的一个必选孩子有 2 个可行实现，而另一必选孩子/根 copy 溢出或被拒，A 的完整可行实现数为 `2 × 0 = 0`，绝不得误报子歧义盖掉合法兄弟候选 B！
  - **部分实参绑定继续判定（Partial-Bind Disqualification）**：当固定子或映射后代调用存在部分实参算术溢出（如 `x = width + 1` 溢出、但 `y = 0` 成功绑定）时，暂存该算术 `Fault`，继续校验 `state_input` 与仅依赖已成功绑定实参/常量的子守卫合取项；一旦任一可求值守卫/状态条件为假，该子调用即归约为确定 `Disqualified`，吸收其自身算术 `Fault`！
  - **映射分支双命中独立传播**：`MapMembers` 单行命中两条真守卫属于已证实的公开模板自身歧义（`ambiguous_template /map_members/body`），必须独立传播，严禁降格为可被其他候选吸收的普通 `CandidateFault`；单行 1 真 + 1 故障或 0 真 + 故障保持未决故障语义。
- **跨候选备选析取（Inter-Candidate $\oplus$）**：对全部完整可行候选按 realization 分组：$\ge 2$ 类报 `ambiguous_template /selection`；唯一类取最小 `frame_address` 代表；`0` 可行类但存在 `Fault` 时按规范最小元组 `(error_name(code), pointer, detail, stable_site_key)` 确定性选出原始 `Diagnostic`（彻底消除双故障兄弟换序漂移！）；全为 `Disqualified` 时按先比较同路径最高原因等级、再判同等级 `competing_calls` 的**结合律归约**生成完整 `TemplateGap`。

### 4. Zone 1 `MapMembers` 单次编译、原像保全与位置证明掩码 —— 彻底根治 `R5-SPLIT-02`（`02a` / `02b`）（`Slice 1`）
- **单次 AST 编译 + 原像双用途保全**：`MapMembers::parse` 在 Zone 1 一次性编译所有分支守卫、结果 `Expression` AST 与归约器索引（`expand()` 运行期 `Expression::read` 次数严格为 **`0`**，完整返回含结果列与空归约单位元的 `MemberExpansion`），同时保留不可变 `MapWirePreimage` 专供 **(a)** `MapMembers::document()` 无损写线（100% 保全 `DigestDomain::definition` SHA-256，防止 `add(x,0)` 被归一化改写摘要）与 **(b)** 既有 `same_realization` 比较（保持同 AST 但不同原 map 声明的两个模板仍可区分！）。
- **声明槽 vs. 可达槽分离 & 前缀洞精确区分**：
  - `declared_child_slots()` 包含全部声明分支（含死分支，用于结构引用校验与固定子排除）；
  - 仅用于 `interface.cpp` 有限前沿证明的 `PositionMask` 在守卫合法性校验通过后折叠闭合常量算术/比较（`0`、`eq(0,1)`、`lt(5,2)`）与无故障线性自反比较（`lt(x,x)` $\to$ 空掩码，`eq(x,x)` $\to$ 全掩码），使恒假发射与恒假 `child_slot=null` 跳过分支均不进入前沿摘要；
  - **精确区分 `i >= 1` 与 `i >= 2` 前缀洞**：`i = 0 -> A, i >= 2 -> B` 因 `i = 1` 无分支承接，前缀无法抵达 B，严禁误报 `[A, B]` 确定 `cycle`！
  - **运行期求值不变**：死分支证明仅裁剪接口前沿掩码，`expand()` 运行期仍按原顺序求值已编译 `Expression` AST，确保 `and(0, eq(row.missing, 0))` 缺字段或 `le(add(x,1), x)` 在 `INT64_MAX` 处的运行期溢出不被静默抹除。

### 5. 语义投影分立与三项历史结转彻底收口（`U4-SI-01`、`U4-SI-03`、`⑩ R3-ASTRA-06`）（`Slice 1 & Slice 2`）
- **严禁混用 `FamilyKey` 与 `RealizationKey`**：在全仓清除全部 45 处 `.local_document()` / `.members().erase(...)` 时，必须严格保持 `FamilyKey`（保留 `constants`、`rebinding`，按条件投影 `state` 与动态 `required` peers）与 `RealizationKey`（仅剔除 `guard`、`definition`、`rebinding`、`constants` 四项，完整保留局部 `state`、`communication`、映射原型与 `MapWirePreimage`）语义分立，逐字段单因子变异对拍！
- **`U4-SI-01`（串行通道全序链证明）**：在冻结拓扑（含同步迁移 `cpu_messages.cpp` 构造路径）及 `interface.cpp` 上共用基于去重 CSR `EventAdjacency` 的串行通道核验：拓扑序下同通道相邻事件必须存在直接同通道 `Order`/work 边，**且**计费 work 必须在紧邻下一事件处结束（`work_finish[order[k]] == order[k+1]`），兼顾跨成员 `tail -> head`（拒绝四事件菱形与跨中间事件未切分 work，接受含冗余传递边的合法链）。
- **`U4-SI-03`（Packing 共同具体见证）**：`prove_overlap` 报确定 `ambiguous_template /guard` 前，必须在同一具体 `WitnessInput{parameters, work}`（含满足 `TokenRangeRule` 要求的非空唯一成员 `id`）上同时通过双侧 `RowPacking::bind` 与范围求值且产生不同实现；`{16}` vs `{17}` 无共同见证时返回 `unproven_template`（保持 4,096 对 / 128 点预算）。
- **`⑩ R3-ASTRA-06`（单请求有界 `resolve` 记忆化）**：在单次查询/选择请求内对递归 **`resolve(...)`**（而非仅 `same_realization`）建立同时受**条目数上限与保留字节上限**约束的缓存，键包含 `(合格子族与调用契约身份, 有效绑定参数, 有序成员切片与活动输入名)`，缓存路径无关相对结果并在命中时重绑当前 caller 路径与 `frame_address`，通过开关缓存逐字段全等对拍 + 深度重复子族未命中计数验证。

### 6. 端点与重复次数和类型（`Slice 1 & Slice 2`）
- `TemplateReference` 升级为 `std::variant<LocalEventRef, ImportedSlotRef, ChildExportRef>`（`{event, child: null, imported: true}` 合法映射为 `ImportedSlotRef`，Zone 1 拒绝 `child != null && imported`；保持 `{event, child, imported}` 写线及映射子槽边角色校验）。
- 模板侧保持 `FixedRepeat | SymbolicRepeat`（Zone 1 拒绝同时声明 `repeat_count` 与 `repeat`，即使 `repeat_count == 1`），实例图侧采用正整数 `PositiveRepeat`。保持既有 `PortUse` 四枚举与等待流语义不变。

### 7. Python 3.11+ `schema.py`、SGLang 8 项历史指针与 `< 2.0 s` 性能护栏（`Slice 0 & Slice 4`）
- **严守 `common/io.py` 单遍快速路径**：保持 `common/io.py` 的 `decode_json` 与 `canonical_utf8` 单遍快路径不被拖慢（守护 `1.929 s < 2.0 s` 的 `71 ms` CTest 裕度！）；公共 `ErrorCode(str, Enum)` 保持既有 `str(...)` 行为不变，新增闭合线格式枚举使用 `StrEnum`。
- **`prologue/common/schema.py`**：`@functools.cache` 编译期校验全 MRO 均含 `__slots__` **且**无 `"__dict__"` 槽或实例字典描述符、`frozen=True`、全部 `f.init` 字段 `kw_only=True`（过滤 `init=False`；内部非 wire 小结构体如 3 字段 `HookSpec` 保持既有位置构造兼容）；缺席默认值字段不传入构造参数以保证 `default_factory` 仅执行一次；精确标量类型（拒 `bool` 冒充 `int`）+ 有符号 `int64` `OVERFLOW`；重复集合/表项报第二个元素下标 `CONFLICT`；仅在出错分支惰性拼接 RFC 6901 指针；提供显式确定性 `to_wire` 编码器（禁止无序 `frozenset -> list` 随哈希种子漂移！）。
- **SGLang 契约双端对齐**：仅在 `sglang_contract.{py,cpp}` 契约出口保留 `tests/stage2.py:545–564` 锁定的 **8 个历史聚合字段指针映射**（含多故障首报一致）及契约专属路径感知词法错误定位；修复 `common/observation.py` 中字面量、嵌套项、父常量与调用绑定的布尔混入整数漏洞；`host/runtime/native.py` 校验 `--version-json` 必填四字段并在未固定精确收据时保留附加字段兼容。

### 8. 提交感知发布恢复（`store.py`）与稳定 `PipelineSlot` 逆序卸载（`native_callbacks.py`）（`Slice 4 & Slice 5`）
- **`host/libraries/release.py` & `store.py`**：以 `parse_as` 冻结 `slots` 模型取代 `release.py` 的裸 `dict` 校验与宽泛 `except (KeyError, IndexError, AttributeError, TypeError)`，保持 C++ `sglang::read_library` 为唯一 overlap 语义权威；`store.py` journal schema 要求 `base: str | None`（兼容首次发布 `base: null`），在持有 `.library.lock` 下**写 journal 之前**向 `ExitStack` 压入恢复回调，卸载时重读当前 `current.json` 仅清理未选中的安全候选（**严禁在指针替换成功、父目录 `fsync` 抛错后误删已生效 release！**），双故障按 `[primary, secondary]` 封装入 `BaseExceptionGroup`。
- **`sglang/abi/native_callbacks.py` & `native_patch.py`**：保留稳定 `PipelineSlot` 容器实例引用（使在 `slot_begin` 缓存引用的监听者可见后续状态演进），内部以不可变和类型 `Selection = Pending | NoBatch | SelectedBatch(empty_sync: bool)` 配合 `match / case` + `assert_never` 提供 `has_batch`/`is_empty_sync` 属性投影，保持 `retired_slot: int | None` 正交独立；严格按 **`reset -> slot_end -> slot_begin`** 顺序登记清理（`slot_begin` 抛错时 `slot_end` 仍观察活动槽并执行！）；`native_patch.py` 保持进程级 fail-closed 锁存与含可变关键字默认值键值快照在内的 `O(1)` 身份校验。

### 9. 六切片全可链接执行序（`Slices 0–5`，每片双 ELF + 双独立 Consumer 全绿）
1. **Slice 0**：Python `>= 3.11` 底线对齐（双 `pyproject.toml`、Ruff `py311`、`CMakeLists.txt`、`README.md`）、`header_audit.cmake` `-Werror` + `<format>/<print>` 逐行审计、`core/contracts/` C++23 边界原语、`core/legacy/result_bridge.hpp` 与 `prologue/common/schema.py` 及其完备单测。
2. **Slice 1**：`Expression` 无异常通道、`MapMembers` 单次编译 + `MapWirePreimage` + 证明掩码与 `interface.cpp` 前缀洞闭合（彻底闭环 **`02a` / `02b`**），以及 `TemplateReference` / `RepeatSpec` 和类型迁移。
3. **Slice 2**：`graph/` 冻结拓扑与共用 `qualify_serial_lane`（闭环 **`U4-SI-01`**，同步 `cpu_messages.cpp`）、`selection.cpp` 两层交换候选半格（闭环 **`01a` / `01b`**）、分离 `FamilyKey` / `RealizationKey`、共同具体见证（闭环 **`U4-SI-03`**）及有界 `resolve` 记忆化（闭环 **`⑩ R3-ASTRA-06`**）。
4. **Slice 3**：`adapters/sglang/` 全量零异常与零 `.erase` 构造式投影、`registry` / `DefinitionLoader` / `sglang_session.cpp` 局部 `ActionGraphs` 接缝、`tools/local_graphs.cpp` 行级错误保全，达成全 cleanroom 目录 `0` `throw` / `0` `catch` / `0` `.local_document()` / `0` `.members().erase`。
5. **Slice 4**：Python `common/{sglang_contract,observation}.py`、`host/libraries/{release,store,templates,increment}.py` 与 `host/runtime/native.py` 全量现代范式重塑与故障注入回归。
6. **Slice 5**：Python `sglang/{abi,shared}/`（`native_callbacks.py`、`native_patch.py`、`hooks.py`、`calls.py`、`pipeline_calls.py`）重塑、全量门控实测（双 `0555` 静态 AArch64 ELF 精确体积差值与 `(1,1,1,0)` 字节计数、编译测试 `< 2.0 s`、5 套并行 CTest `< 2.0 s`、`self-check` `< 5.0 s`、Python `3.11.15` & `3.12.3` 双解释器验证、裸机静态 ELF 烟测、零 Torch 便携导入、Ruff `py311`、零 `.pyc`、`0` NPU 卡秒）并签发 `stages/stage-02.5b/build-receipt.md`，由短命极薄 `builder-sol-*`（`codex exec --ephemeral`）发 3 行回执销毁后移交 **Stage 2.5(c) 三方异构审查庭（`neon` + `carbon` + `sol`）**全量深度严审。
