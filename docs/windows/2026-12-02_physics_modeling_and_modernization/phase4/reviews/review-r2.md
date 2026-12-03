# Phase 4 独立深度审查报告（Round 2 定稿）

- **审查对象**：`/home/prologue`（分支 `physics-modeling-and-modernization`，相对基线 `0b441f0` 工作区改动：`76 M` 含 `75` 处 C++/CMake 与 `1` 处 `phase4/plan.md`、`10 D`、`12` 新增 C++ 文件；`0` 处 Python 源码修改；严格限定于 Closure C 与明确登记的 Phase 2/3 C++ 过渡缝）
- **审查与合入人**：`p4-review-gemini-r2`（初审）→ `p4-rev-merge-gemini-r2`（Step 7 独立源码/实证核验、合并与反钻牛角尖守门定稿）
- **权威基准**：`AGENTS.md`、`modern-cpp`、`codebase-design`、`ponytail`、`outline.md`、`phases/phase-4-cpp-engine-core-closure.md`、`phase4/plan.md`、`phase4/reviews/review-r1.md`、`swarm-workflow.md`
- **最终裁决（Final Verdict）**：**`REDO`**（**3 项 Must Fix**，**3 项非阻塞建议**；Round 2 整体完成度极高，Round 3 仅需针对 3 项已实证的精准缺陷做极小闭环修复）

---

## 一、执行摘要（Executive Summary）

经全量通读工作区改动源码，并在严格隔离容器（`--runtime runc --network none`，只读挂载 `/home/prologue`）下独立重建复测全部 Layer 1 / Layer 2 门禁与实证链路，确认 Round 1 的主要重头工程目标已高质量落地：

1. **全核心与全适配器零 JSON 闭环达成**：`src/engine/core/` 与 `src/engine/adapters/` 下全部 **74 / 74** 个非 `*_io.{hpp,cpp}` / 非 `tests.cpp` 文件经 `g++ -std=c++23 -E -H` 预处理均以 `exit 0` 且 `0` 次命中 `nlohmann` 通过；全部 JSON 编解码收拢至边缘 `*_io.{hpp,cpp}` 与 `tools/`，热路径 `"action"` 帧由 `serving_io.cpp` 直接通过 `yyjson` 单次解码并消除了热路径 `nlohmann::json::dump()`。
2. **错误语义三分、测试矩阵与构建矩阵全绿**：`TemplateDefinition::bind`、`TemplateSelection::select`、`ServiceTimes::{action,external}`、`ServingSession::run` 与 `sglang::serve` 全部落地 `std::expected` 业务缺口返回；新增/扩充的 3 份核心单测共 1,001 行；Release（5/5）、ASan/UBSan CPU（5/5）与 CANN SDK（6/6）、TSan（2/2，无需显式指定 `test_ascend_hal`）、GCC 11.4 独立探针（3/3 构型 + 默认 `LD_PRELOAD` 下 2/2 CTest）与 `clang-format 18.1.3` / `ruff` / `git diff --check` 全绿。
3. **Layer 2 核心长流与结构验证实证闭环**：独立编译二进制复跑通过 5,695 点 Phase 2 物理等价性（`2,566/2,566` 0 ns 偏差 + `3,129` 缺口一致 + `7/7` 契约全绿）、7 拓扑与 16 子命令基础对照、`residual`/`primitive`/`external` 三类 `--collect-gaps` 展开重查、实时端到端 1,102 动作 `verify structure`（`full_node_coverage=True`, `unconsumed=0`）与实时 512-token `long-decode-c1` 0-gap 路径（`completed_ns = 52,369,057,121`，512 输出与基线 `0 ns` 偏差，2.9 GB Full Trace 逐字节 SHA-256 一致，中位墙钟 `-8.6%`、user CPU `-31.1%`）。

然而，Step 7 对 `review-r2.gpt-suggestions.md` 对照源码、基线 `0b441f0` 及仓库内真实归档 PD 样本逐条独立复核后，证实仍有 **3 项真实的正确性/契约回归阻塞项（Must Fix）** 必须在 Round 3 做极小、精准的收口后方可封版：

1. **MF-1（由初审 `SF-1` 实证升级）**：`InterfaceConstruction` 的 `row_call` 因果校验对 imported / 非直出 `destination_port` 误建孤立顶点，**已在真实归档 PD `receiver.json`（`request_to_token.row_copy`）上直接导致 `prologue templates` 崩溃回归**（基线 `0b441f0` 正常通过）；
2. **MF-2（Round 1 `MF-4` 静态校验所有权迁移未闭环）**：`InstantiationMode::Runtime` 跳过 `CoarseGraph::validate()` 后，模板加载与候选组合入口仅校验无环、未校验 `serial` 资源链连续性与工作跨边界不变量，导致断开的串行资源链绕过加载并在 `Timeline::insert` 中静默并行调度且丢失前驱尾事件；
3. **MF-3（实时仿真缺口输出契约有损回归）**：`serving_io.cpp:473` 用归一化模板查找键覆盖了 `ServingAction::condition`，导致 `cost-gap.json` 与 `--collect-gaps` `gaps.json` 的 `invocation.condition` 丢失原始线帧条件（`batch_transform` `filter` 的 `empty`/`unchanged` 有损坍缩为 `effect: "control"`，`segment(result)` 丢失 `entry`/`exit`，`query(read)` 与资源 `segment` 丢失 `phase`）。

