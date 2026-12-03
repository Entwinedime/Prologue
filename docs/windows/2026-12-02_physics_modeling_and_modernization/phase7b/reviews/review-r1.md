# Phase 7B 定稿审查报告（Round 1）

> **仲裁员**：`p7b-rev-merge-r1`（独立仲裁与源码复核，合入并裁决 `review-r1.a.md` / `review-r1.b.md`）  
> **审查对象**：分支 `physics-modeling-and-modernization`，相对基线 `57349b7` 的 Phase 7B Round 1 工作树（36 处源码/Docker 修改 + 8 新增 + 22 删除，已独立对照工作树源码、`third_party/sglang`、Phase 1/2 实测数据与 `phase7b/plan.md` 核验）  
> **评判基准**：`AGENTS.md` §1（资深系统工程判断、禁止指标绑架）、`swarm-workflow.md` §4 四支柱宪法、`phase-7b-sglang-observation-acquisition-rebuild.md` 与定稿 `phase7b/plan.md`

---

## 一、总体结论

**`REDO`**（共 **8** 项 `Must Fix`：**6** 项支柱一真实主线正确性缺陷、**1** 项支柱三同仓兄弟防御与合并样板清理、**1** 项支柱四类型注解/精度与长函数排版收口）。

Round 1 已高质量完成目录扁平化（45 → 29 扁平文件、0 子目录）、历史旧轨与 CLI 开关清场、单一事实源 `common/catalog.py` 与 `docker/images/sglang/` 打包、C++ `work_features.cpp` 极薄接缝及合成 18 原语 C++ round-trip，并完整保留了 `--local-shards` 与 PD receiver 主路径；但真机与多卡主线仍存在 **6 处经实码/实测确认的硬缺陷**（FA3 `paged_attention` 216/216 投影全丢、`symbolic_dim()` 盲返 `"model_tokens"` 与 FIA 逐请求/MLA 过挂、多卡 `LocalPrimitive.session_key()` 必崩 `IndexError`、`LocalSchedulerBatch.select()` 误删纯 Host 投影分支、无故阻断 MoE/EP 在轻计时模式下的 `NativeExpertRoutes`、`primitive_probes.py` 拒绝 Phase 2 合法的 `pageable`+`same_numa` 标定点），同时同仓兄弟防御 `raise`（139）与缺失类型注解（336/615）尚未收敛。

---

## 二、四层质量审计摘要

### 1. 支柱一（顶层架构与 18 原语物理/业务主线正确性）— **不通过**

- **已达标主线**：
  - `src/python/prologue/common/catalog.py` 纯 stdlib 加载器与 `host/performance/catalog.py` 复用清晰；`docker/images/sglang/{Dockerfile,pyproject.toml}` 全部 29 条 `COPY` 源路径有效、零拷贝 `prologue/host/`，隔离 wheel 安装可独立读取 18 原语目录；
  - `src/engine/core/performance/work_features.cpp` 正确实现 `canonical_operation()`（`all_gather_into_tensor`/`reduce_scatter_tensor`/`all_to_all_single`）、`phase` 归一化（`"prefill" → "extend"`）及 `PagedAttention`/`MoeGroupedGemm` 动态 `distribution_regime`（`kv_cache_write` 亦由 C++ 动态注入 `phase`），CTest 5/5 全绿；
  - `communications.py` 补齐 `buffer_exchange` 的 `backend="hccl"` 与 `hccl_a2a`/`deepep` 区分；`pipeline.py` 补齐 `p2p_transfer` 的 `backend="p2p"`；`VocabParallelEmbedding`（TP>1）通过 `close_pre_collective_leaf()` 与 `all_reduce` 解耦；
  - `--performance-timing` 严守不实例化 `SGLangObservation` / 不装模型与原语 hook；`--local-shards` 单卡模拟主路径（`staging.py`、`window.py`、`contracts.py`）与 PD receiver（`LocalPrebuilt`/`LocalPrebuiltHost`/`PrebuiltRunner`）完整保留。
- **6 项阻塞缺陷**：见 **MF-1 至 MF-6**。

### 2. 支柱二（高门槛删减、扁平化与边界纪律）— **通过**（仅附带 1 处误删回归已入 MF-4）

