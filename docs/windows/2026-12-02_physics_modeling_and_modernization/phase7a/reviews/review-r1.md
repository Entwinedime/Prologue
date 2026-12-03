# Phase 7A 定稿审查报告（Round 1）

- **审查对象**：窗口 `2026-12-02_physics_modeling_and_modernization` Phase 7A 工作树（分支 `physics-modeling-and-modernization`，基线 `b098920`）
- **审查依据**：`AGENTS.md` §1、`swarm-workflow.md` §4 四层宪法、`phases/phase-7a-python-core-platform-control-rebuild.md`、`phase7a/plan.md`、`python-dev` / `codebase-design` / `ponytail`
- **仲裁说明**：本终版综合独立审查草稿 A/B，所有共识与分歧均已对照工作树实时源码、生产者/调用方及 AST 统计独立复核。

---

## 一、总体结论

**裁决：`REDO`（单轮外科手术收口，严禁指标绑架）**

- **第一层（顶层架构、三镜像隔离与端到端主线）**：**PASS**。
- **第二层（D1–D8 删减彻底度与跨闭包边界）**：**PASS**。
- **第三层（精简度、兄弟猜忌清理与反膨胀）**：**需精准修复（MF-2 / MF-3）** — 消除 `runtimes/pytorch/control.py` 的反膨胀懒导入样板（+41L）并清除经逐条实查确认的 **9 处**真实同仓兄弟猜忌/重复 `raise`。**明确驳回硬追 `LOC ≤ 11,300` 或 `raise ≤ 125` 纸面指标**：严禁为此删除合法段落空行、删减类型标注、挤压代码排版或削减任何真实外部/CANN SDK/SGLang/跨进程协议边界。
- **第四层（现代 Python 3.11 类型契约准确性与排版细节）**：**需修复（MF-1 / MF-4）** — 修正 **21 组（27 个签名）**与实现/运行期事实直接矛盾的错误类型标注，并一键清理 **25 处**缩进块内无谓双空行、**2 处**方法定义前缺空行与 **2 处**同模块重复导入。

Round 2 仅需严格闭合以下 **MF-1 ~ MF-4** 四项外科手术改动并通过精简复验，即可一次性 `PASS` 关闭 Phase 7A。

---

## 二、四层质量审计摘要

### 1. 第一层：顶层架构、三镜像隔离与主线正确性 — **PASS**

1. **单向静态五层依赖完整落地**：全仓 7 层单实现动态路由与懒加载代理全部拆除，`common/` → `platforms/ascend/spec.py` + `sglang/abi/` → `runtimes/pytorch/` + `platforms/ascend/{runtime,analysis,host}` → `sglang/{shared,control}` → `workers/` 形成严格无环静态拓扑（0 动态 `import_module`、0 `ContextVar` 全局路由）。
2. **三镜像物理隔离实测闭环**：
   - **`prologue-control:ubuntu22.04`（Py 3.11.15）**：离线重建通过，精确打包 **36 个 `.py`**（24 实质模块 + 12 `__init__.py`），`torch_npu` 未安装且全量导入 24 模块后零泄漏；非控制面模块（`common/{io,cost,capture,timing}`、`runtimes/pytorch/{capture,protocol}`、`platforms/ascend/{clock,placement,trace_store,runtime,analysis,host,reference}`、`sglang/shared/lowering.py`、`observation/`、`acquisition/`）物理不存在。
   - **`prologue-sglang:ubuntu22.04`（Py 3.11.15，CPU `runc`）**：`docker/images/sglang/Dockerfile` 全部 `COPY` 源路径 100% 存在；全部观察/平台模块静默导入成功；`--local-shards` 全链路钩子（`profiling.{npu_api,load_weight_bridge,move_weight}`、`WorkerPlacement`、`AscendDeployment.single_device`、`ProfileWindow`、`local_peer_services`）及 `--host-timing` / `--performance-timing` 完整保留。
   - **`prologue-modeling:ubuntu24.04`（Py 3.12.3）**：全量导入全部宿主/公共/平台/运行时/共享/采集模块后，`sys.modules` 严格零 `torch`、零 `torch_npu`。
