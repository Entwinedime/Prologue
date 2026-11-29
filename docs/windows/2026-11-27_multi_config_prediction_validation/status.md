# 多配置模拟预测大范围验证与独立采集收益对照状态

**更新日期**　2026-11-29

**进度**　2/3 里程碑完成。**M2 已通过 16/16 项（100%），经 AGY 审查验收落袋。** 四种拓扑的开发结构、固定图成本、自主时延及正式留出均通过。分支 `multi-config-prediction-validation`，M2 基线 `5ee06f7`。

- **PD**　用覆盖 1–4 请求接收批的完整来源建库。原七请求场景 7,520 个动作全匹配。补齐大批 Prefill 耗时后，固定图仍复现 108,567 个实测边界和全部 **64,011 项成本**，自主 TTFT／TPOT MAPE 为 **5.20%／5.77%**，三路来源隔离通过。第三批退役流与两组新开发流均发布全部请求的 token。 [执行结构](../../../data/multi-config-prediction/dev/m2/cases/qwen8-pd-tp1-tp2/receiver-low-envelope/caller-stream-proof/cohort-source/structure/result.json) · [固定图](../../../data/multi-config-prediction/dev/m2/cases/qwen8-pd-tp1-tp2/prefill-upper-envelope/fixed/result.json) · [自主结果](../../../data/multi-config-prediction/dev/m2/cases/qwen8-pd-tp1-tp2/prefill-upper-envelope/autonomous/result.json)
- **PP3**　三路开发对照已完成。匹配 2,750 个动作，固定图 61,119 项工作全部具备成本，自主 TTFT／TPOT MAPE 为 3.83%／2.46%。 [自主对照](../../../data/multi-config-prediction/dev/m2/cases/mistral7-pp3/protocol-keywords/return-qualified-dev/autonomous/result.json)
- **TP2×PP3**　结构全匹配 5,696 个动作，固定图 185,111 项成本全覆盖。同一预测对两次纯时延录制的 TTFT／TPOT MAPE 分别为 8.47%／7.81% 和 0.55%／3.49%，以逐请求中值复算为 4.31%／2.94%。两种 PP 的正式轻量参考均已预登记三次。 [固定图](../../../data/multi-config-prediction/dev/m2/cases/mistral7-tp2-pp3/complete-copy-dev/fixed/result.json) · [纯时延复核](../../../data/multi-config-prediction/dev/m2/cases/mistral7-tp2-pp3/host-attribution/latency-repeat-diagnosis.json)
- **TP4／EP4**　结构全匹配 1,542 个动作。新成本库的 16 类 Prefill 分发和回收覆盖声明范围。固定图复现 616,278 个实测边界和全部 **400,898 项成本**，自主 TTFT／TPOT MAPE 为 **3.77%／3.00%**，三路来源隔离通过。两组开发流及第三、四批退役的 MoE 流完成。 [最新固定图](../../../data/multi-config-prediction/dev/m2/cases/qwen30-tp4-ep4/prefill-envelope/fixed/result.json) · [自主结果](../../../data/multi-config-prediction/dev/m2/cases/qwen30-tp4-ep4/prefill-envelope/autonomous/result.json)

**正式验收**　四例结构全匹配、固定图成本全覆盖，三路来源隔离均通过。PP3、TP2×PP3、MoE 沿用第五批正式结果，TTFT／TPOT MAPE 分别为 0.48%／1.10%、0.57%／2.35%、0.57%／5.33%。两种 PP 的吞吐、P95 TTFT、平均 TPOT 排序一致。第五批 3/4 及原 PD 失败结论保存在原档案。 [汇总验收](../../../data/multi-config-prediction/holdout/m2-acceptance-summary.json) · [第五批](../../../data/multi-config-prediction/holdout/m2/acceptance-summary.json)

PD 独立留出匹配 **8,545 个动作**，固定图复现 **118,307 个实测边界**并覆盖 **69,443 项成本**。逐请求中位数 TTFT／TPOT MAPE 为 **2.38%／5.62%**，吞吐相对误差为 **+2.65%**。两份轻量参考单次 MAPE 为 2.88%／4.27%、2.00%／7.36%，吞吐相对误差为 +1.56%、+3.76%。 [PD 正式验收](../../../data/multi-config-prediction/holdout/m2-pd/acceptance-summary.json) · [逐次对照](../../../data/multi-config-prediction/holdout/m2-pd/review/terminal-verification.json)

