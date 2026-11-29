# 多配置模拟预测大范围验证与独立采集收益对照日志

## 2026-11-27 — 建窗：开启 M1–M3 短里程碑多配置模拟预测验证窗口

**范围**　承接上一窗口阶段收口提交 `53f1464`，切出新分支 `multi-config-prediction-validation`，建立只读纲领 `outline.md`、三段短里程碑计划 `plan.md` 与初始状态 `status.md`。

**改动**　经用户、AGY 与 Codex 三方复盘达成共识，正式确立本窗口四条执行铁律：① 主线反转，完整拓扑短流优先出多配置模拟预测结果（M1 TP2/4/8 & Mistral → M2 PD/PP/MoE-EP → M3 Azure 真实流量与 8 域总表），单卡建库与局部算子提速独立取证不阻塞主线；② 采集反特例红线，局部探针仅限可由明确输入复现的弱状态算子，冻结 `recipes/scheduler.py` 并严禁新增逆向调度状态构造剧本；③ 冻结前事前预登记轻量参考重复次数 `K` 并按请求级中位数聚合，严禁事后补测挑拣；④ 强制 M1/M2/M3 三处停机门控，单点超过 2 轮修复或 3,000 卡秒强制止损汇报。

**验证**　基线 `53f1464` 已通过 AGY 全量代码品质与四维隔离审计（219 模块 0 环 0 缺失、>550 NE = 0、>25L 代码墙 = 0、`ruff` 0 错、0 `.pyc`），本批仅建窗未触发真机采集（累计 0 卡秒）。

**结论与限制**　窗口就绪，交由 Codex 在干净工作区上启动 M1，完成 M1 交付表后停机待审。

## 2026-11-27 — M1：冻结评分接入与首份 TP2 开发来源

**范围**　重建运行资产，接入冻结前预登记的轻量参考，并启动完整拓扑短流的建库流程。

**改动**　矩阵将每例两或三份独立轻量参考的路径固定在冻结清单中。验收核对每份录制的训练隔离、逐次误差和盲测输出摘要，再按请求计算 TTFT、TPOT 中位参考。

**验证**　双镜像已核对安装哈希，C++ Release 编译通过，`ruff` 与 225 个 Python 模块的静态检查通过。用历史 S05 两份独立录制复算 32 请求，逐次 TPOT MAPE 为 6.59% 和 1.55%，按请求聚合后为 3.94%。新镜像取得 Qwen3-8B TP2 两 rank 原生来源，初始化 27.08 秒、预热 66.98 秒、有效观测 25.51 秒，按容器运行时间结算 321.46 卡秒，原始录制约 320 MiB。 [静态证据](../../../data/multi-config-prediction/dev/m1/bootstrap/static-round-1.json) · [真机收据](../../../data/multi-config-prediction/dev/m1/cases/qwen8-tp2/source-native/execution.json)

**结论与限制**　复算属于评分开发回归。首份来源已封存，成功录制后的投影、建库和独立验收仍在推进。

## 2026-11-27 — M1：TP2 开发图成本覆盖与错峰合批缺口

**范围**　核对 Qwen3-8B TP2 完整拓扑开发来源和固定图基线，推进 Qwen TP4、TP8 与 Mistral TP2 完整拓扑录制。

**改动**　同负载轻量宿主计时提供整轮服务样本，两个 rank 的同步拷贝按实际物理卡以明确字节数合批采样。第二段开发流声明错峰到达，使用正常请求提交观测原生合批。

**验证**　TP2 来源核验通过，配对宿主计时在每个 rank 对齐 20 批并消除 2,485 个宿主坐标缺口，两个同步拷贝探针补齐剩余 32 个坐标。首份开发图 171,028 个工作实例全部可定价。已有独立 S07 开发录制的固定实测基线通过，结构比对 314 动作后缺少合批，固定图仍有 58 个工作实例缺预测成本。TP4 和 Mistral TP2 录制通过，累计结算 1,594.14 卡秒。 [成本需求](../../../data/multi-config-prediction/dev/m1/cases/qwen8-tp2/costs-source.json) · [固定图](../../../data/multi-config-prediction/dev/m1/cases/qwen8-tp2/dev-fixed/result.json) · [结构](../../../data/multi-config-prediction/dev/m1/cases/qwen8-tp2/dev-structure/result.json)

**结论与限制**　首份分组短流覆盖已有工作。跨到达轮次的合批需要实际原生声明。独立留出尚未冻结，单卡短通信录制在已有七请求短流中仅命中每 rank 76/962 个通信叶。

## 2026-11-27 — M1：原生错峰合批复验与单卡装配候选

**范围**　对照 TP2 首轮分组和原生错峰流，核对 TP4 实测基线并准备独立留出声明。

**改动**　将错峰流中实测的队列合批模板并入 TP2 开发库。单卡装配使用一条 8-token、单输出请求的分片录制，按通信类型、参与者和张量端口匹配独立物理片段。留出声明固定每例两份轻量参考，Qwen 各 TP 共用同一随机请求序列。

**验证**　两个 rank 均观测到两次 `2+2` 和两次 `3+1` 合批，之前停在 314 个动作的开发目标复验达到 `full_structure_matched`，546 个动作匹配且训练来源隔离。两份 TP2 开发图的合并成本仅剩 4 个同步拷贝坐标。TP4 固定图的实测基线通过。单卡候选的每 rank 74 个通信片段均匹配物理探针并完成编译。累计结算 3,993.48 卡秒。 [原生合批](../../../data/multi-config-prediction/dev/m1/cases/qwen8-tp2/native-batch-transitions.json) · [结构](../../../data/multi-config-prediction/dev/m1/cases/qwen8-tp2/dev-structure-staggered/result.json) · [装配](../../../data/multi-config-prediction/dev/m1/assembly/composed/composition.json)

**结论与限制**　错峰开发流解决了已知 TP2 合批缺口。跨 TP 模板引用、单卡装配整图和四例独立留出仍待验证。当前留出文件只含抽样范围和参考路径。

## 2026-11-27 — M1：单卡装配完整对照及跨 TP 开发复验

**范围**　完成单卡装配独立对照，并核对 TP2 固定图时延与 TP4 模板复用。

**改动**　单卡装配以新录制的完整双卡 TP2 为目标。TP4 保持自己的角色和资源声明，通过既有模板引用复用 TP2 实测合批。TP2 自主预测增加逐批顺序对比。

**验证**　8-token 单输出装配用例全部 108 个动作相符，训练来源隔离。首次计入物理探针需 356.49 卡秒，完整双卡需 222.39 卡秒。兼容探针已具备时，单卡新增采集需 118.93 卡秒，降低 46.52%。TP4 开发结构 1,064 个动作全匹配。TP2 固定图 53,556 个工作实例均有成本，替换全部成本的 TTFT／TPOT MAPE 为 6.35%／3.01%，仅恢复实测宿主成本后为 0.43%／0.36%。旧轻量录制上的自主预测为 1.68%／15.52%，两 rank 的 6 个批次各自同序。 [装配报告](../../../data/multi-config-prediction/dev/m1/single-device-assembly-report.json) · [跨 TP 结构](../../../data/multi-config-prediction/dev/m1/cases/qwen8-tp4/dev-structure-cross-tp/result.json) · [固定图](../../../data/multi-config-prediction/dev/m1/cases/qwen8-tp2/dev-fixed-combined/result.json) · [自主批次](../../../data/multi-config-prediction/dev/m1/cases/qwen8-tp2/dev-autonomous-schedule.json)

**结论与限制**　独立双卡对照确认了本例全部装配关系。其他通信形状仍依赖各自证据。TP2 自主结果需要进一步对照轻量逐批时钟，固定图结果无法直接代表无 profiler 的时延。四例独立留出尚未验收。

## 2026-11-27 — M1：多卡错峰录制与 TP2 逐批时延归因

**范围**　取得 TP4、TP8 完整拓扑的错峰来源，核对 Mistral TP2 固定图基础与 Qwen3-8B TP2 自主时延差异。

**改动**　用现有逐批探针对齐两个 rank 的请求成员和上下文长度，比较原生与预测的 `run_batch` 边界。合并各已知同步拷贝坐标，使用已有的明确输入探针准备同卡批量采样。

**验证**　TP4、TP8 本批分别录制 4、8 个 rank。Mistral 的固定图通过 135,156 个实测边界核对，首份模板库在第 326 个动作后遇到缺失的合批调用，两份配对成本裁减至每 rank 19 个拷贝坐标。TP2 的四个 Decode 批次在两个 rank 均完全同序，`run_batch` 预测每批平均高 22.69 和 21.54 毫秒；单独替换设备通信的固定图 TTFT、TPOT 变化均低于 0.001%。本批四次已结束录制合计 2,538.57 卡秒，累计 8,915.03。四次录制的初始化、预热、有效观察分别合计 102.71、280.34、49.92 墙秒；本批已完成的对照、提样和拟合累计 202.12 墙秒，另有两项构图在运行。本批原生目录约 1.37 GiB，窗口存储采样峰值约 10.41 GiB。 [逐批配对](../../../data/multi-config-prediction/dev/m1/cases/qwen8-tp2/dev-batch-timing-comparison.json) · [固定图分组](../../../data/multi-config-prediction/dev/m1/cases/qwen8-tp2/dev-fixed-attribution/result.json) · [Mistral 成本](../../../data/multi-config-prediction/dev/m1/cases/mistral7-tp2/costs-staggered-paired.json)

**结论与限制**　同配置、同请求、同卡和同镜像的复核中，两种观测各自匹配每 rank 11 批，Decode 主线程时间的逐批中位差为 20.13 和 22.25 毫秒。该录制新增 281.50 卡秒，初始化、预热、有效观察分别为 23.80、73.02、4.25 墙秒，累计 9,196.53 卡秒。现有证据把差异定位到宿主采样口径，尚未定位到具体探针或工作区间。TP4 和 TP8 错峰构图分别用 317.60、675.38 墙秒；开发对照运行中。 [同负载复核](../../../data/multi-config-prediction/dev/m1/cases/qwen8-tp2/dev-paired-host-probe-overhead.json)

## 2026-11-27 — M1：多卡开发结构与同步拷贝收口

**范围**　独立对照 TP4、TP8 错峰图，补齐各配置已识别且可用明确输入复现的同步拷贝成本。

**改动**　按物理卡合批执行既有拷贝探针，仅将执行域相符的样本放入各配置的拟合。两张卡的首次预检缺少原拟合包络，补入已有真实边界后提交；预检未启动真机。

**验证**　TP4、TP8 错峰图分别匹配 2,046、4,030 个动作。TP8 固定图通过 630,880 个实测边界核验；TP4 独立固定图的 107,084 项成本全部覆盖。八个拷贝会话逐项答复 274 个查询，用 113.47 卡秒；合计准备、预热、观测、读回均为探针墙钟，分别为 8.74、0.01、0.10、0.06 秒。TP4 配对宿主录制用 600.66 卡秒，初始化、预热、有效观察分别为 25.38、74.45、10.30 墙秒。累计结算 9,910.65 卡秒，存储采样峰值 11.72 GiB。 [TP4 结构](../../../data/multi-config-prediction/dev/m1/cases/qwen8-tp4/dev-structure-staggered/result.json) · [TP8 结构](../../../data/multi-config-prediction/dev/m1/cases/qwen8-tp8/dev-structure-staggered/result.json) · [预算](../../../data/multi-config-prediction/dev/m1/budget-snapshot.json)

**结论与限制**　三份开发库覆盖全部已查工作；TP8 当前未覆盖项集中在一次 KV 成组释放的两个宿主调用，每 rank 14 个工作区间。TP2 八请求开发复验的 TTFT、TPOT MAPE 为 3.11%、14.42%，说明采样偏差仍影响闭环。正式留出尚未启动。 [TP8 成本覆盖](../../../data/multi-config-prediction/dev/m1/cases/qwen8-tp8/costs-settled.json) · [TP2 开发时延](../../../data/multi-config-prediction/dev/m1/cases/qwen8-tp2/dev-staggered-publication-score.json)

## 2026-11-27 — M1：通信探针准备时间归属修正

**范围**　定位 TP2 宿主采样中残留的观察器工作，复验修正并确认 TP8 自主预测的首个实际缺口。

**改动**　通信观察器把参数绑定、张量检查及记录准备显式登记为辅助区间，宿主计时保留实际原生调用的起止。共用插桩继续为详细图采集相同的通信语义。官方脚本通过宿主构建网络复用依赖缓存，重建推理和控制镜像并核对实装哈希。

**验证**　CPU 调用栈采样在既有剔除区间内捕获到队列记录器调用。修正前后两个 rank 的 11 批及 4,591 个宿主调用全部配对，Decode 主线程相对轻量计时的差值分别从 20.13、22.25 毫秒降至 8.96、7.01 毫秒。两次已结束录制新增 578.33 卡秒，初始化、预热和观测墙钟合计分别为 49.63、142.69、18.00 秒，原生记录与诊断采样保留约 183 MiB；正式双镜像构建 7.17 秒。累计结算 10,488.98 卡秒。 [同负载复测](../../../data/multi-config-prediction/dev/m1/cases/qwen8-tp2/dev-observer-correction-comparison.json) · [镜像](../../../data/multi-config-prediction/dev/m1/bootstrap/observer-correction/images.txt) · [静态检查](../../../data/multi-config-prediction/dev/m1/bootstrap/observer-correction/static.json)

**结论与限制**　该修正减少了已测到的采样差异，修正后的 TPOT 精度仍待独立请求发布对照。TP8 实际运行在 `release_calls=3` 处触及样本上界，当前请求的缺口记录缺少通用调度回放上下文。四例正式留出尚未运行。 [TP8 首个缺口](../../../data/multi-config-prediction/dev/m1/cases/qwen8-tp8/dev-autonomous-staggered/cost-gap.json)

## 2026-11-27 — M1：修正后 TP2 成本通过开发时延对照

**范围**　保持预测模板和设备样本不变，将计时修正落实到实际宿主成本，比较同一输入的请求结果。

**改动**　用新镜像取得两 rank 的详细图并核验原生来源，再提取同镜像配对宿主样本。开发拟合仅在规范化工作、执行域及完整特征相同的位置优先使用新测量，保留其余旧样本的真实来源。 [样本选用记录](../../../data/multi-config-prediction/dev/m1/cases/qwen8-tp2/observer-correction-samples/selection.json)

**验证**　两 rank 各配对 11 批，宿主区间缺测为零，重新拟合覆盖三个开发图中的 377,892 项工作。四请求独立轻量录制与八请求逐批诊断的 TPOT MAPE 由 15.52%、14.42% 分别降至 5.05%、5.06%，TTFT MAPE 为 1.11%、1.01%。本批一次详细录制新增 309.62 卡秒，初始化、预热和观察分别 25.73、71.42、16.03 墙秒；图投影 145.38 墙秒，累计结算 10,798.60 卡秒。 [四请求对照](../../../data/multi-config-prediction/dev/m1/cases/qwen8-tp2/dev-observer-corrected-page-crossing/result.json) · [八请求对照](../../../data/multi-config-prediction/dev/m1/cases/qwen8-tp2/dev-observer-corrected-score.json)

**结论与限制**　TP2 的两个开发结果均低于 6%。TP8 的原生工作预检确认现有局部配方会用推导的入队分组代替实际回放，预检未上卡。剩余 7,201.40 卡秒接近正式参考录制估算，其他拓扑的宿主采样修正、TP8 成本缺口与留出验收仍待闭合。 [回放预检](../../../data/multi-config-prediction/dev/m1/cases/qwen8-tp8/dev-release-replay-preflight.json) · [费用口径](../../../data/multi-config-prediction/dev/m1/reference-budget-forecast.json)

## 2026-11-27 — M1：TP8 原生补齐、编译复用及留出预检

**范围**　补齐原生错峰流的 TP8 宿主成本，测量编译产物复用对真机预算的影响，并固定四例独立留出的输入与参考次数。

**改动**　沿用原详细图的采集镜像和八请求流，配对录制一次宿主时间。Ascend 部署允许显式指定 Triton 编译缓存，各份参考继续独立预热与计时。验收要求所有预登记共享请求组均报告完整的吞吐、P95 TTFT 和平均 TPOT 排序。

**验证**　TP8 每 rank 的 11 个批次全部配对，实测覆盖单批三次 KV 释放。两份开发图共 1,091,630 项工作可定价，八请求自主预测完成。TP4 轻量录制用 92.42 墙秒，预热 26.01 秒，观测窗口中新加载编译项为零。本批两次录制共用 1,583.90 卡秒，初始化、预热和有效观测分别合计 50.12、102.77、14.90 墙秒，八 rank 提样与拟合合计约 222.5 宿主秒；录制保留约 179 MiB，宿主样本导出约 13.4 MiB，编译缓存约 76 MiB。 [TP8 拟合](../../../data/multi-config-prediction/dev/m1/cases/qwen8-tp8/costs-native-staggered.json) · [TP8 预测](../../../data/multi-config-prediction/dev/m1/cases/qwen8-tp8/dev-native-staggered-prediction/result.json) · [TP4 轻量记录](../../../data/multi-config-prediction/dev/m1/cases/qwen8-tp4/dev-warmed-light/result.json) · [预算](../../../data/multi-config-prediction/dev/m1/budget-snapshot.json)

**结论与限制**　TP4 单次轻量对照的 TTFT／TPOT MAPE 为 8.26%／9.50%。首份留出冻结四案，每案例两份轻量参考、Qwen 三案共用同一组八请求。四案初始覆盖预检均止于成本包络，三例 Qwen 缺单请求 17-token Prefill，Mistral 缺 `1+3` 合批，现行配方未取得该合批的真实回放历史。预检不占用设备，正式参考尚未录制。 [TP4 对照](../../../data/multi-config-prediction/dev/m1/cases/qwen8-tp4/dev-staggered-warmed-score.json) · [首轮冻结归档](../../../data/multi-config-prediction/dev/m1/retired-holdout-9b5fec66/freeze/m1/source-manifest.json) · [配方预检](../../../data/multi-config-prediction/dev/m1/retired-holdout-9b5fec66/results/m1/initial-coverage/recipe-preflight.json)

