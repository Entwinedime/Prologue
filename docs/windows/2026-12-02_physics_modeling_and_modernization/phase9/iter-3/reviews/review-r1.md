# Phase 9 Iteration 3（`iter-3`）Round 1 终版权威审查报告

- **仲裁定稿者**：`p9-i3-rev-merge-r1`（独立逐行核验全量 `git diff 1b3b0c8`、实时工作树、全部隔离容器验证门禁及超集审计，仲裁合并 `review-r1.a.md` 与 `review-r1.b.md`，定稿后立即删除两份临时草稿）
- **审查基线**：分支 `physics-modeling-and-modernization`，未提交工作树对照基线 `HEAD = 1b3b0c8`（精确 46 个文件修改，`+113 / -121`，净 `-8` LOC）
- **权威依据**：[`AGENTS.md`](../../../../../../AGENTS.md)（§1–§2）· [`swarm-workflow.md`](../../../swarm-workflow.md)（§4 四支柱宪法 & Step 5 审查仲裁）· [`phase-9-repo-quality-polish.md`](../../../phases/phase-9-repo-quality-polish.md) · [`phase9/iter-3/plan.md`](../plan.md) · `.agents/skills/{modern-cpp,python-dev,codebase-design,ponytail}`
- **只读声明**：仲裁全程未改动任何生产源码、测试、CMake、Dockerfile 或设计文档；所有容器复测均严格使用 `--rm --runtime runc --network none` 与 `/home/prologue:/repo:ro` 只读挂载及容器内 `/tmp` 构建目录，宿主机临时 Release 目录（`/tmp/p9-i3-merge-rel.*`）已由 `trap` 自动清理，工作树零污染。

---

## 一、总体结论与 Phase 9 最终收敛裁决

- **Verdict**：**`PASS`**
- **Must Fix（阻塞项）**：**`0`**
- **Suggestions（非阻塞备注）**：**`1`**（仅针对 `plan.md:396` Gate 5a 验证脚本子串断言过宽的说明；生产与测试源码本身 0 缺陷）
- **Phase 9 最终收敛裁决**：**已彻底收敛（CONVERGED）——无需启动 Iter 4**。建议 `coordinator` 审阅后立即显式提交推送 Iter 3 改动，汇总 [`phase9/summary.md`](../../summary.md)（全仓演进与收尾总账），正式移交 **Phase 10（大范围实验验证与跨配置实证）**。

**权威裁决说明**：本次实现（`p9-i3-impl-r1`）严格恪守 `phase9/iter-3/plan.md` 规定的 **46 个目标文件**（`0` 遗漏、`0` 范围外修改、`0` 禁改只读路径触碰、`0` 新功能、`0` 外部契约漂移、`0` 防御膨胀），以最小外科手术式改动将全仓最后一批跨语言版本文案/线格式微差、2 处 Python 死成员/方法、4 处 C++ 内部链接外泄与 1 处探针死包含、热路径临时拷贝与 `RUF024` 共享可变字典隐患、全仓 98/98 C++ 文件 4 组头序及 Python 3.11 显式返回/惯用法尾项全部清零。Draft A 与 Draft B 独立给出 `PASS / 0 Must Fix / CONVERGED` 共识，并经仲裁者逐行审阅全部 46 文件差异与全量重跑 Gate 1–5 及独立超集审计完全证实。

---

## 二、双独立审查仲裁摘要（Draft A vs Draft B）

