# Phase 9 Iteration 3（`iter-3`）定稿执行计划（Final Convergence Plan）

- **仲裁定稿者**：`p9-i3-plan-merge`（独立对照实时仓库源码、编译器诊断与容器实测，仲裁合并 `plan.a.md` 与 `plan.b.md`，定稿后立即删除两份临时草稿）
- **唯一基线**：分支 `physics-modeling-and-modernization`，`HEAD = 1b3b0c8`（Phase 1–8 及 Phase 9 Iter 1–2 全部 `PASS` 并已提交推送）
- **轮次定位**：**Phase 9 最终收敛轮（Final Convergence Pass）**——严格恪守“**零新功能、零外部契约变更、零兄弟猜忌防御、零人为搅动**”，仅收口全仓实测残余的真实死符号/链接/隐患/零拷贝/头序/惯用法尾项，随后收官移交 Phase 10
- **权威依据**：[`AGENTS.md`](../../../../../AGENTS.md)（§1–§2）· [`swarm-workflow.md`](../../swarm-workflow.md)（§4 四支柱宪法 & Step 2 规划仲裁）· [`phase-9-repo-quality-polish.md`](../../phases/phase-9-repo-quality-polish.md) · [`phase9/iter-2/reviews/review-r1.md`](../iter-2/reviews/review-r1.md)（§5 6 条交接建议）· `.agents/skills/{modern-cpp,python-dev,codebase-design,ponytail}`

---

## 一、双独立规划仲裁摘要（Draft A vs Draft B）

仲裁者对 Draft A 与 Draft B 的每一项共识与分歧均在 `HEAD = 1b3b0c8` 上独立完成了全仓引用检索、Python AST 审计、GCC 13.3 `-Wmissing-declarations` 实测、GCC 11.4 探针重排编测以及 `clang-format 18` 校验，裁决如下：

| 仲裁议题 | Draft A | Draft B | 实时源码核验与最终裁决 |
| :--- | :--- | :--- | :--- |
| **1. 全仓量化基线与收敛判断** | 236 文件 / 50,441 LOC / **43,200** SLOC；判断 Iter 3 收敛、无需 Iter 4 | 236 文件 / 50,441 LOC / 43,198 SLOC；判断 Iter 3 收敛、无需 Iter 4 | **采纳收敛共识并校正基线**：直测确认为 236 文件 / 50,441 LOC / **43,200** SLOC（修正 Draft B 总计行算术笔误 2 行），全仓 `MaxNB <= 28`。 |
| **2. 版本 SSOT 文案与负例回归测试** | `fitting.py:418,446-447` 动态版本 + `performance_test.cpp:82` 用 `kPerformanceSchemaVersion`；不增负例测试 | `fitting.py:418,444-447` 动态版本 + 在 `test_host_orchestration.py` 新增 ~10 行错误版本异常文案负例测试 | **采纳 Draft A（WP-1.1），驳回 Draft B 负例测试**：`performance_test.cpp:82` 确有硬编码 `2`（L370 原始 JSON 字符串保留不动）；依据 `ponytail`（2 行 f-string 微调无需专配负例桩）与四支柱宪法，不新增报错文案负例测试，保持 Python 单测 **38/38** 精炼闭环并由 Gate 5 静态断言锁死。 |
| **3. 残余死符号与 C++ 内部链接外泄** | 检出 2 处 Python 零引用死成员/方法（`PerformanceCatalog.dtype_bytes`、`HostClockCalibration.bracket`）、4 处 C++ 内部链接外泄（`match_template_resource`、`template_document(TemplateFrame)`、`run_commands`、`bracket_counter`）及 `native_calls.cpp:6` 未使用 `<cerrno>` | 认为全仓 0 死符号、建议完全不触碰 `src/probes/` | **全面采纳 Draft A（WP-1.2 & WP-1.3）**：全仓 grep + GCC 13.3 `-Wmissing-declarations` 实测逐一证实 100% 属实（`PerformanceCatalog.dtype_bytes` 0 读取；`HostClockCalibration.bracket` 0 调用；`match_template_resource` 仅 `library.cpp:401` 1 处内部调用；`template_io.cpp:332` 与 `commands.cpp:301` 恰为引擎唯二 `-Wmissing-declarations` 告警；`native_calls.cpp` 0 处 `errno`/`E*` 且将 `bracket_counter` 收归匿名命名空间在 GCC 11.4 零告警通过）。 |
| **4. 静态类型契约与 `TypeAlias`/`Self` 取舍** | `workload.py:13` `TypeGuard[int]`、`timing.py:22` `lost: bool`；另挑 2 处补 `: TypeAlias`、1 文件 2 处改 `Self`；不改 `example/` | `workload.py:13` `TypeGuard[int]`、`timing.py:22` `lost: bool`、`example/coarse_graph/azure_workload.py:15` 修正 `prefixes` 类型；未碰 `TypeAlias`/`Self` | **采纳共同项 + 精修正 `azure_workload.py:15`（WP-1.4 & WP-3.1），驳回 Draft A 零星 `TypeAlias`/`Self`**：AST 扫描证实 `src/python/` 尚有 20+ 处裸类型别名（含 `requirements.py:23` 自身）与 20+ 处字符串自引用，二者均为 Python 3.11 惯用法，只挑 3 文件局部改写反致风格割裂；`azure_workload.py:15` 将 `list[dict[str, str]]` 精确修正为 `list[dict[str, int \| str \| None]]`（严对齐 `common/workload.py:27-30` `Prefix` 含 `tokens: int` 与 `parent: str \| None`）。 |
| **5. C++23 零拷贝/移动、Ranges 与 `std::array` 收尾** | `graph_io.cpp` 4 处、`commands.cpp:165`、`templates_io.cpp:341`、`performance_io.cpp:324,326`（仅移 `phase`）、`execution_trace.cpp:8,158` 直传 `span` 删 `<vector>`、5 处 `ranges::contains`、`production.cpp:212` `ranges::reverse`、`json_io.cpp:114,120` `std::in_range` | `graph_io.cpp` 4 处、`commands.cpp:165`、`templates_io.cpp:263,265,341`（含流名 `get_ref`）、`performance_io.cpp:324-326`（**同时移动 `phase` 与 `transport`**）、5 处 `ranges::contains`、`work_features.cpp:256,333` 改 `.end()`/`.size()` | **合并双方全部经证实有效项（WP-2.1 & WP-2.2）**：核验 `CostLibrary::Domain::Site`（`work_costs.hpp:39`）包含 `TransportIdentity` 变体，**必须同时移动 `phase` 与 `transport`**（Draft B 更准）；`execution_trace.cpp:158` 直传 `requests` 已在 GCC 13.3 `-Werror` 实测通过；`templates_io.cpp:263,265`、`work_features.cpp:256,333`、`production.cpp:212`、`json_io.cpp:114,120` 均经源码核实干净无副作用。 |
| **6. 全仓 98 个 C++ 文件 4 组 `#include` 序** | 检出 5 处第三方/项目头早于 `<std>` 倒置（`commands.cpp`、`execution_trace.cpp`、`native_calls.cpp`、`weight_storage.cpp`、`native_calls_test.cpp` + `<utility>`）及 `graph_io.hpp:7` 多余空行 | 认为 98 文件 0 倒置 | **采纳 Draft A（WP-2.3）**：全量 4 组序扫描证实 Iter 2 未区分 `<std>` 与 `<第三方>` 且误将 `commands.cpp:1` 视为主头；全部 6 处改动已在 GCC 11.4 探针编测与 `clang-format 18 --dry-run --Werror` 实测 100% 通过。 |
| **7. Python `RUF024`、`RET502/503/504`、`RUF012` 与 `PLW2901`** | 9 处 `RET502/503`、2 处 `RET504`（含 `native_session.py:189,213`）、`docker.py:35` `check=False`、`alignment.py:255-259` 消除外层 `target` 遮蔽、**8 处只读 `set` 改 `frozenset`**、其余共有项 | 6 处 `RET502/503`（漏 `flow.py:257`、`pipeline.py:96,101` 且 `lowering.py` 行号写错）、1 处 `RET504`、**拒绝 `RUF012` 类常量搅动**、其余共有项 | **采纳完整 9 处 `RET502/503` + 2 处 `RET504` + `docker.py:35` + `alignment.py:255-259`（WP-3），驳回 Draft A 8 处 `set -> frozenset`**：`ruff` 实测证实全部 9 处 `RET502/503` 与 2 处 `RET504` 属实，且 `alignment.py:255-259` 确将外层 `int` 覆写为内层 `Interval`；8 处类级 `set` 经全仓核查均零写入，且类级 `dict` 保持原样，强改 `frozenset` 仅徒增 4 个洁净文件的风格 diff，按 `ponytail` 驳回。 |
| **8. Iter 2 Sug #5（2 处 75–79L 函数）** | 经源码核验明确不拆解 | 经源码核验明确不拆解 | **采纳共识（§四 Non-Goals #1）**：`replenishment.py::advance`（79L）与 `verification/inputs.py::build_execution_inputs`（75L）均为线性舒展管线，强拆会制造 5–7 参数单用薄壳，维持现状。 |
| **9. 验证门禁脚本细节** | 含 `-Wmissing-declarations -Werror`、98 文件 4 组头序与扩展 `ruff` 门禁；Gate 5 `ranges::find` 正则存在嵌套括号漏检缺陷 | 含 `mktemp -d` 与 `-w /tmp`；Gate 5 `ranges::find` 正则同样存在嵌套括号漏检缺陷 | **取长补短并修复双方共有正则漏洞（§六）**：将 Gate 5 正则修正为 `r"std::ranges::find\([^\n;]+\)\s*[!=]=\s*[^\n;]+\.end\(\)"`（可准确捕获 `PartitionValue(std::string(...))` 嵌套括号），并统一对齐精确禁改文件清单。 |

