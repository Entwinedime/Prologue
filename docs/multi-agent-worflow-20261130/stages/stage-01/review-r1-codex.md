# Stage 1 Step 4 · Round 1 独立盲审

## 一、审查摘要与门控初判

**暂缓放行，整体评级 D。** 本轮归并 **9 项 Must Fix、3 项 Should Improve、1 项 Nice to Have、2 项 Leave Alone**。双静态 ELF 的宿主机兼容性已实测。门控短板集中在粗化的工作点与释放证明、布局的状态权限来源、显式 ID 的跨端语义，以及 Runner 的制品固定和超时清理。C++ CLI 与 Python 实测还确认了旧字段被静默接受、若干溢出被归类为 `invalid_value` 等契约缺口。[Stage 1 spec](/home/prologue/docs/multi-agent-worflow-20261130/stages/stage-01/spec.md:39) · [审查标尺](/home/prologue/docs/review-contract.md:243)

| 维度 | 初判 | 依据 |
|---|---|---|
| D1 目标 | 成立 | 固定制品、因果语义和单一线协议均有明确验收面。 |
| D2 能力 | 未闭合 | 图、布局、证据、trace 的接收范围仍有分歧。 |
| D3 原理 | 部分成立 | 拓扑投影和独立旁表方向成立。粗化资格不足以证明计价与有效释放守恒。 |
| D4 架构 | 部分成立 | 净室 target 隔离成立。布局生产端把访问者同时当成了权限声明者。 |
| D5 正确性 | 阻断 | 有显式 ID、封闭 schema、算术诊断和摘要预映像反例。 |
| D6 实现 | 部分成立 | 新 codec 的所有权和时长单乘清晰。若干生产边界仍使用宽松字段读取。 |
| D7 非功能性 | 阻断 | 双静态 ELF 通过宿主机核验。本机测试进程组已回收，剩余容器的父截止未覆盖完整宽限。 |
| D8 可演进性 | 部分成立 | 旧容器模型入口已清除。读端对稠密下标、布局槽和旧字段的隐式约定仍需收口。 |
| D9 验证 | 部分达到 L6 | 摘要有独立预言机，图和布局有真实往返测试。部分断言无法区分合规实现与本轮发现的错误实现。 |

## 二、独立确定性实测与构建核验记录

| 检查 | 本轮亲测结果 |
|---|---|
| Git 与卫生 | `HEAD` 为 `f296662384c4bc4ca3b12bb28bf26311c29310a2`。工作树与暂存区的 `diff --check` 均通过。`docs/windows`、`data` 无已跟踪差异。代码、配置和设计文档范围有 132 个已跟踪改动文件及 21 个未跟踪路径。`src/`、`example/` 下 `.pyc` 和 `__pycache__` 均为零。 |
| CMake 和头文件 | 核对了 `prologue_contracts PRIVATE yyjson`、`prologue_graph → prologue_contracts`、`service_model.cpp` 的 `-ffp-contract=off` 和 51 条 C++23 编译命令的五项警告选项。生产构建无 OpenSSL 链接。现存头文件审计制品覆盖 14 个净室头，未见 nlohmann 或警告。逐头独立编译及 vendored C target 的选项见 RC-10。 |
| 双 ELF | 在 openEuler 22.03 LTS、AArch64、glibc 2.34 上亲跑 `LC_ALL=C readelf -h -l -d -V`。两份均为 ELF64 AArch64，`PT_INTERP`、`DT_NEEDED` 和动态版本信息均为零。两份裸机 `--version-json` 均成功，报告 ABI `1`、契约 `2`。按当前工作树重算 109 个 CMake 输入的摘要，得到与两份 ELF 一致的构建后缀 `3e6a45fd66a65d00de3bda3e89a5ee88cbf1e3e890d65680047cb41e23bfb0f0`。 |
| 裸机命令 | 有效输入的 `project --evidence`、`action-layouts`、`execute` 和 `prologue_local_graphs actions\|expand` 均到达输出暂存边界。只读挂载使发布失败。`expand` 已走到库加载和输出初始化，实际展开循环及 CPU `AF_UNIX serve` 完整烟测本轮未复跑。 |
| Python | `/root/.local/bin/ruff check --no-cache src example` 通过。AST 可达顶层导入图包含 114 个模块且无环。阻断 Torch、SGLang 及设备 SDK 导入后，所选 110 个 `common`、`host`、`verification` 模块均实际导入成功。 |
| CTest | `ctest --show-only=json-v1` 实测三个指定名称各注册一次。现存 `LastTest.log` 的三项均为通过，分别为 `1.08 / 1.17 / 1.32 s`。收据记录的 `self-check` 墙钟为 `1.874 s`。本轮宿主机没有注册中的 `/workspace/prologue`，Docker socket 访问受限，暂存挂载只读，动态测试 helper 所需的 `GLIBCXX` 高于宿主机版本。完整套件与预算使用历史证据。 |

