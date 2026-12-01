# Stage 0 独立盲审报告（Round 1）— `reviewer-gemini-b`

> **审查员**：`reviewer-gemini-b`（语义健全度与验证检察官，主审 `D5 逻辑与语义正确性`、`D6 代码实现质量`、`D7 非功能性质量`、`D9 验证与可信度 L1–L8`）  
> **审查对象**：`docs/multi-agent-worflow-20261130/global-blueprint.md`（864 行 / 146,339 B）、`stages/stage-00/build-receipt.md`（134 行），对照 `docs/review-contract.md`、`stages/stage-00/{mandate.md,spec.md}` 及基线 `refactor/clean-architecture` @ `4bd4bca1aad8aa0ddfb5b59e276e63b1d349eb06` 实仓源码与真实宿主运行环境。  
> **独立性声明**：本报告在完全未查阅其他审查员 Round 1 报告的盲审状态下完成；全部指控均经只读源码核验、实机环境探测或数学/程序反例实证。

---

## 一、独立实证核验摘要与逻辑健全项（Sound）

在提出指控前，先登记经只读脚本与数学复核**已证实成立（Sound）**的设计与基线事实：

1. **全仓分母与源码锚点核验（Sound）**：
   - 独立执行 `git --no-optional-locks ls-files` 验证受控七子树共 **357** 文件（`src/engine=94, src/probes=13, src/shared=1, src/python=224, docker=9, example=9, docs/design=7`）、根目录 **8** 文件、非冻结外部索引 **5** 文件（合计 370 行），`global-blueprint.md` §2.1 覆盖率 **370/370（100%）**，零重复、零缺漏、零虚构路径；全部 `file:line` 锚点 **0 断链**；`git diff` / `git diff --cached` 均为全空（已跟踪源码 0 改动）。
2. **Canonical Digest v2 黄金向量与核心代数（Sound，局部编解码缺口见 F-B07）**：
   - 独立用 Python `hashlib.sha256` 复算 §3.2 L628–L632 全部 **5/5 SHA-256 黄金向量**均逐字节一致；`1e16 → 10000000000000000`、`-9.223372036854776e18 → -9223372036854775808`、`+9.223372036854776e18 → 9.223372036854776e18` 边界精确无误。
3. **跨语言浮点求值顺序与因果注意力学公式（Sound）**：
   - §6.2 L788 将因果注意力配对写为 `q_i * c_i + q_i * (q_i + 1) / 2`（消除整除截断陷阱且始终为精确整数）；§6.3 L799 四组求值向量（`2.5→2ns`、`3.5→4ns`、`[3,10]→5ns`、分段 `x=1→4ns`）全部核验准确。
4. **同纳秒不动点与事件显式租约大方向（Sound，局部协议缺口见 F-B06）**：
   - §5.3 L745–L749 明确“所有内部完成与同纳秒通知达不动点前不发外部回复、新动作进下一微步、零时环报 `stalled`”，§5.4 L755 统一有符号 `margin_ns = poll_ns - ready_ns` 符号定义自洽。

---

## 二、核心问题清单（按逻辑状态与严重度排序）

### F-B01 | `Broken`（逻辑错误）| `D5 / D7 / D9-L1` | 初步定级：`Must Fix`
**宿主机真实 ABI 与蓝图冻结的“Ubuntu 22.04 构建 → 宿主直接运行 Release C++23”正面自相矛盾**

- **精确锚点**：
  - `global-blueprint.md`: §2.2 L504、§3.1 L607（`std::expected`）、§7.1 L823（“统一 Ubuntu 22.04/glibc 2.35 基座…用可验证 C++23/`std::expected` 编译器在同基座构建 Release，先验证 ELF arch、GLIBC/GLIBCXX/OpenSSL 所需符号与目标 host 的动态依赖，再本机试运行，拒绝不匹配或变更的二进制…不发布第三运行镜像”）、§7.4 L850、§7.5 L856/L861。
  - `build-receipt.md`: L85（已实测默认宿主 GCC 10.3.1 缺少浮点 `std::to_chars` 和 C++23 模式）。
  - 实仓与宿主机证据：`src/engine/core/contracts/json_io.cpp:13,160-161`、`docker/images/modeling/Dockerfile:1`、`build/large-scale-scheduler-preparation/prologue`。