---

## 二、Round 1 整改项逐项收口核验表

### 2.1 Must Fix（`MF-1..MF-6`）核验

| 编号 | Round 1 缺陷摘要 | Round 2 源码与实证核验结论 | 状态 |
| :--- | :--- | :--- | :---: |
| **MF-1** | `core/templates/` 11/13 非 I/O 文件零 JSON 门禁失败；I/O 声明滞留 `library.hpp`；`library.cpp` 拼接残留；热路径 `StateBindings::contract()` 分配 JSON | `core/templates/` 全部 **13/13** 非 `template_io`/`tests` 文件预处理 `0` 命中 `nlohmann`；全部编解码声明与 `definition_digest`（`dump(-1, ' ', true)` ASCII SHA-256）、`query`/`evidence`/`supplement`/`TemplateGap` 边缘 I/O 收拢至 `template_io.{hpp,cpp}`（35 / 1,048 行）；`library.cpp` 重复 `#include` 拼接已清除；落地强类型 `InterfacePort`、`StateContract`、`ParameterBindError`、`LocalContract`、`CanonicalJson`，`StateBindings::contract()` 为纯 C++ 零 JSON 分配；`production.cpp` 使用 `Expression::make` 纯 C++ 构造；`production`/`families`/`local`/`supplement`/`validation` 改用结构比较；`Expression::Value` 保持 `<std::int64_t, Operation, std::string>` 与基线 `nlohmann::json::operator<` 一致；`instance.cpp` 移除 `graph_io.hpp`（另 `query_template` 成员几何输入兼容性见非阻塞 **S-1**） | **CLOSED** |
| **MF-2** | `core/serving/` 12/33 非 I/O 文件零 JSON 门禁失败；热路径未 `yyjson` 直解且 `raw_json = source.dump()`；`InvocationBindings` 空 `transport_order` 回归；双形态 `host_tails` 构造期过度校验 | `core/serving/` 全部 **33/33** 非 `serving_io`/`tests` 文件及 `adapters/sglang/{actions,serving,workers}.{hpp,cpp}` **6/6** 文件预处理 `0` 命中 `nlohmann`；`ControlPeer` 改用强类型 `PeerCommand`/`PeerMessage`；`serving_io.cpp`（884 行）对 `"action"` 帧直接以 `yyjson` 单次解码并消除正常热路径 `nlohmann::json::dump()`；`actions.cpp` 零 `parse_json`；`InvocationBindings::transport_order` 改为 `std::optional<std::vector<std::string>>`；`ExecutionInputs` 仅在实际进入语义回退时要求 `host_tails`；`RequestDelivery`、`CpuMessages`（`Phase : std::uint8_t`）、`NativeController`（`std::variant`+`std::visit`）、`ServiceTimes` 均完成强类型化。**但** `serving_io.cpp:473` 直接用归一化模板键覆盖了 `ServingAction::condition`，导致 `cost-gap.json`/`gaps.json` 的 `invocation.condition` 丢失原始线帧条件（记为 Round 2 **MF-3**） | **PARTIAL**（见 Round 2 **MF-3**） |
| **MF-3** | 核心业务缺口未完成 `std::expected` 错误语义三分 | 全链落地 `std::expected`：`TemplateDefinition::bind -> std::expected<Parameters, ParameterBindError>`、`TemplateSelection::select -> std::expected<TemplateEntry, TemplateGapInfo>`、`ServiceTimes::action -> std::expected<GraphTiming, CostGapInfo>`、`ServiceTimes::external -> std::expected<ServiceDuration, ExternalGapInfo>`、`ServingSession::run -> std::expected<ServingResult, ServingGap>`、`sglang::serve -> std::expected<ServedOutput, ServingGap>`；仅最外层 `tools/serving.cpp` 将 `ServingGap` 序列化落盘，CLI 退出码与既有 Python `PredictionSession` 零破坏 | **CLOSED** |
| **MF-4** | `InstantiationMode::Runtime` 校验所有权两处漏洞（模板加载无环丢弃返回值 + `row_call` 重复成员计数漏洞） | 1）`library.cpp:228-229` 补齐无环校验，`validation.cpp:105-124` 补齐重复 `row->member` 与静态端口/storage/writer 校验，`instance.cpp:266-287` 保留运行期打包切片校验且不误拒 0-writer `packing`，正确保留 `entries.cpp:151` 离线切图 `graph_.validate()`；2）**但**新加的 `library.cpp:231-243` `row_call` 因果校验对 imported `destination_port` 误建孤立顶点，已在真实 PD `receiver.json` 上复现编译崩溃（记为 Round 2 **MF-1**）；3）静态模板加载与候选组合入口尚未承接 `CoarseGraph::validate_edges:210-227` 的 `serial` 资源链连续性校验，导致 `Runtime` 会将断开串行链静默送入 `Timeline::insert`（记为 Round 2 **MF-2**） | **PARTIAL**（见 Round 2 **MF-1**, **MF-2**） |
| **MF-5** | `templates`/`serving`/`performance` 单测覆盖严重不足且 `prologue_serving_tests` 未链接 `prologue_sglang` | `src/engine/CMakeLists.txt:95` 将 `prologue_serving_tests` 链接至 `prologue_sglang`；`core/templates/tests.cpp`（398 行）、`core/serving/tests.cpp`（317 行）、`core/performance/tests.cpp`（286 行）精准覆盖了 Round 1 指定的全部核心等价性与负例（Round 3 仅需为 MF-1/MF-2/MF-3 及 S-1 补充对应回归单测） | **CLOSED** |
| **MF-6** | Layer 2 三大实证未闭环（512-token 长流/0-gap/4-job `serve-batch`/基准、完整 `verify structure`、`--collect-gaps` `primitive`+`external` 展开重查） | 1）严格沿 `definitions[def]["work"][interval]["kind"] == "host"` 对 Phase 2 独立样本副本离线投影重拟合得到冻结 `costs.json`（原始 Phase 2 归档零改动），打通 512-token `long-decode-c1` 双模式 `0 ns` 对照、0-gap `--collect-gaps`、4-job `serve-batch` 与 3 次性能/RSS 基准；2）以磁盘完整匹配资产独立实时跑通 1,102 动作 `verify structure`；3）独立重跑 `residual`（8/8）、`primitive`（4/4）、`external`（3/3）三类展开重查 100% 一致 | **CLOSED** |

