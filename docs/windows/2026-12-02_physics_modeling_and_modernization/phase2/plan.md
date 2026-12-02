# Phase 2 详细执行计划 — 解耦式物理性能层闭包（Closure A）

**状态**：Step 3 已定稿（`p2-plan-merge-gemini` 独立核验合入 `plan.gpt-suggestions.md` 并已删除临时建议稿），就绪进入 Step 4 实现（`p2-impl-gpt-r1`）。

- **仓库与基线**：`/home/prologue`，分支 `physics-modeling-and-modernization`，起点 `HEAD = a120f95`（Phase 1 已 PASS 收官并推送）
- **负责代码闭包（Closure A）**：`src/shared/` + `src/engine/core/performance/` + `src/python/prologue/host/performance/`（基线 14 文件 / 1,577 行 → 目标 15 个现代文件，Python 端 6→5 合并瘦身，C++ 核心 3 对头文件零 JSON）
- **最小外部适配边界**：根 `CMakeLists.txt`、`src/engine/CMakeLists.txt`、`pyproject.toml`；C++ 极薄接线 8 文件（`service_times.{hpp,cpp}`、`timing.hpp`、`execution_trace.cpp`、`commands.cpp`、`serving.{hpp,cpp}`、`sglang/serving.cpp`）；Python 极薄接线 12 文件（CLI/发布/资格/验证单点适配，不越界触碰 Phase 3–6 闭包重构职责）
- **宏观指导输入**：[../phases/phase-2-performance-layer-closure.md](../phases/phase-2-performance-layer-closure.md) · [../phase1/report.md](../phase1/report.md) · [../phase1/reviews/review-r2.md](../phase1/reviews/review-r2.md)
- **协作规程与工程宪法**：[../swarm-workflow.md](../swarm-workflow.md) · [../../../../AGENTS.md](../../../../AGENTS.md) · `.agents/skills/{modern-cpp,python-dev,codebase-design,ponytail}`

---

## 一、Big Picture 与第一性原理架构设计（Top-Down First）

### 1. 现状根因诊断（基于 Closure A 全量源码与冻结 M1/M2 发布库核查）

在基线 `a120f95` 下，冻结 M1 `qwen8-tp2` 发布库中 `tp_rank=0` 有 **97.9%（1,257/1,284）**、`tp_rank=1` 有 **97.4%（1,249/1,282）** 退化为 `bounded_curve` 常量/折线表；`qwen8-tp2/tp4/tp8`、`mistral7-tp2` 甚至同一部署的 rank 0 与 rank 1 之间共享率为 0。其结构性根因有六条：

1. **身份与整棵执行模板树绑死**：`fitting.py:L22,42` 与 `work_costs.cpp:L88-136` 以整份 `TemplateDefinition` 规范 JSON + `(interval, phase, transport)` 作为模型主键，且 `WorkCosts` 仅在完全相等的单个 worker `domain`（含 `tp_rank`/`model`/`worker_roles`）内查找。同一硬件算子换模板、换 rank、换 TP 或换模型即沦为全新未知对象。
2. **物理模型族极度贫瘠且 OLS 负截距误杀**：`src/shared/cost_families.json` 仅定义 3 条单轴线性族（`startup_transfer`/`attention_pairs`/`layer_tokens`）；`backends.py:L125` 采用无约束最小二乘，遇微小噪声导致 `startup < 0` 或弱斜率即直接丢弃整条物理模型；`models.py:L66-91` 按 `coordinates[1:-1:2]` 留出内部坐标（要求比较轴至少 3 个唯一坐标以产生 ≥1 个内部留坐标），留出检验点又被全轴训练 `bounds` 过滤，叠加训练/全量拟合不合格与 `BoundedCurve` 默认单 knot 常量退路，几乎所有区间最终退化为常量/折线。
3. **无关高维死盒子与空边界静默放行并存**：`models.py:L38-43` 对作用域全部原始特征轴无差别计算 `min/max` 写入 `bounds`（常量区间也挂满 7 个无关作用域轴）；`service_model.cpp:L144-150` 对 `bounds` 内每条轴做硬拦截，使超短训练窗长度/并发的仿真迅速触发 `cost_gap`；反之对空 `bounds: {}` 模型循环 0 次静默放行，形成安全漏洞。
4. **MoE AllToAll 自环脏特征与集合通信/搬运字节口径失真**：`work_features.cpp:L40-50` 将本卡自环行混入 `collective.peer.<rank>.{send,receive}_rows` 并强制全部 peer 轴同时落在训练包络内；集合通信未建立跨端统一的载荷字节公式，D2D 单份载荷 `payload_bytes` 与 Phase 1 读写流量 `2 × payload_bytes` 口径易混淆。
5. **跨语言重复解析、热路径堆多态与兄弟猜忌防御膨胀**：`service_model.hpp`/`work_costs.hpp`/`work_features.hpp` 直接且通过 `graph.hpp` 传递包含 `<nlohmann/json.hpp>`；`ServiceCosts::bind` 每次绑定重复解码 JSON；`ServiceModel` 使用小闭集虚继承堆分配（`unique_ptr`），热路径用 `std::map<std::string, double>` 红黑树查表；`service_model.cpp:L30-110` 与 `work_costs.cpp:L47-73` 对同仓 Python 产出的 `costs.json` 叠加约百行重复盘查；`registry.py:L140` 在模块导入期执行磁盘 I/O，`backends.py`/`models.py`/`requirements.py` 充斥 `type(x) is not int` 等同仓兄弟猜忌校验。
6. **实测环境硬约束（已核实）**：`prologue-modeling:ubuntu24.04` 为 **GCC 13.3.0 + CMake 3.28.3 + Python 3.12.3 纯标准库环境（无 `numpy`/`scipy`/`pytest`）**；`prologue-sglang`/`prologue-control` 为 **Python 3.11**（默认镜像均未预装 `prologue.host.performance`，源码校验需显式挂载 `PYTHONPATH=src/python`）；宿主机 `ruff` 位于 `/root/.local/bin/ruff`。Python 性能层内核必须坚持 **Python 3.11 兼容 + 100% 纯标准库**。

### 2. 目标全局架构（双主线并重）

Phase 2 建立彻底解耦的 **四层物理性能架构**，并立下全仓现代 C++23 / Python 3.11 工程标杆：

```text
               [ Single Source of Truth: src/shared/performance_catalog.json ]
                    ├──► CMake codegen (src/shared/generate_catalog_header.py)
                    │      ──► generated/core/performance/catalog.hpp (constexpr enums/tables)
                    └──► Python explicit loader (host/performance/catalog.py, zero import-time I/O)

[外部 v2 costs.json] ──► performance_io.cpp (唯一 JSON 边界，一次性解码建不变量)
                              │
                              ▼
                  Immutable CostLibrary (单次解码共享快照)
                   ├── AxisTable (内置 AxisId + 快照级动态轴 intern 表)
                   ├── Tier 1: shared_models.hardware_global  ──┐
                   ├── Tier 2: shared_models.topology_link    ──┼─► 统一快照级 ModelRef 命名空间
                   └── Tier 3: domains[].models (config_private)┘
                              │
       ┌──────────────────────┴────────────────────────┐
       ▼                                               ▼
  WorkCosts (每 worker/query group 轻量视图)       cost-points 直接求值
       ▲                                               ▲
       │ Closure A 适配入口 describe_work(...)         │
[CoarseGraph 实例化区间 / Phase 5 原语标注 / 协议服务]  [传统区间点或原语/组合 WorkDescriptor]
       │  (FeatureVector: 缺失轴 != 0; 排除自环行; 统一字节口径)
       ▼
  ServiceModel (纯 C++23 std::variant + std::visit, 零 JSON, -ffp-contract=off)
       ├──► Covered / Extrapolated ──► checked int64_t ns + ExtrapolationLedger (按模型/分区+轴记账)
       └──► Gap (std::expected)    ──► CostGapInfo (保留复现字段 + 失败步/原语/分区明细)
```

### 3. 三个关键架构接缝的“二次设计（Design It Twice）”与闭环契约

遵循 `codebase-design/DESIGN-IT-TWICE.md`，在实现前锁定三个高影响接缝的最简深模块方案与调用链契约：

