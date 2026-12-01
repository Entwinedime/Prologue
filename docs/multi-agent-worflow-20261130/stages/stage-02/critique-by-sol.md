# Stage 2 Round 2 四方交叉质询｜planner-sol

**裁决建议：以 Astra 的接口组合、权限和构建期回调设计为主，补齐旧成本键投影、ABI 接线及实际制品验收后，再签发 `spec.md`。** 采用 Carbon 对现役 Guard 生产者的迁移清单，吸收 Neon 的 PP launch 槽号交叉检查。模板、框架声明、ABI 与发布链应同批切换。

审查基线为主仓 `f201084f3a7b192400c4d9ccda715006491735f3` 和 SGLang `4e155ecc31af486c2878af4943a41c8378f69525`，均已核对。`N`、`C`、`A`、`S` 分别指 Neon、Carbon、Astra、Sol 方案行号。`E` 为 `src/engine`，`P` 为 `src/python/prologue`，`SG` 为 `P/integrations/frameworks/sglang`，`AS` 为 `P/integrations/platforms/ascend`，`U` 为 `third_party/sglang/python/sglang/srt`，`BP` 为全局蓝图行号。下文区分源码已证实的冲突、构造反例及需通过实装验证的风险。 [Neon](/home/prologue/docs/multi-agent-worflow-20261130/stages/stage-02/plan-neon.md) · [Carbon](/home/prologue/docs/multi-agent-worflow-20261130/stages/stage-02/plan-carbon.md) · [Astra](/home/prologue/docs/multi-agent-worflow-20261130/stages/stage-02/plan-astra.md) · [Sol](/home/prologue/docs/multi-agent-worflow-20261130/stages/stage-02/plan-sol.md) · [审查契约](/home/prologue/docs/review-contract.md:27)

## 1. 总体评价与四方核心分歧

- **Neon** 以现有分片形状和外部 PP 包装降低改造成本，准确指出朴素分配器的两次 `continue`，也提出了有用的 `_pp_launch_batch(mb_id)` 交叉校验。硬伤有三处。其五层库和四向因果预映像偏离蓝图字段。对不同 `FrameId` 的重叠一律报歧义，会拒绝合法等价候选。PP 的 `snapshot()` 在接收阶段读取上次 `cur_batch`，会把空槽和有批槽写反。
- **Carbon** 抓到了现役 Guard 中的动态乘法、分页整除和取模，也把 serving 组装从净室适配层移出。硬伤有三处。拟包装的 `PagedTokenToKVPoolAllocator.alloc_extend_naive` 及其内部 `self.alloc` 均不存在。成本读取改用 `definition["graph"]` 无法保留旧资产精确正文匹配。拟登记的 Worker opcode 与蓝图和现役控制路径均不闭合。
- **Astra** 最完整地形式化了四向组合、权限衰减和有界证明未知态，也给出了真实 PP 和分配器内部插入点。签发前仍有三处需要收紧。稠密索引映射缺旧成本正文的对应证明。ABI 查找允许解析旧配置，须确定哪一处拒绝别名成为运行身份，并验证预加载的真实别名接线。资源包方案依赖符号链接能穿过 sdist，快测与实际 patched loop 的依赖和计时边界也需冻结。这两项制品风险尚未实测。
- **Sol** 的构建期静态补丁路线成立，但方案仍有过早拆分遗留 CMake 目标、成本投影假定可逆、漏锁跨成员 Guard 与权限组合、资源 loader 分支过多的问题。对应修订列在第 3 节。

### Stage 2 四方规划核心分歧与 `spec.md` 裁决建议表

| 决策轴 | Neon | Carbon | Sol | Astra | 唯一推荐裁决及证据 |
|---|---|---|---|---|---|
| 净室链接边界 | 独立目标，但 JSON bridge 仍在 `adapters/sglang/serving.cpp` | 私有组装描述交旧 core | 拆 legacy、serving、performance | 旧 core 保留，装配迁 tools 或消费侧 | 采用 Astra/Carbon 的最小拆法。保留遗留 `prologue_core`，将含 legacy 的组装 TU 移出 `adapters/`。见 F01。 |
| 五层结构与地址 | 旧顶层 `domain/definitions` 和位置数组为主 | 接近蓝图，Definition 顶层仍加旧字段 | 蓝图五层，Entry/Library 用带标签 `shared` | 蓝图五层，Entry/Library 提议用 `manifest` | 严格按 BP:695–701。复用三条已登记模板域。若需要额外稳定地址，Entry/Library 统一用带标签 `shared`，证据外置。见 F02–F03。 |
| 四向接口与组合 | 按端口位置送 `visible_reachability` | 给同名异向端口分名，未明确遍历前唯一化 | 唯一 anchor 后投回具名端点 | 给出共事件、缺映射与联合判环的完整前提 | 采用 Astra。相同事件先归并，真实路径粘合成自环必拒，全部可见引用须映射。见 F04。 |
| Guard 与重叠 | 不同帧重叠即拒 | 允许等价，给出现役 Guard 降级 | 有限域精确搜索 | 精确共同见证与具体展开比对 | 采用 Astra 的判据和 Carbon 的生产端迁移。只在共同合法调用下有差异见证时报歧义。见 F05。 |
| 增量与授权 | 同 worker 全库集合并 | 写时复制、校验授权 | `import_closed`、角色证明 | 授权交集、状态叶、真实事务门 | 采用 Astra 的权限公式和 Store 提交门。显式接收者与来源限定导入范围，同 worker 也验闭合与资格。见 F06。 |
| `map_members` 与现役计价 | 样本同形自动折叠，默认 `max=0` | 空值正确，但假定新 body 起源兼容旧成本 | 实证拆分，设旧正文投影 | 限制接口全域恒定，保留起源映射 | 采用 Astra 的原生分段、可选空值和接口不变量。单独验旧 `WorkCosts` 正文及 interval 选择，见 F07–F08。 |
| 词表与打包 | 自定义词表，合并 P2P 与 uniform，路径探测 | 四类分类，部分消息及安装路径未闭合 | raw/canonical 双校验，data-files 多路径 | 全语义分类，包内资源 | 采用 Astra 的包内单入口和词表分层，补 `abi_revisions` 及 sdist 可复现门。见 F09–F11。 |
| PP 与分配器接入 | 外包 PP，选批时点不明，重写分配函数 | 外包 PP，包装不存在的朴素分配器方法 | 固定提交静态补丁 | 最小静态补丁与真实调用点 | 对内部事实采用 Astra/Sol 的静态补丁。外部方法仅做真实 enter/return 或辅助断言。见 F12–F14。 |
| CPU 门与证据 | 并发五，预算紧含 CPU Torch 或模拟 | 计划对拍，但未固定轻重门 | 快测与实装 smoke 分开 | 实际固定 loop、独立证据 | 五套 Release CTest 无重量导入。正式补丁实际 CPU loop、双镜像资源、双 ELF 裸机均为必过制品门。见 F15–F16。 |

