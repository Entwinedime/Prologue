# Phase 10 · Sprint S02 敏捷冲刺计划：四步正交采集工作流重构与稳定性加固

- **冲刺编号**：`S02`（`AGILE` 模式；**严禁自动 `git commit` / `git push`**）
- **实施模型**：原生 **`gemini-4-neon-xhigh`**（按 [status.md](../../status.md) 实时编制；注：Gemini 池余 19% 配额，实施务必聚焦直达、避免冗余返工）
- **起点基线**：分支 `physics-modeling-and-modernization` @ `HEAD = 699d9d3` + 保留既有 4 项 Class 1 未提交修复 + 三镜像（`sglang f98fd92b54ad` / `control 2207a6b90650` / `modeling 714f7f2cf777`）
- **资产保护红线**：**严禁清空或修改旧 `data/phase10/store/`**（留作 S01 历史对照与后续 S03 快速对比）；本冲刺冷启动实测全部写入全新独立目录 `data/phase10/store-s02-clean/` 与 `data/phase10/runs/s02-cold-clean/`。

---

## 一、目标与范围边界（Big Picture）

彻底消除 Sprint `S01` 实测暴露的采集僵化与效率黑洞（`01 + 01b` 合计 **49 容器 / 130 次 8B 模型重载 / 79.0 分钟**），落地一套符合第一性原理的**四步正交采集闭环**并根治两项底层阻塞：

```text
Step 1（新配置冷启建档）──▶ 统一 Batched SchedulerRunner 成对双跑（Pass A 结构批 + Pass B 轻量 Host 批）
                            1 次加载跑完确定性微生命周期（c=1 → flush_cache → c=4 [+ 配置触发的 chunk/prefix]）
                            现场配对并原子发布：worker binding + 常规模板 + c=1/c=4 Host 耗时 + 纯残差 config_residual
  │
  ▼
Step 2（无卡全局扫缺） ──▶ 纯 CPU 模拟 + --collect-gaps，输出透明缺口账本（2A 物理原语 / 2B 罕见分支或超范围批宽）
  │
  ▼
Step 3（按需并轨补缺） ──▶ 3A：物理原语微探针（0 模型加载，批量快测）
                       └── 3B（仅 2B 非空时）：同配置缺口打包进 1 对 Batched SchedulerRunner（Pass A+B）一次补齐
  │
  ▼
Step 4（发布复验）     ──▶ 池化重拟合 → .library.lock 原子发布 → 纯 CPU 复跑验证 0 缺口与缓存命中
```

**本冲刺明确不做（保持敏捷聚焦、单变量隔离）**：
- **不改 FA3 `fa3_api_envelope` 物理口径**（留作紧接着的 Sprint `S03`，单变量验证 TTFT 误差收敛）；
- 不动 Phase 1–9 历史目录，不触碰 `.personal/` 与 `docs/note.md`，不执行 `git commit` / `git push`。

---

## 二、六个 Work Packages（精确代码锚点与契约）

### WP-1：彻底删除 `calibration_cuts` 暗箱扩张
- **核心改动**：
  - [local_recipes.py](../../../../../src/python/prologue/integrations/frameworks/sglang/acquisition/local_recipes.py)：整块删除 `LocalSchedulerBatch.calibration_cuts()`、`calibration_products()` 以及 `cut()` / `qualify()` 中的 `calibration` 分支；
  - [local_runners.py](../../../../../src/python/prologue/integrations/frameworks/sglang/observation/local_runners.py)、[entry.py](../../../../../src/python/prologue/integrations/frameworks/sglang/observation/entry.py)、[evidence.py](../../../../../src/python/prologue/integrations/frameworks/sglang/acquisition/evidence.py)：删除 `WorkerProbes.calibration()`、`entry.py` 的 `calibration` 入口分发与 `WorkerCapture` 的 `cut` 下潜逻辑；
  - 同步清理 `tests/python/` 中针对旧 `calibration_cuts` 的过时用例。
- **验收标准**：`src/` 与 `tests/` 中 0 处 `calibration_cuts` / `WorkerProbes.calibration` 残留。

