# Stage 2 四方交叉质询报告（critique-by-astra / gpt-6.2-astra xhigh）

## 一、总体评估与最关键阻断发现摘要

**建议有条件签发 `spec.md`。** 采用 Sol 的原生回调、旧成本资产投影和适配器切割，采用 Carbon 找出的 `GatherLayout.guard` 迁移点，保留 Neon 对独立可达性预言机和分配器早退路径的核验，采用 Astra 的端点等价类、整数交域判定和逐跳授权规则。四份方案均需修正后才能作为构建指令。

| 优先级 | 签发前应解决的问题 | 可复核的失效 |
|---|---|---|
| P0 | **模板歧义须有同一合法调用上的语义差异见证。** | Neon 以不同 `frame_id` 判冲突，Carbon 以 definition 和绑定相等解释等价。两个候选在共同域 `x=1` 分别执行 `repeat=x` 与 `repeat=1`，正文可以不同，执行效果相同。反过来，相同接口也可以包含不同次数的内部工作。见 `plan-neon.md:L349–354`、`plan-carbon.md:L201–204`、`E/core/templates/instance.cpp:229`。 |
| P0 | **修正协议词表及信号时点。** | Neon 漏既有通信操作，Carbon 将 `reservation.ready` 绑到 `call.return`，Sol 将 PD 动作列作 worker opcode。实仓的 reservation 信号锚在 call **begin**，传输完成锚在最后一个 service **end**。见 `plan-neon.md:L81–96`、`plan-carbon.md:L249–264`、`plan-sol.md:L289–293`、`S/observation/kv_scopes.py:93`、`S/observation/kv_evidence.py:248`。 |
| P0 | **PP 与 allocator 的证据要取自实际执行点。** | Neon 在槽首读上一槽 `cur_batch`。Carbon 要挂接的 `PagedTokenToKVPoolAllocator.alloc_extend_naive` 类方法在固定提交中不存在。两者均可在模拟器中得到“通过”，进入真实路径后仍然错位或根本没有回调。见 `plan-neon.md:L509–529`、`plan-carbon.md:L281–295`、`U/managers/scheduler_pp_mixin.py:101`、`U/mem_cache/allocator/paged.py:45`。 |
| P0 | **旧资产和活增量必须用原读者验收。** | 保住 `cost_families.json` 的哈希，不能使换过正文的 definition 命中旧模型。单调 `TemplatePublication` 也不会经过成本发布失败后的回滚。见 `plan-neon.md:L40`、`plan-carbon.md:L57`、`plan-sol.md:L209,L365`、`E/core/performance/work_costs.cpp:152`、`P/host/libraries/increment.py:139–148`。 |
| P1 | **快测、安装制品、离线构建分别交实测收据。** | collector 在 `/opt/prologue/collector` 构建后删除源码，control 随后卸载 collector。模拟两个目录读到相同 JSON，不能证明任一最终镜像有资源。Stage 1 三项 CTest 原墙钟上界已达 `1.796 s`。见 `plan-neon.md:L426,L603`、`plan-carbon.md:L268,L331`、`plan-sol.md:L350–354`、`docker/images/sglang/Dockerfile:41,64`、`docker/images/control/Dockerfile:7,22`、`stages/stage-01/verdict.md:L33`。 |

核验基线为主仓 `f201084f3a7b192400c4d9ccda715006491735f3`、SGLang `4e155ecc31af486c2878af4943a41c8378f69525`。下文 `E` 为 `src/engine`，`P` 为 `src/python/prologue`，`S` 为 `P/integrations/frameworks/sglang`，`U` 为 `third_party/sglang/python/sglang/srt`。方案行号指本轮四份原文，蓝图行号指 `global-blueprint.md`。[Stage 2 命题](/home/prologue/docs/multi-agent-worflow-20261130/stages/stage-02/mandate.md:15) · [蓝图五层契约](/home/prologue/docs/multi-agent-worflow-20261130/global-blueprint.md:691)

## 二、对 `plan-neon.md` 的穿透质询

### Blocker

