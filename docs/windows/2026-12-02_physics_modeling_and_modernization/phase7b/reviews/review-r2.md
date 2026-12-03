# Phase 7B 定稿审查报告（Round 2）

> **仲裁员**：`p7b-rev-merge-r2`（独立仲裁与源码复核，合入并裁决 `review-r2.a.md` / `review-r2.b.md`）  
> **审查对象**：分支 `physics-modeling-and-modernization`，相对基线 `57349b7` 的 Phase 7B Round 2 完整工作树（含 `src/engine/core/graph/projection.cpp`、`src/engine/core/performance/{work_features,tests}.cpp`、`src/python/prologue/integrations/frameworks/sglang/{observation,acquisition}/`、已登记跨闭包接缝、`docker/images/sglang/` 与 `tests/python/test_sglang_primitives.py`）  
> **评判基准**：`AGENTS.md` §1–§2、`swarm-workflow.md` §4 四支柱宪法、`phase-7b-sglang-observation-acquisition-rebuild.md`、`phase7b/plan.md` 与 `phase7b/reviews/review-r1.md`（MF-1..MF-8）

---

## 一、总体结论

**`REDO`**（共 **2** 项精确阻塞 `Must Fix`：**1** 项支柱一真实 MoE 符号误绑缺陷 `MF-R2-1`、**1** 项支柱四正式测试套件在默认 worker 镜像内报错 `MF-R2-2`）。

Round 2 已高质量闭环 `review-r1.md` 中的 **MF-1、MF-3、MF-4、MF-5、MF-6、MF-7** 及 **MF-8** 主体：生产闭包彻底压平为 **29 文件 / 0 子目录**，`raise` 从基线 201（R1: 139）降至 **71**（≤ 78，含 24 处诚实 `EvidenceGap` 与 3 处 bare re-`raise`），`isinstance` 降至 **24**（≤ 24，100% 第三方动态多态），**0/619** 缺失类型注解，**0** 处 `read_text()` 漏写 UTF-8，超长函数拆至 ≤ 60 LOC，正式单测收拢至 `tests/python/test_sglang_primitives.py`，C++23 Release + CTest 5/5 + 18 原语 C++ round-trip + 隔离 Py3.11 wheel 打包与 910B3 真机 216/216 FA3 捕获全部验证通过。

但仲裁员独立对照 `call_ports.py`、`model.py`、`shared/layouts.py`、`third_party/sglang/.../qwen3_moe.py` 与默认 `prologue-phase3-sglang:local` 容器实测复现，**100% 坐实 Draft A 检出的 2 项真实阻塞**：
1. **`MF-R2-1`（支柱一，R1 MF-2 引入的新物理回归）**：`call_ports.py:86-89` 未按 `scope["role"]` 隔离候选参数，而 `model.py:409-412` 通过 `ExpertBatch.scope()` 将 `expert_received_tokens` 注入每个 MoE `layer`（并由 `attention` 继承），导致正常均匀 MoE 推理（如 `EP == top_k` 全部稠密算子，或 `Qwen3-30B-A3B` `EP=2, hkv=4` / `TP=4, EP=1, tp_q_heads=8` 的 2D 展平 `k_norm`/`q_norm`）静默绑定为 `"expert_received_tokens"`，跨批仿真将按专家负载错误缩放稠密层成本；
2. **`MF-R2-2`（支柱四 / 正式测试门禁）**：`tests/python/test_sglang_primitives.py:290-307` 漏 mock `plugin.ctypes.CDLL`，导致在默认设置 `LD_PRELOAD`（`Dockerfile:37`）的 `prologue-phase3-sglang:local` 容器内执行 `unittest discover -s tests/python` 直接报 `ValueError`。

两项均为极小纯离线改动（合计约 15–20 行，**Round 3 无需重跑 910B3 真机捕获**），修完并补测即可干净收敛 `PASS`。

---

## 二、四支柱质量审计摘要