3. **跨库契约与 0 ns 实证**：3 条已发布模板 `implementation` 标识字符串逐字保留；`sglang/abi/symbols.py::SYMBOLS` 涵盖 `b098920` 全部 156 条 SGLang 符号 + 4 条 Ascend 符号（共 160 条，逐字一致、0 闲置）；Phase 3 离线真实采集回归（含 `AscendTransportProfile` 读取打包 `{"device": [[...]]}` 格式 `trace.json` 修复与 788,880 条 `device_services` 对齐）与实时 CPU 控制面 E2E（无 `--platform-domain`，覆盖 Phase 4 refit 0 ns 回归 `52369057121 ns`、`given_work_ns` 与常驻 `--batch` 双轮会话 `3315000 ns / 17116 events`）全部 100% 通过。

### 2. 第二层：功能/支线/兼容/接口删减彻底度 — **PASS**

- `phase7a/plan.md` **D1–D8** 全部执行到位，无兼容壳或僵尸开关残留：7 层动态路由与 `--platform-domain` / `PROLOGUE_PLATFORM_DOMAIN`、无主 `platforms/ascend/reference/`（1,431 LOC / 88 `.require(`）、`EVENT_WAITS`/`RawTraceIndex`/`StreamCommands.evidence()`/`native_effects`/`repeated_host_waits`、`--service-reference`/`detailed_timing`/`activity_path`/`host_service_positions()`/`ObservedServices.host_service()`、`TensorCopySamples`/`--local-copy`/`LocalCopies`、手写状态机 `sdk_trace_array` 均已物理清除；3 组跨镜像拆离与 6 组碎文件合深全部完成。
- 跨闭包同步（`verification/` 4 文件、`host/` 4 文件、`sglang/{observation,acquisition}/`、`docker/images/sglang/Dockerfile`）严格守界，未越界重写 Phase 7B / Phase 8 本体；闭包内死引用审计为 **0**。
- **文件数校准（62 vs 计划 61）**：核对 `plan.md` §5.4 逐文件清册，`platforms/` 基线 24 文件实际净删 4 文件（`reference/` 3 文件 + `analysis/call_ports.py`），`backend.py → spec.py` 与 `sampling.py → export.py` 为一对一替换，正确算术结果为 `24 - 4 = 20`（闭包总计 **62**）。实现与 §5.1–§5.8 逐文件 100% 吻合，不构成缺陷。

### 3. 第三层：代码精简度、兄弟猜忌清理与反膨胀 — **需精准修复（MF-2 / MF-3）**

独立容器内 Python 3.12 AST 核验总账（对比基线 `b098920`）：

| 子系统 | 文件数（前→现） | 总 LOC（前→现） | 非空 LOC（前→现） | `raise`（前→现） | `isinstance`（前→现） | `type() is` | `.require(` | `from __future__` | MaxNB | 未标注函数 |
| :--- | :---: | :---: | :---: | :---: | :---: | :---: | :---: | :---: | :---: | :---: |
| `common/` | 8 → 6 | 1,091 → 919 | 880 → 745 | 51 → 18 | 21 → 1 | 6 → 0 | 0 → 0 | 3 → 0 | 18 | 0/64 |
| `workers/` + 根 | 8 → 6 | 160 → 31 | 109 → 20 | 5 → 0 | 1 → 0 | 0 → 0 | 0 → 0 | 0 → 0 | 3 | 0/1 |
| `runtimes/` | 5 → 6 | 982 → 1,007 | 792 → 808 | 30 → 10 | 1 → 1 | 4 → 0 | 0 → 0 | 1 → 0 | 20 | 0/81 |
| `platforms/` | 24 → 20 | 6,595 → 4,663 | 5,485 → 3,835 | 134 → 71 | 13 → 5 | 4 → 0 | 88 → 0 | 7 → 0 | 25 | 0/239 |
| `sglang/{__init__,abi/}` | 7 → 4 | 574 → 400 | 515 → 337 | 5 → 0 | 3 → 2 | 0 → 0 | 0 → 0 | 1 → 0 | 24 | 0/13 |
| `sglang/shared/` | 11 → 10 | 3,079 → 3,047 | 2,496 → 2,491 | 56 → 28 | 19 → 8 | 7 → 0 | 0 → 0 | 4 → 0 | 27 | 0/222 |
| `sglang/control/` | 11 → 9 | 2,511 → 2,505 | 2,029 → 2,048 | 43 → 17 | 4 → 4 | 0 → 0 | 0 → 0 | 3 → 0 | 27 | 0/187 |
| `control/Dockerfile` | 1 → 1 | 26 → 28 | 22 → 24 | 0 → 0 | 0 → 0 | 0 → 0 | 0 → 0 | 0 → 0 | 18 | — |
| **Phase 7A 闭包总计** | **75 → 62** | **15,018 → 12,600 (-16.1%)** | **12,328 → 10,308 (-16.4%)** | **324 → 144 (-55.6%)** | **62 → 21 (-66.1%)** | **21 → 0** | **88 → 0** | **19 → 0** | **27 (≤30)** | **0/807** |