### 2.2 Suggestions（`S-1..S-5`）核验

| 编号 | Round 1 建议摘要 | Round 2 核验结论 | 状态 |
| :--- | :--- | :--- | :---: |
| **S-1** | `performance_io.cpp` 缩窄单步 `features["steps"]` 时同步将 `failure.step` 置 `0` | `src/engine/core/performance/performance_io.cpp:580-581` 已在缩窄 `features["steps"]` 后同步赋值 `failure.step = 0` | **CLOSED** |
| **S-2** | `src/probes/ascend/CMakeLists.txt` 补充 `add_dependencies(native_calls_test test_ascend_hal)` | `src/probes/ascend/CMakeLists.txt:36` 已补充；独立 TSan 构建显式省略 `test_ascend_hal` 目标时自动编出 stub 且 `2/2` CTest 全绿 | **CLOSED** |
| **S-3** | `adapters/sglang/workers.cpp` `expert_traffic` 缺失改显式报错 | `src/engine/adapters/sglang/workers.cpp:110-111` 改为 `find` 并抛出 `"missing expert_traffic binding: " + key` | **CLOSED** |
| **S-4** | `tools/execution_trace.hpp` 下沉 `<nlohmann/json.hpp>` 并用容器 `clang-format 18.1.3` 检查 | `src/engine/tools/execution_trace.hpp:13` 改用 `<nlohmann/json_fwd.hpp>`；容器 `clang-format 18.1.3` 全量检查 0 格式偏差 | **CLOSED** |
| **S-5** | `core/templates/entries.cpp` 手写 Kahn 排序复用 `dependency_order()`（保留 L151 `graph_.validate()`） | `src/engine/core/templates/entries.cpp:263-267` 已复用 `dependency_order(next)`，同时正确保留 L151 `graph_.validate()` | **CLOSED** |

---

## 三、Must Fix 与非阻塞建议（Round 3 精准收口清单）

### 3.1 Must Fix（阻塞项 — 3 项，均经独立源码与实证复现确认）

#### MF-1：`InterfaceConstruction` 的 `row_call` 发布因果校验对 imported / 非直出 `destination_port` 误建孤立顶点，直接破坏真实 PD `receiver.json` 模板编译

