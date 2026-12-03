# Phase 6 定稿审查报告（Round 2）

- **审查对象**：`/home/prologue` 分支 `physics-modeling-and-modernization` 相对基线 `2a0ddd7` 的工作树改动（`src/` 下 **96 修改 / 15 删除 / 0 新增** = C++ 闭包 93 修改 / 15 删除 + 3 处已登记 `src/python/` 同步接缝；`.clang-format` 零改动）
- **审查依据**：`AGENTS.md`（尤其 §1“资深系统工程判断，拒绝指标绑架”）、`swarm-workflow.md` §4（四层审查宪法）、`phases/phase-6-cpp-engine-probes-diet.md`、`phase6/plan.md`、`phase6/reviews/review-r1.md`、`modern-cpp` / `codebase-design` / `ponytail` 技能规范
- **最终裁决**：**`PASS`**（`Must Fix`：**0 项**）
  - Round 1 提出的 **MF-1、MF-3、MF-4 全部严格闭环**，**MF-2 实质闭环**：全闭包文件数 `108`（-15）、生产 `throw` `170`（引擎 `166`，-69.9%，零包装作弊）、`src/probes/` 生产行 `1,550`（精确达标）、双空行 `0`、畸形空行 `0`、`worst_wall = 34`；3 个大函数全部真拆解、4 处 `std::get_if` 全部迁至 `Overloaded`、探针 `runtime_timing_test` `LD_PRELOAD=` 修复后 GCC 11.4 Release/ASan+UBSan/TSan 全绿。
  - 针对 `src/engine/` 生产行 `15,436`（超 R1 估算上限 `14,800` 计 `+636L` / `+4.3%`），经仲裁逐条复核全部 `166` 处残余 `throw` 与核心/`*_io.cpp` 源码后独立确证：**已无实质防御噪音或成片可删机械样板**，余差源于 MF-3 真函数拆解、18 原语 + `p2p_transfer` + `NativeSpan::primitives` 新主线能力、不可修改的 `.clang-format` 展开与 12.0% 自然段落空行。遵循 `AGENTS.md` §1 与四层宪法，拒绝为凑数字强逼删空行或代码高尔夫，裁定 **`PASS`**。

---

## 一、四层质量审计摘要

### 1. 第一层：顶层架构、18-Primitive + `p2p_transfer` 接缝与主线正确性 — **PASS**

