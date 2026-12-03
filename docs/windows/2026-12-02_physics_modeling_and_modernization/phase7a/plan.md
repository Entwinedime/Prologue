# Phase 7A 详细实施计划（定稿）：Python 公共底座、平台/运行时底层与 SGLang 控制面重建

**窗口**：`2026-12-02_physics_modeling_and_modernization`  
**基线提交**：`b098920`（分支 `physics-modeling-and-modernization`，Phase 5 验证清场与 Phase 6 C++ 引擎瘦身均已 PASS）  
**权威依据**：`AGENTS.md`、`swarm-workflow.md` §4 四层宪法、`phases/phase-7a-python-core-platform-control-rebuild.md`、`python-dev` / `codebase-design` / `ponytail`  
**代码闭包（基线 75 文件 / 15,018 LOC）**：
- `src/python/prologue/common/`（8 文件 / 1,091 LOC）
- `src/python/prologue/workers/` + `src/python/prologue/integrations/{__init__.py,bindings.py,frameworks/__init__.py}`（8 文件 / 160 LOC）
- `src/python/prologue/integrations/runtimes/`（5 文件 / 982 LOC）
- `src/python/prologue/integrations/platforms/`（24 文件 / 6,595 LOC）
- `src/python/prologue/integrations/frameworks/sglang/{__init__.py,abi/}`（7 文件 / 574 LOC）
- `src/python/prologue/integrations/frameworks/sglang/shared/`（11 文件 / 3,079 LOC）
- `src/python/prologue/integrations/frameworks/sglang/control/`（11 文件 / 2,511 LOC）
- `docker/images/control/Dockerfile`（1 文件 / 26 LOC）

---

## 一、第一层（Big Picture）：单向静态架构、三镜像隔离与主线契约

### 1.1 目标单向静态依赖拓扑

全仓仅存在单一框架（`sglang`，锁定上游修订 `4e155ecc31af486c2878af4943a41c8378f69525`）、单一硬件平台（`ascend`）与单一张量运行时（`pytorch`）。本阶段彻底拆除全部 7 层单实现动态路由与懒加载代理，构建清晰、无环、100% 静态导入的五层结构：

```text
Layer 0 — 纯标准库公共底座（零 torch / 零 ascend / 导入期零磁盘 I/O）
  prologue.common.workload                                  ← 三镜像共享（唯一打入 control 的 common 业务模块）
  prologue.common.{io, cost, capture, timing}               ← 仅 sglang / modeling（绝不打入 control）

Layer 1 — 纯静态平台常量与 SGLang 静态 ABI（零 torch / 零 torch_npu）
  prologue.integrations.platforms.ascend.spec               ← 纯标准库 AscendSpec + ASCEND 常量（唯一打入 control 的 ascend 文件）
  prologue.integrations.frameworks.sglang.abi.{symbols, hooks}

Layer 2 — 按运行镜像物理切分的运行时与 Ascend 平台层
  [control + sglang + modeling 共享]
    prologue.integrations.runtimes.pytorch.shared           ← 仅 CpuTransfer（延迟 import torch.distributed，零 common.cost）
  [control 专属]
    prologue.integrations.runtimes.pytorch.control          ← MetadataWork / TensorValues / CpuCollectives / CpuPointToPoint
  [sglang 专属]
    prologue.integrations.runtimes.pytorch.capture          ← TensorBoundaries / NativeSignals / GlooTiming / CpuProtocol
    prologue.integrations.platforms.ascend.runtime.profiling ← 延迟 import torch/torch_npu；承载 --local-shards 权重桥与双模探针
  [sglang + modeling 共享（零顶层 torch / torch_npu）]
    prologue.integrations.platforms.ascend.{clock, placement, trace_store}
    prologue.integrations.platforms.ascend.runtime.export   ← 纯 AscendExport（原 sampling.py 瘦身更名，零顶层 torch）
    prologue.integrations.platforms.ascend.analysis.{trace, commands, spans, queue_dependencies, observation}
  [modeling / Host 专属（零顶层 torch / torch_npu）]
    prologue.integrations.runtimes.pytorch.protocol         ← CpuProtocolWork 及强类型记录（从 shared.py 剥离，不入 control/sglang）
    prologue.integrations.platforms.ascend.host.{deployment, alignment, collectives, services}

Layer 3 — SGLang 共享控制契约与无卡控制面
  prologue.integrations.frameworks.sglang.shared.{configuration, layouts, batches, calls, transport, resources, selection, disaggregated_calls}
  prologue.integrations.frameworks.sglang.shared.lowering   ← 非控制面下降与分析（绝不打入 control）
  prologue.integrations.frameworks.sglang.control.{entry, workers, pipeline, flow, broker, resources, scheduler, pd}

Layer 4 — 薄静态 Worker 入口（保留 CLI / ENTRYPOINT / setuptools plugin 契约）
  prologue.workers.{control, capture, plugin}               ← 直接静态导入目标入口，零 registry/route
```

### 1.2 三镜像严格物理隔离矩阵

| 镜像（Python 基线） | 物理内容边界 | 硬禁止泄漏（验证门禁强制断言） |
| :--- | :--- | :--- |
| **`prologue-control:ubuntu22.04`**（Py 3.11.15，`torch 2.10+cpu`，无 NPU） | 仅显式复制 `prologue/__init__.py`、`common/{__init__,workload}.py`、`workers/{__init__,control}.py`、`integrations/{__init__,frameworks/__init__,frameworks/sglang/__init__,platforms/__init__,runtimes/__init__}.py`、`platforms/ascend/{__init__,spec}.py`、`runtimes/pytorch/{__init__,shared,control}.py`、`sglang/abi/`、`sglang/shared/`（排除 `lowering.py`）、`sglang/control/`；共 **36 个 `.py`（24 实质模块 + 12 `__init__.py`）** | 卸载 `torch-npu` / `flash-attn-npu` / `prologue-collection`；物理不存在 `common/{io,cost,capture,timing,observation,control_peer}.py`、`integrations/bindings.py`、`workers/registry.py`、`runtimes/pytorch/{capture,protocol}.py`、`platforms/ascend/{backend.py,clock.py,placement.py,trace_store.py,runtime,analysis,host,reference}`、`sglang/shared/lowering.py`、`sglang/{observation,acquisition}`；全量导入控制面后 `torch_npu` 未安装且不在 `sys.modules` |
| **`prologue-sglang:ubuntu22.04`**（Py 3.11.15，Ascend 910B + 探针） | 含 `common/{io,cost,workload,capture,timing}`、`workers/{capture,plugin}`、`platforms/ascend/{spec,clock,placement,trace_store,runtime/,analysis/}`、`runtimes/pytorch/{shared,capture}`、`sglang/{abi,shared,observation}` | 不含已删除的 `bindings.py`、`backend.py`、`workers/registry.py`、`platforms/ascend/reference/`、`runtime/sampling.py`；不含 `sglang/control/`、`runtimes/pytorch/{control,protocol}.py`、`platforms/ascend/host/` |
| **`prologue-modeling:ubuntu24.04`**（Py 3.12.3，无 `torch`、无 `torch_npu`） | 运行宿主编排、性能拟合、`verification/`、离线分析与 `acquisition/`（同时兼容 `example/coarse_graph/run.py` 在 `prologue-control` 容器内挂载 `src/python` 执行 `python3 -m prologue`） | 所有 `common/*`、`platforms/ascend/{spec,clock,placement,trace_store,runtime/export,host/*,analysis/*}`、`runtimes/pytorch/{shared,protocol}`、`sglang/abi/symbols`、`sglang/shared/{configuration,layouts,lowering}`、`sglang/acquisition/*`、`host/*`、`verification/*` 在**导入期严格零 `torch`、零 `torch_npu`、零磁盘 I/O** |

### 1.3 必须守住的主线契约与 Phase 7B / 8 衔接边界

1. **`--local-shards` 单卡分片模拟全链路支持（绝不误删）**：
   - `platforms/ascend/runtime/profiling.py` 提供 `npu_api()`、`load_weight_bridge()`（加载 `/opt/prologue/lib/libprologue_ascend_weights.so`）与 `move_weight(tensor, backing, to_device)`（调用 `torch.ops.prologue_ascend.move_weight_`），且**全部延迟导入 `torch` / `torch_npu`**，使模块在无卡 `runc` 环境下可安全静态导入；
   - `platforms/ascend/placement.py` 完整保留 `WorkerPlacement.{select,bind_memory,bind_worker}` 与 NUMA `MPOL_BIND`；
   - `platforms/ascend/host/deployment.py` 完整保留 `single_device` 分支（`ASCEND_VISIBLE_DEVICES`、`--network bridge`、`--cap-add SYS_NICE`、`host_timing` 时 `--cap-add PERFMON --ulimit memlock=-1:-1`）；
   - `common/capture.py` 完整保留 `ProfileWindow(observed, replay=...)` 与 `CapturedWorkers` 对 `single_device` / `profile_windows` 的支持；
   - `platforms/ascend/analysis/spans.py` 完整保留 `local_peer_services`（`local_exchanges` → `peer_transport` / `peer_collective`）。
2. **Phase 3 轻量 `--performance-timing` 与 `--host-timing` 双模采集**：
   - `platforms/ascend/runtime/profiling.py` 完整保留 `AscendHostProfile`、`AscendThreadActivity`、`AscendLightweightProfile`、`AscendSpecializations`、`NativeBridge`、`ClockCheckpoints`；
   - `platforms/ascend/runtime/export.py` 完整保留 `AscendExport.{command,run,export_profile,performance,sdk_workspace}`；
   - `runtimes/pytorch/capture.py` 完整保留 `GlooSample`、`GlooTiming`、`CpuProtocol(transport_timing=...)`（`sglang/observation/host_timing.py` 在 `--host-timing` 下实打实使用 `transport_timing=True`）；
   - `runtimes/pytorch/protocol.py` 完整保留 `CpuProtocolWork` 供 `sglang/acquisition/host_samples.py` 读取 Gloo 传输耗时。