- `observation/`（28 → 19 文件，删 `probes/` 与 8 个旧文件）与 `acquisition/`（17 → 10 文件，删 `recipes/` 与 3 个旧文件）彻底压平为 **29 文件 / 0 子目录**，精确对齐 `plan.md` 表 5A–5B；
- 全仓已清零 `model_samples.py`、`layout.py`、`endpoints.py`、`reference.py`、`readback.py`、`host_timing.py`、`kv_evidence.py`、`resource_history.py`、`tensor_transfers.py`、`scheduler_samples.py`、`receiver_samples.py`、`AttentionCatalog`、`ScopedTasks`、`--attention-sites`、`--batch-timing`、`sampling-cuts`/`sampling_input`；
- 跨闭包改动严格收敛在 `plan.md` 表 5D 登记的 11 处接缝内，零越界侵占 Phase 8 宿主机编排（Round 2 仅需在 `src/engine/core/graph/projection.cpp` 补 1 处极薄修复解决 MF-1）。

### 3. 支柱三（代码精简度与防御噪音清理）— **不通过**

| 维度 | 基线 `57349b7` | Round 1 实测 | 仲裁门禁（反指标绑架校准） | 判定 |
| :--- | :---: | :---: | :---: | :---: |
| 文件 / 子目录 | 45 / 2 | **29 / 0**（19 + 10） | 29 / 0 | **PASS** |
| 总 LOC | 10,014（6,905 + 3,109） | **9,501**（7,028 + 2,473，-5.1%） | 随清理自然瘦身（不设刚性 LOC 配额、严禁删空行凑数） | 偏胖（拼接未提纯） |
| `raise`（obs / acq / 合计） | 90 / 111 / **201** | 75 / 64 / **139**（含 25 `EvidenceGap` + 3 bare `raise` + 111 `ValueError`/`RuntimeError`） | **≤ 78**（保留全部 `EvidenceGap` 与外部/硬件边界） | **FAIL** |
| `isinstance`（obs / acq / 合计） | 38 / 4 / **42** | 28 / 0 / **28**（其中 24 处为真实 PyTorch/SGLang 动态多态） | **≤ 24**（仅清 4 处同仓防御，**严禁**为凑 `≤ 18` 扭曲第三方多态） | **FAIL**（仅需清 4 处） |
| `type() is` / `from __future__` | 7 / 14 | **0 / 0** | 0 / 0 | **PASS** |

- **实质诊断**：`observation/local_runners.py`（815 LOC / 15 `raise`）与 `acquisition/local_recipes.py`（713 LOC / 22 `raise`）属原文拼接未提纯；`observation/serving.py`（366 LOC / 5 `raise`）整文件未触碰（遗漏表 5A #24）；`host_samples.py`（11 `raise`）、`host_calls.py`（5 `raise`）、`target.py`（6 `raise`）、`experts.py`（6 `raise`）、`primitive_probes.py`（11 `raise`）仍残留约 55–65 处同仓兄弟猜忌 `ValueError`。

### 4. 支柱四（现代 Python 3.11 设计、精准类型注解与视觉呼吸感）— **不通过**

- **Python 3.11 语法与离线隔离**：`ruff check --target-version py311` 与 Py3.11.15 `compileall` / 零 `prologue.host` / 零 `torch` 导入隔离全绿，0 `from __future__`，0 Python 3.12+ 专属语法；
- **类型注解与精度缺口**：全闭包 **336 / 615（54.6%）** 函数仍缺参数或返回注解（`observation/` 240/453、`acquisition/` 96/162）；少量已加注解残留裸泛型（`dict`、`list[dict]`、`tuple`、`list[tuple]`、`AbstractContextManager`）、`model.py:249-252` `phase()` 静态返值过宽、`primitive_recipes.py:66` 参数类型过窄；另有 **7 处** `Path.read_text()` 未显式指定 `encoding="utf-8"`；
- **超长函数与排版**：`host_samples.py::_assemble_samples()` 达 **71 LOC**、`native_session.py::NativeServingSession.run()` 为 **62 LOC**；`local_runners.py:18-48` 存在 **31 行连续无空行** import 块，且有数处多余连续双/三空行。

---

