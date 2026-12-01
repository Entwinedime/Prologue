# Stage 0 独立盲审报告（Round 1）—— 原理与最小性检察官 (`reviewer-gemini-a`)

> **审查对象**：`docs/multi-agent-worflow-20261130/global-blueprint.md`（864 行）与 `stages/stage-00/build-receipt.md`（134 行），对照 `docs/review-contract.md`、`stages/stage-00/mandate.md`、`stages/stage-00/spec.md` 及干净基线 `refactor/clean-architecture @ 4bd4bca` 实仓源码与宿主机实测环境。  
> **主审视角**：`D1 目标定义`、`D2 能力完备性`、`D3 原理与方案合理性`、`D4 架构与抽象设计`、`D8 可维护性与可演进性` + 第一性原理最小性 / 最优性反事实追问。  
> **独立性声明**：本报告在不查阅其他两位审查员报告的前提下独立完成，所有指控均锚定精确 `file:line`、数学反例或宿主机只读实证。

---

## 一、总体判断与门控定级

### 1.1 值得肯定的扎实进展（保留不动 / Leave Alone）
1. **全仓分母账本与实仓核验严谨**：`global-blueprint.md` 与 `build-receipt.md` 以 `4bd4bca` 真实 Git 索引的 357 个受控跟踪文件 + 8 个根文件为分母，纠正了规划阶段的多处基线偏差（如 `verification/fixed/` 实际 8 文件、`join-observation` 存在活跃调用、`dlsym` 解析器在 `native_calls.cpp:399` 先于 `string_view` 构造、第四处容器硬杀在 `production.py:144`、`models.py:38` 已存声明轴单点边界等），无业务源码改动，构建收据诚实透明。
2. **多项高价值减法与反过拟合定案落地清晰**：彻底废除 `GraphWork.parts` / `parts_ns` / `secondary_coarsening`、整链裁撤 `verification/fixed/` + `thread_activity.cpp` + `dumper.patch` + `supplement.cpp` + `BatchHostReuse` + `replay` 历史树载荷、双端统一可读最短往返十进制 Canonical Digest v2 并给出可复现黄金向量、明确三模式隔离保护 `latency-only` 盲测真值纯净度。

### 1.2 维度评估与整体门控评级

| 主审维度 | 定级 | 核心短板定位 |
| :--- | :---: | :--- |
| **D1 目标与问题定义** | **`A`** | 聚焦多拓扑闭环预测、去过拟合与正交三层解耦，范围与非目标边界清晰。 |
| **D2 能力与功能完备性** | **`C+`** | 2D Attention/MoE 物理线性域被“盒角”条件实质再锁死；`recipes/scheduler.py` 删表漏接管 `LocalWorkerBinding`（`initialize_workers`）。 |
| **D3 原理与方案合理性** | **`D+`** | **三大原理级硬伤**：① §3.4 Max-Plus 纯结构全称守卫在异步提交管线上数学恒假，且“复合原语”反噬 §6.2 纯物理签名；② §6.3 “盒角支撑”在非矩形物理可行域上不可满足；③ §6.1 `timing` 仍要求不可能获得的 `layout_id` 及易分叉 `ActionId` 跨运行 join。 |
| **D4 架构与抽象设计** | **`C-`** | §2.1 将宿主机 `acquisition/recipes/*` 与 NPU 容器 `observation/*` 强并入单一 `acquisition/collectors.py` 破坏运行隔离；§4.2 把核心引擎管理 IPC 塞入 `sglang_contract.json` 导致依赖倒挂；Stage 1–5 存在多处跨阶段断链。 |
| **D8 可维护性与可演进性** | **`D+`** | §7.1 假定宿主机与 Ubuntu 22.04 (`glibc 2.35`) 同基座并动态链接 OpenSSL 3，在真实宿主机 `openEuler 22.03` (`glibc 2.34` / `OpenSSL 1.1.1m` / `GCC 10.3.1`) 上**实证不可运行**；Stage 2 改写 `cost_families.json` 直接炸毁 Stages 2–4 的现役消费者；§2.1 存在按文件名望文生义误判。 |

> **Stage 0 蓝图整体门控评级：`C`（存在 5 项阻塞后续 Stage 1–6 实施的 `Must Fix` 原理/几何/ABI/架构断链，须在封板前修订蓝图并重审，严禁带伤进入 Stage 1）**。

