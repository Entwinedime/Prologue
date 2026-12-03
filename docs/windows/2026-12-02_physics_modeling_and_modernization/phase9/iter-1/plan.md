# Phase 9 Iteration 1（`iter-1`）执行计划（定稿）

- **规划窗口**：`2026-12-02_physics_modeling_and_modernization`
- **基线快照**：分支 `physics-modeling-and-modernization`，`HEAD = 131efd5`（Phase 1–8 全部 `PASS` 并已提交推送）
- **规划范围**：**仅覆盖 Phase 9 Iter 1（`iter-1`）**（严禁提前打包 `iter-2` / `iter-3`；不新增业务特性，聚焦全仓统一根 `tests/` 收口、跨闭包死代码/真缺陷收尾、Python 3.11 静态类型精度补齐与排版呼吸感提纯）
- **权威依据**：[`AGENTS.md`](../../../../AGENTS.md)（§1–§2）· [`swarm-workflow.md`](../swarm-workflow.md)（§4 四层宪法）· [`phases/phase-9-repo-quality-polish.md`](../phases/phase-9-repo-quality-polish.md) · Phase 5–8 终版审查交接建议 · `.agents/skills/{modern-cpp,python-dev,codebase-design,ponytail}`
- **实施者**：`p9-1-impl-rN`（`gemini-4-carbon-high`；**严禁自行 `git commit` 或 `git push`**）

---

## 一、双方案独立仲裁摘要（Draft A vs Draft B）

仲裁者（`p9-i1-plan-merge`）已逐条对照 `HEAD = 131efd5` 实时源码、AST 扫描、C++ 引擎追踪生产者（`native.cpp` / `execution_trace.cpp` / `work_features.cpp`）与构建脚本独立核验 `plan.a.md` 与 `plan.b.md`，裁决如下：

| 仲裁议题 | Draft A | Draft B | 实时源码核验与最终裁决 |
| :--- | :--- | :--- | :--- |
| **1. `tests/` 目录布局、命名与共用头** | `tests/engine/*_test.cpp` + `test_support.hpp`；`tests/probes/ascend/*` | `tests/engine/*_tests.cpp`（无共用头）；扁平 `tests/probes/*` | **择优合流**：`tests/probes/` 保持**扁平单层**（B，匹配 `development.md:77` 与当前仅 3 个探针测试文件，不建空壳子目录）；C++ 测试统一采用单数 `*_test.cpp`（A，对齐 `runtime_timing_test.cpp` / `native_calls_test.cpp`，CTest 目标名保持 `prologue_*_tests` 不变）；采纳轻量 `tests/engine/test_support.hpp`（A，≤30L，消除 4 份重复 `require`/`rejects`/手写 `try-catch` 并统一 `main()` 栈展开与错误退出码）；探针测试综合 A+B：补 RAII 临时目录守卫、`main()` `try/catch` 及替换 `native_calls_test.cpp:43` C 数组。 |
| **2. 死符号、未用头、重复别名与 `libssl-dev`** | 漏检 5 处零调用符号、2 条未用 C++ 头、`PredictionAdapter` 重复别名；将 Dockerfile 全部列为非目标 | 检出 C++ 1 处 + Python 4 处零调用符号、2 条未用 C++ 头、`PredictionAdapter` 重复别名与 `modeling/Dockerfile:26` 死包 `libssl-dev` | **全部核实并采纳 B**：全仓交叉引用证实 `ScopeInfo::admits_row_of`、`CostRequirements.reported_reasons`、`WorkerDomain.local_environment`、`HostCostSamples.external_work`（及 `CapturedWorkers` 导入）、`NativeConfiguration.batch_capacity` 均为 0 调用；`service_model.cpp:5` `<type_traits>` 与 `timeline.cpp:6` `<limits>` 确未引用；`verification/{autonomous,structure}.py` 已导入 `PredictionProcess`，直接复用 `prologue.host.workflow.prediction.PredictionAdapter` 可整块删去 `if TYPE_CHECKING: SGLangTask` 过渡壳；全仓 `openssl` 0 命中，清除 `modeling/Dockerfile:26` 死包 `libssl-dev`（其余 3 个 Dockerfile 保持零改动）。同时采纳 A 对 `README.md:31` 同步澄清与清理未追踪空目录 `src/python/prologue/integrations/platforms/ascend/abi`。 |
| **3. 截断轨迹判定（`verification/structure.py:198`）** | `trace.complete or returned in self.completed` | `trace.complete or returned in trace_values` | **采纳 B（修正 A 因果偏差）**：实读 `native.cpp:295-307,516-524` 与 `execution_trace.cpp:82-141` 证实，`execution.jsonl` 先写 `completion` 事件、再由控制 peer 异步回传 `ActionValues`/`ReadResult` 后才写 `action_values`/`state_query`。若截断发生在 `completion` 与回传之间，A 仍会把 `INCOMPLETE` 误升为 `DIFFERENCES`；B 精确覆盖 `trace.complete=True` 缺失报错与 `trace.complete=False` 已回传错值报错、未回传保持 `INCOMPLETE`。 |
| **4. 跨配置物理原语 placement（`contracts.py:137-152`）** | 仅对非 `PEER_PRIMITIVES` 单卡原语跳过 `worker_roles` | 提炼 `is_physical_primitive()` 复用；在 L144 后对全部物理原语提前返回（多卡 peer 交由 L140 与 `LocalPrimitive.session_key` 校验） | **采纳 B 并补齐回退保护**：B 可消除 `LocalPrimitive.matches` 重复逻辑，且允许 2 卡 `full` 部署补采 TP2×PP2（4-rank）中的 2 卡 `hccl_allreduce` 与 PP3（3-rank）中的 2 卡 `p2p_transfer`，同时 4 卡 peer 仍被 L140 与 `LocalPrimitive.session_key` 严格拦截为 `missing_physical_peers`。仲裁另发现：若 `LocalPrimitive` 抛 `EvidenceGap("unbound_primitive_geometry")` 后 `LocalAcquisition.collect` 回退到 `LocalDeviceWork`/`LocalPeerWork`/`LocalPrebuiltHost`，`LocalCut.workers`（`contracts.py:167`）与 `LocalRule.physical_card`（`contracts.py:238`）在卡数不足时会从 `AscendDeployment` 抛出未捕获 `ValueError` 而非 `EvidenceGap`；需在两处补 2 行 `EvidenceGap("missing_physical_workers", ...)` 守卫使回退链路完全闭合。 |
| **5. `_norm()` `head_dim` 回退（`primitive_recipes.py:131`）** | `model.get("head_dim") or model["hidden_size"] // model["num_attention_heads"]` | 附带 `"num_attention_heads" in model` 保护，避免缺键 `KeyError` | **采纳 B**：使用 `model.get("head_dim") or (model["hidden_size"] // model["num_attention_heads"] if model.get("num_attention_heads") else None)`。 |
| **6. `install_batch_observer` 及裸 `AbstractContextManager` / `observers.py` 签名** | `local_runners.py:63` 漏 `SchedulerBatchHostTiming` 与 `NativeHostSamples`；检出 4 处裸 `AbstractContextManager`（含 `capture.py:376`、`calls.py:108 -> [Any]`）与 `observers.py:411,429` `operation: JsonObject` | `local_runners.py:63` 误将 `probe` 留为 `LocalProbe`；漏检 `capture.py:376` 与 `observers.py:411,429`；将 `calls.py:108` 误标为 `[None]` | **按实时源码逐处纠偏**：`local_runners.py:63` 两个实际调用方为 `SchedulerBatchObservation` 与 `SchedulerBatchHostTiming`（均不继承 `LocalProbe`），`FlowScopes` 与 `NativeHostSamples` 均继承 `ServingCuts`，精确签名为 `probe: "SchedulerBatchObservation | SchedulerBatchHostTiming", model: NativeModelObservation | NativeHostSamples, scheduler: ServingCuts`；`calls.py:108` 因子类 `timing.py:184` 返回 `AbstractContextManager[JsonObject] \| AbstractContextManager[None]` 须标 `AbstractContextManager[Any]`，`calls.py:111,114` 与 `runtimes/pytorch/capture.py:376` 均标 `AbstractContextManager[None]`；采纳 A 的 `observers.py:411,429`（实核全部调用方均传 `JsonObject` 字典）与 B 的 `staging.py:182` 补 `encoding="utf-8"`。 |
| **7. 微排版空行与依赖 `data/` 单测守卫** | 检出全部 18 处块头后多余空行（含 `if`/`class`）；为 `test_sglang_primitives.py` 2 处读 `data/physics-probing` 用例加 `@skipUnless` | 仅列 11 处 `def` 后空行；基线 AST 统计精确（`LOC=29,467`、`SLOC=24,511`、`isinstance=51`、`funcs=1,787`） | **合并精确结果**：基线表采用经 `prologue-modeling` 独立复测精确值；WP-5 清除全部 **18** 处块头后多余空行（17 处紧接代码 + `budget.py:50`）；采纳 A 为 `test_sglang_primitives.py` 2 处依赖 gitignored `data/physics-probing/` 的用例补 `@skipUnless`（本机有数据时不跳过，干净检出时不崩）。 |