1. **共享文件不能按 L61–143 的 JSON 实施。** 它用 `actions/collectives/abi_profiles` 取代蓝图 L721 的闭表，缺 `framework_protocol_version`、具型 `control_ports/signals` 和 `ipc`。uniform 漏 `quant_all_reduce`，split 漏 `all_to_all_single`，没有 `dispatch/combine`。后两类在基线 C++ 已有逻辑，替换将使已有数据失去载荷校验。L148、L606 还以 `uniform ∪ p2p` 相等作为通过条件，这会把 SDK 的标量取数规则固化成跨 rank 的一致性分类。应分别检查协议分类和 HCCL 接收端实际 operand。`plan-neon.md:L61–148,L605–606`；`E/adapters/sglang/templates.cpp:27–39`、`P/integrations/platforms/ascend/host/services.py:108,194–201`。
2. **接口算法对合法别名报错，空 map 又能凭空造环。** `visible_events[p]` 每端口一项，两个端口同锚事件 7 时传入 `[7,7]`，现有函数明确报 `unknown or duplicate visible event`。先按事件去重，再把正长度闭包投回具名端点，另记共锚等价类。`K=0` 若 entry、exit 本为两个独立事件，父层只有 `exit→entry`，L334 补 `entry→exit` 就会把合法父图判环。子端点缺失也必须拒绝，基线 `if (from != end && to != end)` 会静默丢边。`plan-neon.md:L314–325,L333–334`；`E/core/graph/reachability.cpp:16–21`、`E/core/templates/interface.cpp:39–54`。
3. **Guard 冲突算法及配套负测都需改。** 本轮穷举 `x,y∈{0,1}`，`x=y` 的解为 `{00,11}`，`x+y=1` 的解为 `{01,10}`。各轴投影均相同，实数交点为 `(½,½)`，整数交集为空。即便得到共同整数见证，不同帧也可能只在交域外有差异。L577 的预期会奖励误拒实现。静态搜索须区分不相交、交域等价、有差异见证、预算内未证实。运行时应在实际绑定上复核。`plan-neon.md:L347–354,L574–578`；`E/core/templates/selection.cpp:253–265`、`E/core/templates/instance.cpp:229,295`。
4. **同 worker 集合并重新开出资格旁路。** L369 的 Entry 合并键不含 Guard。相同 frame 的 `x=0` 与 `x=1` 两份来源使用同一键，合并时会丢资格或扩大某一来源的覆盖。基线 `same_worker` 只看 domain、local domain 和 rank。它不能证明目标允许写状态，也不能证明两个二人组 `{0,1}` 与 `{0,2}` 具有可授权的成员映射。只对同一正文做内容去重，新增绑定仍应重验来源、目标和逐跳证书。`plan-neon.md:L358–371,L580–587`；`P/host/libraries/templates.py:65–68,85–95`、`E/core/templates/local.cpp:39–59,68–82`。
5. **PP 的槽号可推，槽首的 `has_batch` 不可推。** 固定版三条循环每槽各收一次，L466 对计数有依据。但 `[B,None]` 的第二次 `recv_requests` 发生在本槽选批之前，L513 读取的 `cur_batch` 仍可为 `B`。控制侧 L135 当场持久化 inbox context，空槽不进 launch，所以 L509 的断言无法修复该记录。`P=2,D=1` 时空槽还可能退休 `next_mb_id` 的旧批。槽进入时只发身份，最终选批后提交 bool，退休单列旧批身份。`plan-neon.md:L466–469,L509–529,L610–613`；`S/control/requests.py:102,135–137`、`U/managers/scheduler_pp_mixin.py:101,113,142,235,251,255,308,381,405,489`。

### Major

- **两个打包/链接路径会在最终使用点失效。** collector 的 JSON 被复制到 `/tmp/prologue/shared`，pyproject 却从实际项目 `/opt/prologue/collector` 读取 `shared/...`。适配器方面，将 legacy 桥留在 `adapters/sglang/serving.cpp` 已违反全目录边界。若 registry 继续保存 `sglang::serve` 指针，独立链接 registry 的小程序也会产生对 serving 的未解析引用，最终 CLI 同时链接多个归档会掩盖它。`plan-neon.md:L396–406,L425–431`；`docker/images/sglang/Dockerfile:41–42,64`、`E/adapters/registry.cpp:15–19`、`E/tools/serving.cpp:156`。
- **单次观测无法证明任意成员数。** `K=1` 时没有相邻成员，无法区别并行体和有相邻依赖的体。一个无 grammar 的样本也无法建立 `accept_token`、异常置 `to_finish` 或结果阶段释放请求的路径。空 `max` 默认为 0 还会让 `max==0` 把空集误作观察到的零。应以具型空值表示空 `min/max`，以版本化循环和实际分支证明展开。`plan-neon.md:L329–335,L537–539,L569–572`；`U/disaggregation/decode_schedule_batch_mixin.py:117–139`、`U/managers/scheduler_components/batch_result_processor.py:84–99`。
- **启用观察即切到维护者复制的上游实现。** `out_indices` 相等检测不到漏调 `maybe_evict_swa()`、漏写请求表或重复一次设备拷贝。尤其 `alloc_for_extend` 原函数还执行设备上传和条件 DSV4 写回。建议只在原表达式和真实分支插回调。`pages.free` 可以在控制端消费页数、忽略旧 transport 布尔值，但仍须对 Ascend override 记录 CPU 往返和分组行为。`plan-neon.md:L446–459,L532–535,L607–609`；`U/mem_cache/common.py:466,473–474,506,522`、`U/hardware_backend/npu/allocator_npu.py:139–152`、`S/control/resources.py:224–232`。
- **成本桥和发布测试均少了一层。** `legacy_json(definition->document())` 只转换表示，无法把 v2 正文还原成旧键。测试仅到 `TemplatePublication.assemble`，绕开先应用结构、再写成本、最后切 `current.json` 的顺序。须用旧资产检验模型命中，并在真实增量中注入一次结构成功后的成本失败。`plan-neon.md:L40,L591–598`；`E/core/performance/work_costs.cpp:105–111,147–160`、`P/host/libraries/increment.py:139–148`、`P/host/libraries/store.py:74–90`。

