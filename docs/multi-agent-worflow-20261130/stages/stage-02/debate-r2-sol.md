# Stage 2 Step 4R 二轮交叉核验 · reviewer-sol

**独立裁定：暂缓 Stage 2 封板，Grade D。** 保留 Carbon 的 **9 个 `Must Fix` 簇、5 个 `Should Improve` 簇、0 个 `Nice to Have` 和 1 个 `Leave Alone`**。四份复审的 36 个原始缺陷编号全部映射。拆分 Carbon `C-R2-02` 和 Neon `SI-R2-02` 后，38 个子项各出现一次。Astra-06 是仅由 Astra 提出的独立阻塞项。Astra-15 下调为 `Should Improve`，同时保留对匿名出口误接的回归要求。

核验基线为 `f201084f3a7b192400c4d9ccda715006491735f3`，SGLang gitlink 为 `4e155ecc31af486c2878af4943a41c8378f69525`。全过程严格只读，仓库源码零修改，NPU 用量为 0 卡秒。

## 编号映射与裁定

表中 Astra 编号省略共同前缀 `R2-ASTRA-`。Neon `SI-R2-02a/b` 依次对应闭表空串与 `row_call` 折叠。Carbon `C-R2-02a/b` 依次对应投影校验与 `pp_slot`。

| Carbon 簇 | Neon | Carbon | Sol | Astra | Sol 裁定 |
|---|---|---|---|---|---|
| `U2-MF-01` |  | `C-R2-01` | `MF-R2-02` | 01、02、03 | **Confirm / Merge**，三个独立回归 |
| `U2-MF-02` | `MF-R2-01` |  |  | 10 | **Confirm / Merge** |
| `U2-MF-03` |  | `C-R2-02a` | `MF-R2-01` | 09、13 | **Confirm / Merge / Re-tier**，02a 升档 |
| `U2-MF-04` | `MF-R2-02`、`SI-R2-02a` |  | `MF-R2-07` | 12 | **Confirm / Merge / Re-tier**，02a 升档 |
| `U2-MF-05` |  |  | `MF-R2-03` | 04 | **Confirm / Merge** |
| `U2-MF-06` | `MF-R2-03`、`SI-R2-02b` |  | `MF-R2-04` | 05、14 | **Confirm / Merge / Re-tier**，02b 升档 |
| `U2-MF-07` |  |  |  | 06 | **Confirm**，独立阻塞 |
| `U2-MF-08` |  |  | `MF-R2-05` | 07、08 | **Confirm / Merge** |
| `U2-MF-09` | `MF-R2-04` |  | `MF-R2-06` | 11 | **Confirm / Merge** |
| `U2-SI-01` |  |  | `SI-R2-01` | 15 | **Confirm / Re-tier**，Astra-15 下调 |
| `U2-SI-02` |  | `C-R2-02b` |  | 16 | **Confirm / Merge** |
| `U2-SI-03` |  |  | `SI-R2-02` | 17 | **Confirm / Merge** |
| `U2-SI-04` | `SI-R2-01` |  |  | 18 | **Confirm / Merge** |
| `U2-SI-05` |  |  |  | 19 | **Confirm / Rebut**，确认 ELF 字节差异，驳回将其直接判为制品失败 |
| `J-LA-01` | 共识 | 共识 | 共识 | 共识 | **Confirm**，Stage 1 `SI-R4-01/02` 结转 Stage 6 |

## Must Fix

### `U2-MF-01` · 实现等价、代表选择与直接观测

