# Phase 10 敏捷诊断与端到端运行审计

日期：2026-12-04；分支 `physics-modeling-and-modernization`；基线 `699d9d3`，含既有未提交修复。本轮保留整个 `data/phase10/store/`，未执行 commit/push，未访问 `.personal/` 或 `docs/note.md`。

**结论：功能严格闭包、结构匹配；Prefill 准确性存在显著 Class 2 口径问题，待用户裁决。历史分布式挂起已定位阶段与超时机制，底层触发原因尚无充分证据。** 本报告是每场景一次参考的诊断结果，不是 3× 最终验收。

## 1. 增量闭包：结果与实际代价

最终 release：`31105fbe860842f08b2126292742778d`。`01b-explore-incremental/recovery/result.json` 为 **complete，2/2 predicted**；两组均 strict、0 外推，恢复验证自身 **0 新采集、0 卡秒**。

| 负载 | P95 TTFT（ms） | 平均 TPOT（ms） | TPS |
|---|---:|---:|---:|
| p10-short-c1 | 1275.035067 | 96.126396 | 5.888998 |
| p10-med-c4 | 1288.128369 | 97.369959 | 27.213681 |

本次闭包还需要额外的页释放修复与两次定向补采，原来的三处修复未使 01b 一次自动收敛。实际过程如下：

1. 首轮复用旧 store，硬件与拓扑缺口均为 0；短/中场景分别剩 745/1089 个 `config_private` 缺口。
2. 原始 `01b` 跑了 14 个配对 Host 会话：10 qualified、2 incomplete、2 untriggered；原生占用 **1759.780388 秒 / 3519.560777 卡秒**，CLI 墙钟 **1984.94 秒**。后续引擎在最终页释放附近报 `serving stalled: no runnable event, future control boundary or native action`，原始根目录结果保持 partial。
3. 新发现并修复一个明确 Class 1：原生页释放结束后才知道的 `released_pages` 没有进入轻量 Host 记录，配对结构带 `released_pages=5`，计时记录缺字段，造成 9 个区间无法配对。由 `shared/resources.py` 从实际原生输出张量尺寸记录该值；`observation/timing.py` 保留同一个参数对象，观察开销列入 auxiliary。未改任何物理计时口径、成本公式或拟合参数。
4. 用公开 `library acquire/publish` 对已保存的短/中页释放需求各补一次：两次均 **14/14 qualified**，分别 **124.383684 / 123.243540 秒**，同时贡献两 rank 的样本。随后在恢复子目录再次严格运行 `predict explore --deployment`，达到 2/2。

因此，本轮补库总账是 **16 次原生容器启动、2007.407613 秒、4014.815225 卡秒、64 次 ModelRunner 启动**。其中 2 次是显式定向补采；最后的 explore 预算表显示 0 次，不能据此抹去前面的成本。原来的 4 份原语数据、101 个探针点及所有模板均保留复用，没有重采 Wave 0 或原语探针。

同目录更换镜像被工作区指纹保护拒绝，未产生采集。原始 `inputs/task.json` 与需求记录均已原样恢复；后续使用 `recovery/`，没有改写原始失败为成功。剩余的收集器停滞仍需单独定位，页释放补齐后的严格完整预测成功不等于该停滞缺陷已修复。

证据：`data/phase10/analysis/{01b-wall-time.txt,agile-01b-before-output-dimensions-result.json,agile-close-pages.log}`、`runs/01b-explore-incremental/acquisition/sessions/agile-{short,med}-final-pages/`、`runs/01b-explore-incremental/recovery/`。

构建核验：引擎增量构建为 `ninja: no work to do`，SHA-256 为 `7c403a52edcd4fbc5ab771a526bc2e499f74908bc3efb801a2034772324378b4`；冻结输入校验通过。页释放回归修复前稳定报 `KeyError: released_pages`，修复后通过；相关两容器测试各 33 项、5 项按环境跳过，相关源码 lint 通过。

最终镜像：sglang `f98fd92b54ad`、control `2207a6b90650`、modeling `714f7f2cf777`；推理/控制镜像的 SGLang revision 均为 `4e155ecc31af486c2878af4943a41c8378f69525`。相关镜像内源码逐字节核对记录在 `analysis/agile-final-image-check.txt`，完整镜像 ID 在 `analysis/agile-docker-images.txt`。

## 2. 独立参考与结构验证

