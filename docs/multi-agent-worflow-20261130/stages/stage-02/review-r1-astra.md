# Stage 2 Step 4 · Round 1 独立盲审报告

**审查人 `reviewer-astra`　｜　门控评级 D　｜　建议退回 Step 3 修复后复验**

| Must Fix | Should Improve | Nice to Have | Leave Alone |
|---:|---:|---:|---:|
| 8 | 3 | 0 | 0 |

当前 Release 可以读回一份把两个候选声明为 `disjoint` 的库，随后又对同一合法调用报 `ambiguous_template`。另一份库只改变子帧守卫，四张对象表及入口摘要逐字节相同，`instantiate` 却从完成图构造变为拒绝调用。现有预构建夹具还给出了第三个独立反例：同一接口同时代表空图的入口出口共锚，以及非空图的入口到出口正长路径。这三项分别破坏选择资格、内容身份和父子图组合，已足以阻断放行。

审查基线为 `f201084f3a7b192400c4d9ccda715006491735f3`，SGLang 为 `4e155ecc31af486c2878af4943a41c8378f69525`。在允许审查的路径内，工作树与构建回执的 94 项清单逐项相符，共 69 项修改、4 项删除、21 项新增。子模块工作树干净。本轮零仓库写入，报告以本答复交付。[Stage 2 定案](/home/prologue/docs/multi-agent-worflow-20261130/stages/stage-02/spec.md) · [构建回执](/home/prologue/docs/multi-agent-worflow-20261130/stages/stage-02/build-receipt.md) · [评级契约](/home/prologue/docs/review-contract.md:243)

## 一、十条定案核验矩阵