### Minor

- `--parallel 5` 不能推出 `<1.0 s`。增加并发可能缩短排队，也可能增加 CPU 争用。原入口固定并发 3，Stage 1 的 `1.728–1.796 s` 是实测墙钟。锁定执行资源和测量命令后再比较。`plan-neon.md:L546–557`；`P/host/cli/self_check.py:13–20`、`stages/stage-01/verdict.md:L33`。

### 可采纳亮点

- **保留独立 BFS 和分配器两处早退测试。** Python 小图预言机能够独立发现 `out→out` 漏边。naive allocator 在 L80、L95 提前进入下一成员，两条路径分别可能只写 existing、或写完 full 后不写 last。逐成员记录实际写入比只验最终总量更强。`plan-neon.md:L453–458,L566–568`；`E/core/graph/reachability.cpp:24–36`、`U/mem_cache/allocator/paged.py:75–101`。

## 三、对 `plan-carbon.md` 的穿透质询

### Blocker

1. **allocator 方案挂错对象、错参数、错副作用。** `alloc_extend_naive` 是模块函数，签名为 `(prefix_lens,seq_lens,last_loc,free_pages,out_indices,page_size,device)`。它直接写传入的 `out_indices`，内部不存在 L285 要拦截的 `self.alloc(...)`。NPU override 在 `<200` 分支用 kernel，另一支才调用该模块函数。注册所述类方法会失败；只从两端张量反推，中间写入和 kernel/naive 判别都没有证据。现有 profile 甚至已给出模块级符号。`plan-carbon.md:L280–285,L336–338`；`S/abi/profiles/rev_4e155ecc.py:9`、`U/mem_cache/allocator/paged.py:45–53,75–101,105`、`U/hardware_backend/npu/allocator_npu.py:57,84–97`。
2. **信号时点与 RPC 表会同时破坏已有消费者。** L249 排除了真实 `PortUse::Signal`，L254 将发生在 call begin 的 `reservation.ready` 推迟到 return，L253 将最后一个 service end 的 `transfer.complete` 改为 call return。两种调度均可改变跨 rank 可见顺序。`requests.alloc`、`radix.*` 也不能替代线上 `slots`、`state_slots`、`prefix`、`release_pages`。`worker_hello/begin_turn/emit_action` 与蓝图 L767–773 的 worker 表不符。须逐行注明谁产生、谁消费、绑定在哪个真实事件。`plan-carbon.md:L247–264`；`E/core/graph/types.hpp:21–23`、`S/observation/kv_scopes.py:92–95`、`S/observation/kv_evidence.py:247–250`、`E/core/serving/resources/service.cpp:22,35,159`。
3. **全体成本读者改读 `definition["graph"]` 会使旧资产失配。** 对非 external 项，C++ 以完整正文 `known.find(definition)`，之后才按 interval 定位模型。只将 `work` 的读取移到 graph，已有 `flat_definition` 既可能被新 reader 读坏，也不会等于 v2 包装。Python 的 state transfer 还同时读 `resources/kv_accesses/slot_accesses`。应在性能边缘重建旧正文与 origin，对无对应物理来源的新工作产生正常成本缺口。`plan-carbon.md:L57,L236`；`E/core/performance/work_costs.cpp:65–85,147–159,243–250`、`P/common/cost.py:139–149`。

### Major

- **闭包诊断建立在错误的基线描述上。** 基线已对全部 visible event 做遍历，不存在 L20 所称的只从输入出发的 `InputReachability`。需要改的是具名边界、别名和缺失子映射。L167 的三参数函数也不存在。L166 的字符串转义还有反例：输入输出都叫 `x`，再加一个本来就叫 `in:x` 的唯一端口，两者可得到同一键。用结构化 `(direction,name)` 或无碰撞编码。`plan-carbon.md:L20,L165–168`；`E/core/templates/interface.cpp:46–55`、`E/core/graph/reachability.hpp:14`、`E/core/graph/reachability.cpp:24–36`。
- **等价、授权和空 map 都少了可执行判据。** 同 definition/有效绑定相同可作等价快路，不能据不同 definition 判冲突。L200 只举源叶写、目标只读，未说明如何处理 `A→B` 只授读、B 的本地槽可写、`B→C` 再申请写。L233 又无条件补空序列顺序边，L236 禁止 body 子槽，却承诺覆盖实际逐成员 cache/release 子调用。必须逐跳收窄权限，给异构成员明确的有条件 body 或经证实的内联，并重算每个适用域的边界。`plan-carbon.md:L195–204,L231–239`；`E/core/templates/local.cpp:39–64`、`E/core/templates/interface.cpp:35–48`、`U/disaggregation/decode_schedule_batch_mixin.py:117–138`。
- **PP 的“两次取事实”方向成立，预言机还差退出和退休。** Prefill 的 `get_new_batch_prefill()` 后还有 `maybe_prepare_mlp_sync_batch()`；在前者返回时提交会错记同步产生的批。当前槽为空时，三条路径都可能处理 `mbs[next_mb_id]`。L341 的槽列表即使全部正确，也未证明退休归属或下一轮 safe-wait 正确。`pages.free` 的 L31 也把通用实现与 NPU override 写成同一串 CPU 往返，且忽略空源早退和 grouped append。`plan-carbon.md:L31,L288–302,L339–343`；`U/managers/scheduler_pp_mixin.py:142,250–255,308,489`、`S/control/requests.py:107–130`、`U/mem_cache/allocator/paged.py:261–272`、`U/hardware_backend/npu/allocator_npu.py:139–152`。
- **打包优先级会静默选择另一份安装。** `/tmp/prologue-worker/src/shared` 不在当前 collector 项目根内。若 editable checkout 有新表而 `sys.prefix/share/prologue` 留有旧 wheel，L270 先读旧表，两者都可能单独通过 schema 校验。验收应在干净安装和故意混装两种环境运行，检查真正所属 distribution 和实际字节。`plan-carbon.md:L267–270,L330–331`；`pyproject.toml:23,38–39`、`docker/images/sglang/Dockerfile:41–42,64`、`docker/images/control/Dockerfile:7,22`。

