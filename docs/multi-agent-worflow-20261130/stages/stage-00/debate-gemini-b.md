# Stage 0 三方交叉举证辩论（Round 2）— `reviewer-gemini-b`

> **审查员**：`reviewer-gemini-b`（语义健全度与验证检察官，`D5 / D6 / D7 / D9`）  
> **辩论输入**：三份独立盲审报告 `review-r1-gemini-a.md`（`A-01..A-08`）、`review-r1-gemini-b.md`（`F-B01..F-B10`）、`review-r1-codex.md`（`RC-01..RC-18`），全部已逐条回查 `refactor/clean-architecture @ 4bd4bca` 实仓源码与数学反例。  
> **联合立场结论**：三方独立盲审在“**Stage 0 暂缓封板，必须先修订 `global-blueprint.md` 后再进入 Stage 1**”上达成完全一致；经交叉取证与根因归并，建议最终合议收敛为 **7 个 `Must Fix` 根因簇、5 项 `Should Improve`、2 项 `Nice to Have`、3 项 `Leave Alone`**。

---

## 一、四场核心交叉辩论与举证纠偏

### 辩论焦点 1：反驳 `reviewer-codex` 对 §3.4 Max-Plus 证书“已成立”的初判（`F-B03` ∩ `A-01` vs `RC-12`）
- **分歧所在**：`review-r1-codex.md:14,30` 认为“Max-Plus 充分条件成立”，仅在 `RC-12`（`Should Improve`）指出 `U = INT64_MAX - 1` 溢出边界；而 `F-B03` 与 `A-01` 独立将其定级为 **`Must Fix`（`Broken`）**。
- **举证反驳与合流**：
  1. `reviewer-codex` 枚举 35,840 组日程验证的是**“当 $(r_i, d_i)$ 均为给定具体数值且满足 $r_{i+1} - r_i \le d_i$ 时，分段结果与逐项递推相等”**——该代数命题本身正确，但**回避了 `global-blueprint.md:656` 的前置禁令**！
  2. `global-blueprint.md:656` 明确写死：“对所有内部相邻工作要求 `r_(i+1) - r_i <= d_i`，**对所有合法输入、入口状态与服务实现同时成立**……**证书只用声明保证及原始结构事实，不使用学习后价格或单次实测值作为普遍约束**”。在无价格的纯结构 Stage 1 图上（`L14, L640`），并发驱动线程提交间隔 $\delta_i = r_{i+1}-r_i \ge 0$ 与设备流算子时长 $d_i \ge 0$ 无任何拓扑上界/下界约束，全称约束 $\forall (\delta_i, d_i) \in \mathbb{R}_{\ge 0}^2,\; \delta_i \le d_i$ **仅当 $r_{i+1} \equiv r_i$（同释放事件）时成立，对一切跨事件异步提交（含同算子驱动双 SQE $p_1 < p_2$）数学恒假！**
  3. 同时完全采纳 `A-01` 对“复合设备原语”的补充批判（把异构连续设备算子拼成一个复合原语会换皮复活 `(TemplateDefinition, interval)` 语法耦合，与 §6.2 窄物理签名正面冲突），并完全采纳 `RC-12` 的 `U = INT64_MAX - 1, d = (1, 1)` 整数溢出反例以及 `F-B03 (3)` 的 `CoarseGraph::scopes` 缺失 `action_id`（`L638` vs `L644`）。
- **收敛定案（`Must Fix`）**：Stage 1 纯结构 0 ns 粗化严格收敛为：① 同通道封闭普通 Host 融合（保零价 `Order` 空隙）；② 同一物理原语且同一释出锚点（$r_{i+1} \equiv r_i$）的多 kernel 折叠；跨发射事件的异步突发必须显式二选一（带 L8 气泡下界误差披露的结构近似，或具备定量 `(h_max, d_min)` Guard 证书的定价后优化），严禁在 Stage 1 宣称“无价格普适 0 ns 合并”；同步补齐 `i64` 溢出检查与 `scopes.action_id`。