---

## 二、`HEAD = 1b3b0c8` 全仓实测基线与 Iter 2 交接落位

### 2.1 全仓量化基线（直测于 `1b3b0c8`）

| 区域 | 文件数 | LOC | SLOC | `throw` / `raise` / `isinstance` | MaxNB | 本轮触及文件数 |
| :--- | :---: | :---: | :---: | :---: | :---: | :---: |
| `src/shared/`（`.py`/`.json`） | 2 | 491 | 469 | 0 / 0 / 0 | 12（`.py`） | 0 |
| `src/engine/`（C++23） | 83 | 15,310 | 13,475 | `throw`: 165 | **28**（`actions.cpp:135`） | 13 |
| `src/probes/`（C++ / GCC 11.4） | 7 | 1,320 | 1,132 | `throw`: 4 | **27**（`runtime_timing.cpp:167`） | 2 |
| `src/python/`（Python 3.11） | 131 | 29,246 | 24,410 | `raise`: 318 / `isinstance`: 51 | **27**（`pd.py:222`） | 26 |
| `tests/engine/`（C++23） | 5 | 1,832 | 1,698 | `throw`: 4 | **26**（`graph_test.cpp:50`） | 1 |
| `tests/probes/`（C++） | 3 | 320 | 283 | `throw`: 2 | **25**（`runtime_timing_test.cpp:175`） | 1 |
| `tests/python/`（Python 3.11） | 3 | 1,800 | 1,633 | `raise`: 1 / `isinstance`: 0 | **28**（`test_sglang_primitives.py:838`） | 2 |
| `example/`（`.py`） | 2 | 122 | 100 | `raise`: 5 / `isinstance`: 0 | **11**（`azure_workload.py:48`） | 1 |
| **合计（全仓代码）** | **236** | **50,441** | **43,200** | **499 / 51** | **全仓 ≤ 28** | **46（均 1–3 行微精修）** |

### 2.2 Iter 2 交接 6 条建议最终落位

- **Sug #1**（`fitting.py:418,446-447` 动态版本文案）→ **WP-1.1**
- **Sug #2**（`graph_io.cpp:154,177,204,369` 4 处零拷贝枚举解码）→ **WP-2.1**
- **Sug #3**（`templates_io.cpp:341,350` 按值 `owner` + `ranges::contains`）→ **WP-2.1 & WP-2.2**
- **Sug #4**（`common/workload.py:13` `TypeGuard[int]`）→ **WP-3.1**
- **Sug #5**（`replenishment.py:265` 79L & `verification/inputs.py:25` 75L）→ **§四 Non-Goals #1（核验后明确不拆解）**
- **Sug #6**（`:ro` 容器门禁健壮性模板）→ **§六 Gate 1–5 固化**

---

## 三、Iteration 3 收敛工作包（WP-1 ~ WP-4）

本轮精确限定 **46 个文件**的外科手术式收口（全仓净行数预计微降 ~10–25 行），按 `WP-1 → WP-2 → WP-3 → WP-4` 推进，严禁顺带改写范围外逻辑或已洁净深模块。

---

### WP-1：跨语言 SSOT 收尾、残余死符号清零、C++ 内部链接收紧与线格式类型对齐（支柱一 & 二）

