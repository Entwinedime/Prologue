# Phase 10 Sprint S04：全栈采集开销审计与最小化方案

**日期**：2026-12-04  
**分支与基线**：`physics-modeling-and-modernization` @ `HEAD = 0554b0c`（本地已提交 S01–S03 与 R1/R2 审查收口，未推送）  
**触发背景**：S03 完成后 TTFT 误差已收敛至 `0.45%–3.34%`，但 Decode TPOT 仍为 `8.85%–12.58%`（超 `< 6%` 目标）。910B3 三容器分层消融（`data/phase10/analysis/s04-ablation/`）证明：`--host-timing` 使稳态 Decode `run_batch` 原始膨胀 `+41.9 ms (+48%)`，扣除 `aux`/`obs` 后仍有 **`+15.5 ms (+17.6%)` 不可扣净残余**（约 80–90% 来自 Python 514 hooks/步 + GC 停顿，~4.0 ms 来自 C++ `runtime_timing` / `thread_activity` / `torch_npu.profiler(CPU)`），且 `profiler(CPU)` 引起 Prefill 首步 `+90 ms` 突增。  
**核心目标**：遵循 `AGENTS.md`（零 fudging、架构根治、单源原则），对 Prologue 全部 5 层观测/采集路径做系统性瘦身与正交解耦，将采集扰动压低至工程安全预算以内，并固化防回归门禁，防止后续 Phase 11–13（长流、PP、PD、MoE-EP）再次受观测开销污染。

---

## 一、五项正交工作包（WP-1 ~ WP-5）

### WP-1（L1 核心架构解耦）：分离 NPU 原语标注与 Host 计费作用域 + 零分配热路径 + 窗口禁 GC

1. **架构解耦（先追踪全管线契约再动手）**：
   - 先完整核查 `model.py` → `spans.py` → `observation.py` → `trace.py` → `src/engine/core/graph/{projection,coarsen}.cpp` → `src/engine/adapters/sglang/templates_io.cpp` → `src/engine/core/serving/` → `host_calls.py` → `host_samples.py` 对作用域与 `call.enter`/`call.return` 的结构契约。
   - 将 6 类**纯异步 NPU 算子叶子**（`dense_gemm`、`rmsnorm`、`add_rmsnorm`、`swiglu`、`rope`、`kv_cache_write` —— 无 CPU-NPU 同步边界，占 `run_batch` 内 331/514 = 64.4% hooks）解耦为 **device-only annotation（仅 NPU 原语标注，不切分独立 Host 计费 span）**：
     - Pass A 仍照常在 NPU stream 上标注每个物理原语 span（NPU 15 原语建模精度 0 损失）；
     - Host 控制线程与提交线程不再被这 6 类叶子打碎，其 CPU 启动/入队开销归并至外层模块作用域（`layer` / `attention` / `model_body` / `experts` / `expert_compute`），`Enqueue → Dequeue → Kernel` 的精确提交因果边保持不变；
     - 保留真实模块/通信/同步边界（`run_batch`、`model`、`model_body`、`embedding`、`embedding.local`、`layer`、`attention`、`paged_attention`、`communication`、`sample`、`experts`、`expert_compute` 及调度控制流）。
   - Pass B（`NativeHostSamples` in `timing.py`）完全移除这 6 类叶子的 hook（同步移除 `LogitsProcessor._compute_lm_head` 的 `dense_gemm` hook 与每步 145 次 `torch_npu.get_npu_format()` C++ 查询），将 `run_batch` 内 hook 数量从 **514 降至 ~183（-64%）**。
2. **Pass B 扁平零分配热路径（`timing.py`）**：
   - 将 `NativeHostSamples` 热路径从 6–7 层 Python 封装 + `@contextmanager` 生成器 + 即时 dict 构造，重构为**扁平、无生成器、仅追加紧凑 tuple 的记录器**，在窗口关闭后 `document()` 阶段统一物化 JSON 结构；
   - 将 `enter_ns` 采样提到最外层入口，缓存固定 `site` / `implementation` 字符串与线程 ID（避免每步重复拼接和属性反射）。
