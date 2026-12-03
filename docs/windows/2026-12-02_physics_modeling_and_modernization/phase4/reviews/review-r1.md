# Phase 4 独立深度审查报告（Round 1 定稿）

- **审查对象**：`/home/prologue`（分支 `physics-modeling-and-modernization`，相对基线 `0b441f0` 工作区改动：修改 68 源码/构建文件、删除 8 文件、新增 6 文件）
- **审查与合入人**：`p4-review-gemini-r1`（初审）→ `p4-rev-merge-gemini-r1`（Step 7 独立源码核验、合并与反钻牛角尖守门定稿）
- **权威基准**：`AGENTS.md`、`modern-cpp`、`codebase-design`、`ponytail`、`outline.md`、`phases/phase-4-cpp-engine-core-closure.md`、`phase4/plan.md`、`swarm-workflow.md`
- **最终裁决（Final Verdict）**：**`REDO`**（**6 项 Must Fix**，全部经独立源码/实证核验确认）

---

## 一、执行摘要（Executive Summary）

Round 1 已扎实落地了多项关键基础设施与边界缺陷修复：`core/contracts/`、`core/graph/`、`core/performance/` 三大目录全部通过 0 `nlohmann` 门禁（关闭 Phase 3 S-3 过渡缝与 Phase 2 S-5/S-6 外部边界问题）；`InstantiationMode::{Runtime, Full}` 与 donor 绑定 `ScopeCostSpec` 骨架就位；`BoundaryCondition::derived_window` 逻辑边界因果上界分离与 Python `ConsumedInputs`/`ExecutionTimes` 契约对齐；`GapCollector` 先查重后分配的 `--collect-gaps` 全链贯穿及 `StreamPeer` POSIX `UniqueFd`/`MSG_NOSIGNAL`/`EINTR` + `serve-batch` 三段式单次 `reset` 握手实证扎实；根 `CMakeLists.txt` 统一纳管探针与 sanitizer 矩阵，Release（5/5）、ASan/UBSan（CPU 5/5、CANN SDK 6/6）、TSan（2/2）与 GCC 11.4 独立探针回归（3/3 构型 + 默认 `LD_PRELOAD` 下 2/2 CTest）全绿。

对照 `phase4/plan.md` 与 `phase-4-cpp-engine-core-closure.md` 的硬性收口目标，经独立穿透复核与反钻牛角尖守门后，当前工作区仍有 **6 项阻塞问题（Must Fix）** 须在 Round 2 一次性闭环：

1. **MF-1：`core/templates/` 零 `nlohmann` 剥离与强类型重构未收口（11/13 非 I/O 文件门禁失败）**；
2. **MF-2：`core/serving/` 零 `nlohmann` 剥离、热路径 `yyjson` 直解、空 `transport_order` 回归与双形态 `host_tails` 校验收窄**；
3. **MF-3：核心业务缺口错误语义三分未完成 `std::expected` 迁移**；
4. **MF-4：`InstantiationMode::Runtime` 校验所有权存在两处真实漏检（模板加载无环检查被静默丢弃 + `row_call` 重复成员计数漏洞）**；
5. **MF-5：新增与扩展 C++ 单元测试覆盖严重不足（缺关键等价性、真实负例与适配器绑定测试）**；
6. **MF-6：Layer 2 三大核心实证闭环未完成（512-token 长流与 0-gap/4-job `serve-batch`/性能基准、完整 `verify structure`、`--collect-gaps` `primitive`+`external` 展开重查）**。

---

## 二、Must Fix（阻塞项 — Round 2 一次性收口清单）

### MF-1：`core/templates/` 未完成零 `nlohmann` 剥离、边缘 I/O 声明收拢与强类型重构（11/13 非 I/O 文件门禁失败）

- **文件、行号与真实证据**：
  - 隔离容器预处理门禁（`g++ -std=c++23 -E -H`，`data/physics-probing/phase4/zero-json-final.log:35-45`）失败的 **11 个非 I/O 文件**（`entries.{hpp,cpp}` 已通过；`template_io.{hpp,cpp}` 按规范排除在门禁之外）：
    1. `src/engine/core/templates/library.hpp`（L19 直接 `#include <nlohmann/json.hpp>`；仍把 `::read`/`::document` 与 `DefinitionLoader` 留在核心类型声明上；`TemplateInterface::ports` L79、`TemplateDefinition::bind` L137、`StateBindings::contract` L178、`GraphInvocation::domain` L245、`TemplateEntry::condition` L254、`LocalImplementation::contract` L263、`TemplateLibrary::{domain,local_domain}` L288-289、`TemplateLeafImports` L311-312 均为 `nlohmann::json`）
    2. `src/engine/core/templates/library.cpp`（L3 包含 `graph_io.hpp`；L34-50、L79-106、L165-178 直接构造 JSON；**且 L149-158 存在明显拼接残留**：关闭 `namespace prologue` 后于 L151 重复 `#include "core/templates/library.hpp"` 并重开 `namespace prologue`）
    3. `src/engine/core/templates/selection.hpp`（L11 直接包含 `<nlohmann/json.hpp>`；`TemplateGap` L17-24、`select` L33、`query` L36、`roots_` L59 均为 JSON）
    4. `src/engine/core/templates/selection.cpp`（L2-3 引入 `json_io.hpp`/`graph_io.hpp`；`RejectedCall::detail` L45、`RejectedCall::document()` L74-85、`query()` L299-327 仍在核心内编解码 JSON）
    5. `src/engine/core/templates/production.hpp`（L14 `EntrySpecification::condition`、L23 `ObservedTemplateWork::domain`、L30 `TemplateCompiler::extract` 参数仍为 `nlohmann::json`）
    6. `src/engine/core/templates/production.cpp`（L2,5 引入 `graph_io.hpp`/`json_io.hpp`；L245,313,322-324 仍以 `nlohmann::json` 拼接 `guard.extents` 再调 `read_expression`；L340,365-373 仍用 `.document()` 去重）
    7. `src/engine/core/templates/families.cpp`（L2,4 引入 `graph_io.hpp`/`json_io.hpp`；L47-66,93-104,113-128,143-173 全程以 `.document()` / `local_document()` / `operand()` 构造 JSON 归并键）
    8. `src/engine/core/templates/instance.cpp`（L2 引入 `graph_io.hpp`；L81-90 在 `full_` 分支用 `nlohmann::json` 构造 `row_call` 子 `ScopeWork`；L111 `frame.accepts_state()` 在 **`Runtime` 热路径**调用 `StateBindings::contract()` 触发每动作 JSON 堆分配；L314 直接比对 `nlohmann::json` `domain`）
    9. `src/engine/core/templates/local.cpp`（L2 引入 `graph_io.hpp`；L17-36,47-51,90-93,105-153,167-193 全程用 JSON 键与 `local_contract`）
    10. `src/engine/core/templates/supplement.cpp`（L2,13 引入 `graph_io.hpp`/`json_io.hpp`；L46-326 全程直接读写 JSON）
    11. `src/engine/core/templates/validation.cpp`（L2 引入 `graph_io.hpp`；L237-282 校验 `is_object()` 及序列化 `state.document()`）
  - **边缘 I/O 现状说明**：`src/engine/core/templates/template_io.cpp`（459 行，L165,288,382-405,428-452）已承接 `TemplateDefinition`/`TemplateFrame`/`TemplateLibrary` 的编解码实现，但对应公开声明仍滞留在 `library.hpp`（`template_io.hpp` 仅 11 行、只声明了 `definition_digest`），且 `query`/`evidence`/`supplement`/`TemplateGap` 的 JSON I/O 尚未收拢进 `template_io.{hpp,cpp}`。