- **几何与资格见证（Carbon-01、Sol-02、Astra-01）。** `resolved_body` 处理 work repeat、端口 shape 和固定子调用实参。work copy 形状及其 packing、端口 packing 表达式仍保留原样。Carbon 的 CLI 反例在 `tokens=4` 时比较 `fp16[4,64]` 与 `fp16[4,128]`，实际复制分别为 **512 B、1024 B**。发布却写入 `equivalent`，查询选中 512 B 的帧并省略 1024 B 帧的真实观测。源码同时支持 Sol 的独立反例：输出 shape 相同，固定 `row_extent=16/32`，输入行范围结束于 17 时只有后者能绑定。复制字节由 `TensorCopy::bytes` 求值，端口 packing 由实例化时的 `RowPacking::bind` 消费。静态证明只检验根守卫，递归比较仍会擦除子守卫，因此还可能在一侧子帧不可执行的点上报冲突。`src/engine/core/templates/selection.cpp:188`、`:218`、`:244`、`:325`、`:622`，`src/engine/core/graph/types.cpp:126`，`src/engine/core/graph/state.cpp:98`，`src/engine/core/templates/instance.cpp:370`，`docs/multi-agent-worflow-20261130/stages/stage-02/review-r2-carbon.md:83`。
- **`INT64_MIN` 是修复时会暴露的见证域问题。** 生产编译器直接复制 work 的 tensor 规则，端口专用的 extent 谓词漏掉了 copy。公开 `tokens` 无下界时，交叠枚举从 `INT64_MIN` 开始。加入 shape 求值后，负维度会抛出 `std::invalid_argument`，越过 `overlap_qualifications` 的 `DiagnosticError` 捕获。CLI 最外层会转换为 `invalid_value` 并失败退出。Carbon 的原 512/1024 B 实测已有 `tokens>=1` 约束，独立于此修复风险。`src/engine/core/templates/production.cpp:478`、`:502`，`src/engine/core/templates/selection.cpp:603`、`:625`，`src/engine/core/templates/guard.cpp:207`，`src/engine/core/graph/types.cpp:98`，`src/engine/tools/main.cpp:26`。
- **代表与来源（Astra-02、03）。** 同一族内，只有 `x>=1`、`x>=2` 守卫不同的帧在 `x=2` 同时合格。`try_emplace` 保留先到者，后续比较最小 `frame_address` 时已丢失另一候选。该反例证明代表可因输入顺序改变。同一已覆盖映射中，将声明数组的 branch 序列从 `[0,1]` 改为 `[1,0]` 并保持外层 token 特征，`matches` 仍可把原样本当作直接观测。编译端已记录有序 `member_inputs`，查询既忽略它，又用所选帧的 fixed 绑定匹配其他来源。发布回读将 `observation` 作为验收条件。`src/engine/core/templates/selection.cpp:44`、`:405`、`:541`、`:552`，`src/engine/core/templates/production.cpp:152`，`src/engine/core/templates/bindings.cpp:269`，`src/python/prologue/host/libraries/templates.py:143`。

**Step 3R-2**　先验证见证点上的完整调用资格，再比较绑定后的 repeat、copy shape、packing 和子调用。为可线性表达的 copy 维度生成合法域守卫。无法证明合法性或等价性时保留 `unproven_template`。在同族去重前确定最小帧地址，按每个来源自己的 fixed 绑定及其声明的有序成员投影匹配直接观测。回归分别断言 512/1024 B 报 `ambiguous_template`、同 shape 异 packing 可区分、子守卫无共同有效点时不报冲突、无显式下界的等价 copy 完成证明、反转候选输入后代表稳定，以及未观测成员序列只返回推导覆盖。

### `U2-MF-02` · 发布库摘要无法消费 v2

`write_shard` 同时保存拆分 body 和 v2 manifest，公开 `library inspect` 经 `TemplateCatalog.select` 优先选择 manifest。`LibraryRelease.summarize()` 随即读取顶层 `definitions`，该字段在 v2 位于 `objects` 下。本轮用通过 Python 投影校验的内存 v2 夹具，调用真实 `select` 和 `summarize`，复现 `KeyError('definitions')`。Neon 另有实际发布后复现。触发条件是摘要遍历到选中的 v2 shard。`src/python/prologue/host/libraries/release.py:150`、`:229`、`:328`，`src/python/prologue/host/cli/commands/library.py:58`，`docs/multi-agent-worflow-20261130/stages/stage-02/review-r2-neon.md:30`。

**Step 3R-2**　复用 `TemplateCatalog.read_manifest` 的地址和投影验证，从校验后的定义统计，沿用拆分 body 的定义对象去重口径。用真实发布后的 `library inspect` 验证单 worker v2 和有重复定义的多个 shard，并对照旧格式的定义数。

### `U2-MF-03` · 发布、投影与旧库读取的验证边界