| 仲裁议题 | Draft A（`p9-i3-rev-a-r1`） | Draft B（`p9-i3-rev-b-r1`） | 仲裁者实时源码核验与最终裁决 |
| :--- | :--- | :--- | :--- |
| **1. 总体结论、`Must Fix` 与收敛判断** | `PASS` / `0` Must Fix / **CONVERGED** | `PASS` / `0` Must Fix / **CONVERGED** | **采纳共识（`PASS` / `0` Must Fix / `CONVERGED`）**：全量核对 46 文件差异（`+113 / -121`）、16 项只读禁改路径与全套 Gate 1–5 隔离复测，未发现任何主线缺陷、漏删死符号、防御膨胀或兼容性回归。 |
| **2. 全仓量化指标与防御守衡** | 236 文件 / 50,433 LOC（`-8`）/ 43,200 SLOC（`0`）/ `throw`+`raise` 499（`0`）/ `isinstance` 51（`0`）/ `MaxNB <= 28` | 与 Draft A 全部区域计数逐项完全一致 | **仲裁直测 100% 吻合**：生产源码 `src/` 净变 `-10` LOC / `-3` SLOC，`tests/` + `example/` 因补齐 IWYU 头与 `pairwise` 导入微增 `+2` LOC / `+3` SLOC；防御计数全仓零增量。 |
| **3. 源码行号锚点细节纠偏** | 引 `fitting.py:418,443-446`、`template_io.cpp:328-353`、`commands.cpp:298-341` | 引 `fitting.py:415,443-445`（误读 diff hunk 头）、`template_io.cpp:331-350`、`commands.cpp:298-337` | **按实时工作树统一精确行号**：`fitting.py:418,446-448`、`catalog.py:64-67,87`、`library.cpp:367-391`（调用点 L401）、`template_io.cpp:331-350`、`commands.cpp:165,298-337,341`、`native_calls.cpp:1-25,343-362`、`performance_test.cpp:1,83,273,293,371`。 |
| **4. `plan.md:396` Gate 5a 子串断言误报** | 独立捕获并列为 Sug #1：L396 宽泛子串命中 `templates_io.cpp:214` 合法 `ScopeInfo` 引用，建议收窄至 L341 | 独立捕获并列为 Sug #1：核实 L214 必须保 `const auto &`，建议复用时改用正则 `r"const auto\s*&\s*\w+\s*=.*\.text\(\)"` | **合并吸收为唯一非阻塞备注（§五 Sug #1）**：实核 `templates_io.cpp:214` 绑定复合结构 `ScopeInfo`，`templates_io.cpp:341` 已按值改为 `const auto owner = fields.at("owner").text();`，全仓 98 文件 0 处 `const auto & ... = *.text()`；采纳 Draft B 正则写法供后续回归参考，源码零改动。 |
| **5. 互补深度核查吸收** | 补充 `dict.fromkeys` 残余 13 处均为不可变值、Python E252 = `0`、块首多余空行接注释 = `0`（保 7 处 `namespace`） | 补充 Python 137 文件 `ruff` 13 类超集仅余 28 处良性项、98 文件组内字母序 0 偏差、`performance_io.cpp:498` 为独立 gap report v1、全仓 0 处 Py3.12+ 专属特性 | **全部独立复跑验证属实并吸收汇总**：仲裁者亲自复跑 `ruff` 超集（`16 RUF012` / `7 PLW2901` / `4 SIM102` / `1 PLW3301`）、98 文件组内字母序（`0` 偏差）、13 处残余 `fromkeys`、`py_files=137, e252=0`、块首空行注释（`0 / 0`，`namespace` 7 处）与 `.walk(`（仅 `os.walk`/`ast.walk`），一并纳入最终收敛实证。 |

---

## 三、四支柱质量审计摘要与全仓净变化

### 3.1 全仓规模与防御守衡对照（`HEAD = 1b3b0c8` → 当前工作树，仲裁者直测）

