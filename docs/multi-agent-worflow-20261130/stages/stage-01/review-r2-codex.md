# Stage 1 Step 4R · 二轮聚焦复审报告

## 一、二轮聚焦复审结论与门控裁定

**暂缓封板。`Must Fix = 4`，整体评级 D（脆弱）。** 九项原门控中，`MF-01`、`MF-03`、`MF-04`、`MF-06`、`MF-09` 已关闭。`MF-02`、`MF-05`、`MF-07`、`MF-08` 已有实质修复，但仍存在可定位的残余缺陷。粗化证据可放过无工作声明的重复计价，显式作用域 ID 在两端的解释仍不一致，容器 attach 退出后可跳过终止宽限，嵌套候选动作在父布局中仍丢失归属。双静态 ELF 的便携性已独立核验通过。[返工裁决](/home/prologue/docs/multi-agent-worflow-20261130/stages/stage-01/rulings-r1.md:8) · [评级标准](/home/prologue/docs/review-contract.md:243)

| 处置 | 数量 | 项目 |
|---|---:|---|
| Must Fix | 4 | MF-02、MF-05、MF-07、MF-08 |
| Should Improve | 1 | SI-02 的数值 PGID 生命周期仍有缺口 |
| Nice to Have | 0 | NH-01 已吸纳 |
| Leave Alone | 3 | LA-01 至 LA-03 的基础机制继续保留 |

## 二、独立确定性实测核验记录

### 制品、构建与卫生

- `HEAD` 为 `f296662384c4bc4ca3b12bb28bf26311c29310a2`。排除禁读路径后的 `git diff --check` 通过，`docs/windows`、`data` 无已跟踪差异。`src/`、`example/` 下 `.pyc` 和 `__pycache__` 为零，`/root/.local/bin/ruff check --no-cache src example` 通过。
- 在 openEuler 22.03 LTS、AArch64、glibc 2.34 上独立执行 `stat`、`sha256sum`、`LC_ALL=C readelf -h -l -d -V` 和两份 ELF 的裸机 `--version-json`。两者均为 `0555`，无 `PT_INTERP`、`DT_NEEDED`、动态段或动态版本表。ABI `1`、契约 `2`。重算 109 个 CMake 输入得到后缀 `456a2c5f79e03829ae48d6ac640c8f1b320c6c049f1ae369ece50aad48312584`，与两份 ELF 一致。[制品收据](/home/prologue/docs/multi-agent-worflow-20261130/stages/stage-01/build-receipt.md:10) · [指纹与发布规则](/home/prologue/src/engine/CMakeLists.txt:89)

| ELF | 字节 | 独立 SHA-256 |
|---|---:|---|
| `prologue` | 5,890,272 | `57b51bc11466d2fab6d250b89c50f56016188612a0ea49744b0538979ad79c0f` |
| `prologue_local_graphs` | 5,514,496 | `1652f3ad92ed9cedbb83a7097d4369374ffc0f563e5f1c41e5a2895599ae950a` |

- AST 检查解析 226 个 Python 模块，114 个可达模块的顶层导入图无环。实际导入 `common`、`host`、`verification` 的 110 个模块，Torch、SGLang 和设备 SDK 阻断器记录为零尝试、零加载。
- `ctest --show-only=json-v1` 实测 `stage1_codec_digest`、`stage1_graph_trace`、`stage1_native_runner` 各注册一次。另以重复注册输入验证 `self-check` 正确报错。51 条 C++ 编译命令均带 C++23 和五项警告参数，`service_model.cpp` 有 `-ffp-contract=off`，vendor C 保持原选项。离线全量 CTest `1.476 s`、已安装 CLI 自检 `2.081 s` 和裸机 CPU UDS 完整烟测来自 v2 收据。本轮 Docker socket 访问受限，暂存挂载只读，宿主机运行动态 codec helper 缺 `GLIBCXX_3.4.29/31/32`。[自检](/home/prologue/src/python/prologue/host/cli/self_check.py:11) · [离线门收据](/home/prologue/docs/multi-agent-worflow-20261130/stages/stage-01/build-receipt.md:36) · [裸机收据](/home/prologue/docs/multi-agent-worflow-20261130/stages/stage-01/build-receipt.md:82)