### 辩论焦点 2：数学纠偏 `A-02` 的 Causal Attention 下界公式，并融合三方 2D 有效域方案（`F-B04` ∩ `A-02` ∩ `RC-07`）
- **三方共识**：三方独立命中 `signature.axes` vs `WorkKey.declared_axes` 字段矛盾（`L784` vs `L801`）与 `domain_predicates` 缺闭环 schema；`F-B04` 与 `A-02` 独立证伪了 `L801`“盒角齐全”准则在 2D Attention 与 MoE 物理锥上不可达。
- **对 `A-02`（`review-r1-gemini-a.md:60,68`）的精确数学纠偏**：
  - `A-02` 在 L60 与 L68 写批级 Causal Attention 满足 $p \ge q(q+1)/2$ 并建议命名谓词 `causal_pairs_lb: 2p >= q*(q+1)`。
  - **最小反例（`Broken` 公式，绝不可写入蓝图！）**：考虑一个 `B = 16` 请求的常规 Decode 批，每个成员 $q_i = 1, c_i = 0$。批坐标总和为 $Q = \sum q_i = 16$，$P = \sum (q_i c_i + q_i(q_i+1)/2) = 16 \times 1 = 16$。代入 `A-02` 公式得 $2P = 32 < Q(Q+1) = 272$，**合法物理批被直接误杀！**
  - 精确物理不变量为：对多成员批恒有 **$P \ge Q$**（等号在全为 $q_i=1,c_i=0$ 时取到；仅当成员数 $B = 1$ 时才收紧为 $2P \ge Q(Q+1)$）。尽管下界是 $P \ge Q$，外接盒右下角 $(Q_{\max}=256, P_{\min}=16)$ 依然因 $16 < 256$ **物理不可达**，故“盒角齐全”被证伪的结论仍然 100% 成立！
- **收敛定案（`Must Fix`）**：采用三方合流最优解——① 固定 `WorkKey.declared_axes` 为唯一轴集（由 `(PrimitiveSignature, cost_families.json)` 规范推导，采纳 `A-08`），明确 `PrimitiveSignature.static_geometry` / `WorkKey` 必含集合通信 `group_size` 与互连域、禁含对称 `rank`（`F-B04`）；② 对 2D 连续域，拟合期在 Python 侧用精确整数 2D 单调链生成有界条数（$\le 16$）整数半空间 `linear_le{coeffs, rhs}` + 具名物理谓词（批级 `P >= Q`、MoE `M <= S <= B*M`），C++ 端以 `O(m)` 受检 `i128` 乘加求值（零 C++ 凸包求解器，采纳 `A-02` + `F-B04`）；③ `WorkFeatures` 与 `exact_points` 全程保 `i64`（修复 `work_features.cpp:111-116` 转 `double` 令 `2^53` 与 `2^53+1` 碰撞，采纳 `RC-07`）；④ 保留单点锁定与未认证三角形退回 `exact_points`（采纳 `RC-18` `Leave Alone`）。

### 辩论焦点 3：向 `reviewer-codex` 举证补充 `F-B01`/`A-03`（宿主 ABI 断层）并将 `RC-14`（`ReleaseBundle` 摘要环）升格为 `Must Fix`
1. **提请将 `F-B01`/`A-03` 纳入 `Must Fix`**：
   - `review-r1-codex.md:31` 已确认本机 GCC 10.3.1 无法编译 `std::expected` 且 Docker 不可访问，但未将其列为阻塞项。
   - 本机只读实测确证宿主机为 **`openEuler 22.03 LTS (aarch64)`**（`glibc 2.34`、`GLIBCXX_3.4.28`、`OpenSSL 1.1.1m / libcrypto.so.1.1`、`/usr/bin/python3 3.9.9` 且 20 个 `src/python/` 文件因无 `from __future__ import annotations` 在 3.9.9 上直接导入失败），而 `global-blueprint.md:504,823` 锁死 Ubuntu 22.04（`glibc 2.35` + `OpenSSL 3.0` + C++23 `GLIBCXX_3.4.30+`）动态构建且要求宿主直跑并过动态依赖自检、同时废除建模容器回退——按此执行，Stage 1 产出的 Release 二进制在宿主机上 **100% 自检拒跑**！
   - 最小治本解：① Stage 1 用约 100 行自包含标准 FIPS 180-4 SHA-256 替换 `json_io.cpp:161` 唯一一处 `OpenSSL::Crypto` 调用（零外部加密库 ABI 依赖）；② 冻结离线构建层的便携链接策略（`glibc <= 2.34` sysroot + `-static-libstdc++ -static-libgcc` 或纯静态 `musl` C++23 构建）及 Stage 1–6 纯 CPU 自检所需的 Python `>= 3.10`（含 `scipy`/`sympy`）环境契约。