3. **既有模板库 3 条已发布 `implementation` 标识字符串逐字保留**：
   - 合并或重排模块时，以下 3 处对外发布标识字符串必须逐字不变，确保已有 `data/physics-probing/phase2/libraries/` 及 PD 模板 0 `template_gap`：
     1. `"prologue.integrations.frameworks.sglang.host_reads.HostReads.invoke"`（迁入 `shared/transport.py::HostReads.invoke`）
     2. `"prologue.integrations.frameworks.sglang.disaggregated_calls.MetadataCalls.access"`（保留于 `shared/disaggregated_calls.py`）
     3. `"DisaggregatedCalls.read_reservation_indices"`（保留于 `shared/disaggregated_calls.py`）
4. **跨镜像修订核验与 C++ `StreamPeer` 协议闭环**：
   - `sglang/abi/symbols.py` 定义 `SGLANG_REVISION = "4e155ecc31af486c2878af4943a41c8378f69525"` 与 `image_revision() -> str`（读取镜像 `ENV PROLOGUE_SGLANG_REVISION`，缺省仅在纯单测环境回落至 `SGLANG_REVISION`）；`control/workers.py` 继续执行镜像 `runtime` 与模板库 `source["instances"][*]["runtime"]` 的真实边界比对；
   - 控制面彻底移除 `--platform-domain` CLI 参数与 `PROLOGUE_PLATFORM_DOMAIN` 环境变量，`ControlPeer` JSONL 帧、`--batch` `reset`/`reset_done`/`close` 协议与 Phase 6 C++ `StreamPeer` 保持逐字节一致。
5. **留待 Phase 7B 拆除的过渡组件**：
   - `platforms/ascend/analysis/commands.py::ScopedTasks` 与 `sglang/shared/lowering.py::AttentionCatalog` 仍被尚未改造的 `observation/{entry,layout,model_samples,receiver_samples,scheduler_samples}` 及 `acquisition/{bindings,sampling,recipes/scheduler}` 调用。Phase 7A 将 `AttentionCatalog` 剥离出控制面至 `shared/lowering.py` 并精简 `ScopedTasks` 内部防御，留待 Phase 7B 随旧 attention/model 配方整体退场。

---

## 二、第二层（高门槛删减清单，坚决零历史兼容）

本阶段整块拆除以下 8 类冗余功能、伪抽象、死生产链与碎片文件，绝不保留兼容别名或转发壳：

| 编号 | 删除 / 拆并目标 | 基线体量与污染 | 替代方案与去向 |
| :---: | :--- | :--- | :--- |
| **D1** | **7 层单实现动态路由与伪抽象**<br>`integrations/bindings.py`<br>`common/components.py`<br>`common/interfaces.py`<br>`workers/registry.py`<br>`platforms/ascend/backend.py`<br>`sglang/abi/registry.py`<br>`sglang/abi/profiles/*`<br>`--platform-domain` / `PROLOGUE_PLATFORM_DOMAIN` | 8 文件 / 515 LOC + 12 `raise`；`ContextVar` 全局路由、`pkgutil.iter_modules` 包扫描、4 个单实现 `Protocol`、`Component` 懒加载描述符、`RuleName` 描述符、600 字节 JSON CLI 透传与重复 161 字段 profile | 全部删除。静态常量收归 `platforms/ascend/spec.py`（`AscendSpec` + `ASCEND`，含 `image_tag`/`profile_glob`/`expert_environment`，不含已废弃的 `native_symbols`）；`SGLANG_REVISION` + `image_revision()` + `SYMBOLS`（直接含 4 个 Ascend 符号）+ `resolve()` 收归 `sglang/abi/symbols.py`；`workers/{control,capture,plugin}.py` 改静态导入；`RuleName` 改直白字符串常量；`control/entry.py` 与 `acquisition/target.py` 删去 `--platform-domain` |
| **D2** | **无主重型参考验证子树**<br>`platforms/ascend/reference/{__init__,recording,verification}.py` | **3 文件 / 1,431 LOC / 7 `raise` / 88 `.require(`**；Phase 5 撤除旧验证后全仓 **0 外部调用方** | 整目录彻底删除 |
| **D3** | **仅服务 `reference/` 与旧自审的死生产链**<br>`trace_store.py`：`EVENT_WAITS`、`RawTraceIndex` 独立基类、`reserved_host_intervals()`、`dequeued_intervals()`、`host_interval()`<br>`analysis/commands.py`：`StreamCommands.evidence()`、`self.effects`、`covered`<br>`analysis/observation.py`：`result["native_effects"]`、`repeated_host_waits` 写出<br>`analysis/queue_dependencies.py`：`self.repeated_host_waits` | ~285 LOC 死代码与单子类继承（经全仓 Python + C++ grep 核实：`SdkRecording` 删除后 `RawTraceIndex` 仅剩 `AscendTrace` 唯一子类；`EVENT_WAITS`/`native_effects`/`StreamCommands.evidence`/`repeated_host_waits`/`reserved_host_intervals`/`dequeued_intervals` 仅由 `reference/` 或死方法 `host_service_positions` 消费） | 全部删除；将 `RawTraceIndex` 有效主体直接并入 `analysis/trace.py::AscendTrace` |
| **D4** | **`--service-reference` 平台与薄跨闭包残留分支**<br>`host/deployment.py`：`detailed_timing`<br>`runtime/profiling.py`：`AscendMarkers` 的 `detailed_timing`/`specializations`/`activity`/`host_observation["activity"]`<br>`analysis/observation.py`：`activity_path`/`host_service_positions()`<br>`host/services.py`：`ObservedServices` 的 `host_bursts`/`host_positions`/`host_service()` | ~115 LOC 死分支与零调用方法（经实查 `ObservedServices.host_service()` 全仓 0 调用方；`--host-timing` 使用独立 `AscendHostProfile` + `HostCostSamples`，不依赖上述任何路径） | 全量删除；同步在 `host/cli/commands/capture.py`、`sglang/acquisition/bindings.py`、`sglang/observation/{entry,native_session,plugin,observers,window}.py` 移除对应 `--service-reference` / `detailed_timing` / `activity` 透传，避免留下失效的僵尸 CLI 开关 |
| **D5** | **重复拷贝探针 `TensorCopySamples`**<br>`platforms/ascend/runtime/sampling.py`：`CopySampleSpec` + `TensorCopySamples` | **146 LOC / 4 `raise` / 2 `isinstance` / 2 `type() is`**；与 Phase 2 `h2d_copy`/`d2h_copy` 原语重复的旧孤立拷贝探针 | 整块删除；同步在 `observation/probes/model.py` 删除 `--local-copy` 条目，并在 `acquisition/{contracts,evidence,sampling,recipes/models}.py` 摘除无法运行的 `LocalCopies` / `CopyOperand.{operand,matches,point}` 死挂钩（`contracts.py` 仅保留 3 行 `runtime_identity(domain)` 供 `recipes/attention.py` 过渡至 Phase 7B） |
| **D6** | **手写 JSON 流式解析器 `sdk_trace_array` + `AscendTransportProfile` 潜伏缺陷修复**<br>`platforms/ascend/runtime/sampling.py:178-224` (`sdk_trace_array`)<br>`platforms/ascend/host/services.py:137` (`AscendTransportProfile.__init__`) | `sdk_trace_array` 为 47 行手写字符状态机含 7 处 `raise`（CANN `msprof` 自身已分片且 `trace_store.py` 对更大的合并 `trace.json` 直接 `json.loads`）；`AscendTransportProfile` 直接迭代 `json.loads(trace.read_text())` 会在新版 `{"prune":...,"framework":...,"device":[[...]]}` 打包格式上崩溃 | 删除 `sdk_trace_array`，`AscendExport.performance` 改为 `json.loads(Path(file).read_bytes(), parse_float=str)`；`sampling.py` 瘦身更名为 **`runtime/export.py`**（~145L，0 `raise`）；`AscendTransportProfile` 用 2 行统一兼容打包对象（`data["device"]` 展平）与数组格式 |
| **D7** | **跨镜像混装拆离（控制面零污染）**<br>`common/observation.py`（482L 四域混装）<br>`runtimes/pytorch/shared.py`（混入 `CpuProtocolWork` + `common.cost`）<br>`sglang/shared/{batches,configuration,pipeline_calls,resources}.py` 非控制面代码 | 控制面镜像被迫打包 48 个 `.py` 含 `common/{io,cost,observation}` 与非控制面下降分析逻辑 | ① `common/observation.py` 拆为 `common/capture.py` + `common/timing.py`（均不入 `control`）；② `runtimes/pytorch/shared.py` 仅留纯 `CpuTransfer`，宿主侧 `CpuProtocolWork` 拆至 `runtimes/pytorch/protocol.py`（切断 `common.cost` 依赖，不入 `control`/`sglang`）；③ `SourceLayout` + `ResourceInputs.scopes` + `BatchOperands` + `bind_location_rows` + `model_padding_guards` + `AttentionCatalog` + `stream_declarations` 剥离至 `sglang/shared/lowering.py`（绝不入 `control`） |
| **D8** | **碎小文件深模块压平**<br>`common/control_peer.py` + `control/native_declarations.py`<br>`control/pipeline_signals.py` + `workers.py` PP 类<br>`control/requests.py`<br>`sglang/shared/{kv_layout,expert_layout}.py`<br>`sglang/shared/{metadata_calls,pipeline_calls}.py`<br>`platforms/ascend/analysis/call_ports.py` | 多组 34–206 行单调用方或强耦合薄文件，跨文件跳转琐碎且存在 `flow <-> requests` 双向纠缠 | ① `ControlPeer` + `CpuDeclarations` 并入 `control/entry.py`（~105L）；② `PipelineSignals` + `TransferWork`/`PipelineTransfers` 合并为 `control/pipeline.py`（~180L），`control/workers.py` 纯化为进程监管；③ `requests.py` 全量并入 `control/flow.py`（~310L）；④ `kv_layout` + `expert_layout` 合并为 `shared/layouts.py`（~190L）；⑤ `metadata_calls` + `pipeline_calls`（移出 `stream_declarations`）合并为 `shared/transport.py`（~285L）；⑥ `call_ports.py` 并入唯一调用方 `analysis/observation.py` |