两组最终预测均在 **10:09:09 UTC 之前封印**，第一份独立参考随后开始；参考未写入 store。两份 `verify autonomous --sealed-prediction` 均为 **compared / training separate / reference qualified / specialization_loads=[]**，SHA-256 封印校验通过。

| 负载 | Native P95 TTFT ms | Native TPOT ms | Native TPS | TTFT MAPE | TPOT MAPE | TPS 相对偏差 |
|---|---:|---:|---:|---:|---:|---:|
| p10-short-c1 | 741.593500 | 87.726721 | 7.775198 | +71.9318% | +9.5748% | −24.2592% |
| p10-med-c4 | 722.831620 | 89.589444 | 34.486729 | +78.2059% | +8.6846% | −21.0894% |

MAPE 本身无符号；表中“+”表示这两场均高估延迟。P95 是有限请求样本的分位数：c1 为单请求值、c4 为四请求最大值；不代表总体尾延迟置信区间。严格预测分别有 **127350 / 189522** 次工作查询，外推、常数外推、transition band 均为 0。

**`verify structure`：p10-short-c1 为 structure_matched，training separate，actions_matched，724 动作、101222 个顺序边界，`counts={}`、findings 为空。** 187690 个事件全部有测量约束；因跨时钟因果约束微调 177 个，最大 266999 ns。结构验证使用实测条件重放，和独立成本预测评分分属两项证据。

执行计划漏了结构详采所需的 **`--resource-trace`**。第一次普通 med 详采上的验证报 `KeyError: request_input_attempts`；源码确认该字段只在 `resource_history` 启用时发布。随后对 short 单独以 `--resource-trace` 捕获、`--keep-intermediates` 投影，再验证通过；未给缺失字段补空值，也未改验证源码。

med 的提前并行投影在 **57.89 秒**内成功；脚本重复调用同一目录时被非阻塞工作区锁拒绝。随后复用已完成的中间产物继续提取，没有为这个编排冲突追加真机采集。

轻量 Host 录制仍有观测扰动，不能直接充当自然延迟：

| med 录制模式 | TTFT ms | TPOT ms | TPS |
|---|---:|---:|---:|
| latency-only，评分基准 | 722.832 | 89.589 | 34.487 |
| host-timing | 808.488 | 130.928 | 25.130 |
| CANN 详采 | 2020.927 | 1095.635 | 3.527 |

因此，Host 成本使用配对提取并扣除观察区间，端到端准确性只使用 latency-only。两 rank 的 Host 提取均匹配 **24/24 batch**，无 missing、unmatched call、lost_threads、cold scope；rank 1 另记 1 项 `runtime_sequence` 对齐诊断。各配对 1938 次同步传输，时钟队列修正区间分别为 ±95/±75 ns（详见 JSON）。本轮没有重复实验，σ、CV 和 2σ/3σ 门槛均不作估计。

证据：`sealed/agile/*/seal.json`、`verify/agile-autonomous/*/result.json`、`verify/agile-structure-p10-short-c1/{result.json,comparison/actions.json}`、`analysis/agile-instrumented-latency.json`、`analysis/agile-med-host-samples-r{0,1}.json`。

## 3. FA3 与单步成本对账

最终库中的 `paged_attention` 采用 `fa3_api_envelope`：extend 为 constant **16.962369 ms/API**，decode 为 constant **0.416903 ms/API**；仿真按 ns 舍入后，36 层分别计 **610.645284 / 15.008508 ms**。`primitive_probes.py` 将 event 放在整个 `flash_attn_with_kvcache` API 前后，期间的同步元数据读取与 CPU 空隙进入包络；当前图又独立保留同作用域的 Host/copy，并把这个包络记在 stream 上。这是跨 CPU/设备计时域的 Class 2 问题。

下表均为 **med、单 rank、36 层之和，单位 ms**。Decode 为 23 步平均；纯 FAInfer 来自 SDK 的 864 个对应 kernel/rank。Host 实测为扣除观察区间后的配对服务；“调用墙钟”按计划取 `call.enter → call.return` 与轻量录制 `raw_interval`。

