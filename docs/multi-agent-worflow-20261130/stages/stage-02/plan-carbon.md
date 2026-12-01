# Stage 2 独立架构规划方案（`planner-carbon`）：五层内容寻址模板引擎、`sglang_contract.json` 单一真源与零黑魔法 SGLang 结构降维层

- **作者**：`planner-carbon`（`gemini-4-carbon-high`，Round 1 独立盲规）
- **基线提交**：`f201084f3a7b192400c4d9ccda715006491735f3`（Stage 1 已封板）
- **权威准绳**：`docs/review-contract.md`（`D1–D9`）、`docs/multi-agent-worflow-20261130/global-blueprint.md`（v2.1，重点 §2.2 Stage 2、§4.1–§4.3 `L689–740`、§7.4–§7.5 `L950–966`）、`stages/stage-02/mandate.md`
- **硬边界声明**：`0 卡秒`（纯 CPU 构建与确定性 CTest 门 `< 2.0s` / `< 5.0s`）；严守 `MF-01`，**零修改** `src/shared/cost_families.json` 及其 Stage 5 `ServiceModelRegistry` 解码器（`src/engine/core/performance/service_model.cpp`、`src/python/prologue/host/performance/registry.py:113–141`）；零双轨公开 Schema。

---

## 一、第一性原理反事实诊断与根因聚类（`D1–D9`）

若以零历史包袱在 Stage 1 净室基座（`prologue_contracts` + `prologue_graph`）之上重设计参数化模板与 SGLang 结构层，现役 v1 实现存在 **8 项结构性缺陷簇**，必须在 Stage 2 一次性根除而非修补：

1. **红黑树 JSON 键寻址与 `nlohmann::json` 耦合（违反 `D1/D4/D5`）**：
   - `src/engine/core/templates/*`（11 个 `.cpp` + 4 个 `.hpp`）与 `src/engine/adapters/*`（5 个 `.cpp` + 5 个 `.hpp`）全部直接依赖 `nlohmann::json` 与 `core/legacy/json_io.hpp`，以 `nlohmann::json::dump()` 字符串作去重键（如 `library.cpp:365`、`supplement.cpp:25`、`families.cpp:54`）。
   - 更隐蔽的架构越界在 `src/engine/CMakeLists.txt:30–78`：`core/templates/*` 被塞入链接了 `PUBLIC nlohmann_json::nlohmann_json` 的巨石 `prologue_core`，而 `adapters/sglang/serving.cpp:34–46, 200–210` 直接越界构造 Stage 3 会话运行期（`KvPool`、`ResourceService`、`ServiceTimes`、`Timeline`、`NativeController`、`ServingSession`），导致 `prologue_sglang` 被迫链接 `PUBLIC prologue_core` 并传递污染 `<nlohmann/json.hpp>`。
2. **旧嫁接旁路（`supplement.cpp` / `ObservedBranch`）破坏不可变闭合边界（违反 `D1/D3/D7`）**：
   - `src/engine/core/templates/supplement.cpp`、`TemplateFrame::alternatives`（`library.hpp:222`）及 `supplement-template` / `template-evidence` / `join-observation` 三条 CLI 允许用局部观测动态覆盖既有帧并绕过完整接口权限重证；活跃增量入口 `TemplatePublication.assemble()`（`src/python/prologue/host/libraries/templates.py:90–105`）仍在调用 `join-observation`。
3. **`InterfaceId` 因果闭包残缺与同向/逆向失明（违反 `D1/D2`, `MF-04`）**：
   - `src/engine/core/templates/interface.cpp:32–61` 仅存储按输入槽切分的 `InputReachability`（只记录 `input -> output` 与 `input -> state_write`），对 `out -> out`（叶 A `i->a->b` vs 叶 B `i->a, i->b`）、`in -> in`、`out -> in` 完全失明，导致父层回连 `b -> a` 时无法静态拒斥叶 A 成环；同时 Stage 4 模型采集在同一作用域内存在同名输入/输出端口（如 `"hidden_states"`、`"next_token_ids"`），若不显式区分边界端点身份会产生假阳性自通。
4. **`Guard` 混入非静态可判定算子与逐 `K` 硬编码守卫（违反 `D1/D2/D8`）**：
   - `src/python/prologue/integrations/frameworks/sglang/shared/resources.py:359, 436–438` 在 `prebuilt_prepare` / `prebuilt_commit` / `prebuilt_result` 上生成 `["eq", "members", len(members)]` 逐批大小过拟合守卫，遇到未见过的 `K` 即退化为模板缺口；
   - **实仓潜伏雷点**：`GatherLayout.guard`（`src/python/prologue/integrations/runtimes/pytorch/capture.py:218–222`）生成动态变量连乘 `["lt", 1, ["mul", 1, *rule[:dim]]]`，`CacheInputs.guards` / `ResourceCalls.prefix`（`sglang/shared/resources.py:31–38, 270–272`）在守卫内直接写 `floor_div` / `mod`，违反 §4.3「禁止动态乘法与非受检线性关系」契约。
5. **跨语言 SGLang 协议词表与集合通信规则双写分裂（违反 `D3/D4`）**：
   - `src/engine/adapters/sglang/templates.cpp:25–29` 将 `quant_all_reduce` 列入同形集合通信但漏掉 `reduce`；而 `src/python/prologue/integrations/platforms/ascend/host/services.py:108–109` 漏掉 `quant_all_reduce` 与 `reduce`，却把点对点 `transfer` 误塞入 `UNIFORM_COLLECTIVES`！动作名、端口名、信号门与 IPC 操作码散落在 C++/Python 多处硬编码字面量中。
6. **运行期源码反射、字节码追踪与栈帧窥探黑魔法（违反 `D3/D6/D8`）**：
   - 全仓共 3 处黑魔法：`sglang/shared/selection.py:44–112`（`AllocationPrefixes` 用 `inspect.getsourcelines` + `ast.parse` 截断源码后 `exec(compile(...))` 重跑 `alloc_for_extend` 前半段）、`sglang/shared/selection.py:114–205`（`AllocationIndices` 用 `ast.parse` 定位行号后挂载 `sys.settrace` 窃取 `alloc_extend_naive` 局部变量）、`sglang/control/requests.py:102`（`sys._getframe(1).f_locals.get("mb_id") == 0` 窥探调用栈）。
7. **PP 循环槽位缺失 `pp_async_batch_depth` 贯通（违反 `D1/D2`）**：
   - 上游 `scheduler_pp_mixin.py:541` 定义 `self.pp_loop_size = self.pp_size + self.pp_async_batch_depth`，但现役 `sglang/shared/configuration.py`、`sglang/control/scheduler.py`、`sglang/observation/worker_layout.py` 与 `adapters/sglang/serving.cpp` 均未建模 `pp_async_batch_depth`，且空槽与轮次未显式传递 `{round, slot, pp_loop_size, has_batch}`。