### 1. 支柱一（顶层架构与 18 原语物理/业务主线正确性）— **不通过（1 项阻塞 `MF-R2-1`）**

- **已验证闭环**：
  - **FA3 投影闭合（MF-1）**：`platforms/ascend/analysis/spans.py:352-368` 将 pinned FA3 真实计算核 `_ZN9SplitFuse7FAInfer` 拆为同 scope 嵌套子 span 承接 `paged_attention`，保留前置 `aclnnInplaceFillScalar` 归入 `config_residual` 且完整保留 `spans.py:330-332` 同步 `host_copies` 防环汇合；`src/engine/core/graph/projection.cpp:107-112` 以唯一设备载荷覆盖条件保留 `work.primitives` 且多段切分绝不重复计费；
  - **18 原语与 C++ 接缝**：`work_features.cpp` 正确实现 `canonical_operation()`、`phase` 归一化及 `PagedAttention`/`MoeGroupedGemm` 运行期动态 `distribution_regime`；`model.py` 补全全家族 `dtype in self.dtype_bytes` 守卫、FIA 整批 `input_layout == "TND"` 限定与 MLA 过滤；
  - **多卡探针、纯 Host 投影、轻计时 MoE 路由、NUMA 拷贝、`--local-shards` 与打包（MF-3..MF-6）**：`primitive_recipes.py:50` 修复多卡物理设备数；`local_recipes.py:525-529` 恢复纯 Host `project` 分支；`native_session.py` / `timing.py:434-438` 恢复 `--latency-only`/`--performance-timing` 下确定性 `NativeExpertRoutes` 且零结构 hook；`primitive_probes.py:67-71,363-365,417-420` 经 `WorkerPlacement.bind_worker(rank)`（`MPOL_BIND` 校验）开放 `("pageable", "same_numa")`；`--local-shards` 与 PD receiver 完整保留；`common/catalog.py` 与 `docker/images/sglang/` 29 条 `COPY` 有效且独立 wheel 零 `prologue/host` 读取全部 18 原语。
- **阻塞项**：`call_ports.py:86-89` MoE 非专家作用域静默误绑 `expert_received_tokens`（见 **`MF-R2-1`**）。

### 2. 支柱二（高门槛删减、扁平化与边界纪律）— **通过**

- `observation/`（28 → **19**）与 `acquisition/`（17 → **10**）彻底压平为 **29 扁平 `.py` / 0 子目录**，精确匹配 `plan.md` 表 5A–5B；
- 废弃文件、目录与开关（`observation/probes/`、`acquisition/recipes/`、`model_samples.py`、`layout.py`、`endpoints.py`、`reference.py`、`readback.py`、`host_timing.py`、`kv_evidence.py`、`resource_history.py`、`tensor_transfers.py`、`scheduler_samples.py`、`receiver_samples.py`、`AttentionCatalog`、`ScopedTasks`、`--attention-sites`、`--batch-timing`、`sampling-cuts`/`sampling_input`）100% 清零；
- 改动边界严格收敛在 `plan.md` 表 5A–5D、`projection.cpp` 极薄修复与 `tests/python/test_sglang_primitives.py` 内（`AGENTS.md`/`swarm-workflow.md`/`phase-9` 属协调者测试治理规程更新，非实现越界），零侵占 Phase 8 宿主机编排。

### 3. 支柱三（代码精简度与防御噪音清理）— **通过**