## 2026-11-27 — M1：普通 dense 合批的原生回放

**范围**　首份冻结因真实调度回放缺失退役进 Dev。复用其请求验证修复，保留冻结清单、预检和中止的来源核验记录，正式参考录制数为零。 [退役记录](../../../data/multi-config-prediction/dev/m1/retired-holdout-9b5fec66/retirement.json)

**改动**　普通 dense 调度亦使用现有入队回放合同，保留所有 TP 共用的条件。局部采集保留编译缓存配置，关闭该局部进程的 PD 传输环境。首个合批样本发布后，配对宿主采集复用现有多 rank 观察，在同一次物理运行中独立核对每个 rank 的样本。

**验证**　Mistral 的开发缺口保留 6 个选择步和 8 个请求的入队历史。两遍原生回放的等待、运行、前一批及选批相符，rank 0 的目标成本成功发布。本次单 rank 配对用 290.01 卡秒，两遍选定 worker 的初始化合计 15.44 秒、池准备与读回 18.60 秒、捕获与导出 11.80 秒，另计资格处理 1.80 秒和发布 7.59 秒，保留录制及样本约 1.43 MiB。 [回放绑定](../../../data/multi-config-prediction/dev/m1/replay-regression/binding-proof.json) · [真机资格](../../../data/multi-config-prediction/dev/m1/replay-regression/mistral-native/result.json) · [镜像校验](../../../data/multi-config-prediction/dev/m1/bootstrap/ordinary-replay/installed-flow.sha256)

**结论与限制**　首次发布后的预测越过了 rank 0，在 rank 1 的同一合批点终止。现有探针已经启动两张卡，单 rank 观察使同一物理批次的样本需要重复启动。 [rank 1 缺口](../../../data/multi-config-prediction/dev/m1/replay-regression/mistral7-tp2-published/cost-gap.json)

## 2026-11-27 — M1：同一原生回放发布各 rank 实测

**范围**　用已知 rank 1 缺口验证一次物理配对能否同时覆盖两个 rank，核对当前正式参考预算和 Qwen 可复用的样本。

**改动**　按照已声明的物理参与角色采集。每个 rank 单独核对两遍原生切点和产生的样本，同一发布保留各自的身份与耗时。单卡模式仍用当前选定角色。

**验证**　同一录制的两个 rank 各有 122 项合格宿主样本（含目标合批各 22 项），两份表都已发布。一次配对结算 263.98 卡秒，按各遍最慢 rank 计的初始化、准备与读回、采集与导出合计分别为 17.36、6.50、9.24 秒，资格处理和发布合计约 10.93 秒，保留约 2.46 MiB，样本表约 0.31 MiB。累计结算 12,936.49 卡秒。 [同轮资格](../../../data/multi-config-prediction/dev/m1/replay-regression/mistral-peer-native/result.json) · [发布清单](../../../data/multi-config-prediction/dev/m1/cases/mistral7-tp2/replayed-release/current.json) · [资源账本](../../../data/multi-config-prediction/dev/m1/resource-accounting.json)

**结论与限制**　Mistral 回归越过两 rank 的合批，下一处缺口是 32-token 单请求 Prefill 的宿主工作。Qwen 三种 TP 的对应样本（17 token）复核后仍低于已匹配的 31-token 下界。余额 5,063.51 卡秒，四案参考暂估 4,880 卡秒，补采费用尚未完整进入估算。正式留出仍无物理参考。 [Mistral 新缺口](../../../data/multi-config-prediction/dev/m1/replay-regression/mistral7-tp2-peer-published/cost-gap.json) · [Qwen 样本核对](../../../data/multi-config-prediction/dev/m1/cases/qwen8-tp8/dev-single-prefill-sample-audit.json) · [参考预算](../../../data/multi-config-prediction/dev/m1/reference-budget-warmed.json)

## 2026-11-27 — M1：刷新多卡宿主训练录制

**范围**　将 M1 额度更新为 23,000 卡秒。在正式冻结前为 TP4、TP8 和 Mistral TP2 用通信观察修复后的镜像重录。沿用原生错峰请求和分组提交，增加独立提交的 16、17、32、33 token 请求，与已有 15、31 token 同轮录制。

**改动**　固定原生镜像并使用 ABI 兼容的 Triton 缓存。每种配置分别录制详细图和宿主纯计时，两遍使用同一请求及拓扑。保留旧设备与物理通信资产的独立来源，筛除修复前宿主表。 [镜像源码哈希](../../../data/multi-config-prediction/dev/m1/bootstrap/ordinary-replay/installed-clean-observers.sha256) · [TP4 工作负载](../../../data/multi-config-prediction/dev/m1/cases/qwen8-tp4/clean-host/input.json)

**验证**　TP4 的两次录制共用 1,122.06 卡秒。初始化、预热和观测分别累计 52.47、69.39 和 81.63 墙秒。四个 rank 均有 43/43 个按请求身份及批次形状对齐的批次，包含 15、16、17、31、32、33 token 单请求 Prefill。此前 TP2 单卡的 17-token 补采用 143.94 卡秒，分片模板的子调用与物理模板不同，正式资格检查没有发布该条宿主成本。 [TP4 批次核对](../../../data/multi-config-prediction/dev/m1/cases/qwen8-tp4/clean-host/paired-batch-geometry.json) · [单卡缺口资格](../../../data/multi-config-prediction/dev/m1/prefill-shard-regression/native/result.json)

**结论与限制**　本段 TP4 证明了批次及切点可重录。配对宿主样本、所需覆盖和轻量参照误差仍须核对。账本累计结算 14,202.49 卡秒，余额 8,797.51 卡秒。正式留出结果仍为 0/4。 [资源账本](../../../data/multi-config-prediction/dev/m1/resource-accounting.json)

## 2026-11-27 — M1：新宿主成本复验与 TP8 止损

**范围**　核验 TP4 与 Mistral TP2 的配对宿主成本和短 Prefill，使用原八请求开发流复算 TP4。TP8 缩短至八请求并改用设备详细和独立宿主计时配对，验证能否在剩余额度内取得样本。

**改动**　TP4 与 Mistral TP2 的新成本库筛除旧宿主表，保留已核对的设备、通信及拷贝样本。Mistral 增补同一修正镜像下已合格的原生回放证据。短请求实测与退役开发流原缺口逐项核对，匹配域、模板工作区间和全部特征。 [TP4 训练来源](../../../data/multi-config-prediction/dev/m1/cases/qwen8-tp4/clean-host/sample-provenance.json) · [Mistral 训练来源](../../../data/multi-config-prediction/dev/m1/cases/mistral7-tp2/clean-host/sample-provenance-complete.json)

**验证**　TP4 四 rank 与 Mistral 两 rank 均为每 rank 43/43 批次配对，来源核验分别通过 6,908 和 3,562 个动作。TP4 的 17-token 模型调用区间与 Mistral 的 32-token 原生批次区间取得直接实测。Mistral 的原八请求流可预测，退役流另有 rank 0 的 `1+3` 合批设备成本缺口。TP4 的同一轻量参照上 TTFT／TPOT MAPE 由 8.26%／9.50% 变为 10.92%／5.39%。首批 TTFT 低估约 125 毫秒。另一个已隔离的四请求固定图为 0.96%／3.06%，恢复实测宿主时间后为 0.26%／0.24%，设备或集合通信的单独替换影响很小。该固定图尚不能定位八请求首批差距对应的原生边界。 [Mistral 开发预测](../../../data/multi-config-prediction/dev/m1/cases/mistral7-tp2/clean-host/dev-prediction/result.json) · [TP4 开发复验](../../../data/multi-config-prediction/dev/m1/cases/qwen8-tp4/clean-host/dev-score.json) · [TP4 固定图归因](../../../data/multi-config-prediction/dev/m1/cases/qwen8-tp4/clean-host/dev-independent-fixed/result.json)

**结论与限制**　Mistral 配对新增 529.13 卡秒，初始化、预热和有效观测合计分别为 52.28、62.62、67.02 墙秒。TP8 两次均完成请求观测后被超时终止，Docker 退出码均为 137，累计 2,419.32 卡秒。短流已有原始采集清单，正式录制未发布，仅保留作诊断。单点余 580.68 卡秒，即约 72.58 秒八卡运行。加上 TP4 TTFT 门槛未通过，四例正式清单未冻结，正式验收为 0/4。累计 17,150.94 卡秒，宿主处理与协调约 10,914 秒，存储采样峰值 22.59 GiB。 [TP8 首次退出](../../../data/multi-config-prediction/dev/m1/cases/qwen8-tp8/clean-host/service-reference/container-exit.json) · [TP8 短流退出](../../../data/multi-config-prediction/dev/m1/cases/qwen8-tp8/clean-host/short-recovery/resource-trace/container-exit.json) · [资源账本](../../../data/multi-config-prediction/dev/m1/resource-accounting.json)

## 2026-11-27 — M1：TP4 首批离线归因与 Mistral 拟合输入修正

**范围**　用已有开发录制定位 TP4 首批 TTFT，并复查 Mistral 端到端预测为何仍缺 `1+3` 合批设备成本。

**改动**　上一轮 Mistral 拟合传入了旧的样本清单，漏读来自已合格 rank 0 原生回放的设备区间。重新拟合时按完整清单核对路径和原生录制，所需区间有 1.52 微秒实测。TP4 和 Mistral 的固定图各自排除本次参考录制派生的全部样本。 [Mistral 修正后拟合](../../../data/multi-config-prediction/dev/m1/cases/mistral7-tp2/clean-host/replay-fit/costs.json) · [TP4 样本隔离](../../../data/multi-config-prediction/dev/m1/cases/qwen8-tp4/clean-host/staggered-fixed-isolation/source-selection.json)

**验证**　Mistral 的原开发流与退役流各完成 8 个请求、发布 25 个 token。独立固定图基线与实测边界一致，87,744 项工作全部可定价，TTFT／TPOT MAPE 为 3.72%／5.88%。TP4 的同八请求独立固定图覆盖 206,802 项工作，MAPE 为 0.57%／6.59%，恢复实测宿主时间后为 0.01%／0.06%。在配对宿主录制和仿真之间，首批 `run_batch` 墙钟相差 42.80 毫秒，批前相差 9.40 毫秒，合计 TTFT 相差 50.64 毫秒。rank 0 批内 2,047 项主线程工作全部配对，合计 CPU 服务拟合比该次实测少 7.13 毫秒。 [Mistral 退役流开发回归](../../../data/multi-config-prediction/dev/m1/cases/mistral7-tp2/clean-host/replay-fit/retired-regression/result.json) · [TP4 八请求固定图](../../../data/multi-config-prediction/dev/m1/cases/qwen8-tp4/clean-host/staggered-fixed-isolation/verification/result.json) · [TP4 批内 CPU 服务](../../../data/multi-config-prediction/dev/m1/cases/qwen8-tp4/clean-host/first-prefill-host-service.json)

**结论与限制**　TP4 的纯时延录制使用八请求预热，只记录提交、原生接收及首 token 发布。配对宿主录制使用 23 请求预热，二者首批 TTFT 相差 74.44 毫秒，现有纯时延记录无法定位这段差异。固定图保留实测等待条件，仍以自主开发流的 10.92% TTFT MAPE 判断冻结准入。TP8 单点预算仍受限，本轮上卡增量为零，宿主累计约 11,409 秒。 [TP4 首批边界对照](../../../data/multi-config-prediction/dev/m1/cases/qwen8-tp4/clean-host/first-prefill-boundaries.json) · [资源账本](../../../data/multi-config-prediction/dev/m1/resource-accounting.json)

## 2026-11-27 — M1：正式参考启动门禁与模板来源核验

**范围**　检查正式采集准入及 Mistral 最终开发库的来源证据，保持四案正式输入隔离。

**改动**　原入口以盲测终止报告存在为准，未成功的案例也可能触发完整参考采集。详细和轻量参考入口现在先检查每个冻结案例的成功状态和预测文件哈希，诊断仍可读取失败结果。 [留出门禁](../../../example/coarse_graph/holdout.py) · [矩阵入口](../../../example/coarse_graph/matrix.py)

**验证**　离线预检覆盖两种正式采集入口。盲测未完成或封存预测发生改动时，入口在写出采集任务及卡时预约前报错。封存结果完整时通过准入检查。Mistral 最终开发库的两份完整拓扑来源和两份已合格的原生回放均通过模板核验，现有矩阵选源入口确认四个录制均有证据。 [Mistral 来源清单](../../../data/multi-config-prediction/dev/m1/cases/mistral7-tp2/clean-host/replay-fit/source-evidence/selected-source.json)

**结论与限制**　本轮上卡增量为零。按 4,880 卡秒正式参考估算，M1 约余 969 卡秒供开发准备。若 TP8 详细录制按最近一次 756 卡秒实耗计，约余 213 卡秒供独立宿主录制和 TP4 诊断，需同时复核窗口余额及单点额度。当前修正镜像下查到的两份 TP8 录制均未取得成功退出凭证。 [参考预算及 TP8 账本](../../../data/multi-config-prediction/dev/m1/reference-budget-warmed.json)

## 2026-11-27 — AGY 审查与放行：实锤 TP4 跨 NUMA 慢卡根因并放宽预算

**范围**　针对 Codex 在 M1 冻结前的停机报告，离线审计 TP4 首批 `off_cpu` 与 4-rank 逐层宿主耗时、核验宿主机 CPU/NUMA/NPU 物理拓扑，并同步更新窗口预算与 M1 收口路线。

**改动**　经用户批准，更新 `outline.md`、`plan.md` 与 `status.md`：将 M1/M2/M3 预算统一放宽至各 `60,000 卡秒`（全窗 `180,000 卡秒`、宿主后处理 `240,000 秒`、存储 `512 GiB`），单点止损线调整为 3 轮不同根因修复或 `12,000 卡秒`，解除 TP8 短超时误杀（`exit 137`）触发的旧熔断，硬性要求多卡容器超时 `>= 900s`，并在 `plan.md` 中写入 Ascend 按物理 NPU 动态绑定本地 NUMA 核与 `MPOL_BIND` 本地内存的 M1 两步收口计划。

**验证**　宿主机拓扑实测确认本机为 192 核 8-NUMA Kunpeng-920（无 `cpufreq` 动态降频，NUMA 本地距离 `10` vs 跨片 `24–32`），物理映射为 `NPU0/1 → NUMA 6 (CPU 144-167)`、`NPU2/3 → NUMA 4 (CPU 96-119)`、`NPU4/5 → NUMA 0 (CPU 0-23)`、`NPU6/7 → NUMA 2 (CPU 48-71)`。直接拆解 TP4 首批 Prefill（`clean-host/host-timing` scope 70）证明：Rank 0 的 `93.63 ms` `off_cpu` 中 `85.46 ms (91.3%)` 来自 `aclrtSynchronizeStream` 自愿等待、`6.84 ms (7.3%)` 来自 `drvMemcpy`、OS 抢占仅 `1.20 ms (1.3%)`；同批次 4 rank 非同步宿主计算分别为 Rank 0 `618.43 ms`（`17.0 ms/层`）、Rank 2 `680.53 ms`（`+10.0%`）、Rank 1 `701.41 ms`（`+13.4%`）、Rank 3 `702.73 ms`（`+13.6%`），证实未绑核导致跨 NUMA 慢卡拖累每层 AllReduce 同步并制造跨运行 `74.44 ms` 漂移。本轮离线取证零上卡（累计仍为 `17,150.94 卡秒`）。

**结论与限制**　代码实现与真机复验交由 Codex 执行；待 Codex 完成 Ascend 每卡 NUMA 绑核、TP4 复验、全四配置同口径干净宿主刷新及 M1 四例正式留出后，须在 M1 强制停机并保持零提交交回 AGY 与用户审查。

## 2026-11-27 — M1 Step A：Ascend 本地核段与内存绑定

**范围**　Ascend 容器部署、原生 serving worker 及局部探针入口。

**改动**　从驱动 PCI sysfs 读取物理卡和 NUMA 节点，切分每节点的在线 CPU，部署层限制容器 CPU 和内存节点并传入相同的每卡放置数据。原生 worker 在调度器初始化前绑定专属核段与 `MPOL_BIND`，回读内核状态并记录。

**验证**　双镜像重建耗时 8.70 秒，实装 130 个 Python 文件与工作区 SHA-256 一致。无设备容器验证单进程专属核段和内存策略。全仓 Ruff、AST、规模和四维隔离检查通过，复用的 Release 二进制哈希一致。 [双镜像](../../../data/multi-config-prediction/dev/m1/bootstrap/numa-placement/images.txt) · [静态质量](../../../data/multi-config-prediction/dev/m1/bootstrap/numa-placement/static.json)

**结论与限制**　详细采集、纯宿主计时和关闭 `LD_PRELOAD` 的纯时延路径在 TP4 复验中核验。局部探针已接通同一绑定入口，本批无单独上卡。

## 2026-11-27 — M1 Step B：TP4 定向复验未通过放行门槛

**范围**　Qwen3-8B TP4 的原八请求错峰流。详细、宿主和轻量三次录制使用相同预热输入，每次超时 900 秒。

**改动**　复用已核验的模板和设备、通信、拷贝样本，四个 rank 的宿主成本全部来自本批配对录制。纯时延参考与两份模板来源及 24 份样本来源隔离。

