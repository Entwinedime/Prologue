# Phase 6 实施方案（定稿）：C++ 引擎与探针全量瘦身、现代 C++23 提纯与 18 原语接缝建设

- **窗口**：`2026-12-02_physics_modeling_and_modernization`
- **分支与基线**：`physics-modeling-and-modernization` @ `2a0ddd7`（Phase 5 已闭环）
- **代码闭包**：根 `CMakeLists.txt` + `src/shared/` + `src/probes/` + `src/engine/`（基线实测 **123 文件 / 22,262 总行**，其中生产代码 **116 文件 / 20,446 行 / 563 处 `throw`** [`src/engine/` 17,966 行 / 551 `throw`、`src/probes/` 1,971 行 / 12 `throw`]，测试 **7 文件 / 1,816 行 / 12 `throw`**）
- **最高准则**：严格按 `swarm-workflow.md` §4 **四层宪法**（① 顶层架构与物理/业务主线正确性 → ② 高门槛整块删减与彻底零历史兼容 → ③ 底层极致瘦身与清除兄弟防御噪音 → ④ 现代 C++23 优雅设计与段落空行可读性）实施，**严禁修改 `.clang-format`**。

---

## §0 执行摘要与量化硬预算

### 0.1 战略定位

Phase 6 锁定 Phase 2（0-ns 跨语言物理求值）、Phase 3（因果保真 Host 粗化与探针并发硬化）、Phase 4（零 JSON 业务核心、`yyjson` 热路径、`--collect-gaps`）与 Phase 5（极简 `structure`/`autonomous` 验证）的全部成果，对 C++ 闭包做**单契约、零兼容包袱**的深度减负与现代化：

1. **建立面向 Phase 7B 的纯 C++ 18 原语 + `p2p_transfer` 接缝**：在 `core/graph` → `core/templates` → `core/performance/work_features` 打通结构化原语声明载体 `PrimitiveStepSpec`（直接复用现有 `Expression` AST）与原生 `p2p_transfer` 解析路径；同时从生产者（`communications.py`）根治 `NpuCommunicator` 框架类名泄漏，实现 `src/engine/` 零框架类名字符串、零历史兼容垫片。
2. **高门槛整块斩除零调用者资产**：删除 `prologue_local_graphs` 二进制、6 条零调用 CLI 子命令（16 → 10）、`OpenSSL::Crypto` 与启动期模板 SHA-256 重校验、`ObservedBranch`/`alternatives` 死分支子系统、`ResourceObserver` 与 4 个死 Trace 回调、`ExecutionInputs` 死回退字段（`host_tails`/`ResourceTail`/`InvocationTiming::bindings`）、单实现虚接口 `ServingControl`、Ascend 探针中零消费者的 `eventfd_*`/`aclrtCreateEvent*` 拦截以及 `thread_activity.cpp` 内核 tracepoint/wake/preemption 整套管线，并合并 12 个浅薄文件（合计净减 **15 文件**）；**显式保留 `libprologue_ascend_weights.so`（`--local-shards` 必需）与 `libprologue_gloo.so`**。
3. **重写单归属校验边界并大幅压降 `throw` 与 `*_io` 样板**：终结模板加载三重校验与内部 `CoarseGraph::validate()` 重复自检，整删 `validation.cpp`（仅将极简发布期调度不变量迁入 `library.cpp`），消除 Prologue 自产 JSON/IPC 的逐字段防御盘查与人为畸形内部负测。
4. **现代 C++23 提纯与全景空行呼吸感**：统一共享 `Overloaded`、清零 `template_io.cpp` 机械拆包样板、拆解 7 个超长单体函数、将 `src/probes/` CMake 统一升级至 C++23（严守 GCC 11.4 兼容边界），并消除全闭包全部 17 处 >35 行无空行代码墙。

### 0.2 硬性量化门禁表（Baseline `2a0ddd7` → Target）

| 指标 | 基线（`2a0ddd7`） | Phase 6 硬门禁（上限） | 预期目标值 | 变化幅度 |
| --- | ---: | ---: | ---: | ---: |
| 闭包总文件数（含测试，新增 0 文件） | 123 | **≤ 108** | 108 | **-15 文件（-12.2%）** |
| 闭包总行数（含测试 + 段落空行 + 新接缝） | 22,262 | **≤ 16,500** | ~15,800 | **≥ -25.9%** |
| 闭包生产代码行数（排除 `tests`） | 20,446 | **≤ 14,800** | ~14,200 | **≥ -27.6%** |
| `src/engine/` 生产代码行数 | 17,966 | **≤ 12,800** | ~12,200 | **≥ -28.8%** |
| `src/probes/` 生产代码行数 | 1,971 | **≤ 1,550** | ~1,470 | **≥ -21.4%** |
| 闭包生产 `throw` 总数 | 563 | **≤ 180** | ~160 | **≥ -68.0%** |
| `src/engine/` 生产 `throw` 总数 | 551 | **≤ 172** | ~155 | **≥ -68.8%** |
| 任意留存 `.hpp`/`.cpp` 最大连续非空行数 | 101 行 | **≤ 35 行** | ≤ 30 行 | 彻底消灭密不透风代码墙 |
| `prologue` CLI 子命令数 / 构建引擎二进制数 | 16 / 2 | **= 10 / 1** | 10 / 1 | 删 6 条死命令 + 1 死二进制 |
| `OpenSSL::Crypto` 外部依赖 | 1 | **= 0** | 0 | 彻底解耦 OpenSSL |
| 非 `*_io` 头文件预处理 `nlohmann` 泄漏 | 0 | **= 0** | 0 | 100% 保持 Phase 4 零 JSON 核心 |
| `src/engine/` 框架类名字符串（`sglang.srt.` / `NpuCommunicator`） | 1 | **= 0** | 0 | 零泄漏、零兼容垫片 |

---

## §1 支柱一：核心主线正确性与 18-Primitive + `p2p_transfer` 核心接缝

### 1.1 不可回归的主线守恒清单

1. **Phase 2 物理性能模型与 0-ns 跨语言对齐**：完整保留 `src/engine/CMakeLists.txt` 对 `core/performance/service_model.cpp` 的 `-ffp-contract=off` 编译选项、`service_model.{hpp,cpp}` 四种物理表单（`Constant`/`Affine`/`PiecewiseAffine`/`BoundedCurve`）、舍入与 `ExtrapolationPolicy`/`ExtrapolationLedger` 语义；完整保留 `cost-points --bindings` 及 `evaluate_descriptor`/`interval`/`external` 的 `record_bindings` 支持，确保 8 组物理一致性快照 **0 ns 差异**。
2. **Phase 3 因果保真 Host 粗化与探针并发安全**：`core/graph/coarsen.cpp` 拆解重构必须与现行因果切分算法 **100% 等价**；`src/probes/ascend/runtime_timing.{hpp,cpp}` 与 `src/probes/ascend/tests/` 并发安全（TSan/ASan/UBSan 全绿）保持不变。
3. **显式保留 `libprologue_ascend_weights.so` 与 `libprologue_gloo.so`**：完整保留 `src/probes/ascend/weight_storage.cpp` 及其 CMake `SHARED` 目标与 `torch.ops.prologue_ascend.move_weight_` ABI（支撑 `--local-shards` 单卡模拟），完整保留 `src/probes/pytorch/gloo_timing.cpp`（被 `host_timing.py` 实调）及 `src/probes/ascend/{profiler,scripts}/*`。
4. **Phase 4 零 JSON 核心、`yyjson` 热路径与 `--collect-gaps`**：`src/engine/core/` 与 `src/engine/adapters/` 所有非 `*_io.hpp` 头文件保持零 `nlohmann/json` 间接包含；完整保留 `JsonFile`（`yyjson`）、`StreamPeer`、`GapCollector`/`GapCollectionConfig`、`--collect-gaps`/`--gap-fallback-ns`、`InstantiationMode::Runtime` vs `Full` 等价性，以及与重建后 `verification/structure.py` 的 100% 对齐。

### 1.2 单契约彻底根治框架类名泄漏（零历史兼容垫片）

- **现状缺陷**：`src/engine/core/performance/work_features.cpp:213` 硬编码 `backend != "sglang.srt.distributed.device_communicators.npu_communicator.NpuCommunicator"`，根源在于 Python 采集端 `communications.py:38` 将 Python 全限定类名写入了 `local_implementation.backend`。
- **单契约根治方案（绝不把旧类名迁移成 `adapters/` 兼容壳）**：
  1. 在 `src/engine/core/graph/types.hpp` 定义紧凑枚举：
     ```cpp
     enum class CollectiveBackend : std::uint8_t { Unknown, Hccl, HcclAllToAll, P2p };
     ```
     将 `ScopeBindings::local_backend`（`std::string`）替换为 `CollectiveBackend collective_backend = CollectiveBackend::Unknown;`（保留 `CanonicalJson local_implementation` 供 `LocalContract` 与 `WorkFeatures::transport` 对比）。
  2. 在 `src/engine/core/graph/graph_io.cpp::read_scope_bindings()` 仅解码规范传输后端标签：`"hccl"` → `Hccl`、`"hccl_a2a"` → `HcclAllToAll`、`"p2p"` → `P2p`，其余归 `Unknown`；`src/engine/` 全仓 **0 处** 出现 `sglang.srt.` 或 `NpuCommunicator`。
  3. 同步登记 1 行跨闭包生产者修正（§6.1）：`src/python/prologue/integrations/frameworks/sglang/observation/communications.py:38` 改为 `"backend": platform_domain().collective_backend`（Ascend 平台为 `"hccl"`，与 `hccl_a2a` 同构，且该文件第 16 行已导入 `platform_domain`）。

### 1.3 结构化 18 原语核心接缝（`PrimitiveStepSpec`，零 JSON、无环 DAG）

- **架构关键约束（基线实证）**：
  - `src/engine/CMakeLists.txt:9` 将生成目录头文件落盘在 `${CMAKE_CURRENT_BINARY_DIR}/generated/core/performance/catalog.hpp`（包含路径 `#include "core/performance/catalog.hpp"`），且该文件**已定义** `struct prologue::PrimitiveSpec`（描述目录元数据）。新工作声明结构必须命名为 **`PrimitiveStepSpec`** 以避免同名冲突。
  - `performance_catalog.json` 全部 18 原语（Tier 1：`dense_gemm`/`rmsnorm`/`add_rmsnorm`/`swiglu`/`rope`/`kv_cache_write`/`local_d2d`；Tier 2：`hccl_allreduce`/`hccl_allgather`/`hccl_reducescatter`/`p2p_transfer`/`ep_alltoall`/`host_transfer`；Tier 3：`paged_attention`/`moe_grouped_gemm`/`embedding`/`host_interval`/`config_residual`）的所有物理特征轴均可通过整数表达式（常量、作用域参数、`batch.*` 坐标及 `add`/`mul`/`floor_div`/`min`/`max`）精确表达，**无需另造 `ScaledAxis`/`AxisValue` 平行类型**，直接复用现有 `prologue::Expression` AST（已含溢出检查、JSON 编解码与 `<=>`）。
  - `PartitionValue` 在现行 `work_features.hpp:23` 为 `std::variant<std::string, std::int64_t, double, bool>`（`core/performance/tests.cpp:254` 显式校验非整数 `double` 分区隔离），上移时必须保留全部 4 个替代项，并为 `PrimitiveStepSpec` 提供 `std::strong_ordering` 比较（`double` 分支使用 C++20/23 `std::strong_order`）以保持 `TemplateWork` 与 `TemplateDefinition` 的严格弱序（`std::map` 去重键要求）。

