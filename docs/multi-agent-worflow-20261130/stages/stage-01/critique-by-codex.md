# Stage 1 Round 2 交叉质询｜Codex 审 Gemini

**裁决建议：修正下列 Must Fix 后再签发 `spec.md`。** 审查基线为 `f296662`，权威契约为 `global-blueprint.md` v2.1。`G` 指 Gemini 方案行号，`C` 指 Codex 方案行号，`BP` 指蓝图行号。源码路径中 `E` 为 `src/engine`，`P` 为 `src/python/prologue`，`SG` 为 `P/integrations/frameworks/sglang`，`AS` 为 `P/integrations/platforms/ascend`。以下区分已证实的条款缺陷、可构造的语义反例和仍需制品验证的判断。 [Gemini 方案](/home/prologue/docs/multi-agent-worflow-20261130/stages/stage-01/plan-gemini.md) · [Codex 方案](/home/prologue/docs/multi-agent-worflow-20261130/stages/stage-01/plan-codex.md) · [封板蓝图](/home/prologue/docs/multi-agent-worflow-20261130/global-blueprint.md) · [审查契约](/home/prologue/docs/review-contract.md:27)

## 1. 总体评价与核心分歧裁决表

Gemini 选择一次切换公开格式，在 C++ 私有边缘接住尚未迁移的模板、服务和计价调用，再以静态优先的本机制品承接现有 CLI。建议吸收它对 `ServingAction` 的精确拆分、`dequeue` 零成本空隙的显式断段、独立有理数预言机，以及 `link-templates` 内嵌路径的修正。

签发前应解决五处会直接影响交付的问题。

1. **Codec 头文件与借用契约有可复现的破口。** `Diagnostic` 声明顺序错误。删除 `root() const &&` 仍允许临时 `std::expected` 经 `operator->` 取得视图。通用 writer 复用 canonical 浮点输出还会抹掉现有 trace 保留的数值表示。
2. **图的具型化和粗化证明缺少必要输入。** 规范化 JSON 字符串仍是 opaque payload。`WorkPoint` 摘要和证书字符串不能单独证明物理点相等与有效释放一致。按邻居集合检查边会遗漏同一对端点间的有语义关系。
3. **模板、计价和验证链的迁移范围未闭合。** `cost-points`、独立采样、固定图、局部图和条件 `serve` 都需要实际消费者测试。把 Python 读出的新图送回 `execute` 无法验收 `ActionLayout` 和 execution-inputs。
4. **Runner 记录的摘要未绑定到实际启动的 inode。** 按路径验哈希后再执行同一路径存在替换窗口。文件型 Runner 也没有完整承接 `serve-batch`、局部工具和进程组回收。
5. **链接探针和测试预算被写成了发布保证。** 小程序的静态链接结果无法资格化两个最终 ELF。若顽固进程测试实际等待五秒，完整测试门在数学上已无法满足 `<5s`。

### Stage 1 双核方案分歧与 `spec.md` 裁决建议表

| 范围 | Gemini 条款 | `spec.md` 裁决建议 |
|---|---|---|
| A · CMake、诊断、过渡桥 | `G:18–39,49–60,74–83,141–180` 拆目标，迁出 `ServingAction` | 保留现有 `prologue_core` 承接未迁移源文件。`contracts` 私链 yyjson，`graph` 依赖 `contracts`。旧 JSON 适配仅在有实际需要的 TU 私有使用。编译依赖审计与头文件自洽检查共同验收。见 F01–F02。 |
| A · SI-01 与 Canonical Digest v2 | `G:279–337,342–377` 严查重复键、NUL 和数字，以 scientific 候选生成小数 | 以有界 codec 和实际借用入口验收 SI-01。普通传输保留 schema 所需的数字表示，摘要按蓝图归约。保留 scientific 候选，以独立精确规则校验并提供判定不一致时的路径。见 F03–F05。 |
| A · SHA、域与发布 | `G:192–215,342–377,393–401,722` 固定域、NIST 与原子发布 | 哈希状态和长度受检。逐调用点锁域。MF-12 用固定字节、错域、额外字段和回边四类判据。写一次目标检查普通文件和持久化状态。见 F06–F07。 |
| B · GraphWork、拓扑和 Ruling 1 | `G:456–498,538–594` 用摘要、证书和极大连续段合并 | 保留完整具型 `WorkPoint`，在旁表记录可独立核验证书。串行链只从工作和显式 `Order` 恢复，切点检查所有 typed 边。分别验证同释 12 ns、异步 15/12、F04 121/102、F05、`dequeue` 和不同 `WorkPoint`。见 F08–F11。 |
| B · Layout、MF-04、trace | `G:83,91–94,500–528,723` 给出 layout 字段、上下文字典和往返 | 补齐具名 slot/ID 映射、声明者权限、四向边界可达、trace 与 execution-inputs 闭表。真实 Python 条件文件交 C++ `serve` 消费，保留当前模板增量、固定与局部路径的职责。见 F12–F14。 |
| C · 离线工具链和 ELF | `G:602–621,699–705` 以镜像探针支撑静态默认 | 接受静态优先。以离线重建和两份最终制品的 `readelf`、摘要、openEuler 裸机证据验收。动态模式仅在静态受阻时用合格 sysroot 显式启用。见 F15。 |
| C · 本机 Runner 与清理 | `G:95–100,623–685` 统一文件命令与超时 | 绑定已验哈希和版本的制品后再启动。一个 Runner 承接真实文件命令、单次/批量会话和两个局部子命令。测试嵌套路径、进程组和残留。见 F16–F17。 |
| CTest 与 Smoke | `G:714–736` 三个独立套件、真实命令和防零例检查 | 保留三名、独立预言机和真实边界。用机器可读注册表。快速套件跑真实信号路径的短宽限，正式五秒另存实测收据。执行已构建 Release 的 `<2s` / `<5s` 硬门。见 F18–F19。 |

