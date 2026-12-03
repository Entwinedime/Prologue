# Phase 4 独立深度审查报告（Round 3 定稿）

- **审查对象**：`/home/prologue`（分支 `physics-modeling-and-modernization`，相对基线 `0b441f0` 工作区改动：`78 M` 含 `77` 处 C++/CMake 与 `1` 处 `phase4/plan.md`、`10 D`、`12` 新增 C++ 文件；`0` 处 `src/python/` 或 `example/` 修改；严格限定于 Closure C 与明确登记的 Phase 2/3 C++ 过渡缝，工作区无多余临时文件）
- **审查与合入人**：`p4-review-gemini-r3`（初审）→ `p4-rev-merge-gemini-r3`（Step 7 独立源码核验、合并与反钻牛角尖守门定稿）
- **权威基准**：`AGENTS.md`、`modern-cpp`、`codebase-design`、`ponytail`、`outline.md`、`phases/phase-4-cpp-engine-core-closure.md`、`phase4/plan.md`、`phase4/reviews/review-r2.md`、`swarm-workflow.md`
- **最终裁决（Final Verdict）**：**`PASS`**（**0 项 Must Fix**，**1 项非阻塞建议 `S-1`**；Round 2 全部 3 项 Must Fix 与 3 项非阻塞建议已精准、最小化闭环，新触及文件与全量 Layer 1 / Layer 2 门禁经独立容器重建复测全绿，Step 7 独立复核无阻塞回归，可封版并推进 Phase 5）

---

## 一、执行摘要（Executive Summary）

经逐行独立审查 Round 3 全部 13 份改动文件（含新增触及的 `core/graph/{dependency_order.hpp,graph.cpp}` 及 `core/contracts/`、`core/templates/`、`core/serving/` 精准修复点），并在只读挂载 `/home/prologue` 的隔离 Docker 容器（`--runtime runc --network none`）中独立重新编译基线 `0b441f0` 与候选版本、复跑全套 Layer 1 与 Layer 2 门禁，确认 Phase 4 已完整达成全闭包现代化、零 JSON 核心、单轨迹 `--collect-gaps` 扫描、边界缺陷修复与统一构建收口目标：

1. **Round 2 全部 3 项 Must Fix（MF-1..MF-3）与 3 项 Suggestions（S-1..S-3）彻底闭环**：
   - **MF-1**：`InterfaceConstruction`（`core/templates/library.cpp:212-251`）保留每个子调用的 `visible` 边界表，直接沿 `call.contract.ports` 与 `call.contract.causality` 校验 imported / exported / internal `destination_port` 到父 `packed` 输出的因果可达性，不再向 `endpoints_`/`successors_` 追加孤立顶点；真实归档 PD `receiver.json`（`request_to_token.row_copy`）独立实测投影逐字节一致、模板语义一致且 2 份定义 SHA-256 逐位匹配。
   - **MF-2**：将调度与串行链校验从 `CoarseGraph::validate_edges` 单一事实源抽离为 `validate_schedule`（`core/graph/dependency_order.hpp:44-50`、`core/graph/graph.cpp:174-212`），在 `core/templates/validation.cpp:149-216,346-348,356-367` 与 `core/templates/families.cpp:58,118,172` 对全部根帧及各条 `alternatives` 替代分支、`LocalImplementation` donor 与 `share_observed_bodies` 跨调用方共享体的单替换谱系执行静态展平校验，既阻断外部断链与跨边界工作进入 `Timeline::insert`，又不误杀由父图串联的合法嵌套子帧，且 `InstantiationMode::Runtime` 热路径保持零全图校验开销（完整 `CoarseGraph::validate()` 仍由模板编译生产端 `entries.cpp:151` 与 `InstantiationMode::Full` 路径提供）。
   - **MF-3**：`ServingAction`（`core/contracts/serving.hpp:111`）新增轻量 `invocation_condition`，由 `core/serving/serving_io.cpp:474` 在 `yyjson` 边缘直接保留 `condition.wire_json()`，而 `action.condition` 维持归一化模板键；`core/serving/service_times.cpp:46` 构造 `GapInvocationSummary` 时优先使用原始线帧条件，独立实测 `batch_transform`（`filter/empty`）、`segment(result)`（`entry/exit`）与 `query(read)`（`phase`）在 `cost-gap.json` 与 `--collect-gaps` `gaps.json` 中均与基线 `0b441f0` 逐字段一致。
   - **S-1..S-3**：`query-template`（`template_io.cpp:737-745`）兼容无 `"id"` 成员几何查询且与基线输出逐字节一致，同时保持 `read_scope_work` 的请求 ID 唯一性约束；`controller/native.cpp:178,260` 尾随冒号已清除；GCC 11.4 独立探针 3/3 构型零编译告警且 2/2 CTest 全绿。
