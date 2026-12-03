# Phase 9 Iteration 2 定稿实施计划（`iter-2/plan.md`）

- **仲裁者**：`p9-i2-plan-merge`（对照 `HEAD = 85f1884` 实时源码、工具链与四支柱宪法，独立核验并仲裁合并 `plan.a.md` 与 `plan.b.md`）
- **唯一基线**：分支 `physics-modeling-and-modernization`，`HEAD = 85f1884`（Phase 1–8 及 Phase 9 Iter 1 PASS 已提交推送）
- **规划范围**：**仅限 `iter-2`**（不预规划或夹带 `iter-3`）；严格遵循“**零新功能、零外部合同变更、纯质量提纯**”原则
- **权威依据**：[`AGENTS.md`](../../../../../AGENTS.md)（§1–§2）· [`swarm-workflow.md`](../../swarm-workflow.md)（§4 四支柱宪法）· [`phase-9-repo-quality-polish.md`](../../phases/phase-9-repo-quality-polish.md) · [`phase9/iter-1/reviews/review-r1.md`](../iter-1/reviews/review-r1.md)（§5 交接建议）· `.agents/skills/{modern-cpp,python-dev,codebase-design,ponytail}`

---

## 一、`HEAD = 85f1884` 实测基线与双草案仲裁摘要

### 1.1 全仓精确量化基线（实测于 `85f1884`）

| 区域 | 文件数（C++ / 全部） | LOC | SLOC | `throw` / `raise` | 本轮聚焦质量问题 |
| --- | :---: | ---: | ---: | :---: | --- |
| `src/shared/` | 2 | 487 | 465 | 0 | `generate_catalog_header.py` 仍产出 3 类裸 C 数组而非 `std::array` |
| `src/engine/` | 83 C++ / 84 全 | 15,359 / 15,434 | 13,524 / 13,592 | 165 `throw` | 33/33 域头（30 `core` + 3 `adapters`）零 JSON；2 死成员 + 1 死前向声明；5 个 `*_io.hpp` 泄漏 16 个零外部调用内部函数；27 处引擎未用标准 `#include` + 13 文件包含分组倒置；8 处生产代码绕过 `parse_json`；12 处 JSON 解码临时 `std::string` 拷贝；24 处 29–33L 紧凑段；32 处块首 `{\n\n //` |
| `src/probes/` | 7 C++ / 14 全 | 1,318 / 1,524 | 1,129 / 1,311 | 4 `throw` | GCC 11.4 基线；1 处未用 `<string_view>`；1 处头倒置 + POSIX/C 头混排；1 处裸 C 数组；`dlsym` 热路径重复 4 次构造 `string_view`；模板内重复 `dlopen`；3 处块首 `{\n\n //` |
| `src/python/` | 131 `.py` | 29,423 | 24,487 | 318 `raise` / 51 `isinstance` | `catalog.py` 残存 ~115L 重复求值器与死类（违背 C++/Python SSOT）；默认词表无缓存反复读盘；手写 `_PAYLOAD_AXES` 轴副本与 3 处 `schema_version == 2` 魔数；6 个死 `NativeSymbols`；`contracts.py` 1 死函数 + 4 死重导出 + 1 单调用薄包装；`broker.py` 写而不读 `closing`；`local_recipes.py` 死参数 `phase` + 类属性遮蔽；14 处零散 `json.loads`；5 处重复 `active_owner`；89 处块首 `:\n\n #`；86 处带注解默认参数漏 `=` 空格 |
| `tests/` | 6 engine / 4 probes / 3 py | 3,995 | 3,654 | 6 `throw` / 1 `raise` | `test_support.hpp` 缺呼吸感空行与三元 `throw`；4 份引擎测试头排序倒置；`test_host_orchestration.py:674` 为死函数 `evaluate_model` 唯一调用点 |
| `example/` & 文档 | 3 example / 8 md | — | — | 5 `raise` | 全量文档链接 **0 断链**；仅 `development.md:21`（`bash -lc`）与 `README.md:17-18` 存在口径小差异 |

### 1.2 双草案独立核验与仲裁决策（Draft A vs Draft B）

所有共识与分歧项均已在 `HEAD = 85f1884` 实时源码与隔离容器内逐条复核：

| 议题 | 草案来源 | 独立核验结论与仲裁裁决 |
| --- | --- | --- |
| **`host/performance/catalog.py` 重复求值器与死类** | 仅 B | **采纳 B**：全仓实测 `evaluate_model`/`ExtrapolationPolicy`/`AxisExtrapolation`/`ModelEvaluation` 0 生产调用（仅 `test_host_orchestration.py:674` 1 处），`ByteRule`/`byte_rule`/`PerformanceCatalog.payload` 全仓 0 调用。删 ~115L 死代码，彻底落实 `docs/design/performance.md:28` 单源判定；公开 `solver.predict` 供测试比对。 |
| **`generate_catalog_header.py` 升级 `std::array`** | A & B | **采纳共识，纠偏 B**：核实 `catalog.hpp` 由 CMake 构建期生成于 `${CMAKE_CURRENT_BINARY_DIR}/generated/core/performance/catalog.hpp`（不在源树，脚本亦无 `--check` 参数）；经 GCC 13.3 `-Werror` 实测 `std::array` 聚合初始化需双花括号 `{{...}}`。 |
| **默认词表只读缓存、`_PAYLOAD_AXES` 去副本与 `schema_version` 去魔数** | 仅 A | **采纳 A（细化 `_PAYLOAD_AXES`）**：核实全部 5 处 `load_catalog_document` 与 6 处 `load_catalog` 调用方均为只读；`contracts.py:46` 与 `primitive_probes.py:42` 高频重复读盘。缓存默认路径后，`_PAYLOAD_AXES` 改为 `_PAYLOAD_PRIMITIVES` + 词表查轴名，`fitting.py:22,178,447` 去魔数 `2` 零额外 I/O。 |
| **`fitting.py` `_primitive_origins` 公开与 `merge_fitted_costs` 所有权** | A & B | **合并 A+B（修正 `increment.py` 细节）**：核实 `release.py:16,281` 跨模块导入私有 `_primitive_origins` → 公开为 `primitive_origins`；`merge_fitted_costs` 须保留 `previous.get("primitive_sources", ())`，同时**保留** `increment.py:195` 对本轮新增 holdout-only 文件的并集（因 `load_primitive_records` 会跳过 holdout 行）。 |
| **`json.loads` 统一 `read_json` 与 `trace_store.py` 时钟公式** | A & B | **合并 A+B**：实测全仓 8 个非 control 文件共 **14 处**文件读 `json.loads`（A 漏计 2 处，B 漏掉 `local_runners.py:577` 与 `collectives.py:170`），全部位于 `modeling`/`sglang`（均含 `common/io.py`），并合并 B 提出的 `trace_store.py:70-95` `_host_clock` 辅助。 |
| **`sglang/abi/symbols.py` 死符号数量** | A (6) vs B (4) | **采纳 A（全部 6 个）**：AST 扫描证实 `load_config` 与 `loader` 在 `SYMBOLS` 上确为 0 引用（B 因纯文本 grep 命中无关局部变量漏判），且全仓无 `getattr`/`fields` 动态访问 `SYMBOLS`。 |
| **`contracts.py`、`broker.py`、`local_recipes.py` 死代码与状态** | A & B | **合并 A+B**：删除 `runtime_identity`、4 死重导出、`SGLangPlacement.platform_runtime()`（单调用无 `Protocol` 约束）、`NativeCalls.closing`（写而不读）、`LocalSchedulerBatch` 死参数 `phase`，并将 `LocalHostWork.selected_catalog` 迁入 `__init__` 实例属性。 |
| **C++ 死成员、5 个 `*_io.hpp` 私有化与 28 条未用 `#include`** | A & B | **合并 A+B**：核实 `CpuMessages::priming_`/`prime()`、`KvPool::request_capacity_`、16 个 `*_io.hpp` 内部函数（全仓含 `tests/` 0 外部调用）及 B 列出的全部 **28 条**未用标准头（14 `.cpp` + 14 `.hpp`）全部属实；同时将 `performance_io.hpp:8` 收紧为 `<nlohmann/json_fwd.hpp>` 并补齐 `serving.hpp`/`template_io.hpp`/`performance_io.{hpp,cpp}`/`performance_test.cpp` 直接 IWYU 包含。 |
| **C++ `#include` 分组排序与 C++23 / Probes 精炼** | A & B | **合并 A+B**：18 文件对齐主流 `自身头 → <std> → <第三方/POSIX> → "项目内"` 分组；合并 B 的 `tools/serving.cpp:310` `parse_json`、`templates_io.cpp` `std::optional`（优化为分支避免每轮拷贝 `*updated`）、`Publication::encode` 模板、11 处 `std::ranges` 与 A 的 12 处零拷贝 `get_ref`、5 处 `const auto` 及 `gloo_timing.cpp` `gloo_library()`。 |
| **长函数拆解取舍** | A (10) vs B (6) | **审慎择优，驳回硬拆**：采纳 5 个真多阶段 Python 函数（`order_commands`、`synchronization`、`AscendTrace.__init__`、`device_spans`、`fit_domain_costs`）与 1 个真多阶段 C++ 函数（`coarsen.cpp::apply` 提取 `rewrite_evidence`）。**驳回**硬拆 `services.py::samples`、`coarsen.cpp::collect_bursts`、`graph_io.cpp::action_layout`、`adapters/sglang/serving_io.cpp::read_serving_task`（均属紧凑线性流或强共享局部变量，强拆只会制造参数膨胀与浅包装）。 |
| **排版细节与全仓验证门禁纠偏** | A & B | **统一标准并全面修正两份草案门禁缺陷**：① 块首空行注释统计修正为 Python 89 处（含 3 处多行块头）+ C++/Probes 35 处（**显式排除** 7 处合法顶层 `namespace ... {` 开空行）；② 生产 `MaxNB <= 28`（覆盖 `src/engine/` 24 处 29–33L 块）；③ Python PEP 8 E252 用 AST 精确定位 **86 处**；④ 修正两份草案全部门禁错误：`PROLOGUE_SANITIZER` 正确值为 `asan_ubsan`/`tsan`（非 `address_undefined`/`asan`）、TSan 加 `--security-opt seccomp=unconfined`、探针传入 `-DPROLOGUE_ASCEND_INCLUDE_DIR=...`、`control` 镜像加 `--entrypoint bash` 并精确对应 `control/Dockerfile` 文件子集、宿主机运行 `ruff`、33 域头范围确认为 `core`（30）+ `adapters`（3）并用 `g++ -E` 检查传递泄漏、Python 单测注入刚构建的 `PROLOGUE_BINARY`。 |