- **达标项**：`.require(`（88→0）、`type() is`（21→0）、`from __future__`（19→0）、`isinstance`（62→21 ≤ 24）、最大连续非空行（162→27 ≤ 30）全部达标。
- **真实工程缺陷（须修）**：
  1. `runtimes/pytorch/control.py` 是 `control`-only 模块（4 个调用方均已在模块顶层导入 `torch`），却拆掉顶层导入并塞入 `if TYPE_CHECKING:` + 7 处方法体内（含热路径）重复懒导入 + 16 处引号类型标注，导致该文件净膨 `+41L`（299→340L）（MF-2）；
  2. 逐条审计全部 144 处 `raise` 后确认：其中 14 处属非校验异常重抛/控制流/`NotImplementedError`，32 处属 A 类真实外部用户 JSON 边界，约 89 处属 B 类真实硬件/OS/C-ABI/CANN SDK/SGLang/跨进程协议边界，剩余 **9 处**为可明确证伪的同仓兄弟猜忌、死校验包装或同文件重复手写 `raise`（MF-3）。
- **反指标绑架结论（明确豁免）**：完成 MF-2 / MF-3 后，`raise` 将自然收敛至 **~135**（其余均为真实外部/硬件/SDK/SGLang/wire 边界及非校验控制流），总 LOC 自然落于 **~12,500**（因 807 函数完整 Py3.11 类型化、`StrEnum`/冻结 `dataclass`、`abi/symbols.py` 分段与 18.2% 健康空行率的合理开销）。**Round 2 严禁以压低 LOC 或 `raise` 计数为目的删除正常空行、缩减类型标注或削弱真实边界校验。**

### 4. 第四层：现代 Python 3.11 设计优雅度、类型准确性与排版可读性 — **需修复（MF-1 / MF-4）**

- **亮点**：严格兼容 Python 3.11 语法（`ruff --target-version py311` 0 告警、Py 3.11.15 `compileall` 零报错）；`PortDirection`/`PortUse`/`HookMode`/`CollectiveKind`、冻结 `dataclass`、`match`+`assert_never` 落点准确；历史 162 行与 44 行代码墙彻底消除（`MaxNB = 27`）。
- **硬伤**：批量补全类型标注时引入 **21 组（27 个签名）**与函数体或真实调用方直接矛盾的错误注解（MF-1），直接污染供 Phase 7B / Phase 8 依赖的接口契约；另残留 **25 处**缩进块内无谓双空行（违反 `plan.md` §4.3）、**2 处**方法定义前缺空行与 **2 处**同模块重复导入（MF-4）。

---

## 三、Must Fix（阻塞项，共 4 项，一步闭合）

### MF-1（第四层）：修正 21 组（27 个签名）与实现/运行期直接矛盾的类型标注

以下全部经逐行核对源码与调用方确认，按实际运行期契约修正（不改业务逻辑）：