#### 接缝 A：`WorkDescriptor` 表达与真实图到性能层的适配入口（Closure A 拥有）
| 维度 | 方案 A1：仅单原语（拆粗节点为细图区间） | **方案 A2：统一 `WorkDescriptor{steps}` + Closure A 图适配入口 `describe_work(...)` —— 选定** |
| :--- | :--- | :--- |
| 接口深度 | 执行图被迫膨胀为算子级微节点，侵入 `core/graph` 与 `core/templates` | **最浅接口、最深实现**：单一 `evaluate_descriptor(work, policy)` 同时服务单原语（`steps.size()==1`）、同流串行组合、协议服务与未标注残余区间 |
| 因果语义 | 易与事件图粒度耦合 | 仅聚合确证**同流串行**且具备融合边界的本地算子；collective rendezvous、跨流并发与通信计算重叠严格留给 `CoarseGraph` 因果边 |
| 跨 Phase 衔接 | Phase 5 必须重写图投影粒度 | Phase 5 SGLang 观察层只需在图作用域/区间上附着原生 `WorkDescriptor`，性能层零返工 |

- **真实图适配入口（`work_features.{hpp,cpp}`）**：显式定义 `describe_work(const CoarseGraph&, std::size_t work_index, const DomainContext&)`（输入实例化区间、来源及运行上下文），严格界定 Phase 2 能从现有 `CoarseGraph` 可靠推导的范围与诚实边界：
  1. **Phase 2 现有图可可靠映射至共享 Tier 1/2 的工作**：
     - `WorkKind::Collective` 且为明确 HCCL 集合操作（`all_reduce`/`all_gather`/`reduce_scatter`）、具备 `NpuCommunicator` 与端口 `dtype`/`shape` 且**物理拓扑放置已知**（由显式外部放置或 `topology_link` 提供）时，映射到 Tier 2 `hccl_allreduce`/`hccl_allgather`/`hccl_reducescatter`（若缺失物理拓扑放置，禁止臆测同/跨 NUMA，诚实留在 `config_residual` 或未解析拓扑缺口）；`all_to_all` 仅在明确 `hccl_a2a` 后端且具备同口径特征时映射 `ep_alltoall`，**严禁将 SGLang DeepEP 融合 `dispatch`/`combine` 误归 `hccl_a2a`**。
     - `WorkKind::Transfer` 且带 `TensorCopy`（`operation == "local_copy"`）：仅在 `direction == "device_to_device"` 且缓存形态已知时映射 Tier 1 `local_d2d`；H2D/D2H 仅在 `memory_kind`/`numa_locality`/`timing_basis` 可证明时映射 Tier 2 `host_transfer`（现有 M1 `torch.Tensor.cpu/to/tolist` 无页类型与 NUMA 证明时诚实留在 `config_residual`）。
     - 未来 Phase 5 或测试在图上显式附着的 `WorkDescriptor`（如带精确 `(M, N, K)`、dtype、布局与融合形态的算子或同流串行组合）：直接按声明原语步路由。
  2. **现有未标注区间诚实保留在统一 v2 `config_residual` / `host_interval` 路径**：对现有 M1/M2 图上无原语标注的 `layer`/`attention`/`embedding`/`segment` 等区间，**严禁**从粗糙作用域参数反猜 GEMM `(M, N, K)` 或融合形态；全部通过同一套 v2 物理求解器与透明外推机制落在 `config_residual`（或 `WorkKind::Host` 的 `host_interval`）。
  3. **协议服务与样本提取一致性**：`CpuMessages` 与 `NativeController` 通知继续通过 `ServiceTimes::external` 按各自协议 `identity` 路由，绝不因 `WorkKind::Transfer` 误归物理 D2D/H2D；`work-identities` 与 `WorkCosts::timing` 共用同一提取语义，区间特有描述与 `WorkCoordinates` 的 scope 级坐标缓存解耦，避免同 scope 下不同区间互相覆盖。

#### 接缝 B：三档共享快照 `CostLibrary`、确定性路由与统一 `ModelRef` 契约
| 维度 | 方案 B1：引擎新增三套文件参数或每域重解析 JSON | **方案 B2：单一 v2 快照 `costs.json` + 边界一次性解码 `CostLibrary` + 轻量 `WorkCosts` 视图 —— 选定** |
| :--- | :--- | :--- |
| 契约与性能 | 多文件冲击原子发布与挂载；现有 `ServiceCosts::bind` 每绑定一次重读 JSON | **单一当前契约（`schema_version: 2`）**，删除旧 v1 解码器与 `ServiceModelRegistry` 历史壳；`performance_io.cpp` 一次性解码为不可变 `CostLibrary`（持有 Tier 1/2 共享表、Tier 3 私有域表与快照动态轴 intern 表），各 worker/query group 仅绑定轻量索引 `WorkCosts` |
| 单一事实源 | JSON 目录与 Python `StrEnum` 两份手工同步 | `src/shared/performance_catalog.json` 是原语名、轴名、默认 tier、分区键顺序与规范参数的**唯一事实源**；CMake 生成 `catalog.hpp`，Python 通过显式 `load_catalog()` 读取（仅保留极小闭集 `ShareTier`/`ModelForm` 枚举，不手工复制 18 个原语与轴清单） |

- **确定性路由、缺失轴区分与模型引用不变量**：
  - **缺失轴 ≠ 0**：`FeatureVector` 对内置 `AxisId` 采用 `std::array<std::optional<double>, kBuiltinAxisCount>`（或存在位图 + 定长数组），动态轴基于快照 `AxisTable` 映射，在类型结构上彻底区分“特征未提供”与“值为 0.0”。
  - **确定性分区匹配（零静默降级）**：已识别/标注的原语按目录声明的 `tier` 与完整 `partition_keys` 精确匹配；匹配失败返回精确 `CostGap`（绝不静默回退到 `config_residual`）。`config_residual` 仅用于明确的未标注区间。
  - **`--shared` 合并去重与冲突拒绝**：多份共享资产合并时，相同 `(tier, primitive, partition)` 且模型参数一致则幂等去重；参数冲突则立即报错拒绝，消除输入顺序敏感性。
  - **统一 `ModelRef` 与追踪零开销**：`CostLibrary` 为每条共享/私有模型分配快照内唯一 `ModelRef`（如 `{ShareTier, uint32_t index}` 或统一单调 ID）；`GraphTiming::model_bindings` 仅在 `record_bindings == true` 时记录（单步存单引用、组合工作保留各步引用，关闭追踪时零分配）。

#### 接缝 C：离线重拟合、共享库构建与正式发布链
| 维度 | 方案 C1：另写独立平行脚本或新建顶层命令域 | **方案 C2：沿用正式 `prologue cost fit` 与 `prologue library publish` 极简扩展 —— 选定** |
| :--- | :--- | :--- |
| 命令面 | 造平行工具链，违背 `outline.md` §三.2 | ① `prologue cost fit` 将 `--samples` 改为可选（默认空），新增 `--primitive-samples <path...>` 与 `--shared <costs.json...>`；无 `--samples` 且无 `--demand`/`--gap` 的纯原语/纯共享构建跳过框架 `AdapterRegistry` 路由与 `reuse` 回调；<br>② `prologue library publish` 新增 `--from-release <dir> --costs <costs.json>`（`LibraryRelease.publish_from_release`），复用冻结模板与新拟合 v2 成本正式产出可由 `prologue predict run` 直接消费的不可变 release |
| 证据与缓存一致性 | `FittedCosts.publish` 丢失共享资产、`PredictionProcess.basis` 忽略共享变更 | 唯一 v2 `FittedCosts.publish` 路径统一处理空库、纯共享库与混合库（保留/重定位原语训练引用与 `shared_models`）；`LocalLibraryIncrement.costs` 增量拟合保留既有 `shared_models`；`LibraryRelease.shared_cost_identity` 显式纳入 `PredictionProcess.basis`，确保仅更换共享库也会使依赖预测与缺口重算 |

---

## 二、抽象原语注册表、物理模型族与三档共享域契约

严格依据 **Phase 1 Ascend 910B3 实测报告**（[../phase1/report.md](../phase1/report.md) §2–§4）与 **Round 2 审查结论**（[../phase1/reviews/review-r2.md](../phase1/reviews/review-r2.md) §2, §4）制定 `src/shared/performance_catalog.json`。

### 1. 数学求值闭集与 Python↔C++ 逐位一致契约（`ModelForm`）

所有求值统一采用 IEEE-754 binary64（CMake 确保 `-ffp-contract=off` 覆盖全部执行求值的 C++ TU），**wire `terms` 以有序数组编码并直接决定两端逐项乘加顺序**（显式 `value += x * rate`，严禁重排）：