8. **`pages.free` 绑定瞬态宿主容器状态伪裂变（违反 `D1/D8`）**：
   - 核查 `third_party/sglang/python/sglang/srt/mem_cache/allocator/paged.py:261–276` 与 `hardware_backend/npu/allocator_npu.py:139–155`：`free()` 无论 `free_pages` / `release_pages` 当前是否为空，均无条件执行同一条 `cpu() -> unique() -> to(device) -> cat()` 算子链，不存在不同设备/拷贝原语；现役 `sglang/shared/resources.py:180, 189` 与 `sglang/control/resources.py:231–232` 注入 `release_target_empty` 属典型人为伪裂变。

---

## 二、全仓文件裁撤、合并、新建与同批消费者迁移矩阵（零断链闭环）

### 2.1 删除与合并清单

| 操作 | 路径 | 处置说明 |
|---|---|---|
| **删除** | `src/engine/core/templates/supplement.cpp` | 彻底删除局部证据嫁接与 `ObservedBranch` 拼装实现 |
| **合并后删除** | `src/engine/core/templates/families.cpp` | 家族分桶索引、适用域重叠判定与代表元选择合并重写至 `src/engine/core/templates/selection.{hpp,cpp}` |
| **CLI 裁撤** | `src/engine/tools/commands.cpp` 中 `join-observation`、`template-evidence`、`supplement-template` | 从命令表彻底移除；保留 `templates`、`link-templates`、`query-template` 及薄单次包装 `instantiate`（`SI-06`）；同步更新 `docs/design/development.md:66` |
| **新建真源** | `src/shared/sglang_contract.json` | Stage 2 封闭 v2 SGLang 框架共享声明单一真源 |
| **新建头/模块** | `src/engine/adapters/sglang/contract.{hpp,cpp}`、`src/python/prologue/integrations/frameworks/sglang/abi/shared_contract.py` | C++ 编译期嵌入字节强类型解码器与 Python wheel 同源资源加载器（双端校验 `DigestDomain::shared` 摘要一致） |
| **新建测试** | `src/engine/tests/stage2_template_closure.cpp`、`src/engine/tests/stage2_sglang_contract.cpp`、`src/engine/tests/stage2.py` | 注册 CTest `stage2_template_closure` 与 `stage2_sglang_contract`（含 C++ 单测与跨语言 Python/wheel/PP/ABI 确定性门） |

### 2.2 全仓生产者—消费者同批迁移矩阵（含在线 Stage 3/4/5/6 模块兼容接缝）

| 子系统 / 文件路径 | 现役耦合点（精确行号） | Stage 2 同批改造动作 |
|---|---|---|
| `src/engine/core/contracts/diagnostic.hpp:13–23` | 仅有 Stage 1 的 8 个 `ErrorCode` | 保留原 8 个枚举不变（确保 `stage1_*` 零回归），新增 Stage 2 标准错误码：`invalid_schema`、`unsupported_version`、`unsupported_abi`、`cycle`、`template_gap`、`ambiguous_template`、`unauthorized_rebinding` |
| `src/engine/core/contracts/serving.hpp` + `core/serving/{action,action_graphs}.hpp` | `action.hpp:6,16–19` 与 `action_graphs.hpp:6,17` 暴露 `nlohmann::json` | 将 `ServingAction`、`ActionGraphs` 与新增纯数据装配描述符 `ServingAssembly` 提纯为 `StructuredValue`（移入 `core/contracts/serving.hpp` 或保留无 `<nlohmann/` 净室头），切断 `adapters/` 对 `prologue_core` 的反向依赖 |
| `src/engine/core/templates/{library,entries,production,selection,validation,interface,bindings,local,instance}.{hpp,cpp}` | 全量使用 `nlohmann::json`、`core/legacy/json_io.hpp`、`ObservedBranch` | 100% 净室重写为 `prologue_templates` 目标（仅依赖 `prologue_graph`）：实现五层内容寻址模型、全四向 `InterfaceId`、可判定 `Guard`、`RebindingCertificate`、`map_members` IR 与闭合叶导入 |
| `src/engine/adapters/{registry,sglang/contract,sglang/templates,sglang/actions,sglang/serving,sglang/workers}.{hpp,cpp}` | 使用 `nlohmann::json`；`templates.cpp:25–29` 硬编码集合通信表；`serving.cpp:34–46,200–210` 直接调 `ServingSession` | 100% 净室重写为 `prologue_sglang` 目标（仅依赖 `prologue_templates`）：消费编译期嵌入的 `sglang_contract.json`；`serving.cpp` 仅做 SGLang 任务校验与 `NativeActionGraphs` 实例化并返回 `ServingAssembly`，会话执行下沉至 `prologue_core` / `tools/serving.cpp` |
| `src/engine/core/serving/{session,service_times,execution_inputs,controller/native}.*` + `tools/{commands,serving,local_graphs}.cpp` | Stage 3 待重写模块，当前消费旧 `TemplateLibrary`、`PublishedTemplates`（`tools/serving.cpp:99–131`）与 `ServingAction` | 在私有 TU 接缝通过 `from_legacy_json` / `to_legacy_json` 适配 `StructuredValue` 版 `ServingAction` 与 v2 `TemplateLibrary` 分片加载；裁撤三旧 CLI 命令 |
| **跨阶段成本/采样消费者接缝（严守 `MF-01`）**：<br>1) `src/engine/core/performance/work_costs.cpp:18–32,67,85,98,105,111,159,250,275,287,291`<br>2) `src/python/prologue/common/cost.py:84,140–149`<br>3) `host/performance/{registry.py:60, fitting.py:45, requirements.py:16,63}`<br>4) `host/acquisition/{fitting.py:76, replenishment.py:194}`<br>5) `sglang/acquisition/{contracts.py:253,258, endpoints.py:29, sampling.py:126–127,227–228, recipes/models.py:133, recipes/attention.py:33,212,239}`<br>6) `sglang/shared/configuration.py:326–327`<br>7) `src/engine/tests/stage1.py:1039–1088` | 旧代码直接索引顶层 `definition["work"]`、`definition["resources"]`、`definition["kv_accesses"]`、`definition["ports"]`、`definition["children"]`（而合成外部项有 `"external" in definition`） | **不改 `cost_families.json` 与 `ServiceModelRegistry`！** 统一提供单行读取辅助（若 `"external" in definition` 读合成项，否则从 v2 `definition["graph"]` 读取 `work/resources/ports/edges/kv_accesses/slot_accesses`，子槽读 `definition["child_slots"]`，端口张量读 `port["operand_type"]`），确保单套 v2 `TemplateDefinition` Schema 贯通全仓 |
| `src/python/prologue/host/libraries/{templates.py, increment.py, release.py}` + `verification/core/source.py:441–498` + `host/cli/commands/verify.py:125` | `templates.py:94` 调 `join-observation`；`release.py:35–120` 按旧 `definitions` 分片读写 `TemplateCatalog`；`source.py:445–448` 校验旧分片头 | `TemplateCatalog` 升级为 v2 五层对象分片存储（`objects/{definitions,interfaces,frames}/<hex>.json` + 库清单头）；`TemplatePublication.assemble()` 改为调用 `link-templates` 闭合叶导入并记录 `import_receipts`；`LocalTemplateEvidence` 同步切至 v2 闭合编译与分片核验 |
| `src/python/prologue/integrations/platforms/ascend/host/services.py:104–115` | 硬编码 `UNIFORM_COLLECTIVES`（含错误归类的 `transfer`，缺 `quant_all_reduce`/`reduce`）与 `SPLIT_COLLECTIVES` | 删除本地硬编码集合，改为从 `sglang_contract.json` 的 `collective_payload_consistency` 读取唯一真源（`transfer` 走 `p2p` 配对载荷校验） |
| `src/python/prologue/integrations/runtimes/pytorch/capture.py:218–222` | `GatherLayout.guard` 生成动态变量乘法 `["mul", 1, *rule]` | 替换为等价受检线性区间布尔组合（见 §4.3），消除非法动态乘法守卫 |
| `src/python/prologue/integrations/frameworks/sglang/abi/{contract.py, hooks.py, registry.py, shared_contract.py, profiles/rev_4e155ecc.py}` | 仅声明 `scheduler_pp_loop` 等粗粒度切点，未覆盖 `alloc_for_extend`、`alloc_extend_naive`、`init_pp_loop_state` | 在 `rev_4e155ecc.py` 锁定上游提交 `4e155ecc31af486c2878af4943a41c8378f69525` 与函数签名，提供零反射的分配器前缀/页索引回调与 PP `{round, slot, pp_loop_size, has_batch}` 驱动器；签名或版本不符报 `unsupported_abi` |
| `src/python/prologue/integrations/frameworks/sglang/shared/{selection, resources, pipeline_calls, configuration, batches, calls, disaggregated_calls, expert_layout, kv_layout, metadata_calls}.py` + `control/{requests, resources, scheduler}.py` + `observation/worker_layout.py` | `selection.py:44–205` AST/`exec`/`settrace`；`requests.py:102` `_getframe`；`resources.py:180,359,436` `release_target_empty` 与逐 `K` `prebuilt_*` 守卫；缺 `pp_async_batch_depth` | 全量清退三处黑魔法；删除 `release_target_empty`；`prebuilt_*` 改为发射 `map_members` 向量展开；贯通 `pp_async_batch_depth` 与 `PipelineCursor`；全词汇对照 `sglang_contract.json` 强校验 |
| `pyproject.toml:38–39`、`docker/images/sglang/{Dockerfile, pyproject.toml}`、`docker/images/control/Dockerfile` | 仅打包 `cost_families.json` | 同批打包安装 `src/shared/sglang_contract.json`（保留 `cost_families.json` 原位不动） |
| `src/python/prologue/host/cli/self_check.py:13–17` | `REQUIRED_TESTS` 仅含 3 个 `stage1_*` | 扩展为 `("stage1_codec_digest", "stage1_graph_trace", "stage1_native_runner", "stage2_template_closure", "stage2_sglang_contract")` |