**验证**　四个 rank 各配对 11/11 个批次，自主预测完成 8 个请求并查询 206,802 项成本。首批 Prefill 的 Attention 墙钟扣除流同步后，rank 差距由 13.63% 降至 5.01%。Rank 0 的 off-CPU 时间由 93.63 降至 7.93 毫秒，流同步挂起由 85.46 降至 0.10 毫秒，rank 3 仍有 24.05 毫秒流同步挂起。宿主与轻量首 token 差为 65.53 毫秒，八请求 TTFT／TPOT MAPE 为 5.11%／6.02%。本批三次录制新增 1,028.28 卡秒，初始化、预热、观测各为 75.58、39.78、31.05 墙秒，已计时离线处理 375.54 宿主秒。原始录制约 487 MiB，SDK 导出约 322 MiB，累计存储采样峰值 23.70 GiB。 [首批报告](../../../data/multi-config-prediction/dev/m1/cases/qwen8-tp4/numa-placement/first-prefill-report.json) · [开发评分](../../../data/multi-config-prediction/dev/m1/cases/qwen8-tp4/numa-placement/dev-autonomous/result.json) · [账本](../../../data/multi-config-prediction/dev/m1/resource-accounting.json)

**结论与限制**　rank 差距与 TPOT 均未达到放行线。历史宿主录制预热 23 请求，本轮两个对照模式均预热 8 请求，每个条件各一对录制，仅能比较本次首 token 差。M1 停在 Step B，正式留出为 0/4，交回 AGY 与用户审查。工作区零提交、零推送。

## 2026-11-27 — AGY Step B 离线定案：确认硬件物理带宽差并定位分段 `auxiliary` 漏扣

**范围**　针对 Codex 在 M1 Step B 的停机汇报，离线核验 TP4 绑核后 4-rank 差距（`5.01%`）与 TPOT（`6.02%`）残余系统性正偏。

**改动**　经用户批准，更新 `plan.md` 与 `status.md`：正式确认 Step A 验收通过并调整 Step B 判据（以同 NUMA 内 rank 差距与 TTFT/TPOT `< 6%` 为准），追加 Step B2（合并 `communications.py` / `host_timing.py` 外层连续 `auxiliary` 区间并简化通信热路径），批准 Codex 跳过额外 `batch-timing` 诊断、TP4 复验达标后不停顿直推 Step C 收口 M1。

**验证**　宿主机独立子进程 `4 MiB × 40` 本地 `sched_setaffinity + MPOL_BIND` 写入微基准测得：`NUMA 0` `146.3 ms`、`NUMA 2` `143.5 ms`、`NUMA 4` `143.0 ms`、`NUMA 6` `155.6 ms`（物理慢 `+8.8%`），与 TP4 Prefill `attention` 4 MiB mask 区间（R0/R1 `17.5 ms` vs R2/R3 `16.3 ms`；同 NUMA 差距仅 `0.03% / 0.79%`）完全吻合；对比 TP1 S05 R6（TPOT 正偏 `+2.2%–3.9%`）与 TP2/TP4 纯 Decode 正偏（`+7.2–8.4 ms` / `+7.5%–9.6%`），微秒级拆解 TP4 `B02 Layer 5` 实锤单次 `GroupCoordinator.all_reduce` 的 5 段零散 `auxiliary`/scope 间存在 `8.1 + 9.4 + 10.9 + ~10 ≈ 38 us` 未扣缝隙（×74 次 ≈ `2.81 ms`，加 `layer`/`attention` 外层包装 ≈ `0.7 ms`，合计 `~3.5 ms/批`）。本轮离线取证零上卡（累计仍为 `18,179.22 卡秒`）。

**结论与限制**　交由 Codex 执行 Step B2 纯 Python 修复、重建双镜像并仅重录 TP4 `host-timing` 验证双 `< 6%`，通过后直推 Step C 完成 M1 四例正式留出并强停待审；全流程继续保持零提交。

## 2026-11-27 — M1 Step B：离线拆解绑核后的残余差距

**范围**　复用四 rank 的八请求宿主录制、纯时延参考、已封存预测和未绑核基线。零新增卡时。

**改动**　按宿主样本的记账口径，从线程实际在 CPU 上运行的区间扣除已记录的同步等待、同步拷贝和探针区间。按请求及 token 序号核对发布组和间隔，保留每次录制原始口径。

**验证**　首批剩余 CPU 服务差距为 5.19%。五个 Prefill 批次中，位于 NUMA 6 的两 rank 平均 CPU 服务比 NUMA 4 长 3.40%–6.11%，六个 Decode 批次的差值为 −2.65% 至 +0.37%。预测与宿主录制 11/11 组发布同序同成员，纯时延参考的 10 个可见组与之相符。五个可直接对齐的 Decode 发布间隔中，宿主较纯时延长 27.50–31.02 毫秒，预测较纯时延长 4.09–7.95 毫秒。新增离线处理 21.81 宿主秒。 [逐批归因数据](../../../data/multi-config-prediction/dev/m1/cases/qwen8-tp4/numa-placement/residual-attribution.json)

**结论与限制**　Prefill 残余已定位到线程在 CPU 上的服务区间。纯时延录制只能核对首末 token 和由此可见的发布组，现有数据尚不能分辨观察开销、宿主运行条件和成本模型各自的贡献。Step B 放行条件及正式留出范围照旧。

## 2026-11-27 — M1 Step B：逐批启动预检与留出草案超时校正

**范围**　轻量逐批采集的启动参数和四例尚未冻结的留出草案。

**改动**　草案沿用的详细／轻量参考超时为 360／330 秒。两类参考超时统一更新为 TP8 1,500 秒、其余配置 900 秒；逐例两次轻量参考及请求抽样定义沿用原草案。

**验证**　用当前镜像解析 TP4 `batch-timing` 原生启动参数，确认关闭 `LD_PRELOAD`，设备和 CPU／NUMA 放置与上一轮纯时延录制一致。实际超时为 900 秒的启动配置，需要预留 3,600 卡秒，预检耗时 0.67 宿主秒。 [逐批启动预检](../../../data/multi-config-prediction/dev/m1/cases/qwen8-tp4/numa-placement/batch-timing-preflight.json) · [留出草案](../../../data/multi-config-prediction/holdout/m1/freeze/m1/specification.json)

**结论与限制**　草案仍未冻结，零新增卡时。轻量逐批入口记录选批、执行与结果处理的线程时钟，可用于下一次 Step B 开发归因。放行仍依既定门槛。

## 2026-11-28 — M1 Step B2：观察器连续区间复验通过

**范围**　仅重录绑定在原四张卡的八请求 TP4 宿主计时。复用上一轮详细图、设备／通信／拷贝训练资产和纯时延参考。

**改动**　宿主观察器将外层准备及收尾分别登记为紧贴原生调用边界的连续区间，常见单位置参数的 all-reduce 走直接绑定。跨镜像提样仅对明确核对的此组镜像启用。共用底座、运行配置、原生探针与入口哈希一致，实装文件差异限于两个观察器文件。双镜像经官方脚本重建，沿用原 C++ Release 二进制。

**验证**　四 rank 各配对 11/11 批，已核验 6,600 个目标调用的连续区间，其中 3,212 次 all-reduce。自主复算训练隔离，TTFT／TPOT MAPE 为 4.68%／4.72%。新增 332.38 卡秒，容器配置超时 900 秒。初始化、预热、观测为 24.25、13.59、8.17 秒，离线提样、拟合、发布、复算和区间检查合计 139.17 宿主秒。 [镜像核验](../../../data/multi-config-prediction/dev/m1/bootstrap/continuous-auxiliary/pair-compatibility.json) · [自主复算](../../../data/multi-config-prediction/dev/m1/cases/qwen8-tp4/continuous-auxiliary/dev-autonomous/result.json) · [静态检查](../../../data/multi-config-prediction/dev/m1/bootstrap/continuous-auxiliary/static.json)

**结论与限制**　TP4 通过开发放行线。已启动 Step C 的 TP8 配对刷新，正式留出资产仍待冻结。

## 2026-11-28 — M1 Step C：刷新四套成本库并冻结正式留出

**范围**　同一绑核和观察器版本下，完成 Qwen3-8B TP2、TP4、TP8 与 Mistral-7B-v0.3 TP2 的开发配对录制。继续使用已核验的模板与非宿主数据。

**改动**　扩充开发流的短 Prefill 和合批测点，按 rank 重新提取宿主服务时间。Qwen TP2 复用既有退役开发输入，经正式预测入口补齐 KV 释放相关的宿主、设备和拷贝缺口。冻结 344 个代码及构建文件、双镜像、二进制、配方和四套初始库，并一次性抽取四例正式输入。

**验证**　Qwen 三种 TP 的每个 rank 配对 43/43 个批次，Mistral 的两个 rank 各配对 54/54 个批次。Mistral 与完成按需补采的 Qwen TP2 跑通各自的退役开发流。TP4 与 TP8 的退役开发预测在 KV 释放相关成本处停住。Qwen 三例正式输入的请求序列一致，每例预登记两次轻量参考。四套配对录制及 Qwen TP2 的开发补采新增 4,913.91 卡秒，冻结前累计 23,425.51 卡秒。 [开发补采报告](../../../data/multi-config-prediction/dev/m1/cases/qwen8-tp2/refreshed-host/retired-dev-explore/result/result.json) · [首批冻结清单](../../../data/multi-config-prediction/dev/m1/retired-holdout-beb164e4/freeze/m1/source-manifest.json) · [账本](../../../data/multi-config-prediction/dev/m1/resource-accounting.json)

**结论与限制**　冻结和抽样时未创建正式参考目录。已启动四例盲测，独立结构、固定图及自主时延验收均待执行。

## 2026-11-28 — M1 Step C：记录第一批盲测失败并调整补采额度

**范围**　四例盲测预测与局部补采。两批均使用 Step B2 的镜像及编译二进制。

**改动**　归档第一批完整目录，保留已核验的局部样本作为开发资产。每例补采次数由 16 提高至 48，M1 卡时上限照旧。重新生成冻结清单，由其哈希抽取四例未见输入。

**验证**　第一批 TP4 与 Qwen TP2 封存成功。TP8 的 16 次探针均正常结束，仍缺 rank 2 的 32 字节拷贝。Mistral TP2 的宿主探针在 Gloo 初始化报连接重置，进程退出码 1，配置超时 1,500 秒。全批实际 8,622.64 卡秒，累计 32,048.15 卡秒。第一批无正式参考目录。第二批四例输入均与两轮退役请求不同，三种 Qwen TP 共享新请求序列。 [第一批结果](../../../data/multi-config-prediction/dev/m1/retired-holdout-beb164e4/results/m1/blind.json) · [第二批抽样](../../../data/multi-config-prediction/holdout/m1/results/m1/draw-integrity.json) · [账本](../../../data/multi-config-prediction/dev/m1/resource-accounting.json)

**结论与限制**　第一批没有形成 M1 验收结果。第二批盲测已启动，待四份预测封存后再录制每例完整详细参考与事先登记的两份轻量参考。严格覆盖、训练隔离与 <6% 门槛继续生效。

## 2026-11-28 — M1 正式验收及强制停机

**范围**　Qwen3-8B TP2、TP4、TP8 共用八请求抽样，另验 Mistral-7B-v0.3 TP2 八请求。每例使用一份详细和两份独立轻量参考。

**改动**　四份盲测预测先封存并复核 SHA-256，再启动参考采集。复用 Step B2 镜像和二进制，TP8 物理参考超时 1,500 秒，其余为 900 秒。归档正式总表、资源账本、源码统计与证据清单。

**验证**　16 个初始模板来源合格。四例结构全匹配，分别为 1,102、2,140、4,216、952 个动作。固定图复现 1,297,854 个实测边界，843,968 项工作均有实测和预测成本。三路训练来源全隔离。自主 TTFT／TPOT MAPE 依次为 **3.32%／3.33%、4.61%／3.43%、0.71%／1.04%、0.82%／2.86%**，Qwen 三种 TP 的吞吐、P95 TTFT、平均 TPOT 排序均一致。第二批按需补采 21 次，共 4,613.76 卡秒，十二份参考共 4,047.09 卡秒。M1 累计 40,709.00 卡秒，宿主计时 26,056.44 秒，存储采样峰值 45.39 GiB。双镜像实装哈希、Ruff、AST、代码规模和四维隔离复核通过。 [验收总表](../../../data/multi-config-prediction/holdout/m1/acceptance-summary.json) · [账本](../../../data/multi-config-prediction/dev/m1/resource-accounting.json) · [证据清单](../../../data/multi-config-prediction/holdout/m1/review/evidence.sha256)

**结论与限制**　M1 验收 4/4，停机待审。固定图使用模型耗时时，Qwen TP2、TP4 和 Mistral TP2 的 TPOT MAPE 分别为 6.17%、7.18% 和 8.28%。Mistral 的补采卡时为该例三份独立参考总卡时的 6.23 倍。TP2 单卡装配匹配 108/108 个动作，复用已有通信探针时边际省 46.52% 卡时，首次冷启动多耗 60.30%。 [单卡装配](../../../data/multi-config-prediction/dev/m1/single-device-assembly-report.json)

## 2026-11-28 — AGY 独立审查、代码精修与 M1 分层落袋

**范围**　独立复核 M1 四例正式留出证据、盲测防篡改与全仓 diff，按用户要求逐文件精修逻辑紧凑性后分层提交并推送分支 `multi-config-prediction-validation`。

**改动**　① 还原 `src/python/prologue/integrations/frameworks/sglang/acquisition/host_samples.py` 中 0 调用方的一次性 `compatible_images` 旁路参数，恢复严格同镜像约束；② 精修 `communications.py` 与 `host_timing.py`：用 `scope(..., entered=None)` 替代 `own_auxiliary` 布尔开关并保持 `finally` 异常安全，消除 `observe_exchange` 返回 `(result, scope)` 的多态破坏与 `@contextmanager def outer()` 每次通信的生成器分配，对被跳过的纯 CPU 通信亦记录观察器排除区间，去除 `all_reduce` 快捷路径的冗余条件并将 `observe_expert_exchange` 对齐 `timed_call`；③ 其余 20+ 文件逻辑与紧凑性审查通过，按职责分层提交并推送。

**验证**　独立脚本复核 M1 留出 4/4 盲测 SHA-256 与落盘时序（`盲测 < 参考`）全部为 `True`，三路 `training == "separate"` 100% 隔离，Qwen TP2/TP4/TP8 吞吐（`6.01 > 5.97 > 5.67` vs `5.81 > 5.76 > 5.65`）、P95 TTFT 与平均 TPOT 排序全部一致；精修后全仓 220 个源码模块 + 6 个示例脚本复检 `>550 NE = 0`、`>25L 代码墙 = 0`、AST 0 环 0 缺失、四维隔离 0 命中、`ruff` 0 错、0 `.pyc`，并执行观察器协议路径离线回归检查。本轮纯审查与精修零上卡（M1 累计终账 `40,709.00 卡秒`）。

**结论与限制**　M1 正式收口落袋；M1 留出证据绑定于精修前 Step B2 镜像快照，M2 启动前须先基于最新提交重建双镜像以生效上述精修。

## 2026-11-28 — M2 启动与原生放置预检

**范围**　以 `5ee06f7` 为基线，按 PD、PP3、TP2×PP3、TP4／EP4 的顺序验证。沿用独立 60,000 卡秒与预登记双轻量参考。

**改动**　按原入口重建采集和控制镜像，锁定镜像摘要及现有 Release 二进制。开发流覆盖短、中 Prefill、同到达合批和错峰批次，每种拓扑使用独立编译缓存。

**验证**　构建 8.72 秒，采集与控制镜像的 83 和 47 个实装 Python 文件哈希与源码一致。配置预检得到 PD 3 个、PP3 3 个、TP2×PP3 6 个原生 rank。对 TP4／EP4 提供 8 张可用卡时，声明的运行规模仍为 4 个 rank。 [镜像](../../../data/multi-config-prediction/dev/m2/bootstrap/images.txt) · [放置预检](../../../data/multi-config-prediction/dev/m2/bootstrap/prepare-inputs.log)

**结论与限制**　已启动 PD 开发采集。当前 SGLang DeepEP 在 TP 组内划分专家，TP4／EP4／PP1 的完整原生拓扑使用四卡，八卡不能沿用这组逻辑参数。暂按具体物理观测记录配置边界。

## 2026-11-28 — M2 PD 开发录制与成本配对

**范围**　使用 Qwen3-8B 的一张 Prefill 卡和两张 Decode 卡。20 请求流用于建库，另录六请求流用于开发对照。

**改动**　生成三个 rank 的模板与同镜像宿主样本。结构对照直接使用模板库和六请求流的实测边界。成本采集通过已有入口补采单请求宿主样本，费用独立计量。

**验证**　详细建库、配对宿主、六请求详细参考和轻量参考四轮均正常退出，累计 1,925.51 卡秒。建库两轮初始化 35.98–37.85 秒、预热 74.47–111.10 秒、有效观测 40.99–59.03 秒，M2 累计宿主处理约 793 秒。两份详细原生录制目录约为 964 和 188 MiB，PD 数据保留约 3.0 GiB，全窗口采样峰值约 48.3 GiB。 [资源账本](../../../data/multi-config-prediction/dev/m2/resource-accounting.json)

**结论与限制**　Prefill 14/14 批配对，两个 Decode rank 各匹配详细采集 34 批中的 24 批，宿主录制各出现 36 批。结构对照与成本拟合尚在执行，配对成功仅表明这些批次具备可比较的观测。 [PD 宿主样本](../../../data/multi-config-prediction/dev/m2/cases/qwen8-pd-tp1-tp2/samples/)

## 2026-11-28 — M2 PD 接收批次覆盖与补充来源

**范围**　定位六请求开发结构对照的第一个缺口，并核验扩库所需的完整拓扑来源。

**改动**　将六请求详细录制转为开发建库来源，保留原三路对照材料及当时的库边界。两份三 rank 模板合库，七请求开发流用于下一轮独立回归。

