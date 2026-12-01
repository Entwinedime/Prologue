# Stage 1 架构与工程实施方案（`planner-gemini` 独立盲规）

> **权威依据**：[`global-blueprint.md`](../../global-blueprint.md)（v2.1，§2.1–§2.2、第三章 §3.1–§3.4、§7.1、§7.4、§7.5 `L962–964`）与 [`stages/stage-01/mandate.md`](mandate.md)。  
> **红线约束**：`0 卡秒`（严禁启动任何 NPU 真机任务）；严禁触碰 `.personal/`、`docs/note.md`、`docs/windows/`、`data/`；严禁执行 `git commit`/`git push`；单一制品只保留一代公开 Schema（零双轨残留、零旧格式静默回退）。

---

## 一、架构目标与 Stage 1 核心边界总览

Stage 1 完成 Prologue 的**底层净室底座、原子因果粗图与便携本机执行链路**一次性锁步切换（Producer–Consumer Lockstep Closure），拆分为三个紧密耦合的同批交付包：

1. **包 A（Foundation Contracts & Digest）**：彻底移除 `OpenSSL::Crypto` 与 `contracts/`、`graph/` 内的 `nlohmann::json`；建立基于静态 `third_party/yyjson` 的严格编解码与借用寿命边界、自包含 C++23 RFC 6234 / FIPS 180-4 `sha256`、C++/Python 比特级一致的 **Canonical Digest v2**、结构化错误 `Result<T> = std::expected<T, Diagnostic>`、受检 `int64` 算术与同文件系统原子 `Publication`。
2. **包 B（Atomic CoarseGraph, Named ActionLayout & Ruling 1 Coarsening）**：固化 100% 原子 `GraphWork`（含受检正计数 `repeat_count >= 1`，彻底杜绝 `parts`/`parts_ns`/`secondary_coarsening`）；以具名封闭对象 `ActionLayout` + 完整三元组 `state_slot{owner_scope, state_domain, slot_name}` + `prologue.layout.v2:` `LayoutId` 取代位置多态数组；建立显式拓扑序投影流水线 `NativeObservation -> CoarseProjection -> GraphCoarsening -> CoarseGraph::validate` 与仅允许两条价格无关无损规则的固定 Protected Cuts 约简内核；执行 trace 与受控输入同步升级为 `context_def`/`context_retire`/`context_ref`；全链 C++/Python 活跃消费者同批迁清。
3. **包 C（Offline Toolchain, Portable Static ELF & Native Runner）**：将 `docker/images/modeling/Dockerfile` 重定界为离线构建与 CPU 门控工具链镜像（去 `libssl-dev`、补验证依赖、从 `docker/compose/inference.yml` 剥离第三运行时服务）；在 `prologue-modeling:ubuntu24.04` 中构建全静态 `-static` `aarch64` Release ELF（实证 0 `PT_INTERP` / 0 `DT_NEEDED` / Linux ABI `3.7.0`，在宿主机 openEuler 22.03 `glibc 2.34` 裸机直接运行通过）；全仓清除 `ModelingCommand`、`ModelingProcess`、`--modeling-image` 与 `BinarySnapshot` 物理复制，统一收归单一哈希锁定的本机 `NativeEngineRunner`，并修复全仓超时信号链为 `SIGTERM -> 5s -> SIGKILL`。

### 核心编译期隔离不变量（解决“净室重构”与“未迁移 Stage 2–5 模块共存”的唯一解）

当前 `src/engine/CMakeLists.txt:12-54` 将全部 C++ 模块打包为单一 `prologue_core` 并 `PUBLIC` 导出 `nlohmann_json::nlohmann_json`。Stage 1 必须把引擎目标重构为**四层单向依赖 DAG**：

```text
yyjson (STATIC, vendored third_party/yyjson/yyjson.c)
  ▲ (PRIVATE)
prologue_contracts (STATIC: core/contracts/*.cpp — 0 nlohmann, 0 OpenSSL)
  ▲ (PUBLIC)
prologue_graph (STATIC: core/graph/*.cpp — 0 nlohmann, 0 OpenSSL)
  ▲ (PUBLIC)
prologue_legacy_bridge (STATIC, INTERNAL transitional until Stage 5:
                        core/legacy_bridge/json_bridge.cpp, links nlohmann_json PRIVATE/PUBLIC ONLY to unmigrated layers)
  ▲ (PUBLIC)
prologue_core_legacy (STATIC: templates/, serving/, performance/ — Stage 2/3/5 逐阶段清空并删除)
  ▲ (PUBLIC)
prologue_sglang (STATIC: adapters/*)
  ▲ (PRIVATE)
prologue / prologue_local_graphs (Release EXECUTABLE, PROLOGUE_STATIC_LINK=ON -> -static)
```

- **硬编译门**：`prologue_contracts` 与 `prologue_graph` 的 CMake `target_link_libraries` 与 include 路径**完全不包含 `nlohmann_json::nlohmann_json` 与 `OpenSSL::Crypto`**。任何人在 `core/contracts/` 或 `core/graph/` 内 `#include <nlohmann/...>` 或 `<openssl/...>` 将直接导致编译失败。
- **零 `OpaqueJson` 污染**：`contracts/` 与 `graph/` 领域结构只持有强类型结构体、受检数值/字符串/向量与受登记 Profile 解码后的具名类型；未迁移的 `templates/`（Stage 2）、`serving/`/`tools/`（Stage 3）、`performance/`（Stage 5）仅在自身 TU 内通过 `core/legacy_bridge/json_bridge.hpp` 与净室具名对象转换。
- **立刻受益**：`legacy_bridge` 内部的 `legacy_read_json` / `legacy_parse_json` 统一经由 `contracts::JsonDocument` 解析，使未迁移模块在 Stage 1 即自动获得重复键、嵌入 NUL、非法 UTF-8 与越界整数的严格拦截。

---

## 二、精确文件增删改清单（Lockstep Manifest）

### 2.1 构建系统与 C++23 净室核心（`CMakeLists.txt`、`contracts/`、`graph/`）

| 操作 | 文件路径 | 核心职责与改动要点 |
|---|---|---|
| 修改 | `CMakeLists.txt` | 增加 `option(PROLOGUE_STATIC_LINK "Build portable static Release executables" ON)`、`option(PROLOGUE_BUILD_TESTS "Build deterministic CTest suites" ON)`、`include(CTest)`，挂接 `tests/cpp` 与 `tests/python` 确定性 CTest 注册 |
| 修改 | `src/engine/CMakeLists.txt` | **删除 `find_package(OpenSSL)`（`L2`）与 `OpenSSL::Crypto`（`L53`）**；拆分为 `prologue_contracts`、`prologue_graph`、`prologue_legacy_bridge`、`prologue_core`（仅承载未迁移模块）、`prologue_sglang`、`prologue`、`prologue_local_graphs`；对 `PROLOGUE_STATIC_LINK=ON` 的 Release 可执行文件施加 `-static -pthread`；全部 target 保持 `-Wall -Wextra -Wpedantic -Wconversion -Wshadow` 零警告（Release 附 `-Werror` 门控选项 `PROLOGUE_WERROR`） |
| 新增 | `src/engine/core/contracts/diagnostic.hpp` | 封闭 `ErrorCode` 枚举（14 项基础码）、`Diagnostic{code, pointer, detail}`、`Result<T> = std::expected<T, Diagnostic>`、RFC 6901 `JsonPointer` 拼接工具 |
| 新增 | `src/engine/core/contracts/checked_math.hpp` | 受检 `int64_t` 算术：`checked_add`、`checked_sub`、`checked_mul`、`checked_neg`、`checked_floor_div`、`checked_mod`、`checked_nonnegative`、`checked_positive`、`checked_time_advance`（全部返回 `Result<std::int64_t>`，溢出返回 `ErrorCode::Overflow`） |
| 新增 | `src/engine/core/contracts/sha256.hpp`<br>`src/engine/core/contracts/sha256.cpp` | 自包含 C++23 RFC 6234 / FIPS 180-4 `Sha256Hasher`（支持 `update(span<const byte>)` 分块增量、`finalize() -> array<uint8_t, 32>`）、`sha256_hex(string_view)`、`sha256_file(path)` |
| 新增 | `src/engine/core/contracts/json_codec.hpp`<br>`src/engine/core/contracts/json_codec.cpp` | `JsonDocument`（RAII `yyjson_doc*`）、`JsonView`（严格只借用非拥有游标，禁跨文档/异步存储）、`JsonWriter`（有界流式写入与封闭对象输出）；以 `YYJSON_READ_NUMBER_AS_RAW` 解析，逐对象按解码后无符号 UTF-8 字节序查重、拒嵌入 NUL / 孤 surrogate / 坏 UTF-8 / 尾随垃圾 / 超深（默认深度上限 128）/ 未知键 / 整数越界 / 浮点溢出及非零下溢 |
| 新增 | `src/engine/core/contracts/canonical_digest.hpp`<br>`src/engine/core/contracts/canonical_digest.cpp` | 11 项注册域枚举 `DigestDomain`、`canonical_utf8(JsonView)`、`canonical_double(double)`（规则 2–4 精确实现）、`canonical_digest(DigestDomain, JsonView)`、`canonical_digest_preencoded(DigestDomain, string_view)`、受控 `ReleaseBundle` 七字段摘要辅助 |
| 新增 | `src/engine/core/contracts/publication.hpp`<br>`src/engine/core/contracts/publication.cpp` | 同文件系统 `Publication`：校验同 `st_dev`、同目录 `.tmp.<pid>.<seq>` 独占写入、全写校验摘要、`::fsync(fd)`、原子不覆盖 `link`/`renameat2`（同内容摘要幂等返回成功，异内容报 `ErrorCode::Conflict`）、`::fsync(parent_dir_fd)` |
| 修改 | `src/engine/core/contracts/json_io.hpp`<br>`src/engine/core/contracts/json_io.cpp` | 降为纯转发伞头（导出 `json_codec.hpp`、`sha256.hpp`、`canonical_digest.hpp`、`publication.hpp`）或直接清空旧 `nlohmann` 声明（`materialize`/`read_json`/`parse_json` 迁入 `legacy_bridge`），**彻底移除 `#include <nlohmann/json_fwd.hpp>` 与 `<openssl/sha.h>`** |
| 修改 | `src/engine/core/contracts/context_values.hpp`<br>新增 `src/engine/core/contracts/context_values.cpp` | 清空 `nlohmann`；重构为有界 `ContextTable`（支持 `declare(ContextDef)`、`retire(generation)`、`resolve(id)`、`encode_frame`、`decode_frame`、`matches_frame`），严格执行 `context_def{id, generation, value}` / `context_retire{generation}` / `{"context_ref": id}`，拒绝未定义/重定义/失效引用及旧裸整数格式 |
| 修改 | `src/engine/core/contracts/expression.hpp`<br>`src/engine/core/contracts/expression.cpp` | 清空 `nlohmann`；`Expression::read(JsonView) -> Result<Expression>`、`read_parameters(JsonView) -> Result<Parameters>`、`Expression::write(JsonWriter&, const map<string, Expression>&)`；内部算术全部委托 `checked_math.hpp` 返回 `Result<std::int64_t>` |
| 修改 | `src/engine/core/contracts/serving.hpp`<br>`src/engine/core/contracts/serving.cpp` | 清空 `nlohmann`；**将依赖 `nlohmann::json` 的 `ServingAction`（`L52–61`）迁出至 `core/serving/action.hpp`**；`Request::read(JsonView) -> Result<vector<Request>>`、`ServingSettings::create(...) -> Result<ServingSettings>`、保留 `control_clock_epoch_ns` 与 `TaskIdentity` |
| 修改 | `src/engine/core/graph/types.hpp`<br>`src/engine/core/graph/types.cpp` | 清空 `nlohmann`；定义封闭具名结构 `CaptureEnvironment`（含受登记 Profile 解码）、`WorkMember`、`OperandBinding`、`PhysicalGeometry`、`WorkDeclaration`、`ScopeBinding`、`PackedSlice`、`PackedRows`、`PrimitiveSignature`、`PhysicalWorkDescriptor`、`CopyDescriptor`、`ScopeInfo`、`Resource`、`TensorRule`、`TensorCopy`、`TensorObservation`、`CommunicationGroup`；全改为 `read(JsonView) -> Result<T>` 与 `write(JsonWriter&)` |
| 修改 | `src/engine/core/graph/state.hpp`<br>`src/engine/core/graph/state.cpp` | 清空 `nlohmann`；定义规范三元组 `StateSlotRef{owner_scope, state_domain, slot_name}` 与 `StateSlotDecl{ref, value_type, aliases, permissions}`；`TokenRangeRule::evaluate(span<const WorkMember>) -> Result<vector<TokenRegion>>`、`RowPacking::bind(...) -> Result<vector<PackedSlice>>`、`KvSlice`/`KvAccess`/`SlotAccess` 全部使用 `checked_math` + `Result<T>` |
| 修改 | `src/engine/core/graph/observation.hpp`<br>`src/engine/core/graph/observation.cpp` | 清空 `nlohmann`；`NativeObservation::read(JsonView) -> Result<NativeObservation>`；在 `NativeSpan` 上承载可选显式结构/ABI 释放证书 `CoarseningCertificate`（`release_group_id` / `contiguous_handoff_id`）及 `PrimitiveSignature` 决定因子 |
| 新增 | `src/engine/core/graph/action_layout.hpp`<br>`src/engine/core/graph/action_layout.cpp` | 实现 §3.3 具名封闭 `ActionLayout`（含 `state_slots` 三元组校验、跨 scope 别名与权限检查、无隐式按名补全、确定性排序、`prologue.layout.v2:` `LayoutId` 计算）、`NamedHostTail`、`ActionLayout::read(JsonView) -> Result<ActionLayout>` 与 `write(JsonWriter&)` |
| 新增 | `src/engine/core/graph/coarsening.hpp`<br>`src/engine/core/graph/coarsening.cpp` | 实现 §3.4 Ruling 1 无损粗化内核：显式语义键 Kahn 拓扑排序、串行 lane 唯一链恢复、固定 Protected Cuts `P` 计算、极大连续候选段划分、仅 2 条价格无关无损规则（含 F04/F05/零成本 `Order` 空隙/同 `WorkPoint` `checked_add(repeat_count)` 守恒检查）与 `ProjectionEvidence` 同步压缩 |
| 修改 | `src/engine/core/graph/dependency_order.hpp` | 升级提供 `semantic_dependency_order(successors, key_fn)`（小顶堆按稳定语义键出队，不依赖数组次序或 `EventId` 大小）+ 环路诊断支持 |
| 修改 | `src/engine/core/graph/graph.hpp`<br>`src/engine/core/graph/graph.cpp` | 清空 `nlohmann`；`GraphWork` 固化 100% 原子字段并新增受检 `std::int64_t repeat_count = 1` 与 `PhysicalWorkDescriptor physical_work`；`CoarseGraph::read(JsonView) -> Result<CoarseGraph>`、`write(JsonWriter&, include_env, const ProjectionEvidence*)`、`validate() -> Result<void>`、`action_layout() -> Result<ActionLayoutResult>`、`action_host_tails() -> vector<NamedHostTail>` |
| 修改 | `src/engine/core/graph/projection.hpp`<br>`src/engine/core/graph/projection.cpp` | 清空 `nlohmann`；实现稳定流水线 `NativeObservation -> CoarseProjection -> GraphCoarsening -> CoarseGraph::validate`；将 `ProjectionEvidence` 具型化为 `{clock, window_begin_ns, window_end_ns, events, work_spans}`（其中每项 `WorkProvenance{spans, coarsening_rule, repeat_count}` 与 `graph.work` 1:1 对齐） |