### Minor

- L95 把带 `#pragma once` 的头直接作为 `-x c++` 主文件并启用 `-Werror`。本机 GCC 的最小只读探针已复现 `#pragma once in main file [-Werror]`。沿用现有脚本生成只含一个 `#include` 的 `.cpp` 即可。另将 L90 的 `doc.root()` 更正为实际 API `root_view(doc)`。`plan-carbon.md:L90,L95`；`E/core/graph/reachability.hpp:1`、`E/tests/header_audit.cmake:11–20`、`E/core/contracts/json.cpp:313`。

### 可采纳亮点

- **采纳对 `GatherLayout.guard` 及 attention 成本读者的定位。** gather 的旧 producer 确实发出动态维度连乘。对非负、几何合法的 shape，乘积大于零等价于每维正，乘积大于一还要求至少一维大于一。改写前须保留独立几何溢出检查，例如 `[INT64_MAX,2]` 的各维均为正，原乘法仍会溢出。`configuration.py` 也确实以 `role` 和空 `children` 资格化 attention，成本投影需覆盖它。`plan-carbon.md:L57,L60,L190–192`；`P/integrations/runtimes/pytorch/capture.py:208–222`、`E/core/contracts/expression.cpp:49–50,128–134`、`S/shared/configuration.py:321–329`。
- **采纳通信 8/3/2/1 和最小目标切割。** L258–261 补齐的四类能覆盖基线 C++ 特判及 Python 的 `transfer` 读者。L55、L78–82 将会话装配移到消费侧，足以切断 `prologue_sglang PUBLIC prologue_core`，无需同批重写全部 Stage 3 会话。`plan-carbon.md:L55,L78–82,L258–261`；`E/adapters/sglang/templates.cpp:27–39`、`E/CMakeLists.txt:68–81`、`E/tools/serving.cpp:156`。

## 四、对 `plan-sol.md` 的穿透质询

### Blocker

1. **闭表被擅增一键，且 action、旧 envelope、v2 opcode 仍有混表。** L284 称命题要求顶层 `abi_revisions`，但命题 L28 定义共享声明，L32 另行要求固定 SHA 的 profile。现有 profile 已有完整 revision。L293 将 `kv_enqueue/kv_reserve` 列作 worker 请求，而实仓这两处是 `calls.call(...)` 动作作用域；`cpu_post/cpu_wait` 才是现役 broker 消息。v2 声明须列 `resource/transport.post/transport.wait/collective` 及角色。单操作资源 call 的 `unit` 要选定唯一 wire 表示，与 RPC 返回 `nullptr` 分开验证。L289 增加的 `use=state` 也无法直接交给现行 `PortUse`。`plan-sol.md:L284,L289–295`；`S/abi/profiles/rev_4e155ecc.py:6–9`、`S/control/pd.py:358,404`、`S/control/broker.py:91–101`、`E/core/graph/types.hpp:21–23`、`E/core/serving/resources/service.cpp:23–35`。[命题原文](/home/prologue/docs/multi-agent-worflow-20261130/stages/stage-02/mandate.md:27) · [Worker 与资源操作表](/home/prologue/docs/multi-agent-worflow-20261130/global-blueprint.md:767)
2. **`map_members.body` 的闭合字段不足以兑现逐成员分支。** L267 只有固定 events、edges、work、state_accesses、yields，没有给出具型条件作用域或可选子调用。取两个请求，只有第一位需要 `grammar.accept_token`，再交换两位；两次 K、`any(has_grammar)` 和 token 总量都相同，获得状态写入的请求却不同。`accept_token` 抛错还会令后续 result 释放相应请求。只给外层有限 Guard 不能表达这个差别。请在 body 中明确成员分支判别、分支专属事件/效果/子绑定和缺证结果，并保留每条成本 origin。`plan-sol.md:L265–269,L278,L340,L364`；`U/disaggregation/decode_schedule_batch_mixin.py:117–138`、`U/managers/scheduler_components/batch_result_processor.py:87–94`、`E/core/templates/instance.cpp:205,229`。