2. **全量 Layer 1 / Layer 2 独立复核全绿**：
   - `src/engine/core/` 与 `src/engine/adapters/` 全部 **74/74** 非 `*_io` / 非 `tests.cpp` 文件经 `g++ -std=c++23 -E -H` 预处理均 `exit 0` 且 **`0` 次命中 `nlohmann`**；
   - Release（5/5）、Debug ASan/UBSan CPU（5/5）、Debug ASan/UBSan CANN SDK（6/6）、Debug TSan（2/2，无需显式指定 `test_ascend_hal`）、GCC 11.4 独立探针（默认 `LD_PRELOAD` 下 3/3 构建 + 2/2 CTest）均为 **0 error / 0 compiler warning / 0 sanitizer 报告**；`clang-format 18.1.3`（86/86 修改及新增 C++ 文件变更区）、`ruff check --no-cache src example` 与 `git diff --check 0b441f0` 全绿；
   - Layer 2 独立实测：Phase 2 物理等价性 `2,566/2,566` `0 ns` 偏差 + `3,129` 缺口一致（共 `5,695` 点）与 `7/7` 契约 + S-5/S-6 全绿；7 拓扑与基线 `0b441f0` 全链路一致；实时 512-token `long-decode-c1` 0-gap（`completed_ns = 52,369,057,121`、`0 ns` 偏差）、`residual`（8/8）/`primitive`（4/4）/`external`（3/3）三类 `--collect-gaps` 展开重查 100% 一致、实时 1,102 动作 `verify structure`（`actions_matched`, `full_node_coverage=True`, `unconsumed=0`）全绿。

---

## 二、Round 2 整改项与新触及文件逐项核验表

### 2.1 Round 2 Must Fix（`MF-1..MF-3`）核验

| 编号 | Round 2 缺陷摘要 | Round 3 源码锚点与独立实证核验结论 | 状态 |
| :--- | :--- | :--- | :---: |
| **MF-1** | `InterfaceConstruction` 对 imported / 非直出 `row_call` `destination_port` 误建孤立顶点，导致真实 PD `receiver.json` 编译崩溃 | `src/engine/core/templates/library.cpp:212-251` 保留每个子调用的 `child_boundaries`（`visible` 同时映射 `imports` 与 `exports`），通过 `call.contract.ports` 查找 `row->destination_port` 边界，若在 `visible` 中直接检 `source == target \|\| reachable(source)[target]`，否则沿 `call.contract.causality` 检经 `visible` 到达 `target`，不再调用 `event(callee, ...)` 亦不污染 `endpoints_`/`successors_`；`core/templates/tests.cpp:153-214` 覆盖 3 类正例与 1 类负例；独立实测归档 PD `receiver.json`（`request_to_token.row_copy`）投影与基线 `0b441f0` 逐字节一致、模板语义一致、2 份定义 SHA-256 逐位匹配 | **CLOSED** |
| **MF-2** | `InstantiationMode::Runtime` 跳过 `CoarseGraph::validate()` 后，模板加载与候选组合缺少静态 `serial` 资源链连续性校验，导致断链在 `Timeline::insert` 静默并行并丢尾事件 | 将调度与串行链检查提取为共享单源函数 `validate_schedule`（`core/graph/dependency_order.hpp:44-50`、`core/graph/graph.cpp:174-212`，同时服务于 `CoarseGraph::validate_edges` 与模板静态校验）；`core/templates/validation.cpp:149-216,346-348,356-367` 与 `core/templates/families.cpp:58,118,172` 对每条根帧及各条 `alternatives` 分支、`LocalImplementation` donor 与 `share_observed_bodies` 的单替换谱系执行静态展平校验，不孤立误杀合法子帧；`core/templates/tests.cpp:216-296` 覆盖单帧断链、跨未切分串行边界工作、跨子调用断链、非法 `alternative`、非法 donor 及父图补链合法子帧；独立 CLI 外部 `templates.json` 负例确认在加载边界即 fail-fast 拒绝（关于手工构造合成图的进一步静态区间检查边界见 `S-1` 与 §4.2） | **CLOSED** |
| **MF-3** | `serving_io.cpp` 用归一化查找键覆盖 `ServingAction::condition`，导致 `cost-gap.json` 与 `gaps.json` 的 `invocation.condition` 有损丢失 | `core/contracts/serving.hpp:111` 新增 `CanonicalJson invocation_condition{}`；`core/serving/serving_io.cpp:473-474` 保持 `action.condition = decode.condition(name, condition)` 供模板查找，并在 `yyjson` 边以 `{ condition.wire_json() }` 零二次解析保留原始条件；`core/serving/service_times.cpp:46` 在 `GapInvocationSummary` 优先使用 `invocation_condition`；`core/serving/tests.cpp:271-303` 与独立 `AF_UNIX` 可执行文件实测验证 `batch_transform`（`filter/empty`）、`segment(result)`（`entry/exit`）与 `query(read)`（`phase`）三类归一化动作在 `cost-gap.json` 和 `--collect-gaps` `gaps.json` 中均原样保留原始条件并与基线 `0b441f0` 一致 | **CLOSED** |