---

## 三、第三层：代码精简度、校验所有权边界与校准预算

### 3.1 单一校验所有权三分表（守住真边界，清光兄弟猜忌）

| 类别 | 处理原则 | Phase 7A 具体归属 |
| :--- | :--- | :--- |
| **A. 真实外部用户输入 JSON 边界** | **保留语义校验，收敛机械样板（零 `type() is`）** | `sglang/shared/configuration.py`（`NativeConfiguration` / `ServingInput` / `CaptureInput`）、`common/workload.py`（词表容量、前缀环/超长、EP 路由相对模型层数覆盖）、`platforms/ascend/host/deployment.py`（`deployment.json` 用户配置）。统一抽取极简辅助函数（如 `_positive_int` / `_is_int` 使用 `isinstance(v, int) and not isinstance(v, bool)`），删去重复的 `keys() - allowed` 白名单与逐字段 `type(x) is not int` 样板 |
| **B. 真实硬件 / OS / C-ABI / CANN SDK / 第三方框架边界** | **必须保留（Never Cut）** | `control/entry.py`（`ControlPeer` `EOFError`、`DeclarationDriver.reject`）、`common/timing.py::DeviceCalibration` 与 `platforms/ascend/clock.py`（硬件时钟单调与区间反演）、`platforms/ascend/placement.py`（`sysfs`/`sched_setaffinity`/`set_mempolicy` OS 错误）、`platforms/ascend/runtime/profiling.py`（ctypes 探针 / ACL 返回码、`raise self.error`）、`runtimes/pytorch/capture.py::GlooTiming`（`libprologue_gloo.so` 返回码）、`runtimes/pytorch/control.py`（非 CPU 张量或不支持规约进入 CPU 集合的 PyTorch ABI 护栏）、`platforms/ascend/{trace_store,analysis/*}.py`（`call.result != 0`、`DeviceTaskIntervals` 缺失、`QueueSlots.prove_group` 与 SDK/驱动真实并发歧义）、`sglang/control/workers.py`（跨镜像 `runtime` 版本核验、`SessionReset`、`NativeStopped` 传播）、`sglang/control/flow.py`（`zmq.Again` 控制流）、`sglang/control/resources.py`（`UnexecutedModel.forward`、`PrefixCache.reset`）、`sglang/control/pd.py`（MHA/无辅助状态池能力守卫）、`sglang/control/broker.py`（`SessionReset`、断连 `EOFError`、未完成收尾异常） |
| **C. 同仓兄弟猜忌与重复自查** | **彻底清除** | ① **全闭包清零 `.require(`（88 → 0）与 `type(...) is`（21 → 0）**；② `common/cost.py::WorkCatalog`（3 处对自家 C++ 引擎刚产出的 `graph`/`identities` 复查）；③ `common/capture.py`（`CapturedWorkers` 6 处对自家 `capture.json` 的 `raise`/`type() is`、`CapturedCall`/`SemanticCapture` 字符串枚举白名单与 `isinstance(v, int/bool)` 盘查，改用 `PortDirection`/`PortUse` `StrEnum`）；④ `common/workload.py`（与 `ServingInput` 重复的 JSON 结构/类型盘查及内部 `layers` 复查，`raise` 从 25 降至 ~10）；⑤ `runtimes/pytorch/protocol.py`（对自家 `libprologue_gloo.so` JSON 的 6 处 `raise` + 4 处 `type() is`）；⑥ `runtimes/pytorch/control.py`（`CollectiveCalls`/`PointToPointCalls`/`MetadataWork` 之间 ~10 处同容器 Pipe 兄弟 `raise`）；⑦ `runtimes/pytorch/capture.py`（`TensorBoundaries`/`NativeSignals`/`CpuProtocol` ~5 处内部状态自查）；⑧ `platforms/ascend/{trace_store,analysis/*,host/*}.py`（对自家 `rank-{rank}.json`/`AscendMarkers`/`SemanticCapture`/`facts`/`graph` 的 `type(tasks) is not int`、重复 marker/scope/thread/point/window/负值前缀盘查约 35 处）；⑨ `sglang/abi/hooks.py`（`HookSpec.__post_init__` 3 处自查）；⑩ `sglang/shared/{layouts,selection,batches,disaggregated_calls}.py`（`MhaKvLayout.read`/`KvBufferAddresses` 内部盘查、`AllocationABI` 单实现自检）；⑪ `sglang/control/{broker,pd,resources,scheduler,workers,flow}.py`（`scheduler.py` 传入 `ServerArgs` 后立刻回查 `tp_size`/`mixed_batches`/`expert_layout` 等 5 处、`broker.py` 6 处同容器内部协议盘查、`pd.py` 9 处同容器 P/D 兄弟互查、`resources.py` `PrefixCache.build` 4 处自查、`flow.py` `advance["kind"]` 兄弟盘查） |

### 3.2 校准瘦身指标总账（精确算术对齐，严禁为压行数牺牲空行或类型标注）

| 子系统 | 文件数（前 → 目标） | LOC（前 → 目标区间） | `raise`（前 → 上限） | `isinstance`（前 → 上限） | `type() is`（前 → 目标） | `.require(`（前 → 目标） |
| :--- | :---: | :---: | :---: | :---: | :---: | :---: |
| `common/` | 8 → 6 | 1,091 → 700–790 | 51 → ≤ 18 | 21 → ≤ 4 | 6 → 0 | 0 → 0 |
| `workers/` + `integrations/` 根 | 8 → 6 | 160 → 35–45 | 5 → 0 | 1 → 0 | 0 → 0 | 0 → 0 |
| `runtimes/` | 5 → 6 | 982 → 720–830 | 30 → ≤ 10 | 1 → ≤ 1 | 4 → 0 | 0 → 0 |
| `platforms/` | 24 → 19 | 6,595 → 3,800–4,350 | 134 → ≤ 62 | 13 → ≤ 6 | 4 → 0 | 88 → 0 |
| `sglang/{__init__,abi/}` | 7 → 4 | 574 → 300–350 | 5 → 0 | 3 → ≤ 2 | 0 → 0 | 0 → 0 |
| `sglang/shared/` | 11 → 10 | 3,079 → 2,350–2,650 | 56 → ≤ 25 | 19 → ≤ 10 | 7 → 0 | 0 → 0 |
| `sglang/control/` | 11 → 9 | 2,511 → 1,950–2,250 | 43 → ≤ 18 | 4 → ≤ 4 | 0 → 0 | 0 → 0 |
| `docker/images/control/Dockerfile` | 1 → 1 | 26 → 26–32 | 0 → 0 | 0 → 0 | 0 → 0 | 0 → 0 |
| **Phase 7A 闭包总计** | **75 → 61（-18.7%）** | **15,018 → 9,900–11,300（-25% ~ -34%）** | **324 → ≤ 125（目标 95–120，-61% ~ -71%）** | **62 → ≤ 24（目标 14–22，-61% ~ -77%）** | **21 → 0（-100%）** | **88 → 0（-100%）** |

> **附加量化红线**：`from __future__ import annotations` 文件数 **19 → 0**；全闭包单文件最大连续非空行数 **162 → ≤ 30**；`prologue-control` 镜像内打包 `.py` 总数 **48 → 36**（24 实质模块 + 12 `__init__.py`，0 非控制面模块）。

---

## 四、第四层：现代 Python 3.11 优雅设计与视觉呼吸感规范

1. **严格锁定 Python 3.11 语法基线**（同时运行于 `prologue-control`/`prologue-sglang` Python 3.11.15 与 `prologue-modeling` Python 3.12.3）：
   - **积极采用**：内置泛型（`list[T]`, `dict[K, V]`, `tuple[T, ...]`）、`X | Y` 联合类型、`@dataclass(frozen=True, slots=True)`、`enum.StrEnum`、`match` / `case` + `typing.assert_never`、`typing.Self`、`typing.TypeAlias`（如 `JsonObject: TypeAlias = dict[str, Any]`）、`pathlib.Path` 与显式 `encoding="utf-8"`。
   - **严禁使用（Python 3.12+ 专属）**：PEP 695 `type X = ...` / `def f[T](...)`、`typing.override`、PEP 701 嵌套同引号/反斜杠 f-string、`itertools.batched`、`Path.walk`。
   - **彻底清零 `from __future__ import annotations`（19 → 0）**：偶发前向引用直接加引号或用 `Self`。
2. **明确类型与 `StrEnum` / `match` 建模落点**：
   - 新增 `StrEnum`：`PortDirection` / `PortUse`（`common/capture.py`）、`HookMode`（`sglang/abi/hooks.py`）、`CollectiveKind`（`runtimes/pytorch/control.py`）；
   - 新增冻结值对象：`AscendSpec`（`platforms/ascend/spec.py`）与各内部记录补全 `@dataclass(frozen=True, slots=True)`；
   - `match` / `case` 清晰分发：`common/cost.py::_identity_value`、`common/capture.py::ScopeParameters.resolve`、`runtimes/pytorch/control.py::CollectiveCalls.post`、`sglang/control/broker.py::NativeCalls.{receive_worker,receive_core}`、`sglang/control/pd.py::NativePdBackend.exchange`；
   - 全闭包公共类/函数补齐准确类型标注，`Any` 仅限外部 JSON / PyTorch / SGLang 反射边缘。
3. **段落空行与视觉呼吸感硬规范**：
   - 导入固定分三段（标准库 / 第三方 / `prologue` 本地），段间单空行；
   - 消灭两处历史超长代码墙：① `sglang/abi/symbols.py` 中 161 个符号字段按领域（Scheduler / Batch & Request / Memory & KV / Model & MoE / Parallel & PP / PD Disaggregation / Hooks & Plugin / Ascend Platform）以单行注释标题 + 空行分组（每组 ≤ 20 行）；② `platforms/ascend/runtime/export.py::AscendExport.performance`（原 `sampling.py:99-142` 的 44 行连续非空行墙）拆出清晰的段落空行或小辅助函数；
   - 收拢 `sglang/control/scheduler.py` 顶部 10 段冗余双空行 `resolve()` 绑定；
   - 任意文件**最大连续非空行 ≤ 30 行**；长函数按逻辑步骤（参数准备 / 状态更新 / 核心循环 / 返回发布）以单空行分段，禁止无谓双空行，注释仅以单行解释 *why*（物理约束、上游 SGLang/CANN 边界特质、因果不变量）。

