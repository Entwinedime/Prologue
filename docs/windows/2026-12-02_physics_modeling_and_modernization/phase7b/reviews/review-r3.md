# Phase 7B 定稿审查报告（Round 3）

> **仲裁员**：`p7b-rev-merge-r3`（独立仲裁与源码复核，合入并裁决 `review-r3.a.md` / `review-r3.b.md`）  
> **审查对象**：分支 `physics-modeling-and-modernization`，相对基线 `57349b7` 的 Phase 7B Round 3 完整工作树（含 `observation/`、`acquisition/`、已登记跨闭包接缝、`src/engine/core/graph/projection.cpp`、`src/engine/core/performance/{work_features,tests}.cpp`、`docker/images/sglang/` 与 `tests/python/test_sglang_primitives.py`）  
> **评判基准**：`AGENTS.md` §1–§2、`swarm-workflow.md` §4 四支柱宪法、`phase7b/plan.md` 与 `phase7b/reviews/review-r2.md`（`MF-R2-1`、`MF-R2-2`）

---

## 一、总体结论

**`PASS`**（`Must Fix`：**0 项**；`Suggestions`：**2 项**非阻塞跨阶段交接）。

两位独立审查员（Draft A 与 Draft B）均一致给出 **`PASS`** 结论，且仲裁员已对照当前工作树源码与双容器离线只读门禁 100% 独立复现核实：

1. **`MF-R2-1` 已根治闭环**：`src/python/prologue/integrations/frameworks/sglang/observation/call_ports.py:80-99` 对未声明形状张量的回退行符号解析已按 `match scope["role"]` 严格隔离，彻底阻断 MoE 非专家层（`layer`/`attention` 等）静默误绑 `expert_received_tokens`，同时完整保持 `experts`/`expert_compute` 专家行符号绑定、`declared_shape` 最高优先级与 2D 展平 `q_norm`/`k_norm` 整除倍数推导；
2. **`MF-R2-2` 已闭环**：`tests/python/test_sglang_primitives.py:302` 补齐 `patch.object(plugin.ctypes, "CDLL", return_value=object())`，在保留镜像默认 `LD_PRELOAD`（`/opt/prologue/lib/libprologue_ascend_observer.so:/opt/prologue/lib/libprologue_gloo.so`）的 `prologue-phase3-sglang:local`（Py3.11.15）容器内直接执行 `unittest discover -s tests/python -v` 零报错全绿通过；
3. **格式打磨与离线门禁全绿、零回归**：Round 3 顺手清净 `review-r2.md` Suggestion #2 的 3 个改动 C++ 文件 `clang-format` 折行、`observation/staging.py:31,56` 2 处裸 `AbstractContextManager` 与若干空行细节；`ruff py311`、`ruff format`、`clang-format`、`git diff --check`、全量 AST 审计、`prologue.verification.tests`（8/8）、GCC 13.3 C++23 Release + CTest（5/5）、Modeling Py3.12 含 18 原语 C++ round-trip 单测（12 ok / 3 PyTorch-skip）、SGLang Py3.11 默认 `LD_PRELOAD` 单测（11 ok / 4 binary-skip）、7 模块零 `torch`/零 `prologue.host` 隔离与 Py3.11 独立 wheel 构建安装验证全部通过。Round 3 改动严格限定于离线符号分发、测试与格式微调，符合 `review-r2.md` §1 无需重跑 910B3 真机捕获的裁决。

---

## 二、四支柱质量审计摘要

### 1. 支柱一（顶层架构与 18 原语物理/业务主线正确性）— **PASS**

