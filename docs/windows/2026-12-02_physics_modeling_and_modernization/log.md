# 物理性能层重构、Host 粗化、全仓现代化与大范围实证 — 实施日志

## 2026-12-02 — 开窗：基线复核、工程治理底座落地、旧窗口归档与直球五阶段定稿

**范围：** 从封存分支 `refactor/clean-architecture`（`38a8606`）回滚至干净基线 `4bd4bca`，完成能力边界摸底、工程治理底座建设、历史窗口归档，并基于真实物理探索与解耦架构思维敲定新窗口五阶段规划。

**改动：**
- **工程底座与语言基线**：建立 39 行高层工程宪法 [AGENTS.md](../../../AGENTS.md)；将 5 个核心 skill（`modern-cpp`、`python-dev`、`codebase-design`、`systematic-debugging`、`ponytail`）内化重构至 [`.agents/skills/`](../../../.agents/skills)；统一全仓 Python 基线至 `3.11`（更新 [pyproject.toml](../../../pyproject.toml)、[docker/images/sglang/pyproject.toml](../../../docker/images/sglang/pyproject.toml) 并修复 2 处 `datetime.UTC`）。
- **窗口归档与新窗建档**：关闭此前未显式关窗的 `2026-11-27_multi_config_prediction_validation` 与 `2026-11-29_performance_and_cost_optimization`，将全部 9 个历史窗口迁入 `docs/windows/archive/`；按“先真机物理摸底 → 一步建成解耦性能层 → 合并 Host 粗化与探针改造 → 全仓全面现代化瘦身与批量补采 → 大范围实证”的直球路线重构新窗口纲领与 5 份独立 Phase 详细文档。

**验证：**
- `prologue-modeling:ubuntu24.04` Release 编译 `4bd4bca`：`52/52` 步 0 错误 0 警告；`ruff check --no-cache src example`（`py311`）通过。
- 基线摸底确认：`4bd4bca` 在域内短流热跑稳定，但因宿主异步发射碎片、性能层绑死模板与高维边界盒，降并发/长序列/Azure 32-req 全部止步于 `cost_gap`（模板本身均命中）。

**结论与限制：** 底座与五阶段详细指导文档就绪，尚未切新分支提交。下一步切新开发分支提交底座，正式启动 Phase 1 的 Ascend 910B 物理规律摸底。

## 2026-12-02 — 确立 Swarm 多 Agent 协作规程与全仓 100% 七阶段代码闭包划分

**范围：** 升级 `docs/windows/2026-12-02_physics_modeling_and_modernization/` 为 7 阶段全仓代码闭包矩阵，并构建 Swarm 协作规程与执行子目录。

**改动：**
- 新增 [swarm-workflow.md](swarm-workflow.md)，锁定 `gemini-4-neon-xhigh`（长期权威 `coordinator` + 规划起草 + 防乱完善把关）与 `gpt-6.2-sol xhigh`（计划完善 + 实现 + 独立审查 + 审查文档复核）的七步闭环与短命零残留纪律；
- 将中间重构切分为 **Phase 2–6 五个互不重叠的逻辑代码闭包**（合集覆盖全仓 `src/` + `example/` 共 **341/341 文件、0 遗漏**），每个闭包同时承载业务能力演进与全闭包现代化、瘦身及彻底去防御清理，并配齐 `phase1/` ~ `phase7/`（`plan.md` + `reviews/`）。

**验证：** 通过脚本核验 5 个代码闭包对全仓 341 份源码 100% 无重叠全覆盖；校验窗口内全部相对链接有效。

**结论与限制：** 多 Agent 工作流与全仓闭包计划就绪，待提交后由 `/swarm` 启动 Phase 1。

## 2026-12-03 — Phase 1 收官（PASS）：Ascend 910B 物理规律摸底与真实标尺建立

**范围：** 执行 [phase1/plan.md](phase1/plan.md) 全量真机摸底与无插桩参考基线建立（主仓源码闭包零改动，原始实验产物与一次性脚本全部落于 `.gitignore` 忽略的 `data/physics-probing/phase1/`），并同步升级 [swarm-workflow.md](swarm-workflow.md) 为“Gemini 主导 Plan/Review 定稿 + GPT 独立建议稿（吸收后即删）+ GPT 实施 + 阶段 `commit + push` + Top-Down First 与极简防线”协议。

**核心实证与交接结论（详见 [phase1/report.md](phase1/report.md)）：**
- **L2 驱逐与队列防失真**：实测 Ascend 910B3 有效 L2 驱逐下界并确立统一 `k=1` + `compute_lead` + `verify_queue` + `512 MiB` 驱逐协议；`r2-d2d` 在 64 MiB 热/冷对照实证 `28–30 µs`（L2 命中）vs `109–112 µs`（真实 HBM `1201–1255 GB/s`，拟合 `1232–1271 GB/s`，留出 `<1.9%`），消除 3× 虚高带宽幻觉；满机 8 卡 30 s 混合重负载活动窗采样均稳定在 `1800 MHz`，同卡 GEMM 偏移 `-1.52%..+0.98%`（FA3 含同步宿主偏移 `+0.11%..+11.84%`）。
- **九类原语物理画像与三档共享域边界**：
  - **Tier 1（全硬件共享候选）**：Dense GEMM / LM Head（同 `(N, K)` 88 对实测比 `1.0000`，原生 `torch.matmul / F.linear` 21 对中位比 `1.0020`，Mistral TP2 留出中位 `3.03%`，但小权重 MoE-TP4 越界误差 `42.47%` 须显式标外推）、Norm/SwiGLU/RoPE（受 `epsilon`/布局与 `M` 融合交叉约束）、冷组 D2D（`1232–1271 GB/s`）；
  - **Tier 2（同拓扑/NUMA 共享）**：HCCL `AllReduce`/`AllGather`/`ReduceScatter` 与 P2P（同/跨 NUMA 与载荷分段分列）、EP `all_to_all_single`（对端峰值主导）、H2D/D2H（`pageable` 远端跨 NUMA D2H 慢 `31–33%`）；
  - **Tier 3（本配置独享 / 条件包络）**：MoE Grouped GEMM（42 对真实偏斜尾部慢至 `+28.70%`）、Paged Attention（实证 FA3 API 含同步宿主包络：Extend `~16.2 ms` CPU 地板、Decode `~430 µs` 同步地板，Decode 对账拆列非 FA3 设备 `11.09–12.22 ms` / FA3 API `14.02–16.39 ms` / 残差 `52.10–74.61 ms`；CANN Extend 2D 在 `page_size=128` 等价通过、`page_size=16` 全零失败显式留缺口）、Embedding（`tp_local` 尾 shard 受 `masked_fill_` 影响，与词表规模独立系数不可辨识）、Host（完成受控 Prefill/Decode `run_batch`、纯 Host 子 scope 与 `host-long` 发射/队列碎片 `median/IQR/p95` 分布与驱动轴辨识）。
- **无插桩真机参考标尺与模板预检**：完成 8 场景 × 3 重复 = **24/24** 次正式 `--latency-only` 无重型探针参考（73,413 output tokens，`specialization_loads == []`）及 **35/35** 次隔离 CPU `given_work_ns=100000` 模板可达性预检（6 覆盖 / 9 模板缺口 / 20 Stage 4 失败）。

**审查闭环与验证：**
- Round 1（[review-r1.md](phase1/reviews/review-r1.md) → [review-audit-r1.md](phase1/reviews/review-audit-r1.md)）确认 8 项阻塞项（6 Confirmed Must Fix + 2 Missed Blockers）裁决 `REDO`，确认 24/24 参考与 35/35 预检完好无需重跑；
- Round 2 经定向 NPU 补采与全链路离线重算后，由 `p1-review-gemini-r2` → `p1-review-suggest-gpt-r2` → `p1-rev-merge-gemini-r2`（合入 4 项全量 + 1 项部分建议并删除临时建议稿）在隔离 `prologue-modeling:ubuntu24.04`（`runc --network none`）内重放 10/10 派生 JSON 与 `report.py` 逐字节一致，8/8 阻塞项全部 CLOSED，定稿 [review-r2.md](phase1/reviews/review-r2.md) 裁决 **PASS**（0 Must Fix，5 非阻塞建议供 Phase 2/3 参考）。

**结论与交接：** Phase 1 正式收官，显式提交并推送 `physics-modeling-and-modernization`，立即转入第一重心 **Phase 2（解耦式物理性能层闭包）**。

## 2026-12-03 — Phase 2 收官（PASS）：Closure A 解耦式物理性能层与全仓现代工程样板落地

**范围：** 完成第一重心 **Phase 2（Closure A：`src/shared/` + `src/engine/core/performance/` + `src/python/prologue/host/performance/`）** 及最小外部构建/调用方接缝适配（详见 [phase2/plan.md](phase2/plan.md)）。

**核心改动与工程质量：**
- **单一事实源与三档共享域**：以 [src/shared/performance_catalog.json](../../../src/shared/performance_catalog.json)（18 类基于 Phase 1 实证的抽象原语，含 `kv_cache_write` 按 `phase` 分区、Tier 1 `hardware_global` / Tier 2 `topology_link` / Tier 3 `config_private`、4 种闭式模型 `constant`/`affine`/`piecewise_affine`/`bounded_curve`）与 [src/shared/generate_catalog_header.py](../../../src/shared/generate_catalog_header.py) 编译期生成 `constexpr` C++23 `catalog.hpp`，彻底删除 `cost_families.json` 与 `families.hpp.in`。
- **C++23 纯核零 JSON 与极简防线**：重塑 `src/engine/core/performance/{service_model,work_features,work_costs}.{hpp,cpp}` 为值语义 `std::variant`+`std::visit`+`std::expected` 纯核（`-ffp-contract=off`，4 核心头直接与传递零 `nlohmann/json`，`ExternalSite = (identity, WorkKind)` 强类型查表，支持 `WorkDescriptor` 单步/同流串行组合、严格/受控透明外推与 `ExtrapolationLedger`），JSON 解码收敛至薄外壳 `performance_io.{hpp,cpp}`，补齐根 `CMakeLists.txt` `enable_testing()` 与 `tests.cpp` 单元测试。
- **Python 3.11 纯标准库内核与结构瘦身**：删除 `backends.py`/`models.py`/`registry.py` 及 `validate_binding` 等百余行冗余防御，收敛为 `catalog.py`（导入期零磁盘 I/O，安装态 `load_catalog()` 可用）+ `solver.py`（相对加权精确 NNLS、全跨度分层坐标交叉验证、噪声地板约束 `bounded_curve`）+ `fitting.py`（外部入库边界防空轴 `axis_free`）+ `requirements.py`，同步对接 `prologue cost fit --shared / --primitive-samples`、`library publish --from-release` 与 `serve`/`serve-batch` 外推策略。

**验证与审查闭环：**
- 经过 3 轮跨模型严格审查（[review-r1.md](phase2/reviews/review-r1.md) 9 项 Must Fix 闭环 → [review-r2.md](phase2/reviews/review-r2.md) 2 项定点闭环 → [review-r3.md](phase2/reviews/review-r3.md) 裁决 **PASS**，0 Must Fix，所有临时 `*.gpt-suggestions.md` 已核验后清除）；
- 隔离容器（`prologue-modeling:ubuntu24.04`，`--runtime runc --network none`）全量实测通过：GCC 13.3 Release 与 Debug+ASan/UBSan 0 错误 0 警告、`ctest` 通过、4 核心头 0 `nlohmann` 包含、`ruff check` 零告警、Python 3.11.15 / 3.12.3 导入期 0 非 `.py/.pyc` 打开、独立 `pip install --target` 正常；
- 跨语言逐纳秒一致性：`5,695` 条查询中 `2,566` 条成功求值（`2,351 covered` + `215 extrapolated`，覆盖 `57/73` 模型）`0 ns` 偏差，`3,129` 条缺口一致；`kv_cache_write` 按 `phase` 拆分后 Decode 留出中位 `13.14%`（Controlled `11.79%`）、Extend `12.16%`（彻底消除 `-73.6%..-84.2%` 低估），`64 KiB` 空带诚实拒覆盖；真实 `qwen8-tp2` 观察图实证两 rank 共享命中 Tier 2 `model_ref=15,19`（各 `888` 次）；13/13 `PredictionSeal` 密码学校验通过，`long-decode-c1` 完整自主回放相对无插桩 910B3 参考 `median_tpot_ms -0.15%`、`tps +0.38%`、`p95_ttft_ms +4.20%`（并透明披露 `9.0857×` 最大外推倍率），5 场多并发回放诚实停于设备 `VocabParallelEmbedding` `interval=67` 交接给 Phase 5。