- **实证反例（本机只读探测实测）**：
  1. **真实宿主机环境为 `openEuler 22.03 LTS (aarch64)`**，其动态库上限为 **`glibc 2.34`**、**`libstdc++.so.6` 最高 `GLIBCXX_3.4.28`（GCC 10.3.1）**、**`OpenSSL 1.1.1m`（`libcrypto.so.1.1`，无 `libcrypto.so.3`）**，编译器仅有 `GCC 10.3.1` 与 `clang 12.0.1`（均不支持 C++23/`std::expected`），系统 Python 为 **`/usr/bin/python3` = `3.9.9`**（无 `scipy`/`sympy`，且实仓 20 个 `.py` 文件未使用 `from __future__ import annotations` 即写了 PEP 604 `X | Y` 联合注解，如 `src/python/prologue/common/io.py`，在 3.9.9 上直接导入报错）。
  2. 对现有 `build/large-scale-scheduler-preparation/prologue` 执行 `ldd` 实测报错：
     `GLIBC_2.38 not found`、`GLIBCXX_3.4.29/31/32 not found`、`libcrypto.so.3 => not found`。
  3. **三重逻辑冲突**：
     - 即使把构建基座从 Ubuntu 24.04 降到蓝图冻结的 **Ubuntu 22.04（`glibc 2.35` + `OpenSSL 3.0 / libcrypto.so.3`）**，其构建出的 Release 二进制依然依赖 `libcrypto.so.3`、C++23 `std::expected` 所需 GCC 12+ 的 `GLIBCXX_3.4.30+`（Ubuntu 22.04 默认 GCC 11.4 甚至不含 `<expected>`！）及可能的 `GLIBC_2.35` 符号——**在真实宿主机（openEuler 22.03 / glibc 2.34 / GLIBCXX_3.4.28 / OpenSSL 1.1.1）上将被 §7.1 L823 自身的动态依赖门禁 100% 拒绝运行！**
     - 而 `src/engine/` 中 `OpenSSL::Crypto` 全仓**仅被调用 1 次**（`json_io.cpp:161` 单次 `SHA256()`），为这 1 次哈希动态强绑 `libcrypto.so.3` 是完全不必要的自找 ABI 断层。
     - 蓝图同时规定 Stage 6 彻底删除 `modeling` 容器且“不留建模容器回退”（§2.2 L504），却未定义 Stage 1–6 在仅有 GCC 10.3.1 / Python 3.9.9 的宿主机上由何工具链/环境编译 C++23 `std::expected` 并执行 `<2s`/`<5s` CTest 与 Python 契约门。
- **最小治本修复**：
  1. 在 Stage 1 用约 100 行自包含标准 FIPS 180-4 SHA-256（或 vendored 单头文件）替换 `json_io.cpp:161` 的 `OpenSSL::Crypto` 依赖，根除 `libcrypto.so.1.1` vs `libcrypto.so.3` 冲突；
  2. §7.1 L823 明确区隔“容器内运行镜像基座（Ubuntu 22.04）”与“宿主机执行 ABI 上限（`glibc <= 2.34` + `-static-libstdc++ -static-libgcc`，采用 pinned GCC 13/14 针对 openEuler 22.03 / glibc 2.34 sysroot 构建，或明确声明离线构建容器仅作编译产出物而非运行时 `ModelingProcess`）”，并明确 Stage 1–6 纯 CPU 门禁运行的 Python >= 3.10 环境契约（含 `scipy`/`sympy`），防止 Stage 1 开工即卡死在工具链。

---

### F-B02 | `Broken`（逻辑错误）| `D5 / D2 / D9-L4` | 初步定级：`Must Fix`
**§2.1/§2.2 误将 `work_evidence.py` 在 Stage 4 整文件标记 `Delete`，直接破坏 `verify source` 与 `verify structure` 核心基类 `WorkEvidence`**

- **精确锚点**：
  - `global-blueprint.md`: §2.1 L353（`checks.py` → `Keep & Purify`, Stage 4）、§2.1 L356（`work_evidence.py` → `Delete`, Stage 4，“固定图专用宿主唤醒归因退场”）、§2.2 L497 & L510–L520（28 文件索引漏列 `checks.py`）。
  - 实仓源码证据：
    - `src/python/prologue/integrations/platforms/ascend/reference/work_evidence.py:15-23,81-110`：仅这 **38 行**（`HostReplay` 与 `replay_host_intervals`）属于固定图；
    - `src/python/prologue/integrations/platforms/ascend/reference/work_evidence.py:25-353`：其余 **315 行**为 `class WorkEvidence(SdkRecording)`（实现 `inspect_host_fences`、`inspect_measurements`、`device_intervals`、`inspect_boundaries`、`inspect_device_interval`、`inspect_services`、`staged_waits`、`check_boundary`）；
    - `src/python/prologue/integrations/platforms/ascend/reference/checks.py:5,12`：`from prologue.integrations.platforms.ascend.reference.work_evidence import WorkEvidence` 且 `class NativeEffectEvidence(WorkEvidence)`；
    - `src/python/prologue/integrations/platforms/ascend/backend.py:81`：`reference_evidence = Component(".reference.checks", "NativeEffectEvidence")`；
    - `src/python/prologue/verification/core/adapters.py:34`：`device_effects()` 调用 `platform_evidence().reference_evidence(...)`，是 `verify source` 与 `verify structure` 的主干依赖！
- **最小反例**：按 §2.1 L356 与 §2.2 L497 在 Stage 4 删除 `work_evidence.py`，`checks.py` 在模块导入时立即抛出 `ModuleNotFoundError`，导致 `verify source` 与 `verify structure` 全部瘫痪。
- **附带删除闭包遗漏（同源审计实证）**：
  - `src/python/prologue/verification/structure/compare_actions.py:12`（`from .local_graphs import LocalActionComparison`）未列入 §2.2 `专用局部程序 / 同源资格`（L552–L556）；
  - `src/python/prologue/integrations/frameworks/sglang/observation/native_session.py:507`（`os.killpg(process.pid, signal.SIGKILL)`，实仓第 5 处强杀入口）未纳入 §7.1 L821 优雅退出审计清单；
  - `src/python/prologue/common/observation.py:431`（`ProfileWindow.replay` 字段，区分 `single_device` 分窗路径）虽非历史调度树，但应标注免删防误伤。
- **最小治本修复**：将 `work_evidence.py` 裁决改为 `Keep & Purify`（Stage 4 仅删 `HostReplay` 与 `replay_host_intervals`，保留 `WorkEvidence`）或 `Merge & Rewrite → checks.py`，并补齐 §2.2 中 `checks.py:5`、`compare_actions.py:12` 与 `native_session.py:507`。

---