### 2.2 Round 2 Suggestions（`S-1..S-3`）与新触及文件核验

| 编号 / 文件 | 核验要点 | 源码与实证核验结论 | 状态 |
| :--- | :--- | :--- | :---: |
| **S-1** | `query-template` 兼容无 `"id"` 的成员几何查询 | `core/templates/template_io.cpp:737-745` 轻量读取 `context_tokens`/`new_tokens`（`"id"` 置空）并保留 `demand.dump()` 作缺口上下文，同时保持 `read_scope_work` 的非空唯一 ID 约束（`core/templates/tests.cpp:135-140`）；独立 CLI 对照基线 `0b441f0` 覆盖与缺口两种情形均**逐字节一致** | **CLOSED** |
| **S-2** | `controller/native.cpp:178,260` 异常消息尾随 `": "` | 两处尾随冒号已清除；全仓 `src/engine/` 扫描无残留尾随 `": "` 异常字面量 | **CLOSED** |
| **S-3** | GCC 11.4 独立探针构建（含上游 `TorchConfig.cmake` 告警口径确认） | 在 `prologue-cohesion-sglang:ubuntu22.04`（保留默认 `LD_PRELOAD`）独立重跑全部 3 组探针构型与 2/2 CTest：0 compiler error / 0 compiler warning，仅复现文档记录的上游 `TorchConfig.cmake:22` `kineto_LIBRARY-NOTFOUND` 提示 | **VERIFIED** |
| **新触及：`core/graph/{dependency_order.hpp,graph.cpp}`** | `validate_schedule` 抽离设计与合规性 | 以非拥有 `std::span` 表达纯算法单源契约（无重复代码、无 `nlohmann` 引入、无冗余内部防御），`CoarseGraph::validate_edges` 直接解构其返回的 `ValidatedSchedule`（`successors`, `order`），语义与基线 100% 等价；通过 74/74 零 JSON、`-Wall -Wextra -Wpedantic -Wconversion -Wshadow`、ASan/UBSan 与 `clang-format 18.1.3` 检查 | **CLEAN** |

---

## 三、Must Fix、Suggestions 与工程观察

### 3.1 Must Fix（阻塞项）

**无（0 项）。**

### 3.2 Suggestions（非阻塞建议 — 1 项）

Round 2 全部非阻塞建议 `S-1..S-3` 已收口或复核完毕；Step 7 独立核验后降级留存 **1 项非阻塞演进建议**（不触发 `REDO`）：

