# Phase 7A 定稿审查报告（Round 2）

- **审查对象**：窗口 `2026-12-02_physics_modeling_and_modernization` Phase 7A Round 2 工作树（分支 `physics-modeling-and-modernization`，基线 `b098920`）
- **审查依据**：`AGENTS.md` §1、`swarm-workflow.md` §4 四层宪法、`phases/phase-7a-python-core-platform-control-rebuild.md`、`phase7a/plan.md`、`phase7a/reviews/review-r1.md`、`python-dev` / `codebase-design` / `ponytail`
- **仲裁说明**：本终版综合两份相互独立的 Round 2 审查草稿（Draft A / Draft B），并已对照工作树实时源码、AST 量化统计、`b098920` 基线及离线容器复检完成独立核验。

---

## 一、总体结论

**裁决：`PASS`（`Must Fix = 0`）**

Round 1 确立的全部 **MF-1 ~ MF-4** 四项外科手术阻塞项均已 100% 精准闭环，且 Round 1 提出的 4 组非阻塞建议（`_unique_name` 去重、`PrefixCache.reset -> NoReturn`、`ScopeParameters.render` 意图注释、2 处历史 reference 文案/字段清理）亦一并妥善收口。全闭包严格遵守反指标绑架纪律，未为迎合纸面行数或 `raise` 配额删减正常空行、类型标注或真实外部/硬件/SDK/SGLang/wire 边界守卫。全部 5 道离线容器门禁（`--runtime runc --network none`）经双独立审查实跑通过，仲裁方进一步独立复核了源码、Ruff (`py311`)、Py 3.11.15 编译、Py 3.12.3 单测与隔离导入、160 符号逐字一致性及环境清洁度。**Phase 7A 具备合入、显式提交与关闭条件。**

---

## 二、四层质量审计摘要

### 1. 第一层：顶层架构、三镜像隔离与主线正确性 — **PASS**

1. **单向静态五层拓扑无环落地**：全仓 7 层单实现动态路由、`ContextVar` 全局绑定与懒加载代理全部拆除，`common/` → `platforms/ascend/spec.py` + `sglang/abi/` → `runtimes/pytorch/` + `platforms/ascend/{runtime,analysis,host}` → `sglang/{shared,control}` → `workers/` 形成严格单向静态依赖。
2. **三镜像物理隔离实测闭环（全 `--runtime runc --network none`）**：
   - **`prologue-control`（Py 3.11.15）**：离线构建成功，容器内精确打包 **36 个 `.py`**（24 个实质模块 + 12 个 `__init__.py`），与工作树逐字节一致；`torch_npu` 未安装且 24 模块全量导入后 `sys.modules` 零泄漏；全部 21 项非控制面禁入路径物理不存在。
   - **`prologue-sglang`（Py 3.11.15，CPU `runc`）**：13 个核心观察/平台模块静默导入通过；`--local-shards` 权重桥三件套（`profiling.{npu_api,load_weight_bridge,move_weight}`）、`WorkerPlacement`、`AscendDeployment.single_device`、`ProfileWindow`、`local_peer_services` 及 `--host-timing` / `--performance-timing` 完整保留；`python3 -m prologue.workers.capture capture --help` 保留 `--local-shards` 且不含 `--service-reference` / `--local-copy`。
   - **`prologue-modeling`（Py 3.12.3）**：全量导入 24 个跨层模块（含延迟导入 `torch`/`torch_npu` 的 `platforms.ascend.runtime.profiling`）后，`sys.modules` 严格零 `torch`、零 `torch_npu`。
3. **跨库契约与实时 E2E 主线成立**：`sglang/abi/symbols.py::SYMBOLS` 全部 **160/160** 符号（156 SGLang + 4 Ascend）与基线 `b098920` 逐字一致；3 条已发布模板 `implementation` 标识字符串（`HostReads.invoke`、`MetadataCalls.access`、`DisaggregatedCalls.read_reservation_indices`）逐字不变；Phase 3 真实数据离线回归 4/4 精确对齐；实时 CPU 控制面 `serve`（Phase 4 refit **0 ns** 回归 `52,369,057,121 ns`、`given_work_ns` `79,957,500,000 ns`、原版 `shared-release` 既有 `batch.attention_pairs` gap）与常驻 `--batch` 双轮会话（`3,315,000 ns / 17,116 events`）全部通过。

