# Phase 9 Iteration 2（`iter-2`）Round 1 终版权威审查报告

- **仲裁者**：`p9-i2-rev-merge-r1`（对照实时工作树、完整 `git diff 85f1884` 与全套隔离容器门禁独立复验，仲裁合并 `review-r1.a.md` 与 `review-r1.b.md`）
- **审查基线**：分支 `physics-modeling-and-modernization`，未提交工作树对照基线 `HEAD = 85f1884`（125 文件修改，`+820 / -1,011`，净 `-191` 行）
- **权威依据**：[`AGENTS.md`](../../../../../../AGENTS.md)（§1–§2）· [`swarm-workflow.md`](../../../swarm-workflow.md)（§4 四支柱宪法 & Step 5 审查仲裁）· [`phase-9-repo-quality-polish.md`](../../../phases/phase-9-repo-quality-polish.md) · [`phase9/iter-2/plan.md`](../plan.md) · `.agents/skills/{modern-cpp,python-dev,codebase-design,ponytail}`
- **只读声明**：仲裁过程未改动任何生产源码、测试、CMake、Dockerfile 或设计文档；所有容器复测均采用 `--rm --runtime runc --network none` 与 `:ro` 源码挂载，临时构建产物（`/tmp/p9-i2-rev-merge-rel`）已清理，工作树零污染。

---

## 一、总体结论

- **Verdict**：**`PASS`**
- **Must Fix（阻塞项）**：**`0`**
- **Suggestions（非阻塞，交接至 Iter 3）**：**`6`**（另将 Draft B 1 条参数权衡性微调核实后明确不纳入 Iter 3 动作清单）

**权威裁决说明**：本次实现（`p9-i2-impl-r1`）完整、克制且高保真地交付了 `phase9/iter-2/plan.md` 的全部 5 个工作包（WP-1 ~ WP-5）与全部 Non-Goals 红线守门，零新功能、零外部契约变更、零禁触文件修改。跨语言性能词表单源真相（`std::array` 生成、删除 Python 重复求值器与死类、默认词表只读缓存、消除轴副本与版本魔数）已彻底闭环；全仓死成员/死符号/5 个 `*_io.hpp` 16 个内部函数/28 条未用标准头与 18+1 处头文件分组倒置全部清零；生产 C++ 8 处 `Json::parse`、12 处零拷贝解码、11 处 Ranges 与 GCC 11.4 探针热路径净化全部达标；6 处多阶段核心长函数拆解等价清晰且无浅转发壳；全仓视觉呼吸感（`MaxNB <= 28`、块首空行注释清零、AST 实测 Python E252 清零）与文档命令口径全面一致。Draft A 与 Draft B 独立给出 `PASS / 0 Must Fix` 共识，并经仲裁者全量独立复测 Gate 1–5 证实成立。

---

## 二、双独立审查仲裁摘要（Draft A vs Draft B）