### F-B03 | `Broken`（逻辑错误）| `D5 / D3` | 初步定级：`Must Fix`
**§3.4 Max-Plus 粗化证书在“纯结构无价格”约束下数学上恒空（Vacuous），要么令一切多算子异步突发退化为零合并，要么公然违背结构/性能解耦**

- **精确锚点**：
  - `global-blueprint.md`: §1.1 L14（“图与模板不引入已拟合成本”）、§3.3 L638/L640（“时间、分片、计价和来源不进图数据”）、§3.4 L644、L650–L660。
- **严密数学证明与最小反例**：
  1. **纯结构证书恒空定理**：§3.4 L656 要求接纳证书对突发段内所有相邻工作满足：
     $$r_{i+1} - r_i \le d_i \quad \text{“对所有合法输入、入口状态与服务实现同时成立”}$$
     同时明令：**“证书只用声明保证及原始结构事实，不使用学习后价格或单次实测值作为普遍约束”**。
     考察 Ascend `Control → Driver → Stream` 上任意两个连续异步提交的工作 `(i, i+1)`（不仅跨两个不同算子，**甚至包括同算子双 kernel**——其外层 `cuts[control]` 虽为同锚 `h_0 == h_0`，但内层 `cuts[driver]` 仍为严格递进的两次 SQE 下发 `p_1 < p_2`，中间隔着驱动线程下发耗时 $h_d = r_{i+1} - r_i \ge 0$！）：
     - 在无价格、无量纲上下界的纯结构 DAG 中，$h_d$（驱动线程通道）与 $d_i$（设备流通道）位于**两条并发独立通道**上，不存在任何拓扑因果边保证 $h_d \le d_i$（若存在设备完成到驱动下发的边，则该点是同步等待 = Protected Cut，而非异步突发！）；
     - 因此对任意无定价纯结构图，总存在合法服务实现 $(h_d = 5, d_i = 2)$ 违背 $r_{i+1} - r_i \le d_i$（精确完成 $F = 15$，提案 $P = 12$，误差 $-3\text{ ns}$）；
     - 唯一能仅靠拓扑事实对一切 $d_i \ge 0$ 普遍成立 $r_{i+1} - r_i \le d_i$ 的退化情形，是 **$r_{i+1} \equiv r_i$（同一释放事件）**！
     - 于是按 L656 严格执行，**全部跨算子与驱动串行异步突发 100% 被判为“固有气泡切点”无法合并**，直接架空二次粗化消除 `76.6%–84.8%` 宿主碎片的核心目的；反之，若如 L660 (`F04: r=(0,20,21), d=(1,1,100)`) 那样代入具体数值判断 $21 - 20 \le 1$，则直接违背 L656 自身禁令并把特定批次的实测耗时硬编码进跨批次模板（大 Prefill 满足 $h_d \le d_i$ 合并后的模板，实例化到小 Decode 时 $d_i$ 缩水即再次漏出气泡提前完成！）。
  2. **末端下界 $r_b$ 冗余与短 Decode 悖论**：
     - 当 L656 证书 $\forall i \in [a,b-1],\, r_{i+1}-r_i \le d_i$ 成立时，累加即得 $r_b - r_a \le \sum_{i=a}^{b-1} d_i \implies r_b \le r_b + d_b \le r_a + \sum_{i=a}^{b} d_i \le \max(U, r_a) + \sum_{i=a}^{b} d_i$。可见 L653 提案 $\max(\max(U, r_a) + \sum_{[a,b]} d, r_b)$ 中的 **$r_b$ 项在证书成立时恒被严格支配、毫无作用**；而当短 Decode 受 CPU 发射主导（如 `r=(0,10,20), d=(1,1,1)`，精确完成 `21` vs 提案 `20`，误差 `-1`）时，证书全部失败拒绝合并。
  3. **多动作粗图缺失 `ActionId` 挂载位（§3.3 L638 vs §3.4 L644）**：
     - §3.4 L644 要求原始候选键含 `ActionId`，但 Stage 1 `GraphCoarsening` 作用于包含多个动作的整段 `CoarseGraph`（早于 Stage 2 `EntryExtraction`），而 §3.3 L638 仅在单动作 `ActionLayout` 外层放了单个 `action_id`，`CoarseGraph::scopes` 仅有 `{slot, parent_slot, action_kind, branch_tag}`，**无每动作/作用域的 `action_id` 字段**。
- **最小治本修复**：
  - 在 Stage 0 明确解开此根本张力，二选一（或分层组合）写死契约：
    - **路线 A（严格零误差静态合并 + 显式近似/运行期分级）**：Stage 1 静态无条件合并严格限定于可由拓扑证明 `r_{i+1} == r_i` 的同释放事件及无外部边普通 Host 段；对跨发射事件的多算子异步突发，明确声明其**需要输入条件守卫（Guard / 声明域上的量化 `(h_max, d_min)` 证书）**或将其作为**带显式 L8 气泡下界误差披露的受控结构近似**，绝不宣称“不依赖任何成本/时长信息即可对所有输入实现 0 ns 误差多算子合并”；
    - 同时在 §3.3 L638 的 `CoarseGraph::scopes`（或动作边界表）中补齐 `action_id` 字段，使 §3.4 L644 的候选键类型闭合。

---

### F-B04 | `Broken`（逻辑错误）| `D5 / D9-L8` | 初步定级：`Must Fix`
**§6.3 多维联合有效域缺少 `domain_predicates` 形式文法，且“盒角齐全”准则从物理上封杀全部 2D Attention 与 MoE 模型**