- **影响范围**：核心 0 `nlohmann` 门禁无法通过；`Runtime` 热路径仍存在每动作 JSON 分配（`StateBindings::contract()`）；`library.cpp` 存在重复头文件拼接。
- **归属生产者**：`core/templates/` 全部核心模块与 `template_io.{hpp,cpp}`。
- **最小修复边界**：
  1. 将 `core/templates/` 下全部 13 个非 `template_io.{hpp,cpp}`/`tests.cpp` 文件对 `nlohmann`（含 `json_fwd.hpp`）的直接与传递包含数严格归 **`0`**；
  2. 将库/定义/帧的公开 I/O 声明从 `library.hpp` 移入 `template_io.hpp`，并把剩余 `TemplateGap` 序列化、`query_template`/`template_evidence`/`supplement_template` 边缘 JSON 编解码收拢至 `template_io.{hpp,cpp}`（保持 `definition_digest` `dump(-1, ' ', true)` ASCII SHA-256 不变）；清理 `library.cpp:149-158` 重复 `#include` 与命名空间拼接；
  3. 落地强类型领域契约：`InterfacePort`（取代 `TemplateInterface::ports` JSON）、`StateContract`（取代 `StateBindings::contract()` JSON，消除 `Runtime` 热路径 JSON 分配）、`ParameterBindError`、`LocalContract`（或规范结构体键）、`CanonicalJson` 承载 `domain`/`local_domain`/`condition`；
  4. `production.cpp` 用 `Expression::make` 纯 C++ 构造 `guard.extents`；`production`/`families`/`local`/`supplement`/`validation` 全部改用 C++23 结构相等/`operator<=>` 替代 `.document()` 序列化比较；`instance.cpp` 不再包含 `graph_io.hpp`（`Full` 模式 `row_call` 子 `ScopeWork` 由结构投影完成，并确保 `--trace` 若需成员附加字段不丢失）；
  5. **明确确认保留**：`Expression::Value = std::variant<std::int64_t, Operation, std::string>` 匹配 `nlohmann::json::operator<` 实测序（`Int64 < Operation < String`，见 §四.2），**切勿**按 `plan.md` §2.2.2 笔误重排，以确保已发布模板 SHA-256 100% 不变。

---

### MF-2：`core/serving/` 未完成零 `nlohmann` 剥离、热路径 `yyjson` 直解，且存在 `InvocationBindings` 空列表回归与双形态 `host_tails` 过度校验

- **文件、行号与真实证据**：
  1. **预处理门禁失败的 12 个非 I/O 文件（`data/physics-probing/phase4/zero-json-final.log:23-34`）**：
     - `core/serving/controller/control_peer.hpp`（L3,11-12 收发 `nlohmann::json`）
     - `core/serving/controller/delivery.{hpp,cpp}`（`delivery.hpp:10,19`、`delivery.cpp:4,18-39` 在核心解码 JSON `ingress`）
     - `core/serving/controller/cpu_messages.{hpp,cpp}`（`cpu_messages.hpp:13,35-98`、`L66 enum class Phase` 缺 `: std::uint8_t`；`cpu_messages.cpp:2` 含 `graph_io.hpp` 及 ~49 处 `.at()`）
     - `core/serving/controller/native.{hpp,cpp}`（`native.hpp:12,45,51-52,65`；`native.cpp:4-5` 及 ~70+ 处 `.at()`，未用 `std::variant` + `std::visit` 派发）
     - `core/serving/execution_inputs.{hpp,cpp}`（`execution_inputs.hpp:10,26,28,37-67`；`execution_inputs.cpp:12-14,37-105` 在核心直接解析 JSON）
     - `core/serving/service_times.{hpp,cpp}`（`service_times.hpp:11-14,27,48-49`；`service_times.cpp:6,48-55,67-76,88-93,99-104` 直接操作 JSON）
     - `core/serving/session.cpp`（传递包含 `<nlohmann/json.hpp>`）
  2. **热路径解析、规范键与无 `--trace` 缺口上下文保留**：
     - `src/engine/core/serving/serving_io.cpp:56-72`：`read_serving_action` 接收已物化的 `nlohmann::json` 而非直接以 `yyjson` 单次解析热路径 `"action"` 帧；且 L64 对 `condition` 使用 `{ condition.dump() }` 而非 `canonical_json(condition)`（未做整值浮点归一，与 `native.cpp:409` 不一致）；
     - `src/engine/core/graph/graph_io.cpp:31,47-50`（经 `serving_io.cpp:28` 在每动作热路径调用）：无条件执行 `result.raw_json = source.dump()` 整树序列化，且空数组 `members`/`live_batches`/`live_values`/`live_signals`/`callers` 全部被塞入 `slot_members`；
     - `src/engine/adapters/sglang/actions.cpp:128`：每动作二次调用 `parse_json(action.condition.raw)`；
     - **关键约束（无 `--trace` 时的缺口上下文不可丢失）**：核查 `selection.cpp:273-279`、`service_times.cpp:48-75`、`graph_io.cpp:71-86` 与现役 Python `src/python/prologue/integrations/frameworks/sglang/acquisition/recipes/scheduler.py:212-245` 可知，普通 `TemplateGap`、`CostGap` 及 `--collect-gaps` 首命中均从动作 `work` 中提取 `members`（含 `generated_tokens`/`committed_tokens` 等补采字段）、`context`、`callers`、`continuation`、`preparation`（如 `preparation.replay` 是有状态调度补采筛选的必需输入）。去掉热路径 `nlohmann::json::dump()` 后，若仅从现有 `ScopeWork` 字段重建 `graph_json(ScopeWork)` 会丢失这组字段。
  3. **真实回归 — `InvocationBindings` 合并了 `{"transport_order": []}` 与 `{}`**：
     - `src/engine/core/contracts/serving.hpp:40-43`、`src/engine/core/serving/serving_io.cpp:12-24`、`src/engine/adapters/sglang/workers.cpp:67-79`（对比基线 `0b441f0:src/engine/adapters/sglang/workers.cpp:67-79`）：当前用 `std::vector<std::string> transport_order;` 与 `empty() { return transport_order.empty(); }` 把显式空列表 `{"transport_order": []}` 等同于未声明 `{}`。当 `work.pools` 非空时，基线会继续执行目标池覆盖校验并抛出 `"native transport order does not cover each destination once"`，当前实现却直接早退返回空映射；且 `Full` 模式（`actions.cpp:136`）将 `{"transport_order": []}` 错误回写为 `{}`。
  4. **过度校验 — 双形态 `execution-inputs` 构造期过早要求 `host_tails`**：
     - `src/engine/core/serving/execution_inputs.cpp:56-69,261-269,294-297`：当前在构造期只要存在 `layouts` 且 step 含 `boundaries` 即强制要求 `host_tails` 存在，提前拒绝了布局匹配且 `endpoints`/`services` 完整的记录；而按 `phase4/plan.md` §2.4 及基线行为，`host_tails` 仅在布局不匹配、实际进入语义边界回退（L296）时才被消费。
