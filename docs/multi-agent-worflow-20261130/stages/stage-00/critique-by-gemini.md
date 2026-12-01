# Stage 0 对抗交叉质询报告：`planner-gemini` 质询 `plan-codex.md`

> **审查对象**：`stages/stage-00/plan-codex.md`（631 行）
> **核验基线**：`refactor/clean-architecture` @ `4bd4bca` 真实源码
> **质询维度**：① 未砍彻底的历史兼容包袱或结构/观测层豁免盲区；② 新引入的附带复杂度或隐式假设；③ 跨语言/上下游调用链遗漏（均附精确 `file:line` 锚点与反例）

---

## 一、肯定应采纳的亮点（先立共识，不无的放矢）

在进入尖锐挑刺前，确认 `plan-codex.md` 中确有 4 项硬核工程亮点值得在 `spec.md` 中吸收：
1. **§2.3 Max-Plus 气泡反例（`plan-codex.md:244`）**：`r=(0,20,21), d=(1,1,100)` 精确证明仅保留首发射与末完成下界在“前短后长 + 大提交间隙”场景下会低估完成时刻（`102` vs `121`），提醒 Stage 1 必须对发射气泡设显式守卫。
2. **§2.1 `std::expected<T, Error>` 统一错误模型（`plan-codex.md:161-172`）**：用类型化 `Errc` + RFC 6901 Pointer 替代跨边界裸异常。
3. **§4.1 4 字节大端长度前缀帧（`plan-codex.md:356`）**：比当前 `common/control_peer.py:22-35` 换行分隔 JSON 更安全，避免转义歧义与扫描开销。
4. **§5.4 明确列举 `src/engine/core/graph/observation.cpp` 与 `projection.cpp` 的逐行顺序假设（`plan-codex.md:196-206`）**：提供了极细粒度的 Stage 1 改造清单。

---

## 二、核心质询清单（14 项实锤问题）

### 维度一：未砍彻底的历史兼容包袱与结构/观测层豁免盲区

#### [C-01] 保留已失消费者的 `perf_event_open` 内核采样，裁撤不彻底（`plan-codex.md:82, 445`）
- **原方案表述**：§1.2（line 82）对 `src/probes/ascend/thread_activity.cpp` 判 **M 4/6**；§5.2（line 445）保留“从 `perf_event_open` 保留显式授权的活动线程采样，仅观测注册线程和必要的 scheduler switch”。
- **源码实证与击穿**：
  - `plan-codex.md:137` 已明确 **D 6** 彻底裁撤 `verification/fixed/`（原唯一真正消费 `sched_switch`/`sched_waking`/`futex` 阻塞唤醒时间线的下游）。
  - 查看 `src/probes/ascend/thread_activity.cpp:96-118` 与 `src/python/prologue/integrations/platforms/ascend/runtime/profiling.py:44-124`：`perf_event_open`（`PERF_COUNT_SW_DUMMY + context_switch = 1` + `mmap` 环缓冲 + `CAP_PERFMON` / `privileged: true`）在删除 `fixed/` 后已无任何不可替代的消费者；`plan-codex.md:445` 自己下一句即承认“宿主 API 服务优先使用线程 CPU 时钟（`CLOCK_THREAD_CPUTIME_ID`）和独立明确的进入/退出点”。
  - **结论**：保留一条需要内核特权、环形缓冲丢包处理与独立维护的 `perf_event_open` 分支，是典型的“没砍彻底的遗留包袱”，直接违背 D6 最小性原则。应全量移除 `perf_event_open` 路径，统一用 `CLOCK_THREAD_CPUTIME_ID` + 无锁线程局部 `aclrt*` 区间扣减。