2. **提请将 `RC-14` 从 `Should Improve` 升格为 `Must Fix`（`Broken`）**：
   - 回查 `global-blueprint.md:815`（`ReleaseBundle` 含 `verification_ids`，自身按 manifest 域内容寻址生成 `release_id`）与 `global-blueprint.md:843`（`PredictionSeal` 含 `release_id`）：若 `verify envelope` / `verify autonomous` 产出的验证收据引用 `release_id`，同时又将其 ID 写入 `ReleaseBundle.verification_ids`，即构成**数学上不可构造的 SHA-256 摘要环**！这属于硬逻辑错误（`Broken`），而非可选改进，必须拆分为“不可变执行身份 `ReleaseBundle`（不含外置验证收据）”与“引用 `release_id` 的独立验证证明（Attestation Receipts）”，并同批规定同目标目录暂存以规避跨挂载点硬链接 `EXDEV`。

### 辩论焦点 4：吸纳 `reviewer-codex` 实证完善 `F-B08`（PP 三循环与 `timing` 布局证据）并坚持保留 `F-B05` / `F-B06` / `F-B09` 关键语义项
1. **吸纳 `reviewer-codex` Ch.4（`L132`）对 `F-B08 (3)` 的修正**：经实仓复查 `third_party/sglang/python/sglang/srt/managers/scheduler_pp_mixin.py:95,101,223,235,368,381,540`，普通 PP（`L95`）、PD Prefill（`L223`）、PD Decode（`L368`）**三条循环**均由 `init_pp_loop_state()` 初始化且在每次 `mb_id` 迭代顶部无条件调用 `self.request_receiver.recv_requests()`，下游均以显式参数传入 `mb_id`。因此无侵入计数器 + 显式参数断言在全部三条循环上均成立，0 补丁且 0 `sys._getframe`！
2. **关于 `A-05` ∩ `RC-09`（`timing` 模式 `LayoutId` 不可获得）**：**完全赞同并纳入 `Must Fix`！** `timing` 不启重 profiler 无法产出完整 `CoarseGraph` 的 `LayoutId`；按 `A-05` 区分“物理原语直出路径（零跨运行 join，直出 `(PrimitiveSignature, WorkKey, WorkFeatures, duration_ns)`）”与“确定性开环微流复合宿主计时路径（去 `layout_id`，以轻量可独立核验的调用/原语/几何见证对齐，采纳 `RC-09` 失格拒绝夹具）”，从根源消除假 join。
3. **坚持保留 `F-B05 (2)(3)`（SymPy 对偶/极值外包络证伪 + 同段短时长差分 `rate_bounded`）**：`RC-06` 与 `F-B05 (1)` 均抓到 `segments` 缺 `clock_domain`；请合议报告同时保留 `F-B05 (2)(3)`——单靠 primal 可行点不能证伪虚假窄外包络 `[40, 60]`，必须明确 SymPy 核验对偶乘子或链式精确极值，并为同段短时长查询规定差分 `rate_bounded` 紧致下界（避免 1 us 核算出 `[-9000, +11000] ns`）。
4. **坚持保留 `F-B06` 全部四项并与 `RC-04`/`RC-05`/`RC-13` 合流**：特别是 `broker.py:231,248` 的 **`quiescent/waiting` 推进信号缺失**、`kv_pool.cpp:62-66,148-152` 的 **`DeferredSorted` 分配期自动排序与 `pages.free` 目标态缺失**、`service.cpp:20-168` 真实 `resource_rpcs` 遗漏，以及 `F-B09`（固定 `1ns` `nominal` 干跑在真实到达间隔下退化为 `batch_size=1` 无淘汰假覆盖）。

---

## 二、对另外两位审查员全部发现的逐条核验表

### 2.1 对 `reviewer-gemini-a`（`A-01..A-08`）的逐条裁决