- **具体文件与行号**：`src/engine/core/templates/library.cpp:212-243,286-294`（对比 `src/engine/core/templates/instance.cpp:158-170` 与 `src/engine/core/graph/graph.cpp:74-95`）。
- **真实触发路径与实测反例**：
  - 仓库内真实归档的 SGLang PD receiver 采集样本 `data/deprecated/multi-config-prediction/dev/m2/cases/qwen8-pd-tp1-tp2/receiver-row/local-cut-identity/acquisition/structure/receiver.json`（对应 `src/python/prologue/integrations/frameworks/sglang/observation/serving.py:204-220` `receiver_row`）在 `def 1`（`role="segment"`）下包含 `row_call`（`parent_port="cache_locations"`, `destination_port="destination"`），其中 `destination` 端口对应的边界 `dest_boundary = 3` **位于 `call.contract.imports`（`in imports: True`, `in exports: False`）**。
  - **独立容器对比实测**：
    - 基线 `0b441f0`：`prologue project "$SRC" /tmp/base_g.json && prologue templates /tmp/base_g.json /tmp/base_t.json` → **exit 0（编译通过）**；
    - Round 2 候选：`prologue project "$SRC" /tmp/g.json && prologue templates /tmp/g.json /tmp/t.json` → **exit 1 崩溃**，报错 `prologue: template packed output can publish before its row writer at request_to_token.row_copy`。
  - **根因**：`InterfaceConstruction` L214-224 已通过 `visible` 将子调用的 `call.contract.imports` 映射为父图实际顶点 `event(frame, call.imports[imported])`，并将 `call.contract.exports` 映射为 `event(frame, {exported, child, false})`；但 L239 绕开 `call.contract` 与 `visible`，直接调用 `event(callee, output(body.ports, row->destination_port).event)`。而 `event()`（L286-294）只向下解 `reference.child`、从不向上解 `reference.imported`，导致为 imported `destination_port` 新建了一个无任何出边的孤立顶点 `{&callee, true, idx}`，必然触发 `"template packed output can publish before its row writer"`；同样，若 `destination_port` 为仅经 `call.contract.causality` 连接到导出边界的内部端口事件，也会因未查询 `call.contract.causality` 而被误拒（且在 `dependency_order` 之后才污染 `endpoints_`/`successors_`）。
- **影响范围**：真实 SGLang PD 解耦场景的 `LocalPrebuilt` / `request_to_token.row_copy` 模板编译与加载完全不可用（相对基线 `0b441f0` 的严重生产回归）。
- **归属生产者**：`src/engine/core/templates/library.cpp`（`InterfaceConstruction`）与 `src/engine/core/templates/tests.cpp`。
- **最小修复边界**：
  1. 在 `InterfaceConstruction`（`library.cpp:212-243`）保留每个 `child` 的 `visible` 映射，按 `call.contract.ports` 查找 `row->destination_port`（`Direction::Output`）的边界编号 `dest_boundary`，**不再**调用 `event(callee, ...)` 亦不向 `endpoints_`/`successors_` 追加孤立顶点：
     - 若 `dest_boundary` 在 `visible` 中（涵盖 imported 与 exported 两种边界），取 `source = visible.at(dest_boundary)`，校验 `source == target || reachable(source)[target]`；
     - 否则（子帧内部端口边界，不可能等于父帧 `target`），校验 `call.contract.causality` 中存在边 `(dest_boundary, next)` 且 `next` 在 `visible` 中满足 `visible.at(next) == target || reachable(visible.at(next))[target]`；
  2. 在 `src/engine/core/templates/tests.cpp` 补充正/负单测：覆盖 imported `destination_port` 等于父 `packed` 发布事件、imported `destination_port` 先行于父 `packed` 事件、内部 `destination_port` 经导出事件到达父 `packed` 事件三类正例，以及 `destination_port` 无法到达父 `packed` 事件的负例；
  3. 实测真实归档 `receiver.json` 执行 `prologue project` + `prologue templates` 通过且结果与基线 `0b441f0` 一致。

---

#### MF-2：`InstantiationMode::Runtime` 跳过 `CoarseGraph::validate()` 后，模板加载与候选组合未校验 `serial` 资源链连续性，导致 `Timeline::insert` 静默并行调度与丢失尾事件

- **具体文件与行号**：`src/engine/core/templates/validation.cpp:258-290`、`src/engine/core/templates/library.cpp:210-229`、`src/engine/core/templates/families.cpp:104-123,160-170`、`src/engine/core/templates/instance.cpp:88-91`（对比 `src/engine/core/graph/graph.cpp:176-227` 与 `src/engine/core/serving/execution/timeline.cpp:235-243`）。
- **真实触发路径与实测反例**：
  - 构造外部 `templates.json`（属 `plan.md` §2.2.3 明确的外部文件边界），在单个 `serial` 控制线程上定义 `0 -> 1` 与 `2 -> 3` 两个工作区间、省略 `1 -> 2`（或两个子调用共享同一 `serial` 资源但父图未以边串联两者）。
  - `InterfaceConstruction`（`library.cpp:228`）仅检查 `dependency_order(successors_).size() != successors_.size()`（无环），两条独立链均无环，因此 `TemplateLibrary::validate()` 与 `query-template` 直接放行；
  - 基线 `0b441f0` 的 `serve`/`instantiate` 以及 Round 2 `InstantiationMode::Full` 均在 `CoarseGraph::validate_edges()`（`graph.cpp:220-224`）报错 `"serial resource has incomparable or discontinuous event boundaries"`；
  - 而 Round 2 `InstantiationMode::Runtime`（`instance.cpp:89-90`）跳过 `graph_.validate()`，直接将该断链图交给 `Timeline::insert`（`timeline.cpp:235-242`）：两条链的链头（`!has_previous`）被**同时**挂到 `preceding[resource]` 上在单一串行线程/流上并发执行，且 `tails_[resource]` 循环被后者覆盖，静默丢弃前一条链的尾事件，导致后续动作不等待 `0 -> 1` 完成、产出静默错误的时间线仿真结果。