| 区域 | 文件数 | LOC（基线 → 当前 / 净变） | 非空 SLOC（基线 → 当前 / 净变） | `throw` / `raise` / `isinstance` | 当前 `MaxNB`（热点锚点） | 修改文件数 |
| :--- | :---: | :---: | :---: | :---: | :---: | :---: |
| `src/shared/`（`.py`/`.json`） | 2 | 491 → 491 (**0**) | 469 → 469 (**0**) | 0 / 0 / 0 | **12**（`generate_catalog_header.py:33`） | 0 |
| `src/engine/`（C++23） | 83 | 15,310 → 15,299 (**-11**) | 13,475 → 13,469 (**-6**) | `throw`: 165 → 165 (**0**) | **28**（`actions.cpp:135`） | 13 |
| `src/probes/`（C++ / GCC 11.4） | 7 | 1,320 → 1,318 (**-2**) | 1,132 → 1,131 (**-1**) | `throw`: 4 → 4 (**0**) | **27**（`runtime_timing.cpp:167`） | 2 |
| `src/python/`（Python 3.11） | 131 | 29,246 → 29,249 (**+3**) | 24,410 → 24,414 (**+4**) | `raise`: 318 → 318 (**0**)<br>`isinstance`: 51 → 51 (**0**) | **27**（`pd.py:222`） | 26 |
| **生产源码合计（`src/`）** | **223** | **46,367 → 46,357 (-10)** | **39,486 → 39,483 (-3)** | **487 → 487 (0) / 51 → 51 (0)** | **≤ 28** | **41** |
| `tests/engine/`（C++23） | 5 | 1,832 → 1,833 (**+1**) | 1,698 → 1,699 (**+1**) | `throw`: 4 → 4 (**0**) | **26**（`graph_test.cpp:50`） | 1 |
| `tests/probes/`（C++） | 3 | 320 → 320 (**0**) | 283 → 284 (**+1**) | `throw`: 2 → 2 (**0**) | **25**（`runtime_timing_test.cpp:175`） | 1 |
| `tests/python/`（Python 3.11） | 3 | 1,800 → 1,801 (**+1**) | 1,633 → 1,634 (**+1**) | `raise`: 1 → 1 / `isinstance`: 0 | **28**（`test_sglang_primitives.py:838`） | 2 |
| `example/`（`.py`） | 2 | 122 → 122 (**0**) | 100 → 100 (**0**) | `raise`: 5 → 5 / `isinstance`: 0 | **11**（`azure_workload.py:48`） | 1 |
| **全仓代码总计** | **236** | **50,441 → 50,433 (-8)** | **43,200 → 43,200 (0)** | **499 → 499 (0) / 51 → 51 (0)** | **全仓 ≤ 28** | **46（精确匹配）** |

### 3.2 Iter 3 专项清零门禁实测

| 专项质量门禁 | 基线（`1b3b0c8`） | 当前工作树 | 状态 |
| :--- | :---: | :---: | :---: |
| 代码表达式级硬编码性能库 schema 版本 | 2 | **0**（保留 `performance_test.cpp:371` JSON 文本 fixture；`performance_io.cpp:498` 为独立 gap report v1） | **PASS** |
| 残余零引用 Python 死成员/死方法 | 2 | **0**（`PerformanceCatalog.dtype_bytes`、`HostClockCalibration.bracket` 已清零） | **PASS** |
| `src/engine` + `tests/engine` `-Wmissing-declarations -Werror` | 2（+ 1 过宽声明 + 1 探针外泄模板） | **0**（`[55/55]` 零告警；`library.hpp` 收敛、`native_calls.cpp` 闭环） | **PASS** |
| 全仓 98 个 C++ 文件 4 组 `#include` 序与组内字母序 | 5 倒置 + 1 多余空行 | **0 倒置 · 0 组内字母序偏差**（98/98 严格有序） | **PASS** |
| C++ `ranges::find(...) !=/== .end()` 成员判定 / `std::reverse(` / `const auto & ... = *.text()` | 5 / 1 / 1 | **0 / 0 / 0** | **PASS** |
| Python `RUF024` 共享可变字典（`dict.fromkeys`） | 2 | **0**（余留 13 处全为 `None`/不可变标量） | **PASS** |
| Python 14 项本轮扩展 `ruff` 规则（`RUF/RET/SIM/C4/PIE/PLW`） | 29 | **0**（默认规则与 14 项扩展规则均 `All checks passed!`） | **PASS** |
| 33 域头零 JSON / 42+2 头文件 `-Werror` 自包含 / 29 文档链接 | 33 / 44 / 29 | **33/33 洁净 · 44/44 通过 · 0 断链** | **PASS** |
| Python E252 / 块首多余空行接注释 / `src/` 测试文件数 | 0 / 0 / 0 | **0 / 0 / 0**（保留 7 处合法顶层 `namespace` 空行） | **PASS** |