## 2. 逐项高危挑刺清单

### 包 A｜编译、Codec、摘要与发布

**F01 [Must Fix] · 诊断声明顺序与 `noexcept` 失配。**  
**靶点** `G:141–163,170–180,247–258`。**证据与影响** `parse_error_code` 在 `Diagnostic` 的首次声明之前实例化 `std::expected<ErrorCode, Diagnostic>`，按所列头文件代码无法编译。受检算术和访问器的错误分支还要拥有 `pointer` 与 `detail` 字符串。若在 `noexcept` 函数内分配失败，会进入 `std::terminate`，`tools/main.cpp:9–19` 和局部工具边界无法把失败转成诊断。蓝图也要求 IPC 和 Python 保留同一结构。**冻结条款** 先定义 `Diagnostic` 和 `Result<T>`，再声明依赖它们的函数。只有已证明无分配、无抛出的操作标 `noexcept`。在 CLI、serving/IPC 和 `prologue_local_graphs` 最外层统一遗留异常，失败路径不得提交部分领域状态。 [BP:619–625](/home/prologue/docs/multi-agent-worflow-20261130/global-blueprint.md:619) · [主程序异常边界](/home/prologue/src/engine/tools/main.cpp:9)

**F02 [Must Fix] · CMake 依赖图无法单独证明头文件隔离。**  
**靶点** `G:27–39,49–50,74,79`。**证据与影响** 基线 `E/CMakeLists.txt:1–5,50–65` 通过 `prologue_core` 公开传播 nlohmann，而工具链还会把其头安装到默认系统搜索路径。因此，从目标的 `target_link_libraries` 删除该包，`#include <nlohmann/json.hpp>` 仍可能编译。`G:74` 的 TU 私有桥与 `G:79` 对头文件的修改没有划清，照字面实现有把桥写进 `control.hpp` 或 `action_graphs.hpp` 的风险。**冻结条款** 保留 `prologue_core` 这一现有目标名，把 `contracts` 与 `graph` 单独构建。删 OpenSSL 查找、include 和链接，保留 `service_model.cpp` 的 `-ffp-contract=off`。逐个为剩余实际消费者设置私有 nlohmann 依赖，不从净室公共接口传播。桥从具名转换开始，有多个实际调用者才共享私有文件。以净室入口头独立编译、实际传递 include 清单、目标链接接口和两份最终 ELF 共同验收。 [CMake 基线](/home/prologue/src/engine/CMakeLists.txt:50) · [BP:623](/home/prologue/docs/multi-agent-worflow-20261130/global-blueprint.md:623)

**F03 [Must Fix] · 临时 `expected` 绕过 `root() const && = delete`。**  
**靶点** `G:271–297,336–338,722`，`C:151–161,191,552` 也需补强。**反例与影响** `JsonDocument::parse(s)->root()` 中，`expected::operator->` 返回指针，成员调用的接收者是左值，因此可选中 `root() const &`。表达式结束后临时 owning document 析构，保存下来的 view 即失效。本轮用本机编译器对同样 `operator->` 语义的 `std::optional<Doc>` 做了 `-fsyntax-only` 验证，`sizeof(parse()->root())` 可以通过。基线 `E/tools/commands.cpp:47,170,198,298` 与 `E/tools/local_graphs.cpp:75,103` 有直接从临时文档取根的调用。`G:74` 的 `to_json_view(const nlohmann::json&)` 也没有指定谁拥有转换后的 yyjson 文档。**冻结条款** 若保留 `Result<JsonDocument>`，将公开取根入口设为只接受具名左值 owner 的解码调用，例如左值限定的访问入口配合私有 `root`。现有边缘桥只返回具型值或具名 owning document。锁定文档移动、迭代和释放时的借用规则，审计缓存、异步和返回路径。编译测试对真实 API 分别验证具名 owner 可读、直接临时对象和临时包装器取根均失败。 [现有临时调用](/home/prologue/src/engine/tools/commands.cpp:170) · [SI-01](/home/prologue/docs/multi-agent-worflow-20261130/global-blueprint.md:621)

**F04 [Must Fix] · 严格读写的资源上限、数值转换和 Python 入口未闭合。**  
**靶点** `G:225–228,299–335,89–93`。**证据与影响** 方案只在 yyjson 建树后检查深度。writer 仅接收 `std::string&`，多个可能增长缓冲的操作返回 `void`，无输出限额或完成态。`YYJSON_READ_NUMBER_AS_RAW` 仅影响数值，查重仍须遍历原对象并按解码后的字节长度读取 key。若把已验 i64 的正整数直接桥成 signed nlohmann 类型，基线 `E/core/serving/execution_inputs.cpp:59,198,215,241` 的 `is_number_unsigned()` 会拒绝合法值。Python 的 `P/common/cost.py:52–53`、`verification/engine.py:76`、`verification/core/source.py:35`、`verification/structure/local_graphs.py:92`、`host/acquisition/fitting.py:25` 仍有独立 JSON 解码。**冻结条款** 对文档和 JSONL 记录固定字节、深度、节点和 token 限额，读入阶段执行限长，建树或递归前有明确的资源防线。yyjson 键和值均按显式长度查 NUL，逐对象查解码键，Python 同步使用 `parse_constant`、`parse_int`、`parse_float` 和对象对 hook。整数转 f64 必须精确，`9007199254740993` 可以作为 i64，不能悄悄变成 `9007199254740992.0`。遗留读者按语义检查非负 i64 和目标类型范围。writer 到达结构和大小终态才允许发布。把上述 Prologue 自产文件逐个接入，外部原始采集格式继续由其边缘解码。 [yyjson 读取标志](/home/prologue/third_party/yyjson/yyjson.h:769) · [执行输入的旧类型判据](/home/prologue/src/engine/core/serving/execution_inputs.cpp:198) · [SI-01](/home/prologue/docs/multi-agent-worflow-20261130/global-blueprint.md:621)