## 2. 逐项高危挑刺

### 包 A｜模板、删除闭包与 CMake

**F01 [Must Fix] · 目标名和 façade 隔离不了遗留翻译单元。**  
**靶点** `N:38–40,385–406`，`C:53–56,74–82,94–96`，`A:324,332–345`，`S:90–107`。  
**证据与失效链路** `E/adapters/sglang/serving.cpp:1,18–29,34–54,163` 直接包含 legacy 头并构造资源、时间线和计价对象。Neon 把这个 TU 放进新目标，仍留在强制净室的源码路径内。`N:404–405` 关于不传 include 路径便无法编译 nlohmann 的断言也不成立，系统搜索路径仍可能提供头。Carbon/Astra 移出会话编排方向正确，Astra 的图却没有明确表示新会话装配若放在 core 侧时由谁链接适配库。Sol 额外拆 legacy、serving、performance 会引入阶段内无必要的链接与纯时长归属改动。  
**冻结条款** `prologue_templates → prologue_graph → prologue_contracts`，`prologue_sglang → prologue_templates`。旧 `prologue_core` 继续承载 serving、performance、legacy。将旧执行装配放入消费侧私有 TU，由最终工具显式链接 core 与适配器。净室头和 TU 均禁 nlohmann/legacy，查实际传递 include、CMake link interface 和源码。另用最小调用程序分别独立链接两个净室 archive，防止最终 ELF 同时链接多个库掩盖反向引用。保留 `-ffp-contract=off`、静链与两制品发布方式。 [现行 CMake](/home/prologue/src/engine/CMakeLists.txt:30) · [实际执行依赖](/home/prologue/src/engine/adapters/sglang/serving.cpp:18) · [逐头审计](/home/prologue/src/engine/tests/header_audit.cmake:11)

**F02 [Must Fix] · 将真实 Stage 1 API 和诊断做成可编译契约。**  
**靶点** `N:167,343–346`，`C:90,188,238`，`A:130,136`，`S:120–179`。  
**证据与失效链路** 真实 API 是 `visible_reachability(const vector<vector<size_t>>&, span<const size_t>)`，Carbon 的 `doc.root()` 也不存在。Stage 1 用 `root_view` 读取具名 owning `JsonDocument`，`checked_add`/`checked_mul` 接指针路径并抛 `DiagnosticError`。当前 `floor_divide`、`modulo` 是 `expression.cpp` 内部实现，没有 Neon 所列公开 `checked_floor_div`/`checked_mod`，也没有 Carbon 的 `checked_*_i64`。这些原样入签名会导致编译失败。Sol 的示意将只前向声明的 ID 与 `TemplateGap` 当作值成员或 variant 分支，也不能直接作为头文件。  
**冻结条款** 公共 API 用已有 `StructuredValue`、`root_view`、`ErrorCode`、`Result<T>`，声明顺序以最小 TU 可编译为准。新增 `unsupported_abi`、`unsupported_version`、`ambiguous_template`、`unauthorized_rebinding` 的双端拼写。现行 `invalid_reference`、`overflow`、`limit` 等保真，查询业务缺口保留现役可消费状态。扩展诊断时覆盖真实 CLI、`serve`/`serve-batch` 和局部工具。 [现有 JSON API](/home/prologue/src/engine/core/contracts/json.hpp:149) · [诊断定义](/home/prologue/src/engine/core/contracts/diagnostic.hpp:11) · [受检运算](/home/prologue/src/engine/core/contracts/checked_duration.hpp:10) · [现有内部整除](/home/prologue/src/engine/core/contracts/expression.cpp:53)