### 2.2 C++23 过渡桥与未迁移下游同批适配（保证 0 编译错误、0 运行时断链）

| 操作 | 文件路径 | 核心职责与改动要点 |
|---|---|---|
| 新增 | `src/engine/core/legacy_bridge/json_bridge.hpp`<br>`src/engine/core/legacy_bridge/json_bridge.cpp` | 仅限未迁移 Stage 2–5 TU 私有包含的薄转换层：`legacy_read_json(path)` / `legacy_parse_json(sv)`（经 `JsonDocument` 严格解析后桥接）、`to_json_view(const nlohmann::json&)`、`to_nlohmann(const Expression/CoarseGraph/ActionLayout/ScopeInfo/WorkDeclaration/CaptureEnvironment&)`、`legacy_publication_write`、`legacy_canonical_digest(DigestDomain, const nlohmann::json&)` |
| 新增 | `src/engine/core/serving/action.hpp` | 承接从 `core/contracts/serving.hpp` 迁出的 `ServingAction`（Stage 3 彻底净室化时删除） |
| 修改 | `src/engine/core/serving/execution_inputs.{hpp,cpp}` | 切换至 `context_defs` + `{"context_ref": id}` 与具名 `ActionLayout`（匹配 `layout_id` + 校验命名 `work`/`events`/`state_slots`）+ 具名 `NamedHostTail` |
| 修改 | `src/engine/core/serving/service_times.{hpp,cpp}` | `ServiceCosts` 改为持有 `JsonDocument`（替代旧 `JsonFile`）；`given_` 路径对 `work.repeat_count` 执行 `checked_mul` |
| 修改 | `src/engine/core/serving/execution/timeline.cpp` & `timing.cpp` | `timeline.cpp:39-41` 接入 `checked_math.hpp`（覆盖负值/下溢/上溢），验证 `repeat_count >= 1` |
| 修改 | `src/engine/core/serving/{controller/*,resources/*,session.cpp,control.hpp,action_graphs.hpp}` | 仅更新头文件 include（`core/serving/action.hpp` + `core/legacy_bridge/json_bridge.hpp`）与 `ScopeInfo`/`CoarseGraph` 具名访问器 |
| 修改 | `src/engine/core/performance/{work_costs.{hpp,cpp},work_features.{hpp,cpp},service_model.cpp}` | **`work_costs.cpp:219-239` 关键修复**：对定价结果执行 `checked_mul(work.repeat_count, *cost.service_ns)`，溢出返回结构化 `overflow` 错误（满足 §3.4 `repeat_count=2 * INT64_MAX` 向量）；更新 `JsonView` 与 `ScopeInfo` 访问器 |
| 修改 | `src/engine/core/templates/{library.{hpp,cpp},entries.cpp,production.cpp,instance.cpp,selection.cpp,supplement.cpp,local.cpp,validation.cpp,bindings.cpp,interface.cpp}` | **`supplement.cpp:46` 关键修复**：`body_key()` 改用 `canonical_digest(DigestDomain::Template, ...)`；`entries.cpp:129` 与 `instance.cpp` 传递 `repeat_count` 与 `physical_work`；所有 `JsonFile`/`JsonValue`/`ScopeInfo`/`CoarseGraph` 接入具名 API 与私有桥接 |
| 修改 | `src/engine/adapters/sglang/{templates,workers,actions,serving}.cpp` & `adapters/registry.{hpp,cpp}` | 经 `legacy_bridge` 适配 `CaptureEnvironment` / `WorkDeclaration` / `ScopeBinding` / `ServingAction` |
| 修改 | `src/engine/tools/{commands.cpp,execution_trace.{hpp,cpp},serving.cpp,local_graphs.cpp}` | **`serving.cpp:122` 关键修复**：模板定义校验改用 `canonical_digest(DigestDomain::Template, ...)` 对齐 Python `release.py`；`execution_trace.cpp` 改发 `context_def{id, generation, value}`、`context_retire` 与 `{"context_ref": id}`；`commands.cpp:201-218` (`action-layouts`) 输出新具名 `ActionLayout` + `event_origins` + `NamedHostTail`；`project` 经 `JsonWriter` 直写无 `nlohmann` 往返 |

### 2.3 Python 侧同批迁移清单（包 A + 包 B + 包 C 零漏网消费者）