**F05 [Must Fix] · 普通传输与摘要归约混用，浮点候选也缺少裁决路径。**  
**靶点** `G:306,333–335,354–373,715,722`。**证据与影响** `E/tools/execution_trace.cpp:20–39` 明确保留 `1`、`1.0` 与 `-0.0` 的区别。若普通 `write_f64` 按 canonical 输出，`1.0` 经过文件往返会变成整数，负零的符号也会丢失。`G:722` 同时要求 canonical 对所有 binary64 位型完整往返，与蓝图的 `-0.0 → 0` 矛盾。scientific 和 `repr` 提供好的最短候选，但检查“能往返”不足以判定最少有效位、最近系数与等距偶数。单靠去指数正号及前导零也无法补齐。**冻结条款** 普通 wire writer 按 schema 保留浮点类型和所需符号，canonical 仅用于摘要投影，分别测试。固定真正使用的双端后端，以蓝图精确区间裁决候选，记录目标工具链符合性，遇到不一致使用精确结果或让该工具链不能通过发布门。精确区间按尾数奇偶决定端点开闭，覆盖最大有限值。冻结 `s=-4,16`、`[-0x1p63,0x1p63)`、`2^53+1`、`5e-324`、`1e-999`、`0e-999`、`±0.0` 和 `1.0` 的读、写、摘要期望。正负零按蓝图同摘要，普通 wire 单独保留其所需表示。 [现有 trace 数值语义](/home/prologue/src/engine/tools/execution_trace.cpp:20) · [BP:633–638](/home/prologue/docs/multi-agent-worflow-20261130/global-blueprint.md:633)

**F06 [Must Fix] · 摘要换域遗漏现役调用，MF-12 缺回边判据。**  
**靶点** `G:55,89–90,342–377,722`。**证据与影响** `content_id` 改为必填域后，清单漏掉 `example/coarse_graph/acceptance.py:215`、`benchmark_speedup.py:96,284`、`benchmark_stage2.py:37`。这些调用按原签名执行会抛 `TypeError`。`P/verification/autonomous/seal.py:23,25` 的部署快照和 release assets，以及 `P/host/libraries/store.py:66–88` 的发布位置，均有现行含义，不能以变量名推断它们已是 MF-12 对象。公开 `canonical_digest_preencoded(..., string_view)` 还允许非规范字节绕过 codec。**冻结条款** 审计每个对象摘要的 producer、reader 和域，模板正文在 Python `release.py:60,83`、C++ `tools/serving.cpp:121–125` 和 `templates/supplement.cpp:46` 同用 `template`；原始文件、ELF 用原始字节 SHA。限制预编码散列为实现内部的已验证路径。Stage 1 锁定七字段 ReleaseBundle 夹具，生产清单仍按 Stage 6 迁移。加测错域、多字段、事后收据回边，以及两个库引用的 capture 集与 release 声明不一致。本轮独立重算五组模板域摘要，均与 BP 一致。含 `prologue.release.v2:` 的 **637 字节**散列为 `67b7ff7a400d02ad320cd9b281115ca63e37b073e97bb0b7d9ae7958284152ae`。同正文换 manifest 域为 `bf4a0f93f33f710a84e827a4807f976960706b45fb814d8aedf7a2961be96fec`，发布校验须拒收后者。 [五组模板向量](/home/prologue/docs/multi-agent-worflow-20261130/global-blueprint.md:646) · [MF-12](/home/prologue/docs/multi-agent-worflow-20261130/global-blueprint.md:900) · [遗漏调用示例](/home/prologue/example/coarse_graph/benchmark_speedup.py:284)

**F07 [Must Fix] · SHA 状态与写一次发布的失败语义未定义完整。**  
**靶点** `G:192–215,393–401`。**反例与影响** `void update(...) noexcept` 加 64 位比特长度不能报告超长，且 API 未规定 finalize 后能否继续追加。若目标是指向相同内容的 symlink，`link` 的 `EEXIST` 分支按路径跟随链接做哈希，会把链接误判为已持久化的不可变制品。另一个窗口是已安装目录项、父目录 `fsync` 失败，重试仍需补同步。**冻结条款** 累计长度在追加前检查 `floor(UINT64_MAX/8)`，锁定单次 finalize 和终态错误，对 `55/56/63/64/65` 字节及多分块做独立向量。写入用同目录独占暂存，检查全写、摘要和文件 `fsync`，原子安装后同步父目录。`EEXIST` 只接受从同一父目录打开的同内容普通文件，symlink 和异内容冲突。父目录同步失败返回可重试 I/O，重试补同步。可替换状态文件按现有调用契约列举，完整 trace 和发布对象走写一次。 [既有 C++ 发布接缝](/home/prologue/src/engine/core/contracts/json_io.cpp:177) · [既有 Python 发布接缝](/home/prologue/src/python/prologue/common/io.py:37) · [BP:627–629](/home/prologue/docs/multi-agent-worflow-20261130/global-blueprint.md:627)