---

## 二、Iteration 2 工作包清单（WP-1 ~ WP-5）

按 `WP-1 → WP-2 → WP-3 → WP-4 → WP-5` 顺序实施（或先做 WP-1/WP-2 减法，再做 WP-3/WP-4 精炼与拆解，最后做 WP-5 全局排版与文档收口）。

---

### WP-1：跨语言词表单源真相（SSOT）、死求值器清除与公共契约收口（支柱一 & 二）

| 编号 | 精确锚点（`HEAD = 85f1884`） | 改造动作 | 验收要点 |
| --- | --- | --- | --- |
| **1.1** | `src/shared/generate_catalog_header.py:38,87,91` | 将生成的 3 类裸 C 数组改为 `std::array`：<br>• `k<Name>Keys` → `inline constexpr std::array<std::string_view, N> k<Name>Keys{...};`（空列表安全生成 `std::array<std::string_view, 0>{}`）；<br>• `kPrimitives` → `inline constexpr std::array<PrimitiveSpec, N>{{ ... }};`；<br>• `kDtypeBytes` → `inline constexpr std::array<std::pair<std::string_view, int>, N>{{ ... }};`。<br>（`<array>` 已位于 L56，无需增删头；注意聚合元素使用双花括号满足 `-Wall -Wextra -Wpedantic`。） | 构建生成的 `catalog.hpp` 无任何裸 C 数组声明，且 GCC 13.3 `-Wall -Wextra -Wpedantic -Wconversion -Wshadow` 0 告警。 |
| **1.2** | `src/python/prologue/host/performance/catalog.py:1,3,31-36,47,79-83,98,201-293`<br>`src/python/prologue/host/performance/__init__.py:3,20,23,32`<br>`src/python/prologue/host/performance/solver.py:140,145,175`<br>`tests/python/test_host_orchestration.py:24,674-676` | **消除 C++/Python 双份求值器与死类**：<br>• 删除 `catalog.py` 中 0 生产调用的 `ExtrapolationPolicy`、`AxisExtrapolation`、`ModelEvaluation`、`evaluate_model`、`ByteRule`、`Primitive.byte_rule`、`PerformanceCatalog.payload()` 与不再使用的 `from bisect import bisect_left`（更新模块 docstring）；<br>• 同步清理 `host/performance/__init__.py` 对上述符号的导入与 `__all__` 导出；<br>• 将 `solver._predict` 重命名为公开函数 `predict`（更新同文件内部调用）；<br>• 更新 `test_host_orchestration.py:24,674-676`：导入 `service_ns` 与 `solver.predict`，将 `predicted = evaluate_model(fit.model, axes)` 改为 `predicted = service_ns(predict(fit.model, axes))` 并断言 `actual[i]["service_ns"] == predicted`。 | `catalog.py` 净减 ~115 行；模型适用性与外推策略彻底归 C++ `service_model.cpp` 单源持有；全仓无残留死符号。 |
| **1.3** | `src/python/prologue/common/catalog.py:11-25`<br>`src/python/prologue/host/performance/catalog.py:86-103` | 在 `common/catalog.py` 抽取 `@cache` 包装的内部函数 `_default_catalog_document() -> JsonObject`，当 `load_catalog_document(path=None)` 的 `path is None` 时返回该缓存，传入显式 `path` 时维持直读不缓存；在 `host/performance/catalog.py` 对无参 `load_catalog()` 增加 `@cache`。严守 `common/` 不导入 `host/`。 | `load_catalog_document() is load_catalog_document()` 与 `load_catalog() is load_catalog()` 成立；传入自定义路径不受缓存干扰。 |
| **1.4** | `src/python/prologue/integrations/frameworks/sglang/acquisition/primitive_recipes.py:95-102,279-281` | 删除手写轴映射字典 `_PAYLOAD_AXES`，改为仅声明原语名集合 `_PAYLOAD_PRIMITIVES = frozenset({"local_d2d", "host_transfer", "p2p_transfer", "hccl_allreduce", "hccl_allgather", "hccl_reducescatter"})`；在 `_invert()` 中通过 `load_catalog_document()["primitives"][name]["axes"]` 解包唯一轴名 `(axis,)`。 | 消除 Python 侧手同步的原语轴名副本。 |
| **1.5** | `src/python/prologue/host/performance/fitting.py:22,178,365,412-414,439,447,474`<br>`src/python/prologue/host/libraries/release.py:16,281`<br>`src/python/prologue/host/libraries/increment.py:189-196` | • 将 `fitting.py:22,178,447` 硬编码魔数 `2` 替换为 `load_catalog().version`（已缓存，零额外 I/O，与 L71 `catalog.version` 一致）；<br>• 将 `_primitive_origins` 公开为 `primitive_origins` 并同步更新 `release.py:16,281` 与 `fitting.py` 内部调用；<br>• 在 `merge_fitted_costs`（L412-414）中将 `set(previous.get("primitive_sources", ()))` 并入 `merged["primitive_sources"]`，使 `merge_fitted_costs` 独立调用时不再丢失历史 holdout-only 来源；同时**保留** `increment.py:195` 对本轮新落盘 holdout-only `primitive_sources` 的并集。 | 消除 schema 版本魔数、消除跨模块私有符号导入、`merge_fitted_costs` 与 `increment.py` 均不丢历史或新增 holdout 来源。 |
| **1.6** | `src/python/prologue/common/workload.py:13-21`<br>`src/python/prologue/host/workflow/options.py:8-15,38`<br>`src/python/prologue/host/workflow/prediction.py:22,58`<br>`src/python/prologue/host/performance/fitting.py:53-60,88` | 在 `common/workload.py` 紧邻 `is_integer` 新增 `is_nonnegative_int64(value: object) -> bool`（复用 `is_integer(value) and 0 <= value < 2**63`）；删除 `options.py:8-15` 的 `valid_ns` 与 `fitting.py:53-60` 的 `_duration`，三处调用统一改用 `is_nonnegative_int64`。严守 `control/Dockerfile` 仅拷贝 `common/workload.py` 的最小集合。 | 消除逐字重复的 int64 非负纳秒校验，三镜像隔离边界零变化。 |
| **1.7** | `src/python/prologue/integrations/platforms/ascend/analysis/trace.py`<br>`commands.py:118-120`<br>`queue_dependencies.py:118-125,208-215`<br>`spans.py:598-603,629-635` | 在 `AscendTrace` 上新增内聚方法 `active_owner(self, interval: Interval) -> int | None`（若 `self.excluded_ranges.enclosing(interval) is not None` 返回 `None`，否则取 `owner = self.owner(interval)` 并在 `owner is None or owner in self.closed_scopes` 时返回 `None`）；将上述 5 处完全一致的过滤逻辑统一替换为 `trace.active_owner(...)`。 | 活跃 scope 归属与排除区间判定收归 `AscendTrace` 单一所有者。 |
| **1.8** | `src/python/prologue/common/cost.py:54-55`<br>`host/performance/requirements.py:295`<br>`sglang/observation/local_runners.py:3,577`<br>`sglang/observation/window.py:4,141`<br>`ascend/host/collectives.py:3,170`<br>`ascend/host/services.py:3,99,110`<br>`ascend/runtime/export.py:83,96`<br>`ascend/trace_store.py:70-96` | • 将上述 8 个非 control 文件共 **14 处**文件读 `json.loads(...read_text/read_bytes)` 统一替换为 `prologue.common.io.read_json(...)`，并删除 `local_runners.py:3`、`window.py:4`、`collectives.py:3`、`services.py:3` 不再使用的 `import json`（**必须保留** `export.py:105` `parse_float=str` 与 `trace_store.py:356,359` `Decimal` 解析）；<br>• 在 `trace_store.py:70-96` 抽取私有辅助 `_host_clock(start_path, info_path, host_path)`，消除 `read_ascend_clock` 与 `read_host_counter` 重复的 host 频率/锚点/偏移换算公式。 | 全仓标准 JSON 文件读取收口于 `read_json`，消除重复时钟换算公式与 4 条死导入。 |

