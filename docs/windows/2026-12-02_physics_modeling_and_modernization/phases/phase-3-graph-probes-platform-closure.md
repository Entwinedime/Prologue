# Phase 3：图粗化、探针与硬件平台底层闭包

**代码闭包（Closure B）**：`src/engine/core/graph/` + `src/probes/`（`ascend/`、`pytorch/`）+ `src/python/prologue/integrations/platforms/` + `src/python/prologue/integrations/runtimes/`（全闭包 56 个文件 / 约 10,582 行）

---

## 一、问题背景与为什么走这一步

这四个目录构成了 Prologue 完整的**物理底层闭环**：**原生进程探针采集 → Ascend/PyTorch 轨迹分析与校时 → 执行图投影与宿主粗化**。将它们划为同一个逻辑闭包一次性打透，同时解决三类紧密缠绕的问题：

1. **宿主异步发射碎片化**：Ascend 两级异步发射把控制线程和发射线程切成海量微秒级碎片，拉低计时信噪比、放大事件数与构图耗时；
2. **探针可靠性隐患与真实环境扰动**：原生探针存在 C-ABI 空指针、POSIX 中断误崩、热路径全局锁争用以及长窗口刚性零漂移校时失配等问题，且缺乏面向真实环境的轻量性能采集模式；
3. **底层代码债集中**：`core/graph/` 结构体普遍混杂 JSON 序列化与重复内部校验；`platforms/ascend/`（27 文件 / 6k 行）与 `runtimes/pytorch/`（5 文件 / 1k 行）存在大量无类型裸字典透传、过长函数、重复防御检查与历史冗余胶水。

把这整块物理底层闭包放在 Phase 2（性能层）之后统一重构，既能立刻借助 Phase 2 的新性能层和 Phase 1 的真机标尺验证粗化与轻量探针效果，又能一趟把所有底层 C++ 与平台 Python 代码彻底理顺瘦身，不再反复进出同一批文件。

---

## 二、核心架构与双重改造逻辑

### 1. 因果保真的 Host 异步突发粗化（`src/engine/core/graph/`）
- **合并对象**：将同一作用域内、中间无任何外部同步/控制/状态切换的连续非阻塞异步发射段，在宿主侧收拢为粗粒度连续块——控制线程合并为单个控制宿主块，发射线程的多组“launch 前准备 + launch 后收尾”合并为单个发射宿主块；设备流侧保持清晰物理边界。
- **绝不跨越的因果切点**：凡遇到流等待（`stream wait`）、同步拷贝、跨卡通信会合、KV/Slot 资源读写切换、数据端口导入导出或子作用域进入，严格保留切点。
- **兼顾两态物理真实的双端连边**：起端保留异步提交源语义（保证队列入队根与流等待快照语义完全等价）；尾端以纯顺序边约束末尾设备算子的**启动时刻**（而非完成时刻）不早于宿主控制线程提交它的时刻，同时忠实于 Device-bound 与 Host-bound 两种瓶颈态。
- **发射线程活跃时长标签**：在投影证据与 Ascend 平台提样逻辑中，发射线程合并块按组成子区间的**活跃服务时长之和**计算标签，彻底避免把跨线程空等时间双计进宿主成本；同步切断宿主块对无关高维设备特征的盲目继承。
- **单一归属落点**：粗化作为紧接图投影之后的独立纯图变换步骤落地，不入侵时间线调度核心。

### 2. 原生探针排雷、去锁与双模式轻量采集（`src/probes/` + `platforms/ascend/`）
- **外部 C-ABI 与 POSIX 边界加固**：修净拦截器空指针未定义行为、POSIX 文件读写与关闭遇信号中断重试（不再动辄强杀进程）、防止 C++ 异常跨越 C 接口。
- **热路径去锁与长窗口分段仿射校时**：探针热路径由全局互斥锁改为线程局部缓冲，仅在停采刷盘阶段汇合；将刚性零漂移校时升级为支持长窗口时钟漂移的分段仿射校准，确保长流录制稳定对齐。
- **结构采集与轻量性能采集双模式分离**：模板确立后或面向真实推理环境采样时，支持彻底关闭逐微秒全量宿主追踪与重型回调（做到真正零回调开销，而非跑完回调不落盘），仅保留轻量设备、通信与粗化宿主计时，大幅压低真实服务畸变与磁盘占用。