| 编号 | 实仓/数学复核结果 | 我的立场 | 定级与归并去向 |
| :---: | :--- | :---: | :--- |
| **A-01** | 完全实证成立（`global-blueprint.md:644,648,650–658,784`），与 `F-B03` 独立一致并补充了“复合原语反噬 §6.2”与 `dequeue` 空隙冲突 | **完全支持** | **Must Fix**（并入根因簇 **MF-02**） |
| **A-02** | 物理锥盒角不可达与 schema 缺失完全成立；**局部数学纠偏**：批级下界为 $P \ge Q$（`B=16, q_i=1, c_i=0` 证伪批级 $2P \ge Q(Q+1)$），单请求 $B=1$ 才满足 $2P \ge Q(Q+1)$ | **支持 + 公式纠偏** | **Must Fix**（并入根因簇 **MF-03**） |
| **A-03** | 完全实证成立（宿主机实测 `openEuler 22.03 / glibc 2.34 / OpenSSL 1.1.1m / GCC 10.3.1`，`json_io.cpp:161` 仅 1 处 SHA-256），与 `F-B01` 独立一致 | **完全支持** | **Must Fix**（并入根因簇 **MF-01**） |
| **A-04** | 四项全部经实仓复核 100% 证实：`model_samples.py:11-27` 导 `torch` 不可与 host 混并、`registry.py:140` 导入期解析 v1 `cost_families.json`、`common/io.py` 错排 Stage 6、`src/engine/` 实测 **71** 文件用 `nlohmann::json`、`recipes/scheduler.py:21-45` & `target.py:66` & `probes/scheduler.py:70-90` 活跃消费 `LocalWorkerBinding`/`prebuilt` | **完全支持** | **Must Fix**（并入根因簇 **MF-04**） |
| **A-05** | 完全实证成立（`global-blueprint.md:638,777,784`），`timing` 无重 profiler 无法产出 `LayoutId`，且物理签名定价应消除非必要的跨运行 join | **完全支持** | **Must Fix**（并入根因簇 **MF-05**） |
| **A-06** | 复核成立（`L18, L690–692, L717–718`）：核心管理 IPC 塞入框架文件违背单向依赖，`expand_action` 带 7 个哑字段 | **支持** | **Should Improve**（**SI-02**） |
| **A-07** | 实仓复核成立：`staging.py` 为单卡多 rank 换页且是 `weight_storage.cpp`（经 `backend.py:62,68` `move_weight_`）唯一消费者；`commands.cpp` 中 `execute`/`instantiate` 全仓 0 调用、`work-identities` 为 5 文件旧位置接口；3 处 §2.1 复贴误描属实 | **支持** | **Should Improve**（**SI-05**） |
| **A-08** | 与 `F-B08 (3)` 高度契合，且 `WorkKey.declared_axes` 唯一规范推导应并入 **MF-03**；`pages.free` 表达统一并入 **SI-03** | **支持并分流** | 轴唯一推导入 **MF-03**，其余入 **SI-03** |

### 2.2 对 `reviewer-codex`（`RC-01..RC-18`）的逐条裁决

