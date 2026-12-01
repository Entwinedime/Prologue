# Stage 1 Step 4R-3 独立终审报告

## 一、Step 4R-3 快速终审结论与门控裁定

**暂缓封板。整体评级 `D`，`Must Fix = 1`，`Should Improve = 1`。** `MF-07` 已闭环。`MF-05` 的参数置换和 C++ 状态槽回归通过，但合法图只换号仍可触发 Python 张量归属伪差异。`SI-02` 已解决宽限循环中断时的进程泄漏，外部回收组长后仍可能超出清理时限。本轮裁定限于 Step 3R-3。 [Round 3 裁决](/home/prologue/docs/multi-agent-worflow-20261130/stages/stage-01/rulings-r3.md:8) · [评级标准](/home/prologue/docs/review-contract.md:243)

## 二、独立确定性实测记录

两份 ELF 均为 `0555` AArch64 `EXEC`。`LC_ALL=C readelf -h -l -d -V` 确认无 `PT_INTERP`、`DT_NEEDED`、动态段或动态版本依赖。裸机 `--version-json` 均报告 ABI `1`、契约 `2`，构建标识为 `Linux-aarch64-GNU-13.3.0-Release-24db018cdcb81e51707ad3526c7f61a7428ceaf6a355e31179624a343614c6a3`。 [v4 制品收据](/home/prologue/docs/multi-agent-worflow-20261130/stages/stage-01/build-receipt.md:10)

| ELF | 字节 | 独立 SHA-256 |
|---|---:|---|
| `prologue` | 5,954,704 | `ae784b338a0bdf23695c1a4506f8ce47b62c28b394ef7df353e17e94eeefbc11` |
| `prologue_local_graphs` | 5,516,984 | `80585a9954f03f8ae1c4f281ab912c56c6e1de967493776de91b3d401a44b213` |

`HEAD` 为 `f296662384c4bc4ca3b12bb28bf26311c29310a2`。`ctest --show-only=json-v1` 确认 `stage1_codec_digest`、`stage1_graph_trace`、`stage1_native_runner` 各注册一次。授权范围内 `git diff --check` 和 Ruff 通过，`src/`、`example/` 零 `.pyc`、零 `__pycache__`。v4 收据记录零警告离线重编、CTest **1.775 s**、已安装 CLI `self-check` **2.273 s**。 [v4 离线验收](/home/prologue/docs/multi-agent-worflow-20261130/stages/stage-01/build-receipt.md:40)

- **`MF-05`。** 同 `site` 的 `parameters.tokens=2/3` 夹具在 `2↔3` 和数组反序后零差异，资源别名夹具也通过。C++ 源码确认排序键去除 `state_slots.owner_scope`，并将每条状态访问的起止语义锚点成对纳入。现有回归断言同时核对置换前后的 `LayoutId`、完整原像和外部事件绑定，并确认真正改变访问配对会改变摘要。 [C++ 排序键](/home/prologue/src/engine/core/graph/graph.cpp:320) · [回归断言](/home/prologue/src/engine/tests/stage1.py:611) · [v4 裸机实证](/home/prologue/docs/multi-agent-worflow-20261130/stages/stage-01/build-receipt.md:83)
- **`MF-07`。** 注入 attach `125` 和 core 超时。停止结果 `1→0` 恰好重试一次，两次均为 `stop --time 7`、超时 `12 s`，移除时容器已停止。`1→1` 抛出含容器名和 stderr 的 `RuntimeError`，外层 `finally` 仍以 `5 s` 超时执行 `rm --force`。已退出容器跳过停止和额外等待，首次失败后自然退出也跳过重试。 [停止与重试](/home/prologue/src/python/prologue/host/runtime/docker.py:95) · [外层清理](/home/prologue/src/python/prologue/host/workflow/prediction.py:252)
- **`SI-02`。** 真实 fork 测试中，组长先退、后代忽略 TERM，于 **0.152 s** 回收。宽限循环内收到第二次 `KeyboardInterrupt` 时，于 **0.041 s** 回收并传播中断。两次发出最终 `SIGKILL` 时组长均仍为 `Z`，随后两个 PID 均消失。外部先回收组长触发真实 `ECHILD`，未发出任何组信号。后代在 `0.35 s` 退出的变体中，清理于 **0.351 s** 返回，超过配置的 `0.15 s` 宽限。 [进程组清理](/home/prologue/src/python/prologue/host/runtime/native.py:95)

## 三、逐项关闭核验表

| 项目 | 状态 | 关闭依据或残余缺陷 |
|---|---|---|
| `MF-05` | **OPEN** | 两个同 `site` 的子作用域拥有相同局部内容，各有一项工作。父 `output:result` 的 `tensor.writer` 和 `tensor.allocation` 指向其中一个子作用域。同步互换 scope ID `2↔3`、更新引用并反转数组后，两个字段均从 `root/0` 误报为 `root/1`。两份输入均被真实 ELF 接受到发布步骤。`paths()` 记录资源、存储、通道的引用锚点，`owner()` 只读取目标标签。父端口的入向所有者引用未参与目标子作用域的排序，因此同级键仍可能打平。 [同级排序](/home/prologue/src/python/prologue/verification/core/graph_contents.py:143) · [所有者标签](/home/prologue/src/python/prologue/verification/core/graph_contents.py:312) · [张量引用](/home/prologue/src/python/prologue/verification/core/graph_contents.py:351) |
| `MF-07` | **CLOSED** | 非零分支重查运行态、最多重试一次，持续失败外显。外层清理、已退出分支和命令超时均通过定向验证。 [实现](/home/prologue/src/python/prologue/host/runtime/docker.py:95) · [回归](/home/prologue/src/engine/tests/stage1.py:1366) |
| `SI-02` | **OPEN，非阻塞** | `WNOWAIT`、中断收尾和失去组长身份后零组信号均通过。`ECHILD` 后的 `waitpid(-pgid, 0)` 仍无截止时间，实测返回时间由仍存活的后代决定。 [阻塞等待](/home/prologue/src/python/prologue/host/runtime/native.py:110) |

## 四、放行结论或残余阻塞

**本轮不同意封板。** `MF-05` 需要将引用方的语义位置、具名端口以及 `writer` 或 `allocation` 引用类型纳入目标作用域的同级排序，并用上述换号反例验证两份快照相同。`SI-02` 保留为非阻塞改进，后续可验证失去组长身份时的回收时限。

本轮只读完成，仓库业务源码零写入，NPU 用量为 `0`。完整离线运行、正向 CLI 落盘和裸机烟测采用 v4 收据，独立实测覆盖上述 Python、故障注入、真实 fork 与 ELF 核验。