| Clause | 状态 | 源码、关键不变量与本机证据 |
|---|---|---|
| 1　净室编译与装配 | 通过本轮制品核验 | 从源码独立枚举 25 个头、27 个 TU，与逐文件 `-H` 记录的集合完全相等。记录中禁用 include 与 warning 均为零。两个消费者的实际 Ninja 链接项均无 `prologue_core`。运行期会话装配在消费侧。未重编。[CMake](/home/prologue/src/engine/CMakeLists.txt:135) · [逐文件审计](/home/prologue/src/engine/tests/header_audit.cmake:11) · [会话装配](/home/prologue/src/engine/core/serving/sglang_session.cpp:50) |
| 2　删旧与具型缺口 | 主路径通过，映射输入有例外 | 三个旧命令均由当前 ELF 报 `unknown command`。旧命令名在所扫现役目录中仅命中负例。两端 14 个错误码名称集合相等。`missing_root` 对根 guard、子 guard、根 state 分别返回 `True/False/False`。缺少映射输入时选择和展开仍会分歧，见 ASTRA-07。[选择结果](/home/prologue/src/engine/core/templates/selection.hpp:27) · [补采判定](/home/prologue/src/python/prologue/host/acquisition/rules.py:50) |
| 3　五层寻址与 MF-01 | 未通过 | `template`、`interface`、`template_frame` 与带 `kind` 的 manifest 已分域；子守卫脱离地址，Python 可消费与对象不同的旧正文。冻结成本样本则保留完整定义和 interval，旧资产的两价与受检乘法得到交叉核验。见 ASTRA-02、04。[对象构造](/home/prologue/src/engine/core/templates/identity.cpp:35) · [成本查找](/home/prologue/src/engine/core/performance/work_costs.cpp:139) |
| 4　共锚与四向可达 | 普通子图通过；映射子图未通过 | 独立小图含同名异向 `p` 和同事件同向输入 `q`。加入父边 `b→a` 后，Release 拒绝有 `a→b` 的叶，允许没有该边的叶完成语义检查；不存在的子端点报 `invalid_reference`。实际 `prebuilt_prepare` 的成员路径没有进入接口，见 ASTRA-01。[子边界构造](/home/prologue/src/engine/core/templates/interface.cpp:37) · [具名投影](/home/prologue/src/engine/core/templates/identity.cpp:142) |
| 5　线性 Guard 与四态裁决 | 未通过 | 已验证动态乘法、`mod`、`floor_div` 拒绝，系数溢出有类型；整数奇偶空交和超预算样本分别可按 `disjoint`、`unproven_template` 读回。公开调用省略固定参数时，静态证明域错误，见 ASTRA-03。Gather 684 个小几何与旧乘积谓词一致，分页 270 组满足精确商余关系。[求解器](/home/prologue/src/engine/core/templates/guard.cpp:115) · [候选资格](/home/prologue/src/engine/core/templates/selection.cpp:575) |
| 6　逐跳授权与原子发布 | 证书入口未通过；事务有实质测试 | 显式证书路径校验资源别名、权限交集、池代际和通信绑定。实际 serving 跨库导入另有可不生成本跳证书的入口，见 ASTRA-05。事务在锁内检查 `expected`，完成结构与成本后更新 `current.json`；原测试确实检查回滚后的指针字节和原 inode。本轮未重放写事务。[递归校验](/home/prologue/src/engine/core/templates/bindings.cpp:120) · [发布事务](/home/prologue/src/python/prologue/host/libraries/store.py:47) · [回滚断言](/home/prologue/src/engine/tests/stage2.py:844) |
| 7　符号成员与空序列 | 未通过 | 原生成员分支在 CPU 上跑过 `K=0/1/2/4`。六个空归约符合定案；`[INT64_MAX,1,-1]` 由当前 ELF 报 `overflow`。分段成员与外层成员不相等时，空映射仍可执行工作。查询也可接受缺失的映射输入。见 ASTRA-06、07、11。[归约](/home/prologue/src/engine/core/templates/member_map.cpp:28) · [展开](/home/prologue/src/engine/core/templates/instance.cpp:105) |
| 8　九键和跨制品字节 | 字节通过；闭表未通过 | 两个 ELF 各含一份完整真源字节。源码、sdist、wheel、安装副本和 control payload 一致。仓库外空目录测试通过。集合分类为 `8/3/2/1`，两类信号正反时点均符合。畸形端口在两端的接受集合不同，见 ASTRA-08。[C++ 契约](/home/prologue/src/engine/adapters/sglang/contract.cpp:58) · [Python 契约](/home/prologue/src/python/prologue/common/sglang_contract.py:92) |
| 9　离线补丁与原生切点 | CPU 行为通过；诊断与可移植性有缺陷 | 六个文件的补丁前、后 SHA 全部吻合。三条真实 PP 循环共核对 117 个槽位，另测了 MLP sync 改变最终批次以及异常清理。分配器 199/200、两处早退和非分组释放路径均有 CPU 实测。ABI 缺少 owner 时泄出 `AttributeError`，补丁器绑定三个绝对路径，见 ASTRA-09、10。[补丁](/home/prologue/src/python/prologue/integrations/frameworks/sglang/abi/patch_4e155ecc.py:51) · [槽位回调](/home/prologue/src/python/prologue/integrations/frameworks/sglang/abi/native_callbacks.py:63) |
| 10　独立预言机与卫生门 | 注册及卫生通过；覆盖不足以放行 | 五套测试各注册一次。`ruff` 通过，所扫源码、示例和 Docker 目录 `.pyc` 为零。现有 BFS、冻结资产和 inode 断言有独立判别力；成员用例总令两种成员数组相等，链接冒烟仅给一个源库，均错过实际缺陷。本机动态测试程序缺所需 `GLIBCXX`，未独立重测全套墙钟。[测试门](/home/prologue/src/python/prologue/host/cli/self_check.py:8) · [成员预言机](/home/prologue/src/engine/tests/stage2.py:601) · [链接冒烟](/home/prologue/src/engine/tests/stage2.py:722) |

## 二、九维质量评估

| 维度 | 评级 | 判断 |
|---|:---:|---|
| D1 目标与问题定义 | A | 用内容身份约束复用，以可见因果约束组合，以原生切点保留运行行为。三个目标均有可执行的判据。 |
| D2 能力完备性 | D | 编译、发布、查询、展开都能单独工作；同一输入沿相邻阶段不能稳定获得相容结果。 |
| D3 原理与方案 | C | 线性整数片段和有界证明可行。当前证明使用补全后的内部参数空间，公开调用却允许省略固定参数。 |
| D4 架构与抽象 | D | 净室依赖方向清晰。寻址对象、旧投影和 serving shard 同时承担行为解释，且校验强度不同。 |
| D5 语义正确性 | D | 当前 Release 有同址异行为、假不相交和空成员执行工作三个直接反例。 |
| D6 实现质量 | C | 受检算术、类型化缺口、PP `finally` 均可局部验证。成员基数和资格条件在多处重复解释。 |
| D7 非功能性 | C | 静态交付与包资源定位可靠；逐成员观测实测为二次扫描，补丁部署依赖构建路径。 |
| D8 演进性 | C | 共享资源已集中。增加一个子资格条件或新增一种端口组合，仍要求多个独立读端同步维护语义。 |
| D9 验证可信度 | C | L1–L4 有真实 ELF 和原生循环；L5–L6 有 BFS、摘要和冻结成本；L7 的溢出、空槽有效。L8 的跨表示、跨成员集合、跨库入口边界仍有可复现遗漏。 |