**结论与交接：** Phase 2（Closure A）正式收官，显式提交并推送 `physics-modeling-and-modernization`，立即转入第一重心下半程 **Phase 3（Closure B：图粗化、探针与硬件平台底层闭包）**。

## 2026-12-03 — Phase 3 收官（PASS）：Closure B 因果保真 Host 粗化、探针硬化与双模平台底层落地

**范围：** 完成第一重心下半程 **Phase 3（Closure B：`src/engine/core/graph/` + `src/probes/` + `src/python/prologue/integrations/{platforms,runtimes}/`）** 及最小外部调用/Docker 同步（详见 [phase3/plan.md](phase3/plan.md)）。

**核心改动与工程质量：**
- **因果保真两级 Host 异步发射粗化与 `core/graph/` 零 JSON 化**：新增 `coarsen.{hpp,cpp}` 与 `graph_io.{hpp,cpp}`、`tests.cpp`，7 个 `core/graph/` 领域头对 `nlohmann/json.hpp` 传递包含归零；落地两级 `control -> submission -> stream` 发射突发折叠、受本 action 控制链包夹的跨线程等待局部化、基于 `ThreadVisibility` + `release_limit` 的结构化跨 invocation 观察者判定、`ProjectionEvidence::work_bursts` 有效活性时长守恒，并同步切断 `work_features.cpp` 中 `WorkKind::Host` 对设备 KV 读特征的继承。
- **探针并发硬化与双模低畸变采集**：新增 `src/probes/ascend/fd.hpp` 与并发单测，落地 `runtime_timing.cpp` 同一代际无锁 `session_epoch` + `seq_cst` Dekker 协议、`native_calls.cpp` ARM64 `release/acquire` 双重发布链与冷启动 `halSqCqAllocate` 发现、`thread_activity.cpp` `poll()` 修复与 `gloo_timing.cpp` C-ABI 硬化；Python 侧合并删除 5 个冗余旧文件，抽离纯核分段仿射 `ascend/clock.py`，在 `trace_store.py` 单边界完成 SDK/驱动 wire 强类型解码，落地 `--performance-timing` 独立 NPU-only `Level0` 轻量采集通道。

**验证与审查闭环：**
- 经过 3 轮跨模型严格审查（[review-r1.md](phase3/reviews/review-r1.md) 4 项 Must Fix → [review-r2.md](phase3/reviews/review-r2.md) 2 项定点收口 → [review-r3.md](phase3/reviews/review-r3.md) 一致裁决 **PASS**，0 Must Fix，全部临时 `*.gpt-suggestions.md` 已核验后清除）；
- **Layer 1**：GCC 13.3 Release 与 Debug ASan/UBSan 0 警告且 CTest 2/2 全绿、7 领域头 0 `nlohmann` 命中、GCC 11.4 探针编译 0 警告且默认 `LD_PRELOAD` 下 CTest 2/2 全绿、探针 TSan（0 race）与 ASan/UBSan（0 leak/UB）2/2 通过、`ruff check` 零告警、Python 3.11/3.12 与 `control` 无 `torch_npu` 隔离导入/单测全通；
- **Layer 2**：7 组真实多拓扑重新投影 SHA-256 逐字节一致，Host 压缩 `0.6520×–0.8193×`、Edges 压缩 `0.8701×–0.9762×`（零净膨胀），action 与 whole-graph 双口径 7/7 通过（`2,459/2,459` 等待前沿、`13,456/13,456` 命令接受序），`2,338` 跨 dequeue burst / `4,954` 空隙剔除 `0 ns` 偏差，24 组长窗漂移（线性 `0 ns`、非线性最坏 `834 ns` vs 双端点 `7.5 ms`）与 7 拓扑 `NativeEffectEvidence` 命名流/信号等待分支全过；
- **Layer 3（Ascend 910B3 同镜像长窗 4 模式实测）**：2,048 output tokens 中位 E2E 依次为无插桩基线 `35.919 s`、全量 Structural `262.580 s`（`3.56 GB`）、轻量 `--performance-timing` `38.518 s`（`+7.24%`，较全量降 `85.3%`、落盘降 `87.4%`、0 JSONL，导出 `253,077` kernel + `38,036` HCCL）、`host-timing` `44.967 s`；长流 `extended` rank 0 Host 压缩至 `0.7473×`、Edges 降至 `0.9641×`（`-93,178` 边），跨 dequeue exact 配对短窗 `9,799/9,799`、长窗 `78,411/78,414`。

**结论与交接：** Phase 3（Closure B）正式收官，显式提交并推送 `physics-modeling-and-modernization`，第一重心（Phase 2–3）圆满落地，立即转入 **Phase 4（Closure C：C++23 仿真引擎全核心收口闭包）**。

## 2026-12-03 — Phase 4 收官（PASS）：Closure C C++23 仿真引擎全核心收口、零 JSON 纯核与单轨迹缺口扫描落地

**范围：** 完成 **Phase 4（Closure C：`src/engine/core/{contracts,templates,serving}/` + `src/engine/{adapters,tools}/` + `CMakeLists.txt`）** 及明确登记的 Phase 2/3 C++ 过渡缝收口（详见 [phase4/plan.md](phase4/plan.md)）。

**核心改动与工程质量：**
- **全核心与全适配器零 JSON 闭环及热路径优化**：删除 10 份薄包装/旧实现文件（`adapters/registry.{hpp,cpp}`、`adapters/sglang/templates.{hpp,cpp}`、`core/contracts/{context_values.hpp,serving.cpp}`、`core/templates/{bindings,interface}.cpp`、`core/serving/{execution,resources}/observer.hpp`），新增薄边缘 `*_io.{hpp,cpp}` 与核心单测，实现 `src/engine/core/` 与 `src/engine/adapters/` 全部 **74/74** 非 I/O 文件预处理零 `nlohmann/json` 命中；`serving_io.cpp` 直接以 `yyjson` 单次解码热路径 `"action"` 帧并保留原始 `invocation_condition` 供缺口输出，消除正常热路径 `nlohmann::json::dump()`。
- **校验所有权统一、错误语义三分与单轨迹 `--collect-gaps`**：抽离共享单源 `validate_schedule`（`core/graph/{dependency_order.hpp,graph.cpp}`），将无环、串行链与 `row_call` 因果校验收归模板加载与候选组合静态阶段，使 `InstantiationMode::Runtime` 热路径免除重复 `CoarseGraph::validate()` 而保留 `InstantiationMode::Full` 完整校验；落地 donor 绑定 `ScopeCostSpec`、`BoundaryCondition::derived_window` 逻辑边界分离、全链 `std::expected` 业务缺口返回、先查重后分配的 `--collect-gaps` 扫描、POSIX `UniqueFd`/`MSG_NOSIGNAL`/`EINTR` 帧传输与 `serve-batch` 单次 `reset` 握手；统一根 `CMakeLists.txt` 探针与 sanitizer 测试矩阵。

**验证与审查闭环：**
- 经过 3 轮跨模型严格审查（[review-r1.md](phase4/reviews/review-r1.md) 6 项 Must Fix → [review-r2.md](phase4/reviews/review-r2.md) 3 项真实回归/校验定点闭环 → [review-r3.md](phase4/reviews/review-r3.md) 经反钻牛角尖守门定稿 **PASS**，0 Must Fix，所有临时 `*.gpt-suggestions.md` 均已核验后删除）；
- **Layer 1**：74/74 文件 `g++ -std=c++23 -E -H` 零 `nlohmann` 命中；Release（5/5）、ASan/UBSan CPU（5/5）与 CANN SDK（6/6）、TSan（2/2）、GCC 11.4 独立探针（3/3 构型零编译告警 + 默认 `LD_PRELOAD` 2/2 CTest）、`clang-format 18.1.3`（86/86）与 `ruff` 全绿；
- **Layer 2**：Phase 2 5,695 点物理等价性（`2,566/2,566` 0 ns + `3,129` 缺口一致 + `7/7` 契约）、7 拓扑 + PD `receiver.json` 归档样本 + 16 子命令对照、`residual`（8/8）/`primitive`（4/4）/`external`（3/3）展开重查、实时 1,102 动作 `verify structure`（`full_node_coverage=True`, `unconsumed=0`）与实时 512-token `long-decode-c1` 0-gap（`completed_ns=52,369,057,121` 相对 `0b441f0` 0 ns 偏差，中位墙钟 `-8.6%`、user CPU `-31.1%`）全绿。

**结论与交接：** Phase 4（Closure C）正式收官，显式提交并推送 `physics-modeling-and-modernization`，立即转入 **Phase 5（Closure D：Python 公共底座与 SGLang 框架适配闭包）**。

## 2026-12-03 — 中期复盘：确立四层审查宪法并重建全仓 `src/` 后续闭包矩阵（Phase 5 → 6 → 7A → 7B → 8）

**背景与复盘：** Phase 4 封版（`54b2658`）后对全仓体量与防御代码密度复盘发现，`src/` + `example/` 净增 `+8,618` 行且 `src/engine/` 非测试 `throw` 反增至 `551`，根因在于旧审查规程缺少正向优先级，默认退化为“网络安全审计式”找畸形边界反例与保历史负例兼容；同时旧 Phase 5（17.6k 行）与 Phase 6（20.0k 行）单块过大。

**改动：**
- **升级 [swarm-workflow.md](swarm-workflow.md) §4 为四层评判宪法**：① 顶层架构与物理/业务主线正确性 → ② 高门槛功能/支线/接口删减（坚决零历史兼容）→ ③ 底层代码精简度与清除防御噪音（残留冗余防御/样板膨胀列为反向硬阻塞）→ ④ 现代 C++23 / Python 3.11 设计美感与充足段落空行可读性；严禁把规划与审查异化为安全审计。
- **重划全 `src/` 后续闭包并同步 [outline.md](outline.md)、[status.md](status.md) 与 `phases/`**：按无双轨依赖序重建为 **Phase 5（`verification/` + `example/` 清场重建）→ Phase 6（C++ 引擎/探针/共享层全量瘦身与 18 原语接缝）→ Phase 7A（Python 底座/平台/运行时与 SGLang 控制面重建）→ Phase 7B（SGLang 观察层 18 原语直出与采集配方重建）→ Phase 8（Host 编排、`--collect-gaps` 批量三档补采闭环、`host/performance/` 润色与 `docs/design/` 同步）**，大范围实证顺延为 **Phase 9**（停止屏障设于 Phase 8 PASS 之后）。
- **保持独立规划纪律**：回滚按旧规程起草的 `phase5/plan.md` 初稿，后续每个 Phase 的详细 `plan.md` 均由短命规划 Agent 基于实时代码树独立起草。

## 2026-12-03 — Phase 5 收官（PASS，首轮收敛）：验证层与公开示例四层清场重建

**范围：** 完成按四层宪法与双独立 Gemini 规划/审查协议推进的 **Phase 5（`src/python/prologue/verification/` + `example/` + `src/python/prologue/host/cli/commands/verify.py`）**，零越界修改（详见 [phase5/plan.md](phase5/plan.md) 与 [phase5/reviews/review-r1.md](phase5/reviews/review-r1.md)）。

**核心改动与四层瘦身总账：**
- **体量腰斩再腰斩**：全闭包从 **66 生产文件 / 15,678 行**收口为扁平深模块化的 **12 生产文件 / 1,949 行**（含 `verification/tests.py` 共 13 文件 / 2,117 行，生产代码净减 **-87.6%**）；生产 `raise` 从 **434 → 22**（**-94.9%**），`isinstance(` 从 **60 → 2**（**-96.7%**），`type(...) is` 从 **49 → 0**（**-100%**）。
- **整块清场与双主线重塑**：彻底删除 `verification/fixed/`（8 文件 / 2,418 行）、全部兄弟猜忌自审与影子模拟器、`scipy`/`sympy` LP 求解器（替换为 34 行纯标准库 O(V+E) 两遍拓扑钳位 `realize_clocks()`）、6 份历史 `example/` 实验脚手架以及 5 个废弃 `verify` 子命令；收敛为单阶段 `verify structure`（含 `--compare-only`）与 `verify autonomous`（含 `--sealed-prediction`、v2 `costs.json` 训练隔离及外推透传摘要），静态导入彻底切断对 `platforms/ascend/reference/`、`sglang/acquisition/reference.py` 与 `integrations/bindings.py` 的依赖，为 Phase 6 与 Phase 7A/7B 扫清全部上层羁绊。