### 包 B｜具型图、无损粗化与消费者闭合

**F08 [Must Fix] · 规范 JSON 字符串穿过具型边界。**  
**靶点** `G:419–443,456–461`。**证据与影响** `canonical_implementation_utf8`、`canonical_parallel_utf8`、`canonical_extras_utf8` 和 `ScopeBinding::value_utf8` 都要由下游再解释。把 DOM 换成字符串无法满足 BP:623 的具名类型契约。当前 `E/adapters/sglang/templates.cpp:307–329,365–392` 与 `workers.cpp:15–23,66,101,125` 使用这些值进行域、worker 和局部资格判断。直接剥掉未列举字段也会改变匹配结果，因为 `SG/observation/worker_layout.py:176–220` 目前携带完整模型配置。**冻结条款** 为仍在线的角色、设备、模型几何、实现、并行、KV、peer、专家和调度事实建立双端字段表，业务绑定使用具名类型。完整框架配置在边缘保留其规范身份，各比较生产端和读端统一归一化，并在净室只留下身份与实际使用的具名值。对 unknown profile 和必需字段缺失返回诊断。用角色匹配、局部域和工作绑定的纯 CPU 样例验证原有等价与差异。 [BP:623](/home/prologue/docs/multi-agent-worflow-20261130/global-blueprint.md:623) · [环境生产](/home/prologue/src/python/prologue/integrations/frameworks/sglang/observation/worker_layout.py:176) · [环境消费](/home/prologue/src/engine/adapters/sglang/templates.cpp:307)

**F09 [Must Fix] · 显式拓扑没有完整的输入身份与旁表契约。**  
**靶点** `G:63,464–498,519–525,538–541,579`。**证据与影响** `SemanticKey` 用 `owner_action_slot` 与 `event_semantic_role`，但拟定的 `GraphEvent` 只有 `{scope, resource}`，`GraphWork` 和 NativeObservation 的 wire 也未给出所需的显式身份闭表。若两个事件语义键相同且存在不同指向，堆的输入顺序不能代替消歧。`parent < child` 可作为规范输出条件，直接用于输入则会拒绝本应允许的子 scope 重排。`work_spans` 单列 span 索引还无法表示同一个 span 被两个保护切点分成不同区间，或多个区间共同见证一个计价原语。**冻结条款** 锁定 NativeObservation 的显式 span/resource/scope、局部切点、端口、动作归属和关系端点。先查唯一性及引用，再拓扑排序并映射内部稠密索引。串行 lane 只以工作和显式 `Order` 建链，其他 typed 边参与全图校验和切点保护。不可区分且无歧义的事件要求同构，有歧义的引用拒收。旁表逐 `WorkId` 给 `{span,begin,end}`，逐事件给完整原生锚点，证书与计数各自独立。 [现行观测入口](/home/prologue/src/engine/core/graph/observation.cpp:66) · [现行投影锚点](/home/prologue/src/engine/core/graph/projection.cpp:151) · [BP:662](/home/prologue/docs/multi-agent-worflow-20261130/global-blueprint.md:662)

**F10 [Must Fix] · Ruling 1 必须检查关系种类和真实释放，不能只查邻接或证书字符串。**  
**靶点** `G:456–461,549–572,584–594`。**构造反例与影响** 设串行链 `a → b → c` 的两条工作步围绕 `b`，并有 `b → c` 的同作用域 `State` 关系。若把入出边投影为邻居集合，规则 1 仍得到 `{a}`、`{c}`，可在合并时删除该 state 关系。规则 2 也未明确限制为 `Device` 工作与 `Stream` lane，或要求从受信结构/ABI 事实重建证书。基线 `E/core/serving/execution/timeline.cpp:148–158,205–225,323–350` 中，`Submission` 驱动的是命令接受和 wait 快照。相同墙钟、共享外层锚点、相同 release 字符串各自都无法证明相同的接受集合。**冻结条款** 先固定 P，再逐内点审计带类型的全部关联边。规则 1 只限普通 Host/thread 工作，内部可消去的边须逐条证明。规则 2 只限同 stream 的合格 kernel，由可核验的提交源、命令接受与 wait 证据证明同一有效释放或无二次释放的连续交接。不完整 `WorkPoint`、外部副作用、缺证书或不可比关系保持原子。`dequeue` 的零成本 `Order` 固定断段。F05 必验 `c2` 和跨动作提交边，数值测试分别锁住异步 15/12、F04 121/102。12 ns 的 `d=(2,10)` 同释例只验证时间递推，生产正例另用合格的同点 `10+10` 或有独立见证的整原语。 [Ruling 1 与向量](/home/prologue/docs/multi-agent-worflow-20261130/global-blueprint.md:666) · [队列接受与 wait](/home/prologue/src/engine/core/serving/execution/timeline.cpp:323)