| 编号 | 精确锚点（`HEAD = 1b3b0c8`） | 改造动作 | 验收要点 |
| :--- | :--- | :--- | :--- |
| **WP-1.1** | `src/python/prologue/host/performance/fitting.py:418,444-447`<br>`tests/engine/performance_test.cpp:82` | **清零最后 2 处代码表达式级硬编码 schema 版本**：<br>• `fitting.py:446-447`：提取 `version = load_catalog().version`，校验改为 `if fitted["schema_version"] != version:`，异常文案改为 `f"publication requires a v{version} costs snapshot"`；同步更新 L418 类 docstring 为 `"""Keep the ordered sample tables and shared models in one versioned snapshot."""`；<br>• `tests/engine/performance_test.cpp:82`：将 `{ "schema_version", 2 }` 改为 `{ "schema_version", kPerformanceSchemaVersion }`（`catalog.hpp` 已由 `performance_io.hpp` 引入；L370 原始 JSON 字符串 fixture 保持不动）。 | Python 与 C++ 代码表达式层面 0 硬编码 schema 版本号文案/魔数。 |
| **WP-1.2** | `src/python/prologue/host/performance/catalog.py:68,88`<br>`src/python/prologue/integrations/platforms/ascend/clock.py:55-57` | **清除全仓最后 2 处零引用死成员/死方法**：<br>• `host/performance/catalog.py`：删除 `PerformanceCatalog.dtype_bytes: dict[str, int]`（L68）及 L88 `return PerformanceCatalog(document["schema_version"], primitives)` 的多余第三参数（全仓 Python 读取方均走 `sglang/observation/primitives.py::dtype_bytes()` 直读 `common/catalog.py`，`PerformanceCatalog.dtype_bytes` 全仓 0 读取）；<br>• `ascend/clock.py:55-57`：删除 `HostClockCalibration.bracket(self, counter: int)`（含 `tests/` 与 `docs/design/` 全仓 0 调用；`Fraction` 仍由 `midpoint` 与 `weight` 使用，保留导入）。 | 全仓生产 Python 0 残留死方法与无消费者只读字段。 |
| **WP-1.3** | `src/engine/core/templates/library.hpp:337-338` & `.cpp:367-391`<br>`src/engine/core/templates/template_io.cpp:330-353`<br>`src/engine/tools/commands.cpp:297-344`<br>`src/probes/ascend/native_calls.cpp:6,345,356-373` | **收紧全仓最后 4 处 C++ 内部链接外泄与 1 处探针死包含**：<br>• `library.hpp:337-338` 的 `match_template_resource` 全仓仅由 `library.cpp:401` 调用 1 次：从 `library.hpp` 删除声明（`<expected>`/`<optional>`/`<span>` 仍被头文件其他成员直接使用，均保留），在 `library.cpp` 中将 `namespace {` 上移至 L367 前，与紧邻的 `relocate`（L386）合并为单一匿名命名空间；<br>• `template_io.cpp:330-353`：删除 L330 `} // namespace` 与 L353 `namespace {`，将无头声明的内部重载 `template_document(const TemplateFrame &)` 收入相邻匿名命名空间；<br>• `commands.cpp:297-344`：删除 L297 `} // namespace`、L299 `namespace prologue {` 与 L340 `} // namespace prologue`，将 `run_commands` 收入上方匿名命名空间（保留其后的 `} // namespace`），`main()`（L344）直接调用 `run_commands(...)`（L346 `catch (const prologue::TemplateGap & gap)` 保持不变）；<br>• `src/probes/ascend/native_calls.cpp:6,345,356-373`：删除未使用 `#include <cerrno>`（全文件 0 处 `errno`/`E*`，`fd.hpp` 自包含 `<cerrno>`），并将 L356–373 注释与仅同文件调用的模板函数 `bracket_counter` 上移至 L345 `} // namespace` 之前。 | `src/engine/` + `tests/engine/` 在 GCC 13.3 `-Wmissing-declarations -Werror` 下 **0 告警**；`library.hpp` 公共表面收敛；`native_calls.cpp` 0 死包含且无全局模板外泄，GCC 11.4 零告警通过。 |
| **WP-1.4** | `src/python/prologue/common/timing.py:22`<br>`example/coarse_graph/azure_workload.py:15` | **修正最后 2 处跨语言/契约 `TypedDict` 类型偏差**：<br>• `common/timing.py:22`：将 `ThreadActivity.lost: int` 改为 `lost: bool`，与 `src/probes/ascend/thread_activity.cpp:96` 输出的 JSON 布尔值 `"lost":true/false` 严格一致；<br>• `example/coarse_graph/azure_workload.py:15`：将 `Workload.prefixes: list[dict[str, str]]` 修正为 `list[dict[str, int | str | None]]`，严格对齐 `common/workload.py:27-30` `Prefix`（含 `tokens: int` 及可选 `parent: str | None`）。 | 探针 JSON 线格式与示例契约类型 100% 精确。 |

---

### WP-2：C++23 引擎与 GCC 11.4 探针热路径、惯用法及全仓 98 文件 4 组头文件序收口（支柱三 & 四）

> **GCC 11.4 探针硬红线**：`src/probes/` 与 `tests/probes/` 编译于 `prologue-phase3-probes:local`（GCC 11.4），**严禁**在探针中引入 `<format>`、`std::expected`、`std::unreachable`、`std::ranges::contains` 等 GCC 13 专属库特性。

