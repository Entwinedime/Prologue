# Stage 0 架构规划方案（`planner-gemini` 独立盲规）

> **基线锚点**：`refactor/clean-architecture` @ `4bd4bca`（全仓业务与工程资产 337 文件 / 61,692 行；不含历史探索分支 `archive/pre-clean-refactor` 的未提交补丁）。
> **架构公理**：严格服从 `charter.md` 的 `D1–D9`、第一性原理最小性、反事实最优性重设、零结构/模板/控制层豁免、零历史 `data/` 兼容包袱、零指标作弊与零空边界外推。

---

## 一、全仓逐目录/逐模块去留与重构裁决表（100% 覆盖）

### 1.1 C++23 建模与仿真引擎（`src/engine/`）

| 目录 / 模块 | 现状核心文件（`4bd4bca`） | 裁决 | 第一性原理理由与改造边界 |
|---|---|---|---|
| `src/engine/CMakeLists.txt` | 构建与内嵌 `cost_families.json` | **Keep & Purify** | 保留 `yyjson`、`OpenSSL::Crypto`、`configure_file` 编译期嵌入与 `service_model.cpp` `-ffp-contract=off`；新增嵌入 `src/shared/sglang_contract.json` 与 `prologue_contract_tests` CTest 目标；移除已删 `.cpp`。 |
| `src/engine/core/contracts/` | `json_io.{hpp,cpp}`, `expression.{hpp,cpp}`, `context_values.hpp`, `serving.{hpp,cpp}` | **Merge & Rewrite** | `JsonValue` 为残缺双模包装（无 `real()` / object 遍历，漏出 `nlohmann::json` 异常且 `wire_` 线性扫描不校验对象类型，`json_io.cpp:63-112`）；`Expression::read` 裸抛 `nlohmann` 异常。重写为统一 `yyjson` 读写边界 + `ContractError` + 预计算 SHA-256 `OpaqueJson` / `ContentDigest`。 |
| `src/engine/core/graph/` | `types`, `state`, `observation`, `projection`, `graph`, `dependency_order` | **Keep & Purify + Add** | `GraphWork` 当前 100% 原子纯净（`graph.hpp:64-71`），严格保纯；重写 `CoarseGraph::action_layout` 消除 4/5 元位置多态数组（`graph.cpp:175-272`）；新增 `coarsening.{hpp,cpp}` 实现原子多级异步提交管线双边粗化，强制拓扑/串行链索引而非事件整型 ID 偏序。 |
| `src/engine/core/templates/` | `library`, `entries`, `production`, `selection`, `bindings`, `families`, `instance`, `interface`, `local`, `validation` | **Keep & Purify** | 清理 `ObservedBranch` / `TemplateFrame::alternatives` 死字段（`library.hpp:203,220` 等）；将所有 `std::map<nlohmann::json, ...>`（`production.cpp:31`、`families.cpp:15`、`local.cpp:16`、`library.hpp:307` 等 14+ 处）替换为 `ContentDigest` 索引；精简跨库导入校验。 |
| `src/engine/core/templates/supplement.cpp` | `MeasuredCalls`, `CandidateBindings`, `join_observation` | **Delete** | `MeasuredCalls`、`CandidateBindings` 及 CLI `template-evidence` / `supplement-template` 全仓 0 调用方；仅存的 `join_observation`（`supplement.cpp:261-294`）迁入 `library.cpp`，整文件裁撤。 |
| `src/engine/core/serving/` | `session`, `service_times`, `execution_inputs`, `controller/*`, `execution/*`, `resources/*` | **Keep & Purify** | `KvPool` 补齐 `O(pages)` 物理页状态位图防重释放/在用冲突（`kv_pool.cpp:144-154`）；`ServingSession` 补齐同纳秒批量排空与 `pending`/`observation` 显式保活（`session.cpp:82-120`, `native.cpp:543-552`）；`NativeController` 新增零开销 Polling Cliff Margin 记录。 |
| `src/engine/core/performance/` | `service_model.{hpp,cpp}`, `work_costs.cpp`, `work_features.cpp`, `families.hpp.in` | **Merge & Rewrite** | 彻底废除 `(TemplateDefinition JSON, interval)` 位置耦合（`work_costs.cpp:88-100`），改为 `WorkSignature` 物理签名寻址；修复 `work_features.cpp:42-50`（排除 MoE `peer==rank` 自环、补齐异步 DMA `transfer.bytes`、隔离容量参数）；修复 `service_model.cpp:104,144-150`（允许 `lower >= 0`，100% 拒绝空 `bounds: {}` 动态外推）。 |
| `src/engine/adapters/` | `registry.{hpp,cpp}`, `sglang/{templates,actions,serving,workers}.cpp` | **Keep & Purify** | 清除 `adapters/sglang/templates.cpp:25-27,336-338` 硬编码通信/资源白名单，改读编译期嵌入的 `src/shared/sglang_contract.json`；与 `WorkSignature` 和新 `ActionLayout` 对象对齐。 |
| `src/engine/tools/` | `main.cpp`, `commands.cpp`, `serving.cpp`, `execution_trace.cpp`, `local_graphs.cpp` | **Merge & Rewrite** | 裁撤 `template-evidence` / `supplement-template`（`commands.cpp:248-263`）与 `StreamPeer` `stdio` 死分支（`serving.cpp:35,56,68`）；将 `serve` 与 `serve-batch`（`serving.cpp:178-243`）合并为唯一全功能常驻 `serve` 命令（支持 `trace`、`execution-inputs`、惰性缺口扫描与 dry-run）。 |

### 1.2 原生 C++ 探针与共享契约（`src/probes/` & `src/shared/`）

| 目录 / 模块 | 现状核心文件（`4bd4bca`） | 裁决 | 第一性原理理由与改造边界 |
|---|---|---|---|
| `src/probes/ascend/native_calls.cpp` | `dlsym` 拦截、`aclrt*`/`halSq*` 记录 | **Keep & Purify** | 修复 line 400 `name == nullptr` 先构造 `std::string_view` 的 UB 崩溃；修复 line 102 `write()` 遇 `EINTR`/部分写直接 `abort()`；新增 ACLNN/ATB/HCCL 编译/加载探测钩子（`aclopCompile*`/`aclnn*GetWorkspaceSize` 异常长尾与 `dlopen` 算子缓存监测）。 |
| `src/probes/ascend/runtime_timing.cpp` | 全局互斥锁时间记录、`queue_mark` | **Merge & Rewrite** | 消灭 lines 38/63/77 全局 `samples_mutex` 跨线程串行化，改为无锁线程局部定长分块缓冲（thread-local chunk ring + 析构/窗口关闭汇总）；彻底移除 `prologue_ascend_host_timing_active` 与 `prologue_ascend_queue_mark_recorded` 私有钩子。 |
| `src/probes/ascend/profiler/` | `dumper.patch`, `CMakeLists.txt`, `install.sh` | **Delete** | 联网拉取 `Ascend/pytorch` 并覆写系统 `libnpu_profiler.so` 的强耦合补丁（仅服务于旧 `--host-timing` `DataDumper::Push` 扣减），随宿主计时模式重构彻底裁撤。 |
| `src/probes/ascend/thread_activity.cpp` | `perf_event_open` 全核 64 页环缓冲与 `sched_waking` | **Merge & Rewrite** | 彻底裁撤 `sched_switch`/`sched_waking`/`futex` 跨核 `perf_event_open`（192 核 ARM64 数百 MB `mlock` 包袱，原仅服务 `verification/fixed/`）；收敛为仅按进程线程按需读取 `CLOCK_THREAD_CPUTIME_ID` / 轻量 thread-local 采样（若无残余消费者则直接裁撤并并入 `runtime_timing.cpp`）。 |
| `src/probes/ascend/weight_storage.cpp` | 单卡分层权重换出桥 | **Keep & Purify** | 单卡多逻辑 Rank 采样的纯物理显存搬运工具，边界清晰，保持只读纯净并加固错误码检查。 |
| `src/probes/ascend/scripts/` | `capture.sh`, `export.sh` | **Keep & Purify** | 保持极简入口，移除对 `dumper.patch` 与已裁撤采集模式的环境变量依赖。 |
| `src/probes/pytorch/gloo_timing.cpp` | Gloo CPU 点对点传输探针 | **Keep & Purify** | 保持精炼，对写路径补齐线程局部缓冲与 `EINTR` 安全，与 `libprologue_ascend_observer.so` 一致。 |
| `src/shared/` | `cost_families.json` | **Keep & Purify + Add** | 升级 `cost_families.json`（固化 `WorkSignature` 规范与无死锁凸非负模型族）；新增 `sglang_contract.json` 作为 C++/Python 跨语言单一真源（控制端口、信号、资源调用、通信白名单）。 |

### 1.3 Python 通用层、宿主编排与工作进程（`src/python/prologue/{common,host,workers}/`）