#### [C-02] `latency-only` 与 `timing` 割裂为三模式，且禁止加载插件/`LD_PRELOAD` 将致 `verify autonomous` 冷编译护城河失效（`plan-codex.md:446-448, 609, 621`）
- **原方案表述**：§5.2（line 448）规定“真值 `latency-only` 是验证入口，进程不加载采集插件和 `LD_PRELOAD`”。
- **源码实证与击穿**：
  - 查看 `src/python/prologue/verification/autonomous/autonomous.py:41-46` 与 `src/python/prologue/integrations/frameworks/sglang/observation/native_session.py:130-138`：端到端真值基线**强制要求**收集 `specialization_loads`，若真值窗口内发生算子冷编译/加载，必须以 `reference_loaded_specializations` 拒绝资格！
  - 而真值运行若完全不加载插件且不加载 `LD_PRELOAD`，则 Triton `JITFunction.cache_hook`（`ascend/runtime/profiling.py:126-150`）与 C++ 侧 ACLNN/ATB/HCCL 编译探测（`src/probes/ascend/native_calls.cpp`）全部失明，且甚至连 `NativeTiming.receive`/`publish`（`sglang/observation/host_timing.py:394-424`）的调度器入口/首尾 token 精确打点都无法获取（只剩外围 HTTP/Engine 客户端异步队列噪声）！
  - **结论**：三模式割裂自相矛盾。应收敛为唯一两正交模式：`structure`（全 Profiler）与洁净 `timing`（零 `torch_npu.profiler`、零 `perf_event_open`，常开零开销 `specialization_loads` 审计与按需打开轻量动作计时）。

#### [C-03] 裁撤 `modeling` 运行镜像（`plan-codex.md:147, 621`）未闭合宿主机 glibc/OpenSSL ABI 与 `ModelingProcess` 断链
- **原方案表述**：§1.6（line 147）裁决“**D** 独立 `modeling` 运行镜像，宿主运行 Release C++”，§6.4（line 621）强调“宿主运行 Release C++，构建镜像层可提供先前 `modeling` 工具链”。
- **源码实证与击穿**：
  - `docker/images/modeling/Dockerfile:1` 基于 `ubuntu:24.04`（glibc 2.39, OpenSSL 3），而 `docker/images/control/Dockerfile:1` 及 `sglang/Dockerfile:1` 基于 `ubuntu:22.04`（glibc 2.35）。若用 `modeling` 构建阶段编译出的动态链接二进制直接拿到 Ubuntu 22.04 宿主机或 `control` 容器内运行，将直接因 `GLIBC_2.38/2.39` 符号缺失崩溃！
  - 并且全仓 `src/python/prologue/host/runtime/docker.py:42-96`（`ModelingCommand`/`ModelingProcess`）、`host/acquisition/production.py:53`（强检 `DockerImage.inspect(arguments.modeling_image)`）、`host/workflow/prediction.py:125,152-153`、`example/coarse_graph/run.py:56` 均强耦合 `--modeling-image`。`plan-codex.md` 在裁撤表里直接写“**D** 独立 modeling 运行镜像”，却既未规定静态/同底座编译约束（如 `control`/宿主同 glibc 基座或 musl/静态链接），也未列出剥离全仓 `--modeling-image` CLI 与 `ModelingProcess` 改造契约。

#### [C-04] `pages.free` 瞬态空队列分支的裁决含糊，留下重新裂变模板的豁免口子（`plan-codex.md:323, 348`）
- **原方案表述**：§3.3（line 323）称 `SG/shared/resources.py:184` “释放契约按实质 `noop / staged / released` 和 `released_pages` 表达”，并在 line 348 举例 `released_pages == 0`。
- **源码实证与击穿**：
  - 查看 `src/python/prologue/integrations/frameworks/sglang/shared/resources.py:178-190`：当前引发 Azure 256 模板缺口的真凶正是 `release_target_empty = (destination.numel() == 0)`（即空闲池/延迟池是否恰好为空的瞬态内部容器状态）。
  - `plan-codex.md` 既没有明确声明“禁止把空闲池/延迟池是否为空编入 `condition`”，又新引入了 `noop / staged / released` 三态枚举；其中 `staged` vs `released` 本身就是由静态部署模式 `page_reuse`（`deferred_sorted` vs `prepend`，`control/resources.py:423`）决定的静态配置而非动态分支，而 `noop`（`indices.numel() == 0`）在 `control/resources.py:225-226` 早已提前 `return` 根本不发动作！保留冗余的运行时 `condition` 维度只会给 Stage 2 制造不必要的模板笛卡尔积。

