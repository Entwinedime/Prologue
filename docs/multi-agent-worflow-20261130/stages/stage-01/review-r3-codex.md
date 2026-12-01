# Stage 1 Step 4R-2 独立终审报告

## 一、Step 4R-2 快速终审结论与门控裁定

**暂缓封板。Stage 1 整体评级 `D`，`Must Fix = 2`，`Should Improve = 1`。** `MF-02`、`MF-08` 已闭环。`MF-05` 仍会把同级作用域的 wire ID 置换误报为内容差异，`MF-07` 仍会在 `docker stop` 提前失败时跳过终止宽限。`SI-02` 的正常回收通过，回收期间再次中断仍会留下进程。此次裁定限于 Round 2 的四项必修和一项改进。 [Round 2 裁决](/home/prologue/docs/multi-agent-worflow-20261130/stages/stage-01/rulings-r2.md:8) · [评级标准](/home/prologue/docs/review-contract.md:243)

## 二、独立确定性实测记录

**制品与卫生。** `HEAD` 为 `f296662384c4bc4ca3b12bb28bf26311c29310a2`。两份 ELF 均为 `0555`、AArch64，`readelf -h -l -d -V` 确认无 `PT_INTERP`、`DT_NEEDED`、动态段或版本依赖。裸机 `--version-json` 均报告 ABI `1`、契约 `2`，build 为 `Linux-aarch64-GNU-13.3.0-Release-9abe7f33acebcd317906f31f0057ca8fe10f9d58cc3241dd0913a6a7086cfe34`。 [v3 制品收据](/home/prologue/docs/multi-agent-worflow-20261130/stages/stage-01/build-receipt.md:10)

| ELF | 字节 | 独立 SHA-256 |
|---|---:|---|
| `prologue` | 5,888,112 | `749178b621f95946f393953e6a3129ecf84b4732cacadce3a69a30cd533d9362` |
| `prologue_local_graphs` | 5,516,176 | `6a891469f2fe7c76ebfe4b5b36bc5c24ac996482f11459c82bf713cfa0a702e6` |

`ctest --show-only=json-v1` 确认 `stage1_codec_digest`、`stage1_graph_trace`、`stage1_native_runner` 各注册一次。授权范围内 `git diff --check` 和 Ruff 通过，`src/`、`example/` 零 `.pyc`、零 `__pycache__`。v3 收据记录零警告离线重编、全量 CTest **1.670 s**、已安装 CLI `self-check` **2.158 s**。 [v3 离线门](/home/prologue/docs/multi-agent-worflow-20261130/stages/stage-01/build-receipt.md:40)

- **`MF-02`。** 真实 `SourceEvidence` 拒绝跨保留端口 `10` 的 `host_repeat`，拒绝跨 span 的无声明 Host 重复，接受无声明的同 span 还原计数 `1` 和具型声明中 `-0.0/+0.0` 的合法重复。Stream 的相同有效释放通过，共享祖先但有效释放不同的重复证据被拒。C++ 源码确认先规范化具型声明，再按字节比较，且 Pass 1 与 Pass 2 的资格分离。 [声明规范化](/home/prologue/src/engine/core/graph/observation.cpp:41) · [C++ 两趟资格](/home/prologue/src/engine/core/graph/projection.cpp:293) · [独立证据校验](/home/prologue/src/python/prologue/verification/core/source.py:219)
- **`MF-05`。** 标准置换夹具包含 scope `1→5`、同级 scope `2↔3`、resource `20/10`、port `100/200` 及数组反序，Python 快照零差异。`NativeInputs.actions()` 独立读入 scope `5` 和外部事件 `100/200`，准确保留 `13/23 ns`。裸机 ELF 接受该图并到达发布步骤，顶层键转换已核对源码，实际 `"5"`、一致的 `LayoutId` 和具名时刻采用 v3 收据。补充反例见第三节。 [外部键](/home/prologue/src/engine/tools/commands.cpp:248) · [Python 消费](/home/prologue/src/python/prologue/verification/structure/execution_inputs.py:36) · [v3 置换实证](/home/prologue/docs/multi-agent-worflow-20261130/stages/stage-01/build-receipt.md:91)
- **`MF-07`。** 注入 attach `125`、core 超时与仍在运行的容器，成功停止时观察到 `ps → stop --time 7 → ps --all → rm --force`，超时分别为 `5/12/5/5 s`。容器已退出的分支跳过 `stop` 和额外刷盘等待。补充注入 `stop` 立即返回 `1`，容器仍在运行，约 `0.9 ms` 后即尝试强制删除。 [停止返回值](/home/prologue/src/python/prologue/host/runtime/docker.py:95) · [预测清理](/home/prologue/src/python/prologue/host/workflow/prediction.py:252)
- **`MF-08`。** 父 `1` 和 `bindings.action=true` 子 `2` 的合法图在裸机 ELF 到达发布。加入无法切分的跨动作 `Control` 后，实际 CLI 返回 `invalid_reference`，指针 `/actions`。Python 消费测试逐项计入两份工作，拒绝错归属的重复绑定，只改运行期 `ActionId` 时布局驻留值一致。最近动作归属与跨动作 `Order` 由组合布局源码和 v3 实证核对。 [多动作槽](/home/prologue/src/engine/core/graph/graph.cpp:341) · [切分诊断](/home/prologue/src/engine/core/templates/entries.cpp:305) · [v3 嵌套实证](/home/prologue/docs/multi-agent-worflow-20261130/stages/stage-01/build-receipt.md:93)
- **`SI-02`。** 真实 fork 夹具中，组长先退出，子进程忽略 TERM。最终 `SIGKILL` 发出时组长仍为 `Z`，约 `0.152 s` 后两个 PID 均消失。调用方取消及无异常信号介入的等待也通过。向回收循环注入会抛出 `KeyboardInterrupt` 的真实信号时，组长仍为 `Z` 且后代存活，经夹具补充清理才消失。另验证组长已被外部等待回收时，最终 `waitpid` 抛出 `ECHILD`。 [非消耗等待](/home/prologue/src/python/prologue/host/runtime/native.py:60) · [组回收循环](/home/prologue/src/python/prologue/host/runtime/native.py:95)