---

## 五、100% 文件级处置清册（全部 75 基线文件 → 61 目标文件）

### 5.1 `src/python/prologue/common/`（8 → 6 文件）

| 基线文件路径 | 基线 LOC / `raise` | 处置 | 目标路径与核心动作 |
| :--- | :---: | :---: | :--- |
| `common/__init__.py` | 0 / 0 | 保留 | 保持空包标识 |
| `common/components.py` | 15 / 0 | **删除** | 拆除 `pkgutil.iter_modules` 动态发现（D1） |
| `common/control_peer.py` | 40 / 1 | **删并** | 全仓仅 `sglang/control/{entry,workers}` 使用，并入 `sglang/control/entry.py`（D8） |
| `common/interfaces.py` | 72 / 0 | **删除** | 删 4 个单实现 `Protocol`；静态常量归位 `platforms/ascend/spec.py`（D1） |
| `common/io.py` | 57 / 0 | 润色 | 补全 Py3.11 类型签名、显式 `encoding="utf-8"` 与段落空行（~55L，不打入 `control`） |
| `common/cost.py` | 128 / 3 | 瘦身 | `_identity_value` 改 `match`（去 3 `isinstance`）；清 `WorkCatalog` 3 处兄弟自查；补类型（~105L / 0 `raise`） |
| `common/observation.py` | 482 / 22 | **拆删** | 拆为两深模块（均不打入 `control`）：① **`common/capture.py`**（~185L / ~4 `raise`：`PortDirection`/`PortUse` `StrEnum`、`Parameter`、`ScopeParameters`、`CapturedCall`、`SemanticCapture`、`ProfileWindow`、`CapturedWorkers`，清光 `CapturedWorkers` 6 处及 `CapturedCall` 兄弟 `raise`/`type() is`）；② **`common/timing.py`**（~180L / 3 `raise`：`DeviceCalibration`、`merged`、`OccupiedIntervals`、`ThreadService`，保留硬件时钟标定不变量并去 `from __future__`） |
| `common/workload.py` | 297 / 25 | 瘦身 | 保留词表/前缀环/EP 路由真实外部语义边界；去 `from __future__`、JSON 形态重复检查与 `type() is`（~190L / ~10 `raise` / 0 `type() is`，打入 `control`） |

### 5.2 `src/python/prologue/workers/` 与 `integrations/` 根（8 → 6 文件）

| 基线文件路径 | 基线 LOC / `raise` | 处置 | 目标路径与核心动作 |
| :--- | :---: | :---: | :--- |
| `workers/__init__.py` | 0 / 0 | 保留 | 保持空包标识 |
| `workers/registry.py` | 10 / 0 | **删除** | 拆除动态入口转发（D1） |
| `workers/capture.py` | 11 / 0 | 重写 | 直接静态调用 `sglang.observation.entry.main()`（~9L） |
| `workers/control.py` | 11 / 0 | 重写 | 直接静态调用 `sglang.control.entry.main()`（~9L） |
| `workers/plugin.py` | 19 / 0 | 重写 | 读取 `PROLOGUE_GRAPH_SESSION` 后静态调用 `sglang.observation.plugin.install(description)`（~16L，保持 `pyproject.toml` 插件入口不变） |
| `integrations/__init__.py` | 0 / 0 | 保留 | 保持空包标识 |
| `integrations/bindings.py` | 109 / 5 | **删除** | 彻底拆除 `Route`/`ContextVar`/`use_route`/`device_runtime`/`platform_backend`/`platform_domain`/`RuleName`（D1） |
| `integrations/frameworks/__init__.py` | 0 / 0 | 保留 | 保持空包标识 |

### 5.3 `src/python/prologue/integrations/runtimes/`（5 → 6 文件）

| 基线文件路径 | 基线 LOC / `raise` | 处置 | 目标路径与核心动作 |
| :--- | :---: | :---: | :--- |
| `runtimes/__init__.py` | 0 / 0 | 保留 | 保持空包标识 |
| `runtimes/pytorch/__init__.py` | 1 / 0 | 保留 | 保持单行 docstring（严禁顶层 `import torch`） |
| `runtimes/pytorch/shared.py` | 221 / 7 | **拆分瘦身** | `shared.py`（~60L / 1 `raise`）仅保留 `CpuTransfer`（延迟 `import torch.distributed`，切断 `common.cost`，打入 `control`）；新增 **`runtimes/pytorch/protocol.py`**（~95L / 0–1 `raise`，不入 `control`/`sglang`）承载 `CpuTransferSpec`/`ProtocolInterval`/`TransportPost`/`ProtocolWorkRecord`/`CpuProtocolWork` 并清光 6 处兄弟 `raise` 与 4 处 `type() is` |
| `runtimes/pytorch/control.py` | 299 / 14 | 瘦身 | 引入 `CollectiveKind(StrEnum)` + `match`；清光 `CollectiveCalls`/`PointToPointCalls`/`MetadataWork` ~10 处同容器 Pipe 兄弟 `raise`，仅留真实 PyTorch ABI 护栏；补类型（~215L / ~3–4 `raise`） |
| `runtimes/pytorch/capture.py` | 461 / 9 | 瘦身 | 改导入 `common.capture.{ScopeParameters, SemanticCapture}`；保留 `GlooTiming` C-ABI 校验与 `CpuProtocol(transport_timing=...)`；去 `from __future__` 与 ~5 处内部状态自查（~370L / ~3–4 `raise`） |

### 5.4 `src/python/prologue/integrations/platforms/`（24 → 19 文件）

| 基线文件路径 | 基线 LOC / `raise` | 处置 | 目标路径与核心动作 |
| :--- | :---: | :---: | :--- |
| `platforms/__init__.py` | 0 / 0 | 保留 | 保持空包标识 |
| `ascend/__init__.py` | 1 / 0 | 保留 | 保持单行 docstring（严禁顶层导入 `runtime` 或 `torch_npu`） |
| `ascend/backend.py` | 95 / 1 | **删改** | 删除 `backend.py`；新建纯标准库 **`ascend/spec.py`**（~40L，`AscendSpec` + `ASCEND` 冻结常量含 `image_tag`/`profile_glob`/`expert_environment`，唯一打入 `control` 的 ascend 文件）；`npu_api()`/`load_weight_bridge()`/`move_weight()` 迁入 `runtime/profiling.py`；`kv_token_layout` 3 行纯算术内联至 `sglang/shared/layouts.py::MhaKvLayout.from_pool`（D1） |
| `ascend/clock.py` | 136 / 3 | 润色 | 更新 `DeviceCalibration` 导入至 `common.timing`；保留全部时钟标定保护，补全类型与空行（~125L / 3 `raise`） |
| `ascend/placement.py` | 107 / 9 | 瘦身 | 完整保留 NUMA/CPU 亲和、OS C-ABI 校验与 `--local-shards` 支持；精简重复分支，补 `encoding="utf-8"` 与类型（~95L / ~6 `raise`） |
| `ascend/trace_store.py` | 749 / 15 | **拆减瘦身** | 删 `EVENT_WAITS`、`reserved_host_intervals`、`dequeued_intervals`、`host_interval`；将 `RawTraceIndex` 有效主体迁并至唯一子类 `analysis/trace.py::AscendTrace`；去 `from __future__`、`NativeCall.read` `type(tasks) is not int` 与兄弟自查，保留 `DeviceTaskIntervals`/`QueueSlots` 真实 SDK 边界（~465L / ~5 `raise`） |
| `ascend/reference/__init__.py` | 0 / 0 | **删除** | 随 `reference/` 整目录删除（D2） |
| `ascend/reference/recording.py` | 346 / 6 | **删除** | 无主参考读取器（含 5 `.require(`），整文件删除（D2） |
| `ascend/reference/verification.py` | 1,085 / 1 | **删除** | 无主参考自查器（含 83 `.require(`），整文件删除（D2） |
| `ascend/runtime/__init__.py` | 0 / 0 | 保留 | 保持空包标识 |
| `ascend/runtime/profiling.py` | 564 / 15 | 瘦身 | **改为延迟导入 `torch`/`torch_npu`**（新增 `npu_api()`）；吸收 `load_weight_bridge()`/`move_weight()` 支撑 `--local-shards`；删 `AscendMarkers` 的 `detailed_timing`/`specializations`/`activity`/`host_observation["activity"]`（D4）；保留 `AscendHostProfile`/`AscendThreadActivity`/`AscendLightweightProfile`/`AscendSpecializations`/`NativeBridge`/`ClockCheckpoints`；去 `from __future__` 与内部队列冗余 `raise`，保留全部 ctypes/ACL 边界检查并补全类型与空行（~455L / ~11–12 `raise`） |
| `ascend/runtime/sampling.py` | 371 / 11 | **删并更名** | 删 `CopySampleSpec` + `TensorCopySamples`（146L，D5）与 `sdk_trace_array`（47L，D6）；新建 **`ascend/runtime/export.py`**（~145L / 0 `raise` / 零顶层 `torch`）保留 `AscendExport`，`performance()` 用 `json.loads(Path(file).read_bytes(), parse_float=str)` 并拆散原 44 行连续代码墙 |
| `ascend/host/__init__.py` | 0 / 0 | 保留 | 保持空包标识 |
| `ascend/host/deployment.py` | 113 / 9 | 瘦身 | 删 `detailed_timing` 参数（D4）；完整保留 `single_device`/`--local-shards`/`host_timing`/`latency_only`/`performance_timing`；收敛外部 `deployment.json` 校验，清零 `type() is`（~85L / ~5 `raise`） |
| `ascend/host/alignment.py` | 263 / 1 | 润色 | 更新 `ThreadService` 导入至 `common.timing`；补全 Py3.11 类型与空行（~235L / 0–1 `raise`） |
| `ascend/host/collectives.py` | 280 / 3 | 瘦身 | 更新 `DeviceCalibration` 导入至 `common.timing`；删同源环境复查，保留 `CollectiveClock.close()` 物理边界；补类型（~245L / ~1–2 `raise`） |
| `ascend/host/services.py` | 244 / 10 | 瘦身修复 | **删零调用 `host_bursts`/`host_positions`/`host_service()`**（D4）；清 5 处对自家 `facts`/`graph` 兄弟 `raise`；**修复 `AscendTransportProfile` 读取新版 `trace.json` 打包对象格式（`{"device": [[...]]}`）**（D6）；补类型（~165L / ~3–4 `raise`） |
| `ascend/analysis/__init__.py` | 0 / 0 | 保留 | 保持空包标识 |
| `ascend/analysis/call_ports.py` | 206 / 0 | **删并** | `ObservedPorts` 仅由 `observation.py` 实例化，并入 `analysis/observation.py`（D8） |
| `ascend/analysis/trace.py` | 299 / 13 | 合并瘦身 | 吸收精简后的 `RawTraceIndex`（去掉 `reference/` 死方法与重复 marker/scope 兄弟盘查）；去 `from __future__`；保留真实 SDK/驱动/设备点歧义检查；补类型与空行（~375L / ~8–10 `raise`） |
| `ascend/analysis/commands.py` | 601 / 12 | 瘦身 | 删 `StreamCommands.evidence()`、`self.effects`、`covered`（D3）；更新 `AscendExport` 导入至 `runtime.export`；保留 `ScopedTasks` 供 Phase 7B 过渡；清兄弟 `raise` 与多余 `isinstance`（~440L / ~6 `raise`） |
| `ascend/analysis/spans.py` | 627 / 14 | 瘦身 | 去 `from __future__`；清 ~8 处对自家 `SemanticCapture`/`AscendMarkers`/`scopes`/`points` 兄弟复查 `raise`；完整保留 `local_peer_services`（`--local-shards`）与真实覆盖缺口检查；补类型与空行（~515L / ~5–6 `raise`） |
| `ascend/analysis/queue_dependencies.py` | 251 / 4 | 润色 | 删死字段 `self.repeated_host_waits`（D3）；去 `from __future__`；保留真实 SDK 同步归属检查；补类型与空行（~215L / ~3 `raise`） |
| `ascend/analysis/observation.py` | 257 / 7 | 合并瘦身 | 删 `activity_path`/`host_service_positions()`（D4）与 `result["native_effects"]`/`repeated_host_waits` 写出（D3）；吸收 `ObservedPorts`（D8）；清兄弟 rank/stream 自查，补类型与空行（~320L / ~2–3 `raise`） |

