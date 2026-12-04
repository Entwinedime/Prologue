# 物理工作特征、成本拟合与增量补采

性能库为模板明确描述的工作计算独立服务时长。执行器按资源、因果依赖与实际完成事件推进时间线，排队和等待由时间线自然产生。一次物理工作由自身服务模型负责，父调用的墙钟不再叠加到子服务上。

## 原语与作用域

[performance_catalog.json](../../src/shared/performance_catalog.json) 是 v2 合同的唯一词表。Python 拟合读取它，CMake 据此生成 C++ 的 `catalog.hpp`。结构化原语描述包含原语、分区与数值驱动轴。一项工作含多个物理步骤时逐步求值，累加溢出作为缺口报告。

| 共享档 | 原语 | 分区依据 |
| --- | --- | --- |
| `hardware_global` | `dense_gemm`、`rmsnorm`、`add_rmsnorm`、`swiglu`、`rope`、`kv_cache_write`、`local_d2d` | 硬件及适用的 dtype、布局、操作形态或缓存状态。跨配置复用。 |
| `topology_link` | `hccl_allreduce`、`hccl_allgather`、`hccl_reducescatter`、`p2p_transfer`、`ep_alltoall`、`host_transfer` | 互连、物理组或主机内存与 NUMA 条件，同分区复用。 |
| `config_private` | `paged_attention`、`moe_grouped_gemm`、`embedding`、`host_interval`、`config_residual` | 物理算子按 `config_id` 细分，残差绑定完整 worker 域、工作定义与区间。 |

原语使用 FLOPs、逻辑读写字节、成员和页几何、专家负载及物理通信操作数。集合通信按各操作的 rank 语义计算字节，EP 路由保留收发和本地行数。单 rank 缺口无法恢复完整 peer 矩阵，补采需另行提交有完整几何的 EP 探针查询。单卡分片适用本地服务采集，真实跨卡测量要求相应物理参与者。

## 模型与适用范围

`cost fit` 对训练样本按分区与坐标池化，保持独立留出数据。纯 Python 标准库实现相对加权非负最小二乘，按坐标分折评估，结合噪声和物理分段选择四种闭式模型。

| 模型 | 服务时长 |
| --- | --- |
| `constant` | 固定启动时间，可附观测坐标范围 |
| `affine` | 启动时间加非负驱动项 |
| `piecewise_affine` | 物理 regime 轴选择分段与对应支持区间 |
| `bounded_curve` | 在观测结点之间分段线性插值 |

`strict` 仅在已测范围给出成本。`controlled` 允许约束下的物理外推，可用 `--max-extrapolation-ratio` 限制外推比，曲线仍受结点界限约束。C++ 的 `ExtrapolationLedger` 记录外推轴、倍率、常数假设与分段过渡。`--topology-context` 为 serving 提供链路及配置路由上下文。拟合检查和 serving 共用引擎适用性判定。

## 独立测量

微探针逐个执行物理原语，以 512 MiB 驱逐工作集构造冷设备缓存。常规设备操作采用 `queued_single_v2`，通过前导队列和设备事件区分提交后的操作时长；FA3 公开 API 会同步读取设备元数据并排空前导队列，因此采用仅采集 NPU 活动的 `device_kernel_profiler` 并在每轮冷 L2 驱逐后由流上硬件范围标记提取纯 `_ZN9SplitFuse7FAInfer*` 设备核时长，不混入任何 CPU 准备或同步空隙。Host 拷贝采用相应 `host_wall` 口径时保留主机可见时长。可分页内存测量使用 `MPOL_BIND` 确认同 NUMA，pinned 内存保留其独立分区。

`capture run --performance-timing` 记录调度器延迟与 NPU-only Level0 设备活动，作为轻量性能证据。结构图与 Host 区间分别由相应采集模式取得，保留时间来源及录制身份。样本的 `primitive_training` 与 `sample_recordings` 供独立验证核对训练来源。

**设备标注与 Host 记账正交解耦**：6 个纯异步 NPU 叶子原语（`dense_gemm`、`rmsnorm`、`add_rmsnorm`、`swiglu`、`rope`、`kv_cache_write`）在 Pass A 中以 `device_only=True` 仅记录设备流边界与原语参数，不生成 `prologue.scope/<id>` Host 作用域，其 CPU 入队与下发开销归属外层模块作用域（`layer`、`attention`、`model_body`、`experts`、`expert_compute`），完整保留 `Enqueue -> Dequeue -> Kernel` 因果边；Pass B（`--host-timing` / `--local-host`）仅在真实模块、同步与通信边界（如 `layer`、`attention`、`paged_attention`、`communication`、`embedding.local` 与调度控制流）打点，不挂钩上述 6 个纯异步叶子，使 Host 记账与设备原语覆盖互不干扰。

**观测开销控制与门禁**：所有实时观测窗口（`--host-timing`、`--local-host`、`--performance-timing`、`--latency-only`、`--structural`）统一启用窗口级 GC 隔离（`gc.collect()` + `gc.disable()`，退出恢复原状态），多卡局部采集在 profiler 启动后以进程组屏障对齐各 rank，消除跨卡启动偏斜。C++ 运行时钩子（`runtime_timing`）与 `libnpu_profiler.so` 队列标记采集在计时模式下均采用基于 `SYS_membarrier(MEMBARRIER_CMD_PRIVATE_EXPEDITED)` 的无锁线程局部缓冲，并跳过 `alignment` 未使用的 `aclrtRecordEvent`/`aclrtDestroyEvent` 计时；OS 线程活动采用 256 页 `perf` 环形缓冲并过滤观测器内部线程。`--host-timing` 观测层需满足稳态解码原始膨胀 `< 10%` 且无窗口内落盘/周期性 GC 尖峰的开销门禁。

## 批量补采与发布

```mermaid
flowchart LR
    S["serve / serve-batch"] --> G["cost-gaps.json"]
    G --> P["按三档合并重复坐标"]
    P --> H["硬件原语"]
    H --> L["链路原语"]
    L --> C["配置原语"]
    C --> R["配置残差"]
    R --> F["合格样本池化重拟合"]
    F --> A["原子发布新 release"]
    A --> S
```

`--collect-gaps` 使用 `--gap-fallback-ns` 占位推进一次控制轨迹。报告覆盖该轨迹实际访问的缺口。改变占位时长可能改变控制轨迹，有缺口时仅生成证据而不发布预测结果。模板缺口优先处理。缺轴、溢出或无法反演的几何保留原因。

补采按硬件、链路、配置原语与残差的顺序归并兼容会话。性能库以内容地址保留原语样本与相对来源引用。已有与新增训练坐标共同重拟合对应分区，完整保留其他模型。库写者锁内构建候选，再原子切换 `current.json`。下一轮使用新发布，仅重算执行依据发生变化的目标。