| `ModelForm` | 数学表达与精确计算顺序 | 构造期不变量（外部解码一次建立） | 外推行为（受 `ExtrapolationPolicy` 控制） |
| :--- | :--- | :--- | :--- |
| **`constant`** | $t = \text{service\_ns}(c_0),\ c_0 \ge 0$ | 二选一：① `axis_free = true`（真无参，支撑为空）；② 非空 `observed_support`（平直拟合观测驱动轴） | `axis_free` 恒为 `InSupport`；有 `observed_support` 超界按 `constant_assumption` 受控外推并记账 |
| **`affine`** | 按 wire `terms` 顺序累加 $v = c_0;\ \text{for }(a, r) \in \text{terms}: v \mathrel{+}= x_a \cdot r$，输出 $\text{service\_ns}(v)$ | 非空有序 `terms`，每项内嵌 `(axis, rate > 0, SupportRange[lo, hi])`；拟合期已剔除零系数轴 | 物理正斜率外推（要求非负输入且非零锚点）；超界写入 `ExtrapolationLedger` |
| **`piecewise_affine`** | 按 `regime_axis` 选择首个满足 $x_r \le \text{max\_value}$ 的有序分段（末段无上界），求值段内 `constant` 或 `affine` | 非空有序 `segments`（`max_value` 严格递增），每段自带合法 `body` 与 `regime_support[lo, hi]` | 若 $x_r$ 落入首/末段之外**或相邻分段 `regime_support` 之间的未测过渡空带**，均按外推/过渡带处理（`Strict` 拒绝，`Controlled` 受控评估并记账） |
| **`bounded_curve`** | 1D 折线插值：精确命中节点直接返回整数 `knot.ns`；否则 $\text{service\_ns}(y_1 + (y_2 - y_1)(x - x_1)/(x_2 - x_1))$ | `knots` 严格递增且 $n \ge 2$，支撑即 `[knots.front().x, knots.back().x]`，不可能空边界 | **永不外推**：超界一律返回 `OutOfSupport`（`CostGap`） |

- **串行组合 `WorkDescriptor` 累加与舍入语义**：逐原语步经 `service_ns`（round-half-to-even）舍入为非负 `int64_t` 纳秒后，再执行**溢出检查的整数串行求和**（`__builtin_add_overflow` 拦截 `int64_t` 上溢）。由此保证单步 `WorkDescriptor` 与独立原语求值逐位一致，且总耗时严格等于各组成步整数耗时之和。

### 2. 18 项标准原语注册表、三档共享域与规范物理口径（`src/shared/performance_catalog.json`）

> **设计克制原则**：不引入通用谓词规则引擎；所有适用条件（仅保留有 Phase 1 实证反例的条件，如 `timing_basis`、`distribution_regime`、`numa_locality`、`backend`）均以平直精确相等的 `partition_keys` 表达，随实证升级/降级仅改目录数据，无需改引擎路由逻辑。

| `PrimitiveId` | 默认 `ShareTier` | 首选 `ModelForm` / `regime_axis` | 有效物理特征轴（`axes`） | 作用域隔离与适用条件键（`partition_keys`） | Phase 1 910B3 实证锚点与诚实边界 |
| :--- | :--- | :--- | :--- | :--- | :--- |
| `dense_gemm` | **Tier 1** `hardware_global` | `piecewise_affine` (`m`) | `weight_bytes`, `act_bytes`, `flops` | `hardware`, `dtype`, `layout` | 同 `(N,K)` 88 对比 `1.0000`；`torch.matmul` LM Head 与 `F.linear` 21 对中位比 `1.0020`，Mistral TP2 原生 LM Head 7 点留出中位误差：`dense.linear` `3.03%`（p95 `16.55%`）、`split_low` `4.94%`（p95 `11.23%`）；`M=128` 分段；MoE TP4 小权重（`0.5–5 MiB < 8 MiB`）自动触发下界外推标记 |
| `rmsnorm` | **Tier 1** `hardware_global` | `affine` | `logical_bytes` | `hardware`, `dtype`, `eps_bucket`, `layout` | 冷组 `2.90 µs + 1.80 µs/MiB` |
| `add_rmsnorm` | **Tier 1** `hardware_global` | `affine` | `logical_bytes` | `hardware`, `dtype`, `eps_bucket`, `layout` | 冷组 `2.58 µs + 1.50 µs/MiB` |
| `swiglu` | **Tier 1** `hardware_global` | `affine` | `logical_bytes` | `hardware`, `dtype`, `layout` | 冷组 `3.24 µs + 1.19 µs/MiB` |
| `rope` | **Tier 1** `hardware_global` | `affine` | `logical_bytes` | `hardware`, `dtype`, `fused_mode`, `layout` | 以 `fused_mode` 隔离融合与分离路径，忠实于随 `M` 交叉实证（`M=16` `6.98×` → `M=4096` `0.48×`） |
| `kv_cache_write` | **Tier 1** `hardware_global` | `affine` | `write_bytes` | `hardware`, `dtype`, `page_size` | `r2-attention` 512 MiB 驱逐冷测验证 |
| `local_d2d` | **Tier 1** `hardware_global` | `piecewise_affine` (`payload_bytes`) | `payload_bytes` | `hardware`, `cache_regime` | **规范口径**：统一以单份载荷 `payload_bytes` 为轴（与 `TensorCopy::bytes` 一致，诊断显示有效读写 HBM 带宽 `2 × payload_bytes / t`）；严格仅采冷组（`cache_regime="cold"`），`<=256 KiB` 启动阶梯 `~0.78 µs` vs `>=1 MiB` 冷 HBM `~1232–1271 GB/s`，严防热组 L2 虚高 |
| `hccl_allreduce` | **Tier 2** `topology_link` | `piecewise_affine` (`rank_input_bytes`) | `rank_input_bytes` | `hardware`, `topology_link`, `group_size`, `dtype` | 同 NUMA（`hccl-01`）与跨 NUMA（`hccl-02`）分列；NNLS 自动辨识低段斜率（保留 `hccl-01` 2.47× 斜率，不硬切常数）；按 `(group_size)` 隔离避免假设固定环算法 |
| `hccl_allgather` | **Tier 2** `topology_link` | `piecewise_affine` (`input_shard_bytes`) | `input_shard_bytes` | `hardware`, `topology_link`, `group_size`, `dtype` | **规范口径**：明确为单 rank 输入分片字节（TP8 `64 MiB` 输入分片对应 `512 MiB` 输出，诊断换算总收集/有效速率）；近平台低段自然退化为 `constant` |
| `hccl_reducescatter` | **Tier 2** `topology_link` | `piecewise_affine` (`output_shard_bytes`) | `output_shard_bytes` | `hardware`, `topology_link`, `group_size`, `dtype` | **规范口径**：明确为单 rank 输出分片字节（`rank_input_bytes / group_size`，TP8 `64 MiB` 输入对应 `8 MiB` 输出分片，消除 `131 GB/s` 口径错觉） |
| `p2p_transfer` | **Tier 2** `topology_link` | `affine` | `payload_bytes` | `hardware`, `link_class`, `dtype` | 分离 `p2p-45` 与 `p2p-56`（`~19.2–20.0 GB/s`） |
| `ep_alltoall` | **Tier 2** `topology_link` | `affine` | `remote_total_rows`, `peak_remote_send_rows`, `peak_remote_recv_rows` | `hardware`, `topology_link`, `group_size`, `dtype`, `backend`, `observation_scope` | 严格**排除自环行**（独立保留 `local_rows` 条件）；以 `backend` 隔离实测 `hccl_a2a` 与未实测的 `deepep` 融合路径；以 `observation_scope` 区分全组最慢 rank 观测与单 rank 本地视图，缺全组最慢输入时诚实留缺口 |
| `host_transfer` | **Tier 2** `topology_link` | `affine` | `payload_bytes` | `hardware`, `direction`, `memory_kind`, `numa_locality`, `sync_mode`, `timing_basis` | 以 `timing_basis`（`host_wall` 含 staging vs `device_event`）隔离计时语义；显式隔离 `pageable` 远端 D2H（`+31–33%`）与 `pinned`（`numa_locality="unknown_pinned"`，对应 `move_pages=-14`） |
| `paged_attention` | **Tier 3** `config_private` | `affine` | Decode: `kv_bytes`, `members`, `max_context_kv_heads`; Extend: `causal_head_pairs`, `query_heads`, `kv_bytes`, `members` | `hardware`, `config_id`, `backend`, `phase`, `page_size`, `head_geometry`, `timing_basis`, `distribution_regime` | FA3 `page_size=16` 为 `timing_basis="fa3_api_envelope"`（含 ~430 µs / ~16.2 ms 同步宿主地板，禁止在同期 Host 步重复收费）；CANN `page_size=16` **仅 Extend 失败诚实留缺口**（Decode 有 2 个有效冷点），CANN `page_size=128` Extend 仅 2 个通过冷点，**不可拟合 4 斜率**，仅发布可辨识低维模型或保持 `unmodeled` |
| `moe_grouped_gemm` | **Tier 3** `config_private` | `affine` | `active_experts`, `local_routes`（`max_expert_load` 仅作可选/诊断） | `hardware`, `config_id`, `weight_layout`, `expert_shape`, `distribution_regime` | FRACTAL_NZ 均匀组拟合 `(active_experts, local_routes)`（`distribution_regime="uniform"`）；当前样本无法独立辨识 `max_expert_load` 斜率，实测偏斜尾部可达 `+28.7%` 仅在元数据与报告中诚实披露 |
| `embedding` | **Tier 3** `config_private` | `affine` | `output_bytes`, `row_bytes` | `hardware`, `config_id`, `tp_path`, `shard_position` | 区分 `tp1` 与 `tp_local`（尾 shard `masked_fill_` 局部性），不强制拟合零系数的 `table_bytes` |
| `host_interval` | **Tier 3** `config_private` | `affine` / `constant` | 小候选物理基组（`batch.members`, `batch.query_tokens`, `parameter.dependencies` 等，上限 ≤6 轴） | `config_id`, `role`, `implementation`, `interval_key`, `phase` | 贴合 Phase 1 `host-axes.json` 驱动轴（`prepare_for_extend`/`process_batch_result` 随成员与长度增长，`HostReads`/`send_output` 近常量） |
| `config_residual` | **Tier 3** `config_private` | `affine` / `constant` / `bounded_curve` | 经自由度与共线性筛选的小候选正斜率轴基组（≤6 轴） | `config_id`, `definition_key`, `interval`, `phase`, `transport` | 诚实承载 Phase 5 前未标注模板区间（既有 M1/M2 样本）与小胶水算子，零硬编码特例 |

