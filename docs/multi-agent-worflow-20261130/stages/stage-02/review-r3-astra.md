# Stage 2 Step 4R-2 · Astra 独立封板复审

**门控评级为 D，建议暂缓 Stage 2 封板。** 本轮确认 4 项 `Must Fix`、2 项 `Should Improve`、0 项 `Nice to Have`、1 项 `Leave Alone`。20 项原验收条款中，15 项 `CLOSED`、5 项 `PARTIAL`、0 项 `OPEN`。护栏与原问题编号有重叠，处置计数按独立发现去重。

阻塞封板的四个结果分别是：Python 接受与实际守卫相矛盾的 overlap 判定，多成员映射公布了实例图没有的因果路径，中间证书可以替换祖先限定的 KV 字节区间，以及单候选查询可以把必然溢出的 copy 报为 `covered`。第一项已在 Python 发布校验入口复现。其余三项有确定输入和逐分支的 C++ 源码推导，未作为本机 C++ 运行结果报告。评级依据为[审查契约第 4.1 节与第 4.2 节](/home/prologue/docs/review-contract.md:243)。

审查基线为 `f201084f3a7b192400c4d9ccda715006491735f3` 的工作树及 v3 制品。全程只读，未读取同轮其他评审或裁决。业务源码树零写入，本报告落盘于 `stages/stage-02/review-r3-astra.md`。

## 一、20 项闭环矩阵

下表中，`T/` 表示 `src/engine/core/templates/`，`E/` 表示 `src/engine/`，`P/` 表示 `src/python/prologue/`，`S/` 表示 `src/python/prologue/integrations/frameworks/sglang/`。行号对应本次审查的工作树。`CLOSED` 针对该行明确列出的验收条件。