## 三、Must Fix（Round 2 阻塞项，按四支柱优先级排序）

### MF-1 [支柱一] 修复真机 pinned FA3 `paged_attention` 原语在投影阶段 216/216 全部丢失

- **位置**：
  - `src/engine/core/graph/projection.cpp:96-114`
  - `src/python/prologue/integrations/platforms/ascend/analysis/spans.py:321-332`（保护其因果防环语义）
  - `src/python/prologue/integrations/platforms/ascend/analysis/observation.py:26-75`
  - `src/python/prologue/integrations/platforms/ascend/analysis/queue_dependencies.py:61-98`
  - `src/python/prologue/verification/tests_phase7b.py:140-176`
- **核证根因**：Phase 1 `data/physics-probing/phase1/raw/fa3-host-evidence.json` 证实 pinned FA3（`flash_attn_with_kvcache`）在发射 `halSqTaskSend` 前执行多组同步 `aclrtSynchronizeStream` + `aclrtMemcpy`。`spans.py:331-332` 为防止同步 `host_copies` 与设备流构成因果环，在 `boundary.end`（`device_return`，晚于 `last_task.end`）插入零宽 `"boundary"` span，致使 `trim_device_boundaries()`（`observation.py:54-67`）无法将 `paged_attention` 设备 span 尾端收缩至 `last_task.end`；随后 `queue_dependencies.py:66,98` 在 `last_task.end` 写入 `submission_tail` 边界，将每个 FA3 span 切分为唯一含设备载荷的 `[first_task.begin, last_task.end]` 与空尾 `[last_task.end, device_return]`。`projection.cpp:105` 硬要求 `begin == region.begin && end == region.end`，导致全部 216 条 `paged_attention`（108/rank）100% 静默丢弃。
- **最小改法**：
  1. 在真实 Qwen FA3 `facts.json` 上核认每个 `paged_attention` span 是否仅有单段设备载荷（若同时存在前置/中间同步切裂多段载荷，先在其归属层收拢）；
  2. **不破坏 `spans.py:330-332` 防环汇合语义**，在 `src/engine/core/graph/projection.cpp:103-109` 修正非 `Host`、非 `supplied_operand` 设备 span 的 `primitives` 归属条件：当 `begin == region.begin && end == region.end`，或满足唯一载荷覆盖 `region.kind != WorkKind::Host && !region.supplied_operand && !observation_.resources[resource].has_payload(region.begin, begin) && !observation_.resources[resource].has_payload(end, region.end)` 时保留 `work.primitives = region.primitives`（多段切分仍必然丢弃，绝不重复计费）；
  3. 在 `tests_phase7b.py` 新增“叶原语 + 内部同步 `aclrtMemcpy`/`aclrtSynchronizeStream` + `halSqTaskSend` → `project`”回归测试，并在空闲 910B3 上复跑真实 Qwen 结构捕获确认 **216/216 `paged_attention`** 完整存活至 `graph.json` 与 `cost-points`。

### MF-2 [支柱一] 修正 `call_ports.py::symbolic_dim()` 盲返 `"model_tokens"` 与 `model.py` FIA 逐请求循环 / MLA 过滤

- **位置**：
  - `src/python/prologue/integrations/frameworks/sglang/observation/call_ports.py:80-85`
  - `src/python/prologue/integrations/frameworks/sglang/observation/model.py:189-280`
- **核证根因与影响**：
  1. `call_ports.py:80-85` 在 `declared_shape(tensor)` 为 `None` 时未核验 `tensor.shape[axis]` 即盲返 `"model_tokens"`。核实 `third_party/sglang/python/sglang/srt/models/utils.py:440,502-505`：Ascend 侧 `apply_qk_norm` 将 `q`/`k` 展平为 **2D** `(model_tokens * hq, head_dim)` / `(model_tokens * hkv, head_dim)` 调用 `RMSNorm.forward_npu`，`model.py:221` 算出 `prod(()) == 1` 后盲标 `"model_tokens"`，使 `q_norm`/`k_norm` 的 `logical_bytes` 低估 `hq`/`hkv` 倍（16×–32×）；SP（`LayerCommunication`）、MoE `experts`（含 `expert_input_tokens != model_tokens`）及 padded `kv_cache_write` 下未声明张量同样会被错标；
  2. 核实 `third_party/sglang/.../ascend_backend.py:1255,1374,1585,1719`：FIA 带前缀缓存 extend 在 `for` 循环中逐请求调用 `npu_fused_infer_attention_score[_v2](..., input_layout="BSND")`（整批路径统一为 `input_layout="TND"`），`model.py:267-280` 无条件挂整批 `paged_attention` 会重复计费 `B` 倍；且未过滤 MLA（`layer.qk_head_dim != layer.v_head_dim` / `layer.tp_k_head_num != layer.tp_v_head_num` / `kwargs.get("query_rope") is not None`，见 `ascend_backend.py:1779`）。