- **影响范围**：`core/serving/` 零 JSON 门禁失败；热路径存在整树 JSON dump/re-parse 开销；空 `transport_order` 破坏基线契约；提前拒绝无回退需求的双形态输入。
- **归属生产者**：`core/contracts/serving.hpp`、`core/serving/serving_io.{hpp,cpp}`、`core/serving/{controller,execution_inputs,service_times,session}`、`tools/serving.cpp`、`adapters/sglang/{actions,workers,serving}.cpp`。
- **最小修复边界**：
  1. `core/serving/` 下除 `serving_io.{hpp,cpp}` 与 `tests.cpp` 外，**全部 33 个文件**对 `nlohmann` 命中数严格归 **`0`**；
  2. `ControlPeer` 改为强类型 `PeerCommand` / `PeerMessage`（线协议 JSONL 编解码集中在 `serving_io.{hpp,cpp}`，由 `tools/serving.cpp` `StreamPeer` 适配）；
  3. `serving_io.cpp` 对热路径 `"action"` 帧用 `yyjson` 直接单次解码为拥有所有权的强类型 `ServingAction`/`ActionRuntimeInputs`（含 `canonical_json` 条件归一与 `slot_members` 跳过已知非 slot 键）；**不在正常热路径执行 `nlohmann::json::dump()`**，但保留无 `--trace` 缺口发布所需的诊断上下文载荷（`members`/`context`/`callers`/`continuation`/`preparation` 及 `observation_context`，可直接由线帧原生 JSON 切片或轻量不透明字段保留，仅在真正触发缺口或开启 `--trace` 时在边缘编码）；`sglang::NativeActionGraphs::build`（`actions.cpp:128`）消除每动作 `parse_json`；
  4. `InvocationBindings::transport_order` 改为 `std::optional<std::vector<std::string>>`（`empty()` 判 `!transport_order.has_value()`），保留 `{"transport_order": []}` 与 `{}` 的结构区分、覆盖优先级与目标池覆盖校验及 `Full` 模式回写；
  5. `RequestDelivery` 改收 `std::optional<std::vector<IngressRound>>`；`CpuMessages` 改用强类型 `CpuMessageKey`/`CpuDescriptor`/`CpuExecution`/`CpuProtocolSummary` 与 `Phase : std::uint8_t`；`NativeController` 改用 `PeerCallPayload`/`PeerCommand` `std::variant` + `std::visit` 与 `NotificationKey`；`ExecutionInputs` 消费由 `serving_io` 一次性解码的强类型双形态数据，其中 `host_tails` 存为可选已解码数组（存在则校验，**仅在实际进入语义边界回退时**要求其非空/存在并抛明确 `std::invalid_argument`）；`ServiceTimes::finish()` 返回强类型 `TimingSummary`，`ServiceCosts::bind` 与 `ServiceTimes::external` 改收 `CanonicalJson`/强类型外部身份；同步更新 `adapters/sglang/serving.cpp` 调用面。

---

### MF-3：核心业务缺口错误语义未完成 `std::expected` 三分

- **文件、行号与真实证据**：
  - `src/engine/core/templates/library.hpp:137`：`TemplateDefinition::bind(...)` 返回 `std::expected<Parameters, nlohmann::json>`，未替换为强类型 `ParameterBindError`；
  - `src/engine/core/templates/selection.hpp:33` & `selection.cpp:292`：`TemplateSelection::select(...)` 仍 `throw TemplateGap(...)`；
  - `src/engine/core/serving/service_times.hpp:46-48` & `service_times.cpp:76,91`：`ServiceTimes::action(...)` 与 `ServiceTimes::external(...)` 仍 `throw CostGap(...)`；
  - `src/engine/core/serving/session.hpp:44` & `session.cpp:25`：`ServingSession::run()` 返回 `ServingResult`，依赖异常在核心层传播业务缺口；
  - `src/engine/adapters/sglang/serving.hpp:24` & `serving.cpp:51,209`：`sglang::serve(...)` 返回 `nlohmann::json` 且未以 `std::expected` 传递 `ServingGap`。