---

## 二、核心问题深度剖析（按根因归并与根本性排序）

### [A-01] `Must Fix`（D3 / D4）— §3.4 Max-Plus 纯结构全称守卫在异步提交管线上数学恒假，且“复合原语”反噬 §6.2 纯物理签名
- **精确锚点**：
  - `global-blueprint.md:644, 648, 650–658`（§3.4 保护切点、普通 Host、Max-Plus 守卫与 0 ns 声明）
  - `global-blueprint.md:784`（§6.2 `PrimitiveSignature` 与复合原语）
  - 实仓对照：`src/engine/core/graph/projection.cpp:105–120`、`overview-2026-11-30-2110.md:129–150`
- **已证实缺陷与严密数学推导**：
  1. **普遍结构证书在异步管线上无解（Vacuous Coarsening Collapse）**：
     - §3.4 L656 规定突发合并的低成本充分证书为 $r_{i+1} - r_i \le d_i$，要求**“对所有合法输入、入口状态与服务实现同时成立”**，并明令**“证书只用声明保证及原始结构事实，不使用学习后价格或单次实测值作为普遍约束”**，L658 声明**“认证通过的边界时间误差为 0 ns；没有支配证明的点保留约束与服务”**。
     - 考察异步管线 `Control -> Driver -> Device Stream` 上任意两个连续设备工作 $D_i, D_{i+1}$：设其提交锚点 $P_i, P_{i+1}$ 之间存在任意非零宿主/驱动提交服务 $\delta_i \ge 0$，而 $D_i$ 的设备服务时长为 $d_i \ge 0$。由于 Structure Layer（Stage 1）禁止引用任何性能上下界或实测耗时，在纯结构域中 $(\delta_i, d_i)$ 取遍整个 $\mathbb{R}_{\ge 0}^2$。因此全称约束 $\forall (\delta_i, d_i) \in \mathbb{R}_{\ge 0}^2,\; r_{i+1} - r_i = \delta_i \le d_i$ **数学上恒为假**（`F04` 的 $\delta_1 = 20, d_1 = 1$ 即为合法实现之一）！
     - 唯一能纯结构成立的情形仅当 $r_{i+1} \equiv r_i$（严格同一事件，零驱动工作间隔，即 $0 \le d_i$）。就连同算子展开在驱动线程上的两次带非零 `Host` 服务的 SQE 下发都无法满足该证书！至于 L656 提及的“交接 slack 证明”，在异步流上方向恰恰相反：纯结构跨线程因果边 $D_i \to P_{i+1}$ 给出的是 $r_{i+1} \ge r_i + d_i$（同步等待，非突发）。
     - **后果**：若 Stage 1 严格实现 L656，多算子异步突发粗化将退化为空操作，根本无法削减 `76.6%–84.8%` 微秒提交碎片；若 Stage 1 强行合并，就必然暗中违背 L656 引入未声明的耗时启发式。
  2. **“复合原语”与 §6.2 窄物理签名自相矛盾，且驱动空隙规则内部打架**：
     - 若突发合并将一段异构设备算子 $[D_1, D_2, \dots, D_M]$（如 `RMSNorm -> QKV_Linear -> RoPE -> Attention`）合成单个原子 `GraphWork`，按 L644/L656/L784 需将其注册为单个“复合原语”。这会立刻引发两重反噬：① 任何局部拓扑微差都会派生新的复合序列签名，**把已被废除的 `(TemplateDefinition, interval)` 语法切片耦合换皮复活**；② 不同算子依赖正交物理轴（`tokens`、`attention_pairs`、`expert_rows`），揉成单 `GraphWork` 无法复用单算子物理模型，反而逼出高维混合微模型。
     - 同时，L648 要求 `dequeue` 之间的无载荷 `Order` 空隙必须保留为零成本因果边、两侧有真实服务时保留各自原子工作；这与在突发内折叠中间驱动切点直接冲突——蓝图从未定义突发合并后中间 `Control`/`Driver` 宿主区间如何归属或计价。