| 编号 | 精确锚点（`HEAD = 1b3b0c8`） | 改造动作 | 验收要点 |
| :--- | :--- | :--- | :--- |
| **WP-2.1** | `src/engine/core/graph/graph_io.cpp:154,177,204,369`<br>`src/engine/adapters/sglang/templates_io.cpp:263,265,341`<br>`src/engine/tools/commands.cpp:165`<br>`src/engine/core/performance/performance_io.cpp:324-326`<br>`src/engine/tools/execution_trace.cpp:8,158` | **消除全仓残余热路径临时拷贝与视图引用绑定**：<br>• `graph_io.cpp:154,177,204,369`（Iter 2 Sug #2）：4 处传入 `std::string_view` 枚举解码函数（`state_access` ×2、`resource_kind` ×1、`direction_kind` ×1）的 `.get<std::string>()` 统一改为 `.get_ref<const std::string &>()`；<br>• `templates_io.cpp:263,265,341`（Iter 2 Sug #3 + 流名零临时拷贝）：L263/L265 `wait_stream` 与 `record_stream` 改 `.get_ref<const std::string &>()`；L341 `const auto & owner = fields.at("owner").text();` 改为按值 `const auto owner = fields.at("owner").text();`；<br>• `commands.cpp:165`：`JsonFile(path.get<std::string>())` 改为 `JsonFile(path.get_ref<const std::string &>())`；<br>• `performance_io.cpp:324-326`：将 `const auto phase = ...` 与 `const auto transport = ...` 均改为非 `const` `auto`，在 L326 `table.models.emplace(CostLibrary::Domain::Site{ ordinal, interval, std::move(phase), std::move(transport) }, ref);` 同时移动构造 `std::string` 与 `TransportIdentity`；<br>• `execution_trace.cpp:8,158`：L158 `{ "request_indices", std::vector<std::size_t>(requests.begin(), requests.end()) }` 改为 `{ "request_indices", requests }`（与 L55 一致，已实测 GCC 13.3 + nlohmann_json 3.11 零告警编过），并删除不再使用的 L8 `#include <vector>`。 | 全引擎 JSON 枚举解码 100% 零拷贝；清零 `const auto &` 绑定临时 `string_view`；消除 `Site` 构造与 `execution_trace` 不必要堆拷贝。 |
| **WP-2.2** | `src/engine/adapters/sglang/templates_io.cpp:350`<br>`src/engine/core/serving/execution/dependencies.cpp:107`<br>`src/engine/core/templates/library.cpp:315`<br>`tests/engine/performance_test.cpp:1,272,292`<br>`src/engine/core/templates/production.cpp:212`<br>`src/engine/core/contracts/json_io.cpp:114,120`<br>`src/engine/core/performance/work_features.cpp:256,333` | **C++23 惯用法最终统一（仅限引擎与引擎测试，不触碰 GCC 11.4 探针）**：<br>• 将全仓最后 **5 处** `std::ranges::find(...) !=/== .end()` 成员存在性判定统一升级为 `std::ranges::contains(...)`：`templates_io.cpp:350`（Iter 2 Sug #3）、`dependencies.cpp:107`、`library.cpp:315`、`tests/engine/performance_test.cpp:272,292`（并在 `performance_test.cpp` 顶部 L1 按 IWYU 显式补 `#include <algorithm>`；其余 3 个文件已直接包含 `<algorithm>`）；<br>• `production.cpp:212`：`std::reverse(writer->begin(), writer->end());` 改为 `std::ranges::reverse(*writer);`；<br>• `json_io.cpp:114,120`：`JsonValue::integer()` 两处无符号整数上界判定统一改用 `std::in_range<std::int64_t>(...)`，与 L180 `read_integer` 对齐（`<utility>` 已包含，`<limits>` 仍被 L213 使用）；<br>• `work_features.cpp:256,333`：`std::ranges::end(kDtypeBytes)` 改为 `kDtypeBytes.end()`，`std::size(kPrimitives)` 改为 `kPrimitives.size()`（与 Iter 2 `std::array` 生成契约对齐，同时消除对 `<iterator>` 的传递依赖）。 | 全仓 `std::ranges::find(...) ==/!= end()` 成员判定清零、`std::reverse` 迭代对清零、整数范围判定与 `std::array` 访问 100% 统一。 |
| **WP-2.3** | `src/engine/tools/commands.cpp:1-34`<br>`src/engine/tools/execution_trace.cpp:1-11`<br>`src/probes/ascend/native_calls.cpp:1-28`<br>`src/probes/ascend/weight_storage.cpp:1-7`<br>`tests/probes/native_calls_test.cpp:1-15,27`<br>`src/engine/core/graph/graph_io.hpp:6-8` | **修复全仓最后 5 处第三方/项目头早于 `<std>` 倒置与 1 处头分组多余空行**（严格遵守 4 组序：`自身头 → <std> → <第三方/POSIX> → "项目头"`，每组内按字母序，全部已实测通过 GCC 11.4 / GCC 13.3 与 `clang-format 18`）：<br>• `commands.cpp`：无配对头，将 L1 `"core/graph/graph_io.hpp"` 移入第 4 组项目头（紧位于 `"core/contracts/serving.hpp"` 与 `"core/graph/observation.hpp"` 之间）；<br>• `execution_trace.cpp`：将 L3 `<nlohmann/json.hpp>` 移至 `<std>` 组（L5–L7，已删 `<vector>`）之后、项目头之前；<br>• `native_calls.cpp`：将 L1–L2 `<acl/acl_rt.h>`、`<driver/ascend_hal.h>` 移至 `<std>` 组之后，置于独立第三方 SDK 组（紧接 POSIX `<dlfcn.h>`–`<unistd.h>` 之前，或与 POSIX 按字母序合组均可，保持每组内字母序）；<br>• `weight_storage.cpp`：将 L7 `<utility>` 移至第三方 `<ATen/core/Tensor.h>`–`<torch/library.h>` 之前并空一行；<br>• `tests/probes/native_calls_test.cpp`：将 L1 `<driver/ascend_hal.h>` 移至 `<std>` 组之后（`<unistd.h>` 之前），并在 `<std>` 组按 IWYU 补齐 `#include <utility>`（L27 `std::move`）；<br>• `graph_io.hpp:6-8`：删除同为项目头组的 `"core/contracts/json_io.hpp"` 与 `"core/graph/projection.hpp"` 之间的多余空行。 | 全仓 **98/98 C++ 文件**在严格 4 组序下 **0 倒置**，`clang-format 18` 零差异，42/42 引擎头 + 2/2 探针头 `-Werror` 独立自包含编译通过。 |

---

### WP-3：Python 3.11 共享可变字典隐患修复、返回契约显式化与惯用法终审抛光（支柱三 & 四）