- **影响范围**：与 MF-1/MF-2 强耦合（核心仍依赖 JSON 异常类），未落实 `plan.md` §2.2.3 错误语义三分。
- **归属生产者**：`core/templates/{library,selection}`、`core/serving/{service_times,session}`、`adapters/sglang/serving`、`tools/serving.cpp`。
- **最小修复边界**：
  - 按 `phase4/plan.md` §2.2.3 严格落地：
    - `TemplateDefinition::bind(...) -> std::expected<Parameters, ParameterBindError>`
    - `TemplateSelection::select(...) -> std::expected<TemplateEntry, TemplateGapInfo>`
    - `ServiceTimes::action(...) -> std::expected<GraphTiming, CostGapInfo>`
    - `ServiceTimes::external(...) -> std::expected<ServiceDuration, ExternalGapInfo>`
    - `ServingSession::run() -> std::expected<ServingResult, ServingGap>`（`ServingGap = std::variant<TemplateGapInfo, CostGapInfo, ExternalGapInfo>`）
    - `sglang::serve(...) -> std::expected<ServedOutput, ServingGap>`（含 `ServingResult`、`TimingSummary`、`CpuProtocolSummary`）
  - 仅在最外层边缘（`tools/serving.cpp` / `template_io.cpp` / `performance_io.cpp`）将 `ServingGap` 序列化为 `cost-gap.json` / `template-gap.json`（及 `--collect-gaps` 的 `truncated` 报告），保持既有 CLI 退出码、文件名与 Python `PredictionSession` 零破坏。

---

### MF-4：`InstantiationMode::Runtime` 校验所有权两处真实漏洞（模板加载无环漏检 + `row_call` 重复成员计数漏洞）

- **文件、行号与真实反例**：
  1. **真实漏检 — 模板加载无环校验被静默丢弃（`src/engine/core/templates/library.cpp:197-198`、`validation.cpp:184-187`、`core/graph/dependency_order.hpp:41-59`、`core/graph/graph.cpp:227`、`core/templates/instance.cpp:96-98`）**：
     - `TemplateDefinition::validate()`（`validation.cpp:184-187`）仅检查边端点存在性，不校验无环；`InterfaceConstruction`（`library.cpp:197-198`）虽注释要求内部路径无环并调用 `dependency_order(successors_)`，却写成了 `static_cast<void>(dependency_order(successors_));` 丢弃了返回值，而 `dependency_order()` 遇环时**并不抛错**，仅返回 `ready.size() < successors_.size()` 的不完整序列。
     - **真实反例**：单候选根模板只要含一条端点有效的反向边，基线与 `Full` 会在 `CoarseGraph::validate_edges()`（`graph.cpp:227`）拒绝，而 `Runtime`（`instance.cpp:96-98`）跳过 `graph_.validate()` 将含环图直接送入 `Timeline`，直到调度停滞才报错。
  2. **真实漏检 — `row_call` 重复成员计数漏洞与静态/运行期归属不清（`src/engine/core/templates/instance.cpp:274-295`、`validation.cpp:100-105,147-166,221-227`、`core/graph/graph.cpp:74-94,149-152`）**：
     - **先纠正初稿误判**：基线与当前 `Full`（`graph.cpp:149-152`）均**只遍历存在 `row_call` 写入者的 `row_writers`**，`packing` 自身仅声明几何，**不得**拒绝无 `row_call` 的打包端口。
     - **真正的 `Runtime` vs `Full` 模式差异**：`instance.cpp:275,290-294` 仅以 `std::size_t` 计数 `++writers[key]`。若同一 `parent_port` 拆出 2 个等长切片，而两条子 `row_call` 均写 `member 0`、遗漏 `member 1`，`Runtime` 计数 `2 == packed_.at(key).size()` 会误放行，而 `Full`（`graph.cpp:66,90,151`）以 `std::set<std::size_t>` 拒绝重复 `member`。同时 `validation.cpp` 尚未在模板加载侧收口静态 `row_call` 约束。
- **影响范围**：`InstantiationMode::Runtime` 相对 `Full` 与基线存在两处可构造的语义/安全放行漏洞。
- **归属生产者**：`core/templates/library.cpp`（`InterfaceConstruction`）、`core/templates/validation.cpp`、`core/templates/instance.cpp`。
- **最小修复边界**：
  1. 在 `InterfaceConstruction`（`library.cpp:198`）检查 `if (dependency_order(successors_).size() != successors_.size()) throw std::invalid_argument(...)`，使所有经 `TemplateLibrary::validate()` / `TemplateLibrary::read()` 加载的根与子模板在唯一加载边界即保证无环；
  2. 将静态 `row_call` 不变量（同 `parent_port` 下 `row.member` 唯一性及静态端口/writer/storage/dtype/发布因果）归属模板加载校验生产端（`validation.cpp`），`instance.cpp:274-295` 保留针对运行期 `packed_` 切片的成员索引越界、切片长度与覆盖数量校验（保持与 `graph.cpp:149-152` 一致，不拒绝无 `row_call` 的纯几何 `packing` 端口）；
  3. **明确不要求修改**：保留 `entries.cpp:151` `Cut::extract()` 的 `graph_.validate()`（切图主动裁剪跨边并重映射端口/writer，源图校验无法证明切后图成立，属离线切图生产端的单一责任）；不要求为凑修改量去改动已零 JSON 且整洁的 `kv_pool.cpp`/`prefix_index.cpp`/`slot_pool.cpp`/`dependencies.cpp`。

---

### MF-5：新增与扩展 C++ 单元测试覆盖严重不足

- **文件、行号与真实证据**：
  - `src/engine/core/templates/tests.cpp`（51 行）：甚至未包含任何 `core/templates/` 头文件，仅测了 `Expression` 与 2 行 `canonical_json`；
  - `src/engine/core/serving/tests.cpp`（69 行）：仅测了 `logical_boundary_keeps_its_witness()` 与 `resource_slots()`；
  - `src/engine/core/performance/tests.cpp`（249 行）：缺少 Phase 2 S-5 与 S-6 单测；
  - `src/engine/CMakeLists.txt:85-90`：`prologue_serving_tests` 当前仅链接 `prologue_core`，未链接 `prologue_sglang`，无法直接单测 `sglang::WorkerBindings::bind` 与 `state_inputs`。