**F03 [Must Fix] · 五层内容地址和存储清单须共享唯一正文。**  
**靶点** `N:163–306,314–325,368–371`，`C:115–140,142–178`，`A:117–134`，`S:185–202,208`。  
**证据与失效链路** `BP:695–701` 的 Definition、Frame、Entry、Library 字段与 Neon 所列顶层、位置化端口和帧数组不一致。Neon 的 Entry 合并键还遗漏 Guard，两个同帧、同 branch、互补 Guard 的候选可能合并时丢一段适用域。Carbon 的 Definition 顶层又加入 `role/implementation/fixed`，需要为这些真实语义指定合法具型落点，避免两种“v2”正文。Astra 的 `manifest` 可通过现有非空 `kind` 校验，技术上可行；与 Stage 6 业务清单共用该域没有必要。Sol 同时提议单文件对象和分片解析，但没有冻结统一存储描述。  
**冻结条款** 采用蓝图五层和九字段 Interface，实施所需实现或常量语义放在明确的 IR 或绑定层。对象地址复用 `template/interface/template-frame`，Entry/Library 如需地址以带 `kind` 的 `shared` 计算。按完整规范 Entry 正文合并，资格和来源存索引。分片解析与单文件读取共用同一个对象验证器。校验全部对象的版本、字段、地址和引用，未引用的旧字段同样拒收。同 ID 异正文报 `conflict`。两端 Stage 1 域与黄金向量继续全绿。 [五层正文](/home/prologue/docs/multi-agent-worflow-20261130/global-blueprint.md:693) · [现有 Python 域约束](/home/prologue/src/python/prologue/common/io.py:195)

**F04 [Must Fix] · 四向闭包的风险在共事件和丢边界，基线已能求四向。**  
**靶点** `N:236–241,313–325`，`C:19–20,165–169`，`A:138–156`，`S:211–217`。  
**证据与失效链路** `E/core/templates/interface.cpp:35–56` 已用 `visible_reachability` 遍历整个可见顶点集合。Carbon 所称现行 `InputReachability` 只认 input→output 与源码不符。现行组合的具体风险在 `:45–48`，子端点找不到时会跳过其边。另若 `i`、`out` 两名合法共享实际事件 `7`，Neon 逐端口传 `[7,7]` 会被 `reachability.cpp:18–21` 拒绝。按 `in:`、`out:` 分名只修复名称冲突。  
**冻结条款** 先收集具名端口到事件等价类，唯一化 visible 列表，再把可达投回具名 `{from_boundary,to_boundary}`。子边界须完整映射。属于同一事件的称谓可粘合，真实子路径被粘合成自环则拒绝。父端点 `b→a` 下，叶 `i→a→b` 必拒，`i→a,i→b` 通过，本轮以独立传递闭包复算了该反例。加测四向、同事件双名、缺子出口和两子图组合后成环。 [现有组合](/home/prologue/src/engine/core/templates/interface.cpp:35) · [Stage 1 可达实现](/home/prologue/src/engine/core/graph/reachability.cpp:10) · [MF-04 向量](/home/prologue/docs/multi-agent-worflow-20261130/global-blueprint.md:701)

**F05 [Must Fix] · Guard 相交要有共同合法调用，算术定义域和实例等价分别证明。**  
**靶点** `N:337–354,574–578`，`C:188–204`，`A:193–202`，`S:221–233`。  
**证据与失效链路** Neon 以帧 ID 不同即报歧义，违背 BP:705。两个帧可因私有命名不同而展开为同一具名语义。反例 `2x+2y=1` 的实数松弛可行，整数域无解，逐轴区间交或抽样不能裁决。Carbon 的现役迁移项必要，但 `aligned + tail == tokens` 与 `0 <= tail < page_size` 仍不足以验证 aligned 可由页大小整除。例如 `tokens=17,page_size=16,aligned=4,tail=13` 满足两式。把正维度乘积改写为布尔谓词也仅在已声明合法且受检形状域内等价，旧表达式会在溢出时拒绝。Sol 的有限域搜索没有明确约束成员归约、别名和实际父接口的联合可实现性。  
**冻结条款** 采用有界枚举、区间和常系数线性关系。将分页和形状计算提到具型生产边缘，按真实参数重算并受检，Guard 读取已验证事实。先验证系数、部分和和 bool 树的算术定义域，再对联合合法调用做整数见证搜索。证明预算耗尽记 `unproven_template`。同点存在可观察语义差异才报歧义。同点等价选最小 `(DefinitionId,FrameId,EntryId)` 并保留来源。固定程序同一性走快路径，其他情况需要可检证据，不必先引入通用求解器或无界图同构。 [真实 gather Guard](/home/prologue/src/python/prologue/integrations/runtimes/pytorch/capture.py:217) · [真实分页 Guard](/home/prologue/src/python/prologue/integrations/frameworks/sglang/shared/resources.py:29) · [表达式溢出语义](/home/prologue/src/engine/core/contracts/expression.cpp:159) · [蓝图选择规则](/home/prologue/docs/multi-agent-worflow-20261130/global-blueprint.md:703)

**F06 [Must Fix] · 同 worker 合并也要验证闭合、权限与原发布事务。**  
**靶点** `N:21,270–299,356–371`，`C:58,195–200`，`A:38,49–57,204–216,360–361`，`S:207,235–247`。  
**证据与失效链路** `P/host/libraries/templates.py:70–104` 的合并限定 acquisition mode、目标 worker 和来源，`:116–139` 会重查原 query 和 observation。仅按 `(domain,local_domain,rank)` 集合并会接受未独立资格的候选，甚至让有局部叶的来源被当作 worker 初始化。Neon 证书中的 `permissions_subset:true` 和成员数不能证明实际参与许可，`state_slot_map` 还丢 `owner_scope`。Carbon 和 Sol 分别说明了目标权限，但未像 Astra 明确以来源可委托权和逐跳交集限定授权。基线 `E/core/templates/local.cpp:39–65` 会预先排除一切 KV/slot 访问，保留该筛选会误拒蓝图合法只读叶，直接去除而未补证则会越权。  
**冻结条款** 按 `N_needed ⊆ C_granted ⊆ S_delegable ∩ T_actual` 复验完整三元组，逐跳取交集，资源按已声明 alias class 折叠后双射，核验页池代际、实际参与集和方向。保留真实初始化资格和已覆盖查询的独立证据。指定叶导入失败须报错，不得当作跳过成功。`TemplatePublication → link-templates → import_closed → query-template → LibraryStore.publish` 用同批路径，保持 expected base、重复发布幂等和同卷候选发布。对已硬链接对象只做原子替换或新建，禁止原位写。测试结构成功后成本失败、第二个叶越权、并发 base 变化，均保持旧库可用。 [当前增量生产](/home/prologue/src/python/prologue/host/libraries/templates.py:70) · [旧叶筛选](/home/prologue/src/engine/core/templates/local.cpp:39) · [实际原子提交](/home/prologue/src/python/prologue/host/libraries/store.py:48)