- **严格类型。** 本轮保持寻址对象不变、重算投影摘要，分别把投影的 `frame.definition=0`、`resources[0]=0` 改为 `false`，把 `guard.extents=1` 改为 `true`。Python 三例均接受，改动 `site` 的对照被拒。定义索引进入列表下标，资源及守卫走 Python 容器等值。C++ 的两个索引路径都要求非负整数，保留 JSON 类型的重建比较也会拒绝不一致的投影。`src/python/prologue/host/libraries/release.py:64`、`:76`、`:83`、`:105`，`src/engine/core/templates/library.cpp:16`、`:349`、`:369`、`:455`。
- **索引与收据。** Python 接受删除 `bindings.overlaps`。Carbon 的伪造 pair 被 C++ 重建拒绝。`import_receipts=[null]` 本轮在 Python 也被接受，C++ 仅检查外层数组后原样带回，属于两端共同缺口。收据生产者已经给出字段契约及本库可验证的 entry、frame、interface 引用。`src/python/prologue/host/libraries/release.py:64`，`src/engine/core/templates/library.cpp:450`，`src/engine/core/templates/identity.cpp:222`，`src/engine/core/templates/local.cpp:85`，`docs/multi-agent-worflow-20261130/stages/stage-02/review-r2-carbon.md:105`。
- **旧式结构根（Astra-13）。** 本轮将留存 v1 夹具改为未登记 action，`template_projection` 原样返回。C++ 通用 `sglang::read_library` 会检查 v1 entries，但 serving 拆分 body/header 分支直接进入通用读库器，通用验证对 action 只要求非空。缺口发生在这两个兼容路径。`src/python/prologue/host/libraries/release.py:24`，`src/engine/tools/serving.cpp:105`，`src/engine/core/templates/validation.cpp:287`，`src/engine/adapters/sglang/contract.cpp:168`。

**Step 3R-2**　对索引做严格类型及范围检查，对投影采用类型敏感的比较，验证 `bindings` 必需字段和本地引用，并让两端检查收据行。让仍受支持的 SGLang 旧库入口共用逐 action 校验，保留通用模板格式。用同一组布尔替换、缺失或伪造 overlaps、坏收据和未登记 action，覆盖 Python 发布、C++ 查询、局部展开及 serving 读取。

### `U2-MF-04` · PP 等待根动作与共享闭表

上游 `_pp_commit_comm_work` 调用 `Work.wait()`。观测包装器由 `isend/irecv` 产生等待角色，native capture 记录 completion 输入。控制端 meta 传输也通过 `scheduler.action` 提交同名动作。根作用域进入 SGLang 编译时强制 `require_action`，表中登记了 `transfer_send`、`transfer_receive`，缺少 `transfer_send_wait`、`transfer_receive_wait`。本轮直接验证 Python 前两项接受、后两项拒绝。Neon 的实际编译记录显示两项均报 `invalid_reference /action`。影响范围是这些等待被提取为结构根的路径。`third_party/sglang/python/sglang/srt/managers/scheduler_pp_mixin.py:899`，`src/python/prologue/integrations/frameworks/sglang/observation/tensor_transfers.py:24`、`:85`、`:121`，`src/python/prologue/integrations/frameworks/sglang/control/workers.py:39`、`:54`，`src/engine/adapters/sglang/templates.cpp:262`，`src/shared/sglang_contract.json:171`，`docs/multi-agent-worflow-20261130/stages/stage-02/review-r2-neon.md:51`。

Sol、Astra 与 Neon 的闭表差异也成立。本轮直接输入 `signals[0].port_id=[]`，Python 泄出 `TypeError`。空 action ID、空 `resource_calls.operation` 在 Python 被拒。C++ 对 action、port、signal、resource 和 worker 的相应标识执行取字符串及唯一性检查，允许满足其余条件的空串。`operation=null` 在 C++ 唯一性键里也被折合为空串。`src/python/prologue/common/sglang_contract.py:61`、`:120`、`:129`，`src/engine/adapters/sglang/contract.cpp:53`、`:69`、`:73`、`:83`、`:131`。

**Step 3R-2**　登记或规范化两个 PP 等待根，重新生成同源契约制品。两端在索引和查找前统一验证非空标识、引用类型以及 nullable `operation`。回归从真实等待生产器进入模板编译、发布、查询，用共享变异字节核对两端的接受域、结构化错误类别和字段指针。

### `U2-MF-05` · 委托后代的实际状态越过逐跳校验

祖先授权只读池 A，子帧无自己的证书，名义声明仍为 A。给子帧 `state_input` 同构的池 B 并提供有效映射，核验检查的是名义槽，实际坐标相等检查只在当前帧有证书时执行。状态形状比较按池别名及相对偏移归一化。实例器最终使用 B 重建槽声明与访问，图校验只看新声明。绝对 KV 层及字节偏移的同构迁移是同一缺口。`src/engine/core/templates/bindings.cpp:195`、`:202`、`:223`、`:283`、`:305`，`src/engine/core/templates/instance.cpp:241`、`:262`、`:429`，`src/engine/core/graph/graph.cpp:702`。

