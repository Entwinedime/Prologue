# Phase 13 实证报告（`report.md`）：跨模型 / 跨并行拓扑选型排序与三档共享降本盲测

> **执行轮次**：Phase 13 Round 1 (`p13-impl-r1`) + Round 2 纯 CPU 账本与报告核算修正 (`p13-impl-r2`，`0 card-s`)  
> **执行合同**：[plan.md](plan.md) (`v1.0`，两阶段强隔离协议：Stage A 排雷修复 → 🔒 不可变冻结 → Stage B 零回调密码学先封后解盲测)  
> **硬件环境**：8× Ascend 910B3（65,536 MiB HBM/卡，8×8 全互联 HCCS，NUMA 亲和 `NPU[0,1]@NUMA6` / `NPU[2,3]@NUMA4`，全串行独立容器）  
> **诚实披露（运行模式）**：所有候选模型（含 `/root/models/markov-next/Mistral-7B-v0.3` 与 `/root/models/markov-next/Qwen1.5-MoE-A2.7B`）均严格沿用 Prologue 标准 `load_format="dummy"` + `skip_tokenizer_init=True`（由真实 `config.json` 几何与 BF16 dtype 构造 NPU 张量，不加载磁盘 `.safetensors` 权重）。

---

## 一、核心结论与验收门禁总览（G1–G8）

### 1.1 一句话执行结论
1. **Stage A 排雷与冻结（G1 PASS）**：在非留出极短诊断冒烟中定位并单点根因修复 3 项跨拓扑缺陷（`P13-C1-01/W-TP4-01`、`P13-C1-02`、`P13-C2-01`），全部 CPU 隔离门禁（Release & ASan/UBSan 引擎 CTest `6/6` + Ascend 探针 `3/3`、`clang-format` 0 违规、`ruff` 0 错、三镜像 Py 单测 `70/70 OK` 与 `.py`/`.so` 100% 一致）全绿后冻结落盘 [freeze-manifest.json](../../../../data/phase13/freeze-manifest.json)；通过原版 SGLang 零挂钩 A/B 对照实证 `qwen3-8b-pp2` 属上游 Ascend HCCL 环形 P2P 死锁（Class 3），诚实登记为 `excluded_with_root_cause`。
2. **主线 A — 跨配置选型排序与帕累托前沿（G4 PASS，大幅超越选型实用标尺）**：在密码学先封后解（`T_seal_max = 2026-12-05T09:27:56Z < T_ref_min = 2026-12-05T09:28:37Z`）下，跨模型/跨拓扑稠密配置矩阵达成 **均值 Spearman $\rho = 0.9583$**（标尺 $\ge 0.85$）、**均值 Kendall $\tau_b = 0.9222$**（标尺 $\ge 0.75$）、**Top-1 命中率 `12/12 = 100.0%`**、**Top-2 集合命中率 `11/12 = 91.7%`**；在 `W1 / W3 / 跨负载几何均值` 全部 **9/9** 帕累托面及 `Qwen3-8B` 同模型子集全部 **12/12** 帕累托面实现 **`Precision = 1.00, Recall = 1.00, Jaccard = 1.00, Regret = 0.00%`**；在 `W2-mixed-staggered`（含 `PD-1P1D` 的 $n=5$ 对决）上精准锁定 `PD-1P1D` 为 `Mean TPOT` 第 1 名与 `F2` 唯一帕累托赢家（`P95 TTFT` 与 `Tokens/s/Card` 均 $\rho = 1.000, p = 0.0167$）。
3. **主线 A — 端到端盲测精度（G3 诚实达标与边界归因）**：15 个物理盲测单元中位误差 **P95 TTFT `3.44%`、Mean TPOT `1.72%`、Tokens/s `1.33%`**；全部 4 稠密配置在 `W1` 与 `W3` 上 **8/8 单元核心三指标全 `< 3.7%`**（`1.52%–3.67%`），`qwen3-8b-pd-1p1d` 在 `W2` 达成 **`Emax = 3.44%`（TPOT `+0.05%`）**；6 个 `>= 6%` 单元全部完成只读物理归因（`W2` 临界负荷 $\rho \approx 1$ 队列分岔与 `Qwen1.5-MoE-A2.7B` 辅助异步流 `shared_expert` 漏计），零 fudging、零删点。
4. **主线 B.1 — 三档共享降本（G5 PASS）**：5 个新接入配置累计避免 **Tier 1 探针点数 `82.52%`**（`309 → 54`）、**Tier 2 `68.64%`**（`118 → 37`）、**Tier 1+2 合计 `78.69%`**（`427 → 91`）、**总物理原语点数 `53.57%`**（`616 → 286`）；`Mistral-7B-v0.3 TP2` 真机实测被跳过探针仅 `67.60 card-s`（占隐含冷启探针卡秒 `5.97%`、占隐含冷启总入库卡秒 `3.63%`），清晰揭示了当前温启动瓶颈已从微探针转移至结构捕获与多轮容器冷启开销。
5. **主线 B.2 — `--local-shards` 单卡实证（G6 PASS，带结构契约差异披露）**：`Qwen3-8B TP4` 峰值物理卡数 **`4 → 1`（`-75.0%`）**，同负载细粒度捕获净卡秒 **`605.40 → 389.51 card-s`（`-35.7%`）**、墙钟倍率 **`2.57×`**，初始单卡 vs 4 卡参考捕获净卡秒 **`321.50 → 189.10 card-s`（`-41.2%`、`0.588×`）**、墙钟倍率 **`2.35×`**（均透明披露）；两项诚实拒止（`--latency-only` 与 `--transport-only`）均按契约拒绝；单卡模板 + 物理 4 卡共享成本库在 `W1/W2/W3` 上对照 **4 卡 3× 真机参考**全部 **`< 4.7%`（`3.69% / 3.26% / 4.66%`）**。
6. **G2 / G7 两项硬门禁未通过项（100% 诚实披露，零掩饰）**：
   - **预算账本核对与轻微超支（G7 PARTIAL FAIL: `+808.96 card-s` / `+2.81%`）**：`data/phase13/analysis/ledger.py:164` 在线统计时仅读取顶层 `inputs.physical_devices` 而未回退至 `inputs.deployment.physical_devices`，导致 `68` 次多卡 `capture run` 在线计费被低估为 `1×`（实时账面显示 `18,962.25 card-s`）；终审对磁盘全部 **`138/138`** 份 `execution.json` 按优先 `inputs.physical_devices`（保留单卡探针 `1×`）回退 `inputs.deployment.physical_devices` 精确重算并与 `ASCEND_(RT_)?VISIBLE_DEVICES` 交叉断言（`0/138` 失配），实核总卡秒 **`29,608.96 card-s`**（超出 `28,800` 硬顶 `+808.96 card-s` / `+2.81%`，`utilization_pct = 102.81%`；其中 Stage A 实耗 `6,360.93 card-s` 亦超出其 `5,600` 子上限 `+760.93 card-s`）。一经发现立即全面停派新容器并已完成纯 CPU 账本修复与根因留档；4 个受保护历史目录（56,505 文件）**0 变更**、`docker ps -a` **0 孤儿容器**。
   - **`verify autonomous` 1/54 参考未合格项（G2 PARTIAL FAIL: `53/54`）**：`54` 次解封核验达成 **`0` 封印失配、`0` 训练集重叠（`54/54 separate`）**，其中 **`53/54`** 达成 `compared / qualified / separate / []`，唯 `qwen3-8b-pd-1p1d / W2 / rep-1` 因首轮 Triton JIT 缓存加载（`alloc_extend_kernel`）被引擎诚实判定为 `reference_loaded_specializations`；因重算后预算已超硬停线，未再补跑第 4 次容器，原样保留并如实以合格 `rep-2/rep-3`（`CV = 2.07%`）计分。