**F11 [Must Fix] · `repeat_count` 要覆盖查价、测量、模板及回放，且整项只乘一次。**  
**靶点** `G:76–81,487,512,562–572,591–594`。**证据与影响** `WorkCosts::timing` 乘一次只覆盖主查价。`E/core/performance/work_costs.cpp:252–275` 的 `WorkCosts::evaluate` 是独立的 `cost-points` 路径。`E/core/templates/library.hpp:38`、`library.cpp:173`、`production.cpp:285`、`instance.cpp:203` 分别跨模板声明、读取、抽取、实例化。`E/core/serving/execution_inputs.cpp:188–228` 读取的是实测事件及区间条件。`P/verification/fixed/fixed_graph.py:33–60`、`fixed_services.py:27`、`AS/host/services.py:89–96`、`SG/acquisition/evidence.py:225` 还会搬运预测或采样的整段量。反例 `2 × round(1.6) = 4`，而 `round(2 × 1.6) = 3`，所以先合并样本或坐标再舍入会破坏 MF-03。**冻结条款** 完整具型 `WorkPoint` 和 `repeat_count` 写入模板与图，重新实例化后逐项核对。模型和 `cost-points` 回传单原语已舍入 ns，调用方在形成整项时受检乘一次。`given_work_ns` 作为单原语标量同样乘一次，`execute` 给定整项时长、实测条件及 trace 已聚合值直接消费。采样按独立原子区间取值，只有端到端单一原语可用自己的整段测量。缺原子证据时保留原图或报告缺口。Stage 1 保留现行查价键，无法证明旧区间键有同一单原语计价含义时保持各项。测试覆盖 20 ns、`2 × INT64_MAX`、时间推进溢出和重读后无双乘。溢出测试可用现有支持直接返回整数 knot 的模型路径。 [模板实例化](/home/prologue/src/engine/core/templates/instance.cpp:203) · [计价双入口](/home/prologue/src/engine/core/performance/work_costs.cpp:212) · [给定时长分支](/home/prologue/src/engine/core/serving/service_times.cpp:33) · [整数 knot 路径](/home/prologue/src/engine/core/performance/service_model.cpp:76)

**F12 [Must Fix] · Layout 的声明权、映射和 MF-04 可达闭包未锁定。**  
**靶点** `G:485,506–528,723`。**反例与影响** `G:485` 允许由访问或端口补 `state_slots`，`G:514` 和 BP:658 则要求所访问槽已声明。删掉某 scope 被读的槽后，接收端若重新合成声明，缺声明负例会假过。`kind=write, permission=read` 也可能在只查 `permissions` 成员时穿过。`event_origins` 与排序后 `layout.events` 按位置对齐，在没有绑定规则时可将同一 slot 绑到另一个事件。布局关系表也没有锁住 MF-04 的四类可见有向闭包。**冻结条款** 声明由 owner 生产，接收端严格解析 `(owner_scope,state_domain,slot_name)`，验证访问种类、权限、类型相容及无环别名。锁定 `ActionId` 的来源与 occurrence、`LayoutId` 的结构预映像和本地图 `EventId`，固定具名 `event_bindings[{event_slot,event_id}]` 与按 slot 关联的 host tails。预映像包括明确的物理工作和允许的几何，剔除本地 ID、运行 ActionId 及证书。测试四种可见端点方向与间接路径，复用当前 `interface.cpp` 的全边界遍历，Stage 2 再接入新 `InterfaceId` 发布。 [现行布局读取接缝](/home/prologue/src/engine/core/serving/execution_inputs.cpp:37) · [可见闭包实现](/home/prologue/src/engine/core/templates/interface.cpp:30) · [BP:656–660](/home/prologue/docs/multi-agent-worflow-20261130/global-blueprint.md:656) · [MF-04](/home/prologue/docs/multi-agent-worflow-20261130/global-blueprint.md:701)

**F13 [Must Fix] · `ContextValues` 之外缺整份 trace 与 execution-inputs 往返。**  
**靶点** `G:76,83,91–92,379–391,723`。**证据与影响** trace 的 `graph` 同时携带 `event_ids`、`work_ns` 和可选 `model_bindings`，`input_read`、`binding`、资源与原生协议记录还有各自的负载和时间约束。`G:723` 把 Python 检查后的内容送回 `execute`，该命令只接图与给定时长。真正消费 Python `--execution-inputs` 的是 `serve`，因此布局、actors、通知、转移、条件窗口及读取上下文仍可能失配。另有容量反例：活跃上限为 1，单条图记录引用两个值。如果先声明第一个、为第二个退休第一个、再写图，该 writer 会产生 reader 必拒的文件。**冻结条款** 写出 trace 和 execution-inputs 的版本、全部记录或字段、必选性、时间单位、引用域和终止规则。定义保持 `context_def{id,value}`，引用 tag 只在 schema 指定位置生效。采用按完整记录推进的有界退休策略，ID 单档单调且不复用，写入前验证整条记录的引用集合可容纳。完整产物须唯一 `end`，截断只可作部分诊断前缀。真实 C++ 生成图、layout、模板、实例和 trace，Python 读并生成条件输入，再让真实 C++ `serve` 经 CPU Unix peer 消费。另测旧裸整数、失效引用、跨档案、重复终止及合法对象含 `context_ref` 键。 [trace 生成](/home/prologue/src/engine/tools/execution_trace.cpp:50) · [绑定及结束记录](/home/prologue/src/engine/tools/execution_trace.cpp:214) · [实际命令入口](/home/prologue/src/engine/tools/commands.cpp:295) · [BP:627](/home/prologue/docs/multi-agent-worflow-20261130/global-blueprint.md:627)