| 类别 | 操作 | 文件路径 | 核心改动 |
|---|---|---|---|
| **包 A** | 修改 | `src/python/prologue/common/io.py` | 严格 `read_json`/`read_jsonl`（显式 `parse_int`/`parse_float`/`object_pairs_hook` 拦截重复键、嵌入 NUL、孤 surrogate、越界 `i64`、浮点溢出/非零下溢、NaN/Inf）；新增 `DigestDomain`（全部 11 域）、`canonical_utf8(value)`、`canonical_digest(domain, value)`、`content_id(value, *, domain=...)`（零无域兼容）、`file_sha256(path)`、`write_json` 补 `fsync(file)` + `fsync(parent)` + 冲突/幂等语义 |
| **包 A** | 修改 | `src/python/prologue/host/libraries/{release.py,templates.py,increment.py}`<br>`src/python/prologue/host/acquisition/{rules.py,replenishment.py}`<br>`src/python/prologue/host/workflow/prediction.py`<br>`src/python/prologue/integrations/frameworks/sglang/acquisition/sampling.py`<br>`src/python/prologue/verification/{autonomous/seal.py,core/source_cache.py,core/source.py}` | 全仓 `content_id(...)` 调用点同批切为显式 `DigestDomain`（模板定义用 `DigestDomain.TEMPLATE`，Release 预映像用 `DigestDomain.RELEASE`，Manifest 用 `DigestDomain.MANIFEST`，通用内容键用 `DigestDomain.SHARED`） |
| **包 B** | 修改 | `src/python/prologue/verification/engine.py` | 重写 `TraceReader`（`L81–89`）与 `ContextValues`（`L116–162`）：仅接受 `context_def{id, generation, value}`、`context_retire{generation}` 与 `{"context_ref": id}`，拒绝未定义/重定义/失效引用及旧 `context_value`/裸整数 |
| **包 B** | 修改 | `src/python/prologue/verification/structure/{execution_inputs.py,consumed_inputs.py,invocations.py,compare_actions.py,local_graphs.py,trace_events.py}` | `execution_inputs.py` 切为具名 `ActionLayout`（读 `layout["layout"]["work"]` 具名字段与 `layout["event_origins"]`、按 `layout_id` 索引、写 `"context_defs"` 替换 `"context_values"`）；`consumed_inputs.py` 与 `graph_contents.py` 适配 `NamedHostTail` 与 `repeat_count` |
| **包 B** | 修改 | `src/python/prologue/verification/core/{graph_contents.py,action_order.py,action_identity.py,actions.py,source.py,native_case.py}` | `source.py:71,185-195` 适配 `ProjectionEvidence.work_spans` 新 `WorkProvenance` 结构并独立校验 Protected Cuts、F04/F05 与 `repeat_count`；`graph_contents.py:213-233,345-352` 适配 `NamedHostTail` 与 `item["repeat_count"]`；`common/cost.py` 保留对 `repeat_count` 的原子校验 |
| **包 B** | 修改 | `src/python/prologue/verification/fixed/fixed_context.py` | 校验 `work["repeat_count"]` 与 `work_spans` 新结构兼容活跃固定图路径（Stage 4 再删除固定图） |
| **包 C** | 新增 | `src/python/prologue/host/runtime/engine.py` | 唯一哈希锁定的本机二进制 Runner：`NativeEngineRunner`（一次性 SHA-256 锁定、执行前校验、`subprocess.Popen` 直调 ELF、优雅 `SIGTERM -> 5s -> SIGKILL` 超时、输出 `engine_binary_digest`） |
| **包 C** | 修改 | `src/python/prologue/host/runtime/{docker.py,workspace.py,limits.py}` | `docker.py` 删除 `ModelingCommand`（`L42–77`）与 `ModelingProcess`（`L80–96`）；`workspace.py` 删除 `BinarySnapshot`（`L31–44`）；`limits.py` 将 `run()` / `wait()` 升级为优雅 `SIGTERM -> 5s -> SIGKILL` 且确保父 deadline 晚于软超时 + 5s + 刷盘缓冲 |
| **包 C** | 修改 | `src/python/prologue/host/cli/arguments.py`<br>`src/python/prologue/host/cli/cli.py`<br>新增 `src/python/prologue/host/cli/commands/self_check.py`<br>修改 `src/python/prologue/host/cli/commands/{verify.py,cost.py,library.py}` | 删除 `--modeling-image`（`arguments.py:31`）；注册 `self-check` 命令域；全量切换为 `NativeEngineRunner` |
| **包 C** | 修改 | `src/python/prologue/host/acquisition/{options.py,production.py,costs.py,fitting.py,replenishment.py,capture.py}`<br>`src/python/prologue/host/workflow/{options.py,exploration.py,prediction.py}`<br>`src/python/prologue/integrations/frameworks/sglang/acquisition/contracts.py` | 清除全部 7 处 `modeling_image` 字段与 3 处 `BinarySnapshot.copy_to` 物理复制；`production.py:95` 将 `inputs/templates.json` 改为真实宿主机路径并让 `project`/`templates`/`work-identities`/`link-templates` 全部走 `NativeEngineRunner`；`prediction.py` 移除 `modeling` 容器分支、统一本机核心直连 `control.sock`，所有剩余容器超时改 `--kill-after=5s --signal=TERM` |
| **包 C** | 修改 | `src/python/prologue/verification/{autonomous/autonomous.py,structure/structure.py,core/envelope.py,fixed/fixed_graph.py}` | 全部切为 `NativeEngineRunner`；`fixed_graph.py:333` 记录 `engine_binary_digest` 取代 `modeling_image` |
| **包 C** | 修改 | `docker/images/modeling/Dockerfile`<br>`docker/compose/inference.yml`<br>`example/coarse_graph/{run.py,benchmark_stage2.py,benchmark_speedup.py,matrix.py,holdout.py}`<br>`docs/design/development.md`、`README.md` | Dockerfile 去 `libssl-dev`、加离线 Python 验证依赖；Compose 删除 `modeling` 运行服务（`L60–73`）；示例与文档清除全部 `--modeling-image` / `docker compose ... modeling` |

### 2.4 Stage 1 确定性测试与夹具清单

| 操作 | 文件路径 | 核心职责 |
|---|---|---|
| 新增 | `tests/fixtures/stage1/cpu-native-fixture.json` | 最小自包含 CPU 原生观测夹具（覆盖 thread + stream + copy + state access + 有效释放证书，供 CTest 与 openEuler 22.03 裸机 smoke 共用） |
| 新增 | `tests/cpp/CMakeLists.txt`<br>`tests/cpp/test_stage1_codec_digest.cpp`<br>`tests/cpp/test_stage1_graph_coarsening.cpp` | 原生 C++23 测试可执行文件，直链 `prologue_contracts` 与 `prologue_graph`（零 `nlohmann` 验证！） |
| 新增 | `tests/python/test_stage1_codec_digest.py`<br>`tests/python/test_stage1_graph_trace.py`<br>`tests/python/test_stage1_native_runner.py` | Python 独立预言机与跨语言真实文件/CLI 往返验收（驱动 CTest 的 `stage1_codec_digest`、`stage1_graph_trace`、`stage1_native_runner`） |

---

## 三、包 A 详细设计：C++23 `contracts/` 签名、严格 Codec、SHA-256 与 Canonical Digest v2

### 3.1 `Diagnostic` 与 `Result<T>`（`core/contracts/diagnostic.hpp`）

```cpp
#pragma once
#include <expected>
#include <string>
#include <string_view>

namespace prologue {

enum class ErrorCode {
    InvalidSchema,
    InvalidReference,
    UnsupportedVersion,
    UnsupportedAbi,
    Overflow,
    Cycle,
    Io,
    Conflict,
    TemplateGap,
    CostGap,
    OutsideSampleRanges,
    IncompleteEvidence,
    Cancelled,
    Stalled,
};

std::string_view error_code_name(ErrorCode code) noexcept;
std::expected<ErrorCode, Diagnostic> parse_error_code(std::string_view name);

struct Diagnostic {
    ErrorCode code;
    std::string pointer; // RFC 6901 JSON Pointer; root is ""
    std::string detail;

    bool operator==(const Diagnostic &) const = default;
    std::string format() const;
};

template <class T>
using Result = std::expected<T, Diagnostic>;

// RFC 6901 escaping: '~' -> "~0", '/' -> "~1"
std::string append_pointer(std::string_view base, std::string_view segment);
std::string append_pointer_index(std::string_view base, std::size_t index);

} // namespace prologue
```

- **异常防泄漏规则**：`contracts/` 与 `graph/` 全部公开入口返回 `Result<T>`，不在边界抛出 C++ 异常；仅在最外层 CLI（`tools/main.cpp`）或过渡期未迁移 `legacy_bridge` 内将 `Diagnostic` 转为错误输出或诊断 JSON 对象 `{code, pointer, detail}`，绝不允许失败对象进入领域容器或修改已有状态。

### 3.2 受检 `int64_t` 时间与计数算术（`core/contracts/checked_math.hpp`）

```cpp
namespace prologue {

Result<std::int64_t> checked_add(std::int64_t a, std::int64_t b, std::string_view pointer = "") noexcept;
Result<std::int64_t> checked_sub(std::int64_t a, std::int64_t b, std::string_view pointer = "") noexcept;
Result<std::int64_t> checked_mul(std::int64_t a, std::int64_t b, std::string_view pointer = "") noexcept;
Result<std::int64_t> checked_neg(std::int64_t a, std::string_view pointer = "") noexcept;
Result<std::int64_t> checked_floor_div(std::int64_t num, std::int64_t den, std::string_view pointer = "") noexcept;
Result<std::int64_t> checked_mod(std::int64_t num, std::int64_t den, std::string_view pointer = "") noexcept;
Result<std::int64_t> require_nonnegative(std::int64_t v, std::string_view pointer = "") noexcept;
Result<std::int64_t> require_positive(std::int64_t v, std::string_view pointer = "") noexcept;
// 时间线推进专用：检验 release >= 0, duration >= 0, now >= 0 且 max(now, release) + duration <= INT64_MAX
Result<std::int64_t> checked_finish_time(std::int64_t current_ns, std::int64_t release_ns,
                                         std::int64_t service_ns, std::string_view pointer = "") noexcept;

} // namespace prologue
```

- 实现全部使用 `__builtin_add_overflow` / `__builtin_sub_overflow` / `__builtin_mul_overflow`（GCC 13 / Clang 原生支持，零 UB）；`checked_floor_div` 与 `checked_mod` 严格检查 `den == 0 || (num == INT64_MIN && den == -1)` 返回 `ErrorCode::Overflow` / `ErrorCode::InvalidSchema`；`checked_neg(INT64_MIN)` 返回 `ErrorCode::Overflow`。

### 3.3 自包含 C++23 SHA-256（`core/contracts/sha256.{hpp,cpp}`）

```cpp
namespace prologue {

class Sha256Hasher {
public:
    Sha256Hasher() noexcept;
    void update(std::span<const std::byte> chunk) noexcept;
    void update(std::string_view text) noexcept;
    std::array<std::uint8_t, 32> finalize() noexcept;
    std::string finalize_hex();

private:
    void compress(const std::uint8_t block[64]) noexcept;
    std::array<std::uint32_t, 8> state_;
    std::array<std::uint8_t, 64> buffer_{};
    std::uint64_t total_bits_ = 0; // 或 total_bytes_ 并在 finalize 做 bit-len 64-bit 大端编码
    std::size_t buffered_ = 0;
};

std::array<std::uint8_t, 32> sha256_bytes(std::string_view data) noexcept;
std::string sha256_hex(std::string_view data);
Result<std::string> sha256_file(const std::filesystem::path & path);

} // namespace prologue
```

- 严格遵循 FIPS 180-4 / RFC 6234 初始哈希值 `H0..H7`、64 轮常量 `K[0..63]`、大端 32 位字读取、`0x80` 填充与 64 位比特长度尾块（支持任意流式切块，包括 55/56/63/64 字节边界块与百万 `'a'`）。
- **彻底删除 `src/engine/CMakeLists.txt:2` 的 `find_package(OpenSSL)` 与 `L53` 的 `OpenSSL::Crypto`**。

### 3.4 严格 `yyjson` Codec 与借用寿命契约（`core/contracts/json_codec.{hpp,cpp}`）

#### 类型签名与所有权模型