| 目录 / 模块 | 现状核心文件（`4bd4bca`） | 裁决 | 第一性原理理由与改造边界 |
|---|---|---|---|
| `prologue/common/` | `cost.py`, `control_peer.py`, `observation.py`, `io.py`, `interfaces.py`, `workload.py`, `components.py` | **Keep & Purify** | `observation.py` 的 `DeviceCalibration` 升级为统一主机/设备通用 `PiecewiseAffineCalibration`；`cost.py` 改用 `WorkSignature` 与 `ContentDigest`，废除 `cost_identity(definition)` 全模板 JSON 序列化；`interfaces.py` 精简掉 `host_alignment`/`fixed` 遗留属性。 |
| `prologue/host/performance/` | `models.py`, `fitting.py`, `registry.py`, `backends.py`, `requirements.py` | **Merge & Rewrite** | 重写回归选型引擎：基于 `WorkSignature` 拟合、Lawson-Hanson 非负最小二乘（NNLS）、允许 `lower >= 0`、按 `recording_id` 分组 LORO CV / 按坐标去重 LOCO CV、设计矩阵秩校验、**100% 强制非空动态轴边界**；废除单维内点检查与 `BatchHostReuse` 补丁。 |
| `prologue/host/workflow/` | `prediction.py`, `exploration.py`, `targets.py`, `latency.py`, `options.py`, `report.py` | **Merge & Rewrite** | 将 `PredictionProcess` 与 `PredictionSession` 合并为唯一常驻引擎会话（`ExplorationTask` 复用常驻会话，支持 `trace`/`execution-inputs`/惰性缺口）；删除 `/usr/bin/timeout --signal=KILL` 改为优雅 `SIGTERM -> grace -> SIGKILL`；删除 `exploration.py:94` 物理复制 C++ 二进制进 `inputs/prologue`（修复 `--storage-bytes 0` 失败）。 |
| `prologue/host/libraries/` | `release.py`, `store.py`, `increment.py`, `templates.py` | **Merge & Rewrite** | 引入声明式 `manifest.json` 驱动的确定性 `library build` / `rebuild`（从不可变原始捕获 + 本地会话幂等重建，带内容寻址投影缓存），消除手工串联多条 CLI 的漂移状态。 |
| `prologue/host/acquisition/` | `capture.py`, `production.py`, `costs.py`, `fitting.py`, `replenishment.py`, `rules.py`, `budget.py`, `recording.py`, `adapters.py`, `options.py` | **Merge & Rewrite** | 统一预算/配额优雅中止；`costs.py` 与 `fitting.py` 迁至 `WorkSignature` 驱动；删除 `HostSampleOptions` 双运行配对路径；支持无模型原语微探针与跨 Rank 合组常驻探针。 |
| `prologue/host/runtime/` | `docker.py`, `limits.py`, `workspace.py` | **Keep & Purify** | `docker.py` 挂载 `src/shared/` 契约并移除二进制物理拷贝；`limits.py` 保持配额守恒并支持优雅信号落盘。 |
| `prologue/host/cli/` | `cli.py`, `arguments.py`, `commands/{capture,cost,library,predict,verify}.py` | **Keep & Purify** | 收敛 `capture run` 标志位（6 模→2 模：`--mode structure|timing`）；`library` 增加 `build`/`rebuild`；`verify` 裁撤 `fixed-graph` 并强化 `envelope --dry-run`。 |
| `prologue/host/registry.py` & `prologue/workers/` | `registry.py`, `workers/{capture,control,plugin,registry}.py` | **Keep & Purify** | 保持动态路由纯净；移除 `workers/control.py` 无 socket 的 `stdio` 与 `--batch` 双轨分叉。 |

### 1.4 框架与平台集成层（`src/python/prologue/integrations/`）

| 目录 / 模块 | 现状核心文件（`4bd4bca`） | 裁决 | 第一性原理理由与改造边界 |
|---|---|---|---|
| `integrations/frameworks/sglang/abi/` | `contract.py`, `hooks.py`, `registry.py`, `profiles/rev_4e155ecc.py` | **Keep & Purify** | 显式声明版本化 ABI 符号契约与钩子表，**保持纯净**；新增原生可钩子符号（如 `alloc_extend` 批级边界、PP microbatch 槽位游标钩子）替代黑魔法反射。 |
| `integrations/frameworks/sglang/shared/` | `selection.py`, `resources.py`, `batches.py`, `calls.py`, `configuration.py`, `disaggregated_calls.py`, `metadata_calls.py`, `pipeline_calls.py`, `kv_layout.py`, `expert_layout.py` | **Merge & Rewrite** | **核心除魔区**：彻底消灭 `selection.py:43-112` 运行期源码 AST 改写 `exec()` 与 `selection.py:114-205` `sys.settrace` 局部变量嗅探、`selection.py:328-348` $O(T)$ `replay` 历史树膨胀；消除 `resources.py:178-190` `release_target_empty` 瞬态条件切分与 `resources.py:436-438` `prebuilt_*` `eq(members, K)` 逐成员数硬编码；白名单收敛入 `src/shared/sglang_contract.json`。 |
| `integrations/frameworks/sglang/control/` | `entry.py`, `workers.py`, `broker.py`, `scheduler.py`, `requests.py`, `resources.py`, `pd.py`, `flow.py`, `pipeline_signals.py`, `native_declarations.py` | **Keep & Purify** | 消除 `requests.py:102` `sys._getframe(1).f_locals["mb_id"] == 0` 栈帧窥探（改为显式钩子跟踪 PP slot）；消除 `entry.py:29-39` `stdio` 死分支与 `--batch` 开关；移除 `flow.py:36-40` `retain_preparation` 历史留存。 |
| `integrations/frameworks/sglang/observation/` | `native_session.py`, `serving.py`, `call_ports.py`, `communications.py`, `model.py`, `kv_scopes.py`, `staging.py`, `window.py`, `layout.py`, `worker_layout.py`, `experts.py`, `pipeline.py`, `kv_evidence.py`, `probes/batch_timing.py` | **Merge & Rewrite** | 收敛 6 种观测模式为 `structure` 与 `timing` 2 种正交模式；统一 `action_seq` 确定性标识；**彻底删除** `host_timing.py`（484 行重复插桩层），将其极简 RAW 计时与 `batch_timing` 合入统一轻量 `timing` 路径。 |
| `integrations/frameworks/sglang/observation/{model_samples,receiver_samples,scheduler_samples}.py` | 局部探针执行器（`AttentionReturned`, `EmbeddingReady`, `DecodePreallocQueue.__new__`, `replay`） | **Merge & Rewrite** | 彻底消灭异常劫持控制流（`model_samples.py:145,396`）与 `__new__` 私有属性拼装（`receiver_samples.py:74`）及 9,124 步全历史 `replay`（`scheduler_samples.py:267`）；重构为**无模型原语微探针** + **常驻跨 Rank 算子批探针**。 |
| `integrations/frameworks/sglang/acquisition/` | `contracts.py`, `target.py`, `evidence.py`, `sampling.py`, `readback.py`, `bindings.py`, `endpoints.py`, `recipes/{scheduler,attention,services,models}.py` | **Merge & Rewrite** | 解除 `contracts.py:54-57` `dense_worker` 硬阻断；修复 `recipes/attention.py:180-198` 忽略 `members` 与多成员反演失败；修复 `recipes/services.py:24-25` `session_key` 含原始 `invocation` 与 per-rank `domain` 的会话碎片化；**删除** `host_calls.py`、`host_samples.py`、`recipes/paired_host.py`（双运行启发式树配对彻底消亡）。 |
| `integrations/platforms/ascend/` | `backend.py`, `placement.py`, `trace_store.py`, `abi/*`, `runtime/{profiling,sampling}.py`, `analysis/*`, `host/{collectives,deployment,services}.py`, `reference/*` | **Merge & Rewrite** | `HostCounter` 与 `AscendClock` 统一采用 `PiecewiseAffineCalibration`；`AscendSpecializations` 补齐 ACLNN/ATB/HCCL 编译监控；**删除** `host/alignment.py`（跨运行树/队列对齐器）与 `AscendHostProfile`（依赖 `dumper.patch`）以及 `AscendThreadActivity` 全核 `perf_event_open` 路径；`host/services.py` 改读 `src/shared/sglang_contract.json` 并产出 `WorkSignature` 样本。 |
| `integrations/runtimes/pytorch/` | `capture.py`, `control.py`, `shared.py` | **Keep & Purify** | 清晰封装 PyTorch `TorchDispatchMode`、CPU Gloo 通信桥与 `TensorValues`，保持纯净；移除未用分支。 |

### 1.5 验证体系、镜像、示例与设计文档（`verification/`, `docker/`, `example/`, `docs/design/`）