---

## 三、CMake 净室目标分层与逐头零 `<nlohmann/` 审计架构

### 3.1 目标依赖有向无环图（彻底剥离 `nlohmann::json` 与 `core/legacy/`）

修改 `src/engine/CMakeLists.txt`，将模板引擎与框架适配器从 `prologue_core` 彻底解耦为纯 C++23 净室静态库链：

```text
yyjson (vendored C)
  └── prologue_contracts        [core/contracts/* — 零 nlohmann]
        └── prologue_graph      [core/graph/*     — 零 nlohmann]
              └── prologue_templates  [core/templates/{bindings,entries,instance,interface,library,local,production,selection,validation}.cpp — 零 nlohmann, 零 core/legacy/]
                    └── prologue_sglang     [adapters/registry.cpp + adapters/sglang/{contract,templates,actions,serving,workers}.cpp + 编译期嵌入 sglang_contract.json — 零 nlohmann, 零 core/legacy/]
                          └── prologue_core [Stage 3/5 待迁 core/{serving,performance,runtime,legacy}/* — PRIVATE/PUBLIC nlohmann_json 仅限本层及 tools/*]
                                ├── prologue (CLI Release 静态 ELF)
                                └── prologue_local_graphs (Stage 6 裁撤前过渡工具)
```

### 3.2 `sglang_contract.json` 编译期同源嵌入与源码哈希锁定

1. 在 `src/engine/CMakeLists.txt` 中将 `${PROLOGUE_SOURCE_ROOT}/src/shared/sglang_contract.json` 同时加入：
   - `set_property(DIRECTORY APPEND PROPERTY CMAKE_CONFIGURE_DEPENDS ...)`（文件变更自动触发重新配置与嵌入头刷新）；
   - `engine_inputs` 列表（`CMakeLists.txt:93–98`），确保 `prologue_source_hash` 覆盖 `sglang_contract.json` 原始字节！
2. CMake 配置期读取 `src/shared/sglang_contract.json` 原始字节，生成 `${CMAKE_CURRENT_BINARY_DIR}/generated/adapters/sglang/contract_bytes.hpp`（`inline constexpr std::array<std::uint8_t, N> kSglangContractBytes` 精确原始字节数组），由 `prologue_sglang` 在启动/首次访问时用 `JsonDocument::parse` + `content_id(DigestDomain::shared, doc.root())` 解码并缓存不可变 `SglangContract`。

### 3.3 逐头 `-fsyntax-only -H` 审计扩展（`stage2_header_check`）

升级 `src/engine/tests/header_audit.cmake` 与 `src/engine/CMakeLists.txt:110–125`：
1. **逐头独立编译审计**：遍历 `core/contracts/*.hpp`、`core/graph/*.hpp`、`core/templates/*.hpp`、`adapters/*.hpp`、`adapters/sglang/*.hpp` 中的**每一个**公开头文件，分别调用 `${CMAKE_CXX_COMPILER} -std=c++23 -fsyntax-only -H -Wall -Wextra -Wpedantic -Werror -x c++ <header>`（仅传引擎源码与 `yyjson/src` 头文件目录，**不传** `nlohmann_json` include 路径！），检查退出码为 `0` 且输出不含 `nlohmann/` 或 `warning:`。
2. **源码静态洁净断言**：在 `header_audit.cmake` 中同步扫描 `core/templates/*.{hpp,cpp}` 与 `adapters/**/*.{hpp,cpp}`，若出现 `nlohmann` 或 `core/legacy/` 立即判定构建失败。

---

## 四、五层内容寻址模板库、`sglang_contract.json` 与核心算法契约

### 4.1 `DigestDomain` 映射（复用 Stage 1 已冻结 v2 域前缀，双端零漂移）