| 维度 | `57349b7` 基线 | Round 1 | **Round 2 仲裁 AST 实测** | R1 仲裁门禁 | 判定 |
| :--- | :---: | :---: | :---: | :---: | :---: |
| 文件 / 子目录 | 45 / 2 | 29 / 0 | **29 / 0**（19 + 10） | 29 / 0 | **PASS** |
| 总 LOC（obs + acq） | 10,014（6,905 + 3,109） | 9,501（7,028 + 2,473） | **9,757**（7,246 + 2,511） | 无刚性配额（禁删空行凑数） | **PASS** |
| `raise`（obs / acq / 合计） | 90 / 111 / **201** | 75 / 64 / **139** | **36 / 35 / 71**（-64.7%） | **≤ 78** | **PASS** |
| `isinstance`（obs / acq / 合计） | 38 / 4 / **42** | 28 / 0 / **28** | **24 / 0 / 24**（-42.9%） | **≤ 24** | **PASS** |
| `type() is` / `from __future__` | 7 / 14 | 0 / 0 | **0 / 0** | 0 / 0 | **PASS** |

- 71 处 `raise` 含 **24** 处领域诚实 `EvidenceGap`、**3** 处清理重抛 bare `raise` 与 **44** 处真实外部/硬件/进程/CLI 边界校验；24 处 `isinstance` 全部为真实 PyTorch/SGLang 第三方动态多态（Round 1 检出的 4 处同仓防御均已清除）；LOC 较 R1 微增 256 行系补齐 336 个函数类型签名折行与长函数拆解所致。

### 4. 支柱四（现代 Python 3.11 设计、测试治理与排版呼吸感）— **不通过（1 项阻塞 `MF-R2-2`）**

- **已达标**：`ruff check --target-version py311 src example tests`、`ruff format --check tests/python`、`git diff --check` 全绿；生产代码 **0 / 619** 未注解函数；**0** 处 `read_text()` 漏写 UTF-8；**0** 处 Python 3.12+ 专属语法；最长生产函数 **60 LOC**（`communications.py::observe_exchange`，`_assemble_samples` 已拆至 **53 LOC**，`NativeServingSession.run` 已拆至 **37 LOC**）；最大连续非空行 **25 行**；正式单测已迁出 `src/` 落户 `tests/python/test_sglang_primitives.py`。
- **阻塞项**：`tests/python/test_sglang_primitives.py:290-307` 在默认 `prologue-phase3-sglang:local` 容器下报错（见 **`MF-R2-2`**）。

---

## 三、`review-r1.md` MF-1..MF-8 闭环核验表

| R1 编号 | Round 1 阻塞项 | Round 2 独立复核事实与实码锚点 | 闭环状态 |
| :---: | :--- | :--- | :---: |
| **MF-1** | 真机 pinned FA3 `paged_attention` 投影 216/216 丢失 | `spans.py:352-368` 拆出 `_ZN9SplitFuse7FAInfer` 子 span 并保 `spans.py:330-332` 防环汇合；`projection.cpp:107-112` 补唯一载荷覆盖；双 C++ 回归单测通过；910B3 日志证实 216/216（108/rank）存活并出价。 | **CLOSED** |
| **MF-2** | `symbolic_dim()` 盲返 `"model_tokens"` 与 FIA / MLA 过挂 | FIA `input_layout == "TND"`、MLA 过滤、全族 `dtype` 守卫与 2D 展平 QK-norm 倍数推导均已落地；但 `call_ports.py:86-89` 未按 `scope["role"]` 隔离候选参数，引入 MoE 非专家层误绑 `expert_received_tokens` 回归。 | **PARTIAL → `MF-R2-1`** |
| **MF-3** | 多卡 `LocalPrimitive.session_key()` 必崩 `IndexError` | `primitive_recipes.py:50` 修正为 `AscendDeployment(deployment, max(ranks, default=0) + 1, False)`；`test_multicard_primitive_cut_uses_physical_peers` 通过。 | **CLOSED** |
| **MF-4** | `LocalSchedulerBatch.select()` 误删纯 Host 投影 `else:` | `local_recipes.py:16,525-529` 恢复纯 Host `project` 分支；`test_host_scheduler_cut_projects_facts_before_selecting` 通过。 | **CLOSED** |
| **MF-5** | 轻计时模式阻断 MoE/EP `NativeExpertRoutes` | 删除 `native_session.py` 拒收分支并恢复 `timing.py:434-438`；`test_expert_routes_install_with_real_light_timing` 与 910B3 `--performance-timing` 通过。 | **CLOSED** |
| **MF-6** | `primitive_probes.py` 拒绝 Phase 2 合法 `pageable`+`same_numa` | `primitive_probes.py:67-71,116,363-365,417-420` 经 `MPOL_BIND` 核实后开放 `("pageable", "same_numa")`；910B3 实测产出 4 组正值样本。 | **CLOSED** |
| **MF-7** | 同仓防御 `raise`（139→≤78）与 `isinstance`（28→≤24） | AST 实测 `raise=71`（obs 36 + acq 35）、`isinstance=24`（obs 24 + acq 0），`serving.py` 同步现代化，同仓兄弟防御清净。 | **CLOSED** |
| **MF-8** | 336/615 缺失类型注解、裸泛型、UTF-8、长函数与 import 墙 | 生产代码 `UNANN=0/619`、`READ_TEXT_NO_UTF8=0`、`_assemble_samples`=53 LOC、`NativeServingSession.run`=37 LOC、`MAX_RUN=25`、测试迁入 `tests/python/`；遗留 1 处测试容器隔离失败入 `MF-R2-2`。 | **CLOSED（测试隔离见 `MF-R2-2`）** |