**F07 [Must Fix] · `map_members` 不能从一次样本推出全域因果、空值或任意 K。**  
**靶点** `N:318,327–335,537–539,569–573`，`C:208–239`，`A:156,171–181`，`S:249–278`。  
**证据与失效链路** `N:333` 默认 `max=0` 与 BP:735 的空 optional 冲突，空 `all/any` 也需明确。Neon 从同形样本间没有相邻边推断并行，可能丢掉状态或共享资源次序。Neon 与 Carbon 都无条件加入空 map 的 entry→exit 边。如果某端口路径由非空成员的实际工作建立，给零成员补该边会凭空改变父图因果。上游 `U/disaggregation/decode_schedule_batch_mixin.py:39–56,65–75,77–108,110` 将批级分配、逐成员更新和后置事实分开。一次 K=1 或 K=2 无法证明任意 K 和未见过的 grammar/retraction 组合。Carbon 的内嵌 `body_frame` 还需与 Frame/Definition 权责对齐。Sol 虽分批级效果，尚未明确任一 InterfaceId 的可见保证必须在全部适用 Guard 输入中成立。  
**冻结条款** 使用 BP 的 `map_members{input,member_slot,index_slot,body,results,reductions}`。只从原生批前、成员、批后证据生成，明确已有相邻边、成员共享写的顺序或归约许可。空序列为 `count/sum=0,all=true,any=false,min/max=null`，零隐式宿主、设备、传输和状态效果。空控制边来自原生证据或显式外层语义。若空/非空可见接口确实不同，以可证 Guard 划分而非伪造保序边。按原生下标左折叠，`[INT64_MAX,1,-1]` 必溢出。固定 prebuilt 三动作的真实边界，不以逐 K 条件攀附泛化。 [原生 prebuilt prepare](/home/prologue/third_party/sglang/python/sglang/srt/disaggregation/decode_schedule_batch_mixin.py:25) · [原生结果路径](/home/prologue/third_party/sglang/python/sglang/srt/managers/scheduler_components/batch_result_processor.py:82) · [BP:735](/home/prologue/docs/multi-agent-worflow-20261130/global-blueprint.md:735)

**F08 [Must Fix] · `WorkCosts` 匹配旧完整正文，保留 ordinal 仍不足以保留价。**  
**靶点** `N:40,305–307`，`C:57,236`，`A:42,56,395`，`S:209,365`。  
**证据与失效链路** `E/core/performance/work_costs.cpp:18–30,93–160` 先验旧顶层字段和旧 domain，再以完整 `nlohmann::json` definition 正文为键，最后按 `interval` 查模型。Neon 的 `legacy_json(definition->document())` 只改变表示类型。Carbon 的 `["graph"]["work"]` 只修读入口。Astra 的稠密映射只修位置。即使仅把原正文省略的 `repeat_count=1` 写成显式 `1`，两个键已不相等。Sol 假定从 v2 可以重建旧正文，但没有证明 v2 仍区分旧实现标识、固定槽、子合同、域和 ordinal。`E/tests/stage1.py:1039–1051` 从新模板动态构造同一成本键，若两端同时改错也能得到 `20ns`。  
**冻结条款** 在 performance 边缘保留一次明确的旧成本投影，锁定现役 `(domain,old_definition,interval,phase,operand)`。编译时保留经验证的对应依据，按来源与绑定生成 ID、工作槽到旧 ordinal 的映射，不用新摘要或排序反猜。可表达的旧语义保留精确键，新结构只有在独立物理声明、几何、区间与绑定都可证时复用，否则走现行缺口。以固定 `f201084` 旧资产黄金值检验同一已资格模型仍命中，并测两个区间有不同价、跨 rank 域、`repeat_count=1` 省略和 `2` 乘一次。`work-identities` 三个调用、固定图、`cost-points`、拟合、replenishment、modeled serving 与本地工具均验。 [旧正文序列化](/home/prologue/src/engine/core/templates/library.cpp:250) · [实际完整键查找](/home/prologue/src/engine/core/performance/work_costs.cpp:93) · [基线动态 fixture](/home/prologue/src/engine/tests/stage1.py:1039)

### 包 B｜共享声明、打包与 MF-01