- **MoE 作用域角色隔离（`MF-R2-1` 闭环）**：
  - `observation/call_ports.py:80-99` 优先返回 `self.tensors.declared_shape(tensor)[axis]`；回退查询 `scope["parameters"]` 时按 `match scope["role"]:` 严格隔离：`"expert_compute"` → `("expert_received_tokens", "expert_input_tokens")`，`"experts"` → `("expert_input_tokens",)`，其余非专家角色（`layer`/`attention`/`model_body`/`model`/`embedding` 等）→ `("model_tokens", "input_tokens")`；
  - 对照 `observation/model.py:227-238,409-412`、`observation/experts.py:56-98` 与 `shared/layouts.py:194-207` 确认：`EP == top_k` 均匀 MoE 批及 `Qwen3-30B-A3B` 2D 展平 `k_norm`/`q_norm`（`4 * model_tokens`）不再被同层注入的 `expert_received_tokens` 抢先误绑，且零新增 NPU 同步核或同仓防御。
- **18 原语全链路、双模隔离、`--local-shards` 与打包零回归**：
  - 单一事实源 `src/python/prologue/common/catalog.py` → `observation/{primitives,model,call_ports,communications,pipeline,experts}.py` → `platforms/ascend/analysis/{spans,queue_dependencies}.py` → `src/engine/core/{graph/projection,performance/work_features}.cpp` 主线完好；16 类物理原语字节公式对照 Phase 1/2 原始样本 0 误差，Release C++ 引擎 `project → templates → work-identities → cost-points` 全部命中 `ascend910b3-shared-costs.json` 输出正整数耗时，`host_interval` 与 `config_residual` 诚实兜底；
  - FA3 投影闭合（`spans.py:352-368`、`projection.cpp:107-113`）、`--latency-only`/`--performance-timing` 零结构 hook + 保留 MoE/EP `NativeExpertRoutes`、`--local-shards` 单卡结构捕获与多卡物理 Tier 2 `EvidenceGap("missing_physical_peers")`、v2 不等长 `paged_attention` 与 `MPOL_BIND` `pageable`+`same_numa` 微探针、`docker/images/sglang/` 29 条 `COPY` 源路径与独立 Py3.11 wheel（71 文件，零 `prologue.host` 依赖读取 18 原语）全部验证成立。

### 2. 支柱二（高门槛删减、扁平化与边界纪律）— **PASS**

- `observation/`（28 → **19**）与 `acquisition/`（17 → **10**）收敛为 **29 个扁平 `.py` 模块 / 0 生产子目录**，精确匹配 `phase7b/plan.md` 表 5A–5B；
- 废弃子目录、旧单点探针/配方、死类与 CLI 开关（`observation/probes/`、`acquisition/recipes/`、`model_samples.py`、`layout.py`、`endpoints.py`、`reference.py`、`readback.py`、`host_timing.py`、`kv_evidence.py`、`resource_history.py`、`tensor_transfers.py`、`scheduler_samples.py`、`receiver_samples.py`、`AttentionCatalog`、`ScopedTasks`、`--attention-sites`、`--batch-timing`、`sampling-cuts`/`sampling_input`）100% 清零；
- 导入边界严格隔离：`observation/` 全目录 **0** 处 `prologue.host` 导入，7 个离线 worker 模块导入零 `torch`/`torch_npu` 泄漏；改动严格收敛在 `plan.md` 登记闭包、`projection.cpp` 与 `tests/python/test_sglang_primitives.py` 内，零侵占 Phase 8 宿主机编排。

### 3. 支柱三（代码精简度与防御噪音清理）— **PASS**

| 维度 | `57349b7` 基线 | Round 2 仲裁实测 | **Round 3 仲裁 AST 实测** | 门禁要求 | 判定 |
| :--- | :---: | :---: | :---: | :---: | :---: |
| 文件 / 生产子目录 | 45 / 2 | 29 / 0 | **29 / 0**（19 + 10） | 29 / 0 | **PASS** |
| 总 LOC（obs + acq） | 10,014（6,905 + 3,109） | 9,757（7,246 + 2,511） | **9,762**（7,253 + 2,509） | 无刚性行数配额 | **PASS** |
| `raise`（obs / acq / 合计） | 90 / 111 / **201** | 36 / 35 / **71** | **36 / 35 / 71**（-64.7%） | **≤ 78** | **PASS** |
| `isinstance`（obs / acq / 合计） | 38 / 4 / **42** | 24 / 0 / **24** | **24 / 0 / 24**（-42.9%） | **≤ 24** | **PASS** |
| `type() is` / `from __future__` | 7 / 14 | 0 / 0 | **0 / 0** | 0 / 0 | **PASS** |