---

## 二、全仓实时基线快照（`HEAD = 131efd5`）

在只读隔离容器（`prologue-modeling:ubuntu24.04`，Python 3.12.3 + GCC 13.3.0）及宿主机 `ruff` 下独立复测确认（排除 `docs/windows/`、`third_party/`、`.agents/`、`.personal/`、`docs/note.md`）：

| 区域 | 文件数 | 总 LOC | 非空 SLOC | `throw` | `raise` | `isinstance` | `type() is` | `from __future__` | 未标注函数 | MaxNB | 关键基线事实 |
| :--- | --: | --: | --: | --: | --: | --: | --: | --: | --: | --: | :--- |
| `CMakeLists.txt` + `pyproject.toml` | 2 | 69 | 54 | 0 | 0 | 0 | 0 | 0 | — | — | 根 CMake 经 `PROLOGUE_PROBE_TESTS_ONLY` 调入 `src/probes/ascend` |
| `src/shared/` | 2 | 484 | 465 | 0 | 0 | 0 | 0 | 0 | 0/3 | 30 | `generate_catalog_header.py:22-51`（30L）+ `performance_catalog.json`（387L） |
| `src/engine/`（生产） | 84 | 15,465 | 13,613 | 166 | 0 | 0 | 0 | 0 | — | 33 | 33/33 `core/`+`adapters/` 非 `*_io.hpp` 头零 `nlohmann`；含 1 零调用方法、3 未用头 |
| `src/engine/`（**遗留测试**） | **4** | **1,834** | **1,712** | 11 | 0 | 0 | 0 | 0 | — | **34** | 散落 `core/{graph,performance,templates,serving}/tests.cpp` |
| `src/probes/`（生产） | 14 | 1,550 | 1,337 | 4 | 0 | 0 | 0 | 0 | — | 27 | `ascend/CMakeLists.txt` 混编测试目标与 `PROLOGUE_PROBE_TESTS_ONLY` |
| `src/probes/ascend/tests/`（**遗留测试**） | **3** | **285** | **251** | 2 | 0 | 0 | 0 | 0 | — | 25 | `ascend_hal_stub.cpp` + `native_calls_test.cpp` + `runtime_timing_test.cpp` |
| `src/python/`（生产） | 131 | 29,467 | 24,511 | 0 | 316 | 51 | 0 | 0 | 0/1,787 | **43** | 含 4 零调用方法、1 冗余包装、2 重复别名、12 处签名失准、4 处裸 `AbstractContextManager`、18 处块头后空行；本地残留空目录 `platforms/ascend/abi` |
| `src/python/`（**遗留测试**） | **1** | **168** | **146** | 0 | 0 | 0 | 0 | 0 | 0/9 | 16 | `verification/tests.py`（相对导入 + CWD 敏感路径） |
| `tests/python/`（既有根测试） | 2 | 1,420 | 1,306 | 0 | 1 | 0 | 0 | 0 | 0/48 | **59** | `test_host_orchestration.py`（59L 墙）+ `test_sglang_primitives.py`（47L 墙，2 用例裸读 gitignored `data/`） |
| `example/` + `docker/` + `docs/design/` + `README.md` | 20 | 1,499 | 1,178 | 0 | 5 | 0 | 0 | 0 | 0/4 | — | `example/coarse_graph/run.py` 含冲突 `--deployment`；`modeling/Dockerfile:26` 残余 `libssl-dev` |

---

## 三、统一根 `tests/` 迁移清册与构建解耦设计

### 3.1 全量测试迁出与提纯映射（8 迁入 + 2 既有 = 10 份正式测试 + `test_support.hpp` + 2 份测试 CMake）

> **四层信噪比审计结论**：全部 10 份测试均聚焦真实算法、因果/并发不变量、18 原语 round-trip 与真实外部/C-ABI 边界，**无成片人为畸形负例废桩**；本轮彻底清零 `src/` 下遗留测试（`8 → 0`），消除 C++ 测试样板重复、修复临时目录泄漏与 CWD 脆弱性、打散长代码墙并补齐 WP-3 回归用例。