| 仲裁议题 | Draft A（`p9-i2-rev-a-r1`） | Draft B（`p9-i2-rev-b-r1`） | 仲裁者实时源码核验与最终裁决 |
| :--- | :--- | :--- | :--- |
| **1. 总体结论与 `Must Fix`** | `PASS`（`0` Must Fix） | `PASS`（`0` Must Fix） | **采纳共识（`PASS` / `0` Must Fix）**：全量核对 125 文件差异、Non-Goals 禁改边界与 Gate 1–5 全矩阵（含 42/42 引擎头 + 2/2 探针头 `-Werror` 独立自包含），未发现主线缺陷、漏删死代码、防御膨胀或兼容性回归。 |
| **2. 量化指标与行号锚点对齐** | 全部 LOC/SLOC/防御/门禁计数准确；引用 `solver.py:140`、`bindings.py:72`、`test_sglang_primitives.py:635` | 全部 LOC/SLOC/防御/门禁计数准确；引用 `solver.py:137`、`bindings.py:66`、`fitting.py:362,407-412` | **按实时工作树统一纠偏**：双方量化统计与仲裁实测完全一致；精确行号校正为 `solver.py:140`（`def predict`）、`bindings.py:66`（传 `AscendDeployment`）、`fitting.py:23,166,446`（`load_catalog().version`）、`:362`（`primitive_origins`）、`:409-413`（`merge_fitted_costs` 来源保留）、`test_host_orchestration.py:693` 与 `test_sglang_primitives.py:635`。 |
| **3. `fitting.py:446-447` 异常文案硬编码 `"v2"`** | Sug #3 | Sug #1 | **合并吸收为 Sug #1**：实核 `fitting.py:446` 已改用 `load_catalog().version`，L447 仍写死 `"publication requires a v2 costs snapshot"`（L418 类 docstring 亦提及 `v2`），Iter 3 可顺手同步为动态版本。 |
| **4. `workload.py:13` `is_integer` 返回 `TypeGuard[int]`** | Sug #2 | Sug #3 | **合并吸收为 Sug #4**：实核 `common/workload.py:13-24` 运行时短路安全，改为 Python 3.10+ stdlib `TypeGuard[int]` 零额外依赖且兼容 `control` 镜像与静态类型检查。 |
| **5. 残余 C++ 热路径微打磨（`graph_io.cpp` 4 处 & `templates_io.cpp` 1 处）** | Sug #1（`graph_io.cpp:154,177,204,369` 4 处枚举解码 `.get<std::string>()`） | Sug #2（`templates_io.cpp:341` `const auto & owner = ...text()`） | **分别吸收为 Sug #2、Sug #3**：实核 `state_access`/`resource_kind`/`direction_kind` 均接收 `std::string_view`，`graph_io.cpp` 4 处属实；`templates_io.cpp:341` 确为全引擎唯一残余 `const auto &` 绑定 `.text()`（且同块 L350 `std::ranges::find(...) != end()` 可并改 `std::ranges::contains`）。 |
| **6. 全仓剩余 ≥75L Python 函数评估** | Sug #4（`replenishment.py:265` 79L、`inputs.py:25` 75L） | 未提 | **吸收为 Sug #5**：AST 全量扫描证实 `src/python/` 现仅剩 4 个 ≥75L 函数（其中 `scheduler.py:31` 88L 与 `services.py:122` 81L 为 Non-Goals 保护项），其余 2 处留待 Iter 3 按深模块原则酌情评估、不强制拆解。 |
| **7. `coarsen.cpp:447,452` `rewrite_evidence` `reserve` 容量** | 未提 | Sug #4（按折叠前容量 `evidence.events.size()` / `work_ids.size()` 预留而非折叠后精确大小） | **核实属实但不列为 Iter 3 动作（依据 `ponytail` 原则驳回入单）**：实时读取 `coarsen.cpp:419-458` 确认 `rewrite_evidence` 已有 6 个形参；为小规模粗图瞬态向量的微量 `reserve` 冗余再增传 2 个尺寸参数会增加接口噪音且无实质收益，维持现状更佳。 |
| **8. `:ro` 容器门禁脚本健壮性备注** | Sug #5（`PYTHONPYCACHEPREFIX`、`/tmp/pkg`、`cd /tmp`） | Sug #5（同类三点 + 校验 `__file__`） | **合并吸收为 Sug #6**：仲裁实测证实 `prologue-control:stage2-qualified-hooks` 默认 `WORKDIR=/opt/prologue/control`，需 `cd /tmp`（或 `-w /tmp`）并断言 `prologue.__file__.startswith("/tmp/ctrl/")`，记录供 Iter 3 `plan.md` 门禁模板直接复用。 |

---

## 三、四支柱质量审计摘要与全仓净变化

### 3.1 全仓精确量化对照（`HEAD = 85f1884` → 当前工作树，仲裁者直测）