两份 ELF 的实测 SHA-256 分别为 `8adf2f9ae3f858e59f8eb92f88444f1ebe960baa265fc36a2a0626b1afab0c79` 和 `bc2b7c91909a6fde8ee94fb6ae7cc3d87bd73c169787a9c239cb687c6b3f3d38`，与收据一致。[CMake](/home/prologue/src/engine/CMakeLists.txt:62) · [构建收据](/home/prologue/docs/multi-agent-worflow-20261130/stages/stage-01/build-receipt.md:296) · [现有 CTest 日志](/home/prologue/build/clean-stage1/Testing/Temporary/LastTest.log)

**边界实测**

- C++ Release CLI 与 Python 都拒绝 `{"a":1,"\u0061":2}`、键和值内的 NUL、i64 两侧越界、`1e309`、`1e-999`、NaN、Infinity、前导零、孤 surrogate、非法 UTF-8，以及字节、深度和节点超限。`0.0`、`-0.0`、`0e-999`、`-0e-999` 和 `9007199254740993` 均通过 C++ 词法与数值解析，随后按 `project` 对象 schema 拒绝标量。Python 独立核对了后者的精确整数值及负零线表示。五组模板黄金向量和 637 字节 Release 向量通过 Python 核对。`±2^63`、`1e-4`、`1e-5`、`1e15`、`1e16`、`1e20`、`5e-324`、`DBL_MAX` 及控制字符的 Python 规范字节与手写期望一致。[C++ codec](/home/prologue/src/engine/core/contracts/json.cpp:254) · [Python codec](/home/prologue/src/python/prologue/common/io.py:100) · [黄金向量](/home/prologue/docs/multi-agent-worflow-20261130/global-blueprint.md:640)
- `execute` 拒绝 `repeat_count` 为 `0`、`-1`、`true` 或 `1.0`。混入 `parts`、`parts_ns` 的图与时间文档走到发布。将合法图的事件 ID 从 `0/1` 改为 `10/11` 后，C++ `execute` 接受更新后的边界引用，Python `GraphContents.boundary_event` 在真实读取路径抛出 `IndexError`。[C++ 图读取](/home/prologue/src/engine/core/graph/graph.cpp:107) · [Python 边界读取](/home/prologue/src/python/prologue/verification/core/graph_contents.py:235)
- Python `TraceReader` 正确读取跨两代的合法流，并拒绝已经使用后退休的引用、未定义引用、裸整数、重定义、ID 复用、无 `end` 和重复 `end`。本机生产 Runner 的版本探针和构造入口分别拒绝二进制身份错配及 SHA 错配。用同一生产回收函数运行无文件夹具，两组忽略 TERM 的父子进程分别在 `0.151 s` 和 `5.001 s` 后以 SIGKILL 收束，子孙均已回收。[TraceReader](/home/prologue/src/python/prologue/verification/engine.py:51) · [进程组回收](/home/prologue/src/python/prologue/host/runtime/native.py:61)

