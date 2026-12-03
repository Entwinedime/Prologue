# Phase 6 定稿审查报告（Round 1）

- **审查对象**：`/home/prologue` 分支 `physics-modeling-and-modernization` 相对基线 `2a0ddd7` 的工作树改动（93 修改 / 15 删除 / 0 新增，含 3 处已登记 `src/python/` 同步接缝；`.clang-format` 零改动）
- **审查依据**：`AGENTS.md`、`swarm-workflow.md` §4（四层审查宪法）、`phases/phase-6-cpp-engine-probes-diet.md`、`phase6/plan.md`、`modern-cpp` / `codebase-design` / `ponytail` 技能规范
- **最终裁决**：**`REDO`**（支柱一核心功能、18 原语接缝与支柱二 15 文件/死资产整块删减均已高质量落地并通过全量功能/一致性验证；但支柱三生产 `throw` 与探针/`*_io` 样板瘦身未达标、支柱四 3 个超长单体函数仅做局部 lambda 伪拆解且存在代码卫生与畸形空行、以及探针 `runtime_timing_test` 漏清 `LD_PRELOAD=` 导致容器 sanitizer 崩溃，须在 Round 2 精准收口）

---

## 一、四层质量审计摘要

### 1. 第一层：顶层架构、18-Primitive + `p2p_transfer` 接缝与主线正确性 — **主线稳固，含 1 处探针 CTest 配置缺陷**