---

## 四、Must Fix（Round 3 阻塞项，共 2 项）

### MF-R2-1 [支柱一] 按 `scope["role"]` 隔离 `call_ports.py::symbolic_dim()` 参数候选，阻断 MoE 非专家层静默误绑 `expert_received_tokens`

- **位置**：
  - `src/python/prologue/integrations/frameworks/sglang/observation/call_ports.py:80-89`
  - `tests/python/test_sglang_primitives.py:233-260`
- **核证根因与复现**：
  - `model.py:409-412` 调用 `ExpertBatch.scope()`（`shared/layouts.py:194-207`）将 `expert_received_tokens` 注入每个 MoE `layer` 的 `parameters`，且子作用域（如 `attention`）经 `SemanticCapture.call()` 继承；而 `qkv_proj`、`o_proj`、`gate`、`shared_expert`、`post_attention_layernorm`、`q_norm`/`k_norm`、`rope`、`kv_cache_write` 的中间张量均无 `declared_shape`，全部回退 `call_ports.py:86-89`。
  - 当前 L87–89 无视 `scope["role"]`，将 `"expert_received_tokens"` 排在 `"model_tokens"` 之前：
    1. 在任意 `EP == top_k` 均匀 MoE 批次（如 8 卡 `EP=8, top_k=8` 的 Qwen3-30B-A3B / DeepSeek-V3，或任意恰好路由 `model_tokens` 行的偏斜 rank）上，上述全部稠密算子均会静默绑定为 `"expert_received_tokens"`，跨批仿真遇 0 路由或重偏斜将产出 0× / 8× 错误预测；
    2. 在 `Qwen3-30B-A3B`（`hkv=4, top_k=8, EP=2`）或 `TP=4, EP=1`（`tp_q_heads=8, top_k=8`）的正常 extend 批次上，`expert_received_tokens` 等于 2D 展平 `k_norm`/`q_norm` 行数，在进入 `model.py:228-232` 整除推导前即被抢先误绑为 `"expert_received_tokens"`。
  - **仲裁员 Py3.11 实测复现**：MoE `layer`（`model_tokens=8, expert_received_tokens=8`）下 `(8, 128)` 错误返回 `"expert_received_tokens"`；（`model_tokens=8, expert_received_tokens=32`）下 2D `k_norm` `(32, 128)` 错误产出 `{'logical_bytes': ['add', ['mul', 516, 'expert_received_tokens'], 256]}`。