---

### WP-2：全仓死代码、写而不读状态、过宽头文件接口与冗余/倒置包含清理（支柱二 & 四）

| 编号 | 精确锚点（`HEAD = 85f1884`） | 改造动作 | 验收要点 |
| --- | --- | --- | --- |
| **2.1** | `src/engine/core/serving/controller/cpu_messages.hpp:33,98`<br>`src/engine/core/serving/controller/cpu_messages.cpp:15`<br>`src/engine/core/serving/controller/native.cpp:83`<br>`src/engine/core/serving/resources/kv_pool.hpp:86` & `.cpp:11`<br>`src/engine/core/performance/performance_io.hpp:14`<br>`src/engine/tools/commands.cpp:120,200` | • 删除只写不读的 `CpuMessages::priming_`、`CpuMessages::prime()` 及其唯一调用 `native.cpp:83` `cpu_.prime()`；<br>• 删除仅初始化从不读取的 `KvPool::request_capacity_`；<br>• 删除 `performance_io.hpp:14` 死前向声明 `class TemplateDefinition;`；<br>• 将 `commands.cpp:200` 的 `option_path` 定义上移至 `policy_option` 之前，删除 L120 多余前向声明。 | 全仓 0 残留上述死成员、死方法与多余前向声明。 |
| **2.2** | `src/engine/adapters/sglang/serving_io.hpp:6,12` & `.cpp:120`<br>`src/engine/core/performance/performance_io.hpp:22,24,26` & `.cpp:22,197,236,381,422,455`<br>`src/engine/core/serving/serving_io.hpp:33` & `.cpp:23,90,155,243`<br>`src/engine/core/templates/template_io.hpp:26` & `.cpp:52`<br>`src/engine/core/graph/graph_io.hpp:41-46,60-63` & `.cpp`<br>`src/engine/core/performance/work_features.cpp:113-115` | **将 5 个 `*_io.hpp` 中全仓（含 `tests/`）0 外部调用者的 16 个内部函数移入各自 `.cpp` 的匿名命名空间**：<br>• `adapters/sglang/serving_io.hpp`：`read_worker_placement`（并移除不再需要的 `#include "adapters/sglang/workers.hpp"`）；<br>• `performance_io.hpp`：`transport_identity`、`bindings_document`、`gap_document`；<br>• `serving_io.hpp`：`resource_reply_document`；<br>• `template_io.hpp`：`read_state_bindings`；<br>• `graph_io.hpp`：`read_row_packing`、`read_kv_access`、`read_slot_access`、`read_tensor_observation`、`read_scope_info` 及对应 5 个 `graph_json` 重载（`RowPacking`、`KvAccess`、`SlotAccess`、`TensorObservation`、`ScopeInfo`）。**必须保留** `graph_json` 的 `PrimitiveStepSpec`、`TokenRangeRule`、`ScopeWork`、`ScopeBindings`、`ResourceClass`、`Resource`、`TensorRule`、`TensorCopy`、`CommunicationGroup` 等全部有外部调用者的声明。<br>• 顺带将 `work_features.cpp:113-115` 单行孤立 `namespace { constexpr auto work_kinds = ...; }` 并入顶部匿名命名空间，并在不打乱函数拓扑的前提下合并 `*_io.cpp` 中因私有化变得相邻的割裂匿名命名空间。 | 5 个公共 IO 头文件显著收紧；所有测试与链接 100% 通过。 |
| **2.3** | **`.cpp` 14 处**：`adapters/sglang/serving_io.cpp:5` (`<algorithm>`)、`adapters/sglang/workers.cpp:7` (`<string_view>`)、`core/contracts/expression.cpp:9` (`<string_view>`)、`core/graph/graph_io.cpp:10` (`<set>`)、`core/performance/performance_io.cpp:9` (`<set>`)、`core/serving/execution/communication.cpp:4` (`<set>`)、`core/serving/execution/timing.cpp:6` (`<string>`)、`core/serving/execution_inputs.cpp:7` (`<set>`)、`core/serving/resources/prefix_index.cpp:4` (`<stdexcept>`)、`core/serving/session.cpp:9` (`<optional>`)、`core/templates/instance.cpp:4` (`<algorithm>`)、`core/templates/selection.cpp:6` (`<set>`)、`tools/commands.cpp:7` (`<cstdint>`)、`probes/ascend/runtime_timing.cpp:11` (`<string_view>`)<br>**`.hpp` 14 处**：`adapters/sglang/templates_io.hpp:6` (`<vector>`)、`core/contracts/serving.hpp:12` (`<string_view>`)、`core/graph/graph.hpp:5,8,11` (`<cstdint>`,`<set>`,`<utility>`)、`core/graph/observation.hpp:11` (`<utility>`)、`core/performance/performance_io.hpp:4,5,6` (`<memory>`,`<span>`,`<stdexcept>`)、`core/templates/library.hpp:7,14` (`<functional>`,`<string_view>`)、`core/templates/template_io.hpp:4` (`<string>`)、`core/templates/selection.hpp:5` (`<stdexcept>`)、`tools/execution_trace.hpp:10` (`<string>`) | 删除上述经逐条实证的 **28 条**未使用标准 `#include`，并同步补齐直接 IWYU 依赖：<br>• `core/contracts/serving.hpp` 增加 `<variant>`；<br>• `core/templates/template_io.hpp` 增加 `<functional>`、`<memory>`；<br>• `core/performance/performance_io.hpp` 增加 `<optional>`、`<string_view>`，并将 L8 `#include <nlohmann/json.hpp>` 收紧为 `#include <nlohmann/json_fwd.hpp>`（与其余 3 个 `*_io.hpp` 统一）；同步确保 `core/performance/performance_io.cpp` 直接包含 `<nlohmann/json.hpp>` 与 `<stdexcept>`、`tests/engine/performance_test.cpp` 直接包含 `<nlohmann/json.hpp>`；<br>• 若某下游 `.cpp` 此前依赖被删头文件传递包含 `<set>`/`<utility>`/`<cstdint>` 等，按 IWYU 在该 `.cpp` 直接补齐；**显式保留**实测在用的 `json_io.hpp:9 <iterator>`、`json_io.cpp:9 <cstdlib>`、`prefix_index.cpp:3 <algorithm>`。 | 28 条死包含清零，所有头文件自包含，GCC 13.3 与 GCC 11.4 编译 0 警告。 |
| **2.4** | **18 个包含分组倒置文件**：`adapters/sglang/{serving_io,templates_io}.cpp`、`core/graph/{coarsen,graph_io}.cpp`、`core/performance/performance_io.cpp`、`core/serving/{controller/native,execution/timeline,execution_inputs,session}.cpp`、`core/templates/{instance,library,production,template_io}.cpp`、`probes/ascend/runtime_timing.cpp`、`tests/engine/{graph,performance,serving,templates}_test.cpp`<br>**POSIX/C 头混排**：`src/probes/pytorch/gloo_timing.cpp:1-10` | 统一全仓 `#include` 分组顺序（组间空行分隔，契合 `.clang-format` `IncludeBlocks: Preserve`）：<br>1) 自身配对头 `"..."`（仅 `.cpp`）；<br>2) C++ 标准库头 `<...>`；<br>3) 第三方/POSIX 系统头 `<...>`；<br>4) 项目内头 `"..."`。<br>在 `gloo_timing.cpp` 中将 `<time.h>` 改为 `<ctime>`（与 `native_calls.cpp` 一致）并将 `<dlfcn.h>`、`<unistd.h>` 独立为 POSIX 分组。 | 全仓 98 个 C++ 文件头文件分组顺序 0 倒置，通过 `clang-format 18`。 |
| **2.5** | `src/python/prologue/integrations/frameworks/sglang/abi/symbols.py:55,58,77,133,139,180`<br>`sglang/acquisition/contracts.py:19-26,35-37,117-119,272-273`<br>`sglang/acquisition/bindings.py:13,65`<br>`sglang/control/broker.py:51,175`<br>`sglang/acquisition/local_recipes.py:438,460,466,468,495-496,512-515,642,689,707-708,747`<br>`tests/python/test_sglang_primitives.py:409` | **Python 死符号与写而不读状态清理**：<br>• 删除 `NativeSymbols` 全部 6 个 0 引用字段：`load_config`、`maybe_tbo_deep_ep_dispatcher`、`vocab_parallel_embedding_init`、`standard_dispatcher`、`loader`、`linear_base`；<br>• 删除 `contracts.py` 0 调用函数 `runtime_identity`、4 个 0 外部导入重导出（`AttentionMember`、`ObservationMode`、`PagedAttentionProbePoint`、`PrimitiveProbePlan`，同步移除 L19-26 对 `observation/` 的冗余导入）及单调用 1 行薄包装 `SGLangPlacement.platform_runtime()`，`bindings.py:65` 直接传 `AscendDeployment`（补导入 `AscendDeployment`）；<br>• 删除 `broker.py:51,175` 仅写不读属性 `NativeCalls.closing`；<br>• 移除 `LocalSchedulerBatch.select` 未用参数 `phase: str`，将 `LocalSchedulerBatch.readback` 返回值收窄为 `tuple[JsonObject, str]`（同步更新 L466, L495, L747 与 `test_sglang_primitives.py:409`）；将 `LocalHostWork.selected_catalog`（L642）改为 `__init__` 实例属性（`self.selected_catalog: tuple[str, int, JsonObject] | None = None`，调用 `super().__init__(context)`）。 | 所有列举死符号全仓 0 残留；断开 `acquisition/contracts.py -> observation/` 冗余依赖边；消除类属性遮蔽实例状态。 |