| 步骤/rank | 纯 FAInfer | Host+copy 实测 / 预测 | 包络预测 | 调用墙钟 实测 / 预测 | ΔFA3-double | ΔFA3,wall |
|---|---:|---:|---:|---:|---:|---:|
| Prefill / 0 | 1.267767 | 641.840 / 612.485 | 610.645 | 642.820 / 612.179 | **609.377518** | **−30.640852** |
| Prefill / 1 | 1.339587 | 613.536 / 626.752 | 610.645 | 614.496 / 626.448 | **609.305697** | **+11.952122** |
| Decode / 0 | 0.483252 | 19.890 / 19.058 | 15.009 | 20.820 / 18.653 | **14.525256** | **−2.166420** |
| Decode / 1 | 0.476071 | 20.301 / 18.988 | 15.009 | 21.850 / 18.573 | **14.532437** | **−3.276540** |

计算严格遵循计划：`Δdouble=min(Σenv−Σkernel, Σhost+copy_pred)`；`Δwall=Σ(pred_call_wall−real_host_call_wall)`。单层 FAInfer 中位数分别为 Prefill **35.171/37.511 μs**、Decode **13.340/13.160 μs**。

**成分双计上界与作用域墙钟增量明显不等。** 原因可在轨迹中量化：Prefill 的 FA3 设备完成晚于各自 `call.return` 的尾长之和为 **603.378/602.817 ms**，Decode 为 **8.388/8.339 ms**。包络的延迟可经作用域之外的同步/依赖进入关键路径；只比较 API 的返回墙钟会漏掉该尾部。尾长之和仍不是可直接从端到端延迟删除的数值。

以下为实际执行轨迹恢复的 **med 关键路径**，各行加总恰好等于封印预测，未把两 rank 的并行工作相加：

| 关键路径分量 | P95 TTFT ms | 平均 TPOT ms |
|---|---:|---:|
| FA3 stream 包络 | 610.645284 | 0 |
| FA3 Host/copy | 618.619500 | 18.653364 |
| 非 FA3 Host | 28.842775 | 78.716595 |
| 非 FA3 设备/传输 | 29.687324 | 0 |
| 配置设备残差 | 0.333486 | 0 |
| **预测合计** | **1288.128369** | **97.369959** |
| **独立 Native 基准** | **722.831620** | **89.589444** |

TTFT 上 Host/copy 占 **50.26%**、FA3 包络占 **47.41%**、其余设备项占 **2.33%**。Decode 包络有服务成本，但在本轨迹中被其它工作覆盖，不能据成分上界推算去重后的 TPOT。short 的对应 TTFT 分量为包络 **610.645284 ms**、FA3 Host/copy **618.538860 ms**、其它 Host **26.457928 ms**、其它设备 **19.392995 ms**。

单步服务量与并行关系也应分开：

| med 步骤/rank | 非 FA3 设备 | FA3 包络 | Host（FA3 / 其它） | 设备残差 | run_batch 墙钟 | 服务合计−墙钟 |
|---|---:|---:|---:|---:|---:|---:|
| Prefill / 0 | 30.006 | 610.645 | 612.485 / 142.147 | 2.105 | 1266.267 | 131.121 |
| Prefill / 1 | 30.004 | 610.645 | 626.752 / 143.432 | 2.016 | 1266.617 | 146.233 |
| Decode / 0 | 15.116 | 15.009 | 19.058 / 97.369 | 0.131 | 95.264 | 51.419 |
| Decode / 1 | 15.117 | 15.009 | 18.988 / 96.671 | 0.131 | 94.736 | 51.179 |

最后一列是跨 lane 的覆盖量，包含 Host–Host 与 Host–Device 重叠，不是误差。CANN 详采的设备粗区间还包含排队/等待影响，未拿它代替无插桩的真实墙钟。

**裁决边界：** 约 609.3 ms 的 Prefill 重复成分相当于真实 TTFT 的 **84.3%**，并大于本场 **565.297 ms** 的总高估，提示其它分量存在抵消；这不等于已验证可获得 609.3 ms 的端到端收益。按计划定义的 `Δwall`，只有 rank 1 Prefill 为正且仅为真实 TTFT 的 **1.65%**，没有达到正向 ≥5% 门槛；本轮也没有自然 σ。应确认 **Class 2 计时域冲突与关键路径风险**，同时明确：计划的作用域墙钟阈值尚未通过，不宣称正式 FA3 墙钟验收完成。未改物理模型。

证据与复现：`analysis/agile-trace.py`、`agile-reconcile.py`、`agile-trace-p10-{short-c1,med-c4}.json`、`agile-reconciliation.json`，以及两组封印 `execution.jsonl`。

