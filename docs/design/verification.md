# 独立验证、结构对照与预测评分

两条验证主线各自使用目标完整物理拓扑的独立原生记录。模板生产、成本拟合与留出参考以原生录制身份隔离。证据、训练资格、完成状态和评分分别进入报告。

| 入口 | 参考 | 时间依据 | 输出 |
| --- | --- | --- | --- |
| `verify structure` | 详细原生采集与独立延迟参考 | 经核对的实测执行条件 | `actions.json` 与在线流程的 `result.json` |
| `verify structure --compare-only` | 详细原生采集、粗图及已有执行明细 | 既有明细的执行依据 | `actions.json` |
| `verify autonomous` | `capture run --latency-only` 的参考 | 独立发布的 v2 成本模型 | 指标、训练隔离、外推与结论组成的 `result.json` |
| `verify autonomous --sealed-prediction` | 同上与封印的独立预测 | 封印指定结果的执行依据 | 同上 |

## 执行结构验证

在线入口按照详细记录生产粗图，核对目标提交与参考，再生成受控执行输入和预测 trace。每个阶段的文件保留对应来源。`--compare-only` 直接消费 `--capture`、`--graphs`、`--execution`，可离线重用已完成的执行。

```mermaid
flowchart LR
    A["详细采集与粗图"] --> B["NativeCase"]
    B --> C["时钟可行化与受控条件"]
    C --> D["模板与原生控制驱动执行"]
    D --> E["执行明细"]
    B --> F["动作与边界因果对照"]
    E --> F
```

[`NativeCase`](../../src/python/prologue/verification/case.py) 按角色读取动作、提交、设备时钟以及跨 worker 协议证据。按来源动作语义、请求位置与局部依赖建立可比较身份，批次序号和节点编号仅在各自图内使用。合法的中断或缺口限定已验证前缀。

[`realize_clocks()`](../../src/python/prologue/verification/causal.py) 使用纯标准库在时钟校准包络内寻找可行时刻。两遍拓扑钳位以 $O(V+E)$ 传播边界，返回满足约束的取值以及证据仍允许的误差范围。矛盾的约束保留为缺失资格。

[`extract_execution_inputs()`](../../src/python/prologue/verification/inputs.py) 通过引擎 `action-layouts` 对齐工作身份、模板端口和观测边界，输出实测工作区间及协议/读回的条件。`compare_boundary_order()` 比较边界的最小传递投影，允许图内合法并行、同刻事件与不同内部编号。因果对照消费原始来源和执行记录，不用时间戳猜测未观测依赖。

## 自主预测闭环评分

在线模式使用冻结模板与 v2 `costs.json`，可传 `--extrapolation`、`--max-extrapolation-ratio` 和 `--topology-context`。参考核对同一模型、部署、请求、提交次序和输出长度，要求独立轻量记录且未加载特化。预测在启动前检查模板和成本两份录制来源。模板绑定的录制、残差 `sample_recordings` 和物理原语 `primitive_training[*].provenance.native_recording` 均参与隔离判断。

离线模式由 [`PredictionSeal`](../../src/python/prologue/verification/autonomous.py) 使用 SHA-256 固定输入、部署、release 身份、全部发布文件和独立预测结果。评分读取已有结果前验证封印。训练记录缺失会降低参考资格，重复使用参考录制会明确报告。

TTFT 取请求提交至首 token 发布。TPOT 取首末发布差除以 token 间隔数，单 token 无 TPOT。报告含每请求差异、TTFT/TPOT MAPE、吞吐与 P95 TTFT 差异及外推摘要。缺口、无参考资格和不可评分各自保留状态。