| 编号 | 精确锚点（`HEAD = 1b3b0c8`） | 改造动作 | 验收要点 |
| :--- | :--- | :--- | :--- |
| **WP-3.1** | `src/python/prologue/host/acquisition/replenishment.py:355-356,364`<br>`src/python/prologue/common/workload.py:7,13`<br>`src/python/prologue/host/performance/__init__.py:18-35`<br>`src/python/prologue/host/runtime/docker.py:35`<br>`src/python/prologue/integrations/platforms/ascend/host/alignment.py:120,255-259` | **修复共享可变字典隐患与静态契约/变量清晰度尾项**：<br>• `replenishment.py:355-356,364`（`RUF024` 真实状态串扰隐患）：L355–356 改为 `detail = str(failure)` + `answers.update({key: {"status": "allowance_exhausted", "detail": detail} for key in pending})`；L364 改为 `answers.update({key: {"status": "qualified"} for key in pending.keys() & set(product["queries"])})`，确保每个 query 键独占独立字典；<br>• `common/workload.py:7,13`（Iter 2 Sug #4）：导入 Python stdlib `TypeGuard`（Py3.10+，零外部依赖、完全兼容 `control` 镜像），将 `def is_integer(value: object) -> bool:` 升级为 `-> TypeGuard[int]`；<br>• `host/performance/__init__.py:18-35`（`RUF022`）：按字母序重排 `__all__`（将 `"ShareTier"` 移至 `"ResidualGap"` 之后）；<br>• `host/runtime/docker.py:35`（`PLW1510`）：为 `subprocess.run(...)` 显式补充 `check=False`（L36 紧接检查 `result.returncode`，与 `example/coarse_graph/run.py:45` 一致）；<br>• `ascend/host/alignment.py:120,255-259`：L120 改为 `_, enqueue, dequeue = command`（`RUF059` 清零未用解包名 `name`）；L255–259 内层两处循环变量 `target`（`Interval`）改名为 `matched`，消除对 L225 外层循环变量 `target`（`int` 作用域索引）的遮蔽。 | `RUF024`/`RUF022`/`RUF059`/`PLW1510` 全仓清零；`control` 最小镜像零新增外部依赖；消除循环变量跨类型遮蔽。 |
| **WP-3.2** | `src/python/prologue/integrations/frameworks/sglang/control/resources.py:227,230`<br>`src/python/prologue/integrations/frameworks/sglang/control/flow.py:257`<br>`src/python/prologue/integrations/frameworks/sglang/control/pipeline.py:96,101`<br>`src/python/prologue/integrations/frameworks/sglang/shared/lowering.py:201,272`<br>`src/python/prologue/integrations/frameworks/sglang/shared/selection.py:358`<br>`src/python/prologue/integrations/runtimes/pytorch/control.py:147` | **消除全仓全部 9 处 `RET502` / `RET503` 隐式 `return None`**：<br>• `sglang/control/resources.py:227,230`：`free()` 中两处裸 `return` 改为 `return None`；<br>• 其余 7 个含非空值返回路径的方法末尾显式补 `return None`：`flow.py:257`（`device_collective`）、`pipeline.py:96,101`（`synchronize`、`wait_event`）、`lowering.py:201,272`（`queue_input`、`cut`）、`selection.py:358`（`preparation`）、`pytorch/control.py:147`（`exchange`）。 | 全仓 `ruff --select RET502,RET503` 降为 **0**，全部多分支返回契约显式清晰。 |
| **WP-3.3** | `src/python/prologue/integrations/platforms/ascend/analysis/commands.py:6,178`<br>`src/python/prologue/integrations/platforms/ascend/analysis/trace.py:8,162`<br>`tests/python/test_verification.py:4,81`<br>`src/python/prologue/integrations/platforms/ascend/host/deployment.py:45`<br>`src/python/prologue/integrations/frameworks/sglang/acquisition/local_recipes.py:374`<br>`src/python/prologue/integrations/frameworks/sglang/shared/calls.py:62`<br>`src/python/prologue/integrations/frameworks/sglang/shared/selection.py:403` | **统一 `itertools.pairwise` 与布尔优先级括号**：<br>• 将全仓最后 **3 处** `zip(seq, seq[1:], strict=False)` 替换为 `pairwise(seq)`（`RUF007`，消除列表切片拷贝）：`commands.py` 增 `from itertools import pairwise`、`trace.py:8` 改为 `from itertools import chain, pairwise`、`tests/python/test_verification.py` 增 `from itertools import pairwise`；<br>• 为全仓最后 **4 处** 混用 `and`/`or` 条件补清晰括号（`RUF021`，严格保持原求值优先级语义）：`deployment.py:45` 改为 `(self.single_device and len(devices) != 1) or (not self.single_device and len(devices) < workers)`；`local_recipes.py:374` 改为 `not 0 <= produced <= row["output_tokens"] or (phase == "decode" and produced == row["output_tokens"])`；`calls.py:62` 改为 `self.host_only or (self.device_tail and not self.terminal)`；`selection.py:403` 改为 `or (parent.host_only and BatchTransform.private(operation, len(batch.reqs)))`。 | 全仓 `RUF007` 与 `RUF021` 清零，相邻配对零切片拷贝，布尔优先级一目了然。 |
| **WP-3.4** | `src/python/prologue/host/performance/solver.py:52`<br>`src/python/prologue/integrations/platforms/ascend/analysis/spans.py:511-515`<br>`src/python/prologue/integrations/frameworks/sglang/observation/local_runners.py:797-798`<br>`src/python/prologue/integrations/frameworks/sglang/observation/native_session.py:189,213`<br>`src/python/prologue/integrations/frameworks/sglang/observation/primitive_probes.py:302-304`<br>`src/python/prologue/integrations/frameworks/sglang/control/workers.py:7,237-240`<br>`tests/python/test_sglang_primitives.py:102` | **消除全仓最后 7 处直白化 Python 3.11 工艺尾项（零语义改变）**：<br>• `solver.py:52`（`RUF005`）：`row + [value]` 改为 `[*row, value]`；<br>• `spans.py:511-515`（`RET507`）：删除 `continue` 后的冗余 `else:`，将 L512–515 左移一级缩进；<br>• `local_runners.py:797-798`（`RET504`）：合并 `manifest = read_json(output / "capture.json"); return manifest` 为 `return read_json(output / "capture.json")`；<br>• `native_session.py:189,213`（`RET504`）：将 `session = { ... }; return session` 改为直接 `return { ... }`；<br>• `primitive_probes.py:302-304`（`C408`）：`dict(query=q, ...)` 改为字典字面量 `{"query": q, ...}`；<br>• `control/workers.py:7,237-240`（`SIM105`）：L7 改为 `from contextlib import ExitStack, suppress`，L237–240 改为 `with suppress(NativeStopped): scheduler.run_event_loop()`；<br>• `tests/python/test_sglang_primitives.py:102`（`PIE810`）：合并为 `if campaign.startswith(("r2-d2d-", "copy-", "p2p-")):`（并保持 `tests/python/` 3 份文件 100% 通过 `ruff format --check`）。 | 全仓 `RUF005`/`RET504`/`RET507`/`C408`/`SIM105`/`PIE810` 清零；测试套件同等维持最高工艺标准。 |

---

### WP-4：防御边界守衡、格式呼吸感与文档零漂移守门（支柱三 & 四）

- **防御边界零膨胀守门**：全仓 `throw`（165+4）、`raise`（318）、`isinstance`（51）均位于真实外部/硬件/PyTorch 边界，本轮 **净增量必须 `<= 0`**；严禁删减真实边界守卫，严禁增添任何内部兄弟猜忌校验或防御性负例测试桩。
- **格式与呼吸感守门**：维持全仓非 JSON 源码 `MaxNB <= 28`、块首多余空行接注释为 `0`（保留合法顶层 `namespace` 空行）、Python AST E252 为 `0`、全仓 98/98 C++ 文件 `clang-format 18` 零差异、`tests/python/` 3/3 文件 `ruff format --check` 零差异。
- **设计文档零噪音守门**：经直测确认 `README.md` 与 7 份 `docs/design/*.md` 全部 29 条相对链接 0 断链、5×12 Python CLI 与 10 个 C++ 子命令及构建命令 100% 吻合，本轮 **零改动设计文档与 README**。

---

## 四、明确的非目标、已核实不改项与硬性红线（Non-Goals & Guardrails）

1. **拒绝人为拆解 Iter 2 Sug #5 的 2 个 Python 函数（遵守 `codebase-design` & `ponytail`）**：
   - `src/python/prologue/host/acquisition/replenishment.py:265-343`（`advance`, 79L）：线性波次编排主干（快路径 → 归集缺口 → 既有证据 → 模板/原语/残差波次 → 写回未决状态），段落空行清晰、局部 `MaxNB < 16`，拆解只会制造透传 6 个局部状态的单用浅壳；
   - `src/python/prologue/verification/inputs.py:25-99`（`build_execution_inputs`, 75L）：三阶段共享 5 个局部累计容器，当前 `MaxNB = 20`，强拆只会引入 5–7 参数的转发函数。**两者均保持原状。**
2. **明确驳回以下低收益风格搅动（不在本轮范围内）**：
   - 不改 8 处只读类属性 `set` 为 `frozenset`（`RUF012`），亦不将只读类属性 `dict` 强套 `MappingProxyType`；
   - 不零星改写或全仓批量重写 Python 裸类型别名（`: TypeAlias`）与字符串前向引用（`Self`）；
   - 不在 `tests/python/test_host_orchestration.py` 新增针对 `FittedCosts.publish` 动态版本号异常文案的负例桩；
   - 不触碰 6 处良性/意图清晰的 `PLW2901` 重绑定（如 `requirements.py:255` `scratch = Path(scratch)`、`lowering.py:171` `scope = {**scope, ...}`）；
   - 不对 `src/python/` 批量运行 `ruff format` 制造无实质收益的大面积格式 diff；
   - `src/engine/core/templates/library.cpp:310-311` `batch_variables` 保持局部 `constexpr std::array`，**不引入** `core/performance/catalog.hpp` 跨层依赖。