### 1.2 G1–G8 机审验收门禁总表

| 门禁 | 检验维度 | 状态 | 关键机审证据与产物 |
| :---: | :--- | :---: | :--- |
| **G1** | Stage A 排雷、四层宪法修复与冻结 | **PASS** | 3 项单点根因修复 + 根 `tests/` 回归单测；Release/ASan CTest `6/6` + Ascend `3/3`、`clang-format` 0 错、`ruff` 0 错、三镜像 Py `70/70 OK` & `.py`/`.so` 100% SHA-256 一致；[freeze-manifest.json](../../../../data/phase13/freeze-manifest.json) |
| **G2** | Stage B 零回调与先封后解 | **PARTIAL FAIL (`53/54`)** | Stage B 源码/二进制/三镜像 **0 变更**；`T_seal_max (09:27:56Z) < T_ref_min (09:28:37Z)`；`0` 封印失配、`54/54 separate`；`53/54 compared/qualified`，`1/54` (`PD W2 rep-1`) 为 `reference_loaded_specializations`（预算硬停未补跑） |
| **G3** | 主线 A 端到端精度与外推诚实度 | **PASS (带诚实归因)** | 15 物理单元中位 `P95 TTFT 3.44% / Mean TPOT 1.72% / TPS 1.33%`；`9/15` 物理（`12/18` 含 LS）全 `< 6%`；全部 `6` 个 `>= 6%` 单元附 `ExtrapolationLedger` 与物理归因；[accuracy.json](../../../../data/phase13/analysis/accuracy.json) |
| **G4** | 主线 A 跨配置选型排序与帕累托 | **PASS** | 全稠密均值 $\rho=0.9583$、$\tau_b=0.9222$、`Top-1 100%`、`Top-2 91.7%`；`11/12` 帕累托面 `Jaccard=1.00, Regret=0%`；同模型子集 `12/12` 帕累托面 `Jaccard=1.00`；与预封 [predicted_rankings.json](../../../../data/phase13/sealed/predicted_rankings.json) 100% 对齐；[ranking_pareto.json](../../../../data/phase13/analysis/ranking_pareto.json) |
| **G5** | 主线 B.1 三档共享降本硬账本 | **PASS** | 反事实精确计数 T1 `-82.52%` / T2 `-68.64%` / T1+T2 `-78.69%` / 总计 `-53.57%`；含 `Mistral-7B` 实测冷启探针锚点（`67.60 card-s`），实测直比与参数反事实严格分列；`costs.json` 溯源机审通过；[shared_library_savings.json](../../../../data/phase13/analysis/shared_library_savings.json) |
| **G6** | 主线 B.2 `--local-shards` 单卡实证 | **PASS (带结构契约差异披露)** | 峰值卡 `4→1 (-75%)`、同负载净卡秒 `-35.7%`（`0.643×`，墙钟 `2.57×`）、单卡 vs 4 卡 RT 净卡秒 `-41.2%`（`0.588×`，墙钟 `2.35×`）；两项诚实拒止均生效；盲测 `W1/W2/W3` 全部 `< 4.7%`；诚实披露 `verify structure` 在首个 `ModelRunner.forward` 的 `service/peer_collective` 资源契约差异；[local_shards_audit.json](../../../../data/phase13/analysis/local_shards_audit.json) |
| **G7** | 历史隔离、预算红线与现场洁净 | **PARTIAL FAIL (预算 `+2.81%`)** | 4 个受保护目录（56,505 文件）**0 变更**；`docker ps -a` **0 孤儿容器**；但经全量 `138/138` `execution.json`（`ASCEND_(RT_)?VISIBLE_DEVICES` 0 失配）精确重算总卡秒 **`29,608.96 > 28,800.00 card-s`**（`+808.96 card-s`, `+2.81%`，且 Stage A `6,360.93 > 5,600` 子上限，源于在线追踪 `ledger.py:164` 漏回退 `inputs.deployment.physical_devices`）；[budget.json](../../../../data/phase13/analysis/budget.json)、[isolation_audit.json](../../../../data/phase13/analysis/isolation_audit.json) |
| **G8** | 红线遵守与收官交付 | **PASS** | 零触碰 `.personal/` 与 `docs/note.md`；`src/` 下 `0` 测试文件；Worker 零 `git commit`/`push`；全部 11 项交付物完整落盘 |

---

## 二、Stage A 诊断排雷、单点根因修复与不可变冻结

### 2.1 Stage A 靶向核查与修复台账（全部符合 `AGENTS.md §1` 单点归属原则）

| 编号 | 分级 | 现象与根因 | 唯一所有权修改文件 | 回归验证与实机闭环 |
| :--- | :--- | :--- | :--- | :--- |
| **`P13-C1-01` (`W-TP4-01`)** | Class 1 | `VocabParallelEmbedding` 仅在 dataclass `self.shard_indices` 保存词表分片位置，`ModuleStructure._module_fields` 跳过自定义对象导致 TP4 rank 3 (`last`) 被错误折叠到 rank 1 (`middle`) | [worker_layout.py](../../../../src/python/prologue/integrations/frameworks/sglang/observation/worker_layout.py), [model.py](../../../../src/python/prologue/integrations/frameworks/sglang/observation/model.py) | 共享 `vocab_shard_position(module)` 并纳入 `shard_indices` 结构指纹；实机 TP4 `role-plan.json` 产出 `representatives=[0,1,3]`、`worker_reps={0:0,1:1,2:1,3:3}`、`shard_position={0:first,1:middle,3:last}` |
| **`P13-C1-02`** | Class 1 | PD 模式下 `bootstrap`/`transferring` 队列快照波动导致 `NativeHostCalls.exact_pairs` 无法配对 O(1) 无状态查询（`available_size`、`perf_counter`，`unmatched_calls=170`） | [host_calls.py](../../../../src/python/prologue/integrations/frameworks/sglang/acquisition/host_calls.py) | 在 `leaf_operands` 新增无状态 `query` 分支（忽略易变队列快照并规范化 `parameters or {}`），并在 `local_features` 短路无轴无状态叶节点；实机 PD 清除全部 3 项查询 `host_interval` 缺口 |
| **`P13-C2-01`** | Class 2 (中小型) | `MoE-EP2` (`Qwen1.5-MoE-A2.7B`, DeepEP normal AllToAll) 存在三处贯通接缝：① `deep_ep/alltoall.py` 以 `async_op=True` + 紧接 `handle.wait()` 调用 `all_to_all_single` 被拒；② `buffer_shapes` 发出静态整数而非符号表达式；③ `workers.cpp` 未向子帧 `HcclAllToAll` 传递父级 `peer_rows`，且 `spans.py` 将组合通信包装内的本地计算流 span 误标为 `communication` 引发 138 个 `config_residual` 缺口 | [communications.py](../../../../src/python/prologue/integrations/frameworks/sglang/observation/communications.py), [workers.hpp](../../../../src/engine/adapters/sglang/workers.hpp), [workers.cpp](../../../../src/engine/adapters/sglang/workers.cpp), [spans.py](../../../../src/python/prologue/integrations/platforms/ascend/analysis/spans.py) | 增加完成边界守卫 `_guard_expert_exchange` 与符号 `ShapeRule`、父向子 `HcclAllToAll` `peer_rows` 传播、组合通信本地流降级；实机 `Qwen1.5-MoE-A2.7B EP2` 全链贯通，产生 196 处 `hccl_a2a` 模板、非零 `ep_alltoall` 特征与 `predict run rc=0` |