**Step 3R-2**　让委托校验覆盖每一跳物化后的池、owner、槽、读写权限和代际。保留非委托重定位及已显式授权的适配器映射。回归覆盖无证后代换池、换绝对层或偏移、错代际，以及同授权落点成功的对照。

### `U2-MF-06` · 映射查询、实例化与原型折叠

- **单成员样本越界泛化。** 编译只从实际相邻 occurrence 生成 `adjacent` 边。prebuilt 映射没有对应的成员长度守卫。`K=1` 的样本没有相邻边，扩展到 `K=2` 时实例器只连接首成员的入边和末成员的出边，同一串行线程缺中间边。Neon 的 `prebuilt_prepare` 和 `prebuilt_commit` 均复现查询 `covered`、实例化拒绝 `serial resource has incomparable or discontinuous event boundaries`。这是可复现的结构化失败退出。现有集成夹具从四成员样本向下测试，未覆盖该泛化方向。`src/engine/core/templates/production.cpp:369`、`:509`，`src/engine/core/templates/instance.cpp:317`，`src/engine/core/graph/graph.cpp:780`，`src/engine/tests/stage2.py:785`，`docs/multi-agent-worflow-20261130/stages/stage-02/review-r2-neon.md:72`。
- **递归资格与诊断。** 查询在 `MapMembers::input` 之前读取通用 `members`，`{"members":{}}` 会先触发容器类型错误。固定子帧下的 map 因 `path_.empty()` 跳过检查。根 map 也只选择分支并复制原型，实例化才对实际成员求值实参及子守卫。已有 `row_copy` 收紧守卫用例仅断言重新寻址。`src/engine/core/templates/selection.cpp:388`、`:440`、`:494`，`src/engine/core/graph/state.cpp:142`，`src/engine/core/templates/member_map.cpp:101`，`src/engine/core/templates/instance.cpp:105`、`:117`、`:172`，`src/engine/tests/stage2.py:936`。
- **同标签折叠（Astra-14、Neon-02b）。** 折叠将 `row.member` 归零，只比较实参和递归 frame。两个同标签成员即使分别引用不同且各自合法的 `source_port`，也可共享第一项的调用契约。`parent_port`、`destination_port`、`packing_depth` 同样属于该调用层。`src/engine/core/templates/production.cpp:302`、`:321`，`src/engine/core/graph/state.cpp:135`，`src/engine/core/graph/graph.cpp:613`。

**Step 3R-2**　让两端共用声明输入、作用域 work 派生和每成员资格检查。缺少串行相邻规则的必要证据时拒绝该多成员查询资格，并保留实例化防线。折叠比较归一化后的完整 `row_call`。回归覆盖单成员样本到双成员、嵌套缺键、`members={}` 的字段级诊断、合法空数组、分支子守卫拒绝以及同标签异 row 端口。

### `U2-MF-07` · 无观测定义可解引用空 `optional`

一个合法叶定义只增加 `empty_members_no_effects=true`，保留无 `map_members`，entry 使用空 `observations`。解码允许分别设置两字段，配对检查只在 `observed_frame` 运行。寻址生成随后通过 `body.map_members->input_name()` 访问未持值的 `optional`。这是源码可确认的 C++ 未定义行为，具体进程结果未验证。`src/engine/core/templates/library.cpp:192`，`src/engine/core/templates/validation.cpp:134`、`:139`、`:155`、`:296`，`src/engine/core/templates/identity.cpp:205`。

**Step 3R-2**　在 definition 验证阶段无条件检查标志与 map 配对，并在声明可空资格处验证固定子帧限制。给无观测旧库和 v2 导入加反例，断言在寻址前返回字段级诊断。保留合法 `K=0` 的零工作、零内部状态效果和零因果边回归。

### `U2-MF-08` · 接口因果和状态效果跨层失真

非空接口给所有兼容 mapped slots 接边并汇入其子闭包。A、B 具备兼容入口与出口，若只有 A 有内部正长路径，只选 B 的实例仍可收到宣称该路径的接口。实际实例化只遍历已选成员。普通父帧经 `call.contract.causality` 组合子契约，也丢失子 map 空时共锚、非空时有正长路径的区分，当前 `member_interfaces` 只在 entry 根有空标志时产生。第三个反例是父帧公开 `{read,write}` 槽，自身无访问，只有子帧把同一槽从 read 改为 write；父层效果只扫描自身访问，接口摘要可保持相同。`src/engine/core/templates/interface.cpp:66`、`:82`、`:110`，`src/engine/core/templates/instance.cpp:315`，`src/engine/core/templates/identity.cpp:156`、`:171`、`:205`。