- **影响范围**：`plan.md` §2.1.3 静态校验所有权迁移存在真实缺口；外部输入 `templates.json` 断链不再 fail-fast，而是静默破坏串行资源物理因果语义。
- **归属生产者**：`src/engine/core/templates/validation.cpp`（及 `families.cpp` 组合替换入口）与 `src/engine/core/templates/tests.cpp`。
- **最小修复边界（严防在子帧孤立误杀）**：
  1. **注意避免在非根子帧 `InterfaceConstruction` 中孤立要求单链**（若父图在子帧两个边界之间穿插同一串行资源的事件，子帧单独看并非直接单链；且若两个子帧各自私有用到同一串行资源但未导出该资源边界，父帧 `InterfaceConstruction` 根本看不见）。
  2. 正确做法是在 `validation.cpp` 中增加一个轻量静态展平校验辅助（仅依赖静态 `definition.events`/`work`/`edges` 与 `frame.resources`，零运行期参数依赖，不复制完整 `CoarseGraph`），对展平后的事件/工作/边执行与 `CoarseGraph::validate_edges()`（`graph.cpp:176-227`）完全等价的静态检查（`work` 端点同资源且非自环、入口不重复计费、`edge` 非自环、无环、同一 `serial` 资源的拓扑相邻事件存在直接边且工作区间不跨越未切分串行边界）：
     - 在 `TemplateLibrary::validate_observations()` 中对每条根 `entry.frame`（以及将其各层 `alternatives` 原位替换后的根树）一次性执行；
     - 在 `FamilyIndex`（`families.cpp`）将 `LocalImplementation` donor 替换进接收方帧时，以同一辅助函数对替换后的根树一次性校验（`Runtime` 热路径继续 0 开销跳过全图校验）；
  3. 在 `src/engine/core/templates/tests.cpp` 补充单测：拒绝单帧断开的 `serial` 链、拒绝跨子调用断开的 `serial` 链、拒绝跨未切分串行边界的 `work`、拒绝引入断链的 `LocalImplementation` donor，同时验证嵌套子调用共享同一 `serial` 资源且经父图串联的合法模板（以及真实 `receiver.json`）100% 通过。

---

#### MF-3：`serving_io.cpp` 用归一化模板查找键覆盖了 `ServingAction::condition`，导致 `cost-gap.json` 与 `--collect-gaps` `gaps.json` 丢失原始动作条件

- **具体文件与行号**：`src/engine/core/contracts/serving.hpp:108-117`、`src/engine/core/serving/serving_io.cpp:462-477`、`src/engine/adapters/sglang/templates_io.cpp:337-365`、`src/engine/core/serving/service_times.cpp:47,58-63`（对比基线 `0b441f0:src/engine/core/serving/service_times.cpp:47-51` 与 `src/engine/core/performance/performance_io.cpp:634-644`）。
- **真实触发路径与源码证据**：
  - Python 控制端 `BatchTransform.complete`（`src/python/prologue/integrations/frameworks/sglang/shared/selection.py:270-291`）发送的线帧条件为 `{"transformation": {"operation": "filter", "outcome": "empty" | "unchanged" | "subset"}}`；同样，`segment(owner=="result")` 携带 `entry`/`exit`，`query(read)` 与资源类 `segment` 携带 `phase`。
  - 基线 `0b441f0` 中，`ServingAction::condition` 保存**原始线帧条件**，仅在 `NativeActionGraphs::select`（`actions.cpp:104`）调用 `NativeTemplates::condition` 生成模板查找键；因此 `cost-gap.json` 的 `invocation.condition` 完整保留原始线帧条件（基线注释明确声明：`// Keep the measured work identity separate from the live invocation an adapter can use to reproduce it.`）。
  - Round 2 在 `serving_io.cpp:473` 直接把 `decode.condition(name, condition)`（即 `NativeTemplates::condition` 的结果）写入 `ServingAction::condition` 并丢弃原始线帧切片，导致真实在线仿真中一旦 `batch_transform`、`segment(result)`、资源 `segment` 或 `query(read)` 触发 `cost-gap.json` 或 `--collect-gaps` `gaps.json`，其 `invocation.condition` 会丢失 `entry`/`exit`/`phase` 并把 `filter` 的 `empty` 与 `unchanged` 有损坍缩为 `{"effect": "control"}`，无法还原真实触发条件。