### 3.3 四支柱逐维审计

1. **第一支柱（顶层架构、跨语言 SSOT 与线格式契约：WP-1.1、WP-1.4、三镜像隔离）—— PASS**
   - **版本号 SSOT 收尾**：[`src/python/prologue/host/performance/fitting.py:418,446-448`](../../../../../../src/python/prologue/host/performance/fitting.py#L446-L448) 去除硬编码 `"v2"`，提取 `version = load_catalog().version` 同步用于校验与异常文案，且严格按 `plan.md` 未新增报错文案负例桩；[`tests/engine/performance_test.cpp:83`](../../../../../../tests/engine/performance_test.cpp#L83) 改用生成的 `kPerformanceSchemaVersion`，完整保留 L371 原始 JSON 字符串 fixture。
   - **线格式与示例契约对齐**：[`src/python/prologue/common/timing.py:22`](../../../../../../src/python/prologue/common/timing.py#L22) 将 `ThreadActivity.lost` 修正为 `bool`，与 [`src/probes/ascend/thread_activity.cpp:96`](../../../../../../src/probes/ascend/thread_activity.cpp#L96) 输出的 `"lost":true/false` 一致；[`example/coarse_graph/azure_workload.py:15`](../../../../../../example/coarse_graph/azure_workload.py#L15) 修正 `Workload.prefixes: list[dict[str, int | str | None]]`，精确对齐 `common/workload.py:27-30`。
   - **隔离与边界保真**：33/33 引擎核心与适配域头预处理零 `nlohmann`/`yyjson` 泄漏；`modeling`（Py3.12 + Release 二进制）、`sglang`（Py3.11 + PyTorch，零 `prologue.host`）、`control`（Py3.11 `-w /tmp`，实证 `prologue.__file__ == "/tmp/ctrl/prologue/__init__.py"`，零 `prologue.host`/`torch_npu`）三镜像边界与 16 项禁改只读路径 100% 完好。

2. **第二支柱（零死代码、接口收敛与 Non-Goals 坚守：WP-1.2、WP-1.3）—— PASS**
   - **Python 死符号清零**：[`src/python/prologue/host/performance/catalog.py:64-67,87`](../../../../../../src/python/prologue/host/performance/catalog.py#L64-L87) 删除零读取的 `PerformanceCatalog.dtype_bytes` 及构造第三参数；[`src/python/prologue/integrations/platforms/ascend/clock.py:55-63`](../../../../../../src/python/prologue/integrations/platforms/ascend/clock.py#L55-L63) 删除零调用的 `HostClockCalibration.bracket`（`Fraction` 仍由 `midpoint`/`weight` 使用，保留合理）。
   - **C++ 内部链接收紧与探针死包含清零**：[`src/engine/core/templates/library.hpp:334-338`](../../../../../../src/engine/core/templates/library.hpp#L334-L338) 移除仅由 `library.cpp:401` 单点调用的 `match_template_resource`，并在 [`library.cpp:367-391`](../../../../../../src/engine/core/templates/library.cpp#L367-L391) 与 `relocate` 合入单一匿名命名空间；[`template_io.cpp:331-350`](../../../../../../src/engine/core/templates/template_io.cpp#L331-L350) 将内部重载 `template_document(const TemplateFrame &)` 收入相邻匿名命名空间；[`commands.cpp:298-337,341`](../../../../../../src/engine/tools/commands.cpp#L298-L341) 将 `run_commands` 收归匿名命名空间并由 `main()` 直接调用；[`src/probes/ascend/native_calls.cpp:1-25,343-362`](../../../../../../src/probes/ascend/native_calls.cpp#L343-L362) 删除未使用 `<cerrno>` 并将仅同文件调用的模板 `bracket_counter` 收归匿名命名空间。GCC 13.3 `-Wmissing-declarations -Werror` `[55/55]` 与 GCC 11.4 探针三矩阵均零告警通过。
   - **Non-Goals 严守**：未强拆 `replenishment.py::advance`（79L）与 `verification/inputs.py::build_execution_inputs`（75L）；未制造 `RUF012`、`TypeAlias`/`Self`、`PLW2901` 或批量 `ruff format` 风格搅动；未触动 `PredictionSession`、`serve-batch` 与 SGLang/PyTorch 反射回调签名。

3. **第三支柱（热路径零拷贝、状态安全与防御边界守衡：WP-2.1、WP-3.1、WP-4）—— PASS**
   - **C++ 热路径净化**：[`graph_io.cpp:155,179,206,371`](../../../../../../src/engine/core/graph/graph_io.cpp#L155)、[`templates_io.cpp:263,265`](../../../../../../src/engine/adapters/sglang/templates_io.cpp#L263-L265)、[`commands.cpp:165`](../../../../../../src/engine/tools/commands.cpp#L165) 7 处全部升级为 `.get_ref<const std::string &>()`；[`templates_io.cpp:341`](../../../../../../src/engine/adapters/sglang/templates_io.cpp#L341) 改为按值 `const auto owner = fields.at("owner").text();`；[`performance_io.cpp:324-326`](../../../../../../src/engine/core/performance/performance_io.cpp#L324-L326) 同时 `std::move(phase)` 与 `std::move(transport)` 构造 `CostLibrary::Domain::Site`；[`execution_trace.cpp:1-10,157`](../../../../../../src/engine/tools/execution_trace.cpp#L150-L158) 直接序列化 `std::span` `requests` 并删除 `<vector>`。
   - **Python 共享可变状态与变量清晰度**：[`replenishment.py:355-356,364`](../../../../../../src/python/prologue/host/acquisition/replenishment.py#L355-L364) 用字典推导彻底消除两处 `dict.fromkeys` 共享可变字典隐患（`RUF024`）；[`common/workload.py:7,13`](../../../../../../src/python/prologue/common/workload.py#L7-L13) 使用 stdlib `TypeGuard[int]`；[`host/performance/__init__.py:20-26`](../../../../../../src/python/prologue/host/performance/__init__.py#L20-L26) `__all__` 字母序对齐；[`host/runtime/docker.py:35-37`](../../../../../../src/python/prologue/host/runtime/docker.py#L35-L37) 显式 `check=False`；[`ascend/host/alignment.py:120,255-259`](../../../../../../src/python/prologue/integrations/platforms/ascend/host/alignment.py#L255-L259) 清理未用解包名 `_` 并将内层 `Interval` 改名为 `matched`，消除对 L225 外层 `target: int` 的跨类型遮蔽。
   - **防御零膨胀**：全仓 `throw`/`raise`（`499 → 499`）与 `isinstance`（`51 → 51`）净增量均为 `0`，所有边界检查严格位于真实外部/硬件/PyTorch 边缘。

4. **第四支柱（现代 C++23 / Python 3.11 工艺、头序、排版与测试：WP-2.2、WP-2.3、WP-3.2~3.4、WP-4）—— PASS**
   - **C++23 惯用法与 98 文件 4 组头序**：最后 5 处 `std::ranges::find(...) !=/== .end()` 成员判定统一升级为 `std::ranges::contains(...)`（`templates_io.cpp:350`、`dependencies.cpp:107`、`library.cpp:315`、`tests/engine/performance_test.cpp:273,293` 且 L1 显式补 `<algorithm>`）；[`production.cpp:212`](../../../../../../src/engine/core/templates/production.cpp#L212) 改 `std::ranges::reverse(*writer)`；[`json_io.cpp:113,119`](../../../../../../src/engine/core/contracts/json_io.cpp#L113-L119) 改 `std::in_range<std::int64_t>`；[`work_features.cpp:256,333`](../../../../../../src/engine/core/performance/work_features.cpp#L256) 改 `kDtypeBytes.end()` 与 `kPrimitives.size()`；探针目录零 GCC 13 专属特性。`commands.cpp`、`execution_trace.cpp`、`native_calls.cpp`、`weight_storage.cpp`、`tests/probes/native_calls_test.cpp`（同步补 `<utility>`）与 `graph_io.hpp` 全部归正，98/98 文件 4 组头序与组内字母序零偏差，`clang-format 18` 零差异。
   - **Python 3.11 工艺闭环**：全仓 9 处 `RET502/RET503`（`resources.py:227,230`、`flow.py:258`、`pipeline.py:97,103`、`lowering.py:202,274`、`selection.py:359`、`pytorch/control.py:148`）全部显式补 `return None`；3 处 `zip` 切片配对切换 `itertools.pairwise`（`commands.py`、`trace.py`、`test_verification.py`）；4 处混用 `and`/`or` 条件补清晰括号且求值优先级严格等价（`deployment.py:45`、`local_recipes.py:374`、`calls.py:62`、`selection.py:404`）；7 处直白化微项（`solver.py:52`、`spans.py:511-514`、`local_runners.py:797`、`native_session.py:189`、`primitive_probes.py:302-306`、`workers.py:7,237-238`、`test_sglang_primitives.py:102`）全部到位且语义零偏移。`tests/python/` 3/3 文件通过 `ruff format --check`，全仓 `MaxNB <= 28`。

---

## 四、Must Fix（阻塞项）

无（**`0` 项**）。

---

## 五、Suggestions（非阻塞备注）

1. **`phase9/iter-3/plan.md:396` Gate 5a 静态断言子串过宽（非代码缺陷）**：
   - **现象**：按字面运行 `plan.md:396` 的 `assert "const auto & owner" not in templates_io` 会抛出 `AssertionError`，因为该子串误命中了 [`src/engine/adapters/sglang/templates_io.cpp:214`](../../../../../../src/engine/adapters/sglang/templates_io.cpp#L214)：
     `const auto & owner = graph.scopes.at(observed.info.parent.value()).info;`
   - **核实**：L214 绑定复合结构体 `ScopeInfo` 的只读引用，理应保持 `const auto &` 避免拷贝；WP-2.1 的真实目标锚点 [`templates_io.cpp:341`](../../../../../../src/engine/adapters/sglang/templates_io.cpp#L341) 已正确改为按值 `const auto owner = fields.at("owner").text();`，且全仓 98 个 C++ 文件正则检查 `const auto\s*&\s*\w+\s*=.*\.text\(\)` 为 **0 命中**。
   - **建议**：生产源码无需任何修改；后续若在 `phase9/summary.md` 或回归脚本中复用该断言，改用精确正则 `r"const auto\s*&\s*\w+\s*=.*\.text\(\)"` 即可。

---

## 六、Phase 9 最终收敛裁决（Final Convergence Ruling）

**权威裁决：Phase 9 经过 Iter 1 → Iter 2 → Iter 3 三轮串行、相互独立的全仓库提纯已彻底达到工程收敛（CONVERGED），不存在任何残留的全仓级架构、正确性、死代码、热路径、防御膨胀或三镜像隔离阻塞项，严禁为风格拉扯强开 Iter 4。**

四支柱收底实证：
1. **架构与跨语言主线收底**：`src/shared` 性能词表 SSOT、33/33 核心与适配域头零 JSON 泄漏、42+2 头文件独立 `-Werror` 自包含、三镜像（`modeling`/`sglang`/`control`）物理隔离、5 域 12 子命令 CLI 与 29/29 设计文档相对链接全部实测闭环；
2. **零死代码与结构克制收底**：Python 残余死成员/方法清零，C++ 引擎 GCC 13.3 `-Wmissing-declarations -Werror` `[55/55]` 零告警，GCC 11.4 探针无死包含与外泄模板；
3. **热路径与安全基线收底**：GCC 13.3 Release / ASan+UBSan / TSan（5/5）与 GCC 11.4 探针 none / ASan+UBSan / TSan（2/2 + 生产库）全矩阵零告警通过；Python 3.12 + Release 二进制与 Python 3.11 + PyTorch 互补实现 38/38 单测全覆盖；离线 wheel（137 entries）零测试污染；防御检查严守真实外部边界；
4. **现代工艺、测试收口与排版收底**：98/98 C++ 文件严格 4 组头序 + 组内字母序 + `clang-format 18` 零差异；137/137 Python 文件在 `ruff py311` 13 类超集规则下仅余 28 处经确认的良性设计项（16 `RUF012` / 7 `PLW2901` / 4 `SIM102` / 1 `PLW3301`）且 0 处 Py3.12+ 特性；全仓 `MaxNB <= 28`、E252 = 0、`src/` 零测试文件。

**下一步移交动作**：由 `coordinator` 显式暂存并提交推送 Iter 3 改动 → 编写 [`phase9/summary.md`](../../summary.md)（对比 `4bd4bca`、`54b2658` 与 Phase 9 终态全仓演进总账）→ 进入 **Phase 10（大范围实验验证与跨配置实证）**。

---

## 七、仲裁者独立验证复核台账（Verification Ledger）

以下全部 Gate 1–5 及独立超集审计均由仲裁者（`p9-i3-rev-merge-r1`）在 `--rm --runtime runc --network none` 与 `/home/prologue:/repo:ro` 只读隔离环境下亲自独立复测，结果与 Draft A、Draft B 交叉吻合：

| 门禁 | 实测隔离环境与执行内容 | 仲裁者一手实测结果 | 结论 |
| :--- | :--- | :--- | :---: |
| **Gate 1a** | `prologue-modeling:ubuntu24.04`（GCC 13.3.0，`:ro`）Release `[60/60]`（独立临时 `/tmp/p9-i3-merge-rel.*`，退出即清理）+ CTest + `-DPROLOGUE_BUILD_PROBES=OFF -DCMAKE_CXX_FLAGS="-Wmissing-declarations -Werror"` `[55/55]` + `catalog.hpp` `std::array` + 33 域头零 JSON + 42 引擎头 `-Werror` 自包含 | Release 0 告警，CTest **5/5 Passed**（`0.06s`：perf 0.00s, graph 0.00s, templates 0.01s, serving 0.00s, runtime_timing 0.05s）；`-Wmissing-declarations -Werror` `[55/55]` 0 告警；`gate1a_catalog_headers_mdecl=OK domain=33/33 standalone=42/42` | **PASS** |
| **Gate 1b** | `prologue-modeling:ubuntu24.04`（GCC 13.3.0，`:ro`）RelWithDebInfo `-DPROLOGUE_SANITIZER=asan_ubsan` `[60/60]` + CTest | 0 告警；CTest **5/5 Passed**（`6.15s`：perf 0.07s, graph 0.17s, templates 0.32s, serving 0.20s, runtime_timing 5.39s） | **PASS** |
| **Gate 1c** | `prologue-modeling:ubuntu24.04`（GCC 13.3.0，`--security-opt seccomp=unconfined`，`:ro`）RelWithDebInfo `-DPROLOGUE_SANITIZER=tsan` `[60/60]` + CTest | 0 告警；CTest **5/5 Passed**（`0.39s`：perf 0.03s, graph 0.03s, templates 0.04s, serving 0.02s, runtime_timing 0.27s） | **PASS** |
| **Gate 2** | `prologue-phase3-probes:local`（GCC 11.4.0，`--security-opt seccomp=unconfined`，`:ro`）`tests/probes` 三矩阵（`none`/`asan_ubsan`/`tsan`）+ 生产 `ascend` `[6/6]` / `pytorch` `[2/2]` Release 库 + 2 探针头 `-std=c++20 -Werror` 自包含 | `none` **2/2 Passed**（`0.08s`）、`asan_ubsan` **2/2 Passed**（`10.56s`：5.33s + 5.23s）、`tsan` **2/2 Passed**（`0.40s`：0.35s + 0.05s）；`libprologue_ascend_observer.so`、`libprologue_ascend_weights.so`、`libprologue_gloo.so` 0 告警编过；`gate2_probes_and_headers=OK` | **PASS** |
| **Gate 3a** | `git diff --exit-code .clang-format` + `prologue-modeling:ubuntu24.04` `clang-format 18 --dry-run --Werror`（98 C++ 文件，`:ro`） | `.clang-format` 零改动；`clang_format_files=98 OK` | **PASS** |
| **Gate 3b** | 宿主机 `ruff check --target-version py311 --no-cache src tests example` + 14 项扩展规则 + `ruff format --check --no-cache tests/python` | 默认规则 `All checks passed!`；14 项扩展规则 `All checks passed!`；`3 files already formatted` | **PASS** |
| **Gate 4a** | `prologue-modeling:ubuntu24.04`（Py3.12 + Gate 1a Release `PROLOGUE_BINARY=/build/prologue` + `PYTHONPYCACHEPREFIX=/tmp/pycache`，`:ro`）`compileall` + `unittest` + `/tmp/pkg` 离线 wheel 审计 | `compileall` 0 错；**Ran 38 tests in 1.786s — OK (skipped=3)**（含全部 5 项引擎二进制联调用例）；`wheel_entries=137 clean`（0 `tests/`，含 `share/prologue/performance_catalog.json`） | **PASS** |
| **Gate 4b** | `prologue-phase3-sglang:local`（Py3.11 + PyTorch + `PYTHONPYCACHEPREFIX=/tmp/pycache`，`:ro`）`compileall` + 缓存/隔离断言 + `unittest` | `compileall` 0 错；`sglang_py311_isolation=OK`；**Ran 38 tests in 9.570s — OK (skipped=5)**（覆盖全部 3 项 PyTorch 用例，与 Gate 4a 互补实现 **38/38** 全覆盖） | **PASS** |
| **Gate 4c** | `prologue-control:stage2-qualified-hooks`（Py3.11，`--entrypoint bash -w /tmp` + 拷贝最小子集至 `/tmp/ctrl`，`:ro`）导入与路径隔离断言 | `control_subset_isolation=OK file=/tmp/ctrl/prologue/__init__.py`（零 `prologue.host`/`torch_npu` 引入） | **PASS** |
| **Gate 5a** | `prologue-modeling:ubuntu24.04`（`:ro`）98 文件 4 组头序与组内字母序 + Iter 3 专项断言 + 全仓量化/MaxNB + `src/` 零测试 + 29 文档链接 + 5 域 12 子命令 `--help` | `include_order_98=OK intra_alpha_issues=0`；证实 `plan_l396_literal_hits=[214]` 为 `ScopeInfo` 合法引用，精确正则 0 命中；全仓 236 文件 50,433 LOC / 43,200 SLOC / `MaxNB <= 28`；`doc_links=29 broken=0`；`gate5a_iter3_static_and_cli=OK` | **PASS**（附 §五脚本注记） |
| **Gate 5b** | 宿主机 `git diff --check` + 16 项禁改路径 `git diff --exit-code` + 46 文件精确范围对账 | `HOST_GATES_3B_5B=OK`；`changed=46 expected=46 extra=[] missing=[]` | **PASS** |
| **独立超集审计** | 宿主机 `ruff` 13 类超集 + 容器内 AST E252 / Py3.11 兼容 / 块首空行注释 / `dict.fromkeys` 与死符号 grep | 超集仅余 28 项良性项（`16 RUF012` / `7 PLW2901` / `4 SIM102` / `1 PLW3301`）；`py_files=137 e252=0`；`.walk(` 仅 `os.walk` 与 `ast.walk`；`py_blank_comment=0 cpp_non_ns_blank_comment=0`（保 7 处 `namespace`）；残余 13 处 `fromkeys` 全为不可变值；死符号引用 0 残留 | **PASS** |