- **精确接口与全链路贯通**：
  1. **`src/shared/generate_catalog_header.py`**：在生成的 `core/performance/catalog.hpp` 中增加 `#include <optional>` 与：
     ```cpp
     constexpr std::optional<PrimitiveId> parse_primitive_id(std::string_view name) noexcept;
     ```
     消除 `graph_io.cpp` / `performance_io.cpp` / `template_io.cpp` 手写 18 项字符串查找表。
  2. **`src/engine/core/contracts/serving.hpp`**：将 `using PartitionValue = std::variant<std::string, std::int64_t, double, bool>;` 从 `work_features.hpp` 上移至此（零新增包含，供 `core/graph` 与 `core/performance` 共享）。
  3. **`src/engine/core/graph/types.hpp`**：包含 `"core/performance/catalog.hpp"`（仅依赖标准库轻量头，严格保持单向 DAG：`catalog` → `contracts` → `graph` → `{performance, templates}` → `serving` → `adapters` → `tools`），定义：
     ```cpp
     struct PrimitiveStepSpec {
         PrimitiveId primitive;
         std::map<std::string, PartitionValue, std::less<>> partition{};
         std::map<std::string, Expression, std::less<>> features{};

         std::strong_ordering operator<=>(const PrimitiveStepSpec & other) const;
         bool operator==(const PrimitiveStepSpec & other) const;
     };
     ```
  4. **图与模板全链路透传**：
     - 在 `GraphWork`（`core/graph/graph.hpp`）与 `TemplateWork`（`core/templates/library.hpp`）新增可选字段 `std::vector<PrimitiveStepSpec> primitives{}`（空向量零开销；`TemplateWork::operator<=>` 参与比较）。
     - `graph_io.cpp`：读写工作区间上可选的 `"primitives"` 数组（为空时省略，保持既有图 JSON 体积不变）；每步 JSON 格式为 `{"primitive": "<name>", "partition": {...}, "features": {"<axis>": <int | expr>}}`，同步纳入 `action_layout()` 的区间身份（若非空）。
     - `core/templates/entries.cpp`（`EntryExtraction`）、`core/templates/production.cpp`（`TemplateCompiler::compile_scope`）、`core/templates/template_io.cpp`、`core/templates/instance.cpp`（`GraphInstantiation::body`）完整透传 `primitives`；发布期变量检查明确允许 `PrimitiveStepSpec::features` 引用 `scope` 声明参数与内建 `batch.*` 变量（`batch.members`、`batch.query_tokens`、`batch.context_tokens`、`batch.max_context_tokens`、`batch.max_query_tokens`、`batch.attention_pairs`）。

### 1.4 `describe_work()` 三级分派与原生 `p2p_transfer` 路径（`core/performance/work_features.cpp`）

将 `describe_work(const CoarseGraph & graph, std::size_t work_index, const DomainContext & context)` 拆为 3 个短小高内聚匿名辅助函数，按确定性优先级执行：

1. **Path 1 — `describe_declared_primitives()`（最高优先级：`!work.primitives.empty()`，覆盖全 18 原语及多步串行分解）**：
   - 构建整数求值环境 `Parameters env = scope.info.parameters;`：当 `scope.info.work && scope.info.work->members` 非空时，用精确 64 位整数算术注入 6 个批坐标：`batch.members`、`batch.query_tokens`、`batch.context_tokens`、`batch.max_context_tokens`、`batch.max_query_tokens`、`batch.attention_pairs`（逐成员累加 `query * context + query * (query + 1) / 2`，均为精确整数）。
   - 构建局部上下文属性表 `local`：若 `scope.info.work` 含非空 `phase` 则注入 `"phase"`；若 `scope.communication` 非空则注入 `"group_size"`，并按排序后 `members` 查询 `context.topology_links`，命中时同时注入 `"topology_link"` 与 `"link_class"`。
   - 逐条遍历 `work.primitives`：按 `kPrimitives[step.primitive].partition_keys` 顺序以 **`step.partition` → `local` → `context.attributes`** 优先级组装 `ScopePartition`（任一必需键缺失即返回 `std::nullopt` 诚实暴露缺口，绝不静默回退）；逐项执行 `expr.evaluate(env)` 转 `double` 填入 `NamedFeatures`；产出包含全部串行步骤的 `WorkDescriptor`。
2. **Path 2 — `describe_copy()`**：`work.kind == WorkKind::Transfer && work.copy && context.attributes.contains("hardware")` → `local_d2d` / `host_transfer`（100% 保持 Phase 2 逐纳秒语义）。
3. **Path 3 — `describe_communication()`（集合通信 + 新增原生 `p2p_transfer`）**：当 `(work.kind == WorkKind::Collective || work.kind == WorkKind::Communication) && scope.communication && context.attributes.contains("hardware")` 且 `group.members.size() >= 2` 时：
   - **`p2p_transfer`（新增原生路径，忠实对齐 `tensor_transfers.py` 与 `ascend/analysis/spans.py`）**：
     - 触发条件：`group.members.size() == 2` 且 `(backend == CollectiveBackend::P2p || group.operation == "transfer" || group.operation == "p2p_transfer" || group.operation == "send" || group.operation == "recv")`。
     - 链路类：`link_class` 取 `context.topology_links[sorted_members]`，未命中时回退 `context.attributes["link_class"]`（缺失则返回 `std::nullopt`）。
     - 张量操作数：优先查找 `Direction::Input` 的 `PortUse::Data` / `"input.layout"` 张量端口（覆盖 `transfer_send`）；若无则查找 `Direction::Output` 的 `PortUse::Data` 张量端口（覆盖 `transfer_receive` 的 `"payload"` 输出端口）。
     - 载荷计算：剥离可选 `"torch."` 前缀归一化 `dtype`，查 `kDtypeBytes`，使用 `__builtin_mul_overflow` 计算 `payload_bytes`，按 `kPrimitives[P2pTransfer]` 分区键 `["hardware", "link_class", "dtype"]` 输出 `PrimitiveId::P2pTransfer`。
   - **`ep_alltoall`**（`work.kind == WorkKind::Collective`）：`group.operation == "all_to_all" && backend == CollectiveBackend::HcclAllToAll && group.peer_rows` → 分区键 `"backend"` 填 `"hccl_a2a"`，其余与 Phase 2 逐比特等价。
   - **`hccl_allreduce` / `hccl_allgather` / `hccl_reducescatter`**（`work.kind == WorkKind::Collective`）：`backend == CollectiveBackend::Hccl` → 按 `kPrimitives` 表匹配 `byte_source == "input" && operation == group.operation`（必要时除以 `group_size`），其余与 Phase 2 逐比特等价。
4. **未匹配返回 `std::nullopt`**：交由 `WorkCosts::timing()` 走既有 Tier 3 `host_interval` / `config_residual` 路径。

---

## §2 支柱二：高门槛整块删减与浅文件合深（零历史兼容）

以下每项均已在 `2a0ddd7` 全仓核实 **0 活体消费者** 或已被 Phase 5 彻底解放，全部整块删除、不留兼容垫片。

### 2.1 删除独立二进制、6 条死 CLI 子命令与 `OpenSSL::Crypto`

| 类别 | 删除对象 | 实证依据（`2a0ddd7`） | 级联同步删除项 |
| --- | --- | --- | --- |
| **独立二进制** | `prologue_local_graphs`（`tools/local_graphs.cpp`, 158L + CMake target） | 全仓 0 调用方 | 删除 `serving_io.{hpp,cpp}::read_action_work()`（唯一非测调用方消失）；`adapters/sglang/workers_io.*` 并入 `serving_io.*` |
| **CLI 命令 (1/6)** | `work-costs` | 全仓 0 调用方（`requirements.py` 与 parity 全走 `cost-points`） | `commands.cpp::work_costs()` / `costs_command()` / `work_options`、`performance_io.{hpp,cpp}::bind_costs()` |
| **CLI 命令 (2/6)** | `template-evidence` | 全仓 0 调用方 | `template_io.{hpp,cpp}::template_evidence()`、`SourceCall`、`body_key()` |
| **CLI 命令 (3/6)** | `supplement-template` | 全仓 0 调用方 | `template_io.{hpp,cpp}::supplement_template()`、`CandidateBindings` |
| **CLI 命令 (4/6)** | `instantiate` | CLI 0 调用方（仅 `ServingSession` 内部调用 C++ API `TemplateLibrary::instantiate()`） | `commands.cpp::instantiate()` |
| **CLI 命令 (5/6)** | `execute` | 全仓 0 调用方 | `commands.cpp::execute()` / `execute_command()` |
| **CLI 命令 (6/6)** | `replay` | 全仓 0 调用方（Phase 5 已删 `verification/fixed/`） | `commands.cpp::replay()` / `replay_command()`、`Timeline::replay()`、`struct TimedDependency` |
| **外部依赖** | `OpenSSL::Crypto` | 仅服务已死的 `body_key()` 与 `PublishedTemplates::definition()` 启动期同胞自校验重哈希 | `src/engine/CMakeLists.txt` 移去 `find_package(OpenSSL)` 与 `OpenSSL::Crypto`；删 `json_io.{hpp,cpp}::sha256()`、`template_io.{hpp,cpp}::definition_digest()`、`tools/serving.cpp` 的启动重哈希比对（**保留**按 `key` 读取 `definitions/<key>.json` 与缓存） |

- **留存 10 条活体 CLI 子命令**（全仓实调核实）：`project`（含 `--evidence`）、`action-layouts`、`templates`（含 `--root-site`）、`work-identities`（含 `--topology-context`）、`cost-points`（含 `--bindings`/`--extrapolation`/`--max-extrapolation-ratio`）、`link-templates`、`query-template`、`join-observation`、`serve`、`serve-batch`。

### 2.2 删除 `ObservedBranch` / `TemplateFrame::alternatives` 死分支子系统

`supplement_template()` 是全仓唯一写入 `TemplateFrame::alternatives` 的路径。删除后同步清扫 `core/templates/{library.hpp,library.cpp,local.cpp,families.cpp,selection.hpp,selection.cpp,template_io.cpp,tests.cpp}` 中全部 `struct ObservedBranch`、`TemplateFrame::alternatives`、`TemplateSelection::validate_branches()` 及递归遍历与序列化分支。

### 2.3 删除 Phase 5 解放的 `ExecutionInputs` / `action-layouts` 死契约