- **精确锚点**：
  - `global-blueprint.md`: §4.2 L689（`cost_families.json` 无 `domain_predicates` 声明）、§6.2 L784/L788–L789、§6.3 L795–L801。
- **严密反例（已脚本实证）**：
  1. **轴对齐盒角在 2D 物理空间中物理上不可达（Broken）**：
     - L801 规定：“多维连续域仅准许有独立联合证据并能用命名物理谓词表达的盒/子域，例如约定盒角与内部支撑证据俱备。三点三角形无资格放行对角点；若无法认证相应联合域，返回精确点模型。”
     - **反例 1（Causal Attention `(tokens Q, attention_pairs P)`，L788）**：物理约束恒有 $P \ge Q$。对典型采样盒 $Q \in [1, 256],\, P \in [16, 65536]$，右下盒角 $(Q=256, P=16)$ 因 $16 < 256$ **物理上不可能存在**！
     - **反例 2（MoE EP=4 通信 `(max_peer_rows M, off_rank_rows S)`，L789）**：物理约束恒有 $M \le S \le 3M$。对采样盒 $M \in [10, 100],\, S \in [10, 300]$，**两个非对角盒角** $(100, 10)$（$S < M$）与 $(10, 300)$（$S > 3M$）**均物理上不可能存在**！
     - 若按“盒角齐全”认证，所有 2D Attention 和 2D MoE 模型都将 100% 退回 `exact_points`，**原地复现全景报告中 `attention_tokens_pairs = 0`、`peer_rows = 0` 的根因一死锁**！
  2. **`domain_predicates` 无闭合 Schema 与求值文法（Broken）**：
     - 相比 §4.1 L677 为 `Guard` 明确列出了 AST 算子，§4.2 L689 与 §6.3 L799/L801 均未定义 `domain_predicates` 的 JSON 表达、允许算子及受检 i64 溢出规则。
     - 事实上，上述 2D 物理楔形域（如 $M_{\min} \le M \le M_{\max} \land a M \le S \le b M$ 或 $Q_{\min} \le Q \le Q_{\max} \land Q \le P \le c Q$）恰是**低维有界线性不等式多面体（4–6 条形如 $\sum c_j x_j \le d$ 的受检 i64 线性约束，或由 Python 拟合期对 2D/3D 采样点精确计算固定面数凸多边形/楔形半空间并在 C++ 端以 $O(m)$ 受检乘加求值！）**——既无需 C++ 运行高维通用 `ConvexHull` 求解器（守住 C-06），又能真正认证 2D Attention / MoE 物理楔形域并严格拒绝 3 点三角形对角外推！
  3. **§6.2 / §6.3 内部字段归属与集合通信碰撞漏洞（Broken）**：
     - **字段矛盾**：§6.2 L784 将 `declared_axes` 放在 `WorkKey` 中而非 `PrimitiveSignature` 中，但 §6.3 L801 却写 `signature.axes == features.axes == bounds.keys`；
     - **集体通信 `group_size` / 互连域缺失**：§6.2 L784 未冻结 `static_geometry`、`hardware_domain` 与 `topology_role` 的必需键——若未强制纳入集合通信参与规模（`group_size`，如 TP=2 vs TP=4）与互连类型（HCCS vs RoCE），不同 TP 规模的 `all_reduce` 将碰撞到同一 `(primitive_digest, work_digest)`；反之若将对称 `tp_rank` 混入 `topology_role`，又会破坏同构 rank 共享。
- **最小治本修复**：
  1. 在 §4.2 `cost_families.json` 与 §6.3 中冻结 `domain_predicates` 闭合语法：支持有界条数（如 $\le 16$ 条）的受检整数线性不等式 `linear_le{coeffs:[{axis,weight}], rhs}`（Python 拟合期由精确有理数 2D/3D 半空间认证支撑顶点位于物理可行边界上，C++ 仅做 $O(m)$ 受检 `i64`/`__int128` 乘加校验）；
  2. 统一 `WorkKey.declared_axes == features.axes == bounds.keys`，并明确 `PrimitiveSignature.static_geometry` 与 `WorkKey.{hardware_domain, topology_role}` 的必含键与禁含键（必含 `group_size`/`interconnect`，禁含对称 `rank`）。

---

### F-B05 | `Broken`（逻辑错误）| `D5 / D9-L5,L6` | 初步定级：`Must Fix`
**§6.1 分段仿射时钟证书存在三处语义缺陷：`segments` 漏 `clock_domain`、Primal 替代 Dual 无法证实外包络界、短时长区间精度爆炸**

- **精确锚点**：
  - `global-blueprint.md`: §6.1 L768–L770、§7.3 L841。
  - 实仓对照：`src/python/prologue/verification/core/source_clock.py:189-195,203-503`（现有 `ClockRealization` 仅构造单个可行 primal 解，而 `ClockConstraints.point_window` 靠 2D 多边形顶点求外包络）。