```cpp
namespace prologue {

struct JsonParseLimits {
    std::size_t max_depth = 128;
    std::size_t max_bytes = 256ULL * 1024ULL * 1024ULL;
};

class JsonDocument;
class JsonView;

// 只借用视图：仅在所属 JsonDocument 存活期间有效。
// 禁止存入领域容器、异步队列、全局缓存或从函数逃逸；领域对象在构造返回前必须拷贝所需字节。
class JsonView {
public:
    enum class Kind { Null, Bool, Int64, Float64, String, Array, Object };

    Kind kind() const noexcept;
    bool is_null() const noexcept;
    bool is_bool() const noexcept;
    bool is_number() const noexcept;
    bool is_string() const noexcept;
    bool is_array() const noexcept;
    bool is_object() const noexcept;

    Result<bool> as_bool(std::string_view ptr = "") const noexcept;
    Result<std::int64_t> as_i64(std::string_view ptr = "") const noexcept;
    Result<double> as_f64(std::string_view ptr = "") const noexcept;
    // 返回指向 yyjson 缓冲区的非拥有切片（已保证合法 UTF-8、无嵌入 NUL）
    Result<std::string_view> as_str(std::string_view ptr = "") const noexcept;
    // 返回原始数字 token（因为启用 YYJSON_READ_NUMBER_AS_RAW）
    Result<std::string_view> raw_number(std::string_view ptr = "") const noexcept;

    std::size_t size() const noexcept;
    bool contains(std::string_view key) const noexcept;
    Result<JsonView> at(std::string_view key, std::string_view parent_ptr = "") const noexcept;
    Result<JsonView> at(std::size_t index, std::string_view parent_ptr = "") const noexcept;
    std::optional<JsonView> find(std::string_view key) const noexcept;

    // 封闭对象校验：出现未在 allowed 中的键即刻返回 ErrorCode::InvalidSchema + 精确 RFC 6901 pointer
    Result<void> reject_unknown_keys(std::span<const std::string_view> allowed,
                                     std::string_view obj_ptr = "") const;

    // 迭代接口（回调接收借用切片与子视图，避免外泄裸 yyjson_val*）
    Result<void> for_each_array(std::string_view arr_ptr,
                                const std::function<Result<void>(std::size_t, JsonView, std::string_view)> & fn) const;
    Result<void> for_each_object(std::string_view obj_ptr,
                                 const std::function<Result<void>(std::string_view, JsonView, std::string_view)> & fn) const;

private:
    friend class JsonDocument;
    friend class JsonWriter;
    explicit JsonView(const void * raw_val, const JsonDocument * owner) noexcept;
    const void * val_ = nullptr; // const yyjson_val*，绝不在头文件中暴露 <yyjson.h>
    const JsonDocument * owner_ = nullptr;
};

class JsonDocument {
public:
    static Result<JsonDocument> parse(std::string_view utf8_bytes, JsonParseLimits limits = {});
    static Result<JsonDocument> read_file(const std::filesystem::path & path, JsonParseLimits limits = {});

    JsonDocument(JsonDocument &&) noexcept;
    JsonDocument & operator=(JsonDocument &&) noexcept;
    JsonDocument(const JsonDocument &) = delete;
    JsonDocument & operator=(const JsonDocument &) = delete;
    ~JsonDocument();

    // 仅允许左值调用，防止 JsonDocument::parse(...)->root() 产生悬垂 JsonView（SI-01 编译期防御！）
    JsonView root() const & noexcept;
    JsonView root() const && = delete;

private:
    struct Deleter { void operator()(void * doc) const noexcept; };
    std::unique_ptr<void, Deleter> doc_;
};

// 严格流式有界 JSON 写出器（不构建中间 DOM；直接写入 UTF-8 规范转义字节）
class JsonWriter {
public:
    explicit JsonWriter(std::string & out);
    void write_null();
    void write_bool(bool v);
    void write_i64(std::int64_t v);
    Result<void> write_f64(double v, std::string_view ptr = ""); // 走 Canonical Digest v2 规则 2–4
    Result<void> write_string(std::string_view utf8, std::string_view ptr = ""); // 校验 UTF-8 + 拒 NUL + 短转义
    void begin_array();
    void end_array();
    void begin_object();
    void key(std::string_view utf8_key); // 封闭写入辅助；规范写出按字节序排列键
    void end_object();
    Result<void> write_canonical(JsonView view, std::string_view ptr = "");
    // ...
};

} // namespace prologue
```

#### 严格解析验证流水线（`JsonDocument::parse` 内在返回前一次性完成，杜绝“边读边漏”）

1. **前置检查**：输入字节长度 `<= limits.max_bytes`；执行严格 UTF-8 有效性扫描（拒绝过长编码、UTF-16 代理码位 `U+D800–U+DFFF`、超 `U+10FFFF` 码位与原始 `0x00` NUL 字节）。
2. **`yyjson` 解析**：使用 `YYJSON_READ_NUMBER_AS_RAW`（**不开启** `ALLOW_TRAILING_COMMAS` / `ALLOW_COMMENTS` / `ALLOW_INF_AND_NAN` / `ALLOW_INVALID_UNICODE` / `STOP_WHEN_DONE`），从而由 `yyjson` 原生拒绝尾随垃圾、注释、尾逗号、NaN/Inf、非法转义与孤立 surrogate `"\ud800"`。
3. **一次性全树深度优先审计（遍历一次，覆盖整棵文档）**：
   - **深度检查**：超过 `limits.max_depth` 返回 `ErrorCode::InvalidSchema`。
   - **字符串与对象键审计**：对每个解码后的字符串/键检查：
     - 字节串中是否含 `'\0'`（拦截 `"\u0000"` 嵌入 NUL！）；
     - 再次验证合法 UTF-8 标量序列（防任何未拦截的孤立 surrogate）。
   - **逐对象严格去重（独立于 `NUMBER_AS_RAW`）**：收集当前对象所有解码后键 `std::string_view`，按无符号字节序（`std::lexicographical_compare` on `unsigned char`）排序并检查 `adjacent_find`；一旦命中重复（含字面与转义同键如 `{"é":1,"\u00e9":2}`），立即返回 `Diagnostic{ErrorCode::InvalidSchema, ptr, "duplicate object key"}`。
   - **严格数值语法与范围审计（针对 `yyjson_is_raw(val)`）**：
     - 验证 RFC 8259 严格数字文法：`^-?(0|[1-9][0-9]*)(\.[0-9]+)?([eE][+-]?[0-9]+)?$`；
     - **纯整数 token**（无 `.` 且无 `e`/`E`）：用 `std::from_chars(..., std::int64_t&)` 精确解析；若超 `[-2^63, 2^63-1]`（如 `9223372036854775808`），立即返回 `ErrorCode::InvalidSchema`（绝不静默退化为 `double`！）；
     - **含小数点或指数的浮点 token**：用 `std::from_chars(..., double&)`（binary64 round-to-nearest ties-to-even）解析：
       - 若返回 `std::errc::result_out_of_range` 或 `!std::isfinite(d)`（如 `1e309`）-> 拒绝 `ErrorCode::InvalidSchema`；
       - 若 `d == 0.0` 但原始 token 的尾数部分含任意非零数字 `[1-9]`（如 `1e-999`）-> **非零浮点下溢至零**，拒绝 `ErrorCode::InvalidSchema`！（注：`0e-999` / `-0.0e-999` 尾数全零，数学上恒为 `0`，允许并规范化为 `0`。）
4. **悬垂借用编译期 + 运行期双防线（`SI-01`）**：
   - `JsonDocument::root() const && = delete;` 在编译期封杀 `JsonDocument::parse(s)->root()` 等临时对象悬垂借用；
   - `JsonView` 不可默认构造或脱离 `JsonDocument` 持久保存；领域结构解析函数一律把 `string_view` 复制为自有 `std::string` 后再提交。

### 3.5 Canonical Digest v2 精确算法（C++ ↔ Python 比特级同构）

1. **固定 11 项注册域前缀（无额外 NUL，严格以 `:` 结尾）**：
   - `prologue.template.v2:`
   - `prologue.template-frame.v2:`
   - `prologue.interface.v2:`
   - `prologue.layout.v2:`
   - `prologue.action.v2:`
   - `prologue.primitive.v2:`
   - `prologue.work.v2:`
   - `prologue.manifest.v2:`
   - `prologue.release.v2:`
   - `prologue.build-step.v2:`
   - `prologue.shared.v2:`
2. **数值规范化（严格按 §3.2 规则 2→3→4 顺序执行，零浮点-整数边界 UB）**：
   - **Step A（原生 `int64` token）**：直接用 `std::to_chars` 输出无前导零最短十进制（C++）/ `str(v)`（Python，先检 `-2^63 <= v <= 2^63-1` 且 `type(v) is int` 排除 `bool`）。
   - **Step B（有限 `binary64` 的精确 `int64` 归约）**：
     ```cpp
     constexpr double kI64MinExact = -9223372036854775808.0; // -0x1p63，精确可表示
     constexpr double kI64MaxExcl  =  9223372036854775808.0; // +0x1p63，精确可表示
     if (x >= kI64MinExact && x < kI64MaxExcl && std::trunc(x) == x) {
         // 覆盖 -0.0 -> 0、1.0 -> 1、1e16 -> 10000000000000000、-9.223372036854776e18 -> -9223372036854775808
         // 严禁将 INT64_MAX 转为 double 再比较（double(INT64_MAX) == +0x1p63 会误把 +9.223372036854776e18 判进范围！）
         return format_i64(static_cast<std::int64_t>(x));
     }
     ```
     Python 侧等价判定：`if math.isfinite(x) and x.is_integer(): iv = int(x); if -(1 << 63) <= iv < (1 << 63): return str(iv)`（Python `int(float)` 对精确整数无损，天然规避 `double(INT64_MAX)` 陷阱）。
   - **Step C（其余非整数或超 `[-2^63, 2^63)` 有限 `binary64`）**：
     - 独立处理负号 `sign = (x < 0)`（零已在 Step B 统一为 `0`），取 `ax = std::abs(x)`；
     - 用 `std::to_chars(buf, buf+64, ax, std::chars_format::scientific)`（GCC 13 Ryu 最短往返 ties-to-even）或 vendored `yyjson` Schubfach（`yyjson.c:7369`），在 Python 用 `repr(ax)`（David Gay `dtoa` 最短往返 ties-to-even），拆解为规范十进制对 `(digits_C, exp10_e)`：其中 `digits_C` 无前导零、无尾随零，满足 `ax == round_binary64(digits_C * 10^e)`；
     - 设 `s = e + len(digits_C) - 1`：
       - 若 `-4 <= s < 16`：按小数点位置 `p = len(digits_C) + e` 展开（`p <= 0` -> `"0." + (-p)*'0' + digits_C`；`0 < p < len(digits_C)` -> `digits_C[:p] + "." + digits_C[p:]`；`p >= len(digits_C)` -> `digits_C + (p - len(digits_C))*'0'`，无多余尾随零）；
       - 否则（`s < -4` 或 `s >= 16`）：输出 `digits_C[0]` + (若 `len(digits_C) > 1` 则 `"." + digits_C[1:]`) + `"e"` + (若 `s < 0` 则 `"-"`，**无 `+` 号、无前导零**) + `str(abs(s))`。
3. **字符串与键规范化**：解码后合法 Unicode 标量按原 UTF-8 字节输出（无 NFC/NFD 归一化）；仅转义 `\"`、`\\`、`\b`、`\t`、`\n`、`\f`、`\r` 及其他 `U+0000–U+001F` 小写 `\u00xx`（注意输入边界已拒绝 `U+0000`）；对象键按无符号 UTF-8 字节字典序排序（C++ 比较 `unsigned char`，Python 直接比较 `str.encode("utf-8")` 或等效码位序）。
4. **跨语言锁步同步**：
   - `src/python/prologue/common/io.py:30` `content_id(value, *, domain: DigestDomain)` 与 `canonical_digest(domain, value)` 采用上述同一算法；
   - **`src/engine/tools/serving.cpp:122`** 与 **`src/engine/core/templates/supplement.cpp:46`** 同步由旧 `sha256(body.dump(...))` 切为 `canonical_digest(DigestDomain::Template, ...)`，与 `src/python/prologue/host/libraries/release.py:60,83` 保持 100% 比特一致！
   - 全部 5 组模板域黄金向量（`global-blueprint.md:646-650`）+ ReleaseBundle 7 字段黄金向量（`L902`：`67b7ff7a400d02ad320cd9b281115ca63e37b073e97bb0b7d9ae7958284152ae`）锁入 `stage1_codec_digest`。