直接复用 `src/engine/core/contracts/json.hpp:165–176` 与 `src/python/prologue/common/io.py:19–30` 已对齐的域前缀：
- `TemplateDefinition` $\rightarrow$ `DigestDomain::template_definition`（`"prologue.template.v2:"`）
- `TemplateInterface` $\rightarrow$ `DigestDomain::interface`（`"prologue.interface.v2:"`）
- `TemplateFrame` $\rightarrow$ `DigestDomain::template_frame`（`"prologue.template-frame.v2:"`）
- `sglang_contract.json` $\rightarrow$ `DigestDomain::shared`（`"prologue.shared.v2:"`）
- 导入收据 / 绑定步 $\rightarrow$ `DigestDomain::build_step`（`"prologue.build-step.v2:"`）

所有对象解码均使用封闭字段白名单：遇到任何未知字段、非布尔/非受检 `i64`、重复具名键或版本不等于 `2`，立即返回 `Err(ErrorCode::invalid_schema, ...)` 或 `Err(ErrorCode::unsupported_version, ...)`。

### 4.2 五层不可变对象闭合 JSON Schema

1. **Layer 1 — `TemplateDefinition`（域 `template_definition`）**：
   ```json
   {
     "schema_version": 2,
     "interface_id": "<64-hex>",
     "role": "run_batch",
     "implementation": {...},
     "parameters": [{"name": "tokens", "type": "int", "min": 0, "max": 1048576}],
     "fixed": {...},
     "child_slots": [{"slot": "attention_0", "role": "attention", "interface_id": "<64-hex>"}],
     "graph": {
       "resources": [...],
       "pools": [...],
       "groups": [...],
       "ports": [...],
       "events": [...],
       "work": [...],
       "edges": [...],
       "collectives": [...],
       "kv_accesses": [...],
       "slot_accesses": [...],
       "member_maps": [...]
     }
   }
   ```
   - 严禁包含任何实测时长（`ns`）、宿主文件路径或运行期指针；`graph` 内所有局部事件 ID 按拓扑/声明确定性重编号 `0..N-1`，`child_slots` 按 `slot` 字典序唯一排列。

2. **Layer 2 — `TemplateInterface`（域 `interface`，`InterfaceId` 预映像）**：
   ```json
   {
     "schema_version": 2,
     "parameters": [{"name": "...", "type": "int|bool|enum", ...}],
     "ports": [
       {
         "name": "i",
         "direction": "input|output",
         "use": "control|data|metadata|state",
         "operand_type": {...},
         "relation": "value|view|alias|signal",
         "timing": {"boundary": "i", "anchor": "enter", "wait": [], "rendezvous": null}
       }
     ],
     "resource_slots": [{"slot": "compute", "kind": "stream", "role": "compute", "serial": true, "direction": "local", "alias_class": "none"}],
     "state_slots": [{"state_domain": "kv|allocator|request|comm|signal|framework", "owner_scope": "...", "slot_name": "..."}],
     "comm_groups": [{"slot": "tp", "topology_role": "tp", "arity": 4, "direction": "collective", "allowed_ops": ["all_reduce"]}],
     "boundary_effects": [{"port": "i", "state_slot": {"state_domain": "kv", "owner_scope": "decode", "slot_name": "p"}, "mode": "read|write", "permission": "read|read_write"}],
     "boundary_aliases": [{"port": "o", "state_slot": null, "target_port": "i", "target_state_slot": null}],
     "causality": [{"from_boundary": "i", "to_boundary": "a"}, {"from_boundary": "a", "to_boundary": "b"}]
   }
   ```
   - **全四向 `causality` 构造与同锚点环路检测（`MF-04`, `L701, L709–710`）**：
     - 端口边界命名：当 `port.name` 在当前接口内唯一时，`timing.boundary = port.name`（因此输入 `"i"`、输出 `"o"`/`"a"`/`"b"` 的可达对精确编码为 `{from_boundary: "i", to_boundary: "o"}` 与 `{from_boundary: "a", to_boundary: "b"}`）；当同一模板同时声明同名输入与输出端口（如 Stage 4 层间张量 `"hidden_states"`）时，`timing.boundary` 显式设为 `"in:" + name` 与 `"out:" + name`，彻底杜绝同名端口假自通。
     - 调用 Stage 1 `prologue::visible_reachability(dag_node_count, edges, visible_boundary_events)`（`core/graph/reachability.cpp:25–96`），一次性求得全部可见边界事件间的有向可达矩阵，覆盖 **`in->out`、`out->out`、`in->in`、`out->in`** 四种方向及经由子槽 `child_slots` 串联的间接路径（禁止从 `ports` 数组顺序隐式连边！）。
     - **共锚点（Co-Anchor）与父层组合判环**：若两个边界绑定到同一内部瞬时事件 `e`（零延迟等价类），则在父层组装子接口时将其缩点为同一等价节点；当叶 A 具有 `i -> a -> b`（`causality` 含 `(i,a),(i,b),(a,b)`）而父层施加 `b -> a` 边时，组装图出现有向正环 `(a -> b -> a)`，精确返回 `Err(ErrorCode::cycle, ...)`；叶 B 仅有 `i -> a` 与 `i -> b`（不含 `(a,b)`），施加 `b -> a` 后拓扑无环，组合通过！
     - **作用域强类型核验（`L711`）**：任何 `kv_accesses` / `slot_accesses` / `boundary_effects` 引用的 `{state_domain, owner_scope, slot_name}` 必须精确命中 `state_slots` 声明且具备对应 `read`/`write` 许可；仅声明 `owner_scope: "prefill"` 时引用 `{owner_scope: "decode", slot_name: "p"}` 立即返回 `Err(ErrorCode::invalid_reference, ...)`。

3. **Layer 3 — `TemplateFrame`（域 `template_frame`）**：
   - 封闭字段：`{schema_version: 2, definition_id, interface_id, resource_slots, pool_slots, group_slots, fixed_bindings, child_bindings}`。
   - 每个 `child_binding` 为 `{slot, frame_id, certificate: RebindingCertificate}`，构造时即静态验证无递归环且 `certificate.target_interface_id` 与子槽声明一致。

4. **Layer 4 — `TemplateEntry` 与 Layer 5 — `TemplateLibrary`**：
   - `TemplateEntry`：`{abi_id, action_kind, branch_tag, interface_id, guard, frame_id, provenance_ids, disjointness_status}`。
   - `TemplateLibrary`：`{schema_version: 2, sglang_contract_digest, objects: {definitions, interfaces, frames}, entry_index, bindings, import_receipts}`。
   - 磁盘分片布局（`TemplateCatalog` v2）：`<dir>/objects/{definitions,interfaces,frames}/<digest>.json` 按内容寻址落盘去重，分片清单 `<dir>/<shard>.json` 存放 `schema_version`、`sglang_contract_digest`、`entry_index`、`bindings`、`import_receipts` 及引用的对象摘要列表，零重复拷贝、天然幂等。

### 4.3 静态可判定 `Guard` 语法、线性化与候选唯一性判据

