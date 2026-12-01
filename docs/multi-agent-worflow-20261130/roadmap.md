# 全仓全量第一性原理去过拟合重构总路线（Master Roadmap）

## 总体原则：全仓无死角重审，拒绝局部修补

本次重构覆盖全仓 **100% 业务与验证子系统**（`src/engine/`、`src/probes/`、`src/shared/`、`src/python/`、`docker/`、`example/`、`docs/design/`）。**即便原有结构与控制层具备良好的设计骨架，也绝不将其视为免检禁区**——所有模块一律从第一性原理（合理性、正确性、完备性、最小性、最优性、可演进性、可信度）重新审视存在必要性与抽象纯净度，彻底清除历史演进沉积的冗余抽象、隐式耦合、双轨分支与指标过拟合补丁。

全流程按严格的自顶向下定标、自底向上筑基切分为 **Stage 0 → Stage 7** 八个阶段，逐阶段走完“双核盲规质询 → 隔离构建 → 三方举证辩论 → 权威终裁 `git commit` 封板”闭环：

---

## Stage 0：全仓逐模块盘点与全局目标架构总契约锁死（`0 卡秒`）

- **覆盖范围**：全仓 `src/`、`docker/`、`example/`、`docs/design/` 全部目录与跨语言边界。
- **核心任务**：
  1. 对全仓六大环节所有子模块开展无死角盘点，产出一份完整的**《全仓模块去留与重构裁决矩阵》**（逐模块明确：保留提纯 / 合并重写 / 彻底裁撤）；
  2. 预先锁死跨层公共契约（统一 JSON 编解码与错误处理边界、原子粗图契约、五层模板与跨语言共享声明 `src/shared/`、结构 ↔ 性能窄签名契约、控制 IPC 协议、双库不可变存储格式），写入 `global-blueprint.md`，防止后续分阶段实施时出现上下游接口漂移。

---

## Stage 1：C++23 基础契约、因果粗图投影与统一粗化内核全量重构（`0 卡秒`）

- **覆盖范围**：`src/engine/core/contracts/`、`src/engine/core/graph/`。
- **核心任务**：
  1. **`contracts/` 提纯与统一**：理顺 `JsonFile`/`Publication` 流式读写与写一次发布契约，消除 `nlohmann::json` 与 `yyjson` 双套接口割裂及第三方异常泄漏，清理位置多态隐式数组编码（如 `ActionLayout` 槽位重载），重审 `Expression` 溢出安全代数与 `ContextValues` 压缩表示的最小完备性；
  2. **`graph/` 全链路重构（`NativeObservation → CoarseProjection → GraphCoarsening → CoarseGraph::validate`）**：消除对输入工作数组排列顺序或事件整数 ID 等于拓扑序的一切未声明隐式假设；建立严格满足扫描顺序对称性与单调性的多级异步提交管线双边因果三明治粗化（原生支持同算子多 kernel 共享外层单点入队锚与封闭双线程交接折叠，保持 `GraphWork` 100% 原子纯净，零计费分摊字段侵入、零双模态开关）；
  3. **底层确定性自检套件**：建立无第三方重框架依赖的 C++ 原生契约与图代数/粗化对称性/畸形输入拒绝自检程序（`< 2s`）。

---

## Stage 2：参数化子图模板引擎与框架结构降维层全量重构（`0 卡秒`）

- **覆盖范围**：`src/engine/core/templates/`、`src/engine/adapters/`、`src/python/prologue/integrations/frameworks/sglang/{abi,shared}/`。
- **核心任务**：
  1. **C++ `templates/` 全量重整**：从头审视 `EntryExtraction`、`TemplateCompiler`、`InterfaceConstruction`、`FamilyIndex`、`TemplateSelection`、`TemplateLibrary::instantiate` 与 `local.cpp` 跨库导入规则；彻底移除全仓零调用的子树嫁接体系（`supplement-template` / `template-evidence` / `ObservedBranch`）；以规范化内容摘要取代深层 `nlohmann::json` 红黑树比较键，收紧跨层引用与资源槽契约；
  2. **SGLang 结构降维与条件谓词去过拟合**：全面重构 `adapters/sglang/templates.cpp`、`workers.cpp` 及 Python `sglang/{abi,shared}/`——清理针对特定用例硬编码的瞬态容器状态切口与逐批大小膨胀谓词（如 PD `prebuilt_*` 硬绑 `eq(members, K)`），彻底消灭运行期源码 AST 反编译 `exec`、`sys.settrace` 逐行局部变量嗅探与 `sys._getframe` 栈帧窥探，将全部框架符号与分支契约收敛至显式版本化 `abi/`，并将 C++/Python 双写的控制信号与端口白名单抽入 `src/shared/` 单一真源；
  3. **模板层契约自检**：补齐参数化维度谓词合成、跨层接口闭包、候选唯一性与重绑定的纯 CPU 确定性自检。