| # | 文件与行号 | 当前错误标注 | 事实矛盾与最小修法 |
| :-: | :--- | :--- | :--- |
| 1 | `src/python/prologue/common/cost.py:81, 104` | `ServiceSamples.{add,add_external}` 中 `collective: tuple[str, str, int] \| None`、`copy: tuple[int, str] \| None` | 实际传入 `collective` 为 `list[int]`（`evidence.py:237`）或 `tuple[int, int, int]`（`services.py:218`，`dtype`/`algorithm` 均为 `int`），`copy` 为 `tuple[int, str \| int] \| None`（`services.py:37`）；改为 `collective: Sequence[int] \| None = None`（需补 `Sequence` 导入）与 `copy: tuple[int, str \| int] \| None = None` |
| 2 | `src/python/prologue/integrations/frameworks/sglang/shared/configuration.py:55` | `NativeConfiguration.number(value: int, ...)` | 校验外部未定型 JSON（内调 `is_integer(value)`），应与同组 `name`/`boolean` 一致改为 `value: Any` |
| 3 | `src/python/prologue/integrations/frameworks/sglang/shared/batches.py:302, 343, 349` | `RequestStateCalls.stash(..., indices: Iterable[int], ...) -> None`；`set_metadata(...) -> None`；`resolve(...) -> None` | L344 访问 `indices.shape[0]`（实为 Tensor/`Any`，`Iterable[int]` 无 `.shape`），且三处 `around` 钩子均显式 `return original(...)`；改为 `indices: Any` 且三者返回标注均改为 `-> Any` |
| 4 | `src/python/prologue/integrations/frameworks/sglang/shared/resources.py:325` | `PoolCoordinates.native(logical: Any) -> dict[str, int]` | 函数体为 `return logical + 1`（入参为 `int` 或 `torch.Tensor`），改为 `-> Any`（与 L321/L329 对齐） |
| 5 | `src/python/prologue/integrations/frameworks/sglang/shared/selection.py:209` | `AllocationIteration.finish(self, error: BaseException \| None)` | L212 执行 `manager.__exit__(*error)`，L162/L179 传入 `sys.exc_info()` / `(None, None, None)`；在 L10 补导入 `TracebackType` 并改为 `error: tuple[type[BaseException] \| None, BaseException \| None, TracebackType \| None]` |
| 6 | `src/python/prologue/integrations/frameworks/sglang/shared/selection.py:240` | `BatchTransform.private(operation: str, members: Sequence[dict]) -> dict` | 函数体为 `return operation == "filter" and members == 0`，L406 传入 `len(batch.reqs)`；改为 `(operation: str, members: int) -> bool` |
| 7 | `src/python/prologue/integrations/frameworks/sglang/shared/selection.py:357` | `BatchSelection.preparation(self, batch: Any) -> BatchPreparation` | L343/L354 存入 `queues \| {"replay": replay}`（`dict`），未命中隐式返回 `None`；改为 `-> dict[str, Any] \| None` |
| 8 | `src/python/prologue/integrations/frameworks/sglang/shared/selection.py:401` | `BatchSelection.transform(..., arguments: dict, keywords: dict, ...)` | L407/L413 以 `*arguments` 解包，L419/L422/L425 传入 `tuple`；改为 `arguments: tuple[Any, ...], keywords: dict[str, Any]` |
| 9 | `src/python/prologue/integrations/frameworks/sglang/shared/disaggregated_calls.py:80` | `PdPeerBindings.signature(self, local: int) -> dict` | L86/L102 构造并返回七元组列表 `list`；改为 `-> list[tuple[Any, ...]]` |
| 10 | `src/python/prologue/integrations/frameworks/sglang/shared/disaggregated_calls.py:113` | `MetadataCalls.__torch_function__(self, operation: str, ...)` | L124 调用 `operation(*args, **keywords)`；改为 `operation: Callable[..., Any]` |
| 11 | `src/python/prologue/integrations/frameworks/sglang/shared/disaggregated_calls.py:127` | `MetadataCalls.access(self, direction: Any, ..., arguments: dict, keywords: dict)` | L134/L141 以 `*arguments` 解包，L121/L123 传入 `"read"`/`"write"` 与 `args`；改为 `direction: str`、`arguments: tuple[Any, ...]`、`keywords: dict[str, Any]` |
| 12 | `src/python/prologue/integrations/frameworks/sglang/shared/disaggregated_calls.py:284` | `DisaggregatedCalls.batch(..., arguments: dict, keywords: dict, ...)` | L288/L296 以 `*arguments` 解包，L304/L307 传入 `tuple`；改为 `arguments: tuple[Any, ...], keywords: dict[str, Any]` |
| 13 | `src/python/prologue/integrations/frameworks/sglang/shared/transport.py:137` | `PipelineABI.streams(scheduler: Any, target: str, source: str)` | 实际传入原生 `Stream` 对象并交给 `stream_role` 比较；改为 `target: Any, source: Any` |
| 14 | `src/python/prologue/integrations/frameworks/sglang/shared/transport.py:198` | `MetadataCollectives.snapshot(arguments: dict, root: int) -> dict` | L208 判 `root is not None`（L239 可为 `None`），L210 返回二元组 `{"input": values}, outputs`；改为 `(arguments: dict[str, Any], root: int \| None) -> tuple[dict[str, list[Any]], Any]` |
| 15 | `src/python/prologue/integrations/frameworks/sglang/shared/calls.py:178, 298` | `work(..., members: Sequence[dict]=None, ...)`；`call(..., condition: dict=None, ...)` | 默认值为 `None` 却缺少 `\| None`；分别改为 `Sequence[dict] \| None = None` 与 `dict \| None = None` |
| 16 | `src/python/prologue/integrations/frameworks/sglang/control/flow.py:214` | `FlowExecution.drained(self) -> bool` | 无 `return` 语句（恒返回 `None`）；改为 `-> None` |
| 17 | `src/python/prologue/integrations/frameworks/sglang/control/flow.py:294` | `@contextmanager def enclosing(self, frame: CallFrame) -> AbstractContextManager` | `@contextmanager` 生成器函数应标注 `-> Iterator[None]`，并同步删除 L5 失用的 `AbstractContextManager` 导入 |
| 18 | `src/python/prologue/integrations/frameworks/sglang/control/scheduler.py:357, 363` | `BatchNames.describe(...) -> str`；`BatchNames.live() -> list[str]` | L361 返回 `{"batch": int \| None}`，L364 返回 `list[int]`；分别改为 `-> dict[str, int \| None]` 与 `-> list[int]` |
| 19 | `src/python/prologue/integrations/frameworks/sglang/control/resources.py:187, 240` | `PageAllocator.merge_and_sort_free(self, ordering: list[int])`；`PrefixCache.build(cls, context: dict)` | `ordering` 实为 `dict[str, int]`（见 `shared/resources.py:198-200`）；`context` 访问 `.disable_radix_cache`/`.params` 属性；分别改为 `ordering: dict[str, int]` 与 `context: Any` |
| 20 | `src/python/prologue/integrations/platforms/ascend/analysis/queue_dependencies.py:224` | `QueueDependencies.completion_edges(..., signal: int, ...)` | L134/L197 在非 Event 等待路径下传入 `signal=None`；改为 `signal: int \| None` |
| 21 | `src/python/prologue/integrations/platforms/ascend/host/services.py:17` | `ObservedServices.__init__(..., collectives: dict[tuple[int, int, int], tuple[RendezvousService, list[int]]], ...)` | `collectives.py:151,216-217` 写入的 `service` 可为 `None`（`payload` 恒为 `list[int]`，见 `collectives.py:245`）；改为 `tuple[RendezvousService \| None, list[int]]` |