**验证**　首轮结构对照先匹配 7,056 个动作，随后缺少 `prebuilt_prepare` 的四请求形态。两个 Decode rank 原来各观察到 14 个单请求调用、3 个双请求调用，新增来源各观察到 1 个四请求调用，并通过来源核验。既有单请求宿主补采正常退出，初始化约 36–37 秒、预热约 397–398 秒、观测约 406–431 秒，实际追加 2,711.72 卡秒。本批结算时 M2 累计宿主处理约 1,301 秒，数据峰值约 50.2 GiB。 [首轮结构](../../../data/multi-config-prediction/dev/m2/cases/qwen8-pd-tp1-tp2/dev/structure/result.json) · [补充来源](../../../data/multi-config-prediction/dev/m2/cases/qwen8-pd-tp1-tp2/dev-source-supplement/source/source-evidence.json) · [资源账本](../../../data/multi-config-prediction/dev/m2/resource-accounting.json)

**结论与限制**　扩库使用原生四请求观测，模板守卫保留。原六请求结果只作为初始单来源的开发诊断，其录制进入训练后，扩库回归改用七请求独立录制。正式留出未启动。

## 2026-11-28 — M2 PD 单次完整来源与宿主观测边界

**范围**　核查七请求结构对照和首轮成本缺口，集中修复详细录制与宿主计时的原生调用边界。

**改动**　详细录制和宿主计时共用接收端 KV 表行赋值的识别、几何校验与调用身份。详细录制继续维护端口和表回读，宿主路径记录原生赋值时间并排除观察器开销。重新构建采集与控制镜像，原生入口和探针哈希一致。

**验证**　七请求初次对照匹配 7,201 个动作后仍缺四请求形态。两份来源按叶子导入发布时，带子调用的接收段没有进入当前 worker；尝试整段合并，原生多个匿名线程或流缺少跨录制一致的资源身份。新镜像的两轮完整拓扑录制耗费 684.65 卡秒，初始化 35.72–38.08 秒、预热 15.72–17.28 秒、观测 9.45–18.94 秒。新来源每个 Decode rank 都有 1、2、4 请求形态，且各 12 次 KV 表拷贝在两轮中全部配对。M2 累计宿主处理约 2,388 秒，新运行目录约 869 MiB，全窗口峰值约 51.6 GiB。 [配对证明](../../../data/multi-config-prediction/dev/m2/cases/qwen8-pd-tp1-tp2/receiver-row/same-cut.log) · [整段合并回执](../../../data/multi-config-prediction/dev/m2/cases/qwen8-pd-tp1-tp2/compile-observed-workers.log)

**结论与限制**　原生配对已确认采样修复对两张 Decode 卡有效。当前结构候选使用同一份完整拓扑的原生工作流，成本覆盖和七请求端到端回归仍需验收。

## 2026-11-28 — M2 PD 短输入成本覆盖与接收唤醒取证

**范围**　复用七请求开发参考，分别核验结构、固定图实测边界与成本覆盖。

**改动**　固定图核验复用同一宿主步骤中可独立举证的精确唤醒。25 请求补充录制通过已有原生提交分组覆盖单请求长度与多请求组，以原先通过结构核验的模板继续服务。

**验证**　结构匹配 7,520 个动作，实测回放匹配 108,567 个边界和 22 个 token 发布。第七个请求的接收调用跨越两次睡眠，均能绑定唯一的内核唤醒。移除一个唤醒证据后仍会拒绝。补充两轮耗费 1,112.85 卡秒，初始化 36.48–39.03 秒、预热 42.98–46.22 秒、观测 27.76–72.56 秒。新录制目录约 2.7 GiB，全窗口峰值约 54.7 GiB，此时 M2 宿主处理累计约 3,202 秒。 [固定图诊断](../../../data/multi-config-prediction/dev/m2/cases/qwen8-pd-tp1-tp2/receiver-row/revised-dev-fixed/result.json) · [唤醒核验](../../../data/multi-config-prediction/dev/m2/cases/qwen8-pd-tp1-tp2/active-ingress-regression.log)

**结论与限制**　初版成本库在 16-token 单请求 Prefill 处停于实测范围外。落盘的补充录制仍需完成拟合及三路对照。独立盲测尚未启动。

## 2026-11-28 — M2 PP3 原生 CPU 通信关键字转发

**范围**　Mistral-7B-v0.3 PP3 首轮详细录制，使用三张物理卡。

**改动**　将通用 CPU 协议观察器自己的参数限定为位置参数，原生 `group=` 继续经关键字转发到 PyTorch。沿用同一输入与拓扑编译缓存，重建采集与控制镜像。

**验证**　首轮三个 rank 都在启动期的同一调用失败，结算 191.96 卡秒。修复后参数绑定自核对通过，83 个采集文件和 47 个控制文件通过实装哈希核验。静态审计保持各项零违规。 [原生错误](../../../data/multi-config-prediction/dev/m2/cases/mistral7-pp3/service-reference/attempts/1/capture.log) · [转发自核对](../../../data/multi-config-prediction/dev/m2/bootstrap/protocol-keywords/protocol-keyword-selfcheck.log)

**结论与限制**　原输入复验已启动。完整 PP3 录制与后续验证由真机回执判定。

## 2026-11-28 — M2 PD 复算与 PP3 同拓扑配对完成

**范围**　PD 固定图及自主预测复算，Mistral-7B-v0.3 PP3 的完整拓扑来源与独立六请求开发参考。

**改动**　PD 将两份完整拓扑录制的成本样本合并，继续使用通过结构核验的单份模板。复用原七请求开发参考，各训练录制均按对应实装镜像配对。PP3 通过修复后的原生消息转发完成同输入复验。

**验证**　PD 固定图复现 108,567 个边界和 22 次 token 发布，四次在途读取全通过，无参考缺口。模型覆盖由 37,116/64,011 提升至 38,468/64,011。PP3 详细和宿主两轮计 1,013.50 卡秒，初始化 25.80–28.09 秒、预热 36.12–97.24 秒、观测 28.42–44.28 秒，三个 rank 各配对 67/67 批。PP3 独立详细及轻量两轮另计 538.31 卡秒。PP3 目录约 1.5 GiB，全窗口峰值约 56.6 GiB，M2 宿主累计约 4,660 秒。 [PD 固定图](../../../data/multi-config-prediction/dev/m2/cases/qwen8-pd-tp1-tp2/receiver-row/envelope-dev-fixed/result.json) · [PP3 样本](../../../data/multi-config-prediction/dev/m2/cases/mistral7-pp3/protocol-keywords/samples/)

**结论与限制**　PD 自主预测越过首个 16-token Prefill 缺口，当前 7 元素元数据规约超出 1–6 的实测范围，固定图仍有其他成本缺项。PP3 原生录制和配对闭合，三路开发对照仍待结果。

## 2026-11-28 — M2 PP3 三路开发对照与六卡来源

**范围**　复用 PP3 六请求开发对照，收口 CPU 调用结构与末级回传的设备证据。执行 PD 补充训练对和 TP2×PP3 六卡详细来源。

**改动**　结构核验逐个交叉核对原生 CPU 调用的工作、时间端点和双端就绪。Ascend 通知配对使用原始通知证明通信组的本地编号，末级回传由此获得 67/67 次合格实测成本。

**验证**　PP3 结构全匹配 2,750 个动作、1,050 个 CPU 调用及 532 个就绪端点。固定图复现 93,742 个已测边界和 19 次 token 发布，61,119 项工作全部具备成本，自主 TTFT／TPOT MAPE 为 3.83%／2.46%。PD 两轮补充录制计 882.61 卡秒，初始化 35.94–37.17 秒、预热 24.42–26.01 秒、观测 15.49–53.67 秒，补充目录约 2.3 GiB。六卡详细与宿主两轮计 2,202.90 卡秒，初始化 27.34–29.12 秒、预热 37.34–100.10 秒、观测 38.53–55.52 秒，配对目录约 2.7 GiB。累计已结算 12,718.97 卡秒，宿主约 6,233 秒，采样峰值约 61.5 GiB。 [结构](../../../data/multi-config-prediction/dev/m2/cases/mistral7-pp3/protocol-keywords/cpu-full-structure/result.json) · [固定图](../../../data/multi-config-prediction/dev/m2/cases/mistral7-pp3/protocol-keywords/return-qualified-dev/fixed/result.json) · [账本](../../../data/multi-config-prediction/dev/m2/resource-accounting.json)

**结论与限制**　PP3 自主开发对照低于 6%，固定图代入预测成本的 TTFT／TPOT MAPE 为 6.58%／4.22%，恢复实测宿主耗时后为 0.22%／0.13%。PD 补充训练后覆盖 55,248/64,011 项，余下以宿主工作为主，自主预测首个未覆盖点为 Decode 合并两个单请求批次。六卡模板仍在生成，正式留出尚未开始。 [PD 复算](../../../data/multi-config-prediction/dev/m2/cases/qwen8-pd-tp1-tp2/receiver-row/wide-batch-dev-fixed/result.json)

## 2026-11-28 — M2 PD 宿主切点复用与六卡流水线开发核验

**范围**　复用 PD 的三份配对训练录制。完成六卡独立开发详细与轻量参考及末级本地拷贝采样，并启动 MoE 完整拓扑录制。

**改动**　宿主配对优先匹配原始调用身份。补充配对使用双方明确观测的成员尺寸或批次变换参数，仅为通过相同原生 API、队列序列核验且无 KV 或槽状态依赖的工作取样。六卡末级拷贝通过既有单卡探针补充，两张卡均在 MoE 的物理分配之外。

**验证**　PD 两张 Decode 卡均取得合批缺口所需的实测耗时，改变尺寸或资源条件会拒绝复用。复算将成本覆盖提升至 55,500/64,011 项。六个 rank 各配对 67/67 批，后续两轮独立参考正常退出，末级 46 个拷贝成本查询全部合格。本批新增已结算 1,206.51 卡秒，宿主累计约 9,083 秒，采样峰值约 64.1 GiB。 [合批自核对](../../../data/multi-config-prediction/dev/m2/bootstrap/host-operand-selfcheck.log) · [配对参考与账本](../../../data/multi-config-prediction/dev/m2/resource-accounting.json)

**结论与限制**　PD 自主复算越过合批，当前首个缺口为 Decode KV 分配，固定图剩余缺口主要来自 4、5 请求批次。六卡新成本库正在拟合。MoE 已进入观测窗口，正式留出尚未启动。

## 2026-11-28 — M2 六卡结构闭合与 MoE 来源落盘

**范围**　完成六卡流水线三路开发对照，收齐 MoE 完整拓扑配对录制。

**改动**　合并经独立核验的末级拷贝成本。PD 的通用调用配对扩展试验未得到目标 KV 分配成本，已删去试验分支，继续使用验证有效的模型批次与合批配对。

**验证**　六卡结构匹配 5,696 个动作，固定图复现 290,393 个实测边界，185,111 项成本全覆盖，三路来源隔离通过。自主 TTFT／TPOT MAPE 为 8.47%／7.81%，固定图恢复实测宿主耗时后为 0.11%／0.17%。MoE 两轮录制新增 2,136.60 卡秒，初始化 39.60–43.18 秒、预热 50.84–146.47 秒、观测 58.44–115.13 秒，运行目录约 5.2 GiB。四个原生 rank 在详细录制中各有 33 批和 1,584 个专家计算切点。累计已结算 16,062.07 卡秒，宿主约 10,146 秒，采样峰值约 68.8 GiB。 [六卡固定图](../../../data/multi-config-prediction/dev/m2/cases/mistral7-tp2-pp3/complete-copy-dev/fixed/result.json) · [MoE 账本](../../../data/multi-config-prediction/dev/m2/resource-accounting.json)

**结论与限制**　六卡自主精度仍超 6%，已按宿主工作分组开展离线复算，复用现有参考。MoE 模板正在生成，空闲物理设备用于 PD 批宽来源训练。正式留出尚未开始。

## 2026-11-28 — M2 六卡纯时延复核与 PD 通信成本取证

**范围**　用同输入、同镜像、同绑核补一轮六卡批次计时和一轮纯时延诊断。使用成对录制扩展 PD 四请求批次成本并复用已有五请求通信参数。

**改动**　本地宿主配对通过严格队列和运行时核验后，用时延侧独立记录的原生参数约束成本特征，统一批次变换与通信的参数型工作。预登记两个 PP 拓扑各三次轻量参考，PD、MoE-EP 各两次，共四份详细和十份轻量参考。

**验证**　六卡诊断 120/120 批对应，末级 Prefill 批内预测比实测少约 11 ms。两次纯时延录制各自的自主 TTFT／TPOT MAPE 为 8.47%／7.81% 与 0.55%／3.49%，逐请求中值为 4.31%／2.94%。六卡两轮共 1,013.37 卡秒，初始化 23.78–23.89 秒、预热 17.85–21.32 秒、观测 5.42–5.51 秒。PD 配对录制共 808.78 卡秒，初始化 35.54–38.65 秒、预热 12.89–17.85 秒、观测 16.19–48.24 秒，查询覆盖从 55,500 升至 62,352/64,011。快照累计 17,884.22 卡秒，宿主约 11,474 秒，存储采样峰值约 73.5 GiB。 [六卡复核](../../../data/multi-config-prediction/dev/m2/cases/mistral7-tp2-pp3/host-attribution/latency-repeat-diagnosis.json) · [PD 配对证据](../../../data/multi-config-prediction/dev/m2/cases/qwen8-pd-tp1-tp2/receiver-row/explicit-collective-evidence.log) · [账本](../../../data/multi-config-prediction/dev/m2/resource-accounting.json)

**结论与限制**　六卡原生纯时延的逐请求首 token 差异约 7%–10%，两次证据均保留。PD 仍需覆盖 Decode KV 分配与接收批次的宿主工作。MoE 正在投影，正式留出尚未冻结。

## 2026-11-28 — M2 PD 分配成本与 MoE 独立开发参考

**范围**　复核 PD 两轮训练录制的分配工作，完成 MoE 四卡独立开发参考。

**改动**　本地宿主配对加入原生片段的调用边界、分支与显式批次尺寸。运行时序列、队列以及资源状态校验继续限制采样。MoE 提前启动的轻量录制在初始化期停滞，与随后详细录制的启动短暂重叠；已停止该尝试，保留原记录和费用。详细观测及后续纯时延录制按顺序独占同四张卡执行。

**验证**　PD 两轮训练及 48 字节拷贝共 1,000.91 卡秒，配对初始化 35.95–37.14 秒、预热 25.56–28.14 秒、观测 16.78–76.45 秒。配对拒绝未测上下文轴、变更相位和外部槽位状态，固定图覆盖升至 62,525/64,011。MoE 失败录制计 943.29 卡秒，完成的详细和纯时延两轮计 900.89 卡秒，初始化 37.43–42.01 秒、预热 15.57–21.24 秒、观测 6.28–27.14 秒。快照累计 20,729.31 卡秒，宿主约 15,332 秒，峰值约 80.1 GiB。 [PD 参数证据](../../../data/multi-config-prediction/dev/m2/bootstrap/segment-pair-selfcheck.log) · [MoE 失败尝试](../../../data/multi-config-prediction/dev/m2/cases/qwen30-tp4-ep4/retired-light-startup-overlap/execution.json) · [资源账本](../../../data/multi-config-prediction/dev/m2/resource-accounting.json)

**结论与限制**　PD 自主路径现在停在 Decode 接收准备，固定图主要缺五请求 attention 的宿主成本。MoE 已取得四卡独立来源，结构和性能门禁待核对。正式留出尚未冻结。

## 2026-11-28 — M2 MoE 原生批次配对及成本覆盖取证

**范围**　复算 PD 已有宿主样本，检查 MoE 独立开发图的训练特征和成本覆盖，启动模板来源及时间旁路结构核验。

**改动**　按实际工作身份和特征核对 MoE 详细训练图与计时样本。准备八组独立训练请求，覆盖一至四请求、多个 Prefill 长度及专家接收行数。请求通过既有服务入口提交，组批与资源状态由原生调度推进。

**验证**　PD 原有录制复算新增 100 项覆盖，两张卡的 8 个本地拷贝查询通过实测核验，计 28.13 卡秒。MoE 初始样本覆盖 199,792/400,898 项独立开发图工作。195,084 项宿主缺口中，34,960 项在详细训练中出现完全相同的特征，145,900 项位于详细训练各轴范围内，14,224 项超出至少一个轴。Rank 0 的 33 个详细批次与 31 个宿主计时批次只有 4 个完整配对。快照累计结算 20,757.44 卡秒，宿主约 16,250 秒，存储采样峰值约 80.4 GiB。 [PD 复算](../../../data/multi-config-prediction/dev/m2/cases/qwen8-pd-tp1-tp2/receiver-row/model-operand-costs.json) · [MoE 形状证据](../../../data/multi-config-prediction/dev/m2/cases/qwen30-tp4-ep4/dev-demand-shape-evidence.json) · [账本](../../../data/multi-config-prediction/dev/m2/resource-accounting.json)

**结论与限制**　MoE 的详细图已观察到多数缺口所需的形状范围，配对计时仍需提供可用于拟合的实测耗时。现有补充计时和结构核验在运行，新请求组的实际覆盖尚待录制确认。四例正式留出尚未冻结。

## 2026-11-28 — M2 完整拓扑观测的 rank 绑定

**范围**　定位 MoE 首处结构中断，核对四种拓扑在同一装配入口使用的来源 rank。

**改动**　SGLang 适配层优先选用已发布的本 rank 原生模板。只有缺少本 rank 观测时才用角色代表。沿用现有模板接口、条件和角色计划校验。