## 三、详细发现

以下将“到达发布”作为明确的实验边界。`query-template`、`instantiate`、`cost-points` 均先计算结果，随后才构造 `Publication`。本轮用内存文件作输入，用 `/proc/self/fd/1` 作只读输出哨点；正常计算进入发布时，工具无法创建同目录临时文件，报 `basic_ios::clear: iostream error`。下文只以此证明前置计算已返回。凡引用输出 JSON 正文，均注明来自已有制品或 Python 实测。[命令分派](/home/prologue/src/engine/tools/commands.cpp:450) · [发布实现](/home/prologue/src/engine/core/legacy/json_io.cpp:179)

### ASTRA-01　空映射与非空映射共用一个错误的可见接口

**Must Fix · Confirmed Defect · Clause 4、7 · D2、D4、D5、D9**

`lower_member_calls` 把连接成员的边移至 `member_edges`。`InterfaceConstruction` 只接入普通 `work`、`edges`，随后跳过所有映射子槽；实例器却会为实际成员恢复这些边。发布的根 guard 为恒真，没有分立两种接口。[降低成员调用](/home/prologue/src/engine/core/templates/production.cpp:309) · [接口构造](/home/prologue/src/engine/core/templates/interface.cpp:37) · [实例成员边](/home/prologue/src/engine/core/templates/instance.cpp:315)

| 证据 | `call.enter` | `call.return` | 独立遍历 |
|---|---:|---:|---|
| 同一发布接口 `009d24489934ef9d9c6265cb2de98e77306e2ba051806a82721e8428fc378b06` | input | output | `causality=[]`，两端之间也无别名 |
| 已有 `K=0` 实例 | 0 | 0 | 共锚；无正长路径 |
| 已有 `K=1` 实例 | 0 | 1 | 正长路径 `0→2→3→1` |

独立遍历只读取实际图的 `edges`。当前 Release 还完成了这份库的地址重验和单成员实例计算。父图使用该接口组合时会漏掉非空实例的先后约束。**最小修复**是依据成员输入的空、非空建立可证资格，分别生成真实别名和可达关系，并让测试对每个实例的具名端口逐对比较。给空图补一条顺序边会破坏已经正确的零长语义。[库夹具](/home/prologue/build/clean-stage2/prebuilt-diagnose-7mq8i5d6/prebuilt_prepare-library.json) · [空实例](/home/prologue/build/clean-stage2/prebuilt-diagnose-7mq8i5d6/prebuilt_prepare-output-0.json) · [单成员实例](/home/prologue/build/clean-stage2/prebuilt-diagnose-7mq8i5d6/prebuilt_prepare-output-1.json)

### ASTRA-02　子守卫改变可调用域，全部对象摘要保持相同

**Must Fix · Confirmed Defect · Clause 3、5、7 · D4、D5**

`ObjectTable::frame` 在每层删除 `guard`。父帧的子绑定记录子 `frame_id`，入口记录的 guard 又仅来自根。实例器会在每个子帧执行 `frame.guard.evaluate(parameters)`，因此对象预映像遗漏了实际参与执行的条件。[子绑定与帧摘要](/home/prologue/src/engine/core/templates/identity.cpp:55) · [入口预映像](/home/prologue/src/engine/core/templates/identity.cpp:82) · [子帧执行](/home/prologue/src/engine/core/templates/instance.cpp:168)

**本机反例。** 在内存中把 `row_copy` 子守卫由 `elements>0` 改为 `elements<=1`，保留原始 `objects`、`entry_index` 和所有内容地址。`elements=1` 时两份库均到达发布；`elements=2` 时原库到达发布，变体通过地址重验后报 `target parameters do not satisfy the local template guard at row_copy`。这给出了同一入口地址的可观察行为差异。完整库文件因投影内容改变而不同，反例针对的是复用所依赖的入口、帧和定义身份。