- **通信/搬运端口到规范字节的跨端唯一公式**：在 `performance_catalog.json` 中固化每个原语的端口映射与 dtype 字节宽转换，并由 Python 观测导入与 C++ `work_features.cpp` 通过同一组金样核对（涵盖 TP8 `64 → 512 MiB` `all_gather`、TP8 `64 → 8 MiB` `reduce_scatter`、`64 MiB` D2D 单份载荷 `64 MiB` / 有效读写流量 `128 MiB`、以及排除本卡自环后的 EP peer rows）。

### 3. 透明受控外推、零锚点防护与外推账本契约（`ExtrapolationPolicy` & `ExtrapolationLedger`）

1. **支持域判定与外推倍率**（对有效支撑 $[lo, hi]$，$0 \le lo \le hi$）：
   - **`InSupport` 诚实定义**：适用分区键（`partition_keys`）完全匹配、**未落入分段间未测过渡空带**，且所有活跃正斜率轴（及 `piecewise_affine` 当段的 `regime_support`）满足 $lo \le x \le hi$（报告须注明边际轴范围不代表联合未测组合已被插值验证）。
   - $x > hi$：若 $hi > 0$，则 `ratio = x / hi`；若 $hi == 0$（训练期该轴恒 0），判定为 **`ZeroAnchorViolation`（强制拒绝，即使 `Controlled` 模式也永不外推）**。
   - $x < lo$：若 $x > 0$，则 `ratio = lo / x`；若 $x == 0$ 且 $lo > 0$，判定为 **`ZeroAnchorViolation`**。
   - **分段间未测过渡空带**：若 `piecewise_affine` 查询值 $x_r$ 严格位于相邻两段训练 `regime_support` 的间隙内（如 `M ∈ (128, 160)` 或 D2D `(256 KiB, 1 MiB)`），不伪标为 `InSupport`，标记为过渡带外推（`Strict` 拒绝，`Controlled` 受控评估并显式写入账本）。
2. **统一极简策略结构（`ExtrapolationPolicy`）与默认生效入口**：
   - `struct ExtrapolationPolicy { ExtrapolationMode mode; std::optional<double> max_ratio; };`（`enum class ExtrapolationMode : uint8_t { Strict, Controlled }`）。
   - **`Strict` 模式**（`cost-points` 默认，固定用于需求检查 `CostRequirements.check`、回采资格 `MeasuredWork.uncovered`、增量发布 `LocalLibraryIncrement`）：仅 `InSupport` 返回 `"covered"`，其余返回 `"outside_sample_ranges"`（或 `"unseen_work"`）。
   - **`Controlled` 模式**（`serve`、`serve-batch`、`work-costs` 默认；`cost-points` 可显式传 `--extrapolation controlled` 用于物理留出/越界诊断；全部命令统一支持 `--extrapolation strict|controlled` 与可选 `--max-extrapolation-ratio <R>`）：
     - `affine` / `piecewise_affine`：满足非负输入、非零锚点且不超过可选 `max_ratio` 时执行物理外推并记账；
     - `constant`：`axis_free == true` 恒 `InSupport`；带 `observed_support` 超界时按 `constant_assumption = true` 记账；
     - `bounded_curve`：**永不外推**，超界直接返回 `OutOfSupport`（`CostGap`）。
3. **按模型/分区维度的单次运行账本（`ExtrapolationLedger`）**：
   - 账本由单次 `ServiceTimes`（或单次 `work-costs`/`cost-points` 调用）独立持有，保证 `serve-batch` 连续作业间自动清零不串账；
   - `ServiceTimes::finish()` 输出 `"extrapolation"`，区分 `work_queries` 与 `step_evaluations`（`in_support`、`extrapolated`、`constant_extrapolated`、`transition_band`），`max_extrapolation_ratio`，以及按 **`(model_ref, primitive, partition_summary, axis)`** 聚合的明细（含 `observed_range`、`queried_range`、`max_ratio`、`count`），避免同名轴的不同 `observed_range` 相互覆盖。

### 4. 非负物理拟合内核算法（纯 Python 3.11 标准库 `solver.py`）与 `--primitive-samples` 规范

1. **观测清洗、切分隔离与中位数聚合**：严格坚持**先划分训练/留出折，再做聚合与选模**（内层交叉验证只消费训练折，跨配置留出完全冻结在拟合之外）；对同坐标训练观测取中位数，保留多 rank / 时钟半径溯源与歧义载荷过滤，剔除常量/零方差候选轴。
2. **单轨相对误差加权精确 NNLS（摒弃无调用方的 Lawson–Hanson 双轨）**：
   - 目标函数：$\min_{\beta \ge 0} \sum_{i=1}^{n} \left(\frac{x_i^\top \beta - y_i}{\max(y_i, 1.0)}\right)^2$，避免 ms 级大载荷淹没 µs 级启动项。
   - **唯一核心算法**：列归一化后，采用与 Phase 1 `fit.py` 同源的**精确活性子集枚举 + 列主元高斯消去**（全局最优、确定性、纯 stdlib ~40 行）。目录内全部物理原语均为低维（≤5 列）；对 `host_interval` 与 `config_residual`，先按目录物理优先级与相关性选取小候选基组（≤6 列），近共线通过主元/秩与残差诊断降维或退回可辨识子集/常量，不为无调用方的高维场景维护第二套求解器。
   - 稀疏有效轴收口：剔除 $c_k \le 0$（或相对贡献 $< 10^{-12}$）的零系数轴；仅严格正斜率轴进入 `AffineModel.terms` 及支撑（零系数轴仅记入诊断字段 `zero_coeff_axes`）。
3. **基于自由度的分段辨识与防过拟合选择（兼容 Phase 1 冻结证据）**：
   - **可辨识自由度准则**（取代硬编码的 `min_segment_points = 4`）：常量段需 ≥1 个独立坐标；含 $k$ 条正斜率轴的仿射段需 ≥ $k+1$ 个线性无关坐标（如 1D 仿射至少 2 个不同载荷坐标，兼容 Phase 1 12 条 HCCL 曲线中 `5+3`/`3+5`/`2+6` 的分段以及冷 D2D `[4, 64] MiB` 2 点 HBM 基线）。
   - **训练折内模型选择**：在训练集内比较 `constant`、`affine`、`piecewise_affine`（仅当 `regime_axis` 存在合法切分且在训练折留坐标误差/复杂度惩罚下较单段显著改善时才选双段，如默认改善门槛 ≥10%；若正则选择结果与 Phase 1 探索切分不同，实证报告须在相同冻结训练/留出切分下并列展示单段与分段留出误差）。样本不足以辨识任何斜率时诚实收口为带 `observed_support` 的 `ConstantModel`（或无独立覆盖时 `unmodeled`）。
   - `bounded_curve` 仅作为 `config_residual`/`host_interval` 在非单调/强非线性场景下经训练折留坐标验证显著优于 `affine`/`constant` 时的受控退路，永不覆盖物理原语。