| 区域 | 文件数 | LOC（基线 → 当前 / 净变） | SLOC（基线 → 当前 / 净变） | `throw` / `raise` / `isinstance` | MaxNB |
| :--- | :---: | :---: | :---: | :---: | :---: |
| `src/shared/`（`.py`/`.json`） | 2 | 487 → 491 (**+4**) | 465 → 469 (**+4**) | 0 / 0 / 0 | —（`.py`: 12） |
| `src/engine/`（C++） | 83 | 15,359 → 15,310 (**-49**) | 13,524 → 13,475 (**-49**) | `throw`: 165 → 165 (**0**) | **28**（`actions.cpp`） |
| `src/probes/`（C++） | 7 | 1,318 → 1,320 (**+2**) | 1,129 → 1,132 (**+3**) | `throw`: 4 → 4 (**0**) | **27**（`runtime_timing.cpp`） |
| `src/python/`（`.py`） | 131 | 29,423 → 29,246 (**-177**) | 24,487 → 24,410 (**-77**) | `raise`: 318 → 318 (**0**)<br>`isinstance`: 51 → 51 (**0**) | **27**（`pd.py`） |
| **生产源码合计（`src/`）** | **223** | **46,587 → 46,367 (-220)** | **39,605 → 39,486 (-119)** | **487 → 487 (0) / 51 → 51 (0)** | **≤ 28** |
| `tests/engine/`（C++） | 5 | 1,824 → 1,832 (**+8**) | 1,695 → 1,698 (**+3**) | `throw`: 4 → 4 (**0**) | **26** |
| `tests/probes/`（C++） | 3 | 320 → 320 (**0**) | 283 → 283 (**0**) | `throw`: 2 → 2 (**0**) | **25** |
| `tests/python/`（`.py`） | 3 | 1,779 → 1,800 (**+21**) | 1,614 → 1,633 (**+19**) | `raise`: 1 → 1 / `isinstance`: 0 | **28** |
| `example/`（`.py`） | 2 | 122 → 122 (**0**) | 100 → 100 (**0**) | `raise`: 5 → 5 / `isinstance`: 0 | **11** |
| **整体改动规模** | **125 修改** | **`+820 / -1,011`（净 `-191`）** | — | **零退化、零新增兄弟猜忌** | **全仓 ≤ 28** |

Iter 2 专项质量门禁净变化（仲裁者直测）：

| 专项指标 | 基线（`85f1884`） | 当前工作树 | 达标状态 |
| :--- | :---: | :---: | :---: |
| 生成 `catalog.hpp` 裸 C 数组声明 | 3 类（`k*Keys[]`/`kPrimitives[]`/`kDtypeBytes[]`） | **0**（全部升级 `std::array`） | **PASS** |
| 33 域头（30 `core` + 3 `adapters`）预处理 JSON 泄漏 | 0 | **0**（33/33 洁净） | **PASS** |
| 全量头文件 `-Werror` 独立自包含编译 | — | **引擎 42/42 + 探针 2/2 全部通过** | **PASS** |
| 生产 C++ 除 `json_io.cpp:62` 外直接调用 `Json::parse` | 8 | **0** | **PASS** |
| 生产 C++ 旧迭代器对标准算法（`std::sort`/`unique`/`find`） | 11 | **0** | **PASS** |
| 生产与测试源码 `MaxNB`（非 JSON 代码文件） | 33L（24 处 > 28L） | **28L**（0 处 > 28L） | **PASS** |
| Python 块首 `:\n\n #` / C++ 非 `namespace` 块首 `{\n\n //` | 89 / 35 | **0 / 0**（7 处顶层 `namespace` 合法空行保留） | **PASS** |
| 全仓 98 个 C++ 文件 `#include` 分组倒置 | 18 | **0** | **PASS** |
| 全仓 Python AST 实测 PEP 8 E252（含 `src/shared`、`tests`、`example`） | 86 | **0** | **PASS** |
| `src/` 测试文件数 & 静态文档 29 条相对链接断链数 | 0 / 0 | **0 / 0** | **PASS** |

### 3.2 四支柱逐维审计