**最小修复。** 将子调用的资格纳入父帧已寻址的 `child_bindings`，或引用包含该资格的已寻址子入口。读回时从该记录恢复执行守卫。保留上述两个输入，分别验证重叠域和边界外行为。

### ASTRA-03　发布证明为 `disjoint` 的两个候选在真实调用上歧义

**Must Fix · Confirmed Defect · Clause 5 · D2、D3、D5、D9**

`TemplateDefinition::bind` 先用各自的 `constants` 补齐调用方省略的键。`overlap_qualifications` 却要求两边共享同一补全参数向量：参数名集合不等直接保留 `disjoint`，同名固定值不同则把区间交为空。设 $B_i(q)$ 为候选 $i$ 对公开调用 $q$ 的补全。需要判断的是是否存在 $q$ 使两边分别接受 $B_1(q)$、$B_2(q)$。这并不要求两个补全向量相等。[调用绑定](/home/prologue/src/engine/core/templates/bindings.cpp:221) · [静态判定](/home/prologue/src/engine/core/templates/selection.cpp:575)

**当前 ELF 的双向对照。** 从已有 v2 库派生两个有效入口，分别固定 `sequence_capacity=16` 和 `32`。该值实际进入 `cache_locations` 的 `packing.row_extent`。所有变更的对象地址均按既有域重算；公开查询省略 `sequence_capacity`。

```text
发布资格写为 unproven_template  → invalid_reference /objects
发布资格写为 disjoint           → 通过地址及资格重验，随后 ambiguous_template /selection
```

另以旧成本夹具构造 `parameters=[]` 和 `parameters=["x"], fixed x=1` 的两个叶，第一段工作重复数分别为 2、3。公开参数 `{}` 在两种候选插入顺序下都得到 `ambiguous_template`。两个反例分别覆盖同名固定值不同、参数名集合不同。

**最小修复。** 在公开参数域内保留“键缺省”这一状态，再按候选分别绑定常量并比较实例语义。对尚不能证明的参数形状返回 `unproven_template`。把上面的读回与查询双向对照加入门控。

### ASTRA-04　Python 发布端接受与五层对象相矛盾的旧正文

**Must Fix · Confirmed Defect · Clause 3 · D2、D4、D5、D8**

`template_projection` 验证四张对象表中的摘要和部分引用后，直接返回 `bindings.legacy_projection`。`TemplateCatalog.write_shard` 按这份正文另写定义和 serving shard；`select` 交付这些 shard。C++ 读同一文件时会重新生成 addressed document 并比较。核验路径也调用 Python 的同一投影函数。[Python 投影](/home/prologue/src/python/prologue/host/libraries/release.py:24) · [写 shard](/home/prologue/src/python/prologue/host/libraries/release.py:98) · [现役选择](/home/prologue/src/python/prologue/host/libraries/release.py:165) · [验证消费者](/home/prologue/src/python/prologue/verification/core/source.py:444) · [C++ 重验](/home/prologue/src/engine/core/templates/library.cpp:416)

**本机反例。** 只将旧正文中一个原本单次的 host work 改为 `repeat_count=7`。Python 输出 `objects unchanged=True, returned repeat=7`。同一输入交给当前 ELF，在执行前得到 `invalid_reference /objects`。即便继续支持历史 serving 格式，一份已标记为 v2 的库也已经在两个现役读端获得不同解释。

**最小修复。** 在生成或消费旧 shard 前，从已验证对象唯一导出兼容视图，或执行与 C++ 等价的全量一致性重验。MF-01 继续保留有来源的旧定义及 interval 坐标。这个回归样本应要求两个读端一致拒绝。

### ASTRA-05　实际 serving 跨库导入存在不生成本跳证书的分支

**Must Fix · Confirmed Defect，静态调用链 · Clause 6 · D2、D4、D7**