### MF-2（第三层）：消除 `runtimes/pytorch/control.py` 的反膨胀懒导入样板

- **文件**：`src/python/prologue/integrations/runtimes/pytorch/control.py`（当前 340L，较基线 299L 反增 +41L）
- **事实核验**：全仓仅 `sglang/control/{broker,pipeline,scheduler,workers}.py` 导入本文件，4 者均已在模块顶层导入 `torch`；本文件为 `control`-only 模块，绝不进入无 `torch` 的 `prologue-modeling`（`plan.md` §1.2、§9.2 均不要求其零 `torch` 导入）。
- **最小改法**：恢复模块顶层 `import torch`、`import torch.distributed as distributed`、`from torch.multiprocessing.reductions import StorageWeakRef`；删除 `if TYPE_CHECKING:` 块、7 处方法体内的重复懒导入（含热路径 `wait`/`allocate`/`publish`/`install_distributed`/`exchange`/`broadcast`/`all_reduce`）以及全部 16 处引号类型标注（同步解决 L62 未加引号的 `StorageWeakRef` 悬空引用），直接净瘦 ~25 行并消除热路径局部 `import` 开销。

### MF-3（第三层）：精确清除 9 处经证实的同仓兄弟猜忌 / 死校验包装 / 重复 `raise`

仅清理以下 **9 处**（7 文件）经生产者/调用方交叉核实的非真边界检查，**严禁碰触任何真实外部 JSON、硬件时钟、OS/C-ABI、CANN SDK、SGLang 或跨进程 wire 边界**：