- **归属生产者**：`core/templates/tests.cpp`、`core/serving/tests.cpp`、`core/performance/tests.cpp`、`src/engine/CMakeLists.txt`。
- **最小修复边界（聚焦核心不变量与已核实负例，不堆砌重复文件 I/O 脚手架）**：
  1. `core/templates/tests.cpp`：
     - `TemplateSelection::select` `std::expected` 命中与 `TemplateGapInfo` 拒绝（含无 `--trace` 缺口上下文保真）；
     - 模板加载无环负例（单候选根模板含有效反向边在加载入口被拒绝，对应 MF-4.1）；
     - donor 候选替换下 `InstantiationMode::Runtime` vs `Full` 全项等价断言（省略 / 空数组 `[]` / 非空 `members`、`row_call`、KV 读、collective、copy → 事件/工作/边/端口/KV/Slot/通信、`WorkFeatures`、描述符、绑定、纳秒与外推台账一致）；
     - 动态 `RowPacking::bind` 负例（通过 shape guard 但目标行宽越界）与重复 `row.member` 负例（对应 MF-4.2，不测无 `row_call` 拒绝）；
     - `template_io` 往返（含 `1`/`1.0` 比较键与非 ASCII `definition_digest` SHA-256）。
  2. `core/serving/tests.cpp`（在 `src/engine/CMakeLists.txt` 为 `prologue_serving_tests` 链接 `prologue_sglang`，避免重复造测试目标）：
     - `ExecutionInputs` 双形态布局优先级（`peer_handoffs` 下 `endpoints`/`services` 优先且**不**因缺 `host_tails` 提前拒绝匹配布局；布局失配回退语义边界且缺 `host_tails` 时抛明确错误；非法 `layout` 越界拒绝）；
     - 直接调用 `sglang::WorkerBindings::bind` 拒绝非法 live transfer route（仅调 `CommunicationGroup::validate()` 无法证明绑定生产端调用了校验），以及直接调用 `sglang::WorkerBindings::state_inputs` 验证 `{}` 与 `{"transport_order": []}` 行为区分（有目标池时拒绝空列表，且 `Full` 模式正确回写）；
     - 内存假 `ControlPeer` 驱动 `ServingSession`：覆盖 `InvocationBindings` 覆盖优先级（`InvocationInput::bindings()` > live `action.work.bindings`）、`--collect-gaps` 去重、外部 CPU/通知缺口、`TemplateGap` 经 `std::expected` 返回 `ServingGap`、双 `gap_fallback_ns` 跨越到达边界的轨迹变化。（`tools/serving.cpp` 的报告落盘与批处理回执由 Layer 2 真可执行文件 `AF_UNIX` 协议测试覆盖，含已有 `gap-truncation.log`，不需在单测中重复文件发布脚手架。）
  3. `core/performance/tests.cpp`：补充 S-5（`external` + 矛盾 `transport` 拒绝）与 S-6（`2.0` vs `2` 分区键等价、`2^63` UBSan 安全边界、`bool` 与整数隔离）单测。

---

### MF-6：Layer 2 三大核心实证闭环未完成（均可在纯 CPU 隔离容器内一次补齐）

- **实证缺口与核验根因**：
  1. **512-token `long-decode-c1` 双模式 0 ns 基线对照、0-gap `--collect-gaps`（`status == "complete"`）、4 作业真实 `serve-batch`（`complete -> cost_gap -> failed -> complete` & `job 0 == job 3`）与真实长流性能/内存基准均未闭环**：
     - *实证根因*：核验 `data/physics-probing/phase4/shared-baseline/cost-gap.json` 与 `data/physics-probing/phase2/libraries/qwen8-tp2/shared-release/performance/samples/*.json`（38 个文件共 22,952 条样本行，**样本行本身均不含 `kind` 字段**；按 `src/python/prologue/host/performance/fitting.py:213-214,231-253` 沿 `definitions[row["definition"]]["work"][row["interval"]]["kind"] == "host"` 识别出 **13,956 条 host 行**，其中 **1,614 条**携带 `batch.attention_pairs`）证实，Phase 2 的 `costs.json` 拟合于 Phase 3 修改 `work_features.cpp:95`（`reads_kv = kind != WorkKind::Host && ...`）之前，导致基线 `0b441f0` 与 Phase 4 在首步 prefill `host_interval` 均因 `missing_axis: batch.attention_pairs` 以 exit 1 退出，Round 1 的长流对照、`batch-normal`、0-gap 扫描与 3 次性能基准均未跑通 512 token。
     - *Round 2 纯 CPU 离线闭环方案（零 NPU）*：复制 Phase 2 独立训练样本至 `data/physics-probing/phase4/` 临时目录（不触碰 Phase 2 历史归档），严格沿 `definitions[row["definition"]]["work"][row["interval"]]["kind"] == "host"` 对 host 样本行投影移除 Phase 3 取消的 4 个 KV-read 轴（`batch.context_tokens`、`batch.max_context_tokens`、`batch.max_query_tokens`、`batch.attention_pairs`），离线重拟合得到一份冻结的后 Phase-3 `costs.json`，**基线 `0b441f0` 与 Phase 4 候选共用该同一份冻结成本资产**，以实际完整跑完 512 token 且 0 缺口为验收：
       - 跑通 `long-decode-c1`（512 output tokens）基线 `0b441f0` vs Phase 4 `Runtime` 与 `--trace Full`，断言 `completed_ns`/`actions`/`completed_events`/`work_intervals`/全部 512 token `outputs`/`extrapolation` **0 ns 逐项一致**；
       - 跑通 `long-decode-c1` `--collect-gaps` 0-gap 路径（断言 `status == "complete"`, `unique_gaps == 0`, `fallback_work_intervals == 0`，且同时原子产出确定性一致的 `result.json` 与 `gaps.json`）；
       - 跑通 4 作业真实 `serve-batch`（`job 0: long-decode-c1 -> complete`、`job 1: long-decode-c4 -> cost_gap`、`job 2: 非法 task.json -> failed`、`job 3: long-decode-c1 -> complete`，且 `job 0` 与 `job 3` 确定性字段逐项一致）；
       - 跑通 3 次重复真实 512-token `long-decode-c1` 基准（`0b441f0` vs Phase 4 `Runtime`），客观记录 wall-clock、user/sys CPU time 与 `/usr/bin/time -v` Max RSS。
  2. **完整 `verify structure`（`--execution-inputs --trace` + `ConsumedInputs` + `ExecutionTimes`）回归未闭环**：
     - *实证根因*：Round 1 将 `f1/.../execution-inputs.json` 错配到 `phase2/.../shared-release`（步 37 布局分歧提前中断），又测了 `reference_status: unverified` 的 `qwen8-tp2-short`。
     - *Round 2 纯 CPU 离线闭环方案*：复用磁盘上已完整验证（`status: "full_structure_matched"`, `actions_compared: 1102`）的配套资产跑通完整 `--execution-inputs --trace` 并经 Python `ConsumedInputs` 与 `ExecutionTimes` 全程核验通过（并对照 `0b441f0` 基线）：
       - Capture：`/home/prologue/data/deprecated/multi-config-prediction/holdout/m1/native-reference/qwen8-tp2-short-stream/detailed`
       - Reference：`/home/prologue/data/deprecated/multi-config-prediction/holdout/m1/targets/m1/graphs/a87987c1cab8f639ef5b0d287a233362588661b179e86a397b73f656c607d3f8`
       - Libraries：`/home/prologue/data/deprecated/multi-config-prediction/holdout/m1/results/m1/blind/qwen8-tp2-short-stream/libraries/releases/9aa483736c0b4f848e437458724e15bd`
       - 对应 `execution-inputs.json`：`/home/prologue/data/deprecated/performance-optimization/checks/structure-reviewed/timing/execution-inputs.json`
  3. **`--collect-gaps` 展开重查闭环未覆盖 `primitive` 与 `external` 行**：
     - *实证根因*：`data/physics-probing/phase4/gap-recheck.log` 仅覆盖 `['residual']` 一类缺口行。
     - *Round 2 验收边界*：补充包含 `primitive`（如省略某条 `shared_models` 项扫描）与 `external`（CPU/通知外部服务缺口）行的扫描报告，按 `{**row, "domain": report["domains"][row["domain_index"]], "definition": report["definitions"][row["definition_index"]]}` 展开后全部喂给 `CostRequirements.gap()` 与 `prologue cost-points`，确认三类行返回缺口状态均与报告 100% 一致。