| 编号 | 实仓/数学复核结果 | 我的立场 | 定级与归并去向 |
| :---: | :--- | :---: | :--- |
| **RC-01** | 100% 证实：`execution_trace.cpp:45` → `verification/engine.py:81-89`、`autonomous.py:7` & `structure.py:12` 导入 `PredictionProcess`、镜像 wheel 改造排在 Stage 6 晚于 Stage 3 握手 | **完全支持** | **Must Fix**（并入 **MF-04**） |
| **RC-02** | 100% 证实：`work_evidence.py` 与 `F-B02` 独立一致；另实证补抓 `probes/scheduler.py:46`（`--local-host-pair`）与 `recipes/scheduler.py:17`（`from ..host_samples import HostCostSamples`）跨 Stage 4/6 断链 | **完全支持** | **Must Fix**（并入 **MF-04**） |
| **RC-03** | 100% 证实：`ActionLayout`（`L638`）漏 `state_slots` 定义、`interface.cpp:32-59` 消费 `causality` 而 `L672` 漏编码、`selection.cpp:250-275` 选择前无 `InterfaceId` 生产者 | **完全支持** | **Must Fix**（并入 **MF-06**） |
| **RC-04** | 100% 证实：`native.cpp:585` `reply(..., nullptr)` 违背 `L724` 互斥非空、`cpu_messages.cpp:88` / `cpu_protocol.py:269` 活跃消费 `transport.post`、Worker `args/body` 未冻结 | **完全支持** | **Must Fix**（并入 **MF-06**，与 `F-B06` 合流） |
| **RC-05** | 100% 证实：`L718` 必填 `result_path` 与 `L819` `--storage-bytes 0` 无持久化新结果冲突，且 `poll_margins` 载体未定 | **完全支持** | **Must Fix**（并入 **MF-06**） |
| **RC-06** | 100% 证实，与 `F-B05 (1)` 独立一致（`segments` 漏 `clock_domain`） | **完全支持** | **Must Fix**（并入 **MF-05**，补上 `F-B05 (2)(3)` 对偶/差分界） |
| **RC-07** | 100% 证实，与 `F-B04` 独立一致，且实证抓出 `work_features.cpp:111-116` 返回 `double` 导致 `2^53` 与 `2^53+1` 碰撞的硬伤 | **完全支持** | **Must Fix**（并入 **MF-03**） |
| **RC-08** | 100% 证实：`L726` `EvidenceGap` 缺 `abi_id`/完整 `members`/`page_geometry`/`mask_geometry`/`topology`，且模板未命中时尚无 `work_point`（`selection.cpp:264-287`） | **完全支持** | **Must Fix**（并入 **MF-06**） |
| **RC-09** | 100% 证实，与 `A-05` 独立一致（`timing` 缺独立布局证明） | **完全支持** | **Must Fix**（并入 **MF-05**） |
| **RC-10** | 100% 证实：`latency-only` 三类轻量事件无法裁定内部调度分叉（`schedule.py:60` 依赖 `TraceReader`），且 `CaptureManifest` 须绑定前置 `PredictionSeal` 摘要而非仅靠 `created_at` | **完全支持** | **Must Fix**（并入 **MF-07**） |
| **RC-11** | 100% 证实，与 `F-B07` 独立编译实测 `yyjson` 完全一致 | **完全支持** | **Should Improve**（**SI-01**） |
| **RC-12** | 溢出反例（`U = INT64_MAX - 1, d=(1,1)`）100% 成立，**但反驳其前提（见焦点 1）**：Max-Plus 证书并非仅缺溢出检查，而是纯结构无价下恒空 | **采纳反例 + 反驳前提** | 溢出检查并入 **MF-02** |
| **RC-13** | 100% 证实：新 ID 同纳秒生成使完整状态查重无法保证终止（须补单调进度/步数上限），`pending_count` 歧义与 `F-B06 (4)` 独立一致 | **完全支持** | 终止条件与 `pending_count` 厘清并入 **MF-06** |
| **RC-14** | 100% 证实且**提请升格**：`ReleaseBundle.verification_ids` 与 `PredictionSeal.release_id` 构成密码学摘要环，属于硬逻辑错误（`Broken`） | **支持并升格** | **Must Fix**（并入 **MF-07**） |
| **RC-15** | 100% 证实：`limits.py:109-110` 的 `process.kill()` 与 `native_session.py:507` 的 `SIGKILL` 须与四处容器超时同归统一取消/宽限契约 | **完全支持** | **Should Improve**（并入 **SI-05** / 优雅退出闭环） |
| **RC-16** | 100% 证实：`json_io.cpp:63` 为 `}`（双表示在 `138-156`）、取模在 `trace_store.py:227`、`-ffp-contract=off` 在 `CMakeLists.txt:52` | **完全支持** | **Nice to Have**（**NH-01**） |
| **RC-17** | 完全赞同：控制与 C++ 引擎分进程隔离是核心资产，不回退单进程 | **完全支持** | **Leave Alone**（**LA-01**） |
| **RC-18** | 完全赞同：单点锁定与未认证多轴退回精确点是反静默外推底线 | **完全支持** | **Leave Alone**（**LA-02**） |

---

## 三、建议合议终局四级分类总表（Root-Cause Clustered）

供 `reviewer-codex` 汇编 `stages/stage-00/review-debate.md` 参考，所有阻塞项均已去重归并根因并标明最小改图动作：

### 3.1 `Must Fix`（7 大根因簇，Stage 0 封板前必须修订蓝图清零）