1. **受限可判定 AST（`L737`）**：
   - 布尔组合：`{"op": "and"|"or", "args": [...]}`、`{"op": "not", "arg": ...}`（最大嵌套深度 `<= 16`，严禁递归）。
   - 原子谓词（仅引用声明参数、固定常量、带类型可证状态槽及 `map_members` 预计算归约值）：
     - `{"op": "eq"|"ne", "lhs": <term>, "rhs": <const>}`（支持 `bool`、`enum`、`i64`）；
     - `{"op": "in_set", "term": <term>, "values": [...]}`（非空排序去重有限枚举/整数集）；
     - `{"op": "in_range", "term": <term>, "min": <i64>, "max": <i64>}`（`min <= max`）；
     - `{"op": "linear_cmp", "cmp": "le"|"lt"|"eq"|"ne", "terms": [{"coeff": <nonzero_i64>, "var": "<name>"}], "rhs": <i64>}`：求值全程走 Stage 1 `checked_mul_i64` / `checked_add_i64`，任何溢出返回 `Err(ErrorCode::overflow, ...)`。
   - **严禁算子**：变量乘变量（`mul(x, y)`）、`floor_div`、`mod`、浮点、字符串正则或任意宿主回调，解码期直接报 `invalid_schema`。
2. **现役非法守卫同批线性化**：
   - `pytorch/capture.py:218–222`（`GatherLayout.guard`）：对非负整数维度序列 $d_0, \dots, d_{k-1}$，将原本的动态连乘 $\prod_{j} d_j > 0$ 精确改写为 $\bigwedge_{j} (d_j \ge 1)$；将前缀乘积 $\prod_{j < m} d_j > 1$ 精确改写为 $(\bigwedge_{j < m} d_j \ge 1) \land (\bigvee_{j < m} d_j \ge 2)$，100% 落在常量系数区间布尔片段内且数学恒等！
   - `sglang/shared/resources.py:31–38, 270–272`（`CacheInputs` / `ResourceCalls.prefix`）：按 §4.3「ABI 事实先映射到有限枚举或有界整数」，在动作参数提取层直接提供有界整数参数 `aligned_prefix_tokens`、`prefix_tail_tokens`（`0 <= prefix_tail_tokens < page_size`），并在模板内校验线性恒等式 `aligned_prefix_tokens + prefix_tail_tokens == prefix_tokens`（或 `page_size * full_pages + tail_tokens == tokens`，其中 `page_size` 为 `fixed` 整数常量！），彻底消灭守卫内的 `floor_div` / `mod`。
3. **检索、重叠等价与 `RebindingCertificate`（`L703–705, L712`）**：
   - **三步检索**：① 按 `(abi_id, action_kind, branch_tag)` O(1) 命中分桶；② 代入调用实参、可证状态与预归约求值 `Guard`；③ 核验候选 `TemplateInterface` 与父调用需求的可组合性（若调用方显式给出期望 `interface_id` 则附加摘要相等核对，但不作为首步检索必填键）及 `RebindingCertificate`。
   - **`RebindingCertificate` 封闭结构与非扩权证明**：
     `{source_interface_id, target_interface_id, resource_map, pool_map, comm_group_map, state_permissions}`：
     - `resource_map`：逐槽核验 `kind`、`serial`、`direction`、`role` 与 `alias_class` 相容；
     - `pool_map`：逐池核验 `page_size`/几何、代际生命周期与状态访问模式；
     - `comm_group_map`：逐组核验实际参与 `members`、`topology_role`、`direction` 与 `allowed_ops` 包含关系；
     - `state_permissions`：源叶对任意状态槽要求 `write` 而目标槽仅授 `read`（或未授权），或闭合叶递归子绑定残缺/成环，立即返回 `Err(ErrorCode::unauthorized_rebinding, ...)`，且闭合叶导入采用写时拷贝事务提交，**拒绝时原 `TemplateLibrary` 内存与磁盘字节纹丝不动**。
   - **多候选裁决**：
     - 若静态线性区间/枚举可交性分析证明两候选 `Guard` 互斥，标记 `disjointness_status = "proved_disjoint"`；
     - 若适用域存在交集：比对归一化实例语义（`definition_id` 与有效绑定映射等价，即产生同构 DAG 与相同边界效应）：**等价则不报错**，按 `(definition_id, frame_id)` 字典序选最小者为代表并合并 `provenance_ids`；**不相容则立即报 `Err(ErrorCode::ambiguous_template, ...)`**；
     - 发布期若静态求解器在有界步内无法证明互斥亦无法证明等价，在库收据记录 `unverified_disjointness` 附触发见证条件，绝不把未知混同为已等价；运行期在同一实参点同时命中两个不等价候选时确定性报 `ambiguous_template`，零命中则报 `Err(ErrorCode::template_gap, ...)`（供 Stage 3 构造 `StructuralGap`）。

### 4.4 `map_members` 符号化成员展开 IR 与求值算法（`L735`）

在 `TemplateDefinition.graph.member_maps` 中定义类型化结构：
```json
{
  "id": "prebuilt_rows",
  "input": "members",
  "member_slot": "member",
  "index_slot": "member_index",
  "captures": ["page_size", "phase"],
  "entry_event": 1,
  "exit_event": 2,
  "iteration_order": "parallel|serial_index",
  "body_definition_id": "<64-hex>",
  "body_frame": {...},
  "results": [{"port": "prepared_row", "gather_into": "prepared_rows"}],
  "reductions": [
    {"name": "member_count", "op": "count"},
    {"name": "total_extend_tokens", "op": "sum", "field": "extend_len"},
    {"name": "has_grammar", "op": "any", "field": "has_grammar"},
    {"name": "any_retracted", "op": "any", "field": "retracted"},
    {"name": "max_seq_len", "op": "max", "field": "seq_len"}
  ]
}
```
1. **输入成员向量契约**：`members` 每一项必带类型化字段 `{request_id, prefix_len, extend_len, page_layout}` 及可选有限扩展标量（如 `has_grammar: bool`、`retracted: bool`）；若仅传聚合总 token 而缺失成员页布局，模板实例化直接拒绝（`invalid_value`）。
2. **`K = 0` 空序列精确语义**：
   - 当 `len(members) == 0` 时，`body` **实例化 0 次**，在 `entry_event -> exit_event` 间仅连接零成本 `Order` 边，**产生零个设备原语、零个传输原语、零次状态槽读写**（真实空批宿主外围开销由 `map_members` 外部的宿主 `work` 节点显式表达）；
   - 归约确定性初值：`count = 0`、`sum = 0`、`all = true`、`any = false`、`min = null`、`max = null`（显式 `std::optional<std::int64_t>`），`results` 收集为空数组 `[]`。
3. **`K >= 1` 展开、独立状态键与受检归约**：
   - `body_definition_id` 必须为无 `child_slots` 且无嵌套 `member_maps` 的闭合无递归子定义（天然获得 `TemplateDefinition` 级内容寻址去重，使得展开后的每个 `WorkInterval` 仍具备唯一 `(body_definition_id, local_interval)` 起源，与 `WorkCosts` 100% 兼容！）；
   - 第 `idx`（`0 <= idx < K`）个成员拥有隔离的 per-member 状态键 `(slot, member.request_id, idx)`；若多个成员写同一共享状态槽，仅当声明 `iteration_order == "serial_index"`（自动在 `member[idx].exit -> member[idx+1].entry` 间插入串行边）或经由显式归约才放行，否则在模板校验期拒绝（`conflict`）；
   - `sum` 按原生下标 `0..K-1` 依次调用 `checked_add_i64`，溢出立即返回 `Err(ErrorCode::overflow, ...)`。