### Major

- **逐跳不扩权尚未落到 Frame wire。** L242 要求检查接收方许可，L244 要求递归完整；L189 的 child binding 列出了映射，没有证书引用或等价的可重算授权来源。若 B 自有槽可写、从 A 导入该叶时只获读，B 的本地声明不足以支持 B 向 C 转授写。要求在递归绑定上恢复导入链，并以沿途授权交集核验实际效果。`plan-sol.md:L189,L237–245`；`E/core/templates/local.cpp:39–59,73–89`、`P/host/libraries/templates.py:65–68`。
- **`pages.free` 的实证表遗漏 NPU override。** L337 正确覆盖 NPU 的 extend 分流，L339 的 free 原语却只引通用 `paged.py`。Ascend 在未分组且源非空时执行 `free_index.cpu()`、CPU `unique`、`.to(device)`，然后 `cat`。两种目标容器状态可命中相同模板，D2H/H2D 的结构证据仍要保留。C++ `returned_pages` 还是独立验证器实际核对的值，删除旧布尔返回时不能丢掉失效记录。`plan-sol.md:L337–342,L368`；`U/hardware_backend/npu/allocator_npu.py:139–152`、`E/core/serving/resources/service.cpp:159–168`、`P/verification/core/resource_effects.py:251–254`。
- **构建副本打补丁可行，完整镜像的离线路径尚未闭合。** `install_sglang.sh` 会执行 editable pip 安装、`git fetch` 和递归 submodule 拉取。干净 gitlink、patch 摘要及最终镜像内 `--network none` smoke 都不能证明从冷构建上下文离线成功。应锁定已有基础镜像、wheel/源码依赖和 catlass 输入的摘要，分别记录“离线应用补丁”和“完整镜像离线重建”实际完成到哪一步。`plan-sol.md:L67,L301,L311–315,L376–379`；`docker/build_inference.sh:11–23`、`docker/images/sglang/Dockerfile:11–14`、`docker/images/sglang/install_sglang.sh:12–21`。
- **时间测量与正式发布入口仍需钉死。** L352 的驱动内原生用时累计和 `<2.0 s` 外部墙钟是两个指标。L365 的执行路径写到 `TemplatePublication`，L37 虽列出 Store，测试项仍应明确由 `LibraryStore.publish(real_increment, expected=...)` 驱动。一次在写成本时失败，一次以过期 base 重试，才能分别覆盖 journal 清理和并发短路。`plan-sol.md:L37,L348–355,L365`；`P/host/libraries/store.py:53–69,80–90`、`P/host/libraries/increment.py:122,139–148`、`P/host/cli/self_check.py:13–20`。

### Minor

- L300、L379 的资源安装方案应补 `sdist → wheel → 干净环境安装`。从 checkout 直接建 wheel 成功，不能证明 sdist 包含唯一的 `src/shared` 源文件。再加一组 editable 与陈旧 wheel 同时存在的反例，并在仓库外启动解释器。`plan-sol.md:L299–301,L379`；`pyproject.toml:20–25,38–39`、`docker/images/sglang/Dockerfile:64`。

### 可采纳亮点

- **原生 PP 三阶段是四案中最清楚的接入规范。** 入口提供真实 `mb_id`，prefill 在 DP 同步之后提交是否有批，结束时结算本槽；集成 smoke 执行打过固定补丁的三条原生循环。早期 inbox、空槽、旧批退休都有可独立观察的位置。`plan-sol.md:L319–330,L367,L370`；`U/managers/scheduler_pp_mixin.py:101,113,142,251,255,308,405,489`、`S/control/requests.py:107,135`。
- **采纳完整旧 definition 投影和双层依赖审计。** L209 保全旧正文、ordinal、operand、repeat 和 origin，并要求读取既有资产。L61、L109–116 还明确移除 registry 的 `serve` 指针，同时查 `.cpp`、头和目标传递依赖。这样既能抓到模型静默 miss，也能抓到只有最终大 ELF 联链时才隐藏的反向依赖。`plan-sol.md:L61,L109–116,L209,L365`；`E/core/performance/work_costs.cpp:147–160,243,287–295`、`E/adapters/registry.cpp:15–19`、`E/tests/header_audit.cmake:11–20`。

## 五、对 `plan-astra.md` 的交叉自省与修正项