- **反事实最优替代方案**：
  - 将粗化严格分清**纯结构无损约简**与**性能无关的原子边界**：
    1. **Stage 1 纯结构无损粗化（严格 0 ns 误差、零成本假设）**仅允许两类数学无条件等价变换：① 同通道封闭连续普通 `Host` 段融合（无外部边与无载荷 `Order` 空隙）；② **共享同一释出锚点（$r_{i+1} \equiv r_i$）且同属单个物理原语的多 Kernel 流段折叠**（纯结构恒有 $r_{i+1}-r_i = 0 \le d_i$，且零复合原语污染）。
    2. 若要进一步折叠跨算子异步提交碎片，**严禁在 Stage 1 谎称“纯结构 0 ns 普适证明”**：必须明确二选一——要么（A）保持设备算子为独立物理 `PrimitiveSignature` 原子工作（不跨异构算子合并设备段），只将可证明无气泡或已宣称近似边界的同作用域纯宿主提交开销合并，并将 Max-Plus 气泡下界误差显式记入 `L8` 能力边界与 `verify source`；要么（B）将依赖耗时不等式 $\max(\delta_i) \le \min(d_i)$ 的突发压缩后移至具备物理成本上下界证书的实例化/编译优化层（而非纯结构 Stage 1 投影层）。

---

### [A-02] `Must Fix`（D2 / D3）— §6.3 多维连续有效域“盒角与内部支撑”在物理锥上不可满足，且 `domain_predicates` / `signature.axes` 契约未闭合
- **精确锚点**：
  - `global-blueprint.md:788–789`（§6.2 Causal attention 与 MoE 通信物理约束）
  - `global-blueprint.md:795, 799, 801`（§6.3 `domain_predicates`、`signature.axes` 与“盒角与内部支撑证据俱备”）
  - `global-blueprint.md:689`（§4.2 `cost_families.json` 缺少 `domain_predicates` 声明）
- **已证实缺陷与数学反例**：
  1. **“盒角支撑”在系统最核心的两个 2D 物理线性模型上物理不可达**：
     - §6.3 L801 规定：“多维连续域仅准许有独立联合证据并能用命名物理谓词表达的盒/子域，例如**约定盒角与内部支撑证据俱备。三点三角形无资格放行对角点；若无法认证相应联合域，返回精确点模型。**”
     - **反例 1（Causal Attention `(q, p)`，L788）**：有效坐标满足 $q \ge 1$ 且 $p = q\cdot c + q(q+1)/2 \ge q(q+1)/2$。任意非退化区间 $q \in [1, 4096],\; p \in [1, 8.4\times 10^6]$ 的外接轴盒右下角 $(q_{\max}=4096, p_{\min}=1)$ **违反 $p \ge q(q+1)/2$，在物理上绝不可能存在样本**！左上角 $(q_{\min}=1, p_{\max}=8.4\times 10^6)$ 亦对应不可能观测的 8.4M 上下文。
     - **反例 2（MoE 通信 `(max_peer_rows, off_rank_rows)`，L789）**：有效坐标满足锥约束 $m \le s \le B\cdot m$。外接矩形的两个非对角盒角 $(m_{\max}, s_{\min})$ 与 $(m_{\min}, s_{\max})$ **双双落在物理可行域之外**！
     - 按 L801 现行措辞，这两个最重要的 2D 物理模型要么被全部降级为 `exact_points`（**直接复发 `overview:208–220` 二元模型命中数为 0 的泛化死锁**），要么迫使 Stage 5 突破蓝图自造非标准域规则。
  2. **跨章节字段名漂移与未冻结语法**：
     - L801 要求 `signature.axes == features.axes == bounds.keys`，但 §6.2 L784 的 `PrimitiveSignature` 并不含 `axes` 字段（`declared_axes` 属于 `WorkKey`）。
     - L799–L801 要求 C++ `service_model.cpp` 按 schema 复算 `domain_predicates`（含 `q ≤ k`、`sum ≤ B·max` 及“盒/子域谓词”），但 §4.2 L689 与 §6.3 **完全未定义 `domain_predicates` 的封闭结构、算子白名单与序列化格式**；同时 L799 未明确当 `used_axes ⊂ declared_axes` 时 `coefficients` 的长度与映射键是 `used_axes` 还是 `declared_axes`。