**验证与审查闭环：**
- 双独立 Gemini 规划（`p5-plan-a` || `p5-plan-b` → `p5-plan-merge`）→ GPT 实施 → 双独立 Gemini 审查（`p5-rev-a-r1` || `p5-rev-b-r1` → `p5-rev-merge-r1`）**首轮即一致裁决 PASS**（0 Must Fix，全部临时 `.a.md`/`.b.md` 草稿均已删除）；
- 隔离容器（`--runtime runc --network none`）独立复核全部 5 项门禁全绿：`ruff check`（`py311`）0 告警、Python 3.11 / 3.12 兼容导入与 `verification/tests.py` 全通、离线与实时 Release C++ 引擎 TP2/PD/PP3 `verify structure` 全 `structure_matched`、Phase 1/2 封印与在线 `verify autonomous` 复核一致。

**结论与交接：** Phase 5 显式提交并推送 `physics-modeling-and-modernization`，立即转入 **Phase 6（C++ 引擎、探针与共享层全量瘦身与现代提纯）**。

## 2026-12-03 — Phase 6 收官（PASS，两轮收敛）：C++ 引擎、探针与共享层四层瘦身提纯与 18 原语接缝落地

**范围：** 完成 **Phase 6（`src/engine/` + `src/probes/` + `src/shared/` + 根 `CMakeLists.txt`）** 及 3 处已登记的极薄 Python 同步点（`communications.py`、`profiling.py`、`deployment.py`，详见 [phase6/plan.md](phase6/plan.md) 与 [phase6/reviews/review-r2.md](phase6/reviews/review-r2.md)）。

**核心改动与四层瘦身总账：**
- **高门槛整块删减与依赖卸负**：删除 15 份冗余/碎小文件（`123 → 108`），删除独立二进制 `prologue_local_graphs`、6 条零调用/旧轨 CLI 子命令（`16 → 10`）、**`OpenSSL::Crypto` 外部依赖**与启动三遍自检自哈希、`ObservedBranch`/`alternatives`、`ResourceObserver` 与 4 个死 Trace 回调、`host_tails`/`ResourceTail`、单实现 `ServingControl`、`core/templates/validation.cpp`，以及探针中仅服务旧 `fixed` 轨道的 `eventfd_*`/`aclrtCreateEvent*`/`thread_activity` 内核 tracepoint 管线；完整保留支撑 `--local-shards` 单卡模拟的 `libprologue_ascend_weights.so` 与 `libprologue_gloo.so`。
- **18 原语结构化接缝与去框架泄漏**：消除核心层对 `NpuCommunicator` 的硬编码依赖（生产者统一发 `"hccl"` + `CollectiveBackend` 枚举）；打通 `NativeSpan::primitives` → `CoarseProjection` → `coarsen` → `templates` → `work_features.cpp` 三级 `describe_work()` 与原生 `p2p_transfer`（含 `parse_primitive_id`、`PrimitiveStepSpec` 与 `Overloaded`）。
- **去防御瘦身与 C++23 视觉可读性**：生产 `throw` 从 **563 → 170**（**-69.8%**，引擎 `551 → 166`），生产代码净减 **2,943 行**（`src/probes/` `1,971 → 1,550L`），真拆解 `coarsen.cpp::find_bursts`/`dependencies.cpp::insert`/`timeline.cpp::insert` 三大单体函数，最大连续非空行从 **101 → 34**（0 双空行、0 畸形空行、`.clang-format` 零改动），探针 CMake 统一升级至 C++23 并补齐 `runtime_timing_test` `LD_PRELOAD=` 清理。

**验证与审查闭环：**
- 双独立 Gemini 规划（`p6-plan-a` || `p6-plan-b` → `p6-plan-merge`）→ GPT R1 实施 → R1 双审仲裁（4 项 Must Fix 并拒绝指标绑架式 LOC 压榨）→ GPT R2 实施 → R2 双独立 Gemini 审查与仲裁（[review-r2.md](phase6/reviews/review-r2.md)）一致裁决 **PASS**（0 Must Fix，全部临时 `.a.md`/`.b.md` 已清除）；
- 隔离容器（`--runtime runc --network none`）全量实测全绿：GCC 13.3 Release/ASan+UBSan/TSan 5/5 CTest、GCC 11.4 探针 Release/ASan+UBSan/TSan 2/2 CTest、33/33 核心头零 `nlohmann`、`clang-format` 与 `ruff` 零告警、Phase 2 8 组 5,695 点 0 ns 等价、`action-layouts` 214 scopes 与 Python `prologue.verification.tests` 8/8 全通。

**结论与交接：** Phase 6 显式提交并推送 `physics-modeling-and-modernization`，立即转入 **Phase 7A（Python 公共底座、平台/运行时底层与 SGLang 控制面重建）**。

## 2026-12-03 — Phase 7A 收官（PASS，两轮收敛）：Python 公共底座、平台底层与 SGLang 控制面重建

**范围：** 完成 **Phase 7A（`common/` + `workers/` + `integrations/{__init__,bindings,platforms,runtimes}` + `sglang/{__init__,abi,shared,control}` + `docker/images/control/Dockerfile`）** 及登记的最小静态导入/Dockerfile 同步（详见 [phase7a/plan.md](phase7a/plan.md) 与 [phase7a/reviews/review-r2.md](phase7a/reviews/review-r2.md)）。

**核心改动与四层瘦身总账：**
- **拆除全部 7 层单实现动态路由与三镜像严格隔离**：删除 `integrations/bindings.py`、`common/{components,interfaces,control_peer,observation}.py`、`workers/registry.py`、`sglang/abi/registry.py` + `abi/profiles/`、`platforms/ascend/backend.py` 及 `--platform-domain`/`PROLOGUE_PLATFORM_DOMAIN`，建立严格单向静态依赖（`common/` → 纯 stdlib `platforms/ascend/spec.py` + `sglang/abi/` → `runtimes/pytorch/` + `platforms/ascend/` → `sglang/{shared,control}` → `workers/`）；`docker/images/control/Dockerfile` 精确收口至 **36 个 `.py`（24 实质模块）**，彻底排除 `common/{io,cost,capture,timing}`、`sglang/shared/lowering.py` 与全部 Ascend/捕获模块，实现零 `torch_npu` 泄漏；完整保留 `--local-shards` 全链钩子、`--host-timing`/`--performance-timing` 与 3 条已发布模板 `implementation` 标识字符串。
- **高门槛整块删减与合深压平**：删除无主 `platforms/ascend/reference/`（1,431 行 / 88 处 `.require(`）、`--service-reference` 与 `EVENT_WAITS`/`RawTraceIndex`/`native_effects`/`repeated_host_waits` 死链、`TensorCopySamples`/`--local-copy`/`LocalCopies`、手写 `sdk_trace_array`；压平 `sglang/abi/`（`6→2` 实质模块，`160/160` 符号逐字一致）、`sglang/shared/`（拆出非控制 `lowering.py`、合并 `layouts.py`/`transport.py`）与 `sglang/control/`（合并 `ControlPeer`+`CpuDeclarations` 至 `entry.py`、`pipeline.py`、`flow.py`），并修复 `AscendTransportProfile` 读取打包格式 `trace.json`。
- **量化总账与 Python 3.11 现代品质**：全闭包 `75 → 62` 文件，`15,018 → 12,530` LOC（净减 `2,488` 行），`raise` **`324 → 134`（`-58.6%`）**、`.require(` **`88 → 0`**、`isinstance` **`62 → 21`（`-66.1%`）**、`type() is` **`21 → 0`**、`from __future__` **`19 → 0`**、最大连续非空行 **`162 → 27`**、**`807/807` 函数 100% 精准 Python 3.11 类型标注**。

**验证与审查闭环：**
- 双独立 Gemini 规划（`p7a-plan-a` || `p7a-plan-b` → `p7a-plan-merge`）→ GPT R1 实施 → R1 双审仲裁（4 项外科手术 Must Fix，驳回人工纸面行数/raise 指标绑架）→ GPT R2 实施 → R2 双独立 Gemini 审查与仲裁（[review-r2.md](phase7a/reviews/review-r2.md)）一致裁决 **PASS**（0 Must Fix，全部临时 `.a.md`/`.b.md` 草稿已清除）；
- 隔离容器（`--runtime runc --network none`）5 道门禁全绿：离线重建 `prologue-control`（Py 3.11.15）与三镜像隔离导入、`ruff check`（`py311`）0 告警、`compileall` 全通、`prologue.verification.tests` 8/8、Phase 3 真实数据离线回归 4/4、实时 CPU 控制面 `serve`（0 ns 回归 `52,369,057,121 ns`）与常驻 `--batch` 双轮会话全通。

**结论与暂停屏障：** Phase 7A 显式提交并推送 `physics-modeling-and-modernization`。按用户指示在 Phase 7A 结束后暂停汇报，待放行后再启动 **Phase 7B**。

## 2026-12-03 — 路线增补：插入 Phase 9 全仓库串行独立代码质量优化（≥3 轮，Impl=`gemini-4-carbon-high`）

**改动：** 按用户指示在 Phase 8 与大范围实验验证之间插入 **Phase 9（[phase-9-repo-quality-polish.md](phases/phase-9-repo-quality-polish.md)）**，原大范围实证顺延为 Phase 10（后拆分为 Phase 10–14）；同步更新 [outline.md](outline.md)、[status.md](status.md)、[swarm-workflow.md](swarm-workflow.md) 与 `phase9/iter-{1,2,3}/`、`phase10/` 执行目录。Phase 9 严格执行至少 3 轮串行独立的全局代码质量优化，作为 Phase 5–8 重构的收尾总结，沿用双独立 `gemini-4-neon-xhigh` + 仲裁的 Plan/Review 架构，**Step 3 实现改由 `gemini-4-carbon-high` 执行**（不使用 GPT）。当前仍保持暂停于 Phase 7B 之前，等待用户放行。

## 2026-12-04 — Phase 7B 收官（PASS，三轮收敛）：SGLang 观察层 18 原语直出、采集配方重建与统一测试根治理确立

**范围：** 完成 **Phase 7B（`sglang/{observation,acquisition}` + `docker/images/sglang/`）**、已登记跨闭包薄接缝（`common/catalog.py`、`platforms/ascend/analysis/{commands,queue_dependencies,spans}.py`、`platforms/ascend/runtime/profiling.py`、`src/engine/core/{graph/projection,performance/{work_features,tests}}.cpp` 等），并同步立规确立统一根 `tests/` 测试治理准则（[AGENTS.md](../../../AGENTS.md) §2、[swarm-workflow.md](swarm-workflow.md) §4、[phase-9-repo-quality-polish.md](phases/phase-9-repo-quality-polish.md)）（详见 [phase7b/plan.md](phase7b/plan.md) 与 [phase7b/reviews/review-r3.md](phase7b/reviews/review-r3.md)）。