### 2. 第二层：功能/支线/兼容/接口删减彻底度与跨闭包边界 — **PASS**

- `phase7a/plan.md` **D1–D8** 全部彻底落地，无兼容壳或僵尸开关残留；Round 2 进一步清理了 `docker/images/sglang/Dockerfile:48` 与 `src/python/prologue/verification/autonomous.py:149` 两处遗留文案/字段，覆盖 `src/python/`、`docker/`、`example/` 的全仓死引用扫描（含 `service_reference`）命中 **0 条**。
- `docker/images/{control,sglang}/Dockerfile` 全部 `COPY` 源路径 100% 存在；`src/engine/`、`src/probes/`、`example/`、`pyproject.toml`、`docker/images/sglang/pyproject.toml` 零改动；跨闭包同步（`host/` 4 文件、`verification/` 4 文件、`sglang/{observation,acquisition}/` 36 文件、`docker/images/sglang/Dockerfile`）严守最小静态同步边界，未越界进入 Phase 7B / Phase 8 本体。
- 闭包最终 **62 文件**（61 `.py` + `docker/images/control/Dockerfile`）与 `plan.md` §5.1–§5.8 逐文件清册 100% 吻合（沿用 `review-r1.md` 对 §5.4 `platforms/` 24 − 4 = 20 的算术校准）。

### 3. 第三层：代码精简度、兄弟猜忌清理与反膨胀 — **PASS**

在 `prologue-modeling:ubuntu24.04`（Python 3.12.3）内独立复核的 AST 量化总账（对比基线 `b098920` → Round 1 → Round 2）：

| 子系统 | 文件数（前→现） | 总 LOC（基线→R1→R2） | 非空 LOC（基线→R1→R2） | `raise`（基线→R1→R2） | `isinstance`（前→现） | `type() is` | `.require(` | `from __future__` | MaxNB | 未标注函数 |
| :--- | :---: | :---: | :---: | :---: | :---: | :---: | :---: | :---: | :---: | :---: |
| `common/` | 8 → 6 | 1,091 → 919 → 913 | 880 → 745 → 742 | 51 → 18 → 16 | 21 → 1 | 0 | 0 | 0 | 18 | 0/64 |
| `workers/` + 根 | 8 → 6 | 160 → 31 → 31 | 109 → 20 → 20 | 5 → 0 → 0 | 1 → 0 | 0 | 0 | 0 | 3 | 0/1 |
| `runtimes/` | 5 → 6 | 982 → 1,007 → 985 | 792 → 808 → 795 | 30 → 10 → 8 | 1 → 1 | 0 | 0 | 0 | 20 | 0/81 |
| `platforms/` | 24 → 20 | 6,595 → 4,663 → 4,634 | 5,485 → 3,835 → 3,817 | 134 → 71 → 67 | 13 → 5 | 0 | 0 | 0 | 25 | 0/238 |
| `sglang/{__init__,abi/}` | 7 → 4 | 574 → 400 → 400 | 515 → 337 → 337 | 5 → 0 → 0 | 3 → 2 | 0 | 0 | 0 | 24 | 0/13 |
| `sglang/shared/` | 11 → 10 | 3,079 → 3,047 → 3,046 | 2,496 → 2,491 → 2,494 | 56 → 28 → 26 | 19 → 8 | 0 | 0 | 0 | 27 | 0/223 |
| `sglang/control/` | 11 → 9 | 2,511 → 2,505 → 2,493 | 2,029 → 2,048 → 2,043 | 43 → 17 → 17 | 4 → 4 | 0 | 0 | 0 | 27 | 0/187 |
| `control/Dockerfile` | 1 → 1 | 26 → 28 → 28 | 22 → 24 → 24 | 0 → 0 → 0 | 0 → 0 | 0 | 0 | 0 | 18 | — |
| **Phase 7A 总计** | **75 → 62** | **15,018 → 12,600 → 12,530 (-16.6%)** | **12,328 → 10,308 → 10,272 (-16.7%)** | **324 → 144 → 134 (-58.6%)** | **62 → 21 (-66.1%)** | **0** | **0** | **0** | **27 (≤30)** | **0/807** |