4. **规范 `--primitive-samples` JSON 契约**：
   - `prologue cost fit --primitive-samples <path...>` 仅接收单一干净 JSON 文档：`{"schema_version": 2, "records": [{"primitive", "partition", "features", "observations_ns", "split": "train"|"holdout", "provenance": {"campaign", "file", "row", ...}}]}`（拟合仅消费 `split == "train"`）。
   - Phase 1 异构原始 JSONL（`r2-*` 过滤、3 条队列重试替换、4 条无效 CANN 剔除、多 rank 最慢窗对齐、`logits` 留出隔离等）的离线转换脚本放于 `data/physics-probing/phase2/`，**不侵入 `src/python/` 核心源码**，确保核心包保持纯洁且所有 Phase 1 训练集可通过正式 CLI 完全复现。

---

## 三、第二重点：Closure A 全闭包 14 旧文件逐一现代化、瘦身与去防御蓝图

严格遵循 `swarm-workflow.md` §4.1 与 `.agents/skills/{modern-cpp,python-dev,codebase-design,ponytail}`，Closure A 全部 **14 个旧文件 100% 逐一处置、不留死角**，成为全仓现代代码样板。

### 1. Closure A 完整文件处置矩阵（14 旧文件 → 15 个现代文件）

| 原文件（基线行数） | 处置动作 | 目标文件 | 核心架构与现代化改造要点 |
| :--- | :--- | :--- | :--- |
| `src/shared/cost_families.json` (15) | **替换并删除** | `src/shared/performance_catalog.json` + `src/shared/generate_catalog_header.py` | 跨语言唯一事实源：声明 `schema_version=2`、3 档作用域、4 种求值形式、18 种原语、规范字节映射与标准轴表；CMake 构建期生成 `catalog.hpp` |
| `src/engine/core/performance/families.hpp.in` (5) | **删除** | *构建产物 `generated/core/performance/catalog.hpp`* | 删除运行时 `Json::parse(published_family_contracts)`；改为纯 `constexpr` `enum class`（`ShareTier`/`ModelForm`/`PrimitiveId`/`AxisId`）与查表函数 |
| `src/engine/core/performance/service_model.hpp` (40) | **重写现代化** | `src/engine/core/performance/service_model.hpp` | **直接与传递包含零 `<nlohmann/json.hpp>`**；值语义 `std::variant<ConstantModel, AffineModel, PiecewiseAffineModel, BoundedCurveModel>` 取代虚继承堆分配；`std::expected<ModelEvaluation, ModelGap>` 区分业务缺口与逻辑错误；`ExtrapolationPolicy` + `SupportRange` 类型化 |
| `src/engine/core/performance/service_model.cpp` (152) | **重写现代化** | `src/engine/core/performance/service_model.cpp` | 彻底移除 JSON 解析与 70+ 行重复防御；实现按 wire `terms` 顺序穷举 `std::visit` 求值、过渡空带与零锚点拦截、`-ffp-contract=off` 舍入对齐 |
| `src/engine/core/performance/work_features.hpp` (72) | **重写现代化** | `src/engine/core/performance/work_features.hpp` | **直接与传递包含零 `<nlohmann/json.hpp>`**（前置声明 `CoarseGraph`/`GraphWork`/`Resource`，不 `#include "core/graph/graph.hpp"`）；删除虚基类 `FeatureValues`；引入值语义 `AxisTable`、`FeatureVector`（`std::optional<double>` 区分缺失与 `0`）、`ScopePartition`、`PrimitiveStep`、`WorkDescriptor` 与 `describe_work(...)` 适配声明 |
| `src/engine/core/performance/work_features.cpp` (147) | **重写现代化** | `src/engine/core/performance/work_features.cpp` | 仅在 `.cpp` 侧读取 `CoarseGraph` 与 `ScopeInfo::work` JSON；实现 `describe_work(...)`；修复 MoE AllToAll 自环行污染；落地规范通信/D2D 字节公式；区间特有描述与 `WorkCoordinates` scope 缓存隔离 |
| `src/engine/core/performance/work_costs.hpp` (81) | **重写现代化** | `src/engine/core/performance/work_costs.hpp` | **直接与传递包含零 `<nlohmann/json.hpp>`**（前置声明 `CoarseGraph`/`TemplateInterval` 等；`CostGap` 异常与 JSON 编解码迁出至 `performance_io.hpp`）；定义一次性解码的不可变 `CostLibrary`、`ModelRef`、轻量绑定视图 `WorkCosts`、`ExtrapolationLedger`、`CostGapInfo` 与 `evaluate_descriptor` / `timing` / `external` 深接口 |
| `src/engine/core/performance/work_costs.cpp` (279) | **重写现代化** | `src/engine/core/performance/work_costs.cpp` | 删除 `RecordedFeatures` 虚包装、`validate_binding` 与每域重解析 JSON；实现同流串行 `WorkDescriptor` 溢出检查累加、确定性 Tier 1/2/3 分区路由（无静默降级）、统一 `ModelRef` 记录与按 `(model_ref, axis)` 外推记账 |
| *(新增边界壳)* | **新增薄 I/O 壳** | `src/engine/core/performance/performance_io.{hpp,cpp}` | Closure A 内**唯一触碰 `nlohmann::json` / `JsonValue` 的边缘模块**：一次性解码 v2 `costs.json` 为 `CostLibrary` 并建立形状/排序/引用不变量；实现 `cost-points` 批量求值（支持传统区间点与原语/组合 `WorkDescriptor` 直查、支持 `ExtrapolationPolicy`）、`CostGap` 异常构造（保留复现字段并附加步级明细）、`work-identities` 特征序列化与 `extrapolation` 摘要输出 |
| `src/python/prologue/host/performance/__init__.py` (0) | **补齐显式导出** | `src/python/prologue/host/performance/__init__.py` | 导出核心强类型契约与入口，零导入期磁盘 I/O 与副作用 |
| `src/python/prologue/host/performance/registry.py` (140) | **合并重塑并删除** | 合并入 `src/python/prologue/host/performance/catalog.py` | **彻底消除导入期磁盘 I/O（`service_models = ...`）**与 3 层薄壳；仅保留 `ShareTier`/`ModelForm` 小闭集 `StrEnum`，原语/轴/分区顺序全部由显式 `load_catalog()` 从 `performance_catalog.json` 单一事实源加载（同时兼容源码树、`--target` 与前缀安装）；落地不可变 `@dataclass(frozen=True, slots=True)` 领域类型与 `match` + `assert_never` 穷举求值 |
| `src/python/prologue/host/performance/backends.py` (167) | **合并重塑并删除** | 合并入 `src/python/prologue/host/performance/solver.py` | 删除 `ModelBackend` `ABC` 与无约束 OLS 负截距丢弃；落地单轨纯标准库相对误差加权精确活性子集 NNLS、自由度分段辨识与稀疏有效轴收口 |
| `src/python/prologue/host/performance/models.py` (99) | **合并重塑并删除** | 合并入 `src/python/prologue/host/performance/solver.py` | 删除全轴 `bounds()` 死盒子与 `type(ns) is not int` 兄弟防御；观测中位数聚合、歧义载荷过滤、训练折模型选择全部纯函数化、强类型化 |
| `src/python/prologue/host/performance/fitting.py` (152) | **重写深化** | `src/python/prologue/host/performance/fitting.py` | 纯核心（`fit_primitive_records`、`fit_domain_costs`、`merge_shared_models` 同内容去重/冲突拒绝）与唯一 v2 发布外壳（`FittedCosts.publish` 统一处理空库/纯共享库/混合库并保留原语溯源）彻底分离 |
| `src/python/prologue/host/performance/requirements.py` (228) | **重写现代化** | `src/python/prologue/host/performance/requirements.py` | 补齐 Python 3.11 强类型签名；移除 `type(interval) is not int` 内部防御；`CostRequirements.query` 与 `MeasuredWork.uncovered` 全部切到完整 v2 资产（含 `shared_models`），支持显式 `extrapolation` 策略（需求/资格固定 `Strict`）；`report()` 改用按需 `load_catalog()` |

### 2. 极简防线与去冗余防御清单（删什么 vs 守什么）