- **最小改法**：
  1. `symbolic_dim(tensor, axis=0) -> ShapeRule | None` 先查 `declared_shape(tensor)`；否则核验 `tensor.shape[axis]` 与当前作用域真实行参数（如 `expert_input_tokens` / `expert_received_tokens` / `model_tokens` / `input_tokens`）严格相等才返回对应符号，无法证明时返回 `None`，调用方诚实回退未标注 `original(...)`（落入 `config_residual`）；`norm()` 对 2D 展平张量在 `model_tokens > 0 and x.shape[0] % model_tokens == 0` 时构造 `primitives.product(x.shape[0] // model_tokens, "model_tokens")`；同时在 `norm`/`activation`/`rotary`/`fused_rope` 补齐与 `gemm` 一致的 `dtype in self.dtype_bytes` 守卫；
  2. `attention_kernel()` 对 `backend == "fia"` 仅在 `kwargs.get("input_layout") == "TND"` 时发射 `paged_attention`，并跳过 MLA（`layer.qk_head_dim != layer.v_head_dim or layer.tp_k_head_num != layer.tp_v_head_num or kwargs.get("query_rope") is not None`）。

### MF-3 [支柱一] 修复 `acquisition/primitive_recipes.py:54-55` 多卡 Tier 2 原语必抛 `IndexError`

- **位置**：`src/python/prologue/integrations/frameworks/sglang/acquisition/primitive_recipes.py:54-55`
- **核证影响**：已独立复现 `IndexError: list index out of range`。`AscendDeployment(deployment, 1, False)` 将 `self.devices` 截断为 1 张卡，导致所有 2+ 卡 Tier 2 原语（`hccl_*`/`p2p_transfer`/`ep_alltoall`）在 `acquisition_mode="full"` 下必然崩溃。
- **最小改法**：L54 改为 `platform = AscendDeployment(deployment, max(ranks, default=0) + 1, False)`（对齐 `contracts.py:247-248`），并在 `tests_phase7b.py` 增补多卡 `acquisition_mode="full"` 的 `session_key` 与 `cut` 单元测试。

### MF-4 [支柱一] 恢复 `acquisition/local_recipes.py:492-496` 误删的纯 Host 投影 `else:` 分支

- **位置**：`src/python/prologue/integrations/frameworks/sglang/acquisition/local_recipes.py:490-496`
- **核证影响**：对照 `57349b7:...recipes/scheduler.py:412-413`，删 `AttentionCatalog` 时误删了 `else: modeling.run_model("project", graph, asset_path(worker.source, worker.manifest["facts"]))`（L494–495 残留双空行）。凡无 `device`/`transfer` span 的纯 Host 调度切分在 L496 执行 `templates` 时因缺少 `graph.json` 必然报错。
- **最小改法**：恢复该 `else:` 分支并导入 `asset_path`，清理多余空行，并在单测中覆盖纯 Host `LocalSchedulerBatch.select()`。

### MF-5 [支柱一] 恢复 MoE/EP 作业在 `--latency-only` 与 `--performance-timing` 下的 `NativeExpertRoutes` 支持

- **位置**：
  - `src/python/prologue/integrations/frameworks/sglang/observation/native_session.py:435-436`
  - `src/python/prologue/integrations/frameworks/sglang/observation/timing.py:407-411`