经对照重建后的 `src/python/prologue/verification/inputs.py`（114 行）：`"action"` 步骤仅输出严格测量布局（`layout`/`endpoints`/`services`），`"cpu"` 步骤仅输出命名端口边界（`{"port", "direction"}` + `service_ns: null`）。以下历史兼容字段全仓 0 生产方/消费方，整块删除：
1. 删除 `core/graph/graph_io.{hpp,cpp}::action_host_tails()`、`HostTail`、`commands.cpp::action_layouts()` 的 `"host_tails"` 输出，以及 `core/serving/execution_inputs.{hpp,cpp}` / `serving_io.cpp` 的 `MeasuredGraphTail`、`HostTailTiming`、`measured_host_tails()`、`bind_host_tails()`。
2. 删除 `ResourceTail`、`BoundarySelector`、`NamedBoundary::resource_tail` 及 `execution_inputs.cpp::boundary()` 中的资源尾扫描；`NamedBoundary` 简化为 `{ std::string port; Direction direction; }`，直接查 `root.port(named.port, named.direction).event`。
3. 删除 `InvocationTiming::bindings`、`InvocationInput::bindings()` 与 `session.cpp:56` 覆写分支（**保留** `ActionRuntimeInputs::bindings` 与 `ScopeWork::trace_bindings` 支撑真实 PD `transport_order`）。
4. 将 `InvocationTiming` 直接收敛为 `using InvocationTiming = std::variant<MeasuredActionTiming, SemanticTiming>;`（消除已死的“布局失配后降级到语义边界”双轨逻辑，用类型系统使非法状态不可表达）。

### 2.4 删除 `ResourceObserver`、死 Trace 回调与 `model_bindings` 追踪冗余

经对照重建后的 `src/python/prologue/verification/{structure,causal,contents}.py`：仅消费 `context_value`、`resources`、`condition_used`、`rejected_layout`、`graph`（仅 `graph` + `event_ids`）、`notification_declared`、`native_protocol`、`edge`、`completion`、`action_values`、`input_read`、`state_query`、`end` 共 13 类记录。
1. **整块删除 `ResourceObserver` 接口及全链路透传**（`core/serving/observer.hpp`、`tools/execution_trace.{hpp,cpp}`、`tools/serving.cpp`、`adapters/sglang/serving.{hpp,cpp}`、`controller/native.{hpp,cpp}`、`execution/dependencies.{hpp,cpp}`），同步删除 `serving_io.cpp` / `control_peer.hpp` 的 `resource_record()` 及 `"resource"`/`"binding"`/`"state_binding"` 记录。
   - **重要保护（源码核实）**：`dependencies.cpp` 中仅删除 `state_bindings` 映射与尾部 `if (observer_)` 块；**必须保留 `page_bindings` 局部变量**（它承担同一次调用跨 36+ 层复用 `owner.pool_.ranges(...)` 的物理映射缓存，不是仅服务观察者）。
2. **删除 4 个死回调**：`ExecutionObserver::activated`（`"activation"`）、`ExecutionObserver::conditioned`（`"boundary_time"`/`"logical_boundary"`）、`ControlObserver::completion_read`（`"completion_read"` + `ExecutionTrace::completion_reads_` 映射 + `state_query` 中无人读的 `completion_reads` 字段）、`ControlObserver::notification_ready`（`"notification_ready"`）。
3. **删除 `ExecutionTrace::inserted` 中的 `service_estimates` / `model_bindings`**：删除 `tools/execution_trace.{hpp,cpp}::service_estimates()`、`GraphTiming::model_bindings`（`timing.hpp`）及 `WorkCosts::timing()` 的 `record_bindings` 参数（**保留** `WorkCosts::evaluate_descriptor` / `interval` / `external` 的 `record_bindings` 供 `cost-points --bindings` 使用）。
4. **轻量默认实现**：为留存的 `ExecutionObserver`（4 方法）与 `ControlObserver`（7 方法）提供空默认虚函数体 `{}`，消除单测中的空覆写样板。

### 2.5 删除单实现虚接口 `ServingControl`（保留真实接缝）

- 删除 `src/engine/core/serving/control.hpp`（41L，全仓仅 `NativeController` 唯一实现）；`ServingSession` 直接持有 `NativeController &`。
- **显式保留的 3 个真实接缝**：`ActionGraphs`（`NativeActionGraphs` + `TestGraphs` 双实现且隔离 `core`↔`adapters`）、`ControlPeer`（`StreamPeer` + `MemoryPeer` 双实现）、瘦身后的 `ExecutionObserver`/`ControlObserver`（隔离零 JSON `core` 与 JSON `tools`）。

### 2.6 `src/probes/ascend/` 死钩子与内核 Tracepoint 管线删减

1. **`src/probes/ascend/native_calls.cpp`（651L → ~460L）**：
   - 删除全仓 0 消费者的 `eventfd_read` / `eventfd_write` 拦截、`QueueNotification`、`torch_npu_code()`、`<sys/eventfd.h>`、`<link.h>` 及全局原子 `host_activity`（同步删 `runtime_timing.hpp` 声明）。
   - 删除全仓 0 消费者的 `aclrtCreateEvent` / `aclrtCreateEventWithFlag` / `aclrtCreateEventExWithFlag` 钩子，并移除 `RuntimeCall::finish()` 冗余的 `created` 参数。
   - **完整保留**：`aclrtMemcpy*`、`drvMemcpy`、`halMemcpy`、`aclrtSynchronize*`、`aclrtRecordEvent`、`aclrtDestroyEvent`、`aclrtStreamWaitEvent*`、`halSqCqAllocate`/`Free`、`halSqTaskSend`、`interposed_dlsym`、`prologue_sample_host*`、`prologue_sample_device`、`prologue_set_runtime_enabled`、`prologue_set_service_scope`。
2. **`src/probes/ascend/thread_activity.cpp`（483L → ~165L）**：
   - **实证依据**：全仓唯一读取 `thread-activity.jsonl` 的消费者是 `common/observation.py::ThreadService`，且**仅读取 4 个字段**：`thread`、`window_ns`、`lost`、`switches`；`preemptions`、`kernel_thread`、`kernel_events`、`target_wakes` 在全仓均 **0 读取者**。
   - 整块删除 `WorkerThread`、`TraceKind`、`TraceLayout`、`WakeLayout`、`TraceSample`、`TargetWake`、`WakeRecords`、`RawSample`、`WakeActivity`、`attach()`、`attach_wakes()`、`record_trace()`、`publish_details()`、`host_activity`。
   - 收口极简 2 参数 C ABI：
     ```cpp
     extern "C" void * prologue_thread_activity_start(const pid_t * threads, std::size_t count) noexcept;
     extern "C" int prologue_thread_activity_stop(void * handle, const char * path) noexcept;
     ```
     仅通过 `PERF_TYPE_SOFTWARE` + `PERF_COUNT_SW_DUMMY` + `context_switch = 1` 采集 `PERF_RECORD_SWITCH` 输出 `{thread, window_ns, lost, switches}`。同步登记 §6.2–6.3 跨闭包简化。

### 2.7 15 个删/并浅薄文件清单（123 → 108 文件，净删 15 文件）

| # | 被删/被并文件 | 基线行 | 处置 | 目标宿主 / 理由 |
| ---: | --- | ---: | --- | --- |
| 1 | `src/engine/tools/local_graphs.cpp` | 158 | **DELETE** | 零调用独立二进制 `prologue_local_graphs` |
| 2 | `src/engine/tools/commands.hpp` | 9 | **DELETE** | 仅 1 行声明，消除多余转发头 |
| 3 | `src/engine/tools/main.cpp` | 22 | **MERGE → `tools/commands.cpp`** | 22 行极薄 `try/catch` 包装，直接将 `main()` 并入 `commands.cpp` |
| 4 | `src/engine/core/serving/control.hpp` | 41 | **DELETE** | 单实现虚接口 `ServingControl` |
| 5 | `src/engine/core/templates/validation.cpp` | 389 | **DELETE** | 43 处内部防御校验；仅迁 ~55L 发布期调度/变量检查入 `core/templates/library.cpp` |
| 6 | `src/engine/core/templates/supplement.cpp` | 75 | **MERGE → `core/templates/library.cpp`** | 仅含 `match_template_resource` 与 `join_observation`，并入 `library.cpp` |
| 7 | `src/engine/core/graph/coarsen.hpp` | 17 | **MERGE → `core/graph/projection.hpp`** | 17 行单函数声明并入 `projection.hpp`（`coarsen.cpp` 保持独立 TU） |
| 8 | `src/engine/core/graph/observation.cpp` | 20 | **MERGE → `core/graph/observation.hpp`** | 仅 2 个短方法，inline 并入 `observation.hpp` 保持自包含 |
| 9 | `src/engine/core/serving/resources/changes.hpp` | 18 | **MERGE → `resources/service.hpp`** | 18 行极小结构体，并入 `service.hpp` |
| 10 | `src/engine/core/serving/resources/slot_pool.hpp` | 27 | **MERGE → `resources/service.hpp`** | 仅 `ResourceService` 使用，并入 `service.hpp` |
| 11 | `src/engine/core/serving/resources/slot_pool.cpp` | 41 | **MERGE → `resources/service.cpp`** | 并入 `service.cpp` |
| 12 | `src/engine/core/serving/controller/delivery.hpp` | 35 | **MERGE → `controller/native.hpp`** | 仅 `NativeController` / `serving_io` 使用，并入 `native.hpp` |
| 13 | `src/engine/core/serving/controller/delivery.cpp` | 39 | **MERGE → `controller/native.cpp`** | 并入 `native.cpp` |
| 14 | `src/engine/adapters/sglang/workers_io.hpp` | 11 | **MERGE → `adapters/sglang/serving_io.hpp`** | 删 `local_graphs.cpp` 后仅 `serving_io.cpp` 引用，并入 |
| 15 | `src/engine/adapters/sglang/workers_io.cpp` | 64 | **MERGE → `adapters/sglang/serving_io.cpp`** | 并入 `serving_io.cpp` |

> **显式保留 `core/serving/execution/timing.{hpp,cpp}`**：`core/performance/work_costs.hpp` 依赖 `timing.hpp` 中的 `ModelRef` / `ModelBindings` / `GraphTiming`；若将 `timing.hpp` 并入 `timeline.hpp` 会造成 `core/performance` 反向依赖 `Timeline` / `ExecutionObserver` 的层级倒置。保持 `timing.{hpp,cpp}`（瘦身去掉 `model_bindings` 后仅 ~95L）维持严格无环分层。

---

## §3 支柱三：单归属校验重写、`throw` 瘦身预算与测试集提纯

### 3.1 单归属校验矩阵（Logical Responsibility, Not Sibling Distrust）