| 类别 | 具体处置 | 归属与理由 |
| :--- | :--- | :--- |
| **坚决裁撤（同仓兄弟猜忌与历史冗余）** | ① 删除 `WorkCosts::validate_binding`（重验同仓 Python 绑定规则）；<br>② 删除 `service_model.cpp` 中 70+ 行针对同仓自产 JSON 的重复排序/单调/范围盘查；<br>③ 删除 `work_costs.cpp` 对自产 `costs.json` 的重复 definition/external/phase 唯一性防御抛错；<br>④ 删除 `backends.py:L95`、`models.py:L17`、`requirements.py:L18` 中 `type(x) is not int`、`axes.keys() != ...` 内部类型盘查；<br>⑤ 删除 `registry.py` 重复规则冲突与多重包装校验；<br>⑥ 删除 `FeatureValues`/`RecordedFeatures`/`ServiceModel` 虚继承与 `"unknown evaluator"` 兜底抛错（由 `std::variant` + `std::visit` 编译期穷举保证）。 | 外部解码边界一次建立不变量后，同仓内部热路径与兄弟模块无条件互信；坏生产者修生产者，绝不在下游套盾（`AGENTS.md` §1）。 |
| **严守不松（真实外部边界与物理/数学底线）** | ① **外部文件一次性解码边界**（`performance_io.cpp` 加载 `costs.json` 与 `catalog.py` 加载目录 JSON）：校验 `schema_version == 2`、必需顶层键、模型形状/有序分段/节点递增/引用有效与数值有限性，之后构造不可变值类型供热路径零检查消费；<br>② **数学与物理合法性底线**（唯一归属：`service_model.cpp` 与 `solver.py`）：`service_ns` 拦截非有限/负值/超 `int64_t` 溢出；串行累加做 `int64_t` 溢出检查；`SupportRange` 拦截零锚点外推、过渡空带（`Strict`）与 `BoundedCurve` 越界；`--shared` 合并拒绝冲突键；<br>③ **外部 CLI/用户输入边界**：缺失文件或非法命令行选项明确报错退出。 | 守住外部输入安全性与物理/数学因果诚实底线（`ponytail` Never Cut）。 |

### 3. C++23 / Python 3.11 工具链硬红线核对

- **C++23（GCC 13.3.0 / libstdc++）**：使用 `std::variant` + `std::visit`、`std::expected`、`std::optional` monadic、`std::span`、`std::string_view`、`enum class : std::uint8_t`、`[[nodiscard]]`、指定初始化器、`<=>`。**严禁使用** `std::print`/`std::println`、`std::flat_map`、`std::mdspan`、deducing `this` 及任何 C++26 特性。全目标在 `-Wall -Wextra -Wpedantic -Wconversion -Wshadow` 下零警告。
- **Python 3.11（兼容 3.11 与 3.12，纯 stdlib）**：使用内置泛型、`X | Y`、`match`/`case`、`@dataclass(frozen=True, slots=True)`、`enum.StrEnum`、`typing.TypeAlias`、`typing.assert_never`。**严禁使用** PEP 695 `type X = ...`、`typing.override`、Python 3.12 f-string 嵌套引号/反斜杠、`itertools.batched`、`Path.walk`，且**不引入 `numpy`/`scipy`/`pytest` 依赖**。

---

## 四、最小必要外部调用方与构建适配（严守 Phase 2 边界）

仅做保证全仓编译、CTest、发布链、缓存失效与端到端仿真贯通的**极薄接线**，绝不顺手重构 Phase 3–6 闭包文件：

1. **构建与打包（3 文件）**：
   - 根 `CMakeLists.txt`：新增 `enable_testing()`，使根构建目录 `ctest --test-dir <build>` 可直接发现测试。
   - `src/engine/CMakeLists.txt`：`find_package(Python3 REQUIRED COMPONENTS Interpreter)` 调用 `src/shared/generate_catalog_header.py` 生成 `generated/core/performance/catalog.hpp`（依赖同时追踪 JSON 与生成器脚本）；将 `${CMAKE_CURRENT_BINARY_DIR}/generated` 对 `prologue_core` 提升为 `PUBLIC`（供公开性能头包含 `catalog.hpp`）；在 `prologue_core` 加入 `core/performance/performance_io.cpp`；确认 `-ffp-contract=off` 覆盖全部执行数值求值的 TU（如 `service_model.cpp`）；注册 CTest 单测目标 `prologue_performance_tests`。
   - `pyproject.toml`：将 `"share/prologue"` 更新为 `["src/shared/performance_catalog.json"]`。
2. **C++ 直接调用方（8 文件极薄适配，其余调用方零改动）**：
   - `src/engine/core/serving/service_times.{hpp,cpp}`：`ServiceCosts` 边界一次性解码持有 `CostLibrary`，`bind(...)` 构造轻量 `WorkCosts` 视图；`ServiceTimes` 持有单次运行的 `ExtrapolationPolicy`（默认 `Controlled`）与 `ExtrapolationLedger`（确保 `serve-batch` 逐作业自动清零），`finish()` 输出 `"extrapolation"` 摘要；将 `CostGapInfo` 转为保留 `domain/definition/interval/work/features/invocation`（及组合步明细）的 `CostGap` 异常。
   - `src/engine/core/serving/execution/timing.hpp` 与 `src/engine/tools/execution_trace.cpp`：`GraphTiming::model_bindings` 升级为统一快照级 `ModelRef`（支持共享与私有统一命名空间及组合步引用，关闭追踪时零开销）及薄序列化。
   - `src/engine/tools/commands.cpp`、`src/engine/tools/serving.{hpp,cpp}`、`src/engine/adapters/sglang/serving.cpp`：适配 `work-identities`（共用新提取语义）；为 `work-costs`、`cost-points`、`serve`、`serve-batch` 增加极薄 `--extrapolation strict|controlled` 与 `--max-extrapolation-ratio <R>` 选项并透传 `ExtrapolationPolicy`（`cost-points` 默认 `strict`，`work-costs`/`serve`/`serve-batch` 默认 `controlled`）；`cost-points` 同时支持传统区间点与原语/组合 `WorkDescriptor` 直查。
   - `src/engine/core/serving/controller/{cpu_messages,native}.cpp`：保持 `WorkFeatures(Parameters)` 与 `ServiceTimes::external` 兼容签名，**零改动**（确保协议服务不误归物理搬运）。
3. **Python 直接调用方（12 文件极薄适配；`acquisition/costs.py`、`common/cost.py` 与 `sglang/acquisition/` 零改动）**：
   - `src/python/prologue/host/cli/cli.py` 与 `src/python/prologue/host/registry.py`：允许 `prologue cost fit` 在无 `--samples` 且无 `--demand`/`--gap`（纯原语/纯共享构建）时跳过框架 `AdapterRegistry` 路由，仅在需要时装配 `reuse` 回调。
   - `src/python/prologue/host/cli/commands/cost.py`、`src/python/prologue/host/acquisition/options.py`、`src/python/prologue/host/acquisition/fitting.py`：`prologue cost fit` 将 `--samples` 改为可选，新增 `--primitive-samples <path...>` 与 `--shared <costs.json...>`；`FitCosts.qualify` 传递完整 v2 `cost_asset()`（使 `acquisition/costs.py` **零改动**自动升级）；`FitCosts.assess` 对齐统一 `cost-points` 点结果语义。
   - `src/python/prologue/host/libraries/release.py`、`src/python/prologue/host/cli/commands/library.py`、`src/python/prologue/host/libraries/increment.py`：`LibraryRelease` 新增 `shared_cost_identity`、更新 `summarize()` 统计 v2 `form`/`primitive`/`support` 与 `shared_models`，并增加极薄 `library publish --from-release <release> --costs <costs.json>`（`LibraryRelease.publish_from_release`）复用冻结模板 + 新拟合 v2 成本正式产出不可变 release；`LocalLibraryIncrement.costs` 增量拟合时保留既有 `shared_models` 并向 `demand.query` 传递完整 v2 资产（固定 `Strict`）。
   - `src/python/prologue/host/workflow/prediction.py`（及 `workflow/options.py` / `cli/commands/predict.py` 极薄可选转发）：将 `release.shared_cost_identity` 纳入 `PredictionProcess.basis`（确保仅更换共享库也会使依赖预测与缺口缓存失效）；按需透传可选外推选项。
   - `src/python/prologue/host/acquisition/replenishment.py`、`src/python/prologue/verification/core/envelope.py`、`src/python/prologue/verification/fixed/fixed_graph.py`：传递完整 v2 `costs` 对象而非 `costs["domains"]`；`FixedPerformance` 在 `work-costs` 与 `cost-points` 间显式使用同一外推策略（杜绝同一次固定图验证混用两套支持域语义）。

---

## 五、分步实施顺序（供 Step 4 实现参考）