### 3.6 `ContextValues` v2（`context_def` / `context_retire` / `context_ref`）

- **线格式（单一新格式，拒绝旧 `context_value` 与裸整数槽）**：
  - 声明记录（trace JSONL）：`{"kind":"context_def","id":0,"generation":0,"value":<json>}`（`id >= 0` 单调唯一，`generation >= 0` 单调非减；受控输入 `execution-inputs.json` 中以 `"context_defs":[...]` 列表呈现）。
  - 显式退休记录（trace JSONL 可选，用于有界代际回收）：`{"kind":"context_retire","generation":g}`（回收全部 `def.generation <= g` 的条目，释放内存并使后续引用失效）。
  - 帧内引用（仅出现在受控上下文槽位 `context`/`entry_context`/`exit_context`/`observation_context` 的字段值位置）：封闭单键对象 `{"context_ref": <id>}`。
- **有界容量与强拒绝不变量（C++ `ContextTable` ↔ Python `ContextValues` 完全等价）**：
  - 活跃条目数受配置上限 `max_live_entries` 约束（超限时需推进 `generation` 显式发射 `context_retire` 后再回收，绝不静默覆盖旧 ID）；
  - **拒绝重定义**：同一 `id` 重复出现在 `context_def` -> `ErrorCode::Conflict` / `ValueError`；
  - **拒绝未定义引用**：`{"context_ref": id}` 的 `id` 从未声明 -> `ErrorCode::InvalidReference` / `ValueError`；
  - **拒绝失效引用**：`id` 已被 `context_retire` 回收 -> `ErrorCode::InvalidReference` / `ValueError`；
  - **拒绝旧格式与裸整数**：出现 `"kind": "context_value"` 或上下文槽位值为裸整数而非 `{"context_ref": id}` -> `ErrorCode::InvalidSchema` / `ValueError`。
  - **单射无歧义**：编码时即使用户上下文值本身形如 `{"context_ref": 42}`，编码器仍将其封装进 `context_def` 并替换为 `{"context_ref": new_id}`，解码严格还原原对象，零碰撞。

### 3.7 同文件系统原子 `Publication`（`core/contracts/publication.{hpp,cpp}` & Python `common/io.py`）

- 在目标文件同目录（或同卷 `.staging/`）校验 `stat(temp_dir).st_dev == stat(dest_dir).st_dev`，严禁跨卷 `copy-fallback` 或跨设备 link；
- 全量写入缓冲 -> 同步计算写入流 SHA-256 摘要 -> `::fsync(file_fd)` -> 关闭文件；
- 若 `replace == false`（不可变制品）：调用 `::link(tmp, dest)`；若返回 `EEXIST`，读取目标文件并计算 SHA-256：
  - 摘要完全相同 -> 幂等返回成功（清理临时文件）；
  - 摘要不同 -> 返回 `Diagnostic{ErrorCode::Conflict, "", "destination exists with different content digest"}`（绝不覆盖目标！）；
- 若 `replace == true`（可变状态文件如 `execution.json`/`status.json`）：调用原子 `::rename(tmp, dest)`；
- 最后打开父目录 `O_RDONLY | O_DIRECTORY` 执行 `::fsync(dir_fd)` 确保目录项持久化。

---

## 四、包 B 详细设计：原子 `GraphWork`、具名 `ActionLayout` 与 Ruling 1 无损粗化

### 4.1 Cleanroom `graph/` 领域数据结构（100% 零 `nlohmann`、零 `OpaqueJson`）

1. **`CaptureEnvironment`（封闭描述 `CoarseGraph::environment`）**：
   ```cpp
   struct ClockDomainDecl { std::string name; std::string unit; std::string source; };
   struct TopologyDecl {
       std::int64_t rank = 0;
       std::int64_t world_size = 1;
       std::int64_t tp_rank = 0, tp_size = 1;
       std::int64_t pp_rank = 0, pp_size = 1;
       std::int64_t ep_rank = 0, ep_size = 1;
   };
   struct SglangEnvProfile { // 受登记 "sglang.v1" profile，供 Stage 2/3/5 未迁移适配具型访问，零 OpaqueJson DOM
       std::string framework_revision;
       std::string model_path;
       std::string dtype;
       std::string device_type;
       std::string runtime_version;
       std::string canonical_implementation_utf8; // 经严格 yyjson 校验的规范 UTF-8 字节，供未迁移 Stage 2 透传
       std::string canonical_parallel_utf8;
       std::string canonical_extras_utf8;         // 如 expert_layers / kv_layout / kv_peers（Stage 2/5 收敛后删除）
   };
   struct CaptureEnvironment {
       std::string abi_id;
       std::string platform;
       std::vector<ClockDomainDecl> clock_domains;
       TopologyDecl topology;
       std::string profile; // "generic.v1" | "sglang.v1"
       std::variant<std::monostate, SglangEnvProfile> profile_data;
   };
   ```
2. **`ScopeInfo::work` (`WorkDeclaration`) 与 `ScopeInfo::bindings` (`std::vector<ScopeBinding>`)**：
   - `WorkMember{std::string id; std::int64_t context_tokens; std::int64_t new_tokens; std::optional<std::string> phase; std::optional<std::int64_t> slot;}`
   - `OperandBinding{std::string name; std::string role; std::string dtype; std::vector<std::int64_t> shape;}`
   - `PhysicalGeometry{std::string phase; std::map<std::string, std::int64_t> axes;}`
   - `WorkDeclaration{std::string category; std::string operation; std::vector<OperandBinding> operand_bindings; PhysicalGeometry physical_geometry; std::vector<WorkMember> members; std::variant<std::monostate, SglangWorkProfile> profile_data;}`（其中 `SglangWorkProfile` 在注册 profile `"sglang.v1"` 下以具名字段承载 `rank`、`continuation_owner`、`member_groups` 及经严格 `yyjson` 规范化的上下文 UTF-8 字节，不提供任何 untyped JSON DOM 接口；`RowPacking::bind` 与 `TokenRangeRule::evaluate` 直接消费强类型 `std::span<const WorkMember>`，完全脱离 JSON！）。
   - `ScopeBinding{BindingKind kind; std::string name; std::optional<StateSlotRef> state_slot; std::string value_utf8;}` 构成强类型 `std::vector<ScopeBinding> bindings`。
   - `PackedSlice{std::string request; std::int64_t source_begin; std::int64_t source_end; std::int64_t target_begin; std::int64_t target_end;}` 替代 `PackedRows::slices` 中的 `nlohmann::json`！
3. **100% 原子 `GraphWork`（彻底消除 `parts` / `parts_ns` / `secondary_coarsening`）**：
   ```cpp
   struct PrimitiveSignature {
       std::string category;        // e.g., "host" | "device" | "transfer" | "communication" | "collective"
       std::string operation;       // 物理原语名/核函数或调用族标识
       std::string implementation;  // 后端实现名
       std::string resource_role;   // 资源角色
       std::string digest() const;  // canonical_digest(DigestDomain::Primitive, ...)
       auto operator<=>(const PrimitiveSignature &) const = default;
   };

   struct PhysicalWorkDescriptor {
       PrimitiveSignature signature;
       std::string work_point_digest; // 完整 WorkPoint 的 prologue.work.v2: 摘要（含全部几何/特征/copy 决定因子）
       std::optional<std::string> release_certificate_id{};   // 显式结构/ABI 同有效释放证书 ID
       std::optional<std::string> contiguous_certificate_id{}; // 显式流内零延迟连续交接证书 ID
       bool operator==(const PhysicalWorkDescriptor &) const = default;
   };

   struct GraphWork {
       std::size_t scope;
       std::size_t resource;
       WorkKind kind;
       std::size_t start;
       std::size_t finish;
       std::int64_t repeat_count = 1; // 必须 >= 1；粗化合并时 checked_add；查价时 checked_mul
       PhysicalWorkDescriptor physical_work;
       std::shared_ptr<const TensorCopy> copy{};
   };
   ```

### 4.2 双向锁定 JSON 契约字段表（C++ ↔ Python，单一公开版本）

#### (1) `CoarseGraph`（`schema_version: "prologue.coarse_graph.v2"`）

| 顶层字段 | 类型 | 说明与不变量 |
|---|---|---|
| `schema_version` | `string` | 固定 `"prologue.coarse_graph.v2"`（未知版本报 `unsupported_version`） |
| `environment` | `object` | 仅当 `include_environment == true` 时出现；封闭对象或登记 profile |
| `resources` | `array<Resource>` | `[{kind, role, serial, rank, identity, binding?}]`，`(kind, rank, identity)` 唯一 |
| `scopes` | `array<GraphScope>` | 根 `parent: null`，父下标严格小于子下标；含具名 `state_slots` 声明（可选，默认由 `kv_accesses`/`slot_accesses`/`ports` 规范显式声明） |
| `events` | `array<GraphEvent>` | `[{scope, resource}]`，稠密 0..N-1 索引 |
| `work` | `array<GraphWork>` | `[{scope, resource, kind, start, finish, repeat_count, physical_work, copy?}]`；`repeat_count` 必为正 `int64 >= 1`；**严禁出现 `parts`/`parts_ns`** |
| `edges` | `array<GraphEdge>` | `[{source, target, kind}]`，无自环、无重复、全图无环（DAG）；串行资源形成唯一显式全序链 |
| `evidence` | `object`（可选） | 仅 `--evidence` 出现；见下表 `ProjectionEvidence` |

#### (2) `ProjectionEvidence`（`graph.evidence` 旁表）

| 字段 | 类型 | 说明与锁步校验 |
|---|---|---|
| `clock` | `string` | 非空时钟域名（如 `"monotonic_raw_ns"`） |
| `window_ns` | `[int64, int64]` | `[begin_ns, end_ns]`，`0 <= begin_ns <= end_ns` |
| `events` | `array<{span, order, time_ns}>` | 与 `graph.events` 1:1 等长对齐，`time_ns` 为 `int64 >= 0` 或 `null` |
| `work_spans` | `array<WorkProvenance>` | 与 `graph.work` 1:1 等长对齐；每项为封闭对象 `{"spans": [span_idx, ...], "coarsening_rule": "atomic"\|"host_additive"\|"same_release_repeat"\|"contiguous_primitive", "repeat_count": int64}`，其中 `spans` 非空有序且与 `work.repeat_count` 一致 |

#### (3) `ActionLayout`（`schema_version: "prologue.action_layout.v2"`，`MF-04` 封闭命名对象）