1. **`src/python/prologue/integrations/platforms/ascend/host/services.py:124-138`（-1 `raise`，-15L）**：`AscendTransportProfile.state_transfer` 构造 `pools` 仅为了 L135 对自家 `kv_evidence.py`（L62/L126-127 恒定产出 `("local", "read")` + `(remote, "write")`）抛出兄弟猜忌 `ValueError`，随即丢弃 `pools` 并转发 `services.service(piece)`。删除 `state_transfer` 方法，L151 直接改为 `duration, copy, _ = services.service(piece)`。
2. **`src/python/prologue/integrations/platforms/ascend/runtime/profiling.py:467-468`（-1 `raise`，-2L）**：`AscendMarkers.timestamp` 重复手写 `if self.host_sample(sample): raise RuntimeError(...)`，直接复用同文件 L49 的 `check_status(self.host_sample(sample), "sample native marker time")`（完整保留 C-ABI 错误检查）。
3. **`src/python/prologue/integrations/platforms/ascend/trace_store.py:211-212`（-1 `raise`，-2L）**：`NativeCall.read` 对自家 C++ 探针 `src/probes/ascend/native_calls.cpp:501` 发出的无符号 `sqe_num` 复查 `if tasks < 0: raise ValueError(...)`。直接删除。
4. **`src/python/prologue/integrations/platforms/ascend/analysis/commands.py:392-393`（-1 `raise`，-2L）**：`StreamCommands.measurements` 复查 `if start is None or finish is None or finish < start:`；而 `descriptor["payload"]` 的每个 `[2*i, 2*i+1]` 均来自刚在 L352–357 由 `DeviceTaskIntervals`（已校 `begin <= end`）与单调 `AscendClock` 写入的 `DeviceTask`。直接删除该同函数内自查。
5. **`src/python/prologue/common/capture.py:199-200, 217-218`（-2 `raise`，-4L）**：删除 `SemanticCapture.call`（`if self.closed: raise`）与 `SemanticCapture.document`（`if self.current.get() != 0 or any(...): raise`）两处同进程观察器生命周期内部自查。**注意：保留 `self.closed = False` / `self.closed = True` 状态字段本身**，因 `observation/window.py:215` 读取 `self.observation.capture.closed`。
6. **`src/python/prologue/integrations/runtimes/pytorch/capture.py:85-86, 98-99`（-2 `raise`，-5L）**：删除 `TensorBoundaries.declare_shape` 对自家观察器传入 `rule` 的维度复查；`shape_rule` 精简为 `return self.parameters.local(self.shapes[tensor], self.capture.current.get())`（缺失时自然 `KeyError` fail-fast，符合 `python-dev` §1）。
7. **`src/python/prologue/integrations/frameworks/sglang/shared/layouts.py:109-114`（-1 `raise`，-2L）**：`ExpertBatch.__init__` 仅消费自家 `NativeConfiguration.{runner_options,control}()` 构造的 `(size, backend, mode)`，改为按 `size == 1` 二分赋值，删除 `else: raise ValueError(...)`（**保留** L118–119 的 `experts % size` 与 L152–153 的 `model_tokens % self.size` 真实几何守卫）。

### MF-4（第四层）：清理 25 处缩进块内无谓双空行、2 处方法前缺空行与 2 处同模块重复导入

1. **收拢 25 处缩进块内无谓双空行为单空行**（执行 `plan.md` §4.3 `"禁止无谓双空行"`；**严禁删减任何正常的单空行段落分隔**）：
   - `common/{cost.py:64-65, timing.py:194-195, workload.py:144-145}`
   - `runtimes/pytorch/{control.py:211-212, protocol.py:22-23}`
   - `platforms/ascend/{clock.py:67-68, host/services.py:33-34, runtime/export.py:144-145, runtime/profiling.py:470-471, analysis/commands.py:338-339 & 446-447, analysis/observation.py:302-303}`
   - `sglang/shared/{batches.py:102-103, configuration.py:17-18 & 72-73, disaggregated_calls.py:142-143, selection.py:125-126, transport.py:113-114 & 119-120 & 261-262}`
   - `sglang/control/{broker.py:75-76, entry.py:106-107, scheduler.py:85-86 & 98-99 & 322-323}`
2. **补齐 2 处方法定义前缺失单空行**：
   - `src/python/prologue/integrations/frameworks/sglang/shared/configuration.py:164`（`ServingInput.workload_input` 前）
   - `src/python/prologue/integrations/frameworks/sglang/shared/layouts.py:63`（`KvBufferAddresses.native_infos` 前）
3. **合并 2 处同模块重复导入**：
   - `src/python/prologue/integrations/frameworks/sglang/control/flow.py:13, 20`（合并 `CallSegments`、`ActionCall`、`CallFrame` 为一条导入）
   - `src/python/prologue/integrations/frameworks/sglang/control/scheduler.py:17-20, 26`（合并 `BatchTensors`、`RequestStateCalls`、`StateRecord` 为一条导入）

---

## 四、Suggestions（非阻塞建议，可顺手清理或归后续 Phase）