| 簇号 | 归并来源 | 逻辑状态 | 根因与蓝图必改契约 |
| :---: | :--- | :---: | :--- |
| **MF-01** | `F-B01` + `A-03` | `Broken` | **宿主机 ABI 与编译/运行环境自相矛盾**：剔除 `json_io.cpp:161` 唯一 `OpenSSL::Crypto` 依赖改用自包含标准 SHA-256；针对真实宿主机 `openEuler 22.03 (glibc 2.34 / GLIBCXX_3.4.28 / Py3.9.9)` 明确便携静态/sysroot C++23 构建方案及 Stage 1–6 纯 CPU 自检 Python `>=3.10`（含 `scipy`/`sympy`）环境契约。 |
| **MF-02** | `F-B03` + `A-01` + `RC-12` | `Broken` | **§3.4 Max-Plus 纯结构全称证书恒空 + 复合原语反噬 + 溢出/身份缺口**：Stage 1 纯结构 0 ns 合并严格限于封闭普通 Host 段与同原语同释出锚点（$r_{i+1}\equiv r_i$）多 kernel；跨发射异步突发二选一显式定案（带 L8 气泡下界或定价后量化 Guard 证书，废除异构设备复合原语）；补 `i64` 溢出语义与多动作 `CoarseGraph::scopes.action_id`。 |
| **MF-03** | `F-B04` + `A-02` + `RC-07` + `A-08(轴)` | `Broken` | **§6.2/§6.3 物理签名、2D 联合有效域与 `i64` 精确点断口**：以 `WorkKey.declared_axes` 为唯一轴集（由 `(PrimitiveSignature, cost_families.json)` 推导），冻结 `static_geometry`/`WorkKey` 必含集合通信 `group_size` 与互连域、禁含对称 `rank`；废除物理不可达的“盒角齐全”，在 `cost_families.json` 与 §6.3 冻结 `domain_predicates` 闭合语法（拟合期 2D 整数半空间 `linear_le` + 批级 `P>=Q` / MoE `M<=S<=B*M`，C++ 受检 `i128` 求值）；`WorkFeatures` 与 `exact_points` 全程保 `i64` 禁转 `double`。 |
| **MF-04** | `F-B02` + `RC-02` + `A-04` + `RC-01` | `Broken` | **Stage 1–6 跨阶段生产者/消费者断链与误删/混并闭包**：① `work_evidence.py` 改为 `Keep & Purify`（保 315 行 `WorkEvidence`，仅删 `HostReplay`）；② 拆开宿主机 `acquisition/collectors.py` 与容器侧 `observation/direct_probes.py`；③ 解决 Stage 2 `cost_families.json` 与 `registry.py:140` / `service_model.cpp` 导入/编译冲突；④ 同步排期：`common/io.py` 提前至 Stage 1、定义 `nlohmann::json`（71 文件）分阶段退场契约、`context_def/context_ref` 读写同阶段切换、Stage 3 删 `PredictionProcess` 同批迁 `autonomous.py`/`structure.py`、Stage 4 切净 `probes/scheduler.py:46` 与 `recipes/scheduler.py:17`、明确 `LocalWorkerBinding`/`prebuilt` 接管者并补齐 `compare_actions.py:12` 及共享资源 wheel 排期。 |
| **MF-05** | `F-B05` + `RC-06` + `A-05` + `RC-09` | `Broken` | **§6.1 时钟证书与 `timing` 模式契约缺陷**：① `segments` 补 `clock_domain`；② SymPy 界认证明确为对偶乘子/链式精确极值（Primal 仅证可行），为同段短 `duration` 规定差分 `rate_bounded` 紧致下界（$\ge 0$），并补 `CLOCK_THREAD_CPUTIME_ID` 同 `tid` 校验与驱动线程宿主耗时观测边界说明；③ 删除 `timing` 不可获得的 `layout_id` join 要求，二分“物理原语直出（零跨运行 join）”与“开环微流复合宿主轻量见证对齐”。 |
| **MF-06** | `F-B06` + `RC-03` + `RC-04` + `RC-05` + `RC-08` + `RC-13` | `Broken` | **模板/布局引用、Serving 双通道 IPC、零配额、缺口交接与 `KvPool`/固定点/裕度契约断口**：① `ActionLayout` 补 `state_slots`、`TemplateInterface` 补 `causality`/别名、`select()` 消除 `InterfaceId` 鸡生蛋；② `ipc.worker` 补 `quiescent/waiting`、`reset/teardown`（含 `control_reset_error`）、`protocol`、`transport.post`、逐 `body_tag` 强类型 `args/body`（含空值成功态），分离控制 `resource_rpcs`（含 `declare_resources/state_slots/capacity/prefix.insert/prefix.lock/bind_prefix/release_request`）与观测动作名；③ `run_job` 支持零配额有界内联结果、定死 `poll_margins` 落盘/返回位及管理+Broker `poll/epoll` 多路复用取消；④ 冻结带标签的结构/价格 `EvidenceGap` 完整承接 Stage 6 所需字段；⑤ `KvPool` 补全 `DeferredSorted` 分配期排序与 `pages.free` 目标态；⑥ 同纳秒不动点补单调进度/步数上限终止判据，厘清 `pending_count` vs `unresolved_count`（并采用每候选 $O(1)$ 最新轮询登记）。 |
| **MF-07** | `RC-10` + `RC-14` | `Broken` | **盲测封条/分叉口径矛盾与 `ReleaseBundle` SHA-256 摘要环**：① 拆分不可变执行身份 `ReleaseBundle` 与外置验证收据（斩断 `release_id ↔ verification_ids` 摘要环），同目录暂存避免 `EXDEV` 并把活跃作业清单纳入 GC 根；② 区分纯 `latency-only` 可报告的“首个请求延迟差异”与需独立结构轨迹的“内部调度分叉”，并由 `latency-only` `CaptureManifest` 绑定前置 `PredictionSeal` 摘要实现密码学先后证明。 |