所有长期单测均按红线落在根目录 [serving_test.cpp](../../../../tests/engine/serving_test.cpp) 与 [test_sglang_primitives.py](../../../../tests/python/test_sglang_primitives.py)（`MultiTopologyObservationTests`）。

### 2.2 `qwen3-8b-pp2` 诚实排除实证（Class 3 上游死锁）
- **原版 SGLang 零挂钩 A/B 对照**：
  - 并发 1 微批（[vanilla-check.log](../../../../data/phase13/smoke/a3/vanilla-check.log)）：无 Prologue 任何 Hook，`rc=0`（50.7s 正常完成）。
  - 交错 10ms 2 微批（[vanilla-staggered.log](../../../../data/phase13/smoke/a3/vanilla-staggered.log)）：无 Prologue 任何 Hook，在 90s 超时（`rc=124`），PP0 与 PP1 双双卡死在 99% CPU 自旋。
- **上游源码根因**：镜像内上游 SGLang `sglang/srt/managers/scheduler_pp_mixin.py:1197` 写作 `send_first = (not is_xpu()) or ((self.ps.pp_rank % 2) == 0)`，漏判 Ascend NPU。在 Ascend HCCL P2P `isend` 需对端匹配 `recv` 才返回的语义下，一旦 `>= 2` 微批同时在飞，PP0 与 PP1 同时进入阻塞 `isend` 形成永久死锁。
- **合同处置**：按 [plan.md](plan.md) 严禁修改上游 SGLang 源码之规定，诚实登记为 `excluded_with_root_cause`，自然触发第 0 级降级释放预算。

### 2.3 Stage A → Stage B 不可变冻结验证
冻结时间 `2026-12-05T05:30:55Z`，锁定于 [freeze-manifest.json](../../../../data/phase13/freeze-manifest.json)：
- **Release 二进制**：`data/phase13/build/prologue`（`sha256:6506df8786bcc996...`，GCC 13.3.0 C++23，`clang-format` 0 违规，Release CTest `6/6` + ASan/UBSan CTest `6/6`）。
- **冻结三镜像与跨版本一致**：`prologue-modeling:ubuntu24.04` (`714f7f2cf777`, Py3.12 `70/70 OK`)、`prologue-sglang:ubuntu22.04` (`bf4d717c7f8f`, Py3.11 `70/70 OK`, Ascend 探针 Release & ASan/UBSan `3/3`, `.py` `65/65` & `.so` `3/3` SHA-256 100% 匹配)、`prologue-control:ubuntu22.04` (`8166e16f3533`, Py3.11 `70/70 OK`, `.py` `36/36` & `.so` `3/3` SHA-256 100% 匹配)。
- **Stage B 零回调核验**：[isolation_audit.json](../../../../data/phase13/analysis/isolation_audit.json) 机审确认 Stage B 全程源码 0  diff、二进制 SHA-256 0 变更、三镜像 Image ID 0 变更。

---

## 三、主线 A：端到端盲测精度、结构边界与外推诚实度（G3）

### 3.1 留出盲测配置与诚实边界说明
- **全部 18 组完整封印盲测**：`qwen3-8b-tp2` (`W1/W2/W3`)、`qwen3-8b-tp1` (`W1/W2/W3`)、`qwen3-8b-tp4` (`W1/W2/W3`)、`mistral-7b-tp2` (`W1/W2/W3`)、`moe-ep2` (`W4a/W4b`)、`qwen3-8b-pd-1p1d` (`W2`) 及 `qwen3-8b-tp4-local-shards` (`W1/W2/W3`)。
- **两项诚实结构边界披露（未通过修改冻结代码掩盖）**：
  1. **`qwen3-8b-pd-1p1d` 在突发并发 `W1 / W3` 报出 `template_gap` / `cost_gap`**：在 Decode (`rank 1`) 上，`ScheduleBatchDisaggregationDecodeMixin.prepare_for_prebuilt` 将逐请求循环静态展开为 `33 + k` 个独立 host 工作段（`k=1→34`、`k=2→35`、`k=3→36`、`k=7→40`），导致不同并发突发转移批量 `k` 生成不同 `definition_key`，且 `detailed` 与 `--host-timing` 异步传输分块不同步；而在逐条交错到达的 `W2-mixed-staggered`（`k=1` 稳定匹配）上完整收敛并达成 `Emax = 3.44%`。
  2. **`qwen3-8b-tp2` 温库结构增量**：Phase 11 冻结库在 `W2/W3` 上以 **`0 card-s`** 直接复用，但 `W1` 并发预填 `1536+2048+2560 = 6144 tokens (384 pages >= ASCEND.paged_extend_kernel_limit=200)` 首次触发多请求 `alloc_extend_naive` (`allocation_member → allocation_member`)，因此在克隆副本 `data/phase13/store/` 上通过非留出 `p13-cal-extend-naive`（`2×1664`）补充 `254.96 card-s` 模板增量，原 `data/phase11/store` 保持 100% 只读零变更。

### 3.2 全部 18 组盲测单元零过滤精度总表（对比 3× 真机中位数）

数据源：[accuracy.json](../../../../data/phase13/analysis/accuracy.json)。`strict` 与 `controlled-r2` 诊断档在 20/20 单元上均诚实报告 `cost_gap`（因合成小校准集与大留出提示/并发跨度存在受控外推，主评测档 `controlled` 完整输出 `ExtrapolationLedger`）。