- **最小改法**：
  1. 在 `call_ports.py:86-89` 按当前 `scope["role"]` 使用 `match` 限定候选行符号：
     - `"expert_compute"` → `("expert_received_tokens", "expert_input_tokens")`
     - `"experts"` → `("expert_input_tokens",)`
     - 其余非专家作用域（`layer`/`attention`/`model_body`/`model`/`embedding` 等）→ `("model_tokens", "input_tokens")`；
  2. 同步修正 `tests/python/test_sglang_primitives.py:240-260`：原 L247 在 `"layer"` 中测试 `"expert_input_tokens"` 角色不符，应拆分为在 `"experts"` / `"expert_compute"` 校验专家行符号，并在 MoE `"layer"` 中补增 `expert_received_tokens == model_tokens`（返回 `"model_tokens"`）与 `expert_received_tokens == 4 * model_tokens`（2D `k_norm` 产出 `["mul", 4, "model_tokens"]`）双回归断言。

### MF-R2-2 [支柱四 / 正式测试门禁] 修复 `test_light_modes_never_install_structural_observation` 在默认 `prologue-phase3-sglang:local` 容器内报错

- **位置**：`tests/python/test_sglang_primitives.py:290-307`
- **核证根因与复现**：
  - `docker/images/sglang/Dockerfile:37` 默认设置 `ENV LD_PRELOAD=/opt/prologue/lib/libprologue_ascend_observer.so:/opt/prologue/lib/libprologue_gloo.so`；`prologue-phase3-sglang:local` 是唯一安装 PyTorch 可执行 `tests/python` 全部 3 项 PyTorch 单测的镜像。
  - L290–307 未像相邻 `test_expert_routes_install_with_real_light_timing`（L330）一样 patch `plugin.ctypes.CDLL`，导致在默认镜像内直接执行 `PYTHONPATH=/workspace/prologue/src/python python3 -m unittest discover -s tests/python -v` 必然失败（`ERROR: ValueError: latency measurement requires the native observer to be unloaded`）。
- **最小改法**：
  - 在 `tests/python/test_sglang_primitives.py:295` 补加 `patch.object(plugin.ctypes, "CDLL", return_value=object()),`，确保 `tests/python` 在默认 `prologue-phase3-sglang:local` 镜像下无需手动清空 `LD_PRELOAD` 即可全绿通过。

---

## 五、Suggestions（非阻塞建议）

1. **【重要跨阶段架构交接 — 面向 Phase 8/10】FA3 `fa3_api_envelope` 与前置 Host 区间双计风险**：
   - `spans.py:352-368` 将 `timing_basis="fa3_api_envelope"` 挂于同步栅栏后的设备核 `SplitFuse::FAInfer` 上，精确满足 `phase7b/plan.md:113` 并匹配 Phase 2 冻结共享库；但 `ascend910b3-shared-costs.json` 中 FA3 `fa3_api_envelope` 的截距（decode ~423 µs / extend ~16.2 ms）已包含同步 Host 准备与 `aclrtSynchronizeStream`/`aclrtMemcpy` 开销，而粗图同步将栅栏前 Host 段计入 `host_interval`/`transfer`。Phase 7B 无需打破冻结口径，进入 Phase 8/10 端到端时间线仿真前需二选一收口：① 为 `SplitFuse::FAInfer` 补采纯设备 `device_event` 模型；或 ② 在时间线计费侧对同作用域前置 Host 准备段显式去重。另 `spans.py:353` 的 `_ZN9SplitFuse7FAInfer` 前缀可在后续收敛至 `abi/symbols.py`。