**核心改动与四层瘦身总账：**
- **18 原语单一事实源与端到端直出打通**：抽离零外部依赖的 [src/python/prologue/common/catalog.py](../../../src/python/prologue/common/catalog.py) 供 `observation/` 与 `host/performance/` 共享 18 原语目录；打通 `observation/{primitives,model,call_ports,communications,pipeline,experts}.py` → `platforms/ascend/analysis/{spans,queue_dependencies}.py` → `src/engine/core/{graph/projection,performance/work_features}.cpp` 18 原语直出与计费；修复 `spans.py` + `projection.cpp` 使 FA3 `paged_attention` 在 910B3 真机捕获中 100% 留存与计价（`108/108` per rank、`216/216` total），并在 `call_ports.py` 按 `scope["role"]` 隔离 MoE 非专家层回退行符号绑定。
- **高门槛整块删减与扁平化深模块**：`observation/`（28 → **19**）与 `acquisition/`（17 → **10**）收敛为 **29 个扁平 `.py` 模块 / 0 生产子目录**，彻底删除 `observation/probes/`、`acquisition/recipes/`、`reference.py`、`readback.py`、`host_timing.py`、`kv_evidence.py`、`tensor_transfers.py`、`--attention-sites`、`--batch-timing` 等旧单点探针与配方；新增 v2 原语定向微探针 `primitive_probes.py` / `primitive_recipes.py`（支持不等长 `paged_attention` 与 `MPOL_BIND` `pageable`+`same_numa`），保留 `--local-shards` 单卡结构捕获与 `--performance-timing` / `--latency-only` 零结构 hook 隔离；收口 `docker/images/sglang/Dockerfile`（29 条 `COPY` 源零缺口、独立 Py3.11 wheel 71 文件零 `prologue.host` 依赖）。
- **量化总账与统一根 `tests/` 治理**：`45 → 29` 文件（`0` 子目录），`raise` **`201 → 71`（`-64.7%`）**、`isinstance` **`42 → 24`（`-42.9%`）**、`type() is` **`7 → 0`**、`from __future__` **`14 → 0`**、`0/619` 未注解、最长函数 `60 LOC`、最大连续非空行 `25 行`；正式单测收敛至根目录 [tests/python/test_sglang_primitives.py](../../../tests/python/test_sglang_primitives.py)（`src/` 零新增临时测试脚本，历史 Phase 2–5 遗留单测将统一于 Phase 9 Iter 1 迁入根 `tests/`）。

**验证与审查闭环：**
- 双独立 Gemini 规划（`p7b-plan-a` || `p7b-plan-b` → `p7b-plan-merge`）→ GPT R1/R2/R3 实施与三轮双独立 Gemini 审查仲裁（[review-r1.md](phase7b/reviews/review-r1.md) 8 项 Must Fix 闭环 → [review-r2.md](phase7b/reviews/review-r2.md) 2 项离线定点收口 → [review-r3.md](phase7b/reviews/review-r3.md) 一致裁决 **PASS**，0 Must Fix，所有 `.a.md`/`.b.md` 草稿已核验清除）；
- 实机与双容器全量门禁全绿：Ascend 910B3 `--runtime ascend` 6 模式实机冒烟全通且 FA3 `216/216` 全留存计价；`ruff py311` / `ruff format` / `clang-format` / `git diff --check` / 全量 AST / GCC 13.3 Release + CTest（5/5） / Modeling Py3.12 18 原语 C++ round-trip（12 ok / 3 skip） / SGLang Py3.11 默认 `LD_PRELOAD` 单测（11 ok / 4 skip） / `prologue.verification.tests`（8/8） / Py3.11 独立 wheel 隔离安装验证全部通过。

**结论与交接：** Phase 7B 显式提交并推送 `physics-modeling-and-modernization`，立即连续推进 **Phase 8（宿主编排、批量 `--collect-gaps` 三档补采闭环、`host/performance/` 润色与 `docs/design/` 同步）**。

## 2026-12-04 — Phase 8 收官（PASS，两轮收敛）：宿主编排、批量三档补采闭环与全仓静态文档收口

**范围：** 完成全仓 `src/` 重建收官闭包 **Phase 8（`src/python/prologue/host/` 全量含 `host/performance/`、`__init__.py`/`__main__.py`、`docs/design/` 7 篇 + `README.md`）** 及 6 处登记跨闭包接缝（`pyproject.toml`、`sglang/acquisition/{bindings,sampling,local_recipes,primitive_recipes}.py`），新增统一根单测 [tests/python/test_host_orchestration.py](../../../tests/python/test_host_orchestration.py)（详见 [phase8/plan.md](phase8/plan.md) 与 [phase8/reviews/review-r2.md](phase8/reviews/review-r2.md)）。

**核心改动与四层瘦身总账：**
- **批量 `--collect-gaps` 与三档共享库补采全链闭环**：`host/workflow/{options,prediction,exploration}.py` 与 `host/cli.py` 完整贯通 C++23 `serve`/`serve-batch` 的 `--collect-gaps` / `--gap-fallback-ns`、外推控制与 `PredictionSession`；纯核 `host/performance/requirements.py` 保持零 I/O/框架耦合完成 `unpack_gap_report()` 与三档 `plan_tiered_gaps()`（`hardware_global` → `topology_link` → `config_private` + 残差，诚实隔离 `duration_overflow`/`missing_axis`）；`sglang/acquisition/primitive_recipes.py` 完成 15 类原语精确反演（`ep_alltoall` 单 rank 诚实抛 `EvidenceGap("unbound_primitive_geometry")`）；`host/libraries/{increment,release,store}.py` 实现 `"records"`/`"samples"`/structure 三分池化重拟合与 `.library.lock` + `.staging-<id>` + `before_commit(staged, identity)` + `current.json` 原子发布；统一 `--deployment --storage-bytes 0` 只读查库零落盘语义并完整保留 `--local-shards`。
- **高门槛删减、扁平收口与静态文档唯一事实源**：删除 `host/registry.py`、`host/cli/` 9 碎文件（压平为单模块 `host/cli.py` 5 域 12 命令，零 `configure=`）、`host/acquisition/{costs,adapters}.py`、`host/workflow/{targets,report}.py`、26 处 `local_core` 死双轨、`BinarySnapshot` / `.staging` / `.pending.json` 及刚落盘拉 Docker 自查仪式；全量同步 7 篇 `docs/design/*.md` 与 `README.md`（29 相对链接 0 断链 / 0 跨层 / 27 组禁用词 0 命中 / 与源码 100% 事实一致）。
- **量化总账与 Python 3.11 品质**：闭包 `45 → 32` 文件，`5,639 → 5,523` LOC，`raise` **`153 → 85`（`-44.4%`）**、`isinstance` **`18 → 4`**、`type()` 比较 **`4 → 0`**、未标注函数 **`217/311 → 0/278`（100% Py3.11 注解）**、MaxNB **`56 → 25`**、缩进双空行 `0`、`src/` 零新增测试脚本。

**验证与审查闭环：**
- 双独立 Gemini 规划（`p8-plan-a` || `p8-plan-b` → `p8-plan-merge`）→ GPT R1 实施 → R1 双审仲裁（代码/测试/Gate 1–4 一次全绿，仅 1 项文档事实 `MF-1`）→ GPT R2 外科手术修正 2 篇设计文档 → R2 双独立 Gemini 审查与仲裁（[review-r2.md](phase8/reviews/review-r2.md)）一致裁决 **PASS**（0 Must Fix，全部临时 `.a.md`/`.b.md` 草稿均已清除）；
- 隔离容器（`--runtime runc --network none`）Gate 1–5 全绿：`ruff py311` / `ruff format` / `git diff --check` / Py3.11 & Py3.12 `compileall` / Release C++23 60/60 + CTest 5/5 / 带真二进制 `tests/python` 25 tests OK / `prologue.verification.tests` 8/8 / 离线 wheel + 12 CLI 命令 / 真引擎 + Control 容器 5 场景离线 E2E / 8 篇静态文档全审全部通过。

**结论与交接：** Phase 8 显式提交并推送 `physics-modeling-and-modernization`，Phase 5–8 逐闭包重建全部收官；立即启动 **Phase 9（至少 3 轮串行独立全仓库代码质量优化与统一 `tests/` 改造，Impl=`gemini-4-carbon-high`）**。

## 2026-12-04 — Phase 9 Iteration 1 收官（PASS，首轮收敛）：统一根 `tests/` 治理、死符号/死依赖清零与跨闭包全局提纯

**范围：** 执行 **Phase 9 Iter 1（`iter-1`）** 全仓四层代码质量优化（基线 `131efd5`，Impl 改由原生 `gemini-4-carbon-high` 执行；详见 [phase9/iter-1/plan.md](phase9/iter-1/plan.md) 与 [phase9/iter-1/reviews/review-r1.md](phase9/iter-1/reviews/review-r1.md)）。

**核心改动与四层提纯总账：**
- **WP-1（统一根 `tests/` 迁移与纯生产 CMake 分层）**：将散落在 `src/` 下的全部 **8 份遗留测试**（`src/engine/core/*/tests.cpp`、`src/probes/ascend/tests/*`、`src/python/prologue/verification/tests.py`）迁入统一根 `tests/{engine,probes,python}/`，并清理空目录 `src/probes/ascend/tests/` 与 `src/python/prologue/integrations/platforms/ascend/abi/`，使 `src/` 100% 回归纯净生产源码；解耦 `CMakeLists.txt`、`src/engine/CMakeLists.txt` 与纯生产 `src/probes/ascend/CMakeLists.txt`，新增 `tests/engine/{CMakeLists.txt,test_support.hpp}` 与双模式 `tests/probes/CMakeLists.txt`（支持无 `nlohmann_json` 的 GCC 11.4 独立构建），探针单测补齐 RAII `TempDir` 与 `main()` `try/catch` 零泄漏，`test_sglang_primitives.py` 补齐无 `data/` 干净检出 `@skipUnless` 跳过，同步 [docs/design/development.md](../../../docs/design/development.md)。
- **WP-2（全仓死符号、过渡接缝与死依赖清零）**：删除 `ScopeInfo::admits_row_of`、3 条未用 C++ 标准头、`CostRequirements.reported_reasons`、`WorkerDomain.local_environment`、`HostCostSamples.external_work`、`NativeConfiguration.batch_capacity`、`ActionIdentity.group` 及未用 `contexts` 形参；统一 `verification/` 复用 `PredictionAdapter` 与 `JsonObject`；清理 `example/coarse_graph/run.py` 冲突 `--deployment` 转发（并明示于 `README.md`）及 `docker/images/modeling/Dockerfile` 死依赖 `libssl-dev`。
- **WP-3/4/5（6 项跨闭包真实缺陷闭环 + Python 3.11 静态精度 + 全仓呼吸感）**：修复少卡 `full` 部署单卡物理原语被误拦问题（提取 `is_physical_primitive` + `LocalCut`/`LocalRule` 卡数不足诚实抛 `EvidenceGap("missing_physical_workers")`）、`_norm()` 隐式 `head_dim` 回退、`increment.py` `primitive_sources` 并集、`host/cli.py` 前置缺参校验、`verification/structure.py` 截断 trace 分类、`commands.cpp::join_observation` 转 `std::unexpected`（引擎 `throw 166→165`）；全仓补齐 12 处类型精度、4 处 `AbstractContextManager[...]` 参数化、4 处重复导入合并与 `no_utf8 = 0`；清零全部 18 处块头后接代码空行，全仓 MaxNB 收口（生产 Python `43→27`、`src/shared 30→12`、`tests/python 59→28`、`tests/engine 26`、`tests/probes 25`）。

**验证与审查闭环：**
- 双独立 Gemini 规划（`p9-i1-plan-a` || `p9-i1-plan-b` → `p9-i1-plan-merge`）→ 原生 `gemini-4-carbon-high`（`p9-i1-impl-r1`）首轮实施 → 双独立 Gemini 审查与仲裁（[review-r1.md](phase9/iter-1/reviews/review-r1.md)）**首轮一致裁决 PASS**（0 Must Fix，全部临时 `.a.md`/`.b.md` 草稿均已清除）；
- 全仓 5 道隔离容器门禁 100% 全绿：`src/` 0 测试文件 / 0 空目录、98/98 C++ `clang-format`、`ruff py311` + `ruff format`、GCC 13.3 Release/ASan+UBSan/TSan `-Werror` 5/5 CTest、33/33 核心头零 JSON、`ldd` 0 `ssl`/`crypto`、GCC 11.4 探针纯生产 + 独立 `tests/probes` 3 构型 2/2 CTest 0 `/tmp` 泄漏、Py3.12 + Py3.11 全量 36/36 单测与无 `data/` 干净检出、wheel 0 测试文件、三镜像隔离与离线主线/文档链接全部通过。

**结论与交接：** Phase 9 Iter 1 显式提交并推送 `physics-modeling-and-modernization`，立即基于最新 `HEAD` 独立起盘 **Phase 9 Iter 2（`iter-2`）**。

## 2026-12-04 — Phase 9 Iteration 2 收官（PASS，首轮收敛）：跨语言词表单源闭环、接口收窄、C++23/探针提纯与全局呼吸感清零