- **影响范围**：破坏 `cost-gap.json` 与新交付 `--collect-gaps` `gaps.json` 的外部输出契约与 Phase 6 补采交接保真性（违背 `plan.md` §3.7 向后契约一致要求）。
- **归属生产者**：`src/engine/core/contracts/serving.hpp`、`src/engine/core/serving/serving_io.cpp`、`src/engine/core/serving/service_times.cpp`、`src/engine/core/serving/tests.cpp`。
- **最小修复边界**：
  1. 在 `ServingAction`（`serving.hpp`）中保留 `CanonicalJson condition`（供 `TemplateSelection` 与 `TemplateGapInfo` 使用的规范查找键），新增轻量字段 `CanonicalJson invocation_condition`（或 `std::string raw_condition_json`），由 `serving_io.cpp:464` 在 `yyjson` 解码边直接记录 `condition.wire_json()`（零额外 JSON 解析，不引入 `nlohmann` 到 core）；
  2. `ServiceTimes::action`（`service_times.cpp:47`）构造 `GapInvocationSummary` 时优先使用原始线帧条件（若单元测试未填则回退 `action.condition`），使 `cost-gap.json` 与 `--collect-gaps` `gaps.json` 的 `invocation.condition` 与基线 `0b441f0` 完全一致，同时 `TemplateSelection` 与 `template-gap.json` 继续使用归一化 `action.condition`；
  3. 在 `src/engine/core/serving/tests.cpp` 补充单测：经 `read_peer_message` + `sglang::NativeTemplates::condition` 解码一条 `batch_transform`（`operation: "filter", outcome: "empty"`）动作帧，断言 `action.condition` 归一化为 `effect: "control"`，而 `serving_cost_gap_document` / `gap_report_document` 写出的 `invocation.condition` 完整保留 `{"transformation": {"operation": "filter", "outcome": "empty"}}`。

---

### 3.2 Suggestions（非阻塞建议 — 3 项）

以下 3 项不构成独立阻塞，其中 **S-1** 为已验证的 `query-template` CLI 边角兼容回归（仅约 10 行改动），建议在 Round 3 一并顺手收口：

1. **S-1（`src/engine/core/templates/template_io.cpp:731-743`：`query-template` 兼容无 `"id"` 的成员几何查询）**：
   - 基线 `0b441f0`（`bindings.cpp:14-17,56-64`、`selection.cpp:300-318`）中 `prologue query-template` 仅读取 `members` 的几何字段 `context_tokens`/`new_tokens`（不要求请求 `"id"`，且 `ObservedArguments::members()` 本身亦构造空 `id`）。Round 2 在 `template_io.cpp:737` 复用了执行图解码器 `read_scope_work(demand)`（`graph_io.cpp:41-42`），导致向 `query-template` 传入纯几何 `members: [{"context_tokens": 0, "new_tokens": 1}]` 时报 `key 'id' not found`。当前现役 Python 调用方均传带 `id` 的 `template-gap.json`，但建议在 `template_io.cpp` 中为 `query_template` 提供 10 行左右的轻量成员几何解码（保留 `demand.dump()` 作为缺口诊断上下文、`"id"` 缺失时置空串），同时保持执行图 `read_scope_work` 的非空唯一请求 ID 约束，并补一条单测。
2. **S-2（`src/engine/core/serving/controller/native.cpp:178,260`：两处异常消息残留尾随冒号）**：
   - 移除 JSON dump 后，L178（`"native input read reached after its observed return: "`）与 L260（`"native input entered after its supplied return window: "`）仍保留尾随 `": "`，顺手清理或补上强类型标识（如 `name`）即可。
3. **S-3（GCC 11.4 独立探针构建 CMake 告警说明）**：
   - 在 `prologue-cohesion-sglang:ubuntu22.04` 中独立配置 `src/probes/ascend`（完整探针构型）时，`find_package(Torch)` 会从镜像上游 `/usr/local/python3.11.15/lib/python3.11/site-packages/torch/share/cmake/Torch/TorchConfig.cmake:22` 输出 1 条既有的 CMake `kineto_LIBRARY-NOTFOUND` 告警；Prologue 自身 CMake 与全部 C++ 编译单元在 GCC 13.3 与 GCC 11.4 下均为 **0 error / 0 compiler warning**，属上游基础镜像特性而非本 Phase 缺陷。

### 3.3 Observations（工程质量与实证亮点）

1. **边界清晰度与模块深度显著提升**：整个 `src/engine/` 中仅 26 个明确位于 I/O 边界或测试夹具的文件提及 `nlohmann`（5 对核心 `*_io.{hpp,cpp}`、4 份核心 `tests.cpp`、3 对适配器 `*_io.{hpp,cpp}`、6 份 `tools/` 边界文件），`core/` + `adapters/` 非 I/O 领域层 **74 / 74** 零 JSON 传递依赖，且通过删除 10 份碎片/转发文件使结构更扁平。
2. **真实热路径性能收益可观**：移除每动作 `nlohmann::json::dump()`、消除 `Runtime` 路径 `StateBindings::contract()` JSON 分配以及 `yyjson` 热路径直解，在 512-token 长流 `long-decode-c1` 上带来 **-31.1% 用户态 CPU 时间**（`20.58s -> 14.18s`）与 **-8.6% 端到端墙钟时间**（`45.17s -> 41.27s`）的实测收益。
3. **跨阶段契约一致性稳固**：Phase 2 5,695 个物理模型点 0 ns 等价、Phase 3 `WorkKind::Host` KV 读语义、Phase 4 `BoundaryCondition::derived_window` 与 2.9 GB Full Trace 逐字节等价性均经独立实证闭合，Round 3 修复上述 3 项精准回归后即可干净封版。