1. **`sglang/shared/configuration.py:145-148, 175-178`**：实例 ID 与请求 ID 均执行“非空且唯一字符串”校验，可顺手抽一个 4 行 `unique_name` 辅助函数去重（纯 DRY 润色，不作阻塞）。
2. **`sglang/control/resources.py:262`**：`PrefixCache.reset` 固定抛 `NotImplementedError`，可顺手将返回标注由 `-> None` 改为 `-> NoReturn`（`NoReturn` 已在 L6 导入）。
3. **`common/capture.py:77-80`**：`ScopeParameters.render` 中 `case _ if expression in names:` 与 `case Parameter():` 两分支返回体相同（后者用于缺失时 `KeyError` fail-fast），可加一行简短注释说明意图。
4. **跨闭包历史痕迹（可顺手或留归 Phase 7B / Phase 8）**：
   - `docker/images/sglang/Dockerfile:48` 注释仍提及已删除的 `"Independent reference checks run on the host."`；
   - `src/python/prologue/verification/autonomous.py:149` 仍含 `"service_reference"` 字面量；
   - `src/python/prologue/integrations/frameworks/sglang/acquisition/endpoints.py:19` 的 `copy_sizes` 在 `LocalCopies` 退场后已无调用方（归 Phase 7B 清理）。

---

## 五、验证复核与双审仲裁台账

### 5.1 独立验证复核结果（全流程 `--runtime runc --network none`）

两份独立审查草案（A/B）均已独立完成全部 5 道离线门禁并清理临时目录与测试镜像；本次仲裁进一步复核了 Ruff (`py311`)、AST 精确量化指标、144 处 `raise` 逐条源码归属与 27 处类型签名矛盾：

| 门禁 | 验证内容与环境 | 复核结论 |
| :--- | :--- | :--- |
| **Gate 1（Lint / Py3.11 编译 / 死引用 / AST）** | `ruff check --no-cache --target-version py311 src/python example`（0 告警）；Py 3.11.15 `compileall`（rc=0）；全仓死引用 0（闭包外仅 `verification/autonomous.py:149` 存 1 处字面量）；Dockerfile `COPY` 源 100% 存在；160 符号与 `b098920` 逐字一致；AST 核验 62 文件 / 12,600 LOC / 144 `raise` / 21 `isinstance` / 0 `type() is` / 0 `.require(` / 0 `from __future__` / MaxNB 27 | **功能/语法 PASS；类型签名与 25 处双空行 FAIL（归 MF-1 / MF-4）** |
| **Gate 2（离线重建 & 三镜像隔离）** | 离线重建 `prologue-control`（36 `.py` / 24 模块导入成功 / 0 `torch_npu` / 0 禁入文件）；`prologue-sglang`（Py 3.11.15 CPU `runc` 全导入 + `--local-shards` 三件套 + CLI 开关正确）；`prologue-modeling`（Py 3.12.3 全部模块零 `torch`/`torch_npu`） | **PASS** |
| **Gate 3（单测 & 双 Python 不变量）** | `prologue.verification.tests` 8/8 OK；Py 3.11.15 与 Py 3.12.3 双环境验证 Workload/Routes、Configuration（拒 `bool`）、KV/Expert 布局、160 `SYMBOLS` + 3 条 `implementation` 串、多 rank `CollectiveCalls`/`PointToPointCalls`、`DeviceCalibration`/`HostClockCalibration`/`ThreadService`/`AscendDeployment` | **PASS** |
| **Gate 4（Phase 3 真实数据离线回归）** | 只读挂载 `data/physics-probing/phase3/layer3/`：`serving_facts`（11,646 scopes / 148,959 spans / 199,762 deps 精确一致且无死字段）；`HostCostSamples.export`（915 样本精确一致）；`AscendTransportProfile` 解析打包 `0-sdk/trace.json` 得 `[('HCCS', 'SDMA')]`；`AscendExport.device_services` 788,880 条（750,844 non-HCCL + 38,036 HCCL）100% 对齐 | **PASS** |
| **Gate 5（实时 CPU 控制面 E2E 冒烟）** | `build/phase6/release/prologue` + 重建 `control` 镜像（无 `--platform-domain`）：Phase 4 refit 成本 + `base.json` 复现 `52369057121 ns / 5757120 events`（**0 ns 偏差**）；原版 `shared-release` 复现既有 `batch.attention_pairs` gap 与基线逐字一致；`predict.json` 得 `79957500000 ns / 4447852 events`；常驻 `--batch` 连续 2 轮均得 `3315000 ns / 17116 events`，零残留容器 | **PASS** |

### 5.2 双审分歧仲裁记录（吸收 / 修正 / 驳回）