**Step 3R-2**　按分支和空、非空调用资格组合接口，只发布对适用实例成立的可达关系，并向祖先投影公开槽的子层效果。表达能力不足时保留未证明状态。回归以实际图做可达性对照，覆盖仅 B、A/B 调换顺序、普通父帧包空或非空 map、子层读写变化，以及公开效果的访问事件与端口事件不重合。

### `U2-MF-09` · ABI 验证在迟加载和初始化错误处失效

本轮用实际 `HookTable.gated` 和 `allocator_choice` 订阅者复现。第一次 hook 通过，随后加入路径正确、marker 错误的 `allocator_npu`。同一 hook 再次执行，allocator 订阅者也被实际调用，此时失败状态为空。直接调用 `verify_loaded()` 才拒绝并锁存。上游确有模型缓存初始化时的局部导入。`common/schedule_batch`、`paged/allocator_npu` 的 alias 检查还取决于依赖是否已加载。另用受控异常验证：`scoped` 缺方法报结构化错误但未锁存，显式 `apply` 的 registry 查找泄出 `AttributeError`，活动 worker 插件读取初始化描述失败也未锁存。上游插件加载器会捕获异常并继续应用 hooks。`src/python/prologue/integrations/frameworks/sglang/abi/hooks.py:83`、`:105`、`:126`，`src/python/prologue/integrations/frameworks/sglang/abi/native_callbacks.py:34`，`src/python/prologue/integrations/frameworks/sglang/abi/native_patch.py:60`、`:78`，`src/python/prologue/workers/plugin.py:13`，`third_party/sglang/python/sglang/srt/model_executor/model_runner_kv_cache_mixin.py:847`，`third_party/sglang/python/sglang/srt/plugins/__init__.py:129`。

**Step 3R-2**　让实际 hook 和原生订阅者入口共用一个可失效的已验证模块集合。模块新加载或被替换时重验，当前回调所需的 owner 和 alias 必须在实际使用前核验。统一锁存活动插件、显式及 scoped 安装的 ABI 失败。回归先成功、再迟加载或替换坏模块，断言业务计数停止增长，并在模拟上游吞异常后仍能取得 `unsupported_abi`。

## Should Improve