- **MF-2 闭环**：`runtimes/pytorch/control.py` 恢复模块顶层 `torch` / `torch.distributed as distributed` / `StorageWeakRef` 导入（L13–15），彻底消除 `if TYPE_CHECKING:`、7 处热路径/方法内懒导入与 16 处引号标注（340L → 324L）。
- **MF-3 闭环**：`raise` 由 144 净减 10 至 **134**，精确对应 MF-3 指定的 9 处兄弟猜忌/死包装/重复 `raise` 清除，加之 `sglang/shared/configuration.py` 抽取 `_unique_name` 合并 1 处重复唯一性校验；存续 134 处全部属于真实外部 JSON、硬件时钟、OS/NUMA/C-ABI、CANN SDK、SGLang 框架、跨进程 wire 边界或合法控制流/异常重抛，无真实边界被削弱。

### 4. 第四层：现代 Python 3.11 设计美感、类型准确性与视觉呼吸感 — **PASS**

- **Python 3.11 兼容与 Lint**：`ruff check --no-cache --target-version py311 src/python example` **0 告警**；Py 3.11.15 全量字节码编译全部 162 个 `.py` 文件零错误；`git diff --check -- src docker example` 零空白符瑕疵。
- **类型契约准确性（MF-1 闭环）**：全闭包 807/807 函数完整标注；MF-1 全部 21 组（27 个签名）经 AST 与源码逐条核验均与函数体和调用方一致；全闭包自动化静态类型一致性扫描（默认值 `= None` 联合类型、`@contextmanager` 返回迭代器、`-> None` 误返非空值）检出 **0 处异常**。
- **排版与空行可读性（MF-4 闭环）**：全闭包缩进块内无谓双空行 **0 处**（25 → 0）、方法定义前缺空行 **0 处**（2 → 0）、同模块精确重复导入 **0 处**（2 → 0）；单文件最大连续非空行 **27 ≤ 30**（出现在 `sglang/shared/calls.py` 与 `sglang/control/pd.py`），全局维持 18.0% 健康段落空行率。

---

## 三、Round 1 阻塞项（MF-1 ~ MF-4）闭合核验表

| 编号 | Round 1 阻塞要求摘要 | 仲裁独立源码与 AST 复核事实 | 状态 |
| :---: | :--- | :--- | :---: |
| **MF-1** | 修正 21 组（27 个签名）与实现/调用方矛盾的类型标注 | AST 逐条抽取核验 27/27 全部精确闭合：`common/cost.py:78,101`、`sglang/shared/{configuration.py:62, batches.py:301,342,348, resources.py:325, selection.py:208,241,358,401, disaggregated_calls.py:80,112,127,284, transport.py:135,196, calls.py:178,294}`、`sglang/control/{flow.py:212,292, scheduler.py:349,355, resources.py:187,240}`、`platforms/ascend/{analysis/queue_dependencies.py:223, host/services.py:16}`；`control/flow.py` 已删未用 `AbstractContextManager`，`shared/selection.py:10` 已补 `TracebackType` | **CLOSED** |
| **MF-2** | `runtimes/pytorch/control.py` 恢复顶层 PyTorch 导入，清除懒导入样板 | `control.py:13-15` 已恢复顶层 `torch` / `torch.distributed as distributed` / `StorageWeakRef`；AST 确认 `TYPE_CHECKING=False`、局部导入 `[]`、引号标注 `[]`，行数 340L → 324L | **CLOSED** |
| **MF-3** | 精准清除 7 文件 9 处兄弟猜忌/死校验包装/重复 `raise`，不碰真实边界 | 9/9 全部逐行核实移除且真边界完整：① `ascend/host/services.py` 删除 `state_transfer`，L134 直调 `services.service(piece)`（仲裁实测 `physical_peers=True` 返回测量样本、`False` 排除单卡 staging）；② `ascend/runtime/profiling.py:467` 复用 `check_status`；③ `ascend/trace_store.py:208-217` 删 `tasks < 0`；④ `ascend/analysis/commands.py:389-391` 删同函数 `start/finish` 自查；⑤ `common/capture.py:199-217` 删两处生命周期 `raise` 且保留 `self.closed`（L170/L216）；⑥ `runtimes/pytorch/capture.py:84-95` 精简 `declare_shape`/`shape_rule`；⑦ `sglang/shared/layouts.py:110-113` 改 `size == 1` 二分赋值（全仓两处调用方 `control/scheduler.py:79` 与 `observation/experts.py:133` 参数对齐）并保留 L117–118 / L151–152 几何守卫 | **CLOSED** |
| **MF-4** | 收拢 25 处缩进双空行、补齐 2 处方法前空行、合并 2 处同模块重复导入 | AST 实测全闭包 61 `.py`：缩进双空行 `[]`（0）、方法前缺空行 `[]`（0，`shared/configuration.py:168` 与 `shared/layouts.py:64` 均已补齐）、精确重复导入 `[]`（0，`control/flow.py:13` 与 `control/scheduler.py:17` 均已合并） | **CLOSED** |