- **反事实最优替代方案**：
  - 对低维多轴模型（本系统实际 $d \le 2$ 或 $3$），放弃“轴对齐盒角”要求，在蓝图中冻结**二选一的可实现精确联合域契约**：
    - **方案 A（2D 物理单形/半空间多边形，零高维凸包风险）**：对于 $d=2$ 坐标面（`attention_tokens_pairs`、`moe_peer_rows`），拟合期计算 2D 整数样本点集的精确凸包边（Andrew 单调链 $O(n \log n)$，纯 `i128` 叉积零浮点误差，每边即一条整数线性不等式 $a_1 x_1 + a_2 x_2 \le c$），外加封闭具名物理不等式（`causal_pairs_lb`: $2p \ge q(q+1)$、`peer_sum_bounds`: $m \le s \le B m$）。C++ 运行期只需遍历有限条线性半空间不等式（全部 `i128` 整数乘加，10 行代码、零求解器、零溢出！），**天然适配非矩形物理锥且严格拦截共线对角线与三点外对角点**；对 $d \ge 3$ 明确要求先重参数化或限定正交设计网格/精确点集。
    - 同步在 §4.2 `cost_families.json` 与 §6.3 补齐 `domain_predicates` 封闭 schema，统一字段名为 `work_key.declared_axes`，并明确 `coefficients` 为按 `used_axes` 键控的映射（求值遍历顺序依 `declared_axes` 过滤 `used_axes`）。

---

### [A-03] `Must Fix`（D7 / D8 / 物理可落地性）— §7.1 Release 引擎“Ubuntu 22.04 / glibc 2.35 + 动态 OpenSSL 宿主直跑”与真实宿主机实证冲突
- **精确锚点**：
  - `global-blueprint.md:437, 504, 823`（删除 `modeling` 镜像、统一 Ubuntu 22.04/glibc 2.35 构建并由宿主直跑、保留 OpenSSL 运行依赖）
  - `stages/stage-00/build-receipt.md:85`（确认宿主机默认 GCC 10.3.1 缺少浮点 `std::to_chars` 与 C++23）
  - 实仓与宿主机实证：
    - 宿主机实测：`openEuler 22.03 LTS (aarch64)`、`glibc 2.34`、`g++ 10.3.1`（`GLIBCXX_3.4.28`）、`clang++ 12.0.1`、`OpenSSL 1.1.1m`（无 `libcrypto.so.3`）；
    - 既有二进制 `build/large-scale-scheduler-preparation/prologue` 实测 `ldd` 报 `GLIBC_2.38`、`GLIBCXX_3.4.29..32`、`libcrypto.so.3 => not found`；
    - `src/engine/CMakeLists.txt:2,53` 与 `src/engine/core/contracts/json_io.cpp:159–161`（全引擎唯一 OpenSSL 调用仅 3 行 `SHA256()`）。
- **已证实缺陷与最小性批判**：
  1. **ABI 事实错误导致零运行可能**：蓝图误以为宿主机与两个容器同属 Ubuntu 22.04 (`glibc 2.35`)。按 §7.1 L823 在 Ubuntu 22.04 用 C++23/`std::expected` 编译器动态链接产出的 Release 引擎，依赖 `GLIBC_2.35`、`GLIBCXX_3.4.30+` 与 `libcrypto.so.3`，在真实 `openEuler 22.03` 宿主机（`glibc 2.34` + `GLIBCXX_3.4.28` + `OpenSSL 1.1.1m`）上**100% 启动即崩溃**；而宿主机自身只有 GCC 10.3.1 / Clang 12.0.1，亦无法本地编译 C++23！
  2. **构建工具链去处未闭环 & 冗余 OpenSSL 外部依赖未裁剪**：删除 `docker/images/modeling/Dockerfile` 后未明确哪个镜像/多阶段 builder 负责在 Stage 1–6 编译 C++23；同时，仅为 3 行 `SHA256()` 就让核心引擎动态链接 `OpenSSL::Crypto` 属于典型的最小性反模式。
- **反事实最优替代方案**：
  - **两步极简收口**：① 在 Stage 1 用约 70 行零依赖标准 FIPS 180-4 SHA-256（由 RFC/NIST 向量与 Python `hashlib` 对拍认证）**彻底移除 `OpenSSL::Crypto` 依赖**；② 明确冻结**跨宿主机可运行构建方式**——在保留的构建脚本/多阶段 `builder` 层中采用 **完全静态链接（如 `musl` C++23 静态工具链，或 `glibc <= 2.34` sysroot + `-static-libstdc++ -static-libgcc`）** 产出零动态库版本依赖的单文件 `prologue` ELF（验证 `ldd` 为 static 或仅依赖 `<= GLIBC_2.34` 系统符号），从而真正实现“仅 2 个运行镜像 + 宿主机零容器裸跑 Release 引擎 + `<2s` CTest 直跑”。