| 字段 | 精确结构 | 排序键与是否入 `LayoutId` 预映像 |
|---|---|---|
| `schema_version` | `"prologue.action_layout.v2"` | 入预映像 |
| `layout_id` | 64 小写 hex | `canonical_digest("prologue.layout.v2:", preimage)`（字段自身不入预映像） |
| `actions` | `[{action_slot, action_id, action_kind}]` | 按 `action_slot` 升序；**预映像仅含 `{action_slot, action_kind}`，排除运行级 `action_id`** |
| `state_slots` | `[{owner_scope, state_domain, slot_name, value_type, aliases: [{owner_scope, state_domain, slot_name}], permissions: ["read"\|"write", ...]}]` | 按 `(owner_scope, state_domain, slot_name)` 升序；完整三元组唯一，拒绝重复、拒绝悬空引用、拒绝按名隐式补全；全字段入预映像 |
| `resources` | `[{slot, kind, role, serial}]` | 按 `(kind, role, serial, lane_use)` 规范排序，不含原生 rank/thread/stream 物理号；入预映像 |
| `scopes` | `[{slot, parent_scope_slot, owner_action_slot, branch_tag}]` | 按规范作用域序；入预映像 |
| `events` | `[{slot, scope_slot, owner_action_slot, resource_slot, lane_order?}]` | 非串行资源省略 `lane_order`；**排除本地 `EventId`**；入预映像 |
| `ports` | `[{name, scope_slot, owner_action_slot, event_slot, direction, use, operand, wait, rendezvous}]` | 状态端口的 `operand` 引用完整 `state_slot` 三元组；按 `(scope_slot, direction, name)` 排序；入预映像 |
| `work` | `[{scope_slot, owner_action_slot, resource_slot, kind, start_event_slot, finish_event_slot, physical_work}]` | `physical_work` 含具名 `primitive_signature`、`work_point_digest`、`repeat_count` 与可选具名 `copy{direction, dtype, element_bytes, elements, bytes, operand, caller, implementation}`（**彻底废除旧第 5 槽位多态数组**）；按 `(scope_slot, resource_slot, start_event_slot, finish_event_slot)` 排序；入预映像 |
| `relations` | `[{from_slot, to_slot, relation}]` | 按 `(from_slot, to_slot, relation)` 排序去重；入预映像 |
| `state_accesses` | `[{state_slot: {owner_scope, state_domain, slot_name}, kind: "read"\|"write", start_event_slot, finish_event_slot, permission: "read"\|"write"}]` | 严格校验 `state_slot` 三元组已在 `state_slots` 声明（支持跨 scope 显式导入/导出及声明别名，**严禁按 `slot_name` 隐式补全到另一 scope 同名槽**）且 `permission` 被 `state_slots.permissions` 允许；越权或悬空报 `ErrorCode::InvalidReference`；入预映像 |

- **`prologue action-layouts <observed-coarse.json> <layouts.json>` 外层封装**：
  ```json
  {
    "schema_version": "prologue.action_layouts_export.v2",
    "entries": {
      "<scope_idx>": {
        "layout": { /* 上述 ActionLayout 对象 */ },
        "event_origins": [ /* 与 layout.events 等长的本地 EventId 映射 */ ],
        "host_tails": [
          {"owner_action_slot": 0, "role": "...", "site": "...", "implementation": "...", "resource_role": "...", "event": 12}
        ]
      }
    }
  }
  ```

### 4.3 显式拓扑投影与 Ruling 1 无损 `GraphCoarsening` 算法与不变量

完整流水线：`NativeObservation -> CoarseProjection -> GraphCoarsening -> CoarseGraph::validate`。

#### 阶段 1：显式语义拓扑排序与串行链恢复（`O((V + E) log V)`）

1. 构建有向边集 `E_all = graph.edges ∪ {(w.start, w.finish) | w ∈ graph.work}`，同时构造 CSR 正向邻接表 `out_adj` 与反向邻接表 `in_adj`。
2. 为每个事件 `v` 构造**稳定语义键** `SemanticKey(v) = (owner_action_slot, scope_path, resource_semantic_role, event_semantic_role, port_name_if_any)`（绝不使用输入数组下标、数字 `EventId` 或观测时间戳）。
3. 使用小顶堆运行 Kahn 拓扑排序：若出队数 `< |V|` 则返回 `Diagnostic{ErrorCode::Cycle, "", ...}`。
4. 对每个串行资源 `r`：从 `E_all` 导出仅限 `V_r` 的唯一全序链 `C_r = [e_0, e_1, ..., e_{m-1}]`（校验唯一零入度起点、唯一直接后继、访问全部 `|V_r|` 节点；若存在不可比或跳断事件，返回 `Diagnostic{ErrorCode::InvalidSchema}`）。每条相邻步 `(e_k, e_{k+1})` 精确分类为：① 唯一原子 `GraphWork` `w_k`，或 ② 零成本 `Relation::Order` 空隙（无 `GraphWork`）。

#### 阶段 2：先固定保护切点 `P ⊆ V`（`O(V + E)`）

对任意事件 `v`，若满足以下任一条件则令 `protected_boundary[v] = true`：
- `v` 属于任一 `GraphPort`（`event` / `wait.begin` / `rendezvous`）；
- `v` 属于任一 `GraphKvAccess` 或 `GraphSlotAccess`（`start` / `finish`）；
- `v` 属于任一可查询信号（`PortUse::Signal`）；
- `v` 存在任一**外部出边** `(v -> u) ∈ E_all`（即 `u` 不在同一串行链的紧邻后继 `e_{k+1}`，或边类型为跨作用域/跨动作的 `Submission`/`Signal`/`Data`/`Control`/`State`/`Communication`/`Observation`）——**直接拦截 F05（`c2 --Submission--> X.start`）**；
- `v` 存在任一**非同证外部入边** `(u -> v) ∈ E_all`：
  - 若 `u` 非同链紧邻前驱 `e_{k-1}` 且不是受同一 `ReleaseCertificate` 认证的同释放 `Submission` 边（例如异步发射 `h2 --Submission--> e_k` 或跨 lane `Signal`/`Data`），则 `protected_boundary[v] = true`——**直接拦截异步 `15 vs 12` 与 F04 `121 vs 102`**！

#### 阶段 3：极大连续段划分与仅 2 条价格无关无损规则（`O(V + E)`，禁止中点二分）

在每条串行链 `C_r` 上单趟扫描连续工作步，寻找**唯一极大连续工作段** `[a, b]`（其中每步 `k ∈ [a, b)` 均存在原子 `GraphWork` `w_k`——任何零成本 `Order` 空隙天然中断连续段，严格保留 `dequeue` 间零载荷 `Order` 边！）：

两个相邻工作 `w_{k-1} = [e_{k-1}, e_k]` 与 `w_k = [e_k, e_{k+1}]` 仅在**全部以下条件同时成立**时归入同一极大候选段（否则在 `e_k` 处硬切断）：
1. 公共必要条件：
   - 同资源 `resource`（串行）、同 `scope`、同 `owner_action_slot`、同 `kind`；
   - 中间顶点 `e_k` 满足 `!protected_boundary[e_k]` 且整段内点无任何外部出边（逐点验证）；
   - 两者均无 `copy` 载荷（带具名 `TensorCopy` 的传输保持原子边界，防止跨切点重复/合并拷贝字节）；
   - `w_{k-1}.physical_work.signature == w_k.physical_work.signature` 且 `w_{k-1}.physical_work.work_point_digest == w_k.physical_work.work_point_digest`（不同 `WorkPoint` 绝不合并坐标冒充 `repeat_count`！）。
2. 必须命中**且仅命中**下列两条生产规则之一：
   - **规则 1（普通 `Host` 紧邻可加闭合）**：
     - `w.kind == WorkKind::Host` 且所属资源为 `ResourceKind::Thread`；
     - `e_k` 的入边集合**严格等于** `{e_{k-1}}`（零外部入边）且出边集合**严格等于** `{e_{k+1}}`（零外部出边）；
     - 服务和守恒：同完整 `WorkPoint` 累加 `repeat_count = checked_add(...)`（或同一原生 Host span 内部无保护切点的连续子段合并为单一原子 Host 工作）。
   - **规则 2（同 lane 同 `PrimitiveSignature` 多 kernel 闭合）**：
     - 满足下列**结构/ABI 证书之一**（仅外层同祖先 `first.cuts[lane] == last.cuts[lane]` 绝对不构成证书！）：
       - **2a（零延迟流内连续交接证书）**：`contiguous_certificate_id` 非空且相等，`e_k` 无任何外部入边（无新宿主/驱动二次发射）且无任何外部出边；
       - **2b（同有效释放证书）**：`release_certificate_id` 非空且相等，`e_k` 除链上前驱 `e_{k-1}` 外仅允许带有**同一** `release_certificate_id` 且源节点等于段首 `e_a` 有效释放源 `x` 的 `Submission` 入边，且无外部出边。
     - 计价闭合：相同完整 `WorkPoint` 经 `checked_add(acc_repeat, w.repeat_count)` 合计 `repeat_count`（若发生 `int64` 溢出，立即终止并返回 `Diagnostic{ErrorCode::Overflow}`）；或端到端单一测量原语保留 `repeat_count = 1`。

#### 阶段 4：守恒证明与不变量

- **时间守恒证明**：设原始段前驱完成下界 `U`，有效释放 `r`，各原子工作非负服务 `d_i >= 0`。原递推 `F_i = checked_add(max(F_{i-1}, r), d_i)`（`F_0 = U`）。由归纳法，因 `d_i >= 0` 故 `F_1 = checked_add(max(U, r), d_1) >= r`，对所有 `i >= 2` 恒有 `max(F_{i-1}, r) = F_{i-1}`，从而 `F_final = checked_add(max(U, r), checked_sum(d_i))`，误差恒为 **0 ns**。规则 2a（零延迟流内交接）下 `r_i = -∞`（仅受 `F_{i-1}` 约束），同式恒成立。
- **不变量校验**：
  - 增加保护切点 `P ⊆ P'` 仅保留或细化已有分段（单调性）；
  - 输入 `spans`/`dependencies`/`events` 任意置换或 `EventId` 重编号产生完全同构的输出图与相同的 `LayoutId`；
  - 压缩后重新运行 `CoarseGraph::validate()`，确保零悬垂事件、串行链完整、全图无环。

#### 9 组 §3.4 必测向量覆盖表

| # | 蓝图 §3.4 向量 | 算法执行路径与预期 |
|---|---|---|
| V1 | 同释 `r=(0,0), d=(2,10), U=0`（算术 + 真实证书） | 带同释证书与守恒条件时两图均 12 ns；缺证书则保留两原子工作 |
| V2 | 异步 `r=(0,5), d=(2,10)`（即使外层同锚） | `e1` 缺同释证书且有外部 `Submission` -> 标入 `P` -> 原图 15 ns，拒绝 12 ns 天真融合，保留两原子工作 |
| V3 | F04 `r=(0,20,21), d=(1,1,100)` | 三个释放源不同 -> 中间切点全入 `P` -> 原图 121 ns（拒绝 102 ns），保留三个原子工作 |
| V4 | F05 `c1 < c2 < c3` 且 `c2 --Submission--> X.start`（跨动作） | 整段内点出边检查发现 `c2` 存在外部出边 -> `c2 ∈ P` -> 保留出边与全部原子工作 |
| V5 | 同释两种不同 `PrimitiveSignature` + 两 `dequeue` 间零载荷 `Order` | 异构 `PrimitiveSignature` 断开；零载荷 `Order` 边无 `GraphWork` 天然断段且保持零成本边 |
| V6 | `U = INT64_MAX - 1, r=(0,0), d=(1,1)` | 第二次 `checked_add` 溢出 -> 返回 `Diagnostic{code:"overflow"}`，零部分提交 |
| V7 | 两项同完整 `WorkPoint` 0D 工作各 10 ns + 证书 | 闭合为单一 `GraphWork{repeat_count=2}`，定价 `checked_mul(2, 10) = 20 ns` |
| V8 | `repeat_count=2, estimate(WorkPoint)=INT64_MAX` | `WorkCosts::timing` 中 `checked_mul(2, INT64_MAX)` 返回结构化 `overflow` 诊断 |
| V9 | 同 `PrimitiveSignature`、不同完整 `WorkPoint`、无独立守恒证明 | `work_point_digest` 不等 -> 强制断段，保留两个未闭合原子工作 |