| 目录 / 模块 | 现状核心文件（`4bd4bca`） | 裁决 | 第一性原理理由与改造边界 |
|---|---|---|---|
| `prologue/verification/core/` | `source.py`, `source_clock.py`, `source_cache.py`, `native_case.py`, `actions.py`, `action_order.py`, `state_lifetime.py`, `envelope.py`, `pd_*` | **Keep & Purify** | **删除** `LocalTemplateEvidence`（`source.py:330-393` C++ 同源循环自证）；`SourceEvidence` 扩展验证 Stage 1 粗化因果不变量；`EnvelopeVerification` 新增 `--dry-run` 控制器动态干跑预检，消灭"未触达分支未知"盲区（`envelope.py:62`）。 |
| `prologue/verification/structure/` | `structure.py`, `compare_actions.py`, `execution_inputs.py`, `local_graphs.py` | **Keep & Purify** | 适配新版对象化 `ActionLayout` 与合并后的唯一常驻 `serve` 会话。 |
| `prologue/verification/autonomous/` | `autonomous.py`, `latency_metrics.py`, `schedule.py`, `seal.py` | **Keep & Purify** | 对接新版 `timing` 参考捕获（含 ACLNN/ATB/HCCL 冷编译零容忍门控），并在诊断报告中透出 **Polling Cliff Margin** 统计。 |
| `prologue/verification/fixed/` | `fixed_graph.py`, `fixed_reference.py`, `fixed_timeline.py`, `fixed_context.py`, `fixed_boundaries.py` 等 11 文件 | **Delete** | 彻底裁撤沉重的内核 `sched_switch`/`sched_waking`/`futex` 重放子系统（~3,000 行，绑定宿主机 PID 命名空间与 192 核 tracepoint）；其有效职责由 `cost fit` LORO CV + `verify structure` + `verify autonomous`（含 Polling Cliff Margin）正交取代。 |
| `docker/` | `build_inference.sh`, `compose/inference.yml`, `images/{base,sglang,control,modeling}/Dockerfile` | **Keep & Purify** | `images/sglang/Dockerfile` 删除 line 21 `profiler/install.sh`（不再联网打补丁覆写 `libnpu_profiler.so`），并将 `src/shared/` 同步打入 `sglang` 与 `control` 镜像（修复当前两镜像完全缺失 `src/shared/` 的跨层隐患）；`compose/inference.yml` 保持离线可复现。 |
| `example/coarse_graph/` | `run.py`, `matrix.py`, `holdout.py`, `acceptance.py`, `prepare_matrix.py`, `azure_workload.py`, `input.json` | **Keep & Purify** | `matrix.py` 与 `acceptance.py` 移除 `fixed` 阶段门控，对齐三柱验证与声明式库构建；保留无硬编码路径的通用入口与 Azure 负载转换器。 |
| `example/coarse_graph/{benchmark_speedup,benchmark_stage2}.py` | 绑定历史 `data/` 路径的一锤子基准脚本 | **Delete** | 硬编码 `data/multi-config-prediction/holdout/{m1,m2,m2-pd}`、`s05-r6`、`stage0/stage1/stage2.json`（`benchmark_speedup.py:62,162,423`），属于明确的历史遗留死脚本，直接裁撤（需要时由通用参数化 CLI 基准替代）。 |
| `docs/design/` | `architecture`, `development`, `engineering_constraints`, `performance`, `templates`, `user_contract`, `verification` | **Keep & Purify** | Stage 6 收口时一次性与新契约同步更新，确保设计文档与代码零漂移。 |

---

## 二、Stage 1 契约：统一基础边界与原子粗图/多级异步管线粗化公理

### 2.1 统一 C++23 JSON 读写、错误与内容摘要边界（`core/contracts/`）

彻底结束 `JsonValue` 双模拼凑（`json_io.hpp:23-62`）与全仓 `std::map<nlohmann::json, ...>` 性能/语义灾难：

1. **统一异常类型 `ContractError`**：
   - `class ContractError : public std::runtime_error`，携带 `std::string json_pointer`（如 `"/scopes/12/ports/0/event"`）与可选 `std::filesystem::path source_path`。
   - **铁律**：`core/contracts` 对外绝不透出 `nlohmann::json::exception`；`Publication`（`json_io.cpp:174-209`）在非 `EEXIST` `open()` 失败时必须附带路径与 `strerror(errno)`。
2. **统一 `yyjson` 读视图 `JsonView` 与写构建器 `JsonWriter`**：
   - 废除 `JsonValue` 内部的 `const nlohmann::json * tree_` 分支；所有 JSON 文件、IPC 帧、CLI 输入统一经 `JsonDocument::parse(std::string_view)`（基于 `yyjson_read_opts`，拒绝 `NaN`/`Infinity` 与尾随垃圾）解析为只读 `JsonView`。
   - `JsonView` 完整提供类型检查与带 JSON Pointer 路径报错的访问器：`is_null()`, `is_bool()`, `is_int()`, `is_number()`, `is_string()`, `is_array()`, `is_object()`；`as_bool()`, `as_int64()`, `as_uint64()`, `as_double()`, `as_string()`；`require(key)`, `find(key)`（严格先校验 `yyjson_is_obj`，绝不对非对象调用 `yyjson_obj_get`）；`for_each_element(fn)`, `for_each_member(fn)`。
   - `JsonWriter` 封装 `yyjson_mut_doc`，支持确定性键排序 canonical 写入（`canonical_json(JsonView)`）与高速流式输出（用于 `execution.jsonl` 与 IPC 帧）。
3. **预计算规范内容摘要 `ContentDigest` 与不可变透传载荷 `OpaqueJson`**：
   ```cpp
   struct ContentDigest {
       std::array<std::uint8_t, 32> bytes{};
       auto operator<=>(const ContentDigest&) const = default;
       std::string hex() const; // 64 lowercase hex chars
   };
   struct OpaqueJson {
       ContentDigest digest;
       std::string canonical;   // UTF-8 sorted-key, integer-normalized JSON bytes (RFC 8785 subset)
       bool operator==(const OpaqueJson& o) const { return digest == o.digest && canonical == o.canonical; }
       auto operator<=>(const OpaqueJson& o) const {
           if (auto c = digest <=> o.digest; c != 0) return c;
           return canonical <=> o.canonical;
       }
   };
   ```
   - 规范化规则与 Python `common/io.py:content_id` 字节级一致：对象键按 UTF-8 字典序排序、无多余空白、整数值浮点数规范为整数、禁止 `NaN`/`Inf`、SHA-256 经已链接的 `OpenSSL::Crypto` 计算。
   - `Expression` 与 `ContextValues` 保留类型化 AST，从 `JsonView` 构造、经 `JsonWriter` 输出；`ContextValues` 内部去重哈希表改用 `ContentDigest`。
4. **消除 `ActionLayout` 位置多态数组（`graph.cpp:175-272`）**：
   - 旧格式：`[scope, kind, start, finish]` 或 5 元 `[scope, kind, start, finish, copy_doc]` 且 `identity` 为嵌套位置数组。
   - **新格式（强类型命名对象）**：
     ```json
     {
       "action_id": 0,
       "identity": {
         "role": "run_batch",
         "site": "Scheduler.run_batch",
         "implementation": "sglang.srt.managers.scheduler.Scheduler.run_batch",
         "condition_digest": "<64-hex>"
       },
       "endpoints": [{"resource": 0, "event": 42, "boundary": "entry"}],
       "work": [
         {"scope": 1, "resource": 2, "kind": "device", "start": 10, "finish": 11, "copy": null}
       ]
     }
     ```
   - 所有事件排序与布局比较显式按 `(resource, lane_rank[event])` 排序，绝不依赖 `events` 数组下标巧合或 `std::stable_sort` 隐式顺序。

### 2.2 100% 原子 `GraphWork` 与多级异步提交管线粗化公理（`core/graph/coarsening.{hpp,cpp}`）

**绝对红线**：`GraphWork` 结构永久保持 100% 原子纯净：
```cpp
struct GraphWork {
    std::size_t scope{};
    std::size_t resource{};
    WorkKind kind{WorkKind::Host};
    std::size_t start{};
    std::size_t finish{};
    std::optional<CopyOperand> copy; // 严禁添加 parts 切片数组或 secondary_coarsening 双模态开关！
};
```
粗化作为**唯一确定性标准流水线阶段**紧跟投影执行：`NativeObservation -> CoarseProjection::project -> GraphCoarsening::apply -> CoarseGraph::validate`（无旁路、无双模态分支）。

#### 拓扑与串行链预处理（消灭整型 ID 偏序假设）
1. 校验图无环并计算全局拓扑序 `topo_rank[e]`。
2. 对每个 `resource.serial == true` 的资源通道 $r$，仅依据资源 $r$ 内部的 `GraphWork`（`start -> finish`）与同通道 `Relation::Order` 边重构显式唯一串行链 `lane_next[e]`、`lane_prev[e]` 与严格单调序 `lane_rank[e]`（若存在分叉或环立即抛 `ContractError`）。全算法禁止出现任何 `e1 < e2` / `e1 >= e2` 原始事件下标比较，全部使用 `lane_rank[e1] < lane_rank[e2]`！
3. **受保护边界集合 `Protected(G)`**（不可消除的外部可观测切点）：
   - 任何 `scope.ports` 引用的 `event`、`wait->begin`、`rendezvous`；
   - 任何 `kv_accesses` / `slot_accesses` 的 `start` / `finish`；
   - 任何非普通工作（`copy.has_value()` 或 `kind ∉ {Host, Device}`，即 `Collective` / `Transfer` / `Communication`）的 `start` / `finish`；
   - 任何作为外部可观测同步边（`kind ∈ {Data, Signal, Control, State, Communication, Observation}`）端点的事件；
   - 调用方显式传入的外部锚点（如行动起止点）。

#### 四条正交、扫描顺序对称、严格保关键路径的原子收缩公理

设“**同类普通工作**”指 `!w.copy && (w.kind == Host || w.kind == Device)` 且位于串行资源通道上。粗化执行不动点迭代直到无法再应用以下 4 条规则（可证明满足合流性 / 扫描顺序无关性）：

- **公理 C1（同通道同作用域串行工作融合）**：
  在串行资源 $r$ 上，若相邻两段同类普通工作 $w_1 = [u, v]$ 与 $w_2 = [v, w]$ 满足：$w_1.\text{scope} = w_2.\text{scope} = S$，$w_1.\text{kind} = w_2.\text{kind}$，$v \notin \text{Protected}(G)$，$\text{scope}(v) = S$，且 $v$ 无任何非同通道 `Order` 的外部入射/出射边，则消除 $v$ 并合并为单一原子工作 $[u, w]$。
  - *数学保证*：串行加法精确守恒 $d(u,w) = d(u,v) + d(v,w)$；融合仅依赖局部相邻关系，从左向右或从右向左扫描结果完全一致（对称）。