### 5.5 `src/python/prologue/integrations/frameworks/sglang/{__init__.py,abi/}`（7 → 4 文件）

| 基线文件路径 | 基线 LOC / `raise` | 处置 | 目标路径与核心动作 |
| :--- | :---: | :---: | :--- |
| `sglang/__init__.py` | 0 / 0 | 保留 | 保持空包标识 |
| `sglang/abi/__init__.py` | 1 / 0 | 重写 | 统一导出 `SGLANG_REVISION`, `SYMBOLS`, `image_revision`, `resolve`, `HookMode`, `HookSpec`, `HookTable`（~14L） |
| `sglang/abi/contract.py` | 195 / 1 | **删并** | 与 `rev_4e155ecc.py` 合一新建 **`abi/symbols.py`**（~175L / 0 `raise`）：单源 `SGLANG_REVISION`、`image_revision()`、按 8 个子系统空行分组的 `NativeSymbols`（每组 ≤ 20 行，含 4 个 Ascend 符号）、冻结 `SYMBOLS` 单例与 `resolve()`（D1） |
| `sglang/abi/profiles/__init__.py` | 1 / 0 | **删除** | 随 `profiles/` 整目录删除（D1） |
| `sglang/abi/profiles/rev_4e155ecc.py` | 166 / 0 | **删并** | 161 字段重复定义并入 `abi/symbols.py`（D1） |
| `sglang/abi/registry.py` | 47 / 1 | **删除** | 拆除 `iter_modules` 扫描、`select`/`abi`/`symbols` 代理与 `capabilities`/`aliases`/`hook_paths`（D1） |
| `sglang/abi/hooks.py` | 164 / 3 | 瘦身 | 引入 `HookMode(StrEnum)`；删 `HookSpec.__post_init__` 与 `capabilities`/`hook_paths` 死逻辑（3 `raise` → 0）；直接使用 `SYMBOLS`/`resolve`；补全类型与空行（~125L / 0 `raise`） |

### 5.6 `src/python/prologue/integrations/frameworks/sglang/shared/`（11 → 10 文件，控制面打包 9 文件）

| 基线文件路径 | 基线 LOC / `raise` | 处置 | 目标路径与核心动作 |
| :--- | :---: | :---: | :--- |
| `shared/__init__.py` | 0 / 0 | 保留 | 保持空包标识 |
| `shared/configuration.py` | 346 / 29 | 拆减瘦身 | `AttentionCatalog` 迁至 `shared/lowering.py`（切断 `common.cost` 依赖，D7）；`platform_domain()` → `ASCEND`，`abi.registry` → `abi.symbols`；用极简外部校验辅助收敛 `NativeConfiguration`/`ServingInput`/`CaptureInput`，清零 `type() is` 与重复 `raise`（~220L / ~13 `raise`） |
| `shared/kv_layout.py` | 119 / 7 | **删并** | 与 `expert_layout.py` 合并新建 **`shared/layouts.py`**（~190L / ~2–3 `raise`）；`MhaKvLayout.from_pool` 直接内联 3 行 `prod(buf.shape[3:]) * buf.element_size()`（零 `backend.py`/零顶层 `torch`）；清 `read()` 与 `KvBufferAddresses` 兄弟 `raise`/`type() is`（D8） |
| `shared/expert_layout.py` | 106 / 3 | **删并** | 并入 **`shared/layouts.py`**；`platform_domain().name` → `ASCEND.name`；补全类型（D8） |
| `shared/batches.py` | 503 / 5 | 拆减瘦身 | `BatchOperands`、`BatchTensors.bind_location_rows`、`BatchTensors.model_padding_guards` 迁至 `shared/lowering.py`（`attention_layout` 留用）；`platform_domain()` → `ASCEND`；去 `from __future__` 与冗余检查；补类型（~310L / ~2 `raise`） |
| `shared/calls.py` | 326 / 4 | 润色 | 去 `from __future__`；补全 Py3.11 类型与空行（~280L / 3 `NotImplementedError` 抽象钩子） |
| `shared/metadata_calls.py` | 186 / 1 | **删并** | 与 `pipeline_calls.py`（移出 `stream_declarations`）合并新建 **`shared/transport.py`**（~285L / ~2 `raise`）；**逐字保留** `HostReads.invoke` 公开 `implementation` 字符串（D8） |
| `shared/pipeline_calls.py` | 185 / 2 | **删并** | `PipelineMessages` + `PipelineABI` 并入 **`shared/transport.py`**；`stream_declarations` 迁至 **`shared/lowering.py`**（D7/D8） |
| `shared/resources.py` | 459 / 1 | 拆减瘦身 | `SourceLayout` 与 `ResourceInputs.scopes` 迁至 **`shared/lowering.py`**（D7）；保留 `CacheInputs`/`ResourceInputs`/`ResourceCalls`/`PoolCoordinates` 并补类型与空行（~285L / 0–1 `raise`） |
| `shared/selection.py` | 483 / 2 | 润色 | `platform_domain().paged_extend_kernel_limit` → `ASCEND.paged_extend_kernel_limit`；删 `AllocationABI` 单实现自检；补类型与空行（~410L / 1 `raise`） |
| `shared/disaggregated_calls.py` | 366 / 2 | 瘦身 | `abi.registry` → `abi.symbols`；**逐字保留** `MetadataCalls.access` 与 `DisaggregatedCalls.read_reservation_indices` 两条公开 `implementation` 字符串；清冗余检查并补类型与空行（~320L / 0–1 `raise`） |
| *(新建剥离文件)* | — | **新建** | **`shared/lowering.py`**（~240L / 0–1 `raise`，**绝不打入 `prologue-control`**）：集中收容非控制面类与函数（`SourceLayout`、`lower_resource_scopes`、`BatchOperands`、`bind_location_rows`、`model_padding_guards`、`stream_declarations`、`AttentionCatalog` [注：留待 Phase 7B 删除]） |

### 5.7 `src/python/prologue/integrations/frameworks/sglang/control/`（11 → 9 文件）