- 71 处 `raise` 含 **24** 处诚实 `EvidenceGap`、**3** 处清理重抛 bare `raise` 与 **44** 处真实外部 CLI/OS/进程/网络/NPU 边界守卫；24 处 `isinstance` 全部用于 PyTorch/SGLang 第三方动态多态；Round 3 净增 5 LOC 系 `call_ports.py` `match` 角色分发与空行规整所致，零新增内部防御。

### 4. 支柱四（现代 Python 3.11 / C++23 质量、正式测试治理与排版呼吸感）— **PASS**

- **静态检查与格式全绿**：`ruff check --target-version py311 --no-cache src example tests` 0 告警；`ruff format --check --no-cache tests/python` 通过；3 个改动 C++ 文件 `clang-format --dry-run --Werror` 0 差异；`git diff --check 57349b7 -- src docker tests` 0 空白缺陷；
- **类型、资源与呼吸感**：生产代码 **0 / 619** 缺失类型注解（`obs` 456 + `acq` 163；测试文件 `tests/python/test_sglang_primitives.py` 亦 0 / 22 缺注解）；`observation/staging.py:31,56` 裸 `AbstractContextManager` 已补齐为 `AbstractContextManager[None]`（全闭包 **0** 处裸 `AbstractContextManager`）；**0** 处 `read_text()` 漏写 UTF-8；**0** 处 Python 3.12+ 专属语法；最长生产函数 **60 LOC**（`observation/communications.py::observe_exchange`，`acquisition/` 最长 57 LOC）；最大连续非空行 **25 行**（`observation/primitive_probes.py:395`，`acquisition/` 最大 24 行）；
- **正式测试双容器全绿**：正式单元测试收拢于 `tests/python/test_sglang_primitives.py`（`src/` 零残留临时测试脚本），在 `prologue-modeling:ubuntu24.04`（Py3.12.3 + Release 二进制）与默认 `LD_PRELOAD` `prologue-phase3-sglang:local`（Py3.11.15 + PyTorch）下全部无错通过。

---

## 三、`review-r2.md` 阻塞项与建议闭环核验表

| R2 编号 | Round 2 事项 | Round 3 源码锚点与仲裁员独立核验事实 | 闭环状态 |
| :---: | :--- | :--- | :---: |
| **`MF-R2-1`** | `call_ports.py:86-89` 未按 `scope["role"]` 隔离候选参数，致 MoE 非专家层静默误绑 `expert_received_tokens` | `observation/call_ports.py:87-98` 通过 `match scope["role"]` 隔离 `"expert_compute"` / `"experts"` / 非专家角色；`tests/python/test_sglang_primitives.py:238-267` 覆盖 MoE `layer` 等值、2D 展平 `k_norm`（`4 * model_tokens`）及 `experts`/`expert_compute` 回归断言；双审与仲裁员在 Py3.11 容器实测全绿。 | **CLOSED** |
| **`MF-R2-2`** | `tests/python/test_sglang_primitives.py:290-307` 漏 mock `plugin.ctypes.CDLL`，致默认 `LD_PRELOAD` worker 容器报错 | `tests/python/test_sglang_primitives.py:302` 补齐 `patch.object(plugin.ctypes, "CDLL", return_value=object())`；仲裁员在保留默认 `LD_PRELOAD` 的 `prologue-phase3-sglang:local` 容器实测 `Ran 15 tests in 9.576s — OK (skipped=4)`。 | **CLOSED** |
| *R2 Sug #2* | 3 个 C++ 文件 `clang-format`、2 处裸 `AbstractContextManager` 与若干空行规整 | `clang-format --dry-run --Werror` 3/3 全绿；`observation/staging.py:31,56` 补齐 `AbstractContextManager[None]`；`observation/{local_runners,communications,experts,native_session,observers,worker_layout}.py`、`acquisition/host_samples.py` 与 `tests/python/test_sglang_primitives.py:65-134` 空行均已规整。 | **RESOLVED** |