| 自案位置 | 经核验应修正的内容 |
|---|---|
| `plan-astra.md:L193,L197–202` | **漏了真实 Guard producer。** 我只明确迁移页几何，Carbon L60、L191 找出的 `P/integrations/runtimes/pytorch/capture.py:218–222` 也会产生动态乘法。采纳其非负维度改写，把几何合法性、乘积溢出、空前缀乘积为 1 单独列为验收。原表达式实现特意防止化简隐藏错误。`E/core/contracts/expression.cpp:128–134`。 |
| `plan-astra.md:L42,L56,L375,L395` | **稠密下标正确仍不够。** 采纳 Sol L209 的完整旧正文投影，并补 Carbon L57 的 attention 读取点。若只保 interval position，`known.find(definition)` 仍会失配；若只保 work，attention 的叶资格或状态传输的读写对仍会消失。`E/core/performance/work_costs.cpp:147–160`、`S/shared/configuration.py:323–329`、`P/common/cost.py:139–149`。 |
| `plan-astra.md:L49–55,L136` | **缺口结果和验证缓存应按真实消费者补齐。** Sol L38、L40 提醒我，`missing_root` 只识别具体 status、cause 和 path，发布回读还要求 `covered` 及来源。只返回一个新错误码会让真实补缺停摆。缓存目前已递归哈希 catalog 目录内的文件，应验证变更某个对象正文会导致 miss；若对象仍位于其下，不必为了 v2 重写缓存。`P/host/acquisition/rules.py:50–53`、`P/host/libraries/templates.py:129–139`、`P/verification/core/source_cache.py:49–65`。 |
| `plan-astra.md:L128,L158–181` | **“显式捕获成员事实”仍未规定如何让某一成员独占对应子图。** Sol L265–278 和 Carbon L231–239 把这个缺口暴露出来，我的 body 同样需要明确逐成员的有限分支、实际状态归属和未证路径。以两成员互换 grammar、其中一次 `accept_token` 抛错作区分用例。`U/disaggregation/decode_schedule_batch_mixin.py:119–138`、`U/managers/scheduler_components/batch_result_processor.py:87–94`。 |
| `plan-astra.md:L253–257` | **撤回新增资源包和仓内符号链接的优先建议。** Sol L300–301 复用现有 `data-files`，减少一种 checkout/sdist 行为依赖。建议采用其按安装归属定位的逻辑，保留我案的 sdist 往返、raw bytes 和尾换行反例。collector 使用自身构建根，control 在卸载后直接安装同一源文件。`pyproject.toml:38–39`、`docker/images/sglang/Dockerfile:41,64`、`docker/images/control/Dockerfile:7–10,22`。 |
| `plan-astra.md:L263–265,L284,L346` | **补上宿主 gitlink 和安装来源的核对。** Sol L311–315 在我案的逐文件摘要之外，明确核验构建副本来源。现有脚本检查 checkout 干净并导出其 HEAD，却未在这里比对父仓 gitlink；另一个干净提交也能走到 compose。签发时要求父仓 gitlink、实际 HEAD、patch 前后文件摘要和已加载模块 origin 对齐。`docker/build_inference.sh:5–23`、`docker/images/sglang/Dockerfile:6–14`。 |

## 六、四方核心分歧仲裁矩阵（面向 `coordinator` 签发 `spec.md`）

下表的 L 号分别属于该列方案。末列给出使裁决可复查的实仓位置。