---

## 四、独立验证复核台账与 Step 7 守门摘要

### 4.1 独立验证复核台账（`p4-review-gemini-r2` + `p4-rev-merge-gemini-r2`）

以下验证均在只读挂载 `/home/prologue` 的隔离 Docker 容器（`--runtime runc --network none`）或只读宿主机命令中独立构建并执行，工作区无任何遗留文件：

| 验证类别 | 独立执行环境与命令要点 | 实测观测结果 | 结论 |
| :--- | :--- | :--- | :---: |
| **Release 构建 + 纯 CPU CTest** | `prologue-modeling:ubuntu24.04`（GCC 13.3.0）：`cmake -S /home/prologue -B /work/rel -G Ninja -DCMAKE_BUILD_TYPE=Release && cmake --build /work/rel --parallel && ctest --test-dir /work/rel --output-on-failure` | 69/69 目标编译通过，**0 error / 0 warning**；**5/5 CTest 全绿**（`performance`/`graph`/`templates`/`serving`/`runtime_timing_test`，0.05s） | **PASS** |
| **Core + Adapter Zero-JSON 预处理门禁** | 同容器逐一对 `src/engine/core/` 与 `src/engine/adapters/` 全部 74 个非 `*_io.{hpp,cpp}` / 非 `tests.cpp` 执行 `g++ -std=c++23 -I/home/prologue/src/engine -I/work/rel/src/engine/generated -x c++ -E -H <file> -o /dev/null`（先断言 `exit == 0`） | **74/74 `exit == 0` 且 `0` 次命中 `nlohmann`**（`contracts` 6、`graph` 11、`performance` 5、`templates` 13、`serving` 33、`adapters/sglang` 6） | **PASS** |
| **Debug ASan/UBSan（CPU + CANN SDK）** | 同容器 `-DCMAKE_BUILD_TYPE=Debug -DPROLOGUE_SANITIZER=asan_ubsan`（无 CANN SDK；及只读挂载 CANN 8.5.0 头文件） | CPU 构型 **5/5 全绿**；CANN SDK 构型 **6/6 全绿**（含 `prologue_ascend_observer` 与 `native_calls_test`），0 ASan/UBSan 报告 | **PASS** |
| **Debug TSan 探针并发测试（含 S-2 核验）** | 同容器 `-DCMAKE_BUILD_TYPE=Debug -DPROLOGUE_SANITIZER=tsan -DPROLOGUE_ASCEND_INCLUDE_DIR=...`，显式不传 `test_ascend_hal` 目标 | `test_ascend_hal` 自动编出；**2/2 CTest 全绿**（0 TSan race） | **PASS** |
| **GCC 11.4 独立探针回归（默认 `LD_PRELOAD`）** | `prologue-cohesion-sglang:ubuntu22.04`（GCC 11.4.0，保留默认 `LD_PRELOAD`）：构建 `src/probes/ascend` 全量、`src/probes/pytorch`、`PROLOGUE_PROBE_TESTS_ONLY=ON` + CTest | 3 组构型 **0 compiler error / 0 compiler warning**（上游 `TorchConfig.cmake:22` 提示见 S-3）；**2/2 CTest 全绿** | **PASS** |
| **格式与静态检查** | 宿主机 `ruff check --no-cache src example`、`git diff --check 0b441f0`；容器 `clang-format 18.1.3` 检查全部 84 份新增/修改 C++ 文件 | `ruff`、`git diff --check`、`clang-format 18.1.3` 全绿（0 问题） | **PASS** |
| **Phase 2 物理等价性与契约回归** | `prologue-modeling:ubuntu24.04`：新编译 `/work/rel/prologue` 重跑 5,695 点 `cost-points` + `check_physical_parity.py` 与 `check_contracts.py` | **2,566 / 2,566 成功点 `0 ns` 偏差**，**3,129 缺口一致**；**7/7 契约全绿** | **PASS** |
| **7 拓扑、子命令对照与 `--collect-gaps` 展开重查** | 同容器对照 `0b441f0` 与候选：7 拓扑（无 `row_call`）、8 其余子命令、4 项非法 CLI 组合与 `residual`(8/8)/`primitive`(4/4)/`external`(3/3) 展开重查 | 7 拓扑与 8 子命令输出 100% 一致；三类缺口展开重查 100% 一致（但未覆盖 `row_call` 归档与 `batch_transform` cost-gap） | **PASS** |
| **实时端到端 `verify structure`（1,102 动作）与 512-token `long-decode-c1`** | `prologue-control:stage2-qualified-hooks`：实跑 1,102 动作 `verify structure`、512-token `long-decode-c1` 0-gap，并复核 Round 2 归档 4-job `serve-batch`、2.9 GB Full Trace SHA-256 与 3 次长流基准 | `verify structure` `full_node_coverage=True, unconsumed=0`；512-token 0-gap 与基线 `0 ns` 偏差；Full Trace SHA-256 逐字节一致；中位墙钟 `-8.6%`、user CPU `-31.1%` | **PASS** |
| **Step 7 真实归档 PD `receiver.json`（含 `row_call`）基线对照** | `prologue-modeling:ubuntu24.04`（只读挂载）：分别用 `git archive 0b441f0` 基线与 Round 2 候选编译二进制对 `data/deprecated/.../receiver-row/local-cut-identity/acquisition/structure/receiver.json` 执行 `prologue project` + `prologue templates` | **基线 `0b441f0` PASS**（`def 1` `child 0/1` `row_call` `destination_port` 的 `dest_boundary=3` 位于 `imports`）；**Round 2 候选 FAIL（exit 1）**，报 `template packed output can publish before its row writer at request_to_token.row_copy` | **FAIL**（见 **MF-1**） |