### 针对九项门控的实测

| 项目 | 本轮独立结果 |
|---|---|
| MF-01 | 在内存编译 `quoted()` 源码片段，仅适配宿主 GCC 10 缺少的 `Result` 接口。42 个向量通过，包括全部 31 个非 NUL 控制字符、引号、反斜杠、字面 `\u000E`、合法多字节 UTF-8、NUL、坏 UTF-8。比较字符串及对象键值的规范字节和模板域摘要。另用实际 ELF 验证拒绝键和值中的 NUL、非法 UTF-8。[编码器](/home/prologue/src/engine/core/contracts/json.cpp:88) |
| MF-02 | 真实 `SourceEvidence` 拒绝半截、重叠、不同形状及无提交证明的 Stream 重复。它仍接受两个无 `work_point` 的完整 Host span 合成的重复项，也接受保留 `protected` 端口事件却让合并工作跨过该事件的旁表。后者验证的是 Python 独立证据入口。[证据验证](/home/prologue/src/python/prologue/verification/core/source.py:211) |
| MF-03 | 只改 `repeat_count`。默认省略与显式 `1` 的内容／因果差异数为 `0/0`，改为 `2` 或 `3` 均为 `1/1`。[内容签名](/home/prologue/src/python/prologue/verification/core/graph_contents.py:344) · [因果签名](/home/prologue/src/python/prologue/verification/engine.py:392) |
| MF-04 | 裸机 `execute` 的 `INT64_MAX−1+1+1`、`replay` 的 `INT64_MAX−1+2`、`INT64_MIN / -1` 和 `% -1`、`TensorCopy` 的 `INT64_MAX×4` 均退出 `1`、报 `overflow`，指针分别落在 `/event_time_ns`、`/work/delay_ns`、`/expression/divisor` 和 `/copy/operand_bytes`。除零和模零报 `invalid_value`。所有失败用例的输出路径均不存在。[加乘](/home/prologue/src/engine/core/contracts/checked_duration.hpp:10) · [除法](/home/prologue/src/engine/core/contracts/expression.cpp:53) |
| MF-05 | 稀疏事件 ID `10/11` 的裸机 `execute` 到达发布，Python 快照成功。把作用域 ID `1→5` 并更新引用后，C++ 仍到达发布，Python `snapshot(5, …)` 抛 `IndexError`。只反转 `scopes` 数组、保留所有 ID 与引用，快照出现 3 条差异。[作用域索引](/home/prologue/src/python/prologue/verification/core/actions.py:9) |
| MF-06 | 裸机硬拒 `/work/parts`、`/parts_ns`。`points=[]` 中未引用的 `0`、`-1`、`true`、`false`、`1.0`、`1.5` 全拒，无输出。缺省计数、`"ready"` 及可选 `boundaries` 走到发布。[图工作解码](/home/prologue/src/engine/core/graph/graph.cpp:117) · [全量定义验证](/home/prologue/src/engine/core/performance/work_costs.cpp:17) |
| MF-07 | 对实际 `PredictionPeers.close()` 注入 attach 已退出、同名容器仍存在的确定性模拟，观察到有界 `docker ps` 后直接 `docker rm --force`，没有 `docker stop`。[清理实现](/home/prologue/src/python/prologue/host/workflow/prediction.py:252) |
| MF-08 | 裸机 `project` 对缺状态声明和只读槽写入均报 `invalid_reference`，定位 `/scopes/state_slots`。独立授权同名槽的正例及含嵌套、独立标记候选动作的 `action-layouts` 均到达发布。后者的归属结果根据生产代码逐步追踪。[状态校验](/home/prologue/src/engine/core/graph/graph.cpp:625) · [布局入口](/home/prologue/src/engine/tools/commands.cpp:215) |
| MF-09 | Python 拒绝 `{}`、空字符串 `kind`、数值 `kind`、数组和 `null`，`{"kind":"capture"}` 成功。独立使用标准库生成七字段规范字节，重算 Release 正向 `67b7ff7a…4152ae` 和 L903 错域 `bf4a0f93…e96fec`，真实 `validate_release` 拒绝后者。C++ 分支与双端套件源码均已核对。[C++ 域](/home/prologue/src/engine/core/contracts/json.cpp:317) · [Python 域](/home/prologue/src/python/prologue/common/io.py:195) · [对拍](/home/prologue/src/engine/tests/stage1.py:121) |