| 分歧点 | Draft A 立场 | Draft B 立场 | 仲裁裁决与源码实证依据 |
| :--- | :--- | :--- | :--- |
| **错误类型标注（MF-1）** | Must Fix（18 项） | Must Fix（16+ 项，另指出 `configuration.py:55`、`host/services.py:17`） | **合并吸收并补全为 21 组（27 签名）**：逐行复核两份清单，将 `host/services.py:17` 精确修正为 `tuple[RendezvousService \| None, list[int]]`（`collectives.py:245` 保证 `payload` 非 `None`），并补入仲裁独立检出的 `common/cost.py:81,104` 与 `shared/batches.py:302,343,349`。 |
| **`runtimes/pytorch/control.py` 懒导入（MF-2）** | 认为延迟 `import torch` 便于 Py 3.12 单测 | Must Fix（`control`-only 文件反膨 +41L） | **采纳 Draft B**：全仓 4 个调用方均顶层导入 `torch`，本模块绝不入 `prologue-modeling`，热路径重复局部 `import` + 16 处引号注解 + L62 悬空 `StorageWeakRef` 属明确负向样板。 |
| **残留兄弟 `raise` 与 `≤ 125` 红线（MF-3）** | 判第三层 PASS，仅在建议列 4 处，反对追 `≤ 125` | 判第三层 FAIL，列 15–19 处并要求压至 `≤ 125` | **折中精准采纳 9 处真兄弟/重复 `raise`，明确驳回 `≤ 125` 硬配额及 7 处误判边界**：<br>• **保留清理（9 处）**：`services.py:124-138`、`profiling.py:467-468`、`trace_store.py:211-212`、`commands.py:392-393`、`common/capture.py:199-200,217-218`、`pytorch/capture.py:85-86,98-99`、`layouts.py:109-114`；<br>• **驳回（7 处均为真外部/SDK/SGLang/wire 边界）**：`spans.py:430-431`（`communications.py:196-198` 包裹实时 SGLang 通信的 NPU 流切换检测）、`observation.py:294-301`（CANN 原生 `aclrtStreamWaitEvent` 完备性与物理/逻辑流双射校验）、`commands.py:142-143,168-169`（CANN SDK `trace.tasks` 与 interposer 流/类型一致校验）、`trace.py:387`（CANN SDK `trace.json` ID 唯一性）、`broker.py:158`（C++ `StreamPeer` 跨进程 JSONL wire 边）、`workload.py:152-163`（非本 PP rank 层外置专家 ID 校验不可与层内循环混并）、`layouts.py:152-153`（防 `model_tokens // self.size` 静默整除截断）。 |
| **总 LOC `12,600` vs `≤ 11,300`（Draft B MF-3.2）** | 反对为追 LOC 删空行/类型或挤长行 | 要求压缩 `spans.py`/`trace_store.py`/`broker.py`/`pd.py`/`shared/` 纵向换行 | **采纳 Draft A，驳回 Draft B MF-3.2**：遵循 `AGENTS.md` §1“拒绝指标绑架”，存续模块无成片死代码，绝不为凑纸面 LOC 压缩可读排版或删减空行/类型标注。 |
| **25 处双空行 + 2 处缺空行 + 2 处重复导入（MF-4）** | Suggestions | 25+2 处列为 MF-4 | **升级并合并为 MF-4**：既已进入 Round 2，此三类均为 100% 确定性机械瑕疵，一次顺手清净可确保 Round 2 一步零瑕疵收口。 |

### 5.3 Round 2 最小复验闭环（一次性 PASS 门槛）

Round 2 完成 MF-1 ~ MF-4 后，仅需执行并留痕以下复验即可交审收口：
1. `/root/.local/bin/ruff check --no-cache --target-version py311 src/python example`（0 告警）与 Py 3.11.15 `compileall`（rc=0）；
2. 静态核验 MF-1 全部 27 个签名、MF-2 `runtimes/pytorch/control.py` 顶层导入、MF-3 9 处移除（总 `raise` 约 135）、MF-4 缩进双空行 = 0 & 方法缺空行 = 0 & 重复导入 = 0 & `MaxNB ≤ 30`；
3. 离线重建 `prologue-control` 镜像并复跑 Gate 2 控制面 36 文件隔离导入 + Gate 3 `prologue.verification.tests`（8/8 OK）+ Gate 4（确认 `AscendTransportProfile` 删 `state_transfer` 后回归不变）+ Gate 5 至少 1 轮 `predict run`（Phase 4 refit 0 ns 回归）与 1 轮 `--batch` 会话冒烟，完后清理临时目录与测试镜像。