**验证**　首轮 MoE 匹配 857 个动作后停在 Decode 专家分发。按相同请求及实际路由核实，目标 rank 3 的 48 层接收行数均为零。其训练源已有 96 个零接收分发，旧装配选用的 rank 1 训练源没有此分支。同一查询在原 rank 1 模板中被拒绝，在原 rank 3 模板中通过。四例绑定自核对通过。PD 和两种 PP 的映射一致，只录代表 rank 时 MoE 的原复用映射仍成立。静态检查无违规。四卡单请求补充计时新增 2,095.05 卡秒，初始化、预热、观测分别为 39.89、194.90、251.16 墙秒。累计 22,852.49 卡秒，存储采样峰值约 82.3 GiB。 [rank 取证](../../../data/multi-config-prediction/dev/m2/cases/qwen30-tp4-ep4/worker-observation-selection.json) · [模板查询](../../../data/multi-config-prediction/dev/m2/cases/qwen30-tp4-ep4/rank-template-query/answer-3.json) · [绑定核对](../../../data/multi-config-prediction/dev/m2/bootstrap/native-worker-binding-regression.json) · [账本](../../../data/multi-config-prediction/dev/m2/resource-accounting.json)

**结论与限制**　复用原独立录制完成结构复验，1,542 个动作的内容和依赖全匹配，时间条件覆盖完整，来源隔离通过。首次自主成本对照停在两请求、31 token 的 Prefill 准备，当前该宿主区间只有单请求的有效样本。正式留出尚未冻结。 [结构复验](../../../data/multi-config-prediction/dev/m2/cases/qwen30-tp4-ep4/rank-observation-dev/structure/result.json) · [自主成本缺口](../../../data/multi-config-prediction/dev/m2/cases/qwen30-tp4-ep4/dev/autonomous/prediction/cost-gap.json)

## 2026-11-28 — M2 四例开发结构与配对成本推进

**范围**　完成 MoE 独立固定图基线，推进 PD 与 MoE 的原生训练计时。

**改动**　PD 用分组请求覆盖接收准备、五请求 attention 及批次筛选。为使用空闲硬件，MoE 八组短流在物理卡 0–3 上启动。核对两次录制的实际放置，PD 使用卡 4–6，两组的卡、NUMA 节点和核段各自独立。

**验证**　MoE 固定图复现 616,278 个实测边界，400,898 项工作中 210,805 项有预测成本，训练来源隔离通过。PD 两个 Decode rank 在新详细录制中均出现两请求、64 token 和四请求、160 token 的接收准备，再次核对到五请求的多组上下文形状。MoE 三个本地拷贝会话及 PD 新详细录制新增 734.33 卡秒。快照累计 23,586.82 卡秒，宿主约 20,314 秒，存储采样峰值约 86.1 GiB。 [固定图](../../../data/multi-config-prediction/dev/m2/cases/qwen30-tp4-ep4/dev/fixed/result.json) · [PD 原生形状](../../../data/multi-config-prediction/dev/m2/cases/qwen8-pd-tp1-tp2/receiver-row/queued-cohorts/detailed-geometry.json) · [账本](../../../data/multi-config-prediction/dev/m2/resource-accounting.json)

**结论与限制**　四例开发结构均通过。PD 配对宿主录制在 Decode 初始化等待，一个 rank 停在 Gloo 建组，另一个在等待通信完成，双方的 TCPStore 连接均已建立。MoE 新详细录制结束观测并进入导出。两种 PP 已完成三路开发核验，四例正式留出尚未启动。 [PD 启动栈](../../../data/multi-config-prediction/dev/m2/cases/qwen8-pd-tp1-tp2/receiver-row/queued-cohorts/host-timing-startup-stacks.txt)

## 2026-11-28 — M2 原生录制失败取证与恢复

**范围**　收口 MoE 四卡详细采集拒绝发布的故障，记录 PD 宿主初始化首轮超时。

**改动**　Ascend 采集器先启动读取线程，再启用采样。关闭时在停止读取前禁用所有事件源，随后排空。每 CPU 唤醒环形缓冲从 16 页扩大到 64 页，通知阈值保持 4 页，丢记录仍拒绝发布。通过宿主构建网络重建双镜像。MoE 将原工作负载逐字节复制到新镜像的任务目录。PD 在原任务目录追加一次旧镜像尝试，保持详细与宿主录制镜像一致。

**验证**　MoE 工作负载跑完后，rank 2、3 报出丢失目标唤醒记录，其他 rank 的通信报错发生在这之后。已有两个 rank 的原始活动记录各超过 240 万次唤醒，10 ms 窗口中最多分别为 750 和 775 次。失败录制结算 2,106.12 卡秒。PD 第一轮在 1,200 秒处超时，结算 3,602.18 卡秒。已核对采集与控制镜像的 83 加 47 个 Python 实装文件、探针源文件及原生库，C++ Release 二进制哈希一致，静态门禁通过。累计结算 29,295.13 卡秒，宿主约 22,122 秒，存储采样峰值约 89.6 GiB。 [MoE 失败日志](../../../data/multi-config-prediction/dev/m2/cases/qwen30-tp4-ep4/paired-geometry/service-reference/attempts/1/capture.log) · [镜像](../../../data/multi-config-prediction/dev/m2/bootstrap/wake-capture-fix/images.txt) · [账本](../../../data/multi-config-prediction/dev/m2/resource-accounting.json)

**结论与限制**　两项重新录制均已启动。MoE 修正后的实际跟踪完整性和 PD 重试结果仍待终态。PD 原详细录制的设备提样独立推进。四例正式留出尚未冻结。

## 2026-11-28 — M2 复验录制通过与 PD 宿主缺项定位

**范围**　核对 MoE 四卡复验和 PD 宿主重试，复用七请求 PD 开发参考检查新成本库。

**改动**　MoE 复验沿用八组请求、物理卡及部署，使用修正后的已核验镜像。PD 重试沿用其详细录制的镜像和输入，合并两轮新样本，保留原模板和独立参考。

**验证**　MoE 两轮新增 1,356.20 卡秒，初始化 39.36–41.91 秒、预热 21.81–22.35 秒、有效观测 44.68–91.61 秒。四个 rank 均发布活动记录，未记录丢失。PD 宿主重试新增 510.29 卡秒，Decode 五请求 attention 获得覆盖。固定图维持 108,567 个实测边界全匹配，成本覆盖由 62,625/64,011 提升到 63,889/64,011。快照累计结算 31,161.62 卡秒，存储采样峰值 94.40 GiB。 [MoE 详细形状](../../../data/multi-config-prediction/dev/m2/cases/qwen30-tp4-ep4/paired-geometry-wake-fix/detailed-geometry.json) · [PD 固定图](../../../data/multi-config-prediction/dev/m2/cases/qwen8-pd-tp1-tp2/queued-cohort-dev/fixed/result.json) · [账本](../../../data/multi-config-prediction/dev/m2/resource-accounting.json)

**结论与限制**　PD 固定图剩余 52 项接收准备、44 项合批和 26 项筛批。详细和宿主录制形成的批次有差异，现有合格配对无法给这些形状提供成本。自主开发预测停在两请求、127 token 的接收准备。MoE 新录制仍待提样与复算，正式留出尚未冻结。 [PD 训练形状核对](../../../data/multi-config-prediction/dev/m2/cases/qwen8-pd-tp1-tp2/receiver-row/queued-cohorts/observed-host-geometry.json)

## 2026-11-28 — M2 原生调用配对与 PD 在途队列采集

**范围**　核对四个 MoE rank 的原生调用配对，基于已有 PD 录制设计下一次完整拓扑配对。

**改动**　PD 在同一训练会话送入六组请求，覆盖已有 Decode 工作时的到达间隔和同一 Prefill 批次内的 KV 传输量差异。保持每个到达批次在配置的 256 token 预算内。复用原三卡部署、原生组批入口和编译缓存，使用核验后的同一镜像完成两轮。

**验证**　MoE 每个 rank 有 29 个原生批次的调用身份精确对应，四个 rank 均对应两请求的 26 与 37 token 准备调用。PD 旧宿主录制首批 Decode 在提交后约 0.9–1.2 秒启动。新 32 请求输入通过正式输入检查，详细录制已启动。 [MoE 配对证据](../../../data/multi-config-prediction/dev/m2/cases/qwen30-tp4-ep4/paired-geometry-wake-fix/paired-call-geometry.json) · [PD 原生时间线](../../../data/multi-config-prediction/dev/m2/cases/qwen8-pd-tp1-tp2/receiver-row/queued-cohorts/native-readiness-timeline.json) · [PD 输入依据](../../../data/multi-config-prediction/dev/m2/cases/qwen8-pd-tp1-tp2/receiver-row/overlapping-cohorts/input-basis.json)

**结论与限制**　MoE 两个已配对形状包住当前首个缺失点的 token 数，成本资格还需计时端点及实际执行验证。PD 两轮录制均成功，新增两请求、64 token 的接收准备配对。2+4 合批和 6→1 筛批只在新详细录制出现，普通 TP2 原生短流已启动。已有复用规则只接受运行环境、编译工作身份和操作数一致且无 KV／槽位依赖的宿主区间。PD 新一对录制合计 1,279.34 卡秒。 [配对形状](../../../data/multi-config-prediction/dev/m2/cases/qwen8-pd-tp1-tp2/receiver-row/overlapping-cohorts/paired-call-geometry.json) · [普通 TP2 输入依据](../../../data/multi-config-prediction/dev/m2/cases/qwen8-pd-tp1-tp2/receiver-row/native-batch-transform/input-basis.json)

## 2026-11-28 — M2 MoE 成本覆盖与可复用宿主工作

**范围**　复算 MoE 开发图并检查原生通信缺口，完成 PD 批次变换的辅助样本采集。

**改动**　MoE 合并 23 份独立样本。对剩余通信工作启用已有 `cost extract --kind transport`，从同一原始训练资产提取物理载荷及专家行数。PD 复用一份已有的 128 token 详细观察，以原请求、镜像和放置隔离这对请求的提交组进行宿主配对。

**验证**　MoE 成本覆盖由 210,805/400,898 提升至 399,707/400,898，首个自主缺口为两行 bfloat16 载荷的 all-gather。辅助 TP2 两轮共 420.08 卡秒，两种批次变换的调用和形状均配对，宿主提样已结束。旧 PD 记录中的两条 64-token 请求在两轮中均同批 Prefill，原宿主计时分两次 Decode 接收。快照已结算 32,861.04 卡秒，宿主约 25,798 秒，存储采样峰值约 104.19 GiB。 [MoE 拟合](../../../data/multi-config-prediction/dev/m2/cases/qwen30-tp4-ep4/paired-geometry-costs.json) · [TP2 配对证据](../../../data/multi-config-prediction/dev/m2/cases/qwen8-pd-tp1-tp2/receiver-row/native-batch-transform/paired-call-geometry.json) · [旧 PD Prefill](../../../data/multi-config-prediction/dev/m2/cases/qwen8-pd-tp1-tp2/receiver-row/queued-cohorts/upper-pair-prefill.json)

**结论与限制**　通信复算只采用真实端点与载荷证据，宿主区间仅按正式复用规则合并。PD 和 MoE 的完整开发性能结果、四例正式留出均待产出。

## 2026-11-28 — M2 PD 固定图闭合与四卡时钟收紧

**范围**　完成 PD 固定图覆盖核验，定位 MoE 小载荷通信无法发布实测成本的原因。

**改动**　PD 合并完整拓扑配对样本与通过正式规则的局部筛批成本。MoE 通信拟合只导入同活动镜像的外部通信剖面，保留混用镜像时的拒绝证据。Ascend 校准探针只在宿主 RAW 时间之间读取实际消费的设备计数器，沿用原校准格式和证据门禁。四卡详细复验沿用原请求与物理放置。

**验证**　PD 64,011 项固定图成本全覆盖、108,567 个边界复现、来源隔离通过，固定图 TTFT／TPOT MAPE 为 1.16%／7.65%。两请求隔离宿主补测计 536.05 卡秒，两 rank 均无 128 token 同批。MoE 独立固定图复现 616,278 个边界，成本覆盖升到 399,995/400,898。两行 all-gather 的一处服务候选仅能约束在 −18.1 至 71.9 微秒，通知约束互相冲突。四张卡直接读取的中位校准宽度为 21.31–23.54 微秒，两次读取为 41.55–45.83 微秒，对比计 0.06 卡秒。双镜像 83 和 47 个 Python 文件及原生 ABI 核验通过。M2 快照结算 33,397.15 卡秒，宿主约 29,084 秒，存储采样峰值约 105.19 GiB。 [PD 固定图](../../../data/multi-config-prediction/dev/m2/cases/qwen8-pd-tp1-tp2/native-transform-dev/fixed/result.json) · [端点证据](../../../data/multi-config-prediction/dev/m2/cases/qwen30-tp4-ep4/transport-profile/first-collective-clock-evidence.json) · [原生对比](../../../data/multi-config-prediction/dev/m2/cases/qwen30-tp4-ep4/transport-profile/device-counter-brackets.json) · [账本](../../../data/multi-config-prediction/dev/m2/resource-accounting.json)

**结论与限制**　PD 固定图恢复实测宿主耗时后，TTFT／TPOT MAPE 降为 0.03%／0.09%，固定图误差主要归于宿主成本。自主路径仍缺两请求共 127 token 的接收准备成本。MoE 同输入四卡复验已成功退出，四个 rank 的校准中位宽度从 44.63–45.34 降至 22.66–23.23 微秒。复验结算 794.48 卡秒，初始化、预热、有效观测分别为 42.42、21.67、94.13 墙秒。当前累计 34,191.62 卡秒，存储采样峰值约 108.79 GiB。通信样本资格等待图投影和提样核验，正式留出尚未冻结。 [四卡记录](../../../data/multi-config-prediction/dev/m2/cases/qwen30-tp4-ep4/narrow-clock/recorded-brackets.json)

## 2026-11-28 — M2 PD 固定图逐组归因与接收批次取证

**范围**　确认 PD 固定图的宿主误差分布，找出自主预测遇到的大接收批次如何在原生执行中形成。推进新四 rank MoE 录制的通信成本提取。

**改动**　沿用固定图复算入口，逐组只恢复一类工作的实测耗时。定位自主轨迹内两条请求的传输完成边界，对照已保存的原生录制。一次配对采集覆盖两个 KV 容量释放试验和一组历史请求重放。MoE 采用新校准四 rank 通信样本更新成本。

**验证**　固定图的 TPOT MAPE 为 7.65%，分别只恢复 Decode 层、attention 或 TP all-reduce 的宿主耗时后，为 4.55%、5.59%、6.89%。PD 两轮录制均正常退出，共 846.50 卡秒。详细／宿主录制的各实例初始化分别为 38.23–38.56／35.14–35.24 秒，预热 22.37–23.88／21.56–21.57 秒，观测 48.36–49.48／14.49–31.72 秒。保留约 894／310 MiB 原生输出及约 1.1 GiB 派生图，图投影 370.44 秒。MoE 四 rank 的双行 all-gather 均取得合格样本，自主预测走到 16 字节设备到宿主拷贝。M2 已结算 35,038.12 卡秒，存储采样峰值约 114.96 GiB。 [PD 逐组比较](../../../data/multi-config-prediction/dev/m2/cases/qwen8-pd-tp1-tp2/native-transform-dev/host-attribution/result.json) · [MoE 当前缺口](../../../data/multi-config-prediction/dev/m2/cases/qwen30-tp4-ep4/narrow-clock-dev/autonomous/prediction/cost-gap.json)

**结论与限制**　逐组结果用于归因详细录制的固定图误差。PD 两个容量释放试验均未合批，历史请求重放的详细图重现了 161-token 接收批，宿主计时仍分两次接收，两者无法配对。MoE 固定图覆盖提升至 399,999/400,898，全量缺口集中于 864 项专家通信、20 项宿主 KV 批量回收和 15 项拷贝。自主路径前两个拷贝缺口已各取得七次独立实测，后续预测运行中。四例正式留出尚未冻结。 [PD 详细录制](../../../data/multi-config-prediction/dev/m2/cases/qwen8-pd-tp1-tp2/receiver-row/capacity-release-cohorts/service-reference-upper.json) · [PD 宿主录制](../../../data/multi-config-prediction/dev/m2/cases/qwen8-pd-tp1-tp2/receiver-row/capacity-release-cohorts/host-timing-upper.json) · [MoE 全图需求](../../../data/multi-config-prediction/dev/m2/cases/qwen30-tp4-ep4/narrow-clock/costs.json)

## 2026-11-28 — M2 原生接收宿主采样与专家载荷集中采集

**范围**　为 PD 同一已准入切点提供可配对的宿主测量，并用一轮短流覆盖 MoE-EP 全图报告的专家分发和合并载荷。

**改动**　PD 复用既有单卡接收探针和双进程采样，详细图与独立计时进程使用相同切点和原生内存池。资格检查复用槽位和行回读，C++ 对齐同一成本工作后才发布。MoE-EP 把 864 个区间归并为 24 个物理载荷，用 11 条独立请求组织五组原生服务输入，含三个请求同时完成的 KV 回收。

**验证**　PD 两次单卡配对均通过，四个点位齐备，花费 103.73 卡秒，另计原切点核对 29.65 卡秒。每个子进程初始化 1.10–1.28 秒、预热 0.22–0.24 秒、观察 0.36–0.78 秒，详细提取约 6.24 秒，每个 rank 的产物约 1 MiB。MoE 详细与宿主录制都正常退出，累计 985.27 卡秒，初始化 41.96／39.76 秒、预热 18.16／12.70 秒、观察 36.61／19.09 秒，图投影 553.21 秒，保留约 1.1 GiB 详细、223 MiB 宿主和 1.5 GiB 图证据。四 rank 共观察到 24/24 种计划载荷。双镜像实装 Python 83／47 文件及原生 ABI 核验通过，Ruff 与全仓静态门禁通过。 [PD 两点收据](../../../data/multi-config-prediction/dev/m2/cases/qwen8-pd-tp1-tp2/receiver-row/paired-local-host/rank-2/result.json) · [MoE 实际载荷](../../../data/multi-config-prediction/dev/m2/cases/qwen30-tp4-ep4/expert-envelope/observed-operands.json) · [镜像](../../../data/multi-config-prediction/dev/m2/bootstrap/prebuilt-host-pair/images.txt)