- **核证影响**：对照 `57349b7:...host_timing.py:407` 与 `verification/autonomous.py:149-151`，`NativeExpertRoutes` 属确定性工作负载输入路由注入（仅在 `FusedMoE` 注册 `register_forward_pre_hook`），并非结构/原语观察；Round 1 一刀切拒收 `"ep"` 破坏了 `AutonomousVerification` 强制要求的 MoE `--latency-only` 参考采集，且在 `timing.py:408` 遗留死三目 `nullcontext if self.host is None else self.host.auxiliary`。
- **最小改法**：删除 `native_session.py:435-436` 的拒绝分支，并将 `timing.py:407` 恢复为 `if "ep" in description["serving_input"]["configuration"]:`，同时严守轻计时模式下绝不实例化 `SGLangObservation` / 不安装 `ModelScopes` 与 `ExpertScopes` 的不变量。

### MF-6 [支柱一] 修复 `observation/primitive_probes.py:336-338` 拒绝 Phase 2 合法的 `host_transfer`（`pageable` + `same_numa`）标定分区

- **位置**：`src/python/prologue/integrations/frameworks/sglang/observation/primitive_probes.py:336-338, 391-396`
- **核证根因**：实查 `data/physics-probing/phase2/primitive-samples.json`，全部 24 个 Phase 2 `host_transfer` 分区仅包含 `("pinned", "unknown_pinned")` 与 `("pageable", "same_numa" | "cross_numa")`，根本不存在 `"unknown_pageable"`；同时 `_worker()` L394–395 在 `WorkerPlacement.environment in os.environ` 时已调用 `WorkerPlacement.bind_worker(rank)`，通过 `set_mempolicy(MPOL_BIND, node)` + `get_mempolicy()` 强核实将本进程内存绑定至本卡 NUMA 节点（`platforms/ascend/placement.py:65-102`）。L337 硬编码仅认 `"unknown_pageable"` 导致微探针无法标定 Phase 2 真实 `pageable` + `same_numa` 分区。
- **最小改法**：在 `NativeProbe` 显式接收 `numa_bound: bool`（由 `_worker()` 在 `WorkerPlacement.bind_worker(rank)` 成功后置 `True`）；`copy()` 对 `host_transfer` 允许 `("pinned", "unknown_pinned")` 以及 `numa_bound` 为真时的 `("pageable", "same_numa")`（未绑定或无法证明 `cross_numa` 时仍诚实拒收）。

### MF-7 [支柱三] 清理同仓兄弟防御 `raise`（139 → ≤ 78）与 4 处防御 `isinstance`（28 → ≤ 24），并提纯合并样板

- **位置与精准清理清单**（逐条核对源码，**保护全部 25 处 `EvidenceGap`、3 处 bare re-`raise` 及全部真实 OS/进程/端口/硬件/CLI/外部 SGLang 响应守卫**）：
  - `acquisition/host_samples.py`（11 `raise`）：裁撤 L45, L51, L69, L163, L170, L180, L218, L223, L282 等对同仓 `timing.py`/`native_session.py`/`evidence.py` 产物的重复盘查（`export()` 至多留 1–2 处外部 CLI 错配校验）；
  - `acquisition/host_calls.py`（5 `raise`）：裁撤 L248, L264, L272, L296, L324 对同仓 `kv_scopes.py` 产物的二次审计；
  - `acquisition/target.py`（L77, L83, L90, L103）与 `acquisition/contracts.py`（L93, L99, L107, L130）与 `acquisition/evidence.py`（L143, L147, L177, L183）：裁撤对已发布 `TemplateCatalog`/捕获文件的内部复查（保留外部镜像/用户输入/CLI 校验与全部 `EvidenceGap`）；
  - `acquisition/local_recipes.py`（713 LOC）：裁撤 L59, L191, L199, L369, L374 共 5 处内部复查并压缩四文件合并后的重复模板（**保留全部 18 处 `EvidenceGap`**）；
  - `observation/local_runners.py`（815 LOC / 15 `raise`）：裁撤 L158, L161（连同 L160 `isinstance`）, L168, L256, L258, L324, L328, L482, L613, L737, L790 等同仓复查并去重提纯（保留 L244, L423, L501, L602 等真实原生运行时/硬件边界）；
  - `observation/primitive_probes.py`（11 `raise`）：将散落在 `read`/`attention_point`/`copy`/`peer_operation`/`run_probes` 的 10 处输入 `ValueError` 收口到单一外部计划解析边界（保留 L157 硬件队列守卫）；
  - `observation/experts.py`（L38–39, L45–46 连同 2 处 `isinstance`, L113, L136, L170）、`observation/serving.py`（全文件补做表 5A #24 现代化，裁撤 L31–33 含 `isinstance`, L39, L43, L72, L323）、`observation/kv_scopes.py`（L295, L501, L538 同文件自产自查）、`observation/communications.py`（L404, L406）、`observation/native_session.py`（L141, L147, L255；另 L436 随 MF-5 删除）、`observation/observers.py`（L98, L402）、`observation/pipeline.py`（L191, L201）。