---

### [A-04] `Must Fix`（D4 / D8）— 跨阶段依赖倒挂、宿主机/容器模块混并及删除闭包遗漏（四处确证断链）
此四处问题源自同一结构性根因：**蓝图在切分 Stage 1–6 归属与合并目标时，未对真实源码的编译期依赖、导入期副作用及容器部署边界做端到端闭环核验**：
1. **宿主机与 NPU 容器模块强行并入同一文件 `acquisition/collectors.py`（严重 `D4` 越界）**：
   - `global-blueprint.md:276, 277, 280`（宿主机侧 `acquisition/recipes/{attention,models,services}.py`）与 `global-blueprint.md:305, 312, 315`（NPU 容器侧 `observation/{model_samples,probes/model,receiver_samples}.py`，导入 `torch`/`torch.distributed`/`sglang`，见 `model_samples.py:11–27`）全部指向同一合并目标 `src/python/prologue/integrations/frameworks/sglang/acquisition/collectors.py`！
   - 违背 §1.1 L18 与 `docker/images/sglang/Dockerfile:43–61` 的包边界隔离：宿主机侧导入即因缺少 `torch`/`sglang` 崩溃，容器侧导入又拉入 `prologue.host.*`，且 6 文件合一制造巨型 god-file。必须拆分为宿主机侧规划/编排（`acquisition/collectors.py`）与容器侧直驱执行（`observation/direct_probes.py`）。
2. **`cost_families.json` v2 排期倒挂，Stage 2 直接炸毁 Stages 2–4 现役代码**：
   - `global-blueprint.md:197, 689, 857` 规定 **Stage 2** 将 `src/shared/cost_families.json` 重写为 v2 对象结构 `{schema_version, axes, families}`，但将所有消费者 `src/engine/core/performance/*` 与 `src/python/prologue/host/performance/*` 推迟到 **Stage 5**（`L109–L115, L239–L244, L860`）。
   - 实仓证据：`src/python/prologue/host/performance/registry.py:140` 在**模块导入期立即执行 `ModelBindingRegistry.from_catalog()`**（`L127–L135` 强查 v1 顶层键 `"bounded_curve"` 与 `"rates"`）；`src/engine/core/performance/service_model.cpp:129–133` 同样按 v1 扁平字典解析 `published_family_contracts`。若按蓝图排期实施，Stage 2 一提交，Stages 2–4 的 `import prologue.host.performance.registry` 即抛出 `KeyError: 'bounded_curve'` 且 C++ 成本表解析全挂！必须明确：**要么 Stage 2 同步切换 `service_model.cpp` 与 `registry.py` 的 catalog 解码器至 v2，要么推迟 `cost_families.json` 结构切换至 Stage 5（Stage 2 仅锁定 `sglang_contract.json` 与纯文本摘要）**。
3. **Python `common/io.py` 排期倒挂 & C++ `nlohmann::json` 退场边界真空**：
   - `global-blueprint.md:210` 将 `src/python/prologue/common/io.py` 排在 **Stage 6**，但 §3.2 L619/L622 与 §7.5 L856–L858 要求 **Stage 1** 即落地双端 Canonical Digest v2 黄金对拍、`common/io.py:30` 的 `content_id()` 必须在 **Stage 1** 同步迁移，而非 Stage 6！
   - 实仓核证 `src/engine/` 有 **69/94** 个文件引用 `nlohmann::json`（`json_io.hpp:22,38–39,83–94`、`types.hpp:142–143` 的 `ScopeInfo::work`/`bindings`、`graph.hpp:104` 的 `CoarseGraph::environment`）。蓝图 §7.5 L856 要求 Stage 1 即删除“JSON 边界双表示”且零 `OpaqueJson` 进入领域、并过 C++ Release 编译，却未定义 Stage 1 如何与 Stage 2 (`templates`) / Stage 3 (`serving`/`tools`) / Stage 5 (`performance`) 55+ 个 `nlohmann::json` 消费者兼容编译，也未明确 `nlohmann_json` 何时从 `src/engine/CMakeLists.txt:1,53` 彻底移除以及 `ScopeInfo::work`/`bindings`/`environment` 的强类型替代契约。必须显式冻结分阶段退场契约（例如明确 Stage 1 先在 `contracts/`+`graph/` 去双表示并用强类型结构取代 `OpaqueJson`，列出明确的阶段边界隔离适配器并在 Stage 5 彻底删除 `find_package(nlohmann_json)`）。