- **18 原语结构化接缝干净贯通**：[`generate_catalog_header.py`](file:///home/prologue/src/shared/generate_catalog_header.py#L66-L71) 已生成 `constexpr parse_primitive_id`；[`core/contracts/serving.hpp`](file:///home/prologue/src/engine/core/contracts/serving.hpp#L19-L23) 已上移 4 选型 `PartitionValue` 与共享 `Overloaded`；[`core/graph/types.hpp`](file:///home/prologue/src/engine/core/graph/types.hpp#L24-L33) 定义 `CollectiveBackend` 与复用 `Expression` AST 的 `PrimitiveStepSpec`（[`types.cpp`](file:///home/prologue/src/engine/core/graph/types.cpp#L48-L64) 使用 `std::strong_order` 保障严格弱序），并完整透传 `graph_io` → `entries` → `production` → `library` → `template_io` → `instance`，且 [`coarsen.cpp`](file:///home/prologue/src/engine/core/graph/coarsen.cpp#L183) 正确阻止 Host 粗化折叠含 `primitives` 的工作区间。
- **三级 `describe_work()` 与原生 `p2p_transfer` 成立**：[`work_features.cpp`](file:///home/prologue/src/engine/core/performance/work_features.cpp#L194-L335) 拆为 `describe_declared_primitives` / `describe_copy` / `describe_communication`，精确 64 位整数计算 6 项 `batch.*` 坐标并带溢出检查；`p2p_transfer` 覆盖 `Input`/`Output` 端口、`WorkKind::Communication`/`Collective`、`topology_links` 回退与 `torch.` 前缀剥离；`core/performance/tests.cpp` 与 `core/templates/tests.cpp` 已补齐 18 原语、`p2p_transfer` 与模板往返单测。
- **零框架类名泄漏与核心守恒全绿**：`src/engine/` 0 处 `sglang.srt.` / `NpuCommunicator`（生产者 [`communications.py:38`](file:///home/prologue/src/python/prologue/integrations/frameworks/sglang/observation/communications.py#L38) 已改用 `platform_domain().collective_backend`）；非 `*_io.hpp` 核心头 0 处 `nlohmann` 泄漏；Phase 2 8 组 **5,695 点 0 ns 差异**；GCC 13.3 Release / ASan+UBSan / TSan 全部 **5/5 CTest 全绿**、0 编译警告；`libprologue_ascend_weights.so`（导出 `move_weight_`）与 `libprologue_gloo.so` 正常产出；Python `prologue.verification.tests` **8/8 OK**；`action-layouts` 214 scopes 契约完整。
- **探针 `runtime_timing_test` TSan/ASan 失败根因定论（非代码并发 Bug）**：仲裁直接核验 `prologue-phase3-probes:local` 镜像预设 `LD_PRELOAD=/opt/prologue/lib/libprologue_ascend_observer.so:/opt/prologue/lib/libprologue_gloo.so`；[`src/probes/ascend/CMakeLists.txt`](file:///home/prologue/src/probes/ascend/CMakeLists.txt#L27) 第 27 行漏清 `LD_PRELOAD=`（第 42 行 `native_calls_test` 已清空），导致预加载 `dlsym` 钩子抢在 sanitizer 前加载引发段错误/失败。清空 `LD_PRELOAD=` 后 GCC 11.4 ASan+UBSan 与 TSan（`seccomp=unconfined` 放行 libtsan v2 `personality`）及 GCC 13.3 TSan/ASan 均 **2/2 PASS**，确认 `runtime_timing.cpp` 无并发退化，仅需 1 行修补 CMake（见 MF-4）。

### 2. 第二层：功能冗余性与零历史兼容删减彻底度 — **通过（仅 1 处局部死变量）**

- `plan.md` §2.7 清单 15 个删/并文件 100% 落地（`123 → 108`，新增 0 文件），跨闭包改动严控在登记的 3 处 `src/python/` 接缝（`communications.py`、`profiling.py`、`deployment.py`），`ruff check` 零告警。
- 已实证清零：`prologue_local_graphs`、6 条死 CLI 子命令（`16 → 10`）、`OpenSSL::Crypto` 与启动 SHA-256 自校验、`ObservedBranch`/`alternatives`、`ResourceObserver` 与 4 个死 Trace 回调、`GraphTiming::model_bindings`/`service_estimates`、`ExecutionInputs` 死字段（`host_tails`/`ResourceTail`/`BoundarySelector`/`InvocationTiming::bindings`）、单实现虚接口 `ServingControl`、Ascend `eventfd_*`/`aclrtCreateEvent*`/`host_activity` 死钩子，以及 `thread_activity.cpp` 内核 tracepoint/wake/preemption 管线。
- 残留 1 处局部死代码：[`adapters/sglang/serving_io.cpp:117-120`](file:///home/prologue/src/engine/adapters/sglang/serving_io.cpp#L117-L120) 构造了未使用的局部变量 `scheduling`（纳入 MF-3 清理）。

### 3. 第三层：代码精简度与防御噪音清理 — **未通过（核心阻塞）**

#### 量化核验总账（仲裁实时复测 `2a0ddd7` → Round 1 工作树）

| 指标 | 基线 `2a0ddd7` | Round 1 实测 | 原 `plan.md` 上限 | **Round 2 仲裁校准上限** | Round 1 状态 |
| --- | ---: | ---: | ---: | ---: | --- |
| 闭包总文件数（新增 0） | 123 | **108** | ≤ 108 | **≤ 108**（锁死） | PASS |
| 闭包总行数（含测试） | 22,262 | **20,285** | ≤ 16,500 | **≤ 18,900**（校准） | FAIL |
| 闭包生产代码行数 | 20,446 | **18,216** | ≤ 14,800 | **≤ 16,900**（校准） | FAIL |
| `src/engine/` 生产行数 | 17,966 | **16,065** | ≤ 12,800 | **≤ 14,800**（校准） | FAIL |
| `src/probes/` 生产行数 | 1,971 | **1,634** | ≤ 1,550 | **≤ 1,550**（锁死） | FAIL（+84） |
| 闭包生产 `throw` 总数 | 563 | **241** | ≤ 180 | **≤ 180**（锁死） | FAIL（+61） |
| `src/engine/` 生产 `throw` | 551 | **236** | ≤ 172 | **≤ 172**（锁死） | FAIL（+64） |
| 最大连续非空行数 | 101 | **34** | ≤ 35 | **≤ 35**（须自然空行） | PASS（含畸形空行） |
| *参考：生产 C++ SLOC / 空行* | *16,956 / 2,329* | ***15,023 / 2,067*** | *—* | *拒绝删空行凑数* | *净瘦身不足* |

分模块生产现状（基线 → Round 1 实测）：`core/contracts` 959→937L（29→27 `throw`）、`core/graph` 2,918→2,768L（114→38 `throw`，其中 `graph_io.cpp` 反增 936→953L）、`core/performance` 1,958→1,999L（43→16 `throw`）、`core/templates` 4,115→3,355L（108→25 `throw`，`library.cpp` 涨至 502L）、`core/serving` 5,224→4,759L（150→69 `throw`）、`adapters/sglang` 1,254→1,165L（56→22 `throw`）、`tools` 1,443→997L（51→39 `throw`，`serving.cpp` 仅 26→25 `throw` 且行反增 364→369L）、`probes/ascend` 1,748→1,404L（11→4 `throw`）、`probes/pytorch` 223→230L（1 `throw`）、`cmake+shared`（非引擎）517L（0 `throw`）、`tests`（7 文件）1,816→2,069L。

#### 仲裁对 LOC 预算校准的工程事实说明（遵循 `AGENTS.md` §1：拒绝指标绑架）

1. **生产 `throw`（`≤ 180` / 引擎 `≤ 172`）与 `src/probes/` 行数（`≤ 1,550`）100% 合理且干净可达**：逐条审计全仓 236 处引擎生产 `throw` 后，确认有 **67–74 处** 可安全清除的自产 JSON/IPC/兄弟猜忌 `throw`（不伤及任何真外部边界与有效单测），探针清理未用头与局部样板即可净降 ≥ 90L。
2. **`plan.md` §0.2/§3.2 对 `src/engine/` 生产行上限（`≤ 12,800L`）存在客观算术亏空**：
   - 经直接按 `plan.md` §5 分类核算：`src/engine/` 中标为 `KEEP`/`REFACTOR` 的文件在基线即占 `8,592L`，合入 `PrimitiveStepSpec`/`p2p_transfer`/合并宿主及不可改 `.clang-format` 展开后为 **`8,849L`**（其中 5 个核心目录 `8,355L`）；全部非 `*_io.cpp` 生产代码已达 `11,982L`，在 `12,800L` 下留给全仓 7 个 `*_io.cpp`（现 4,083L）的空间仅 `818L`。
   - `plan.md` §3.2 仅在 `graph`/`performance`/`templates`/`serving` 四个子模块就与 §5 自身单文件目标矛盾达 **`+2,120L`**；叠加不可改 `.clang-format`（`BinPackArguments: false`、`AlignArrayOfStructures: Right`）对基线的自然展开（+247L，其中 `graph/tests.cpp` 单文件 +143L），`12,800L` 无法在保持正常空行与代码可读性的前提下达成。
3. **校准裁决**：将引擎与总行数门禁校准为诚实无损上限 **`eng_prod_l ≤ 14,800` / `prod_l ≤ 16,900` / `tot_l ≤ 18,900`**（仍强制 Round 2 相对 Round 1 在 `src/engine/` 实砍 **≥ 1,265 行** 真实样板、相对基线净瘦身 ≥ 17.6%），同时锁死其余全部指标，彻底杜绝 Round 2 为凑 `12,800L` 而做代码高尔夫、删空行或阉割 18 原语单测。

### 4. 第四层：现代 C++23 美感、函数拆解与排版呼吸感 — **未通过（阻塞）**

- **正面成果**：`.clang-format` 未修改且 `clang-format --dry-run --Werror` 零告警；`Overloaded` 已在 `resources/service.cpp`、`serving_io.cpp`、`cpu_messages.cpp`、`native.cpp`、`performance_io.cpp::sample_bounds` 落地；`production.cpp::compile_scope()` 与 `work_features.cpp::describe_work()` 真拆解到位；`src/probes/` CMake 已统一至 C++23 且 GCC 11.4 零告警。
- **硬伤**：`coarsen.cpp::find_bursts()`（311L）、`dependencies.cpp::insert()`（178L）、`timeline.cpp::insert()`（111L）仅包了一层函数内立即执行 `[&]` lambda，未做真正拆解；4 处 `std::get_if` 链未迁移 `Overloaded`；存在死变量、重复 `#include`、空 `private:`、大量删命令遗留未用头，以及 4 处机械畸形空行与 24 处双空行。

---

## 二、Must Fix（阻塞项，共 4 项）

### MF-1 `[支柱三]`：清理 67–74 处残留自产 JSON / 本方 IPC / 兄弟猜忌 `throw`，达标生产 `throw ≤ 180`（引擎 `≤ 172`）

- **约束红线**：不得通过 `fail()` 包装函数/宏凑字面计数；不得删除真外部边界（CLI、手写 `requests`/`--topology-context`/`--extrapolation`、`schema_version`、POSIX/socket、溢出、死锁、DAG 成环、真实验证分歧诊断）及现有有效单测断言。
- **逐文件精确清理清单**：
  1. [`src/engine/tools/serving.cpp`](file:///home/prologue/src/engine/tools/serving.cpp#L132-L361)（25 → **≤ 14**）：
     - `ServingProgram::run()` 改为直接返回 `std::expected<Json, ServingGap>`，由 `run_job()` 与 `serve_one()` 直接以 `Overloaded` 落盘 `cost-gap.json`/`template-gap.json`，消除 L205–206 `throw TemplateGap`/`throw CostGap`、L258–272 `catch` 与 L340/L345 rethrow，并**整删** [`performance_io.hpp:17-24`](file:///home/prologue/src/engine/core/performance/performance_io.hpp#L17-L24) / [`performance_io.cpp:222`](file:///home/prologue/src/engine/core/performance/performance_io.cpp#L222) `class CostGap`（**契约保护**：`serve_one()` 写入 gap 文件后仍须以非零退出码 `1` 退出，确保 [`prediction.py:102-104`](file:///home/prologue/src/python/prologue/host/workflow/prediction.py#L102-L104) 正常捕获 gap）。
     - 删除自产文件与本方驱动盘查：L132（`!facts.is_object()`）、L157–158（64 位 hex key 盘查）、L172（`input_object` 包装）、L176–181（`check_task_fields`）、L234（`libraries.empty()`）、L255（batch `template_sources`）、L361（stdin 递增序号）。
  2. [`src/engine/core/serving/serving_io.cpp`](file:///home/prologue/src/engine/core/serving/serving_io.cpp#L113-L497)（18 → **≤ 8**）：
     - 删除针对 Prologue 自产 `conditions.json` 与本方 control IPC 的校验：`read_window`（L113）、`read_action_timing`（L148/151）、`read_ingress` 全部 6 处（L252/256/258/259/262/265）、`cpu_post` 10 条件互验（L456–460）及 `read_result` 空转强转（L491–493）；**保留** L133（`core/serving/tests.cpp:134` 覆盖）与 `read_resource_request`/`read_peer_message` 枚举分发防未定义行为。
  3. [`src/engine/core/graph/graph_io.cpp`](file:///home/prologue/src/engine/core/graph/graph_io.cpp#L140-L948)（13 → **4**）：
     - 删除 `read_token_range_rule`（L143）、`read_tensor_observation`（L340）及 `read_native_observation` 对自产 `native-facts.json` 的 7 处兄弟校验（L849/861/876/886/890/937/947）；保留 L496、L510、L795 及 L901（声明拷贝与实测字节一致性）。
  4. [`src/engine/core/performance/performance_io.cpp`](file:///home/prologue/src/engine/core/performance/performance_io.cpp#L89-L382)（12 → **≤ 8**）：
     - 删除自产 `costs.json` 内部盘查 L89、L140、L366、L381；保留 `schema_version`（L335）、`read_domain_context` / `extrapolation_policy` 外部输入校验及 L638（`core/performance/tests.cpp:351` 覆盖）。
  5. 其余内部兄弟校验清理（合计再减 **~26–29 `throw`**）：
     - [`core/graph/state.cpp`](file:///home/prologue/src/engine/core/graph/state.cpp#L22-L53)（7 → **3**）：整删 `KvSlice::validate()`（L47–49 及 `state.hpp` 声明、`graph_io.cpp:194` 调用）并清 L22/30/43；保留 L12、L39（`templates/tests.cpp:505` 覆盖）与 L53 溢出；
     - [`core/serving/execution_inputs.cpp`](file:///home/prologue/src/engine/core/serving/execution_inputs.cpp#L22-L92)（9 → **5**）：清 L22/52/69/91；保留真实分歧与排空诊断 L29/32/79/124/127；
     - [`core/serving/controller/native.cpp`](file:///home/prologue/src/engine/core/serving/controller/native.cpp#L163-L526)（12 → **6**）：清本方 peer 猜忌 L163/270/347/356/395/526；
     - [`core/serving/controller/cpu_messages.cpp`](file:///home/prologue/src/engine/core/serving/controller/cpu_messages.cpp#L167-L212)（3 → **1**）：清 L167/212；
     - [`core/serving/resources/prefix_index.cpp`](file:///home/prologue/src/engine/core/serving/resources/prefix_index.cpp#L11-L146)（4 → **≤ 1**）：清与 `ServingSettings` 重复的 L11 及 L106/131/146；[`resources/service.cpp`](file:///home/prologue/src/engine/core/serving/resources/service.cpp#L59-L100)（3 → **1**）：清 L59/99；
     - [`core/templates/instance.cpp`](file:///home/prologue/src/engine/core/templates/instance.cpp#L121-L278)（5 → **≤ 2**）：清编译/域校验已保的 L121/254/258/278，保留 L198 溢出；[`core/templates/library.cpp`](file:///home/prologue/src/engine/core/templates/library.cpp#L24-L55)（8 → **6**）：清选择期已保的 L24/55；
     - [`core/contracts/json_io.cpp`](file:///home/prologue/src/engine/core/contracts/json_io.cpp#L232-L301)（20 → **≤ 18**）：删 L301 40 字节 `to_chars` 不可能触发的死 `throw`，L232 若删须改 `terms.at(0)` 防空数组 UB；保留 `read_requests` 外部边界校验；
     - [`adapters/sglang/`](file:///home/prologue/src/engine/adapters/sglang/serving_io.cpp#L49-L95)（22 → **≤ 15**）：清 `serving_io.cpp` L49/79/95、`templates_io.cpp:379` 单实现 `framework != "sglang"`、`actions.cpp` L33/38/56（**保留** `workers.cpp:44` 被 `core/serving/tests.cpp:148` 覆盖）。

### MF-2 `[支柱三]`：完成 `src/probes/` 瘦身达标（`≤ 1,550L`）并实质削减 `src/engine/` 剩余样板（`≤ 14,800L`）

- **`src/probes/`（1,634L → ≤ 1,550L，净减 ≥ 84L，不得削弱 C-ABI/空指针/`EINTR`/TLS 安全或 `libprologue_ascend_weights.so`）**：
  - [`src/probes/ascend/thread_activity.cpp`](file:///home/prologue/src/probes/ascend/thread_activity.cpp#L1-L240)（240L → ~180L）：删 L33 冗余前向声明（将 `fail()` 移至 `raw_ns()` 前）、内联单次调用的 `switch_options()`、用 `std::deque<ThreadActivity>` 替代 `std::vector<std::unique_ptr<ThreadActivity>>`、以 `std::string` 直接拼装替代 `std::ostringstream`（可移除 `<sstream>`）、合并两处 `extern "C"` 重复 `try/catch`（**注意**：`<atomic>` 被 `std::atomic_ref` 使用，不可删除）。
  - [`src/probes/ascend/native_calls.cpp`](file:///home/prologue/src/probes/ascend/native_calls.cpp#L4-L542)（542L → ~495L）：删除未用头文件 `<algorithm>`（L4）与 `<vector>`（L21）；为 L465–542 5 处重复 `driver_original` + 空指针返回 `DRV_ERROR_NOT_SUPPORT` 样板提炼轻量模板辅助（对齐 `observe_runtime`）。
- **`src/engine/` 实质样板削减（16,065L → ≤ 14,800L，净减 ≥ 1,265L，保持正常空行与 `.clang-format` 不变）**：
  - [`core/graph/graph_io.cpp`](file:///home/prologue/src/engine/core/graph/graph_io.cpp#L488-L953)（**953L**，较基线反增 +17L → ~740L）：抽共用 port / kv / slot 解码辅助消除 `read_coarse_graph`（L551–568）与 `read_native_observation`（L907–926）重复循环；删 `identity()`/`order()` 单行薄壳、冗余局部 `result` 绑定及 MF-1 9 处兄弟校验（净减 ~180–220L）。
  - [`core/performance/performance_io.cpp`](file:///home/prologue/src/engine/core/performance/performance_io.cpp#L24-L682)（682L → ~540L）：删 `CostGap` 类、合并 `gap_document()`（L474–492）与 `gap_report_document()`（L523–540）公共字段构造、内联单调用 `decode_enum`、删 `number()`/`list()`/`range()` 单行薄壳并用 `Overloaded` 收敛（净减 ~130–160L）。
  - [`core/templates/template_io.cpp`](file:///home/prologue/src/engine/core/templates/template_io.cpp#L17-L634)（667L → ~550L）：删除 `read_template_library` → `decode_library` 透传分拆（L515–518）与 `index()`/`indices()`/`object_key()` 薄壳，改用 `Overloaded`（净减 ~100–120L）。
  - [`core/serving/serving_io.cpp`](file:///home/prologue/src/engine/core/serving/serving_io.cpp#L109-L510)（753L → ~610L）：落实 MF-1 清理并收紧 `read_ingress`、`read_wire_work`、`read_payload` 样板（净减 ~120–150L）。
  - [`tools/serving.cpp`](file:///home/prologue/src/engine/tools/serving.cpp#L139-L369)（369L → ~275L）与 [`tools/commands.cpp`](file:///home/prologue/src/engine/tools/commands.cpp#L3-L328)（381L → ~335L）：`serving.cpp` 改 `std::expected` 删异常乒乓与冗余盘查；`commands.cpp` 清理未用头并收紧选项定义（合计净减 ~120–150L）。
  - [`core/templates/library.cpp`](file:///home/prologue/src/engine/core/templates/library.cpp#L319-L437)（502L → ~440L）：精简 `validate_frame_schedule` / `validate_schedules`（当前 118L → ~65L），同步落地 MF-1 / MF-3 卫生清理（全仓剩余模块再净减 ~200–280L）。

### MF-3 `[支柱四]`：真正拆解 3 个超长单体函数，补齐 `Overloaded`，清理代码卫生与畸形/双空行

1. **真拆解 3 个函数内 `[&]` lambda 伪拆解大函数**（100% 保持算法与因果语义等价）：
   - [`core/graph/coarsen.cpp:73-383`](file:///home/prologue/src/engine/core/graph/coarsen.cpp#L73-L383)：`find_bursts()` 仍 311 行，`mark_boundary_cuts`（L193–216）与 `collect_bursts`（L283–381）滞留为捕获全部局部变量的内部 lambda；应提炼紧凑状态结构（如 `CoarsenContext`），真正拆为匿名命名空间顶层阶段函数。
   - [`core/serving/execution/dependencies.cpp:93-270`](file:///home/prologue/src/engine/core/serving/execution/dependencies.cpp#L93-L270)：`insert()` 仍 178 行，将 `bind_data_ports`、`bind_state_accesses`、`check_uninitialized_reads`、`commit_outputs` 从局部 lambda 真正拆为私有成员/辅助函数。
   - [`core/serving/execution/timeline.cpp:98-208`](file:///home/prologue/src/engine/core/serving/execution/timeline.cpp#L98-L208)：`insert()` 仍 111 行，将 `bind_conditions` 与 `schedule_ready` 真正拆为私有辅助方法。
2. **补齐剩余 4 处 `std::get_if` 链迁至共享 `Overloaded`**：
   - [`performance_io.cpp`](file:///home/prologue/src/engine/core/performance/performance_io.cpp#L294-L330)（`transport_document`、`bindings_document` L436–444）、[`template_io.cpp:597-631`](file:///home/prologue/src/engine/core/templates/template_io.cpp#L597-L631)（`TemplateGapInfo::Cut`）、[`json_io.cpp:242-251`](file:///home/prologue/src/engine/core/contracts/json_io.cpp#L242-L251)（`expression_json`）。
3. **清理代码卫生缺陷**：
   - [`adapters/sglang/serving_io.cpp`](file:///home/prologue/src/engine/adapters/sglang/serving_io.cpp#L20-L120)：删 L117–120 死变量 `scheduling` 及 L20–29 约 9 条未用 `#include`；
   - [`core/templates/library.cpp:3,6`](file:///home/prologue/src/engine/core/templates/library.cpp#L3-L6)：删重复 `#include "core/graph/dependency_order.hpp"`；[`library.hpp:168`](file:///home/prologue/src/engine/core/templates/library.hpp#L168)：删空 `private:`；
   - [`tools/commands.cpp:10-40`](file:///home/prologue/src/engine/tools/commands.cpp#L10-L40)：删删命令遗留未用头（`<limits>`、`<memory>`、`<set>`、`<system_error>`、`timeline.hpp`、`timing.hpp`、`execution_trace.hpp`）。
4. **清除机械畸形空行与全仓 24 处双空行**：
   - 清理非语义位置的机械空行：[`template_io.cpp:621`](file:///home/prologue/src/engine/core/templates/template_io.cpp#L621)（2 键字面量中间）、[`resources/service.hpp:10`](file:///home/prologue/src/engine/core/serving/resources/service.hpp#L10)（标准库 `#include` 块中间）、[`timeline.cpp:243`](file:///home/prologue/src/engine/core/serving/execution/timeline.cpp#L243) 与 [`types.cpp:27`](file:///home/prologue/src/engine/core/graph/types.cpp#L27)（紧跟 `{` 后非注释空行）；
   - 将全仓 **24 处双空行**（`observer.hpp` 3 处、`template_io.cpp` 2 处、`native.cpp`、`production.cpp`、`projection.cpp`、`types.hpp`、`library.hpp`、`serving_io.cpp`、`execution_inputs.cpp`、`performance_io.cpp`、`kv_pool.cpp`、`prefix_index.cpp`、`families.cpp`、`workers.cpp`、`actions.hpp`、`json_io.hpp`、`graph_io.hpp`、`cpu_messages.hpp`、`execution_trace.{hpp,cpp}`、`graph/tests.cpp`）收口为单空行，仅在真实语义段落边界留空行，保持 `worst_wall ≤ 35` 且 `clang-format --dry-run --Werror` 零告警。

### MF-4 `[支柱一 / 探针测试环境]`：修复 `src/probes/ascend/CMakeLists.txt:27` 漏清 `LD_PRELOAD=`

- **位置**：[`src/probes/ascend/CMakeLists.txt:27`](file:///home/prologue/src/probes/ascend/CMakeLists.txt#L27)
- **最小改法**（对齐同文件第 42 行 `native_calls_test`）：
  ```cmake
  add_test(NAME runtime_timing_test COMMAND "${CMAKE_COMMAND}" -E env "LD_PRELOAD=" "$<TARGET_FILE:runtime_timing_test>")
  ```
- **验收**：改后在 `prologue-phase3-probes:local` 下运行探针 Release、ASan+UBSan 及 TSan（配合 `--security-opt seccomp=unconfined`）均直接 **2/2 PASS**。

---

## 三、Suggestions（非阻塞建议）

1. **[`core/performance/work_features.cpp:254`](file:///home/prologue/src/engine/core/performance/work_features.cpp#L254) 空指针零成本兜底**：`scope.info.bindings ? scope.info.bindings->collective_backend : CollectiveBackend::Unknown`（0 `throw`，避免默认构造 `ScopeInfo` 在 `p2p_transfer` 场景解引用空指针，Round 2 可顺手补入）。
2. **零散小残留顺手清理**：[`execution/timing.hpp:43`](file:///home/prologue/src/engine/core/serving/execution/timing.hpp#L43) 孤立注释（原 `model_bindings`）、[`core/graph/tests.cpp:87`](file:///home/prologue/src/engine/core/graph/tests.cpp#L87) 多余空 `completed(...) override {}`、[`adapters/sglang/actions.cpp:89-98`](file:///home/prologue/src/engine/adapters/sglang/actions.cpp#L89-L98) 纯透传 `NativeActionGraphs::select()` 内联。
3. **面向 Phase 7B 的上游 `NativeSpan` 透传**：[`core/graph/observation.hpp`](file:///home/prologue/src/engine/core/graph/observation.hpp#L35-L43) / [`projection.cpp:106`](file:///home/prologue/src/engine/core/graph/projection.cpp#L106) 尚未像 `copy` 一样将 `primitives` 从 `NativeSpan` 透传至 `GraphWork`（`plan.md` 未将其列为 Phase 6 必需，可留待 Phase 7B 同步补入，或 Round 2 顺手 ~5 行补齐）。
4. **`plan.md` §8 验证命令备忘（供 `coordinator` / Round 2 参考）**：① 引擎二进制实际落盘路径为 `<build>/prologue`（根 `CMakeLists.txt:9` 设定 `CMAKE_RUNTIME_OUTPUT_DIRECTORY`）；② Gate 4 拷贝 `data/physics-probing/phase2` 后需先 `rm -f "$TMP/phase2/${name}.json"` 再运行 `cost-points`（`Publication` 原子硬链接拒绝覆盖已有文件）；③ Gate 2 在 GCC 11.4 容器跑 TSan 需 `--security-opt seccomp=unconfined` 放行 `personality(ADDR_NO_RANDOMIZE)`（同时可在 `prologue-modeling:ubuntu24.04` GCC 13.3 挂 `/sdk:ro` 默认 seccomp 下复核 2/2 PASS）。

---

## 四、验证复核与双审仲裁台账

### 4.1 独立验证摘要（双独立审 + 仲裁源码/环境复核）

| 验证门禁 | 环境与方式 | 实测结果 |
| --- | --- | --- |
| **Gate 1（GCC 13.3 Release / ASan+UBSan / TSan）** | `prologue-modeling:ubuntu24.04`（`--runtime runc --network none`） | **PASS**：3 套配置均 0 warning、**5/5 CTest 全绿**（含 `runtime_timing_test`）；`ldd prologue` 无 `crypto`/`ssl`；无 `prologue_local_graphs`；`src/engine/` 0 处 `sglang.srt.`/`NpuCommunicator` |
| **Gate 2（GCC 11.4 探针 C++23 + 单测/Sanitizer）** | `prologue-phase3-probes:local`（`--runtime runc --network none`） | **Release PASS / Sanitizer 定位 MF-4**：产出 `libprologue_ascend_{observer,weights}.so`（含 `move_weight_`、无 `eventfd_`/`aclrtCreateEvent`）与 `libprologue_gloo.so`，Release CTest 2/2 PASS；仲裁复核容器 `ENV LD_PRELOAD` 确证第 27 行漏清 `LD_PRELOAD=` 导致 ASan/TSan 失败，清后 GCC 11.4 ASan+UBSan & TSan 与 GCC 13.3 均 **2/2 PASS** |
| **Gate 3（零 JSON 头 / `clang-format` / `ruff`）** | `prologue-modeling:ubuntu24.04` + 宿主机仲裁复测 | **PASS**：非 `*_io.hpp` 零 `nlohmann` 泄漏；`.clang-format` 零改动；`clang-format --dry-run --Werror` 零告警；`ruff check --no-cache src example` 全过 |
| **Gate 4（CLI 契约 / Phase 2 一致性 / `work-identities`）** | `prologue-modeling:ubuntu24.04` | **PASS**：10 留存 / 6 已删 CLI 精确匹配；8 组 **5,695 点 0 ns 差异**；规范化 `"hccl"` 后 `tp2-f1-graph.json` `work-identities` 正常产出 |
| **Gate 5（Python 验证单测 & `action-layouts`）** | `prologue-modeling:ubuntu24.04` | **PASS**：`prologue.verification.tests` **8/8 OK**；`action-layouts` 214 scopes 无 `host_tails` 且保留 `identity`/`events` |
| **Gate 6（量化瘦身与代码墙审计）** | 宿主机仲裁脚本独立重算 | **FAIL**：`files=108` PASS、`worst_wall=34` PASS（但含畸形/双空行）；`tot_l=20,285`、`prod_l=18,216`、`eng_prod_l=16,065`、`probe_prod_l=1,634`、`tot_prod_th=241`、`eng_prod_th=236` 均未达标 |

### 4.2 双审分歧仲裁与纠偏记录

| 议题 | Draft A / Draft B 观点 | 仲裁源码核验与裁决 |
| --- | --- | --- |
| **引擎/总 LOC 门禁校准** | A 建议 `14,600 / 16,600 / 18,600`；B 建议 `14,800 / 16,900 / 18,900` | **采纳 B 的严格算术自洽值（`14,800 / 16,900 / 18,900`）**：独立按 §5 核算 4 模块算术亏空达 `+2,120L`，且 `14,800 + 1,550 + 517 = 16,867 ≈ 16,900`；给 MF-3 真函数拆解与自然空行留出合理余量，仍强制实砍 ≥ 1,265L 样板 |
| **`thread_activity.cpp` `<atomic>` 头** | A 要求删除“未使用的 `<atomic>`” | **驳回（纠偏）**：实查 L97、L109 使用 `std::atomic_ref`，`<atomic>` 为必需头，不可删除 |
| **`json_io.cpp` 清理边界** | A 建议压至 `≤ 14`（含删请求白名单）；B 误称 L232 与 `Expression::make` 重复 | **双项纠偏**：`read_requests`（L194–216）属真外部用户输入边界；`JsonValue` 有 10 处 yyjson 解析错误；L233 `terms.front()` 先于 `Expression::make` 执行，故仅删死 `throw` L301（L232 若删须改 `terms.at(0)`），目标收口至 `≤ 18` |
| **`serving_io.cpp` 枚举分发与 `workers.cpp:44`** | B 建议一并砍 `read_resource_request` L392–441 及部分 `adapters` 检查 | **局部保留防退化**：`serving_io.cpp` 删 10 处内部盘查已可压至 `≤ 8`（保留枚举分发防 UB，保留 L133 单测覆盖）；`workers.cpp:44` 被 `core/serving/tests.cpp:148` 显式覆盖，必须保留 |
| **`tools/serving.cpp` 去 `CostGap` 异常后的退出码** | A/B 均要求 `ServingProgram::run()` 改返回 `std::expected` | **采纳并补齐契约约束**：实查 `prediction.py:102-104` 依赖 `prologue serve` 在 gap 时非零退出触发 `self.gap()`，MF-1 明确要求 `serve_one()` 落盘 gap 后保持 exit 1 |
| **畸形空行、双空行与 `work_features.cpp:254`** | B 发现 4 处机械畸形空行 + 多处双空行 + L254 空指针细节；A 发现 `timing.hpp:43` 等残留 | **全部实核吸收**：畸形空行与全仓 24 处双空行并入 MF-3；L254 空指针兜底、孤立注释与 `NativeSpan` 透传归入非阻塞 `Suggestions` |