---

## Stage 3：无卡原生控制运行时、资源状态机与仿真执行引擎全量重构（`0 卡秒`）

- **覆盖范围**：`src/engine/core/serving/`、`src/engine/tools/`、`src/python/prologue/common/control_peer.py`、`src/python/prologue/integrations/frameworks/sglang/control/`、`src/python/prologue/integrations/runtimes/pytorch/control.py`。
- **核心任务**：
  1. **C++ 资源与时间线内核加固**：全面重构 `KvPool`（引入 `O(pages)` 物理页状态位图严防重复释放与在用冲突）、`PrefixIndex`、`SlotPool`、`GraphDependencies`（RAW/WAR/WAW 在途保护）、`CommunicationLinks` 与分块 `Timeline`（排空同纳秒并发到期事件后再唤醒控制查询、显式登记并保活未完结 `pending` 与 `observation` 边界事件、消除对 `tails_` 的巧合依赖）；
  2. **统一常驻会话引擎与敏感度透明化**：彻底合并 `serve` 与 `serve-batch` 为单一全功能常驻会话协议（原生支持 `trace`、`execution-inputs` 与惰性缺口扫描，删除无消费者 `stdio` 控制分支），在非阻塞轮询边界零开销统计并输出**轮询悬崖裕度（Polling Cliff Margin）**以显式揭示闭环离散分岔风险；
  3. **Python 无卡控制与 Broker 提纯**：重整单线程守卫预加载 `fork`、`NativeCalls` 单连接合并帧 Broker、虚拟时钟隔离、PP 共识唤醒与 PD 门控轮询，清除每步塞入动作载荷的 $O(T)$ 全历史准入树 `replay` 膨胀包袱，补齐资源池与时间线并发因果自检。

---

## Stage 4：原生探针、多时钟提取与平台观测层全量重构（`0 卡秒`）

- **覆盖范围**：`src/probes/`、`src/python/prologue/integrations/platforms/ascend/`、`src/python/prologue/integrations/runtimes/pytorch/capture.py`、`src/python/prologue/integrations/frameworks/sglang/observation/`。
- **核心任务**：
  1. **C++ 原生探针与缓冲重构**：修复 `dlsym(nullptr)` 空指针 UB、`RuntimeLog` `EINTR`/短写自杀与二进制切片裸取模盲切；用每线程无锁分块缓冲替代全局互斥锁 `samples_mutex`，收敛百核 `perf_event_open` 环形缓冲开销，清理或解耦构建期重编覆盖 `libnpu_profiler.so`（`dumper.patch`）的脆弱私有 ABI 依赖；
  2. **统一分段仿射时钟与编译特化监控**：将主机时钟校准统一升级为周期采样分段仿射模型（与设备时钟校准同构，根除长窗口零漂移刚性报错），补齐昇腾原生 ACLNN/ATB/HCCL 编译特化检测与全集合通信入口覆盖；
  3. **观测模式矩阵大收敛**：裁撤叠床架屋的补偿运行模式与脆弱的跨运行三级启发式调用树/块几何配对，清除抛自定义异常劫持模型前向（`AttentionReturned` / `EmbeddingReady`）及 `__new__` 私有属性拼装黑魔法，确立结构录制与无扰计时之间基于确定性动作标识的干净对齐机制，并补齐时钟代数与区间对齐单元测试。

---

## Stage 5：“结构 ↔ 性能”窄契约与物理多元性能建模全量重构（`0 卡秒`）