| 当前路径（`131efd5`） | 行数 | 目标路径（Iter 1 终态） | 运行器 / CTest 目标 | 迁移与四层提纯动作 |
| :--- | --: | :--- | :--- | :--- |
| `src/engine/core/graph/tests.cpp` | 475 | `tests/engine/graph_test.cpp` | CTest: `prologue_graph_tests` | 迁出并删原文件；复用 `test_support.hpp`（`require`、`run_tests`）；拆 2 处 >28L 墙（原 L120-152、L321-349 → ≤28L） |
| `src/engine/core/performance/tests.cpp` | 426 | `tests/engine/performance_test.cpp` | CTest: `prologue_performance_tests` | 迁出并删原文件；复用 `test_support.hpp`（消去 2 处手写 `try/catch`）；归整 `#include "core/graph/graph.hpp"`（原 L9）至项目头区块；拆 3 处 >28L 墙（原 L120-153、L180-208、L343-371 → ≤28L） |
| `src/engine/core/templates/tests.cpp` | 583 | `tests/engine/templates_test.cpp` | CTest: `prologue_templates_tests` | 迁出并删原文件；复用 `test_support.hpp`（消去 `require`/`rejects`/L39-45 手写 `try/catch`）；拆 7 处 >28L 墙（原 L101-131、L219-248、L379-412、L414-445、L447-475、L507-538、L540-569 → ≤28L） |
| `src/engine/core/serving/tests.cpp` | 350 | `tests/engine/serving_test.cpp` | CTest: `prologue_serving_tests` | 迁出并删原文件；复用 `test_support.hpp`（消去 `require`/`rejects`）；拆 1 处 >28L 墙（原 L136-164 → ≤28L） |
| `src/probes/ascend/tests/ascend_hal_stub.cpp` | 8 | `tests/probes/ascend_hal_stub.cpp` | `test_ascend_hal`（`OUTPUT_NAME ascend_hal`） | 迁出并删原目录 `src/probes/ascend/tests/`；纳入 `clang-format` 校验 |
| `src/probes/ascend/tests/native_calls_test.cpp` | 91 | `tests/probes/native_calls_test.cpp` | CTest: `native_calls_test`（需 CANN 头） | 迁出并删原文件；将 L43 `constexpr char variable[]` 改为 `constexpr auto variable = "PROLOGUE_NATIVE_RUNTIME_DIR";`；为临时目录 `directory` 补 tiny RAII 析构清理守卫；补 `main()` `try/catch` 打印 `stderr` 返回 `1` 并保证栈展开不泄漏 `/tmp/native-calls-*` |
| `src/probes/ascend/tests/runtime_timing_test.cpp` | 186 | `tests/probes/runtime_timing_test.cpp` | CTest: `runtime_timing_test` | 迁出并删原文件；补 `main()` `try/catch` 打印 `stderr` 返回 `1`，保证失败时 `Capture::~Capture()` 正常栈展开清理 `/tmp/prologue-timing-test-*` |
| `src/python/prologue/verification/tests.py` | 168 | `tests/python/test_verification.py` | `unittest discover -s tests/python` | 迁出并删原文件；相对导入改为绝对导入 `prologue.verification.*`；移除已删 `compare_boundary_order` 的 `ContextValues()` 参数；修复 L157 `run_path("example/coarse_graph/azure_workload.py")` 为基于 `ROOT = Path(__file__).resolve().parents[2]` 的绝对路径；补截断轨迹回归用例；纳入 `ruff format` |
| `tests/python/test_host_orchestration.py`（既有） | 603 | 原位保留并润色 | `unittest discover -s tests/python` | 拆 2 处 >30L 墙（L126-184 59L、L517-557 41L → ≤30L）；补 WP-3 4 项回归快测（`_norm` 隐式 `head_dim`、`primitive_sources` 并集、CLI 参数前置拒收、跨配置物理原语 placement 正/负与回退断言） |
| `tests/python/test_sglang_primitives.py`（既有） | 817 | 原位保留并润色 | `unittest discover -s tests/python` | 拆 7 处 >30L 夹具墙（L101-132、L323-361、L468-499、L527-564、L594-632、L677-723、L753-784 → ≤30L）；为 2 处读取 gitignored `data/physics-probing` 用例（L138、L753）补精确 `@skipUnless(...)`（本机存在数据时正常执行不跳过） |

### 3.2 目标目录与纯生产 CMake 分层架构

```text
CMakeLists.txt                   # 根入口：src/engine -> tests/engine -> (PROLOGUE_BUILD_PROBES: src/probes/pytorch + tests/probes)
src/engine/CMakeLists.txt        # 100% 纯生产：yyjson, prologue_performance_catalog, prologue_core, prologue_sglang, prologue
src/probes/ascend/CMakeLists.txt # 100% 纯生产：prologue_ascend_observer, prologue_ascend_weights（删 PROLOGUE_PROBE_TESTS_ONLY 与测试块）
src/probes/pytorch/CMakeLists.txt# 100% 纯生产：prologue_gloo
tests/
├── engine/
│   ├── CMakeLists.txt           # 4 个引擎 CTest 目标：prologue_{performance,graph,templates,serving}_tests
│   ├── test_support.hpp         # ≤30L 轻量工具：require()、expect_throw<E>()、run_tests()
│   ├── graph_test.cpp
│   ├── performance_test.cpp
│   ├── serving_test.cpp
│   └── templates_test.cpp
├── probes/
│   ├── CMakeLists.txt           # 双模式入口：① 由根 CMakeLists.txt 引入；② 在无 nlohmann_json 的 GCC 11.4 探针镜像独立 cmake -S tests/probes 构建
│   ├── ascend_hal_stub.cpp
│   ├── native_calls_test.cpp
│   └── runtime_timing_test.cpp
└── python/
    ├── test_host_orchestration.py
    ├── test_sglang_primitives.py
    └── test_verification.py
```