---

## 五、包 C 详细设计：离线工具链、便携 `-static` ELF 与本机 Runner 全仓换代

### 5.1 实证链接验证结果（`prologue-modeling:ubuntu24.04` -> openEuler 22.03 `aarch64`）

经实测宿主与容器工具链事实确认：
- **宿主机**：openEuler 22.03 LTS (`aarch64`)，Linux kernel `5.10.0-60.18.0.50.oe2203.aarch64`，系统 **`glibc 2.34`**，`/usr/bin/g++` 为 GCC `10.3.1`（不支持完整 C++23 `<expected>`），`/usr/bin/python3` 为 `3.9.9`，`/root/.local/bin/ruff` 可用。
- **工具链镜像 `prologue-modeling:ubuntu24.04`**：GCC `13.3.0`（支持 C++23 `<expected>`）、CMake `3.28.3`、Ninja、Python `3.12.3`，镜像内已预装 `/usr/lib/aarch64-linux-gnu/libc.a`（5.2 MB）与 `/usr/lib/gcc/aarch64-linux-gnu/13/libstdc++.a`（6.9 MB）。
- **`-static` 实证可行性**：在 `prologue-modeling:ubuntu24.04` 内使用 `g++ -std=c++23 -O2 -static -pthread` 链接包含 `<expected>`、`<thread>`、`<mutex>`、`<filesystem>`、`<charconv>` 与 `AF_UNIX` `socketpair` 的测试程序，**编译链接 `EXIT=0`**，生成 2.3 MB `AArch64` `EXEC` ELF：
  - `readelf -l`：**无 `PT_INTERP` 段**；
  - `readelf -d`：`There is no dynamic section in this file.`（**零 `DT_NEEDED`、零 `libcrypto.so.3`、零 `libstdc++.so.6`、零 `libgcc_s.so.1`、零 `GLIBC_2.38`/`GLIBCXX_3.4.32`**）；
  - `readelf -n`：`OS: Linux, ABI: 3.7.0`（完全低于并原生兼容 openEuler 22.03 内核 `5.10.0`）。
- **结论**：Stage 1 **默认启用全静态链接**（`PROLOGUE_STATIC_LINK=ON`），无需构建额外 sysroot 即可一次性产出 100% 脱离容器、`glibc` 版本无关的便携 `aarch64` Release ELF！仅当未来显式指定 `-DPROLOGUE_STATIC_LINK=OFF` 走动态 fallback 时，CMake 与 `readelf` 门强制核验 `-static-libstdc++ -static-libgcc`、无 `libcrypto` 且 `GLIBC_* <= 2.34`。

### 5.2 Docker 工具链与 Compose 解耦

1. **`docker/images/modeling/Dockerfile`**：
   - 删除 `libssl-dev`（`L26`）；
   - `nlohmann-json3-dev` 保留并加注释 `# Transitional for unmigrated Stage 2-5 modules; removed in Stage 5`；
   - 新增 `python3-scipy`、`python3-sympy` 及 `ruff`（支持离线 wheelhouse/apt 缓存构建）；
   - 添加镜像 `LABEL org.prologue.role="offline-build-and-cpu-gate-toolchain"`，明确仅用于离线构建与 CPU 确定性门，严禁作为推理作业运行时服务派生。
   - **重要工程务实设计**：现有已缓存的本地 `prologue-modeling:ubuntu24.04` 镜像已自带 Python `3.12.3` 标准库；Stage 1 全部三套确定性 CTest（`stage1_codec_digest`、`stage1_graph_trace`、`stage1_native_runner`）**仅依赖 C++23 标准库 + 仓内 `yyjson` + Python 标准库**（高精度十进制对拍使用标准库 `fractions.Fraction`），因此在 `--network none` 无网环境下**无需重拉外网重建镜像即可 100% 跑通全部 Stage 1 编译与 CTest 门**！
2. **`docker/compose/inference.yml`**：
   - **彻底删除 `modeling:` 服务定义（`L60–73`）**，仅保留两个可部署运行服务：`sglang-profile`（`--runtime ascend`）与 `control`（`--runtime runc --network none`）。
   - `docker/build_inference.sh` 保持只构建 `sglang-profile` 与 `control`；离线工具链独立命令为 `docker build -f docker/images/modeling/Dockerfile -t prologue-modeling:ubuntu24.04 .`。

### 5.3 单一哈希锁定本机 Runner：`NativeEngineRunner`（`src/python/prologue/host/runtime/engine.py`）

```python
class NativeEngineRunner:
    """Hash-locked native executor for the portable C++23 `prologue` Release ELF."""

    GRACE_SECONDS = 5.0
    WAIT_BUFFER_SECONDS = 2.0

    def __init__(self, binary: Path, allowance: float | None = None, *, expected_digest: str | None = None):
        if allowance is not None and (not math.isfinite(allowance) or allowance <= 0):
            raise ValueError("native engine runner requires a positive finite allowance")
        self.binary = binary.resolve(strict=True)
        if not self.binary.is_file() or not os.access(self.binary, os.X_OK):
            raise ValueError(f"engine binary is not an executable file: {self.binary}")
        self.binary_digest = file_sha256(self.binary)
        if expected_digest is not None and self.binary_digest != expected_digest:
            raise ValueError(f"engine binary digest mismatch: expected {expected_digest}, got {self.binary_digest}")
        self.deadline = None if allowance is None else time.monotonic() + allowance

    def verify(self) -> None:
        actual = file_sha256(self.binary)
        if actual != self.binary_digest:
            raise ValueError(f"engine binary changed on disk after lock: {self.binary}")

    def build_argv(self, operation: str, output: Path, *inputs: Path, options: Sequence[str] = ()) -> list[str]:
        resolved_inputs = [str(Path(p).resolve(strict=True)) for p in inputs]
        resolved_output = str(output.parent.resolve() / output.name)
        return [str(self.binary), operation, *resolved_inputs, resolved_output, *(str(o) for o in options)]

    def run_model(
        self,
        operation: str,
        output: Path,
        *inputs: Path,
        options: Sequence[str] = (),
        allowance: float | None = None,
        log=None,
        limit: OperationLimit | None = None,
        cancelled: Event | None = None,
    ) -> None:
        self.verify()
        effective = self._remaining(allowance)
        output.parent.mkdir(parents=True, exist_ok=True)
        argv = self.build_argv(operation, output, *inputs, options=options)
        # 优雅超时：到达软截止发送 SIGTERM，宽限 GRACE_SECONDS (5s) 后仍未退出方升级 SIGKILL
        # 父监控 deadline 严格 >= soft_timeout + GRACE_SECONDS + WAIT_BUFFER_SECONDS
        ...
```

#### 全仓替换关键细节点（防隐蔽坑！）

1. **`CaptureProduction`（`src/python/prologue/host/acquisition/production.py`）**：
   - 删除 `BinarySnapshot` 物理复制（`L87, 92, 108`），在 `self.inputs` 中以 `"engine_binary_digest": self.runner.binary_digest` 取代 `images["modeling"]`；
   - **关键路径修正（`L95`）**：将 `templates = [f"/production/work/{rank}-templates.json" for rank in self.ranks]` 改为宿主机真实路径 `[str(self.output / f"work/{rank}-templates.json") for rank in self.ranks]`（旧容器挂载路径在脱离 `modeling` 容器后将报 ENOENT！）；
   - `project_rank` 与 `produce` 中 `{rank}-project`、`{rank}-templates`、`{rank}-work`、`link-templates` 改调 `self.native_step(...)`（走 `NativeEngineRunner` 直接执行，无需创建/清理 Docker 容器），`{rank}-export`、`{rank}-interpret`、`{rank}-cuts` 继续使用 `"source"` 容器并把超时参数由 `--signal=KILL` 升级为 `--kill-after=5s --signal=TERM`。
2. **`CostAcquisition`（`src/python/prologue/host/acquisition/costs.py`）**：
   - 删除 `BinarySnapshot` 复制（`L127–138`）与 `ModelingCommand`（`L177–179`）；`self.inputs` 记录 `"engine_binary_digest": self.runner.binary_digest`（`self.images` 仅保留 `{"source": ...}`）；`run_model` 改调 `self.runner.run_model(...)`。
3. **`ExplorationTask` & `PredictionProcess`（`src/python/prologue/host/workflow/{exploration.py,prediction.py}`）**：
   - `ExplorationTask` 删除 `BinarySnapshot` 复制（`L78, 94, 101`）与 `runtime["modeling_image"]`（`L56`），改为直接传入 `binary=self.binary` 并在 `inputs/task.json` 记录 `"engine_binary_digest"`；`Replenishment`（`replenishment.py:34–35`）同步改用 `binary=task.binary`；
   - `PredictionProcess` 删除 `modeling` 容器启动路径与 `roles["modeling"]`（`prediction.py:123–124, 152–154`），统一以本机 `NativeEngineRunner` 验证过的 `args.binary` 作为 core 进程，挂载 `cwd=link` 连接 `control` 容器的 `control.sock`（复用已验证的短路径 UDS 方案，规避 107 字节 `sun_path` 截断）；`control` 容器超时由 `--signal=KILL` 升级为 `--kill-after=5s --signal=TERM`；
   - **`OperationLimit`（`src/python/prologue/host/runtime/limits.py:88–111`）**：修复硬杀抢跑——超时先发 `process.terminate()`（`SIGTERM`），等待最长 `5s` 宽限刷盘收尾后再升级 `process.kill()`（`SIGKILL`）；父进程等待容器的外部 `deadline` 必须设在 `child_soft_timeout + 5.0 + 2.0` 秒之后，绝不早于容器宽限期强杀。
4. **`Capture`（`src/python/prologue/host/acquisition/capture.py:111`）**：同步把 `--signal=KILL` 升级为 `--kill-after=5s --signal=TERM`，完整闭合 `global-blueprint.md §7.1 L913` 点名的四处旧 KILL 链。

### 5.4 §7.4 符号审计与宿主机 openEuler 22.03 裸机 Smoke 流程

在 Stage 1 构建收据中强制执行以下两阶段命令并记录完整输出与 SHA-256：

```bash
# 阶段 1：无网络离线工具链容器内构建静态 Release 制品
docker run --rm --runtime runc --network none \
  -v "$PWD:/repo:ro" -v "$PWD/build/stage1:/build" \
  prologue-modeling:ubuntu24.04 bash -c \
  'cmake -S /repo -B /build -G Ninja -DCMAKE_BUILD_TYPE=Release -DPROLOGUE_STATIC_LINK=ON -DPROLOGUE_WERROR=ON && cmake --build /build --parallel 8'

# 阶段 2：脱离所有容器，在 openEuler 22.03 aarch64 (glibc 2.34) 宿主机裸机直接审计与执行
sha256sum build/stage1/prologue
readelf -h -l -d -V build/stage1/prologue
# 断言：Machine=AArch64、无 INTERP、无 dynamic section / NEEDED、无 libcrypto/libstdc++/libgcc_s/GLIBC_2.38

./build/stage1/prologue project tests/fixtures/stage1/cpu-native-fixture.json /tmp/stage1-smoke-coarse.json --evidence
./build/stage1/prologue action-layouts /tmp/stage1-smoke-coarse.json /tmp/stage1-smoke-layouts.json
# 断言：两次均退出码 0、输出非空且 schema_version == "prologue.coarse_graph.v2" / "prologue.action_layouts_export.v2"
```