**范围：** 在 Iter 1 已提交基线 `85f1884` 上独立起盘并完成 **Phase 9 Iter 2（`iter-2`）** 全仓四层深度代码质量优化（125 文件修改，`+820 / -1,011`，净 `-191` 行；Impl 仍由原生 `gemini-4-carbon-high` 执行；详见 [phase9/iter-2/plan.md](phase9/iter-2/plan.md) 与 [phase9/iter-2/reviews/review-r1.md](phase9/iter-2/reviews/review-r1.md)）。

**核心改动与四层提纯总账：**
- **WP-1（跨语言词表单源真相与公共契约收敛）**：升级 [src/shared/generate_catalog_header.py](../../../src/shared/generate_catalog_header.py) 全部生成 `std::array`（裸 C 数组归零）；删除 `host/performance/catalog.py` ~115 行零生产调用的重复求值器与死类（求值/外推彻底单源归属 C++ `service_model.cpp`，`solver.predict` 供单测 0 ns 校验）；为默认词表加载加 `@cache`；消除 `primitive_recipes.py` `_PAYLOAD_AXES` 副本与 `fitting.py` 3 处 `schema_version == 2` 魔数，并修复 `merge_fitted_costs` 保留历史 `primitive_sources`；在 `common/workload.py` 统一 `is_nonnegative_int64`、提炼 `AscendTrace.active_owner`（5 处复用）与 `trace_store._host_clock`，将 8 个非 control 模块 14 处标准文件 `json.loads` 统一改走 `read_json`。
- **WP-2/WP-3（全仓死符号清理、头文件收窄与 C++23/探针热路径提纯）**：删除 `CpuMessages::priming_`、`KvPool::request_capacity_`、6 处零引用 `NativeSymbols`、`contracts.py` 死重导出与 `platform_runtime()`、`NativeCalls.closing`、`LocalSchedulerBatch` 死参数 `phase`；私有化 5 个 `*_io.hpp` 共 16 个零外部调用辅助函数，清零 28 条未用标准头并纠偏 18+1 个文件 `#include` 分组倒置，`performance_io.hpp` 收紧至 `<nlohmann/json_fwd.hpp>`（引擎 42/42 + 探针 2/2 头文件独立 `-Werror` 自包含）；生产 C++ 除 `json_io.cpp` 外 8 处 `Json::parse` 全部统一走 `parse_json`、12 处零拷贝 `get_ref`、11 处 C++23 Ranges、`templates_io.cpp` 切 `std::optional`、`Publication::encode` 内联模板化；GCC 11.4 探针 `native_calls.cpp`（`std::array<char, 128>` + 单次 `string_view`）与 `gloo_timing.cpp`（`gloo_library()`）热路径净化。
- **WP-4/WP-5（多阶段长函数解耦、单测润色与全局风格收口）**：按自然业务阶段清晰拆解 5 个长 Python 函数与 `coarsen.cpp::apply`（`rewrite_evidence`）；润色 `tests/engine/test_support.hpp` 并新增 2 项回归快测；全仓块首多余空行接注释清零（Python `89→0`、C++ 非 `namespace` `35→0`）、PEP 8 E252 清零（`86→0`）、全仓 `MaxNB <= 28`（`src/engine 33→28`），同步 `docs/design/development.md` 与 `README.md` 命令口径。

**验证与审查闭环：**
- 双独立 Gemini 规划（`p9-i2-plan-a` || `p9-i2-plan-b` → `p9-i2-plan-merge`）→ 原生 `gemini-4-carbon-high`（`p9-i2-impl-r1`）首轮实施 → 双独立 Gemini 审查与仲裁（[review-r1.md](phase9/iter-2/reviews/review-r1.md)）**连续第二轮首轮一致裁决 PASS**（0 Must Fix，所有 `.a.md`/`.b.md` 草稿均已清除）；
- 全仓 Gate 1–5 隔离容器复核 100% 全绿：GCC 13.3 Release/ASan+UBSan/TSan `-Werror` 5/5 CTest、42/42 引擎头 + 2/2 探针头独立 `-Werror`、33/33 核心头零 JSON、GCC 11.4 探针全矩阵 2/2 CTest、`clang-format 18`（98/98）、`ruff py311`、Py3.12 + Py3.11 互补 38/38 单测、离线 wheel、三镜像隔离与全部静态门禁全通。

**结论与交接：** Phase 9 Iter 2 显式提交并推送 `physics-modeling-and-modernization`，立即基于最新 `HEAD` 独立起盘 **Phase 9 Iter 3（`iter-3`，终审收官轮）**。

## 2026-12-04 — Phase 9 Iteration 3 收官（PASS，首轮收敛，Phase 9 彻底收敛）：全仓最终提纯、`-Wmissing-declarations` 零告警与 98/98 头序清零

**范围：** 在 Iter 2 已提交基线 `1b3b0c8` 上独立起盘并完成 **Phase 9 Iter 3（`iter-3`）** 全仓最终收敛提纯（精确 46 文件修改，`+113 / -121`，净 `-8` LOC；Impl 仍由原生 `gemini-4-carbon-high` 执行；详见 [phase9/iter-3/plan.md](phase9/iter-3/plan.md) 与 [phase9/iter-3/reviews/review-r1.md](phase9/iter-3/reviews/review-r1.md)）。

**核心改动与最终收敛核验：**
- **WP-1（SSOT 收尾、残余死符号清零与 C++ 内部链接闭环）**：将 `fitting.py:446` 异常文案与 `tests/engine/performance_test.cpp:83` 统一接入动态 schema 版本号；删除全仓最后 2 个零引用 Python 符号（`PerformanceCatalog.dtype_bytes`、`HostClockCalibration.bracket`）；将 4 处 C++ 外部链接辅助函数（`match_template_resource`、`template_document(TemplateFrame)`、`run_commands`、`bracket_counter`）收归匿名命名空间并移除 `native_calls.cpp` 死包含 `<cerrno>`，实现引擎 `55/55` `-Wmissing-declarations -Werror` 零告警；修正 `ThreadActivity.lost: bool` 与 `azure_workload.py` `Workload.prefixes` 契约标注。
- **WP-2（C++23 零拷贝/移动、Ranges 与 98/98 四组头序终审）**：升级 `graph_io.cpp` / `templates_io.cpp` / `commands.cpp` 7 处零拷贝 `get_ref`、`templates_io.cpp:341` 按值 `owner`、`performance_io.cpp` 双 `std::move` 与 `execution_trace.cpp` 直接 `std::span` 序列化；全仓最后 5 处 `ranges::find != end()` 统一改 `std::ranges::contains`，同步完成 `std::ranges::reverse`、`std::in_range<std::int64_t>` 与 `std::array` `.end()`/`.size()`；纠偏最后 5 个 C++ 文件四组 `#include` 序，达成 **98/98** 文件四组头序 + 组内字母序零偏差。
- **WP-3/WP-4（Python 3.11 共享可变字典修复与惯用法终审）**：修复 `host/acquisition/replenishment.py` 两处 `RUF024` `dict.fromkeys` 共享可变字典隐患；`common/workload.py::is_integer` 收窄为 `TypeGuard[int]`；完成全仓 9 处 `RET502/503` 显式 `return None`、3 处 `itertools.pairwise`、4 处混合逻辑括号清晰化与 7 处 Py3.11 直白化微调；全仓防御计数净增 `0`（`throw+raise=499`、`isinstance=51`），`MaxNB <= 28`。

**验证与审查闭环：**
- 双独立 Gemini 规划（`p9-i3-plan-a` || `p9-i3-plan-b` → `p9-i3-plan-merge`）→ 原生 `gemini-4-carbon-high`（`p9-i3-impl-r1`）首轮实施 → 双独立 Gemini 审查与仲裁（[review-r1.md](phase9/iter-3/reviews/review-r1.md)）**连续第三轮首轮一致裁决 PASS（0 Must Fix）并正式裁决 Phase 9 彻底收敛（CONVERGED，无需 Iter 4）**；
- 全仓 Gate 1–5 + 独立超集审计 100% 全绿：GCC 13.3 Release/ASan+UBSan/TSan 5/5 CTest、`-Wmissing-declarations -Werror` `[55/55]` 0 告警、33/33 域头零 JSON、42+2 头文件独立 `-Werror`、GCC 11.4 探针三矩阵 2/2 CTest、`clang-format 18`（98/98）、`ruff py311` 默认与 14 项扩展规则全 0 告警、Py3.12 + Py3.11 互补 38/38 单测、离线 wheel、三镜像隔离与 29/29 文档链接全通。

**结论与交接：** Phase 9 Iter 3 显式提交并推送 `physics-modeling-and-modernization`，随即生成 [phase9/summary.md](phase9/summary.md) 完成 Phase 9 最终关口并停止于 Phase 10 之前汇报用户。

## 2026-12-04 — Phase 9 全面收官（PASS · 收敛）：产出 `phase9/summary.md` 总账并停于 Phase 10 停止屏障

**汇总：** 完成 [phase9/summary.md](phase9/summary.md) 全仓库跨阶段演进总账（经独立容器 `git archive` 精确复测对比 `4bd4bca` → `54b2658` → `131efd5` → `4184610`）：生产源码 `src/` 收口至 `223` 文件 / `46,357` LOC（较 `4bd4bca` 净减 `-20.0%` / `-11,564` 行，较 `54b2658` 净减 `-28.3%` / `-18,302` 行），C++ 生产 `throw` `563→169`（`-70.0%`），Python 生产 `raise` `1,061→318`（`-70.0%`），`isinstance` `182→51`，`type() is` / `from __future__` / 未标注函数 / `src/` 内测试文件均归零，全仓 `MaxNB <= 28`，统一根 `tests/`（13 文件 / 3,954 LOC）全矩阵通过。Phase 9 三轮串行独立优化（`gemini-4-carbon-high` 实施）全部首轮 `PASS`。现显式提交推送并停止于 **Phase 10 之前**，等待用户审阅与放行。

## 2026-12-04 — 镜像套件重建清理与验证脉络拆分为 Phase 10–14（全部采用 `gemini-4-carbon-high` 实施）

**改动：**
- **镜像冻结与空间清理**：将共用底座 `prologue-topology-m5-r12-sglang-env:ubuntu22.04` 标记为 `prologue-sglang-env:ubuntu22.04`；基于 `HEAD = b6527a2` 重建并通过无卡隔离冒烟校验 `prologue-sglang:ubuntu22.04`（`20b39fbb50e7`）与 `prologue-control:ubuntu22.04`（`50df75df3211`）；精准清理 40 个历史退出/占位容器、11 个过时标签、39 个悬空镜像与 40.18 GB Build Cache，净释放约 49.9 GB 磁盘空间（k8s 集群容器与系统镜像零触碰）。
- **验证路线重构为 5 个独立动态 Phase（Phase 10–14）**：按用户指示将原单一 Phase 10 拆分为诊断轨（[phase-10](phases/phase-10-cold-start-closure-diagnosis.md) 冷启动最小闭环与 FA3 双计核验 → [phase-11](phases/phase-11-complex-scheduling-stress-diagnosis.md) 复杂调度/长流/轻量探针压力与封版冻结）+ 盲测与收官轨（[phase-12](phases/phase-12-single-config-extrapolation-blind-test.md) 同配置外推 → [phase-13](phases/phase-13-multi-topology-shared-library-blind-test.md) 跨模型/跨拓扑选型与三档共享降本 → [phase-14](phases/phase-14-baseline-ledger-and-closure.md) 对照 `4bd4bca` 基线总账），确立 Class 1/2/3 动态问题分流纪律，并将 **Phase 10–14 的 Step 3 实现全部绑定至原生 `gemini-4-carbon-high`**。立即启动 **Phase 10** 规划与实施。

## 2026-12-04 — Phase 10 Sprint S01 敏捷诊断与窗口双模协作体系改造（`AUTONOMOUS` ──▶ `AGILE`）

**范围：** Phase 10 诊断轨（基线 `699d9d3`，全程未 commit/push）；运行模式由初始重型无人值守切入 **`AGILE`（用户主导强动态敏捷）**，同时改造 [docs/windows/rules.md](../rules.md) 与本窗口治理文档以原生支持双模与动态换模型。