**F14 [Must Fix] · Python 消费闭包缺现役文件，阶段去留必须同时冻结。**  
**靶点** `G:81–83,91–94,99,723`。**证据与影响** `P/common/cost.py:52–56,85` 的图、身份和价格读入，`verification/structure/execution_times.py:23`、`state_values.py:119`、`stream_queues.py:92` 的事件和时长关联，以及 `verification/core/source_clock.py:82` 对原始锚点的消费均未在 B 表给出迁移。`SG/acquisition/readback.py:58,64,68`、`AS/reference/recording.py:119`、`AS/reference/work_evidence.py:37,177` 也是现役读端。只迁 `fixed_context.py` 和 Runner 会留下 `fixed_graph`、`fixed_services`、`fixed_reference`、`fixed_boundaries`、`host_queues` 的旧解释。全仓按词删除 `parts` 则会伤及 `SG/acquisition/recipes/attention.py:57,115` 的采样切口。**冻结条款** 以读写字段和入口建立签收矩阵，覆盖 C++ 模板、下游控制、性能、trace/局部工具，以及 Python 公共读端、来源验证、结构、固定图、平台读回和示例。保留 `increment.py:139 → templates.py:94 → join-observation` 到 Stage 2，预测替换到 Stage 3，固定图到 Stage 4，`work-identities` 与现行查价接缝到 Stage 5，`prologue_local_graphs` 与 `LocalTemplateEvidence` 到 Stage 6；`instantiate`、`execute` 保持公开行为。对每条保留链用新 wire 做至少一次实际消费者验证。 [BP:502–509](/home/prologue/docs/multi-agent-worflow-20261130/global-blueprint.md:502) · [BP:578–579](/home/prologue/docs/multi-agent-worflow-20261130/global-blueprint.md:578) · [Stage 1 消费矩阵](/home/prologue/docs/multi-agent-worflow-20261130/global-blueprint.md:963)

### 包 C｜静态制品、Runner 与容器边界

**F15 [Must Fix] · 静态链接探针不足以资格化最终 ELF，离线重建配方也未闭合。**  
**靶点** `G:14,50,602–621,699–705,749`。**证据与影响** `G:605–608` 报告的 `<expected>`、线程、`filesystem`、`charconv`、`AF_UNIX` 探针支持继续走静态路线。它的 `readelf -n` Linux ABI tag 无法单独证明最终程序的实际路径、静态库组成、pthread、PIE 模式或可能触发的 NSS/动态加载行为。仓库实际 socket 接缝是 `E/tools/serving.cpp:28–49`。基线 Dockerfile `:8–39` 用网络 apt，`G:621` 给的普通 `docker build` 无法单独复现离线重建，缓存镜像也无法代替含 Ruff、SciPy、SymPy 的完整门。**冻结条款** 固定本地基镜像摘要、ARM64 归档和离线依赖，记录无网络 build 及 `--runtime runc --network none` 的运行。根 wheel 补 `verification` extra 并核验安装。默认以 `-static` 实建 `prologue` 与 `prologue_local_graphs`，记录实际 GCC、`libc.a`、`libstdc++.a`、libgcc 和链接参数。对两份 ELF 跑 `readelf -h -l -d -V`，验证 AArch64、无 `PT_INTERP`、无 `DT_NEEDED`，并用同 SHA 在 openEuler 裸机核验图、布局、局部展开与真实 CPU socket 路径。静态确实受阻才启动态模式，使用 ≤glibc 2.34 sysroot 和面向该基线构建的归档，静链 C++/GCC runtime，逐项验解释器、NEEDED 和版本，无 Crypto、动态 libstdc++ 或 libgcc。单换解释器或只加两个静链选项都无法降低已生成的 glibc 版本需求。 [现有 Dockerfile](/home/prologue/docker/images/modeling/Dockerfile:8) · [BP:629](/home/prologue/docs/multi-agent-worflow-20261130/global-blueprint.md:629) · [离线工具链及宿主边界](/home/prologue/docs/multi-agent-worflow-20261130/global-blueprint.md:915) · [最终制品门](/home/prologue/docs/multi-agent-worflow-20261130/global-blueprint.md:950)

**F16 [Must Fix] · 验哈希与执行存在路径窗口，单一文件命令接口承接不了会话。**  
**靶点** `G:623–670,683,724`。**反例与影响** `verify()` 读取路径 A，关闭文件后 `Popen` 再打开 A。在两次操作之间置换目录项，收据可记录旧 SHA 而启动新 inode。由 Runner 首次自行算出的 SHA 也没有比对发行时的预期身份。`build_argv(operation, output, *inputs)` 只描述单次文件模式。当前 `P/host/workflow/prediction.py:158–203,226–260,290–324` 有长寿命 stdio 批进程，`E/tools/local_graphs.cpp:73–103` 的 `actions`、`expand` 各有不同的位置参数。**冻结条款** 用可信制品收据提供两个 executable 的预期 SHA 和版本/协议身份，解析及验证同一个只读 FD，并启动已核验的 inode，例如 Linux `pass_fds` 与 `/proc/self/fd`。部署还需保证制品不可原地改写。统一 Runner 的进程所有权、诊断、取消和收据，调用接口保留文件命令、现行 `serve`、有界 stdin/stdout `serve-batch` 和局部工具的真实参数形状。测试摘要不符、版本不符、验后换 inode、真实 stdin/EOF 和两种局部命令。保留现行短 UDS 路径。 [批服务注册](/home/prologue/src/engine/tools/commands.cpp:352) · [单次与批量路径](/home/prologue/src/python/prologue/host/workflow/prediction.py:158) · [局部工具参数](/home/prologue/src/engine/tools/local_graphs.cpp:73)