**F09 [Must Fix] · 四类通信规则和设备能力须保持不同的判据。**  
**靶点** `N:80–101,147–148,605–606`，`C:257–261,332–333`，`A:231,238–245`，`S:293–295`。  
**证据与失效链路** Neon 的表缺 `quant_all_reduce`、`all_to_all_single`、`dispatch/combine`，随后又把 `transfer` 并入 uniform，直接违反 BP:727。基线 C++ 的七项 uniform 与专家、split 分支在 `E/adapters/sglang/templates.cpp:24–40`，Python 当前在 `AS/host/services.py:108–109` 将 transfer 混入 uniform。声明相同分类只是第一步。例如 all-to-all 的两端总量都为 4，仍可能存在 `send[0,1]=3`、`recv[1,0]=2` 的错配。P2P 两端的唯一匹配、方向和字节数也不能靠 uniform 形状检查得到。  
**冻结条款** 固定 `8 uniform / 3 split / 2 expert / 1 transfer`。两端使用同一分类表，同 operation 按相应角色验证 dtype、形状、实际参与与方向。split 逐对核对，expert 保留真实 routes，P2P 匹配相应发送接收与字节。保留 `AS/host/services.py:198–201` 对 SDK buffer 方向的解释。注册 token 仅开通词法资格，实际原语能力继续由 profile 和证据判定。 [蓝图词表](/home/prologue/docs/multi-agent-worflow-20261130/global-blueprint.md:725) · [当前 C++ 分类](/home/prologue/src/engine/adapters/sglang/templates.cpp:24) · [当前 Python 分类](/home/prologue/src/python/prologue/integrations/platforms/ascend/host/services.py:108)

**F10 [Must Fix] · opcode、signal 和动作表须按真实阶段及生产入口闭合。**  
**靶点** `N:60–144`，`C:243–256,262–264`，`A:222–236`，`S:282–295`。  
**证据与失效链路** Neon 用 `actions/collectives` 替换蓝图的闭表，缺 `framework_protocol_version`，没有完整 control ports、signals、resource 与 IPC。Carbon 的 `worker_hello/begin_turn/emit_action/complete_turn/reset_job` 与 BP:763 的 `hello/advance/await_progress/reset/teardown` 不同；其 `control_ports.use` 漏 `signal`，还将 `transfer.complete`、`reservation.ready` 指到 `call.return`。两者实际是各自具名输出端口，见 `SG/observation/kv_evidence.py:248`、`kv_scopes.py:93`。Astra 的分层正确，但 `A:226` 未在闭表登记 Round 1 要求的 `abi_revisions`，`A:234` 的 Stage 2 现役校验还需为 `kv_enqueue/kv_reserve` 及真实 `cpu_post/cpu_wait` 定位接线。Sol 同列两代词表，但尚未区分哪些名称在结构语法、Broker envelope 或引擎管理中合法。  
**冻结条款** `schema_version:2`、`framework_protocol_version` 和单条完整 `abi_revisions` 与蓝图其余闭表一起冻结。`PortUse` 复用现有枚举，state 由具型 operand 表达。信号的发布端口、消费 gate 和每次事件身份分别定义。Stage 2 旧 payload 按实际 `(角色,kind,operation)` 校验，Stage 3 worker 词表只作登记对拍，四管理码由引擎负责。由 `NativeTemplates::describe` 的可发布入口、`SG/control` 实际生产者、`native.cpp` 和 `resources/service.cpp` 消费者生成签收矩阵，含动态拼写。每个在线 token 有正测试与错角色、错方向负例。 [共享契约](/home/prologue/docs/multi-agent-worflow-20261130/global-blueprint.md:721) · [Worker turn 词表](/home/prologue/docs/multi-agent-worflow-20261130/global-blueprint.md:761) · [现役控制分派](/home/prologue/src/engine/core/serving/controller/native.cpp:343) · [PD signal 实际端口](/home/prologue/src/python/prologue/integrations/frameworks/sglang/observation/kv_evidence.py:248)

**F11 [Must Fix] · 安装态必须核对真实资源位置及原始字节。**  
**靶点** `N:407–414,420–431,599–604`，`C:85–90,266–270,330–331`，`A:249–257`，`S:297–303`。  
**证据与失效链路** 采集镜像在 `/opt/prologue/collector` 安装相对路径声明的 wheel，再删源码目录。Neon 把文件 COPY 到 `/tmp/prologue/shared`，Carbon 放到 `/tmp/prologue-worker/src/shared`，二者未同步改变构建工作目录，照表实施均会造成 wheel 找不到相对文件。control 在 `docker/images/control/Dockerfile:7` 卸载采集 distribution，之后仅从 `/opt/prologue/control` 载入。首个文件存在即返回的 loader 会被旧 `sys.prefix` 资源遮蔽。Astra 的源码相对链接正确定位 `src/shared`，但 sdist 需确保实际包含目标资源并能重建。仅读 canonical SHA 或构建 Dockerfile 文本无法发现原始末尾换行或安装资源问题。  
**冻结条款** 采用 Astra 单一包内资源 accessor。仓内仅一个真源，源码和 editable 指向该文件，wheel 和两个镜像装实体字节。sdist 明确包含目标并在外部重建验证。CMake 用带长度的 HEX 字节数组，登记生成模板、文件依赖与 build ID。源码、editable、独立 wheel、sdist 重建 wheel、采集镜像、控制镜像及两个 ELF 均比字节长度、raw SHA 与 canonical `shared` ID。普通模型缺失与安装路径漂移必须失败。MF-01 同时验目录读者，固定 raw SHA 为 `671453e4faad5240c268606666fd61295527c3386cf5cf0165b8c94900298199`，现有成本生成头和解码器不迁移。 [采集安装上下文](/home/prologue/docker/images/sglang/Dockerfile:41) · [控制安装与加载路径](/home/prologue/docker/images/control/Dockerfile:7) · [现有成本目录](/home/prologue/src/python/prologue/host/performance/registry.py:114)

### 包 C｜ABI、PP 与分配器