4. **`recipes/scheduler.py` 删除遗漏 `LocalWorkerBinding`（`initialize_workers`）与 `probes/scheduler.py` 承载 `prebuilt` 入口**：
   - `global-blueprint.md:279` 直接裁撤 `src/python/prologue/integrations/frameworks/sglang/acquisition/recipes/scheduler.py`（Stage 6），但该文件 L21–L106 的 `LocalWorkerBinding` 是全仓唯一处理 `status == "missing_worker_binding"` / `action == "initialize_workers"` 的实现，活跃消费点分布在 `acquisition/target.py:66`、`acquisition/contracts.py:140`、`host/libraries/templates.py:42`。同时 `observation/probes/scheduler.py:70–90`（§2.1 L314 `Delete | Stage 6`）还注册着 `--local-prebuilt*` 探针入口（调用 `receiver_samples.py`）。§2.2 与 §7.2 须明确 `initialize_workers` 的接管者（或整链废除 `missing_worker_binding` 查询协议）及 `prebuilt` 入口迁移去向。

---

### [A-05] `Must Fix`（D3 / D4 / 最小性）— §6.1 `timing` 模式仍绑死 `(ActionId, layout_id)` 跨运行精确 Join，兼具“不可获得 `layout_id`”与“性能未真正解耦结构”双重矛盾
- **精确锚点**：
  - `global-blueprint.md:776–780`（§6.1 三模式与 `ActionId` 精确 join）
  - `global-blueprint.md:638`（§3.3 `LayoutId` 为完整 `CoarseGraph` 布局摘要）
  - `global-blueprint.md:784`（§6.2 纯物理签名定价）
- **第一性原理批判**：
  1. **`timing` 模式无法生成 `layout_id`**：§6.1 L777 要求 `timing`“不启动重 profiler”，却要求以 `(ActionId, primitive_signature, input_geometry, layout_id)` 做精确 join。按 §3.3 L638，`layout_id` 是整张 `CoarseGraph` 布局正文摘要——不开 `TorchDispatchMode` + CANN Level1，`timing` 模式根本不具备完整布局去算出 `layout_id`！
  2. **闭环批分裂与空成员动作退化未解决**：端到端闭环运行中，`structure`（慢 `6–8×`）与 `timing`（轻量）会产生不同合批序列，导致 `ActionId` 中的 `member_progress_vector` 必然分歧；而对无成员动作（空闲轮询、`pages.flush`、`cache.evict`、`kv_reservation`），`member_progress_vector = []`，`ActionId` 实质退化回按发生序 `occurrence` 配对（即蓝图明令禁止的 `action_seq` 盲配）。此外，蓝图未说明 `timing` 模式“不启动重 profiler”时如何获取端到端微流内单个设备算子的真实 NPU 时长。
  3. **最小性反事实追问**：旧架构需要把 `host-timing` join 回 `detailed`，纯粹是因为旧成本表绑死在 `(TemplateDefinition, interval)` 上。既然 Stage 5 已按纯物理 `(PrimitiveSignature, WorkKey, WorkFeatures)` 定价，**算子/集合通信/异步拷贝的 `timing` 采集（含 §7.2 直驱批探针）本就应当直接产出 `(PrimitiveSignature, WorkKey, WorkFeatures, duration_ns)`，彻底无需与 `structure` 运行做跨运行 `ActionId` / `layout_id` join！**