**改动：**
- **Phase 10 首次全链路诊断与 4 项 Class 1 根因修复**（Impl 由 `gemini-4-carbon-high` 切换为无盘 `gpt-6.1-sol xhigh`，提交策略锁定 `MANUAL_ONLY`）：修复 `common/timing.py` 零切换独占核丢窗、`replenishment.py` 波次内 `WorkPoint` 未去重、`sglang` 轻量 Host 计时缺 `install_leaves()` 以及 `shared/resources.py` / `observation/timing.py` 漏录 `released_pages` 4 处缺陷，补充根 `tests/python/` 回归并重建三镜像（`sglang f98fd92b54ad` / `control 2207a6b90650` / `modeling 714f7f2cf777`），产出敏捷审计报告 [phase10/agile-audit.md](phase10/agile-audit.md)。
- **窗口目录与双模协作规程改造**：重构 [docs/windows/rules.md](../rules.md)、[swarm-workflow.md](swarm-workflow.md) 与 [status.md](status.md)，确立 **单一活体控制面板（`status.md`）+ 双模兼容执行目录（`plan.md` 活体/合同两态 + 按需 `sprints/SNN-*.md` + `reviews/`）+ 动态模型热切换协议 + `AUTONOMOUS ⇄ AGILE` 双向 5 步衔接清单**；同步清除 [outline.md](outline.md)、[phases/phase-10..14-*.md](phases/phase-10-cold-start-closure-diagnosis.md) 与 [phase10/plan.md](phase10/plan.md) 中的过时硬编码模型名，保留 §4 四层宪法锚点与 Phase 1–9 全部历史链接不变。

**验证：**
- 复用 `data/phase10/store/`（0 重采 Wave 0 模板与原语）完成 strict 0 外推 **2/2 complete**（release `31105fbe860842f08b2126292742778d`）；`verify structure`（`p10-short-c1` 补 `--resource-trace`）达成 **724/724 动作匹配、`counts={}`**；
- 独立 1× `--latency-only` 真机参考：TPOT 偏差 `+9.57% / +8.68%`，TTFT 偏差 `+71.93% / +78.21%`（`+533 / +565 ms`），关键路径坐实全仓唯一特例 `fa3_api_envelope`（610.65 ms 包络 vs 36 层纯 `SplitFuse::FAInfer` 1.3 ms）与 Host/copy（618.62 ms）双计；
- 全链路运行账本核清 `01 + 01b` 共 **49 容器 / 130 次 8B 模型重载 / 79.0 分钟（9,415.8 卡秒）**，根因聚焦为“1 个 tiny cut = 1 次容器与 8B 模型重载”、跨轮无法复用旧 `structure_session`（33.5 分钟）以及分布式初始化 600.6 s 挂起无栈。

**结论与限制：** 本批保持零自动提交、完整保留 `data/phase10/store/` 与 [phase10/agile-audit.md](phase10/agile-audit.md)；待用户审阅报告后决定 Sprint `S02` 优先级（删 `fa3_api_envelope` 统一纯设备核 / 多 cut 复用 SGLang 启动与跨轮结构复用 / `collect-gaps` 停滞与 90 s 抓栈），并可随时按规程切回 `AUTONOMOUS` 无人值守闭环。

## 2026-12-04 — 模型热切换与 Phase 10 Sprint S02 计划固化（`AGILE`）

**范围：** Phase 10 Sprint `S02`（`AGILE` 模式、`MANUAL_ONLY` 零提交基线 `699d9d3` + S01 既有修复）。

**改动：**
- 按用户指令执行模型热切换：将 `Impl / 敏捷冲刺` 角色由 `gpt-6.1-sol xhigh` 切换为原生 **`gemini-4-neon-xhigh`**（同步更新 [status.md](status.md) 唯一活体控制面板）；
- 确立并固化 Sprint `S02` 详细计划 [phase10/sprints/S02-acquisition-workflow-plan.md](phase10/sprints/S02-acquisition-workflow-plan.md)（按用户选择先做四步正交采集重构与稳定性加固，再在 `S03` 统一 FA3 纯设备核）：涵盖删除 `calibration_cuts`、统一 `Batched SchedulerRunner` 单次加载确定性 A/B 成对（消除墙钟竞态与跨轮 raw 索引膨胀）、Step 1 冷启建档 + Step 3B 同配置成批补采 + 纯残差 `config_residual` 过滤、`NativeRendezvous` 统一与 90 s 初始化看门狗抓栈，以及 `collect-gaps` 页释放尾部 `serving stalled` 根治。

**验证：** 已核对 `local_runners.py`、`native_session.py`、`native_calls.cpp`、`session.cpp`、`evidence.py`、`host_samples.py` 等实时源码接缝；尚未改动源码或执行实测。

**结论与限制：** Sprint `S02` 计划已落盘待用户确认放行后立即派生原生 `gemini-4-neon-xhigh` 实施；保留旧 `data/phase10/store/` 不动，S02 实测写入独立新库目录对照。

## 2026-12-04 — Phase 10 Sprint S02 全面达成：四步正交采集重构与 910B3 全新空库实测提速 12×（`AGILE`）

**范围：** Phase 10 Sprint `S02`（`AGILE` 模式、`MANUAL_ONLY` 零提交，由原生 `gemini-4-neon-xhigh` 执行 WP-1~WP-6；详见 [phase10/sprints/S02-acquisition-workflow-report.md](phase10/sprints/S02-acquisition-workflow-report.md)）。

**改动：**
- **WP-1（清场暗箱）**：彻底删除 `calibration_cuts`、`WorkerProbes.calibration`、`LocalHostWork` / `PairedHostService` / `LocalDeviceWork` 与跨轮 `structure_session` 查找链路；
- **WP-2（统一批处理执行器）**：升级 `SchedulerRunner` 支持全钩子多 cut `batches`、cut 间 `flush_cache`、确定性同步 `episode` 切面与成对 Pass A/B 执行；在 `native_calls.cpp` 补齐跨 cut 目录切换的 SQ 生命周期重放，在各观察器补齐原地 `reset()`；
- **WP-3（四步正交编排）**：落地空库新配置自动 Step 1 冷启建档（`c=1` + `c=4` + 按配置开关可选 chunk/prefix）、显式 `library bootstrap` CLI、Step 3B 同配置成批成对补采，以及 `evidence.py` 纯残差 `config_residual` 过滤；
- **WP-4/5（稳定性底座）**：`SchedulerRunner.run()` 统一 `NativeRendezvous` + 90 s 初始化看门狗（`SIGUSR1` `faulthandler` + `/proc/<pid>/stack` + TCP/Unix 快照）；在 `native.cpp` / `session.cpp` 根治异步设备尾 `serving stalled` 并补 `tests/engine/serving_test.cpp` 回归。

**验证：**
- **纯 CPU 隔离门禁**：Release + ASan/UBSan CTest `5/5`、`clang-format`、`ruff check/format`、Py3.12（`53/53`，46 pass / 7 skip）与 Py3.11（`53/53`，48 pass / 5 skip）全部通过；重建 `data/phase10/build/prologue`（`ddc0eec12873...`）、`prologue-sglang`（`4ee8e407ce94`）、`prologue-control`（`58b06dfa6f4f`）；
- **910B3 全新空库对比实测**（`data/phase10/store-s02-clean/`，单条 `predict explore --deployment --extrapolation strict`）：自动闭环 **`2/2 complete`**（0 外推、0 失败、0 `serving stalled`），对比 S01：原生容器 **`49 → 6`（-87.8%）**、8B 模型加载 **`130 → 8`（-93.8%）**、冷启原生耗时 **`79.0 min → 6.49 min`（-91.8%，全程墙钟 `9m15.6s`）**、设备卡时 **`9,415.8 → 717.4 card-s`**、0 裸轨迹入库、纯残差 `176/176`、同库复跑 `47.2 s`（0 采集）、`verify structure`（`p10-short-c1`）保持 **724/724 动作匹配**（模板录制源 `32 → 2`）。

**结论与限制：** 旧 `data/phase10/store/` 与 `agile-audit.md` 零改动；未改 FA3 物理口径（单变量确认无语义回归）；工作区保持 `MANUAL_ONLY` 零提交，待用户审阅 S02 成果并拍板启动 Sprint `S03`（删 `fa3_api_envelope` 特例统一纯设备核）。

## 2026-12-04 — Phase 10 Sprint S03 全面达成：删除 FA3 特例统一纯设备核，TTFT 误差直降至 0.45%–3.34%（`AGILE`）

**范围：** Phase 10 Sprint `S03`（`AGILE` 模式、`MANUAL_ONLY` 零提交，由原生 `gemini-4-neon-xhigh` 执行 WP-1~WP-4；详见 [phase10/sprints/S03-fa3-pure-kernel-report.md](phase10/sprints/S03-fa3-pure-kernel-report.md)）。

**改动：**
- **WP-1（清零特例与冗余键）**：删除 `src/shared/performance_catalog.json` 中 `paged_attention` 冗余分区键 `timing_basis`（CMake 重生成 `catalog.hpp`），同步清理 `primitives.py`、`primitive_probes.py`、`docs/design/performance.md` 与单测，全仓 `fa3_api_envelope` 归零；
- **WP-2（纯设备核冷 L2 探针）**：在 `primitive_probes.py` 实现 `NativeProbe.measure_fa3_kernels` + 纯提取函数 `read_fa3_profiler_db` / `extract_fa3_kernel_durations`，全作业共享单次 NPU-only `torch_npu.profiler`（`Level0` + `ExportType.Db` + `mstx=True`），每 repeat 严格前置 512 MiB L2 驱逐并按 MSTX 标签精确提取 `_ZN9SplitFuse7FAInfer*` 硬件起止时长（异常 fail-fast）。

**验证：**
- **纯 CPU 隔离门禁**：Release + ASan/UBSan CTest `5/5`、`ruff check/format`、Py3.12（`55/55`）与 Py3.11（`55/55`，含镜像字节一致校验）全通过；重建 `data/phase10/build/prologue`（`dcd548e6675f...`）、`prologue-sglang`（`2a2d3dceb4ea`）、`prologue-control`（`67e49af5d478`）；
- **910B3 全新空库实测（`data/phase10/store-s03-clean/`）**：`6` 容器 / `8` 次加载 / `391.05 s` 原生（`717.04 card-s`、`9m15s` 墙钟）一次自动收敛 `2/2 complete`（0 外推）；FA3 decode/extend 均恢复真实 `affine` 物理模型（36 层 `c=4` Prefill `1.368 ms` 对齐 S01 SDK `1.268/1.340 ms`）；
- **封印预测 vs 独立 `--latency-only` 真机参考（4 组 `verify autonomous --sealed-prediction` 全过）**：
  - `p10-short-c1` P95 TTFT `722.15 ms`（vs S03 新参考 `726.61 ms` 误差 **`0.61%`**；vs S01 参考 `741.59 ms` 误差 **`2.62%`**），TPOT `98.76 ms`（`8.85% / 12.58%`），TPS `7.26`（`-5.25% / -6.61%`）；
  - `p10-med-c4` P95 TTFT `726.10 ms`（vs S01 参考 `722.83 ms` 误差 **`0.45%`**；vs S03 新参考 `751.16 ms` 误差 **`3.34%`**），TPOT `98.78 ms`（`10.25% / 10.32%`），TPS `32.02`（`-7.15% / -6.24%`）。

**结论与限制：** FA3 跨域双计彻底根治，TTFT 已落入真机自然波动范围；TPOT 剩余 `+8–11 ms/步` 100% 落在 Host 侧（`host-timing` 间接插桩残留），未作任何系数回调。旧库与工作区零自动提交，待用户决定下一步（Phase 10 正式 3× 收官双审、或先开 S04 降 `host-timing` 残留开销）。

## 2026-12-04 — Phase 10（S01–S03）双独立四层审查收口：R1 4 项阻塞全部闭环，R2 一致裁决 PASS（待用户确认提交）

**范围：** 对 `HEAD = 699d9d3` 以来全部 S01–S03 代码、探针、单测与静态设计文档改动执行双独立四层宪法审查与仲裁（[review-r1.md](phase10/reviews/review-r1.md) → `p10-fix-r2` 闭环修复 → [review-r2.md](phase10/reviews/review-r2.md)）。