---

### 维度二：新引入的附带复杂度与隐式假设（违背 D4 / D6 / D7）

#### [C-05] §2.3 粗化“按局部序中点固定二分 + 首版仅证同释放/零延迟”将致昇腾粗化大面积失效且撕碎特征复用（`plan-codex.md:241, 244, 247`）
- **原方案表述**：
  - Line 241：“同算子的一整组为第一候选，若需子候选，按局部序中点固定二分。”
  - Line 247：“首版时间检查仅实现显式同释放、零延迟交接和可由非负项逐项支配的证书，超出证明能力保留细粒度运算。”
- **双重反例击穿**：
  1. **中点二分人工撕裂极大区间**：考虑一个包含 40 个连续设备 kernel 的 Decoder Layer，在第 27 个 kernel 处有一条硬边界（如 `all_reduce` 或 `aclrtMemcpy`）。整段 `[0..39]` 失败后按中点二分：先切 `[0..19]`（成功）与 `[20..39]`（含 27，失败）→ 再切 `[20..29]`（含 27，失败）与 `[30..39]`（成功）→ 再切 `[20..24]`（成功）与 `[25..29]`... 最终本应自然形成的 2 个物理完整块 `[0..26]` 与 `[28..39]` 被人工劈成 **4–5 段随机位置碎片**！只要不同层或不同 shape 增减 1 个算子，二分切点全部漂移，直接打碎 Stage 5 的 `WorkSignature` 复用与模型合池！**唯一对称且物理稳定的划分法是：先按受保护硬边界切出极大连续区间，再在极大区间内做合并判定，严禁机械中点二分。**
  2. **首版“同释放/零延迟”证书在昇腾真机上几乎恒为假**：昇腾 NPU 上每个 Decoder Layer 内 30+ ACLNN 算子是由控制线程逐个异步 `enqueue` 到驱动线程、再由驱动线程按序下发到流执行的（$r_1 < r_2 < \dots < r_k$，且每步存在微秒级 `Host` 调度与驱动入队开销）。它们既不满足“同释放”，也不满足“零延迟交接”。按 line 247 的首版证书范围，几乎所有昇腾层内设备突发都会回退到细粒度单核保留——**直接让 Stage 1 的图约简彻底空转**！
  - **正确平衡点**：在极大无硬边界同作用域区间内，对于已知设备主导（或满足首发射 + 末发射下界、可选保留长尾大核前发射锚点）的原子算子突发执行合并，而不是拿“单核级同释放证书”自我锁死。