## 4. 端到端运行冗余总账

下表“原生占用”取 `execution.json`/receipt 的 `native_charged_ns`；卡秒为占用乘卡数，包含导入、初始化、预热、导出和清理，并非 AICore 忙碌秒。“会话墙钟”取 demand 到 receipt 的文件时间包络，包含准备与资格核验，不含 receipt 之后的全部发布操作。calibration 是 scheduler_batch 的子项，不能再加到总计。

| 运行 / 规则 | 原生占用 s | 会话墙钟包络 s | 卡秒 | 原生容器 | 成功 manifest 申报的 ModelRunner 启动 | 合格产物 / 发布 |
|---|---:|---:|---:|---:|---:|---:|
| 01 / worker_initialization | 60.461452 | 60.504 | 120.922904 | 1 | 2 | 1 / 1 |
| 01 / scheduler_batch（含 calibration） | 2026.557480 | 2095.316 | 4053.114960 | 18 | 46 | 73 / 73 |
| 01 / primitive_probe | 85.745783 | 87.072 | 110.390021 | 4 | 0 | 4 / 4 |
| 01 / scheduler_host_service | 558.272994 | 610.836 | 1116.545988 | 10 | 18 | 14 / 14 |
| 01b / paired_scheduler_host_service | 2007.407613 | 2061.680 | 4014.815225 | 16 | 64 | 56 / 56 |
| **总计** | **4738.445322** | **4915.408** | **9415.789099** | **49** | **130** | **148 / 148** |

失败初始化没有成功 manifest，其已尝试启动的 worker 不计入 130。旧运行还记录了 **22 对、44 个 prediction core/control 容器**；原始 Docker 事件历史不足以恢复全部旧后处理容器数，表中不把缺失遥测填成 0。01b 从本轮事件流实测到会话准备/核验阶段 **60 个 modeling 容器启动**；发布阶段及预测启动另计。完整逐会话、逐产物列表见 `analysis/agile-runtime-ledger.json`。

旧运行有 **4 个无合格产物会话**，共 **737.200771 秒、1474.401542 卡秒，占原生占用 26.99%**：600.615 秒初始化挂起、一次约 14.2 秒预算截止失败，以及两次约 61 秒的 untriggered Host 采集。

### calibration 的实际成本与消费

`a786017790` 原生占用 **443.749 秒、887.499 卡秒**，一个容器启动 **14 个 ModelRunner**，包含主切面以及 3 个 calibration × structure/timing × TP2。calibration 额外贡献 **12 次 ModelRunner 启动、0 个额外 Docker 容器**。

| 子切面 | structure + timing 的 worker 区间下界 s | 对应卡秒下界 | 发布成本表 |
|---|---:|---:|---|
| single-prefill | 31.063909 | 62.127818 | host + device |
| joined-forward | 32.905521 | 65.811041 | host + device |
| joined-result | 25.649330 | 51.298660 | host + device，另有 merge 结构 |

子 worker 的区间不包含完整 Python 导入和父进程清理；没有逐子进程全墙钟遥测，不能把以上下界冒充 calibration 的完整占用。全部 6 份成本表都进入了库的 `sources`。生成时共 319 行：189 行 Host、130 行 Device；最初拟合分别选入 189/127 行，最终为 **189/118 行**，其余 12 行 Device 没有参与当前拟合。

| calibration 表 | 产生行 | 最终拟合行 | 实际模型片段中确认的训练行下界 | 加入 med 完整几何回放后的训练行 |
|---|---:|---:|---:|---:|
| single-prefill Host | 78 | 78 | 56 | 56 |
| single-prefill Device | 57 | 48 | 28 | 28 |
| joined-forward Host | 61 | 61 | 48 | 61 |
| joined-forward Device | 38 | 35 | 19 | 23 |
| joined-result Host | 50 | 50 | 尚未在模型片段确认 | 42 |
| joined-result Device | 35 | 35 | 尚未在模型片段确认 | 28 |

方法：逐产物 content ID 对照最终 `costs.sources`、`training_rows/primitive_training`，再用 `cost-points --bindings` 查询。med 独立观察图的 **1592 个唯一几何查询全部 covered**；实际两个场景各首个 Prefill/Decode 的模型图中，2146 个查询可重绑定，另 180 个的展开图重提取键尚未完整映射到库。后者是分析覆盖边界，**不是严格预测的成本缺口**。表中“下界”只使用可重绑定的真实模型片段；完整几何回放还覆盖调度/后处理，不能冒充逐次实际 `model_ref` 消费日志。细目见 `analysis/agile-consumption.json`。