- **逐项实证**：
  1. **Schema 漏键（Broken，L770）**：`samples` 与 `queries` 均含 `clock_domain`，但 `segments:[{epoch, left_counter, right_counter, slope_min, slope_max, interior_error_ns, assumption}]` **遗漏 `clock_domain`**。当同一证书同时包含主机与设备时钟域（均从 `epoch=0` 起步）时，`segments` 归属冲突无法解析。
  2. **Primal 可行点不能证伪虚假外包络界（Broken，L770 & L841，D9-L5/L6）**：
     - L770 写“时钟约束可由数值求解提出可行解，资格由 SymPy 精确回代与界证实。输出含输入摘要、可行端点证书、独立重算的区间与拒绝点”。
     - 最小反例：设真实可行区间为 $y_0 \in [0, 100]$，待核验声称区间为虚假窄界 $[40, 60]$。单个数值 primal 可行解 $y^* = 50$ 既满足全部约束又落在 $[40, 60]$ 内，**无法证明 $[40, 60]$ 包住了所有可行 $y$**！要独立认证外包络 $[t_{\text{lo}}, t_{\text{hi}}]$ 成立，SymPy 必须核验**对偶乘子证书（LP Weak Duality：$\lambda \ge 0, A^\top \lambda = c, b^\top \lambda \le t_{\text{hi}}$）**或在 1D 链状结构上做精确多边形投影求极值，绝不能只回代 primal 点！
  3. **同段短时长查询精度退化与负下界（Fragile，L768–L770）**：
     - 最小反例（已脚本实证）：在 10 s 校准段内（`interior_error_ns = 5000 ns`，认证频差 `50 ppm`）查询 1 tick（`1000 ns`）的短核 `duration`：
       - 若按 `affine_with_error` 端点误差叠加 $|e_2 - e_1| \le 2E = 10000\text{ ns}$，得到 **`[-9000, +11000] ns`（出现非法负时长且误差放大 20 倍！）**；
       - 而利用同段认证斜率直接做差分 `rate_bounded` 界 $[\lfloor s_{\min}\Delta x \rfloor, \lceil s_{\max}\Delta x \rceil]$，可得紧致非负区间 **`[999, 1001] ns`（仅宽 2 ns）**！
     - L768 仅写了点查询的 `rate_bounded` 交集，未对 `duration` 规定差分斜率界及 $\ge 0$ 单调下界约束。
  4. **附带宿主计时与驱动线程盲区（Fragile，L766）**：
     - `CLOCK_THREAD_CPUTIME_ID` 差值必须强制校验 `start_tid == end_tid`（否则跨线程续跑给出完全无意义/负值差）；
     - 裁撤 `dumper.patch` + `thread_activity.cpp` 后，Ascend CANN 后台驱动线程在 `timing` 模式下（不开重 CPU profiler）执行内部算子下发/tiling 逻辑的宿主耗时，仅靠 `LD_PRELOAD` 拦截 `halSq*`/`aclrt*` 能否覆盖完整驱动 dequeue 区间未在 §6.1 说明（若不可覆盖，必须诚实界定驱动线程宿主计时的观测机制或能力边界，防止 Stage 4/5 发现驱动线程无宿主样本）。
- **最小治本修复**：为 `segments` 补 `clock_domain`；将 L770/L841 的界认证明确为 **SymPy 精确对偶证书 / 链式精确极值**（Primal 仅证非空可行）；为 `duration` 查询补齐同段差分 `rate_bounded` 紧致公式与 $t_{\text{lo}} \ge 0$ 约束；补 `start_tid == end_tid` 校验与驱动线程计时归口说明。

---

### F-B06 | `Broken`（逻辑错误）| `D5 / D6` | 初步定级：`Must Fix`
**§4.2 与 §5.1–§5.4 仿真通信协议、资源状态机与轮询裕度存在四处关键契约断口**

- **精确锚点**：
  - `global-blueprint.md`: §4.2 L690–L692、§5.1 L715–L726、§5.3 L741/L745–L749、§5.4 L755–L757。
  - 实仓源码对照：`src/python/prologue/integrations/frameworks/sglang/control/broker.py:54,137-141,203-250`、`src/engine/tools/serving.cpp:73-76,197,242`、`src/engine/core/serving/resources/kv_pool.cpp:62-66,144-154`、`src/engine/core/serving/resources/service.cpp:20-168`。