**改动：**
- **MF-1 & S-2**：`src/probes/ascend/native_calls.cpp` 改用 `::stat()` 物理 `(st_dev, st_ino)` + `PreserveErrno` 对 `PROLOGUE_NATIVE_RUNTIME_DIR` 去重，修复 `dir` vs `dir/.` 路径别名重复重放 `halSqCqAllocate` 导致的 `native_calls_test` 回归，并在 `tests/probes/native_calls_test.cpp` 补充跨 cut 目录重放校验；
- **MF-2**：`src/python/prologue/host/cli.py::bootstrap_library` 提前拒绝不可变固定发布目录，并改用无 `expected` 的锁内原子 `store.publish(increment)` 避免并发静默丢弃；补充 `tests/python/test_host_orchestration.py` 回归；
- **MF-3 & S-1/S-3/S-4**：清零 `evidence.py`、`contracts.py`、`local_recipes.py`、`rules.py` 中 ~65 行旧单切面/已删规则残留，统一 `primitive_probes.py` SQLite `GLOB` + `pairwise`、`host_samples.py` 惰性读取与 `local_runners.py` 细节提纯；
- **MF-4**：同步 `docs/design/development.md`（`5 域 13 命令`）与 `docs/design/user_contract.md` 补录公开命令 `library bootstrap`。

**验证：**
- R2 双独立审查（`p10-rev-a-r2` || `p10-rev-b-r2`）与独立仲裁（`p10-rev-merge-r2`）一致裁决 **`PASS`（0 Must Fix）**，全部临时 `.a/.b` 草稿已清理；
- 全量纯 CPU 隔离门禁 100% 全绿：Probe Release & ASan/UBSan CTest `2/2`、Engine Release & ASan/UBSan CTest `5/5`、`clang-format`、`ruff check/format`、Py3.12 & Py3.11 互补覆盖 `56/56`、`src/` 0 测试文件；重建双镜像 `prologue-sglang:ubuntu22.04`（`1d174a649345`）与 `prologue-control:ubuntu22.04`（`542a75fc6533`）并完成 `.py`/`.so` 逐字节一致性核验。

**结论与限制：** 严守 `MANUAL_ONLY`，未执行自动 `git commit` / `git push`；已整理 3 个按职责分层的原子提交方案，待用户审阅确认后执行提交。


## 2026-12-05 — Sprint S04 全栈观测减负达成（全指标 0.03%–3.67%）、工程宪法双维度升级与切换 `AUTONOMOUS` 无人值守

**范围：** Phase 10 Sprint `S04`（基线本地提交 `0554b0c`：`cb76daf` / `5b56696` / `0554b0c` 领先远端未 push）、全仓 6 份工程规范双维度同步，以及由 `AGILE` 正式切换进入 `AUTONOMOUS` 无人值守模式（连续推进 Phase 10 收口 → Phase 11 → Phase 12）。

**改动：**
- **Sprint `S04`（WP-1 ~ WP-5，[S04-report](phase10/sprints/S04-observation-overhead-report.md)）**：将 6 类纯异步 NPU 叶子（`dense_gemm`、`rmsnorm`、`add_rmsnorm`、`swiglu`、`rope`、`kv_cache_write`）解耦为 `device_only` 标注，从 Pass B 移除 331 次 Python 钩子与 145 次 `torch_npu.get_npu_format()` 调用；重构 `NativeHostSamples`/`BatchTiming` 为扁平紧凑 tuple 录制并全模式启用 `GcIsolation`；C++ 探针切换 `SYS_membarrier` 非对称同步、裁剪计时模式无用 `aclrtRecord/DestroyEvent` 拦截、扩容 256 页 `perf` 环与线程过滤、`dumper.patch` 引入无锁线程局部 `TimingOpMarkStore` 并补齐多卡 profiler 启动后屏障对齐；同步 `docs/design/{development,performance}.md` 与 `tests/` 回归。
- **双维度高质量工程规范同步**：将「逻辑设计维度（目的感、真实工作流与宏/中/底层运行逻辑贯通，拒绝机械查表与顺手凑合）」与「代码实现维度（现代 C++23/Python 3.11 工艺、深模块、单所有者去防御、排版呼吸感）」双支柱同步至 `AGENTS.md`、`.agents/skills/codebase-design/SKILL.md`、`docs/design/engineering_constraints.md`、`docs/windows/rules.md`、`swarm-workflow.md` 与 `outline.md`。
- **`AGILE ──▶ AUTONOMOUS` 5 步切换准备**：冻结 [phase10/plan.md](phase10/plan.md) `v2` 合同，更新 [status.md](status.md) 为 `AUTONOMOUS` 就绪态：主干（Coordinator/Plan/Impl/Review）全程锁定 `gemini-4-neon-xhigh`（耗尽即停机）；在 [swarm-workflow.md](swarm-workflow.md) 与 [docs/windows/rules.md](../rules.md) 新增随每轮 `Impl` 同生共死的双独立只读顾问（`Advisor`：`pX-adv-{a,b}-rN`，优先 `claude-opus-5-5-high`，耗尽热切 `gemini-4-neon-xhigh`）；提交策略设为 `AUTO_LOCAL_COMMIT_ON_PASS`（每阶段双审 `PASS` 后自动本地显式 `git commit`，严禁 `git push`）；中小型机制缺陷允许自主走完整 Plan→Impl→Review 闭环；确认无残留旧 Worker 或临时草稿。

**验证：**
- **910B3 同进程消融**：`--host-timing` raw 膨胀 `+48.60% → +7.89%`（`aux 24.73 → 1.86 ms`），`L2` Prefill `+90 ms` 跳变归零且稳态净残留仅 `+0.96 ms (+1.07%)`；
- **910B3 空库冷启与封印精度（`data/phase10/store-s04-clean/`）**：`2/2 complete`、0 外推、6 容器 / 8 加载 / `393.18 s` 原生 / `9m14s` 墙钟；`verify structure` **`724/724` 匹配且 `0` 次 nudge**；4 组封印 `verify autonomous` 对 S04 新参考误差 **`p10-short-c1` TTFT `-0.45%` / TPOT `+0.13%` / TPS `+0.09%`**、**`p10-med-c4` TTFT `-3.02%` / TPOT `+1.47%` / TPS `-0.28%`**（对 S03 参考亦全部 `≤ 3.67%`）；
- **CPU 隔离门禁与双镜像**：Engine 5/5、Ascend Probes 2/2（Release + ASan/UBSan）、`clang-format`/`ruff`、Py3.12+3.11 58/58 全绿；重建 `prologue-sglang`（`fd5981e54b7c`）与 `prologue-control`（`698bec507726`）逐文件一致。

**结论与交接：** 已完成 `AGILE ──▶ AUTONOMOUS` 全部文档与合同冻结，尚未启动任何新 Worker，等待用户主动确认后正式启动 Phase 10 R3 双独立审查 → Phase 11 → Phase 12 无人值守流水线。


## 2026-12-05 — Phase 10 正式收官（R4 双审一致 PASS，本地显式提交）并启动 Phase 11 规划

**范围：** Phase 10 R3→R4 独立双审闭环（[review-r3.md](phase10/reviews/review-r3.md) → `p10-impl-r4` + 伴随双只读顾问 `p10-adv-{a,b}-r4` → [review-r4.md](phase10/reviews/review-r4.md)）与阶段收官 [phase10/report.md](phase10/report.md)。

**改动：**
- `p10-impl-r4` 完整修复 R3 全部 2 项 `Must Fix` 与 3 项建议：提取单源 `src/probes/ascend/profiler/timing_op_mark_store.hpp` 修复 `TimingOpMarkStore` ARM64 退出释放屏障、`seq_cst` 停窗、`getpid()` 跨 `fork()` 重注册与 `SYS_membarrier` 失败 Dekker 回退并新增 `tests/probes/timing_op_mark_store_test.cpp`；收敛 `NativeHostSamples` 9 处复制状态机为单一 `_timed_call`（`-125` 行）、统一 `_sync_parent` 读写所有权、理顺 `DeviceCollectiveCuts` 公开契约并恢复 `ModelScopes.attention_{layer,call}_supported` 与 `BatchTensors.members()` 单源；修复 `AscendThreadActivity` 按 `checkpoints.thread.native_id` 排除时钟线程并删除零生产调用 `RuntimeSample::enter()`；同步更新 `S04-observation-overhead-report.md` 与 `phase10/report.md`。

**验证：**
- R4 双独立审查与仲裁（[review-r4.md](phase10/reviews/review-r4.md)）一致裁决 **`PASS`（`0 Must Fix`）**，全部 `.a.md`/`.b.md` 草稿已核验删除；
- CPU 全门禁（Engine+Probes Release/ASan+UBSan `6/6`、Ascend Probes `3/3`、`clang-format` 0 违规、`ruff` 0 错、Py3.12+3.11 `60/60 OK`、`src/` 0 测试文件）、双镜像重建（`prologue-sglang` `cea8dd1ce3f9` / `prologue-control` `c554e5a1afbd` 逐字节一致）与 910B3 R4 同进程消融（`B_l2` net `+0.68%`、`E_l3b` raw `+9.12% < 10%`、`lost=0`、`unpaired=0`、`clock_tid_excluded=true`）全部通过。

**结论与交接：** 按 `AUTO_LOCAL_COMMIT_ON_PASS` 完成两笔职责清晰的本地显式提交（未推送），Phase 10 正式收官；立即基于最新 `HEAD` 严格中立启动 **Phase 11（复杂调度、长流压力与轻量探针诊断）** 双独立规划。


## 2026-12-05 — 无人值守停止屏障顺延至 Phase 13 之后

**范围：** [status.md](status.md) 实时运行配置更新（无源码改动）。
**改动：** 按用户指令将本轮 `AUTONOMOUS` 停止屏障由 Phase 12 之后顺延至 **Phase 13（跨模型/跨并行拓扑选型与三档共享降本盲测）收官之后**；Phase 11–12 维持物理卡 `[0, 1]`，Phase 13 多拓扑按实际并行度选用本机空闲 910B3 卡，单 Phase 卡时上限仍为 `28,800 card-s`，其余模型、提交与护栏策略不变。
**验证：** 静态控制面板同步；`p11-impl-r1` 与双只读顾问继续正常运行。
**结论与交接：** Phase 11、12、13 依次全闭环推进，完成 Phase 13 或命中任一停机护栏（重大架构推翻 / `REDO > 2` / 单 Phase 预算上限 / Gemini 配额耗尽）后停机汇报。


## 2026-12-05 — Phase 11 正式收官（R2 双审一致 PASS，本地提交并冻结单配置盲测基线）并启动 Phase 12 规划

**范围：** Phase 11 复杂调度、长流压力与轻量探针诊断（[phase11/plan.md](phase11/plan.md) → `p11-impl-r1` + 双只读 `claude-opus-5-5-high` 顾问 → [review-r1.md](phase11/reviews/review-r1.md) 4 项宿主/单测/报告阻塞 → `p11-impl-r2` 闭环 → [review-r2.md](phase11/reviews/review-r2.md) 全票 `PASS`；详见 [phase11/report.md](phase11/report.md)）。

**改动：**
- **`P11-C1-01`（Class 1）**：在 `export.py` / `profiling.py` 提取 `load_profiler_config()`，多 cut 同进程导出前重置 Ascend `ProfilerConfig` 单例缓存，根治 `+13.46 µs` 时钟偏移串扰并重建 `prologue-sglang`（`bf38e78e47ac`）与 `prologue-control`（`d38a2175cc23`）；
- **`P11-C2-01`（Class 2，双只读顾问协同定案 + R2 闭环）**：在 `requirements.py` 新增 `select_residual_frontier()` 多轴极值前沿选择，在 `replenishment.py` 实现单查询失败落账与极值失败自动晋升循环，在 `local_recipes.py` 对无状态 `model` cut 启用按 SGLang `PrefillAdder` 单步页预算切分 cohort 的轻量 `priming`，将 Wave 1 补采从 82 cuts / 9,304 步超时压降至 15 cuts / 1,128 步（49 model priming 步，8.3× 降幅）；补充 6 项根 `tests/python/` 回归单测。