| 争点 | Neon | Carbon | Sol | Astra | 建议裁决与依据 |
|---|---|---|---|---|---|
| 五层身份 | L155–160 明列前三层 | L104–109 明列前三层及收据 | L187–202 为 Entry/Library 选 tagged `shared` | L132–134 选 tagged `manifest` | 前三层固定 `template/interface/template-frame`，框架表为 `shared`。后两层选既有 `manifest`，冻结 `{"kind":"template_entry","body":…}`、`template_library` 对称形式。Sol 的正确分型也可区分预映像，但混用两套会产生不同地址。两端已有 manifest 非空 kind 检查，保留旧黄金向量，新增五层向量。`E/core/contracts/json.cpp:317–332`、`P/common/io.py:195–204`、`E/tests/stage1.py:129–138`。 |
| 闭包及 K=0 | L314–334 逐端口入图、补边 | L166–168 共锚，L233 补边 | L213–217 唯一 anchor | L140–156 另验参数域恒定 | 具名端点、唯一事件、完整子映射；共锚记等价，真实边求正长度可达。若空与非空改变可见保证，只能依证据分接口或保留真实外层边。`E/core/graph/reachability.cpp:16–36`、`E/core/templates/interface.cpp:45–54`。 |
| Guard 与歧义 | L349–354 不同帧即冲突 | L201–204 有未证状态，等价条件不足 | L229–233 有限整数搜索与实例差异 | L197–202 加合法域、证书与见证 | 采用 Sol/Astra。盒投影用于排除，抽样用于找见证。重叠等价保留全部来源；无合法差异见证且超预算，记未证实。checked 中间值遵守固定顺序。`E/core/contracts/checked_duration.hpp:10,17`、`E/core/templates/instance.cpp:229,295`。 |
| 叶导入与权限 | L358–370 同 worker 纯并、组人数 | L195–200 验映射和目标权 | L237–247 递归导入，逐跳授权须补 | L206–216 显式交集 | 统一 `need ⊆ certificate ⊆ source_delegable ∩ target_grant`；按实际成员/角色映射，每跳再收窄。授权只读叶应通过，跨跳写入拒绝。`E/core/templates/local.cpp:39–64`、`P/host/libraries/templates.py:65–68`。 |
| 成员 IR | L329,L539 从样本折叠 | L233–239 限制为叶 body | L265–278 固定 body 加外层 Guard | L158–181 捕获成员事实 | 锁定有限逐成员分支及其子绑定、结果顺序和成本 origin。`K=0` 六种归约为 `0,0,None,None,true,false`，外层真实工作照常。`U/disaggregation/decode_schedule_batch_mixin.py:117–143`、`U/managers/scheduler_components/batch_result_processor.py:84–99`。 |
| 词表与安装 | L61–148 自定义表，L426 临时路径 | L247–270 分类正确，RPC/安装路径错 | L284–301 多一顶层键，安装归属较清楚 | L222–257 九键，符号链接较重 | 采用九键、8/3/2/1、真实具名信号和独立 ABI profile；安装取 Sol 的 `data-files` 与 Astra 的完整制品反例。`E/adapters/sglang/templates.cpp:27–39`、`S/observation/kv_scopes.py:93`、`docker/images/control/Dockerfile:7,22`。 |
| ABI、PP、free | L446–529 复制方法并推游标 | L281–302 外侧推导、两阶段 | L313–339 固定补丁、三阶段 | L265–276,L288–300 原生落点及退休 | 已有函数边界用 HookRegistry。循环内部只在固定副本插最小回调；同一真实操作执行一次，CPU 跑真实循环核对。采纳 Astra 的 NPU free override 证据。`S/abi/hooks.py:39–64`、`U/managers/scheduler_pp_mixin.py:235,255,308`、`U/hardware_backend/npu/allocator_npu.py:139–152`。 |
| 旧链、成本和 CMake | L40,L396–406 转 JSON，adapter 私桥 | L55–57,L72–82 切目标，改成本读者 | L61–65,L96–116,L209 拆服务及性能目标、复原旧键 | L38–56,L324–345 私有消费侧接缝 | 采用 Carbon/Astra 的最小切割和 Sol 的旧键投影。服务桥位于消费侧私有 TU；是否拆更多目标取决于真实引用。`E/adapters/registry.cpp:15–19`、`E/tools/serving.cpp:156`、`E/core/performance/work_costs.cpp:152`。 |
| 测试与时间 | L556,L592,L610 模拟，调并发 | L308,L326,L341 有矩阵，发布入口不全 | L352–354,L365–370 快慢分层，计时需改 | L372–387 原生对照、整门墙钟 | 两套新增 CTest，五项注册及执行核对。旧测保留，真实增量和三路径原生 CPU 收据必交；wheel、镜像、裸机另计。统一外部墙钟。`E/CMakeLists.txt:135–142`、`P/host/cli/self_check.py:13–20`、`stages/stage-01/verdict.md:L29–33`。 |

## 七、建议写入 `stages/stage-02/spec.md` 的硬性锁定清单