#### [C-06] §5.5 C++ 运行时引入通用高维整数精确 `ConvexHull` 与有理数重心证书：存在指数面数、128 位整数溢出与稀疏单纯形误杀三重风险（`plan-codex.md:532-543`）
- **原方案表述**：`ValidEnvelope` 引入 `ConvexHull{axes, vertices}`，要求在 C++ 运行时对高维多轴（如 `attention_tokens_pairs` 4 轴、MoE 多 peer 轴）用“预计算的精确面约束或有理数重心证书”校验成员资格。
- **工程与数学反例击穿**：
  1. **精确面约束整数溢出与依赖缺失**：`src/engine/CMakeLists.txt:1-53` 仅有 `yyjson` 与 `OpenSSL::Crypto`，无 GMP / CGAL / QHull。对 4 维特征点（如 `attention_pairs ~ 10^7`），计算超平面精确整数法向量涉及 $4\times 4$ 行列式（量级可达 $(10^7)^3 = 10^{21} > 2^{63}$，求内积可达 $10^{28}$），普通 `int64_t` 直接溢出；若要手写高精度大整数 + Double Description / Simplex LP，将凭空引入上千行极高缺陷率的几何代数引擎！
  2. **稀疏采样高维凸包误杀（维数灾）**：在 4–5 维空间中，仅靠 15–30 个锚点张成的精确凸包体积占合法物理操作域的极小比例，大量物理上完全处于内插支撑区内的正常推理批会被误拒为 `out_of_envelope`，引发补采死循环。
  3. **最小正交解**：真正要防的是① 空 `bounds: {}` 外推与② 训练集共线/秩缺外推（如只在 `tokens = 128 * members` 线上训练）。这只需“每动态轴严格闭区间 `[low, high]`（单点锁死 `[v, v]`）+ 拟合期设计矩阵 QR/SVD 满秩检验（秩缺即拒绝晋级多轴斜率）+ 物理不等式约束（如 $q \le k$）”即可 100% 闭合，无需高维精确凸包求解器。

#### [C-07] §4.1 `prologue daemon` 9-RPC 微步状态机 + 游标分页 `trace`/`execution_inputs` 违反最小性（D6）、内存有界性（D7）与单向解耦（D4）（`plan-codex.md:356-385, 550`）
- **原方案表述**：引入 `init`, `session_open`, `step{until_ns, max_ticks}`, `query`, `trace{after, limit}`, `execution_inputs{after, limit}`, `gap_scan`, `session_close`, `shutdown` 9 种 RPC；`session_open` 接收 CAS Digest 由引擎直读 `store/objects/sha256/...`。
- **击穿**：
  1. **全仓零微步需求**：`predict run/explore`、`verify structure/autonomous/envelope` 全部以完整作业（运行至完成或首个不可继续缺口）为粒度；没有任何消费者需要停在任意 `until_ns` / `max_ticks` 单步调试！
  2. **游标分页 `trace{after, limit}` 破坏 $O(1)$ 内存（D7）**：Azure 256 等长负载 `execution.jsonl` 体积达数百 MB。当前 `tools/execution_trace.cpp` 流式顺序落盘仅占 $O(1)$ 内存；若改为通过 RPC 游标翻页拉取，C++ 守护进程要么把全部 trace 囤在内存（OOM 风险），要么自己再写一套带随机偏移索引的磁盘分页器，纯属附带复杂度。
  3. **C++ 引擎直读 Python CAS 目录布局破坏分层边界（D4）**：`session_open` 传 `store` 路径 + Digest，迫使 C++ 引擎硬编码理解 `store/objects/sha256/<2>/<62>` 与 `refs/` 布局（`plan-codex.md:550`）。C++ 引擎应保持存储无关，只接受宿主解析后的只读文件路径（或句柄），CAS 寻址唯一归属 Python `LibraryStore`。

#### [C-08] §3.2 `src/shared/` 拆为 7 份 JSON Schema 造成“三头同步”重债（`plan-codex.md:307-315`）
- **原方案表述**：在 `src/shared/` 下维护 7 个独立文件（`contract.json` + 5 个 `.schema.json` + `cost_families.json`），再用 CMake 生成表。
- **击穿**：`plan-codex.md:315` 自己也承认“数组 ID 引用、唯一性、DAG、状态等跨对象约束由类型验证器完成”。这意味着 C++ `decode()` 和 Python `dataclass` 仍须手写全量结构解析与语义校验，7 份长达数千行的 JSON Schema 反而变成**第三套必须手动同步的平行 DSL**（任何字段微调要同步改 JSON Schema + CMake codegen + C++ struct/decode + Python dataclass）。最小最优设计是 `src/shared/` 仅保存**跨语言常量真源表**（`cost_families.json` + `sglang_contract.json` 共 2 个文件），结构契约由双端强类型编解码 + 共享 `<5s` 跨语言黄金对拍测试直接锁死。