3. **禁止误动已核实的合法机制与保留公共接口**：
   - `src/python/prologue/verification/common.py:10`（显式重导出 `JsonObject as JsonObject`）；
   - `src/python/prologue/integrations/platforms/ascend/runtime/profiling.py:26`（`import torch_npu  # noqa: F401` 副作用注册）；
   - `src/python/prologue/host/workflow/prediction.py:420`（`PredictionSession`）与 `src/engine/tools/serving.cpp:301`（`serve-batch`）——Phase 10 常驻评估公共接口；
   - `sglang/control/{entry,flow,pd,resources,scheduler}.py`、`sglang/shared/disaggregated_calls.py`、`sglang/observation/{local_runners,staging}.py` 中供上游 `third_party/sglang` / PyTorch 反射或回调读取的固定形参、属性与替身方法；
   - `tests/engine/performance_test.cpp:370` 原始 JSON 字面量测试 fixture。
4. **核心物理/隔离与只读禁改红线**：
   - 严保 FA3 `fa3_api_envelope`/`SplitFuse::FAInfer` 归属、`Publication` 独占创建 + 硬链接原子发布、累计预算单调性、三镜像（`modeling` / `control` / `sglang`）物理依赖边界；
   - `src/probes/` 严格保持 GCC 11.4 兼容，`src/python/` 严格保持 Python 3.11 兼容；
   - **严格禁改文件/目录**：`.clang-format`、`CMakeLists.txt`、`src/engine/CMakeLists.txt`、`tests/engine/CMakeLists.txt`、`tests/probes/CMakeLists.txt`、`pyproject.toml`、`docker/`、`third_party/`、`docs/design/`、`README.md`、`example/coarse_graph/run.py`、`example/coarse_graph/input.json`、`src/probes/pytorch/`、`src/probes/ascend/{fd.hpp,runtime_timing.hpp,runtime_timing.cpp,thread_activity.cpp}`；
   - **绝对仓库红线**：**严禁读取、编辑、暂存或提交** `.personal/` 与 `docs/note.md`；严禁 `git add -A`/`.`；实现阶段严禁自行 `git commit` 或 `git push`。

---

## 五、最终收敛裁决（Convergence Statement）

**明确结论：完成本轮 Iter 3 并通过全部 Gate 1–5 审查后，Phase 9 达到清晰、彻底的工程收敛，无需启动 Iter 4，可直接汇总 `phase9/summary.md` 并移交 Phase 10。**

依据如下四支柱收底事实：
1. **支柱一（架构与跨语言保真）已收底**：跨语言性能词表 SSOT、三镜像物理隔离、33/33 核心与适配域头零 JSON 泄漏、`src/probes/` GCC 11.4 边界安全、7 份设计文档与 CLI 全链已在 `1b3b0c8` 闭环；WP-1 清完最后 2 处硬编码版本号与 2 处 `TypedDict` 类型微差后，全仓零跨层契约漂移。
2. **支柱二（零死代码与结构克制）已收底**：经全仓引用、AST 与 `-Wmissing-declarations` 穿透核验，WP-1.2 & WP-1.3 清零最后 2 处 Python 死成员/方法、4 处 C++ 内部链接外泄与 1 处探针死包含后，全仓已无实质可删死符号或冗余抽象。
3. **支柱三（防御平衡与热路径洁净）已收底**：防御检查严格守在真实外部/硬件边界；WP-2.1 与 WP-3.1 清完最后几处零拷贝/移动拷贝及 `RUF024` 共享可变字典隐患后，热路径无剩余已知分配或状态串扰隐患。
4. **支柱四（现代工艺、测试与排版）已收底**：C++ 98/98 文件严格 4 组头序 + `clang-format 18` 零差异 + 42+2 头文件独立 `-Werror` 自包含 + `ranges::contains`/`ranges::reverse`/`in_range` 全面统一；Python 137/137 文件全注解、0 隐式 `return None`、0 `zip` 切片配对、全仓 `MaxNB <= 28`、全部正式测试收拢于 `tests/`。强开 Iter 4 只会滑向风格拉扯或浅模块拆分，违背 `AGENTS.md` §1 与 `ponytail` 纪律。

---

## 六、可复现全仓隔离验证门禁（CPU-Only · `--rm --runtime runc --network none` · `:ro` 健壮版）

全部容器门禁均强制只读挂载源码（`-v "$PWD:/repo:ro"`），完整固化 **Iter 2 Sug #6** 的 `:ro` 健壮模板（`PYTHONPYCACHEPREFIX=/tmp/pycache`、`/tmp/pkg` 离线 wheel 拷贝、`control` 镜像 `-w /tmp` + `prologue.__file__.startswith("/tmp/ctrl/")` 断言），并以 `mktemp -d` 创建、末尾清理宿主机临时 Release 构建目录，确保工作树零污染。

### Gate 1：GCC 13.3 三矩阵 + `-Wmissing-declarations -Werror` + 33/33 零 JSON 域头 + 42/42 引擎头 `-Werror` 自包含

```bash
# Gate 1a: Release（共享给 Gate 4a）+ CTest + -Wmissing-declarations + catalog/33域头/42头自包含
TMP_REL=$(mktemp -d /tmp/p9-i3-rel.XXXXXX)
docker run --rm --runtime runc --network none -v "$PWD:/repo:ro" -v "$TMP_REL:/build" \
  prologue-modeling:ubuntu24.04 bash -euo pipefail -c '
    cmake -S /repo -B /build -G Ninja -DCMAKE_BUILD_TYPE=Release
    cmake --build /build --parallel 8
    ctest --test-dir /build --output-on-failure

    # 验证 src/engine + tests/engine 在 -Wmissing-declarations -Werror 下零外泄函数
    cmake -S /repo -B /tmp/b-mdecl -G Ninja -DCMAKE_BUILD_TYPE=Release -DPROLOGUE_BUILD_PROBES=OFF \
      -DCMAKE_CXX_FLAGS="-Wmissing-declarations -Werror"
    cmake --build /tmp/b-mdecl --parallel 8

    python3 - <<PY
import pathlib, re, subprocess

gen = pathlib.Path("/build/src/engine/generated/core/performance/catalog.hpp").read_text(encoding="utf-8")
assert "std::array<PrimitiveSpec," in gen and "std::array<std::pair<std::string_view, int>," in gen
assert not re.search(r"k\w+\[\]", gen), "bare C array remains in generated catalog.hpp"

domain_headers = sorted(
    p for sub in ("src/engine/core", "src/engine/adapters")
    for p in (pathlib.Path("/repo") / sub).rglob("*.hpp")
    if not p.name.endswith("_io.hpp")
)
assert len(domain_headers) == 33, f"expected 33 domain headers, got {len(domain_headers)}"
for h in domain_headers:
    pp = subprocess.run(
        ["g++", "-std=c++23", "-I/repo/src/engine", "-I/build/src/engine/generated", "-E", "-x", "c++", str(h)],
        check=True, text=True, capture_output=True
    ).stdout
    assert not re.search(r"nlohmann|yyjson", pp), f"JSON leaked into {h}"

all_engine_headers = sorted((pathlib.Path("/repo") / "src/engine").rglob("*.hpp"))
assert len(all_engine_headers) == 42, f"expected 42 engine headers, got {len(all_engine_headers)}"
for h in all_engine_headers:
    rel = h.relative_to("/repo/src/engine").as_posix()
    subprocess.run(
        ["g++", "-std=c++23", "-Wall", "-Wextra", "-Wpedantic", "-Wconversion", "-Wshadow", "-Werror",
         "-I/repo/src/engine", "-I/build/src/engine/generated", "-fsyntax-only", "-x", "c++", "-"],
        input=f"#include \"{rel}\"\n", text=True, check=True
    )
print("gate1a_catalog_headers_mdecl=OK domain=33/33 standalone=42/42")
PY
  '

# Gate 1b: ASan + UBSan
docker run --rm --runtime runc --network none -v "$PWD:/repo:ro" prologue-modeling:ubuntu24.04 bash -euo pipefail -c '
  cmake -S /repo -B /tmp/b-asan -G Ninja -DCMAKE_BUILD_TYPE=RelWithDebInfo -DPROLOGUE_SANITIZER=asan_ubsan
  cmake --build /tmp/b-asan --parallel 8
  ctest --test-dir /tmp/b-asan --output-on-failure
'

# Gate 1c: TSan（需 seccomp=unconfined）
docker run --rm --runtime runc --network none --security-opt seccomp=unconfined \
  -v "$PWD:/repo:ro" prologue-modeling:ubuntu24.04 bash -euo pipefail -c '
  cmake -S /repo -B /tmp/b-tsan -G Ninja -DCMAKE_BUILD_TYPE=RelWithDebInfo -DPROLOGUE_SANITIZER=tsan
  cmake --build /tmp/b-tsan --parallel 8
  ctest --test-dir /tmp/b-tsan --output-on-failure
'
```