> **Round 1 非阻塞建议落实复核（4/4 妥善处置）**：`sglang/shared/configuration.py:11-16` 已抽 `_unique_name` 复用；`sglang/control/resources.py:262` 已改标 `-> NoReturn`；`common/capture.py:80` 已补单行意图注释；`docker/images/sglang/Dockerfile:48` 与 `verification/autonomous.py:149` 已清除旧 reference 文案/字段；`sglang/acquisition/endpoints.py:19` `copy_sizes` 依约留归 Phase 7B。

---

## 四、Must Fix（阻塞项）

无（**0 项**）。

---

## 五、Suggestions（非阻塞建议，供后续 Phase 顺手收口）

1. **`sglang/shared/` 4 处同模块绝对与相对导入混用**：`shared/{disaggregated_calls.py:13,15, resources.py:11,13, selection.py:16,19, transport.py:12,15}` 各以两条语句分别绝对导入 `ActionCall`、相对导入 `CallSegments`，后续触及时可顺手合并为单条 `from .calls import ActionCall, CallSegments`。
2. **`runtimes/pytorch/control.py:22-23` 顶层类型别名间双空行**：`Scalar` 与 `MetadataExchange` 两行顶层 `TypeAlias` 间存在双空行（非缩进块内，不影响可读性），后续可顺手收为单空行。
3. **计划内留待 Phase 7B 清理的过渡项**：`sglang/acquisition/endpoints.py:19`（无调用方的 `copy_sizes`）、`platforms/ascend/analysis/commands.py::ScopedTasks` 与 `sglang/shared/lowering.py::AttentionCatalog`（按 `plan.md` §1.3 随 Phase 7B 旧采样配方整体退场）。

---

## 六、验证复核与双审仲裁台账

### 6.1 综合验证矩阵（全流程 `--runtime runc --network none`，零 NPU 依赖）

两份独立审查草案（A/B）均在独立临时目录与独立测试镜像下完整复跑了全部 5 道离线门禁并完成清理；本仲裁进一步独立复核了 Gate 1、Gate 2（modeling 零 torch + Dockerfile COPY）、Gate 3（`prologue.verification.tests` 8/8 + 160 `SYMBOLS` + 3 条 `implementation` 串）、Gate 4 核心回归点（`0-sdk/trace.json` 打包格式 + `ObservedServices` 物理/单卡分流）及宿主机 Docker / Git 环境卫生（`HEAD = b098920`，无残留测试镜像/容器/临时文件）：