- **建议修复方案**：
  - 在 §6.1 中明确二分 `timing` 样本消费链路：① **物理原语直出路径**（设备算子、通信、拷贝及无模型分配器微探针）：直接绑定 `(PrimitiveSignature, WorkKey, WorkFeatures)`，**零跨运行 `ActionId`/`layout_id` join**；② **正交微流复合宿主原语计时路径**：仅在**确定性开环/固定单批微流**（消除闭环批分裂）下运行 `structure` 与 `timing`，以 `(ActionId, primitive_signature, input_geometry)` 对齐（删除不可能获得的 `layout_id` join 键），并明确设备原语计时在 `timing` 模式下的真实硬件测量机制（直驱算子探针 / 有界硬件事件计时，而非模糊的“不启重 profiler”）。

---

### [A-06] `Should Improve`（D4 / D8）— §4.2 核心引擎管理 IPC 反向耦合 `sglang_contract.json`，且 `run_job(kind=expand_action)` 接口过载
- **精确锚点**：
  - `global-blueprint.md:18`（§1.1 依赖方向铁律）
  - `global-blueprint.md:690–692`（§4.2 `sglang_contract.json` 含 `framework: "sglang"` 与 `ipc.management`）
  - `global-blueprint.md:717–718`（§5.1 `hello` 强绑 `sglang_contract`、`run_job` 过载 `expand_action`）
- **剖析与改进建议**：
  1. `hello/run_job/cancel_job/shutdown` 是框架无关的 **Core Engine ↔ Host** 管理协议，塞入 `framework: "sglang"` 的 `sglang_contract.json` 并强制 `hello` 握手写死键名 `sglang_contract`，违背 §1.1 L18（核心不应反向依赖特定框架契约）。在不增加第三份共享文件的前提下，可将 4 个核心管理 op 归核心协议版本 `v2` 固有契约，`sglang_contract.json` 仅声明 SGLang 框架词表与 `worker` payload，`hello` 握手改为通用的 `framework_contract: {framework, sha256}`。
  2. `run_job(kind="expand_action")`（L718）为纯模板展开硬塞 `performance_path/broker_socket/measured_input_path/scan_gaps/poll_margins` 等 7 个 `null/false` 哑字段，不如在管理通道中设为独立的极简 2 字段请求（或由离线 CLI 子命令承担），消除位置/哑字段污染。

---

### [A-07] `Should Improve`（D2 / 最小性 / D8）— §2.1 存在按文件名望文生义误判、单卡多 rank 模拟包袱未审以及 C++ 零调用死命令遗漏
- **精确锚点**：
  1. **误判 `staging.py` 与遗留单卡多 rank 模拟包袱**：`global-blueprint.md:319` 将 `src/python/prologue/integrations/frameworks/sglang/observation/staging.py` 描述为 `Keep & Purify | Stage 4 | 记录真实阶段边界与资源占用。` 实仓 `staging.py:1–300` 实际是单卡运行多逻辑 rank 的 `LayerWeights` 逐层权重换页（全仓唯一调用 `src/probes/ascend/weight_storage.cpp:11–37`）与 `ShardTransport` 文件锁 + Gloo 传输。这与 §7.2 L835 对 `single_device` 的能力收紧存在直接张力，必须按真实职责重审 `staging.py` 与 `weight_storage.cpp` 的去留/瘦身边界，而非按文件名误判保留。
  2. **多处批量复贴误描**：`observation/serving.py`（L318，实为调度器/页表/PD 观测）、`host/performance/registry.py`（L243，实为性能模型注册与 `cost_families.json` 加载）、`sglang/shared/selection.py`（L333，实为含 AST `exec`/`settrace`/`replay` 的框架分支降维）均被套用了无关模块的描述；`observation/probes/batch_timing.py:78` 寄生在 `latency-only` 模式下的改造边界及 `host/acquisition/costs.py`（364 行旧离线成本采集流）与新版 `host/libraries/build.py` + `replenishment.py` 的去重关系亦需厘清。
  3. **遗漏 3 条 C++ 死/废弃 CLI 命令**：实仓 `src/engine/tools/commands.cpp:295, 350` 的 **`execute`** 全仓调用次数为 **0**；`commands.cpp:265, 349` 的 **`instantiate`** 生产与示例调用次数为 **0**；`commands.cpp:64, 341` 的 **`work-identities`** 专出旧 `(definition, interval)` 位置表，在 Stage 5 物理签名切换后即彻底失效。三者均应明确列入 §2.2 删除/替换闭包。

---