### WP-2：统一 `Batched SchedulerRunner`（单次加载跑多 Episode / 多 Cut + 确定性 A/B 成对）
- **核心改动**（[local_runners.py](../../../../../src/python/prologue/integrations/frameworks/sglang/observation/local_runners.py)、[entry.py](../../../../../src/python/prologue/integrations/frameworks/sglang/observation/entry.py)、[timing.py](../../../../../src/python/prologue/integrations/frameworks/sglang/observation/timing.py)、[native_calls.cpp](../../../../../src/probes/ascend/native_calls.cpp)）：
  - **全量挂钩与多 Cut 循环**：支持在一次 `SchedulerRunner` 模型加载中同时挂载 Model + Scheduler 钩子（`full` 模式），并接受 `batches: list[dict]` 列表——每个 cut/episode 独立子目录 `cuts/{name}/`，cut 之间在观测窗口外调用 `scheduler.flush_cache(empty_cache=False)` 复位 KV 与 slot 池并校验空闲容量完全恢复；
  - **新增确定性同步 `episode` 切面**：给定一组微请求，在 `SchedulerRunner` 进程内同步循环执行 `process_input_requests → get_next_batch_to_run → run_batch → process_batch_result` 直至 `scheduler.is_fully_idle()`，完整自然走完 `query` / `selection` / `run_batch` / `result` / `filter_batch` / `pages.free`（含 `released_pages`），100% 屏蔽墙钟到达竞态（无论 Pass A 开 Profiler 慢 10× 与否，A/B 轨迹严格同构）；
  - **跨 Cut 探针状态洁净**：核验 `native_calls.cpp` 早期 `SQ` 分配记录与多 cut 目录切换不丢生命周期日志；核验 `SchedulerBatchObservation`（每 cut 独立重置 `scopes`/`tensors`/`scoped_profile`）与 `SchedulerBatchHostTiming`（每 cut 独立重置 `scopes`/`auxiliary_intervals`/`AscendHostProfile`）跨 cut 零串扰；
  - **成对批执行**：`WorkerProbes.pair` 对整批 `batches` 顺序执行 **Pass A（结构批，1 次加载）→ Pass B（轻量 Host 批，1 次加载）**，天然兼容 `TP1/TP2/TP4` 与 `--local-shards`（`staged=True`）。

### WP-3：四步正交采集编排与干净 `config_residual` 过滤
- **Step 1 冷启建档**（[local_recipes.py](../../../../../src/python/prologue/integrations/frameworks/sglang/acquisition/local_recipes.py)、[replenishment.py](../../../../../src/python/prologue/host/acquisition/replenishment.py)、[host/cli.py](../../../../../src/python/prologue/host/cli.py)）：
  - 新增配置驱动的极轻合成校准微流构造器（严禁依赖目标/留出负载）：默认 2 个确定性 Episode——`c=1`（64 prompt → 4 decode，覆盖 `m=1, released_pages=5`）与 `c=4`（64 prompt → 4 decode，覆盖 `m=4, released_pages=20`）；若配置启用 `prefill_chunk_tokens > 0` 自动追加 1 条超块微请求，若启用 `prefix_cache` 自动追加 1 对同前缀微请求；
  - `Replenishment.advance()` 检测到目标配置在当前 release 中尚无 `worker_binding`（空库新配置）时，**自动执行 Step 1 成对建档**（1 对 `Batched SchedulerRunner`：Pass A + Pass B），当场完成结构与 Host 逐 cut 配对，一次性原子发布 `workers/binding.json` + 全套常规模板 + `c=1/c=4` Host 耗时表 + 纯残差 `config_residual`（raw 轨迹不入 `store/`）；
  - 在 `host/cli.py` 提供显式 `library bootstrap` 命令，方便敏捷开发时独立建档预热。
- **Step 3B 同配置成批补采**：
  - 将 `LocalSchedulerBatch` / `PairedHostService` / `LocalHostWork` 收敛为**按 `(config, deployment)` 聚合成批的成对补采规则**：当 Step 2 `--collect-gaps` 报出罕见控制流分支（如 `merge`/驱逐）或 `strict` 下未覆盖批宽的 Host/模板缺口时，同配置全部缺口打成 1 批交给 1 对 `Batched SchedulerRunner`（Pass A + Pass B）一次补齐并现场配对发布，彻底消除 `q=1` 单切面容器爆炸与跨轮查找旧 `structure_session` 失败退化。
- **干净 `config_residual` 过滤**（[evidence.py](../../../../../src/python/prologue/integrations/frameworks/sglang/acquisition/evidence.py)）：
  - `CostSamples.local_samples` 过滤掉已声明 15 种标准物理原语（带 `primitives` / `steps`）的设备区间，仅保留真正无标准原语覆盖的配置私有设备残差，使 `samples/device.json` 与拟合表零冗余。