| 基线文件路径 | 基线 LOC / `raise` | 处置 | 目标路径与核心动作 |
| :--- | :---: | :---: | :--- |
| `control/__init__.py` | 0 / 0 | 保留 | 保持空包标识 |
| `control/entry.py` | 51 / 0 | 合并瘦身 | 吸收 `common/control_peer.py`（`ControlPeer`）与 `control/native_declarations.py`（`DeclarationDriver`/`CpuDeclarations`）；删 `--platform-domain` 与 `PROLOGUE_PLATFORM_DOMAIN`；补全 Py3.11 类型与空行（~105L / 2 `raise`：`EOFError` + `DeclarationDriver.reject`，D1/D8） |
| `control/native_declarations.py` | 34 / 1 | **删并** | 并入 `control/entry.py`（D8） |
| `control/workers.py` | 354 / 5 | 拆减瘦身 | 迁出 `TransferWork`/`PipelineTransfers` 至 `control/pipeline.py`；导入 `ControlPeer`/`CpuDeclarations` 自 `.entry`；`route().revision` → `image_revision()`；保留跨镜像 `runtime` 边界核验与 `SessionReset`/`NativeStopped` 传播，清内部兄弟校验（~215L / 3 `raise`） |
| `control/pipeline_signals.py` | 99 / 0 | **更名合并** | 更名并吸收 `TransferWork`/`PipelineTransfers` 为统一 PP 控制面模块 **`control/pipeline.py`**（~180L / 0–1 `raise`，D8） |
| `control/requests.py` | 163 / 2 | **删并** | `RequestInput`/`NativeRequestReceiver`/`PublishedRequests` 全量并入 `control/flow.py`；删 `advance["kind"]` 兄弟校验，保留 `zmq.Again`（D8） |
| `control/flow.py` | 198 / 0 | 合并润色 | 吸收 `control/requests.py`，彻底消除 `flow <-> requests` 纠缠；更新导入至 `shared.transport`；补全类型与空行（~310L / 1 `raise`：`zmq.Again`） |
| `control/broker.py` | 298 / 10 | 瘦身 | `receive_worker`/`receive_core` 改用 `match`；清 6 处同容器内部协议兄弟 `raise`，仅保留 `SessionReset`、异常重抛、断连 `EOFError` 与未完成收尾异常（~220L / ~3–4 `raise`） |
| `control/resources.py` | 449 / 7 | 瘦身 | 更新导入至 `SYMBOLS`/`shared.layouts`；删 `PrefixCache.build` 4 处自查，保留 `UnexecutedModel.forward`/`PrefixCache.reset`/tiered loadback（~370L / 3 `raise`） |
| `control/scheduler.py` | 391 / 6 | 瘦身 | `platform_domain().device_type` → `ASCEND.device_type`；收拢顶层 10 段冗余双空行 `resolve()` 块；删 5 处传入 `ServerArgs` 后的兄弟回查，保留 MoE 路由/模型一致性检查（~310L / 1 `raise`） |
| `control/pd.py` | 474 / 12 | 瘦身 | `NativePdBackend.exchange` 改 `match kind:`；清 9 处同容器 P/D 兄弟互查，仅保留 MHA/无辅助状态池能力守卫；补全类型与空行（~375L / ~2–3 `raise`） |

### 5.8 控制面镜像构建文件（1 → 1 文件）

| 基线文件路径 | 基线 LOC | 处置 | 核心动作 |
| :--- | :---: | :---: | :--- |
| `docker/images/control/Dockerfile` | 26 | 重写 | 改为显式最小文件清单：仅拷贝 `prologue/__init__.py`、`common/{__init__,workload}.py`、`workers/{__init__,control}.py`、`integrations/{__init__,frameworks/__init__,frameworks/sglang/__init__,platforms/__init__,runtimes/__init__}.py`、`platforms/ascend/{__init__,spec}.py`、`runtimes/pytorch/{__init__,shared,control}.py`、`sglang/abi/`、`sglang/shared/{__init__,configuration,layouts,batches,calls,transport,resources,selection,disaggregated_calls}.py`（**明确排除 `lowering.py`**）、`sglang/control/`；保持 `pip uninstall -y torch-npu flash-attn-npu prologue-collection` 与 `ENTRYPOINT ["python3", "-m", "prologue.workers.control"]`（~30L） |

---

## 六、显式登记的跨闭包最小同步接缝（严格不越界 Phase 7B / Phase 8）

以下改动**仅限静态导入路径替换、删除已退场死挂钩（`--service-reference`/`--local-copy`/`--platform-domain`）与 `Dockerfile` `COPY` 清单对齐**，严禁借机重写 `observation/`、`acquisition/`、`host/` 或 `verification/` 业务本体：

1. **`docker/images/sglang/Dockerfile`（1 文件）**：
   - 删除已删除的 `bindings.py`、`platforms/ascend/backend.py`、`workers/registry.py` 复制项，新增 `platforms/ascend/spec.py` 复制项；移除废弃的 `PROLOGUE_FRAMEWORK` / `PROLOGUE_PLATFORM` / `PROLOGUE_FRAMEWORK_REVISION` 环境变量（**保留 `ENV PROLOGUE_SGLANG_REVISION=${SGLANG_REVISION}` 与 `LABEL org.prologue.sglang.revision=${SGLANG_REVISION}`**）；不改探针编译与 catalog 打包（归 Phase 7B）。
2. **`src/python/prologue/verification/`（4 文件，各 1–2 行导入同步）**：
   - `autonomous.py`：`common.observation.CapturedWorkers` → `common.capture.CapturedWorkers`；
   - `case.py`：`common.observation.{CapturedWorkers, DeviceCalibration}` → `common.capture.CapturedWorkers` + `common.timing.DeviceCalibration`；
   - `causal.py`、`tests.py`：`common.observation.DeviceCalibration` → `common.timing.DeviceCalibration`。
3. **`src/python/prologue/host/`（4 文件最小同步，全量拆重归 Phase 8）**：
   - `host/registry.py`：移除对 `integrations.bindings.{Route, use_route}` 与 `platforms.{name}.backend` 的导入，以本地极简 `Selection(framework, platform, revision)` 与静态 `platforms.ascend.spec.ASCEND` 维持 `AdapterRegistry.command()` 与 `cli.py` 全量子命令正常运转；
   - `host/acquisition/capture.py`：`common.interfaces.Deployment` → `platforms.ascend.host.deployment.AscendDeployment`；
   - `host/acquisition/production.py`：`common.observation.CapturedWorkers` → `common.capture.CapturedWorkers`；
   - `host/cli/commands/capture.py`：移除已退场的 `--service-reference` 参数定义与 `service_reference=` 传参（2 行净删）。
4. **`src/python/prologue/integrations/frameworks/sglang/observation/`（纯导入同步 + 删死标志，完整保留 `--local-shards` 与观察业务至 Phase 7B）**：
   - 全目录静态替换 `integrations.bindings.{device_runtime, platform_domain, route}` → `ASCEND`（`platforms.ascend.spec`）、`image_revision`（`sglang.abi.symbols`）、`WorkerPlacement.bind_worker`（`platforms.ascend.placement`）、`AscendExport`（`platforms.ascend.runtime.export`）、`AscendMarkers`/`AscendProfiling`/`AscendHostProfile`/`AscendLightweightProfile`/`AscendSpecializations`/`npu_api`/`load_weight_bridge`/`move_weight`（`platforms.ascend.runtime.profiling`）、`ScopedTasks`/`tensor_layouts`（`platforms.ascend.analysis.commands`）、`AscendObservation`（`platforms.ascend.analysis.observation`）；
   - `abi.registry.{resolve, symbols}` → `abi.symbols.{SYMBOLS, resolve}`；
   - `common.observation` → `common.capture`；`shared.{kv_layout,expert_layout}` → `shared.layouts`；`shared.{metadata_calls,pipeline_calls}` → `shared.transport`；`shared.{resources.SourceLayout,configuration.AttentionCatalog,pipeline_calls.PipelineABI.stream_declarations}` → `shared.lowering`；
   - `observation/entry.py`：静态探针元组替换 `common.components.contributions`；移除 `serving_modes["service-reference"]` 与 `selection.require_job(job)`；
   - `observation/{native_session,plugin,observers,window}.py`：移除 `service_reference` 字段与 `detailed_timing`/`activity` 传参（`AscendMarkers()` 无参、`window()` 无参；`host_timing.py` 保留 `CpuProtocol(..., transport_timing=True)`）；
   - `observation/probes/model.py`：移除调用已删除 `TensorCopySamples` 的 `copy()` 与 `"local-copy"` 探针项。
5. **`src/python/prologue/integrations/frameworks/sglang/acquisition/`（纯导入同步 + 删死 `--local-copy`/`--service-reference`/`--platform-domain` 挂钩，保留业务本体至 Phase 7B）**：
   - `acquisition/bindings.py`：静态 recipe 元组替换 `contributions(recipes, "rules")`；移除 `service_reference` 参数与 `detailed_timing=` 传参；`HostAdapter.images` 直接用 `ASCEND.image_tag` 与 `SGLANG_REVISION`；
   - `acquisition/target.py`：`SGLangTask.control_command` 移除 `--platform-domain <json>`；`BatchOperands` 改从 `shared.lowering` 导入；
   - `acquisition/contracts.py`：静态化 `ASCEND`/`AscendDeployment`/`SGLANG_REVISION`；`WorkerDomain.image_revision` 仅校 `org.prologue.sglang.revision == SGLANG_REVISION`（移除已废弃 `PROLOGUE_FRAMEWORK`/`PROLOGUE_PLATFORM` env 检查）；移除 `RuleName`（改普通字符串）与 `CopyOperand.{operand,matches,point}`，仅保留 3 行 `runtime_identity(domain)` 供 `recipes/attention.py` 过渡；
   - `acquisition/{evidence,host_samples,readback,reference,sampling}.py` 及 `recipes/{attention,models,paired_host,scheduler,services}.py`：静态更新 `bindings`/`abi.registry`/`common.{capture,timing}`/`runtimes.pytorch.protocol.CpuProtocolWork`/`shared.{layouts,transport,lowering}` 导入；删除 `recipes/models.py::LocalCopies` 与 `sampling.py`/`evidence.py` 中的 `LocalCopies`/`CopyOperand` 死分支。
6. **确认零改动项**：`example/`、`src/probes/`、`src/engine/`、`pyproject.toml`、`docker/images/sglang/pyproject.toml` 无需修改。

---

## 七、有序实施切片（Ordered Implementation Slices）

严格按自底向上无环依赖顺序分 6 步推进，每步结束即执行局部 `ruff check` 与静态导入自检：

1. **Slice 1 — 公共底座与硬件事实源（`common/` + `platforms/ascend/spec.py` + `runtimes/pytorch/`）**：
   - 新建 `platforms/ascend/spec.py`（`AscendSpec` + `ASCEND`）。
   - 将 `common/observation.py` 拆为 `common/capture.py` + `common/timing.py`；瘦身现代化 `common/{io,cost,workload}.py`；删除 `common/{components,interfaces,observation}.py`。
   - 将 `runtimes/pytorch/shared.py` 拆为 `shared.py`（纯 `CpuTransfer`）+ `protocol.py`（`CpuProtocolWork`）；去防御现代化 `runtimes/pytorch/{control,capture}.py`。