- **四项实证缺口**：
  1. **Worker Broker 协议遗漏 `quiescent/waiting` 推进信号与跨作业 `reset/teardown` 握手（Broken，§4.2 L692 & §5.1 L722–L724）**：
     - 实仓 `broker.py:231,248` 必须向 C++ 引擎显式发送 `waiting: true` / `{"kind":"waiting"}`，引擎才知道全部 rank 已阻塞于可见边界、可以安全推进 `Timeline` 时钟；但在 §5.1 L724 的新帧 `{v, job_id, world_epoch, turn, calls, replies}` 与 §4.2 L692 的 `ipc.worker` `body_tag` 表中，**`waiting/quiescent` 完全缺失**！无此信号时，C++ 引擎无法判断是该等待并发 rank 在同纳秒 $t$ 再发 `calls`，还是推进虚拟时钟（易造成死锁或 OS 进程调度竞态撕裂同纳秒微步！）。
     - 同样，§4.2 L692 遗漏了 `reset / reset_done / teardown` 与 `protocol`（`broker.py:54,205`）标签；§5.1 L722 要求“仅复用正常重置过的 Broker world”，却未规定跨作业复用时 `broker_socket` 是“断开重连新 epoch”还是“同连接发 `reset`”，也未冻结 `control_reset_error`（旧 `M-07` 硬故障！）的错误码与隔离契约。
     - 此外，§5.1 L722 要求 `run_job` 执行中管理通道仍响应 `cancel_job` / 断开，这意味着引擎**必须对管理 UDS 与 Broker UDS 实施非阻塞多路复用（`poll/epoll`）**并设 teardown 超时边界，否则阻塞等 Broker 回帧时 `cancel_job` 根本读不进来；且 §5.1 L718 未规定 `poll_margins` 报告落在 `result_path` 内还是独立输出 role。
  2. **`sglang_contract.json` 的 `resource_calls` 混用观测动作名并漏掉核心资源 RPC（Broken，§4.2 L692）**：
     - L692 列出的 `resource_calls` 包含观测动作名（`pages.alloc_extend`, `pages.alloc_decode`, `cache.finished`, `cache.unfinished`），却遗漏了实仓 `service.cpp:20-168` 中控制侧真正调用的 RPC：`declare_resources`、`state_slots.{declare,available,allocate,bind,release}`、`capacity`、`free_slots`、`prefix.{insert,lock}`、`bind_prefix`、`release_request`。
  3. **`KvPool` 状态机漏掉 `DeferredSorted` 自动排序晋升与 `pages.free` 目标态（Broken，§5.3 L741）**：
     - L741 写“`allocate` 为 `FreeOrdered → Owned`…`flush` 才将 `FreeDeferred → FreeOrdered`”，遗漏了实仓 `kv_pool.cpp:62-66` 的真实 SGLang 语义：在 `PageReuse::DeferredSorted` 策略下，当 `allocate` 需求大于 `ordered_pages_` 时自动触发排序并将全部 `FreeDeferred → FreeOrdered`；同时也漏写了 `pages.free` 将 `Owned` 按策略送入 `FreeOrdered` 或 `FreeDeferred`（`kv_pool.cpp:148-152`），以及 `Cached (refs > 0)` 被多个并发请求通过 `bind_prefix` 共享只读借用（不转为独占 `Owned`）的不变量。
  4. **轮询裕度 `by_gate[].pending_count` 与 `unresolved_count` 字段定义冲突（Fragile，§5.4 L755–L757）**：
     - L757 在同一汇总对象中同时放了 `pending_count` 与 `unresolved_count`，却把汇总 `pending_count` 定义为“终止前仍未决观察数”，与 `unresolved_count` 重合；且未指出 `miss_max_negative` 的关键 $O(1)$ 空间不变量：对同一待就绪候选 `readiness_id`，更早的未命中轮询 `poll_1 < poll_2 < ready_ns` 恒被 `poll_2` 严格支配（`poll_2 - ready_ns > poll_1 - ready_ns`），每候选只需保留最新一次 `poll_ns`，从结构上消除空转轮询导致的队列溢出！
- **最小治本修复**：在 §4.2 & §5.1 显式补齐 `quiescent: bool`（或 `waiting` tag）、单作业重连 vs `reset/teardown` 协议与 `control_reset_error` 码、`poll/epoll` 双通道多路复用、`poll_margins` 输出位；分离 `sglang_contract.json` 的控制 `resource_rpcs` 与观测 `action_kinds`；补全 `KvPool` `DeferredSorted` 转换图；厘清 `pending_count`（轮询瞬间在途候选数）与 `unresolved_count`（终止/溢出未能闭合的未命中观测数）并采用每候选 $O(1)$ 最新轮询登记。

---

### F-B07 | `Fragile`（逻辑脆弱）| `D5 / D6` | 初步定级：`Should Improve`
**§3.1/§3.2 规范化编解码未锁定 `YYJSON_READ_NUMBER_AS_RAW` 与 Python `parse_float`，常规调用 `yyjson` 无法拦截负向向量 `1e-999` 与重复键**

- **精确锚点**：
  - `global-blueprint.md`: §3.1 L609、§3.2 L615–L618、L634（负向向量含 `{"é":1,"\u00e9":2}`、`9223372036854775808`、`1e-999`）。
- **实证结果（已编译链接实仓 `third_party/yyjson/yyjson.c` 实测）**：
  - 默认 `yyjson_read_opts(..., YYJSON_READ_NOFLAG)` 对三个负向向量的实际行为：
    - `1e-999` → **`PARSE ACCEPT (real): 0.0 (raw_bits=0000000000000000)`**（与 `0.0`、`0e-999` 彻底无法区分！）；
    - `{"é":1,"\u00e9":2}` → **`PARSE ACCEPT (type=7)`**（未拒绝解码后重复键）；
    - `9223372036854775808` → **`PARSE ACCEPT (uint)`**（未自动拒绝超出 `i64`）；
  - 同样，Python `json.loads("1e-999")` 默认静默返回 `0.0`。
  - 此外，§3.2 L617 允许使用 `std::to_chars(std::chars_format::general)` 作为候选生成器，但 ISO C++ `[charconv.to.chars]` 仅要求最短往返表示、不保证最近十进制与 ties-to-even（且易随标准库实现漂移）；既然仓库已自带 `third_party/yyjson/yyjson.c` 的 Schubfach 实现（理论保证最短+最近+ties-to-even），C++ 端直接锁死 vendored Schubfach + 精确验证夹具更简洁稳健。
- **最小治本修复**：在 §3.1/§3.2 明确 C++ 读取侧启用 `YYJSON_READ_NUMBER_AS_RAW`（或逐 token 受检解析，显式区分零值 token 如 `0e-999` 与非零下溢 token 如 `1e-999`）并逐对象建去重集合拒绝解码后重键；Python 侧强制 `json.loads(..., parse_float=..., parse_int=..., object_pairs_hook=...)`；C++ 格式化后端直接锁定 vendored `yyjson` Schubfach（加 §3.2 规则 4 格式化转写）。

---

### F-B08 | `Fragile`（逻辑脆弱）| `D5 / D4 / D8` | 初步定级：`Should Improve`
**§4.1/§4.3 存在三处设计欠规格：`map_members` 未进入五层模板 IR、`Guard` 含非线性算术/不透明谓词致发布期互斥证明不可判定、`pages.free` 去分支与真实 Ascend `torch.cat` 存在冲突风险**