- **覆盖范围**：`src/shared/cost_families.json`、`src/engine/core/performance/`、`src/python/prologue/common/cost.py`、`src/python/prologue/host/performance/`。
- **核心任务**：
  1. **重立“结构 ↔ 性能”物理签名窄接口**：彻底废除按 `(整图 TemplateDefinition JSON, 数组位置下标 interval)` 绑死微模型的脆弱位置耦合，确立基于**规范化物理算子/工作语义签名**与纯净物理特征（`WorkFeatures`：剔除 MoE `peer == rank` 片内自环行数污染、补齐异步搬运字节特征、隔离池容量背景噪声）的窄定价契约，使同类算子跨层、跨控制分支自然共享物理模型；
  2. **重构物理回归选型、池化与诚实有效边界**：消除基准折线对称零偏差代数自锁，打通超定多坐标点与多维物理模型（二元 Attention、多维通信与专家计算）的选型与独立录制验证通道，解除共享结构源导致的验证折数塌缩；重审并简化成本共享机制（严禁抹除成员溯源、严禁跨阶段混池或降级已证实物理线性模型）；**100% 封死任何单点或平底非常数工作生成空 `bounds: {}` 静默放行全局外推的后门**，以 `< 5s` 数学性质与边界拒绝自检锁死证据单调性。

---

## Stage 6：宿主编排、双库管线、轻量原语采集、验证体系与外围文档全量收口（`0 卡秒`）

- **覆盖范围**：`src/python/prologue/host/`、`src/python/prologue/integrations/frameworks/sglang/acquisition/`、`src/python/prologue/verification/`、`docker/`、`example/`、`docs/design/`。
- **核心任务**：
  1. **宿主编排与声明式双库构建（`host/`）**：清除三层 `PredictionProcess` 套娃与单目标配置常驻零命中退化，统一 `--storage-bytes` / `AllowanceExhausted` / 优雅中断信号落盘与孤儿容器恢复契约（废除物理拷贝二进制挤占配额）；在 `host/libraries/` 原生提供从原始采集会话到不可变发布库的确定性一键构建与内容寻址增量缓存；
  2. **轻量原语直驱采集（彻底终结历史步重放）**：砍掉 `recipes/scheduler.py` 从第 0 步重放数千步 `Scheduler` 历史的反模式与 `dense_worker` 硬编码封锁；建立**“无模型资源/分配器原语全分支微探针（`< 1s` 穷举 `pages.free` 空/非空与 `RadixCache` 全部有限分支）+ 正交微流锚点建库 + 跨 TP Rank 合组的零重放算子直驱批探针”**，诚实收敛单卡分片能力边界；
  3. **独立验证层精炼与全仓镜像/文档同步**：重构 `verification/`——精简裁撤低投入产出比的重型历史固定图内核唤醒归因包袱，消除 `LocalTemplateEvidence` 同源 C++ 自编译循环自证，为 `verify envelope` 接入动态控制器干跑分支预检，强化核心三柱（`verify source` 原始 SDK 对账 + SymPy 有理数时钟 + 独立粗化分区、`verify structure` 全图因果等价、`verify autonomous` 盲测封条 + 无插桩真值对照）；同步重建核验双容器镜像（`docker/`）、整理 `example/` 公开入口并全面对齐 `docs/design/` 静态设计契约与全仓确定性自检总入口。

---

## Stage 7：新架构端到端真机闭环采集与多拓扑/真实长流诚实对账（有界真机阶段 · 启动前向用户确认）

- **覆盖范围**：全栈端到端真机闭环验证。
- **核心任务**：
  - 在 Stage 0–6 全仓代码、容器镜像与纯 CPU 确定性自检套件 100% 封板后，基于全新架构从零采集干净的正交微流锚点库、资源原语全分支库与无插桩 `latency-only` 参考；
  - 跑通多并行拓扑（TP / PP / PD 分离 / MoE-EP）与真实生产长流（Azure `32 → 128 → 256` 请求）端到端盲测预测与结构/真值对账，如实输出新架构在零历史包袱、零凑指标补丁下的纯净能力基线与里程碑报告。