2. **Slice 2 — Ascend 平台清场与去防御重构（`platforms/ascend/`）**：
   - 整删 `platforms/ascend/reference/`（3 文件 / 1,431 LOC）与 `platforms/ascend/backend.py`。
   - 重构 `runtime/profiling.py`（延迟导入 `torch`/`torch_npu`、吸收 `npu_api`/`load_weight_bridge`/`move_weight`、删 `AscendMarkers` `detailed_timing`/`activity`）；删除 `runtime/sampling.py` 并新建 `runtime/export.py`（删 `TensorCopySamples` 与 `sdk_trace_array`，打散 44 行代码墙）。
   - 精简 `clock.py`、`placement.py`、`trace_store.py`（删 `EVENT_WAITS`、`reserved_host_intervals`/`dequeued_intervals`/`host_interval`，迁出 `RawTraceIndex`）与 `host/{deployment,alignment,collectives,services}.py`（删 `detailed_timing`、`host_service()`，修复 `AscendTransportProfile` 打包格式读取）。
   - 重构 `analysis/{trace,commands,spans,queue_dependencies,observation}.py`（合并 `call_ports.py` → `observation.py`，吸收 `RawTraceIndex` → `trace.py`，删除 `native_effects`/`StreamCommands.evidence()`/`self.effects`/`covered`/`repeated_host_waits`/`host_service_positions()`，清光兄弟 `raise`）。
3. **Slice 3 — SGLang ABI 压平与 `shared/` 剥离合深（`sglang/{abi,shared}/`）**：
   - 删除 `abi/{contract.py,registry.py,profiles/}`，新建分段排版的 `abi/symbols.py`，瘦身 `abi/hooks.py`（`HookMode(StrEnum)`，0 `raise`）与 `abi/__init__.py`。
   - 新建 `shared/layouts.py`、`shared/transport.py`、`shared/lowering.py`（排除出 `control`）；删除 `shared/{kv_layout,expert_layout,metadata_calls,pipeline_calls}.py`；精简现代化 `shared/{configuration,batches,calls,resources,selection,disaggregated_calls}.py`，核对 3 条公开 `implementation` 字符串原样保留。
4. **Slice 4 — SGLang 控制面合深去防御与 `workers/` 静态化（`sglang/control/` + `workers/`）**：
   - 合并 `common/control_peer.py` + `control/native_declarations.py` + `control/entry.py` → `control/entry.py`（删 `--platform-domain`）。
   - 合并 `control/pipeline_signals.py` + `workers.py` PP 类 → `control/pipeline.py`；合并 `control/requests.py` → `control/flow.py`。
   - 去防御现代化 `control/{workers,broker,resources,scheduler,pd}.py`；删除 `common/control_peer.py`、`control/{native_declarations,pipeline_signals,requests}.py`、`integrations/bindings.py`、`workers/registry.py`；重写 `workers/{control,capture,plugin}.py` 为直接静态导入。
5. **Slice 5 — 跨闭包最小同步与 Dockerfile 更新**：
   - 按 §六 完成 `verification/`（4 文件）、`host/`（4 文件）、`sglang/{observation,acquisition}/` 静态导入与死挂钩同步。
   - 重写 `docker/images/control/Dockerfile` 与更新 `docker/images/sglang/Dockerfile` `COPY`/`ENV` 清单。
6. **Slice 6 — 全量离线 Docker 门禁验证与四层静态总账收口**：
   - 执行 §八 全部 5 道离线门禁；任何一条未达标即场修净，结束后清理临时目录与临时镜像。

---

## 八、离线 Docker 验证门禁矩阵（全流程 `--runtime runc --network none`，零 NPU 依赖）

### Gate 1：Ruff Lint、Python 3.11 字节码编译、死引用清零与四层量化总账

```bash
# 1. 全仓 Ruff (py311) 零告警
/root/.local/bin/ruff check --no-cache src/python example

# 2. 在 Python 3.11.15 容器内全量字节码编译（拦截任何 Python 3.12+ 语法误用）
docker run --rm --runtime runc --network none \
  --mount type=bind,src=/home/prologue,dst=/workspace,readonly \
  --entrypoint python3 prologue-cohesion-control:ubuntu22.04 \
  -m compileall -q /workspace/src/python /workspace/example

# 3. 死引用清零审计（src/python、docker、example 全仓 0 残留）
python3 - <<'PY'
import pathlib, re
pat = re.compile(
    r'prologue\.integrations\.bindings|prologue\.common\.(?:components|interfaces|observation|control_peer)|'
    r'prologue\.workers\.registry|platforms\.ascend\.(?:backend|reference|runtime\.sampling|analysis\.call_ports)|'
    r'sglang\.abi\.(?:contract|registry|profiles)|'
    r'sglang\.shared\.(?:kv_layout|expert_layout|metadata_calls|pipeline_calls)|'
    r'sglang\.control\.(?:native_declarations|pipeline_signals|requests)|'
    r'PROLOGUE_PLATFORM_DOMAIN|--platform-domain|SdkRecording|NativeEffectEvidence|StreamEffects|'
    r'TensorCopySamples|CopySampleSpec|sdk_trace_array|LocalCopies|--local-copy|--service-reference|'
    r'host_service_positions|RawTraceIndex|EVENT_WAITS|native_effects|repeated_host_waits'
)
hits = []
for root in ("src/python", "docker", "example"):
    for f in sorted(pathlib.Path(root).rglob("*")):
        if f.is_file() and "__pycache__" not in f.parts and f.suffix in {".py", ""} and f.name != "install_sglang.sh":
            for i, ln in enumerate(f.read_text(encoding="utf-8", errors="ignore").splitlines(), 1):
                if pat.search(ln):
                    hits.append(f"{f}:{i}: {ln.strip()}")
assert not hits, "stale references found:\n" + "\n".join(hits)
print("zero stale references OK")
PY

# 4. 核验四层量化总账：61 文件 / LOC 9,900–11,300 / raise <= 125 / .require( == 0 / isinstance <= 24 /
#    type() is == 0 / from __future__ == 0 / 单文件最大连续非空行 <= 30
```

### Gate 2：离线重建 `prologue-control` 与三镜像物理隔离门禁