## 三、`MF-01..MF-09` 与 `BR-01..BR-06` 逐项关闭核验表

| 门控 | 状态 | 关闭依据或剩余条件 |
|---|---|---|
| MF-01 | **CLOSED** | 规范转义固定小写，键值共用，写端 UTF-8 检查覆盖非法前导、代理和超范围字节。独立片段对拍通过，完整 helper 对拍有收据。[writer](/home/prologue/src/engine/core/contracts/json.cpp:88) · [回归](/home/prologue/src/engine/tests/stage1.py:178) |
| MF-02 | **PARTIAL** | 两趟切片与整 span 检查有效。Host 缺工作声明仍可合并，Python 证据仍可放过跨保护点的重复。C++ 与 Python 对 `attributes` 中的有符号零采用不同等价关系。[合并资格](/home/prologue/src/engine/core/graph/projection.cpp:298) · [证据](/home/prologue/src/python/prologue/verification/core/source.py:239) |
| MF-03 | **CLOSED** | `repeat_count` 已贯通内容与位置，独立 `1/2/3` 结果正确。[动作边界](/home/prologue/src/python/prologue/verification/core/action_order.py:50) · [位置签名](/home/prologue/src/python/prologue/verification/engine.py:405) |
| MF-04 | **CLOSED** | 受检算术在工作点产生有位置的诊断。主 CLI、local helper 和 batch 保留诊断，裸机负例通过。[算术](/home/prologue/src/engine/core/contracts/checked_duration.hpp:10) · [local helper](/home/prologue/src/engine/tools/local_graphs.cpp:125) · [batch](/home/prologue/src/engine/tools/serving.cpp:181) |
| MF-05 | **PARTIAL** | 已验证稀疏事件读取，源码将事件绑定及 host tail 转回外部 ID。具名端口置换有端到端回归和收据。作用域数组仍按位置读取，C++ 子作用域排序又在事件语义排序之前受 scope ID 影响。[绑定](/home/prologue/src/engine/tools/commands.cpp:220) · [回归](/home/prologue/src/engine/tests/stage1.py:375) · [作用域排序](/home/prologue/src/engine/core/graph/graph.cpp:245) |
| MF-06 | **CLOSED** | 工作、模板、给定时间与 `cost-points` 定义解码已收口。未引用定义和旧字段裸机负例通过，合法时间输入到达发布。[模板](/home/prologue/src/engine/core/templates/library.cpp:174) · [模板验证](/home/prologue/src/engine/core/templates/validation.cpp:188) · [timing](/home/prologue/src/engine/tools/commands.cpp:126) |
| MF-07 | **PARTIAL** | 启动、软截止和宽限已分离，正常 core 非零退出会等待 control，`ps`、`rm` 均有超时。清理路径仍以 attach 客户端存活代替容器存活，见后文。[启动与清理](/home/prologue/src/python/prologue/host/runtime/docker.py:19) · [预测等待](/home/prologue/src/python/prologue/host/workflow/prediction.py:222) |
| MF-08 | **PARTIAL** | 状态自授权已去除，状态访问与独立声明逐项核验，运行 `ActionId` 仍在结构摘要之外。嵌套候选动作进入父切面后仍被统一编码为槽 `0`。[授权](/home/prologue/src/engine/core/graph/graph.cpp:625) · [动作表](/home/prologue/src/engine/core/graph/graph.cpp:446) |
| MF-09 | **CLOSED** | 双端要求非空字符串 `kind`，L903 以独立散列构造，保留捕获失配、额外字段和事后回边负例。[C++ 校验](/home/prologue/src/engine/core/contracts/json.cpp:322) · [负向量](/home/prologue/src/engine/tests/stage1.py:129) |
| BR-01 | **PARTIAL** | 保留 Stage 5 签名演进边界。完成 Host 完整工作声明、C++/Python 等价规则及独立保护切点验证。现有 F04 使用不同的提交坐标，仍需独立的共享祖先、不同有效释放用例。[边界裁决](/home/prologue/docs/multi-agent-worflow-20261130/stages/stage-01/rulings-r1.md:10) · [F04 测试](/home/prologue/src/engine/tests/stage1.py:582) |
| BR-02 | **PARTIAL** | 独立槽声明的负例关闭。单根提取还需要证明单一候选动作，或在线保留切面内各动作的真实归属。[边界裁决](/home/prologue/docs/multi-agent-worflow-20261130/stages/stage-01/rulings-r1.md:16) · [候选入口](/home/prologue/src/engine/adapters/sglang/templates.cpp:255) |
| BR-03 | **CLOSED** | Manifest 双端收口与 Release 错域拒绝均有对应验证。[边界裁决](/home/prologue/docs/multi-agent-worflow-20261130/stages/stage-01/rulings-r1.md:20) |
| BR-04 | **CLOSED** | 白名单、删除死方法、真实退休负例落实。`binding.ranges` 形状保留，C++ 保持写端职责。[读取器](/home/prologue/src/python/prologue/verification/engine.py:75) · [退休负例](/home/prologue/src/engine/tests/stage1.py:319) |
| BR-05 | **PARTIAL** | 收据按工具定位，实际 SHA 与完整 `version` 已独立对上。attach 退出时仍可能提前强制清理，本机 PGID 处置仍有 SI-02。[收据](/home/prologue/src/python/prologue/host/runtime/native.py:116) · [容器退出](/home/prologue/src/python/prologue/host/runtime/docker.py:55) |
| BR-06 | **CLOSED** | 逐头审计、vendor C 原选项、确定性 glob、双阶段链接发布、离线入口和 legacy 借用负测符合裁决。非 root 增量失败注入由收据证明，产物身份与规则本轮独立核对。[逐头审计](/home/prologue/src/engine/tests/header_audit.cmake:11) · [非 root 收据](/home/prologue/docs/multi-agent-worflow-20261130/stages/stage-01/build-receipt.md:63) |