**测试源码完整性**

| 套件 | 断言审计 |
|---|---|
| `stage1_codec_digest` | 蓝图固定字节与摘要、`hashlib` SHA，以及 `Fraction` 舍入区间预言机相互独立。两个借用编译负测要求真实的 deleted-function 诊断，并先做正向编译。`MANIFEST` 负向样例把缺 `kind` 的预映像成功求哈希作为正常行为。当前宿主机未重跑 C++ helper 的规范字节对拍。 |
| `stage1_graph_trace` | 固定时长、`15 ns`、`121 ns`、受检乘法溢出及真实 Unix socket 往返具备独立断言。异点测试同时改变 scope，交换数组测试保持 ID 不变，单链改号只检查完成时刻。布局越权样例在生产之后手改，无法发现生产器自授权限。现有退休负例引用从未定义的 ID，本轮另测了实际退休引用。 |
| `stage1_native_runner` | 源码执行真实命令、双 ELF 审计、哈希及版本拒绝、FD 探针、短宽限回收和 batch 往返。当前环境只能重跑其中的 ELF、版本及不需要创建运行位点的生产函数；完整 pin、发布和套件预算仍依赖收据。 |

[摘要断言](/home/prologue/src/engine/tests/stage1.py:95) · [拓扑与退休断言](/home/prologue/src/engine/tests/stage1.py:246) · [UDS 与权限断言](/home/prologue/src/engine/tests/stage1.py:515) · [Runner 断言](/home/prologue/src/engine/tests/stage1.py:617)

## 三、根因归并问题清单

### Must Fix

**RC-01 · 粗化缺少完整工作点和有效释放证明。** **源码确定。** 同 scope、同串行 lane 的两段相邻设备工作，只要首段有提交边，次段没有提交边或提交源相同，就可能被合并。两个不同 span 可直接变成 `repeat_count=2`，而 span 结构无法表达两者的完整 `WorkPoint`。同一提交锚点也不足以证明命令接受或 wait 快照等效。Python 证据检查能复核区间和所记录的提交边，却没有独立字段验证这两个合并前提。异价原语可能因此只查一次单价并乘二。最小修复是仅在具型工作点及释放证书均可复核时合并，缺证则保留原子节点。同步收紧 Timeline 对连续接受命令的判定，增加同 scope 异点与同锚点异有效释放的断言。[NativeSpan 读取](/home/prologue/src/engine/core/graph/observation.cpp:73) · [粗化判定](/home/prologue/src/engine/core/graph/projection.cpp:255) · [Timeline](/home/prologue/src/engine/core/serving/execution/timeline.cpp:159) · [独立证据读取](/home/prologue/src/python/prologue/verification/core/source.py:205)

**RC-02 · `ActionLayout` 生产器从访问反推权限，并把归属压成一个槽。** **源码确定。** 一个仅具有效 pool 和有效区间的写访问即可让生产端合成带 `write` 权限的声明。接收端只能检查这个合成表是否自洽。图布局行的 `owner_action_slot` 全为 `0`，`actions` 行缺 `action_id`，CLI 外层 `action_id` 无法恢复嵌套动作归属。最小修复是读取声明者提供的槽类型、别名和权限，校验访问及所有归属引用。在线布局应能解析到具名动作表，结构摘要仍依据稳定结构字段。增加从正常布局生产入口开始的无声明写和只读槽写入负测。[布局生产](/home/prologue/src/engine/core/graph/graph.cpp:318) · [状态槽构造](/home/prologue/src/engine/core/graph/graph.cpp:359) · [外层动作 ID](/home/prologue/src/engine/tools/commands.cpp:230) · [接收验证](/home/prologue/src/engine/core/serving/execution_inputs.cpp:36)