| 边界分类 | 策略 | 必须保留的校验（Fail Fast） | 必须清除的防御性噪音 |
| --- | --- | --- | --- |
| **真外部边界** | **严格显式校验** | CLI 参数/选项解析（`commands.cpp`）；文件读写与 `Publication` 原子落盘；JSON 语法解析失败；`schema_version` 检查；用户手写输入（`requests`、`ServingSettings`、`--topology-context`、`--extrapolation`、`--max-extrapolation-ratio`、`--gap-fallback-ns`）；POSIX/Unix Socket/`perf_event_open`/`mmap`/`dlopen` 与 `EINTR`；C-ABI 空指针；算术溢出（`__builtin_mul_overflow`/`__builtin_add_overflow`）、除零、DAG 成环与时间线死锁 | `PublishedTemplates::definition()` 对 Prologue 自己发布的 `definitions/<key>.json` 启动期重算 SHA-256 自检 |
| **模板库生命周期** | **创建/发布单次校验，读取无条件信任** | 在 `NativeTemplates::compile`、`link_local_implementations`、`join_observation` 保留精简的发布期 `validate_schedules()`（~55L / ≤ 8 `throw`，并入 `library.cpp`：拦截 DAG 成环、串行资源断续/未切分、未知变量且豁免 `PrimitiveStepSpec` 的 `batch.*`） | **彻底终结启动三重校验**：① `read_template_library()` 不再调用 `result.validate()`；② `TemplateDefinition::freeze()` 不再调用 `definition.validate()`；③ 删除 `validation.cpp`（389L / 43 `throw`）全部字段级互不信任盘查 |
| **粗粒化图不变量** | **投影单次校验，读取/提取/实例化信任** | `CoarseProjection::project()` 保留单一校验归属；`graph.cpp` 保留共享核心 `validate_schedule()`（DAG 拓扑序 + 串行流序 + 区间合法性）并从 260L / 40 `throw` 压至 **~95L / ≤ 8 `throw`** | 停用 `read_coarse_graph()`、`EntryExtraction::extract()`、`TemplateLibrary::instantiate()` 末尾重复调用 `CoarseGraph::validate()` |
| **Prologue 自产 JSON 与本方 IPC 帧** | **信任生产者与 `nlohmann::json::at()` / `get<>()`** | 保留枚举字符串解码错误与外部配置错误 | 大幅删除 `json_io.cpp`、`graph_io.cpp`、`performance_io.cpp`、`template_io.cpp`、`serving_io.cpp`、`adapters/sglang/*_io.cpp` 中大量重复的 `if (!x.is_object()) throw`、字段数/未知字段/重复键守卫、以及本方 control IPC 帧的逐字段类型盘查 |
| **热路径与进程内兄弟模块** | **零兄弟猜忌** | 保留 `Timeline` 死锁/时间单调/溢出、`Expression` 除零/溢出、`cost_gap`/`template_gap` 诚实上报 | 清理 `timeline.cpp`（20→≤8）、`native.cpp`（21→≤9）、`instance.cpp`（16→≤5）、`execution_inputs.cpp`（17→≤5）、`actions.cpp`（13→≤4）、`state.cpp`（10→≤3）、`kv_pool.cpp`/`prefix_index.cpp`/`cpu_messages.cpp`/`workers.cpp` 中的冗余内部守卫 |

### 3.2 分模块生产行数与 `throw` 瘦身预算

| 子模块 | 基线生产行 | 目标生产行 | 基线生产 `throw` | 目标生产 `throw` | 核心瘦身抓手 |
| --- | ---: | ---: | ---: | ---: | --- |
| `core/contracts` | 959 | ~740 | 29 | ≤ 10 | 删 `sha256`；`json_io.cpp` 去冗余守卫（22→≤6）；保留 `expression.cpp` 溢出/除零检查 |
| `core/graph` | 2,918 | ~1,980 | 114 | ≤ 28 | `graph.cpp`（40→≤8）、`graph_io.cpp`（48→≤12，删 `action_host_tails` + 去内部守卫）；删 `coarsen.hpp`/`observation.cpp` |
| `core/performance` | 1,958 | ~1,520 | 43 | ≤ 11 | `performance_io.cpp`（41→≤9，删 `bind_costs` + 简写自产 JSON）；`work_features.cpp` 增 18-primitive + `p2p_transfer`（+75L） |
| `core/templates` | 4,115 | ~2,480 | 108 | ≤ 22 | 删 `alternatives`/`template-evidence`/`supplement-template`/`definition_digest`/`validation.cpp`/`supplement.cpp`；`template_io.cpp`（1056→~530L） |
| `core/serving` | 5,224 | ~3,600 | 150 | ≤ 52 | 删 `control.hpp`/`changes.hpp`/`slot_pool.*`/`delivery.*`、`ResourceObserver`、`Timeline::replay`、`host_tails`/`ResourceTail`/`InvocationTiming::bindings`；`serving_io.cpp`（885L/50→~510L/≤14） |
| `adapters/sglang` | 1,254 | ~950 | 56 | ≤ 18 | 合并 `workers_io.*` 入 `serving_io.*`；拆 `ResourceObserver`；压降 `actions`/`serving_io`/`templates_io`/`workers` 内部守卫 |
| `tools` | 1,443 | ~810 | 51 | ≤ 20 | 删 `local_graphs.cpp`/`commands.hpp`/`main.cpp`、6 条死命令、启动 SHA-256；瘦身 `execution_trace.*` |
| `probes/ascend` | 1,748 | ~1,250 | 11 | ≤ 5 | `native_calls.cpp` 删 `eventfd_*`/`aclrtCreateEvent*`；`thread_activity.cpp` 删内核 tracepoint/wake/preemption |
| `probes/pytorch` | 223 | ~223 | 1 | ≤ 1 | CMake 升至 C++23，保持 `gloo_timing.cpp` 行为不变 |
| `CMake` + `src/shared` | 604 | ~595 | 0 | 0 | 去 OpenSSL 与已删文件；`generate_catalog_header.py` 增 `parse_primitive_id` |
| **合计（生产）** | **20,446** | **~14,150（≤14,800）** | **563** | **~160（≤180，引擎≤172）** | 净删生产行 ≥ 27.6%、生产 `throw` ≥ 68.0% |

### 3.3 测试集提纯策略（删假负测，增 18 原语真单测）

- **清理**：
  - `core/templates/tests.cpp`（552L → ~360L）：删 `ObservedBranch`/`alternatives`/`supplement_template`/`template_evidence`/`definition_digest` 测试，删纯针对已删 `validation.cpp` 字段盘查的人工篡改内部 JSON `rejects(...)` 负测。
  - `core/serving/tests.cpp`（355L → ~270L）：删 `host_tails`/`ResourceTail`/`InvocationTiming::bindings`/`read_action_work` 死契约测试，适配直接 `NativeController` 与 `InvocationTiming` variant；保留 `logical_boundary_keeps_its_witness`、`resource_slots`、`peer_session`、`raw_cost_gap_condition`、`external_cost_gaps`、`WorkerBindings` PD `transport_order`。
  - `core/performance/tests.cpp`：替换 `NpuCommunicator` 旧断言为规范 `"hccl"`。
- **保留并新增高价值真单测**：
  1. `core/performance/tests.cpp` 新增 **18-Primitive `PrimitiveStepSpec` 测试**：覆盖 Tier 1（`dense_gemm` 分段 `m` 轴、`rmsnorm`、`kv_cache_write`）、Tier 3（`paged_attention` 结合动态 `batch.*` 表达式求值与 `phase` 自动注入、`moe_grouped_gemm`、`embedding`）、单工作多步串行 `WorkDescriptor` 累加、以及缺失必需分区键时诚实返回 `std::nullopt`。
  2. `core/performance/tests.cpp` 新增 **原生 `p2p_transfer` 测试**：覆盖 `transfer_send`（`Direction::Input`）与 `transfer_receive`（`Direction::Output`）、`WorkKind::Communication` 与 `WorkKind::Collective`、`topology_links` → `link_class`、`dtype` 归一化、`payload_bytes` 溢出保护，以及规范 `"hccl"` / `"hccl_a2a"` 路由。
  3. `core/templates/tests.cpp` 新增 **`primitives` 全链路往返测试**：验证 `GraphWork::primitives` → `EntryExtraction` → `TemplateCompiler` → `template_io` JSON 序列化/反序列化 → `TemplateLibrary::instantiate()` → `describe_work()` 端到端无损闭环。

---

## §4 支柱四：现代 C++23 提纯、函数拆解与段落空行规范

### 4.1 现代 C++23 提纯与单体函数拆解

1. **共享 `Overloaded` 访问器**：在 `src/engine/core/contracts/serving.hpp` 定义 4 行通用辅助（不新开头文件）：
   ```cpp
   template <class... Fs>
   struct Overloaded : Fs... {
       using Fs::operator()...;
   };
   ```
   替换 `tools/serving.cpp`、`core/serving/serving_io.cpp`、`core/serving/controller/{native,cpu_messages}.cpp`、`core/performance/performance_io.cpp` 中冗长的 `if constexpr (std::is_same_v<...>)` 链，以及 `core/serving/resources/service.cpp` 中局部手写的 `ResourceOperations`。
2. **清除 `template_io.cpp` 机械拆包样板**：删去 `template_io.cpp` 中几十处 `const auto & field = record.field;` 重复绑定，改用直接字段访问或结构化绑定。
3. **拆解 7 个超长单体函数（匿名命名空间纯辅助函数，不造浅封装类）**：
   - `core/graph/coarsen.cpp::find_bursts()`（~315L / 85L 墙）→ 按阶段拆分为 `collect_lane_links()`、`mark_boundary_cuts()`、`collect_bursts()`，保持因果切分算法 100% 等价。
   - `core/serving/execution/dependencies.cpp::insert()`（~182L）→ 拆分为 `bind_data_ports()`、`bind_state_accesses()`、`check_uninitialized_reads()`、`commit_outputs()`。
   - `core/serving/execution/timeline.cpp::insert()`（~127L）→ 拆分为事件注册、工作/边界条件绑定、就绪调度辅助。
   - `core/templates/production.cpp::compile_scope()`（~120L）→ 拆分为作用域元信息/状态、工作/边、端口/子调用编译辅助。
   - `core/serving/controller/native.cpp::handle_message()`（74L 墙）→ 改用 `std::visit(Overloaded{...}, call.payload)` + 短小私有处理方法。
   - `core/performance/work_features.cpp::describe_work()` → 拆为 `describe_declared_primitives()`、`describe_copy()`、`describe_communication()`。
   - `core/serving/resources/service.cpp`（101L 全仓最大代码墙）→ 融合 `SlotPool`，改用共享 `Overloaded`，按逻辑块分段。
4. **统一 `src/probes/` CMake 至 C++23（严守 GCC 11.4 边界）**：
   - `src/probes/ascend/CMakeLists.txt` 与 `src/probes/pytorch/CMakeLists.txt` 的 `CMAKE_CXX_STANDARD` 从 `20` 升至 `23`（已在 `prologue-phase3-probes:local` GCC 11.4.0 + CMake 3.22.1 实测通过 `-std=c++23`）。
   - **兼容红线**：`src/probes/` 内严禁引入 GCC 13 独有库特性（如 `<expected>`、`std::unreachable`、`<print>`、`std::ranges::to`），仅使用 GCC 11.4 稳定支持的子集。

### 4.2 段落空行排版与 `.clang-format` 协同规范

- **严禁修改 `.clang-format`**（当前 `ColumnLimit: 160`、`MaxEmptyLinesToKeep: 2`），门禁执行 `git diff --exit-code .clang-format`。
- 彻底清零基线全部 17 处 >35 行连续无空行代码墙：`resources/service.cpp`（101L）、`coarsen.cpp`（85L）、`serving_io.cpp`（79L）、`template_io.cpp`（77L）、`native.cpp`（74L）、`performance_io.cpp`（72L）、`templates/tests.cpp`（70L）、`adapters/sglang/serving.cpp`（60L）、`resources/service.hpp`（56L）、`serving/tests.cpp`（49L）、`performance/tests.cpp`（48L）、`control_peer.hpp`（43L）、`work_costs.cpp`（43L）、`validation.cpp`（41L，已删）、`commands.cpp`（40L）、`json_io.cpp`（37L）、`graph_io.hpp`（36L）。
- **排版准则**：类/结构体按语义分组留 1 空行；函数体按“准备 → 主循环/分派 → 组装返回”段落留 1 空行；注释块上方留 1 空行。全闭包所有留存 `.hpp`/`.cpp` **最大连续非空行 ≤ 35 行**（重点重构文件目标 ≤ 30 行），且 `clang-format --dry-run --Werror` 零告警。