- **精确锚点**：
  - `global-blueprint.md`: §1.3 L68、§4.1 L671–L679、§4.3 L700–L704。
  - 实仓源码证据：
    - `third_party/sglang/python/sglang/srt/mem_cache/allocator/paged.py:268-270`（`torch.cat((free_page_indices, self.release_pages))`）；
    - `src/python/prologue/integrations/frameworks/sglang/shared/resources.py:174-180`（注释明示目标张量为空时原生拼接体不同）；
    - `third_party/sglang/python/sglang/srt/managers/scheduler_pp_mixin.py:92-135`（`init_pp_loop_state` 后 `for mb_id in range(self.pp_loop_size): recv_requests(); ... _pp_launch_batch(mb_id, ...)`）。
- **逐项剖析**：
  1. **`map_members` 悬空于五层 IR 之外（L671 vs L704）**：§4.1 L671 的 `TemplateDefinition{schema_version, interface_id, parameters, graph, child_slots}` 只支持静态 DAG 与静态 `child_slots`，完全未声明可变长度循环组合子 `map_members(binding, body)`、`gather/reduce` 归约节点、每成员独立状态/事件槽实例化规则，以及 `K=0` 空成员输入时的退化直通语义。
  2. **发布期 `Guard` 互斥判定不可判定（L677–L679）**：L677 允许 `Guard` AST 包含 Stage 1 `Expression`（含乘法、向下整除、取模）加不透明 ABI 命名谓词，其一般可满足性/互斥性问题在数学上**不可判定**；L679 写“无法证明且声明需要覆盖重叠域时拒绝发库”，但若两个复杂 guard 未显式声明重叠却在运行期共同命中，反而在发布期静默溜过。应明确发布期静态互斥证明仅针对**可判定片段（有限枚举 + 线性区间/仿射界）**，并规定不可判定片段必须附显式优先级/不相交证书或直接禁止进入同一 `(AbiId, ActionKind, BranchTag, InterfaceId)` 桶。
  3. **`pages.free` 去 `release_target_empty` 风险与 PP `mb_id` 过重措辞（L68, L700, L702）**：
     - 实仓 `paged.py:268` 对空张量与非空张量调用 `torch.cat`，在 Ascend `torch_npu` 上空张量常短接为单拷贝而非 `aclnnCat`（这正是 `resources.py:174` 的历史由来）。§1.3 L68 将其一概斥为“结构伪分支”过于武断——若 Stage 2 盲删该守卫而 Stage 7 真机实测出两张不同设备图，同桶下将直接触发 `ambiguous_template`！Azure 256 的根因并非该分支本身，而是缺少 `<1s` 无模型分配器微探针预先穷举空/非空池。应以 L702“依实证原语决定是否保留物理分支 + Stage 6 穷举空/非空”为准，修正 L68 表述。
     - 对于 PP `mb_id`（L700），“在构建期采用固定 revision 的显式 ABI 回调”易被误解为修改 `third_party/sglang`（违背 `docker/build_inference.sh:11-15` 干净子模块约束）；实际上在 `scheduler_pp_mixin.py:92-135` 中，每次循环必无条件调用一次 `recv_requests()`，且 `_pp_launch_batch(mb_id, ...)` 与 `_pp_commit_send_output_work_and_preprocess_output_tensors(next_first_rank_mb_id, next_mb_id)` 直接以显式实参传入 `mb_id`——通过无侵入 Hook `init_pp_loop_state` + `recv_requests` 计数器并用 `_pp_launch_batch(mb_id)` 断言交叉核对，即可 0 源码补丁、0 `sys._getframe` 拿到精确 `(round, slot, pp_loop_size)`！

---

### F-B09 | `Fragile`（逻辑脆弱）| `D9 (L6–L8)` | 初步定级：`Should Improve`
**`verify envelope` 的固定 `1ns` `nominal_dry_run_visited` 在真实长流下退化为纯批大小 1 串行覆盖（L8 假安全感），且 `latency-only` 无插桩冷编译审计缺少可执行锚点**

- **精确锚点**：
  - `global-blueprint.md`: §5.1 L718（`nominal` 使用固定 `1ns` 有价执行）、§6.1 L772/L778（`latency-only` 强制 `LD_PRELOAD=""` 且零插件，同时要求审计窗口前后专化计数增量）、§7.3 L844（`verify envelope` 三口径）。
- **最小反例（D9-L8 覆盖失真）**：
  1. **固定 `1ns` `nominal` 干跑几乎永远无法触发合批、排队、KV 淘汰与 PD 积压**：
     - 设真实 Azure 请求到达间隔为 `10–500 ms`（$10^7\text{–}5\times 10^8\text{ ns}$），单步前向含约 100 段工作。按 L718 固定 `1ns/work`，一条 200 输出 token 的请求仅耗时约 `20 us`（$2\times 10^4\text{ ns}$）即全部结束——比下一条请求到达早 **500 倍**！
     - 因此 `nominal_dry_run_visited` 在真实到达流上永远停留在 **`batch_size == 1`、KV 池近空、无混批、无淘汰、无 PD 拥塞**的退化分支，却可能汇报 100% 干跑通过，形成严重的 L8 覆盖盲区！
     - **修复**：`nominal` 模式除支持固定 `1ns`（确定性最小烟测）外，应支持在 `basis` 中传入显式**名义步长尺度（或同时到达/压力到达时间缩放）**以主动压出多成员混批与满池淘汰分支，并在 `verify envelope` 报告中披露实际达到的最大并发请求数、峰值 KV 占用率与是否触及淘汰分支，杜绝“批大小 1 干跑冒充长流分支覆盖”。
  2. **`latency-only` 零插件条件下的冷编译审计路径未写明（L772 & L778）**：
     - 在强制 `LD_PRELOAD=""` 且零采集插件下，Triton `cache_hook`（`profiling.py:126`）并未安装，ACLNN/ATB/HCCL 也无公开 Python 计数器。应明确 `latency-only` 窗口前后的零侵入外部审计手段（如检查 Triton/CANN 磁盘编译缓存目录文件快照差异 + `provenance` 诚实标为 `observed / inferred / unavailable`），既不破坏真值零插桩红线，也不让 `unavailable` 悄然放行。