---

## 四、Must Fix（阻塞项）

无（**0 项**）。

---

## 五、Suggestions（非阻塞，跨阶段交接）

1. **【Phase 8/10 架构交接】FA3 `fa3_api_envelope` 与前置 Host 准备段双计收口**：
   - 沿用 `review-r2.md` Suggestion #1：`platforms/ascend/analysis/spans.py:352-368` 将 `timing_basis="fa3_api_envelope"` 挂于同步栅栏后的设备核 `_ZN9SplitFuse7FAInfer` 上，精确符合冻结的 `phase7b/plan.md:113` 与 Phase 2 共享库；进入 Phase 8/10 端到端时间线仿真前，需在①为 `SplitFuse::FAInfer` 补采纯设备 `device_event` 成本或②时间线计费侧对同作用域前置 Host 准备段显式去重之间二选一收口，并顺手将 `_ZN9SplitFuse7FAInfer` 符号前缀收敛至 `abi/symbols.py`。
2. **【Phase 9 质量打磨】非运行期静态签名精度与测试夹具留白**：
   - 沿用 `review-r2.md` Suggestion #3：少量仅影响静态类型检查器、零运行期影响的签名精度微调（`worker_layout.py:227,237`、`staging.py:166`、`local_runners.py:63`、`kv_scopes.py:436`、`observers.py:244,412`、`timing.py:155,270`、`communications.py:402`、`local_recipes.py:243`），以及 `tests/python/test_sglang_primitives.py:677-723` 连续 47 行端到端夹具构造段的适度分段留白，留待 Phase 9 统一收口。

---

## 六、验证复核与双审仲裁台账（Verification & Arbitration Ledger）

### 6.1 仲裁员独立只读复核（`--rm --runtime runc --network none` + `:ro` 只读挂载，零工作树污染）