3. **采集窗口 GC 隔离（`timing.py` / `local_runners.py` / `observers.py`）**：
   - 所有在线测量窗口（`--host-timing`、`--local-host`、`--performance-timing`、`--latency-only`、`--structural`）进入前执行 `gc.collect()` + `gc.disable()`，退出时 `try/finally` 恢复原 GC 状态，彻底消除稳态测量期 `+6 ms` 循环 GC 尖刺。

### WP-2（L2 C++ 运行时与队列标记探针减负：`src/probes/ascend/`）

1. **消除热路径 `seq_cst` 全内存屏障（`runtime_timing.cpp`）**：
   - 将 `append()` 中的双 `std::memory_order_seq_cst`（每步 ~12,000 次 ARM64 `DMB ISH`）替换为安全的非对称同步协议（如进程初始化注册 `MEMBARRIER_CMD_PRIVATE_EXPEDITED` + 热路径 `relaxed` / compiler fence + `stop()` 阶段统一 `sys_membarrier` quiesce，附内核不支持时的安全 fallback）；
   - 必须通过 `tests/probes/runtime_timing_test` 全量并发压力测试（Release + ASan/UBSan）。
2. **裁剪 `--host-timing` 无效 API 拦截（`native_calls.cpp`）**：
   - `alignment.py` 在 `--host-timing` 中不消费 `aclrtRecordEvent` 与 `aclrtDestroyEvent`（实测 5,920 次 / 占 21.3%）；仅在结构采集（`record_`）拦截这两个事件生命周期 API，`timing` 模式直接透传不采样。
3. **消除动态扩容与冗余取时钟（`runtime_timing.cpp` + `native_calls.cpp`）**：
   - 线程注册时预留合理容量（如 `intervals.reserve(32768)`、`marks.reserve(65536)`），消除测量窗口内 `std::vector` 扩容拷贝；
   - `RuntimeCall` / `DriverCall` 在 `!record_` 模式下复用 `begin_ = before_`（消除背靠背无间隔双 `clock_gettime`）。

### WP-3（L3 OS 调度探针与 `torch_npu.profiler(CPU)` 调优）

1. **`thread_activity.cpp` & `AscendThreadActivity`（`profiling.py`）**：
   - 增大每线程 `perf` ring buffer（如 `page * 256` = 1 MiB）并调高 `wakeup_watermark`（如 `page * 128`），将 `reader_` 线程 `poll()` 超时从 `10 ms` 调至 `100 ms`（避免测量窗口内每 10 ms 唤醒抢占 worker CPU，保证无丢事件 `lost == false`）；
   - 枚举 `/proc/self/task` 时排除可明确识别的观测器内部线程（如 `prologue-clock`），减少无意义的内核 `perf_event` 挂钩。
2. **`dumper.patch` & `AscendHostProfile`（`profiling.py`）**：
   - 首先做一次定向 910B3 快速诊断，定位 **`L2` Prefill `+90 ms` 突增** 的确切根因（验证是否为 `torch_npu.profiler(CPU)` 首步 `DataDumper` 冷启/ring buffer 缺页/同步初始化，或 `OpMark` 首次写入触发），并给出根因级修复（如预热/预分配缓冲/延迟非必要工作）；
   - 优化 `dumper.patch` 热路径：在 `host_timing` 模式下，单次检查原子标志、`DataDumper::Report()` 直接丢弃非 `torch.op_mark` 的 CPU payload，避免无用数据占满缓冲或触发窗口内刷盘。

### WP-4（L4 其余采集通道统一治理，为 Phase 11–13 排雷）

1. **`gloo_timing.cpp`（PP / CPU 通信探针）**：
   - `prologue_gloo_begin_post` 增加无锁 `observing.load(relaxed)` 快速路径；`prologue_gloo_begin_window` 预留 `pending`/`endpoints` 哈希表容量；尽量缩短持锁区间。