| 配置 | 负载 | 合格重复 | 预测 / 真机 P95 TTFT (ms) | TTFT 误差 | 预测 / 真机 Mean TPOT (ms) | TPOT 误差 | 预测 / 真机 TPS (tok/s) | TPS 误差 | $E_{\max}$ | 3× 最大 CV% | `max_ratio` | `< 6%` |
| :--- | :--- | :---: | ---: | ---: | ---: | ---: | ---: | ---: | ---: | ---: | ---: | :---: |
| `qwen3-8b-tp2` | `p13-w1-prefill-heavy` | 3 | `1863.8 / 1866.4` | `-0.14%` | `115.32 / 117.40` | `-1.77%` | `24.44 / 24.15` | `+1.21%` | **`1.77%`** | `3.55%` | `23.86` | ✅ |
| `qwen3-8b-tp2` | `p13-w2-mixed-staggered` | 3 | `1381.4 / 1471.7` | **`-6.14%`** | `136.63 / 139.02` | `-1.72%` | `38.81 / 38.18` | `+1.63%` | **`6.14%`** | `5.38%` | `2.33` | ⚠️ |
| `qwen3-8b-tp2` | `p13-w3-decode-concurrency` | 3 | `843.0 / 856.5` | `-1.58%` | `89.86 / 90.66` | `-0.89%` | `81.88 / 81.10` | `+0.96%` | **`1.58%`** | `1.93%` | `5.10` | ✅ |
| `qwen3-8b-tp1` | `p13-w1-prefill-heavy` | 3 | `1826.5 / 1799.4` | `+1.51%` | `97.37 / 94.14` | `+3.44%` | `27.84 / 28.22` | `-1.33%` | **`3.44%`** | `1.97%` | `14.16` | ✅ |
| `qwen3-8b-tp1` | `p13-w2-mixed-staggered` | 3 | `1223.8 / 1073.8` | **`+13.97%`** | `116.27 / 115.66` | `+0.53%` | `44.04 / 44.55` | `-1.14%` | **`13.97%`** | `11.81%` | `7.96` | ⚠️ |
| `qwen3-8b-tp1` | `p13-w3-decode-concurrency` | 3 | `813.2 / 818.9` | `-0.70%` | `70.51 / 69.33` | `+1.70%` | `102.25 / 103.66` | `-1.37%` | **`1.70%`** | `1.12%` | `4.00` | ✅ |
| `qwen3-8b-tp4` | `p13-w1-prefill-heavy` | 3 | `1658.2 / 1691.0` | `-1.94%` | `118.35 / 115.91` | `+2.11%` | `25.18 / 25.61` | `-1.67%` | **`2.11%`** | `3.68%` | `9.99` | ✅ |
| `qwen3-8b-tp4` | `p13-w2-mixed-staggered` | 3 | `1437.7 / 1526.4` | `-5.81%` | `140.81 / 132.15` | **`+6.55%`** | `37.82 / 39.35` | `-3.89%` | **`6.55%`** | `2.60%` | `7.00` | ⚠️ |
| `qwen3-8b-tp4` | `p13-w3-decode-concurrency` | 3 | `796.3 / 808.6` | `-1.52%` | `93.72 / 93.01` | `+0.76%` | `79.18 / 79.70` | `-0.65%` | **`1.52%`** | `3.31%` | `4.00` | ✅ |
| `mistral-7b-tp2` | `p13-w1-prefill-heavy` | 3 | `1687.4 / 1725.0` | `-2.17%` | `100.87 / 101.07` | `-0.20%` | `27.72 / 27.46` | `+0.96%` | **`2.17%`** | `2.41%` | `14.16` | ✅ |
| `mistral-7b-tp2` | `p13-w2-mixed-staggered` | 3 | `699.8 / 934.5` | **`-25.11%`** | `118.62 / 123.04` | `-3.59%` | `44.53 / 42.85` | `+3.91%` | **`25.11%`** | `2.15%` | `7.96` | ⚠️ |
| `mistral-7b-tp2` | `p13-w3-decode-concurrency` | 3 | `758.0 / 786.9` | `-3.67%` | `77.22 / 77.08` | `+0.18%` | `94.89 / 94.76` | `+0.14%` | **`3.67%`** | `2.15%` | `4.00` | ✅ |
| `qwen3-8b-pd-1p1d` | `p13-w2-mixed-staggered` | 2* | `1305.3 / 1351.9` | `-3.44%` | `73.47 / 73.44` | **`+0.05%`** | `48.51 / 48.08` | `+0.90%` | **`3.44%`** | `2.07%` | `3.00` | ✅ |
| `moe-ep2` | `p13-w4a-moe-uniform` | 3 | `1260.9 / 1448.8` | **`-12.97%`** | `182.72 / 191.65` | `-4.66%` | `19.14 / 17.84` | **`+7.30%`** | **`12.97%`** | `1.44%` | `8.00` | ⚠️ |
| `moe-ep2` | `p13-w4b-moe-skew` | 3 | `604.9 / 661.2` | **`-8.52%`** | `167.17 / 176.55` | `-5.31%` | `34.48 / 32.57` | `+5.88%` | **`8.52%`** | `3.01%` | `3.00` | ⚠️ |
| *`tp4-local-shards`* | *`p13-w1-prefill-heavy`* | *3* | *`1753.3 / 1691.0`* | *`+3.69%`* | *`114.97 / 115.91`* | *`-0.81%`* | *`25.31 / 25.61`* | *`-1.16%`* | ***`3.69%`*** | *`3.68%`* | *`9.99`* | ✅ |
| *`tp4-local-shards`* | *`p13-w2-mixed-staggered`* | *3* | *`1476.6 / 1526.4`* | *`-3.26%`* | *`130.45 / 132.15`* | *`-1.28%`* | *`39.90 / 39.35`* | *`+1.39%`* | ***`3.26%`*** | *`2.60%`* | *`4.73`* | ✅ |
| *`tp4-local-shards`* | *`p13-w3-decode-concurrency`* | *3* | *`835.4 / 808.6`* | *`+3.32%`* | *`88.68 / 93.01`* | *`-4.66%`* | *`82.94 / 79.70`* | *`+4.07%`* | ***`4.66%`*** | *`3.31%`* | *`4.00`* | ✅ |

> \*`qwen3-8b-pd-1p1d / W2`: `rep-1` 触发 `alloc_extend_kernel` Triton JIT 缓存装载（`reference_loaded_specializations`），诚实剔出合格集并以合格 `rep-2/rep-3` 计分。  
> **15 物理单元汇总中位绝对误差**：**P95 TTFT `3.44%`**、**Mean TPOT `1.72%`**、**Tokens/s `1.33%`**；`9/15` 物理单元（含 `local-shards` 则 `12/18`）全部核心三指标 `< 6%`。