`ServingProgram` 初始化时调用 `adapter_.link(libraries_)`。SGLang 实现对不同来源库调用 `leaves.add(body, call, *bindings)`；其 `source_resources` 形参默认空。`TemplateLeafImports::add` 以该 span 非空推断 `certified`，只有该标志为真才记录源资源、执行完整资源验证并设置 `frame.rebinding`。这条路径仍可把普通闭合叶加入目标库。[serving 入口](/home/prologue/src/engine/tools/serving.cpp:151) · [跨库调用](/home/prologue/src/engine/adapters/sglang/templates.cpp:433) · [默认实参](/home/prologue/src/engine/core/templates/library.hpp:336) · [证书生成](/home/prologue/src/engine/core/templates/local.cpp:106) · [设置证书](/home/prologue/src/engine/core/templates/local.cpp:180)

**证据边界。** 仓库自己的 `qualified_leaf` 以三实参调用 `add`，要求普通读叶导入成功，仅断言导入后的权限集合。CLI 链接冒烟提供 `[library]` 一个来源，而 serving 适配器显式跳过 `candidate.source == index`。由调用链可以确认“每次跨库导入都有本跳证书”不成立。本轮没有观测到具体未授权写入，也没有用写事务复现权限后果。[叶测试](/home/prologue/src/engine/tests/stage2_templates.cpp:193) · [单库冒烟](/home/prologue/src/engine/tests/stage2.py:722)

**最小修复。** 跨库 API 显式要求来源资源与授权上下文，不再用空 span 推断是否需要证明。对两个源库走真实 serving 入口，检查成功导入的叶具有本跳证书，再用该结果检查递归缩权。

### ASTRA-06　空映射的工作抑制读取了另一个成员集合

**Must Fix · Confirmed Defect · Clause 7 · D2、D5、D9**

`MapMembers::expand` 从 IR 声明的 `input` 读成员；`instance.cpp` 决定是否抑制事件、工作和状态副作用时，固定读取外层 `work["members"]`。生产端的 `prebuilt_commit`、`prebuilt_result` 声明的是 `prebuilt_members`，每次恢复原生分段时会重置这个列表。两者具有不同生命周期。[成员输入](/home/prologue/src/engine/core/templates/member_map.cpp:103) · [空判断](/home/prologue/src/engine/core/templates/instance.cpp:204) · [工作发射](/home/prologue/src/engine/core/templates/instance.cpp:293) · [生产声明](/home/prologue/src/python/prologue/integrations/frameworks/sglang/shared/resources.py:372) · [分段重置](/home/prologue/src/python/prologue/integrations/frameworks/sglang/shared/calls.py:250)

**本机反例。** 合法内存模板声明 `input="prebuilt_members"`、`empty_members_no_effects=true`，用受检工作表达式 `2^62*x` 标记是否真的执行，取 `x=2`。两次映射基数均为零。

| `len(members)` | `len(prebuilt_members)` | 当前 ELF |
|---:|---:|---|
| 0 | 0 | 跳过工作表达式，到达发布 |
| 1 | 0 | `overflow /expression/mul` |

第二次的溢出直接证明实例器求值了本应跳过的工作。现有夹具在每次调用中把两数组都赋为 `targets`，不能区分这两种实现。[夹具赋值](/home/prologue/src/engine/tests/stage2.py:605)

**最小修复。** 由映射声明解析一次成员集合，把同一基数传给展开和空副作用判定。如分段确有映射之外的尾部工作，应单独表达其执行条件。增加外层非空、分段为空的回归样本。

### ASTRA-07　选择器接受缺少必需映射输入的调用

**Must Fix · Confirmed Defect · Clause 2、7 · D2、D5**

`FrameSelection::resolve` 仅在 `work_.contains(map_input)` 时检查根映射。缺键会继续选出候选。`admitted_members` 对缺失的 `members` 返回空 span；`query` 对已选中且未命中直接观察的调用返回 `covered`。实例器随后无条件调用 `MapMembers::expand` 并用 `at(input)` 取值。[选择器](/home/prologue/src/engine/core/templates/selection.cpp:372) · [查询返回值](/home/prologue/src/engine/core/templates/selection.cpp:532) · [缺省成员行为](/home/prologue/src/engine/core/graph/state.cpp:142) · [实例器](/home/prologue/src/engine/core/templates/instance.cpp:105)

**本机反例。** 从现有单成员 prepare 调用删除 `work.members`，保留其他参数。当前 ELF 的查询完成计算并到达发布；实例化报 `invalid_value`，detail 为 `missing structured field: members`，pointer 为空。这里 `covered` 的具体值由查询返回分支确定，未从只读输出哨点读回 JSON。