---

## §5 全闭包 100% 文件逐一处置清单（123 / 123 文件）

> 标记：`DELETE`（整文件删）、`MERGE→<target>`（有效代码并入宿主后删原文件）、`REWRITE-SLIM`（大幅删减/去防御重写）、`REFACTOR`（架构接缝/拆函数/补空行）、`KEEP`（核心不变，仅必要时微调空行）。

### 5.1 根构建与单源目录（4 文件）

| # | 文件路径 | 基线行 | `throw` | 处置 | 具体变更 |
| ---: | --- | ---: | ---: | --- | --- |
| 1 | `CMakeLists.txt` | 33 | 0 | `KEEP` | 保持顶层 C++23 配置不变 |
| 2 | `src/shared/performance_catalog.json` | 387 | 0 | `KEEP` | 18 原语物理单源不变 |
| 3 | `src/shared/generate_catalog_header.py` | 89 | 0 | `REFACTOR` | 新增生成的 `constexpr std::optional<PrimitiveId> parse_primitive_id(std::string_view)` |
| 4 | `src/engine/CMakeLists.txt` | 95 | 0 | `REFACTOR` | 移除 `OpenSSL`/`OpenSSL::Crypto`、`prologue_local_graphs` target 及已删/并的 15 个源文件；保留 `-ffp-contract=off` 与 `yyjson` |

### 5.2 `src/probes/` 探针与测试（17 文件）

| # | 文件路径 | 基线行 | `throw` | 处置 | 具体变更 |
| ---: | --- | ---: | ---: | --- | --- |
| 5 | `src/probes/ascend/CMakeLists.txt` | 57 | 0 | `REFACTOR` | `CMAKE_CXX_STANDARD` `20→23`；显式保留 `prologue_ascend_weights` 目标 |
| 6 | `src/probes/ascend/fd.hpp` | 45 | 0 | `KEEP` | RAII `UniqueFd` 与 `write_retry` 保持不变 |
| 7 | `src/probes/ascend/native_calls.cpp` | 651 | 1 | `REWRITE-SLIM` | 删 `eventfd_read`/`eventfd_write`/`QueueNotification`/`torch_npu_code`/`host_activity`/`<link.h>`/`<sys/eventfd.h>` 与 `aclrtCreateEvent*` 3 钩子；移除 `RuntimeCall::finish` 冗余 `created` 参数；补段落空行 |
| 8 | `src/probes/ascend/runtime_timing.hpp` | 37 | 0 | `REFACTOR` | 删死声明 `extern std::atomic_bool host_activity` |
| 9 | `src/probes/ascend/runtime_timing.cpp` | 274 | 0 | `KEEP` | 锁定 Phase 3 并发安全实现，局部检查空行 |
| 10 | `src/probes/ascend/thread_activity.cpp` | 483 | 10 | `REWRITE-SLIM` | 删全部内核 tracepoint/wake/preemption 管线与 `host_activity`；收口 2 参数 C ABI `(const pid_t*, size_t)` 仅输出 `{thread, window_ns, lost, switches}`（~165L / ≤ 4 `throw`） |
| 11 | `src/probes/ascend/weight_storage.cpp` | 37 | 0 | `KEEP` | **强制保留**：`libprologue_ascend_weights.so` 支撑 `--local-shards` |
| 12 | `src/probes/ascend/profiler/CMakeLists.txt` | 23 | 0 | `KEEP` | 已是 C++23 |
| 13 | `src/probes/ascend/profiler/dumper.patch` | 90 | 0 | `KEEP` | CANN profiler 补丁 |
| 14 | `src/probes/ascend/profiler/install.sh` | 35 | 0 | `KEEP` | Profiler 安装脚本 |
| 15 | `src/probes/ascend/scripts/capture.sh` | 8 | 0 | `KEEP` | 容器 `LD_PRELOAD` 捕获脚本 |
| 16 | `src/probes/ascend/scripts/export.sh` | 8 | 0 | `KEEP` | 导出脚本 |
| 17 | `src/probes/ascend/tests/ascend_hal_stub.cpp` | 10 | 0 | `KEEP` | HAL 时钟桩 |
| 18 | `src/probes/ascend/tests/native_calls_test.cpp` | 91 | 1 | `KEEP` | 已实核仅测 `halSqCqAllocate`/`halSqTaskSend`/`prologue_set_runtime_enabled`，无死断言 |
| 19 | `src/probes/ascend/tests/runtime_timing_test.cpp` | 186 | 1 | `KEEP` | 完整保留 Phase 3 并发与 TSan 单测 |
| 20 | `src/probes/pytorch/CMakeLists.txt` | 11 | 0 | `REFACTOR` | `CMAKE_CXX_STANDARD` `20→23` |
| 21 | `src/probes/pytorch/gloo_timing.cpp` | 212 | 1 | `KEEP` | 保留 `libprologue_gloo.so`（`host_timing.py` 实调） |

### 5.3 `src/engine/core/contracts/`（5 文件）

| # | 文件路径 | 基线行 | `throw` | 处置 | 具体变更 |
| ---: | --- | ---: | ---: | --- | --- |
| 22 | `src/engine/core/contracts/expression.hpp` | 52 | 0 | `KEEP` | 符号表达式契约不变，供 `PrimitiveStepSpec` 复用 |
| 23 | `src/engine/core/contracts/expression.cpp` | 194 | 6 | `KEEP` | 保留溢出/除零数学保护与清晰空行 |
| 24 | `src/engine/core/contracts/serving.hpp` | 119 | 1 | `REFACTOR` | 新增共享 `Overloaded` 模板；上移 `PartitionValue`（保持 4 替代项） |
| 25 | `src/engine/core/contracts/json_io.hpp` | 162 | 0 | `REFACTOR` | 删 `sha256()` 及未使用的校验声明；整理分组空行 |
| 26 | `src/engine/core/contracts/json_io.cpp` | 432 | 22 | `REWRITE-SLIM` | 删 `#include <openssl/sha.h>` 与 `sha256()`；去冗余内部类型盘查（22→≤6 `throw`）；打破 37L 代码墙 |

### 5.4 `src/engine/core/graph/`（16 文件 → 14 文件）

| # | 文件路径 | 基线行 | `throw` | 处置 | 具体变更 |
| ---: | --- | ---: | ---: | --- | --- |
| 27 | `src/engine/core/graph/coarsen.hpp` | 17 | 0 | `MERGE→projection.hpp` | 并入 `projection.hpp` 后删除 |
| 28 | `src/engine/core/graph/coarsen.cpp` | 499 | 1 | `REFACTOR` | 拆解 315L `find_bursts()` 为 3 个阶段辅助函数；打破 85L 墙；100% 保持因果语义 |
| 29 | `src/engine/core/graph/dependency_order.hpp` | 74 | 0 | `KEEP` | 纯拓扑排序算法 |
| 30 | `src/engine/core/graph/graph.hpp` | 102 | 0 | `REFACTOR` | `GraphWork` 增 `std::vector<PrimitiveStepSpec> primitives{}`；精简 `CoarseGraph::validate()` 私有声明 |
| 31 | `src/engine/core/graph/graph.cpp` | 260 | 40 | `REWRITE-SLIM` | 保留 `validate_schedule()` 核心 DAG/流序验证，清除消费者字段重验（260L/40→~95L/≤8 `throw`） |
| 32 | `src/engine/core/graph/graph_io.hpp` | 69 | 0 | `REFACTOR` | 删 `action_host_tails` / `HostTail`；打破 36L 墙 |
| 33 | `src/engine/core/graph/graph_io.cpp` | 936 | 48 | `REWRITE-SLIM` | 删 `action_host_tails`；新增 `primitives` 与规范 `CollectiveBackend` 读写；停用读后重复 `validate()`；大幅清除内部 JSON 守卫（936L/48→~550L/≤12 `throw`） |
| 34 | `src/engine/core/graph/observation.hpp` | 113 | 0 | `REFACTOR` | inline 吸纳 `observation.cpp` 2 个短方法；补分组空行 |
| 35 | `src/engine/core/graph/observation.cpp` | 20 | 1 | `MERGE→observation.hpp` | 合并后删除 |
| 36 | `src/engine/core/graph/projection.hpp` | 54 | 0 | `REFACTOR` | 吸纳 `coarsen.hpp` 声明 |
| 37 | `src/engine/core/graph/projection.cpp` | 257 | 5 | `REFACTOR` | 保持投影唯一校验归属，整理空行 |
| 38 | `src/engine/core/graph/state.hpp` | 107 | 0 | `KEEP` | 状态规则契约清晰 |
| 39 | `src/engine/core/graph/state.cpp` | 74 | 10 | `REWRITE-SLIM` | 清除内部互不信任守卫（10→≤3 `throw`） |
| 40 | `src/engine/core/graph/types.hpp` | 198 | 0 | `REFACTOR` | 包含 `core/performance/catalog.hpp`；新增 `CollectiveBackend`、`PrimitiveStepSpec`；`ScopeBindings::local_backend` → `collective_backend` |
| 41 | `src/engine/core/graph/types.cpp` | 138 | 9 | `REFACTOR` | 实现 `PrimitiveStepSpec::operator<=>`（`std::strong_ordering`）；清理冗余检查（9→≤4 `throw`） |
| 42 | `src/engine/core/graph/tests.cpp` | 336 | 2 | `REFACTOR` | 适配带空默认方法的精简 `ExecutionObserver`，保留全部粗化因果单测 |

### 5.5 `src/engine/core/performance/`（9 文件）

| # | 文件路径 | 基线行 | `throw` | 处置 | 具体变更 |
| ---: | --- | ---: | ---: | --- | --- |
| 43 | `src/engine/core/performance/service_model.hpp` | 116 | 0 | `REFACTOR` | 打破 35L 墙；保持四形态与外推契约不变 |
| 44 | `src/engine/core/performance/service_model.cpp` | 148 | 0 | `KEEP` | 锁定 Phase 2 0-ns 物理求值与舍入逻辑 |
| 45 | `src/engine/core/performance/work_features.hpp` | 109 | 0 | `REFACTOR` | 复用 `core/contracts/serving.hpp::PartitionValue`，补分组空行 |
| 46 | `src/engine/core/performance/work_features.cpp` | 235 | 2 | `REFACTOR` | 清除 `NpuCommunicator` 硬编码；实现 §1.4 三级 `describe_work()`（`PrimitiveStepSpec` 全 18 原语 + 原生 `p2p_transfer` + 枚举化 `ep_alltoall`/`hccl_*`）并拆为 3 个辅助函数 |
| 47 | `src/engine/core/performance/work_costs.hpp` | 235 | 0 | `REFACTOR` | 从 `WorkCosts::timing()` 移除 `record_bindings`；保留 `evaluate_descriptor`/`interval`/`external` 支撑 `cost-points --bindings` |
| 48 | `src/engine/core/performance/work_costs.cpp` | 331 | 0 | `REFACTOR` | 同步移除 `timing()` 中 `model_bindings` 填充；打破 43L 墙 |
| 49 | `src/engine/core/performance/performance_io.hpp` | 42 | 0 | `REFACTOR` | 删 `bind_costs()` 声明 |
| 50 | `src/engine/core/performance/performance_io.cpp` | 742 | 41 | `REWRITE-SLIM` | 删 `bind_costs()`；复用 `parse_primitive_id` + `Overloaded`；去自产 `costs.json` 重复防御（742L/41→~440L/≤9 `throw`）；打破 72L 墙；保留 `evaluate_points` 与 `--bindings` |
| 51 | `src/engine/core/performance/tests.cpp` | 286 | 2 | `REFACTOR` | 打破 48L 墙；替换 `NpuCommunicator` 旧断言；新增 18-primitive + `p2p_transfer` 单测 |