1. **S-1（`src/engine/core/templates/validation.cpp:149-203` & `src/engine/core/graph/graph.cpp:155-172,234-257`：静态根展平校验可按需复用 `ordered_intervals` 覆盖手写外部模板的状态区间因果）**：
   - `validation.cpp:149-203` 当前将根展平后的 `events`/`work`/`edges` 交由 `prologue::validate_schedule` 检验，未同步校验 `kv_accesses`/`slot_accesses`（以及 `port.wait`/`port.rendezvous`）的同资源、作用域包含与 `start ->* finish` 区间因果顺序。对于 Prologue 自身管线产出的全部真实模板，该不变量已由编译生产端 `entries.cpp:151` `CoarseGraph::validate()`、`local.cpp:105`/`validation.cpp:333`（禁止 `LocalImplementation` 携带状态访问）及 `TemplateInterface::causality` 单所有者保证，且 `InstantiationMode::Full`（`instantiate`/`--trace`/`--execution-inputs`/`prologue_local_graphs`）继续执行完整 `CoarseGraph::validate()`。若后续在改动 `core/templates/validation.cpp` 或 `core/graph/graph.cpp` 时希望进一步加固对手工篡改 `templates.json`（如将 `slot_access` 反写为 `start=B, finish=A`）的加载期拦截，可将 `graph.cpp:234-257` 的 `ordered_intervals` 检查复用于 `validation.cpp` 静态根展平路径（约 20 行、零 `Runtime` 热路径开销）。

### 3.3 Observations（独立核验事实说明与架构亮点）

1. **`validate_schedule` 单一事实源抽离得当**：Round 3 未在 `core/templates/validation.cpp` 中复制一份 Kahn 排序与串行链前沿扫描逻辑，而是将核心调度检验从 `CoarseGraph::validate_edges` 提取至 `core/graph/dependency_order.hpp` / `graph.cpp` 供图与模板两处复用，完全契合 `AGENTS.md` §1、`codebase-design` 与 `ponytail` 原则。
2. **PD `receiver.json` 原始文本两处 `0.0` vs `0` 属预期规范化**：独立对照 `0b441f0` 与候选版本对归档 PD `receiver.json` 的编译结果，确认投影输出逐字节一致、全部 2 份模板定义 SHA-256 逐位一致；唯一文本表示差异位于 `$.domain.implementation.model.attention_dropout` 与 `$.local_domain.model.attention_dropout`（`0.0` → `0`），正是 `phase4/plan.md` §2.2.2 明确规定的 `CanonicalJson` 比较键整值浮点归一语义，非缺陷。
3. **2.9 GB Full Trace 首段并发 `resource` 记录序说明**：`data/physics-probing/phase4/round3/verification-commands.log` 记录的 `long-full` 原始 `cmp` 差异仅发生在 `t = 0` priming 阶段的 4 条并发 `resource` 查询记录（TP2 双 worker 进程在 `t = 0` 经 socket 并发初始化的固有调度顺序，作为无序集合完全等价，其余全部字节至 2,900,564,972 字节末尾 SHA-256 逐位一致），且结果 JSON 确定性字段与基线 `0 ns` 偏差，属多进程 priming 并发序而非引擎回归。

---

## 四、独立验证复核台账与 Step 7 守门摘要

### 4.1 独立验证复核台账（`p4-review-gemini-r3`）

以下全部验证均由本审查员在只读挂载 `/home/prologue` 的隔离 Docker 容器（`--runtime runc --network none`）或只读宿主机检查中独立重建并执行，全部临时构建产物位于 `/tmp/p4-rev3-*` 且已在验证结束后清理完毕，`/home/prologue` 无任何残留文件：