**最小修复。** 查询和实例化共用映射输入的存在性、类型及分支资格校验。缺必需字段应得到一致且定位到字段的结果；显式 `[]` 仍按合法 `K=0` 处理。

### ASTRA-08　C++ 与 Python 的端口闭表接受不同的输入集合

**Must Fix · Confirmed Defect · Clause 8 · D4、D5、D8**

C++ 分别检查 `use` 与 `payload` 是否属于各自枚举，相当于接受两个集合的笛卡尔积。Python 检查映射关系，但对未知键用 `.get()`；未知 use 和 JSON `null` 会比较相等。[C++ 端口检查](/home/prologue/src/engine/adapters/sglang/contract.cpp:58) · [Python 端口检查](/home/prologue/src/python/prologue/common/sglang_contract.py:104)

| 原控制端口改为 | Python 本机结果 | C++ 检查分支 |
|---|---|---|
| `control / unit` | 接受 | 接受 |
| `control / tensor` | `ContractError("invalid port")` | 两项分别在枚举内，接受 |
| `undefined / null` | 接受 | 未知 `use`，拒绝 |

C++ 制品从内嵌字节读取，表中两个变异的 C++ 结论来自实际谓词；本轮未重编变异 ELF。**最小修复**是两端显式校验同一组合法二元组。让两端解析同一组变异字节，比较错误类型及位置。

### ASTRA-09　ABI owner 缺失时丢失 `unsupported_abi`

**Should Improve · Confirmed Defect · Clause 9 · D5、D7**

`HookTable.apply` 在业务 hook 前调用 `verify_loaded`。该函数检查模块来源和补丁标识后，直接解引用类及函数属性。隔离源哈希校验、实际调用 `verify_loaded` 的 CPU 夹具中，错误模块路径得到 `ContractError(UNSUPPORTED_ABI)`；路径和 marker 正确但缺 `SchedulerPPMixin` 时，得到无 `code` 的 `AttributeError`。两种情况都中止，调用方能按统一 ABI 错误处理的只有第一种。[hook 入口](/home/prologue/src/python/prologue/integrations/frameworks/sglang/abi/hooks.py:60) · [owner 解引用](/home/prologue/src/python/prologue/integrations/frameworks/sglang/abi/native_patch.py:72)

**最小修复。** 在验证器中显式解析必需 owner、方法与 alias，将缺失或不可检查的签名转换为带模块和符号名的 `UNSUPPORTED_ABI`。保留业务函数自身的异常。

### ASTRA-10　离线补丁器把三个构建机路径当成调用契约

**Should Improve · Confirmed Defect · Clause 9、10 · D7、D8**

`apply` 仅接受三个绝对目录的严格子目录。CTest 却把临时副本放在调用方选定的 `${CMAKE_BINARY_DIR}` 下，`self-check` 也开放 `--build-dir`。用正确 revision 调用 `apply(Path("/build/prologue/test-copy"), ...)`，在读取任何文件前即得到 `ValueError: SGLang patch target must be a Stage 2 build copy`。因此同一源码和六个完全匹配的文件换一个构建根，也过不了这道门。[路径判定](/home/prologue/src/python/prologue/integrations/frameworks/sglang/abi/patch_4e155ecc.py:159) · [CTest 副本](/home/prologue/src/engine/tests/stage2.py:310) · [自检入口](/home/prologue/src/python/prologue/host/cli/self_check.py:12)

**最小修复。** 由创建副本的构建调用显式传入构建根，保留对子模块真实路径、链接别名、revision 和文件前后 SHA 的保护。用一个任意命名的独立构建目录验证。

### ASTRA-11　逐成员观测执行精确的 $K^2$ 次行访问

**Should Improve · Confirmed Defect · Clause 7 · D6、D7**

每个原生回调通过单元素解包从 `frame.work["members"]` 中查找请求。为确认没有第二个匹配，生成器要遍历完整列表。用计数列表调用真实 `CallSegments.prebuilt_member`，仅替换 `request_id` 为恒等映射，得到下表。[逐成员查找](/home/prologue/src/python/prologue/integrations/frameworks/sglang/shared/calls.py:108)