**结论与限制**　PD 的局部测量已发布，完整自主对照待复算。MoE 的真实载荷齐备，需按实测时间资格提样后复算两条性能路径。M2 已用约 36,196.71 卡秒，存储采样峰值约 117.85 GiB，正式留出仍待冻结。

## 2026-11-28 — M2 MoE 开发验证闭合与 PD 逐批时延归因

**范围**　核验 MoE 的通信、拷贝及回收成本覆盖，评估 PD 接收成本修复后的同输入自主结果。

**改动**　MoE 将最后 12 个固定图区间按九个拷贝坐标组织进一次原生单卡测量。PD 使用七请求原生轻量逐批与自主执行轨迹，以请求身份、顺序和 token 进度配对，追溯控制线程模型的样本来源。

**验证**　MoE 固定图 616,278 个实测边界复现、400,898 项成本全覆盖，自主 TTFT／TPOT MAPE 为 1.25%／2.08%，两路来源均为 separate。最终拷贝录制计 14.01 卡秒。PD 七请求自主 TTFT／TPOT MAPE 为 4.91%／9.27%，固定图仍全覆盖。两 Decode rank 各匹配 7/10 批，连续匹配单请求步的中位误差为 +4.97／+4.91 毫秒；原生线程 CPU 中位约 84.68／84.50 毫秒，模型的 rank 1 层、attention、all-reduce 宿主工作合计比 rank 2 多约 3.44 毫秒。PD 轻量诊断计 253.33 卡秒，初始化约 33.10 秒，预热 8.28–9.88 秒，观测约 3.53 秒。 [MoE 固定图](../../../data/multi-config-prediction/dev/m2/cases/qwen30-tp4-ep4/expert-envelope-complete-dev/fixed/result.json) · [MoE 自主](../../../data/multi-config-prediction/dev/m2/cases/qwen30-tp4-ep4/expert-envelope-complete-dev/autonomous/result.json) · [PD 逐批](../../../data/multi-config-prediction/dev/m2/cases/qwen8-pd-tp1-tp2/paired-receiver-regression/residual/batch-comparison.json) · [PD 样本归属](../../../data/multi-config-prediction/dev/m2/cases/qwen8-pd-tp1-tp2/paired-receiver-regression/residual/rank-cost-attribution.json)

**结论与限制**　两个 PP 和 MoE 三路开发检查全部通过。相同批次已有 PD 时延偏差，另有三个批次因成员或 token 进度不同无法配对。已定位宿主成本中的 rank 差异，具体偏差机制仍需用原生观测口径复核。PD 自主 TPOT 和四例独立留出仍待收口。 [开销账本](../../../data/multi-config-prediction/dev/m2/resource-accounting.json)

## 2026-11-28 — M2 PD 宿主采集干扰归因与通信观测修正

**范围**　分离 PD Decode 的运行时同步、底层 profiler 与框架观测开销。使用既有训练工作负载进行逐批归因，保留七请求开发参考。

**改动**　通信观测器在安装时解析一次设备类型和原生代理张量类型，详细与宿主录制共用端口识别和原生调用边界。用于隔离干扰的诊断镜像只启用底层 profiler 和逐批计时，其数据仅用于归因。

**验证**　八份既有宿主录制取得 282 对单请求 Decode 批次。移除框架观测后，11 个配对批次中两个 rank 扣除已知开销后的宿主 CPU 分别少 6.49／4.82 毫秒。修正镜像仍记录每批 73 次 all-reduce。两个 rank 的通信观测开销中位数分别由 14.26／13.80 降到 4.88／4.88 毫秒。三轮实采共 911.04 卡秒，初始化 32.67–35.04 秒、预热 15.58–17.09 秒、有效观测 8.70–18.81 秒，累计诊断后处理约 340 秒，原始导出约 258 MiB。双镜像实装哈希、Ruff 与静态边界检查通过。 [三路配对](../../../data/multi-config-prediction/dev/m2/cases/qwen8-pd-tp1-tp2/paired-receiver-regression/residual/sdk-only-comparison.json) · [修正复验](../../../data/multi-config-prediction/dev/m2/cases/qwen8-pd-tp1-tp2/observer-hot-path/timing-comparison.json) · [账本](../../../data/multi-config-prediction/dev/m2/resource-accounting.json)

**结论与限制**　采集开销及 rank 1 的残余 CPU 偏差已收窄。同镜像详细录制已完成，计 349.81 卡秒，初始化 38.34–38.55 秒、预热 15.69–17.24 秒、有效观测 18.63–19.83 秒，保留原始导出约 340 MiB。图投影和重新配对提样仍在推进。当前 M2 仍通过 11/16 项，正式独立留出尚未开始。

## 2026-11-28 — M2 PD 同镜像重新拟合与批间残差定位

**范围**　从通信观测修正后的配对录制提取三个 rank 的宿主成本。使用原有七请求详细与轻量参考复算，分离模型调用本身与两次 Decode 之间的延迟。

**改动**　只在工作定义、物理域和特征坐标一致时选择刷新后的宿主样本。保留其余坐标、原生直读与其他成本类型，沿原需求重跑跨角色资格。新旧模板逐字节一致，实验目录保留原拟合、刷新数据和选择凭证。

**验证**　合格宿主样本含 7,269 个坐标，26 项跨角色筛批成本重新绑定。固定图 108,567 个实测边界匹配，64,011 项成本全覆盖。自主 TTFT／TPOT MAPE 由 4.91%／9.27% 降至 4.54%／6.15%。两条路径均通过来源隔离。轻量逐批诊断定位到一个请求的批间差异 8.08 对 38.50 毫秒，仿真接收准备中有一个宿主区间估至 26.37 毫秒。 [样本选择](../../../data/multi-config-prediction/dev/m2/cases/qwen8-pd-tp1-tp2/observer-hot-path/refit-inputs/selection.json) · [固定图](../../../data/multi-config-prediction/dev/m2/cases/qwen8-pd-tp1-tp2/observer-hot-path/qualified-dev/fixed/result.json) · [自主结果](../../../data/multi-config-prediction/dev/m2/cases/qwen8-pd-tp1-tp2/observer-hot-path/qualified-dev/autonomous/result.json)

**结论与限制**　PD 自主 TPOT 仍高于 6% 门槛。127-token 双请求接收准备的该区间有 0.125 毫秒独立样本，同时有数量级更高的完整拓扑数据进入同一曲线。需从原始成对记录确认高值来源及时间所有者。此批复算未新增真机录制。 [批间归因](../../../data/multi-config-prediction/dev/m2/cases/qwen8-pd-tp1-tp2/observer-hot-path/between-decode-batches.json)

## 2026-11-28 — M2 宿主端点归属修正与 PD 开发放行

**范围**　追查接收准备的宿主成本高值，并用已有录制复核 PD 完整成本库。

**改动**　Ascend 端点对齐限制宿主计时和同步拷贝的两个端点处于同一已配对调用的线程窗口。队列消费使用这次调用已配对的工作线程窗口。框架采样传入粗图对应的原生调用身份。

**验证**　原始配对中，一次实际约 1.67 毫秒的调用借用了约 112 毫秒后另一段工作的终点。26 份旧样本和三份新样本重新提取，分别拒绝 116 段和 8 段未证明归属的区间。重拟合的典型区间为约 0.127 毫秒，模板逐字节一致，固定图继续覆盖 64,011 项成本，自主 TTFT／TPOT 为 3.86%／4.77%。Ruff 和全仓静态约束检查通过。 [原始归因](../../../data/multi-config-prediction/dev/m2/cases/qwen8-pd-tp1-tp2/observer-hot-path/receiver-source-cut-attribution.json) · [重提样与选点](../../../data/multi-config-prediction/dev/m2/cases/qwen8-pd-tp1-tp2/observer-hot-path/owned-fit-inputs/selection.json) · [PD 复算](../../../data/multi-config-prediction/dev/m2/cases/qwen8-pd-tp1-tp2/observer-hot-path/owned-dev/autonomous/result.json)

**结论与限制**　PD 三路开发证据齐备，M2 为 12/16。其他三个拓扑的宿主样本复核正在使用现有数据，正式留出尚未冻结。此批修正未新增真机录制。

## 2026-11-28 — M2 四拓扑宿主资格复核与正式留出冻结

**范围**　核对宿主端点归属规则对两种流水线和 MoE 的影响，确定四例正式留出的初始库与请求抽样。

**改动**　两种流水线的 9 张样本表与原表一致。MoE 以同一批原始录制重提取 16 张宿主表，更新其中 8 张并拒绝 152 段归属未获证明的区间。冻结源码、镜像、二进制、配方和四个库，按预登记配置生成独立请求。

**验证**　MoE 固定图继续复现 616,278 个边界并覆盖 400,898 项成本，自主 TTFT／TPOT MAPE 为 1.25%／2.08%，来源隔离通过。冻结模板与各自已验证模板逐字节一致，源码清单覆盖 344 个文件。冻结校验及参考目录为空的检查通过。 [样本复核](../../../data/multi-config-prediction/dev/m2/bootstrap/owned-anchor-requalification/summary.json) · [MoE 固定图](../../../data/multi-config-prediction/dev/m2/cases/qwen30-tp4-ep4/owned-anchor-dev/fixed/result.json) · [首批冻结清单](../../../data/multi-config-prediction/dev/m2/retired-holdout-37c291af/freeze/m2/source-manifest.json)

**结论与限制**　四轮开发已通过，正式留出完成 0/4。冻结前真机账累计 37,724.89 卡秒。核验来源库后开跑无参考盲测，封存四份预测后再录制独立参考。 [M2 账本](../../../data/multi-config-prediction/dev/m2/resource-accounting.json)

## 2026-11-28 — M2 首批盲测退役

**范围**　完成首批四库来源核验和四例盲测，检查模板、性能样本与按需采集的衔接。

**改动**　将首批清单和过程证据整体归档至开发区。两种流水线共用一组新的开发突发输入，通过原生完整拓扑采集请求元数据提交和交接时间。

**验证**　16 个 worker 模板全部对齐。PD 在四次局部拷贝测量后封存，计 53.76 卡秒。两种流水线均在 5,594 字节的请求转发提交成本处停止，已测上界为 4,355 字节。MoE 补采一次拷贝后停在仅需本 rank 的专家分发成本，原库同定义的点均来自其他 peer 组合。该批共 67.72 卡秒和 1,733.30 秒后处理。 [盲测记录](../../../data/multi-config-prediction/dev/m2/retired-holdout-37c291af/results/m2/blind.json)

**结论与限制**　首批封存 1/4，正式留出通过 0/4，独立参考录制为零。两种流水线的缺口来自同一原生队列消息。MoE 缺少同一参与者组合的物理计时。保留原门禁并在覆盖复核后重新抽样。 [退役记录](../../../data/multi-config-prediction/dev/m2/retired-holdout-37c291af/retirement.json)

## 2026-11-28 — M2 流水线队列突发与专家参与者覆盖

**范围**　用各自完整拓扑的常规 serving 输入，测量请求转发队列的大突发以及低载荷专家通信。

**改动**　两种流水线共用 17 请求开发流，发布时增加已测的 CPU 点对点协议样本。MoE 用 1–4 请求的独立批次和显式路由分布，覆盖专家只在本 rank 执行以及与不同 peer 交换的实际路径。

**验证**　两种流水线的两段链路均取得 9,125 字节请求转发的提交成本。PP3 和 TP2×PP3 的固定图分别覆盖全部 61,119 和 185,111 项成本。自主 TTFT／TPOT MAPE 分别为 3.83%／2.46% 和 4.31%／2.93%，后者对已有两次参考逐请求取中位数。退役八请求均完成了 28 次 token 输出。MoE 四请求 Decode 在每个 rank 都观测到八种分发与合并参与者组合，其中 54 次原生分发与首批缺口的载荷一致。三组配对录制合计 3,447.57 卡秒。 [PP3 固定图](../../../data/multi-config-prediction/dev/m2/cases/mistral7-pp3/queue-burst-coverage/fixed/result.json) · [TP2×PP3 固定图](../../../data/multi-config-prediction/dev/m2/cases/mistral7-tp2-pp3/queue-burst-coverage/fixed/result.json) · [TP2×PP3 重复对照](../../../data/multi-config-prediction/dev/m2/cases/mistral7-tp2-pp3/queue-burst-coverage/repeat-metrics.json) · [MoE 观测分布](../../../data/multi-config-prediction/dev/m2/cases/qwen30-tp4-ep4/peer-partition-coverage/observed-traffic.json)

**结论与限制**　两种流水线的新增覆盖已通过开发回归。TP2×PP3 的两次参考仍有波动，正式留出维持三次参考。MoE 将对应缺口的 54 条实测耗时纳入新库，复用已退役的合格拷贝样本，并按镜像隔离规则保留既有外部通信档案。新库完成退役八请求预测，开发流自主 TTFT／TPOT MAPE 为 2.83%／2.72%，固定图复现 616,278 个边界并覆盖全部 400,898 项成本，通过来源隔离。正式留出仍为 0/4。 [MoE 耗时资格](../../../data/multi-config-prediction/dev/m2/cases/qwen30-tp4-ep4/peer-partition-coverage/measured-traffic.json) · [MoE 固定图](../../../data/multi-config-prediction/dev/m2/cases/qwen30-tp4-ep4/peer-partition-coverage/fixed/result.json) · [MoE 自主回归](../../../data/multi-config-prediction/dev/m2/cases/qwen30-tp4-ep4/peer-partition-coverage/autonomous/result.json) · [资源账本](../../../data/multi-config-prediction/dev/m2/resource-accounting.json)

## 2026-11-28 — M2 第二批留出冻结

**范围**　复核四个拓扑的开发资格，冻结补足覆盖后的四个初始库并重新抽样。

**改动**　两种流水线和 MoE 更换为通过开发回归的成本库，模板与首批逐字节一致。两种流水线共用新的请求序列，各预登记三次轻量参考。PD 和 MoE 各预登记两次。

**验证**　四例请求序列均有别于退役批次。冻结清单固定 344 个源码与构建文件、镜像、二进制、部署和样本库，输入哈希可复核。来源核验 4/4 通过，随后启动盲测，独立参考目录为空。四份详细和十份轻量参考预登记超时为 1,200–1,500 秒。 [冻结清单](../../../data/multi-config-prediction/dev/m2/retired-holdout-f89bb034/freeze/m2/source-manifest.json) · [抽样核验](../../../data/multi-config-prediction/dev/m2/retired-holdout-f89bb034/results/m2/draw-integrity.json) · [来源核验](../../../data/multi-config-prediction/dev/m2/retired-holdout-f89bb034/results/m2/sources.json)

**结论与限制**　第二批尚未取得正式留出结果。开发阶段已结算 41,240.18 卡秒，留出共用 18,759 卡秒额度，单例盲测最多 48 次局部探针。四例预测全部封存后才启动独立参考。 [资源账本](../../../data/multi-config-prediction/dev/m2/resource-accounting.json)

## 2026-11-28 — M2 第二批盲测与接收配对发布

**范围**　完成第二批盲测并查明 PD 接收准备停在搬运成本的原因。

**改动**　按原门禁完整归档第二批。接收配对资格检查按原生批次去重，并交付测得的宿主和同一切点的设备、搬运成本。

**验证**　PP3、TP2×PP3 与 MoE 均直接使用冻结初始库封存。PD 配对录制在两个 15-token 请求的准备调用取得宿主样本，随后停在同批次的工作区间 24。复投影该录制得到对应的 8 字节搬运耗时 26.96 微秒。第二批实采 51.64 卡秒，后处理 1,532.27 秒。 [盲测结果](../../../data/multi-config-prediction/dev/m2/retired-holdout-f89bb034/results/m2/blind.json) · [搬运实测证据](../../../data/multi-config-prediction/dev/m2/cases/qwen8-pd-tp1-tp2/receiver-low-envelope/paired-device-check.json)

**结论与限制**　第二批封存 3/4，正式留出仍为 0/4，独立参考均未启动。用原始录制复核新配对发布，两个成本查询共用一个原生批次且两张样本表均通过资格检查。退役流的另一 Decode rank 通过一次配对同时补充两类证据，随后停在涉及状态的 `process_prebuilt` 提交。完整 PD 短流用于测量整段接收流程的成本，宿主录制已在两个 Decode rank 观测到双请求、30 token 的准备和提交。 [退役记录](../../../data/multi-config-prediction/dev/m2/retired-holdout-f89bb034/retirement.json) · [配对发布复核](../../../data/multi-config-prediction/dev/m2/cases/qwen8-pd-tp1-tp2/receiver-low-envelope/paired-requalification.json) · [退役流开发复算](../../../data/multi-config-prediction/dev/m2/cases/qwen8-pd-tp1-tp2/receiver-low-envelope/retired-v2-explore/result.json)

## 2026-11-28 — M2 接收提交低端与开发需求复核

**范围**　补齐小批次接收提交成本，复核扩充样本后的开发覆盖。

**改动**　用预登记最短 prompt 构造完整拓扑开发短流，沿用原生提交分组、绑核和编译缓存。两轮录制用于分别确认结构和宿主耗时。拟合使用既有开发图的全部成本需求，保留对应的跨角色计时复用。

**验证**　两个 Decode rank 的配对录制均匹配 30-token 的准备和结果提交。缺失的提交区间实测为 63 微秒，两轮录制合计 934.59 卡秒。首次拟合因漏传原图需求丢失 26 项已复用筛批成本。重新按原图拟合恢复 26 项，需求缺口为零。 [原生批次重叠](../../../data/multi-config-prediction/dev/m2/cases/qwen8-pd-tp1-tp2/receiver-low-envelope/raw-cohort-overlap.json) · [提交成本](../../../data/multi-config-prediction/dev/m2/cases/qwen8-pd-tp1-tp2/receiver-low-envelope/commit-coverage.json) · [需求拟合](../../../data/multi-config-prediction/dev/m2/cases/qwen8-pd-tp1-tp2/receiver-low-envelope/demand-qualified-costs.json)