### 3.2 `Should Improve`（5 项）
- **SI-01**（`F-B07` + `RC-11`）：锁定 `YYJSON_READ_NUMBER_AS_RAW`、对象解码后全字节去重（含嵌入 NUL）、Python `parse_float/parse_int/object_pairs_hook`、RAII 防借用视图逃逸，并统一 C++ 浮点格式化为 vendored `yyjson` Schubfach。
- **SI-02**（`A-06`）：将 4 个核心管理 IPC op 归入引擎协议 v2 固有契约（`hello` 改传通用 `framework_contract:{framework,sha256}`），消除核心层对 `sglang_contract.json` 的反向依赖，精简 `expand_action` 7 个哑字段。
- **SI-03**（`F-B08` + `A-08`）：补全 `map_members` 的五层模板 IR 编码（含 `K=0` 语义）；限定发布期 `Guard` 互斥证明的可判定片段；统一 `pages.free` 表达口径（依实证原语决定是否用参数 `Guard` + Stage 6 微探针全穷举）；PP `mb_id` 改用覆盖三条循环（`scheduler_pp_mixin.py:95,223,368`）的无补丁无 `_getframe` 计数器 + 显式参数断言。
- **SI-04**（`F-B09`）：为 `verify envelope` 的 `nominal` 干跑增加可配置步长尺度/到达压缩选项并披露峰值并发、峰值 KV 占用率与淘汰命中数，消除固定 `1ns` 导致的 `batch_size=1` 假覆盖；明确 `latency-only` 零插件下的磁盘编译缓存快照冷编译审计路径。
- **SI-05**（`A-07` + `RC-15` + `F-B02 尾项`）：重审 `staging.py` / `weight_storage.cpp` 与 §7.2 `single_device` 边界、修正 §2.1 三处复贴误描、补齐 `execute`/`instantiate`/`work-identities` 死/旧 CLI 处置，并将 `limits.py:109-110` 与 `native_session.py:507` 纳入统一 `TERM → 5s 宽限 → KILL` 取消契约。

### 3.3 `Nice to Have`（2 项）
- **NH-01**（`RC-16`）：修正 3 处源码锚点偏移（`json_io.cpp:138-156`、`trace_store.py:227`、`CMakeLists.txt:52`）。
- **NH-02**（`F-B10`）：统一 §4.2 与 §6.1 集合通信词表命名风格（`reduce`、`all_to_all`、`p2p`）。

### 3.4 `Leave Alone`（3 项）
- **LA-01**（`RC-17`）：维持 Python 原生控制与 C++23 仿真引擎双进程隔离边界。
- **LA-02**（`RC-18`）：维持单点严格锁定及多轴联合域未认证时退回 `exact_points` 的拒绝底线。
- **LA-03**（三方共识）：保留已核验的 370 文件分母账本、Canonical Digest v2 可读十进制黄金向量及“先封预测后采无插桩真值”盲测架构。