**F12 [Must Fix] · PP 外包可以数到接收次数，Neon 的快照却发布了错误的当前槽事实。**  
**靶点** `N:463–529,609–614`，`C:286–296,339–341`，`A:271,286–304`，`S:317–330`。  
**证据与失效链路** `U/managers/scheduler_pp_mixin.py` 普通 PP 在 `:101` receive、`:113` 赋 `cur_batch`，PD prefill 在 `:235` receive、`:250–255` 选批并 DP 同步后赋值，PD decode 在 `:381` receive、`:401–405` 赋值。固定循环确实每槽接收一次，因此严格限定到这些循环的外部 receive 计数可以恢复槽序。`N:513–529` 在 receive 读 `cur_batch`，此时仍是上槽值，本轮用前两槽 `[B,None]` 复现得到 `[False,True]` 而非 `[True,False]`。`_pp_launch_batch` 只出现于有批路径，不能恢复空槽或证明空轮已收尾。Carbon 增加选批返回点，但绑定到 prefill 的 `get_new_batch_prefill` 会漏 DP 同步把 `None` 变成实际 idle batch 的情况。  
**冻结条款** 采用构建期静态 patch，把 `{round,slot,loop_size}` 在原生 `95/223/368` 进入每槽时发布，在 `113/255/405` 最终赋值后发布 `has_batch`，原槽提交结束后推进。接收阶段只读取前三个已知字段。空槽与实际对象存在但 `reqs=[]` 分开记录。`L=pp_size+pp_async_batch_depth`，异常关闭上下文并登记 aborted，rank 不强制逐槽有批值一致。保留 Neon 的 `launch(mb_id)` 作为交叉断言。实际 CPU 标本须覆盖末槽旧任务退休、连续空轮、PD prebuilt 和异步深度。 [三个原生循环](/home/prologue/third_party/sglang/python/sglang/srt/managers/scheduler_pp_mixin.py:95) · [PD prefill 同步后选批](/home/prologue/third_party/sglang/python/sglang/srt/managers/scheduler_pp_mixin.py:249) · [PD decode 选批](/home/prologue/third_party/sglang/python/sglang/srt/managers/scheduler_pp_mixin.py:400) · [同步与 idle batch](/home/prologue/third_party/sglang/python/sglang/srt/managers/scheduler_components/dp_attn.py:286)

**F13 [Must Fix] · Carbon 的分配器包装切点不存在，Neon 的整函数替换缺完整等价保证。**  
**靶点** `N:437–460,607–609`，`C:280–285,336–338`，`A:265,273–281`，`S:313,334–340`。  
**证据与失效链路** `U/mem_cache/allocator/paged.py:45–103` 的 `alloc_extend_naive` 是模块函数，签名 `(prefix_lens, seq_lens, last_loc, free_pages, out_indices, page_size, device)`。本轮对固定文件做 AST 核查，函数没有 `self.alloc` 调用。真实 `U/hardware_backend/npu/allocator_npu.py:54–98` 先验容量，再按新增页 `<200` 决定 kernel 或调用朴素函数。Carbon 的 owner 和拦截切点会失败，重新构造结果也无法见证执行中的逐成员分支。Neon 正确保留 `num1/num2/num3` 和 `continue`，整函数静态重写在 Python 语义上可行，但它还需完整重现 `U/mem_cache/common.py:465–530` 的驱逐、请求槽、DSV4、回写、异常及部署下的 hook 别名。仅测页索引最终相等不检验这些副作用或原生调用次序。两个数量级加速为未经证实的估计。  
**冻结条款** 固定源码副本只在 `common.py:488–491` 的真实 prefix 表达式、`paged.py:67,75,86,99` 的成员与实写，以及确需记录的 dispatch/prebuilt 边界插回调。原操作只执行一次。保持两次 `continue`、容量失败、已写范围和 scope 清理。严格区分可推导几何与已见证的执行。测试实际补丁，独立预期设空/非空 prefix、三个 naive part、阈值两侧及异常。CPU 见证只资格化调用边界。 [实际 prefix 构造](/home/prologue/third_party/sglang/python/sglang/srt/mem_cache/common.py:454) · [实际模块函数](/home/prologue/third_party/sglang/python/sglang/srt/mem_cache/allocator/paged.py:45) · [实际平台 dispatch](/home/prologue/third_party/sglang/python/sglang/srt/hardware_backend/npu/allocator_npu.py:54)

**F14 [Must Fix] · ABI 必须验证已加载制品，清理 alias 与页协议须接完消费者。**  
**靶点** `N:64–77,149,445–459,531–536`，`C:278,298–302`，`A:263–265,310,326`，`S:309–315,339`。  
**证据与失效链路** `SG/abi/registry.py:21–29` 目前接受默认、前缀和 alias。只核对 `abi().revision` 或参数名无法识别环境变量声明正确但加载不同源码的情况。`SG/control/workers.py:322–343` 在全部 hook 注册后走 `HookTable.apply(indexed=True)`。清掉 alias 扫描之前，要覆盖 `U/managers/schedule_batch.py:88,2051` 的 `alloc_for_extend` 别名和 allocator `__init__.py:6`、`allocator_npu.py:7,84` 的真实路径，否则补丁以外还保留的外层采集 hook 可能失效。`pages.free` 的目的队列为空与否不改变该 native 分支，但基类 `paged.py:261–272` 与平台 override `allocator_npu.py:139–155` 的 CPU/回设备动作确实不同。Carbon 的同一 `.cpu() → unique → to → cat()` 概括不适用于基类、空输入和 grouped。Neon 可先丢弃旧 bool 仍运行，但承诺彻底去除伪分支时，`service.cpp:159–168` 和 `kv_pool.cpp:144–153` 返回的专用瞬态事实仍需清理。  
**冻结条款** 配置标签可以明确解析成完整 SHA，运行身份只接受与固定构建副本、补丁 ID、已加载模块来源和必需 owner/alias/签名均匹配的完整身份。任一失败在业务 hook 前报 `unsupported_abi`。回调以 scheduler/session/epoch 绑定，异常时清理。只有证明现役别名都接通才撤其通用传播。释放链同批清掉瞬态 bool 的生产及消费，保持 `release_tokens`、实际页计数、group flush、`page_reuse` 和平台真实拷贝；CPU 用同源输入对照空/非空目标、真实分组与两类复用次序。 [现有 ABI 查找](/home/prologue/src/python/prologue/integrations/frameworks/sglang/abi/registry.py:21) · [既有 hook 应用点](/home/prologue/src/python/prologue/integrations/frameworks/sglang/control/workers.py:322) · [基类释放](/home/prologue/third_party/sglang/python/sglang/srt/mem_cache/allocator/paged.py:261) · [平台释放](/home/prologue/third_party/sglang/python/sglang/srt/hardware_backend/npu/allocator_npu.py:139) · [旧资源回复](/home/prologue/src/engine/core/serving/resources/service.cpp:159)