**RC-03 · 不透明 ID 仍参与结构排序，C++ 与 Python 对稠密度的要求不同。** **实测加源码推导。** `10/11` 事件 ID 的反例如上。另有两个同 lane、互不可达、绑定不同具名端口的事件，交换 opaque ID 会改变拓扑队列的平局顺序，继而交换布局槽。CLI 的 `event_bindings` 还从内部 `origins` 直接输出下标。最小修复是在读取边界统一建立显式 ID 到内部索引的映射，发往源图的绑定保留原 ID；布局中的平局由语义锚点决定。用同一次回归同时置换声明数组、稀疏重编号并断言 `LayoutId`、端口对应和给定时刻。[WireIds](/home/prologue/src/engine/core/graph/wire_ids.hpp:15) · [拓扑队列](/home/prologue/src/engine/core/graph/dependency_order.hpp:39) · [布局事件槽](/home/prologue/src/engine/core/graph/graph.cpp:302) · [外部事件绑定](/home/prologue/src/engine/tools/commands.cpp:214)

**RC-04 · 原子工作 schema 只检查已读取字段。** **实测。** 合法 v2 工件夹带 `parts`，给定时间夹带 `parts_ns` 时仍走到发布。`cost-points` 在 `points=[]` 时也接受定义中的 `repeat_count=0`，引用该定义后才拒绝。根因是字段投影与按需检查代替了完整的 schema 解码。最小修复是在 graph、template 和 `cost-points` 读入各工作声明时验证允许字段及正整数计数，并封闭 `execute` 的时间字段表。测试分别覆盖混合代际与未引用定义。[图工作解码](/home/prologue/src/engine/core/graph/graph.cpp:111) · [给定时间](/home/prologue/src/engine/tools/commands.cpp:126) · [模板读取](/home/prologue/src/engine/core/templates/library.cpp:171) · [cost-points](/home/prologue/src/engine/core/performance/work_costs.cpp:255)

**RC-05 · Runner 的同 inode 固定仍依赖可变文件的权限约定。** **源码确定。** 同盘硬链接、只读 mode 和共享 `flock` 可以保留路径身份，无法给文件内容提供强制不可变保证。收据里的 `version` 也未与探针实际返回逐字段核对，`build` 目前只需非空。最小修复是让验证、探针与执行共同使用一个对写方强制不可写的受控制品，有收据时完整比较二进制名、ABI、契约和 build 指纹。保留同盘、`EXDEV`、异常清理与零继承 FD 检查。[Runner 固定](/home/prologue/src/python/prologue/host/runtime/native.py:103) · [探针及启动](/home/prologue/src/python/prologue/host/runtime/native.py:149) · [收据版本字段](/home/prologue/docs/multi-agent-worflow-20261130/stages/stage-01/build-receipt.md:135)

**RC-06 · 剩余容器的父截止从错误的时间点起算。** **源码推导。** 父端在启动前计算时长，容器内 `timeout` 在启动后起计。启动若耗时 `0.3 s`，固定多给的 `0.1 s` 已不足以覆盖完整 5 秒。预测中 core 超时时会跳过 control 等待，随后强制清理。`docker ps` 和 `docker rm --force` 本身也无截止。最小修复是让父端以实际发出 TERM 的时点管理统一宽限，控制容器获得完整终止窗口，再按有界截止强制回收。CPU 测试覆盖慢启动、core 先退出和清理命令失响应。[capture](/home/prologue/src/python/prologue/host/acquisition/capture.py:102) · [production](/home/prologue/src/python/prologue/host/acquisition/production.py:134) · [prediction](/home/prologue/src/python/prologue/host/workflow/prediction.py:210) · [Docker 清理](/home/prologue/src/python/prologue/host/runtime/docker.py:18)