**结论与限制**　退役流已越过 30-token 提交，接下来由现有按需采集验证三请求准备模板。正式留出仍为 0/4，第三批尚未冻结。 [退役流第一次预测](../../../data/multi-config-prediction/dev/m2/cases/qwen8-pd-tp1-tp2/receiver-low-envelope/retired-2-prediction/template-gap.json)

## 2026-11-28 — M2 局部接收模板的调用流绑定

**范围**　复查三请求、62 token 的接收准备片段首次合库失败的原因。

**改动**　SGLang 适配层复用已有的单流水级调用流命名规则。完整录制与局部录制各自从设备调用端点证明该流的唯一性。

**验证**　一轮单卡实采计 30.26 卡秒，初始化 1.28 秒、预热 0.24 秒、观测 0.65 秒、原生导出 6.23 秒。原始来源保留 249,215 字节，采样峰值 738,914 字节。首次发布因完整录制存在两条未命名执行流而拒绝。离线复查耗时 20.38 秒，基底模板只新增逻辑绑定，合并后精确回答原查询。 [首次合库日志](../../../data/multi-config-prediction/dev/m2/cases/qwen8-pd-tp1-tp2/receiver-low-envelope/retired-v2-commit-ready.log) · [离线证据](../../../data/multi-config-prediction/dev/m2/cases/qwen8-pd-tp1-tp2/receiver-low-envelope/caller-stream-proof/proof.json)

**结论与限制**　调用流复用已通过离线复现。正式开发库仍需原始来源重建、独立核验与三路开发复算。M2 累计 42,307.21 卡秒，正式留出为 0/4。 [资源账本](../../../data/multi-config-prediction/dev/m2/resource-accounting.json)

## 2026-11-28 — M2 三请求接收提交与完整来源复用

**范围**　复跑第二批退役的 PD 八请求流，并核验三个完整 worker 和局部片段的模板来源。

**改动**　用原生模板发布入口合入三请求准备片段。两侧 Decode rank 的准备成本由原配对入口自动补齐。复查 13 份完整 PD 录制，选出覆盖 1–4 请求、包含异长三请求提交的完整来源供复算。

**验证**　原开发固定图仍复现 108,567 个实测边界，64,011 项成本全覆盖。退役复跑三次单卡实采共 133.95 卡秒，初始化 1.11–1.31 秒、预热 0.23–0.24 秒、有效观测 0.38–0.77 秒、原生导出最长 6.23 秒，宿主提样与发布计 34.28 秒。保留原生来源约 1.34 MiB，单次采集峰值约 7.87 MiB。切换完整来源的离线复算完成全部八请求和 22 个 token，三请求准备与提交查询均有模板。 [原开发固定图](../../../data/multi-config-prediction/dev/m2/cases/qwen8-pd-tp1-tp2/receiver-low-envelope/caller-stream-proof/fixed/result.json) · [来源查询](../../../data/multi-config-prediction/dev/m2/cases/qwen8-pd-tp1-tp2/receiver-low-envelope/caller-stream-proof/supplemental-source-coverage.json) · [八请求复算](../../../data/multi-config-prediction/dev/m2/cases/qwen8-pd-tp1-tp2/receiver-low-envelope/caller-stream-proof/cohort-source/retired-v2-preview/result.json)

**结论与限制**　退役复跑首次启动缺少驱动挂载，尚未调用真机即退出，补上挂载后沿用同一任务继续。完整来源复算已越过第二批退役中的 PD 缺口，新镜像下的模板重建与开发回归仍在进行。M2 累计 42,441.16 卡秒，正式留出为 0/4。 [资源账本](../../../data/multi-config-prediction/dev/m2/resource-accounting.json)

## 2026-11-28 — M2 完整来源开发回归与第三批冻结

**范围**　以覆盖 1–4 请求批宽的 PD 原生录制重新建库，确认四例正式留出的冻结资格。

**改动**　复用该完整录制及已发布的成本样本。更新 PD 冻结来源，沿用其他三个已验证的库。重新抽样四例，固定源码、镜像、二进制、配方、初始库与参考次数。

**验证**　PD 三个 worker 的来源均匹配。原七请求结构匹配 7,520 个动作，固定图 108,567 个实测边界复现且 64,011 项成本全覆盖，自主 TTFT／TPOT MAPE 为 4.28%／5.88%，三路来源隔离。两批退役 PD 八请求分别完成 21 和 22 次 token 输出。新冻结覆盖 344 个源码与构建文件，两种 Mistral 拓扑使用同一未见请求，四例抽样均与退役批次不同。 [PD 来源](../../../data/multi-config-prediction/dev/m2/cases/qwen8-pd-tp1-tp2/receiver-low-envelope/caller-stream-proof/cohort-source/full-source/source-evidence.json) · [PD 自主复算](../../../data/multi-config-prediction/dev/m2/cases/qwen8-pd-tp1-tp2/receiver-low-envelope/caller-stream-proof/cohort-source/autonomous/result.json) · [冻结核验](../../../data/multi-config-prediction/dev/m2/retired-holdout-d439c453/results/m2/draw-integrity.json)

**结论与限制**　开发资格 12/12，正式留出目前 0/4。官方来源核验已启动，四份预测封存以前参考目录保持为空。剩余正式卡时额度 17,558 卡秒。 [冻结账本](../../../data/multi-config-prediction/dev/m2/resource-accounting.json)

## 2026-11-28 — M2 第三批冻结资产与正式来源通过

**范围**　核对四例实际拓扑、冻结输入、资产身份和原生模板来源。

**改动**　补齐冻结审计证据，复核两个镜像的 83 与 47 个实装源码文件及四组编译缓存。

**验证**　四个固定库和 344 个源码及构建文件哈希一致。正式来源核验 4/4，覆盖 16 个原生 worker，用时 1,388.93 秒且无新增真机采集。两种流水线使用相同请求，14 个预登记参考目录各自独立，核验时均尚未创建。 [冻结审计](../../../data/multi-config-prediction/dev/m2/retired-holdout-d439c453/review/frozen-audit.json) · [来源核验](../../../data/multi-config-prediction/dev/m2/retired-holdout-d439c453/results/m2/sources.json)

**结论与限制**　第三批进入正式盲测。先封存四份预测，再按预登记录制参考并执行三路对照。

## 2026-11-28 — M2 第三批盲测与实测范围复查

**范围**　检查第三批盲测四例的终态与首个缺口。

**改动**　归档第三批，保留冻结清单、两个预测封存哈希、两份失败记录和流程账本。

**验证**　PP3 与 TP2×PP3 直接用初始库完成。PD 的六请求 Prefill 分配需要 242 token，冻结样本上界为 239，现有局部采集缺少可配对的结构来源。MoE rank 2 的四方分发接收 2 行，外部物理剖面的下界为 4 行。该批新增 0 卡秒，结算宿主 1,578.85 秒，独立参考为零。 [盲测报告](../../../data/multi-config-prediction/dev/m2/retired-holdout-d439c453/results/m2/blind.json) · [退役记录](../../../data/multi-config-prediction/dev/m2/retired-holdout-d439c453/retirement.json)

**结论与限制**　第三批预测封存 2/4，正式留出仍为 0/4。后续按实际拓扑分别检查可复用测量和待补的范围端点，以开发回归确认后再冻结。

## 2026-11-28 — M2 大批 Prefill 与低接收端点原生录制

**范围**　复查 PD 和 MoE 已有成本样本的适用范围，实测第三批暴露的两类端点。

**改动**　PD 用完整拓扑请求组观测页预算边缘的分配，并配对宿主计时。MoE 用原生路由入口在同一轮中让各 rank 分别处于低接收与高发送位置。

**验证**　PD 两侧录制都出现相同的六请求、257 token 批次。MoE 四个 rank 均在三请求四方分发中实际接收一行和两行，远端发送上界达到每 peer 八行。三份原生录制均成功，合计 1,328.20 卡秒。初始化 35.22–41.74 秒，预热 8.86–16.42 秒，观测 16.00–51.61 秒，三份原始导出分别为 873.29、406.28、1,055.98 MiB。 [PD 配对形状](../../../data/multi-config-prediction/dev/m2/cases/qwen8-pd-tp1-tp2/prefill-upper-envelope/prefill-host-shape-overlap.json) · [MoE 原生载荷](../../../data/multi-config-prediction/dev/m2/cases/qwen30-tp4-ep4/dispatch-low-receive/observed-decode-counts.json)

**结论与限制**　两类所需几何已在原生录制中出现。图投影和后处理仍在运行，耗时资格、拟合覆盖和三路回归待确认。M2 累计 43,769.36 卡秒，存储采样峰值 137.86 GiB。 [M2 资源账本](../../../data/multi-config-prediction/dev/m2/resource-accounting.json)

## 2026-11-28 — M2 退役缺口复算与新开发样本范围

**范围**　确认第三批的两个缺口已经闭合，用两组预登记开发流同时复查四个拓扑。

**改动**　PD 和 MoE 发布新成本库，模板与各自前版逐字节一致。MoE 现有的正式观测和布置继续复用。待补测输入用 1–4 请求的原生 Decode 批，在不同模型层分配已声明路由可能产生的收发端点，并用错峰请求覆盖小批合并。

**验证**　第三批退役的 PD 和 MoE 均复算完成八请求 24 个 token。更新成本后的固定图分别覆盖全部 64,011 和 400,898 项耗时，自主 TTFT／TPOT MAPE 为 5.20%／5.77% 和 2.84%／2.75%。两组新流的 PD、PP3 和 TP2×PP3 全通过。MoE 分别停在 rank 1 三方分发自发自收 8 行和总宽度为 3 的批合并。保留样本只有最高 4 行自发自收和总宽度 4 的合并。 [回归核验](../../../data/multi-config-prediction/dev/m2/coverage-regression/candidate-preflight.json) · [通信范围](../../../data/multi-config-prediction/dev/m2/coverage-regression/raw-cost-envelope-collective.json) · [合并范围](../../../data/multi-config-prediction/dev/m2/coverage-regression/raw-cost-envelope-host.json)

**结论与限制**　PD 与两种 PP 已通过两组新流的覆盖检查。MoE 先完成完整拓扑的详细和宿主配对录制，再核对实测端点及同两流的复算。正式留出仍为 0/4。 [补测输入](../../../data/multi-config-prediction/dev/m2/cases/qwen30-tp4-ep4/route-and-merge-envelope/input-basis.json)

## 2026-11-28 — M2 MoE 专家路由端点与小批合并采集

**范围**　对一组原生短流完成详细和宿主配对录制。短流包含 1–4 请求的独立批次和三组错峰请求。

**改动**　根据声明的路由模式、补齐规则和原生每 rank 的分片计算收发范围。将覆盖各轴端点的路由分布到模型不同层，调用既有采集入口。

**验证**　54 个批宽、rank、专家参与者组合均观测到声明的收发端点。四个 rank 的详细和宿主记录分别出现 1+1、1+2、2+1 三类合并。两次录制合计 1,572.10 卡秒，初始化 39.76–41.60 秒、预热 44.92–45.75 秒、观测 46.34–97.63 秒，原始来源分别保留 3.20 GiB 和 0.60 GiB。M2 累计 45,341.46 卡秒，存储采样峰值 143.26 GiB。 [原生端点核验](../../../data/multi-config-prediction/dev/m2/cases/qwen30-tp4-ep4/route-and-merge-envelope/raw-coverage.json) · [资源账本](../../../data/multi-config-prediction/dev/m2/resource-accounting.json)

**结论与限制**　原生几何核验通过。投影、实测耗时资格和新成本库上的开发复算仍在进行，正式留出为 0/4。

## 2026-11-28 — M2 四域开发覆盖复核与第四批冻结

**范围**　复核两组预登记开发流和第三批退役的两个缺口，完成第四批正式冻结。

**改动**　MoE 合入四个 rank 的设备和配对宿主样本。PD 和 MoE 保留已通过来源核验的模板定义，使用更新的成本库。两种流水线延续上一批初始库。

**验证**　原开发固定图完整覆盖 PD 的 64,011 项和 MoE 的 400,898 项成本。自主 TTFT／TPOT MAPE 分别为 5.20%／5.77% 和 3.98%／3.03%。两组开发流共八次预测均完整发布各请求的 token，第三批退役的两个目标亦完成。冻结校验了 344 个源码和构建文件、四个初始库及编译缓存。参考重复次数依次为 2、3、3、2。 [开发资格](../../../data/multi-config-prediction/dev/m2/cases/qwen30-tp4-ep4/route-and-merge-envelope/candidate-preflight.json) · [冻结核验](../../../data/multi-config-prediction/dev/m2/retired-holdout-b0c02997/review/frozen-audit.json)

**结论与限制**　第四批正式来源核验已启动，封存前四份详细和十份轻量参考目录为空。正式验收仍为 0/4，冻结留出卡时额度 14,658 秒。

## 2026-11-29 — M2 第四批盲测与 Prefill 载荷范围

**范围**　核对第四批四例来源、预测封存及 MoE 首个成本缺口。

**改动**　将第四批整体归档。按声明的请求大小、专家路由、分片和补齐计算 Prefill 收发范围，整理十组完整拓扑输入覆盖待测端点。

**验证**　正式来源核验 4/4。PD、PP3 和 TP2×PP3 直接用初始库完成并封存。MoE 在三请求、127 token 的 Prefill 中，rank 0 向 peer 2 发送 154 行。现有图绑定样本与物理档案的该轴上界分别为 144 和 142。逐表复核没有现成样本能覆盖该点。按分片与路由算出的收发量复现这次查询，另发现其它方向的上界及少量不同参与者组合。第四批结算 1,608.24 秒宿主处理，新增 0 卡秒与 0 份独立参考。 [第四批退役记录](../../../data/multi-config-prediction/dev/m2/retired-holdout-b0c02997/retirement.json) · [可达范围核对](../../../data/multi-config-prediction/dev/m2/cases/qwen30-tp4-ep4/prefill-range-audit/declared-envelope.json)

**结论与限制**　正式验收为 0/4。先用一份原生录制实际检查全部待测 Prefill 端点，再做成本复算。理论范围允许请求顺序的保守变化，只用于选测点，验收仍以真实执行为准。 [补测依据](../../../data/multi-config-prediction/dev/m2/cases/qwen30-tp4-ep4/prefill-envelope/input-basis.json)

## 2026-11-29 — M2 Prefill 范围端点采集

**范围**　覆盖四个 rank 上所声明 Prefill 路由中的缺失收发与形状端点。

**改动**　将选出的路由分布合成十组 26 请求，使用原生完整拓扑录制。模板和已测宿主样本继续使用原来源。

**验证**　原始记录命中 117/117 个端点，每组有 192 次按 rank 记录的专家分发。采集新增 573.06 卡秒，初始化 41.97 秒、预热 17.39 秒、观测 43.95 秒，原始保留 1.24 GiB。累计 45,914.53 卡秒。 [端点核验](../../../data/multi-config-prediction/dev/m2/cases/qwen30-tp4-ep4/prefill-envelope/raw-coverage.json) · [资源账本](../../../data/multi-config-prediction/dev/m2/resource-accounting.json)

**结论与限制**　原始几何核对完成，尚需确认所有范围能够由合格实测值支撑，并复算独立开发参考和退役流。正式验收为 0/4。

## 2026-11-29 — M2 Prefill 范围拟合与第五批冻结

**范围**　检查 Prefill 各 rank 专家分发和回收的拟合范围，完成开发回归及下一批冻结。

**改动**　沿用原模板和宿主样本，发布四个 rank 新测的设备耗时。先比较图绑定模型的实测范围，再复算原开发参考及开发请求。

**验证**　16 类成本的实测范围均覆盖声明的上下界。原固定图覆盖全部 400,898 项成本，自主 TTFT／TPOT MAPE 为 3.77%／3.00%。MoE 两批退役流和两组新开发流均完整发布 token。第五批冻结 344 个源码及构建文件，对齐 16 个原生 worker 的作用域，预登记 14 份独立参考。 [拟合范围](../../../data/multi-config-prediction/dev/m2/cases/qwen30-tp4-ep4/prefill-envelope/fitted-envelope.json) · [开发资格](../../../data/multi-config-prediction/dev/m2/cases/qwen30-tp4-ep4/prefill-envelope/candidate-preflight.json) · [冻结核验](../../../data/multi-config-prediction/holdout/m2/review/frozen-audit.json)

**结论与限制**　正式来源核验已启动。四份盲测预测封存前，参考目录保持为空。冻结留出额度 14,085 卡秒，正式验收为 0/4。

## 2026-11-29 — M2 四份预测封存

**范围**　按冻结资产核验四例模板来源，并在参考不可见时运行四例预测。

**改动**　使用正式盲测入口。MoE 通过已有的本地拷贝配方自动补充 40 字节的实测成本，在留出库内发布增量。

**验证**　四例来源全部通过，覆盖 16 个原生 worker。四份预测哈希均核对通过。初始库直接覆盖三例。MoE 一次补采计 14.16 卡秒，关联后处理 36.88 秒，发布 12,652,000 字节。来源核验和盲测分别历时 1,382.60 秒和 342.33 秒。封存核验时 14 个参考路径均不存在。 [正式来源](../../../data/multi-config-prediction/holdout/m2/results/m2/sources.json) · [盲测封存](../../../data/multi-config-prediction/holdout/m2/results/m2/blind.json)