---

## 三、Suggestions（非阻塞建议）

1. **S-1（`src/engine/core/performance/performance_io.cpp:544-547,561`）**：多步 `WorkDescriptor` 在 `failure.step > 0` 时，L546 将 `features["steps"]` 缩窄为单步数组 `[gap.descriptor->steps[failure.step]]` 以确保单行重查命中该失败步，但 L561 `step_gap(library, failure)` 仍输出原始 `failure.step`（`> 0`）。建议在缩窄 `features["steps"]` 时同步将写出副本的 `step` 置 `0`，使单行 JSON 自洽。
2. **S-2（`src/probes/ascend/CMakeLists.txt:33-42`）**：`native_calls_test` 通过 `LD_LIBRARY_PATH` 运行期 `dlopen` 加载 `test_ascend_hal`（`libascend_hal.so`），但未声明 `add_dependencies(native_calls_test test_ascend_hal)`，导致定向 `--target native_calls_test` 构建时漏编 stub。建议补充该 1 行 `add_dependencies`。
3. **S-3（`src/engine/adapters/sglang/workers.cpp:150`）**：`work.expert_traffic.at(key)` 缺失时仅抛裸 `"map::at"`（在 `moe-0` 动作 49/533 缺输入时可见），建议改为显式 `find` 并抛 `"missing expert_traffic binding: " + key`。
4. **S-4（`src/engine/tools/execution_trace.hpp:13` 与容器版 `clang-format`）**：可将 `<nlohmann/json.hpp>` 从 `execution_trace.hpp` 下沉至 `.cpp`；另宿主机 `clang-format 12.0.1` 不支持 `.clang-format` 新字段，Round 2 格式化检查统一在 `prologue-modeling:ubuntu24.04`（`clang-format 18.1.3`）仅对本 Phase 修改行/新增文件执行。
5. **S-5（`src/engine/core/templates/entries.cpp:263-282`）**：离线切图预处理处的 20 行手写 Kahn 拓扑排序可顺手改用已有 `dependency_order()` 去重（但务必保留 L151 `Cut::extract()` 的 `graph_.validate()`，见 MF-4）。

---

## 四、Observations（已确认的积极进展与重要事实）