### [A-08] `Nice to Have`（D4 / D6）— `pages.free` 分支表述微调与 `WorkKey.declared_axes` 冗余防裂约束
- **精确锚点**：`global-blueprint.md:68, 702` vs `third_party/sglang/python/sglang/srt/mem_cache/allocator/paged.py:268–270`；`global-blueprint.md:784, 799, 801`。
- **说明**：
  1. `paged.py:268–270` 的 `torch.cat((free_page_indices, self.free_pages))` 在目标空闲张量为空时确实可能触发不同的 ATen 内核图；§1.3 L68 与 §4.3 L702 应统一口径为：废除瞬态布尔 `condition["release_target_empty"]`，若 Stage 6 无模型微探针实证空/非空物理原语不同，则以标准参数 `Guard`（`eq(target_pages, 0)` / `lt(0, target_pages)`）表达，并靠微探针 `<1s` 全穷举根除缺口。
  2. `WorkKey` 中的 `declared_axes` 应明示为由 `(PrimitiveSignature, cost_families.json)` 唯一确定的规范校验集，防止同一物理原语因调用侧填报不同轴子集而分裂成多个无法共享的 `WorkKey`。

---

## 三、问题处置四级分类汇总表

| 编号 | 处置级别 | 涉及维度 | 核心问题摘要 | 蓝图精确位置 |
| :---: | :---: | :---: | :--- | :--- |
| **A-01** | **Must Fix** | `D3 / D4` | §3.4 Max-Plus 纯结构全称守卫在异步提交管线上数学恒假；“复合原语”反噬 §6.2 纯物理签名且与 `dequeue` 空隙规则冲突 | `global-blueprint.md:644,648,650–658,784` |
| **A-02** | **Must Fix** | `D2 / D3` | §6.3 “盒角支撑”在 2D Causal Attention (`p ≥ q(q+1)/2`) 与 MoE (`m ≤ s ≤ B·m`) 非矩形物理锥上物理不可达；`domain_predicates` 缺 schema 且 `signature.axes` 字段名漂移 | `global-blueprint.md:689,784,788–789,799–801` |
| **A-03** | **Must Fix** | `D7 / D8` | §7.1 假设宿主机为 Ubuntu 22.04 (`glibc 2.35`) + 动态 OpenSSL 3，在真实宿主机 `openEuler 22.03` (`glibc 2.34` / `OpenSSL 1.1.1m` / `GCC 10.3.1`) 上实证不可运行且缺 C++23 构建层定义 | `global-blueprint.md:437,504,823`、`json_io.cpp:159–161` |
| **A-04** | **Must Fix** | `D4 / D8` | 四处跨阶段/边界断链：① 宿主机与容器 6 文件强并入 `acquisition/collectors.py`；② `cost_families.json` Stage 2 改写炸毁 Stage 5 前活跃消费者；③ `common/io.py` 错排 Stage 6 且 `nlohmann::json` 69 文件退场边界未定义；④ 删 `recipes/scheduler.py` 遗漏 `LocalWorkerBinding` (`initialize_workers`) | `global-blueprint.md:197,210,276–280,305,312,315,689,856–860` |
| **A-05** | **Must Fix** | `D3 / D4` | §6.1 `timing` 模式无重 profiler 却要求精确 join `layout_id`（不可获得），闭环批分裂使 `ActionId` 失配，且与 Stage 5 纯物理签名解耦目标相悖 | `global-blueprint.md:638,776–780,784` |
| **A-06** | **Should Improve** | `D4 / D8` | 核心引擎管理 IPC 塞入 `sglang_contract.json` 导致依赖方向倒置；`run_job(kind=expand_action)` 存在 7 个 `null/false` 哑字段过载 | `global-blueprint.md:18,690–692,717–718` |
| **A-07** | **Should Improve** | `D2 / D8` | §2.1 望文生义误判 `staging.py`（实为单卡多 rank 模拟与 `weight_storage.cpp` 唯一调用者），3 处批量复贴误描，以及遗漏 `execute`/`instantiate`/`work-identities` 死/废弃 CLI 命令闭包 | `global-blueprint.md:189,243,318–319,333,835`、`commands.cpp:341,349–350` |
| **A-08** | **Nice to Have** | `D4 / D6` | 统一 `pages.free` 空/非空物理分支表达口径；锁死 `WorkKey.declared_axes` 唯一推导防分片 | `global-blueprint.md:68,702,784,801` |