#### [C-09] §2.1 浮点系数强编码为 16 位 hex 位串损害可审计性（`plan-codex.md:188`）
- **原方案表述**：`plan-codex.md:188` 要求“需要精确浮点的系数编码为 16 位小写 IEEE-754 binary64 位串”。
- **击穿**：C++23 `std::to_chars`、Python `repr(float)` 与 `yyjson`（内置 Ryu 算法）对有限非负零 `double` 的最短十进制表示已数学证明 100% 比特级无损往返（bit-exact round-trip）。把 `costs.json` 中的回归斜率编成 `"40450ccccccccccd"` 等不可读十六进制字符串，既无额外精度收益，又破坏人类审查与排障可读性（违背 D9）。

---

### 维度三：跨语言 / 上下游调用链精确遗漏（附 `4bd4bca` 精确 `file:line`）

#### [C-10] 遗漏导致 $O(T)$ `replay` 历史树膨胀的真正控制层生产者开关与组装链
- **原方案遗漏**：`plan-codex.md:354` 仅标注了 `SG/shared/selection.py:314,335`，漏掉了实际开启并向每步 `work` 注入膨胀历史的**两处上游调用链**：
  1. `src/python/prologue/integrations/frameworks/sglang/control/flow.py:36-40`：`retain = (scheduler.ps.pp_size == 1 and scheduler.experts is None and scheduler.server_args.disaggregation_mode == "null"); self.selection = BatchSelection(self, retain_preparation=retain)`；
  2. `src/python/prologue/integrations/frameworks/sglang/control/flow.py:73-74`：`if preparation := self.selection.preparation(batch): work["preparation"] = preparation`（以及 `shared/calls.py:81-83` 将 `work["preparation"]` 递归透传给全部子调用帧！）。
- 若 Stage 3 只改 `selection.py` 而不同步清理 `flow.py:36-40,73-74` 和 `shared/calls.py:81-83`，跨调用链会出现死参或残留空字段污染。

#### [C-11] 遗漏 C++ `ServingSession` / `NativeController` 中两处已存在的精确事件保活悬空点
- **原方案遗漏**：`plan-codex.md:398-402` 笼统讨论 `Timeline` 重写与 `EventLease`，但完全漏掉了 `4bd4bca` 基线中实际存在的两处隐式保活悬空 bug：
  1. `src/engine/core/serving/session.cpp:82-89`：`pending` 列表中未返回操作的 `returned` 与 `caller_returned` 事件未加入 `retained`；
  2. `src/engine/core/serving/controller/native.cpp:543-552, 627`：`--execution-trace` 下 `action_values` 所绑定的 `observation` 返回事件未被 `append_retained_events` 加入保活列表，仅靠 `timeline_.tails_` 偶然免于回收！
- 必须在 Stage 3 契约与 `tests/cpp/serving.cpp` 中针对这两条精确路径显式加锁回归反例。

#### [C-12] 遗漏容器超时强制 `--signal=KILL` 的完整三处调用链（仅改 Python `SIGTERM` handler 无法生效）
- **原方案遗漏**：`plan-codex.md:575` 仅列举 `limits.py:88`, `docker.py:21,75`, `exploration.py:94`, `prediction.py:276`，**遗漏了三处直接绕过进程 `SIGTERM` 的硬杀入口**：
  1. `src/python/prologue/host/workflow/prediction.py:138-139`：`--entrypoint /usr/bin/timeout ... --signal=KILL`；
  2. `src/python/prologue/host/acquisition/capture.py:107-111`：`--entrypoint /usr/bin/timeout ... --signal=KILL`；
  3. `src/python/prologue/host/runtime/docker.py:61-76`：`ModelingCommand` 使用 `--entrypoint /usr/bin/timeout ... --signal=KILL`。
- 不将这三处的 `--signal=KILL` 统一改为 `--kill-after=5s --signal=TERM`（或宿主机软停宽限期），`plan-codex.md:575` 设计的全套优雅中断落盘机制在超时场景下根本没有机会执行！