**F17 [Must Fix] · 超时清理、旧选项和作业快照须沿实际调用链收口。**  
**靶点** `G:95–100,673–685,724`。**证据与影响** `process.terminate()` / `process.kill()` 只向单个 PID 发信号。启动者有子进程时，退出后仍可能有遗留写者或开放管道。宿主 Docker client 的退出也不能证明 daemon 已清理对应容器。静态搜索 `--modeling-image` 还会漏掉 `example/coarse_graph/benchmark_speedup.py:350,465,473,476` 的直接 Docker 路径和动态角色名。若重命名共同 CLI helper，`P/host/cli/commands/capture.py:9,28`、`predict.py:7,19` 均须联动。`P/host/workflow/targets.py:36–49` 的恢复构造要继续用同一个已验证制品。**冻结条款** 以现有额度计算单调软截止，对拥有的本机进程组 TERM、等待完整生产宽限、KILL 后 reap。剩余容器用 `--kill-after=5s --signal=TERM`，父监视覆盖软截止、宽限和缓冲，恢复按 job、role、nonce 与制品身份清理 daemon 资源。清除 acquisition production、costs、exploration 三处二进制复制；按配置键、CLI、服务角色、直接 Docker argv、报告与文档审计。`inputs/templates.json` 内的路径决定真实 `link-templates` 能否成功，予以运行验证。两个运行服务继续承接既有职责，工具链镜像独立。 [基线进程清理](/home/prologue/src/python/prologue/host/runtime/limits.py:88) · [内嵌挂载路径](/home/prologue/src/python/prologue/host/acquisition/production.py:88) · [基准的直接 Docker 路径](/home/prologue/example/coarse_graph/benchmark_speedup.py:350) · [BP:911–919](/home/prologue/docs/multi-agent-worflow-20261130/global-blueprint.md:911)

### CTest 与 CPU Smoke

**F18 [Must Fix] · 真实五秒宽限与快速套件预算互斥。**  
**靶点** `G:724,726,731–736`。**反例与影响** 顽固进程若实际等足 `5s` 才 KILL，仅该等待就超过 `<1.2s` 单套目标，并使 `<5s` 全量门无解。只改用能立即响应 TERM 的子进程会漏掉 KILL 路径。`G:735` 又允许 Ruff 缺失时依赖可选参数才失败，可能产生不完整的绿色收据。**冻结条款** 快速套件用内部短宽限运行真实子进程和后代，逐项检查 TERM、KILL、reap 与输出，生产默认仍为五秒。另跑一次真实五秒宽限 CPU smoke，验证父截止覆盖完整宽限，单独记入收据。`include(CTest)` 使用现有 `BUILD_TESTING` 开关。`self-check` 用 CTest JSON 注册输出校验三个必需名称、标签和唯一性。计时取已构建 Release 的单调 wall time，C++ 子套件 `<2s`、完整确定性套件 `<5s`。Ruff、导入无环与 host CLI 无 Torch/SDK 的检查为必过项，按 BP 单独记录口径。 [权威计时门](/home/prologue/docs/multi-agent-worflow-20261130/global-blueprint.md:954) · [Stage 1 验收命题](/home/prologue/docs/multi-agent-worflow-20261130/stages/stage-01/mandate.md:58)

**F19 [Should Improve] · 保留独立预言机，扩大到实际协议可见面。**  
**靶点** `G:714–724`。**证据与影响** Gemini 明确禁止用生产函数生成预期，这一点应保留。它的线性递推足以核对时间算术，但无法发现 F05 的跨动作 `Submission` 消失，也无法判断 wait 看到了哪些已接受命令。F04 可直接用手算重现，前三项完工分别为 `1,21,121`，天真融合得 `102`。若测试只断言最终数字或只查 `LayoutId`，仍会漏掉中间对外边界。**冻结条款** 浮点用独立 `Fraction` 区间实现和固定黄金字节；图用独立小 DAG 可达、队列接受与边界事件检查，核验对外边、原生映射和 0 ns 误差。核心跨语言路径走真实 ELF、文件和 Unix socket。Docker 零调用监测可以是探针，Runner、codec 和协议端保持实际执行。 [F04/F05](/home/prologue/docs/multi-agent-worflow-20261130/global-blueprint.md:678) · [循环自证审查原则](/home/prologue/docs/review-contract.md:204)

## 3. 建议 `spec.md` 直接吸收的 Gemini 设计