### CTest 与 CPU 制品门

**F15 [Must Fix] · Stage 1 fixture 已横跨模板、成本和真实运行路径，改 revision 一行无法完成回归。**  
**靶点** `N:49,305–307,556–557,569–592`，`C:57,308,324–326`，`A:43,361–362`，`S:77–84,365`。  
**证据与失效链路** `E/tests/stage1.py:1022–1036` 实际跑建库、链接和两个局部子命令，`:1039–1074` 读旧模板构造成本、验证重复时长和溢出，`:1075–1082` 读旧 worker header 启动 serving。只改 `:245` 的 fixture revision，会在 `header["definitions"]`、`header["domain"]` 或 `template_sources` 上断链。用新 producer 同时写测试期望又可能掩盖旧成本不兼容。  
**冻结条款** 保留现役三项基线行为，用新模板发布接口迁移输入与 readback。独立冻结旧成本正文及含不同 interval 的资产。负例分别变异未引用模板对象和成本正文，保留旧 Stage 1 的 repeat、溢出、裸机已验证路径。新活增量门跑真实 `LocalLibraryIncrement`、Store、独立来源重编译、薄 `instantiate`、单次与批次 CPU `serve`。三旧命令必须由真实 ELF 返回未知命令，旧字段由真实 decoder 拒绝。 [实仓测试调用](/home/prologue/src/engine/tests/stage1.py:1019) · [原 Stage 1 CTest 注册](/home/prologue/src/engine/CMakeLists.txt:135)

**F16 [Must Fix] · 五项注册和时间预算都要实测，模拟循环或 Dockerfile 检查不能当作制品验收。**  
**靶点** `N:545–556,599–615`，`C:308,330–341`，`A:368–387`，`S:346–354,372–379`。  
**证据与失效链路** 基线 `P/host/cli/self_check.py:8–20` 用机器可读注册、每名称唯一、正则执行和并发 `3`。Neon 改 `5` 后直接给 `<3.5s` 保证，Carbon 把 CPU Torch 或替身留在同一套件但未锁计时边界，均未获得真实工具链证据。Astra 要求实际循环且允许专项收据，须避免让快测读取尚未在当前构建环境生成的镜像收据。Stage 1 verdict 的历史时间可估算余量，无法证明 Stage 2。Fast test 用外部脚本模拟 `cur_batch` 再拿同一值作预期，会漏掉 F12。镜像临时目录结构也不能验证 `pip uninstall` 之后的实际加载。  
**冻结条款** 保持机器注册和 `--parallel 3`，检查五名称及标签，记录 C++ 累计 `<2.0s` 与已构建全量 `<5.0s`。快速门使用实际 ELF/文件/Unix peer、独立手写图和数值向量、正式无 Torch 的 callback 数据通道。实际 patched 三个 loop 在固定 CPU 环境、真实迭代下独立运行，资源由最终 wheel 和两个镜像各自的解释器读回。两项专项及裸机、Ruff、头审计为必过制品门，独立记录重型导入和构建耗时。构建期 patch 和 ELF 门无网；当前完整采集镜像安装脚本有外部 fetch，若做无网镜像重建须预置并校验固定输入。 [实际 self-check](/home/prologue/src/python/prologue/host/cli/self_check.py:8) · [Stage 1 时间收据](/home/prologue/docs/multi-agent-worflow-20261130/stages/stage-01/verdict.md:26) · [当前采集镜像安装脚本](/home/prologue/docker/images/sglang/install_sglang.sh:16) · [权威制品门](/home/prologue/docs/multi-agent-worflow-20261130/global-blueprint.md:950)

## 3. 同行亮点与 Sol 自我校准

### Neon

- **吸收 `N:509–511,525,528` 的 launch 槽号校验。** `U/managers/scheduler_pp_mixin.py` 公开 `_pp_launch_batch(mb_id,...)`，可用实际参数独立核对显式上下文。`S:328–330` 只有 begin/selected/end，应加入此断言，覆盖有批路径，两者互证。 [原生 PP loop](/home/prologue/third_party/sglang/python/sglang/srt/managers/scheduler_pp_mixin.py:110)
- **吸收 `N:453–458` 对朴素 allocator `continue` 的硬约束。** `S:337` 概括为实际执行才发事实，应明确正常早退也完成成员 scope，第二、第三分支不得因运行期重算被错误记录。这个要求可随实际补丁的异常退出测试交付。 [朴素成员循环](/home/prologue/third_party/sglang/python/sglang/srt/mem_cache/allocator/paged.py:67)

### Carbon