1. **三大核心底座已达成 100% Zero-JSON**：`core/contracts/`、`core/graph/`、`core/performance/` 全部领域头与非 I/O 源文件预处理 0 `nlohmann` 命中，Phase 3 S-3 的 3 处 `shared_ptr<const nlohmann::json>`、`WorkKind : std::uint8_t` 与 `WorkCoordinates::by_scope_` 均已干净收口；Phase 2 S-5 与 S-6 行为经实测通过。
2. **`Expression::Value` 变体顺序忠于基线，修正了 `plan.md` 笔误**：在 `prologue-modeling:ubuntu24.04`（`nlohmann-json 3.11.3`）实测 `nlohmann::json(5) < json::array({"add",1,"x"}) < json("x")` 为 `1, 1, 1`（`Int64 < Operation < String`），证实 Round 1 的 `std::variant<std::int64_t, Operation, std::string>` 与基线 `0b441f0` 严格一致，保障已发布模板 SHA-256 不变。
3. **`BoundaryCondition` 逻辑边界因果上界分离精准**：`execution/timing.{hpp,cpp}`、`timeline.cpp` 与 `tools/execution_trace.cpp` 分离 `measured_window`/`source_event` 与 `derived_window`，经核对 `consumed_inputs.py:152-171` 与 `execution_times.py:30-56` 确认同时兼容两套 Python 消费者。
4. **`--collect-gaps` 高并发内存表现扎实**：`GapCollector` 借助 `std::deque` 指针稳定性实现先查重后分配；真实 `long-decode-c4`（21,336 动作、5,804,422 事件、3,863,464 工作区间、562,472 次缺口命中）压缩至 362 唯一缺口 / 3 份 interned 定义，Max RSS 仅 70.4 MB，且未产出伪 `result.json`；`var-concurrency-r4` 在 `100,000 ns` vs `500,000 ns` 下测得 `522` vs `441` 唯一缺口，诚实印证轨迹依赖性；`gap-truncation.log` 已实证 0 成本缺口遇 `TemplateGap` 时输出 `truncated` 报告且不产出 `result.json`。
5. **结构瘦身与传输/复位硬化扎实**：已干净删除 `adapters/registry.{hpp,cpp}`、`contracts/{serving.cpp,context_values.hpp}`、`templates/{bindings,interface}.cpp`、`serving/{execution,resources}/observer.hpp` 共 8 份冗余/碎片文件；`ResourceService` `std::variant` + `std::visit` 与 `StreamPeer` POSIX `UniqueFd`/`MSG_NOSIGNAL`/`EINTR` + `run_job` 三段式显式单次 `reset` 握手实现清晰。
6. **统一 CMake 构建与多编译器/Sanitizer 矩阵一次跑绿**：根 `CMakeLists.txt` 纳管 `prologue_gloo` 与 `PROLOGUE_PROBE_TESTS_ONLY=ON` 下的 `src/probes/ascend`，完全兼容 GCC 13.3 顶层构建与 GCC 11.4 SGLang 镜像默认 `LD_PRELOAD` 独立构建。

---

## 五、验证复核与 Step 7 独立核验摘要

### 5.1 独立验证复核台账

以下验证均在隔离环境（`--runtime runc --network none`，只读挂载 `/home/prologue`）或宿主机只读命令独立执行，未在 `/home/prologue` 留下任何临时文件：

| 验证项 | 独立执行环境与核心命令 | 实测观测结果 | 状态 |
| :--- | :--- | :--- | :---: |
| **Release 构建 + 纯 CPU CTest** | `prologue-modeling:ubuntu24.04`：`cmake -S . -B /tmp/p4-rel -G Ninja -DCMAKE_BUILD_TYPE=Release && cmake --build /tmp/p4-rel --parallel && ctest --test-dir /tmp/p4-rel --output-on-failure` | 0 error，0 warning；67/67 目标编译通过；**5/5 CTest 全绿**（`performance`/`graph`/`templates`/`serving`/`runtime_timing_test`，0.05s） | **PASS** |
| **Core Zero-JSON 预处理门禁** | 同容器对 `src/engine/core/{contracts,graph,performance,templates,serving}/` 全部 68 个非 `*_io.{hpp,cpp}`/`tests.cpp` 逐一 `g++ -std=c++23 -Isrc/engine -I/tmp/p4-rel/src/engine/generated -x c++ -E -H <file> -o /dev/null`（先断言 exit 0 再计 `nlohmann` 命中） | 68/68 预处理 exit 0；**23 / 68 失败**（`contracts` 0 败、`graph` 0 败、`performance` 0 败、`templates` 11 败、`serving` 12 败） | **FAIL** |
| **Debug ASan/UBSan（CPU + CANN SDK）** | 同容器（只读挂载 `/usr/local/Ascend/cann-8.5.0/aarch64-linux/include`）：`-DCMAKE_BUILD_TYPE=Debug -DPROLOGUE_SANITIZER=asan_ubsan`（无/有 `PROLOGUE_ASCEND_INCLUDE_DIR`） | CPU 构型 **5/5 全绿**；CANN SDK 构型 **6/6 全绿**（含 `prologue_ascend_observer` 与 `native_calls_test`），0 ASan/UBSan 报错 | **PASS** |
| **Debug TSan 探针并发测试** | 同容器 `-DCMAKE_BUILD_TYPE=Debug -DPROLOGUE_SANITIZER=tsan -DPROLOGUE_ASCEND_INCLUDE_DIR=...` 编跑 `runtime_timing_test`、`native_calls_test`、`test_ascend_hal`、`prologue_gloo`、`prologue_ascend_observer` | 补齐 `test_ascend_hal` 后 **2/2 CTest 全绿**（0.78s，0 TSan race）；未显式传 `test_ascend_hal` 时因缺 `add_dependencies` 失败（已记 S-2） | **PASS**（见 S-2） |
| **GCC 11.4 独立探针回归（默认 `LD_PRELOAD`）** | `prologue-cohesion-sglang:ubuntu22.04`（GCC 11.4.0，保留默认 `LD_PRELOAD=/opt/prologue/lib/libprologue_ascend_observer.so:/opt/prologue/lib/libprologue_gloo.so`）：依次构建 `src/probes/ascend` 全量、`src/probes/pytorch` 与 `PROLOGUE_PROBE_TESTS_ONLY=ON` + CTest | 3 组构型 0 error / 0 warning；**2/2 CTest 全绿**（`runtime_timing_test` + `native_calls_test`，0.14s） | **PASS** |
| **Phase 2 物理跨语言等价性（5,695 点）** | `prologue-modeling:ubuntu24.04`：以新编译 `/tmp/p4-rel/prologue cost-points` 重跑全部 8 组点集 + `check_physical_parity.py` | **2,566 / 2,566 成功求值 `0 ns` 偏差**，**3,129 缺口一致**（覆盖 73 模型） | **PASS** |
| **Phase 2 契约回归（`check_contracts.py`）** | `prologue-modeling:ubuntu24.04`（只读挂载 `/home/prologue`）：`BIN=/tmp/p4-rel/prologue` 运行 6 项核心契约 | `golden_points`/`solver`/`physical_input`/`deduplication`/`peer_qualification`/`external_work_kind` **6/6 全绿** | **PASS** |
| **Phase 2 S-5 / S-6 边界回归** | `prologue-modeling:ubuntu24.04`：调用 `/tmp/p4-rel/prologue cost-points` 实测 `2.0` vs `2`、`bool` 隔离、`2^63` 浮点边界及矛盾 `external`+`transport` 拒绝 | S-6 输出 `['covered', 'unseen_work', 'unseen_work']`；S-5 非零退出并报 `external cost point transport disagrees with its definition` | **PASS** |
| **`nlohmann::json` `<` 排序与样本归属实证** | 容器编译实测 `nlohmann::json(5) < json::array({"add",1,"x"}) < json("x")`；宿主机 Python 扫描 Phase 2 全部 38 份样本文件 | `n < a: 1, a < s: 1, n < s: 1`；22,952 行样本中行本身含 `kind` 为 `0`，经 `definitions[def]["work"][interval]["kind"]` 归属 host 13,956 行（含 1,614 条 `batch.attention_pairs`） | **PASS** |
| **Ruff 与 `git diff --check`** | 宿主机 `ruff check --no-cache src example` 与 `git diff --check 0b441f0` | `All checks passed!`，`git diff --check` 零空白/冲突标记错误 | **PASS** |
| **Round 1 既有产物与 7 拓扑交叉核验** | 核查 `data/physics-probing/phase4/` 下 `final-topology-results.log`、`command-parity.log`、`unix-protocol.log`、`gap-truncation.log`、`scan-long-decode-c4-100000/gaps.json`、`scan-var-concurrency-r4-{100000,500000}/gaps.json`、`shared-baseline/cost-gap.json`、`trace-comparison.log`、`bench-*-0/core.log` | 7 拓扑中 **6/7 满足 `attempted == built`**（`pp3-0..2`, `tp2-f1`, `pd-0-prefill`, `pd-1-decode`），**`moe-0` 在基线与候选均为 `96/98`**（动作 49、533 在两侧归档输入均缺 `expert_traffic`，报错从 JSON 缺键变为 `map::at`，0 退化，见 S-3）；16 子命令基础对照、`AF_UNIX` 协议、`gap-truncation.log` 与多并发扫描属实；但 `long-decode-c1` 512-token 对照/0-gap/4-job `serve-batch`/长流基准、`verify structure`、`primitive`+`external` 展开重查未闭环 | **GAP**（见 MF-6） |