| 验证类别 | 独立执行环境与命令要点 | 实测观测结果 | 结论 |
| :--- | :--- | :--- | :---: |
| **Release 全量构建 + 纯 CPU CTest** | `prologue-modeling:ubuntu24.04`（GCC 13.3.0）：独立编译基线 `0b441f0`（`git archive`）与候选工作树（`cmake -G Ninja -DCMAKE_BUILD_TYPE=Release && cmake --build --parallel 24 && ctest --output-on-failure`） | 69/69 目标编译通过，**0 error / 0 warning**；**5/5 CTest 全绿**（`performance`/`graph`/`templates`/`serving`/`runtime_timing_test`） | **PASS** |
| **74 文件 Zero-JSON 预处理门禁** | 同容器遍历 `src/engine/core/` 与 `src/engine/adapters/` 全部非 `*_io.{hpp,cpp}` / 非 `tests.cpp` 文件执行 `g++ -std=c++23 -Isrc/engine -I/work/rel/src/engine/generated -x c++ -E -H <file> -o /dev/null`（先断言 `exit == 0`） | **74/74 `exit == 0` 且 `0` 次命中 `nlohmann`**（`contracts` 6、`graph` 11、`performance` 5、`templates` 13、`serving` 33、`adapters/sglang` 6） | **PASS** |
| **Debug ASan/UBSan（CPU + CANN SDK）** | 同容器 `-DCMAKE_BUILD_TYPE=Debug -DPROLOGUE_SANITIZER=asan_ubsan`（无 SDK；及只读挂载 `/usr/local/Ascend/cann-8.5.0/aarch64-linux/include`） | 0 compiler warning；CPU **5/5 全绿**；CANN SDK **6/6 全绿**（含 `prologue_ascend_observer` 与 `native_calls_test`），0 ASan/UBSan 报告 | **PASS** |
| **Debug TSan 探针并发测试** | 同容器 `-DCMAKE_BUILD_TYPE=Debug -DPROLOGUE_SANITIZER=tsan -DPROLOGUE_ASCEND_INCLUDE_DIR=/cann`，构建 `--target runtime_timing_test native_calls_test prologue_gloo prologue_ascend_observer`（不显式传 `test_ascend_hal`） | `test_ascend_hal` 自动编出，0 compiler warning；**2/2 CTest 全绿**，0 TSan race | **PASS** |
| **GCC 11.4 独立探针回归（默认 `LD_PRELOAD`）** | `prologue-cohesion-sglang:ubuntu22.04`（GCC 11.4.0 / CMake 3.22.1，保留默认 `LD_PRELOAD`）：构建 `src/probes/ascend` 全量、`src/probes/pytorch`、`PROLOGUE_PROBE_TESTS_ONLY=ON` + CTest | 3 组构型 **0 compiler error / 0 compiler warning**（仅上游 `TorchConfig.cmake:22` `kineto_LIBRARY-NOTFOUND` 提示）；**2/2 CTest 全绿** | **PASS** |
| **格式、Lint 与红线检查** | 容器 `clang-format 18.1.3`（全部 74 处修改 C++ 文件变更区 + 12 份新增 C++ 文件全量）；宿主机 `ruff check --no-cache src example`、`git diff --check 0b441f0 -- . ':!.personal' ':!docs/note.md'`、`git status` 范围检查 | 86/86 C++ 文件 `0` 格式违规；`ruff` `All checks passed!`；`git diff --check` 0 问题；`src/python/` 与 `example/` 0 改动；无多余未追踪文件 | **PASS** |
| **MF-1 归档 PD `receiver.json` 基线对照** | `prologue-modeling:ubuntu24.04`：分别以基线 `0b441f0` 与候选二进制执行 `prologue project` + `prologue templates` 处理归档 `receiver.json`（`request_to_token.row_copy`） | 投影**逐字节一致**；模板语义一致且 2 份定义 SHA-256 逐位一致；仅 `domain`/`local_domain` 中 2 处 `attention_dropout` 依 `CanonicalJson` 规范呈 `0` vs `0.0` | **PASS** |
| **MF-2 外部 `templates.json` 串行链 CLI 负例** | 同容器构造外部断链 `templates.json`（`0->1` 与 `2->3` 断链；及 `0->3` 跨未切分串行边界工作）交候选 `prologue query-template` 加载 | 两类非法外部模板均在加载边界 fail-fast 退出非零，精确报 `incomparable or discontinuous event boundaries` 与 `crosses an unsplit serial resource boundary` | **PASS** |
| **MF-3 可执行文件级条件保留对照** | 同容器以受控 `AF_UNIX` peer 分别驱动基线 `0b441f0` 与候选 `prologue serve`（常规与 `--collect-gaps`），覆盖 `batch_transform`（`filter/empty`）、`segment(result)`（`entry/exit`）、`query(read)`（`phase`） | 3/3 归一化动作均命中对应归一化模板键，且 `cost-gap.json` 与 `gaps.json` 的 `invocation.condition` **100% 原样保留原始线帧条件**（与基线 `0b441f0` 一致） | **PASS** |
| **S-1 `query-template` 纯几何成员基线对照** | 同容器对无 `"id"` `members: [{"context_tokens": 0, "new_tokens": 1}]` 分别运行基线 `0b441f0` 与候选 `prologue query-template`（覆盖与缺口两种情形） | 覆盖与缺口两份输出均与基线 `0b441f0` **逐字节一致** | **PASS** |
| **Phase 2 物理等价性 + 契约 + S-5/S-6** | 同容器以候选 `/work/rel/prologue cost-points` 重跑 5,695 点 + `check_physical_parity.py`、`check_contracts.py`（7 套件）与 S-5/S-6 CLI 回归 | **2,566/2,566 成功点 `0 ns` 偏差**、**3,129 缺口一致**；**7/7 契约全绿**；S-5（矛盾 `external`+`transport` 拒绝）与 S-6（`2.0`=`2`、`bool` 隔离、`2^63` 边界安全）全绿 | **PASS** |
| **7 拓扑基线全链路对照** | 同容器对 `data/physics-probing/phase3/round3/layer2/` 全部 7 组真实多拓扑（`moe-0`、`pd-0-prefill`、`pd-1-decode`、`pp3-0..2`、`tp2-f1`）对照基线 `0b441f0` 与候选 `project --evidence`/`templates`/`action-layouts`/`work-identities`/`work-costs`/`prologue_local_graphs actions + expand` | **7/7 拓扑 100% 一致**（6 组单库展开 `attempted == built` 逐项相等，`moe-0` 退出码一致） | **PASS** |
| **实时端到端长流、三类 `--collect-gaps` 重查与 `verify structure`** | `prologue-control:stage2-qualified-hooks` + 候选 `/work/rel/prologue`（全 `--runtime runc --network none`）：实跑 512-token `long-decode-c1` 0-gap、`long-decode-c4` residual 扫描、`without-tp2-allreduce` primitive 扫描、三类缺口展开重查（含归档 `external` 截断报告）及 1,102 动作 `verify structure` | `long-decode-c1` 0-gap：`status="complete"`, `unique_gaps=0`, `completed_ns=52,369,057,121`（512 输出与基线 `0 ns` 偏差）；`residual`（8/8）、`primitive`（4/4，74,752 hits）、`external`（3/3）均无伪 `result.json` 且在 `CostRequirements.gap()` 与 `cost-points` 双入口 **100% 匹配**；`verify structure` `actions_matched`（`1102` 动作、`full_node_coverage=True`、`unconsumed=0`、`logical_boundaries=1`、`jointly_realized`） | **PASS** |