### 5.6 `src/engine/core/templates/`（16 文件 → 14 文件）

| # | 文件路径 | 基线行 | `throw` | 处置 | 具体变更 |
| ---: | --- | ---: | ---: | --- | --- |
| 52 | `src/engine/core/templates/entries.hpp` | 40 | 0 | `KEEP` | 入口提取接口清晰 |
| 53 | `src/engine/core/templates/entries.cpp` | 274 | 2 | `REFACTOR` | 透传 `GraphWork::primitives`；停用末尾重复 `graph_.validate()`；补段落空行 |
| 54 | `src/engine/core/templates/families.cpp` | 218 | 2 | `REFACTOR` | 删 `alternatives` 分支，补空行 |
| 55 | `src/engine/core/templates/instance.cpp` | 311 | 16 | `REWRITE-SLIM` | 透传 `TemplateWork::primitives` → `GraphWork::primitives`；移除 `if (full_) graph_.validate()` 及内部冗余防御（16→≤5 `throw`） |
| 56 | `src/engine/core/templates/library.hpp` | 378 | 0 | `REFACTOR` | `TemplateWork` 增 `primitives`；删 `ObservedBranch`/`alternatives`/`TemplateDefinition::validate()`/多余 `validate_*`；仅留发布期 `validate_schedules()` |
| 57 | `src/engine/core/templates/library.cpp` | 323 | 5 | `REFACTOR` | 吸纳 `supplement.cpp`（`match_template_resource`/`join_observation`）与精简 ~55L 发布期 `validate_schedules()`；删 `alternatives`；`TemplateDefinition::freeze()` 改为纯封装 |
| 58 | `src/engine/core/templates/local.cpp` | 188 | 0 | `REFACTOR` | 删 `alternatives`；`library.validate()` 改为发布期 `validate_schedules()` |
| 59 | `src/engine/core/templates/production.hpp` | 34 | 0 | `KEEP` | 编译入口清晰 |
| 60 | `src/engine/core/templates/production.cpp` | 391 | 11 | `REFACTOR` | 透传 `primitives`；拆解 `compile_scope()`；压降内部检查（11→≤4 `throw`） |
| 61 | `src/engine/core/templates/selection.hpp` | 103 | 0 | `REFACTOR` | 删 `validate_branches()` 与分支支撑声明 |
| 62 | `src/engine/core/templates/selection.cpp` | 300 | 2 | `REWRITE-SLIM` | 删整套 `alternatives` 分支选择与比较逻辑 |
| 63 | `src/engine/core/templates/supplement.cpp` | 75 | 1 | `MERGE→library.cpp` | 并入 `library.cpp` 后删除 |
| 64 | `src/engine/core/templates/template_io.hpp` | 35 | 0 | `REFACTOR` | 删 `definition_digest`/`template_evidence`/`supplement_template` 声明 |
| 65 | `src/engine/core/templates/template_io.cpp` | 1056 | 26 | `REWRITE-SLIM` | 删 `definition_digest`/`body_key`/`template_evidence`/`supplement_template`/`alternatives` 及读后 `result.validate()`；支持 `TemplateWork::primitives` 读写；清机械拆包样板与 77L 墙（1056L/26→~530L/≤6 `throw`） |
| 66 | `src/engine/core/templates/validation.cpp` | 389 | 43 | `DELETE` | 整文件删除（43 `throw` 归零；仅 ~55L 发布期调度检查迁入 `library.cpp`） |
| 67 | `src/engine/core/templates/tests.cpp` | 552 | 3 | `REWRITE-SLIM` | 打破 70L 墙；删死特性与内部防御负测；新增 `primitives` 模板编译→序列化→实例化往返单测 |

### 5.7 `src/engine/core/serving/`（36 文件 → 30 文件）

| # | 文件路径 | 基线行 | `throw` | 处置 | 具体变更 |
| ---: | --- | ---: | ---: | --- | --- |
| 68 | `src/engine/core/serving/action_graphs.hpp` | 30 | 0 | `KEEP` | 真实双实现接缝 |
| 69 | `src/engine/core/serving/control.hpp` | 41 | 0 | `DELETE` | 单实现虚接口 `ServingControl` 删除 |
| 70 | `src/engine/core/serving/execution_inputs.hpp` | 173 | 0 | `REWRITE-SLIM` | 删 `MeasuredGraphTail`/`HostTailTiming`/`measured_host_tails`/`ResourceTail`/`BoundarySelector`/`NamedBoundary::resource_tail`/`InvocationTiming::bindings`；`InvocationTiming` 收敛为 `std::variant<MeasuredActionTiming, SemanticTiming>` |
| 71 | `src/engine/core/serving/execution_inputs.cpp` | 191 | 17 | `REWRITE-SLIM` | 删 `bind_host_tails`/`boundary()` 资源尾扫描与双轨降级；压缩内部校验（191L/17→~105L/≤5 `throw`） |
| 72 | `src/engine/core/serving/observer.hpp` | 63 | 0 | `REWRITE-SLIM` | 删 `ResourceObserver` 与 4 个死回调；保留回调提供空默认实现 `{}` |
| 73 | `src/engine/core/serving/service_times.hpp` | 87 | 0 | `REFACTOR` | 保留 `GapCollector`/`GapCollectionConfig`，适配 `WorkCosts::timing()` 去 `record_bindings` |
| 74 | `src/engine/core/serving/service_times.cpp` | 92 | 0 | `REFACTOR` | 同步移除 `record_bindings` 参数传递，保持 `--collect-gaps` 零回归 |
| 75 | `src/engine/core/serving/serving_io.hpp` | 38 | 0 | `REFACTOR` | 删 `read_action_work`；更新 `delivery.hpp`→`native.hpp` 引用 |
| 76 | `src/engine/core/serving/serving_io.cpp` | 885 | 50 | `REWRITE-SLIM` | 删 `read_action_work`/`resource_record`/`host_tails`/`ResourceTail`/`InvocationTiming::bindings`；用 `Overloaded` 简化变体读写；信任本方 IPC 帧与自产 JSON（885L/50→~510L/≤14 `throw`）；打破 79L 墙 |
| 77 | `src/engine/core/serving/session.hpp` | 53 | 0 | `REFACTOR` | 直接持 `NativeController &` 替代 `ServingControl &` |
| 78 | `src/engine/core/serving/session.cpp` | 126 | 2 | `REFACTOR` | 适配 `NativeController &`；移除已删 `supplied->bindings()` 覆写，直接使用 `action->work.bindings` |
| 79 | `src/engine/core/serving/controller/control_peer.hpp` | 190 | 0 | `REFACTOR` | 保留双实现接缝；删 `resource_record()`；打破 43L 墙 |
| 80 | `src/engine/core/serving/controller/cpu_messages.hpp` | 111 | 0 | `KEEP` | 纯 CPU 消息匹配契约，微调空行 |
| 81 | `src/engine/core/serving/controller/cpu_messages.cpp` | 310 | 8 | `REFACTOR` | 用共享 `Overloaded` 替换 `if constexpr` 链；清理内部守卫（8→≤3 `throw`） |
| 82 | `src/engine/core/serving/controller/delivery.hpp` | 35 | 0 | `MERGE→controller/native.hpp` | 并入 `native.hpp` 后删除 |
| 83 | `src/engine/core/serving/controller/delivery.cpp` | 39 | 0 | `MERGE→controller/native.cpp` | 并入 `native.cpp` 后删除 |
| 84 | `src/engine/core/serving/controller/native.hpp` | 145 | 0 | `REFACTOR` | 吸纳 `delivery.hpp`；去除 `ServingControl` 虚继承与 `ResourceObserver *` 成员 |
| 85 | `src/engine/core/serving/controller/native.cpp` | 570 | 21 | `REWRITE-SLIM` | 吸纳 `delivery.cpp`；拆解 74L `handle_message()` + 共享 `Overloaded`；移除 `ResourceObserver`/`completion_read`/`notification_ready`；去内部守卫（21→≤9 `throw`） |
| 86 | `src/engine/core/serving/execution/communication.hpp` | 66 | 0 | `KEEP` | 通信汇合契约清晰 |
| 87 | `src/engine/core/serving/execution/communication.cpp` | 125 | 6 | `REFACTOR` | 清理冗余内部守卫（6→≤3 `throw`），补空行 |
| 88 | `src/engine/core/serving/execution/dependencies.hpp` | 76 | 0 | `REFACTOR` | 移除 `ResourceObserver *` 成员 |
| 89 | `src/engine/core/serving/execution/dependencies.cpp` | 307 | 5 | `REFACTOR` | 删 `state_bindings` 与 `if (observer_)`（**保留 `page_bindings` 缓存**）；将 182L `insert()` 拆为 4 个短函数（5→≤3 `throw`） |
| 90 | `src/engine/core/serving/execution/timeline.hpp` | 139 | 0 | `REFACTOR` | 删 `TimedDependency` 与 `Timeline::replay()`，补分组空行 |
| 91 | `src/engine/core/serving/execution/timeline.cpp` | 404 | 20 | `REWRITE-SLIM` | 删 `Timeline::replay()` 与死 `activated`/`conditioned` 回调；拆解 127L `insert()`；仅保留死锁/时间单调/溢出守卫（20→≤8 `throw`） |
| 92 | `src/engine/core/serving/execution/timing.hpp` | 55 | 0 | `REFACTOR` | 删 `GraphTiming::model_bindings`，保留无环分层给 `core/performance` |
| 93 | `src/engine/core/serving/execution/timing.cpp` | 55 | 2 | `KEEP` | 仅 55 行 2 处真实边界守卫 |
| 94 | `src/engine/core/serving/resources/changes.hpp` | 18 | 0 | `MERGE→resources/service.hpp` | 并入 `service.hpp` 后删除 |
| 95 | `src/engine/core/serving/resources/kv_pool.hpp` | 97 | 0 | `KEEP` | KV 页池契约清晰 |
| 96 | `src/engine/core/serving/resources/kv_pool.cpp` | 156 | 7 | `REFACTOR` | 清理冗余内部守卫（7→≤3 `throw`），补空行 |
| 97 | `src/engine/core/serving/resources/prefix_index.hpp` | 69 | 0 | `KEEP` | Radix 前缀树契约清晰 |
| 98 | `src/engine/core/serving/resources/prefix_index.cpp` | 169 | 4 | `REFACTOR` | 清理冗余检查（4→≤2 `throw`），补空行 |
| 99 | `src/engine/core/serving/resources/service.hpp` | 113 | 0 | `REFACTOR` | 吸纳 `changes.hpp` 与 `slot_pool.hpp`；打破 56L 墙 |
| 100 | `src/engine/core/serving/resources/service.cpp` | 128 | 4 | `REFACTOR` | 吸纳 `slot_pool.cpp`；以共享 `Overloaded` 替代 `ResourceOperations`；彻底打破 101L 全仓最大代码墙（合并后 ≤ 3 `throw`） |
| 101 | `src/engine/core/serving/resources/slot_pool.hpp` | 27 | 0 | `MERGE→resources/service.hpp` | 并入 `service.hpp` 后删除 |
| 102 | `src/engine/core/serving/resources/slot_pool.cpp` | 41 | 4 | `MERGE→resources/service.cpp` | 并入 `service.cpp` 后删除 |
| 103 | `src/engine/core/serving/tests.cpp` | 355 | 3 | `REWRITE-SLIM` | 打破 49L 墙；删死契约测试，保留核心仿真/PD/gap/`MemoryPeer` 单测 |