## 四、`SI-01..SI-08`、`NH-01`、`LA-01..LA-03` 吸纳与防回归核验

| 项目 | 状态与证据 |
|---|---|
| SI-01 | **CLOSED**。用同一真实收据和 `binary=None` 初始化两工具，各自裸机探针与收据完整版本相等，给错误 build 预期均拒绝。README 已明确可信发布者及运行位点边界。[路径与 SHA](/home/prologue/src/python/prologue/host/runtime/native.py:116) · [版本](/home/prologue/src/python/prologue/host/runtime/native.py:191) · [信任边界](/home/prologue/README.md:34) |
| SI-02 | **PARTIAL**。亲测组长已退出、同组后代仍存活，生产回收函数在 `0.151 s` 回收后代。`run()` 和版本探针仍可能先 `wait()`，再按数值 PGID 发信号。仅修改回收循环无法保持编号所有权，未实测 PID 重用。[回收](/home/prologue/src/python/prologue/host/runtime/native.py:70) · [调用顺序](/home/prologue/src/python/prologue/host/runtime/native.py:173) |
| SI-03 | **CLOSED**。亲测未知 `kind` 和定义后退休的原 ID 均拒绝，旧 `ContextValues.declare` 已删除。[白名单](/home/prologue/src/python/prologue/verification/engine.py:83) · [真实退休](/home/prologue/src/engine/tests/stage1.py:319) |
| SI-04 | **CLOSED**。现有审计制品含 14 个单头 `-fsyntax-only -H` 段，未发现 nlohmann、warning 或 error。CMake 对实际匹配的各公开头独立执行。[审计实现](/home/prologue/src/engine/tests/header_audit.cmake:11) |
| SI-05 | **CLOSED**。F05 断言原生 order `10` 的准确跨动作提交边与两侧工作。UDS 夹具用原始 order 构造独立时序预期。[F05](/home/prologue/src/engine/tests/stage1.py:631) · [原始事实收据](/home/prologue/docs/multi-agent-worflow-20261130/stages/stage-01/build-receipt.md:96) |
| SI-06 | **CLOSED**。README 提供可执行的离线源入口，重复登记实测拒绝。Dockerfile 已加 SciPy/SymPy。收据区分了使用旧缓存镜像跑标准库门，以及在独立离线环境核验可选依赖。[README](/home/prologue/README.md:23) · [注册门](/home/prologue/src/python/prologue/host/cli/self_check.py:11) · [镜像边界](/home/prologue/docs/multi-agent-worflow-20261130/stages/stage-01/build-receipt.md:49) |
| SI-07 | **CLOSED**。同卷槽优先、`EXDEV` 复制、读回身份验证和清理由源码及同批测试覆盖。本轮只读环境无法创建槽。[槽](/home/prologue/src/python/prologue/host/runtime/native.py:141) · [回归](/home/prologue/src/engine/tests/stage1.py:1008) |
| SI-08 | **CLOSED**。独立核对 UID 65534 的两份 `0555` 制品与主制品 SHA 一致，Ninja 规则从 `engine-linked` 先复制为 `.new`、设模式、再 rename。失败时旧 inode 和 SHA 保全、成功增量重链由收据记录。[发布](/home/prologue/src/engine/CMakeLists.txt:105) · [增量实证](/home/prologue/docs/multi-agent-worflow-20261130/stages/stage-01/build-receipt.md:63) |
| NH-01 | **CLOSED**。`JsonValue(const nlohmann::json&&)` 已删除，负编译结果记录为 `use of deleted function`。[构造器](/home/prologue/src/engine/core/legacy/json_io.hpp:24) · [负编译收据](/home/prologue/docs/multi-agent-worflow-20261130/stages/stage-01/build-receipt.md:136) |
| LA-01 | **保留**。最低 CMake 3.20，glob 保证字典序并固定附加顺序，本轮独立重算 build 指纹一致。[构建输入](/home/prologue/src/engine/CMakeLists.txt:89) |
| LA-02 | **保留**。双静态制品、既有借用边界与 SHA 架构维持。控制字符修复未改动数值规范化分支。[数值编码](/home/prologue/src/engine/core/contracts/json.cpp:131) · [净室目标](/home/prologue/src/engine/CMakeLists.txt:11) |
| LA-03 | **保留**。四向可达、已认证保护边界和计价单乘机制可继续使用。生产粗化资格与独立验证的缺口已计入 MF-02。[可达性](/home/prologue/src/engine/core/graph/reachability.cpp:10) · [单乘](/home/prologue/src/engine/core/serving/service_times.cpp:37) |