---

### WP-3：C++23 引擎与 GCC 11.4 探针热路径及工艺精炼（支柱三 & 四）

> **GCC 11.4 探针硬红线**：`src/probes/` 与 `tests/probes/` 编译于 `prologue-phase3-probes:local`（GCC 11.4），**严禁**在探针中引入 `<format>`、`std::expected`、`std::unreachable`、`std::ranges::contains` 等 GCC 13 专属库特性。

| 编号 | 精确锚点（`HEAD = 85f1884`） | 改造动作 | 验收要点 |
| --- | --- | --- | --- |
| **3.1** | `src/engine/core/performance/performance_io.cpp:257,274,457,458,464,467,538`<br>`src/engine/tools/serving.cpp:310` | 将生产代码中绕过 `parse_json(...)` 的全部 **8 处** `Json::parse(...)` 统一替换为 yyjson 支撑的 `parse_json(...)`（仅 `json_io.cpp:62` 处理 `yyjson_is_raw` 节点保留 `Json::parse`）。 | 生产 `src/engine/` 除 `json_io.cpp:62` 外 0 处直接调用 `Json::parse`。 |
| **3.2** | `src/engine/core/performance/performance_io.cpp:47,313,563`<br>`src/engine/core/serving/serving_io.cpp:113,334,336,347,358,366`<br>`src/engine/core/templates/template_io.cpp:116-118,178,184,192,198,365` | • 将上述 **12 处**仅传给 `std::string_view` 解析器或字面量比较的 `.get<std::string>()` 改为零拷贝 `.get_ref<const std::string &>()`（其中 `template_io.cpp:365` 改为 `const auto & writer = ...get_ref<const std::string &>()`）；<br>• 将 `serving_io.cpp:334,336,347,358,366` 绑定临时 `std::string_view` 的 `const auto &` 改为按值 `const auto`。 | 消除 12 处反序列化热路径临时 `std::string` 堆分配与 5 处临时视图引用绑定。 |
| **3.3** | `src/engine/adapters/sglang/templates_io.cpp:30,148-165`<br>`src/engine/core/contracts/json_io.hpp:7,142` & `.cpp:46,154,197,207,394-398`<br>`src/engine/core/performance/work_costs.cpp:122-137,299-318`<br>`src/engine/tools/commands.cpp:228-235`<br>`src/engine/core/graph/{coarsen.cpp:477,graph_io.cpp:714,737,745,projection.cpp:255}`<br>`src/engine/core/templates/entries.cpp:155` | **现代 C++23 惯用法精炼**：<br>① `templates_io.cpp:148-165`：`std::shared_ptr<nlohmann::json> updated` 改为 `std::optional<nlohmann::json> updated`，且拆分 `if (updated)` 分支避免后续循环每次复制 `*updated`，使用 `.contains(value.members)`；<br>② `json_io.hpp:7,142` & `.cpp:394-398`：`Publication::encode` 改为头文件内联模板 `template <class Output> void encode(Output && output)`（`stream_` 与 `publish()` 已在类内声明），删除 `json_io.hpp:7 <functional>`；<br>③ `work_costs.cpp:122-137,299-318`：移除仅用于转发 4 个引用的 `struct Detail` 样板（lambda 直接 `[&]` 捕获），移除双层套娃 `[&make_detail] { return make_detail(); }` 与冗余包装 `RecordFailure([&record](const StepGap & gap) { record(gap); })`；<br>④ `commands.cpp:228-235`：`serve_command` 统一改用指定初始化器（与下方 `serve_batch_command` 对齐）；<br>⑤ 将 **11 处**旧算法写法统一为 C++23 Ranges：`std::ranges::contains`（`templates_io.cpp:30`、`json_io.cpp:46,154,197`）、`std::ranges::stable_sort`（`json_io.cpp:207` 用投影 `&Request::arrival_ns`，`graph_io.cpp:714`）、`std::ranges::sort`（`graph_io.cpp:737,745`）、`std::ranges::unique` + `erase`（`coarsen.cpp:477`、`projection.cpp:255`、`entries.cpp:155`）。 | 消除堆 `shared_ptr`、`std::function` 类型擦除、多层 lambda 转发及旧迭代器算法，行为 100% 等价。 |
| **3.4** | `src/probes/ascend/native_calls.cpp:286,413-414`<br>`src/probes/pytorch/gloo_timing.cpp:51-61` | **探针热路径净化（严格 GCC 11.4 兼容）**：<br>• `native_calls.cpp:286`：`char buffers[128]{};` 改为 `std::array<char, 128> buffers{};`（`<array>` 已位于 L4，`snprintf` 传 `buffers.data(), buffers.size()`，`record_.write` 传 `buffers.data()`）；<br>• `native_calls.cpp:413-414`：在 `interposed_dlsym` 中提取 `const std::string_view symbol(name);`，避免对每次 `dlsym` 重复 4 次 `strlen`；<br>• `gloo_timing.cpp:51-61`：将函数模板 `native<Function>` 内的 `static void * const library = dlopen(...)` 抽取为独立非模板函数 `void * gloo_library()`，避免多模板实例化重复调用 `dlopen`。 | GCC 11.4 下生产探针与三套 Sanitizer 探针测试均 0 警告、全通过。 |
| **3.5** | 全仓（支柱三纪律） | 经逐条核对剩余 165 引擎 `throw`、4 探针 `throw`、318 Python `raise` 与 51 `isinstance`，确认均属真实外部边界、算术防溢出、图/时钟因果不变量、预期领域分支（`EvidenceGap`）或框架多态分派。本轮仅随 WP-1.2 与 WP-1.6 自然删减死逻辑与重复校验，**严禁为压计数删真守卫，亦严禁在内部模块间新增同层互不信任校验**。 | 防御边界零退化、零新增兄弟猜忌检查。 |