### 5.8 `src/engine/adapters/sglang/`（12 文件 → 10 文件）

| # | 文件路径 | 基线行 | `throw` | 处置 | 具体变更 |
| ---: | --- | ---: | ---: | --- | --- |
| 104 | `src/engine/adapters/sglang/actions.hpp` | 51 | 0 | `KEEP` | 零 JSON 动作适配契约清晰 |
| 105 | `src/engine/adapters/sglang/actions.cpp` | 182 | 13 | `REWRITE-SLIM` | 清理冗余内部守卫（13→≤4 `throw`），补段落空行 |
| 106 | `src/engine/adapters/sglang/serving.hpp` | 48 | 0 | `REFACTOR` | 移除 `ResourceObserver *` 透传 |
| 107 | `src/engine/adapters/sglang/serving.cpp` | 90 | 3 | `REFACTOR` | 移除 `ResourceObserver`；彻底打破 60L 墙 |
| 108 | `src/engine/adapters/sglang/serving_io.hpp` | 11 | 0 | `REFACTOR` | 吸纳 `workers_io.hpp` 声明 |
| 109 | `src/engine/adapters/sglang/serving_io.cpp` | 163 | 13 | `REWRITE-SLIM` | 吸纳 `workers_io.cpp`；去自产 JSON 守卫（合并后 20→≤6 `throw`） |
| 110 | `src/engine/adapters/sglang/templates_io.hpp` | 32 | 0 | `KEEP` | 声明清晰 |
| 111 | `src/engine/adapters/sglang/templates_io.cpp` | 440 | 11 | `REWRITE-SLIM` | `library.validate()` 改为发布期 `validate_schedules()`；去冗余守卫（11→≤4 `throw`）；零 `NpuCommunicator` 字符串 |
| 112 | `src/engine/adapters/sglang/workers.hpp` | 38 | 0 | `KEEP` | Worker 拓扑契约清晰 |
| 113 | `src/engine/adapters/sglang/workers.cpp` | 124 | 9 | `REFACTOR` | 去冗余内部断言（9→≤3 `throw`），补空行 |
| 114 | `src/engine/adapters/sglang/workers_io.hpp` | 11 | 0 | `MERGE→serving_io.hpp` | 并入后删除 |
| 115 | `src/engine/adapters/sglang/workers_io.cpp` | 64 | 7 | `MERGE→serving_io.cpp` | 并入后删除 |

### 5.9 `src/engine/tools/`（8 文件 → 5 文件）

| # | 文件路径 | 基线行 | `throw` | 处置 | 具体变更 |
| ---: | --- | ---: | ---: | --- | --- |
| 116 | `src/engine/tools/commands.hpp` | 9 | 0 | `DELETE` | 9 行单声明头删除 |
| 117 | `src/engine/tools/main.cpp` | 22 | 0 | `MERGE→commands.cpp` | `main()` 直接并入 `commands.cpp` 后删除 |
| 118 | `src/engine/tools/commands.cpp` | 527 | 21 | `REWRITE-SLIM` | 删 6 条死命令与 `action_host_tails` 输出；吸纳 `main()`；打破 40L 墙（527L→~290L，保留 CLI 参数报错 ≤ 11 `throw`） |
| 119 | `src/engine/tools/execution_trace.hpp` | 60 | 0 | `REWRITE-SLIM` | 删 `service_estimates`、`ResourceObserver` 继承、`completion_reads_` 及 4 个死回调 |
| 120 | `src/engine/tools/execution_trace.cpp` | 275 | 0 | `REWRITE-SLIM` | 删 `"resource"`/`"binding"`/`"state_binding"`/`"activation"`/`"boundary_time"`/`"logical_boundary"`/`"completion_read"`/`"notification_ready"` 及 `service_estimates`（275L→~145L） |
| 121 | `src/engine/tools/local_graphs.cpp` | 158 | 4 | `DELETE` | 整文件删除 |
| 122 | `src/engine/tools/serving.hpp` | 28 | 0 | `KEEP` | 入口声明清晰 |
| 123 | `src/engine/tools/serving.cpp` | 364 | 26 | `REWRITE-SLIM` | 删 `definition_digest()` 启动 SHA-256 重校验（保留 `definitions/<key>.json` 加载缓存）；删 `ResourceObserver` 绑定；用共享 `Overloaded` 简化分发；压缩内部守卫（26→≤9 `throw`） |

> **核对**：`4 + 17 + 5 + 16 + 9 + 16 + 36 + 12 + 8 = 123` 文件 100% 覆盖；删除/合并 15 文件（`#27, #35, #63, #66, #69, #82, #83, #94, #101, #102, #114, #115, #116, #117, #121`），净留存 **108 文件**（新增 0 文件）。

---

## §6 最小跨闭包登记接缝（仅 3 处 `src/python/` 极小同步点，净删 ~65 行）

| # | 文件路径 | 改动性质 | 具体说明 |
| ---: | --- | --- | --- |
| 1 | `src/python/prologue/integrations/frameworks/sglang/observation/communications.py`（L38） | **1 行单契约修正** | `CollectiveOperand.implementation()` 将 `"backend"` 从 Python 类路径 `f"{type(communicator).__module__}.{type(communicator).__qualname__}"` 改为 `platform_domain().collective_backend`（Ascend 为 `"hccl"`），从源头彻底消除框架类名泄漏 |
| 2 | `src/python/prologue/integrations/platforms/ascend/runtime/profiling.py`（L34–126） | **净删 ~60 行死 ctypes 胶水** | 同步 `thread_activity.cpp` 新 C ABI `prologue_thread_activity_start(const pid_t*, size_t)`：删除 `WorkerThread`/`TraceLayout`/`WakeLayout`/`trace_events`/`host_tasks`/`kernel_fields`/`layout()`/`owned_threads()`/`online_cpus()`/`detailed` 参数；`AscendThreadActivity.start()` 直接读取 `/proc/self/task` 线程 ID 数组调用 `self.open(threads, len(threads))`；`record(output)` 直接调用 `self.start()` |
| 3 | `src/python/prologue/integrations/platforms/ascend/host/deployment.py`（L108–114） | **删除 7 行过时宿主机挂载** | `AscendDeployment.options()` 删除已无人读取的 `/sys/kernel/tracing/events` 与 `/proc` 只读宿主机挂载（`PERFMON` 与 `memlock=-1` 保留给 `PERF_RECORD_SWITCH`） |

> 经全仓核查，其余 `src/python/` 与 `example/` 对留存 10 条 CLI 命令、Trace 记录、JSON 契约均 **0 破坏、0 改动**。

---

## §7 有序实施切片（S1–S6，每切片独立可编可测）

1. **S1 — 删死二进制、6 条死 CLI、`OpenSSL::Crypto` 与 `alternatives`**：
   - 删 `local_graphs.cpp`、`commands.hpp`、`main.cpp`（并入 `commands.cpp`）、`OpenSSL::Crypto`、`sha256`、`definition_digest`、`body_key`、6 条死 CLI、`bind_costs`、`Timeline::replay`、`read_action_work` 及整套 `ObservedBranch`/`alternatives`。
   - 自检：GCC 13.3 Release 编译 + `ctest` 全绿、`ldd` 无 `crypto`/`ssl`、`prologue_local_graphs` 不存在。
2. **S2 — `src/probes/` 瘦身、C++23 统一与 `profiling.py`/`deployment.py` 接缝**：
   - 精简 `native_calls.cpp`、`runtime_timing.hpp`、`thread_activity.cpp`，保留 `weight_storage.cpp` 与 `gloo_timing.cpp`；升级 `src/probes/{ascend,pytorch}/CMakeLists.txt` 至 C++23；同步 `profiling.py` 与 `deployment.py`。
   - 自检：Gate 2（GCC 11.4 产出 `libprologue_ascend_observer.so`、`libprologue_ascend_weights.so`、`libprologue_gloo.so` + 探针 CTest + TSan 全绿）+ `ruff check`。
3. **S3 — 18-Primitive `PrimitiveStepSpec` + 原生 `p2p_transfer` 与根治 `NpuCommunicator`**：
   - `generate_catalog_header.py` 增 `parse_primitive_id`；`core/contracts/serving.hpp` 上移 `PartitionValue`；`core/graph/types.{hpp,cpp}` 增 `CollectiveBackend` 与 `PrimitiveStepSpec`；全链路透传至 `graph_io` / `entries` / `production` / `library` / `template_io` / `instance`；重构 `work_features.cpp::describe_work()`；同步 1 行 `communications.py`。
   - 自检：零 JSON 头文件门禁通过、`grep -rnE "sglang\.srt\.|NpuCommunicator" src/engine/` 为空、新增 18-primitive + `p2p_transfer` + 模板往返单测全绿。
4. **S4 — Serving / Observer / `ExecutionInputs` 瘦身与剩余浅文件合并**：
   - 删 `control.hpp`、`ResourceObserver`、4 个死回调、`service_estimates`/`GraphTiming::model_bindings`、`host_tails`/`ResourceTail`/`InvocationTiming::bindings`；合并 `coarsen.hpp`、`observation.cpp`、`changes.hpp`、`slot_pool.*`、`delivery.*`、`workers_io.*`。
   - 自检：Release + Debug/ASan/UBSan `ctest` 全绿，确认 Phase 5 `structure.py` 全部 13 类 Trace 记录无回归。
5. **S5 — 删 `validation.cpp`、取消启动三重校验与全仓 `*_io`/核心去防御瘦身**：
   - 删 `validation.cpp`（迁 ~55L 发布期 `validate_schedules()` 入 `library.cpp`）、合并 `supplement.cpp`、关闭读后 `validate()`、压缩 `graph.cpp` 与全部 `*_io.cpp` 及核心热路径内部防御；提纯 `tests.cpp` 清理人工畸形内部 JSON 负测。
   - 自检：闭合域文件数 = 108、生产 `throw` ≤ 180（引擎 ≤ 172）、生产行 ≤ 14,800。
6. **S6 — 现代 C++23 `Overloaded`、7 个大函数拆解、空行呼吸感打磨与全量封板门禁**：
   - 全仓落地共享 `Overloaded`、清除 `template_io.cpp` 拆包样板、拆解 7 个超长函数、清零全部 >35 行代码墙，运行 §8 全部 6 项验证门禁。