---

## 六、确定性 CTest 套件与 `<2s` / `<5s` CPU 门控设计

### 6.1 独立预言机原则（严禁被测生产代码自证）

- **禁止**在测试中调用被测的 `canonical_utf8` / `CoarseProjection` / `GraphCoarsening` 来生成预期值；
- 浮点最短往返十进制由 Python 测试内独立的**精确有理数参考实现**（基于标准库 `fractions.Fraction` 精确计算相邻 binary64 中点区间 `(L, U)`，从 `k = 1..17` 扫描有效位数、缩放向内取整并按 ties-to-even 选唯一整数 `C`）作为独立数学预言机，同时交叉比对 C++ 输出与 Python 生产实现输出；
- 粗化与拓扑测试的预期时序由独立极简动态规划仿真器 `F_i = max(F_{i-1}, r_i) + d_i` 在原始原子图上独立计算并逐边界比对，确保 **0 ns 误差**且检出天真融合反例。

### 6.2 三大必过确定性 CTest 套件（均贴 `-L deterministic` 标签）

| CTest 名称 | 执行载体 | 核心验证矩阵（正向 + 负向） | 耗时目标 |
|---|---|---|---|
| **`stage1_codec_digest`** | C++ 原生 `test_stage1_codec_digest` + Python 驱动 `test_stage1_codec_digest.py` | 1. **NIST FIPS 180-4 SHA-256 向量**：空串、`"abc"`、448-bit / 512-bit 块边界（55/56/63/64 字节）、双块 `"abcdbcdecdef..."`、1,000,000 个 `'a'`、任意分块增量流式哈希与整块一致性。<br>2. **5+1 Canonical Digest v2 黄金向量**：`global-blueprint.md:646-650` 全 5 组模板域向量 + `L902` ReleaseBundle 7 字段向量 + 换域（`prologue.work.v2:` / `prologue.manifest.v2:`）摘要必异 + ReleaseBundle 多余 `kind` 字段拒收。<br>3. **独立 `Fraction` 1..17 位数学预言机对拍**：固定种子覆盖 `500+` binary64 位型（含次正规数 `5e-324`、指数边界 `s = -5, -4, 0, 15, 16, 18, 19, 20`、`-0x1p63`/`+0x1p63`/`2^53±1`、半 ULP ties-to-even），C++ 与 Python 规范串比特一致且语义往返 `binary64` 位模式 100% 还原。<br>4. **全负向边界拒绝**：解码后重复键 `{"é":1,"\u00e9":2}`、非法 UTF-8、孤立 `"\ud800"`、嵌入 NUL `"\u0000"`、`9223372036854775808`、`1e309`、`1e-999`、`NaN`/`Infinity`、未知键、尾随垃圾、超深度均返回结构化 `Diagnostic{code, pointer, detail}`。<br>5. **受检 `i64` 算术 & 借用防御 & 原子 `Publication`**：`INT64_MAX+1`/`INT64_MIN/-1`/`div0`；静态断言 `!requires { JsonDocument::parse("{}")->root(); }`；同内容幂等发布 vs 异内容 `Conflict`；源码静态检查断言 `core/contracts/` 与 `core/graph/` 零 `nlohmann` / `OpenSSL` 引用。 | `< 0.8s` |
| **`stage1_graph_trace`** | C++ 原生 `test_stage1_graph_coarsening` + Python 跨语言往返 `test_stage1_graph_trace.py` | 1. **跨语言真实文件往返**：调用构建产物 `./prologue project ... --evidence` 与 `./prologue action-layouts` 与 `./prologue execute ... --trace`；Python 独立读取 `CoarseGraph`、`ProjectionEvidence`、`ActionLayout` 与 `execution.jsonl`（经 `TraceReader`），验证后再以合法输入送回 `./prologue execute` 闭环通过。<br>2. **§3.4 全 9 组粗化向量**（V1–V9）：含同释 12 ns、异步 15 vs 12、F04 121 vs 102、F05 `c2` 出边跨动作、异构 primitive + 两 `dequeue` 间零成本 `Order` 空隙、`INT64_MAX-1` 溢出、0D `repeat_count=2` 20 ns、`repeat_count=2 * INT64_MAX` 溢出、同 `PrimitiveSignature` 异 `WorkPoint` 保留原子工作。<br>3. **拓扑与重编号不变性**：对 `spans`/`dependencies` 施加确定性随机置换与 `EventId` 重编号，断言生成图同构且 `LayoutId` 完全一致；负向拒绝非法环路与串行跳断。<br>4. **`ActionLayout` 与 `state_slot` 三元组正反例（`MF-04`）**：正例两 scope 各自声明同名 KV 槽互不干扰；反例删除被读 scope 的槽声明仅留访问 -> 返回 `invalid_reference`（另一 scope 同名槽严禁替补）；越权写只读槽拒绝；验证 `LayoutId` 排除运行 `ActionId` 与本地 `EventId`。<br>5. **`ContextValues` v2 轨迹契约**：验证 `context_def` -> `context_ref` 正常往返与值本身含 `{"context_ref":1}` 单射安全；负向拒绝未定义引用、重复 `id` 定义、`context_retire` 后失效引用、旧 `context_value` 行及裸整数槽。 | `< 1.0s` |
| **`stage1_native_runner`** | Python `test_stage1_native_runner.py` | 1. **真实本机 ELF 调度**：使用 `NativeEngineRunner` 执行 `project`、`templates`、`action-layouts`、`execute` 等原公开 CLI（禁用任何 `docker` 调用——测试内通过 `PATH` 拦截或探针断言 `docker` 零调用），核对产出收据记录与磁盘一致的 `engine_binary_digest`。<br>2. **哈希锁定篡改拒绝**：向临时副本追加 1 字节破坏 SHA-256，断言 `NativeEngineRunner.verify()` / `run_model()` 硬拒绝且无空结果发布。<br>3. **优雅超时 `SIGTERM -> 5s -> SIGKILL` 验证**：用受控子进程（忽略或响应 `SIGTERM`）验证软超时先发 `SIGTERM` 捕获收尾，对顽固进程在宽限期后升级 `SIGKILL`。<br>4. **全仓残余清零静态检查**：断言全仓 `src/python/`、`docker/compose/inference.yml`、`example/` 中零 `ModelingCommand`、`ModelingProcess`、`--modeling-image`、`BinarySnapshot` 残留。 | `< 1.2s` |

- **总耗时预算**：C++ 纯原生子套件 `< 0.5s`（远低于 `< 2s` 上限）；全部 Stage 1 C++/Python 确定性门 `< 3.0s`（远低于 `< 5s` 上限）。

### 6.3 统一门控入口 `prologue-cli self-check --build-dir <dir>`

新增 `src/python/prologue/host/cli/commands/self_check.py` 并在 `cli.py` 注册顶层 `self-check`（无需加载 SGLang/Ascend 适配器，标记 `portable_library = True`）：
1. **防零例假过检查**：先执行 `ctest --test-dir <build_dir> -N -L deterministic`，解析已注册用例集合，**硬性校验** `{"stage1_codec_digest", "stage1_graph_trace", "stage1_native_runner"} <= registered`（缺失任一用例即非零失败）；
2. **执行确定性套件并计时**：运行 `ctest --test-dir <build_dir> --output-on-failure -L deterministic`，分别校验 C++ 套件 `< 2.0s` 与全量门 `< 5.0s`；
3. **静态质量与导入无环检查**：
   - 扫描 `src/python/prologue/` 全部 AST 导入边执行 Tarjan/Kahn 环检测，断言零循环导入；
   - 检测 `ruff`（优先 `--ruff` 参数，其次 `PATH` 及 `/root/.local/bin/ruff`；若执行 `--require-ruff` 且不可用则报错，绝不静默假绿），运行 `ruff check src/python example tests/python`；
   - 输出结构化 JSON 收据（含各子项耗时、`registered_cases`、`engine_binary_digest`、`status`）。

---

## 七、风险矩阵、防御举措与 Stage 2 衔接保证

| 风险点 | 潜在后果 | 本方案精准防御举措 |
|---|---|---|
| `nlohmann::json` 从某个被 `graph/` 包含的公共头（如 `serving.hpp` / `expression.hpp`）悄悄回流 | 破坏 Stage 1 净室编译隔离 | 将 `ServingAction` 迁入 `core/serving/action.hpp`；CMake 中 `prologue_contracts` 与 `prologue_graph` 不链接、不包含 `nlohmann_json`，编译期物理阻断 |
| `double(INT64_MAX)` 精度进位成 `+2^63` 导致 `+9.223372036854776e18` 被 UB 强转 | 黄金向量 4 失败或进程 UB | 使用精确二进边界 `[-0x1p63, +0x1p63)` 左闭右开判定，并由黄金向量 4 直接锁死 |
| C++ `serving.cpp:122` / `supplement.cpp:46` 仍用旧 `sha256(body.dump())` 而 Python `release.py` 已切 Canonical Digest v2 | 模板加载全部报 content-address mismatch | 同批将 `serving.cpp:122`、`supplement.cpp:46` 与 `release.py:60,83` 统一到 `canonical_digest(DigestDomain::Template, ...)` |
| `production.py:95` 的 `inputs/templates.json` 残存容器内路径 `/production/work/...` | 去除 `modeling` 容器后 `link-templates` 报文件不存在 | 同步改为真实宿主机路径 `str(self.output / f"work/{rank}-templates.json")` 并在 `stage1_native_runner` 覆盖 |
| `GraphCoarsening` 局部检查漏掉 F05 中间顶点出边，或仅凭 `first.cuts == last.cuts` 误并异步发射 | 产生 12 vs 15 ns / 102 vs 121 ns 严重静默时间偏差 | 固定 Protected Cuts `P` 前置 + 逐内点入/出边闭环检查 + 强制要求显式结构/ABI 释放证书，由全部 9 组 §3.4 向量逐条守门 |
| 现有缓存 `prologue-modeling:ubuntu24.04` 离线缺 `scipy`/`sympy`/`ruff` 导致 `--network none` 门卡死 | Stage 1 构建收据无法离线复现 | `Dockerfile` 同步升级供离线镜像重建；同时 Stage 1 全三套 CTest 仅用 C++23 + Python 3.12 标准库（含 `fractions.Fraction` 精确预言机），保证无网现成镜像零阻滞全绿 |
| Stage 2 衔接接口变动 | Stage 2 重构 `templates/` 返工 | `contracts/` 与 `graph/` 的 `Diagnostic`、`Result<T>`、`DigestDomain`、`StateSlotRef`、`ActionLayout`、`PhysicalWorkDescriptor`、`repeat_count` 一步定型并与蓝图第四章完全对齐，Stage 2 直接消费无需再改 `contracts/`/`graph/` 底座 |