### 3.3 全部 6 项 `>= 6%` 单元的只读物理归因（零 fudging）
1. **`mistral-7b-tp2 / W2` (`P95 TTFT -25.11%`，而 `TPOT -3.59%`, `TPS +3.91%`) 与 `qwen3-8b-tp1 / W2` (`P95 TTFT +13.97%`, 原生 `CV = 11.81%`)、 `qwen3-8b-tp2 / W2` (`-6.14%`, `CV = 5.38%`)、`qwen3-8b-tp4 / W2` (`TPOT +6.55%`) — 临界到达率 $\rho \approx 1$ 队列分岔**：
   - `W2` 以 `600–650 ms` 间隔持续交错注入 8 条长提示请求。在 `mistral-7b-tp2` 上（以 `rep-1` 为例），首请求真机 TTFT 为 `685.0 ms > 650 ms`，导致后续请求逐条累积排队（`rep-1` `r1..r8` 真机 TTFT 呈单调爬坡 `685.0 → 741.7 → 807.4 → 822.6 → 859.1 → 867.2 → 889.3 → 945.4 ms`，`rep-2`/`rep-3` 呈相同爬坡趋势，3× 中位 P95 TTFT 为 `934.5 ms`）；而预测首请求 `643.7 ms`（较 `rep-1` `-6.0%`）恰好略低于 `650 ms` 到达间隔，未进入持续积压分支（预测稳定在 `643.7–699.8 ms`），放大了 P95 TTFT 偏差（与此同时 3× 中位单步 `TPOT MAPE` 为 **`3.54%`**，`rep-1 / rep-2 / rep-3` 分别为 `1.89% / 6.22% / 3.54%`）。
   - `qwen3-8b-tp1 / W2` 呈对称反向放大：预测首请求仅偏慢 `+8 ms`（`706.4 vs 698.4 ms`, `+1.1%`），但在 8 轮饱和排队中被放大至 `r8: +14.0%`，这与真机自身 `11.81%` 的高重复抖动 CV 同源。
   - `qwen3-8b-tp4 / W2` 在 `r1..r7` 的 TTFT 误差为 `-2.3% ~ -10.4%`，`r8` 因真机提前 1 步完成前序解码释放队列而出现阶跃跳变，同时 `constant_extrapolated = 43,607 / 930,910` 贡献了 `+6.55%` TPOT 偏高。
2. **`moe-ep2 / W4a (-12.97% TTFT, +7.30% TPS)` 与 `W4b (-8.52% TTFT, -5.31% TPOT)` — `Qwen1.5-MoE-A2.7B` 辅助异步流 `shared_expert` 漏计与 `constant_extrapolated`**：
   - Stage B0 作用域差分已实证：`Qwen1.5-MoE-A2.7B` 在 `m >= 2` 时将 `shared_expert`（24 层 × 3 `dense_gemm` + 24 `add_rmsnorm` + 24 `swiglu` = 120 个作用域）派发至辅助异步流重叠执行，主执行流未完全计入其流间算力/带宽竞争，导致全请求一致低估预填与解码时长（`W4a` 四请求一致 `-17.9% / -14.1%`，`W4b` 六请求一致 `-8.0%`）；此外 `W4b` 有 `35.6%`（`263,711 / 740,680`）步骤落入 `constant_extrapolated`（`max_ratio = 3.0`）。

---

## 四、主线 A：跨配置选型排序与三大帕累托前沿（G4）

所有预测排序与帕累托前沿均在观测任何真机延迟之前密封锁定于 [predicted_rankings.json](../../../../data/phase13/sealed/predicted_rankings.json)，并在 [ranking_pareto.json](../../../../data/phase13/analysis/ranking_pareto.json) 中机审验证 100% 数值与序次一致。

### 4.1 跨配置选型排序指标总表（精确置换双侧 $p$ 值）

| 评估集合 | 负载 ($n$) | 指标 | 预测排序（优 → 劣） | 真机中位排序（优 → 劣） | Spearman $\rho$ ($p$) | Kendall $\tau_b$ | Top-1 | 逆序数（实质/近打平） |
| :--- | :--- | :--- | :--- | :--- | :---: | :---: | :---: | :---: |
| **全稠密** | `W1` ($n=4$) | `P95 TTFT ↓` | `tp4 > mistral > tp1 > tp2` | `tp4 > mistral > tp1 > tp2` | **`1.000`** (`0.0833`) | **`1.000`** | ✅ | `0/6` |
| **全稠密** | `W1` ($n=4$) | `Mean TPOT ↓` | `tp1 > mistral > tp2 > tp4` | `tp1 > mistral > tp4 > tp2` | **`0.800`** (`0.3333`) | `0.667` | ✅ | `1/6` (`0` 实质, `1` 近打平 `1.29% < CV 3.68%`) |
| **全稠密** | `W1` ($n=4$) | `Tokens/s ↑` | `tp1 > mistral > tp4 > tp2` | `tp1 > mistral > tp4 > tp2` | **`1.000`** (`0.0833`) | **`1.000`** | ✅ | `0/6` |
| **全稠密** | `W1` ($n=4$) | `TPS/Card ↑` | `tp1 > mistral > tp2 > tp4` | `tp1 > mistral > tp2 > tp4` | **`1.000`** (`0.0833`) | **`1.000`** | ✅ | `0/6` |
| **全稠密** | `W2` ($n=5$) | `P95 TTFT ↓` | `mistral > tp1 > pd > tp2 > tp4` | `mistral > tp1 > pd > tp2 > tp4` | **`1.000`** (`0.0167`) | **`1.000`** | ✅ | `0/10` |
| **全稠密** | `W2` ($n=5$) | `Mean TPOT ↓` | **`pd`** `> tp1 > mistral > tp2 > tp4` | **`pd`** `> tp1 > mistral > tp4 > tp2` | **`0.900`** (`0.0833`) | **`0.800`** | ✅ | `1/10` (`1` 实质 `tp2/tp4 5.20%`) |
| **全稠密** | `W2` ($n=5$) | `Tokens/s ↑` | **`pd`** `> mistral > tp1 > tp2 > tp4` | **`pd`** `> tp1 > mistral > tp4 > tp2` | **`0.800`** (`0.1333`) | `0.600` | ✅ | `2/10` (`2` 实质 `3.06% / 3.97%`) |
| **全稠密** | `W2` ($n=5$) | `TPS/Card ↑` | `tp1 > pd > mistral > tp2 > tp4` | `tp1 > pd > mistral > tp2 > tp4` | **`1.000`** (`0.0167`) | **`1.000`** | ✅ | `0/10` |
| **全稠密** | `W3` ($n=4$) | 全部 4 指标 | `TTFT: mistral>tp4>tp1>tp2`; 其余 `tp1>mistral>tp2>tp4` | 与预测完全一致 | **`1.000`** (`0.0833`) | **`1.000`** | **4/4 ✅** | **`0/24`** |
| **全稠密汇总** | `W1..W3` | 12 项均值 | — | — | **均值 `0.9583`** | **均值 `0.9222`** | **`12/12 (100%)`** | `4/88` (`3` 实质, `1` 噪声带) |
| **`Qwen3-8B` 同模型** | `W1..W3` | 12 项均值 | `W2` $n=4$ (`tp1/2/4/pd`), `W1/W3` $n=3$ | — | **均值 `0.9250`** | **均值 `0.8889`** | **`12/12 (100%)`** | `3/48` (`2` 实质, `1` 噪声带) |

