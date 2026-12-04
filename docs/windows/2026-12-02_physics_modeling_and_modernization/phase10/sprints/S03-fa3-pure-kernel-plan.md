# Phase 10 · Sprint S03 敏捷冲刺计划：删除 FA3 `fa3_api_envelope` 特例，统一纯设备核口径

- **冲刺编号**：`S03`（`AGILE` 模式；**严禁自动 `git commit` / `git push`**）
- **实施模型**：原生 **`gemini-4-neon-xhigh`**（按 [status.md](../../status.md) 实时编制；保持聚焦精简读写，节省 Gemini 配额）
- **起点基线**：分支 `physics-modeling-and-modernization` @ `HEAD = 699d9d3` + 保留 S01 4 项修复与 S02 全套四步采集重构
- **资产保护红线**：**严禁修改或清空旧 `data/phase10/store/`、`data/phase10/store-s02-clean/` 或 `phase10/agile-audit.md`**；本冲刺全新空库实测写入独立目录 `data/phase10/store-s03-clean/` 与 `data/phase10/runs/s03-cold-clean/`。

---

## 一、根因与目标（Big Picture）

Sprint S01 实证坐实：`paged_attention(backend="fa3")` 是全系统 18 原语中**唯一一个**把 CPU 同步等待混入设备耗时的特例（`fa3_api_envelope`）：
- 图投影侧（[spans.py](../../../../../src/python/prologue/integrations/platforms/ascend/analysis/spans.py#L351-L372)）早就把 `_ZN9SplitFuse7FAInfer*` 拆成了独立的纯 NPU 节点，CPU 准备与同步拷贝留在 Host 侧；
- 但探针侧因 `flash_attn_npu_3.fwd` 内部同步回读设备元数据冲空了 NPU 队列，过去偷懒加了 `fa3_api_envelope` 特例在 API 外层掐 event，把 **16.96 ms/层**（36 层 **610.65 ms**）的 CPU/同步空隙算成了设备核时间（而真实 36 层纯 `SplitFuse::FAInfer` 仅 **~1.3 ms**），导致端到端 TTFT 高估 **+71.9% / +78.2%（+533 / +565 ms）**。

**本冲刺目标**：彻底删除 `fa3_api_envelope` 特例，让 FA3 与其余 14 个设备原语完全一致——仅测量**冷 L2 驱逐后的纯 `_ZN9SplitFuse7FAInfer*` 设备核时长**，并在 910B3 上用 S02 新采集流水线跑通独立全新空库冷启 + 封印预测 + 独立真机对账，量化检验 TTFT/TPOT 端到端精度变化。

---

## 二、Work Packages

### WP-1：彻底删除 `fa3_api_envelope` 特例，统一 `paged_attention` 纯设备核口径
- **检查与清理**：
  - [primitives.py](../../../../../src/python/prologue/integrations/frameworks/sglang/observation/primitives.py#L173-L179)：移除 `"fa3_api_envelope"` 分支（核对 `performance_catalog.json` / `work_features.cpp` 是否统一使用 `"device_event"` 或同步移除 `paged_attention` 多余的 `timing_basis` 分区键并重新生成 `catalog.hpp`，按 §4 四层宪法择最干净无冗余方案）；
  - [primitive_probes.py](../../../../../src/python/prologue/integrations/frameworks/sglang/observation/primitive_probes.py)：删除 `elif timing_basis == "fa3_api_envelope":` 及 `"fa3_api_envelope"` 协议分支；
  - 同步更新 [docs/design/performance.md](../../../../../docs/design/performance.md)（第 32 行）与 `tests/python/test_{host_orchestration,sglang_primitives}.py`。

### WP-2：实现冷 L2 隔离的纯 `SplitFuse::FAInfer` 设备核测量（`primitive_probes.py`）
- **核心机制**：`flash_attn_npu_3.fwd` 内部会同步读设备元数据导致 `queued_single_v2` 前导队列排空，因此为 FA3 探针提供**真正的纯设备核计时路径**：
  - 每次 repeat 依然先执行 **512 MiB `self.sink.copy_(self.eviction)` 冷 L2 驱逐**，再调用 `operation()`；
  - 通过昇腾 NPU 硬件侧纯设备核时间戳（例如 `torch_npu.profiler` 仅开 NPU activity 导出，精确筛选并校验每轮对应唯一 `_ZN9SplitFuse7FAInfer*` kernel 的硬件执行时长，或等效昇腾硬件纯核计时接口；必须先在 910B3 上跑极轻单点冒烟确认无 CPU 空隙、且单层 Prefill/Decode 耗时与 S01 SDK 实测 `~35 µs / ~13 µs` 同量级、多几何点呈合理物理单调性）；
  - 若某几何点确实触发多个 FAInfer 子 kernel（如 split-KV）则按同一次调用内的纯设备核时间之和严格归属，严禁把 CPU 等待空隙算入；若提取数量与 `repeats` 不一致必须诚实 fail-fast 报错。

### WP-3：纯 CPU 门禁与镜像重建
- 在 `prologue-modeling:ubuntu24.04`（`--runtime runc --network none`）跑 C++ 构建/CTest（若改动了 `performance_catalog.json` 须重新生成 `catalog.hpp` 并验证 Release + ASan/UBSan + `clang-format`）；
- `ruff check` + `ruff format --check`；
- Py3.12（modeling）与 Py3.11（`prologue-sglang`）全量 `tests/python/` 单测通过（新增纯核 FA3 提取与校验单测）；
- 按 `./docker/build_inference.sh` 重建 `prologue-sglang:ubuntu22.04` 与 `prologue-control:ubuntu22.04`（如 C++ 有改动同步重编 `data/phase10/build/prologue`）。

### WP-4：910B3 独立空库冷启与端到端精度对账
1. **单点探针先验核验**：先跑极轻 FA3 探针点，验证冷 L2 下 Prefill / Decode 纯设备核耗时（µs 级）物理诚实；
2. **全新空库全自动闭环**：在独立目录 `data/phase10/store-s03-clean/` 与 `data/phase10/runs/s03-cold-clean/` 跑单条 `predict explore --deployment --extrapolation strict`（依托 S02 新流程预计 ~6–9 分钟），验证 `2/2 complete`、0 外推、容器数/加载次数与 S02 持平；
3. **封印预测与端到端精度对比**：
   - 使用 `s03-cold-clean` 最终 release 对 `p10-short-c1` 与 `p10-med-c4` 生成离线纯 CPU 预测与 `PredictionSeal`；
   - 分别与独立 `--latency-only` 910B3 真机参考（复用或补跑 1× 新参考并说明）执行 `verify autonomous --sealed-prediction`；
   - 输出 **S01/S02 vs S03 预测对比表**（TTFT / TPOT / TPS 与 MAPE 变化）以及 **S03 新关键路径分解**（逐项拆出 FA3 纯设备核、FA3 Host/copy、非 FA3 Host、非 FA3 设备、残差），诚实定性剩余误差来源（绝不手调任何系数）；
   - 产出简明实证报告 `docs/windows/2026-12-02_physics_modeling_and_modernization/phase10/sprints/S03-fa3-pure-kernel-report.md`（全程零 `git commit` / `git push`）。