4. **`prebuilt_*` 迁移**：在 `sglang/shared/resources.py` 与 `templates/production.cpp` 中彻底移除 `prebuilt_batches` 的 `["eq", "members", len(members)]` 条件，将 `prebuilt_prepare`、`prebuilt_commit`、`prebuilt_result` 统一提升为单个含 `map_members` 的参数化模板定义，一次编译即可精确实例化 `K = 0, 1, 2, 4, ...` 任意成员长度、异长 `prefix_len`/`extend_len` 及 grammar/retraction 组合。

### 4.5 `src/shared/sglang_contract.json` v2 完整闭合 Schema 与唯一词表（`L716–728`）

新建 `src/shared/sglang_contract.json`，顶层及全部子项采用封闭对象校验（零未知字段）：
- **`schema_version`**：`2`
- **`framework`**：`"sglang"`
- **`framework_protocol_version`**：`2`（锚定上游 `sglang` 提交 `"4e155ecc31af486c2878af4943a41c8378f69525"`）
- **`action_kinds`**（每项 `{id, role}`，`role` $\in$ `{"scheduler", "worker", "resource", "communication", "synchronization", "subaction"}`）：
  精确收录 §4.2 首批词表及现役真实能力证明子动作：`run_batch`、`launch`、`output_prepare`、`output_skip`、`segment`、`query`、`host_read`、`metadata_collective`、`signal_record`、`signal_wait`、`stream_wait`、`kv_reservation`、`gather`、`embedding`、`prebuilt_prepare`、`prebuilt_commit`、`prebuilt_result`，以及具备真实边界证明的子动作（`attention`、`batch_transform`、`radix_Lookup/Insert/Evict` 资源动作映射）。
- **`control_ports`**（每项 `{id, direction, use, payload}`，`direction` $\in$ `{"input", "output"}`，`use` $\in$ `{"control", "data", "metadata", "state"}`）：
  显式声明 `call.enter`、`call.return`、`caller.return` 及具名 `data` / `metadata` / `state` 方向端口。
- **`signals`**（每项 `{id, port_id, gate}`，`gate` $\in$ `{"input", "completed", "pd_ready"}`）：
  - `{"id": "completion", "port_id": "caller.return", "gate": "completed"}`
  - `{"id": "transfer.complete", "port_id": "call.return", "gate": "input"}`
  - `{"id": "reservation.ready", "port_id": "call.return", "gate": "pd_ready"}`
- **`resource_calls`**（每项 `{op, operation, resource_kind}`）：
  覆盖 `requests.{alloc,free}`、`pages.{alloc_new,alloc_extend,free,clear}`、`radix.{match_prefix,insert,evict,inc_lock_ref,dec_lock_ref}`、`kv_transfer.{reserve,send,poll}`。
- **`collective_payload_consistency`**（每项 `{operation, rule, ports}`，**彻底终结双端拼写分裂**）：
  - `rule = "uniform"`：`all_reduce`、`quant_all_reduce`、`broadcast`、`all_gather`、`all_gather_into_tensor`、`reduce_scatter`、`reduce_scatter_tensor`、`reduce`
  - `rule = "split"`：`all_to_all`、`all_to_all_single`、`all_to_all_v`
  - `rule = "expert"`：`dispatch`、`combine`
  - `rule = "p2p"`：`transfer`
- **`ipc`**：
  - `management_opcodes`：`["hello", "run_job", "cancel_job", "shutdown"]`（仅作引擎核心 §5.1 管理四码对拍校验清单，SGLang profile 不可篡改管理帧语义）；
  - `worker_opcodes`（每项 `{op, role, body_tag}`）：声明 Stage 3 Worker 握手、轮次推进、动作发射、缺口上报与重置词表（`worker_hello`、`begin_turn`、`emit_action`、`complete_turn`、`reset_job`）。

**双端打包同步接入**：
1. 根 `pyproject.toml:38–39`：`"share/prologue" = ["src/shared/cost_families.json", "src/shared/sglang_contract.json"]`；
2. `docker/images/sglang/Dockerfile:47` 与 `docker/images/sglang/pyproject.toml`：`COPY src/shared/sglang_contract.json /tmp/prologue-worker/src/shared/sglang_contract.json` 并写入 `[tool.setuptools.data-files]` `"share/prologue"`；
3. `docker/images/control/Dockerfile:30`：`COPY src/shared/sglang_contract.json /opt/prologue/control/shared/sglang_contract.json`；
4. Python 加载器 `sglang/abi/shared_contract.py` 按固定优先序（已安装 wheel `sys.prefix / "share/prologue/sglang_contract.json"` $\rightarrow$ 容器 `/opt/prologue/control/shared/sglang_contract.json` $\rightarrow$ 源码树回退 `src/shared/sglang_contract.json`）读取原始字节，校验封闭 Schema 并计算 `content_id(DigestDomain.SHARED, doc)`，与 C++ `prologue_sglang::contract_digest()` 严格逐字节、逐摘要一致。

---

## 五、零黑魔法 SGLang `4e155ecc` ABI 钩子、PP `pp_loop_size` 游标与分配器提纯

### 5.1 彻底拔除全部 3 处运行期黑魔法（对照 `third_party/sglang` 实仓行号）

在 `src/python/prologue/integrations/frameworks/sglang/abi/profiles/rev_4e155ecc.py` 中集中实现针对固定提交 `4e155ecc31af486c2878af4943a41c8378f69525` 的显式版本化边界驱动器（加载时校验上游 revision 与目标方法 `inspect.signature` 参数名列表，任何漂移立即抛出结构化 `unsupported_abi`，零 `ast`、零 `exec`、零 `sys.settrace`、零 `sys._getframe`）：

1. **替换黑魔法 #1：`AllocationPrefixes`（原 `sglang/shared/selection.py:44–112` 的 `ast.parse` + `exec`）**：
   - **上游实仓锚点**：`third_party/sglang/python/sglang/srt/mem_cache/common.py:454–531`（`alloc_for_extend`）。该函数 `L468–503` 计算每个请求的 `prefix_len = len(req.prefix_indices)`、总 `extend_num_tokens`、分页对齐条件下 `extend_lens`、`req_pool_indices_tensor`、`prefix_lens_tensor` 与 `seq_lens_tensor`，随即在 `L504` 调用 `req_to_token_pool.alloc(bs)`，在 `L515–518` 调用 `token_to_kv_pool_allocator.alloc_extend(...)`。
   - **净室替换**：在 `rev_4e155ecc.py` 中围绕 `req_to_token_pool.alloc` 与 `token_to_kv_pool_allocator.alloc_extend` 的公开方法边界（加上固定版本的纯确定性张量前缀构造器 `build_extend_prefix_tensors_4e155ecc(batch)`，直接算术构造 `prefix_lens_tensor` / `seq_lens_tensor` / `extend_num_tokens` 而非 AST 切源码 `exec`！）获取完全逐位相同的输入张量与观测边界。