- **公理 C2（空串行 `Order` 链压缩）**：
  在串行资源 $r$ 上，若 $v \notin \text{Protected}(G)$、无工作起止于 $v$、无任何非同通道 `Order` 的外部边，且仅有唯一前驱边 $u \xrightarrow{\text{Order}} v$ 与唯一后继边 $v \xrightarrow{\text{Order}} w$，则消除 $v$ 并连接 $u \xrightarrow{\text{Order}} w$。

- **公理 C3（多级异步提交管线单调突发收缩 — Multi-Stage Async Submission Burst）**：
  考虑串行 `Stream` 通道 $r_D$ 上同一作用域 $S$ 的极大连续普通 `Device` 工作段序列 $W_1, W_2, \dots, W_m$（$m \ge 2$，相邻 $W_k.\text{finish}$ 到 $W_{k+1}.\text{start}$ 之间仅有同作用域 $S$ 的无外部边空 `Order` 路径），每个 $W_k$ 拥有唯一确定深度 $L \ge 1$ 的串行线程提交链：
  $$c_{k,0} \xrightarrow{\text{Submission}} c_{k,1} \xrightarrow{\text{Submission}} \dots \xrightarrow{\text{Submission}} c_{k,L-1} \xrightarrow{\text{Submission}} W_k.\text{start}$$
  其中各阶段所在通道 $(r_0, r_1, \dots, r_{L-1})$ 为互异的串行 `Thread` 通道（例如昇腾 3 级管线：`Control Thread r_0 -> Driver Dequeue Thread r_1 -> Device Stream r_D`）。
  当且仅当满足以下**对称单调不变量**时执行收缩：
  1. **全通道单调非减（允许外层单入队锚点）**：对所有 $0 \le \ell < L$ 与 $1 \le k < m$，满足 $\text{lane\_rank}(c_{k,\ell}) \le \text{lane\_rank}(c_{k+1,\ell})$；且至少最内层提交通道 $L-1$ 或设备通道严格推进（**明确允许**外层通道 $c_{1,\ell} = c_{m,\ell}$ 保持同一 `enqueue` 锚点，精确刻画单 Python 算子触发驱动线程多内核突发！）；
  2. **严格内点封闭性**：在每个通道 $\ell \in [0, L-1]$ 上，严格位于区间 $(c_{1,\ell}, c_{m,\ell})$ 内的所有事件 $e$ 均属于作用域 $S$、均不属于 `Protected(G)`、且所有关联跨通道边均为该突发内部自身的 `Submission` 边；同时区间 $[c_{1,\ell}, c_{m,\ell}]$ 内的任何工作均为同作用域 $S$ 的普通 `Host` 工作；
  3. **设备间隙封闭性**：在 $r_D$ 上，$(W_1.\text{start}, W_m.\text{finish})$ 内的所有中间事件均属作用域 $S$、不属于 `Protected(G)`，且所有跨通道边均为该突发的内部 `Submission` 边。
  - **收缩变换（100% 保持原子 `GraphWork`）**：
    - 设备流 $r_D$ 上，$W_1 \dots W_m$ 合并为单一原子 `Device` 工作 $[W_1.\text{start}, W_m.\text{finish}]$；
    - 保留首级提交边链 $c_{1,0} \to \dots \to c_{1,L-1} \xrightarrow{\text{Submission}} W_1.\text{start}$；
    - 添加单条末级收口约束边 $c_{m,L-1} \xrightarrow{\text{Order}} W_m.\text{finish}$（若 $c_{m,L-1} \neq c_{1,L-1}$），精确保持“最晚提交前设备突发不可结束”的硬件下界；
    - 消除突发内部已悬空的中间 `Submission` 边，再触发 **C1 / C2**：各主机通道上**连续的**普通 `Host` 工作自动合并为单一原子 `Host` 工作；若主机通道上存在未计费的空闲/等待空隙，保留为显式 `Order` 边间隔的两段原子 `Host` 工作——**绝对不跨空隙构造 `parts` 切片数组**！
  - **扫描顺序对称性保证**：由于极大连续区间 $[W_1, W_m]$ 由相邻二元谓词 $\text{Compatible}(W_k, W_{k+1})$（单调性 + 内点封闭性）定义，且该谓词对反转边方向与正/反向扫描完全等价（极大连通块唯一划分），因此无论输入工作数组顺序如何，产出图拓扑同构唯一。

- **公理 C4（封闭双边线程交接对称收缩 — Bilateral Two-Thread Handoff）**：
  当控制线程 $r_0$ 与私有提交线程 $r_1$ 在同一作用域 $S$ 内形成连续的纯粹 `Control -> Submission` 交接段（无外部设备提交或其余同步边泄漏出 $S$），即 $r_1$ 上连续的同作用域普通 `Host` 工作 $H_1, \dots, H_p$ 仅由 $r_0$ 上同一封闭区间 $[e_1, e_p]$ 的 `Submission` 边触发且所有中间切点 $e_2 \dots e_{p-1}$ 及 $H_k$ 间切点均无外部依赖、均未受保护：
  - 若 $H_k$ 在 $r_1$ 上首尾紧邻（无空隙），消除中间 `Submission` 边并由 C1 合并 $H_1 \dots H_p$ 为单段原子 `Host` 工作，保留首边 $e_1 \xrightarrow{\text{Submission}} H_1.\text{start}$ 与尾边 $e_p \xrightarrow{\text{Order}} H_p.\text{finish}$；
  - 若 $r_0$ 在 $[e_{\text{in}}, e_{\text{out}}]$ 仅同步等待 $r_1$ 上单段原子工作 $[d_s, d_f]$（$e_{\text{in}} \xrightarrow{\text{Submission}} d_s \to d_f \xrightarrow{\text{Signal}} e_{\text{out}}$，且 $r_0$ 上 $[e_{\text{in}}, e_{\text{out}}]$ 为纯空 `Order` 边、无任何并行工作），保留原子结构与双边因果边，避免破坏线程归属与服务时间计费。

- **测量证据保真（不污染运行时 `CoarseGraph`）**：
  - 当且仅当传入 `--evidence` 时，`CoarseGraph::evidence` 记录 `event_origins`（每个保留事件对应的原始 `(span, order, time_ns)`）与 `work_span_ranges`（每个原子 `GraphWork` 覆盖的原始连续细粒度 span 范围）。
  - 下游 `ObservedServices`（`ascend/host/services.py:44-52, 89-96`）已完全基于原子 `[start.order, finish.order]` 的前缀和与流载荷区间求和工作，因此 **零 `parts`、零二次映射黑科技** 即可实现 100% 精确服务时间归因。

---

## 三、Stage 2 契约：参数化模板提纯、跨语言单一真源与无黑魔法结构降维

### 3.1 C++ `templates/` 清理与 `ContentDigest` 索引

1. **彻底裁撤零调用死代码**：
   - 删除 `src/engine/core/templates/supplement.cpp` 全部死类型（`MeasuredCalls`, `CandidateBindings`, `TemplateLibrary::evidence`, `TemplateLibrary::supplement`）；
   - 将唯一存活函数 `TemplateLibrary::join_observation` 移入 `library.cpp`；
   - 删除 `ObservedBranch` 与 `TemplateFrame::alternatives`（`library.hpp:203,220,230`, `library.cpp:312,348`, `local.cpp:29`, `validation.cpp:107`, `selection.cpp:120,239`, `families.cpp:79`）；
   - 删除 CLI `template-evidence` 与 `supplement-template`（`tools/commands.cpp:248-263,347-348`）。
2. **`ContentDigest` 替代全仓 `nlohmann::json` 红黑树键**：
   - `TemplateDefinition` 构造时一次性计算 `ContentDigest definition_digest`、`ContentDigest condition_digest` 与每个原子 `GraphWork` 的 `WorkSignature`（见第 5.2 节）。
   - `production.cpp`, `families.cpp`, `local.cpp`, `library.hpp`, `selection.hpp`, `validation.cpp` 中所有 `std::map<nlohmann::json, ...>` 全部替换为 `std::unordered_map<ContentDigest, ...>` / 排序 `std::vector<std::pair<ContentDigest, ...>>`，消除模板构建与选择阶段 $O(N \log N \cdot |\text{JSON}|)$ 的深树递归比较。
3. **跨库链接（Cross-Library Linking）精简**：
   - 将 `TemplateLibrary::link`（跨本地片段与主模板库合并）收口为纯声明式校验：同一 `(domain_digest, action_role, condition_digest)` 冲突时按 `definition_digest` 判等（同构去重，异构即报错），删除围绕 `alternatives` 和 `MeasuredCalls` 的冗余回退路径。

### 3.2 跨语言单一真源 `src/shared/sglang_contract.json`

解决当前 C++（`adapters/sglang/templates.cpp:25-27,336-338`）与 Python（`sglang/shared/*`, `ascend/host/services.py:104`）多处手写同步字符串的漂移风险：