因此可确认 single-prefill / joined-forward 成本表已被消费；joined-result 的通用 Host/Device 行也被完整 med 几何回放选中，不能把这两张表整体归为浪费。两组实际轨迹分别只有 **34 / 50 次 filter，0 次 merge**，所以 `structure/joined-result.json` 的 merge 分支本轮未触发，是为未来能力预备的结构证据。对未直接映射的行保留“未确认”，不等同于“未使用”。

最终库包含 **94 张服务样本表、4 张原语表、32 个模板录制来源**。旧 worker binding 被两场选用；11 类活跃物理原语的探针模型被本轮查询选中，MoE/EP/P2P 等未触发能力不作覆盖声明。所有 148 个合格产物均已发布，发布、拟合、实际查询三种口径已分开。

逐产物分类结果为：**31** 张表可在实际模型片段确认训练来源，**67** 张表目前只在完整 med 几何回放确认选用，**48** 份其它结构产物缺少逐项消费追踪，另有 **1** 份已选用的 worker binding 与 **1** 份未触发的 merge 结构。未确认项保留未知状态，不列作确定浪费。

本轮独立诊断另外启动 **5 个原生参考容器**，包括补开的结构详采，合计 **399.571311 秒、799.142622 卡秒**，未写入训练库。可追溯的预测 core/control 启动共 **70** 个：冷运行 44、01b 原始运行 8、恢复验证 8、两组封印 4、两次单场诊断 4、结构重放 2。投影/后处理的完整旧容器总数缺少历史事件，仍不编造全局精确总数。

已有确定的重复成本：新运行只从当前 `structure_session` 查找结构来源，旧 store 的模板命中不等于旧 raw session 可被新会话直接选用；镜像指纹变化也阻止直接复用旧图。于是少量缺口仍触发两个独立 native 进程，每个配对会话约 123–131 秒。两种观测隔离有价值，重复初始化本身应单独优化。

## 5. 600.615 秒分布式挂起：可证结论与未知项

目标：`01-explore-cold/acquisition/sessions/b9309a3cc5…`。实际 **600.6152495 秒、1201.230499 卡秒**；命令为 `--runtime ascend --network host --ipc host`，物理卡 `[0,1]`，两 rank 均已绑定 NUMA 6。外层 timeout 为 600 秒，最终记录是 `TimeoutExpired`，没有原生 Gloo 抛出的超时栈。

可证的失败阶段是 **SGLang distributed 初始化尚未结束**：两 rank 已打印 `Init torch distributed begin`，并各有两条“连接到 1 个预期 peer”的 Gloo 成功日志；没有 `Init torch distributed ends`，没有完成后的 binding/capture manifest。两 rank 的 runtime 各只有 5 条队列分配记录。`NativeWorkerLayout` 在 `_init_runtime` 返回后才运行，因此该次挂起尚未进入布局构建、预热、模型观测或页释放。

源码边界：

- `local_runners.SchedulerRunner.run` 经 `PortArgs.init_new` 取得端口；不同于完整 serving 的 `NativeRendezvous`，这条路径没有使用保留所有权并检查回环可达性的 TCPStore listener。
- SGLang 顺序创建 HCCL device group、Gloo CPU group、TP message queue；CPU group 连接完成后仍会执行对象广播与 message-queue READY 握手。后者存在无超时 `recv()`；Gloo group 默认超时为 **7200 秒**。外层 600 秒因此先终止容器，不能把它称为“Gloo 自身 600 秒超时”。
- `gloo_timing.cpp` 在观测窗口外仍转发原生符号，但 ticket/采样锁路径没有启用；原始日志也没有符号解析失败。已在无卡、`runc --network none` 下用同一 interposer 通过 10 次 Gloo 建组/barrier，并通过 SGLang message-queue 握手；对应日志为 `analysis/agile-gloo-{probe,mq-probe}.log`。

挂起使用的旧镜像与当前镜像内 `libprologue_gloo.so` **SHA-256 完全相同**：`b0c33f07ce7ca999069f9cc3e3db76bf4ab095bcbc10471e34ae922f2c57181e`，见 `analysis/agile-gloo-image-hashes.txt`。这排除了“本轮重建换了 Gloo 拦截器二进制”的解释，不能据此排除其历史运行时锁序问题。