- **将遗留 `ServingAction` 放到服务边缘。** `G:60,75` 精确识别 `E/core/contracts/serving.hpp:52–61` 的 `condition`、`work`、`outputs` 导致公共 contracts 头牵入 nlohmann。`C:34–38` 计划改具型读取，却未明确给这一个遗留类型指定去处。采纳 `core/serving/action.hpp`，Stage 1 的公共 contracts 只保留纯 `Request`、`ServingSettings` 和 `TaskIdentity` 接口。 [当前定义](/home/prologue/src/engine/core/contracts/serving.hpp:43)
- **用 scientific 生成候选，用独立有理数裁决。** `G:369,715` 的 scientific 候选避免让固定与指数两种展示形式参与候选选择，独立 `Fraction` 实现维护成本也低。`C:233–238` 应改用该候选，并把精确规则、已固定后端的符合性门和必要的纠正路径写清。由验证结果决定是否需要通用固定宽整数实现。`G:715` 的区间措辞同时须补齐半偶数端点。 [BP:635–637](/home/prologue/docs/multi-agent-worflow-20261130/global-blueprint.md:635)
- **把零载荷 `Order` 写成硬断段。** `G:541,555,590` 直接规定两个 `dequeue` 之间的零成本边不属于连续计价工作。`C:415–441` 已认同其语义，应吸收这个扫描层面的明确条件，并纳入相邻两边带工作、order 无工作载荷的真实投影夹具。 [现有投影接缝](/home/prologue/src/engine/core/graph/projection.cpp:105) · [BP:669](/home/prologue/docs/multi-agent-worflow-20261130/global-blueprint.md:669)
- **修正 `link-templates` 文件内的路径。** `G:98,677,747` 抓到 `inputs/templates.json` 自身含 `/production/work/...`。`C:74,544` 只写了迁移容器路径，没有把这一层内嵌路径列成产物判据。将宿主路径写入清单，并由真实 `link-templates` 读取，检查各 rank 文件均能找到。 [清单生产](/home/prologue/src/python/prologue/host/acquisition/production.py:94) · [清单消费](/home/prologue/src/python/prologue/host/acquisition/production.py:254)
- **要求必需测试集合包含在注册表内。** `G:731` 的集合包含关系正确，允许后续阶段继续加入测试。`C:566` 的“恰好三项”应改为三名必需且唯一。保留 `C:566` 的机器可读 CTest JSON，避免解析 `-N` 的展示文本。 [分阶段注册规则](/home/prologue/docs/multi-agent-worflow-20261130/global-blueprint.md:954)

## 4. 给 `coordinator` 的最小无冲突冻结清单

### 包 A

- 编译图维持 `contracts → yyjson`、`graph → contracts` 和具名下游适配。通过净室头独立编译、实际 include/link 审计与 Release 零警告检查。公开失败用统一 `{code,pointer,detail}`，受检算术沿用蓝图的 i64、floor/mod、非负时间和无部分提交要求。
- 同批迁移 C++/Python 有界严格读写及全部自产 JSON 入口。数字 raw、解码后查重、NUL/UTF-8、精确类型转换、借用编译负例和结构诊断均为硬门。普通 wire 和摘要输出各有独立判据。
- 锁定 11 个域、SHA 长度与终态、五组模板和 637 字节 Release 黄金向量。MF-12 错域、额外字段、回边与 capture 集不符必拒。逐调用点验证现役摘要协议，发布检查同卷、摘要、文件同步、原子安装及目录同步。

### 包 B

- 联签 `NativeObservation`、`CoarseGraph`、证据旁表、`ActionLayout`、trace、execution-inputs 和 `execute` 时长格式。锁定显式身份、动作归属、声明者槽、时间单位、必选字段与异常。每个活跃 producer 和 consumer 指定一条正向调用链。
- `GraphWork` 只持一个完整具型 `WorkPoint` 与正 i64 `repeat_count`。证据旁表保留原生区间与独立证书。Ruling 1 先锁 P，按 typed 拓扑和完整关联边判定，仅允许蓝图两条规则，价格不参与。九个向量、零成本 `Order`、同邻居异关系和全部原生锚点映射都要检查。
- 单原语先舍入，整项乘一次。模板往返、给定标量、给定整项、计价批查询、独立采样和固定图检验通过。状态三元组、权限、别名和 MF-04 四向可达以独立例验证。Stage 2–6 的现役调用保留，公开 wire 在 Stage 1 一次换代。

### 包 C

- 独立离线工具链以制品摘要和依赖清单重建，Compose 仅保留两运行服务。优先静态构建两份最终 AArch64 ELF，绑定 `readelf -h -l -d -V`、SHA、版本及同制品裸机运行证据。动态 fallback 须提交静态受阻证据与 ≤glibc 2.34 资格。
- 一个 Runner 启动核验过的不可变 inode，覆盖所有现行文件命令、单次与批量会话、局部工具。短 UDS 真实交互，超时按进程组和容器所有权回收。仓库调用审计涵盖定义、帮助、选项、角色、直接 Docker 命令、嵌套输入、收据和二进制复制。
- `project`、`action-layouts`、模板生产及 `link-templates`、`prologue_local_graphs actions/expand` 都须对实际工具运行通过。固定图、局部校验和增量模板在各自规定阶段前仍从正常入口可用。

### CTest 与 Smoke

- 必需名称为 `stage1_codec_digest`、`stage1_graph_trace`、`stage1_native_runner`。统一 `prologue-cli self-check --build-dir <dir>` 校验注册并运行确定性门，缺例、失败或超预算均非零。C++ 子套件 `<2s`，全套 `<5s`。构建、安装、首次大型导入和专项 smoke 单独计时。
- 正式收据包含两份 ELF 的摘要及版本、离线构建与警告输出、真实 C++→Python→C++ 条件 `serve`、Runner 批进程与 Unix peer、完整五秒超时实测、裸机图和布局、独立局部工具、Ruff 和导入检查。每项指向真实执行结果及对应制品。

本轮只读核对了方案和基线，复算六组黄金摘要并验证了借用与舍入反例，使用 **0 卡秒**。最终 ELF、无网重建、实际 CTest 耗时及裸机兼容性仍待 Stage 1 构建收据验证。