### Gate 2：GCC 11.4 探针三矩阵 + 生产共享库 + 2/2 探针头自包含

```bash
docker run --rm --runtime runc --network none --security-opt seccomp=unconfined \
  -v "$PWD:/repo:ro" prologue-phase3-probes:local bash -euo pipefail -c '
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
    for h in fd.hpp runtime_timing.hpp; do
      printf "#include \"%s\"\n" "$h" | g++ -std=c++20 -Wall -Wextra -Wpedantic -Wconversion -Wshadow -Werror \
        -I/repo/src/probes/ascend -fsyntax-only -x c++ -
    done
    echo "gate2_probes_and_headers=OK"
  '
```

### Gate 3：全仓格式（`clang-format 18` 98/98）与 Python Lint（宿主机 `ruff py311`）

```bash
# Gate 3a: .clang-format 零改动 + 全仓 98 个 C++ 文件 clang-format 18 零差异
git diff --exit-code .clang-format
docker run --rm --runtime runc --network none -v "$PWD:/repo:ro" prologue-modeling:ubuntu24.04 bash -euo pipefail -c '
  mapfile -t files < <(find /repo/src/engine /repo/src/probes /repo/tests/engine /repo/tests/probes \( -name "*.hpp" -o -name "*.cpp" \) | sort)
  test "${#files[@]}" -eq 98
  clang-format --dry-run --Werror "${files[@]}"
  echo "clang_format_files=${#files[@]} OK"
'

# Gate 3b: 宿主机 ruff Python 3.11 默认规则 + 本轮收口扩展规则 + tests/python 格式校验
ruff check --target-version py311 --no-cache src tests example
ruff check --target-version py311 --no-cache \
  --select RUF005,RUF007,RUF021,RUF022,RUF024,RUF059,RET502,RET503,RET504,RET507,SIM105,C408,PIE810,PLW1510 \
  src tests example
ruff format --check --no-cache tests/python
```

### Gate 4：Python 3.12 / 3.11 双运行时编译、38/38 互补单测、离线 Wheel 与三镜像物理隔离（`:ro` 健壮版）

```bash
# Gate 4a: modeling (Py3.12 + Gate 1a Release PROLOGUE_BINARY): compileall + unittest + /tmp/pkg 离线 wheel
docker run --rm --runtime runc --network none -v "$PWD:/repo:ro" -v "$TMP_REL:/build:ro" \
  -e PYTHONPATH=/repo/src/python -e PROLOGUE_BINARY=/build/prologue -e PYTHONPYCACHEPREFIX=/tmp/pycache \
  prologue-modeling:ubuntu24.04 bash -euo pipefail -c '
    python3 -m compileall -q /repo/src/python /repo/src/shared /repo/tests/python /repo/example
    cd /tmp
    python3 -m unittest discover -s /repo/tests/python -v
    mkdir -p /tmp/pkg/src
    cp /repo/pyproject.toml /tmp/pkg/
    cp -r /repo/src/python /repo/src/shared /tmp/pkg/src/
    python3 -m pip wheel --no-build-isolation --no-deps --wheel-dir /tmp/wheels /tmp/pkg
    python3 -c "
import pathlib, zipfile
whl, = pathlib.Path(\"/tmp/wheels\").glob(\"*.whl\")
names = zipfile.ZipFile(whl).namelist()
assert not any(\"tests/\" in n or n.startswith(\"tests\") for n in names), names
assert any(n.endswith(\"share/prologue/performance_catalog.json\") for n in names), names
print(f\"wheel_entries={len(names)} clean\")
"
  '
rm -rf "$TMP_REL"

# Gate 4b: sglang (Py3.11 + PyTorch): compileall + 缓存/隔离断言 + unittest（覆盖全部 3 项 PyTorch 用例）
docker run --rm --runtime runc --network none -v "$PWD:/repo:ro" \
  -e PYTHONPATH=/repo/src/python -e PYTHONPYCACHEPREFIX=/tmp/pycache \
  prologue-phase3-sglang:local bash -euo pipefail -c '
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

# Gate 4c: control (Py3.11 无设备控制面): --entrypoint bash -w /tmp + 严格断言 __file__ 指向 /tmp/ctrl/
docker run --rm --runtime runc --network none --entrypoint bash -w /tmp \
  -v "$PWD:/repo:ro" -e PYTHONPYCACHEPREFIX=/tmp/pycache \
  prologue-control:stage2-qualified-hooks -euo pipefail -c '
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
import prologue
import prologue.workers.control
import prologue.integrations.frameworks.sglang.control.broker
import prologue.integrations.frameworks.sglang.control.resources
import prologue.integrations.frameworks.sglang.control.workers
assert prologue.__file__.startswith(\"/tmp/ctrl/\"), prologue.__file__
assert not any(m.startswith((\"prologue.host\", \"torch_npu\")) for m in sys.modules)
print(f\"control_subset_isolation=OK file={prologue.__file__}\")
"
  '
```

### Gate 5：Iter 3 终态静态量化断言、CLI 12 子命令冒烟与禁改红线核查