2. **顺手在 Round 3 一键清净的轻微格式与裸泛型打磨**：
   - 对 3 个改动 C++ 文件（`src/engine/core/graph/projection.cpp`、`src/engine/core/performance/work_features.cpp`、`src/engine/core/performance/tests.cpp`）运行 `clang-format -i` 消除折行差异；
   - `observation/staging.py:31,56` 将 2 处裸 `AbstractContextManager` 补全为 `AbstractContextManager[None]`；
   - `observation/local_runners.py:490-491` 方法间补 1 空行；`tests/python/test_sglang_primitives.py:65-129`（`raw_features` 65 行连续无空行）可按原语家族适度分段留白；少量函数/类内双空行（`communications.py:462`、`experts.py:127`、`native_session.py:475`、`observers.py:103`、`host_samples.py:60,199`）与 `worker_layout.py:186` 顶层类前空行可顺手规整。
3. **非运行期静态类型注解精度打磨（可留待 Phase 9 统一收口）**：
   - 经源码核实以下静态签名略偏离实际传参（零运行期影响）：`local_runners.py:63`（`probe`/`model` 实际可为 `SchedulerBatchHostTiming`/`NativeHostSamples`）、`worker_layout.py:227,236`（`sites: Collection[str]`、`roles: Mapping[str, JsonObject]`）、`kv_scopes.py:436`（第 2 元组项实为 `JsonObject` 而非 `str`）、`observers.py:244,412`（`type[ShardTransport] | None`、`operation: JsonObject`）、`staging.py:166`（`handle: IO[str]`）、`timing.py:155,270` / `communications.py:402` / `local_recipes.py:243`（补齐 `| None`）。

---

## 六、验证复核与双审仲裁台账（Verification & Arbitration Ledger）

### 6.1 仲裁员独立只读复核（`--runtime runc --network none` + `:ro` 挂载，零工作树污染）

| 验证项 | 实际执行环境与命令 | 独立实测结果 |
| :--- | :--- | :--- |
| **Gate 1: `ruff py311` + format + diff 卫生** | 宿主机：`/root/.local/bin/ruff check --target-version py311 --no-cache src example tests`；`ruff format --check --no-cache tests/python`；`git diff --check 57349b7 -- src docker tests` | **PASS**（`All checks passed!`、`1 file already formatted`、零空白错误） |
| **Gate 2A: Py3.11 隔离 + 默认容器单测 + `MF-R2-1` 复现** | `prologue-phase3-sglang:local`（Py3.11.15，默认 `LD_PRELOAD`）：`compileall` + `BlockHost`/零 `torch` 7 模块 + MoE `symbolic_dim` 复现脚本 + `unittest discover -s tests/python -v` | 隔离 **PASS**（`PY311_ISOLATION_OK 3.11.15 18`）；**`MF-R2-1` CONFIRMED**（`CASE1_LAYER_DENSE_8: expert_received_tokens`、`CASE2_KNORM_32: ['add', ['mul', 516, 'expert_received_tokens'], 256]`）；**`MF-R2-2` CONFIRMED**（`FAILED (errors=1, skipped=4)`，`ValueError` at `test_light_modes_never_install_structural_observation`） |
| **Gate 2B: Py3.11 清 `LD_PRELOAD=` 对照复测** | 同上镜像追加 `-e LD_PRELOAD=` 运行 `unittest discover -s tests/python -v` | **PASS**（11 ok / 4 binary-skipped, 9.201s，证实 `MF-R2-2` 根因 100% 为漏 mock `ctypes.CDLL`） |
| **Gate 2C: `Dockerfile` 源路径 + 隔离 Py3.11 wheel 打包** | 宿主机校验全部 `COPY` + `prologue-phase3-sglang:local` 复现 `pip wheel` + 隔离 `venv` 安装并无源码挂载导入 | **PASS**（`DOCKERFILE_COPY_SOURCES=29 MISSING=[] HOST_REFS=[]`、`WHEEL_ISOLATION_OK 18`） |
| **Gate 3/4: C++23 Release + CTest + `clang-format` + Py3.12 全量单测** | `prologue-modeling:ubuntu24.04`（GCC 13.3，`/tmp/build-arb-r2`）：`cmake` + `ctest` + `clang-format --dry-run --Werror` + `verification/tests*.py` + `PROLOGUE_BINARY=/tmp/build-arb-r2/prologue unittest discover -s tests/python -v` | CTest **5/5 PASS**（0.06s）；`verification` **8/8 PASS**（0.017s）；`tests/python` **12/12 + 3 torch-skip PASS**（1.315s）；`clang-format` 检出 3 个 C++ 文件轻微折行差异（入 Suggestions #2） |
| **全量 AST 瘦身与排版审计** | `prologue-modeling:ubuntu24.04` 扫描全部 29 生产 `.py` | **PASS**（`FILES=29` [19+10], `LOC=9757` [7246+2511], `RAISE=71` [36+35, `eg=24`, `bare=3`], `ISINSTANCE=24` [24+0], `TYPE_IS=0`, `FUTURE=0`, `UNANN=0/619`, `READ_TEXT_NO_UTF8=0`, `MAX_FUNC=60`, `MAX_RUN=25`） |
| **Ascend 910B3 Round 2 日志交叉复核** | 审阅 `/tmp/p7b-impl-gpt-r2-last.txt` | **VERIFIED**（Qwen3-8B TP=2 216/216 FA3 存活并出价、`--performance-timing` 10 批/rank 且 0 结构 hook、`--local-shards` 双 rank 导出、`--local-prebuilt` 2 row writes 且 `verified_kv=True`、`--primitive-probe` 不等长 FA3 与 `pageable`+`same_numa` 4 样本正值） |