1. **Step A（单一事实源与代码生成）**：编写 `src/shared/performance_catalog.json` 与 `src/shared/generate_catalog_header.py`，删除 `src/shared/cost_families.json` 与 `src/engine/core/performance/families.hpp.in`，更新根 `CMakeLists.txt`、`src/engine/CMakeLists.txt` 与 `pyproject.toml`，验证 CMake 配置与 `catalog.hpp` 生成通过。
2. **Step B（C++23 纯核心与薄 I/O 边缘）**：实现 `service_model.{hpp,cpp}`、`work_features.{hpp,cpp}`、`work_costs.{hpp,cpp}` 与 `performance_io.{hpp,cpp}`；完成 8 处 C++ 极薄接线；在 `prologue-modeling:ubuntu24.04`（`--runtime runc --network none`）完成 Release 构建、Debug+ASan/UBSan 构建、`ctest --test-dir <build> --output-on-failure` 与传递包含零 JSON 核查。
3. **Step C（Python 3.11 纯核心与薄外壳）**：实现 `catalog.py`、`solver.py`、`fitting.py`、`requirements.py`、`__init__.py`，删除 `backends.py`/`models.py`/`registry.py`；完成上述 Python 极薄接线；验证 `ruff check`、Python 3.11/3.12 源码导入零磁盘 I/O、独立安装路径 `load_catalog()`、Python↔C++ 逐位一致金样、`CostGap` 回采往返与 `MeasuredWork.uncovered` 物理 peer 检查。
4. **Step D（Phase 1 物理实证、离线对账、真实图绑定与端到端自主仿真）**：全程在离线隔离容器（`--runtime runc --network none`，零额外 NPU 消耗）内通过 `data/physics-probing/phase2/` 下的离线转换脚本将 Phase 1 原始 JSONL 转为规范 `--primitive-samples`，经正式 `prologue cost fit` → `prologue library publish --from-release` → `prologue predict run` 完成三层验证并落盘事实报告于 `data/physics-probing/phase2/`（受 `.gitignore` 忽略）。

---

## 六、三层实证验证与验收方案

所有编译、静态检查、单测与离线预测均严格在 `--runtime runc --network none` 隔离容器内执行；严禁修改 `data/deprecated/` 历史归档；严禁硬编码倍率、残差补偿表或看测试集调参。

### 1. 构建、静态卫生与跨语言契约单测（快速确定性门禁）
- **C++23 严格构建 + Sanitizers + 根 CTest**（`prologue-modeling:ubuntu24.04`，`--runtime runc --network none`）：
  - Release 构建：`prologue_core`、`prologue_sglang`、`prologue`、`prologue_local_graphs` 全部 0 错误 0 警告。
  - Debug + `-fsanitize=address,undefined` 经根构建目录 `ctest --test-dir <build> --output-on-failure` 运行 `prologue_performance_tests`：覆盖 4 种 `ModelForm`、非字母序多轴 `terms`、精确 `.5` half-to-even 舍入、knot/分段边界与段间过渡空带、两步组合串行累加与 `int64_t` 上溢拦截、零锚点拒绝、`BoundedCurve` 禁外推、`Strict` vs `Controlled` 与 `--max-extrapolation-ratio` 拒绝、缺失轴≠0、MoE 自环行剔除、TP8 `64→512 MiB` AllGather / `64→8 MiB` ReduceScatter / `64 MiB` D2D 字节公式、以及 `--shared` 同内容去重与冲突拒绝。
  - **直接与传递包含零 JSON 门禁**：以预处理器展开（`g++ -E -H` 或等价检查）核实 `core/performance/{catalog,service_model,work_features,work_costs}.hpp` 对 `nlohmann/json` 的直接与传递引用数均为 `0`。
  - **多入口外推策略与 `serve-batch` 重置核验**：对同一超界点检查 `cost-points`、`work-costs`、`serve` 及连续两个 `serve-batch` 作业，确认严格模式返回缺口、受控模式成功并记账、超 `max_ratio` 拒绝，且第二个 `serve-batch` 作业外推账本正确清零。
- **Python 3.11/3.12 静态检查、导入卫生、安装路径与回采接缝**：
  - `ruff check --no-cache src example` 零告警；
  - 挂载只读仓库（`PYTHONPATH=/repo/src/python`）分别在 **Python 3.11**（`prologue-control` 或 `prologue-sglang`，`--runtime runc --network none`）与 **Python 3.12**（`prologue-modeling:ubuntu24.04`）导入 `prologue.host.performance`（`catalog`/`solver`/`fitting`/`requirements`）与 `prologue.host.cli.commands.cost`，验证导入期间磁盘文件打开次数为 `0`；
  - 在临时目录执行打包安装（如 `pip install --no-deps --no-build-isolation --target <tmp>`）并在 checkout 外显式调用 `load_catalog()`，证明安装态 `share/prologue/performance_catalog.json` 可定位；
  - 单元测试覆盖单轨纯 stdlib 精确活性子集 NNLS（含旧 OLS 负截距丢弃回归）、共线轴降维、自由度分段选择、Python↔真实 C++ `prologue cost-points` 逐纳秒金样一致、仿真 `CostGap` 经 `CostRequirements.gap` + `LocalAcquisition.matching` 回到可复现区间，以及 `MeasuredWork.uncovered` 的物理 peer 资格查询。

### 2. Phase 1 Ascend 910B3 实测原语建库、离线 Decode 分量对账与真实图共享验证（离线 CPU）
利用 `data/physics-probing/phase2/` 转换脚本按 Phase 1 筛选规则与冻结训练/留出切分生成规范 `--primitive-samples`（含 `campaign/file/row` 溯源），经正式 `prologue cost fit --primitive-samples ...` 产出 `data/physics-probing/phase2/ascend910b3-shared-costs.json`，全部经真实 C++ `prologue cost-points`（`--extrapolation strict` 与 `--extrapolation controlled`）核验：

1. **Tier 1 全局共享与跨模型/跨 TP 复现**：
   - `dense_gemm` 仅用 Qwen3-8B TP2/TP4 冷组 190 点拟合，通过 C++ 引擎分别报告**新几何留出**（`mistral-tp2`、`mistral-tp4`、`qwen-tp1`、`qwen-tp8`）、**重复几何**（88 对）、**独立原生 `torch.matmul` LM Head 留出**（Mistral TP2 7 点，对照 `review-r2.md` 单段 `3.03%` / `split_low` `4.94%` 基线）与越界组 `moe-tp4`（`0.5–5 MiB < 8 MiB` 在 `Strict` 下拒绝、在 `Controlled` 下全部显式标为下界外推并回报准确倍率 `>= 1.6×`）。
   - `rmsnorm`/`add_rmsnorm`/`swiglu`/`rope`/`kv_cache_write` 核验冷组拟合与 `fused_mode` 分区隔离。
   - `local_d2d` 仅用冷组 `r2-d2d-{0,2,4}` 拟合（基于 `payload_bytes`），核验 `<=256 KiB` 启动阶梯、`256 KiB → 1 MiB` 过渡空带标记与 `>=1 MiB` 冷 HBM 斜率（有效读写 `~1232–1271 GB/s`，`16/256 MiB` 留出低误差且无热组 L2 幻觉）。
2. **Tier 2 同拓扑链路共享与通信分段核验**：
   - `hccl_allreduce`/`hccl_allgather`/`hccl_reducescatter` 按 `hccl-{01,02,0123,01234567}` 与规范分片/输入字节拟合，核验同/跨 NUMA 隔离、并列报告相同冻结切分下的单段与分段留出误差（允许正则选择器与 Phase 1 探索切分存在诚实差异），核验近平台低段退化为 `constant` 而 `hccl-01 all_reduce` 保留低段斜率。
   - `p2p_transfer`、`ep_alltoall`（无自环污染、隔离 `deepep`、`peak_remote_send/recv_rows` 区分热点）与 `host_transfer`（隔离 `timing_basis`、`pageable` 远端 D2H 与 `unknown_pinned`）。
3. **Tier 3 条件隔离与缺口诚实性核验**：
   - `paged_attention` 核验 FA3 `page_size=16` `fa3_api_envelope` 条件包络、CANN `page_size=16` Decode 与 CANN `page_size=128` Extend 稀疏点低维可辨识处理，以及查询 **CANN `page_size=16` Extend** 时诚实返回 `unseen_work` 缺口。
   - `moe_grouped_gemm`（`distribution_regime="uniform"` 并披露偏斜尾部 `+28.7%`）与 `embedding`（区分 `tp1`/`tp_local` 与 shard 局部性）按配置隔离。