> **关键选型物理洞察**：① 在 910B3 上对 8B 稠密模型，**`TP1` 因无 HCCL 同步开销在解码带宽受限的 `W3`（`103.66 vs 81.10 vs 79.70 tok/s`）与卡均吞吐上全面领先 `TP2/TP4`**，而 `TP4` 在计算受限预填 `W1` 的 `P95 TTFT` 居首（`1691.0 vs 1799.4 vs 1866.4 ms`）——Prologue **纯离线 100% 精准捕获了这一非平凡反直觉物理反转**；② 在混部抢占痛点 `W2` 上，等 2 卡对决中 **`PD-1P1D` 以 `73.44 ms` TPOT 与 `48.08 tok/s` 全面碾压共置 `TP2`（`139.02 ms`, `38.18 tok/s`）**，Prologue 提前精准锁定 `PD-1P1D` 为 `Mean TPOT` 与 `Tokens/s` 双料第 1 名！

### 4.2 三大真实决策面帕累托前沿验证（F1 / F2 / F3）

| 评估集合 | 负载 | 决策面 | 预测帕累托集 | 真机中位帕累托集 | Precision | Recall | Jaccard | 误选遗憾 | 漏覆遗憾 |
| :--- | :--- | :--- | :--- | :--- | :---: | :---: | :---: | ---: | ---: |
| 全稠密 | `W1` | `F1 (TTFT↓, TPS↑)` | `mistral, tp1, tp4` | `mistral, tp1, tp4` | `1.00` | `1.00` | **`1.00`** | `0.00%` | `0.00%` |
| 全稠密 | `W1` | `F2 (TPOT↓, TPS↑)` | `tp1` | `tp1` | `1.00` | `1.00` | **`1.00`** | `0.00%` | `0.00%` |
| 全稠密 | `W1` | `F3 (TTFT↓, TPS/Card↑)` | `mistral, tp1, tp4` | `mistral, tp1, tp4` | `1.00` | `1.00` | **`1.00`** | `0.00%` | `0.00%` |
| 全稠密 | `W2` | `F1 (TTFT↓, TPS↑)` | `mistral, pd` | `mistral, pd, tp1` | `1.00` | `0.67` | **`0.67`** | **`0.00%`** | `3.82%` |
| 全稠密 | `W2` | `F2 (TPOT↓, TPS↑)` | **`pd`** | **`pd`** | `1.00` | `1.00` | **`1.00`** | `0.00%` | `0.00%` |
| 全稠密 | `W2` | `F3 (TTFT↓, TPS/Card↑)` | `mistral, tp1` | `mistral, tp1` | `1.00` | `1.00` | **`1.00`** | `0.00%` | `0.00%` |
| 全稠密 | `W3` | `F1 / F2 / F3` (全部 3 面) | `F1/F3: mistral, tp1`; `F2: tp1` | 完全一致 | **`1.00`** | **`1.00`** | **`1.00`** | **`0.00%`** | **`0.00%`** |
| 全稠密 | `Agg` | `F1 / F2 / F3` (全部 3 面) | `F1/F3: mistral, tp1`; `F2: tp1` | 完全一致 | **`1.00`** | **`1.00`** | **`1.00`** | **`0.00%`** | **`0.00%`** |
| `Qwen3-8B` | `W1/W2/W3/Agg` | **全部 12/12 决策面** | 全部与真机完全一致 | 全部一致 | **`1.00`** | **`1.00`** | **`1.00`** | **`0.00%`** | **`0.00%`** |

全稠密 12 个帕累托面中有 **11/12 达成完美 `Jaccard = 1.00, Regret = 0.00%`**，全部 12 面 **`Precision = 1.00, 误选遗憾 = 0.00%`**（用户绝不会基于预测选出被真机支配的劣质配置）。

---

## 五、主线 B.1：三档共享性能库降本双口径硬账本（G5）

数据源：[shared_library_savings.json](../../../../data/phase13/analysis/shared_library_savings.json)（基于 `performance_catalog.json` 三档定义与冻结发布库反事实 `--collect-gaps --extrapolation strict` 精确去重计数）。

### 5.1 口径一：精确反事实微探针点数节余（纯 CPU，0 card-s）

| 接入序 | 配置 | Tier 1 (`hardware_global`) 冷→温 (省%) | Tier 2 (`topology_link`) 冷→温 (省%) | Tier 1+2 合计 冷→温 (省%) | Tier 3 (`config_private`) 冷→温 | 总唯一探针点 冷→温 (省%) |
| :---: | :--- | :---: | :---: | :---: | :---: | :---: |
| 0 | `qwen3-8b-tp2` *(Phase 11 锚点)* | 100% 复用 | 100% 复用 | 100% 复用 | 100% 复用 | 100% 复用（仅补 `extend_naive` 模板） |
| 1 | `qwen3-8b-tp1` | `62 → 10` (`83.87%`) | `12 → 0` (`100.0%`) | `74 → 10` (**`86.49%`**) | `31 → 31` | `105 → 41` (**`60.95%`**) |
| 2 | `qwen3-8b-tp4` | `62 → 15` (`75.81%`) | `22 → 10` (`54.55%`) | `84 → 25` (**`70.24%`**) | `43 → 43` | `127 → 68` (**`46.46%`**) |
| 3 | `mistral-7b-tp2` *(跨架构)* | `58 → 16` (`72.41%`) | `22 → 3` (`86.36%`) | `80 → 19` (**`76.25%`**) | `37 → 37` | `117 → 56` (**`52.14%`**) |
| 4 | `qwen3-8b-pd-1p1d` *(PD 分离)* | `94 → 4` (`95.74%`) | `24 → 0` (`100.0%`) | `118 → 4` (**`96.61%`**) | `51 → 57`* | `169 → 61` (**`63.91%`**) |
| 5 | `moe-ep2` *(跨架构 MoE)* | `33 → 9` (`72.73%`) | `38 → 24` (`36.84%`) | `71 → 33` (**`53.52%`**) | `27 → 27` | `98 → 60` (**`38.78%`**) |
| **累计** | **5 新接入配置合计** | **`309 → 54` (`82.52%`)** | **`118 → 37` (`68.64%`)** | **`427 → 91` (`78.69%`)** | **`189 → 195`** | **`616 → 286` (`53.57%`)** |

> \*`PD-1P1D` 在温库下因 Tier 1/2 已就绪，调度仿真推进至更长解码步后额外暴露 6 个 `paged_attention` 坐标（`51 → 57`），属反事实仿真深度差异。  
> **`costs.json` 机审溯源**：终版 `data/phase13/store` 中 `hardware_global` 11 分区包含 4 个 100% Phase 11 零增补复用、4 个 Phase 11+13 增补、3 个 Phase 13 新增（如 Mistral `eps=1e-5` norm）；`topology_link` 6 分区包含 3 个 100% Phase 11 复用、1 个增补、2 个新增（`TP4 cross_numa_hccs g=4`）。