```json
{
  "schema_version": 1,
  "framework": "sglang",
  "uniform_collectives": [
    "all_reduce", "all_gather", "all_gather_into_tensor",
    "reduce_scatter", "reduce_scatter_tensor", "broadcast", "transfer"
  ],
  "resource_calls": [
    "pages.alloc", "pages.alloc_extend", "pages.alloc_decode", "pages.free",
    "pages.merge_and_sort", "slots.alloc", "slots.free",
    "cache.match_prefix", "cache.insert", "cache.evict"
  ],
  "stream_roles": ["schedule", "forward", "copy"],
  "signal_ports": {
    "pipeline_completion": "completion",
    "pd_transfer_complete": "transfer.complete",
    "pd_reservation_ready": "reservation.ready"
  },
  "state_fields": ["output_token", "metadata"],
  "action_roles": [
    "run_batch", "launch", "output_prepare", "output_skip",
    "segment", "query", "host_read", "metadata_collective",
    "signal_record", "signal_wait", "stream_wait",
    "kv_reservation", "gather", "embedding"
  ]
}
```
- **C++ 消费**：`src/engine/CMakeLists.txt` 复用现有 `file(READ)` + `configure_file` 模式，编译期生成 `generated/adapters/sglang/contract.hpp`，启动时通过 `JsonDocument::parse` 加载（零运行时文件查找失败）。
- **Python 消费**：由 `prologue/common/contracts.py` 提供单一读取入口（同时 `pyproject.toml`、`docker/images/sglang/Dockerfile`、`docker/images/control/Dockerfile` 显式打包/复制 `src/shared/*.json`）。

### 3.3 彻底消灭 Python 侧 5 类黑魔法与过拟合结构条件

| 现状病灶（精确坐标） | 危害 | 第一性原理根治方案 |
|---|---|---|
| **1. 运行期源码 AST 改写 + `exec()`**（`sglang/shared/selection.py:43-112`） | 依赖上游函数体源码文本与行号，升级即碎，隐式污染模块命名空间。 | 删除全部 `inspect.getsourcelines`/`ast.parse`/`exec()`；通过 `abi/hooks.py` 直接在 `alloc_for_extend` 及其调用的 `alloc_extend` / `write` 方法边界上安装常规 `HookTable.around` 钩子。 |
| **2. `sys.settrace` 逐行局部变量嗅探**（`sglang/shared/selection.py:114-205`） | 对 `paged_alloc_extend_naive` 每行字节码开启 Python 调试追踪，巨大 CPU 开销且强绑变量名 `f_locals["i"]`。 | 彻底删除 `sys.settrace`！`paged_alloc_extend_naive` 仅按批量请求数执行固定线性索引计算，其结构与开销由输入参数 `(members, extend_tokens, new_pages)` 完全决定，直接在函数出入口单次钩子观测，绝不侵入循环单行。 |
| **3. `sys._getframe(1).f_locals["mb_id"] == 0` 栈帧窥探**（`sglang/control/requests.py:102`） | 脆弱依赖上游调用栈深度与局部变量名 `mb_id`。 | 在 `abi/profiles/` 注册上游 PP 调度轮次入口钩子（或追踪 `NativeScheduler` 显式维护的 `pp_slot_cursor = (cursor + 1) % pp_size` / 钩住 `event_loop_pp` 的 slot 切换方法），彻底删除 `import sys` 栈帧检查。 |
| **4. `pages.free` 瞬态空目标状态裂变**（`sglang/shared/resources.py:178-190`） | 将瞬态队列是否为空 `release_target_empty = (destination.numel() == 0)` 升格为顶层 `condition`，导致长负载池耗尽时触发模板缺口（Azure 256 缺口根因）。 | 从 `pages.free` 的 `condition` 中彻底移除 `release_target_empty`！该分支在物理上仅决定是否追加 `torch.cat` 还是直接赋值（页数本身已通过 `parameters.freed_pages` 表达，且释放池为空时页数仍遵循统一释放工作模型）。若需区分同步/延迟队列，仅由静态部署配置 `page_reuse`（`prepend` vs `deferred_sorted`）决定，绝不由瞬态运行时队列长度裂变模板。 |
| **5. PD `prebuilt_*` 逐成员数硬编码**（`sglang/shared/resources.py:436-438`） | `guards = (["eq", "members", K],)` 把 `prebuilt_prepare`/`prebuilt_commit`/`prebuilt_result` 锁死到训练时见过的精确 batch size `K`，导致任何新 `members` 均模板缺失。 | 删除 `["eq", "members", K]`！改为与 `run_batch` 一致的符号化循环/行拷贝参数化模板：`prebuilt_prepare` 保留 `["lt", 0, "members"]` 守卫并通过 C++ `row_call` 模板展开规则按动态 `members` 数量生成每请求行拷贝；`prebuilt_commit` 与 `prebuilt_result` 仅以 `["lt", 0, "members"]` 为守卫、参数化 `members` 与 `input_tokens`。 |

---

## 四、Stage 3 契约：单一全功能常驻仿真引擎与闭环敏感度透明化

### 4.1 合并为唯一全功能常驻 `serve` 协议（消灭双轨与 $O(T)$ 膨胀）

1. **C++ 侧彻底合并 `serve` 与 `serve-batch`（`tools/commands.cpp:352-354`, `tools/serving.cpp:178-243`）**：
   - 删除 `serve-batch` 子命令与 `StreamPeer` 的 `stdin/stdout` 死分支（`tools/serving.cpp:35,56,68`）；强制使用 Unix Domain Socket（`--control-socket <path>`），`control/entry.py:29-39` 同步删除无 socket 的 `stdio` 分支与 `--batch` 开关。
   - 唯一命令：`prologue serve --control-socket <path>` 启动常驻核心进程，支持两种模式：
     - **单作业快捷调用**（`--task <task.json> --output <result.json>`，内部复用同一 `ServingRunner` 一次会话后退出）；
     - **常驻多作业流协议**（不传 `--task`，在控制/管理 socket 上接收 JSON-L 请求帧，复用已加载的 `TemplateLibrary`、`CostAsset` 和常驻 Python `NativeWorkers`）：
       ```json
       // 管理请求帧（Host -> Resident C++ Engine）
       {
         "op": "run_job",
         "job_id": "target-0-attempt-0",
         "task_path": "/work/jobs/0/task.json",
         "output_path": "/work/jobs/0/result.json",
         "trace_path": "/work/jobs/0/execution.jsonl",          // 可选，null 表示关闭
         "execution_inputs_path": "/work/jobs/0/inputs.json",   // 可选，null 表示闭环成本驱动
         "collect_gaps": true,                                  // 惰性缺口收集开关（全量不中断/首次中断可控）
         "dry_run": false,                                      // true 时用单位名义耗时遍历控制器分支，专供 verify envelope
         "polling_cliff_window_ns": 5000000                     // 轮询悬崖统计窗口（默认 5ms）
       }
       ```
       - 作业完成后，引擎**确定性重置**每作业状态（`KvPool`、`SlotPool`、`PrefixIndex`、`Timeline`、`NativeController` 会话状态），同时保留只读的 `TemplateLibrary`、`CostAsset` 与已初始化的模型元数据上下文；若遇 `template_gap` / `cost_gap`，精准恢复干净态并返回结构化缺口报告，**绝不污染后续作业**。
2. **Python 侧合并 `PredictionProcess` 与 `PredictionSession`（`host/workflow/prediction.py` & `exploration.py`）**：
   - 保留唯一 `PredictionSession`（提供 `PredictionSession.run_one(...)` 便捷类方法供单次 `predict run` 与 `verify` 使用）。
   - `ExplorationTask` 跨目标共享同一 `PredictionSession`（按 `(release_identity, deployment_key)` 复用常驻引擎与控制器容器），消除每目标重复冷启容器与重复解析 JSON 模板库。
   - **修复两个宿主工程漏洞**：
     - `exploration.py:94`：停止物理复制 `prologue` 二进制进 `inputs/prologue`，改为只读挂载 `--mount type=bind,src=<binary>,dst=/app/prologue,readonly`（修复 `--storage-bytes 0` 必然失败）；
     - `prediction.py:139`：废除 `/usr/bin/timeout --signal=KILL`，改为宿主机优雅超时控制（`SIGTERM` → 5 秒刷盘宽限期 → `SIGKILL`），确保中断时 `execution.partial.jsonl` 与状态收据完整落盘。
3. **彻底消除每步 $O(T)$ 膨胀的 `replay` 历史树（`sglang/shared/selection.py:328-348`, `sglang/control/flow.py:36-40`）**：
   - 原因：`retain_preparation=True` 仅为了给旧的 `recipes/scheduler.py` 提供从第 0 步重放的 `replay = {"steps": ..., "admissions": ...}`，在长负载中导致每步 IPC 消息大小 $O(T)$ 线性爆炸（累计 $O(T^2)$ 序列化开销）！
   - 伴随 Stage 6 零重放原语探针彻底取代历史步重放，**完全删除** `retain_preparation` 与 `preparation["replay"]`；`work` 载荷大小严格 $O(\text{batch\_size})$ 有界！

### 4.2 引擎核心内存安全、时间线精确性与 Polling Cliff Margin

1. **`KvPool` 物理页状态位图（`core/serving/resources/kv_pool.{hpp,cpp}`）**：
   - 增加 `enum class PageState : std::uint8_t { Free = 0, Active = 1, Cached = 2, DeferredFree = 3 };` 与 `std::vector<PageState> page_states_`（`O(pages)` 空间，每页 1 字节）。
   - 状态迁移严格不变量校验：
     - `allocate`: 仅允许 `Free -> Active`；
     - `insert_prefix`: `Active -> Cached`（引用计数 `ref >= 0`）；
     - `return_pages` (`kv_pool.cpp:144-154`): 必须验证页号在 `[0, capacity)` 内且当前状态为 `Active`（或无引用 `Cached` 经 `evict`），对 `Free` / `DeferredFree` 二次释放或非法释放立即抛 `ContractError`（消灭静默 double-free 导致自由列表页号重复与分配碰撞！）；
     - `merge_and_sort`: 仅允许 `DeferredFree -> Free`。