2. **替换黑魔法 #2：`AllocationIndices`（原 `sglang/shared/selection.py:114–205` 的 `ast.parse` + `sys.settrace`）**：
   - **上游实仓锚点**：`third_party/sglang/python/sglang/srt/mem_cache/allocator/paged.py:45–103`（`PagedTokenToKVPoolAllocator.alloc_extend_naive`）。该函数在 `L66–81` 用纯 PyTorch 向量算子计算 `last_loc + 1`、判定跨越页边界的 `num_new_pages_per_req`、`num_Pages = torch.sum(num_new_pages_per_req)`，在 `L82–84` 调用 `self.alloc(num_pages * self.page_size)` 取得新页 token 槽位，最后在 `L85–102` 填充尾页部分槽位与新页槽位返回 `out_indices`。
   - **净室替换**：无需 `sys.settrace` 逐行中断解释器！在 `rev_4e155ecc.py` 中对 `PagedTokenToKVPoolAllocator.alloc_extend_naive` 注册显式版本化包装器：包装器捕获输入 `(prefix_lens, seq_lens, last_loc, extend_num_tokens)`，拦截内部公开子调用 `self.alloc(...)` 记录实际分配的 `new_pages` 张量，并由固定版本确定性索引分解函数 `decompose_paged_extend_4e155ecc(page_size, prefix_lens, seq_lens, last_loc, allocated_tokens, out_indices)` 直接验证并提取 `(tail_tokens_per_req, new_pages_per_req, out_indices)`，CPU 单测可与原生 `alloc_extend_naive` 逐元素 `torch.equal` 对拍！
3. **替换黑魔法 #3：`requests.py:102`（`sys._getframe(1).f_locals.get("mb_id") == 0`）与全路径 PP `PipelineCursor` 对齐（`L733`）**：
   - **上游实仓锚点**：
     - `scheduler_pp_mixin.py:540–541`（`init_pp_loop_state`）：`self.pp_loop_size = self.pp_size + self.pp_async_batch_depth`，初始化 `running_mbs = [ScheduleBatch(...) for _ in range(self.pp_loop_size)]`、`mbs = [None] * self.pp_loop_size`；
     - 标准 PP 循环（`event_loop_pp`，`L95–220`）：外层 `while True` 为一轮 `round`，内层 `for mb_id in range(self.pp_loop_size):`（`L99`），每槽首句调 `recv_requests()`（`L101`），随后求 `mbs[mb_id] = self.get_next_batch_to_run()`（`L111`），非空时调 `_pp_launch_batch(mb_id, ...)`（`L129`）；
     - PD Prefill 循环（`event_loop_pp_disagg_prefill`，`L223–365`）：`for mb_id in range(self.pp_loop_size):`（`L234`），首句 `recv_requests()`（`L235`），求 `get_new_batch_prefill()` / `maybe_prepare_mlp_sync_batch()`（`L250–251`），非空时 `_pp_launch_batch(mb_id, ...)`（`L269`）；
     - PD Decode 循环（`event_loop_pp_disagg_decode`，`L368–481`）：`for mb_id in range(self.pp_loop_size):`（`L380`），首句 `recv_requests()`（`L381`），求 `get_next_disagg_decode_batch_to_run()`（`L401`），非空时 `_pp_launch_batch(mb_id, ...)`（`L423`）。
   - **净室 `PipelineCursor` 状态机（`sglang/shared/pipeline_calls.py` + `rev_4e155ecc.py`）**：
     - 在 `init_pp_loop_state` 边界读取并锁定 `pp_loop_size = pp_size + pp_async_batch_depth`（当 `pp_size == 1` 时 `pp_loop_size = 1, pp_async_batch_depth = 0`）；
     - 每次槽首 `recv_requests` 边界触发确定性推进：首槽 `slot = 0`（`round` 自 `0` 起，每完成 `pp_loop_size` 个原生槽后 `round += 1, slot = 0`，**绝不按 `pp_size` 截断，也绝不按非空 batch 计数跳跃！**）；`requests.py:102` 的首微批判定直接读取 `cursor.slot == 0`，彻底删除 `sys._getframe`；
     - 在每槽批选择返回边界封存当前槽记录 `{round, slot, pp_loop_size, has_batch: next_batch is not None}`；当 `has_batch == True` 进入 `_pp_launch_batch(mb_id, ...)` 时强制断言显式入参 `mb_id == cursor.slot`（不一致立即抛协议错误，零静默错位）；空槽（`has_batch == False`）同样产生确定性槽位推进记录，保证跨轮次 occurrence 零漂移。
   - **`pp_async_batch_depth` 全链路贯通**：在 `sglang/shared/configuration.py`（`NativeConfiguration`，默认 `0`，校验受检非负整数且 `pp == 1` 时必须为 `0`）、`sglang/control/scheduler.py`、`sglang/observation/worker_layout.py` 与 C++ `src/engine/adapters/sglang/serving.cpp` 中同批补齐 `pp_async_batch_depth` 字段校验与 `pp_loop_size = pp_size + pp_async_batch_depth` 计算。

### 5.2 分配器 `pages.free` 实证提纯（`L739`）

1. 修改 `src/python/prologue/integrations/frameworks/sglang/shared/resources.py:178–190` 与 `control/resources.py:231–232`：
   - 彻底删除 `condition["release_target_empty"]` 字段及任何基于宿主暂存释放队列瞬态空/非空的 `noop/staged` 伪分支；
   - 保留真实物理协议属性：静态 `page_reuse` 配置、完整 `page_size`、每个释放成员的 `{request_id, prefix_len, extend_len, page_layout}`、尾页与实际释放页数。

---

## 六、确定性 CPU 门控设计（`stage2_template_closure` + `stage2_sglang_contract`）

在 `src/engine/CMakeLists.txt` 中注册两个新 `deterministic` 标签 CTest，并同步纳入 `prologue-cli self-check`（全套 5 个 CTest 在已构建 Release 下 C++ 子套件 `< 2.0s`、C++/Python 全量门 `< 5.0s`）：

### 6.1 `stage2_template_closure`（C++ 模板引擎净室单测 + 闭合增量 CLI 端到端）