| 簇 | 交叉核验与 Step 3R-2 回归 |
|---|---|
| `U2-SI-01` | **Astra-15 的匹配缺陷成立，独立裁定维持 Sol 原档。** 同资源类的 A、B 各有两个匿名出口，开始与完成的 ordinal 交换时，`compatible_export` 会选错语义端点，实例器确实会使用返回的序号。现有异构回归使用 `call.enter/call.return` 具名锚点。源码允许匿名契约，Carbon 对现役路径的观察不足以推出通用导入格式的安全性。本轮证据止于匹配器与展开调用链，尚无通过现役发布或导入、并成功展开为错误因果图的完整反例。要求唯一语义锚点或显式等价依据，并补匿名双出口交换负例及具名正例。`src/engine/core/templates/interface.cpp:16`、`:29`，`src/engine/core/templates/instance.cpp:307`、`:321`，`src/engine/core/templates/validation.cpp:172`、`:217`，`src/engine/tests/stage2.py:774`。 |
| `U2-SI-02` | **两个运行时边界均确认。** 本轮走真实 `CallSegments`，两成员只回调一项仍以 `call.return` 结束。commit/result 会把片段成员写入观测。固定补丁的正常循环调用和现有配置入口仍提供正向约束。应在整个 prebuilt 调用成功返回前校验累计游标，允许中间片段没有成员，保留原异常。`pp_slot` 本轮直接接受 `pp_size=4, depth=-1, size=3`，正常配置入口会拒绝。补入口的正 PP 宽度、非负 depth 检查，并覆盖两条负例、合法空批及完整批。`src/python/prologue/integrations/frameworks/sglang/shared/calls.py:116`、`:268`、`:352`，`src/python/prologue/integrations/frameworks/sglang/observation/serving.py:348`，`src/python/prologue/integrations/frameworks/sglang/abi/native_callbacks.py:70`，`src/python/prologue/integrations/frameworks/sglang/shared/configuration.py:60`。 |
| `U2-SI-03` | **测试覆盖缺口确认。** 成本夹具手填 `legacy_origin=False`，跳过实际实例到 `WorkCosts::timing` 的传递。回滚夹具只检查一份 compiled worker。初始化分支未登记 `self.checks`，授权负例确实执行真实 import，但目标是既有 `store`，新建的 `read_store/verified` 未进入该负例。补真实符号实例到 `CostRequirements` 再到 `unseen_work` 的测试，保留 20/17 ns 旧成本对照。对初始化后已链接产物回读实际观测。让具有指定只读授权的目标承接写拒绝，双 worker 回滚分别核对指针、制品字节和 inode。`src/engine/core/performance/work_costs.cpp:241`、`:255`，`src/python/prologue/host/performance/requirements.py:81`，`src/python/prologue/host/libraries/templates.py:41`、`:129`，`src/engine/tests/stage2.py:979`、`:987`、`:1243`、`:1272`、`:1301`。 |
| `U2-SI-04` | **两项范围各自成立。** Neon 指出构建及测试仍有旧暂存命名。Astra 的路径问题本轮用内存文件系统重放，普通仓库的 `.git/prepared` 符合无别名及已补丁哈希条件时被接受，原因是代码要求同一祖先同时具备 `.git` 和 SGLang 源树。拒绝解析后路径中的 `.git` 组件，保留正常构建副本、软硬链接及字节哈希的已有语义。回归覆盖元数据后代拒绝、任意正常副本通过和重复应用。`src/python/prologue/integrations/frameworks/sglang/abi/patch_4e155ecc.py:165`、`:175`，`docker/images/sglang/Dockerfile:12`，`src/engine/tests/stage1.py:1547`。 |
| `U2-SI-05` | **制品字节确认，验收范围需要写清。** 本轮在两份 ELF 中各找到一次完整 14,428 B SGLang 契约。521 B 成本契约在 `prologue` 有一次，在 `prologue_local_graphs` 为零次。冻结裁决明确要求成本源码保持字节一致，未要求两个 ELF 都包含成本原文。收据应明确 SGLang 契约双目标检查及成本契约的定价目标检查，按此添加原文字节断言。`src/engine/CMakeLists.txt:6`、`:94`，`docs/multi-agent-worflow-20261130/stages/stage-02/rulings-r1.md:10`，`docs/multi-agent-worflow-20261130/stages/stage-02/build-receipt.md:44`、`:64`。 |

`J-LA-01` 保持原裁决，Stage 1 的 sibling ordering 与 reap-drain 两项留到 Stage 6。`docs/multi-agent-worflow-20261130/stages/stage-02/rulings-r1.md:10`，`docs/multi-agent-worflow-20261130/stages/stage-02/build-receipt.md:100`。

## Wave 4 证据与核验边界

本轮直接核验双 ELF 的 AArch64 架构、`0555`、无 `INTERP`、相同 build ID、两份 SHA-256 与收据一致，以及上述原文嵌入计数。离线容器成绩采用审查员的实测记录。

| 实测来源 | C++ 累计墙钟，门槛 `<2.0 s` | 完整 self-check，门槛 `<5.0 s` |
|---|---:|---:|
| Carbon | `12.31 ms` | `2.393 s`，5/5 |
| Neon | `0.0105 s` | `2.3655 s`，5/5 |

Carbon 将 Stage 1 的 codec 和 graph 分开计量，Neon 报三个程序的时间。按报告显示精度逐项相加分别得到 `12.16 ms` 和 `0.0106 s`，与各自报告的累计值有小差异。沿用报告累计值，阈值判断一致。两组成绩支持 Wave 4 门槛通过。Sol 的七项 `Must Fix` 跨读库、编译见证、授权、映射、接口、ABI 和闭表，以上反例需要各自的回归覆盖。`docs/multi-agent-worflow-20261130/stages/stage-02/review-r2-carbon.md:26`，`docs/multi-agent-worflow-20261130/stages/stage-02/review-r2-neon.md:149`，`docs/multi-agent-worflow-20261130/stages/stage-02/rulings-r1.md:10`。

本轮未重跑离线容器、写盘发布事务或需要生成文件的 C++ 变异夹具。512/1024 B 和 `K=1→2` 的 CLI 结果分别归于 Carbon、Neon，已独立核对其源码调用链。Step 3R-2 后应以真实发布和实例化入口重跑相应回归，再作封板判定。