| 验收项 | 状态 | 证据与裁决 |
|---|---|---|
| Guardrail 1 | `CLOSED` | `T/production.cpp:430,495` 为仅用于 copy 的线性维度生成 `0 <= dim`，保留零尺寸。`T/selection.cpp:212,715,724` 求值见证的字节数，并把不可物化见证交回未证明分支。`E/tests/stage2.py:783,792` 覆盖零、负数和 `INT64_MIN`。单候选查询另见 R3-ASTRA-04。 |
| Guardrail 2 | `CLOSED` | `T/selection.cpp:418,506,547` 与 `T/instance.cpp:102` 共用成员展开和校验。仅有 K=1 证据的串行资源在 K=2 缺相邻顺序边时被拒绝，独立并行资源和不发射子槽的分支保留。公开入口回归见 `E/tests/stage2.py:1161,1166`，消费者用例见 `E/tests/stage2_templates.cpp:464`。 |
| Guardrail 3 | `PARTIAL` | `T/interface.cpp:220` 已逐分支比较根因果，`T/interface.cpp:126` 保留反边环检测。构造非空接口时仍只放入一次被选子槽，而 `T/instance.cpp:323,327` 将 `Order` 出、入边分别接到末、首实例。K=2 的反例见 R3-ASTRA-02。 |
| Guardrail 4 | `CLOSED` | `P/workers/plugin.py:18`、`P/workers/registry.py:8` 保持框架无关派发，适配器锁存在 `S/observation/plugin.py:11`。`S/abi/native_patch.py:90,105` 以固定监视集合的对象身份判断是否重验。本机 Python 3.10 运行 `abi_reloads` 与 `native_guards` 通过。 |
| Guardrail 5 | `CLOSED` | `src/shared/sglang_contract.json:175,183` 登记两个 PP wait。实测 45 个 action、原 8/3/2/1 分区及真实 wait 包装器。send 的 `completion` 生产者与等待端均为 17，receive 均为 19。见 `E/tests/stage2.py:722,736`、`E/adapters/sglang/contract.cpp:64`。 |
| U2-MF-01 | `CLOSED` | `T/selection.cpp:188,212,217` 比较 copy shape、copy packing 和端口 packing；`:231,246` 检查子守卫；`:355` 对等价候选取最小 `frame_address`；`:640` 按各 entry 自身的 fixed 绑定归属直接观测。`T/bindings.cpp:288` 按位置比对 `member_inputs`。512/1024 B、16/32 行及固定子帧用例见 `E/tests/stage2_templates.cpp:261,386`。 |
| U2-MF-02 | `CLOSED` | 本机调用真实 `LibraryRelease.summarize()`，仅替换底层 JSON 文件读取。两个 v2 shard 共用定义及旧库重复定义均得 `template_count=1`，破坏 manifest 摘要被拒绝。实现与 CLI 见 `P/host/libraries/release.py:344,482,492`、`P/host/cli/commands/library.py:58`。 |
| U2-MF-03 | `PARTIAL` | Python 实测拒绝 bool 定义索引、资源索引及守卫、越界索引、缺失 overlap、错误条目地址、空 receipt、悬空本地目标与未知 v1 action。两端旧入口见 `P/host/libraries/release.py:35`、`E/tools/serving.cpp:115`。合法地址配虚假 overlap 判定仍通过 Python，见 R3-ASTRA-01。 |
| U2-MF-04 | `CLOSED` | Python 实测空 action ID、`signals[0].port_id=[]`、`resource operation=""` 均给出 `invalid_value`，指针依次为 `/action_kinds/id`、`/signals/port_id`、`/resource_calls/operation`。未知字符串引用给出 `invalid_reference`。两端校验见 `P/common/sglang_contract.py:55,127,140`、`E/adapters/sglang/contract.cpp:24,85,96`。完整发布往返沿用 v3。 |
| U2-MF-05 | `PARTIAL` | `T/bindings.cpp:137,150,227` 已核对运行时池、登记 owner、generation、实际 `state_input` 及直接继承的坐标。`E/tests/stage2_templates.cpp:621` 保留登记的 `participant/rank0` 正例。跨过另一个有证书的帧后，祖先坐标上限会丢失，见 R3-ASTRA-03。 |
| U2-MF-06 | `CLOSED` | `T/validation.cpp:45` 拒绝非根 map 并定位 `/map_members`；`E/core/graph/state.cpp:142` 先诊断错误的 `/work/members`。`T/selection.cpp:517,545` 求值映射子实参和守卫，`T/production.cpp:303,322` 比较归一化的完整 row-call 文档，覆盖端口字段与 `packing_depth`。 |
| U2-MF-07 | `CLOSED` | `T/validation.cpp:150,155` 在定义冻结和结构校验时，以 `/empty_members_no_effects` 拒绝无 map 的声明，不依赖 entry 有观测。它保护了 `T/identity.cpp:219` 与 `T/instance.cpp:187` 的后续使用。v1/v2 无观测负例见 `E/tests/stage2.py:1607`。 |
| U2-MF-08 | `PARTIAL` | `T/identity.cpp:156,180,193` 递归投影子帧对父公开 slot 的访问、模式及权限，也处理未与端口重合的事件。读改写的摘要回归见 `E/tests/stage2_templates.cpp:217`。共享非空接口的多实例因果仍不成立，见 R3-ASTRA-02。 |
| U2-MF-09 | `CLOSED` | 本机运行 `E/tests/stage2.py:942` 的真实 ABI 校验。覆盖依赖加载顺序、迟加载坏模块、同模块 owner/函数/别名替换、scoped 失配及注册前异常。失配后抛 `UNSUPPORTED_ABI`，业务与原生回调均为 0 次；同一有效快照两次调用只做一次重验。入口见 `S/abi/hooks.py:78,113`、`S/abi/native_patch.py:105`。 |
| U2-SI-01 | `CLOSED` | `T/interface.cpp:29` 仅在匿名出口唯一时允许匹配。`E/tests/stage2_templates.cpp:330` 明确构造同资源类、顺序相反的两个匿名出口，两个 ordinal 均拒绝，缩到一个后通过。 |
| U2-SI-02 | `CLOSED` | 本机 `native_guards` 通过。正常返回遗漏末成员触发 `ValueError` 并记录 `call.error`；空批、跨空段且完整访问的批通过；非正 PP 宽度和负 depth 被拒绝。见 `S/shared/calls.py:349`、`S/abi/native_callbacks.py:72`、`E/tests/stage2.py:856,867,874`。 |
| U2-SI-03 | `PARTIAL` | 真实成本链已覆盖 symbolic repeat、map 本体和成员区间的 `unseen_work`，原 20/17 ns 断言保留。读授权目标的写入负测、第二 worker staging 失败后的指针、release 集、字节与 inode 断言均在。见 `E/tests/stage2.py:1298,1324,1381,1760,1813,1827`。跨 PP 域的初始化回读漏掉一个 worker，见 R3-ASTRA-05。 |
| U2-SI-04 | `CLOSED` | 本机对真实六份上游文件在内存文件系统运行补丁器。干净的任意目录通过，含 `.git` 的路径被拒绝，首次改六份，前后 SHA 校验通过，第二次写入数为零。`S/abi/patch_4e155ecc.py:168,181,190`、`docker/images/sglang/Dockerfile:12`、`E/tests/stage1.py:1548` 已核对。 |
| U2-SI-05 | `CLOSED` | 重开两个发布 ELF 逐字节计数。主程序的 SGLang/成本资产为 `1/1`，local graphs 为 `1/0`。源码、生成头与 Python 加载器核验见下表，并与 [v3 字节记录](/home/prologue/docs/multi-agent-worflow-20261130/stages/stage-02/build-receipt.md:7) 一致。 |
| J-LA-01 | `CLOSED` | 基线差异未改动 `E/core/graph/graph.cpp:346` 的 sibling 排序或 `P/host/runtime/native.py:95` 的 reap/drain 路径。维持 Stage 6 处置，与 [v3 延期记录](/home/prologue/docs/multi-agent-worflow-20261130/stages/stage-02/build-receipt.md:92) 一致。 |