**RC-07 · Trace 的严格退休协议只在 Python 实际消费端闭合。** **实测加源码确定。** Python 在规定槽位拒绝失效引用并要求唯一 `end`，但 `unregistered` 记录仍可进入合法终止的流。C++ Writer 会先为整条记录准备代际，再发引用；现有 C++ 输入校验处理的是独立的 `context_values` 数组，无法提供规范要求的双端退休流拒绝语义。最小修复是封闭 Stage 1 trace 记录类型，为有效入口补齐同一状态机的双端负向向量。若 C++ 始终只生产 trace，需由仲裁明确将双端要求落实为生产端协议约束和消费端拒绝规则。[C++ Writer](/home/prologue/src/engine/tools/execution_trace.cpp:50) · [执行输入](/home/prologue/src/engine/core/serving/execution_inputs.cpp:71) · [Python Reader](/home/prologue/src/python/prologue/verification/engine.py:63) · [双端要求](/home/prologue/docs/multi-agent-worflow-20261130/stages/stage-01/spec.md:46)

**RC-08 · 受检算术的溢出诊断跨入口失真。** **实测。** `INT64_MIN / -1`、相应的 `%` 保护分支、复制操作数 `INT64_MAX * 4`、`replay` 的 `INT64_MAX + 1 ns` 均返回 `invalid_value`。表达式 `add(INT64_MAX, 1)` 则正确返回 `overflow`。根因是部分保护仍抛通用异常，经 CLI 兜底归类。最小修复是复用受检 i64 原语，以 `DiagnosticError(overflow)` 贯通时间、形状及字节运算，明确区分除零。负测应断言诊断码与字段位置。[表达式](/home/prologue/src/engine/core/contracts/expression.cpp:43) · [TensorCopy 字节数](/home/prologue/src/engine/core/graph/types.cpp:124) · [Timeline](/home/prologue/src/engine/core/serving/execution/timeline.cpp:39) · [CLI 兜底](/home/prologue/src/engine/tools/main.cpp:22)

**RC-09 · Manifest 域缺少必需的 `kind` 校验。** **Python 实测，C++ 源码确定。** `content_id(DigestDomain.MANIFEST, {})` 产生合法形状的摘要。C++ 同样只特判 Release。现有测试还直接用不含 `kind` 的 Release 正文做 Manifest 域输入。最小修复是两端在 Manifest 域检查声明的 `kind`，域分离向量使用合法正文，另加缺 `kind` 负例。Stage 6 的完整 Release 制品发布仍由其阶段接手。[封板规则](/home/prologue/docs/multi-agent-worflow-20261130/global-blueprint.md:638) · [C++ 域入口](/home/prologue/src/engine/core/contracts/json.cpp:287) · [Python 域入口](/home/prologue/src/python/prologue/common/io.py:195) · [现有向量](/home/prologue/src/engine/tests/stage1.py:105)

### Should Improve

**RC-10 · 头文件自包含检查覆盖不足。** **制品与源码确认。** 聚合 PCH 中前一个头可以补齐后一个头的缺失 include。五项警告参数覆盖第一方目标及测试 helper，vendored `yyjson` C target 在循环之外。逐头各做一次独立编译并检查 include 树，对 vendored C 的警告门控给出与目标范围一致的配置。[头文件审计](/home/prologue/src/engine/tests/header_audit.cmake:1) · [编译选项](/home/prologue/src/engine/CMakeLists.txt:3)

**RC-11 · 往返夹具有真实传输，独立断言止于部分路径。** **测试源码确认。** CPU UDS 夹具调用真实 `layout_conditions`，但事件及工作位置从 C++ 布局读取，clock 由夹具桩提供。`F05` 只检查工作数量和某条提交边是否存在。最小补强是从原始事实独立写出端口、边和预期时刻，通过 `NativeInputs` 的完整生产入口往返。把实际同 scope 异点、分支重编号和已退休 ID 放入固定向量。[F05 与置换夹具](/home/prologue/src/engine/tests/stage1.py:363) · [执行输入夹具](/home/prologue/src/engine/tests/stage1.py:515)