- **仲裁红线（反指标绑架）**：上述 4 处同仓防御 `isinstance`（`experts.py:38,45`、`local_runners.py:160`、`serving.py:31`）清理后，剩余 **24 处 `isinstance`** 经逐条核实均为真实 PyTorch/SGLang 第三方动态多态（含 `staging.py:204` 的单/多 `all_gather` 输出分辨与 `model.py`/`worker_layout.py`/`timing.py` 动态解析类），**严禁为硬凑 `plan.md` 预估的 `≤ 18` 而将其机械扭曲为伪 `match`，严禁为压 LOC 删除自然段落空行**；完成上述真实清理后 `raise ≤ 78` 与 `isinstance ≤ 24` 即视为支柱三达标。

### MF-8 [支柱四] 补齐 336/615 缺失类型注解、修正类型/UTF-8 缺口，并拆解超长函数与 31 行无空行块

- **位置**：
  1. **补全 15 个文件 100% Python 3.11 类型注解**（严禁引入 `from __future__` 或 Py3.12+ 语法）：`acquisition/local_recipes.py`（47/47）、`observation/local_runners.py`（45/50）、`observation/observers.py`（32/41）、`observation/kv_scopes.py`（31/33）、`observation/timing.py`（30/52）、`observation/serving.py`（28/30）、`observation/pipeline.py`（24/24）、`acquisition/evidence.py`（22/24）、`observation/communications.py`（21/23）、`acquisition/host_calls.py`（17/17）、`observation/worker_layout.py`（12/16）、`acquisition/sampling.py`（10/10）、`observation/experts.py`（9/17）、`observation/staging.py`（7/20）、`observation/call_ports.py:167`（`names` 参数）；
  2. **修正已加注解精度、裸泛型与 UTF-8 规范**：
     - 消除裸泛型：`local_runners.py:445`（`-> tuple`）、`worker_layout.py:29,50,155`（`dict`/`list[tuple]`）、`contracts.py:81,88,265`（`dict`/`list[dict]`）、`native_session.py:134`、`window.py:237,302,316`、`timing.py:346`、`experts.py:131`、`platforms/ascend/runtime/profiling.py:554`（`AbstractContextManager[Any]`）；
     - `observation/model.py:249-252`（`phase()`）改用 `match phase:` 使静态返值精确匹配 `AttentionPhase | None`；
     - `acquisition/primitive_recipes.py:66` 将 `recording: PublishedCapture` 放宽为 `PublishedCapture | SessionCapture` 以对齐 `LocalRule` 与 `requalify`；
     - 7 处未指定 `encoding="utf-8"` 的 `.read_text()`（`kv_scopes.py:379,514`、`native_session.py:116,121,173`、`observers.py:111`、`window.py:107`）统一改用 `read_json()` 或显式加 `encoding="utf-8"`；
  3. **拆解超长函数与规整排版**：
     - 拆解 `acquisition/host_samples.py:301-371` `_assemble_samples()`（71 LOC → ≤ 55 LOC）与 `observation/native_session.py:489-550` `NativeServingSession.run()`（62 LOC → ≤ 55 LOC）；
     - 将 `observation/local_runners.py:18-48`（31 行连续无空行 import）按 `prologue.common` / `sglang` / `platforms.ascend` 分组留白，并清理 `model.py:26-28`、`native_session.py:278-279,487-488`、`local_runners.py:488-489`、`local_recipes.py:494-495` 处多余连续空行（保持充足的逻辑段落空行）。

---

## 四、Suggestions（非阻塞建议）