2. **`Timeline` 同纳秒批量排空与显式保活生命周期（`session.cpp:76-120`, `timeline.cpp:309-363`, `native.cpp:543-552`）**：
   - **同纳秒批量排空（Batch Same-Timestamp Drain）**：`ServingSession::run` 中，推进至最小到期时间 `now_ns = timeline_.next_time()` 时，循环弹出并提交**所有** `ready_ns == now_ns` 的到期事件与同一时间戳到达的请求后，再统一调用一次 `control_.plan()`，消除因同纳秒事件逐个唤醒导致的伪调度次序抖动。
   - **显式保活闭环（Explicit Liveness Retention）**：
     - `ServingSession` 回收事件前（`session.cpp:82-89`），必须将 `pending` 队列中所有未返回操作的 `returned` 与 `caller_returned` 事件 ID 显式加入 `retained` 集合；
     - `NativeController::append_retained_events`（`native.cpp:543-552`）必须将所有未消费的 `observation` 返回事件（用于 `action_values` 追踪，`native.cpp:627`）显式加入 `retained` 集合，绝不依赖 `timeline_.tails_` 偶然存活。
3. **零开销非阻塞轮询悬崖裕度（Polling Cliff Margin）契约**：
   - **物理原理**：闭环仿真中微小的 1% 服务耗时误差之所以有时引发 10%+ 的端到端 TTFT/TPOT 跳跃，是因为调度器在非阻塞轮询边界（如 `recv_requests` 非阻塞拉取到达请求、PD `KVPoll` 检查 KV 传输就绪、PP `Event.query` 检查微批完成）处于“差几微秒撞线（miss vs hit）”的相变悬崖上。
   - **植入点（零额外模拟成本）**：
     - 在 `NativeController::flush_inputs`（`native.cpp:209-246`）：每次非阻塞 `input` 轮询时刻 $t_{\text{poll}}$，计算：
       - 若本轮**命中**了刚到达请求 $r$：正向裕度 $\Delta_+ = t_{\text{poll}} - t_{\text{arrival}}(r) \ge 0$；
       - 若本轮**未命中**且存在下一到达请求 $r_{\text{next}}$：负向悬崖距离 $\Delta_- = t_{\text{arrival}}(r_{\text{next}}) - t_{\text{poll}} > 0$。
     - 在 `NativeController::handle_message("completed")`（`native.cpp:378-395`，覆盖 `KVPoll` 与 `Event.query`）：每次非阻塞查询时刻 $t_{\text{query}}$ 与信号/传输就绪时刻 $t_{\text{ready}}$ 的有符号裕度 $m = t_{\text{query}} - t_{\text{ready}}$（$m \ge 0$ 为命中裕度，$m < 0$ 且 $|m|$ 极小为惊险未命中）。
   - **输出契约（写入 `result.json` 的 `sensitivity` 字段）**：
     ```json
     "sensitivity": {
       "polling_cliff_window_ns": 5000000,
       "polls_total": 1420,
       "near_cliff_count": 3,
       "min_abs_margin_ns": 18420,
       "by_kind": {
         "input_arrival": {"total": 810, "near_cliff": 2, "min_abs_margin_ns": 18420},
         "signal_query":  {"total": 400, "near_cliff": 0, "min_abs_margin_ns": 912000},
         "pd_poll":       {"total": 210, "near_cliff": 1, "min_abs_margin_ns": 42100}
       },
       "top_cliffs": [
         {"kind": "input_arrival", "worker": 0, "poll_ns": 124050000, "target_ns": 124068420, "margin_ns": -18420, "outcome": "missed"}
       ]
     }
     ```
     （`top_cliffs` 仅保留绝对裕度最小的前 16 条记录，常量内存 $O(1)$，对仿真速度零影响，却彻底令闭环相变风险白盒化。）

---

## 五、Stage 4 & Stage 5 契约：无锁分段仿射观测与“结构 ↔ 性能”物理签名窄契约

### 5.1 Stage 4：探针加固、2 模正交采集与统一分段仿射时钟

1. **C++ 原生探针工业级加固（`src/probes/`）**：
   - **`native_calls.cpp`**：
     - Line 400 先判定 `if (name == nullptr) return real_dlsym(handle, name);` 再构造 `std::string_view(name)`，消灭空指针 UB；
     - 封装 `write_all_safe(int fd, const void* buf, std::size_t len)` 循环处理 `EINTR` 与部分写，绝不直接 `std::abort()`；
     - 拦截 `aclopCompile*`、`aclnn*GetWorkspaceSize`（记录首次算子编译/加载与异常冷启动）及 `dlopen`（检测 CANN/ATB 动态编译 `.so` 加载），与 Python Triton `cache_hook` 汇入统一 `specialization_loads`。
   - **`runtime_timing.cpp`**：
     - 用**无锁线程局部定长分块链表（`thread_local ChunkBuffer`）**彻底取代全局 `samples_mutex`：每线程追加记录 $O(1)$ 无锁（仅在申请新 64KB chunk 或窗口停止收集时获取一次冷锁），彻底消除多线程争用对宿主计时的污染。
     - 彻底删除 `dumper.patch`、`profiler/install.sh`、`profiler/CMakeLists.txt` 与 `prologue_ascend_queue_mark_recorded` 弱符号；删除全核 64 页 `perf_event_open` 环形缓冲。
2. **统一分段仿射时钟校准（`PiecewiseAffineCalibration`）**：
   - 将 `common/observation.py` 中仅服务于设备的 `DeviceCalibration` 泛化为通用 `PiecewiseAffineCalibration(samples)`，同时校准：
     - **设备时钟**：`(hwts_cntvct, begin_raw_ns, end_raw_ns)` 周期采样（每 `1s` + 窗口起止 + 排空栅栏）；
     - **主机/SDK 计数时钟**：`(host_cntvct, begin_raw_ns, end_raw_ns)` 同周期采样，彻底取代 `trace_store.py:102-137` `HostCounter` 与 `profiling.py:258` 的单点静态全局偏移假设，消除长窗口下主机/设备频率微漂移导致的跨端时间倒挂。
3. **观测模式收敛（6 模 → 2 模 + 确定性 `action_seq` 对齐）**：
   - **彻底裁撤**：`--resource-trace`、`--service-reference`、`--host-timing`、`--batch-timing`、`--attention-sites` 等 6 种重叠布尔矩阵（`native_session.py:39-51,388-401`），以及 484 行重复插桩层 `host_timing.py`、跨运行启发式树配对器 `host_calls.py` + `ascend/host/alignment.py` + `recipes/paired_host.py`。
   - **唯一 2 种全链路观测模式**：
     1. **`--mode structure`**（结构发现 + 设备核/集合通信捕获）：开启 CANN `CPU+NPU` Profiler（`AiCoreNone`）+ 轻量 `libprologue_ascend_observer.so` + 语义 `FlowScopes`/`ModelScopes` + `PiecewiseAffineCalibration`，同时产出 `action_seq`（每个顶层/嵌套语义调用单调确定性序号及稳定路径签名的映射）与 `facts`。
     2. **`--mode timing`**（无 Profiler 洁净计时：同时服务于宿主/同步拷贝采样与 `verify autonomous` 参考基线）：**零 `torch_npu.profiler`**、**零 `perf_event_open`**、**零 `dumper.patch`**！仅在统一 `FlowScopes` 轻模式钩子上记录每个 `action_seq` 的 `CLOCK_MONOTONIC_RAW` 与 `CLOCK_THREAD_CPUTIME_ID`（扣减 `libprologue_ascend_observer.so` 无锁记录的 `aclrtSynchronize*`/`aclrtMemcpy` 等待窗），并记录端到端请求 `ingress`/`first_token`/`last_token` 与全栈 `specialization_loads`（Triton + ACLNN + ATB + HCCL）。
   - **彻底消灭异常劫持与私有拼装黑魔法**：
     - 删除 `model_samples.py:145,177` `AttentionReturned` 与 `396,405` `EmbeddingReady` 异常控制流：直接实例化目标子模块（`RadixAttention` / `VocabParallelEmbedding`）并通过标准 `ForwardBatch` / 权重加载工厂构造后直接调用 `module.forward(...)`（不再通过抛异常强行打断外层 `model.forward` 或 `_initialize_model`！）。
     - 删除 `receiver_samples.py:74` `DecodePreallocQueue.__new__` 私有属性拼装：改为直接调用 `ScheduleBatch.prepare_for_prebuilt` 所需的公共池对象（`MhaKvPool`, `PagedAllocator`, `ReqToTokenPool`）显式构造最小契约夹具。

### 5.2 Stage 5 核心分界线重设：物理算子/工作语义签名窄契约（`WorkSignature`）

**彻底打破旧系统最大耦合**：废除 `core/performance/work_costs.cpp:88-100,128-136` 按 `(整张 TemplateDefinition JSON, work 数组下标 interval)` 查找微模型的脆性机制！

#### 1. `WorkSignature` 规范定义（C++ 与 Python 共享）
每一段原子 `GraphWork` 在进入性能层之前，被确定性地映射为一个**纯物理、结构无关的窄签名 `WorkSignature`**：