**关键构建与镜像解耦约束**：
1. **`src/probes/ascend/CMakeLists.txt` 纯生产化**：删除 `PROLOGUE_PROBE_TESTS_ONLY` 与全部测试目标（原 L11–12、L20–46），对空 `PROLOGUE_ASCEND_INCLUDE_DIR` 做显式 `message(FATAL_ERROR ...)`；保留生产库 `prologue_ascend_observer`（正常导出 `dlsym` 供 `LD_PRELOAD`）与 `prologue_ascend_weights`。`docker/images/sglang/Dockerfile:20-29` **零改动直接兼容**且不再夹带测试源码。
2. **`tests/probes/CMakeLists.txt` 双模式支持**：
   - 经 `get_filename_component(PROLOGUE_ASCEND_PROBE_DIR "${CMAKE_CURRENT_SOURCE_DIR}/../../src/probes/ascend" ABSOLUTE)` 定位生产探针源码；
   - 独立配置（`CMAKE_SOURCE_DIR STREQUAL CMAKE_CURRENT_SOURCE_DIR`，用于无 `nlohmann_json 3.11` 的 `prologue-phase3-probes:local` GCC 11.4 镜像）时声明 `project(prologue_probe_tests LANGUAGES CXX)`、C++23、`PROLOGUE_SANITIZER`（`none|asan_ubsan|tsan`）、`PROLOGUE_ASCEND_INCLUDE_DIR` 与 `enable_testing()`；由根 `CMakeLists.txt` 引入时直接继承根工程配置，避免重复追加编译/链接选项；
   - 始终构建 `runtime_timing_test`（`runtime_timing_test.cpp` + `${PROLOGUE_ASCEND_PROBE_DIR}/runtime_timing.cpp`，定义 `PROLOGUE_TIMING_TEST`，`add_test` 保持 `env LD_PRELOAD=`）；
   - 当 `PROLOGUE_ASCEND_INCLUDE_DIR` 非空时，构建测试专用共享库 `test_ascend_observer`（带 `{ local: dlsym; };` version-script 以兼容 Sanitizer 启动期 `dlsym`）、`test_ascend_hal`（`OUTPUT_NAME ascend_hal`）及 `native_calls_test`（`add_test` 保持 `env LD_PRELOAD= LD_LIBRARY_PATH=$<TARGET_FILE_DIR:test_ascend_hal>`）。

---

## 四、Iter 1 优先级工作包清单（WP-1 ~ WP-5）

### WP-1（P0）：统一根 `tests/` 迁移、CMake 生产/测试解耦与测试质量收口（第一层 + 第四层）

1. **全量迁移与 `src/` 净空**：
   - 按 §3.1 迁出全部 8 份遗留测试并删除原路径（含删除空目录 `src/probes/ascend/tests/`）；
   - 删除本地未追踪空目录 `src/python/prologue/integrations/platforms/ascend/abi`（若存在且为空）。