## 二、残余与新增发现

### R3-ASTRA-01 · Must Fix · Python 发布校验接受虚假的 overlap 判定

用两个守卫分别为 `x == 1`、`x == 2` 的 entry 构造 v2 文档。接口、定义、帧和 entry 地址均由项目的 `content_id` 实算。原始 `disjoint` 行通过。只将该行的 `status` 改成 `equivalent`，保持两个真实地址、顺序、行数、投影和投影摘要不变，**`template_projection()` 仍成功返回同一投影**。

Python 校验状态词表、地址所属组、重复次数及总数，未验证该状态能否由守卫推出。C++ 读取时重新生成 addressed document 并与输入完整比较，其 overlap 判定来自 `prove_overlap`。现有伪造负例改动的是地址，未覆盖只更改语义判定的情况。应让 Python 发布入口核对权威判定，并让两个读取入口共同跑上述单字段变异。[Python 校验](/home/prologue/src/python/prologue/host/libraries/release.py:269) · [C++ 重建比对](/home/prologue/src/engine/core/templates/library.cpp:476) · [C++ 判定生成](/home/prologue/src/engine/core/templates/selection.cpp:712) · [现有负例](/home/prologue/src/engine/tests/stage2.py:1589)

### R3-ASTRA-02 · Must Fix · 非空映射的 InterfaceId 可公布实例中不存在的根因果

取现有 `member_causality` 用例的非串行 service 资源。保留一个可重复发射的子槽，其工作产生 `start → finish`。父层只有两条非相邻 `Order` 边，分别从根入口连到子入口、从子出口连到根出口。父层没有独立的入口到出口路径。

| 成员数 | 实例化规则生成的边 | 根入口可达根出口 |
|---|---|---|
| K=1 | `in → s0 → e0 → out` | 是 |
| K=2 | `in → s0`、`s0 → e0`、`s1 → e1`、`e1 → out` | 否 |

接口构造只放入一次所选子槽，计算得到 `in → out`。查询对 K=1、K=2 使用同一非空 `interface_id`。该资源为 `serial=false`，K=2 可通过展开，实例化仅将根入口接到首成员、末成员接到根出口。独立内存图可达性计算分别得到 `True`、`False`。边的生成及放行条件由源码核实，本轮未执行新增的 C++ 用例。