### WP-4：分布式初始化加固（`NativeRendezvous` 统一 + 90 秒看门狗自动抓栈）
- **核心改动**（[local_runners.py](../../../../../src/python/prologue/integrations/frameworks/sglang/observation/local_runners.py)、[native_session.py](../../../../../src/python/prologue/integrations/frameworks/sglang/observation/native_session.py)）：
  - `SchedulerRunner.run()`（`world > 1` 且非 `staged`）统一复用 `NativeRendezvous`（占坑且经回环校验的 `TCPStore` + `MASTER_ADDR`/`MASTER_PORT`/`SGLANG_DISTRIBUTED_INIT_METHOD_OVERRIDE=env://`），替代原先裸调 `PortArgs.init_new(args)` 的无保护随机端口分配；
  - 为分布式初始化阶段增加 **90 秒看门狗**：子进程启动 `_init_runtime` 并在初始化完成后置位就绪信号；若 90 秒未完成初始化，父进程立刻触发全部子进程输出 `faulthandler` Python 线程栈、读取 `/proc/<pid>/stack` 与本地 TCP/ZMQ 监听/连接快照写入 `output/init-hang-diagnostic.log`，随后终止子进程快速报错退出，杜绝 600 秒黑盒死等。

### WP-5：根治 `collect-gaps` 页释放尾部 `serving stalled` 引擎缺陷
- **根因定位与修复**（[session.cpp](../../../../../src/engine/core/serving/session.cpp#L97) 及相关控制/时间线所有者）：
  - 以既有现场 `data/phase10/runs/01b-explore-incremental/targets/0/attempts/1/` 为线索，先在纯 CPU 隔离容器（`prologue-modeling:ubuntu24.04`，`--runtime runc --network none`）建立最小确定性复现；
  - 沿 `session.cpp:97` 逆向追踪为什么在 `--collect-gaps` + `--gap-fallback-ns` 下会在最终页释放附近出现“既无 runnable event、又无 future control boundary、但 `control_.done() && timeline_.done()` 不成立”的停滞；
  - 在唯一所有者处根治（严禁加局部 fallback 掩盖），并在 `tests/engine/` 补充回归单测。

### WP-6：无卡门禁 + 910B3 全新空库端到端验收
1. **纯 CPU 隔离门禁（`--runtime runc --network none`）**：
   - C++23 Release + ASan/UBSan 构建 & 全部 CTest 通过（含 WP-5 新增回归）+ `clang-format` 校验；
   - `ruff check` + `ruff format --check`（Py3.11 基线）+ `tests/python/` 全量单测（含 WP-1/2/3/4 新增单测，在 Py3.12 与 Py3.11 两环境均绿）；
   - 按规范重建受影响镜像（`./docker/build_inference.sh` 串行建 `prologue-sglang` + `prologue-control`；C++ 改动需重编 `prologue` Release 二进制与更新 `prologue-modeling` 如受影响）。
2. **910B3 真机全新空库实测（独立目录 `data/phase10/store-s02-clean/` & `runs/s02-cold-clean/`）**：
   - 使用与 S01 相同的 `Qwen3-8B TP2` 配置与 `p10-short-c1` + `p10-med-c4` 负载，从**完全空库**单条 `predict explore --deployment` 命令跑通；
   - **量化核验指标（对比 S01 基线：49 容器 / 130 次 8B 重载 / 79.0 分钟）**：
     - 一次自动收敛达成 **`2/2 complete`**（0 手动绕过、0 `serving stalled`、0 `calibration`）；
     - 实测总原生容器数 **≤ 8**、8B 模型加载次数 **≤ 10**（降幅 >90%）、总冷启原生耗时 **≤ 12 分钟**；
     - 同库二次复跑（新输出目录）确认 **0 新增原生采集、0 发布增量**；
     - 在 `p10-short-c1` 既有结构参考上 `verify structure` 保持 **724/724 动作 100% 匹配**；
     - 与 S01 预测输出交叉比对（因未改 FA3，预期 TTFT/TPOT 处于同一量级且偏差合理，验证重构零语义回归）；
   - 产出冲刺报告 `docs/windows/2026-12-02_physics_modeling_and_modernization/phase10/sprints/S02-acquisition-workflow-report.md` 并更新 [status.md](../../status.md)。

---

## 三、交付纪律与风险提示
- 严格遵循 [AGENTS.md](../../../../../AGENTS.md) 与 [swarm-workflow.md](../../swarm-workflow.md) §4 四层宪法（单所有者、深模块、零历史兼容壳、零兄弟猜忌防御、测试一律放根 `tests/`、保持清晰段落空行）；
- 若实施中遇到意外的 Class 2 物理或接口边界分歧，立即暂停汇报用户，严禁自行降标；
- 全程 **`MANUAL_ONLY`**：严禁执行 `git commit` 或 `git push`。