- **吸收 `C:21–23,190–192` 的现役 Guard 生产者盘点。** `S:221–233` 只有通用语法，未点出 gather 的形状积以及 cache/prefix 的余数/对齐。把 `capture.py:218–222` 与 `SG/shared/resources.py:31–38,270–272` 列为同批生产迁移，并加入 F05 的受检等价和派生量重算。 [当前 gather](/home/prologue/src/python/prologue/integrations/runtimes/pytorch/capture.py:218) · [当前 cache Guard](/home/prologue/src/python/prologue/integrations/frameworks/sglang/shared/resources.py:31)
- **吸收 `C:52–56,74–82` 的小目标拆法。** Carbon 主动将执行组装下沉并继续用单个遗留 core。`S:90–107` 的三旧层再拆没有净室验收收益，应删除该要求。转换仅由旧 serving 消费侧拥有，模板与适配库保持单向依赖。 [真实 CMake](/home/prologue/src/engine/CMakeLists.txt:30)

### Astra

- **吸收 `A:146–156,208–216,360–361` 的组合和授权证明。** 共事件、缺子边界、空 map 的接口不变量，以及跨两次导入权限衰减都比 `S:211–217,235–247,278` 更完整。尤其同名两槽不能互补，接收者与来源权限都要核验，不能由证书声明“已授权”。 [蓝图因果与状态向量](/home/prologue/docs/multi-agent-worflow-20261130/global-blueprint.md:701)
- **吸收 `A:253–257` 的资源单入口和制品对拍。** `S:299–301` 在两种镜像、metadata 和 editable 间分支，可用包内资源接口缩减。补足 sdist 目标与镜像 COPY 的实体验证。吸收 `A:370–377` 的实际原生循环与预加载符号证据，但不要求每个快测重复加载重量依赖。 [现有控制镜像目录](/home/prologue/docker/images/control/Dockerfile:9)

Sol 还应修订 `S:209,365` 的旧正文可逆假定，改成按 F08 明确建立对应证据与静态旧资产验收。`S:120–179` 的示意需替换为按真实依赖顺序编译的头文件。`S:221–233` 不强制展开为可能指数膨胀的 DNF，保留有界 bool 树、精确见证及未知态。`S:282–295` 移除额外的 `PortUse::state` 语义，把运行前可选事实与完整 slot 记录分开，避免早期读者把未知 `has_batch` 当成 `false`。

## 4. 给 `coordinator` 的最小冻结清单

### 包 A

- 净室目标只有 contracts、graph、templates 和 sglang 适配库的单向链。会话组装只在遗留消费侧。逐头、逐 TU、link interface、独立链接四项全过。
- 五层模板只有一个 v2 正文验证器。固定 `template/interface/template-frame` 及需要时带标签的 `shared`。四向可达、共事件、完整子边界、权限衰减、空 map 和 Guard 共同见证都是硬判据。
- 生产 `import_closed` 接管活增量并保持独立资格、expected base 和失败后的旧库可用性。三旧命令、`ObservedBranch`、`supplement.cpp`、模板 `families.cpp` 全程删除。SI-06、局部工具、Stage 3/4/5/6 现役入口保留。
- Stage 5 旧键由 performance 边缘按已证对应投影。固定旧资产测匹配、不同 interval、跨域及逐项舍入后乘一次。新 map 无对应证据时进入正常缺口。

### 包 B

- 共享闭表只取一份原始文件，固定完整 revision、真实动作/端口、signal gate、资源与阶段标明的 opcode。十四项 collective 按四类验证，P2P 结构名称唯一为 `transfer`。
- CMake、根 wheel、editable、采集和控制从同一真源获得精确字节。验两份 ELF、隔离 wheel、sdist 重建 wheel、两个最终镜像的 raw SHA 和 `shared` ID。MF-01 校验原文件哈希、嵌入、解码和现役成本读者。

### 包 C

- 仅在固定 SGLang 构建副本内应用最小静态补丁。验证原始/补丁后文件、完整 revision、平台能力、已加载模块、owner/alias 及回调签名。所有进程在首个业务 hook 前完成握手。
- 三条 PP 路径以原生槽 begin、最终 selected、原生 slot end 发布，空槽推进，早期 ingress 不读取未来事实，launch 槽号辅助对账。保留 async depth、pending work 和异常收尾。
- 分配器与 prebuilt 只在真实 prefix、成员循环、分支、批前和批后边界取证。清除瞬态空容器分支和旧 AST/exec、trace、栈窥探。保留分组、物理拷贝、页重用、实际成员与页代际。

### CTest 与 Build Receipt

- `stage1_codec_digest`、`stage1_graph_trace`、`stage1_native_runner`、`stage2_template_closure`、`stage2_sglang_contract` 注册名称和必需标签机器可验。已构建 Release C++ 累计 `<2.0s`，完整 `self-check` 墙钟 `<5.0s`。独立小图、整数、页表和固定旧资产提供预期，真实 CLI、文件及 Unix peer 提供接口证据。
- 收据附无网零警告构建、两份静态 AArch64 ELF 的 `readelf` 和 SHA、同 SHA 的 openEuler 裸机运行、真实固定版 CPU 回调矩阵、两个最终镜像的资源读取、五套 CTest 原始结果与时间、旧行为和删除扫描、Ruff、导入图及头审计。

本轮只读核对了三份同行方案、两处提交、现役调用、成本哈希，并独立复算了 PP 过期槽值、叶组合环、整数 Guard 和分配器签名反例，使用 **0 卡秒**。静态补丁运行、最终 wheel 与镜像安装、双 ELF 和五套 CTest 实际耗时仍待构建收据验证。