封板条件是共享接口中的根因果对所有获准成员序列成立。回归应同时覆盖同槽重复、异槽先后顺序，以及现有的父层反边环；修复须保留合法独立并行展开。[原用例](/home/prologue/src/engine/tests/stage2_templates.cpp:347) · [接口构造](/home/prologue/src/engine/core/templates/interface.cpp:71) · [非空接口选择](/home/prologue/src/engine/core/templates/selection.cpp:633) · [首末成员连边](/home/prologue/src/engine/core/templates/instance.cpp:316)

### R3-ASTRA-03 · Must Fix · 中间证书可替换继承的绝对 KV 字节区间

取同池、同 owner、同 `kv:1`、同 generation 7、全链只读的三层委托。令每 token 为 64 字节，祖先持证帧限定 `[16,32)`，中间持证帧声明 `[32,48)`，无本跳证书的末帧以 `state_input` 物化 `[32,48)`。两个区间均满足切片结构校验，各帧的运行时输入均与自己的存储绑定一致。

逐分支检查可见，中间帧用**自己的坐标**创建 `granted`；查到祖先同一 slot 后只核对权限和 epoch；随后把 `effective` 整体替换为 `granted`。末帧确实做坐标比较，但用于比较的上限已经变成 `[32,48)`。导入校验与实例化共用这段逻辑。应在每个有上级授权的持证跳核对坐标，再向后传播。已有登记的 `participant/rank0` 映射可作为正例保留。[授权构造与替换](/home/prologue/src/engine/core/templates/bindings.cpp:196) · [末帧坐标检查](/home/prologue/src/engine/core/templates/bindings.cpp:227) · [导入校验](/home/prologue/src/engine/core/templates/validation.cpp:294) · [实例化入口](/home/prologue/src/engine/core/templates/instance.cpp:424)

现有 KV 回归还有一处影响证据强度的细节。它使用 `{2,16,32}` 和 `{2,32,48}`，字段顺序为 `token_bytes, begin, end`，而序列化输入要求 `end <= token_bytes`。该用例直接调用内存 verifier，可证明其直接比较分支工作，但其中的切片不能用作合法发布往返的正例。上述反例特意使用了合法的 64 字节 token。[现有测试向量](/home/prologue/src/engine/tests/stage2_templates.cpp:658) · [切片字段](/home/prologue/src/engine/core/graph/state.hpp:81) · [输入约束](/home/prologue/src/engine/core/graph/state.cpp:167)

### R3-ASTRA-04 · Must Fix · 单候选 copy 可在查询时报告覆盖、实例化时必然溢出

沿用仓库 `copy_guard` 的单 entry：`shape=[4,width]`、`element_bytes=2`，观测值 `width=4`。取合法 `int64` 参数 `width=2^60`，它满足生成的非负守卫，但复制字节数为 `2 × 4 × 2^60 = 2^63`，刚好超过 `INT64_MAX`。

源码路径确定：单候选首次合并直接保存该帧，没有第二候选触发 `same_realization`；该输入也不会匹配 `width=4` 的直接观测。查询随后返回 `covered`。同一模板实例化时，图验证调用 `TensorCopy::bytes`，其 `checked_mul` 在 `/copy/operand_bytes` 溢出。这与两候选 overlap 见证的保守处理是两条独立路径。应在公布覆盖前校验所选帧的可物化几何，并用同一输入断言 query 与 instantiate 的结果相容。此项为源码推导，未记为本机 CLI 复现。[原始 fixture](/home/prologue/src/engine/tests/stage2.py:783) · [首次候选合并](/home/prologue/src/engine/core/templates/selection.cpp:354) · [查询返回](/home/prologue/src/engine/core/templates/selection.cpp:629) · [图验证](/home/prologue/src/engine/core/graph/graph.cpp:749) · [溢出检查](/home/prologue/src/engine/core/graph/types.cpp:126)