## 五、残余或新发现问题清单

1. **MF-02 · Host 缺证仍重复，旁表验证仍可跨切点。** `left.work_point == right.work_point && (host || …)` 让两个空声明通过。现有 `host-repeat` 测试明确把这条路径当成正例。独立 verifier 的 `host or points != {"null"}` 同样放过，本轮实测接受。另一个实测反例在 `0/10/20` 保留 `10` 的具名保护端口，旁表仍声称一项工作从 `0` 重复执行到 `20`，验证通过。最小修复是对跨 span 重复要求完整、同质的声明，并由 Python 检查每项重复工作的内部是否穿过保护端口、等待、状态或非冗余边。两端还应统一有符号零的类型比较语义，避免 C++ 对 `attributes.offset=-0.0/+0.0` 判相等、Python 判不等。[生产资格](/home/prologue/src/engine/core/graph/projection.cpp:305) · [Python 证据](/home/prologue/src/python/prologue/verification/core/source.py:239) · [现有无声明正例](/home/prologue/src/engine/tests/stage1.py:547) · [C++ 值相等](/home/prologue/src/engine/core/contracts/json.hpp:125)
2. **MF-05 · 事件 ID 修复尚未覆盖作用域与资源。** Python `ActionScopes` 以 `enumerate` 建作用域子表，`GraphContents.resource()` 仍直接用引用当下标。本轮实测作用域 `1→5` 后 C++ 接受而 Python 崩溃，作用域数组反转也改变结构读数。C++ 的事件语义键先使用按 scope ID 派生的 `scope_slot`，两个有不同 `site` 的同级子作用域互换 ID 仍会交换布局声明位置。最小修复是在双方入口统一外部身份映射，再基于语义及父子关系构造布局槽；补上作用域、资源和嵌套层的置换回归。[Python 索引](/home/prologue/src/python/prologue/verification/core/actions.py:9) · [资源读取](/home/prologue/src/python/prologue/verification/core/graph_contents.py:136) · [C++ 原始排序](/home/prologue/src/engine/core/graph/wire_ids.hpp:38) · [布局槽](/home/prologue/src/engine/core/graph/graph.cpp:245)
3. **MF-07 · attach 客户端提前退出会跳过容器宽限。** `finish_container()` 只在本地进程尚存活时调用 `stop()`，预测外层随后执行 `rm --force`。故障模拟令 attach 返回 `125` 而容器仍存在，真实清理代码只发出 `ps` 和 `rm --force`。最小修复是按已拥有容器的真实状态决定终止流程，让存活容器获得完整 `5 s` 加刷盘，在有界停止之后才强制删除。覆盖 attach 提前退出及 core 超时的双重故障。[退出判断](/home/prologue/src/python/prologue/host/runtime/docker.py:55) · [强制删除](/home/prologue/src/python/prologue/host/runtime/docker.py:94) · [预测退出](/home/prologue/src/python/prologue/host/workflow/prediction.py:252)
4. **MF-08 · 单根提取仍可包含多个独立候选动作。** 以正常 `action-layouts` 入口输入父动作与子作用域 `bindings.action=true` 的合法图，实际 ELF 到达发布。适配器把两者都登记为入口，`EntryExtraction` 把所有后代纳入父切面，`action_layout()` 却仅输出一个动作槽并将所有行归为 `0`。收据中“每次提取一个根”的证据不足以证明切面内只有一个候选动作。须显式切分独立候选动作并保留跨动作关系，或在线建立各行的实际归属；继续保留 `LayoutId` 排除运行身份。[候选识别](/home/prologue/src/engine/adapters/sglang/templates.cpp:255) · [子树提取](/home/prologue/src/engine/core/templates/entries.cpp:23) · [归属字段](/home/prologue/src/engine/core/graph/graph.cpp:370) · [动作表](/home/prologue/src/engine/core/graph/graph.cpp:446)

本轮保持只读，未读取两份同行复审报告，NPU 用量为 `0`。完整离线 CTest、非 root 故障重链及裸机 UDS 成功发布沿用 v2 收据；四项阻塞均有独立实测或可追踪的生产路径证据。