```json
{
  "kind": "device | host | transfer | collective",
  "resource_role": "execution | schedule | forward | copy | control | submission | service",
  "scope_role": "layer | attention | embedding | sample | model_body | segment | host_read | ...",
  "site_class": "layer/dense_gqa_h32_kv8_d128 | layer/moe_e128_k8 | segment/prebuilt_prepare | ...",
  "implementation": "sglang.srt.models.qwen2.Qwen2DecoderLayer",
  "phase": "prefill | decode | mixed | idle | none",
  "cut_tag": "whole | entry->comm:all_reduce#0 | comm:all_reduce#0->exit | ...",
  "transport": null  // 仅 transfer / collective 非空：{operation, direction?, channel?, members?, dtype, caller?}
}
```
- **`site_class` 的第一性原理收益**：
  - 同构 Decoder Layer（如 Qwen3-8B 的 36 层）具有完全相同的 `(scope_role, implementation, static_module_geometry)`，天然共享同一个 `WorkSignature`（36 倍样本自动合池，无需任何启发式 `pooling.py` 补丁）；
  - 异构层（如 Dense 首层 vs MoE 后续层、不同滑窗注意力层）因静态几何不同自动分属不同 `site_class`，零错误混池；
  - 任何上游模板重构、父作用域增删兄弟调用，只要局部算子与切口不变，`WorkSignature` 恒定不变！
- **`cut_tag` 的稳定性**：由该作用域内部切分出此段原子工作的前后语义边界角色（`entry`/`exit`/`child:<role>#k`/`comm:<op>#k`/`wait:<kind>#k`）决定，彻底摆脱易碎的整数下标 `interval`。
- **成本域 `CostDomain` 正交拆分**：
  - **本地计算/主机域（`scope = "local"`）**：由 `(framework, framework_revision, platform, device, runtime_version, torch_version, dtype, attention_backend, load_format, model_arch_digest)` 决定——**显式剥离 `rank` 与 `disaggregation_mode`**，从而天然复用跨 Rank 与 Prefill/Decode 共享的本地算子/主机原语（彻底消灭 `BatchHostReuse` 特判补丁 `sampling.py:213-271`！）。
  - **拓扑通信/传输域（`scope = "topology"`）**：在本地域之上绑定 `(physical_placement, observed_links, state_transfer_protocol, group_members)`，仅用于 `collective` 与跨卡 `transfer`。

#### 2. 干净物理特征 `WorkFeatures`（修复 `core/performance/work_features.cpp` 全量漏洞）
- **排除 MoE 本卡自环（`work_features.cpp:42-50`）**：`peer_rows` 严格过滤 `peer != group.rank`，区分 `peer.send_rows`（发往远端卡总行数）、`peer.recv_rows`（接收自远端卡总行数）与 `peer.active_peers`（非零通信远端卡数），不再把本卡片上自拷贝混入跨卡通信量。
- **补齐异步 DMA / PD KV 传输字节数**：所有 `transfer` 工作（无论同步 `copy` 还是异步 DMA / PD `kv_transfer` / CPU P2P）统一暴露 `transfer.bytes` 特征轴。
- **隔离静态容量参数（`work_features.cpp:70`）**：`kv_pages`、`slot_capacity`、`sequence_capacity`、`page_size` 等静态配置参数仅属于静态条件元数据，**严禁**漏入动态回归特征轴（除非显式声明为动态扫描算子维度）。
- **注意力精确物理特征**：统一提供 `query_tokens`（$\sum q_r$）、`kv_tokens`（$\sum (c_r + q_r)$）、`attention_pairs`（$\sum q_r (c_r + q_r)$）、`members`（批大小）。

#### 3. 无死锁凸非负物理模型族与 100% 诚实有效边界（`src/shared/cost_families.json` + `service_model.cpp` + `host/performance/`）

1. **四个最小正交非负模型族**（C++ 端继续开启 `-ffp-contract=off` 保证与 Python IEEE-754 比特级等价）：
   - `constant`: $y = c_0\ (c_0 \ge 0)$
   - `linear_nnls`: $y = c_0 + \sum_{i=1}^k c_i x_i\ (c_0, c_i \ge 0)$ — 覆盖 1D 线性（`tokens`、`transfer.bytes`、`collective.elements`）与多元线性（`tokens + members`、`peer.send_rows + peer.recv_rows`）
   - `quadratic_tokens`: $y = c_0 + c_1 t + c_2 t^2\ (c_0, c_1, c_2 \ge 0)$ — Prefill 注意力 $O(N^2)$
   - `attention_tokens_pairs`: $y = c_0 + c_1 q + c_2 k + c_3 p + c_4 m\ (c_i \ge 0)$ — 统一 Prefill/Decode/Mixed 注意力
2. **修复 `lower <= 0` 与引入 NNLS + 多录音 LORO 交叉验证**：
   - `service_model.cpp:104` 与 `backends.py:104` 放宽为 `lower >= 0`（允许 `context_tokens == 0`、`peer.send_rows == 0`、`transfer.bytes == 0` 等合法物理零点）。
   - Python `backends.py` 拟合器改用严格**非负最小二乘（Lawson-Hanson NNLS）**（零外部重依赖或纯 `scipy.optimize.nnls` / 40 行确定性 Active-Set NNLS），彻底杜绝负斜率物理谬误，且不设置“零偏置强制死锁”。
   - 交叉验证策略：
     - 当存在 $\ge 2$ 个独立原始录音（`recording_id`）且不共享单一坐标时，执行 **Leave-One-Recording-Out (LORO) CV**；
     - 否则对去重后的离散坐标点（要求点数 $n_{\text{coords}} \ge d_{\text{active}} + 1$）执行 **Leave-One-Coordinate-Out (LOCO) CV**；
     - 同步检验设计矩阵列秩（SVD/QR）：若两动态轴在训练集中完全共线（rank-deficient），禁止拟合无法辨识的多余斜率，并在 `bounds` 中锁死未变化轴的 `[min, max]` 区间。
     - 选型准则：在所有通过相对误差门控且物理非负的候选族中，按参数维度升序选择**最简模型**（零过拟合）。
3. **100% 封死空 `bounds: {}` 静默外推后门（`service_model.cpp:144-150`）**：
   - **硬规则（C++ 与 Python 双端强制）**：
     - `ServiceModel::evaluate(signature, features)` 必须遍历 `features.axes` 中的**每一个动态特征轴 $a$**：
       - 若 `model.bounds` 中**缺少**轴 $a$，或 `features.axes[a] < lower` 或 `features.axes[a] > upper` → **立即返回 `EvaluationStatus::OutOfBounds`（触发 `cost_gap`）**！
       - **单点样本**：若某带动态轴的 `WorkSignature` 仅在单一坐标点 $(x_1, \dots, x_k)$ 上观测过，允许发布 `constant` 点模型，但其 `bounds` **必须精确锁死为 `{a_i: [x_i, x_i]}`**，只命中该精确坐标，对任何其他坐标 100% 诚实拒绝！
       - 仅当 `features.axes` 为空（真正零动态特征的固定操作）时，`bounds: {}` 才合法。
   - **C++ 与 Python 成本资产格式（`costs.json` v2）**：
     ```json
     {
       "schema_version": 2,
       "domains": [
         {
           "scope": "local",
           "domain": { "...": "..." },
           "models": [
             {
               "signature": { "kind": "device", "scope_role": "attention", "...": "..." },
               "signature_digest": "<64-hex>",
               "family": "attention_tokens_pairs",
               "axes": ["query_tokens", "kv_tokens", "attention_pairs", "members"],
               "coefficients": [12500.0, 42.1, 18.3, 0.015, 310.0],
               "bounds": {
                 "query_tokens": [1, 4096],
                 "kv_tokens": [1, 16384],
                 "attention_pairs": [1, 16777216],
                 "members": [1, 64]
               },
               "provenance": {"recordings": ["..."], "distinct_coords": 24, "cv_mape": 0.018}
             }
           ]
         }
       ]
     }
     ```

---

## 六、Stage 6 契约：声明式双库构建、零重放原语直驱采集、精炼三柱验证与 `< 5s` 契约自检体系

### 6.1 声明式双库构建与内容寻址缓存（`prologue library build / rebuild`）

1. 引入声明式库构建清单 `library-manifest.json`：
   ```json
   {
     "schema_version": 1,
     "framework": "sglang",
     "platform": "ascend",
     "sources": [
       {"id": "dense-tp2-anchor", "kind": "structure_capture", "path": "..."},
       {"id": "dense-tp2-timing", "kind": "timing_capture", "path": "..."},
       {"id": "local-primitives", "kind": "local_session", "path": "..."},
       {"id": "transport-cal", "kind": "transport_profile", "path": "..."}
     ],
     "bindings": [{"domain": {"...": "..."}, "workers": "dense-tp2-anchor", "imports": ["local-primitives"]}]
   }
   ```
2. **`prologue library build --manifest <manifest.json> --cache <cache-dir> --output <release-dir>`**：
   - 幂等、确定性编排：`RawCapture` →（按 `content_id(binary_sha256, raw_digest)` 命中内容寻址投影缓存）→ `CoarseGraph` + `TemplateLibrary` → `WorkSignature` 样本提取 → `FittedCosts` 拟合 → 原子发布不可变 `release` 目录。
   - 任何单源更新或引擎升级只需执行 `library rebuild`，自动增量复用未变源的投影缓存，彻底消灭手工拼接 6 条 CLI 导致的中间文件不一致。

### 6.2 零重放原语直驱采集（彻底取代 9,124 步重放与 `dense_worker` 硬限制）

将旧版碎片化采集规则收敛为**三层正交原语采集架构**：