```bash
# 1. 离线构建新版控制面测试镜像
docker build --network none --rm \
  --build-arg BASE_IMAGE=prologue-phase3-sglang:local \
  -f docker/images/control/Dockerfile \
  -t prologue-phase7a-control:local .

# 2. prologue-control (Py 3.11.15) 物理隔离与 24 模块全量导入门禁
docker run --rm --runtime runc --network none \
  --entrypoint python3 prologue-phase7a-control:local - <<'PY'
import importlib, importlib.util, pathlib, sys

assert importlib.util.find_spec("torch_npu") is None, "torch_npu leaked into control"
root = pathlib.Path("/opt/prologue/control/prologue")
py_files = sorted(root.rglob("*.py"))
assert len(py_files) == 36, f"expected 36 .py files in control image, got {len(py_files)}"

forbidden = [
    "integrations/bindings.py", "workers/registry.py",
    "common/io.py", "common/cost.py", "common/capture.py", "common/timing.py",
    "common/observation.py", "common/control_peer.py",
    "integrations/platforms/ascend/backend.py", "integrations/platforms/ascend/clock.py",
    "integrations/platforms/ascend/placement.py", "integrations/platforms/ascend/trace_store.py",
    "integrations/platforms/ascend/runtime", "integrations/platforms/ascend/analysis",
    "integrations/platforms/ascend/host", "integrations/platforms/ascend/reference",
    "integrations/runtimes/pytorch/capture.py", "integrations/runtimes/pytorch/protocol.py",
    "integrations/frameworks/sglang/shared/lowering.py",
    "integrations/frameworks/sglang/observation", "integrations/frameworks/sglang/acquisition",
]
present = [rel for rel in forbidden if (root / rel).exists()]
assert not present, f"forbidden files in control image: {present}"

modules = [
    "prologue.common.workload", "prologue.workers.control",
    "prologue.integrations.platforms.ascend.spec",
    "prologue.integrations.runtimes.pytorch.shared",
    "prologue.integrations.runtimes.pytorch.control",
    "prologue.integrations.frameworks.sglang.abi",
    "prologue.integrations.frameworks.sglang.abi.symbols",
    "prologue.integrations.frameworks.sglang.abi.hooks",
    "prologue.integrations.frameworks.sglang.shared.configuration",
    "prologue.integrations.frameworks.sglang.shared.layouts",
    "prologue.integrations.frameworks.sglang.shared.batches",
    "prologue.integrations.frameworks.sglang.shared.calls",
    "prologue.integrations.frameworks.sglang.shared.transport",
    "prologue.integrations.frameworks.sglang.shared.resources",
    "prologue.integrations.frameworks.sglang.shared.selection",
    "prologue.integrations.frameworks.sglang.shared.disaggregated_calls",
    "prologue.integrations.frameworks.sglang.control.entry",
    "prologue.integrations.frameworks.sglang.control.workers",
    "prologue.integrations.frameworks.sglang.control.pipeline",
    "prologue.integrations.frameworks.sglang.control.flow",
    "prologue.integrations.frameworks.sglang.control.broker",
    "prologue.integrations.frameworks.sglang.control.resources",
    "prologue.integrations.frameworks.sglang.control.scheduler",
    "prologue.integrations.frameworks.sglang.control.pd",
]
for mod in modules:
    importlib.import_module(mod)
assert "torch_npu" not in sys.modules
print(f"control isolation PASS ({len(modules)} modules, {len(py_files)} .py files)")
PY

# 3. prologue-sglang (Py 3.11.15, CPU runc 下禁用 torch_npu 自动加载与 LD_PRELOAD) 静态导入 + --local-shards 钩子门禁
docker run --rm --runtime runc --network none \
  -e TORCH_DEVICE_BACKEND_AUTOLOAD=0 -e LD_PRELOAD= -e PYTHONPATH=/workspace/src/python \
  --mount type=bind,src=/home/prologue,dst=/workspace,readonly \
  --entrypoint python3 prologue-phase3-sglang:local - <<'PY'
import importlib, subprocess, sys
for mod in (
    "prologue.workers.capture", "prologue.workers.plugin",
    "prologue.integrations.platforms.ascend.spec",
    "prologue.integrations.platforms.ascend.runtime.profiling",
    "prologue.integrations.platforms.ascend.runtime.export",
    "prologue.integrations.platforms.ascend.analysis.observation",
    "prologue.integrations.runtimes.pytorch.capture",
    "prologue.integrations.frameworks.sglang.observation.entry",
    "prologue.integrations.frameworks.sglang.observation.plugin",
    "prologue.integrations.frameworks.sglang.observation.observers",
    "prologue.integrations.frameworks.sglang.observation.staging",
    "prologue.integrations.frameworks.sglang.observation.layout",
    "prologue.integrations.frameworks.sglang.observation.host_timing",
):
    importlib.import_module(mod)
from prologue.integrations.platforms.ascend.runtime.profiling import load_weight_bridge, move_weight, npu_api
assert all(callable(fn) for fn in (load_weight_bridge, move_weight, npu_api))
help_out = subprocess.check_output(
    [sys.executable, "-m", "prologue.workers.capture", "capture", "--help"], text=True
)
assert "--local-shards" in help_out and "--service-reference" not in help_out and "--local-copy" not in help_out
print("sglang worker import + --local-shards hooks PASS")
PY

# 4. prologue-modeling (Py 3.12.3, 无 torch / 无 torch_npu) 零依赖导入门禁
docker run --rm --runtime runc --network none \
  -e PYTHONPATH=/workspace/src/python -w /workspace \
  --mount type=bind,src=/home/prologue,dst=/workspace,readonly \
  prologue-modeling:ubuntu24.04 python3 - <<'PY'
import importlib, sys
for mod in (
    "prologue.common.io", "prologue.common.cost", "prologue.common.workload",
    "prologue.common.capture", "prologue.common.timing",
    "prologue.integrations.platforms.ascend.spec",
    "prologue.integrations.platforms.ascend.placement",
    "prologue.integrations.platforms.ascend.clock",
    "prologue.integrations.platforms.ascend.trace_store",
    "prologue.integrations.platforms.ascend.runtime.export",
    "prologue.integrations.platforms.ascend.analysis.observation",
    "prologue.integrations.platforms.ascend.host.deployment",
    "prologue.integrations.platforms.ascend.host.alignment",
    "prologue.integrations.platforms.ascend.host.collectives",
    "prologue.integrations.platforms.ascend.host.services",
    "prologue.integrations.runtimes.pytorch.shared",
    "prologue.integrations.runtimes.pytorch.protocol",
    "prologue.integrations.frameworks.sglang.abi.symbols",
    "prologue.integrations.frameworks.sglang.shared.configuration",
    "prologue.integrations.frameworks.sglang.shared.layouts",
    "prologue.integrations.frameworks.sglang.shared.lowering",
    "prologue.integrations.frameworks.sglang.acquisition.bindings",
    "prologue.host.cli.cli",
):
    importlib.import_module(mod)
assert "torch" not in sys.modules and "torch_npu" not in sys.modules
print("modeling zero-torch import PASS")
PY

# 5. 校验 docker/images/sglang/Dockerfile 中所有 COPY 源路径 100% 存在
python3 - <<'PY'
import pathlib
for line in pathlib.Path("docker/images/sglang/Dockerfile").read_text(encoding="utf-8").splitlines():
    if line.startswith("COPY "):
        for src in line.split()[1:-1]:
            assert pathlib.Path(src).exists(), f"missing COPY source: {src}"
print("sglang Dockerfile COPY paths PASS")
PY
```

### Gate 3：单元测试与核心不变量自检（Python 3.12 + Python 3.11）

```bash
# 1. 既有 verification 单元测试套件（Python 3.12 prologue-modeling，8/8 PASS）
docker run --rm --runtime runc --network none \
  -e PYTHONPATH=/workspace/src/python -w /workspace \
  --mount type=bind,src=/home/prologue,dst=/workspace,readonly \
  prologue-modeling:ubuntu24.04 python3 -m unittest -v prologue.verification.tests

# 2. 在 Python 3.11 (prologue-phase7a-control:local) 与 Python 3.12 (prologue-modeling:ubuntu24.04) 双环境执行核心纯逻辑自检：
#    - WorkloadContent / ExpertRoutes / RoutedContent 编码与外部非法边界
#    - DeviceCalibration / HostClockCalibration / ThreadService 时钟标定与占空比区间
#    - NativeConfiguration / ServingInput / CaptureInput 外部配置校验（含拒绝 bool 冒充 int）
#    - MhaKvLayout / KvBufferAddresses 分区定位 + ExpertBatch.combine_counts
#    - AscendDeployment（full 与 single_device/--local-shards + host_timing + performance_timing 参数生成）
#    - SYMBOLS 全部 161 字段格式与 3 条已发布模板 implementation 标识字符串逐字一致
#    - CollectiveCalls / PointToPointCalls 确定性多 rank 交换（broadcast / gather / minimum）
```

### Gate 4：离线真实采集数据回归（零 NPU，输出全落 `/tmp`，严禁修改 `data/`）

在 `prologue-modeling:ubuntu24.04`（`--runtime runc --network none`）只读挂载 `/home/prologue` 执行：
1. **结构化观察回归**：调用重构后的 `AscendObservation` / `serving_facts` 重新解释 `data/physics-probing/phase3/layer3/host-long-final/paired/structural/attempts/1/source`（rank 0）与 `data/physics-probing/phase3/layer3/host-long-final/paired/work/0-sdk/trace.json`，核验 `scopes`/`spans`/`resources`/`dependencies`/`measurements` 与归档 `paired/work/0-facts.json` 一致（除主动删去的 `native_effects` 与 `repeated_host_waits`）；
2. **宿主对齐与打包 `trace.json` 读取回归**：调用重构后的 `AscendHostAlignment` / `HostCostSamples` 重新对齐 `host-long-final/paired` 与 `host-long-final/host/attempts/1/source`，核验样本数与 `qualification` 与归档 `paired/0-host-services.json` 一致；同时验证修复后的 `AscendTransportProfile` 解析 `0-sdk/trace.json`（对象打包格式）提取 `observed_links` 零报错；
3. **`json.loads(..., parse_float=str)` 轻量导出解析回归**：读取 `data/physics-probing/phase3/layer3/performance-export-rank-0/trace.json` 的设备切片并校验与归档 `device-services.json` 时间戳转换字段一致。

### Gate 5：实时离线 CPU 控制面端到端仿真冒烟（Single `predict run` + Resident `--batch`）

使用 Phase 6 编译产物 `build/phase6/release/prologue` + **新建 `prologue-phase7a-control:local`（无 `--platform-domain`）** + `prologue-modeling:ubuntu24.04`（全 `--runtime runc --network none`，所有产物写入 `/tmp`，完后清理）：
1. **TP2 自主成本预测 0 ns 回归**：运行 `PYTHONPATH=src/python python3 -m prologue predict run --input data/physics-probing/phase1/inputs/long-decode-c1/base.json --libraries data/physics-probing/phase2/libraries/qwen8-tp2/shared-release --binary build/phase6/release/prologue --modeling-image prologue-modeling:ubuntu24.04 --control-image prologue-phase7a-control:local --extrapolation controlled --max-extrapolation-ratio 10 --output /tmp/p7a-e2e-auto`，核验 `status == "complete"`、0-gap 且 `completed_ns == 52369057121`（与 Phase 4 实证基线 **0 ns 偏差**）；
2. **TP2 确定性 `given_work_ns` 冒烟**：对 `data/physics-probing/phase1/inputs/long-decode-c1/predict.json` 运行同款 `predict run`（输出至 `/tmp/p7a-e2e-given`），核验双 rank fork/spawn 控制面 + C++ `StreamPeer` 全链路 0-gap 完成；
3. **常驻 `--batch` 会话冒烟**：对 `data/physics-probing/phase2/serving-policy/release` 通过 `PredictionSession` 复用单个 `prologue-phase7a-control:local` 容器连续执行 2 轮短请求预测（覆盖 `reset`/`reset_done`/`close` 握手，首轮核验与 `serving-policy/controlled/result.json` `completed_ns == 3315000` / `completed_events == 17116` 逐项一致），确认零残留容器与僵尸进程；
4. **清理收尾**：全部门禁记录完成后删除 `/tmp/p7a-*` 临时目录并执行 `docker rmi prologue-phase7a-control:local`。

---

## 九、关键风险与护栏

1. **绝不修改 `data/physics-probing/` 任何原地产物**：Gate 4 与 Gate 5 所有临时输出一律写入 `/tmp` 或 `TemporaryDirectory`，容器挂载源码与资产一律 `readonly`。
2. **严守模块顶层零重型导入**：`platforms/ascend/__init__.py`、`platforms/ascend/spec.py`、`platforms/ascend/runtime/profiling.py`、`platforms/ascend/runtime/export.py`、`runtimes/pytorch/__init__.py`、`runtimes/pytorch/shared.py` 与 `sglang/shared/layouts.py` 顶层均**严禁 `import torch` / `import torch_npu`**，确保三镜像各自按需安全导入。
3. **严防 `implementation` 字符串漂移**：合并 `metadata_calls.py` → `transport.py` 后，必须保持 `HostReads.invoke`、`MetadataCalls.access`、`DisaggregatedCalls.read_reservation_indices` 3 条公开 `implementation` 串逐字不变，并由 Gate 3 + Gate 5 直接验证零 `template_gap`。
4. **严守跨闭包红线**：`observation/`、`acquisition/`、`host/` 仅做 §六 登记的最小静态导入与死挂钩同步，严禁越界提前重写 Phase 7B（18 原语采样）或 Phase 8（`host/` 编排与 CLI 重建）业务本体。