---

### WP-4：多阶段核心长函数聚焦解耦与测试套件精整（支柱四）

仅拆解确有独立业务阶段的高复杂度长函数（保持模块深度，不制造多参数浅转发壳），并同步完成测试打磨与本轮改动回归覆盖：

| 编号 | 精确锚点（`HEAD = 85f1884`） | 改造动作 | 验收要点 |
| --- | --- | --- | --- |
| **4.1** | `src/python/prologue/integrations/platforms/ascend/analysis/commands.py:101-207` (`order_commands`, 106L)<br>`queue_dependencies.py:100-202` (`synchronization`, 102L)<br>`trace.py:203-303` (`AscendTrace.__init__`, 101L)<br>`spans.py:283-369` (`device_spans`, 86L)<br>`src/python/prologue/host/performance/fitting.py:275-362` (`fit_domain_costs`, 88L) | 结合 WP-1.7 `AscendTrace.active_owner`，按自然业务阶段抽取私有内聚步骤（不改任何对外签名与异常语义）：<br>• `order_commands`：拆分为流调用/拷贝收集阶段与单流命令排序归并阶段；<br>• `synchronization`：拆分为等待目标/前沿解析阶段与端口/边发射阶段；<br>• `AscendTrace.__init__`：拆分为原生标记与排除区间索引、runtime 调用加载与队列槽位构建、设备任务与服务校验三个私有初始化方法；<br>• `device_spans`：拆分为边界/信号 span 建立、同步主机传输汇合、载荷归属与 `SplitFuse::FAInfer` 收束（**严保 `fa3_api_envelope` 语义不变**）；<br>• `fit_domain_costs`：拆分为 `_collect_domain_groups(...)`（跨来源汇总与 placement 校验）与 `_fit_domain_group(...)`（单域拟合与报告构建）。 | 5 处核心流程自上而下清晰可读，单函数抽象层次一致，无浅转发壳。 |
| **4.2** | `src/engine/core/graph/coarsen.cpp:418-535` (`apply`, 118L) | 将 L494–531 的 `if (evidence) { ... }`（38L 完整独立阶段）提取为同文件匿名命名空间辅助函数 `rewrite_evidence(...)`。 | `apply` 降至 ~80L，职责单一，同步消除其 29L 紧凑段。 |
| **4.3** | `tests/engine/test_support.hpp:1-30`<br>`tests/python/test_host_orchestration.py` | • 落实 **Iter 1 交接建议 #1**：为 `test_support.hpp` 补齐 `#pragma once` 后、`namespace prologue::test {` 后与 `expect_throw`/`run_tests` 间 3 处自然空行（~34L），并将 L8 `ok ? void() : throw ...` 改为常规 `if (!ok) throw std::runtime_error(std::string(message));`；<br>• 在 `test_host_orchestration.py` 中补充 2 条轻量聚焦断言：验证 WP-1.3（默认 `load_catalog_document()` 命中缓存且显式 `path` 隔离直读）及 WP-1.5（`merge_fitted_costs` 独立调用保留 `previous["primitive_sources"]`）。 | 测试代码保持同等四层质量标准；覆盖本轮所有权修复，不增防御性废桩。 |

---

### WP-5：全局视觉呼吸感、注释空白、PEP 8 默认参数空格与文档收口（支柱四 & Iter 1 交接闭环）