| 验证门禁 | 实际执行环境与命令 | 仲裁员独立实测结果 |
| :--- | :--- | :--- |
| **Gate 1: `ruff py311` + format + diff 卫生** | 宿主机：`/root/.local/bin/ruff check --target-version py311 --no-cache src example tests`；`ruff format --check --no-cache tests/python`；`git diff --check 57349b7 -- src docker tests` | **PASS**（`All checks passed!`、`1 file already formatted`、零空白缺陷） |
| **Gate 2A: C++ `clang-format` + 全量 AST 审计** | `prologue-modeling:ubuntu24.04`（Py3.12.3）：`clang-format --dry-run --Werror`（3 改动 `.cpp`）+ 全量扫描 29 生产 `.py` | **PASS**（`CLANG_FORMAT_OK`；`FILES=29` [19+10, `SUBDIRS=[]`], `LOC=9762` [7253+2509], `RAISE=71` [36+35, `eg=24`, `bare=3`], `ISINSTANCE=24` [24+0], `TYPE_IS=0`, `FUTURE=0`, `UNANN=0/619`, `NO_UTF8=0`, `MAX_FN=60`, `MAX_RUN=25`, `BARE_ACM=[]`, `OBS_HOST_IMPORTS=[]`） |
| **Gate 2B: `prologue.verification.tests`** | `prologue-modeling:ubuntu24.04`：`python3 -m unittest prologue.verification.tests -v` | **PASS**（8/8 passed, 0.013s） |
| **Gate 3: C++23 Release + CTest + Py3.12 全量单测** | `prologue-modeling:ubuntu24.04`（GCC 13.3.0，容器内 `/tmp/build-arb-r3`）：`cmake -S . -B /tmp/build-arb-r3 -DCMAKE_BUILD_TYPE=Release && cmake --build ... --parallel 8 && ctest --test-dir ... --output-on-failure`；`PROLOGUE_BINARY=/tmp/build-arb-r3/prologue python3 -m unittest discover -s tests/python -v` | **PASS**（60/60 目标零告警构建；CTest **5/5** passed, 0.06s；`tests/python` **12 ok / 3 PyTorch-skip**, 1.686s，含全部 4 项 C++ 18 原语 round-trip 与 FA3 投影回归） |
| **Gate 4A: Py3.11 编译、隔离与默认 `LD_PRELOAD` 单测** | `prologue-phase3-sglang:local`（Py3.11.15，保留默认 `LD_PRELOAD=/opt/prologue/lib/libprologue_ascend_observer.so:/opt/prologue/lib/libprologue_gloo.so`）：`compileall -q`（`PYTHONPYCACHEPREFIX=/tmp/pycache`）+ `BlockHost`/零 `torch` 7 模块校验 + `PYTHONPATH=/workspace/prologue/src/python python3 -m unittest discover -s tests/python -v` | **PASS**（`COMPILEALL_PY311_OK`；`PY311_WORKER_ISOLATION_OK 3.11.15 18`；`tests/python` **11 ok / 4 binary-skip / 0 errors**, 9.576s） |
| **Gate 4B: `Dockerfile` 源校验 + Py3.11 独立 wheel 打包安装** | `prologue-phase3-sglang:local`：完整解析 `docker/images/sglang/Dockerfile` 全部 `COPY`（含多源行）→ `pip wheel --no-deps --no-build-isolation --no-index` → 独立 `venv` `pip install --no-deps --no-index` → `cd / && python -I` 阻断 `prologue.host` 并导入 7 个离线模块与目录 | **PASS**（`DOCKERFILE_COPY_SOURCES=29 MISSING=[] HOST_REFS=[]`、`STAGED_FILES=71`、`WHEEL_ISOLATION_OK 3.11.15 18 /tmp/collector-venv/lib/python3.11/site-packages/prologue/common/catalog.py`） |
| **Ascend 910B3 真机验证基线说明** | Round 3 仅修改 `call_ports.py` 12 行角色分发、`tests/python/test_sglang_primitives.py` 及格式化/注解微调，未触碰硬件探针、FA3/HCCL/DeepEP 核路径或驱动交互 | **沿用 Round 2 已核实的 910B3 真机全量实测证据（符合 `review-r2.md` §1 裁决）** |

### 6.2 双审仲裁摘要（Draft A vs Draft B）

| 议题 | Draft A (`review-r3.a.md`) | Draft B (`review-r3.b.md`) | 仲裁合成与核实 |
| :--- | :--- | :--- | :--- |
| **总体结论与 Must Fix** | `PASS`（0 Must Fix） | `PASS`（0 Must Fix） | **双审完全一致，仲裁员全量复核确认 `PASS`（0 Must Fix）**。 |
| **`MF-R2-1` / `MF-R2-2` 闭环** | 均 `CLOSED`，附独立 Py3.11 嵌套 `attention` 探针与默认 `LD_PRELOAD` 复测 | 均 `CLOSED`，附独立 Py3.11 嵌套 `attention` 探针与默认 `LD_PRELOAD` 复测，另单列 R2 Suggestion #2 `RESOLVED` | **双审一致且经仲裁复核坐实**；定稿表保留 R2 Suggestion #2 闭环行并明示真机基线沿用依据。 |
| **AST 统计与离线门禁** | 29 文件 / 9,762 LOC / 71 `raise` / 24 `isinstance` / 0 未注解，全门禁 PASS | 数值与门禁结论与 Draft A 完全一致（另附 `tests/python` 817 LOC / 0/22 未注解） | **仲裁员独立重跑 AST 与全部 6 组容器/宿主机门禁，每项整数与结论 100% 吻合**。 |
| **跨阶段非阻塞 Suggestions** | FA3 双计交接（Phase 8/10）+ 静态签名精度/测试夹具留白（Phase 9；`worker_layout.py` 沿用 R2 行号 `227,236`） | 同两项交接（`worker_layout.py` 校准为当前行号 `227,237`） | **合并保留为 2 项非阻塞交接**；经源码直读 `worker_layout.py:227,237` 核对无误后采用当前准确行号。 |