**RC-12 · 空工具链环境无法直接执行 README 的 `self-check`。** **源码及收据确认。** 镜像提供 Python 和 CMake，`prologue-cli` 来自项目安装。收据另造了 wrapper。`self-check` 将 CTest 名称转成集合，只验证缺项，当前注册实测唯一。最小修复是让 README 使用一个随项目提供、可在无网挂载中运行的入口，并逐名验证一次注册。`scipy`、`sympy` extras 已声明。[README](/home/prologue/README.md:14) · [工具链镜像](/home/prologue/docker/images/modeling/Dockerfile:30) · [入口与 extras](/home/prologue/pyproject.toml:11) · [self-check](/home/prologue/src/python/prologue/host/cli/self_check.py:10)

### Nice to Have

**RC-13 · 顺手封闭 legacy `JsonValue` 的临时对象借用。** **API 源码确认。** `JsonValue(const nlohmann::json&)` 能把临时 JSON 的地址保存进视图。所查活跃调用均在 owner 生存期内使用，因此风险在后续调用。最小修复是删除构造器的右值重载，并沿用现有编译负测形式。[legacy JsonValue](/home/prologue/src/engine/core/legacy/json_io.hpp:24)

### Leave Alone

**RC-14 · 保留净室 codec、`JsonDocument` 所有权和 SHA 核心。** **源码加实测。** `JsonDocument` 由单一 owner 管理，两个右值借用入口均删除。已核查的 `commands` 和 `local_graphs` 调用持有 owner。SHA 累加前检查位长度，按字节组成大端字，长度 `55/56/63/64/65` 有独立向量。保留 wire 与 canonical 双投影以及现有 RAII，收口 RC-08、RC-09 的边界即可。[JsonDocument](/home/prologue/src/engine/core/contracts/json.hpp:140) · [SHA](/home/prologue/src/engine/core/contracts/sha256.cpp:54) · [黄金与编译负测](/home/prologue/src/engine/tests/stage1.py:147)

**RC-15 · 保留四向可达、非提交切点和时长单乘的骨架。** **源码加现有测试。** 可达性遍历所有可见起点和终点，以完整 DAG 拒环。端口、wait、rendezvous、KV/Slot 访问、`State` 等非提交边保护切点，附加切点只能增加；`Order` 间隙保留为边。模型、`cost-points` 与标量给定时长分别乘一次，`execute` 整项时长及 trace 直接消费聚合值。修复合并资格与布局坐标即可复用这些机制。[四向可达](/home/prologue/src/engine/core/graph/reachability.cpp:10) · [模板组合](/home/prologue/src/engine/core/templates/interface.cpp:32) · [ProtectedCuts](/home/prologue/src/engine/core/graph/projection.cpp:238) · [单乘入口](/home/prologue/src/engine/core/serving/service_times.cpp:37)

## 四、C++ ↔ Python 跨语言契约、构建与删旧闭包核查表