1. **五层摘要规范性与未知字段拒绝**：验证 `TemplateDefinition`、`TemplateInterface`、`TemplateFrame` 在键乱序输入下生成相同 v2 摘要；注入未知字段、坏 `schema_version`、负上限或 `NaN` 立即返回 `invalid_schema` / `unsupported_version`。
2. **`InterfaceId` 全四向因果闭包黄金向量（覆盖 §4.1 表 `L709–712` 全部 4 组向量）**：
   - **向量 1（`in -> out`）**：模板 A、B 的 `i`、`o` 端口声明完全一致，A 含 `i -> o` 而 B 无路径 $\rightarrow$ A `causality = [{from_boundary:"i", to_boundary:"o"}]`，B `causality = []`，`InterfaceId` 不同；父调用要求 `i -> o` 时仅 A 入选。
   - **向量 2（`out -> out` 与父层成环拒斥）**：叶 A 为 `i -> a -> b`，叶 B 为 `i -> a, i -> b`（`a, b` 均为输出）$\rightarrow$ A 多出 `{from_boundary:"a", to_boundary:"b"}`，`InterfaceId` 不同；父层加回边 `b -> a` 时，A 精确返回 `Err(ErrorCode::cycle)`，B 成功组合并生成闭合父图！另覆盖 `in -> in`、`out -> in` 及同名输入/输出端口（`in:x` vs `out:x`）向量。
   - **向量 3（状态槽作用域隔离）**：引用 `kv` 域 `{owner_scope:"decode", slot_name:"p"}` 但接口仅声明 `owner_scope:"prefill"` $\rightarrow$ 返回 `Err(ErrorCode::invalid_reference)`；补齐 `decode` 声明与 `read` 权限后通过。
   - **向量 4（`RebindingCertificate` 越权原子回滚）**：闭合叶读取 `p` 映射到目标可读同型槽通过；将叶改为 `write` 或重绑定至仅 `read` 槽时返回 `Err(ErrorCode::unauthorized_rebinding)`，断言目标 `TemplateLibrary` 摘要与对象表在失败前后 100% 不变。
3. **`Guard` 可判定片段与候选选择唯一性**：
   - 合法重叠等价（两个分片来源导入同义帧，适用域重叠）$\rightarrow$ 不报错，确定性选最小摘要代表并合并 `provenance_ids`；
   - 真歧义（适用域重叠但子图拓扑或边界效应不同）$\rightarrow$ 返回 `Err(ErrorCode::ambiguous_template)`；
   - 非法守卫（动态变量乘法 `mul(x, y)`、`floor_div`、超深嵌套）$\rightarrow$ `invalid_schema`；线性组合 `INT64_MAX` 溢出 $\rightarrow$ `Err(ErrorCode::overflow)`；无匹配候选 $\rightarrow$ `Err(ErrorCode::template_gap)`。
4. **`map_members` 符号化展开向量**：
   - 单一 `prebuilt_*` 定义在同一库内依次对 `K = 0`、`K = 1`、`K = 2`、`K = 4`、异长 `(prefix_len, extend_len)` 及 `has_grammar` / `retracted` 布尔组合执行实例化：断言 `K = 0` 生成 `count=0, sum=0, all=true, any=false, min=null, max=null` 且图中 `device`/`transfer` 工作数为 `0`、状态访问数为 `0`；断言 `sum` 累加超 `INT64_MAX` 返回 `Err(ErrorCode::overflow)`；断言无串行/归约声明的共享状态重复写返回 `Err(ErrorCode::conflict)`。
5. **旧嫁接整链裁撤负向验证与活跃增量正验**：
   - 调用 `./prologue join-observation`、`./prologue template-evidence`、`./prologue supplement-template` 均确定性非零退出报错（未知命令）；库 JSON 注入 `"alternatives"` 字段被封闭解码器拒绝；
   - 调用 `./prologue instantiate` 正向产出 Stage 1 兼容 `CoarseGraph`；通过 Python `TemplatePublication`（`host/libraries/templates.py`）执行真实闭合叶增量导入并落盘重读 `TemplateCatalog` v2 分片。

### 6.2 `stage2_sglang_contract`（共享契约同源验证 + 零黑魔法 ABI + PP/PD 槽位矩阵）

1. **三端同源字节与 `shared` 域摘要一致性**：
   - 比对源码 `src/shared/sglang_contract.json`、C++ `prologue_sglang` 编译期嵌入字节、Python wheel 安装资源路径以及 `docker/images/{sglang,control}/Dockerfile` 安装声明：断言 `DigestDomain::shared` 摘要 64 位十六进制完全一致；注入未知字段、重复动作名或坏门控枚举立即被 C++ 与 Python 双端拒绝。
2. **集合通信唯一拼写对拍**：
   - 遍历 `uniform`（8 项含 `quant_all_reduce` 与 `reduce`）、`split`（3 项）、`expert`（2 项）、`p2p`（`transfer`），断言 C++ `adapters/sglang/templates.cpp` 与 Python `ascend/host/services.py` 导出完全相同的分类与载荷一致性判定结果（尤其验证 `transfer` 不再落入 `uniform`）。
3. **全仓零黑魔法静态与运行期双重门禁**：
   - 扫描 `src/python/prologue/integrations/frameworks/sglang/` 全部 `.py` AST，禁止出现 `ast.parse`、`exec`、`compile`、`sys.settrace`、`sys._getframe`、`inspect.getsourcelines`；运行期挂载审计钩子确认预测/采集辅助路径零触发 `PyEval_SetTrace` 或动态 `exec`。
4. **`rev_4e155ecc` 纯 CPU 张量级确定性对拍与 `unsupported_abi` 负例**：
   - 在纯 CPU PyTorch 张量（若宿主无 `torch` 则构造最小确定性替身 + 在装有 CPU `torch` 的建模/worker 环境跑实仓 `third_party/sglang` `4e155ecc` `PagedTokenToKVPoolAllocator` 对拍）验证前缀张量与页表索引分解逐位相等；
   - 篡改模拟上游 revision 字符串或函数签名参数名，断言 `rev_4e155ecc` 立即抛出 `unsupported_abi`。
5. **PP 循环三路径 × 空槽 × `pp_async_batch_depth` 全矩阵验证（`L733`）**：
   - 覆盖三条真实循环结构：**标准 PP**（`L95`）、**PD Prefill**（`L223`）、**PD Decode**（`L368`）；
   - 在每条路径上运行 5 组确定性批次到达剧本：① 前导空槽 `[None, B0, B1, B2]`；② 中间空槽 `[B0, None, B1, None]`；③ 尾部空槽 `[B0, B1, None, None]`；④ 连续两整轮全空槽后恢复有批；⑤ `pp_size = 2, pp_async_batch_depth = 2`（即 `pp_loop_size = 4`）：断言每步输出的 `{round, slot, pp_loop_size, has_batch}` 与原生 `mb_id` 100% 吻合（`slot` 按 `0..3` 循环再升 `round`，绝不在 `slot == 1` 提前翻轮，也绝不因空槽漏记导致后续动作 occurrence 位移），且 `requests.py` 仅在 `slot == 0` 触发首槽入口逻辑。
6. **`pages.free` 实证非裂变验证**：
   - 构造相同 `(page_size, page_reuse, members)` 下宿主待释放缓存池「空」与「非空」两次 `pages.free` 调用，断言生成的动作条件与 `TemplateEntry` 命中的 `frame_id` 完全相同（零 `release_target_empty` 伪分支），同时缺页表几何的聚合请求被确定性拒绝。