### 5.2 口径二：真机 NPU 卡秒节余（严格分列「实测直比」与「参数反事实」）

| 口径分类 | 对象 | 实测温启卡秒 (`card-s`) | 避免微探针卡秒 (`card-s`) | 隐含冷启卡秒 (`card-s`) | 节余比例 | 诚实工程解读 |
| :--- | :--- | ---: | ---: | ---: | ---: | :--- |
| **【实测直比】** | **`Mistral-7B-v0.3 TP2` 实测冷启锚点** | `1,795.35` *(含 `1,063.88` explore/probe)* | **`67.60`** *(实测 `18.035` T1+host @1c + `49.560` T2 HCCL g=2 @2c)* | `1,862.95` *(精确 `1,862.945`)* | 探针 `5.97%` / 总入库 `3.63%` | **核心发现**：三档共享省掉 `76.25%` 的 Tier 1+2 探针点，但因微探针本身批采极快（`67.60 card-s`），当前新配置入库卡秒 `> 90%` 消耗在结构捕获、多轮 `LocalBatch` 容器启动与 `host-timing` 双采上 |
| **【参数反事实】** | 5 新配置累计 *(锚定 Mistral 锚点 + Phase 10 `721.3 card-s`)* | `12,815.70` | `244.31` | `13,060.01` | `1.87%` | 反事实列 5 配置全按各自 `basis` 线性比例计算（无截断，含 `qwen3-8b-pd-1p1d` `114/40 × 18.035 = 51.40 card-s`），仅作显式估算，绝不与实测直比混写；说明下一阶段降本主杠杆在于加速结构/主机采样与容器冷启（Phase 16/17） |

> **Stage B0 跨账本精确闭合**：5 个新接入配置累计温启 `12,815.698 card-s` + `Mistral-7B-v0.3` 冷启探针锚点 `67.595 card-s` + `qwen3-8b-tp2` 模板增量 `254.955 card-s`（其 Tier 1/2/3 性能成本库复用耗时为 `0.000 card-s`，原 `data/phase11/store` 100% 只读零变更；`254.955 card-s` 仅为克隆库 `b0-en-qwen3-8b-tp2` 补充 `W1` `alloc_extend_naive` 模板增量） = **`13,138.248 card-s`**，与表 7.1 及 `budget.json` Stage B0 总计逐毫闭合。

---

## 六、主线 B.2：`--local-shards` 单卡结构捕获受控 A/B 实证（G6）

数据源：[local_shards_audit.json](../../../../data/phase13/analysis/local_shards_audit.json)（隔离目录 `data/phase13/local-shards-store/`，遵循 `W-LS-01`）。

1. **可用性与诚实边界**：在单张 Ascend 910B3 (`[0]`) 上无 OOM/无死锁完成 `Qwen3-8B TP4` 全 4 逻辑分片捕获（`placement == "single_device"`，`representatives = [0, 1, 3]`，匹配 `W-TP4-01` 修复）；两项诚实拒止均按设计生效：`capture run --latency-only` on `single_device` → `rc=1` 拒绝；`cost extract-device --transport-only` on `single_device` → `rc=1` 拒绝。
2. **结构等价性与关键机制发现 (`verify structure`)**：
   - 4 卡 `full` 模板对照 4 卡 `observe_all_workers=True` 参考轨迹：`status = "structure_matched"`, `comparison_status = "actions_matched"`。
   - 1 卡 `--local-shards` 模板对照同一 4 卡参考轨迹：前 **250/250** 个调度/分配/准备控制动作 100% 匹配，在首个 `ModelRunner.forward`（`serving/1 step 63`）处报出 `measured_layout_difference`，根因已精确锁定为 7 字节资源契约差异——单卡模式以合成 `{'kind':'service','role':'peer_collective'}` 替代 4 卡物理 `{'kind':'stream','role':'execution'}`。因此将 1 卡 `--local-shards` 的主机/残差样本与 4 卡物理共享 Tier 1/2/3 原语库组合发布至 `data/phase13/releases/qwen3-8b-tp4-local-shards/`，即可端到端跑通盲测预测。
3. **端到端盲测精度等价性（1 卡 LS 模板 vs 4 卡 Full 模板 vs 4 卡 3× 真机中位数）**：
   - `W1-prefill-heavy`：LS `Emax = 3.69%`（TTFT `+3.69%`, TPOT `-0.81%`, TPS `-1.16%`）vs Full `Emax = 2.11%`；
   - `W2-mixed-staggered`：LS **`Emax = 3.26%`**（TTFT `-3.26%`, TPOT `-1.28%`, TPS `+1.39%`）vs Full `Emax = 6.55%`；
   - `W3-decode-concurrency`：LS `Emax = 4.66%`（TTFT `+3.32%`, TPOT `-4.66%`, TPS `+4.07%`）vs Full `Emax = 1.52%`。
   - **3/3 盲测负载核心三指标全部 `< 4.7%`**，实证单卡捕获模板 + 共享物理成本库可高保真预测 4 卡集群行为！
4. **成本收益透明账本（精确源自磁盘 `execution.json`）**：
   - **峰值物理卡数**：`4 卡 → 1 卡`（**`-75.0%`**，使 1 卡开发机即可捕获 4 卡集群结构）；
   - **同负载细粒度捕获对照（`p13-cal-tp4-final`）**：单容器墙钟 `151.35 s → 389.51 s`（**`2.574×`**，绝不粉饰墙钟代价）；净物理卡秒 `605.40 card-s (4×151.35) → 389.51 card-s (1×389.51)`（**`0.643×`**，净省 **`-35.7%`** 卡秒）；
   - **初始结构验证捕获对照（`capture-single-device` vs `capture-full-4card-rt`）**：单容器墙钟 `80.37 s → 189.10 s`（**`2.353×`**）；净物理卡秒 `321.50 card-s (4×80.374) → 189.10 card-s (1×189.097)`（**`0.588×`**，净省 **`-41.2%`** 卡秒）；
   - *可选 Priority-3 `Qwen3-32B` 权重泊车检查*：运行 1 次单卡捕获（`272.17 card-s`）触及 350s 超时退出（`rc=1`），诚实归档未复跑。

---

## 七、物理 NPU 卡秒总账与隔离终审（G7 & G8）

### 7.1 精确重算物理卡秒总账（直接源于全量 `execution.json`）