### 4.2 Step 7 独立核验、吸收与反钻牛角尖守门摘要（`p4-rev-merge-gemini-r3`）

对照当前工作树源码、基线 `0b441f0`、`phase4/plan.md`、`AGENTS.md` §1 与 `swarm-workflow.md` §4.2，对 `review-r3.gpt-suggestions.md` 全部 **2 条独立复核建议**逐条核验处置如下：

1. **驳回/舍弃 GPT #1（“兄弟替代分支可同时破坏串行链” → Discarded，不入 `Must Fix` 亦不建议改动）**：
   - **机械核实**：经逐行核对 `validation.cpp:149-216,346-348,356-367`、`selection.cpp:143-160,190-211,224-234`、`graph.cpp:197-210`、`instance.cpp:88-90` 与 `timeline.cpp:188-209,235-244`，确认若在内存中手工构造一条非物理外部模板（同一串行线程根边 `A→B`，两个兄弟子调用同时导入 `(A, B)`，主分支 `p=0` 各为 `A→B`，替代分支 `p=1` 各在 `(A, B)` 内插入 `A→S_i→F_i→B`），单替换展平校验会分别通过，而在 `p=1` 同时选中双兄弟分支时 `Full`/基线拒绝而 `Runtime` 会将其交由 `Timeline` 并行执行。据此已将本报告 §一、§2.1 对 `MF-2` 的描述精准限定为“单替换谱系静态展平校验”。
   - **驳回理由（反钻牛角尖与极简防线门禁）**：
     1. **真实管线不可达**：经核查 `projection.cpp:115-177`（L153-156 禁止同一串行资源上非嵌套兄弟 span 重叠）、`entries.cpp:136-148`（为每条串行资源重建唯一线性链并在根作用域声明 `resource.enter`/`resource.exit`）、`production.cpp:116-122`、`local.cpp:114`（禁止 `LocalImplementation` 隐藏资源）与 `template_io.cpp:942-949`（`supplement_template` 对改变 `TemplateInterface` 的子分支强制触发 `caller_evidence_required`），任何由 Prologue 编译或增补生成的真实模板中，兄弟作用域在任一串行资源上的区间必然两两不交且由调用方可见的 `TemplateInterface` 边界切分，因此单替换展平校验已结构性蕴含任意同时兄弟替换的串行链健全性；GPT 给出的重叠双兄弟 `(A, B)` 仅存在于脱离物理观测的手工合成 JSON 中。
     2. **修复代价失衡**：GPT 要求在 `FamilyIndex` 建立“可同时选中候选”的组合约束，在通用 `TemplateGuard`（含 `Add`/`Mul`/`FloorDiv`/`Mod`/`Min`/`Max` 整数表达式）下涉及守卫联合可满足性判定或指数级兄弟分支笛卡尔展开，属典型的面向非物理合成输入的过度工程与冗余防御，违背 `AGENTS.md` §1、`ponytail` 与 `swarm-workflow.md` §4.2。需对不受信任/手改图执行全量校验时，既有 `InstantiationMode::Full`（`instantiate`/`--trace`/`--execution-inputs`）已完整覆盖。