1. **删除旧实现，同时保住真实入口。** 删除 `supplement.cpp`、三旧 CLI、`ObservedBranch` 和模板 `alternatives` 的编解码、递归选择及校验；把 `families.cpp` 的必要职责合入唯一 selector。保留 `instantiate` 薄包装、`local_graphs actions/expand`、`serve/serve-batch`。负测旧命令时须检查 *unknown command*，仅非零退出会把参数错误也算成功。`plan-neon.md:L588–592`、`plan-sol.md:L33–37`、`plan-astra.md:L32–43`；`E/tools/commands.cpp:310–333,392–394`、`E/core/templates/families.cpp:81`、`E/core/templates/library.cpp:327,368`、`E/core/templates/selection.cpp:122,242`、`E/core/templates/validation.cpp:126`。
2. **建库和运行期共用一个选择与校验内核。** 冻结五层正文、域、规范排序和黄金字节；接口由实际闭合图重算。必测共锚别名、缺子端点、`A:i→a→b` 与 `B:i→a,i→b` 加父边 `b→a`、空 map 改变可达、整数投影假交、交域等价、真实歧义以及未证实。`plan-neon.md:L314–354`、`plan-carbon.md:L165–168,L201–204`、`plan-sol.md:L213–233`、`plan-astra.md:L140–156,L197–202`；`E/core/graph/reachability.cpp:16–36`、`E/core/templates/interface.cpp:39–54`。
3. **资格与原子发布走到底。** 一次实际 `LibraryStore.publish → increment.apply → TemplatePublication → link/query → current.json`，覆盖授权只读、三跳缩权、同 rank 异组、重试幂等、过期 expected base，以及结构已处理后成本失败。失败后重读旧指针、对象字节和收据；禁止原位改写 hard link。新 gap 还须触发现役补缺规则。`plan-sol.md:L37–40,L245–247`、`plan-astra.md:L49–55,L208–216`；`P/host/libraries/store.py:53–90`、`P/host/libraries/increment.py:122–148`、`P/host/acquisition/rules.py:50–53`。
4. **冻结 MF-01 的文件与行为。** 本轮重算 `src/shared/cost_families.json` 为 521 字节，SHA-256 为 `671453e4faad5240c268606666fd61295527c3386cf5cf0165b8c94900298199`。用基线成本资产断言可对应模板的 definition、interval、模型命中和最终时长一致，`repeat_count` 只乘一次。三个生产 `work-identities` 调用均保留。`plan-carbon.md:L57`、`plan-sol.md:L209,L303`、`plan-astra.md:L56`；`E/core/performance/work_costs.cpp:152,243,287–295`、`P/host/acquisition/costs.py:206`、`P/host/acquisition/production.py:231`、`S/acquisition/readback.py:68`。
5. **共享声明一次切换。** 九键闭表，C++/Python 同时拒绝错方向、错角色、未知操作和无证能力。uniform 八项含 `quant_all_reduce`、`reduce`，split 三项含 `all_to_all_single`，expert 为 `dispatch/combine`，p2p 为 `transfer`。保留 HCCL 实际收发 operand 解释。管理四码归引擎；Stage 2 核验声明及既有消息映射，Stage 3 接手新 framing。`plan-carbon.md:L258–264`、`plan-sol.md:L289–295`、`plan-astra.md:L228–245`；`E/adapters/sglang/templates.cpp:27–39`、`P/integrations/platforms/ascend/host/services.py:192–213`、`S/control/broker.py:91–101`。
6. **资源进入最终制品后再验。** 比较源码、C++ 嵌入、editable、根 wheel、sdist 重建 wheel、collector 安装后、control 卸载 collector 后的长度、原始字节及 `shared` 摘要。仅改末尾换行应只改变 raw SHA。CMake 将真源列入重新配置和双 ELF build-id 输入；由显式 accessor 引用持有字节的 TU。仓库外、空工作目录重跑读取。`plan-neon.md:L407–431`、`plan-sol.md:L299–301`、`plan-astra.md:L251–257`；`E/CMakeLists.txt:89–106`、`pyproject.toml:38–39`、`docker/images/sglang/Dockerfile:64`、`docker/images/control/Dockerfile:7,22`。
7. **PP 的独立预期必须包含“本槽空、旧批退休”。** 三条真实循环分别跑 `P=2,D=1` 的前、中、尾空槽、连续两轮全空及恢复，再跑 `D=0`。以原生 `mb_id`、最终 `cur_batch`、退休 batch 身份和每 rank occurrence 对照 capture/control。prefill 在 DP 同步后提交，decode 按原生 prebuilt 判断处理。`plan-neon.md:L513–529`、`plan-carbon.md:L288–295`、`plan-sol.md:L319–330`、`plan-astra.md:L372`；`U/managers/scheduler_pp_mixin.py:142,251,308,489–496,540–541`、`S/control/requests.py:107–135`。
8. **分配器和成员展开必须能区分“结果相同、执行不同”。** 移除 `exec`、`settrace`、`_getframe` 与逐 K 守卫。核验 prefix 的 view/新张量、naive 三个实写分支及两个 `continue`、NPU 199/200 分流、逐成员 grammar/撤回/异常与 result 释放。`pages.free` 分别控制源是否为空、是否 grouped、目的是否为空、`prepend/deferred_sorted`；核验页 ID、顺序、实际 copy 和失效记录。`plan-neon.md:L453–459`、`plan-carbon.md:L231–239`、`plan-sol.md:L336–342`、`plan-astra.md:L273–276`；`S/shared/selection.py:90,151`、`S/shared/resources.py:180,189,436–438`、`U/mem_cache/common.py:484–499`、`U/hardware_backend/npu/allocator_npu.py:57,84,139–152`、`E/core/serving/resources/service.cpp:28–31,165–168`。
9. **净室与时间各用自己的验收命令。** `prologue_templates`、`prologue_sglang` 分别独立链接最小真实消费者，递归审计全部公开头，含 `adapters/registry.hpp` 和新增头，同时审计 `.cpp` 实际 include 与目标依赖。双 AArch64 ELF 查 `PT_INTERP/DT_NEEDED` 并在 openEuler 用同 SHA smoke。已构建 Release、固定工具链和并发测 C++ 子套件 `<2.0 s`、完整 self-check `<5.0 s`。Stage 1 已测上界距 2 秒仅 **0.204 秒**；该值不能直接分配给某个新增 case，须测整个关键路径。`plan-carbon.md:L78–96`、`plan-sol.md:L109–116,L348–356`、`plan-astra.md:L345–346,L381–387`；`E/tests/header_audit.cmake:11–20`、`E/CMakeLists.txt:79–85,119–142`、`P/host/cli/self_check.py:13–20`、`stages/stage-01/verdict.md:L29–33`。

本轮为独立只读质询，未修改仓库、读取同行质询或使用 NPU。实测限于基线指纹、整数反例、摘要前缀与换行对照、GCC 头文件最小反例；宿主默认 Python 3.9.9、GCC 10.3.1，未完成项目级 Python/C++23 双端运行。Stage 2 原生循环、安装制品、双 ELF 和墙钟结果仍须由构建收据证明。