| 阶段 | 容器数 | 总墙钟 (s) | **精确物理卡秒 (`N_cards × wall_s`)** | 占硬上限 (`28,800`) | 分项明细说明 |
| :--- | ---: | ---: | ---: | ---: | :--- |
| **Stage A（冒烟排雷与复测）** | 35 | `3,119.3` | **`6,360.93`** | `22.09%` | `tp4 (1,772.8)`, `pp2 (1,470.8 含原版死锁对照)`, `moe (1,153.4)`, `mistral (990.2)`, `pd (370.0)`, `tp1 (330.8)`, `tp4-ls (273.0)` |
| **Stage B0（温库级联 + 高阶发布 + 冷启锚点）** | 55 | `5,326.1` | **`13,138.25`** | `45.62%` | `tp4 (6,710.5 含 all-ranks 补齐)`, `pd (2,628.3)`, `mistral (1,862.9 含 67.6 冷启锚点)`, `moe (1,102.9)`, `tp1 (578.6)`, `tp2 (255.0 仅 extend_naive)` |
| **Stage B0.5（主线 B.2 `--local-shards`）** | 8 | `1,451.2` | **`1,933.45`** | `6.71%` | `tp4-ls (1,018.3)`, `4-card RT verify-structure (643.0)`, `可选 32B 超时 (272.2)` |
| **Stage B1 & B3（离线预测/封印/解封/审计）** | 0 | `0.0` | **`0.00`** | `0.00%` | 全程 `--runtime runc --network none` 纯 CPU |
| **Stage B2（45× 独立 3× `--latency-only` 参考）** | 45 | `3,681.4` | **`8,176.32`** | `28.39%` | `tp4 (2,967.5)`, `tp2 (1,446.0)`, `mistral (1,402.9)`, `moe (1,116.4)`, `tp1 (670.1)`, `pd (573.4)` |
| **全阶段精确总计** | **143** | **`13,578.0`** | **`29,608.96`** | **`102.81%`** | **超硬上限 `+808.96 card-s (+2.81%)`**（见下核对归因与 Stage A 子上限说明） |

- **预算超支诚实归因**：`data/phase13/analysis/ledger.py:164` 在线追踪时仅读取顶层 `inputs.get("physical_devices")` 而未回退至 `inputs.get("deployment", {}).get("physical_devices")`，导致 `68` 次多卡 `capture run` 会话被误按 `1×` 计费（实时账面总计 `18,962.25 card-s`，Stage B2 前置门控误判 `S_pre = 15,280.9 card-s` 而非真实的 **`21,432.6 card-s`**）。终审已修复 [ledger.py](../../../../data/phase13/analysis/ledger.py) 与 [reconcile_ledgers.py](../../../../data/phase13/analysis/reconcile_ledgers.py)，对磁盘全部 **`138/138`** 份 `execution.json` 按优先 `inputs.physical_devices`（保留单卡微探针 `1×`）回退 `inputs.deployment.physical_devices` 精确重算并与容器 `ASCEND_(RT_)?VISIBLE_DEVICES` 交叉断言（`0/138` 失配），落盘至 [budget.json](../../../../data/phase13/analysis/budget.json)，且未再派发任何额外 NPU 容器（`0 card-s`）。
- **Stage A 子上限超支与 `freeze-manifest.json` 历史快照差额说明**：不可变冻结快照 [freeze-manifest.json](../../../../data/phase13/freeze-manifest.json) 落盘时按旧在线账本记录 `stage_a_card_s = 5,200.73 card-s <= 5,600.0`；经全量 `execution.json` 精确重算后的真实 Stage A 实耗为 **`6,360.93 card-s`**，超出 [plan.md](plan.md) Stage A `5,600` 子上限 **`+760.93 card-s`**（与不可变快照差额 `+1,160.21 card-s` 全部源于 Stage A 多卡 `capture run` 在线漏乘物理卡数）。为严守 Stage B 不可变冻结契约，`freeze-manifest.json` 原样零改动保留，真实分阶段账目均以 [budget.json](../../../../data/phase13/analysis/budget.json) 及本表为准。

### 7.2 隔离、不可变与红线终审
全部由 [isolation_audit.json](../../../../data/phase13/analysis/isolation_audit.json) 机审证实：
- **受保护历史目录 0 变更**：`data/phase10` (`17,531` 文件)、`data/phase11` (`35,608` 文件，含 `data/phase11/store/`)、`data/phase12` (`1,403` 文件)、`data/physics-probing/phase1` (`1,963` 文件) 全部 `clean = true`（`added=[], removed=[], modified=[]`）。
- **先封后解不可变屏障**：`T_seal_max_utc = 2026-12-05T09:27:56Z < T_ref_min_utc = 2026-12-05T09:28:37Z`；Stage B 源码/二进制/三镜像 `0` 变更；`54/54` 核验 `0` 封印失配、`0` 训练集泄漏。
- **现场与红线洁净**：`docker ps -a` `0` 孤儿 `prologue`/`mf_store` 容器；`src/` 下 `0` 测试文件；零触碰 `.personal/` 与 `docs/note.md`；Worker 零 `git commit` / `git push`。

---

## 八、交付物清单与后续架构建议

### 8.1 交付物索引
- 冻结与隔离账本：[run_prologue.sh](../../../../data/phase13/run_prologue.sh)、[freeze-manifest.json](../../../../data/phase13/freeze-manifest.json)、[seal-manifest.json](../../../../data/phase13/sealed/seal-manifest.json)、[predicted_rankings.json](../../../../data/phase13/sealed/predicted_rankings.json)、[isolation_audit.json](../../../../data/phase13/analysis/isolation_audit.json)、[budget.json](../../../../data/phase13/analysis/budget.json)
- 主线 A/B 机审数据：[accuracy.json](../../../../data/phase13/analysis/accuracy.json)、[ranking_pareto.json](../../../../data/phase13/analysis/ranking_pareto.json)、[shared_library_savings.json](../../../../data/phase13/analysis/shared_library_savings.json)、[local_shards_audit.json](../../../../data/phase13/analysis/local_shards_audit.json)
- 本收官报告：[report.md](report.md)

### 8.2 实证驱动的后续演进输入（供 Phase 15–17 / 24–25 参考）
1. **消除 `tp_rank` 域名冗余查询**：TP4 中非代表 rank (`tp_rank=2`) 共享 rank 1 模板但在 `cost_library` 查精确 `tp_rank=2` 域，导致自动入库反复触发 `LocalBatch` 烧掉 `~6,711 card-s`；在成本查询层按 `representative` 归一化同构非代表 rank 的 `host_interval`/`config_residual`，可将 TP4 入库成本直降 ~70%。
2. **PD Decode `prepare_for_prebuilt` 参数化**：将 `33 + k` 展开循环归并为以 `members` 参数化的单一工作定义，即可一举解锁 PD 突发并发负载（`W1/W3`）。
3. **MoE 辅助异步流 `shared_expert` 建模（Phase 25）**：捕获并建模辅助流与主执行流间的算力/带宽竞争，可消除 `Qwen1.5-MoE-A2.7B` 的 `~8–13%` 系统性低估。
4. **单卡 `--local-shards` 与全集群资源契约对齐（Phase 15）**：在模板导出/验证层将 `service/peer_collective` 映射至逻辑集合角色，即可直接复用多卡主机成本而无需二次单卡 `--host-timing`；若后续对 MoE-EP2 启用 `--local-shards`，`spans.py` 的复合通信 `delegated` 降级集合亦需同步涵盖 `single_device` 模式下的 `local_peer_services`。