| 门禁 | 覆盖范围与执行环境 | 复核结论 |
| :--- | :--- | :---: |
| **Gate 1（Lint / Py 3.11 编译 / 死引用 / AST）** | `ruff check --no-cache --target-version py311 src/python example`（0 告警，仲裁复跑）；Py 3.11.15 编译全部 162 `.py` 文件（rc=0，仲裁复跑）；`git diff --check -- src docker example`（零瑕疵，仲裁复跑）；全仓死引用扫描 = 0；AST 62 文件 / 12,530 LOC / 10,272 非空 / 134 `raise` / 21 `isinstance` / 0 `type() is` / 0 `.require(` / 0 `from __future__` / MaxNB 27 / 0/807 未标注 / 0 缩进双空行 / 0 缺空行 / 0 重复导入 / 0 类型异常（仲裁独立全量复跑一致） | **PASS** |
| **Gate 2（离线重建 & 三镜像物理隔离）** | 离线重建 `prologue-control`（Py 3.11.15）：精确 36 `.py` 逐字节一致、24 模块全导入零 `torch_npu`、0 禁入文件（A/B 独立双跑）；`prologue-phase3-sglang:local`（Py 3.11.15 CPU `runc`）：13 核心模块导入、`--local-shards` 三件套可调用、CLI 标志正确（A/B 双跑）；`prologue-modeling:ubuntu24.04`（Py 3.12.3）：24 模块严格零 `torch`/`torch_npu`（A/B + 仲裁三方一致）；两份 `Dockerfile` `COPY` 源 100% 存在（仲裁复核） | **PASS** |
| **Gate 3（单测 / 符号与不变量）** | `prologue.verification.tests` **8/8 OK**（0.012s，仲裁复跑）；`SYMBOLS` **160/160**（156 SGLang + 4 Ascend）与 `b098920` 逐字一致、3 条已发布 `implementation` 串逐字一致（仲裁复核）；Py 3.11.15 & Py 3.12.3 双环境 Workload / Configuration（拒 `bool` 及重名 ID）/ KV & Expert 布局 / 多 rank `CollectiveCalls` & `PointToPointCalls` / `DeviceCalibration` & `AscendDeployment` 不变量全通（A/B 双跑） | **PASS** |
| **Gate 4（Phase 3 真实数据离线回归）** | 只读挂载 `data/physics-probing/phase3/layer3/`：`serving_facts`（11,646 scopes / 148,959 spans / 199,762 deps / 70,146 device_services，无死字段）、`HostCostSamples.export`（915 样本及 `qualification`）、`AscendExport.device_services`（788,880 全量含 38,036 HCCL 及 750,844 non-HCCL 逐项一致）（A/B 双跑）；`AscendTransportProfile` 解析打包 `0-sdk/trace.json` 得 `[('HCCS', 'SDMA')]` 且 `ObservedServices.service` 物理/单卡分流正确（A/B + 仲裁复跑） | **PASS** |
| **Gate 5（实时离线 CPU 控制面 E2E）** | `build/phase6/release/prologue` + 重建 `control` 镜像（无 `--platform-domain`）+ `prologue-modeling`：① Phase 4 refit + `base.json` 得 **`52,369,057,121 ns / 5,757,120 events`**（**0 ns 偏差**）；② `predict.json` 得 **`79,957,500,000 ns / 4,447,852 events`**；③ 原版 `shared-release` 复现既有 `batch.attention_pairs` gap；④ `PredictionSession` 常驻 `--batch` 连续 2 轮均得 **`3,315,000 ns / 17,116 events`** 与 `controlled/result.json` 一致；零残留容器与测试镜像（A/B 独立双跑，仲裁确认宿主机无残留） | **PASS** |

### 6.2 双审一致性与仲裁校准记录

- **核心共识**：Draft A 与 Draft B 独立得出完全一致的最终裁决（`PASS`、`Must Fix = 0`）、完全逐项吻合的 8 子系统 AST 量化总账（62 文件 / 12,530 LOC / 10,272 非空 / 134 `raise` / 21 `isinstance` / 0 遗留项）、完全一致的 MF-1 ~ MF-4 闭环证据以及相同的 3 条非阻塞建议，**无实质技术分歧**。
- **细节事实校准（仲裁吸收修正）**：
  1. `MaxNB = 27` 实际同时出现在 `sglang/shared/calls.py` 与 `sglang/control/pd.py`（Draft B 仅列前者），终版据实并列（均 ≤ 30）；
  2. Round 1 非阻塞建议实际 4 组全部妥善收口（Draft B §1 摘要误写“3 处”，同时在 §2.2 另记了 2 处旧字面量清理），终版统一按 4 组精确登记；
  3. 合并两份草稿对非阻塞建议的精确文件行号锚点，并将两份临时草稿 `review-r2.a.md` / `review-r2.b.md` 按规程清理删除。