1. **层级 1：无模型资源/分配器原语全分支微探针（`< 1s` 纯 CPU/轻池）**：
   - 彻底消灭 `recipes/scheduler.py:217-220` 在开启 RadixCache / chunked prefill / mixed batch 时回退到第 0 步全历史重放的灾难！
   - 直接实例化极简 SGLang 调度/内存池组件（无需加载大模型权重，`< 1s` 初始化），按设计好的状态转移表一次性穷举覆盖所有原语分支：
     - `PagedAllocator`: `alloc_extend`（短/长分支）、`alloc_decode`、`free`（单批/批量、`prepend` 与 `deferred_sorted` 两种回收模式，因已去除 `release_target_empty` 瞬态条件无需额外池空分支）、`merge_and_sort`；
     - `RadixCache` / `ChunkCache`: `match_prefix`（冷/部分/全命中/节点分裂）、`insert`、`evict`、`lock/unlock`；
     - `ScheduleBatch` 变换与 `prebuilt_*`（参数化 `members` 覆盖 `1, 2, 4` 即可验证通用行拷贝模板）。
2. **层级 2：正交微流锚点（Orthogonal Micro-Flow Anchors）**：
   - 对无法脱离开环模型的全局调度/通信拓扑结构，用最小正交短微流（例如 2–4 个请求覆盖 prefill、decode、mixed chunk、prefix hit、PP 流水线气泡、MoE 均衡/偏斜路由、PD 传输）完成结构捕获，每个微流仅耗时数秒而非全量重放。
3. **层级 3：跨 Rank 合组常驻算子批探针（Cross-Rank Batched Resident Operator Probe）**：
   - **解除 `contracts.py:54-57` `dense_worker` 硬限制**：按模型拓扑能力（`has_experts`、`pp_size`、`ep_size`、`disaggregation_mode`）声明支持矩阵，而非一刀切禁止 PP>1 / EP>1 / MoE / PD。
   - **修复会话碎片化（`recipes/services.py:24-25`）**：`session_key` 改为 `(local_compute_domain, topology_key, probe_kind)`，彻底剥离步号 `invocation` 与同构 `rank`，一次加载模型后常驻连续测量整个需求网格的 `(query_tokens, kv_tokens, attention_pairs, members)` / `peer_rows` / `collective_elements`！
   - **修复 `recipes/attention.py:180-198` 多成员反演**：显式将 `invocation["members"]` 纳入目标特征方程，用确定性整数拆分构造满足 `(members, kv_tokens, attention_pairs)` 的真实合法 batch 长度数组，彻底修复 `members >= 3` 非均匀批无法构造的缺陷。

### 6.3 精炼三柱验证体系与 `verify envelope --dry-run`

| 验证命令 | 职责与门控 | 关键进化（相比 `4bd4bca`） |
|---|---|---|
| **`verify source`** | 验证原始捕获 → 投影 → 原子粗化 → 模板库的物理忠实度与因果守恒 | 新增 Stage 1 粗化不变量独立核验（保护点完整、因果偏序守恒、零时间倒挂）；**删除** `LocalTemplateEvidence` C++ 同源循环自证（改用物理读回 + 清单摘要核验）。 |
| **`verify envelope`** | **0 卡秒 CPU 预检门控**（静态绑定 + 动态控制器干跑） | 新增 `--dry-run`：用统一常驻引擎在名义单位耗时下直接跑完目标工作负载的原生控制器，一次性暴露所有**未触达模板分支**与**超界 `WorkSignature` 成本缺口**，彻底消灭 `envelope.py:62` 盲区。 |
| **`verify structure`** | 测量条件驱动下的动作序、张量端口、KV/Slot 生命周期结构等价验证 | 对齐新版命名对象 `ActionLayout` 与唯一常驻 `serve` 会话。 |
| **`verify autonomous`** | 端到端闭环预测 vs 洁净 `timing` 原生参考基线（TTFT/TPOT/TPS MAPE & 跨配置排序） | 强制校验全栈 `specialization_loads == []`（Triton + ACLNN + ATB + HCCL）；输出 **Polling Cliff Margin** 归因段，量化微误差是否触碰轮询悬崖。 |
| ~~`verify fixed-graph`~~ | **彻底裁撤**（删除 `verification/fixed/` 全 11 文件） | 摆脱宿主机 `/proc` 命名空间与 192 核内核 wakeup 重放泥潭，回归最小清晰三柱。 |

### 6.4 `< 5s` 无 Mock 确定性契约自检体系（`tests/`）

**原则**：零外网、零 NPU、零 Docker、零 Mock 业务逻辑——直接编译运行真实 C++ 引擎核心与真实 Python 算法/契约代码，总运行时间严格 `< 5s`，成为 Stage 1–6 每步交付的强制门控。

```text
tests/
├── CMakeLists.txt                   # 注册 prologue_contract_tests (CTest, 链接 prologue_core + prologue_sglang)
├── engine/
│   ├── test_contracts.cpp           # JsonView/ContractError 路径报错、ContentDigest 与 Python 字节一致性、ActionLayout 对象校验
│   ├── test_coarsening.cpp          # C1–C4 粗化公理：乱序事件 ID、单入队锚点多核突发、3级管线单调性、扫描对称性、零 parts 不变量
│   ├── test_templates.cpp           # ContentDigest 模板索引、跨库去重/冲突报错、sglang_contract.json 嵌入完整性
│   ├── test_serving.cpp             # KvPool 状态位图防 double-free/非法释放、Timeline 同 ns 批量排空、pending/observation 保活、Polling Cliff Margin
│   └── test_performance.cpp         # WorkSignature 构造、WorkFeatures(MoE 去自环/DMA bytes/隔离容量)、严格拒绝空 bounds 外推、lower==0 支持、NNLS 求值精度
├── python/
│   ├── test_shared_contracts.py     # C++/Python cost_families.json & sglang_contract.json 双向一致性 + ContentDigest 跨语言字节对拍
│   ├── test_calibration.py          # PiecewiseAffineCalibration 漂移校正、插值界与异常单调性拒绝
│   ├── test_fitting.py              # NNLS 非负拟合、LORO/LOCO CV、共线秩检测、单点锁死 [v, v] 边界、与 C++ ServiceModel 求值比特级对拍
│   ├── test_sglang_clean_abi.py     # 静态断言 src/python 中 0 处 sys.settrace / sys._getframe / ast+exec / __new__ / AttentionReturned / EmbeddingReady；验证 pages.free 与 prebuilt_* 泛化条件
│   └── test_library_manifest.py     # 声明式 library build/rebuild 幂等性与内容寻址缓存命中验证
└── run_checks.sh                    # 唯一入口：cmake --build + ctest --output-on-failure + pytest -q tests/python（目标耗时 < 5s）
```

---

## 七、跨阶段实施依赖与接口锁死总览（Stage 1 → Stage 6）

| 阶段 | 锁死的前置输入契约 | 本阶段冻结并交付的权威产物 | `< 5s` 强制门控 |
|---|---|---|---|
| **Stage 1** | `docs/.../global-blueprint.md` | `JsonView`/`JsonWriter`/`ContractError`/`ContentDigest`/`OpaqueJson`；对象化 `ActionLayout`；原子 `GraphCoarsening`（C1–C4，零 `parts`） | `test_contracts` + `test_coarsening` |
| **Stage 2** | Stage 1 `ContentDigest` & 原子 `CoarseGraph` | 裁撤 `supplement.cpp` / `ObservedBranch`；`src/shared/sglang_contract.json` 双端生效；消灭 AST `exec`、`settrace`、`_getframe`、`pages.free` 空切口、`prebuilt_*` `eq(members, K)` | `test_templates` + `test_shared_contracts` + `test_sglang_clean_abi` |
| **Stage 3** | Stage 2 参数化模板与干净控制钩子 | 唯一常驻 `serve` 与 `PredictionSession`（删 `serve-batch` / `stdio` / $O(T)$ `replay`）；`KvPool` 页位图；同 ns 排空 + 显式保活；Polling Cliff Margin；优雅超时与只读挂载二进制 | `test_serving` |
| **Stage 4** | Stage 1 原子粗图 + Stage 3 统一控制流 | 加固 `native_calls.cpp` + 无锁 `runtime_timing.cpp`；裁撤 `dumper.patch` & 192 核 `perf_event_open`；2 模（`structure`/`timing`）+ 统一 `PiecewiseAffineCalibration` + 全栈冷编译监控 + 删 `host_timing.py`/`alignment.py`/异常劫持/`__new__` | `test_calibration` + 探针编译与单测 |
| **Stage 5** | Stage 1 `ContentDigest` + Stage 4 洁净样本 | `WorkSignature` 窄契约（废除 `(TemplateDefinition JSON, interval)`）；洁净 `WorkFeatures`；NNLS + LORO/LOCO CV + 秩校验 + 100% 拒绝空 `bounds` 外推；C++/Python 比特级求值对拍 | `test_performance` + `test_fitting` |
| **Stage 6** | Stage 1–5 全部冻结契约 | 声明式 `library build`/`rebuild`；无模型原语微探针 + 正交微流 + 跨 Rank 合组常驻算子探针；精炼三柱 `verification/`（删 `verification/fixed/` & `LocalTemplateEvidence`，升级 `envelope --dry-run`）；更新 `docker/`、`example/`（删 `benchmark_speedup/stage2.py`）、`docs/design/` | `tests/run_checks.sh` 全绿（`< 5s`） |