- **Step A 已验收通过**：Ascend 动态 NUMA 绑核与 `MPOL_BIND` 在全部实采模式生效；TP4 Rank 0 流同步挂起 `85.46 → 0.10 ms`、TTFT MAPE `10.92% → 5.11%`；同 NUMA 内 rank 差距仅 `0.03%`（NUMA 6）与 `0.79%`（NUMA 4）；跨 NUMA 6 vs NUMA 4 的 `5.01%` 差距已实锤为本机物理 DRAM 写带宽差（`+8.8%`），由按 rank 成本库忠实建模，放行不再卡关。
- **Step B2 已通过**：TP4 单轮宿主复验沿用绑核详细图及纯时延参考，各 rank 配对 11/11 批。3,212 个 all-reduce 调用均有连续的前后排除区间。TTFT／TPOT MAPE 由 5.11%／6.02% 变为 **4.68%／4.72%**。 [复算结果](../../../data/multi-config-prediction/dev/m1/cases/qwen8-tp4/continuous-auxiliary/dev-autonomous/result.json) · [区间核验](../../../data/multi-config-prediction/dev/m1/cases/qwen8-tp4/continuous-auxiliary/interval-check.json)
- **Step C 独立对照**　四份预测封存后录制十二份独立参考。四例结构全匹配，三路训练来源 100% 隔离，自主 TTFT／TPOT MAPE 为 0.71%–4.61%／1.04%–3.43%。初始热覆盖 0/4，三种 Qwen TP 各补采一次，Mistral 补采 18 次。首批不足 4/4 的盲测保留原证据。 [首批归档](../../../data/multi-config-prediction/dev/m1/retired-holdout-beb164e4/results/m1/blind.json) · [封存记录](../../../data/multi-config-prediction/holdout/m1/results/m1/blind.json)

**可依赖的事实**　既有 TP2、TP4、TP8 错峰结构和 Mistral TP2 开发证据继续有效；TP2 单卡装配独立对照匹配 `108/108` 个动作（已有兼容探针时单卡边际省 `46.52%` 卡时）；本轮绑核后的 TP4 `detailed` 与 `latency-only` 可直接复用。 [Mistral 来源](../../../data/multi-config-prediction/dev/m1/cases/mistral7-tp2/clean-host/replay-fit/source-evidence/selected-source.json) · [单卡装配](../../../data/multi-config-prediction/dev/m1/single-device-assembly-report.json)

| 里程碑 | 主题 | 预算上限 | 状态 |
| :--- | :--- | :---: | :--- |
| **M1** | Qwen3-8B TP2/TP4/TP8 & Mistral-7B TP2 多配置预测 + TP2 单卡装配对照 + Ascend NUMA 绑核 | ≤ 60,000 卡秒 | 完成（AGY 验收落袋） |
| **M2** | PD 分离 + Mistral PP3 / TP2×PP3 + Qwen3-30B-A3B TP4×EP4 异构多卡预测矩阵 | ≤ 60,000 卡秒 | 完成（AGY 验收落袋） |
| **M3** | Azure 2024 真实流量 32→128→256 压测 + 8 域总表与公开文档收口 | ≤ 60,000 卡秒 | 待做（需 M2 停机放行） |

**封存与保留**　八个未见 PD 请求的标识、完整请求参数及相对到达序列均无交集。正式预测封存后录制一份详细及两份轻量参考，初始库热命中。第五批 3,669 个文件逐一通过 SHA-256 比对。 [抽样凭证](../../../data/multi-config-prediction/holdout/m2-pd/review/freshness.json) · [预测封存](../../../data/multi-config-prediction/holdout/m2-pd/review/blind-seal.json) · [原档案核验](../../../data/multi-config-prediction/holdout/m2-pd/review/fifth-archive-verification.json)

**资源终账**　M2 累计 **55,479.65／60,000 卡秒**，余额 **4,520.35 卡秒**。PD 补验实耗 **821.94 卡秒**，盲测局部补采为 0。M2 宿主后处理与协调累计 73,302.03 秒，窗口采样峰值 166.46 GiB。 [M2 终账](../../../data/multi-config-prediction/dev/m2/resource-accounting.json) · [静态自查](../../../data/multi-config-prediction/holdout/m2-pd/review/static.log)