**结论与限制**　盲测 4/4，正式验收仍为 0/4。独立参考已按事前登记开始录制。M2 在启动参考前结算 45,928.68 卡秒。 [资源账本](../../../data/multi-config-prediction/dev/m2/resource-accounting.json)

## 2026-11-29 — M2 独立参考录制与 PD 时延定位

**范围**　完成第五批预登记的独立录制，用封存预测和轻量参考预核对时延。

**改动**　使用四份详细及十份轻量参考。另复算 PD 封存预测的执行轨迹，用于检查首次组批变化；四份封存预测和冻结资产保持有效。

**验证**　14 份参考均正常退出并各保留一个物理尝试。详细与轻量分别结算 1,851.97 和 3,529.19 卡秒。PD、PP3、TP2×PP3、MoE 的预核对 TTFT／TPOT MAPE 依次为 7.01%／4.82%、0.48%／1.10%、0.57%／2.35%、0.57%／5.33%。两对 PD 请求在两次原生轻量参考中分别同时发布，预测中每对的后一条分别额外延迟 100.28 和 101.73 毫秒，合计贡献约 1.61 个百分点的 TTFT MAPE。三次 Prefill 组批和详细记录一致；两个 Decode rank 的第三批从真机的六请求变为预测的两请求。 [时延预核对](../../../data/multi-config-prediction/holdout/m2/review/raw-latency-precheck.log) · [逐请求比较](../../../data/multi-config-prediction/dev/m2/cases/qwen8-pd-tp1-tp2/fifth-holdout-attribution/per-request.json) · [批次对照](../../../data/multi-config-prediction/dev/m2/cases/qwen8-pd-tp1-tp2/fifth-holdout-attribution/schedule-diff.json)

**结论与限制**　PD 的预核对 TTFT 超过 6%，具体耗时误差待固定图归因。预核对没有替代正式的结构、固定图覆盖和来源隔离检查。M2 累计结算 51,309.85 卡秒。 [资源账本](../../../data/multi-config-prediction/dev/m2/resource-accounting.json)

## 2026-11-29 — M2 PD 宽接收批模板回归

**范围**　定位 PD 结构留出首个失败点，并把结构不足与自主时延误差分开。

**改动**　复用现行镜像的两份开发录制。主来源有 1–4 请求的准备和提交，另一来源已测 5 和 6 请求。只合并两个 Decode rank，沿用原 Prefill worker。使用既有图合并入口和独立来源核验。

**验证**　原冻结库在五请求、206 token 的 `prepare_for_prebuilt` 缺少分支。合并后的两个 Decode rank 均覆盖 1–6 请求，原查询通过，两份原生来源通过，复用已知目标的开发回归匹配 **10,889** 个动作、训练来源隔离。补齐结构后的自主 token 时间逐项相同。原成本库对照使 TTFT MAPE 从 7.01% 降到 6.27%，主要变化是每个 Prefill 批约 7 毫秒的 Attention 宿主时间。两个错过的 Decode 读取分别早于 KV 就绪约 8 和 4 毫秒。 [开发结构](../../../data/multi-config-prediction/dev/m2/cases/qwen8-pd-tp1-tp2/fifth-holdout-attribution/seen-structure/result.json) · [成本对照](../../../data/multi-config-prediction/dev/m2/cases/qwen8-pd-tp1-tp2/fifth-holdout-attribution/prefill-cost-ablation.json) · [轮询时间](../../../data/multi-config-prediction/dev/m2/cases/qwen8-pd-tp1-tp2/fifth-holdout-attribution/poll-attribution.json)

**结论与限制**　宽批结构缺口在开发回归中闭合且未新增真机录制。第五批保持原结构结论，其他正式对照继续。轻量参考无内部轮询证据，无法从两个读入偏差反推出具体成本应调整多少。

## 2026-11-29 — M2 第五批正式留出结果

**范围**　用四份详细及十份轻量参考完成三路对照和跨拓扑排序，复核参考时间单位、来源身份、实际物理卡位、NUMA 绑核及事前登记的重复次数。

**改动**　发布原冻结报告及独立复算证据。PD 的结构修复与详细成本盘点保留在开发区。

**验证**　正式留出通过 **3/4**。PP3、TP2×PP3、MoE 的结构分别匹配 3,737、7,502、2,332 个动作，固定图分别覆盖 83,451、241,894、686,752 项成本，TTFT／TPOT MAPE 分别为 0.48%／1.10%、0.57%／2.35%、0.57%／5.33%。四例来源隔离通过，两种 PP 三项排序一致。PD 固定图复现 125,190 个实测边界，已测 71,851 项中可建模 62,979 项。按完整目标需求重拟合现有样本，缺口仍为 8,872 项，集中在 Decode 宽批。现行镜像的开发详细和宿主记录最大 Decode 批宽分别为 6 和 5，目标达到 7。 [正式验收](../../../data/multi-config-prediction/holdout/m2/acceptance-summary.json) · [成本缺口](../../../data/multi-config-prediction/dev/m2/cases/qwen8-pd-tp1-tp2/fifth-holdout-attribution/fixed-demand/summary.json) · [采样范围](../../../data/multi-config-prediction/dev/m2/cases/qwen8-pd-tp1-tp2/fifth-holdout-attribution/current-image-wide-samples.json)

**结论与限制**　M2 通过 15/16，正式 PD 保留结构、固定图和 TTFT 三项未过结论。开发结构已闭合本例，宽批成本和自主组批时序单独待解决。M2 已结算 51,309.85 卡秒。 [资源账本](../../../data/multi-config-prediction/dev/m2/resource-accounting.json)

## 2026-11-29 — M2 PD 逐批定位

**范围**　以同镜像、同物理放置轻量记录已揭盲的 PD 请求，用于开发归因。

**改动**　按阶段、有序请求和逐请求 token 进度对照自主轨迹。逐批记录只进入诊断证据。

**验证**　原生与预测的三个 Prefill 批次完全对应，预测前两批分别多耗 28.43、28.47 ms，第三批少耗 33.27 ms。两个 Decode rank 的前两批对应，第三批原生包含 3 个请求，预测包含 2 个。逐批记录的 TTFT 相对两份正式轻量参考中值平均偏离 6.67 ms，本次实耗 253.38 卡秒。 [逐批对照](../../../data/multi-config-prediction/dev/m2/cases/qwen8-pd-tp1-tp2/fifth-holdout-attribution/light-batch-attribution.json)

**结论与限制**　首次 Decode 组批分歧前已经出现时间偏差。轻量记录证明各批次的进入和返回时间，逐请求 KV 通知时间仍需相应原生边界证据。正式结果保留。

## 2026-11-29 — M2 PD 宽批配对录制

**范围**　在原 PD 拓扑下，使用三个分开排空的开发请求组覆盖接收批宽和合并操作数。

**改动**　拉长最早到达请求的输出，让它们在后续请求进入 Decode 时仍处于运行状态。完整详细录制和宿主计时分别在相同放置与配置下执行。

**验证**　两个 Decode rank 在详细及宿主记录中均观察到 6 和 7 请求的执行批。两种记录分别出现 12 次和 10 次 7 请求批，完整逐请求形状序列有差异。两种记录均观察到 6 请求、142 个输入 token 的接收准备和提交。两次录制实耗 883.78 卡秒，M2 累计 52,447.01 卡秒。 [宽批观测](../../../data/multi-config-prediction/dev/m2/cases/qwen8-pd-tp1-tp2/fifth-holdout-attribution/receiver-width-envelope/paired-geometry.json) · [资源账本](../../../data/multi-config-prediction/dev/m2/resource-accounting.json)

**结论与限制**　已取得目标批宽对应的原生执行。每个成本区间仍须检查实际输入和计时归属，再计入固定图覆盖。

## 2026-11-29 — M2 PD 宽批成本复算及原生搬运计时

**范围**　复算已披露目标的宽批工作覆盖，按同一个 Prefill 返回与 Decode 发布区间定位自主误差。

**改动**　在 SGLang 观察与采样层直接测量同步原生搬运调用。详细录制提供搬运工作和切块形状，宿主录制提供真实时延。按原生 peer 注册、逻辑请求、切块和相对页范围证明配对后发布样本，模型沿用有界查询。

**验证**　开发复算的缺口由 8,872 降至 2,462，其中 2,160 项为宽批 Attention 宿主区间。自主复算 TTFT／TPOT MAPE 为 7.03%／4.90%。首请求在轻量对照中从 Prefill 返回到 Decode 发布为 24.93 ms，预测为 51.41 ms，预测中两次串行 KV 调用各 20.72 ms。上游原生代码逐 peer 等待搬运结果。双镜像已重建并核对 83／47 个 Python 文件、三个原生探针与原建模二进制。Ruff、导入和代码边界检查通过。 [覆盖](../../../data/multi-config-prediction/dev/m2/cases/qwen8-pd-tp1-tp2/fifth-holdout-attribution/receiver-width-envelope/remaining-demand.json) · [搬运归因](../../../data/multi-config-prediction/dev/m2/cases/qwen8-pd-tp1-tp2/fifth-holdout-attribution/first-handoff-attribution.json)

**结论与限制**　宽批已补测的工作可独立发布。Attention 宿主几何的配对及新搬运计时的实测资格仍待核验。正式留出按原结果保留。

## 2026-11-29 — M2 PD 宽批 Attention 与原生搬运资格

**范围**　用既有宽批记录审查可配对的 Attention 区间，用同拓扑配对录制验证真实 KV 与 metadata 搬运耗时。

**改动**　严格配对的调用以计时侧实际 batch 坐标发布样本。搬运样本按原生 peer 注册和调用操作数通过资格核验，直接计时优先用于相同坐标。宿主记录补齐分段调用真实参数和模型的输入布局字段，用于后续收口。

**验证**　两 rank 各有 9,180 项 6／7 请求 Attention 宿主工作带可溯源的计时坐标。复算消除剩余 2,160 项宽批 Attention 缺口，PD 固定图还差 302 项。三卡两次搬运录制共结算 682.65 卡秒，32 段搬运全部配对。新版仿真首请求两次 KV 搬运均使用 11.99 ms 实测中值，执行推进到 6 请求 Decode。M2 累计结算 53,129.66 卡秒。 [坐标核验](../../../data/multi-config-prediction/dev/m2/cases/qwen8-pd-tp1-tp2/fifth-holdout-attribution/receiver-width-envelope/measured-geometry/coordinate-proof.json) · [模型中的搬运时延](../../../data/multi-config-prediction/dev/m2/cases/qwen8-pd-tp1-tp2/fifth-holdout-attribution/handoff-calibration/predicted-handoff-proof.json) · [资源账本](../../../data/multi-config-prediction/dev/m2/resource-accounting.json)

**结论与限制**　新时序触发一个 96 token 缓存调用成本缺口，自主预测尚未完成。剩余成本分布在模型调用、宿主读取、缓存调用、接收准备及合批。固定图与自主时延均需完成开发复验，正式留出保留原结论。

## 2026-11-29 — M2 PD 剩余调用的原生操作数

**范围**　集中采集宽批相关缓存调用和后到请求合批，保留原生调度。

**改动**　宿主录制提交各分段的真实入参，利用实际活跃 batch 与原生布局规则绑定模型参数。用六个持续 Decode 请求与一个后到请求构造普通短流。双镜像重建后核对 83／47 个已安装 Python 文件、三个原生探针和建模二进制。

**验证**　详细及宿主录制均在两 Decode rank 观察到 6+1 合批、96／112 token 的缓存调用及 6／7 请求 Decode。原生录制共 692.04 卡秒。当次详细图观察到 5 请求、206 token 的接收准备，宿主实测形成 6 请求、221 token 的接收批。两份已观察到的开发图各给出现有接收切点所需的 30 个工作区间。 [操作数证据](../../../data/multi-config-prediction/dev/m2/cases/qwen8-pd-tp1-tp2/fifth-holdout-attribution/receiver-partitions/operand-proof.json) · [实装哈希](../../../data/multi-config-prediction/dev/m2/cases/qwen8-pd-tp1-tp2/fifth-holdout-attribution/receiver-partitions/images.json)

**结论与限制**　宿主入参与合批几何已经实采，计时端点资格和闭环复算待完成。接收准备的两个不同几何各保留自己的来源。

## 2026-11-29 — M2 PD 宿主区间的配对依据

**范围**　提取宽批配对录制的成本，集中处理接收准备、批次外层和同步读取。

**改动**　详细和宿主录制共用原生槽位读写记录，计时侧同时保留同步读取的条件及形状。批次外层按实际槽位操作和请求配对，读取按本地调用操作数配对，均保留运行时序列与端点归属门槛。

**验证**　已提样成本将已揭盲固定图的缺口从 302 降至 136，补齐宽批模型执行、6+1 合批与 96／112 token 缓存调用。现有接收与拷贝切点在卡 5、6 取得 60 个接收准备成本点及四个拷贝点，全部通过资格核验，共结算 131.53 卡秒。双镜像安装校验通过。 [剩余覆盖](../../../data/multi-config-prediction/dev/m2/cases/qwen8-pd-tp1-tp2/fifth-holdout-attribution/receiver-partitions/remaining-demand.json) · [镜像校验](../../../data/multi-config-prediction/dev/m2/cases/qwen8-pd-tp1-tp2/fifth-holdout-attribution/receiver-slot-witness/images.json)

**结论与限制**　新槽位与读取证据待原生配对核验，随后连同局部点重新拟合。自主时延仍待完整复算，正式留出原结论继续保留。

## 2026-11-29 — M2 PD 已揭盲开发回归收口

**范围**　复用第五批已揭盲的 PD 详细图和两份纯时延参考，验证新样本能否完成固定图和自主预测。

**改动**　把两 rank 已核验的接收准备和同步拷贝样本与新批次宿主样本统一拟合。模板沿用已通过结构复算的定义。新配对录制补齐最后 72 个宿主区间。

**验证**　每个 Decode rank 的 25 个六请求批与 1 个七请求批均核验槽位和读取操作数。固定图全部 71,851 项成本覆盖，复现 125,190 个实测边界及 28 次 token 发布。自主预测覆盖八个请求，TTFT／TPOT MAPE 为 3.31%／4.78%。101 份样本表源自 51 次独立训练录制，与 14 次正式参考无交集。配对录制实耗 704.48 卡秒，M2 累计 54,657.71 卡秒。 [固定图](../../../data/multi-config-prediction/dev/m2/cases/qwen8-pd-tp1-tp2/fifth-holdout-attribution/receiver-slot-witness/development/fixed/result.json) · [自主结果](../../../data/multi-config-prediction/dev/m2/cases/qwen8-pd-tp1-tp2/fifth-holdout-attribution/receiver-slot-witness/development/median-latency.json) · [资源账本](../../../data/multi-config-prediction/dev/m2/resource-accounting.json)

**结论与限制**　已知 PD 案例通过开发门槛，正式留出保持 3/4，M2 保持 15/16。剩余 5,342.29 卡秒，六卡参考按最低超时需预留 5,760 卡秒。新一轮四例正式验收等待额度决策。

## 2026-11-29 — M2 四例留出冻结准备

**范围**　核对下一轮四例的库、来源、请求声明和资源预约，使用现有原生观测复核候选模板。

**改动**　为四套候选库登记原生录制和编译产物，固定既有抽样声明和 14 份参考的运行参数。核对 597 项候选输入文件的 SHA-256。

**验证**　正式来源核验通过五条录制、19 次 worker 检查。新版 PD 库在两组预登记开发流均输出 8 个请求的全部 22 个 token。复算上一轮 14 份参考的真实开销为 5,381.16 卡秒。按这些实耗估算，六卡优先预约需要约 10,994.39 卡秒的起始余额，按原矩阵顺序约需 13,412.79 卡秒。本次零新增卡秒。 [候选核验](../../../data/multi-config-prediction/dev/m2/next-holdout-readiness/result.json) · [额度测算](../../../data/multi-config-prediction/dev/m2/next-holdout-readiness/reference-admission.json)

**结论与限制**　候选资产具备冻结条件，实测余额为 5,342.29 卡秒。新请求待正式冻结后抽取；正式录制等待额度决策。第五批仍为 3/4，M2 为 15/16。

## 2026-11-29 — M2 PD 独立正式留出及停机交接

**范围**　按 AGY 与用户批准的方案，仅补验 Qwen3-8B Prefill TP1／Decode TP2，保留第五批其余三例、两种 PP 排序与原 PD 失败档案。

**改动**　冻结修复后的 PD 库、双镜像、建模二进制和源码。固定原长度范围及四组突发，由冻结哈希抽取组到达时刻并生成新请求标识。封存八请求预测后录制一份详细和两份轻量参考，三次容器时限均为 1,200 秒。

**验证**　两条 PD 模板来源通过核验。新请求相对 523 份已有输入的标识、完整请求参数和相对到达序列均无交集。结构全匹配 8,545 个动作，固定图复现 118,307 个实测边界，成本覆盖 69,443／69,443，三路来源均为 `separate`。TTFT／TPOT 中位数 MAPE 为 2.38%／5.62%，吞吐相对误差 +2.65%。两份轻量参考单次 MAPE 为 2.88%／4.27%、2.00%／7.36%，吞吐相对误差为 +1.56%、+3.76%。原档案 3,669 个文件通过逐一校验，静态品质检查及双镜像哈希核验通过。 [PD 正式验收](../../../data/multi-config-prediction/holdout/m2-pd/acceptance-summary.json) · [逐次核对](../../../data/multi-config-prediction/holdout/m2-pd/review/terminal-verification.json)

**结论与限制**　M2 四例均通过，PD 单例本次实耗 821.94 卡秒，局部补采 0，累计 55,479.65 卡秒。单次 TPOT 可出现波动，正式按预登记的逐请求中位数判定。停在 M2/M3 交接点，等待审查放行。 [汇总验收](../../../data/multi-config-prediction/holdout/m2-acceptance-summary.json) · [资源终账](../../../data/multi-config-prediction/dev/m2/resource-accounting.json)