2. **降级吸收 GPT #2（“KV/Slot 状态区间静态因果约束未迁移” → Downgraded to 非阻塞建议 `S-1`，不入 `Must Fix`）**：
   - **机械核实**：经核对 `validation.cpp:149-203,278-288`、`graph.cpp:155-172,234-257`、基线 `0b441f0:instance.cpp:90` 与 `dependencies.cpp:160-174,218-248`，确认 `validation.cpp` 仅检验状态访问端点引用合法性，未将 KV/Slot 区间同资源、作用域包含与 `start ->* finish` 因果判定迁入静态根展平检验；若手工篡改外部 `templates.json` 将 Slot 写区间倒置为 `start=B, finish=A`（其中 `A→B`），基线与 `Full` 会报 `"semantic interval must start before it finishes"`，而 `Runtime` 会透传给 `GraphDependencies` 将 `A` 视作写完成边界。
   - **降级理由（单所有者与防止防御性打地鼠）**：经全仓排查（`src/python/` 零处直接构造 `TemplateDefinition::{kv_accesses,slot_accesses}`），全部真实模板均经 `entries.cpp:151` `CoarseGraph::validate()` 严格校验后才由 `TemplateCompiler::extract` 编译产出，`local.cpp:105`/`validation.cpp:333` 禁止 `LocalImplementation` 携带 KV/Slot 访问，且 `alternatives`/`share_observed_bodies` 保持 `TemplateInterface::causality`；因此真实 Prologue 模板不可能出现倒置状态区间。`CoarseGraph::validate()` 中尚余 `port.wait`/`port.rendezvous` 区间因果、`WorkKind::Collective` 秩/唯一性、`work` 作用域归属与重复 `library.resources` 等同类约束——若允许以手工篡改的内部编译产物 `templates.json` 逐条触发 `REDO`，将陷入违背 `AGENTS.md` §1（逻辑责任而非兄弟猜忌）与 `swarm-workflow.md` §4.2（严禁以脱离真实触发路径的假想极端场景触发无意义 `REDO`）的无休止防御性打地鼠。鉴于将 `ordered_intervals` 复用到静态根展平校验本身轻量可控（~20 行、零 `Runtime` 热路径开销），合理降级记录为非阻塞建议 **S-1**，最终裁决维持 **`PASS`**。