### 4.2 Step 7 独立核验、吸收与反钻牛角尖守门摘要（`p4-rev-merge-gemini-r2`）

对照当前源码、基线 `0b441f0`、Python 控制/补采代码与隔离容器实测，对 `review-r2.gpt-suggestions.md` 全部 **4 条独立复核建议**逐一核验处置（零臆断、零虚报）：

1. **吸收并升级为 `MF-1`（GPT #2 / 原初审 `SF-1`）**：独立在隔离容器以真实归档 PD `receiver.json`（`request_to_token.row_copy`）实证复现：基线 `0b441f0` 编译通过，Round 2 因 `library.cpp:239` 对 imported `destination_port`（`dest_boundary=3 ∈ call.contract.imports`）调用 `event(callee, ...)` 误建孤立顶点而崩溃退出。实证推翻初审“仅影响未来扩展模板”的乐观判断，升级为硬阻塞 **MF-1**，并给出零顶点污染的 `call.contract.ports` + `visible` + `call.contract.causality` 最小修复规范。
2. **吸收并精准收窄为 `MF-2`（GPT #1）**：独立核实 `library.cpp:228`、`instance.cpp:89-90`、`graph.cpp:210-227` 与 `timeline.cpp:235-243`，确认 `Runtime` 跳过 `CoarseGraph::validate()` 后，外部 `templates.json` 断开的 `serial` 资源链会绕过加载并在 `Timeline::insert` 中静默并行调度且丢失尾事件。采纳为 **MF-2**，但同时**主动收窄实现边界防止次生误杀**：明确要求对根帧/替代分支/donor 替换后的静态展平调度做与 `CoarseGraph::validate_edges:176-227` 等价的校验，**严禁**在非根子帧 `InterfaceConstruction` 中孤立强制单链。
3. **吸收为 `MF-3`（GPT #3）**：独立核实 `selection.py:270-291`、`serving_io.cpp:462-477`、`templates_io.cpp:337-365` 与基线 `0b441f0:service_times.cpp:47-51`，确认 Round 2 用归一化查找键覆盖 `ServingAction::condition` 会使真实在线 `batch_transform`/`segment(result)`/资源 `segment`/`query(read)` 的 `cost-gap.json` 与 `--collect-gaps` `gaps.json` 产生有损条件丢失（如 `filter` `empty`/`unchanged` 坍缩为 `effect: "control"`），影响 Phase 6 补采交接契约，以 5 行级精准修复边界纳入 **MF-3**。
4. **吸收并合理定级为非阻塞 `S-1`（GPT #4）**：独立核实 `template_io.cpp:737`、`graph_io.cpp:41-42` 与基线 `0b441f0:bindings.cpp:14-17,56-64`，确认 `query-template` 复用 `read_scope_work` 意外施加了请求 `"id"` 约束导致纯几何 `members` 查询失败。因当前现役 Python 调用方均传递带 `id` 的查询载荷，严格遵循反过度拔高纪律，定级为非阻塞建议 **S-1**（并推荐 Round 3 以约 10 行代码顺手收口）。

> **Round 3 回归验证最小范围说明**：Round 3 仅涉及 `core/contracts/serving.hpp`、`core/templates/{library,validation,families,template_io,tests}.cpp`、`core/serving/{serving_io,service_times,tests}.cpp` 等小范围精准改动，完成修复后只需重跑 Release + ASan/UBSan 引擎与探针 CTest、74/74 Zero-JSON 预处理门禁、`clang-format 18.1.3` / `git diff --check`、真实 PD `receiver.json` 基线对照、新增单测（含 `batch_transform` 原始条件与 `query-template` 几何查询）以及一次快速 512-token `long-decode-c1` / `cost-points` 回归确认无退化即可，**无需**重跑耗时的 3 轮性能基准或重复验证未改动的探针与 Phase 2 样本重拟合。