## 三、4+1 外科修补逐项关闭核验表

| 项目 | 状态 | 关闭依据或残余缺陷 |
|---|---|---|
| `MF-02` | **CLOSED** | 保留坐标在合成前快照，内部接缝与首尾端点区别处理。声明缺失、有符号零和有效释放的定向用例通过，Pass 1 未见回归。 [Python 接缝](/home/prologue/src/python/prologue/verification/core/source.py:271) |
| `MF-05` | **OPEN** | 两个同级 scope 的 `role/site/implementation` 相同、端口与工作均为空，分别持有 `parameters.tokens=2`、`3`。互换 `2↔3` 并反转输入数组后，真实 `GraphContents.differences()` 在 `root/0`、`root/1` 报两条伪差异。排序键漏掉快照比较的 `parameters`。C++ 对独立 `state_slots` 有同类缺口，排序键未纳入状态槽声明，摘要却包含以 `scope_slot` 重写的 `owner_scope`。后者由源码推导，未独立读到发布后的摘要。 [Python 排序](/home/prologue/src/python/prologue/verification/core/graph_contents.py:143) · [快照字段](/home/prologue/src/python/prologue/verification/core/graph_contents.py:295) · [C++ 排序](/home/prologue/src/engine/core/graph/graph.cpp:320) · [状态槽原像](/home/prologue/src/engine/core/graph/graph.cpp:475) |
| `MF-07` | **OPEN** | `stop()` 丢弃 `subprocess.run()` 的 `returncode` 并返回 `True`。`PredictionPeers.close()` 随后进入强制删除，即使容器仍在运行且宽限尚未开始。成功停止与已退出分支通过。 [停止实现](/home/prologue/src/python/prologue/host/runtime/docker.py:95) · [强制删除路径](/home/prologue/src/python/prologue/host/workflow/prediction.py:252) |
| `MF-08` | **CLOSED** | 单根切分按最近动作拥有者分配工作，组合布局保留两个拥有者与跨动作关系。覆盖核验、非法重叠诊断及 `ActionId` 独立性均有证据，定向路径未见回归。 [切分](/home/prologue/src/engine/core/templates/entries.cpp:21) · [组合布局](/home/prologue/src/engine/tools/commands.cpp:252) · [覆盖核验](/home/prologue/src/python/prologue/verification/structure/execution_inputs.py:43) |
| `SI-02` | **OPEN** | `WNOWAIT` 已让组长身份保持至最后一次组信号。回收过程缺少中断后的收尾，最终组长 `waitpid` 也无 `ECHILD` 分支。保留非阻塞评级。 [回收实现](/home/prologue/src/python/prologue/host/runtime/native.py:95) |

## 四、放行结论或残余阻塞

**本轮不同意 Stage 1 封板。** `MF-05` 须让同级排序键覆盖各端实际比较或散列的结构字段，并补齐同名、异参数或异状态槽的置换回归。`MF-07` 须识别停止失败，复核容器运行态，防止停止失败后直接强制删除，并保留有界清理。两项复测闭环后再签发 Stage 1 裁决。

本轮只读完成，仓库业务源码零写入，NPU 用量为 `0`。当前只读挂载阻止正向 CLI 制品发布，Docker socket 拒绝访问。完整离线重建、计时及正向 ELF 输出采用 v3 收据。