**历史现场没有线程栈、端口和 socket 快照，无法进一步证明当时卡在 Gloo、HCCL、ZMQ READY 或动态符号解析的哪一条调用。** 目前定位到初始化链和超时放大机制；底层触发原因未闭环。网络 host 已启用、Gloo 已连接，均不足以据此断言后续握手成功，也不足以认定网络配置就是根因。本轮不修改通信机制。

## 6. 分类与后续决策

| 分类 | 本轮事实 | 处置 |
|---|---|---|
| Class 1，已修复 | 页释放输出尺寸未进入 Host 记录，实机资格核验缺 9 区间 | 单一生产者补元数据，保留参数引用；回归、镜像重建、两次 14/14 实机资格核验、strict 2/2 闭包 |
| Class 1，执行条件 | 计划普通详采缺 `--resource-trace`，结构验证缺字段 | 补短场景结构参考与保留中间件的投影，724 动作匹配；未改验证源码 |
| Class 1/2，待单独定位 | 不完整成本下 collect-gaps 尾部停滞，未导出可供下一波补采的完整缺口结果 | 已用公开 acquire/publish 恢复闭包；引擎停滞根因未修，不加 fallback 补丁 |
| Class 2，待用户裁决 | FA3 API 包络与独立 Host/copy 跨域重复；尾部等待不完全落在同一调用作用域 | 保留全部量化结果，不改计时/投影/拟合；正式 scope-wall 阈值未满足 |
| Class 3，观测边界 | 只有一次重复；Host/Profiler 录制有明显扰动；无自然 σ | 不报 CV、不以实测误差回调参数；端到端评分仅用 latency-only |
| 未定类，启动异常 | 历史 600.615 秒初始化挂起没有现场栈 | 保留已证阶段和未决触发因素，未归咎于某个通信库 |

建议用户按以下顺序决定后续工作：

1. **P0：批准 FA3 的一个物理口径方案，并先定义作用域外尾部的验证口径。**
   - **2A，优先建议：纯设备核口径。** 为 FAInfer 建立真正的纯 kernel/device-event 探针或可靠核时长提取，API 准备、同步 copy、线程占用各自计费。需修改原语计时依据与训练数据，物理解释最清晰；公共 API 外围套 event 仍会记录 CPU 空隙，不能直接改一个字符串。
   - **2B：包络吸收作用域。** 保留现有 API 包络，明确吸收其覆盖的 Host/copy 服务并去重，保留线程占用、copy/提交/同步的因果端口。改动较小，但跨资源占用及异步尾部需要专门验证；不宜直接清零整棵 Host 子树。
   - 两案都只用独立训练采样重新建模，再做封印评分；约 609 ms 是诊断上界，不作为补偿常数。
2. **P1：消除反复初始化和补库串行长尾。** 同镜像、同配置优先定位已有 raw session；建立持久可定位的来源索引，跨镜像仍重新资格核验。随后考虑将多个 cuts 放进一次 worker 生命周期，继续分开结构观察与轻量计时。基线是 01b 的 **16 容器 / 64 ModelRunner / 33.457 分钟原生占用**，不能只优化“容器数量”。calibration 的 merge 结构可改为按缺口触发，保留其通用成本样本的现有收益。
3. **P1：定向查清两个阻塞。** 对 collect-gaps 页释放尾部保存最后一个未完成事件及 actor/端口状态，先建立无卡最小复现；对分布式初始化，在 90 秒截止前保存 Python/C++ 线程栈和 TCP/ZMQ 状态，按同一输入做窄范围 A/B，再决定是否统一 local runner 的 rendezvous。禁止仅延长 600 秒预算。
4. **P2：修正执行计划，完成最终验收。** 结构详采显式开启 `--resource-trace`；在新的独立 store 目录进行最终冷启动复验，保留本次 store；对批准后的模型做 3× latency-only 和低扰动尾部测量，届时才计算自然 σ/CV 并应用正式 Class 2 墙钟阈值。

实验输出与所有辅助脚本均在忽略的 `data/phase10/`。原始 release `90ee1f2646fc4a46a38670f3d28852c0` 仍在、`.library.lock` 存在、staging 残留为 0。最终 `git status --short` 保留既有改动，并增加本报告、页释放生产者的 4 行元数据修复及相应回归；没有提交或推送。