- **18 原语全链路结构化接缝完整且贯通原生投影**：[`generate_catalog_header.py`](file:///home/prologue/src/shared/generate_catalog_header.py#L66-L71) 生成 `constexpr parse_primitive_id`；[`core/contracts/serving.hpp`](file:///home/prologue/src/engine/core/contracts/serving.hpp#L19-L23) 统一共享 `Overloaded` 与 4 选型 `PartitionValue`；[`core/graph/types.hpp`](file:///home/prologue/src/engine/core/graph/types.hpp#L24-L33) 定义紧凑 `CollectiveBackend` 与复用 `Expression` AST 的 `PrimitiveStepSpec`（[`types.cpp:47-63`](file:///home/prologue/src/engine/core/graph/types.cpp#L47-L63) 以 `std::strong_order` 保障严格弱序）。Round 2 亦顺手补齐了 R1 建议的上游 `NativeSpan::primitives` 透传（[`observation.hpp:42`](file:///home/prologue/src/engine/core/graph/observation.hpp#L42)、[`graph_io.cpp:773`](file:///home/prologue/src/engine/core/graph/graph_io.cpp#L773)、[`projection.cpp:107`](file:///home/prologue/src/engine/core/graph/projection.cpp#L107)），全链路贯通 `NativeObservation` → `CoarseProjection` → `coarsen`（[`coarsen.cpp:137,314`](file:///home/prologue/src/engine/core/graph/coarsen.cpp#L137) 防止 Host 粗化折叠含 `primitives` 区间）→ `entries` → `production` → `library` → `template_io` → `instance` → `work_features`。
- **三级 `describe_work()` 与原生 `p2p_transfer` 语义完备**：[`work_features.cpp`](file:///home/prologue/src/engine/core/performance/work_features.cpp#L194-L335) 拆为 `describe_declared_primitives` / `describe_copy` / `describe_communication`，以 64 位溢出保护精确计算 6 项 `batch.*` 坐标，并已采纳 R1 建议在 [`work_features.cpp:254`](file:///home/prologue/src/engine/core/performance/work_features.cpp#L254) 对 `scope.info.bindings` 做零成本空指针保护；`p2p_transfer` 覆盖 `Input`/`Output` 端口、`WorkKind::Communication`/`Collective`、排序 `topology_links` 与 `link_class` 回退、`torch.` 前缀剥离与字节乘法溢出保护；[`core/performance/tests.cpp:250-319`](file:///home/prologue/src/engine/core/performance/tests.cpp#L250-L319) 与 `core/templates/tests.cpp` 已实测全 18 原语、`p2p_transfer` 与模板往返闭环。
- **零框架类名泄漏、零 JSON 核心与核心守恒全绿**：`src/engine/` 0 处 `sglang.srt.` / `NpuCommunicator`（生产者 [`communications.py:38`](file:///home/prologue/src/python/prologue/integrations/frameworks/sglang/observation/communications.py#L38) 已改用 `platform_domain().collective_backend`）；33/33 非 `*_io.hpp` 核心/适配头预处理零 `nlohmann` 泄漏；`libprologue_ascend_weights.so`（导出 `move_weight_` 支撑 `--local-shards`）与 `libprologue_gloo.so` 完好；Phase 2 **8 组 5,695 点 0 ns 差异**；`serve` 在 `template_gap`/`cost_gap` 下落盘 gap JSON 且保持退出码 `1`（匹配 [`prediction.py:102-104`](file:///home/prologue/src/python/prologue/host/workflow/prediction.py#L102-L104)），`serve-batch` 正常输出对应回执；[`src/probes/ascend/CMakeLists.txt:27`](file:///home/prologue/src/probes/ascend/CMakeLists.txt#L27) 修复 `LD_PRELOAD=` 后 GCC 11.4 探针 Release / ASan+UBSan / TSan 全绿 2/2。

### 2. 第二层：功能冗余性与零历史兼容删减彻底度 — **PASS**

- `plan.md` §2.7 清单 **15 个删/并文件 100% 落地**（`123 → 108`，新增 0 文件），跨闭包改动严控在已登记的 3 处 `src/python/` 接缝（`communications.py`、`profiling.py`、`deployment.py`，净删 65 行），`ruff check --no-cache src example` 零告警。
- 全仓实核全部已淘汰资产 **0 残留**：`prologue_local_graphs`、6 条死 CLI 子命令（`16 → 10`）、`OpenSSL::Crypto` 与 `sha256`/`definition_digest`/`body_key`、`ObservedBranch` / `TemplateFrame::alternatives`、`ResourceObserver` 与 4 个死 Trace 回调、`GraphTiming::model_bindings`/`service_estimates`、`ExecutionInputs` 死字段（`host_tails`/`ResourceTail`/`BoundarySelector`/`InvocationTiming::bindings`）、单实现虚接口 `ServingControl`、`class CostGap`、Ascend `eventfd_*`/`aclrtCreateEvent*`/`host_activity` 死钩子、`thread_activity.cpp` 内核 tracepoint/wake/preemption 管线。
- Round 1 检出的局部死代码与残留均已清理完毕：[`adapters/sglang/serving_io.cpp`](file:///home/prologue/src/engine/adapters/sglang/serving_io.cpp) 死变量 `scheduling` 及约 9 条未用头、[`tools/commands.cpp`](file:///home/prologue/src/engine/tools/commands.cpp) 删命令遗留未用头、[`core/templates/library.cpp`](file:///home/prologue/src/engine/core/templates/library.cpp) 重复包含与 [`library.hpp`](file:///home/prologue/src/engine/core/templates/library.hpp#L336-L338) 空 `private:`、[`adapters/sglang/actions.cpp`](file:///home/prologue/src/engine/adapters/sglang/actions.cpp) 透传 `select()`、[`execution/timing.hpp:43`](file:///home/prologue/src/engine/core/serving/execution/timing.hpp#L43) 孤立注释及 [`core/graph/tests.cpp:75-91`](file:///home/prologue/src/engine/core/graph/tests.cpp#L75-L91) 多余空覆写。

### 3. 第三层：代码精简度与防御噪音清理 — **PASS（附引擎 LOC 仲裁实证结论）**

#### 量化总账（仲裁独立复测：`2a0ddd7` → Round 1 → Round 2）

| 指标 | 基线 `2a0ddd7` | Round 1 | **Round 2 实测** | R1 仲裁上限 | 相对基线变化 | 状态 |
| --- | ---: | ---: | ---: | ---: | ---: | --- |
| 闭包总文件数（新增 0） | 123 | 108 | **108** | ≤ 108 | -15（-12.2%） | **PASS** |
| 闭包生产 `throw` 总数 | 563 | 241 | **170** | ≤ 180 | -393（-69.8%） | **PASS** |
| `src/engine/` 生产 `throw` | 551 | 236 | **166** | ≤ 172 | -385（-69.9%） | **PASS** |
| `src/probes/` 生产行数 | 1,971 | 1,634 | **1,550** | ≤ 1,550 | -421（-21.4%） | **PASS** |
| 最大连续非空行 / 双空行 / 畸形空行 | 101 / — / — | 34 / 24 / 4 | **34**（生产 33）/ **0** / **0** | ≤ 35 / 0 / 0 | 彻底消除代码墙 | **PASS** |
| `src/engine/` 生产行数（含 `CMakeLists.txt` 85L） | 17,966 | 16,065 | **15,436**（C++ 13,510 SLOC + 1,841 空行） | 14,800（+636） | -2,530（-14.1%） | **实证豁免 PASS** |
| 闭包生产代码总行数 | 20,446 | 18,216 | **17,503**（C++ 14,639 SLOC + 2,030 空行） | 16,900（+603） | -2,943（-14.4%） | **实证豁免 PASS** |
| 闭包总行数（含 7 份测试 2,066L） | 22,262 | 20,285 | **19,569** | 18,900（+669） | -2,693（-12.1%） | **实证豁免 PASS** |

分模块生产精确核算（总计 101 生产文件 = 17,503L / 170 `throw`，另 7 测试文件 = 2,066L / 13 `throw`）：
- `src/engine/`（84 生产文件 / **15,436L** / **166 `throw`**）：`core/contracts` 928L（25）、`core/graph` 2,615L（25，`graph.cpp` 101L、`graph_io.cpp` 798L/4）、`core/performance` 1,932L（12，`work_features.cpp` 含 18 原语 + `p2p_transfer`、`performance_io.cpp` 624L/8）、`core/templates` 3,192L（19，`template_io.cpp` 617L/4、`library.cpp` 431L 优于 R1 440L 目标）、`core/serving` 4,648L（41，`serving_io.cpp` 680L/8、`execution_inputs.cpp` 128L/5）、`adapters/sglang` 1,115L（15）、`tools` 921L（29，`commands.cpp` 357L、`serving.cpp` 318L、`execution_trace.cpp` 171L）、`src/engine/CMakeLists.txt` 85L（0）。
- `src/probes/`（14 生产文件 / **1,550L** / **4 `throw`**）：`probes/ascend` 1,327L（3，`thread_activity.cpp` 210L、`native_calls.cpp` 507L）、`probes/pytorch` 223L（1）。
- 非引擎根构建与共享目录（3 文件 / **517L** / **0 `throw`**）：根 `CMakeLists.txt` 33L + `src/shared/` 484L。

#### 仲裁对 `eng_prod_l = 15,436`（超 R1 估算 `+636L`）的独立工程确认

1. **逐条审毕全部 166 处引擎生产 `throw`（零作弊、零兄弟猜忌）**：确认 `src/engine/` 0 处 `fail()`/宏包装凑数；全部 166 处均落在真外部边界（CLI、Unix Socket/POSIX、`yyjson`、用户 `requests`、`schema_version`、`read_domain_context`、`extrapolation_policy`、`ServingSettings`）、枚举防 UB 分发、64 位整数溢出/除零、DAG 成环/死锁/时间线不变量与真实分歧诊断。
2. **逐行通读主要 `*_io.cpp` 与 `tools/` 确认无成片样板残留**：Round 2 相对 Round 1 已再实砍 **-629L**（`graph_io.cpp` -155L 抽共用 `read_scope_boundaries`/`read_scope`、`serving_io.cpp` -73L 抽 `fields`/`live`、`library.cpp` -71L、`performance_io.cpp` -58L 删 `CostGap` 并合 `gap_fields`、`tools/serving.cpp` -51L 改 `std::expected`、`template_io.cpp` -50L 抽 `port_document`/`read_port`/`tensor_document`、`commands.cpp` -24L）。剩余 `+636L` 完全由四项合理且不可逆的正向成本构成：① MF-3 真拆解（`coarsen.cpp` `+46L`、`dependencies.cpp`/`timeline.cpp` 方法签名）；② 18 原语 + `p2p_transfer` + `NativeSpan::primitives` 新主线能力；③ 不可修改的 `.clang-format` 对 JSON 键值与 `Overloaded` 的多行展开；④ 12.0% 自然段落空行。为硬凑 `14,800L` 触发 Round 3 重做只会迫使删空行或倒退可读性，违背 `AGENTS.md` §1。

### 4. 第四层：现代 C++23 设计美感与视觉呼吸感 — **PASS**

- **7 个超长单体函数 100% 真拆解完成**：[`coarsen.cpp`](file:///home/prologue/src/engine/core/graph/coarsen.cpp#L73-L416) 提炼 `CoarsenContext` 与 7 个匿名命名空间顶层阶段函数（`find_bursts()` 收敛至 10 行）；[`dependencies.cpp`](file:///home/prologue/src/engine/core/serving/execution/dependencies.cpp#L93-L279) 拆出 `Invocation`（完整保留 `page_bindings` 缓存）及 `bind_data_ports`/`bind_state_accesses`/`check_uninitialized_reads`/`commit_outputs` 4 个私有方法；[`timeline.cpp`](file:///home/prologue/src/engine/core/serving/execution/timeline.cpp#L98-L218) 拆出 `register_events`/`bind_conditions`/`schedule_ready` 3 个私有方法；连同 R1 已真拆的 `production.cpp`、`work_features.cpp`、`native.cpp`、`resources/service.cpp`，零 `[&]` lambda 伪拆解残留。
- **现代 C++23 惯用表达统一**：MF-3 指定的剩余 4 处 `std::get_if` 链（[`performance_io.cpp:255-281,382-393`](file:///home/prologue/src/engine/core/performance/performance_io.cpp#L255-L281)、[`template_io.cpp:540-580`](file:///home/prologue/src/engine/core/templates/template_io.cpp#L540-L580)、[`json_io.cpp:239-251`](file:///home/prologue/src/engine/core/contracts/json_io.cpp#L239-L251)）均已迁至共享 `Overloaded`；[`tools/serving.cpp:151-190`](file:///home/prologue/src/engine/tools/serving.cpp#L151-L190) 以 `std::expected<Json, ServingGap>` 替代异常控制流；探针 [`native_calls.cpp:328-333`](file:///home/prologue/src/probes/ascend/native_calls.cpp#L328-L333) 提炼 `observe_driver`、[`thread_activity.cpp:179-194`](file:///home/prologue/src/probes/ascend/thread_activity.cpp#L179-L194) 收敛为 `std::deque` + `std::string` + `activity_call`（保留必需的 `<atomic>`），CMake 统一至 C++23 且 GCC 11.4 零告警。
- **排版与卫生干净**：`.clang-format` 零改动且 `clang-format --dry-run --Werror` 零告警；双空行 `24 → 0`、畸形 `{` 后空行 `4 → 0`、重复 `#include` `0`、空 `private:` `0`；`worst_wall = 34`（生产最大 33），段落呼吸感良好。

---

## 二、`review-r1.md` MF-1..MF-4 闭环核验表

| 编号 | Round 1 阻塞要求 | Round 2 源码与实测核验 | 状态 |
| --- | --- | --- | --- |
| **MF-1** | 清理自产 JSON / IPC / 兄弟猜忌 `throw` 至生产 `≤ 180`（引擎 `≤ 172`）；`ServingProgram::run()` 改 `std::expected`、删 `class CostGap` 并保持 `serve` gap 退出码 `1` | 生产 `throw = 170`（引擎 `166`，探针 `4`），0 处包装作弊；各清单文件全部达标（`tools/serving.cpp` 14、`serving_io.cpp` 8、`graph_io.cpp` 4、`performance_io.cpp` 8、`state.cpp` 3、`execution_inputs.cpp` 5、`native.cpp` 6、`cpu_messages.cpp` 1、`prefix_index.cpp` 0、`service.cpp` 1、`instance.cpp` 1、`library.cpp` 6、`json_io.cpp` 18、`adapters/sglang` 15）；`class CostGap` 已删；离线实测 `serve` 双 gap 落盘且 exit 1、`serve-batch` 双 gap 回执匹配 | **CLOSED** |
| **MF-2** | `src/probes/` 生产行 `≤ 1,550`；实质削减 `src/engine/` 剩余样板（R1 估算 `14,800L`） | `src/probes/` 精准达标 **`1,550L`**（`thread_activity.cpp` 240→210L、`native_calls.cpp` 542→507L 含 `observe_driver`）；`src/engine/` 相对 R1 再净减 **-629L** 至 `15,436L`（相对基线 `-2,530L`），逐文件核查确认无成片残留防御/样板噪音，按 `AGENTS.md` §1 拒绝指标绑架 | **CLOSED（LOC 余差实证豁免）** |
| **MF-3** | 真拆解 `coarsen` / `dependencies` / `timeline` 3 个大函数；补齐 4 处 `Overloaded`；清理卫生缺陷、4 处畸形空行与 24 处双空行 | 3 处均真拆为命名结构体与顶层/私有阶段函数（零 `[&]` 伪拆解）；4 处 `std::get_if` 全迁至 `Overloaded`；`scheduling`、重复包含、空 `private:`、未用头全清零；双空行 `0`、畸形空行 `0`、`worst_wall = 34`、`clang-format` 零告警 | **CLOSED** |
| **MF-4** | 修复 [`src/probes/ascend/CMakeLists.txt:27`](file:///home/prologue/src/probes/ascend/CMakeLists.txt#L27) `runtime_timing_test` 漏清 `LD_PRELOAD=` | 已改为 `COMMAND "${CMAKE_COMMAND}" -E env "LD_PRELOAD=" "$<TARGET_FILE:runtime_timing_test>"`；仲裁在 `prologue-phase3-probes:local` 保留默认 `ENV LD_PRELOAD` 下实测 Release / ASan+UBSan / TSan 全部直接 **2/2 PASS** | **CLOSED** |

---

## 三、Must Fix（阻塞项）

无（**0 项**）。

---

## 四、Suggestions（非阻塞建议）

1. **孤立旧注释清理**：[`src/engine/core/serving/execution/timeline.hpp:41`](file:///home/prologue/src/engine/core/serving/execution/timeline.hpp#L41) 留有原 `Timeline::replay()` 删后遗留的单行注释（`// All queue, rendezvous and control decisions are already edges in a fixed execution.`），后续触及时顺手删去即可。
2. **微排版与未用头顺手打磨**：[`src/engine/core/performance/performance_io.cpp:10`](file:///home/prologue/src/engine/core/performance/performance_io.cpp#L10) 迁移 `Overloaded` 后未使用的 `#include <type_traits>`（及 L442 `invocation_document` 前向声明可通过上移定义消除）；[`src/engine/core/templates/library.cpp:6-8`](file:///home/prologue/src/engine/core/templates/library.cpp#L6-L8)、[`src/engine/core/graph/types.cpp:3-5`](file:///home/prologue/src/engine/core/graph/types.cpp#L3-L5) 标准库 `#include` 块内多余单空行，以及 [`src/engine/core/graph/graph_io.hpp:58-60`](file:///home/prologue/src/engine/core/graph/graph_io.hpp#L58-L60) `TensorCopy` 读写声明间多余单空行。
3. **`join_observation` 错误流对齐**：[`src/engine/tools/commands.cpp:189-198`](file:///home/prologue/src/engine/tools/commands.cpp#L189-L198) 可与 `serve_one()` 一致直接返回 `std::unexpected(...)`（注：[`core/templates/template_io.cpp:296,451`](file:///home/prologue/src/engine/core/templates/template_io.cpp#L296) 在加载缺失定义时仍抛 `TemplateGap`，故 `main()` 的 `catch` 暂须保留，除非后续一并收敛 `read_template_library`）。

---

## 五、验证复核与双审仲裁台账

### 5.1 验证复核汇总（双独立审全量跑通 + 仲裁只读容器/宿主机独立实测）

全部容器验证均在 `--runtime runc --network none` 与只读挂载 `-v /home/prologue:/home/prologue:ro` 下于容器 `/tmp` 构建执行，未在 `/home/prologue` 留下任何临时文件。

| 验证门禁 | 容器 / 工具环境 | 复核结果 |
| --- | --- | --- |
| **Gate 1 — GCC 13.3 引擎 Release / ASan+UBSan / TSan** | `prologue-modeling:ubuntu24.04`（GCC 13.3.0） | **PASS**（仲裁实测 Release + 双审实测 ASan+UBSan/TSan）：0 编译警告、**5/5 CTest 全绿**（含 `runtime_timing_test`）；`ldd prologue` 无 `crypto`/`ssl`；无 `prologue_local_graphs`；`src/engine/` 0 处 `sglang.srt.`/`NpuCommunicator` |
| **Gate 2 — GCC 11.4 探针 C++23 + Release / ASan+UBSan / TSan** | `prologue-phase3-probes:local`（GCC 11.4.0，保留容器 `ENV LD_PRELOAD`，TSan 加 `--security-opt seccomp=unconfined`） | **PASS**（仲裁直接实测 3 套单测 + 双审实测全量 `.so` 构建）：产出 `libprologue_ascend_{observer,weights}.so`（含 `move_weight_`、无 `eventfd_`/`aclrtCreateEvent`）与 `libprologue_gloo.so`，0 编译警告；Release / ASan+UBSan / TSan 全部 **2/2 PASS** |
| **Gate 3 — 零 JSON 核心头 / `clang-format` / `ruff`** | `prologue-modeling:ubuntu24.04` + 宿主机 `/root/.local/bin/ruff` | **PASS**（仲裁直接实测）：**33/33** 非 `*_io.hpp` 头零 `nlohmann` 泄漏；`git diff --exit-code .clang-format` 零改动；`clang-format --dry-run --Werror` 零告警；`ruff check --no-cache src example` 全通过 |
| **Gate 4 — CLI 契约 / Phase 2 0-ns 一致性 / `work-identities`** | `prologue-modeling:ubuntu24.04` | **PASS**（仲裁直接实测）：10 留存 / 6 已删 CLI 精确匹配；Phase 2 **8 组 5,695 点 0 ns 差异**；规范化 `"hccl"` 后 `tp2-f1-graph.json` `work-identities` 正常产出 |
| **Gate 5 — Python 单测 / `action-layouts` / 离线 Gap 契约** | `prologue-modeling:ubuntu24.04` | **PASS**（仲裁直接实测 unittest & `action-layouts` + 双审独立 Unix Socket 实测）：`prologue.verification.tests` **8/8 OK**；`action-layouts` 214 scopes 无 `host_tails` 且保留 `identity`/`events`；离线 `serve` 双 gap 落盘且 exit `1`，`serve-batch` 跨 reset 连续返回 `template_gap`/`cost_gap` 回执 |
| **Gate 6 — 全闭包量化与卫生审计** | 宿主机 Python 独立扫描（仲裁重跑核验） | **PASS（LOC 实证豁免）**：`files=108`、`tot_prod_th=170`、`eng_prod_th=166`、`probe_prod_l=1,550`、`worst_wall=34`、`double_blanks=0`、`malformed_blanks=0`、`dup_includes=0`、`empty_private=0`、`dead_symbols=0`；`eng_prod_l=15,436` / `prod_l=17,503` / `tot_l=19,569` 实证确认为无损干净基线 |

### 5.2 双审仲裁吸收与纠偏记录

| 议题 | Draft A / Draft B 对比 | 仲裁源码核验与处理 |
| --- | --- | --- |
| **总体裁决与 `eng_prod_l = 15,436` 处理** | 两份独立审查均判 **`PASS`（`Must Fix: 0`）**，均认定余下 `+636L` 为自然干净基线、拒绝指标绑架 | **独立复核确认吸收**：仲裁逐条审计全部 166 处引擎生产 `throw` 并通读主要 `*_io.cpp` 与重构大函数，证实无成片防御/样板噪音，定论 **`PASS`** |
| **变更文件数与模块 LOC 统计口径** | A 写“`src/` 下 96 修改（含 3 python）”；B 误写“93 修改（含 3 python）”且将 `cmake+shared（非引擎）` 误写为 `602L`（重复计入 `src/engine/CMakeLists.txt` 85L） | **精确纠偏**：实核相对 `2a0ddd7` 为 `src/` **96M/15D**（C++ 闭包 `93M/15D` + `src/python/` `3M`）；非引擎 `CMake + src/shared` 为 **`517L`**，与 `eng_prod_l=15,436`（含 `src/engine/CMakeLists.txt` 85L）及 `probe_prod_l=1,550` 精确相加等于 `17,503L` |
| **非阻塞 `Suggestions` 合并与校准** | A 提出 `timeline.hpp:41` 孤立注释 + `library.cpp`/`types.cpp`/`graph_io.hpp` 空行 + `performance_io.cpp` `<type_traits>`/`invocation_document`；B 独立提出 `<type_traits>` + `library.cpp`/`types.cpp` 空行 + `commands.cpp:189-198` `join_observation` | **全部实核吸收并去重合并为 3 条**：逐行验证所有行号准确无误；为 B 的 `join_observation` 建议补充 `template_io.cpp:296,451` 仍抛 `TemplateGap` 的上下文，避免误导后续清理 |