---

## §8 主线验证门禁（全部 `--runtime runc --network none`，构建产物统一放 `build/phase6/`）

### Gate 1 — GCC 13.3 Release + ASan/UBSan + TSan 编译与引擎全量 CTest

```bash
docker run --rm --runtime runc --network none \
  -v /home/prologue:/home/prologue -w /home/prologue \
  prologue-modeling:ubuntu24.04 bash -lc '
    set -euo pipefail
    cmake -S . -B build/phase6/release -DCMAKE_BUILD_TYPE=Release
    cmake --build build/phase6/release -j$(nproc)
    ctest --test-dir build/phase6/release --output-on-failure
    ! ldd build/phase6/release/src/engine/prologue | grep -qiE "crypto|ssl"
    test ! -e build/phase6/release/src/engine/prologue_local_graphs
    ! grep -rnE "sglang\.srt\.|NpuCommunicator" src/engine/

    cmake -S . -B build/phase6/asan -DCMAKE_BUILD_TYPE=Debug \
      -DCMAKE_CXX_FLAGS="-fsanitize=address,undefined -fno-omit-frame-pointer"
    cmake --build build/phase6/asan -j$(nproc)
    ASAN_OPTIONS=detect_leaks=1 UBSAN_OPTIONS=print_stacktrace=1:halt_on_error=1 \
      ctest --test-dir build/phase6/asan --output-on-failure

    cmake -S . -B build/phase6/tsan -DCMAKE_BUILD_TYPE=RelWithDebInfo \
      -DCMAKE_CXX_FLAGS="-fsanitize=thread -fno-omit-frame-pointer"
    cmake --build build/phase6/tsan -j$(nproc)
    ctest --test-dir build/phase6/tsan --output-on-failure
  '
```

### Gate 2 — GCC 11.4 探针 C++23 构建（含 `libprologue_ascend_weights.so` 与 `libprologue_gloo.so`）、探针 CTest 与 TSan

```bash
docker run --rm --runtime runc --network none \
  -v /home/prologue:/home/prologue -w /home/prologue \
  prologue-phase3-probes:local bash -lc '
    set -euo pipefail
    SDK=/usr/local/Ascend/ascend-toolkit/latest/include

    # 1. Release 构建 observer + weights（--local-shards 必需）+ gloo
    cmake -S src/probes/ascend -B build/phase6/probes-ascend \
      -DCMAKE_BUILD_TYPE=Release -DPROLOGUE_ASCEND_INCLUDE_DIR="$SDK"
    cmake --build build/phase6/probes-ascend -j$(nproc)
    test -f build/phase6/probes-ascend/libprologue_ascend_observer.so
    test -f build/phase6/probes-ascend/libprologue_ascend_weights.so
    strings build/phase6/probes-ascend/libprologue_ascend_weights.so | grep -q "move_weight_"
    ! nm -D build/phase6/probes-ascend/libprologue_ascend_observer.so | grep -qE " T (eventfd_|aclrtCreateEvent)"

    cmake -S src/probes/pytorch -B build/phase6/probes-pytorch -DCMAKE_BUILD_TYPE=Release
    cmake --build build/phase6/probes-pytorch -j$(nproc)
    test -f build/phase6/probes-pytorch/libprologue_gloo.so

    # 2. 探针单元测试（Release + TSan）
    cmake -S src/probes/ascend -B build/phase6/probes-tests \
      -DCMAKE_BUILD_TYPE=Release -DPROLOGUE_PROBE_TESTS_ONLY=ON -DPROLOGUE_ASCEND_INCLUDE_DIR="$SDK"
    cmake --build build/phase6/probes-tests -j$(nproc)
    ctest --test-dir build/phase6/probes-tests --output-on-failure

    cmake -S src/probes/ascend -B build/phase6/probes-tsan \
      -DCMAKE_BUILD_TYPE=RelWithDebInfo -DPROLOGUE_PROBE_TESTS_ONLY=ON -DPROLOGUE_ASCEND_INCLUDE_DIR="$SDK" \
      -DCMAKE_CXX_FLAGS="-fsanitize=thread -fno-omit-frame-pointer"
    cmake --build build/phase6/probes-tsan -j$(nproc)
    ctest --test-dir build/phase6/probes-tsan --output-on-failure
  '
```

### Gate 3 — 零 JSON 核心头文件门禁、`clang-format` 与宿主机 `ruff`

```bash
docker run --rm --runtime runc --network none \
  -v /home/prologue:/home/prologue -w /home/prologue \
  prologue-modeling:ubuntu24.04 bash -lc '
    set -euo pipefail
    for h in $(find src/engine/core src/engine/adapters -name "*.hpp" ! -name "*_io.hpp" | sort); do
      if g++ -std=c++23 -Isrc/engine -Ibuild/phase6/release/src/engine/generated \
         -H -E -x c++ "$h" -o /dev/null 2>&1 | grep -qi "nlohmann"; then
        echo "JSON LEAK: $h" >&2; exit 1
      fi
    done
    echo "ZERO_JSON_CORE_HEADERS: PASS"

    git diff --exit-code .clang-format
    find src/engine src/probes -type f \( -name "*.hpp" -o -name "*.cpp" \) -print0 \
      | xargs -0 clang-format --dry-run --Werror
  '

/root/.local/bin/ruff check --no-cache src example
```

### Gate 4 — Phase 2 物理模型 5,695 点 0-ns 一致性 + 归档图 `work-identities` + CLI 列表核验

```bash
docker run --rm --runtime runc --network none \
  -v /home/prologue:/home/prologue -w /home/prologue \
  -e PYTHONPATH=/home/prologue/src/python \
  prologue-modeling:ubuntu24.04 bash -lc '
    set -euo pipefail
    BIN=/home/prologue/build/phase6/release/src/engine/prologue
    TMP=$(mktemp -d)
    trap "rm -rf $TMP" EXIT

    # 1. CLI 子命令精确核验（10 留存 / 6 已删）
    HELP=$("$BIN" --help)
    for cmd in project action-layouts templates work-identities cost-points link-templates query-template join-observation serve serve-batch; do
      echo "$HELP" | grep -qE "^prologue ${cmd} "
    done
    ! echo "$HELP" | grep -qE "^prologue (work-costs|template-evidence|supplement-template|instantiate|execute|replay) "

    # 2. Phase 2 精确 8 组 5,695 点 cost-points 0-ns 跨语言一致性
    cp -r data/physics-probing/phase2 "$TMP/phase2"
    for name in physical-strict physical-controlled cann-valid-sparse kv-cache-write-strict \
                decode-long-decode-c1-controlled decode-long-decode-c4-controlled \
                decode-mistral7-tp2-long-decode-c4-controlled decode-qwen8-tp4-long-decode-c4-controlled; do
      policy=$([[ "$name" == *-controlled ]] && echo controlled || echo strict)
      "$BIN" cost-points "$TMP/phase2/${name}-points.json" "$TMP/phase2/ascend910b3-shared-costs.json" \
        "$TMP/phase2/${name}.json" --bindings --extrapolation "$policy"
    done
    python3 "$TMP/phase2/check_physical_parity.py"
    python3 -c "import json; d=json.load(open(\"$TMP/phase2/physical-parity.json\")); assert d[\"nanosecond_differences\"] == 0; print(\"PARITY_OK diffs=0 queries=\", sum(v[\"queries\"] for v in d[\"comparisons\"].values()))"

    # 3. 归档 Phase 3 图在 /tmp 规范化 backend 标签后验证 work-identities（生产代码零旧类名垫片）
    sed "s/sglang\.srt\.distributed\.device_communicators\.npu_communicator\.NpuCommunicator/hccl/g" \
      data/physics-probing/phase3/round2/layer2/tp2-f1-graph.json > "$TMP/tp2-graph.json"
    "$BIN" work-identities "$TMP/tp2-graph.json" "$TMP/tp2-work.json"
    test -s "$TMP/tp2-work.json"
  '
```

### Gate 5 — Python 验证单测与离线 `serve` / `action-layouts` 主线回归

```bash
docker run --rm --runtime runc --network none \
  -v /home/prologue:/home/prologue -w /home/prologue \
  -e PYTHONPATH=/home/prologue/src/python \
  prologue-modeling:ubuntu24.04 bash -lc '
    set -euo pipefail
    python3 -m unittest -v prologue.verification.tests

    # 验证 action-layouts 不再输出死 host_tails 字段且保持 identity/events 契约
    BIN=/home/prologue/build/phase6/release/src/engine/prologue
    TMP=$(mktemp -d)
    trap "rm -rf $TMP" EXIT
    "$BIN" action-layouts data/physics-probing/phase3/round2/layer2/tp2-f1-graph.json "$TMP/layouts.json"
    python3 -c "import json; d=json.load(open(\"$TMP/layouts.json\")); assert d and all(\"host_tails\" not in v and \"identity\" in v and \"events\" in v for v in d.values()); print(\"ACTION_LAYOUTS_OK scopes=\", len(d))"
  '
```

### Gate 6 — 量化瘦身与代码密度墙自动审计

```bash
python3 - <<'PY'
import re
from pathlib import Path

root = Path("/home/prologue")
files = [root / "CMakeLists.txt"] + [
    p for base in (root / "src/shared", root / "src/engine", root / "src/probes")
    for p in sorted(base.rglob("*")) if p.is_file() and "__pycache__" not in p.parts
]
is_test = lambda rel: rel.endswith("/tests.cpp") or "/tests/" in rel
tot_l = prod_l = eng_prod_l = probe_prod_l = eng_prod_th = tot_prod_th = worst_wall = 0
worst_file = ""

for p in files:
    rel = str(p.relative_to(root))
    lines = p.read_text(errors="ignore").splitlines()
    tot_l += len(lines)
    th = len(re.findall(r"\bthrow\b", "\n".join(lines))) if p.suffix in {".hpp", ".cpp"} else 0
    if not is_test(rel):
        prod_l += len(lines)
        tot_prod_th += th
        if rel.startswith("src/engine/"):
            eng_prod_l += len(lines)
            eng_prod_th += th
        elif rel.startswith("src/probes/"):
            probe_prod_l += len(lines)
    if p.suffix in {".hpp", ".cpp"}:
        cur = mw = 0
        for line in lines:
            cur = cur + 1 if line.strip() else 0
            mw = max(mw, cur)
        if mw > worst_wall:
            worst_wall, worst_file = mw, rel

print(f"files={len(files)} tot_l={tot_l} prod_l={prod_l} eng_prod_l={eng_prod_l} "
      f"probe_prod_l={probe_prod_l} eng_prod_th={eng_prod_th} tot_prod_th={tot_prod_th} "
      f"worst_wall={worst_wall} ({worst_file})")
assert len(files) <= 108, len(files)
assert tot_l <= 16500, tot_l
assert prod_l <= 14800, prod_l
assert eng_prod_l <= 12800, eng_prod_l
assert probe_prod_l <= 1550, probe_prod_l
assert eng_prod_th <= 172, eng_prod_th
assert tot_prod_th <= 180, tot_prod_th
assert worst_wall <= 35, (worst_wall, worst_file)
print("ALL PHASE 6 QUANTITATIVE BUDGETS: PASS")
PY
```