4. **离线 Decode 分量对账与真实图共享接缝验证（严格分离）**：
   - **离线组件对账（`decode-reconciliation.json`）**：将同流串行本地计算块（如 MLP 块 `add_rmsnorm → gate_up → swiglu → down`、QKV/Norm/RoPE/KV-write 块）作为合法的同流串行 `WorkDescriptor` 经 C++ `cost-points` 求值，同时将 TP AllReduce 与 logits AllGather 作为独立 collective 原语查询（保留因果边界，不将 collective 混入同流串行 `WorkDescriptor`）；逐项列出 Qwen3-8B（TP2/TP4）与 Mistral-7B（TP2）4 场全部组件的 shape、调用次数、Tier、训练/留出同源关系，加总对照 `decode-reconciliation.json` 非 FA3 设备区间（`11.09–12.22 ms`）。
   - **真实图接缝验证（`work-costs` / `serve`）**：在真实 M1/M2 观察图上执行 `work-costs`（带显式拓扑上下文与共享库），明确证明**同一 Tier 2 共享模型被两个不同模板或 worker（如 rank 0 与 rank 1 或跨配置）实际命中**，同时如实报告旧图上仍走私有 `config_residual` 的未标注区间比例（待 Phase 5 收口）。

### 3. 端到端自主仿真核验（冻结 `base.json` + 正式 v2 发布链 + 盲测封存）
1. **离线重拟合既有 M1/M2 样本并正式发布 v2 Release**（只读读取 `data/deprecated/`，产出落盘于 `data/physics-probing/phase2/libraries/`）：
   - 经正式 CLI：`prologue cost fit --samples <m1/m2 samples...> [--shared ascend910b3-shared-costs.json] --output <costs.json>` → `prologue library publish --from-release <frozen-m1/m2-release> --costs <costs.json> --libraries <v2-release>`，验证 `prologue library inspect` 正常，报告 `qwen8-tp2`、`qwen8-tp4`、`mistral7-tp2`、`qwen30-tp4-ep4` 模型形态分布（同时统计有效支持分布与实际命中分布，`bounded_curve` 死盒子显著收敛）。
2. **使用正确冻结输入（`base.json`，无 `given_work_ns`）执行 6 场隔离 CPU 自主仿真**（`prologue predict run`，`--runtime runc --network none`，匹配 `prologue-control:stage2-qualified-hooks`）：
   - 6 场输入必须使用 `data/physics-probing/phase1/inputs/<name>/base.json`（**严禁使用含 `given_work_ns: 100000` 的 `predict.json`**，因其会绕过 `--costs`）：`long-decode-c1`、`long-decode-c4`、`qwen8-tp4-long-decode-c4`、`mistral7-tp2-long-decode-c4`、`var-concurrency-r4`、`var-concurrency-r8`。
   - 为建立可复核的旧/新对照，同时用基线引擎 `build/baseline-4bd4bca/prologue` 在冻结 M1 release + 同份 `base.json` 下保存旧基线运行状态与首 `cost_gap`（不凭 `given_work_ns` 预检臆断）。
3. **盲测封存、可比参考对照与诚实缺口纪律**：
   - 在读取真机参考前，复用 `PredictionSeal` 封存输入、release、运行策略与预测结果 SHA-256；每场确认 `"duration_basis": "independent_service_costs"`、请求与输出完整性及完整 `"extrapolation"` 账本（或精确 `CostGap`）。
   - **严格区分可比参考集**：仅对**具同配置 3 重复无插桩真机参考的 5 场**（`long-decode-c1`、`long-decode-c4`、`qwen8-tp4-long-decode-c4`、`mistral7-tp2-long-decode-c4`、`var-concurrency-r4`）报告 TTFT / TPOT / 吞吐 / 总耗时偏差与跨并发/跨配置排序；`var-concurrency-r8` **明确标为无真机参考**，仅报告仿真覆盖、外推账本与 `r4`→`r8` 并发敏感性。
   - **反指标绑架底线**：不设“6 场必须零 `cost_gap`”的僵硬数字红线；若某旧区间因缺乏可辨识证据或触及零锚点违例而失败，必须诚实报错并定位根因，严禁为此放宽 `constant_assumption`、取消零锚点防护或注入任何倍率/残差补丁。同时如实披露当前未落地 Phase 3（Host 粗化/轻探针）与 Phase 5（原语标注）带来的旧短窗 Host 碎片与高倍外推特征。

---

## 七、向 Phase 3 的阶段交接契约

Phase 2 完成后向 Phase 3（Closure B：`core/graph` + `src/probes` + `platforms/ascend` + `runtimes/pytorch`）交付：
1. **全仓现代代码样板**：Closure A 全部文件实现纯内核直接与传递零 JSON、一次性边界解码、深模块、强类型、零内部兄弟猜忌防御，C++23 / Python 3.11 风格成为 Phase 3–6 直接参照蓝本；
2. **稳定解耦的性能层与 v2 契约**：`src/shared/performance_catalog.json` + 单次解码 `CostLibrary` + 统一 `ModelRef` + `describe_work` / `WorkDescriptor` 串行原语求值接口 + `ExtrapolationPolicy`/`ExtrapolationLedger` + 正式 `cost fit` / `library publish --from-release` 链路完全就位；
3. **可复用 910B3 共享硬件原语库与诚实可复现的自主仿真基线**：Phase 3 实施 Host 异步突发粗化与轻量探针改造时，可直接在干净的新性能层与可复现 `base.json` 封存基线上检验收益，不再受高维死盒子阻塞。

---

## 八、Step 3 独立核验与定稿修订摘要（`p2-plan-merge-gemini`）

经逐条对照源码、Phase 1 原始/派生资产、`AGENTS.md` 与 `swarm-workflow.md` §4.1，对临时建议稿 `plan.gpt-suggestions.md` 的 15 项建议（13 项设计与调用链 + 2 项可选精修）核验处置如下：

- **全量吸收（12 项：#1–#4, #6, #9–#15）**：补齐 Closure A 图到性能适配入口 `describe_work(...)` 与现有图可靠映射边界（#1）；确立边界一次性解码 `CostLibrary`、轻量 `WorkCosts`、统一 `ModelRef`、缺失轴≠0、确定性路由与单目录事实源（#2）；贯通无 `--samples` 跳过 `AdapterRegistry`、唯一 v2 `FittedCosts.publish`、`library publish --from-release` 与 `PredictionProcess.basis` 共享摘要（#3）；完整迁移 `MeasuredWork.uncovered`、`FitCosts.qualify`、`FixedPerformance` 一致策略并守住协议服务 `external` 路径（#4）；固化 HCCL 分片/输入字节、D2D `payload_bytes`、H2D/D2H `timing_basis`、EP 去自环/隔离 DeepEP 及显式放置拓扑口径（#6）；以自由度分段替代硬编码 `min_segment_points=4`、增补分段过渡空带并撤除“6 场零缺口”硬指标绑架（#9）；冻结 wire `terms` 求值序、逐原语舍入后溢出检查串行求和与 `-ffp-contract=off`（#10）；补齐根 `CMakeLists.txt` `enable_testing()`、`PUBLIC` 生成头目录、核心头传递零 JSON 门禁与 Python 3.11/3.12 源码+安装验证（#11）；拆分离线 Decode 分量对账与真实图共享命中验收（#12）；改用冻结 `base.json`、`PredictionSeal`、区分 5 场有参考 vs `r8` 敏感性并补存基线对照（#13）；修正 §一.1 `models.py:67` 归因与双 rank 基线计数（#14）；**删去无调用方的 Lawson–Hanson 第二算法轨道**，保持单轨精确活性子集 NNLS（#15）。
- **收窄吸收并拦截负向膨胀（3 项：#5, #7, #8）**：吸收 `ExtrapolationPolicy` 最小命令接线与按 `(model_ref, axis)` 记账的逐运行账本，但拒绝引入复杂外推策略配置 DSL 或硬猜任意默认上限（#5）；吸收规范 `--primitive-samples` 契约与修正 `3.03%` vs `4.94%` LM Head 误差引用，但将 Phase 1 异构 JSONL 离线转换脚本严格限定在 `data/physics-probing/phase2/` 避免污染 `src/python/` 核心（#7）；吸收 FA3 `timing_basis`、CANN `page_size=128` 2 点可辨识边界、`page_size=16` Decode/Extend 区分与 MoE `uniform` 诚实披露，但将适用条件收敛为目录内平直精确相等 `partition_keys`，**拒绝引入通用谓词/规则引擎或内部兄弟猜忌防御**（#8）。