1. **支柱一：顶层架构与物理/业务主线正确性（WP-1、WP-3.5、Non-Goals 红线）—— PASS**
   - **跨语言词表 SSOT 闭环**：[`src/shared/generate_catalog_header.py`](../../../../../../src/shared/generate_catalog_header.py#L37-L97) 将 `k<Name>Keys`、`kPrimitives`、`kDtypeBytes` 全部生成为 `std::array`（聚合体使用双花括号 `{{...}}`），在 GCC 13.3 严格告警选项下零告警；[`host/performance/catalog.py`](../../../../../../src/python/prologue/host/performance/catalog.py) 删除 ~115 行零生产调用的重复求值器（`evaluate_model`、`ExtrapolationPolicy`、`AxisExtrapolation`、`ModelEvaluation`）与死类（`ByteRule`、`Primitive.byte_rule`、`PerformanceCatalog.payload`），模型适用性与受控外推策略彻底归属 C++ `service_model.cpp` 单源，`solver.py:140` 公开 `predict` 供 [`test_host_orchestration.py:693`](../../../../../../tests/python/test_host_orchestration.py#L693) 与引擎 Release 产物校验纳秒等价。
   - **默认词表只读缓存与单源去副本**：[`common/catalog.py:12-34`](../../../../../../src/python/prologue/common/catalog.py#L12-L34) 与 [`host/performance/catalog.py:71-72`](../../../../../../src/python/prologue/host/performance/catalog.py#L71-L72) 为默认路径增加 `@cache`（传自定义 `path` 保持直读隔离，`common/` 未引入 `host/` 依赖）；[`primitive_recipes.py:96-98,275-278`](../../../../../../src/python/prologue/integrations/frameworks/sglang/acquisition/primitive_recipes.py#L96-L98) 删除手写 `_PAYLOAD_AXES` 改为查词表唯一轴名；[`fitting.py:23,166,362,409-413,446`](../../../../../../src/python/prologue/host/performance/fitting.py#L409-L413) 消除 3 处 `schema_version == 2` 魔数、公开 `primitive_origins`（同步更新 `release.py:16,281`）、修复 `merge_fitted_costs` 保留 `previous.get("primitive_sources", ())` 且完整保留 `increment.py:195` 对本轮新增 holdout-only 文件的并集。
   - **单所有权收敛与三镜像边界**：[`common/workload.py:23-24`](../../../../../../src/python/prologue/common/workload.py#L23-L24) 统一 `is_nonnegative_int64`（删除 `options.py` `valid_ns` 与 `fitting.py` `_duration`，`control` 最小依赖子集无新增边）；[`trace.py:348-352`](../../../../../../src/python/prologue/integrations/platforms/ascend/analysis/trace.py#L348-L352) 提炼 `AscendTrace.active_owner` 替代 5 处重复过滤（同步在 `test_sglang_primitives.py:635` 绑定测试替身）；8 个非 control 模块共 14 处标准文件 `json.loads` 统一改走 `read_json`（删除 4 条死 `import json`，准确保留 `export.py:107` `parse_float=str`、`trace_store.py:363,366` `Decimal` 及 `autonomous.py:58` 先算摘要再解析）；[`trace_store.py:72-81`](../../../../../../src/python/prologue/integrations/platforms/ascend/trace_store.py#L72-L81) 抽取 `_host_clock` 统一主机时钟换算公式。
   - **核心不变量与红线守护**：[`spans.py:352-372`](../../../../../../src/python/prologue/integrations/platforms/ascend/analysis/spans.py#L352-L372) 严保 `SplitFuse::FAInfer` 与 `fa3_api_envelope` 归属；[`queue_dependencies.py:112-212`](../../../../../../src/python/prologue/integrations/platforms/ascend/analysis/queue_dependencies.py#L112-L212) 通过惰性生成器 `_resolve_waits` 严格保持原循环与图变更的交错顺序；`.clang-format`、`CMakeLists.txt`、`tests/probes/CMakeLists.txt`、`docker/`、`third_party/`、`host/cli.py`、`increment.py` 均未触动。

2. **支柱二：功能冗余、死代码与过宽接口清理彻底度（WP-2）—— PASS**
   - **C++ 死状态、5 个 `*_io.hpp` 私有化与 28 条死包含清零**：删除 `CpuMessages::priming_`/`prime()`（含 `native.cpp:83` 唯一调用）、`KvPool::request_capacity_`、`performance_io.hpp` 死前向声明 `class TemplateDefinition;` 与 `commands.cpp` 多余前向声明；将 5 个 `*_io.hpp` 共 16 个零外部调用内部函数迁入各自 `.cpp` 匿名命名空间（`adapters/sglang/serving_io.hpp` 同步删去冗余 `"adapters/sglang/workers.hpp"`，`work_features.cpp:14` 等顺带收拢割裂匿名命名空间）；全部 28 条未用标准头清零，补齐直接 IWYU 依赖并将 `performance_io.hpp:7` 收紧为 `<nlohmann/json_fwd.hpp>`；18 个倒置文件 + `gloo_timing.cpp`（`<ctime>` + POSIX 独立分组）全部归正，42/42 引擎头与 2/2 探针头均在 `-Werror` 下独立自包含。
   - **Python 死符号与隐蔽状态清零**：删除 `NativeSymbols` 全部 6 个零引用字段；删除 `contracts.py` 死函数 `runtime_identity`、4 处死重导出（断开 `acquisition/contracts.py -> observation/` 冗余依赖边）与单调用薄包装 `SGLangPlacement.platform_runtime()`（`bindings.py:66` 直接传 `AscendDeployment`）；删除 `broker.py` 仅写不读属性 `NativeCalls.closing`；移除 `LocalSchedulerBatch.select` 死参数 `phase` 并收窄 `readback` 返回 2 元组（同步更新 3 处调用与 `test_sglang_primitives.py:410`）；将 `LocalHostWork.selected_catalog` 迁入 `__init__` 实例属性并准确标注为 `tuple[str, int, WorkCatalog] | None`（纠正计划文档中的 `JsonObject` 笔误）。

3. **支柱三：代码精简度、热路径净化与防御边界纪律（WP-3）—— PASS**
   - 生产 `src/engine/` 除 `json_io.cpp:62`（`yyjson_is_raw`）外全部 8 处 `Json::parse` 统一迁移至 `parse_json`；12 处零拷贝 `.get_ref<const std::string &>()` 与 5 处 `serving_io.cpp` 按值 `const auto` 落地无误。
   - 现代 C++23 精炼全部到位：`templates_io.cpp:147-167` 以分支拆分的 `std::optional<nlohmann::json>` 取代 `shared_ptr` 并避免循环内复制 `*updated`；[`json_io.hpp:142-146`](../../../../../../src/engine/core/contracts/json_io.hpp#L142-L146) 内联模板化 `Publication::encode` 并移除 `<functional>`；[`work_costs.cpp`](../../../../../../src/engine/core/performance/work_costs.cpp#L120-L131) 去除 `struct Detail` 与双层 lambda 包装；`commands.cpp:224-231` 统一指定初始化器；11 处旧迭代器算法全部切换 C++23 Ranges（`graph_io.cpp:735,747` 同步以 `Json::array_t` 满足 `random_access_range`）。
   - GCC 11.4 探针热路径精准净化：[`native_calls.cpp:285,412-413`](../../../../../../src/probes/ascend/native_calls.cpp#L285-L286) 改用 `std::array<char, 128>` 与单次 `std::string_view symbol(name)`；[`gloo_timing.cpp:52-59`](../../../../../../src/probes/pytorch/gloo_timing.cpp#L52-L59) 抽离非模板 `gloo_library()`，在 GCC 11.4 下零告警通过全矩阵。
   - 防御边界严格守衡：`throw` / `raise` / `isinstance` 全零膨胀，未删真守卫，未添兄弟猜忌检查。

4. **支柱四：现代设计感、长函数解耦、视觉呼吸感与测试收口（WP-4 & WP-5）—— PASS**
   - 5 个多阶段 Python 函数（`commands.py::order_commands`、`queue_dependencies.py::synchronization`、`trace.py::AscendTrace.__init__`、`spans.py::device_spans`、`fitting.py::fit_domain_costs`）与 1 个 C++ 函数（[`coarsen.cpp:419-542`](../../../../../../src/engine/core/graph/coarsen.cpp#L419-L542) 提取 `rewrite_evidence`）均按自然业务阶段清晰拆分、抽象层级一致、无浅包装壳；Non-Goals #2 保护的线性/紧耦合函数均保持原结构。
   - 测试套件同等高质量：[`tests/engine/test_support.hpp`](../../../../../../tests/engine/test_support.hpp#L1-L36) 补齐 3 处自然空行并改常规 `if (!ok) throw ...`；[`tests/python/test_host_orchestration.py:128-137,455-458`](../../../../../../tests/python/test_host_orchestration.py#L128-L137) 增补 2 条聚焦回归断言覆盖 WP-1.3 与 WP-1.5。
   - 全仓视觉呼吸感与文档一致性闭环：块首多余空行接注释清零（Python 89→0，C++/Probes 非 `namespace` 35→0，保留 7 处顶层 `namespace` 空行），24 处 29–33L C++ 紧凑段在语义边界自然分段（全仓 `MaxNB <= 28`），Python E252 清零（86→0），98 个 C++ 文件 `clang-format 18` 零差异；[`docs/design/development.md:21`](../../../../../../docs/design/development.md#L21) 与 [`README.md:18`](../../../../../../README.md#L18) 构建测试命令完全对齐，29 条文档相对链接零断链。

---

## 四、Must Fix（阻塞项）

无（**`0` 项**）。

---

## 五、Suggestions（非阻塞建议，交接至 Iter 3 终审）

1. **同步 `FittedCosts.publish` 的动态版本号文案（SSOT 收尾）**：
   - 锚点：[`src/python/prologue/host/performance/fitting.py:446-447`](../../../../../../src/python/prologue/host/performance/fitting.py#L446-L447)（及 L418 类 docstring）。
   - 建议：校验条件已改用 `load_catalog().version`，异常文案可改为 `version = load_catalog().version` + `f"publication requires a v{version} costs snapshot"`，避免后续版本演进时文案失同步。
2. **补齐 `graph_io.cpp` 剩余 4 处枚举解码的零拷贝 `get_ref`**：
   - 锚点：[`src/engine/core/graph/graph_io.cpp:154,177,204,369`](../../../../../../src/engine/core/graph/graph_io.cpp#L154)（`state_access` 2 处、`resource_kind` 1 处、`direction_kind` 1 处，三者均接收 `std::string_view`）。
   - 建议：Iter 3 统一改为 `.get_ref<const std::string &>()`，与本轮 WP-3.2 其余 `*_io.cpp` 完全对齐。
3. **消除 `templates_io.cpp` 残余 1 处临时 `string_view` 引用绑定与 `ranges::find`**：
   - 锚点：[`src/engine/adapters/sglang/templates_io.cpp:341,350`](../../../../../../src/engine/adapters/sglang/templates_io.cpp#L341-L350)。
   - 建议：将 `const auto & owner = fields.at("owner").text();` 改为按值 `const auto owner = ...`，并将 L350 `std::ranges::find(resource_calls, owner) != resource_calls.end()` 顺手收紧为 `std::ranges::contains(resource_calls, owner)`。
4. **为 `is_integer` 增加 `TypeGuard[int]` 静态收窄注解**：
   - 锚点：[`src/python/prologue/common/workload.py:13-24`](../../../../../../src/python/prologue/common/workload.py#L13-L24)。
   - 建议：将 `def is_integer(value: object) -> bool:` 改为 `-> TypeGuard[int]`（Python 3.10+ stdlib，零外部依赖、兼容 `control` 镜像），便于静态类型检查器无告警收窄 `is_nonnegative_int64` 中的整数比较。
5. **按深模块原则评估全仓最后 2 处 75–79L 非保护 Python 函数**：
   - 锚点：[`src/python/prologue/host/acquisition/replenishment.py:265`](../../../../../../src/python/prologue/host/acquisition/replenishment.py#L265)（`advance`, 79L）与 [`src/python/prologue/verification/inputs.py:25`](../../../../../../src/python/prologue/verification/inputs.py#L25)（`build_execution_inputs`, 75L）。
   - 建议：Iter 3 终审时仅在存在清晰独立业务阶段时考虑拆解；若本身结构平坦紧凑则保持现状，严禁制造浅包装。
6. **在 Iter 3 `plan.md` 门禁脚本模板中固化 `:ro` 挂载健壮性参数**：
   - 在 `-v "$PWD:/repo:ro"` 只读挂载下：`python3 -m compileall` 需传 `-e PYTHONPYCACHEPREFIX=/tmp/pycache`；`pip wheel --no-build-isolation` 需先拷贝 `pyproject.toml` 与 `src/{python,shared}` 至 `/tmp/pkg`；`prologue-control:stage2-qualified-hooks` 需在执行 `python3` 前 `cd /tmp`（因其默认 `WORKDIR=/opt/prologue/control` 会抢占 `sys.path[0]`）并断言 `prologue.__file__.startswith("/tmp/ctrl/")`。

---

## 六、仲裁者独立验证复核台账（Verification Ledger）

以下全部 Gate 1–5 均由仲裁者（`p9-i2-rev-merge-r1`）在 `--rm --runtime runc --network none` 与 `/home/prologue:/repo:ro` 只读隔离环境下亲自独立复测，结果与 Draft A、Draft B 交叉吻合：

| 门禁 | 实测隔离环境与执行内容 | 仲裁者一手实测结果 | 结论 |
| :--- | :--- | :--- | :---: |
| **Gate 1a + 引擎头文件自包含** | `prologue-modeling:ubuntu24.04`（GCC 13.3.0）Release `[60/60]`（独立临时 `/tmp/p9-i2-rev-merge-rel`，已清理）+ CTest + `catalog.hpp` `std::array` 检查 + 33 域头 `g++ -E` 零 JSON + 全部 42 引擎头 `-Werror` 独立 `#include` 编译 | 0 告警；CTest **5/5 Passed**（0.07s）；`catalog_std_array=OK`；`domain_headers=33/33_clean`；`standalone_engine_headers=42/42_clean` | **PASS** |
| **Gate 1b（ASan + UBSan）** | `prologue-modeling:ubuntu24.04`（GCC 13.3.0）RelWithDebInfo `-DPROLOGUE_SANITIZER=asan_ubsan` `[60/60]` + CTest | 0 告警；CTest **5/5 Passed**（6.14s：perf 0.08s, graph 0.17s, templates 0.32s, serving 0.17s, runtime_timing 5.39s） | **PASS** |
| **Gate 1c（TSan）** | `prologue-modeling:ubuntu24.04`（GCC 13.3.0，`--security-opt seccomp=unconfined`）RelWithDebInfo `-DPROLOGUE_SANITIZER=tsan` `[60/60]` + CTest | 0 告警；CTest **5/5 Passed**（0.40s：perf 0.03s, graph 0.03s, templates 0.05s, serving 0.03s, runtime_timing 0.27s） | **PASS** |
| **Gate 2（GCC 11.4 探针全矩阵 + 探针头自包含）** | `prologue-phase3-probes:local`（GCC 11.4.0，`--security-opt seccomp=unconfined`）`tests/probes` 三矩阵（`none`/`asan_ubsan`/`tsan`，含 `native_calls_test`）+ 生产 `ascend`/`pytorch` Release 构建 + 2 探针头 `-std=c++20 -Werror` 独立编译 | `none` **2/2 Passed**（0.07s）、`asan_ubsan` **2/2 Passed**（10.56s）、`tsan` **2/2 Passed**（0.42s）；生产 `libprologue_ascend_observer.so`、`libprologue_ascend_weights.so`、`libprologue_gloo.so` 均 0 告警编过；`gate2_probes_and_headers=OK` | **PASS** |
| **Gate 3a & 3b（格式与 Lint）** | `git diff --exit-code .clang-format` + `prologue-modeling` `clang-format 18 --dry-run --Werror`（98 文件）+ 宿主机 `ruff check --target-version py311 --no-cache src tests example` + `ruff format --check --no-cache tests/python` | `.clang-format` 零改动；98/98 C++ 文件 `clang_format=OK`；`All checks passed!`；`3 files already formatted`；`gate3_format_lint=OK` | **PASS** |
| **Gate 4a（Py3.12 + Release 二进制 + Wheel）** | `prologue-modeling:ubuntu24.04`（Py3.12 + `PROLOGUE_BINARY=/build/prologue` + `PYTHONPYCACHEPREFIX=/tmp/pycache`）`compileall` + `unittest` + `/tmp/pkg` 离线 wheel 审计 | `compileall` 0 错；**Ran 38 tests in 1.794s — OK (skipped=3)**（含 5 项引擎二进制用例及 2 项 WP-4.3 新增用例）；`wheel_entries=137 clean`（0 `tests/`，含 `performance_catalog.json`） | **PASS** |
| **Gate 4b（Py3.11 + PyTorch 隔离）** | `prologue-phase3-sglang:local`（Py3.11 + PyTorch + `PYTHONPYCACHEPREFIX=/tmp/pycache`）`compileall` + 缓存/隔离断言 + `unittest` | `compileall` 0 错；`sglang_py311_isolation=OK`；**Ran 38 tests in 9.994s — OK (skipped=5)**（覆盖全部 3 项 PyTorch 用例，与 4a 互补实现 **38/38** 全覆盖） | **PASS** |
| **Gate 4c（`control` 子集隔离）** | `prologue-control:stage2-qualified-hooks`（`--entrypoint bash`，按 `control/Dockerfile` 拷贝至 `/tmp/ctrl`，`cd /tmp` 并断言 `prologue.__file__.startswith("/tmp/ctrl/")`） | `control_default_pwd=/opt/prologue/control`；`control_subset_isolation=OK file=/tmp/ctrl/prologue/__init__.py`（0 `prologue.host`/`torch_npu` 引入） | **PASS** |
| **Gate 5a & 5b（静态门禁、CLI 与工作树洁净）** | `prologue-modeling:ubuntu24.04` 全部 7 项 Iter 2 静态量化断言 + 5 域 12 子命令 `--help` + `git diff --check` + 禁改文件核查 | `MaxNB`: engine=28, probes=27, python=27, tests=28；块首空行注释=0（保留 7 处 `namespace`）；include 倒置=0（98 文件）；`Json::parse`=0；死符号=0；E252=0；29 链接断链=0；`src/` 测试文件=0；`cli_12_subcommands=OK`；`git diff --check` 0 错；禁改文件 0 改动 | **PASS** |