### 3. 全闭包现代化、瘦身与彻底去防御（全部 56 个文件完整梳理）
- **`src/engine/core/graph/` 全面整理**：参照 Phase 2 样板，将 `graph/` 核心头文件与 JSON 序列化彻底解耦（解析与写出收拢到独立边缘 I/O 模块）；审视并消除图构建、状态访问与投影内部面向同仓上游的重复防御校验；统一现代 C++23 值语义、视图类型与清晰所有权。
- **`src/probes/` 全面整理**：用轻量 RAII 管理文件句柄与动态库资源，消除 C 风格裸指针与手拼字符串隐患，确保在严格编译警告与 sanitizer 下干净通过。
- **`integrations/platforms/ascend/` 与 `integrations/runtimes/pytorch/` 全面现代化与瘦身**：
  - 逐文件梳理全部 32 个 Python 模块：补齐 Python 3.11 强类型契约，以不可变数据类与强类型枚举取代层层透传的裸字典；
  - 拆解超长函数、合并职责重复或过度碎切的薄壳文件，清除过时分支、重复分析逻辑与历史防御疤痕；
  - 明确区分“外部原始 trace/SDK 输出解析边界”（保留一次严格校验）与“内部分析流水线”（互信无重复检查），把纯轨迹分析算法与文件/进程外壳剥离干净。

---

## 三、关键风险、误区与应对思路

- **风险 1：粗化尾端错用提交边或连至完成端点导致因果错乱**
  - *应对*：尾端必须用纯顺序边连接至末尾设备算子的启动边界，并在多拓扑（含 PD、PP、MoE、多流、同步拷贝）图上严格核验无环性与流等待快照等价性。
- **风险 2：发射线程（`submission`）标签把等待间隙算进 CPU 耗时**
  - *应对*：严格基于被合并子区间的活跃服务时长求和，并通过真实无插桩长流标尺核验端到端耗时不漂移。
- **风险 3：平台适配层瘦身时误删真实的硬件/驱动兼容边界**
  - *应对*：明确区分“Ascend CANN / 驱动 / POSIX 等不可控外部边界”（保留并加固）与“同仓 Python 模块间互相猜忌的重复类型与字段核验”（彻底删除）。

---

## 四、期望达成的逻辑效果与阶段交接

- **期望达成的逻辑效果**：
  - 宿主异步发射碎片大幅收拢（期望单域宿主区间压缩至约三分之一左右，发射线程碎片成倍减少），宿主测时信噪比与仿真流畅度同步提升；
  - 原生探针在长窗口下稳定无崩溃、无时钟漂移，轻量性能模式相较全量模式显著降低真机时延畸变与落盘量；
  - 本闭包全部 56 个文件（图层 C++、探针 C++、Ascend/PyTorch 平台 Python）完成逻辑理顺、显著瘦身、现代语法升级与内部防御清零。
- **交接给 Phase 4**：
  - 交付干净轻薄的 `core/graph`、稳健低畸变的 `src/probes` 以及现代化的硬件平台适配闭包；
  - Phase 4 紧接完成 `src/engine/` 其余全部 C++ 模块的现代化与收官，实现 100% C++ 源码清理完毕。

---

## 五、施行前探索

起草 `phase3/plan.md` 前，重点核实以下具体源码锚点与拓扑预演：

- **图粗化与引擎交接核对**：对照 [projection.cpp](../../../../src/engine/core/graph/projection.cpp) 与 [timeline.cpp](../../../../src/engine/core/serving/execution/timeline.cpp#L148-L227) 的 `SubmissionRoots` / `StreamWait`，在既有全部多拓扑图（含 PD 跨角色、PP3 阶段交接、MoE AllToAll）上离线预演异步突发粗化规则，核查多流和同步拷贝切点与各域真实压缩比。
- **探针与 Ascend 平台具体缺陷锚点**：
  - [native_calls.cpp:L101-L113](../../../../src/probes/ascend/native_calls.cpp#L101-L113)（`RuntimeLog::append`/`close` 遇 `EINTR` 直接 `std::abort()`）与 [native_calls.cpp:L143,L391-L405](../../../../src/probes/ascend/native_calls.cpp#L391-L405)（`dlsym` `name == nullptr` UB 与 `dlpi_name` 判空）；
  - [runtime_timing.cpp:L38-L67](../../../../src/probes/ascend/runtime_timing.cpp#L38-L67)（全局 `std::mutex` 改 `thread_local` 缓冲，并与轻量模式开关打通）；
  - [profiling.py:L166](../../../../src/python/prologue/integrations/platforms/ascend/runtime/profiling.py#L166)（`AscendHostProfile` 分段仿射长窗口校时）与 [trace_store.py](../../../../src/python/prologue/integrations/platforms/ascend/trace_store.py)（643 行大文件结构与解析边界清理）；
  - [ascend/analysis/](../../../../src/python/prologue/integrations/platforms/ascend/analysis)（`commands.py` 608 行、`spans.py` 582 行、`queue_dependencies.py` 等大函数与冗余防御梳理）及 [ascend/reference/](../../../../src/python/prologue/integrations/platforms/ascend/reference)（确认哪些仅服务于历史旧验证轨、可精简或下沉）。
- **真机三方对照方案**：在真实 910B 代表配置上安排“完全无插桩 vs 全量结构探针 vs 轻量性能探针”三方对照，实测畸变与落盘降幅。