| K | 1 | 2 | 4 | 64 |
|---|---:|---:|---:|---:|
| 行访问次数 | 1 | 4 | 16 | 4,096 |

**最小修复。** 在该成员快照的生命周期内一次建立 `id → row` 索引，并在建索引时检查重复。继续按原生回调次序追加 `prebuilt_members`，保留 gather 顺序。

## 四、已实证通过的高危不变量

- **普通子图的正长环和缺端点有不同诊断。** 独立构造叶 A `i→a→b`、叶 B `i→a,i→b`，均含 `b→x` 和共锚端口。父图加入 `b→a` 后，A 得到 `cycle /causality`，B 到达发布；把子可达端点改为边界表长度，得到 `invalid_reference /child_slots/causality`。这限定了 ASTRA-01 的影响范围。[组合实现](/home/prologue/src/engine/core/templates/interface.cpp:47)
- **受检算术与部分 Guard 性质成立。** 动态 `x*y`、`mod`、`floor_div` 均报 `invalid_value /guard`；系数 `2^62×4` 报 `overflow /guard`。在 `INT64_MIN/MAX` 测了 `!(x<=0)`、有限枚举补集及等于最小整数的正反点。`x=y` 与 `x+y=1` 的整数空交能按 `disjoint` 读回。一般多变量不等式仍依赖有限预算；本轮没有获得一般 Fourier–Motzkin 完备性的证据。[线性化与消元](/home/prologue/src/engine/core/templates/guard.cpp:100) · [预算边界](/home/prologue/src/engine/core/templates/guard.cpp:190)
- **空归约和溢出次序成立。** 已有空实例给出 `count=0,sum=0,all=true,any=false,min=null,max=null`。当前 ELF 对 `[INT64_MAX,1,-1]` 在第二项报 `overflow /map_members/reductions`。分别用 `map_reductions.min` 作工作重复表达式、`map_reductions.max` 作端口形状，两者均报 `invalid_value` 和 `undeclared parameter`。当前表达式语言在变量校验阶段拒绝这种引用，未观察到把 `null` 隐式转零。[归约](/home/prologue/src/engine/core/templates/member_map.cpp:28) · [表达式变量检查](/home/prologue/src/engine/core/templates/validation.cpp:19)
- **MF-01 的冻结样本保留 interval 和单乘。** `f201084` 样本的完整定义与成本资产逐项相等。两个 interval 的基础值为 10、17，重复数为 2、1；独立计算和已有基线结果均为 `20,17`。当前 `cost-points` 用原样本到达发布；把第一个重复数改为 `INT64_MAX` 后实报 `overflow /work_ns`。本轮没有重新落盘读取一份新的正向价格结果。`cost_families.json` 为 521 B，SHA-256 为 `671453e4faad5240c268606666fd61295527c3386cf5cf0165b8c94900298199`。[成本实现](/home/prologue/src/engine/core/performance/work_costs.cpp:245) · [冻结资产](/home/prologue/src/engine/tests/stage2_legacy_cost.json) · [基线价格](/home/prologue/build/clean-stage2/legacy-cost-evidence/baseline-prices.json)
- **原生 PP 时点和异常清理成立。** 用六对 SHA 校验后在内存加载实际补丁代码。对 `event_loop_pp`、`event_loop_pp_disagg_prefill`、`event_loop_pp_disagg_decode`，每条执行 5 种占用配置、39 个槽位，包含 `P=2,D=0/1`、连续空槽和旧批退休。额外让 PD prefill 的 MLP 适配器把空批改成 sync 批，并让订阅者抛异常，轨迹为 `begin(0,None) → selected(0,True,True) → end(0)`，最后 `current_slot=None`。[补丁切点](/home/prologue/src/python/prologue/integrations/frameworks/sglang/abi/patch_4e155ecc.py:51) · [CPU 调度夹具](/home/prologue/src/engine/tests/stage2.py:71)
- **分配与释放保持原生分支。** CPU 夹具跑过 prefix、两处 `continue`、199/200 页分界，以及 prepare/commit/result 的 `K=0/1/2/4` 分支。另执行上游 `free` 的未分组非空分支，用向量替身记录 `[4,5,9]`、页长 4 的调用顺序为 `cpu → floor_div → unique(cpu) → to(npu) → cat`，回收页 `[1,2]`；空输入和成组输入均无该复制序列。此处测得调用和数据次序，未测设备传输耗时。[上游 free](/home/prologue/third_party/sglang/python/sglang/srt/hardware_backend/npu/allocator_npu.py:139) · [采集侧复制声明](/home/prologue/src/python/prologue/integrations/frameworks/sglang/shared/resources.py:182)
- **共享契约正向制品一致。** 真源 14,150 B，raw SHA-256 为 `1bd289b46fa340cf8aef22262d447bb6ce081081063a9913004bd115b8b0f42e`，shared digest 为 `120cb3f726ff47a19b181c873010d0bd5e74a79d23beba5f9f696e216a6d8f2f`。在仓库外空目录分别导入 checkout 和已安装包，即使把 `sys.prefix` 指向陈旧位置，仍读到各自正确副本。附加换行保持 shared digest。`reservation.ready` 只接受 call begin，`transfer.complete` 只接受 service end；源码将后者绑定到排序后的最后一个 service。[资源加载](/home/prologue/src/python/prologue/common/sglang_contract.py:18) · [reservation 锚点](/home/prologue/src/python/prologue/integrations/frameworks/sglang/observation/kv_scopes.py:94) · [transfer 锚点](/home/prologue/src/python/prologue/integrations/frameworks/sglang/observation/kv_evidence.py:241)