1. **简化 `primitives.product(1, rows)` 与整数特征接口**：`observation/primitives.py:44-49` 在 `coefficient == 1` 时直接返回 `rows`（消除 2D `RMSNorm` 冗余的 `["mul", 1, ...]`）；同时 `PagedAttentionProbePoint` 可直接暴露整数 `features`，免去 `primitive_probes.py:202` 与 `tests_phase7b.py:133` 对已求值结果二次 `evaluate(..., {})`。
2. **加固 `verification/tests_phase7b.py` 端到端符号与轻计时覆盖**：`EngineRoundtripTests` 建议改用 `primitives.*` 构造真实符号 `Expression`（含 `"model_tokens"`、`"batch.*"`、`"expert_*"`）并省略预填的 `distribution_regime`，完整检验 `templates/library.cpp` 白名单、同模板 `uniform`/`skew` 动态分流及 `all_to_all_single` 路由；`test_light_modes_never_install_structural_observation` 建议实测真实 `NativeTiming.install()` 在 `PERFORMANCE_TIMING` 下挂载 `BatchTiming` 且不触发 `SGLangObservation`/`ModelScopes`。
3. **小幅工程打磨**：`primitive_probes.py:265` 的 mask 尺寸可按 `max(2048, max(lengths))` 动态构造；`primitive_probes.py:293,311` 两处硬编码第三方路径可收敛至 `abi/symbols.py`；`model.py:243` 的 `inspect.signature(original)` 可在 `install_leaves()` 时预缓存一次。
4. **3 个 57–59 LOC 函数与真机收尾**：`primitive_probes.py::operation`（59 LOC，扁平 `match` 分发）、`communications.py::observe_exchange`（58 LOC）、`kv_scopes.py::transfer`（57 LOC）均在 `≤ 60 LOC` 合理区间，无需强拆；Round 2 真机复核 MF-1（216/216 `paged_attention`）时，建议顺带补做一次 PD receiver 冒烟。

---

## 五、验证复核与双审仲裁台账（Verification & Arbitration Ledger）

### 5.1 仲裁员独立离线复核（`--runtime runc --network none` + `:ro` 只读挂载，零工作树污染）

| 验证项 | 实际执行命令与环境 | 独立实测结果 |
| :--- | :--- | :--- |
| **Gate 1: `ruff py311` + 空白卫生** | 宿主机 `/root/.local/bin/ruff check --target-version py311 --no-cache <plan paths>`；`git diff --check 57349b7 -- src/ docker/` | **PASS**（`All checks passed!`，零空白告警） |
| **Gate 2: Py3.11 编译与隔离** | `prologue-phase3-sglang:local`（Py3.11.15，`PYTHONPYCACHEPREFIX=/tmp/pycache`）：`compileall` + `BlockHost` 阻断 `prologue.host` + 离线 7 模块零 `torch`/`torch_npu` + `load_catalog_document()` | **PASS**（`PY311_WORKER_ISOLATION_OK 3.11.15 18`） |
| **Gate 3/4: C++23 构建 + CTest + 全量单测** | `prologue-modeling:ubuntu24.04`（`/tmp/build-arb` Release）：`cmake` + `ctest` + `PROLOGUE_BINARY=/tmp/build-arb/prologue python3 -m unittest discover -s src/python/prologue/verification -t src/python -p "tests*.py" -v` | **PASS**（CTest **5/5** 0.06s；unittest **15/15** 1.072s，含 7/7 `tests_phase7b`） |
| **Gate 3B: 全量 AST 审计** | `prologue-modeling:ubuntu24.04` 遍历 29 `.py` 文件（全量列出 139 `raise` 与 28 `isinstance`） | **FAIL**（`FILES=29`, `LOC=9501` [7028+2473], `RAISE=139` [75+64], `ISINSTANCE=28` [28+0], `TYPE_IS=0`, `FUTURE=0`, `UNANN=336/615`, `FUNCS>55=5` [max 71], `NONBLANK>25=1` [max 31], `READ_TEXT_NO_UTF8=7`） |
| **`Dockerfile` 源路径校验** | 宿主机解析 `docker/images/sglang/Dockerfile` 全部 `COPY` 源路径 | **PASS**（`DOCKERFILE_COPY_SOURCES=29 MISSING=[]`） |
| **多卡 `LocalPrimitive` 缺陷复现** | `prologue-modeling:ubuntu24.04` 调用 `LocalPrimitive.session_key(hccl_allgather_2card, {"acquisition_mode": "full", "physical_devices": [0, 1]})` | **CONFIRMED**（`IndexError: list index out of range` at `primitive_recipes.py:55`） |
| **FA3 丢原语 & Phase 2 `host_transfer` 核证** | 核查 `fa3-host-evidence.json` + `spans.py:321-332` + `observation.py:26-75` + `queue_dependencies.py:61-98` + `projection.cpp:96-114`；核查 `data/physics-probing/phase2/primitive-samples.json` 全部 24 组 `host_transfer` 分区与 `placement.py:65-102` | **CONFIRMED**（双缺陷根因 100% 坐实） |