2. **CMake 重构**：
   - [`CMakeLists.txt:26-33`](file:///home/prologue/CMakeLists.txt#L26-L33)：保留 `PROLOGUE_SANITIZER`、`PROLOGUE_BUILD_PROBES`、`PROLOGUE_ASCEND_INCLUDE_DIR` 选项；在 `add_subdirectory(src/engine)` 后加入 `add_subdirectory(tests/engine)`；在 `if(PROLOGUE_BUILD_PROBES)` 内移除 `set(PROLOGUE_PROBE_TESTS_ONLY ON)` 与 `add_subdirectory(src/probes/ascend)`，改为 `add_subdirectory(src/probes/pytorch)` 与 `add_subdirectory(tests/probes)`；
   - [`src/engine/CMakeLists.txt:77-85`](file:///home/prologue/src/engine/CMakeLists.txt#L77-L85)：删除测试构建与 `add_test` 块，迁入新建 `tests/engine/CMakeLists.txt`（保持 4 个 CTest 名称 `prologue_{performance,graph,templates,serving}_tests` 与 `-Wall -Wextra -Wpedantic -Wconversion -Wshadow` 一致）；
   - [`src/probes/ascend/CMakeLists.txt:11-46`](file:///home/prologue/src/probes/ascend/CMakeLists.txt#L11-L46)：按 §3.2 纯生产化；
   - 新建 `tests/probes/CMakeLists.txt`（按 §3.2 实现双模式构建）。
3. **测试代码按四层宪法提纯**：
   - 新建 `tests/engine/test_support.hpp`（≤30L，提供 `require`、`expect_throw<Exception>`、`run_tests`），在 4 份 `tests/engine/*_test.cpp` 中复用并完成 §3.1 全部代码墙拆解与 `performance_test.cpp` include 归整；
   - 按 §3.1 润色 `tests/probes/{native_calls_test,runtime_timing_test}.cpp` 与 `tests/python/{test_verification,test_host_orchestration,test_sglang_primitives}.py`。
4. **文档同步**：
   - [`docs/design/development.md:75-93`](file:///home/prologue/docs/design/development.md#L75-L93)：在 CTest 表中补列可选 `native_calls_test`（提供 `PROLOGUE_ASCEND_INCLUDE_DIR` 时启用，且支持在探针镜像内独立配置 `tests/probes`），并注明 `clang-format` 校验覆盖 `src/` 与 `tests/{engine,probes}/`。

---

### WP-2（P1）：全仓零调用死符号、跨闭包重复接缝与死依赖清理（第二层）

逐项均经 `131efd5` 全仓交叉引用证实 **0 活动调用者** 或 **明确单源替代**：

| 序号 | 精确锚点 | 清理动作与依据 |
| :---: | :--- | :--- |
| 2.1 | [`src/engine/core/graph/types.hpp:179`](file:///home/prologue/src/engine/core/graph/types.hpp#L179)、[`types.cpp:119-123`](file:///home/prologue/src/engine/core/graph/types.cpp#L119-L123) | 删除零调用方法 `ScopeInfo::admits_row_of(...)` |
| 2.2 | [`src/engine/core/performance/performance_io.cpp:10,442,515-528`](file:///home/prologue/src/engine/core/performance/performance_io.cpp#L10)、[`service_model.cpp:5`](file:///home/prologue/src/engine/core/performance/service_model.cpp#L5)、[`src/engine/core/serving/execution/timeline.cpp:6`](file:///home/prologue/src/engine/core/serving/execution/timeline.cpp#L6) | 删除 3 条未用标准库 `#include`（`<type_traits>` ×2、`<limits>` ×1）；将 `invocation_document()` 定义上移并入首个匿名 `namespace`，删 L442 前向声明与多余第二段匿名 `namespace`（P6-S2） |
| 2.3 | [`src/engine/core/serving/execution/timeline.hpp:41`](file:///home/prologue/src/engine/core/serving/execution/timeline.hpp#L41)、[`src/engine/core/templates/library.cpp:6-8`](file:///home/prologue/src/engine/core/templates/library.cpp#L6-L8)、[`src/engine/core/graph/types.cpp:3-5`](file:///home/prologue/src/engine/core/graph/types.cpp#L3-L5)、[`graph_io.hpp:58-60`](file:///home/prologue/src/engine/core/graph/graph_io.hpp#L58-L60) | 删除 `Timeline::replay()` 删后遗留的孤立注释（P6-S1）及 3 处标准头块内/成对声明间多余单空行（P6-S2） |
| 2.4 | [`src/python/prologue/host/performance/requirements.py:398-408`](file:///home/prologue/src/python/prologue/host/performance/requirements.py#L398-L408) | 删除零调用静态方法 `CostRequirements.reported_reasons(...)` |
| 2.5 | [`src/python/prologue/integrations/frameworks/sglang/acquisition/contracts.py:62-64`](file:///home/prologue/src/python/prologue/integrations/frameworks/sglang/acquisition/contracts.py#L62-L64) | 删除零调用类方法 `WorkerDomain.local_environment(...)` |
| 2.6 | [`src/python/prologue/integrations/frameworks/sglang/acquisition/host_samples.py:7,106-126`](file:///home/prologue/src/python/prologue/integrations/frameworks/sglang/acquisition/host_samples.py#L106-L126) | 删除零调用类方法 `HostCostSamples.external_work(...)` 并移除随之无用的 `CapturedWorkers` 导入（L7） |
| 2.7 | [`src/python/prologue/integrations/frameworks/sglang/shared/configuration.py:67-73`](file:///home/prologue/src/python/prologue/integrations/frameworks/sglang/shared/configuration.py#L67-L73) | 删除零调用静态方法 `NativeConfiguration.batch_capacity(...)` |
| 2.8 | [`src/python/prologue/verification/contents.py:55-58`](file:///home/prologue/src/python/prologue/verification/contents.py#L55-L58)、[`structure.py:68-69`](file:///home/prologue/src/python/prologue/verification/structure.py#L68-L69) | 删除冗余往返包装 `ActionIdentity.group(...)`，`structure.py:69` 直接写为 `group = self.case.groups[rank]`（P5-S4） |
| 2.9 | [`src/python/prologue/verification/contents.py:274-276`](file:///home/prologue/src/python/prologue/verification/contents.py#L274-L276)、[`structure.py:206`](file:///home/prologue/src/python/prologue/verification/structure.py#L206)、`tests/python/test_verification.py` | 移除 `compare_boundary_order` 未使用的 `contexts: ContextValues` 形参及调用实参（保留 `contents.py:10` `ContextValues` 导入因 L33 `logical_key` 仍用，P5-S2） |
| 2.10 | [`src/python/prologue/verification/autonomous.py:4,9,13,17,28-32`](file:///home/prologue/src/python/prologue/verification/autonomous.py#L28-L32)、[`structure.py:13,15`](file:///home/prologue/src/python/prologue/verification/structure.py#L13-L15)、[`common.py:8,16`](file:///home/prologue/src/python/prologue/verification/common.py#L8-L16) | 消除 Phase 5 过渡期重复类型别名：`autonomous.py` 与 `structure.py` 统一从 `prologue.host.workflow.prediction` 导入权威 `PredictionAdapter`（顺带清理 `autonomous.py` 随之无用的 `Callable`/`TYPE_CHECKING`/`TypeAlias`/`TemplateCatalog` 及 `if TYPE_CHECKING: SGLangTask`）；`verification/common.py` 改由 `from prologue.common.capture import JsonObject as JsonObject` 复导并清理 L8 无用的 `Any`/`TypeAlias` |
| 2.11 | [`example/coarse_graph/run.py:19,36-40`](file:///home/prologue/example/coarse_graph/run.py#L19)、[`README.md:31`](file:///home/prologue/README.md#L31) | 删除 `run.py` 与只读 `libraries` 挂载/`--runtime runc` 冲突的 `--deployment` 参数及转发块（P5-S1）；在 `README.md:31` 将带 `--deployment` 补采说明明确区分指向 `prologue-cli predict explore --deployment ...` |
| 2.12 | [`docker/images/modeling/Dockerfile:26`](file:///home/prologue/docker/images/modeling/Dockerfile#L26) | 删除 Phase 6 摘除 `OpenSSL::Crypto` 后全仓零引用的死构建包 `libssl-dev`（其余 3 份 Dockerfile 保持零改动） |

---

### WP-3（P1）：跨闭包真实缺陷修复与 Phase 5–8 移交收口（第一层 + 第三层）

| 序号 | 精确锚点 | 根因与最小精准改法 | 对应回归测试 |
| :---: | :--- | :--- | :--- |
| 3.1 | [`sglang/acquisition/contracts.py:33-37,137-152,167-174,238-241`](file:///home/prologue/src/python/prologue/integrations/frameworks/sglang/acquisition/contracts.py#L137-L152)、[`primitive_recipes.py:7,20,30-37`](file:///home/prologue/src/python/prologue/integrations/frameworks/sglang/acquisition/primitive_recipes.py#L30-L37) | **跨配置物理原语 placement 精准化（P8-S5）**：① 在 `contracts.py` 提炼唯一判定函数 `is_physical_primitive(query: JsonObject) -> bool`（查 `load_catalog_document()["primitives"]` 且排除 `host_interval`/`config_residual`，纳入 `__all__`），`LocalPrimitive.matches()` 直接复用并删 `primitive_recipes.py:7` 无用 `load_catalog_document` 导入；② `SGLangPlacement.check_local_placement` 在完成 L139-144 `work == "collective"` `missing_physical_peers` 检查后，若 `is_physical_primitive(query)` 为真则提前 `return`，避免少卡 `full` 部署探索多卡配置的 Tier 1/3 单卡物理原语或适配当前卡数的 2 卡 `hccl_allreduce`/`p2p_transfer` 时被 `worker_roles` 误拦为 `missing_physical_workers`（多卡 peer 物理卡数仍由 L140 与 `LocalPrimitive.session_key` 严格拦截；模板与残差规则保留完整 `worker_roles` 守卫）；③ 在 `LocalCut.workers`（L168 前）与 `LocalRule.physical_card`（L240 前）补充卡数不足时的 `EvidenceGap("missing_physical_workers", ...)`，避免物理原语无法反演回退到 `LocalDeviceWork`/`LocalPeerWork`/`LocalPrebuiltHost` 时从 `AscendDeployment` 抛未捕获 `ValueError` | `tests/python/test_host_orchestration.py` 增 1 项快测：2 卡 `full` 部署放行 4-rank `dense_gemm` 与 2-peer `hccl_allreduce`，继续拒收 4-rank `config_residual` 与 4-rank `collective`，且验证不足卡回退 `LocalCut.workers` 抛 `EvidenceGap("missing_physical_workers")` |
| 3.2 | [`sglang/acquisition/primitive_recipes.py:131`](file:///home/prologue/src/python/prologue/integrations/frameworks/sglang/acquisition/primitive_recipes.py#L131) | **QK-norm `head_dim` 隐式回退（P8-S1）**：对齐 L257 `_heads()`，候选宽度改为 `[model["hidden_size"], model.get("head_dim") or (model["hidden_size"] // model["num_attention_heads"] if model.get("num_attention_heads") else None)]` | `tests/python/test_host_orchestration.py` 补无显式 `head_dim` 模型的 `rmsnorm` 反演断言 |
| 3.3 | [`host/libraries/increment.py:195`](file:///home/prologue/src/python/prologue/host/libraries/increment.py#L195) | **增量来源表并集稳健化（P8-S4a）**：改为 `fitted["primitive_sources"] = sorted(set(fitted["primitive_sources"]) \| primitive_sources)`，防止覆盖 `merge_fitted_costs` 保留的既有来源 | `tests/python/test_host_orchestration.py` 增量池化用例补历史来源并集断言 |
| 3.4 | [`host/cli.py:117-133`](file:///home/prologue/src/python/prologue/host/cli.py#L117-L133) | **CLI 缺参/冲突参数前置校验（P8-S4b）**：将 `if args.deployment is not None: require(...)` 与 `elif any(...): args.parser.error("acquisition allowances require --deployment")` 移至构造 `ExplorationTask(..., read_json(args.input))` 之前，确保非法组合立即报错退出 `2` 而不触发文件读取或镜像检查 | `tests/python/test_host_orchestration.py` `HostCliAndWorkflowTests` 补 2 条带不存在 `--input` 路径的前置拒收断言（退出码 `2`） |
| 3.5 | [`verification/structure.py:195-199`](file:///home/prologue/src/python/prologue/verification/structure.py#L195-L199) | **截断轨迹未完成动作结果判定（P5-S5）**：L198 改为 `if key in native_values and (trace.complete or returned in trace_values) and native_values[key] != predicted_value:`（对应 `native.cpp:295-307,516-524` 异步回传顺序），保持未回传在途动作为 `INCOMPLETE` 且仍如实捕获完整轨迹缺值与截断轨迹已回传错值 | `tests/python/test_verification.py` 补 1 条截断轨迹回归用例（缺 `action_values` 保持 `INCOMPLETE`，错值报 `DIFFERENCES`） |
| 3.6 | [`src/engine/tools/commands.cpp:189-198`](file:///home/prologue/src/engine/tools/commands.cpp#L189-L198) | **`join_observation` 统一使用 `std::unexpected` 错误流（P6-S3）**：将 `throw TemplateGap(...)` 改为 `return std::unexpected(Json{ { "status", "unbound_evidence_resource" }, { "resource", graph_json(joined.error()) } });`，与 `serve_one()` 统一走 `Result` 返回，保持 `stderr` JSON 与退出码 `1` 逐字节不变（保留 `main()` L349 `catch` 承接 `template_io.cpp:296,451`；引擎生产 `throw` `166 → 165`） | Gate 5 离线实测 `prologue join-observation` 缺资源退出码 `1` 且 `stderr` 输出 `unbound_evidence_resource` JSON |

---

### WP-4（P2）：Python 3.11 静态类型精度与同模块导入规整（第四层）

零运行期语义变更，全仓清零经源码与 AST 证实的类型标注失准、裸 `AbstractContextManager` 与重复导入：

1. **合并 4 处 `sglang/shared/` 同模块绝对+相对导入混用**（P7A-S1）：
   - `src/python/prologue/integrations/frameworks/sglang/shared/{disaggregated_calls.py:13,15, resources.py:11,13, selection.py:16,19, transport.py:12,15}` → 合并为单条 `from .calls import ActionCall, CallSegments`。
2. **参数化全仓仅剩的 4 处裸 `AbstractContextManager`**：
   - [`sglang/shared/calls.py:108,111,114`](file:///home/prologue/src/python/prologue/integrations/frameworks/sglang/shared/calls.py#L108-L114)：`enclosing` → `AbstractContextManager[Any]`（匹配子类 `timing.py:184` 的 `JsonObject | None`），`auxiliary`、`fragment` → `AbstractContextManager[None]`；
   - [`runtimes/pytorch/capture.py:376`](file:///home/prologue/src/python/prologue/integrations/runtimes/pytorch/capture.py#L376)：`service_scope: Callable[[dict], AbstractContextManager[None]]`（匹配全部两个调用方 `AscendMarkers.service_scope` 与 `NativeHostSamples.protocol_service`）。
3. **修正全仓 12 处实测静态类型签名失准**（P7B-S2 + P8-S3 + 仲裁逐行复核）：
   - [`host/libraries/release.py:227`](file:///home/prologue/src/python/prologue/host/libraries/release.py#L227)：`routed_costs` 返回类型改为 `tuple[dict, dict[str, list[dict]]]`；
   - [`host/performance/requirements.py:422`](file:///home/prologue/src/python/prologue/host/performance/requirements.py#L422)：`MeasuredWork.uncovered(self, queries: Iterable[Wire], model: ModelRunner | None = None, directory: Path | None = None) -> dict[int, str]`（在 L428 `self.exact is None` 分支补充 `assert model is not None and directory is not None`）；
   - [`sglang/observation/worker_layout.py:3,227,237`](file:///home/prologue/src/python/prologue/integrations/frameworks/sglang/observation/worker_layout.py#L227-L237)：顶部导入 `Collection`，`roles(..., sites: Collection[str], ...)`（兼顾 `observers.py:102` 的 `set[str]` 与 `local_runners.py:486` 的 `dict[str, str]`），`environment(..., roles: dict[str, JsonObject], ...)`；
   - [`sglang/observation/staging.py:14,163,166,182`](file:///home/prologue/src/python/prologue/integrations/frameworks/sglang/observation/staging.py#L163-L182)：顶部导入 `TextIO`，`self.lease: TextIO | None = None`，`acquire(self, handle: TextIO) -> None`，L182 `self.device.open("a", encoding="utf-8")`；
   - [`sglang/observation/local_runners.py:63`](file:///home/prologue/src/python/prologue/integrations/frameworks/sglang/observation/local_runners.py#L63)：`install_batch_observer(probe: "SchedulerBatchObservation | SchedulerBatchHostTiming", model: NativeModelObservation | NativeHostSamples, scheduler: ServingCuts) -> None`；
   - [`sglang/observation/kv_scopes.py:434-436`](file:///home/prologue/src/python/prologue/integrations/frameworks/sglang/observation/kv_scopes.py#L434-L436)：`pages: Mapping[int, int]`，返回类型改为 `list[tuple[int, JsonObject, int, int]]`；
   - [`sglang/observation/observers.py:243,411,429`](file:///home/prologue/src/python/prologue/integrations/frameworks/sglang/observation/observers.py#L243)：`install(..., shard_transport: "type[ShardTransport] | None")`；`event(self, operation: JsonObject, *, query: bool = False)` 与 `read_capacity(self, operation: JsonObject, ...)`；
   - [`sglang/observation/timing.py:155,270`](file:///home/prologue/src/python/prologue/integrations/frameworks/sglang/observation/timing.py#L155)：`operand: CollectiveOperand | None`、`body_signature: Signature | None`；
   - [`sglang/observation/communications.py:402`](file:///home/prologue/src/python/prologue/integrations/frameworks/sglang/observation/communications.py#L402)：`implementation: JsonObject | None`；
   - [`sglang/acquisition/local_recipes.py:243`](file:///home/prologue/src/python/prologue/integrations/frameworks/sglang/acquisition/local_recipes.py#L243)：`sequence_capacity: int | None`。

---

### WP-5（P2）：全仓排版节奏与视觉呼吸感清扫（第四层）

零逻辑改动，使全仓生产 Python 与 `src/shared` 达到 `MaxNB ≤ 27`（当前 `43`）、测试 Python `MaxNB ≤ 30`（当前 `59`）、C++ 测试 `MaxNB ≤ 28`（当前 `34`）：

1. **清除全仓 18 处经 AST 核实的块头后多余空行**（17 处紧接代码 + 1 处 `budget.py:50`）：
   - `host/libraries/release.py:159`、`host/acquisition/budget.py:50`、`host/workflow/prediction.py:221`（P8-S2）；
   - `sglang/acquisition/host_samples.py:310`、`sglang/control/resources.py:160`、`sglang/shared/batches.py:23`；
   - `sglang/observation/{call_ports.py:251, communications.py:462, observers.py:41,53,74,84,244,279, pipeline.py:254, serving.py:36, staging.py:295, window.py:228}`。
2. **修正注释间隔与顶层双空行**（P7A-S2 + P8-S2）：
   - `host/performance/solver.py:284` 与 `host/performance/fitting.py:331` 独立注释上方各补一行空行；
   - `runtimes/pytorch/control.py:22-23` 两条顶层 `TypeAlias` 间双空行收为单空行。
3. **打散全仓剩余 >27L 生产 Python 代码墙**（P5-S3 + 实时全扫）：
   - `verification/structure.py:109-151`（43L `read()` `match` 分支按控制/动作/协议/完成归组补空行 → ≤27L）；
   - `verification/contents.py:157-184`（27L `snapshot()` 端口段间补空行）；
   - `verification/case.py:186,238-244`（`pd_links()` 初始化与主循环间、`cpu_links()` 内嵌 `def point`/`def call` 前补空行）；
   - `sglang/acquisition/primitive_recipes.py:211-243`（33L `_tensor_geometry()` `match name:` 按算子族补空行 → ≤27L）；
   - `src/shared/generate_catalog_header.py:22-51`（30L `generate()` 按枚举/键/表/写入分段补空行 → ≤27L）。

---

## 五、明确非目标与边界守门（Explicit Non-Goals）

1. **禁止新增业务特性、CLI 子命令或改动跨语言 wire/schema 契约**；严禁修改 `.clang-format`、`third_party/`、`.personal/`、`docs/note.md`、`build/`、`data/`。
2. **禁止调整 FA3 `fa3_api_envelope` 与前置 Host 准备段双计口径**（Phase 7B Sug #1 属 910B3 真机建模决策，留归 Phase 10）。
3. **禁止误删 `PredictionSession`（`host/workflow/prediction.py:418`）与 `serve-batch`**：二者为面向 Phase 10 批量工作负载评估的常驻引擎公共接口。
4. **禁止改动推理/控制/基础镜像 Dockerfile**：除 WP-2.12 移除 `docker/images/modeling/Dockerfile:26` 死包 `libssl-dev` 外，`docker/images/{base/sglang,sglang,control}/Dockerfile` 保持零改动。
5. **禁止膨胀内部防御或人为畸形负例测试**：生产 `throw`（`src/engine` ≤ 165、`src/probes` ≤ 4）、`raise`、`isinstance` 不得出现无正当外部边界理由的净增（WP-3.1 `LocalCut.workers` / `physical_card` 2 处 `EvidenceGap` 属真实物理部署边界转换，且被 WP-2 删除零调用路径与保持零兄弟防御平衡）。
6. **禁止在 Iter 1 越界实施大规模跨文件结构重构或提前规划 `iter-2` / `iter-3`**：如 `platforms/ascend/analysis/` 长函数拆解或 `expression.cpp` / `native.cpp` 内部进一步化简，一律留待 Iter 1 提交收口后由 `iter-2` 在更干净基座上独立评估。
7. **实现者（`p9-1-impl-rN`）严禁自行 `git commit` 或 `git push`**，且严禁在 `/home/prologue` 工作树内残留构建目录或临时文件。

---

## 六、可复现全仓验证门禁（全部 `--runtime runc --network none` + `:ro` 只读挂载）

全部容器编译与临时产物均位于容器内 `/tmp`，确保 `/home/prologue` 零污染：

| 门禁 | 执行环境与精确复现命令 | 通过标准 |
| :--- | :--- | :--- |
| **Gate 1：源码树洁净、格式、Lint 与 AST 量化** | 宿主机 + `prologue-modeling:ubuntu24.04`：<br/>1) `find src -iname '*test*'` 与 `find src -type d -empty`<br/>2) `git diff --exit-code .clang-format` 与 `git diff --check -- CMakeLists.txt src tests example docker docs/design README.md`<br/>3) 建模容器内 `find /repo/src/engine /repo/src/probes /repo/tests/engine /repo/tests/probes -type f \( -name '*.hpp' -o -name '*.cpp' \) \| sort \| xargs clang-format --dry-run --Werror`<br/>4) 宿主机 `/root/.local/bin/ruff check --target-version py311 --no-cache src example tests` 与 `/root/.local/bin/ruff format --check --no-cache tests/python`<br/>5) 建模容器内全量 AST + 死符号扫描（核验：`unann=0`、`future=0`、`type_cmp=0`、`bare_acm=0`、`dup_shared_imports=0`、`blank_after_colon_before_code=0`、`indent_db=0`、`no_utf8=0`、生产 Python + `src/shared` `MaxNB ≤ 27`、`tests/python` `MaxNB ≤ 30`、`tests/{engine,probes}` `MaxNB ≤ 28`、`src/engine` 生产 `throw ≤ 165`；`admits_row_of`/`reported_reasons`/`local_environment`/`external_work`/`batch_capacity`/`ActionIdentity.group`/`PROLOGUE_PROBE_TESTS_ONLY` 在 `src/`、`tests/`、`CMakeLists.txt` 全部 0 命中） | `src/` 下测试文件与空目录均为 **0**；`ruff check` 0 告警；`ruff format --check tests/python` **3 files already formatted**；`clang-format` 全覆盖 `src/` + `tests/` 0 告警；全部静态与死符号指标 100% 达标 |
| **Gate 2：GCC 13.3 引擎 Release / ASan+UBSan / TSan + 33/33 零 JSON 核心头** | `prologue-modeling:ubuntu24.04`（`--rm --runtime runc --network none -v /home/prologue:/repo:ro`，TSan 附加 `--security-opt seccomp=unconfined`）：<br/>• Release：`-DCMAKE_BUILD_TYPE=Release`<br/>• ASan+UBSan：`-DCMAKE_BUILD_TYPE=RelWithDebInfo -DPROLOGUE_SANITIZER=asan_ubsan`<br/>• TSan：`-DCMAKE_BUILD_TYPE=RelWithDebInfo -DPROLOGUE_SANITIZER=tsan`<br/>三套均执行 `cmake -S /repo -B /tmp/b && cmake --build /tmp/b --parallel 8 && ctest --test-dir /tmp/b --output-on-failure`；Release 额外验证 `ldd /tmp/b/prologue` 零 `ssl`/`crypto`，并对全部 33 个 `src/engine/{core,adapters}/**/*.hpp`（排除 `*_io.hpp`）以 `g++ -std=c++23 -E -I/repo/src/engine -I/tmp/b/src/engine/generated` 检索 `nlohmann` | 三套均 **0 编译警告**、**5/5 CTest 全绿**（`prologue_{graph,performance,templates,serving}_tests` + `runtime_timing_test`）；`ldd` 零 `ssl`/`crypto`；**33/33** 非 `*_io.hpp` 头 **0** 处 `nlohmann` 泄漏 |
| **Gate 3：GCC 11.4 探针纯生产 + 独立 `tests/probes`（Release / ASan+UBSan / TSan）** | `prologue-phase3-probes:local`（`--rm --runtime runc --network none -v /home/prologue:/repo:ro`，使用 `bash -c` 保留镜像默认 `ENV LD_PRELOAD`，**严禁用 `bash -lc`**，TSan 加 `--security-opt seccomp=unconfined`）：<br/>1) 纯生产构建：`source /usr/local/Ascend/ascend-toolkit/set_env.sh && cmake -S /repo/src/probes/ascend -B /tmp/p-ascend -DCMAKE_BUILD_TYPE=Release -DPROLOGUE_ASCEND_INCLUDE_DIR=/usr/local/Ascend/ascend-toolkit/latest/include && cmake --build /tmp/p-ascend --parallel` 与 `cmake -S /repo/src/probes/pytorch -B /tmp/p-gloo -DCMAKE_BUILD_TYPE=Release && cmake --build /tmp/p-gloo --parallel`<br/>2) 独立测试构建（Release / `asan_ubsan` / `tsan` 三套）：`cmake -S /repo/tests/probes -B /tmp/pt -DCMAKE_BUILD_TYPE=RelWithDebInfo -DPROLOGUE_ASCEND_INCLUDE_DIR=/usr/local/Ascend/ascend-toolkit/latest/include -DPROLOGUE_SANITIZER=<preset> && cmake --build /tmp/pt --parallel && ctest --test-dir /tmp/pt --output-on-failure` | 生产构建 0 警告产出 `libprologue_ascend_{observer,weights}.so`（`observer` 正常导出 `dlsym`，`weights` 导出 `move_weight_`）与 `libprologue_gloo.so`；三套独立探针测试在默认 `LD_PRELOAD` 下全部 **2/2 CTest PASS**（`runtime_timing_test` + `native_calls_test`），且 `/tmp` 无残留 `native-calls-*` / `prologue-timing-test-*` |
| **Gate 4：Py3.12 / Py3.11 双运行时编译、三镜像隔离、Wheel 与全量单测** | 1) `prologue-modeling:ubuntu24.04`（Py3.12.3，**`cd /tmp` 验证 CWD 无关性**）：<br/>   `PYTHONPYCACHEPREFIX=/tmp/pyc python3 -m compileall -q /repo/src/python /repo/tests/python /repo/example`；<br/>   挂载新鲜 Release 二进制 `PROLOGUE_BINARY=/tmp/b/prologue PYTHONPATH=/repo/src/python python3 -m unittest discover -s /repo/tests/python -v`；<br/>   导入 24 个跨层模块校验 `sys.modules` 严格零 `torch`/`torch_npu`；<br/>   `pip wheel --no-deps --no-build-isolation --no-index /repo -w /tmp/w` 检查 wheel 内容 **0** 份测试文件<br/>2) `prologue-phase3-sglang:local`（Py3.11.15，`bash -c` 保留默认 `LD_PRELOAD`，**`cd /tmp`**）：<br/>   `compileall -q` 全量 3.11 编译；`PYTHONPATH=/repo/src/python python3 -m unittest discover -s /repo/tests/python -v`；核验 `docker/images/sglang/Dockerfile` 全部 `COPY` 源 100% 存在且零测试文件、零 `prologue.host`<br/>3) `prologue-control:stage2-qualified-hooks`（Py3.11.15）：核验 `docker/images/control/Dockerfile` 全部 `COPY` 源存在且 24 控制模块导入零 `torch_npu` | Py3.12 与 Py3.11 全量字节码编译 rc=0；全部 3 套 Python 单测（`test_verification` + `test_host_orchestration` + `test_sglang_primitives`）在 `/tmp` 下零错全绿（本机存在 `data/physics-probing` 时 2 处数据用例须实际运行不跳过；Py3.12 仅 3 项 PyTorch-skip，Py3.11 仅 binary-skip）；wheel 与三镜像隔离零测试泄漏、零越界依赖 |
| **Gate 5：离线核心主线、CLI 与文档完整性回归** | 1) `python3 example/coarse_graph/run.py --help` 确认无 `--deployment`；无 `PYTHONPATH` 校验 `example/coarse_graph/azure_workload.py --help`<br/>2) `prologue-modeling:ubuntu24.04` 离线复核：`prologue-cli`（`python3 -m prologue`）12 子命令 `--help` 全通过；`predict explore --input /nonexistent.json --libraries /tmp/l --binary /tmp/b --timeout 1 --card-budget-seconds 1` 直接退出码 `2` 拒收；`prologue join-observation` 缺资源时退出码 `1` 且 `stderr` 输出 `unbound_evidence_resource` JSON；离线复跑 `verify structure --compare-only` 与 `verify autonomous --sealed-prediction`<br/>3) 校验 `docs/design/*.md` + `README.md` 全部相对链接（0 断链、0 跨层引用） | 离线主线回归全绿、CLI/错误契约精确一致、文档零断链 |