### R3-ASTRA-05 · Should Improve · 多 PP worker 初始化只回读与查询同域的 worker

本机调用真实 `TemplatePublication.observe()`，以两个已有 shard 输入，替换 catalog 及 `observed_call` 以记录排程。两个 worker 均被标记初始化，rank 分别为 `[0,1]`，进入回读队列的只有 `[0]`。

仓库双 worker fixture 以 rank 0 的域发起初始化，两端 `pp_rank` 不同。域投影删除 `rank` 但保留 `pp_rank`。`observe()` 仅在 shard 域等于原查询域时登记检查，后续 `publish()` 又按 `same_worker` 筛选链接产物，因而不会补查 rank 1。本轮确认的是回读覆盖缺口，未观察到已发布错误产物。应按每个已初始化 shard 自身的直接观测生成查询，并分别断言保存版和链接版均被回读。[初始化过滤](/home/prologue/src/python/prologue/host/libraries/templates.py:46) · [链接后回读](/home/prologue/src/python/prologue/host/libraries/templates.py:147) · [域投影](/home/prologue/src/engine/adapters/sglang/templates.cpp:385) · [双 worker 回归](/home/prologue/src/engine/tests/stage2.py:1784)

### R3-ASTRA-06 · Should Improve · 重复候选会在每层重新解析同一子族

与基线相比，解析器把按定义和子族归并候选的 map 改成逐候选 vector。每个 entry 在每一层都贡献候选，每个保留的候选又单独递归解析其子族，最后才合并结果。取两个具有相同单子链的 entry，每层有两个相同候选时，连续 `d` 层会产生 `2^d` 次末层候选处理。即使最终选中同一个最小地址，这些调用也已发生。

这是由循环结构推出的增长界，本轮没有生产时延测量。可只复用已证实相同的子问题，保留不同守卫、绑定及地址的语义比较，并以递归调用次数验证修复。[候选入族](/home/prologue/src/engine/core/templates/selection.cpp:63) · [逐候选保留](/home/prologue/src/engine/core/templates/selection.cpp:435) · [递归发生处](/home/prologue/src/engine/core/templates/selection.cpp:483)

### R3-ASTRA-07 · Leave Alone · Stage 1 sibling 排序与 reap/drain

本轮差异未涉及上述两处实现，也未发现它们是四个阻塞项的前置依赖。维持 `J-LA-01` 的 Stage 6 安排。[sibling 排序](/home/prologue/src/engine/core/graph/graph.cpp:346) · [进程组回收](/home/prologue/src/python/prologue/host/runtime/native.py:95)

## 三、Batch D 制品与只读实测

### 发布 ELF

| 本机重开制品 | 权限 | 字节数 | SHA-256 | SGLang 原始字节出现次数 | 成本原始字节出现次数 |
|---|---:|---:|---|---:|---:|
| `build/clean-stage2/prologue` | `0555` | 6,226,280 | `031c9e97a7b75ef8d71713054e50720cf872e6f08d3a24b4532a4b1b5975fde4` | 1 | 1 |
| `build/clean-stage2/prologue_local_graphs` | `0555` | 4,873,304 | `a4c7cde997b60d5e896b93c9895799f83d1532b95a8057660454d0a250863cf4` | 1 | 0 |