### 6.2 双审分歧仲裁表（Draft A `REDO` vs Draft B `PASS`）

| 议题 | Draft A | Draft B | 仲裁裁决与源码依据 |
| :--- | :--- | :--- | :--- |
| **总体结论** | `REDO`（2 Must Fix） | `PASS`（0 Must Fix） | **采纳 `REDO`**：`MF-R2-1` 是真实主线物理符号错误（非假设反例），叠加正式单测默认容器报错 `MF-R2-2`，总改动 < 20 行且仍在 2 轮重做止损上限内（R3 收敛），必须修净。 |
| **`call_ports.py:86-89` MoE 非专家层误绑 `expert_received_tokens`** | `MF-R2-1`（阻塞） | 未检出（误认 MF-2 已闭环） | **采纳为 `MF-R2-1`**：独立查核 `model.py:409-412`、`shared/layouts.py:194-207`、`qwen3_moe.py:630-672` 并在 Py3.11 复现，100% 坐实在标准均匀 MoE（`EP == top_k` 及 Qwen3-30B-A3B `EP=2` 2D `k_norm`）下静默污染模板符号特征。 |
| **`tests/python/test_sglang_primitives.py:290-307` 默认 `LD_PRELOAD` 报错** | `MF-R2-2`（阻塞） | Suggestion #1（高优先级非阻塞，因误判生产代码 0 阻塞） | **采纳为 `MF-R2-2`**：双方均独立复现该默认容器 `ERROR`；按 `AGENTS.md` §2 正式测试与生产代码同等治理，且已有 `MF-R2-1` 触发 R3，必须在 R3 补齐该 1 行 `CDLL` patch。 |
| **FA3 `fa3_api_envelope` 与前置 Host 双计风险** | Suggestion #1（跨阶段提醒） | Suggestion #2（面向 Phase 8/10 交接） | **双方共识，合并入 Suggestion #1**：严格遵守 `phase7b/plan.md:113` 冻结口径，不阻塞 Phase 7B，留作 Phase 8/10 架构交接显式提醒。 |
| **`clang-format` 折行、2 处裸 `AbstractContextManager`、空行与静态注解精度** | Suggestions #2–#3 | Suggestions #3–#4（未扫 `clang-format` 与静态签名细节） | **合并入 Suggestions #2–#3（严禁升级阻塞）**：经独立核实全部事实准确，均不构成阻塞缺陷，R3 可顺手运行 `clang-format -i` 与修 `staging.py:31,56`。 |