### 5.2 Step 7 独立复核合并与反钻牛角尖守门摘要（`p4-rev-merge-gemini-r1`）

对照当前源码、基线 `0b441f0`、`phase4/plan.md` 与 `data/physics-probing/phase4/` 实证日志，对 `review-r1.gpt-suggestions.md` 全部 **10 条建议**及 `review-r1.md` 初稿既有条目逐一独立核验：

- **经独立核验吸收（10/10 条 GPT 建议均有确凿源码/数据实证，零臆断）**：
  1. **#1 模板无环漏检**：核实 `library.cpp:198` `static_cast<void>(dependency_order(successors_))` 静默丢弃不完整序导致 `Runtime` 放行环，合入 **MF-4.1** 与 **MF-5**；
  2. **#2 纠正 MF-4 `0-writer` 误判**：核实 `graph.cpp:149-152` 仅遍历 `row_writers`，将 **MF-4.2** 改写为真实缺陷（`instance.cpp:275,290-294` 计数器漏检重复 `row.member` + `validation.cpp` 收口静态 `row_call` 约束），同步更正 **MF-5** 负例；
  3. **#3 `InvocationBindings` 空列表回归**：对照基线 `0b441f0:workers.cpp:67-79` 核实 `{"transport_order": []}` 被误合为 `{}`，合入 **MF-2**（改用 `std::optional<std::vector<std::string>>`）与 **MF-5**；
  4. **#4 收窄双形态 `host_tails` 校验**：核实 `execution_inputs.cpp:67-68` 构造期过度检查，按 `plan.md` §2.4 改为可选已解码字段、仅在实际进入语义回退时要求（合入 **MF-2** 与 **MF-5**）；
  5. **#5 无 `--trace` 缺口上下文保真**：核实 `selection.cpp:273-279`、`service_times.cpp:48-75` 与 `scheduler.py:212-245` 依赖 `members`/`context`/`callers`/`continuation`/`preparation`（含 `preparation.replay`），合入 **MF-2**；
  6. **#6 更正 MF-1 门禁清单与 `template_io.cpp` 状态**：核实 `zero-json-final.log:35-45` 与 459 行 `template_io.cpp`，从 11 失败文件清单中移除按规范排除的 `template_io.hpp` 并精准表述待移声明与剩余编解码；
  7. **#7 保留 `entries.cpp:151` 切图校验归属**：核实 `Cut::extract()` 修改跨边与端口映射，撤销强删 `graph_.validate()` 要求；
  8. **#8 收窄 MF-5 测试入口**：核实 `CMakeLists.txt:85-90` 与 `gap-truncation.log`，明确 `prologue_serving_tests` 须链接 `prologue_sglang` 直测 `WorkerBindings::bind`/`state_inputs`，文件发布与批回执继续由 Layer 2 真可执行文件协议测试覆盖；
  9. **#9 精确化 MF-6 离线重拟合样本归属**：独立扫描全部 38 份样本确认行本身无 `kind`（`0/22,952`）、按 `fitting.py:213-214` 归属 `13,956` host 行（`1,614` 含 `batch.attention_pairs`），合入 **MF-6**；
  10. **#10 修正 7 拓扑覆盖口径**：核实 `final-topology-results.log:1-7`，如实记录 6/7 `attempted == built` 与 `moe-0` 两侧均为 `96/98`（0 退化）。
- **反钻牛角尖与极简防线门禁裁撤（针对 `review-r1.md` 初稿过严/吹毛求疵项）**：
  - 撤销 **MF-4** 初稿对 `0-writer` 打包输出与删 `entries.cpp:151` `graph_.validate()` 的错误要求；
  - 剔除 **MF-4** 初稿对已零 JSON 且整洁的 `kv_pool.cpp`、`prefix_index.cpp:11`（公共类 1 行构造参数检查）、`slot_pool.cpp:26-29`（41 行文件内小循环）、`dependencies.cpp`（标准容器 `.at()`）以及 `adapters/sglang/serving.cpp` 外部一次性 `task.json` `.at()` 的吹毛求疵阻塞项（`adapters/sglang/serving.cpp` 仅随 MF-2/MF-3 更新强类型与 `std::expected` 接口即可）；
  - 将 `entries.cpp:263-282` 手写 Kahn 排序替换为 `dependency_order()` 从 Must Fix 降级为非阻塞建议 **S-5**。