#### [C-13] 遗漏多成员注意力反演与本地采集会话碎片化的精确调用链根因
- **原方案遗漏**：`plan-codex.md:579, 601` 在论述 Stage 6 采集重构时仅锚定了 `contracts.py:54`（`dense_worker`）和 `recipes/scheduler.py:214,220`，漏掉了真实导致局部采集失败与高卡秒开销的两个直接调用点：
  1. `src/python/prologue/integrations/frameworks/sglang/acquisition/recipes/attention.py:180-198`：`contexts()` 完全忽略 `invocation["members"]`，在 `members >= 3` 非均匀 Decode 批上无法构造满足 `(members, kv_tokens, attention_pairs)` 的合法序列长度；
  2. `src/python/prologue/integrations/frameworks/sglang/acquisition/recipes/services.py:24-25`：`LocalSchedulerWork.session_key` 将原始 `invocation`（含步号/瞬态上下文）和 per-rank `domain` 直接拼入 session key，导致每个独立步与同构 rank 都强制冷启新会话。

#### [C-14] 遗漏跨语言白名单第二拷贝点、Docker `src/shared/` 打包断链及 `source_clock.py` 未声明的 `scipy`/`sympy` 依赖
- **精确源码三连断链**：
  1. `src/python/prologue/integrations/platforms/ascend/host/services.py:104-105` 硬编码了第二份 `uniform = {"all_reduce", ...}` 集合，与 `src/engine/adapters/sglang/templates.cpp:25-27` 双头维护；`plan-codex.md:124` 对 `AS/host/services.py` 的迁移说明漏掉了此白名单收归 `src/shared/`；
  2. `docker/images/sglang/Dockerfile:43-61` 与 `docker/images/control/Dockerfile:10-21` 在基线中均未复制 `src/shared/`，且 `pyproject.toml:35-36` 使用的是 `[tool.setuptools.data-files]`（在 `control/Dockerfile:22` 纯 `PYTHONPATH` 布局下根本不会生效！）；
  3. `plan-codex.md:133, 607` 明确要求保留 `src/python/prologue/verification/core/source_clock.py:384-386` 的 `scipy.optimize.linprog` 与 `sympy` 核验，但 `pyproject.toml:1-36` **完全未声明 `scipy` 或 `sympy` 依赖**，且与 §6.4（line 618）声称的“仅用标准库”存在运行环境脱节！必须在 Stage 0 明确：要么将 `source_clock.py` 降维为纯标准库 `fractions.Fraction` 区间/多边形裁剪（`source_clock.py:19-76` 的 `ClockSegment` 本身已纯用 `Fraction`），要么显式把 `scipy`/`sympy` 写入 `pyproject.toml` 可选 `[verification]` 依赖并固定到镜像构建清单。

---

## 三、供 `@coordinator` 裁定 `spec.md` 的建议收敛原则

1. **取精去繁**：采纳 `plan-codex.md` 的 `std::expected<T, Error>`、4 字节长度前缀帧、Max-Plus 发射气泡守卫意识与显式 `ActionId`；同时果断砍掉其 7-Schema 三头体系、9-RPC 微步游标分页 daemon、C++ 高维精确有理数凸包、粗化中点二分与未删净的 `perf_event_open` / 无插件 `latency-only` 割裂。
2. **闭环对齐**：将 `[C-03]`（`modeling` 镜像/glibc ABI 与 `ModelingProcess`）、`[C-10]`（`flow.py` + `calls.py`）、`[C-11]`（`session.cpp` + `native.cpp` 悬空保活）、`[C-12]`（三处 `--signal=KILL`）、`[C-13]`（`attention.py` + `services.py`）和 `[C-14]`（`pyproject.toml` 打包与 `scipy`/`sympy` 依赖）全部写死进 `spec.md`，确保 Stage 1–6 执行期零隐藏断链。