| 包 | 契约与调用链 | 判定 |
|---|---|---|
| A | 严格文档／JSONL、`StructuredValue`、UTF-8 唯一键、普通 wire 保留 float 和负零、Canonical Digest v2 单独投影。 | 解析边界两端实测一致。`±2^63` 转换区间和 SHA padding 源码成立。C++ 直接规范字节对拍仍待容器复验。 |
| A | 逐处追踪 `content_id`，包括模板正文与两端 shard 校验、布局摘要、work 键、采样、缓存、构建步骤和示例 benchmark。 | 活跃配对域一致。文件、ELF 和构建指纹的 raw SHA 属于字节摘要。Manifest 形状未闭合，见 RC-09。 |
| A | C++ 和 Python 写一次发布。 | 核对了独占暂存、读回校验、文件 `fsync`、`link`、`EEXIST` 处 `O_NOFOLLOW`、普通文件和逐字节比较、父目录 `fsync`。C++ 读回与同步路径处理 EINTR，写入经受异常检查的 stream；Python 使用缓冲流并读回核对。写入故障注入和并发发布使用现有测试证据。 |
| B | `GraphWork` → `templates/{library,production,instance}` → `WorkCosts`／`ServiceTimes` → Timeline → trace。 | `repeat_count` 贯穿模板往返。已聚合 `work_ns` 无二次乘法，`initial_inputs: "ready"` 与可选 `boundaries` 保留。资格、线协议和溢出见 RC-01、04、08。 |
| B | `ActionLayout` → `NativeInputs.layout_conditions` → C++ `ExecutionInputs`，并核对 `ProjectionEvidence`。 | 已移除第 5 槽位置多态，`event_bindings` 具名，四向可达复用。声明权限、动作归属、opaque ID 和证书仍有缺口。 |
| B | `execution_trace.cpp` → `TraceReader` → `verification/{structure,core,fixed}`，以及 `source*`、`host/libraries/templates.py`、`production.py`、SGLang `readback.py`、Ascend `recording/work_evidence.py` 和示例。 | 活跃链已接到新布局、原子工作或新的证据旁表。`binding.ranges` 仍按原形状被状态寿命读端消费。跨端严格程度见 RC-03、04、07。 |
| C | `--binary`、`PROLOGUE_BINARY`、收据 → `NativeEngineRunner` → 单次 CLI、`serve`、有界 stdio `serve-batch` 和 `local_graphs actions\|expand`。 | 已核对宿主机绝对路径生成的 `link-templates` 输入。版本 stdout 有上限，batch 有响应字节上限，活跃单次调用输出到文件或用 `communicate` 消费。通用 `run(stdout=PIPE)` 若未来直接使用会因 `wait()` 堵塞，当前路径未见此组合。 |
| C | 搜索 `src/`、`docker/`、`example/`、`docs/design/` 并核对构建。 | 无旧 `ModelingCommand`、`ModelingProcess`、`--modeling-image`、`/app/prologue` 容器入口、旧二进制默认路径及生产 `pass_fds`。`/proc/self/fd` 命中是零泄漏断言。`parts` 的其他命中属于采集、段列表或路径局部语义。Compose 的 modeling 仅限 `build` profile。 |

[原子发布](/home/prologue/src/engine/core/legacy/json_io.cpp:179) · [Python 发布](/home/prologue/src/python/prologue/common/io.py:219) · [模板摘要接收端](/home/prologue/src/engine/tools/serving.cpp:112) · [采集宿主路径](/home/prologue/src/python/prologue/host/acquisition/production.py:86) · [批处理](/home/prologue/src/python/prologue/host/workflow/prediction.py:217) · [Compose](/home/prologue/docker/compose/inference.yml:60)

## 五、四级处置总表与 Round 2 辩论焦点

| 处置 | 数量 | 编号 |
|---|---:|---|
| Must Fix | 9 | RC-01 至 RC-09 |
| Should Improve | 3 | RC-10 至 RC-12 |
| Nice to Have | 1 | RC-13 |
| Leave Alone | 2 | RC-14、RC-15 |

1. **粗化许可。** 由原始工作点和 command acceptance／wait 事实独立证明可合并性。用同 scope 异点、同提交锚点异释放、`15/12`、`121/102`、`F05` 对照确认完成时刻与计价守恒。
2. **布局权威。** 以声明者提供的只读槽和嵌套动作归属为输入，分别验证生产端拒绝越权、C++ 接收端拒绝错归属，以及重编号后的跨端稳定性。
3. **运行及协议门。** 明确不可变制品边界、父端宽限、C++ trace 职责和 Manifest `kind` 校验。修正后在离线容器重跑三套 CTest 与 `self-check`，再在 openEuler 裸机完成发布及 CPU UDS 烟测。

本轮遵守盲审和只读范围，NPU 用量为 `0`。完整 CTest、C++ 规范字节对拍、写一次发布竞态和裸机 CPU UDS 成功路径仍需可写暂存及离线工具链复验。