| 核验门 | 证据来源 | 结果 |
|---|---|---|
| 工作树与子模块 | 本机 | 允许范围内逐路径、逐状态对照 v3 清单，103 项一致，分别为 78 M、21 A、4 D。该范围 `git diff --check f201084` 退出 0。SGLang 子模块 `status --porcelain` 为空，HEAD 为 `4e155ecc31af486c2878af4943a41c8378f69525`。 |
| ELF 格式与可运行性 | 本机 | 两件均为 AArch64 `EXEC`。`readelf -h -l -d -V` 无 `PT_INTERP`、`DT_NEEDED`、动态段和符号版本依赖。两次 `--version-json` 均返回 ABI 1、contract 2，build 为 `Linux-aarch64-GNU-13.3.0-Release-80e680506a2557dd3e394c45829da882c5b5863f7e70054a9b53444750099134`。UID 65534 副本字节相同。 |
| 退役 CLI | 本机 | `supplement-template`、`template-evidence`、`join-observation` 各退出 1，并返回 `unknown command`。 |
| SGLang 资产 | 本机 | 源文件 14,585 B，raw SHA-256 `9cf2cd05396f2e3fc82e6d9f9807cae4a46a4d5b71526ce5c8a861dfbe1462da`，规范化 shared digest `c9e468f0c6ad31338fc33e0c7809d2184e308da0f1474bd3185cad1ce4e22c7e`。生成头解码出的完整内容、Python 加载器的 raw 内容及两 ELF 命中片段均与源文件逐字节相等。 |
| 成本资产 | 本机 | 源文件 521 B，SHA-256 `671453e4faad5240c268606666fd61295527c3386cf5cf0165b8c94900298199`。生成头、主 ELF 命中片段、Python `ModelBindingRegistry.from_catalog()` 实读文件一致。Python 成功加载四个 family。 |
| 编译与链接边界 | 本机读取构建记录 | `compile_commands.json` 共 55/55 条具有 `-Wall -Wextra -Wpedantic -Wconversion -Wshadow`，`service_model.cpp` 有 `-ffp-contract=off`。Ninja 链接规则中 OpenSSL 引用为 0。两个独立消费者均未链接 `prologue_core`。见 [模板消费者](/home/prologue/build/clean-stage2/build.ninja:1120) 与 [SGLang 消费者](/home/prologue/build/clean-stage2/build.ninja:1153)。 |
| 独立 include 边界 | 本机读取已生成 trace | 25 个头、27 个 TU，`nlohmann/` 和 `core/legacy/` 命中均为 0。重新运行编译器生成 trace 的结果取自 v3。 |
| CTest 注册 | 本机 | `ctest --show-only=json-v1` 精确列出 `stage1_codec_digest`、`stage1_graph_trace`、`stage1_native_runner`、`stage2_template_closure`、`stage2_sglang_contract` 五套件。 |
| Python 卫生与导入 | 本机 | `ruff check --no-cache src example` 通过。240 个生产扫描文件中禁用 AST 模式命中为 0，`src`、`example` 的 `.pyc` 与 `__pycache__` 命中为 0。另解析 232 个 Prologue 模块，117 个可达模块的 eager 导入图无环；导入 113 个 common/host/verification 模块时，设备或框架导入尝试与加载数均为 0。 |
| 两个 C++ 消费者执行 | 本机尝试；通过记录来自 v3 | 宿主 `libstdc++` 缺少消费者所需的 `GLIBCXX_3.4.31` / `GLIBCXX_3.4.32`，未进入测试 `main`。此项与两个可直接运行的静态发布 ELF 分开计证。 |
| 净室构建、完整套件与安装 | v3 回执 | 68 步 clean build、零警告；五套件全过，CTest 报 1.84 s；安装后 self-check、非 root 链接故障注入、原 inode/哈希保留及恢复发布均通过。[构建与执行记录](/home/prologue/docs/multi-agent-worflow-20261130/stages/stage-02/build-receipt.md:31) |
| 离线包、镜像与裸机 smoke | v3 回执 | editable、sdist→wheel、collector wheel、三个 `pip --target` 布局、collector/control 镜像、openEuler 两阶段 smoke 及容器 TERM flush 均有成功记录。本轮未重新构建镜像或执行完整发布流程。[打包记录](/home/prologue/docs/multi-agent-worflow-20261130/stages/stage-02/build-receipt.md:55) · [裸机与容器记录](/home/prologue/docs/multi-agent-worflow-20261130/stages/stage-02/build-receipt.md:59) |

**封板复核条件**是让 R3-ASTRA-01 至 04 的四个确定反例分别通过发布读取、映射接口与实例图对照、多跳 KV 导入与实例化、单候选 query/instantiate 对照。当前 ELF 身份与卫生门通过，能够确认复审针对的是 v3 所列制品。