```bash
# Gate 5a: 98 文件严格 4 组头序 + Iter 3 专项清零断言 + MaxNB <= 28 + 5×12 CLI 冒烟
docker run --rm -i --runtime runc --network none -v "$PWD:/repo:ro" -e PYTHONPATH=/repo/src/python \
  -e PYTHONPYCACHEPREFIX=/tmp/pycache prologue-modeling:ubuntu24.04 python3 - <<'PY'
import pathlib, re, subprocess, sys

root = pathlib.Path("/repo")

# 1. 全仓 98 个 C++ 文件严格 4 组 #include 序（1=自身/主头, 2=<std>, 3=<第三方/POSIX>, 4="项目头"）
STD = {
    "algorithm","any","array","atomic","barrier","bit","bitset","cassert","cctype","cerrno","cfenv",
    "cfloat","charconv","chrono","cinttypes","climits","clocale","cmath","codecvt","compare","complex",
    "concepts","condition_variable","coroutine","csetjmp","csignal","cstdarg","cstddef","cstdint","cstdio",
    "cstdlib","cstring","ctime","cuchar","cwchar","cwctype","deque","exception","expected","filesystem",
    "format","forward_list","fstream","functional","future","initializer_list","iomanip","ios","iosfwd",
    "iostream","istream","iterator","latch","limits","list","locale","map","memory","memory_resource",
    "mutex","new","numbers","numeric","optional","ostream","queue","random","ranges","ratio","regex",
    "scoped_allocator","semaphore","set","shared_mutex","source_location","span","spanstream","sstream",
    "stack","stacktrace","stdexcept","stdfloat","stop_token","streambuf","string","string_view",
    "strstream","syncstream","system_error","thread","tuple","type_traits","typeindex","typeinfo",
    "unordered_map","unordered_set","utility","valarray","variant","vector","version",
}
PRIMARY_MAP = {
    "coarsen.cpp": "core/graph/projection.hpp",
    "families.cpp": "core/templates/selection.hpp",
    "instance.cpp": "core/templates/library.hpp",
    "local.cpp": "core/templates/library.hpp",
    "runtime_timing_test.cpp": "runtime_timing.hpp",
}
cpp_all = sorted(p for d in ("src/engine", "src/probes", "tests/engine", "tests/probes")
                 for p in (root / d).rglob("*") if p.suffix in {".hpp", ".cpp"})
assert len(cpp_all) == 98, len(cpp_all)
for p in cpp_all:
    cats = []
    own = PRIMARY_MAP.get(p.name, p.stem + ".hpp")
    for line in p.read_text(encoding="utf-8").splitlines():
        m = re.match(r'^\s*#include\s+([<"])([^>"]+)[>"]', line)
        if not m:
            continue
        delim, hdr = m.groups()
        if delim == '"':
            cat = 1 if (p.suffix == ".cpp" and not cats and (hdr == own or hdr.endswith("/" + own))) else 4
        else:
            cat = 2 if hdr in STD else 3
        cats.append((cat, hdr))
    for (c1, h1), (c2, h2) in zip(cats, cats[1:]):
        assert c1 <= c2, f"include order inverted in {p}: {h1}({c1}) -> {h2}({c2})"

# 2. Iter 3 专项清零断言
assert "match_template_resource" not in (root / "src/engine/core/templates/library.hpp").read_text(encoding="utf-8")
assert "dtype_bytes" not in (root / "src/python/prologue/host/performance/catalog.py").read_text(encoding="utf-8")
assert "def bracket(" not in (root / "src/python/prologue/integrations/platforms/ascend/clock.py").read_text(encoding="utf-8")
assert "v2 costs snapshot" not in (root / "src/python/prologue/host/performance/fitting.py").read_text(encoding="utf-8")
assert "TypeGuard[int]" in (root / "src/python/prologue/common/workload.py").read_text(encoding="utf-8")
assert "lost: bool" in (root / "src/python/prologue/common/timing.py").read_text(encoding="utf-8")
assert "list[dict[str, int | str | None]]" in (root / "example/coarse_graph/azure_workload.py").read_text(encoding="utf-8")
assert "#include <cerrno>" not in (root / "src/probes/ascend/native_calls.cpp").read_text(encoding="utf-8")
assert "#include <vector>" not in (root / "src/engine/tools/execution_trace.cpp").read_text(encoding="utf-8")
assert "dict.fromkeys(" not in (root / "src/python/prologue/host/acquisition/replenishment.py").read_text(encoding="utf-8")

graph_io = (root / "src/engine/core/graph/graph_io.cpp").read_text(encoding="utf-8")
assert not re.search(r"(state_access|resource_kind|direction_kind)\([^)]*\.get<std::string>\(\)", graph_io)
templates_io = (root / "src/engine/adapters/sglang/templates_io.cpp").read_text(encoding="utf-8")
assert "const auto & owner" not in templates_io
assert not re.search(r'(wait_stream|record_stream)"\)\.get<std::string>\(\)', templates_io)

for p in cpp_all:
    text = p.read_text(encoding="utf-8")
    assert not re.search(r"std::ranges::find\([^\n;]+\)\s*[!=]=\s*[^\n;]+\.end\(\)", text), f"ranges::find!=end in {p}"
    assert "std::reverse(" not in text, f"std::reverse in {p}"

for pref in ("src/python", "src/shared", "tests/python", "example"):
    for p in (root / pref).rglob("*.py"):
        if "__pycache__" in p.parts:
            continue
        assert not re.search(r"zip\([^)]*\[1:\]", p.read_text(encoding="utf-8")), f"zip slice in {p}"

# 3. 呼吸感 MaxNB <= 28 & src/ 零测试文件
for d in ("src/engine", "src/probes", "src/python", "src/shared", "tests/engine", "tests/probes", "tests/python", "example"):
    for p in (root / d).rglob("*"):
        if p.suffix not in {".hpp", ".cpp", ".py"} or "__pycache__" in p.parts:
            continue
        nb = 0
        for line in p.read_text(encoding="utf-8").splitlines():
            nb = nb + 1 if line.strip() else 0
            assert nb <= 28, f"MaxNB={nb} > 28 in {p}"
assert not list((root / "src").rglob("*test*"))

# 4. 5 域 12 子命令 --help 冒烟
cmds = {
    "predict": ("run", "explore"),
    "library": ("inspect", "acquire", "publish"),
    "capture": ("run", "project"),
    "cost": ("extract-device", "extract-host", "fit"),
    "verify": ("structure", "autonomous"),
}
for domain, subs in cmds.items():
    for sub in subs:
        subprocess.run([sys.executable, "-m", "prologue", domain, sub, "--help"], check=True, stdout=subprocess.DEVNULL)

print("gate5a_iter3_static_and_cli=OK")
PY

# Gate 5b: git diff 空白规范 + 严禁触碰文件零改动核查
git diff --check
git diff --exit-code -- \
  .clang-format CMakeLists.txt src/engine/CMakeLists.txt tests/engine/CMakeLists.txt tests/probes/CMakeLists.txt \
  pyproject.toml docker/ docs/design/ README.md \
  example/coarse_graph/run.py example/coarse_graph/input.json \
  src/probes/pytorch/ src/probes/ascend/fd.hpp src/probes/ascend/runtime_timing.hpp \
  src/probes/ascend/runtime_timing.cpp src/probes/ascend/thread_activity.cpp
```