## 五、本机复核记录与放行条件

| 只读核验 | 本轮结果 |
|---|---|
| `git --no-optional-locks status --porcelain=v1 --untracked-files=all -- <审查路径>`、`git diff --stat f201084`、清单集合对照 | 94 项集合相等。跟踪文件差异 73 个，`+1953/-1523`。子模块 `git status --porcelain` 无输出。 |
| `sha256sum`、`stat`、`readelf -h -l -d -V`、双 ELF `--version-json` | 均为 `0555`、AArch64，无 `PT_INTERP`、`DT_NEEDED`、动态段或版本依赖。ABI 1，contract revision 2，build ID 相同。 |
| `build/clean-stage2/prologue` | 6,086,448 B，SHA-256 `d76b212ea40528ff7f2234daa87e8849f55759da3be0713ffd7bc5f7260abcc9`。 |
| `build/clean-stage2/prologue_local_graphs` | 4,799,760 B，SHA-256 `2bf6b74886d971c11e720b7a0ab7bfc6bfc1d3a6582c65d719f9300f2340a751`。 |
| 分别直接调用 `supplement-template`、`template-evidence`、`join-observation` | 三次退出码均为 1，均返回 `invalid_value`，detail 精确含各自的 `unknown command`。 |
| `rg` 扫描现役目录、`/root/.local/bin/ruff check --no-cache src example`、`git diff --check f201084` | Ruff 通过，diff 空白检查通过。生产 Python 扫描未见运行期 AST、内建 `exec/compile` 或 `sys.settrace/_getframe`；测试加载器 `stage2.py:139` 明确使用 `ast` 枚举依赖。 |
| Python 3.10、`PYTHONDONTWRITEBYTECODE=1`、内存 JSON 输入、当前静态 Release | 执行了上述选择、展开、类型、溢出、ABI、归约、包资源和 PP 探针。新增输入与补丁内容均在内存中。 |
| 三个动态 C++ 测试程序、五套 CTest 注册 | 两个 Stage 2 消费者在本机缺 `GLIBCXX_3.4.29/.31`，Stage 1 程序另缺 `.32`。五套注册各一次。构建回执记录 C++ 合计 0.011 s、CTest 1.928 s、self-check 2.343 s；这些墙钟属于构建环境记录。 |

**Round 2 放行条件。** 将以下四组成对观察纳入门控：已寻址入口与可调用域、发布重叠资格与真实查询、声明接口与按成员展开的实际图、跨库导入与本跳证书。每组都应保留一个能使旧实现失败的反例。对 ASTRA-06，必须独立改变两个成员数组；对 ASTRA-04，必须把同一份输入交给两个现役读端。

**未独立验证的范围。** 本轮未重建镜像或 ELF，未运行需要写盘的完整 CTest、发布回滚和硬链接 inode 实验，也未使用 NPU。池几何、跨库循环来源、任意深度授权以及所有成员共享写的全称性质仍属未证实。以上限制不影响当前静态 Release 已复现的门控反例。