### 5.2 双审分歧仲裁摘要（Draft A vs Draft B）

| 议题 | Draft A | Draft B | 仲裁裁决与依据 |
| :--- | :--- | :--- | :--- |
| **FA3 `paged_attention` 216/216 丢失** | MF-1（查真机切点并修 `spans`/`queue_dependencies`/`observation`/必要时 `projection.cpp`） | M1（明确指出同步 `aclrtMemcpy` 钉死 `device_return` 空尾，改 `projection.cpp` 唯一载荷覆盖，不破坏 `spans.py:330` 防环） | **合并采纳为 MF-1**：结合实查 `fa3-host-evidence.json` 与 `projection.cpp:105`，确认唯一设备载荷判据精确且不破坏防环语义，同时保留真机 trace 复核以防多段载荷切分。 |
| **FIA 循环 + MLA 过滤** | MF-2 指出 FIA `BSND` 循环 | M4.2 指出 FIA `BSND` 循环 + MLA `qk_head_dim != v_head_dim` | **合并采纳入 MF-2**：核实 `ascend_backend.py:1255,1374,1779`，一并要求 `input_layout == "TND"` 与 MLA 过滤。 |
| **`host_transfer` `pageable`+`same_numa` 遭拒** | 未提及 | M4.4（阻塞） | **采纳为 MF-6**：实查 Phase 2 `primitive-samples.json` 证实全量 pageable 分区均为 `same_numa`/`cross_numa` 而非 `unknown_pageable`，且 `WorkerPlacement.bind_worker` 已以 `MPOL_BIND` 绑定本卡 NUMA。 |
| **`isinstance` 门禁（28 → 18 vs 24）与 `staging.py:204`** | 警告严防指标绑架（列出 `staging.py:204` 等少量清理） | 要求达标 `≤ 18` 并用 `match` 改写 `model.py`/`worker_layout.py`/`timing.py` | **驳回机械压 `≤ 18` 与删 `staging.py:204`**：逐条核查全部 28 处 `isinstance`，24 处属真实 PyTorch/SGLang 第三方多态（含 `staging.py:204` 单/多输出分辨），仅 4 处同仓防御需删；按 `AGENTS.md` §1 校准为 `≤ 24`。 |
| **LOC 配额（9,501 → 5,800–6,800）** | 指出偏胖（拼接未提纯），重点在清 `raise` | 将 LOC 未达 6,800 列入 M5 目标 | **取消刚性 LOC 指标**：聚焦清除 ~55–65 处同仓防御 `raise` 与拼接样板，自然瘦身，绝不删空行凑数。 |
| **类型精度 & 7 处 `read_text()` 编码** | MF-7 补 336/615 注解 + 完整裸泛型清单 | M6 补 336/615 + `model.py::phase`、`primitive_recipes.py:66`、7 处 `read_text()` 缺 UTF-8 | **合并采纳入 MF-8**：经 AST 逐行复核全部 100% 坐实。 |
| **57–59 LOC 的 3 个函数（`operation`/`observe_exchange`/`transfer`）** | 仅列 71 LOC 与 62 LOC | M7 列出全部 5 个 >55 LOC 函数 | **保留 71/62 LOC 入 MF-8，降级 57–59 LOC 3 项为 Suggestions**：均在 `plan.md` `≤ 55–60 LOC` 区间内且结构清晰，避免机械切碎。 |