**验证：**
- **7/7 留出互斥复杂压力场景全部 `strict` 零外推收敛且 `< 6%`**：21/21 封印 `verify autonomous` 对 3× `--latency-only` 中位数最大误差 `|P95 TTFT| = 4.49%`、`|Mean TPOT| = 5.93%`、`|TPS| = 4.97%`（零 fudging）；3/3 `verify structure` 100% 动作匹配；Host 粗化稳定（`config_residual` 占比 `0.18%–0.24%`）；`--performance-timing` 落盘降 `90.9%–91.6%`、卡时降 `40.8%–61.6%`、畸变降至 `-1.1%..+5.7%`；累计卡时 `15,265.3 / 28,800 card-s`（53%）；
- **R2 双审仲裁一致 `PASS`（`0 Must Fix`）**：CPU 全门禁（Engine+Probes `6/6`、Ascend Probes `3/3` Release+ASan/UBSan、`clang-format`/`ruff`、`src/` 0 测试文件、三镜像 Py3.12+3.11 `66/66 OK` 且 6/6 新增回归全跑 0 跳过、`.py`/`.so` 100% 一致）全绿。

**结论与交接：** 按 `AUTO_LOCAL_COMMIT_ON_PASS` 完成 Phase 11 两笔本地显式提交（未推送）并在 `data/phase11/freeze-manifest.json` 写死冻结 SHA 与三镜像；立即严格中立启动 **Phase 12（同配置“以小搏大”外推扫描与风险诚实度盲测，冻结轨零代码回调）** 双独立规划。


## 2026-12-05 — Phase 12 正式收官（R2 双审一致 PASS，零代码回调，本地提交）并启动 Phase 13 规划

**范围：** Phase 12 同配置“以小搏大”外推扫描与风险诚实度盲测（冻结轨，零源码/镜像/库改动；[phase12/plan.md](phase12/plan.md) → `p12-impl-r1` → [review-r1.md](phase12/reviews/review-r1.md) 3 项 `0 card-s` 报告与 Stage 4 台账勘误 → `p12-impl-r2` → [review-r2.md](phase12/reviews/review-r2.md) 全票 `PASS`；详见 [phase12/report.md](phase12/report.md)）。

**验证：**
- **冻结与先封后解完好**：`git diff cd50eb7 -- src/ tests/ docker/ docs/design/ AGENTS.md .agents/` 为 `0` 字节；48 份密码学封印（最晚 `00:52:11Z`）严格早于首次采集（`00:52:29Z`）与首次验真（`00:57:16Z`）；`132/132` `verify autonomous --sealed-prediction` 全过；跨镜像锚点最大核心差异 `0.484%`；
- **主线 A（20 个单配置盲测留出场景）**：`17/20`（`85%`，含锚点 `18/21`）全核心指标 `< 6%`（`E_max` 中位 `4.15%`）；合成与 Azure-32/128 KV 驱逐拐点 TPS 跌幅吻合 `< 0.8 pp`；并发 `r4→r16` `1.90%`、Chunk `0..1024` 全 `<= 5.55%`、Decode `512` `4.69%`、Prefix-r8 `1.96%`；全部 `3/20 >= 6%` 均为极端二次 Prompt 阶梯（`6k -6.41%`、`8k -6.17%`、`12k -7.90%` @ `8.90×`）；
- **主线 B（外推风险诚实度）**：`strict`（1/20）与 `r2`（6/20）**100% `< 6%`**，`Q4 False-Safety = 0/20`（全部 `>= 6%` 样本均被 `ExtrapolationLedger` 诚实标出 `ratio >= 2.99×`），3 项拒止探针 100% 诚实 fail-fast；实耗 `12,017.7 / 28,800 card-s`（`41.7%`）；R2 双审全票 `PASS`（`0 Must Fix, 0 Suggestions`）。

**结论与交接：** 按 `AUTO_LOCAL_COMMIT_ON_PASS` 本地显式提交 Phase 12 文档与双审记录（未推送）；立即严格中立启动 **Phase 13（跨模型、跨并行拓扑选型排序与三档共享降本盲测）** 双独立规划（收官后触及用户设定的停止屏障）。


## 2026-12-05 — 规划落盘：Phase 14–28 单机 8 卡生产级演进路线、四座分水岭重构机制、三权分立巡检与 `AUTO_ON_PASS` 提交推送放宽

**范围：** 窗口治理文档（[outline.md](outline.md)、[swarm-workflow.md](swarm-workflow.md)、[status.md](status.md)、[phases/phase-14..28-*.md](phases/)），经用户明确拍板落盘；不修改任何源码、测试或 Phase 13 冻结资产。

**改动：**
- **路线扩展至 Phase 14–28（聚焦单机 8× Ascend 910B3，不做多机/多实例）**：Phase 14（v1.0 `4bd4bca` 基线总账 + 建议蓄水池归拢）→ ⭐ **Phase 15（v1.0 分水岭 ≥3 轮全仓重构）** → 大阶段 II（Phase 16 全拓扑统一自动补采 → Phase 17 建库/预测全链路提速 → Phase 18 耗时加权风险与长上下文/曲线物理化 → ⭐ **Phase 19 大阶段 II 分水岭 ≥3 轮重构**）→ 大阶段 III（Phase 20 ACLGraph → Phase 21 量化 W8A8/W4A16 → Phase 22 DeepSeek MLA 与 8 卡大模型 → ⭐ **Phase 23 大阶段 III 分水岭 ≥3 轮重构**）→ 大阶段 IV（Phase 24 可组合开关骨架 → Phase 25 异步多流重叠与争用 → Phase 26 投机解码与动态流量 → ⭐ **Phase 27 v2.0 分水岭 ≥3 轮终审重构与冻结** → Phase 28 v2.0 纯冻结大考与关窗）；
- **治理增强**：① 每座分水岭 Phase 强制执行 ≥3 轮串行全仓双准则审视重构，吸收前序 Phase `report.md` 沉淀的建议蓄水池并叠加独立全仓审视；② 大范围冻结验证前置“体验与效率准入门禁（Pre-Freeze Readiness Gate）”，长冻结期引入三权分立只读 `Watchdog`（命中硬红线**仅发双只读顾问 `@adv-a @adv-b`**，2:0 全票 `ABORT` 才发令 `@coordinator` 停机汇报，`coordinator` 严禁进入生产技术区）；
- **提交/推送策略放宽**：[status.md](status.md) 与 [swarm-workflow.md](swarm-workflow.md) 正式切换为默认 **`AUTO_ON_PASS`**（每期双审 `PASS` 后由 `coordinator` 自动显式 `git commit` + `git push` 至开发分支，严禁 `git add -A`/`.`、强推、直推 `main` 及触碰 `.personal/`/`docs/note.md`）。为保持当前运行中 Phase 13 Stage B 冻结基线 `HEAD = 6c2b693` 不被提前变动，本批文档先落盘，待 Phase 13 双审 `PASS` 后按职责一并显式提交并推送。


## 2026-12-05 — Phase 13 正式收官（R2 双审全票 PASS，分层提交并推送）并触及用户停止屏障

**范围：** Phase 13 跨模型/跨并行拓扑选型排序与三档共享降本盲测（[phase13/plan.md](phase13/plan.md) → `p13-impl-r1` + 双 Opus 5.5 顾问 → [review-r1.md](phase13/reviews/review-r1.md) 4 项 `0 card-s` 纯 CPU 账本/报告核对 → `p13-impl-r2` → [review-r2.md](phase13/reviews/review-r2.md) 2:0 全票 `PASS`；详见 [phase13/report.md](phase13/report.md)）。

**改动（Stage A 冻结前单点修复，Stage B 零回调）：**
- **`P13-C1-01 (W-TP4-01)`**：[worker_layout.py](../../../src/python/prologue/integrations/frameworks/sglang/observation/worker_layout.py) 与 [model.py](../../../src/python/prologue/integrations/frameworks/sglang/observation/model.py) 共享词表分片几何键，修正 TP4 尾卡 rank 3（`last`）被错误折入 rank 1（`middle`）的问题；
- **`P13-C1-02`**：[host_calls.py](../../../src/python/prologue/integrations/frameworks/sglang/acquisition/host_calls.py) 对无状态 `query` 叶子剥离易变 PD 队列快照以消除配对缺口；
- **`P13-C2-01`**：[communications.py](../../../src/python/prologue/integrations/frameworks/sglang/observation/communications.py)、[workers.hpp](../../../src/engine/adapters/sglang/workers.hpp)、[workers.cpp](../../../src/engine/adapters/sglang/workers.cpp) 与 [spans.py](../../../src/python/prologue/integrations/platforms/ascend/analysis/spans.py) 闭环 MoE-EP2 DeepEP 异步 `all_to_all_single`、`peer_rows` 下传与复合通信降级，并补齐根 `tests/` 回归单测（[serving_test.cpp](../../../tests/engine/serving_test.cpp)、[test_sglang_primitives.py](../../../tests/python/test_sglang_primitives.py)）。

**验证与实证结论：**
- **Stage A 门禁与冻结**：Engine `6/6` + Ascend Probes `3/3`（Release & ASan/UBSan）、`clang-format` / `ruff` 0 错、三镜像跨版本 Python 单测 **`70/70 OK`**、`.py`/`.so`/二进制 SHA-256 100% 一致；上游裸跑 SGLang 对照证实 `qwen3-8b-pp2` 在 Ascend HCCL P2P 上发生环死锁（`scheduler_pp_mixin.py:1197`），按 Class 3 诚实排除；
- **主线 A（跨配置排序、帕累托与盲测精度）**：18 份封印先封后解（`T_seal_max 09:27:56Z < T_ref_min 09:28:37Z`）；全稠密平均 Spearman **`ρ = 0.9583`**、Kendall **`τ_b = 0.9222`**、**Top-1 `12/12 (100%)`**、Top-2 `11/12 (91.7%)`；`Qwen3-8B` **12/12 帕累托前沿 `P=R=J=1.00, Regret=0.00%`**（含 `PD-1P1D` 在 `W2` 夺得 TPOT/TPS #1 且唯一 F2 胜者）；15 个物理盲测单元中位误差 **P95 TTFT `3.44%` / Mean TPOT `1.72%` / TPS `1.33%`**（8/8 稠密 `W1/W3` 全 `< 3.7%`，`PD-1P1D W2 = 3.44%`）；6 个 `>= 6%` 单元（`W2` ρ≈1 排队分叉与 `Qwen1.5-MoE` 辅助流 `shared_expert` 轻度低估）及 `PD W1/W3` `prepare_for_prebuilt` 循环缺口全部只读归因诚实披露；
- **主线 B.1（三档共享降本）**：5 个新配置避开 Tier 1 微探针 **`-82.52%`**、Tier 2 **`-68.64%`**、Tier 1+2 合计 **`-78.69%`**、总探针点 **`-53.57%`**（参数化反事实 5 配置避开 `244.31 card-s`；`Mistral-7B` 直接实测跳过探针 `67.60 card-s`，占探针阶段 `5.97%` / 总建库 `3.63%`）；
- **主线 B.2（`--local-shards` 单卡结构捕获）**：`Qwen3-8B TP4` 峰值卡数 `4→1`（**`-75%`**），同负载详细捕获卡时降 **`-35.7%`**（`605.4→389.5 card-s`），参考捕获卡时降 **`-41.2%`**（`321.5→189.1 card-s`），两项非法单卡真机参考请求 100% 诚实拒止，3/3 盲测 `W1/W2/W3` 对 4 卡 3× 真机中位误差全 **`< 4.7%`（`3.69% / 3.26% / 4.66%`）**；
- **历史事实透明披露与洁净度**：138/138 `execution.json` 与环境变量 100% 核对一致，真实累计 **`29,608.96 card-s`**（超 28,800 上限 `+808.96` / `+2.81%`，因早期实时脚本漏乘多卡系数，发现后即停），`53/54` `verify autonomous` 通过（`0` 封印失配、`54/54 separate`，仅 `PD W2 rep-1` 含 1 次 `alloc_extend_kernel` JIT 加载按停机原则原样留档）；4 个历史受保护目录（56,505 文件）0 变更。

**结论与交接：** 按 `AUTO_ON_PASS` 完成 Phase 13 代码/文档及 Phase 14–28 规划分层显式提交，将 `origin` 切至标准 SSH（`git@github.com:Entwinedime/Prologue.git`）并成功推送全部 11 笔提交至 `origin/physics-modeling-and-modernization`；**触及 Phase 13 收官停止屏障**，全部短命 Worker 已清理，向用户完整汇报 Phase 10–13 成果并等待确认启动 Phase 14。