| 编号 | 精确范围与锚点（`HEAD = 85f1884`） | 改造动作 | 验收指标 |
| --- | --- | --- | --- |
| **5.1** | `src/python/` **89 处** `:\n\n    #`（含 3 处多行块头结束行 `observers.py:138`、`serving.py:265`、`lowering.py:129`）<br>`src/engine/` **32 处** + `src/probes/` **3 处** 函数/控制块 `{\n\n    //`（含 `entries.cpp:227` 构造函数初始化列表体） | 落实 **Iter 1 交接建议 #2** 并扩展至 C++/Probes：移除紧接块头（`:` 或非 `namespace` 的 `{`）后与首行注释之间的多余空行，仅在独立注释与**上方代码语句**之间保留一行空行（严格贴合 `docs/design/engineering_constraints.md:9`）。**必须保留**顶层 `namespace ... {` 开括号后的标准空行（7 处）。 | Python 块首 `:\n\n #` 降为 **0**；`src/engine/` + `src/probes/` 非 `namespace` 块首 `{\n\n //` 降为 **0**。 |
| **5.2** | `src/engine/` **24 处** 29–33L 连续非空块（Iter 1 交接建议 #3）：`selection.cpp:222-254` (33L)、`template_io.cpp:586-617` (32L)、`families.cpp:63-94` (32L)、`serving_io.cpp:356-387` (32L) & `:23-53` (31L)、`resources/service.hpp:50-81` (32L)、`resources/service.cpp:54-85` (32L)、`controller/native.cpp:53-84` (32L)、`controller/cpu_messages.cpp:58-89` (32L)、`work_costs.cpp:197-228` (32L) & `:269-297` (29L)、`graph_io.cpp:90-121` (32L) & `:540-570` (31L)、`production.cpp:29-59` (31L)、`performance_io.cpp:547-576` (30L) & `:578-607` (30L) & `:75-103` (29L) & `:494-522` (29L)、`coarsen.cpp:182-211` (30L) & `:508-536` (29L，随 WP-4.2 自然消除)、`adapters/sglang/serving.cpp:57-86` (30L) & `:27-55` (29L)、`commands.cpp:263-291` (29L)、`json_io.cpp:328-356` (29L) | 按自然语义段落边界（如参数准备 / 核心循环 / 状态提交或结构体字段分组）插入 1–2 个克制的逻辑空行；绝不机械隔行插空行或压行。 | 全仓生产源码（`src/engine/`、`src/probes/`、`src/python/`）`MaxNB <= 28`。 |
| **5.3** | `src/python/` AST 实测 **86 处**带类型注解默认参数漏 `=` 两侧空格（主要分布在 `sglang/control/{broker,flow,pd,pipeline,resources,scheduler}.py`、`sglang/observation/`、`ascend/analysis/` 等） | 按 PEP 8（E252）统一规范为 `name: Type = default`。 | 全仓 `src/python/` AST 实测 E252 违规数为 **0**。 |
| **5.4** | `docs/design/development.md:21`<br>`README.md:17-18` | 落实 **Iter 1 交接建议 #4**：将 `docs/design/development.md:21` 的 `bash -lc` 统一为 `bash -c`；在 `README.md:18` 容器构建命令末尾补充 `&& ctest --test-dir /build --output-on-failure`（与 `development.md:22` 一致）。其余静态文档已确认 0 断链、0 过时路径，不做无谓改写。 | 入口文档与开发文档构建测试命令口径完全一致，全量链接 0 断链。 |

---

## 三、明确的非目标、已核实误报与硬性边界（Non-Goals & Guardrails）

1. **仅限 `iter-2`、零新功能与零外部合同变更**：不预规划或夹带 `iter-3`；不增删 CLI 参数、不改 JSON/wire 字段或枚举名、不改拟合/外推/调度数值语义。
2. **禁止强拆以下 4 处清晰线性/紧耦合函数**：`ascend/host/services.py::AscendTransportProfile.samples`、`sglang/control/scheduler.py`、`coarsen.cpp::collect_bursts`、`graph_io.cpp::action_layout`、`adapters/sglang/serving_io.cpp::read_serving_task`——保持原结构并确保语义空行舒展即可。
3. **禁止误改以下经源码核实的合法机制与误报**：
   - `host/cli.py:120-124` 独立 `--storage-bytes`（无 `--deployment` 时用于限制离线工作区存储上限，见 `exploration.py:39,52-53`、`user_contract.md:37`）；
   - `host/workflow/prediction.py:417` `PredictionSession` 与 `tools/serving.cpp:301` `serve-batch`（Phase 10 保留常驻接口）；
   - 上游 SGLang / Triton 运行时读写的替身与覆写属性/方法（`sglang/control/{entry,flow,pd,resources}.py`、`sglang/shared/disaggregated_calls.py`、`sglang/observation/local_runners.py:588` `ReceiverScheduler.enable_hisparse`）；
   - 运行时按 wire 字符串构造的枚举成员、`entries.hpp:24`（`class Cut;`）、`selection.hpp:85-86`（`class FamilyIndex; class FrameSelection;`）及 `host/` 隔离 `integrations/` 的 7 个 `Protocol`；
   - `CMakeLists.txt` 与 `tests/probes/CMakeLists.txt` 各自 12 行 `PROLOGUE_SANITIZER` 处理（Iter 1 交接建议 #5 明确暂不抽象）；
   - `ascend/runtime/export.py:105`（`parse_float=str`）、`ascend/trace_store.py:356,359`（`Decimal`）、`json_io.cpp:62`（`yyjson_is_raw` 的 `Json::parse`）、`json_io.cpp:167`（`const_cast<char *>`）、`timeline.{hpp:90,cpp:81}`（Scott Meyers `const_cast`）、`native_calls.cpp:39`（地址哨兵）、`runtime_timing.cpp:24-27`（`TIMING_HOOK`）。
4. **核心不变量与三镜像隔离红线**：严保 FA3 `fa3_api_envelope`/`SplitFuse::FAInfer` 归属、`Publication` 独占创建+硬链接原子发布、文件锁与累计预算单调性、三镜像（`modeling` / `control` / `sglang`）最小依赖边界；`src/probes/` 严格兼容 GCC 11.4，`src/python/` 严格兼容 Python 3.11。
5. **禁触文件与 Git 纪律**：**严禁修改** `.clang-format`、`third_party/sglang`、`docker/images/*/Dockerfile`；**严禁读取、编辑、暂存或提交** `.personal/` 与 `docs/note.md`；严禁 `git add -A`/`.`；实现阶段严禁自行 `git commit` 或 `git push`。

---

## 四、可复现全仓验证门禁（CPU-Only · `--runtime runc --network none`）

Iter 2 实施完成后须逐项执行以下 5 组门禁并保留实证日志（所有容器命令使用 `--rm --runtime runc --network none` 与 `:ro` 源码挂载，临时构建产物仅置于容器 `/tmp` 或宿主机 `/tmp/p9-i2-rel` 并在收尾清理，**绝不污染仓库工作树**）：

### Gate 1：GCC 13.3 引擎三套构建/Sanitizer 矩阵 + 生成 `catalog.hpp` 检查 + 33/33 零 JSON 域头

```bash
# 1a. Release 构建（输出至宿主机临时 /tmp/p9-i2-rel 供 Gate 4a 复用 PROLOGUE_BINARY）+ CTest + 生成 catalog.hpp 核查 + 33/33 域头预处理零 JSON 检查
rm -rf /tmp/p9-i2-rel && mkdir -p /tmp/p9-i2-rel
docker run --rm --runtime runc --network none -v "$PWD:/repo:ro" -v /tmp/p9-i2-rel:/build \
  prologue-modeling:ubuntu24.04 bash -c '
    set -euo pipefail
    cmake -S /repo -B /build -G Ninja -DCMAKE_BUILD_TYPE=Release
    cmake --build /build --parallel 8
    ctest --test-dir /build --output-on-failure
    python3 - <<PY
import pathlib, re, subprocess
gen = pathlib.Path("/build/src/engine/generated/core/performance/catalog.hpp").read_text()
assert "std::array<PrimitiveSpec," in gen and "std::array<std::pair<std::string_view, int>," in gen
assert not re.search(r"k\w+\[\]", gen), "bare C array remains in generated catalog.hpp"

headers = sorted(
    p for sub in ("src/engine/core", "src/engine/adapters")
    for p in (pathlib.Path("/repo") / sub).rglob("*.hpp")
    if not p.name.endswith("_io.hpp")
)
assert len(headers) == 33, f"expected 33 domain headers, got {len(headers)}"
leaks = []
for h in headers:
    pp = subprocess.run(
        ["g++", "-std=c++23", "-I/repo/src/engine", "-I/build/src/engine/generated", "-E", "-x", "c++", str(h)],
        check=True, text=True, capture_output=True
    ).stdout
    if re.search(r"nlohmann|yyjson", pp):
        leaks.append(h.relative_to("/repo").as_posix())
assert not leaks, f"JSON leaked into domain headers: {leaks}"
print("catalog_std_array=OK domain_headers=33/33_clean")
PY
  '

# 1b. ASan + UBSan 构建与 CTest（preset = asan_ubsan）
docker run --rm --runtime runc --network none -v "$PWD:/repo:ro" prologue-modeling:ubuntu24.04 bash -c '
  set -euo pipefail
  cmake -S /repo -B /tmp/b-asan -G Ninja -DCMAKE_BUILD_TYPE=RelWithDebInfo -DPROLOGUE_SANITIZER=asan_ubsan
  cmake --build /tmp/b-asan --parallel 8
  ctest --test-dir /tmp/b-asan --output-on-failure
'

# 1c. TSan 构建与 CTest（preset = tsan，需 seccomp=unconfined）
docker run --rm --runtime runc --network none --security-opt seccomp=unconfined \
  -v "$PWD:/repo:ro" prologue-modeling:ubuntu24.04 bash -c '
  set -euo pipefail
  cmake -S /repo -B /tmp/b-tsan -G Ninja -DCMAKE_BUILD_TYPE=RelWithDebInfo -DPROLOGUE_SANITIZER=tsan
  cmake --build /tmp/b-tsan --parallel 8
  ctest --test-dir /tmp/b-tsan --output-on-failure
'
```