2. **`profiling.py` & `timing.py`**：
   - `AscendMarkers.sample_clock()` 缓存 `libascendcl.so` 与 `ctypes` 函数句柄（禁止每次采样重新 `dlopen`/`dlsym`）；
   - `BatchTiming`（`--performance-timing`）改为轻量元组记录、窗口后在 `document()` 中物化 dict。

### WP-5（L5 实证验收与防回归门禁固化）

1. **CPU 隔离门禁全绿（`--runtime runc --network none`）**：
   - `tests/probes/`（Release + ASan/UBSan 全绿，含 `runtime_timing_test` / `native_calls_test` + 新增测试）；
   - `tests/engine/`（Release + ASan/UBSan 5/5 全绿）；
   - `tests/python/`（Py3.12 + Py3.11 全绿，含新增 device-only scope / host pairing / 扁平记录器回归测试）；
   - `clang-format --dry-run --Werror` + `ruff check` + `ruff format --check` + `src/` 内零测试文件。
2. **双镜像重建与一致性校验**：
   - 重建 `prologue-sglang:ubuntu22.04`（含重编 `libprologue_ascend_observer.so` 与重新打 `dumper.patch`）及 `prologue-control:ubuntu22.04`（含同步 `.py` 与 `libprologue_gloo_timing.so`）。
3. **910B3 消融复测（先验证再跑冷启，硬门禁）**：
   - 复用同口径 910B3 消融脚本（`Qwen3-8B TP2, c=4, 64→16`）：
     - `--host-timing` **Raw 膨胀**：从 `+48%` 降至 **`< 10%`**；
     - `--host-timing` **Net 残余偏差**：从 `+15.5 ms (+17.6%)` 降至 **`< 2.5 ms (< 3%)`**；
     - 稳态 Decode 步间无周期性 GC 尖刺（`max - median < 2 ms`）；
     - `L2` Prefill `+90 ms` 突增显著消除。
   - 若某层未达标，立即定位补修，达标后再进入全冷启验证。
4. **910B3 全新空库冷启（`data/phase10/store-s04-clean/`）+ 封板双基准验证**：
   - 单命令 `predict explore --deployment --extrapolation strict` 空库收敛 `2/2 complete`（保持 6 容器 / 8 次加载 / 0 外推 / 0 裸轨迹）；
   - `verify structure` 仍保持 **100% 动作匹配**；
   - `verify autonomous --sealed-prediction` 对 `p10-short-c1` 与 `p10-med-c4`（对照 S03 post-seal `--latency-only` 与新鲜 S04 `--latency-only` 参考）：
     - **P95 TTFT 误差 `< 6%`**；
     - **Decode TPOT 误差 `< 6%`**；
     - **TPS 误差 `< 6%`**。
5. **制度与文档固化**：
   - 同步 `docs/design/development.md`、`docs/design/performance.md`（记录「NPU 原语标注与 Host 计费正交」原则与采集扰动预算）；
   - 产出可复用的采集开销自检诊断入口与详细实证报告 `docs/windows/2026-12-02_physics_modeling_and_modernization/phase10/sprints/S04-observation-overhead-report.md`。

---

## 二、严守边界与红线

- **绝不 fudging**：禁止任何硬编码乘子、补偿系数、对 holdout 调参；一切精度提升必须来自真实的物理观测开销消除。
- **提交红线**：`MANUAL_ONLY` —— 严禁自动 `git commit` 或 `git push`。
- **数据保护**：严禁修改或清空 `data/phase10/store/`、`store-s02-clean/`、`store-s03-clean/` 与 `phase10/agile-audit.md`。
- **隐私红线**：严禁读取、编辑、暂存或提交 `.personal/` 与 `docs/note.md`；测试一律放根 `tests/` 下，严禁留在 `src/` 内。