---

### F-B10 | `Fragile`（表层契约不一致）| `D6` | 初步定级：`Nice to Have`
**跨章节操作词表微差：`sglang_contract.json` 与 §6.1 集合通信操作表不完全对齐**

- **精确锚点**：
  - `global-blueprint.md`: §4.2 L694 列出 `all_reduce, quant_all_reduce, broadcast, all_gather, all_gather_into_tensor, reduce_scatter, reduce_scatter_tensor, transfer, dispatch, combine, all_to_all_single`；
  - `global-blueprint.md`: §6.1 L772 另列出 `reduce`、`all-to-all/v`、`P2P`（且命名混合连字符与下划线）。
- **修复建议**：统一以 `sglang_contract.json` 的小写下划线 token 为唯一词表，明确 `reduce` / `all_to_all` / `p2p_send` / `p2p_recv` 是否纳入首批支持或归为显式 `unsupported`。

---

## 三、初步处置分级汇总（供 Round 2 三方举证辩论）

| 编号 | 逻辑状态 | 审查维度 | 初步定级 | 一句话根因摘要 |
| :---: | :---: | :---: | :---: | :--- |
| **F-B01** | `Broken` | `D5 / D7 / D9-L1` | **Must Fix** | 宿主机实测为 `openEuler 22.03 / glibc 2.34 / GLIBCXX_3.4.28 / OpenSSL 1.1.1m / GCC 10.3.1 / Py3.9.9`，Ubuntu 22.04 动态链接 Release C++23 二进制会被自身动态依赖门禁 100% 拒跑 |
| **F-B02** | `Broken` | `D5 / D2 / D9-L4` | **Must Fix** | Stage 4 误删 `work_evidence.py`（315 行核心 `WorkEvidence` 基类），直接打断 `checks.py`、`verify source` 与 `verify structure`；另漏 `compare_actions.py:12` 与 `native_session.py:507` |
| **F-B03** | `Broken` | `D5 / D3` | **Must Fix** | §3.4 Max-Plus 证书禁价格/实测却要求全输入满足 `r_(i+1)-r_i <= d_i`，数学上对一切多事件异步突发恒空（仅同释放成立），且 `CoarseGraph::scopes` 缺 `action_id` |
| **F-B04** | `Broken` | `D5 / D9-L8` | **Must Fix** | §6.3 “盒角齐全”准则在 2D Attention（`P>=Q`）与 MoE（`M<=S<=3M`）物理楔形域中因盒角不可达必然退回 `exact_points`，且 `domain_predicates` 无文法、`signature.axes` vs `WorkKey.declared_axes` 冲突、集体通信缺 `group_size` |
| **F-B05** | `Broken` | `D5 / D9-L5,L6` | **Must Fix** | §6.1 时钟证书 `segments` 缺 `clock_domain`，SymPy 仅核 primal 可行点不能证外包络界（需对偶/极值），同段短 `duration` 误差叠加致负下界 |
| **F-B06** | `Broken` | `D5 / D6` | **Must Fix** | §4.2/§5.1 缺 Broker `quiescent/waiting` 与跨作业 `reset/teardown` 协议、`resource_calls` 漏真实 RPC、`KvPool` 漏 `DeferredSorted` 分配期排序转换、`pending_count` 与 `unresolved_count` 定义冲突 |
| **F-B07** | `Fragile` | `D5 / D6` | **Should Improve** | 实测默认 `yyjson` 接受 `1e-999` 为 `0.0` 且不拒解码重键，须锁死 `YYJSON_READ_NUMBER_AS_RAW`、Python `parse_float` 与 vendored Schubfach |
| **F-B08** | `Fragile` | `D5 / D4 / D8` | **Should Improve** | `map_members` 缺五层 IR 编码、非线性+不透明 `Guard` 互斥证明不可判定、`pages.free` `release_target_empty` 应以实证原语+微探针穷举为准、PP `mb_id` 无需源码补丁 |
| **F-B09** | `Fragile` | `D9-L6..L8` | **Should Improve** | 固定 `1ns` `nominal` 干跑在真实到达间隔下退化为 `batch_size=1` 无淘汰假覆盖；`latency-only` 无插桩冷编译审计缺具体外部观测手段 |
| **F-B10** | `Fragile` | `D6` | **Nice to Have** | §4.2 与 §6.1 集合通信操作名与命名风格微差对齐 |

> **Stage 0 门控预判**：`global-blueprint.md` 的骨架清晰、370 文件分母 100% 闭合、Canonical Digest 黄金向量与核心架构方向扎实，但上述 **6 项 `Broken`（`F-B01`–`F-B06`）** 均直接触及 Stage 1–6 的可编译性、可运行性、数学自洽性与跨层接口闭包，须在 Round 2 三方举证辩论收敛后修订蓝图方可封板进入 Stage 1。