### Gate 2：GCC 11.4 探针纯生产构建 + 独立 `tests/probes` 全矩阵（`none` / `asan_ubsan` / `tsan`，含 `native_calls_test`）

```bash
docker run --rm --runtime runc --network none --security-opt seccomp=unconfined \
  -v "$PWD:/repo:ro" prologue-phase3-probes:local bash -c '
  set -euo pipefail
  INC=/usr/local/Ascend/ascend-toolkit/latest/include
  for san in none asan_ubsan tsan; do
    dir="/tmp/probes-$san"
    cmake -S /repo/tests/probes -B "$dir" -G Ninja -DCMAKE_BUILD_TYPE=RelWithDebInfo \
      -DPROLOGUE_SANITIZER="$san" -DPROLOGUE_ASCEND_INCLUDE_DIR="$INC"
    cmake --build "$dir" --parallel 8
    ctest --test-dir "$dir" --output-on-failure
  done
  cmake -S /repo/src/probes/ascend -B /tmp/prod-ascend -G Ninja -DCMAKE_BUILD_TYPE=Release \
    -DPROLOGUE_ASCEND_INCLUDE_DIR="$INC"
  cmake --build /tmp/prod-ascend --parallel 8
  cmake -S /repo/src/probes/pytorch -B /tmp/prod-pytorch -G Ninja -DCMAKE_BUILD_TYPE=Release
  cmake --build /tmp/prod-pytorch --parallel 8
'
```

### Gate 3：C++ 格式（`clang-format 18`）与 Python Lint（宿主机 `ruff py311`）

```bash
# 3a. clang-format 18.1.3 全仓 98 个 C++ 文件零差异 + .clang-format 未改动
git diff --exit-code .clang-format
docker run --rm --runtime runc --network none -v "$PWD:/repo:ro" prologue-modeling:ubuntu24.04 bash -c '
  set -euo pipefail
  find /repo/src/engine /repo/src/probes /repo/tests/engine /repo/tests/probes \
    \( -name "*.hpp" -o -name "*.cpp" \) -print0 | xargs -0 clang-format --dry-run --Werror
  echo "clang_format=OK"
'

# 3b. 宿主机 ruff Python 3.11 静态检查与 tests/python 格式校验
ruff check --target-version py311 --no-cache src tests example
ruff format --check --no-cache tests/python
```

### Gate 4：Python 3.12 / 3.11 双运行时编译、全量单测、离线 Wheel 与三镜像物理隔离

```bash
# 4a. modeling (Python 3.12 + Gate 1a 构建的 PROLOGUE_BINARY): compileall + 全量 unittest + 无 data/ 模拟 + 离线 wheel
docker run --rm --runtime runc --network none -v "$PWD:/repo:ro" -v /tmp/p9-i2-rel:/build:ro \
  -e PYTHONPATH=/repo/src/python -e PROLOGUE_BINARY=/build/prologue \
  prologue-modeling:ubuntu24.04 bash -c '
  set -euo pipefail
  python3 -m compileall -q /repo/src/python /repo/src/shared /repo/tests/python /repo/example
  cd /tmp
  python3 -m unittest discover -s /repo/tests/python -v
  pip wheel --no-build-isolation --no-deps --wheel-dir /tmp/wheels /repo
  python3 -c "
import zipfile, pathlib
whl, = pathlib.Path(\"/tmp/wheels\").glob(\"*.whl\")
names = zipfile.ZipFile(whl).namelist()
assert not any(\"tests/\" in n or n.startswith(\"tests\") for n in names), names
print(f\"wheel_entries={len(names)} clean\")
"
'

# 4b. sglang (Python 3.11 + PyTorch): Py3.11 compileall + 缓存/隔离检查 + 全量 unittest（覆盖 3 项 Torch 用例）
docker run --rm --runtime runc --network none -v "$PWD:/repo:ro" -e PYTHONPATH=/repo/src/python \
  prologue-phase3-sglang:local bash -c '
  set -euo pipefail
  python3 -m compileall -q /repo/src/python /repo/src/shared /repo/tests/python /repo/example
  python3 -c "
import sys
import prologue.common.catalog as cat
import prologue.workers.plugin
import prologue.workers.capture
import prologue.integrations.frameworks.sglang.observation.primitives
assert cat.load_catalog_document() is cat.load_catalog_document()
assert not any(m.startswith(\"prologue.host\") for m in sys.modules)
print(\"sglang_py311_isolation=OK\")
"
  cd /tmp
  python3 -m unittest discover -s /repo/tests/python -v
'

# 4c. control (Python 3.11 无设备控制面): 须传 --entrypoint bash，严格按 control/Dockerfile 子集验证零跨镜像断链
docker run --rm --runtime runc --network none --entrypoint bash -v "$PWD:/repo:ro" \
  prologue-control:stage2-qualified-hooks -c '
  set -euo pipefail
  mkdir -p /tmp/ctrl/prologue/{common,workers,integrations/{frameworks/sglang/shared,platforms/ascend,runtimes/pytorch}}
  cp /repo/src/python/prologue/__init__.py /tmp/ctrl/prologue/
  cp /repo/src/python/prologue/common/{__init__.py,workload.py} /tmp/ctrl/prologue/common/
  cp /repo/src/python/prologue/integrations/__init__.py /tmp/ctrl/prologue/integrations/
  cp /repo/src/python/prologue/integrations/frameworks/__init__.py /tmp/ctrl/prologue/integrations/frameworks/
  cp /repo/src/python/prologue/integrations/frameworks/sglang/__init__.py /tmp/ctrl/prologue/integrations/frameworks/sglang/
  cp -r /repo/src/python/prologue/integrations/frameworks/sglang/{abi,control} /tmp/ctrl/prologue/integrations/frameworks/sglang/
  cp /repo/src/python/prologue/integrations/frameworks/sglang/shared/{__init__.py,configuration.py,layouts.py,batches.py,calls.py,transport.py,resources.py,selection.py,disaggregated_calls.py} /tmp/ctrl/prologue/integrations/frameworks/sglang/shared/
  cp /repo/src/python/prologue/integrations/platforms/__init__.py /tmp/ctrl/prologue/integrations/platforms/
  cp /repo/src/python/prologue/integrations/platforms/ascend/{__init__.py,spec.py} /tmp/ctrl/prologue/integrations/platforms/ascend/
  cp /repo/src/python/prologue/integrations/runtimes/__init__.py /tmp/ctrl/prologue/integrations/runtimes/
  cp /repo/src/python/prologue/integrations/runtimes/pytorch/{__init__.py,shared.py,control.py} /tmp/ctrl/prologue/integrations/runtimes/pytorch/
  cp /repo/src/python/prologue/workers/{__init__.py,control.py} /tmp/ctrl/prologue/workers/
  PYTHONPATH=/tmp/ctrl python3 -c "
import sys
import prologue.workers.control
import prologue.integrations.frameworks.sglang.control.broker
import prologue.integrations.frameworks.sglang.abi.symbols
assert not any(m.startswith((\"prologue.host\", \"torch_npu\")) for m in sys.modules)
print(\"control_subset_isolation=OK\")
"
'
```

### Gate 5：Iter 2 量化质量断言、CLI 12 子命令冒烟、文档链接与仓库洁净收尾

```bash
# 5a. Iter 2 静态质量断言（注意 -i 传递 heredoc）
docker run --rm -i --runtime runc --network none -v "$PWD:/repo:ro" prologue-modeling:ubuntu24.04 python3 - <<'PY'
import ast, pathlib, re

ROOT = pathlib.Path("/repo")

# 1) 全仓生产代码 MaxNB <= 28
prod_files = [
    *sorted((ROOT / "src/engine").rglob("*.hpp")), *sorted((ROOT / "src/engine").rglob("*.cpp")),
    *sorted((ROOT / "src/probes").rglob("*.hpp")), *sorted((ROOT / "src/probes").rglob("*.cpp")),
    *sorted((ROOT / "src/python").rglob("*.py")),
]
over_nb = []
for f in prod_files:
    run = best = 0
    for line in f.read_text(encoding="utf-8").splitlines():
        run = run + 1 if line.strip() else 0
        best = max(best, run)
    if best > 28:
        over_nb.append((best, f.relative_to(ROOT).as_posix()))
assert not over_nb, f"MaxNB > 28: {over_nb}"

# 2) 块首空行接注释清零：Python 全部 : + 空行 + #；C++/Probes 排除顶层 namespace ... {
py_blank_comment = [
    f"{f.relative_to(ROOT)}:{i + 1}"
    for f in sorted((ROOT / "src/python").rglob("*.py"))
    for lines in [f.read_text(encoding="utf-8").splitlines()]
    for i in range(len(lines) - 2)
    if lines[i].rstrip().endswith(":") and not lines[i + 1].strip() and lines[i + 2].lstrip().startswith("#")
]
cpp_blank_comment = [
    f"{f.relative_to(ROOT)}:{i + 1}"
    for base in ("src/engine", "src/probes")
    for f in sorted([*(ROOT / base).rglob("*.hpp"), *(ROOT / base).rglob("*.cpp")])
    for lines in [f.read_text(encoding="utf-8").splitlines()]
    for i in range(len(lines) - 2)
    if lines[i].rstrip().endswith("{") and not lines[i].lstrip().startswith("namespace ")
    and not lines[i + 1].strip() and lines[i + 2].lstrip().startswith("//")
]
assert not py_blank_comment, f"Python block-head blank+comment: {py_blank_comment[:10]}"
assert not cpp_blank_comment, f"C++ block-head blank+comment: {cpp_blank_comment[:10]}"

# 3) 全仓 98 个 C++ 文件 #include 分组零倒置
inversions = []
for base in ("src/engine", "src/probes", "tests/engine", "tests/probes"):
    for f in sorted([*(ROOT / base).rglob("*.hpp"), *(ROOT / base).rglob("*.cpp")]):
        incs = [(i, l.strip()) for i, l in enumerate(f.read_text().splitlines(), 1) if l.strip().startswith("#include ")]
        start = 1 if (f.suffix == ".cpp" and incs and '"' in incs[0][1]) else 0
        seen_quote = False
        for ln, inc in incs[start:]:
            if '"' in inc:
                seen_quote = True
            elif "<" in inc and seen_quote:
                inversions.append(f"{f.relative_to(ROOT)}:{ln}")
                break
assert not inversions, f"Include order inversions: {inversions}"

# 4) 生产 C++ 仅 json_io.cpp 保留 Json::parse
raw_parse = [
    f"{f.relative_to(ROOT)}:{i}"
    for f in sorted([*(ROOT / "src/engine").rglob("*.cpp"), *(ROOT / "src/engine").rglob("*.hpp")])
    for i, l in enumerate(f.read_text().splitlines(), 1)
    if ("Json::parse(" in l or "nlohmann::json::parse(" in l) and f.name != "json_io.cpp"
]
assert not raw_parse, f"Direct Json::parse outside json_io.cpp: {raw_parse}"

# 5) 已删死符号全仓零残留
py_corpus = "\n".join(f.read_text(encoding="utf-8") for f in (ROOT / "src/python").rglob("*.py"))
for dead in (
    "evaluate_model", "ExtrapolationPolicy", "AxisExtrapolation", "ModelEvaluation",
    "ByteRule", "byte_rule", "runtime_identity", "_primitive_origins", "_PAYLOAD_AXES",
    "platform_runtime", "maybe_tbo_deep_ep_dispatcher", "vocab_parallel_embedding_init",
    "standard_dispatcher", "linear_base",
):
    assert not re.search(r"\b" + re.escape(dead) + r"\b", py_corpus), f"Dead Python symbol: {dead}"
cpp_corpus = "\n".join(f.read_text(encoding="utf-8") for f in [*(ROOT / "src/engine").rglob("*.hpp"), *(ROOT / "src/engine").rglob("*.cpp")])
for dead in ("priming_", "request_capacity_"):
    assert not re.search(r"\b" + re.escape(dead) + r"\b", cpp_corpus), f"Dead C++ symbol: {dead}"

# 6) AST 精确校验 Python 带注解默认参数 '=' 两侧空格 (E252 = 0)
e252 = []
for f in sorted((ROOT / "src/python").rglob("*.py")):
    src = f.read_text(encoding="utf-8")
    lines = src.splitlines()
    for node in ast.walk(ast.parse(src)):
        if isinstance(node, (ast.FunctionDef, ast.AsyncFunctionDef)):
            pos = list(node.args.posonlyargs) + list(node.args.args)
            pairs = list(zip(pos[-len(node.args.defaults):], node.args.defaults)) if node.args.defaults else []
            pairs += [(a, d) for a, d in zip(node.args.kwonlyargs, node.args.kw_defaults) if d is not None]
            for a, d in pairs:
                if a.annotation is not None and a.annotation.end_lineno == d.lineno:
                    if lines[d.lineno - 1][a.annotation.end_col_offset:d.col_offset] != " = ":
                        e252.append(f"{f.relative_to(ROOT)}:{d.lineno}:{a.arg}")
assert not e252, f"PEP 8 E252 violations: {e252[:10]}"

# 7) 文档相对路径链接零失效
broken = []
for doc in [ROOT / "README.md", *sorted((ROOT / "docs/design").glob("*.md"))]:
    for m in re.finditer(r"\]\(([^)#]+)", doc.read_text(encoding="utf-8")):
        target = m.group(1)
        if not target.startswith(("http://", "https://", "mailto:")) and not (doc.parent / target).resolve().exists():
            broken.append(f"{doc.relative_to(ROOT)} -> {target}")
assert not broken, f"Broken doc links: {broken}"

print("all_iter2_static_gates=OK")
PY

# 5b. CLI 5 域 12 子命令 --help 冒烟 + 清理临时构建目录 + 工作区红线检查
docker run --rm --runtime runc --network none -v "$PWD:/repo:ro" -e PYTHONPATH=/repo/src/python \
  prologue-modeling:ubuntu24.04 bash -c '
  set -euo pipefail
  python3 -m prologue --help >/dev/null
  for cmd in "predict run" "predict explore" "library inspect" "library acquire" "library publish" \
             "capture run" "capture project" "cost extract-device" "cost extract-host" "cost fit" \
             "verify structure" "verify autonomous"; do
    python3 -m prologue $cmd --help >/dev/null
  done
  echo "cli_12_subcommands=OK"
'
rm -rf /tmp/p9-i2-rel
git diff --check
git status --short
```
