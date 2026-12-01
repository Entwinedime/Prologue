# Stage 2 架构与工程实施规划（`planner-gemini` 独立盲规）

> **基线提交**：`f201084`（Stage 1 封板，分支 `refactor/clean-architecture`）  
> **对标依据**：`docs/multi-agent-worflow-20261130/global-blueprint.md`（v2.1 §2.2、第四章 §4.1–§4.3、§5.1、§7.5）、`stages/stage-02/mandate.md`、`docs/review-contract.md`  
> **硬红线声明**：① 绝对不修改 `src/shared/cost_families.json` 及其 Stage 5 读取链（`MF-01`）；② 0 卡时 NPU，全部门禁纯 CPU 确定性运行（C++ `< 2.0s`，全门禁 `< 5.0s`）；③ `src/engine/core/templates/*` 与 `src/engine/adapters/*` 全部公开头文件纳入 `-fsyntax-only -H` 零 `<nlohmann/` 审计；④ 全仓零运行时 AST 改写/`exec`/`sys.settrace`/`sys._getframe`、零 `supplement.cpp`/`ObservedBranch`/三条旧嫁接 CLI。

---

## 一、全仓穿透盘点与删除 / 合并 / 迁移总清单

本节给出 Stage 2 **三个原子联动包（Package A / B / C）** 及上下游活跃调用点的精确文件路径、行号与动作清单，确保无孤儿引用、无向后兼容胶水层。

### 1.1 彻底删除项（物理删除 + 调用链清零）

| 类别 | 精确路径与行号 | 删除对象 | 替代机制与下游联动 |
|---|---|---|---|
| C++ 模板嫁接实现 | `src/engine/core/templates/supplement.cpp`（全文件 L1–327） | `TemplateLibrary::evidence`、`supplement`、`join_observation`、`MeasuredCalls`、`CandidateBindings` | 删除源文件并从 `src/engine/CMakeLists.txt:58` 移除；多库合并由五层内容寻址 `TemplateLibrary::compose_and_link()` 统一承担 |
| C++ 家族索引旧文件 | `src/engine/core/templates/families.cpp`（全文件） | `TemplateSelection::FamilyIndex` 旧结构 | 合并重写至 `src/engine/core/templates/selection.{hpp,cpp}`（基于 `(AbiId, ActionKind, BranchTag)` 分桶 + 可判定 `Guard`），从 `src/engine/CMakeLists.txt:56` 移除 |
| C++ 数据结构 | `src/engine/core/templates/library.hpp:204,222,232-235,273-275` | `struct ObservedBranch`、`TemplateFrame::alternatives`、`evidence()`、`supplement()`、`join_observation()` | 由 Layer 3 不可变内容寻址 `TemplateFrame` + Layer 4 多 `TemplateEntry` 分桶 + Layer 5 `RebindingCertificate` 替代 |
| C++ CLI 命令 | `src/engine/tools/commands.cpp:293-308,392-394` | `join-observation`、`template-evidence`、`supplement-template` 三条命令 | 全部移除；`link-templates` 升级支持同 worker 多观测库纯集合并 + 跨 worker `RebindingCertificate` 链接 |
| Python 活跃调用旧 CLI | `src/python/prologue/host/libraries/templates.py:90-104` | `TemplatePublication.assemble()` 调用 `self.model.run_model("join-observation", ...)` | 改为将 `[current, observed_1, ...]` 写入临时列表并单次调用 `link-templates`，产出规范化五层内容寻址 `TemplateLibrary` v2 |
| Python AST+`exec` 黑魔法 | `src/python/prologue/integrations/frameworks/sglang/shared/selection.py:43-112` | `AllocationPrefixes` 中 `inspect.getsourcelines` + `ast.parse` + AST 改写 + `exec(compile(...))` | 替换为 `abi/profiles/rev_4e155ecc.py` 中显式版本绑定回调 `alloc_for_extend_4e155ecc` |
| Python `sys.settrace` 黑魔法 | `src/python/prologue/integrations/frameworks/sglang/shared/selection.py:114-205` | `AllocationIndices` + `AllocationIteration` 中 `inspect.getsourcelines` + `ast.parse` + `sys.settrace` | 替换为 `abi/profiles/rev_4e155ecc.py` 中显式版本绑定回调 `alloc_extend_naive_4e155ecc` |
| Python `sys._getframe` 黑魔法 | `src/python/prologue/integrations/frameworks/sglang/control/requests.py:3,102` | `import sys` 及 `sys._getframe(1).f_locals["mb_id"] == 0` | 替换为 `shared/pipeline_calls.py` 的显式 `PipelineCursor` 状态机（`init_pp_loop_state` 初始化 + `recv_requests` 确定性递增 + `_pp_launch_batch(mb_id)` 自校验） |
| 人造状态拆分 `release_target_empty` | `src/python/prologue/integrations/frameworks/sglang/shared/resources.py:174-191`；`src/python/prologue/integrations/frameworks/sglang/control/resources.py:231-232` | `condition["release_target_empty"]`（及任何 `noop`/`staged` 人造分支） | 彻底删除 `release_target_empty`；`pages.free` 仅按真实源码分支守卫（`release_tokens == 0 / > 0`、`release_grouped == 0 / 1`、`release_index_bytes`）经验归类；`PageAllocator.free()` 仅返回 `len(pages)`（不改动 Stage 3 C++ `service.cpp:159-169`） |
| 按批次大小 `K` 硬编码守卫 | `src/python/prologue/integrations/frameworks/sglang/shared/resources.py:359,436-438` | `prebuilt_batches = {"prebuilt_prepare", "prebuilt_commit", "prebuilt_result"}` 及 `guards.append(["eq", "members", scope["parameters"]["members"]])` | 彻底删除硬编码 `eq members K` 守卫；由五层模板引擎 `map_members` IR（含 `K=0` 恒等语义）对任意 `K` 一次泛化 |
| 双份集体通信硬编码白名单 | `src/engine/adapters/sglang/templates.cpp:27-32,338-340`；`src/python/prologue/integrations/platforms/ascend/host/services.py:108-109` | C++ 7 元 `uniform`（缺 `transfer`）与 7 元 `resource_calls` 硬编码数组；Python 7 元 `uniform`（缺 `reduce`） | 统一迁入 `src/shared/sglang_contract.json`；C++ 读取 CMake 编译期嵌入常量，Python 读取 `prologue.common.sglang_contract` |

### 1.2 全仓同步迁移与新增项清单

| 路径 | 动作 | 核心变更 |
|---|---|---|
| `src/shared/sglang_contract.json` | **新增** | SGLang 契约单一真理源（`schema_version: 2`，ABI 版本、集体通信拼写矩阵、动作边界、资源调用、PP 游标契约、`pages.free` 经验归类策略） |
| `src/engine/core/contracts/diagnostic.hpp` | **扩展** | `ErrorCode` 新增 `unsupported_version`、`unsupported_abi`、`cycle`、`template_gap`、`ambiguous_template`、`unauthorized_rebinding`，补全 `error_name()` |
| `src/engine/core/templates/{guard,rebinding}.hpp` + `guard.cpp` | **新增** | 可判定 `Guard` AST/校验/求值/静态重叠检测；`RebindingCertificate` 数据结构与 6 维授权校验 |
| `src/engine/core/templates/{library,selection,entries,production}.hpp` + `{interface,local,validation,selection,bindings,library,production,instance}.cpp` | **重写迁移** | 100% 脱离 `nlohmann::json` 与 `core/legacy/`，迁至 Stage 1 净室 `StructuredValue`/`JsonDocument`/`content_id`/`visible_reachability`；实现五层模型、`InterfaceId` 四向可达、`map_members` IR（支持 `K=0`）、O(1) 分桶选择与 `RebindingCertificate` |
| `src/engine/adapters/sglang/contract_data.hpp.in` + `contract.{hpp,cpp}` | **新增** | CMake 嵌入 `src/shared/sglang_contract.json` 并用 `JsonDocument::parse` + `content_id(DigestDomain::shared, ...)` 解析与校验 |
| `src/engine/adapters/{registry.{hpp,cpp},sglang/{templates,workers,actions,serving}.{hpp,cpp}}` | **迁移** | **全部公开 `.hpp`**（含 `registry.hpp`、`sglang/{contract,templates,workers,actions,serving}.hpp`）100% 脱离 `<nlohmann/`（仅使用 `StructuredValue` 与前向声明）；`registry.cpp`、`contract.cpp`、`templates.cpp`、`workers.cpp`、`actions.cpp` 100% 脱离 `<nlohmann/`；仅 `adapters/sglang/serving.cpp` 私有桥接 Stage 3 `core/serving/*`（待 Stage 3 迁移 `core/serving/` 时移除该桥接） |
| `src/engine/CMakeLists.txt` | **升级** | 拆分净室目标 `prologue_templates`（仅链 `prologue_graph`）、`prologue_adapters`（仅链 `prologue_templates`）与 `prologue_sglang_serving`（私有桥接 `prologue_core`）；嵌入 `sglang_contract.json` 并纳入 `engine_inputs` 参与 `PROLOGUE_BUILD_ID` 哈希；扩展 `-fsyntax-only -H` 头文件审计覆盖 `core/contracts/*.hpp` + `core/graph/*.hpp` + `core/templates/*.hpp` + `adapters/**/*.hpp`；新增 `stage2_template_closure`、`stage2_sglang_contract` 两个 CTest 与原生测试二进制 |
| `src/engine/core/performance/work_costs.cpp:158-163`；`src/engine/tools/{commands,serving,local_graphs}.cpp` | **适配** | 适配 `TemplateDefinition`/`TemplateLibrary`/`Framework` 的 `StructuredValue` 返回类型（`work_costs.cpp` 仅在 Stage 5 之前用 `legacy_json(definition->document())` 过渡）；`tools/commands.cpp` 删除 3 条旧 CLI；`tools/serving.cpp` 的 `PublishedTemplates` 改用 `JsonDocument::read` 校验五层库 |
| `src/python/prologue/common/sglang_contract.py` | **新增** | 确定性加载 `sglang_contract.json`（源码树 -> control 镜像布局 -> wheel `importlib.metadata` -> `sys.prefix`），无硬编码回退，计算与 C++ 位一致的 `content_id(DigestDomain.SHARED, doc)` |
| `src/python/prologue/integrations/frameworks/sglang/abi/{contract.py,registry.py,profiles/rev_4e155ecc.py}` | **升级** | `NativeSymbols` 补齐 `scheduler_init_pp_loop_state`、`scheduler_recv_requests`、`mem_cache_common_*` 等符号；`registry.py` 校验所选 revision 必在 `sglang_contract.json` `supported_abi_revisions` 内；`rev_4e155ecc.py` 提供零黑魔法显式回调 `alloc_for_extend_4e155ecc`、`alloc_extend_naive_4e155ecc`、`pp_loop_hooks_4e155ecc` |
| `src/python/prologue/integrations/frameworks/sglang/shared/{selection.py,resources.py,pipeline_calls.py}` | **净化** | 删除 `ast`/`exec`/`settrace`、删除 `release_target_empty`、删除 `prebuilt_batches` 硬编码 `eq members K` 守卫、引入 `PipelineCursor` 产出精确 `{round, slot, pp_loop_size, has_batch}` |
| `src/python/prologue/integrations/frameworks/sglang/control/{requests.py,resources.py,scheduler.py}` | **净化接缝** | 删除 `requests.py` `sys._getframe(1)`，改用 `scheduler.pp_cursor`；`resources.py:231-232` 不再传递 `destination_empty` 给 `condition`；`scheduler.py` 在 `__init__` 安装 `PipelineCursor` 并在 `_pp_launch_batch(mb_id, ...)` 校验 `pp_cursor.slot == mb_id` |
| `src/python/prologue/integrations/frameworks/sglang/observation/pipeline.py` | **对齐** | 在 `PipelineCuts.install()` 挂载 `PipelineCursor` 的 `init_pp_loop_state` 与 `recv_requests` 钩子，并在 `launch` 校验 `cursor.slot == mb_id` |
| `src/python/prologue/integrations/platforms/ascend/host/services.py:108-109` | **对齐** | 删除硬编码 `uniform = {...}`，改用 `load_sglang_contract().uniform_payload_operations` |
| `src/python/prologue/host/libraries/{release.py,templates.py}` | **适配** | `release.py` `TemplateCatalog` 透传五层 `interfaces`/`frames`/`entries`/`rebinding_certificates` 与 `schema_version: 2`；`templates.py` 删除 `join-observation` 调用改为 `link-templates` |
| `pyproject.toml:39`；`docker/images/sglang/{pyproject.toml,Dockerfile}`；`docker/images/control/Dockerfile` | **打包同步** | 全链路同步打包 `src/shared/sglang_contract.json` 到 `share/prologue/sglang_contract.json` |
| `src/engine/tests/stage1.py:245` | **1 行对齐** | 将 synthetic fixture 的 `"framework_revision": "fixture"` 更新为 `"4e155ecc31af486c2878af4943a41c8378f69525"`（生产代码严禁为 `"fixture"` 开后门！） |
| `src/engine/tests/{stage2_headers.hpp,stage2_templates.cpp,stage2_contract.cpp,stage2.py}` + `src/python/prologue/host/cli/self_check.py` | **新增/注册** | 完整实现 `stage2_template_closure` 与 `stage2_sglang_contract` 确定性测试套件，并将 `self_check.py` 扩展为 5 项必跑 CTest（Stage 1 × 3 + Stage 2 × 2） |

---

## 二、核心数据结构与闭集合 JSON Schema 设计

### 2.1 `src/shared/sglang_contract.json`（`schema_version: 2`，闭集合）

> **严禁修改 `src/shared/cost_families.json`（`MF-01`）**。`sglang_contract.json` 独立存在，其规范哈希由 `content_id(DigestDomain::shared, contract_doc)`（即 `SHA-256("prologue.shared.v2:" || canonical_utf8(doc))`）唯一确定，与 Stage 1 `ReleasePreimage.sglang_contract_digest` 字段完全贯通。

```json
{
  "schema_version": 2,
  "framework": "sglang",
  "default_abi_revision": "4e155ecc31af486c2878af4943a41c8378f69525",
  "supported_abi_revisions": [
    "4e155ecc31af486c2878af4943a41c8378f69525"
  ],
  "abi_profiles": {
    "4e155ecc31af486c2878af4943a41c8378f69525": {
      "capabilities": ["native_hooks", "one_batch", "pd_receiver"],
      "pp_loop_formula": "pp_size + pp_async_batch_depth",
      "pp_loop_methods": [
        "event_loop_pp",
        "event_loop_pp_disagg_prefill",
        "event_loop_pp_disagg_decode"
      ],
      "pp_cursor_fields": ["round", "slot", "pp_loop_size", "has_batch"]
    }
  },
  "collectives": {
    "uniform_collective_operations": [
      "all_gather",
      "all_gather_into_tensor",
      "all_reduce",
      "broadcast",
      "reduce",
      "reduce_scatter",
      "reduce_scatter_tensor"
    ],
    "p2p_transfer_operations": [
      "transfer"
    ],
    "variable_collective_operations": [
      "all_to_all",
      "all_to_all_v"
    ],
    "hccl_receive_count_operations": [
      "reduce_scatter",
      "reduce_scatter_tensor"
    ]
  },
  "actions": {
    "resource_calls": [
      "cache.finished",
      "cache.unfinished",
      "eviction",
      "pages.flush",
      "pages.free",
      "pages.sort",
      "slots.free"
    ],
    "allocation_branches": [
      "decode_pages",
      "decode_tail",
      "extend_kernel",
      "extend_naive",
      "token"
    ],
    "allocation_naive_parts": [
      "existing_page",
      "full_pages",
      "last_page"
    ],
    "pages_free_policy": {
      "mode": "empirical_structural",
      "parameters": [
        "page_size",
        "release_tokens",
        "release_grouped",
        "release_index_bytes",
        "released_pages"
      ],
      "forbidden_condition_keys": ["release_target_empty"],
      "forbidden_branches": ["noop", "staged"]
    },
    "map_members_owners": [
      "prebuilt_prepare",
      "prebuilt_commit",
      "prebuilt_result"
    ],
    "stream_roles": ["schedule", "forward", "copy"]
  }
}
```

**跨语言一致性不变量**：
1. C++ `adapters/sglang/templates.cpp` 消费 `collectives.uniform_collective_operations`、`collectives.variable_collective_operations`、`collectives.p2p_transfer_operations`、`actions.resource_calls`、`actions.pages_free_policy.forbidden_condition_keys`、`actions.map_members_owners`；若任何观测/模板 `condition` 出现 `release_target_empty` 或未在契约中声明的集体通信操作名，C++ 直接返回 `ErrorCode::invalid_value`。
2. Python `AscendTransportProfile`（`ascend/host/services.py`）消费 `uniform_payload_operations = frozenset(uniform_collective_operations) | frozenset(p2p_transfer_operations)`（含 `reduce` 与 `transfer`，彻底消除 C++ 缺 `transfer`、Python 缺 `reduce` 的历史裂痕！）及 `hccl_receive_count_operations`。
3. 任何未在 `supported_abi_revisions` 列表中的 `framework_revision`（含旧 `"fixture"` 或未知 git sha），在 C++ 模板编译/加载与 Python `abi.registry.select()` 均直接报 `ErrorCode::unsupported_abi` / `ValueError`。

---

### 2.2 五层内容寻址模板库 `TemplateLibrary` v2 Schema（闭集合）

#### 域分离与 Content ID 映射（复用 Stage 1 `DigestDomain`）
- Layer 1 `DefinitionId` = `content_id(DigestDomain::template_definition, definition_body)`（前缀 `prologue.template.v2:`）
- Layer 2 `InterfaceId` = `content_id(DigestDomain::interface, interface_body)`（前缀 `prologue.interface.v2:`）
- Layer 3 `FrameId` = `content_id(DigestDomain::template_frame, frame_body)`（前缀 `prologue.template-frame.v2:`）
- 契约摘要 `sglang_contract_digest` = `content_id(DigestDomain::shared, contract_doc)`（前缀 `prologue.shared.v2:`）
- `AbiId` = `framework + ":" + abi_revision + ":" + sglang_contract_digest`（单值强绑定框架、上游版本与契约字节）

#### 顶层闭集合结构（拒绝任何未知字段，缺失或 `schema_version != 2` 报 `ErrorCode::unsupported_version`）
```json
{
  "schema_version": 2,
  "abi_id": "sglang:4e155ecc31af486c2878af4943a41c8378f69525:<64-hex>",
  "abi_revision": "4e155ecc31af486c2878af4943a41c8378f69525",
  "sglang_contract_digest": "<64-hex>",
  "domain": { "...": "..." },
  "local_domain": { "...": "..." },
  "resources": [ { "...": "..." } ],
  "definitions": [
    {
      "role": "...",
      "implementation": "...",
      "parameters": ["..."],
      "resources": [ { "kind": "...", "role": "...", "serial": true } ],
      "scopes": [ "..." ],
      "events": [ "..." ],
      "edges": [ "..." ],
      "ports": [ "..." ],
      "work": [ { "repeat_count": 1, "...": "..." } ],
      "kv_accesses": [ "..." ],
      "slot_accesses": [ "..." ],
      "state_slots": [
        { "owner_scope": 0, "state_domain": "local", "slot_name": "kv:0", "permissions": ["read"] }
      ],
      "comm_groups": [
        { "group_role": "tp", "operation": "all_reduce", "direction": "collective", "payload_dtype": "torch.bfloat16", "payload_class": "uniform" }
      ],
      "children": [
        { "site": "...", "interface_id": "<64-hex>", "arguments": { "...": "..." } }
      ],
      "map_members": [
        {
          "collection": "members",
          "item_var": "member",
          "order": "sequential",
          "body_interface_id": "<64-hex>",
          "body_arguments": { "elements": "new_tokens" },
          "entry_event": 0,
          "exit_event": 1,
          "reductions": [
            { "target": "input_tokens", "op": "sum", "expr": "new_tokens", "empty_identity": 0 },
            { "target": "members", "op": "count", "empty_identity": 0 }
          ],
          "row_binding": {
            "table": "request_to_token",
            "parent_port": "cache_locations",
            "source_port": "source",
            "destination_port": "destination",
            "offset_expr": "prefix_sum(new_tokens)",
            "length_expr": "new_tokens"
          }
        }
      ]
    }
  ],
  "interfaces": {
    "<interface_id_64hex>": {
      "ports": [
        { "name": "call.enter", "direction": "input", "use": "control", "relation": "control", "tensor": null }
      ],
      "state_slots": [
        { "slot_name": "kv:0", "state_domain": "local", "value_type": "kv_pages", "permissions": ["read"] }
      ],
      "comm_groups": [
        { "group_role": "tp", "operation": "all_reduce", "direction": "collective", "payload_dtype": "torch.bfloat16", "payload_class": "uniform" }
      ],
      "boundary_effects": [
        { "port": "cache_locations", "state_slot": "local/kv:0", "mode": "write", "permission": "write" }
      ],
      "boundary_aliases": [
        { "port": "argument.v", "state_slot": null, "target_port": "result", "target_state_slot": null }
      ],
      "reachability": {
        "in_to_out": [ [0, 1] ],
        "out_to_out": [ [1, 2] ],
        "in_to_in": [],
        "out_to_in": []
      }
    }
  },
  "frames": {
    "<frame_id_64hex>": {
      "definition_id": "<64-hex>",
      "interface_id": "<64-hex>",
      "site": "...",
      "constants": { "...": 0 },
      "resources": [0],
      "guard": { "kind": "const", "value": true },
      "state_input": null,
      "state_bindings": { "...": "..." },
      "children": [ "<child_frame_id_64hex>" ],
      "map_body_frames": [ "<body_frame_id_64hex>" ]
    }
  },
  "entries": [
    {
      "abi_id": "sglang:4e155ecc31af486c2878af4943a41c8378f69525:<64-hex>",
      "action_kind": "segment",
      "branch_tag": "owner=prebuilt_prepare|entry=call.enter|exit=call.return|phase=prefill",
      "condition": { "...": "..." },
      "guard": { "kind": "const", "value": true },
      "frame_id": "<64-hex>",
      "interface_id": "<64-hex>",
      "observations": [ "..." ]
    }
  ],
  "rebinding_certificates": [
    {
      "source_library_digest": "<64-hex>",
      "donor_rank": 0,
      "target_rank": 1,
      "definition_id": "<64-hex>",
      "interface_id": "<64-hex>",
      "lane_map": [ { "donor_lane": 0, "target_lane": 0, "kind": "stream", "role": "compute", "serial": true } ],
      "state_slot_map": [
        {
          "donor_slot": { "state_domain": "local", "slot_name": "kv:0", "permissions": ["read"] },
          "target_slot": { "state_domain": "local", "slot_name": "kv:0", "permissions": ["read", "write"] }
        }
      ],
      "pool_geometry": {
        "page_size": 16,
        "kv_dtype": "torch.bfloat16",
        "pool_generation_invariant": true
      },
      "comm_group_map": [
        {
          "donor_group": "tp",
          "target_group": "tp",
          "member_count": 2,
          "direction": "collective",
          "payload_dtype": "torch.bfloat16",
          "payload_class": "uniform",
          "permissions_subset": true
        }
      ]
    }
  ]
}
```

> **向 `stage1.py` & `TemplateCatalog` 的精准兼容（零历史包袱）**：
> - `definitions` 保持规范数组（与 Stage 1 `stage1.py:1040,1059`、`WorkCosts`、`TemplateCatalog.write_shard` 完全匹配），每个元素的 `DefinitionId = content_id(DigestDomain::template_definition, definitions[i])` 独立于数组下标；发布分片（`write_shard`）将 `definitions[i]` 替换为 `{"id": i, "object": "<64-hex>"}` 并将规范 JSON 写入 `definitions/<64-hex>.json`，`PublishedTemplates::read` 用 `JsonDocument::read` 验证哈希后还原。
> - `TemplateDefinition` 内部工作项严格沿用 Stage 1 闭集合（`repeat_count >= 1` 整数校验，拒收 `parts`/`parts_ns`/`secondary_coarsening`）。

---

### 2.3 五大核心算法规范

#### 算法 1：`InterfaceId` 四向可达性计算（`src/engine/core/templates/interface.cpp`）
1. 收集当前 `TemplateDefinition` 的全部外部可见边界端口，按规范序 `(direction, name, use, relation)` 排序并赋槽位 `0..P-1`；记录每个可见端口对应的内部事件下标 `visible_events[p]`。
2. 构建完整内部有向图 `successors`：
   - 加入所有显式 `edges`（`control`/`data`/`order`/`state`/`signal`）；
   - 加入所有 `work` 区间的 `start -> finish` 边；
   - 对每个 `child` 调用及每个 `map_members` 节点：读取子接口的 `reachability` 四向矩阵，按端口绑定将子接口全部 `in_to_out`、`out_to_out`、`in_to_in`、`out_to_in` 因果边注入父图（对于 `map_members`，即使 `K=0` 也必须保留 `entry_event -> exit_event` 控制直连边，且在 `K>=1` 时组合单次 body 接口闭包！）。
3. 调用 Stage 1 净室 `visible_reachability(successors, visible_events)`（`src/engine/core/graph/reachability.hpp`）一次性计算精确可见传递闭包。
4. 按源端口与目标端口方向分类产出严格排序去重的四向索引对列表：
   - `in_to_out`: `(src_slot, dst_slot)` where `src.dir == Input && dst.dir == Output`
   - `out_to_out`: `(src_slot, dst_slot)` where `src.dir == Output && dst.dir == Output && src != dst`
   - `in_to_in`: `(src_slot, dst_slot)` where `src.dir == Input && dst.dir == Input && src != dst`
   - `out_to_in`: `(src_slot, dst_slot)` where `src.dir == Output && dst.dir == Input`
5. 连同规范排序的 `ports`、`state_slots`、`comm_groups`、`boundary_effects`、`boundary_aliases`，计算 `InterfaceId = content_id(DigestDomain::interface, preimage)`。任何四向可达矩阵或边界效应/别名/权限的细微变化都会改变 `InterfaceId`，彻底堵死"输入输出同型但隐蔽串扰不同"的非法替换。

#### 算法 2：`map_members` 参数化集合 IR 编译与实例化（`production.cpp` + `instance.cpp`）
- **编译期提炼（`production.cpp`）**：
  - 当一个作用域包含 1 个或多个带 `row_call`（或同构 per-member 作用域，如 `prebuilt_prepare` / `prebuilt_commit` / `prebuilt_result` 内的成员循环）且所有成员子帧共享同一 `InterfaceId`、同一 `DefinitionId`、同一 `body_arguments` 符号映射时，编译器不再输出 `K` 份固定 `children[0..K-1]`，而是自动折叠为 1 个 `MapMembersOp`（记录 `order`：`sequential` 若检测到 `child[i].exit -> child[i+1].enter` 顺序链，否则 `parallel`；提取 `reductions` 与 `row_binding`）及 1 个 `map_body_frames[0]`！
  - 若多个 `row_call` 子调用结构异构（不同 `InterfaceId` 或不同 `DefinitionId`），拒绝静默折叠，返回 `ErrorCode::invalid_value` 诊断。
- **实例化期展开（`instance.cpp`）**：
  - 给定目标调用的 `members = admitted_members(work)`（长度 $K \ge 0$）：
  - **归约计算（Checked `int64_t`）**：遍历 `reductions`，在 $K=0$ 时直接取 `empty_identity`（`sum -> 0`, `count -> 0`, `max -> empty_identity`（默认 `0`），`min` 必须显式给出 `empty_identity` 否则报错）；在 $K \ge 1$ 时使用 `checked_add`/`checked_mul`/`checked_floor_div`/`checked_mod` 逐成员计算并校验与调用参数一致（溢出即报 `ErrorCode::overflow`）。
  - **$K = 0$ 恒等语义**：产出 0 个子作用域、0 条子工作项、`RowPacking` 产出空 `slices: []` 且输出张量首维为 `0`，在 `entry_event -> exit_event` 间插入直接控制边保持因果连通，零崩溃、零空指针。
  - **$K \ge 1$ 展开**：对 $i = 0 \dots K-1$ 以单份 `body_frame` 实例化第 $i$ 个成员子图；`parallel` 模式全部从 `entry_event` 扇出并汇入 `exit_event`；`sequential` 模式将 $i$ 的出口事件连接至 $i+1$ 的入口事件；`row_binding` 用 `checked_add` 维护前缀和偏移 `offset` 绑定每个成员切片。

#### 算法 3：可判定 `TemplateGuard` 片段与静态/运行时无歧义检验（`guard.{hpp,cpp}` + `selection.{hpp,cpp}`）
- **严格可判定语法（封闭 AST）**：
  - 布尔组合：`const(bool)`、`and(g1, ...)`、`or(g1, ...)`、`not(g)`（最大嵌套深度 `<= 32`，节点数 `<= 256`）
  - 原子谓词仅允许三类：
    1. **有限枚举**：`in(param, [v1, ..., vm])`（`1 <= m <= 64`，`v_i` 为 `int64_t` 或 `string` 字面量）
    2. **闭整数区间**：`between(param, low_i64, high_i64)`（要求 `low_i64 <= high_i64`）
    3. **常系数线性关系（含常除数 Presburger 项）**：`linear(terms, op, rhs_i64)`，其中 `op ∈ {eq, ne, lt, le, gt, ge}`，每一项为 `coeff_i64 * atom`，`atom` 仅允许：标量参数名 `param`、或常正除数 `floor_div(param, const_pos_i64)` / `mod(param, const_pos_i64)`（除数须为字面正整数或从 `domain.implementation.page_size` / `frame.constants` 静态解析的已知正整数常量）。
  - **显式拒绝（返回 `ErrorCode::invalid_value`）**：双变量乘法 `mul(x, y)`、非常量除数 `floor_div(x, y)` / `mod(x, y)`、函数调用/递归、正则/任意代码字符串、超深嵌套。
  - **兼容规范化器**：支持将阶段内 SGLang 资源守卫（如 `["eq", ["mul", ["floor_div", "cache_tokens", "page_size"], "page_size"], 0]` 在 `page_size` 为域正整数常量时）自动规约为规范常系数 Presburger `Guard` 节点；若出现非常量乘除立即拒绝！
  - **求值与溢出**：全程使用 Stage 1 `checked_add`/`checked_mul`/`checked_floor_div`/`checked_mod`（`int64_t`），溢出直接返回 `ErrorCode::overflow`。
- **O(1) 分桶选择与重叠判据（`selection.{hpp,cpp}`）**：
  1. **建库期分桶**：按 `(abi_id, action_kind, branch_tag)` 构建哈希/有序桶 `buckets_`；`branch_tag` 由 `condition` 规范键序列确定性生成（不含任何 `release_target_empty` 或批次大小 `K`）。
  2. **建库期静态重叠检查（`validate()`）**：同一桶内对每对不同 `frame_id` 的候选 `(g_a, g_b)`：
     - 提取单变量区间投影、有限枚举交集及公共变量线性不等式组，检测 `g_a ∧ g_b` 是否存在明显冲突/重叠（含完全等价守卫、区间/枚举非空交集、已知观测点同时满足两守卫、以及常系数线性约束的整数可行点交叉）；一旦发现两不同 `frame_id` 的守卫在域上重叠，**在建库/加载期直接报错 `ErrorCode::ambiguous_template`**！
  3. **运行期选择（`select()`）**：
     - $O(1)$ 查桶 -> 桶不存在或桶内 0 个守卫命中：返回 `TemplateGap`（`ErrorCode::template_gap`，附带桶键、未满足守卫与参数）；
     - 恰好 1 个守卫命中（或所有命中条目指向同一 `frame_id`）：返回该唯一 `TemplateEntry`；
     - $\ge 2$ 个不同 `frame_id` 同时命中：立即报错 `ErrorCode::ambiguous_template`，列出全部冲突 `frame_id`，绝不"先命中先赢"。

#### 算法 4：`RebindingCertificate` 跨库 / 本地重绑定校验（`rebinding.{hpp,cpp}` + `local.cpp`）
每当 `link-templates` 将源库 $D$ 的定义/帧重绑定至目标库 $T$（含跨 worker 共享与本地实现导入），必须生成并验证闭集合 `RebindingCertificate`，逐项检查：
1. **接口精确等价**：`cert.interface_id == donor_frame.interface_id == target_expected_interface_id`（即端口、状态槽、通信组、边界效应、边界别名及**四向因果可达矩阵**全等！）。
2. **资源车道单射兼容**：`lane_map` 必须覆盖源帧全部本地车道且单射（不得将两条独立 `serial` 车道塌缩为同一目标车道，不得将 `serial=true` 改为 `serial=false` 或更改 `kind`/`role`）。
3. **状态槽权限不升级**：对每个源状态槽 $s_d$，映射到目标槽 $s_t$ 满足 `s_d.state_domain == s_t.state_domain`、`s_d.slot_name == s_t.slot_name`、`s_d.value_type == s_t.value_type` 且 **`s_d.permissions ⊆ s_t.permissions`**（若目标仅授予 `read` 而源要求 `write`，或源访问未声明槽位，立即拒收！）。
4. **内存池几何与代次一致**：校验 `page_size`、`kv_dtype` 及 `pool_generation_invariant` 与目标域完全一致（跨不同 `page_size` 或不同 `dtype` 的重绑定立即拒收！）。
5. **通信组成员 / 角色 / 方向 / 载荷权限兼容**：`comm_group_map` 校验每个通信组的 `member_count`、`direction`、`payload_dtype`、`payload_class` 合法且不越权升级载荷访问权限。
6. **无证即拒**：任何缺失 `RebindingCertificate` 或以上任一断言失败的重绑定，统一返回 `ErrorCode::unauthorized_rebinding`（附精确 JSON Pointer）。

#### 算法 5：`TemplateLibrary::compose_and_link` 取代 `join-observation`（`local.cpp` + `commands.cpp`）
- `link-templates <source-libraries.json> <output-directory>` 统一处理单/多库输入：
  1. 读取并逐一验证所有输入五层 `TemplateLibrary` v2（校验 `schema_version == 2`、`abi_revision` 合法、`sglang_contract_digest` 与内置契约一致、无环、所有 Content ID 自洽）。
  2. 按 `(domain, local_domain, rank)` 分组：
     - 同 worker 多份独立完整观测库执行**纯集合并**：按 `DefinitionId` 去重合并 `definitions`、按 `InterfaceId` 合并 `interfaces`、按 `FrameId` 合并 `frames`、按逻辑车道无歧义映射合并 `resources`（若车道冲突直接报 `ErrorCode::conflict`）、按 `(abi_id, action_kind, branch_tag, frame_id)` 合并 `entries` 与 `observations`（不产生任何 `ObservedBranch`/`alternatives`！）。
  3. 跨不同 worker 执行本地实现重绑定：仅在 `RebindingCertificate` 六维全票通过时写入 `rebinding_certificates` 并链接；否则拒绝该重绑定（显式调用要求链接时报错 `ErrorCode::unauthorized_rebinding`）。
  4. 对每个合并后 worker 库执行完整 `validate()`（含桶内守卫重叠检查），原子写出 `<output-directory>/<rank>.json`。

---

## 三、CMake 目标重构、零 `<nlohmann/` 头文件审计与多载体打包同步

### 3.1 `src/engine/CMakeLists.txt` 精确目标拓扑

```
yyjson (STATIC)
  └── prologue_contracts (STATIC: core/contracts/*.cpp)           [ZERO nlohmann]
        └── prologue_graph (STATIC: core/graph/*.cpp)             [ZERO nlohmann]
              └── prologue_templates (STATIC: core/templates/*.cpp — 9 files, NO supplement.cpp, NO families.cpp)
                    [PUBLIC prologue_graph]                       [ZERO nlohmann, ZERO core/legacy]
                    └── prologue_adapters (STATIC: adapters/registry.cpp,
                                                   adapters/sglang/contract.cpp,
                                                   adapters/sglang/templates.cpp,
                                                   adapters/sglang/workers.cpp,
                                                   adapters/sglang/actions.cpp)
                          [PUBLIC prologue_templates, PRIVATE generated/contract_data.hpp]
                          [ZERO nlohmann, ZERO core/legacy]

prologue_core (STATIC: core/legacy/*, core/serving/*, core/performance/*)
  [PUBLIC nlohmann_json prologue_templates]                       [Stage 3/5 遗留边界]

prologue_sglang_serving (STATIC: adapters/sglang/serving.cpp)
  [PUBLIC prologue_adapters, PRIVATE prologue_core]               [仅 .cpp 私有桥接 Stage 3 ServingSession；
                                                                   其公开头 adapters/sglang/serving.hpp 100% ZERO nlohmann!]

prologue / prologue_local_graphs (EXEC, -static -pthread)
  [PRIVATE prologue_sglang_serving prologue_core]
```

**关键架构红利（为什么这么切是最优的）**：
1. `prologue_templates` 与 `prologue_adapters` 的编译选项里**根本不存在 `nlohmann_json` 头文件路径**，编译器物理层面保证 `core/templates/*.{hpp,cpp}` 与 `adapters/{registry,sglang/{contract,templates,workers,actions}}.{hpp,cpp}` 永远无法 `#include <nlohmann/json.hpp>`！
2. `adapters/sglang/actions.hpp` 提供纯净室 `SglangActionBuilder`（参数与返回值全为 `StructuredValue` / `CoarseGraph` / `Parameters`，不继承含 `<nlohmann/` 的 `core/serving/action_graphs.hpp`）；仅在 `adapters/sglang/serving.cpp` 内部用一个 30 行 `LegacyActionGraphsAdapter final : public ActionGraphs` 桥接至 Stage 3 `ServingSession`（Stage 3 迁移 `core/serving/` 后直接删除该 30 行适配器，零跨阶段返工）。
3. **CMake 编译期嵌入 `src/shared/sglang_contract.json`**（严格镜像现有 `cost_families.json` 写法，`src/engine/CMakeLists.txt:6-9`）：
   ```cmake
   set(sglang_contract_catalog "${CMAKE_CURRENT_SOURCE_DIR}/../shared/sglang_contract.json")
   set_property(DIRECTORY APPEND PROPERTY CMAKE_CONFIGURE_DEPENDS "${sglang_contract_catalog}")
   file(READ "${sglang_contract_catalog}" PROLOGUE_SGLANG_CONTRACT)
   configure_file(adapters/sglang/contract_data.hpp.in generated/adapters/sglang/contract_data.hpp @ONLY)
   ```
   同时将 `"${sglang_contract_catalog}"` 追加至 `engine_inputs`（`src/engine/CMakeLists.txt:93-95`），确保 `PROLOGUE_BUILD_ID` 随 `sglang_contract.json` 任一字节变动自动更新。
4. **扩展 `-fsyntax-only -H` 逐头零 `<nlohmann/` 审计**：
   - 保留 `stage1_header_check`（`stage1_headers.hpp.includes`，确保 Stage 1 `stage1.py:200-204` 原样通过）；
   - 新增 `stage2_header_check`：扫描 `core/contracts/*.hpp`、`core/graph/*.hpp`、`core/templates/*.hpp`、`adapters/*.hpp`、`adapters/sglang/*.hpp` **全部公开头文件**，对每个头独立执行 `g++ -std=c++23 -Wall -Wextra -Wpedantic -Wconversion -Wshadow -fsyntax-only -H -I src/engine`，断言 `status == 0` 且输出中**绝不含 `nlohmann/`、`core/legacy/` 或 `warning:`**！
   - `stage2_template_closure` 与 `stage2_sglang_contract` 均 `add_dependencies(... stage2_header_check)`。

### 3.2 四处打包与资源定位同步（源码树 + Host Wheel + SGLang 镜像 + Control 镜像）

| 载体 | 修改文件 | 精确配置 | 落盘路径 |
|---|---|---|---|
| 源码树开发态 | `src/shared/sglang_contract.json` | 唯一真理源（不复制第二份文件入 git） | `<repo>/src/shared/sglang_contract.json` |
| Host Wheel | `pyproject.toml:39` | `"share/prologue" = ["src/shared/cost_families.json", "src/shared/sglang_contract.json"]` | `<prefix>/share/prologue/sglang_contract.json` |
| SGLang 采集镜像 | `docker/images/sglang/Dockerfile` + `docker/images/sglang/pyproject.toml` | Dockerfile 新增 `COPY src/shared/sglang_contract.json /tmp/prologue/shared/sglang_contract.json`；`docker/images/sglang/pyproject.toml` 新增 `[tool.setuptools.data-files]` `"share/prologue" = ["shared/sglang_contract.json"]` | `<venv>/share/prologue/sglang_contract.json` |
| Control 模拟镜像 | `docker/images/control/Dockerfile` | 新增 `COPY src/shared/sglang_contract.json /opt/prologue/control/share/prologue/sglang_contract.json` | `/opt/prologue/control/share/prologue/sglang_contract.json` |

Python 唯一加载器 `src/python/prologue/common/sglang_contract.py`（无任何硬编码字典回退）：
1. 依次检查：① `Path(__file__).resolve().parents[3] / "shared/sglang_contract.json"`（源码树）；② `Path(__file__).resolve().parents[2] / "share/prologue/sglang_contract.json"`（control 镜像 `PYTHONPATH` 根）；③ `distribution("prologue")` / `distribution("prologue-collection")` 的 `share/prologue/sglang_contract.json`；④ `Path(sys.prefix) / "share/prologue/sglang_contract.json"`。
2. 未找到直接抛出 `FileNotFoundError`；找到后以 Stage 1 `read_json` 严格解码，验证 `schema_version == 2` 与闭集合键，用 `content_id(DigestDomain.SHARED, doc)` 计算摘要并冻结为 `@dataclass(frozen=True, slots=True) SglangContract`。

---

## 四、SGLang 无黑魔法结构归约详细设计（对标 `third_party/sglang` `4e155ecc`）

### 4.1 `AllocationPrefixes` 零 AST/`exec` 替换（对标 `common.py:454-530`）
- **上游真身**：`third_party/sglang/python/sglang/srt/mem_cache/common.py:488-491`：
  ```python
  last_loc = [
      (t[-1:] if len(t) > 0 else torch.tensor([-1], device=batch.device))
      for t in prefix_tensors
  ]
  ```
- **新实现**：
  - 在 `abi/profiles/rev_4e155ecc.py` 定义显式版本绑定函数 `alloc_for_extend_4e155ecc(common_module, batch, observe_prefix)`：
    - 仅在 `abi().revision == "4e155ecc31af486c2878af4943a41c8378f69525"` 时可用；
    - 直接调用 `common_module` 上已解析的原生辅助函数（`alloc_req_slots`、`_alloc_page_size`、`alloc_token_slots`、`alloc_paged_token_slots_extend`、`_compute_dsv4_state_lens`、`write_cache_indices`、`maybe_write_dsv4_extend`），在 `_alloc_page_size(batch) != 1` 分支中显式遍历 `enumerate(prefix_tensors)`，对每个 `(index, prefix)` 调用 `observe_prefix(index, prefix, batch, compute_fn)`（其中 `compute_fn` 为显式函数 `lambda p, b: p[-1:] if len(p) > 0 else torch.tensor([-1], device=b.device)`）。
  - `shared/selection.py` 中 `AllocationPrefixes` 彻底删除 `ast`、`inspect.getsourcelines`、`textwrap`、`__future__`、`exec`、`compile`：当 `not calls.enabled or calls.current.get() is None` 时直调 `original(batch)`，否则委派至 `abi().alloc_for_extend_callback(common_module, batch, self.prefix)`！
  - 在 `HookTable.around(symbols().alloc_for_extend, ...)`（或保留 `replace`）下与 `BatchSelection.allocate` 正确嵌套（注意现有安装顺序：`selection.py:466` 先装 `AllocationPrefixes`，`480-481` 再装 `BatchSelection.allocate` 作为外层 `around` 包装，新实现保持相同内外层嵌套，先由 `BatchSelection.allocate` 建立 `allocation` 帧，再进入 `alloc_for_extend_4e155ecc` 产出 `allocation_prefix` 子帧）。

### 4.2 `AllocationIndices` 零 `sys.settrace` 替换（对标 `paged.py:45-103`）
- **上游真身**：`third_party/sglang/python/sglang/srt/mem_cache/allocator/paged.py:45-103`（`alloc_extend_naive`）：
  - 循环 `for i in range(len(prefix_lens)):` 内三个独立条件块：`if num1:`（`existing_page`）、`if num2:`（`full_pages`）、`if num3:`（`last_page`），并含两个早退 `continue`（L80-81、L95-96）。
- **新实现**：
  - 在 `abi/profiles/rev_4e155ecc.py` 定义显式版本绑定函数 `alloc_extend_naive_4e155ecc(prefix_lens, seq_lens, last_loc, free_pages, out_indices, page_size, device, on_member)`：
    - 执行与 `paged.py:54-66` 逐行等价的前置张量计算；
    - 对每个 `i in range(len(prefix_lens))` 进入上下文管理器 `with on_member(i) as record_part:`，按真实 `num1`/`num2`/`num3` 条件依次执行张量切片赋值并在命中的分支显式调用 `record_part("existing_page")` / `record_part("full_pages")` / `record_part("last_page")`，严格保留两个早退 `continue`！
  - `shared/selection.py` 中 `AllocationIndices` 彻底删除 `sys.settrace`、`sys.gettrace`、`ast.parse`、`inspect.getsourcelines` 与 `AllocationIteration` 行级追踪器：未启用追踪时直调 `original(*args)`，启用时直调 `abi().alloc_extend_naive_callback(..., on_member=...)`！
  - **额外收益**：彻底消除多线程/调试器下 `"requires ownership of this thread's Python trace"` 崩溃，且性能提升两个数量级。

### 4.3 PP `{round, slot, pp_loop_size, has_batch}` 精确状态机与零 `sys._getframe` 替换（对标 `scheduler_pp_mixin.py:95,223,368,541`）
- **上游精确核验（`third_party/sglang` `4e155ecc`）**：
  1. `init_pp_loop_state()`（`scheduler_pp_mixin.py:540-541`）：
     `self.pp_loop_size = self.ps.pp_size + self.server_args.pp_async_batch_depth`
  2. 全仓 grep 确认在 PP 模式（`pp_size > 1`）下，`self.request_receiver.recv_requests()` 仅在三个事件循环的 `for mb_id in range(self.pp_loop_size):` 循环体首部被**恰好调用一次**：
     - 标准 PP：`event_loop_pp`（`L95, L101`），随后 `self.mbs[mb_id] = self.get_next_batch_to_run()`（`L111`），`self.cur_batch = self.mbs[mb_id]`（`L113`）；
     - PD Prefill PP：`event_loop_pp_disagg_prefill`（`L223, L235`），随后 `self.mbs[mb_id] = batch`（`L252`），`self.cur_batch = self.mbs[mb_id]`（`L255`）；
     - PD Decode PP：`event_loop_pp_disagg_decode`（`L368, L381`），随后 `self.mbs[mb_id] = batch`（`L402`），`self.cur_batch = self.mbs[mb_id]`（`L405`）。
- **显式确定性状态机 `PipelineCursor`（`shared/pipeline_calls.py` + `abi/profiles/rev_4e155ecc.py`）**：
  ```python
  class PipelineCursor:
      def __init__(self, scheduler) -> None:
          self.scheduler = scheduler
          self.round = 0
          self.slot = 0
          self.pp_loop_size = 1
          self.started = False

      def reset_from_scheduler(self) -> None:
          expected = self.scheduler.ps.pp_size + self.scheduler.server_args.pp_async_batch_depth
          actual = getattr(self.scheduler, "pp_loop_size", expected)
          if actual != expected:
              raise ValueError(f"PP loop size drift: {actual} != {expected}")
          self.pp_loop_size = actual
          self.round = 0
          self.slot = 0
          self.started = False

      def advance_recv(self) -> int:
          if self.scheduler.ps.pp_size == 1:
              if self.started:
                  self.round += 1
              else:
                  self.started = True
              self.slot = 0
              self.pp_loop_size = 1
              return 0
          if not self.started:
              self.started = True
              self.round = 0
              self.slot = 0
          else:
              self.slot = (self.slot + 1) % self.pp_loop_size
              if self.slot == 0:
                  self.round += 1
          return self.slot

      def verify_launch_slot(self, mb_id: int) -> None:
          if not self.started or self.slot != mb_id:
              raise ValueError(f"PP cursor drift at launch: cursor.slot={self.slot}, mb_id={mb_id}")

      def snapshot(self) -> dict[str, int | bool]:
          cur = getattr(self.scheduler, "cur_batch", None)
          return {
              "round": self.round,
              "slot": self.slot,
              "pp_loop_size": self.pp_loop_size,
              "has_batch": bool(cur),
          }
  ```
- **双端统一接线（Capture + Control 均零 `sys._getframe`）**：
  - `abi/contract.py` & `rev_4e155ecc.py` 新增 `scheduler_init_pp_loop_state = "sglang.srt.managers.scheduler.Scheduler.init_pp_loop_state"` 与 `scheduler_request_receiver_recv = "sglang.srt.managers.scheduler_components.request_receiver.SchedulerRequestReceiver.recv_requests"`。
  - **Control 端**：
    - `control/scheduler.py`: 在 `NativeScheduler.__init__` 绑定 `self.pp_cursor = PipelineCursor(self)`，覆写 `init_pp_loop_state` 调用 `super().init_pp_loop_state(); self.pp_cursor.reset_from_scheduler()`，并在 `_pp_launch_batch(self, mb_id, ...)` 入口调用 `self.pp_cursor.verify_launch_slot(mb_id)` 做硬自检。
    - `control/requests.py:102`: 将 `first_slot = scheduler.ps.pp_size == 1 or sys._getframe(1).f_locals["mb_id"] == 0` 替换为 `slot = scheduler.pp_cursor.advance_recv(); first_slot = scheduler.ps.pp_size == 1 or slot == 0`，彻底删除 `import sys`！
  - **Observation 端**：
    - `observation/pipeline.py`: `PipelineCuts.install()` 通过 `HookTable.around` 挂接 `scheduler_init_pp_loop_state`（重置 `scheduler._prologue_pp_cursor`）与 `scheduler_request_receiver_recv`（推进 `advance_recv()`），并在 `launch()` 入口执行 `verify_launch_slot(mb_id)`。
  - **统一上下文输出**：`PipelineABI.control_context(calls)` 返回包含 `"cursor": cursor.snapshot()`（精确四字段 `{round, slot, pp_loop_size, has_batch}`）的规范字典，供 `TemplateSelection` 与 `PipelineMessages` 统一使用。

### 4.4 `pages.free` 经验归类与 `prebuilt` 泛化净化
1. **`pages.free`（`shared/resources.py:153-191` & `control/resources.py:224-232`）**：
   - 删除 `condition["release_target_empty"] = destination.numel() == 0`（L180）及 `frame.condition["release_target_empty"] = destination_empty`（L189）。
   - `condition` 保持 `{}`；仅保留与 `paged.py:262,265` 真实控制流一一对应的可判定守卫：`release_tokens == 0 / > 0`、`release_grouped == 0 / 1` 以及当 `width > 0` 时的 `release_index_bytes == width`。
   - `control/resources.py:231-232`: `self.peer.call("release_pages", pages=pages)` 返回值不再进入 `condition`，`PageAllocator.free` 返回 `len(pages)`（`int`），`shared/resources.py:187-190` 直接写入 `frame.parameters["released_pages"] = released`；Stage 3 的 `core/serving/resources/service.cpp:159-169` 无需任何修改即可完全兼容。
   - **严禁**任何 `noop` 或 `staged` 人造子分支标签；C++ `adapters/sglang/templates.cpp` 在编译校验阶段查表 `sglang_contract.json` 的 `pages_free_policy.forbidden_condition_keys` 与 `forbidden_branches`，出现即报 `ErrorCode::invalid_value`。
2. **`prebuilt_prepare` / `prebuilt_commit` / `prebuilt_result`（`shared/resources.py:359,436-438`）**：
   - 删除 `prebuilt_batches` 硬编码 `guards.append(["eq", "members", scope["parameters"]["members"]])`！
   - 编译期由 `production.cpp` 的 `map_members` IR 折叠规则将单批观测（如 $K=1$ 或 $K=2$）泛化为单份 `MapMembersOp`（`order: "sequential"`，归约 `input_tokens = sum(new_tokens)`、`members = count()`），使 $K \in \{0, 1, 2, 3, 7, 16, \dots\}$ 全部命中同一 `FrameId`，无需每遇到一个新批次大小重新采集。

---

## 五、确定性验证体系设计（新增 2 个 CTest + `prologue-cli self-check` 5 项齐绿）

### 5.1 门禁预算与 CTest 注册
- `src/python/prologue/host/cli/self_check.py`:
  ```python
  SUITES = {
      "stage1_codec_digest",
      "stage1_graph_trace",
      "stage1_native_runner",
      "stage2_template_closure",
      "stage2_sglang_contract",
  }
  ```
  并将 `--parallel` 设为 `5`（每个 CTest 纯 CPU 确定性运行，总 C++ 测试 `< 1.0s`，全套 5 项 CTest `< 3.5s`，严格满足 C++ `< 2.0s` / 全门禁 `< 5.0s`）。
- 全部 Stage 1 三项 CTest（`stage1_codec_digest`、`stage1_graph_trace`、`stage1_native_runner`）100% 保持通过，无一回归。

### 5.2 CTest 1：`stage2_template_closure`（C++ 驱动 `stage2_templates_test` + Python 验证器 `tests/stage2.py template_closure`）
1. **逐头零 `<nlohmann/` & 零 `core/legacy/` 审计验证**：
   - 验证 `${CMAKE_BINARY_DIR}/stage2_headers.hpp.includes` 存在、覆盖 `core/contracts/*.hpp`、`core/graph/*.hpp`、`core/templates/*.hpp`、`adapters/*.hpp`、`adapters/sglang/*.hpp` 全量公开头文件，且零 `nlohmann/`、零 `core/legacy/`、零 `warning:`。
2. **五层内容寻址闭环与独立真值比对**：
   - 构造包含多作用域、嵌套调用、状态槽、通信组、端口别名的合成粗图，执行 `prologue templates` 编译为五层 `TemplateLibrary` v2；
   - 在 Python 侧用独立 `content_id(DigestDomain.TEMPLATE / INTERFACE / TEMPLATE_FRAME, ...)` 重新计算全部 `DefinitionId`、`InterfaceId`、`FrameId`，断言与 C++ 输出 100% 位一致；
   - 随机置换输入粗图中的 `scopes`/`events`/`edges`/`ports` 顺序与稀疏 ID，断言产出完全一致的 `DefinitionId`、`InterfaceId`、`FrameId`。
3. **`InterfaceId` 四向可达矩阵（`in->out`、`out->out`、`in->in`、`out->in`）独立真值**：
   - 构造覆盖全部四个方向因果边的对照图（含仅差异在 `out->out` 顺序、仅差异在 `in->in` 顺序、仅差异在 `out->in` 反馈边、以及仅差异在 `boundary_effects`/`boundary_aliases` 的微扰对）；
   - Python 侧用朴素 BFS 独立求全图可见传递闭包并按四向分桶，断言与 C++ `InterfaceId` 的 `reachability` 字段逐对完全一致，且任何单方向微扰必导致 `InterfaceId` 变化并阻止静默替换！
4. **`map_members` IR 任意 `K` 泛化与 `K = 0` 恒等语义**：
   - 用仅含 $K=2$ 的 `prebuilt_prepare` 观测编译出含 `map_members` 的单一模板（验证无 `eq members 2` 硬守卫，且 `frames` 内仅 1 份 `body_frame`）；
   - 使用同一 `TemplateLibrary` 对 $K \in \{0, 1, 2, 5, 16\}$ 连续执行 `prologue instantiate`（以及 `sequential` 与 `parallel` 两种 `order`）；
   - 断言：$K=0$ 产出 0 个子工作项、空 `RowPacking`、合法无环直连因果图且零崩溃；$K=1,2,5,16$ 的展开工作项数、事件拓扑序、`input_tokens = sum(new_tokens)`、`max` 归约与切片偏移与独立 Python 构造器 100% 一致；
   - 负测：`sum(new_tokens)` 触发 `INT64_MAX + 1` 溢出 -> 确定性返回 `ErrorCode::overflow`！
5. **可判定 `Guard` 校验、静态/运行期无歧义与非法守卫拒绝**：
   - 正测：有限枚举 `in`、闭区间 `between`、常系数线性约束、含 `page_size` 域常量除数的 `floor_div`/`mod`（覆盖 `CacheInputs.guards` 真实模式）在随机 200 组参数上与独立 Python 求值器 100% 一致；
   - 负测 1（不可判定守卫拒收）：`mul(a, b)`（双变量乘）、`floor_div(a, b)`（变量除数）、超深嵌套、未知操作符 -> 均返回 `ErrorCode::invalid_value`；
   - 负测 2（冲突/歧义拒收）：同 `(abi_id, action_kind, branch_tag)` 桶内放入两个重叠区间/重叠线性守卫指向不同 `frame_id` -> `validate()` 与 `select()` 均返回 `ErrorCode::ambiguous_template` 并列出冲突 `frame_id`；
   - 负测 3（无命中诊断）：参数落在守卫间隙 -> 返回 `ErrorCode::template_gap`。
6. **`RebindingCertificate` 正负全维度门禁**：
   - 正测：合法跨 worker 重绑定（同 `InterfaceId`、单射车道、`donor.permissions ⊆ target.permissions`、同 `page_size`/`dtype`、同通信组角色与人数）经 `link-templates` 链接并验证通过；
   - 负测（逐维破坏，必须全部报 `ErrorCode::unauthorized_rebinding`）：
     1. 篡改 `out->out` 可达边（`InterfaceId` 失配）；
     2. 权限升级（donor 需要 `write`，target 仅授 `read`）；
     3. 车道塌缩（将两条 `serial=true` 车道映射到同一目标车道）；
     4. 内存池几何失配（`page_size: 16 -> 32`）；
     5. 通信组人数或载荷类失配（`uniform -> variable` 或 `member_count: 2 -> 4`）；
     6. 删除证书或伪造 `source_library_digest`。
7. **版本/环/旧 CLI 负测**：
   - `schema_version: 1` 或缺失 -> `ErrorCode::unsupported_version`；
   - 人工构造 `frames` 互相引用环 -> `ErrorCode::cycle`；
   - 调用已删除 CLI `prologue supplement-template`、`prologue template-evidence`、`prologue join-observation` -> 全部以非零退出并打印 usage（绝不执行旧逻辑）；
   - 验证 `link-templates` 对同 worker 两份不同 action 观测库执行纯集合并（`TemplatePublication.assemble` 端到端替换 `join-observation`），产物不含任何 `alternatives` 或 `ObservedBranch` 字段且 `query-template` 精准命中两份观测。

### 5.3 CTest 2：`stage2_sglang_contract`（C++ 驱动 `stage2_contract_test` + Python 验证器 `tests/stage2.py sglang_contract`）
1. **静态黑魔法与遗留清零源码门禁（AST + Regex 双扫描）**：
   - 用 Python `ast` 扫描整个 `src/python/prologue/`（排除 `tests/`）：断言 **0 处** `ast.parse`、`exec(...)`、`sys.settrace`、`sys._getframe`、`release_target_empty`、`join-observation`、`template-evidence`、`supplement-template`；
   - 断言 `src/engine/core/templates/supplement.cpp` 与 `src/engine/core/templates/families.cpp` 已不存在；
   - 断言 `src/shared/cost_families.json` SHA-256 与 Stage 1 基线（521 字节原内容）完全未变动（守卫 `MF-01`！）。
2. **`sglang_contract.json` 四位一体字节一致性与打包校验**：
   - 运行 `stage2_contract_test` 输出 C++ 嵌入的 `sglang_contract.json` 规范字节与 `content_id(DigestDomain::shared, ...)`；
   - 对比 `src/shared/sglang_contract.json` 磁盘文件、C++ 嵌入副本、Python `load_sglang_contract()` 加载结果三者摘要 100% 位一致；
   - 验证 `pyproject.toml`、`docker/images/sglang/pyproject.toml`、`docker/images/sglang/Dockerfile`、`docker/images/control/Dockerfile` 均声明且路径一致地打包 `sglang_contract.json`；
   - 在临时目录模拟 wheel / control 镜像两种脱离源码树的布局加载 `sglang_contract.py`（隔离 `PYTHONPATH`），验证均能无硬编码回退地加载出完全相同的 `sglang_contract_digest`；
   - 负测：向 C++ 与 Python 分别注入未知 `abi_revision`（如 `"0000000000000000000000000000000000000000"` 与 `"fixture"`）-> C++ 报 `ErrorCode::unsupported_abi`，Python 抛 `ValueError`；向 C++ 注入 `release_target_empty` 或非法集体通信名 -> 报 `ErrorCode::invalid_value`。
3. **集体通信拼写 C++/Python 统一校验**：
   - 断言 `AscendTransportProfile` 加载的 `uniform_payload_operations` 与 C++ `SglangContract` 的 `uniform_collective_operations ∪ p2p_transfer_operations` 完全相等（同含 `reduce` 与 `transfer`），且 `variable_collective_operations == {"all_to_all", "all_to_all_v"}`。
4. **零黑魔法 `rev_4e155ecc.py` 回调与 `third_party/sglang` 真值等价性测试（纯 CPU Torch/Mock，零 NPU）**：
   - **测试 A（`alloc_extend_naive_4e155ecc` vs 真身 `paged.py:45-103`）**：直接读取/导入 `third_party/sglang/python/sglang/srt/mem_cache/allocator/paged.py` 的 `alloc_extend_naive` 逻辑（独立 CPU tensor 执行），在 30 组覆盖 `(existing_page / full_pages / last_page / 单分支 / 全三分支 / page_size ∈ {1,4,16,64})` 的随机批次上比较 `out_indices` 逐元素完全相等，且 `on_member` 回调产出的 `allocation_parts` 与数学真值公式 100% 一致，同时验证 `sys.gettrace()` 保持 `None`（并故意在已安装自定义 dummy `sys.settrace` 的环境下运行，证明不再崩溃！）。
   - **测试 B（`alloc_for_extend_4e155ecc` 替代 `AllocationPrefixes`）**：使用轻量 CPU mock `common_module` 与合成 `ScheduleBatch`（含空前缀、非空前缀、混合前缀、`page_size=1` 与 `page_size=16`），断言输出结果与 `observe_prefix` 记录的 `(index, cached)` 序列 100% 精确，且零 `ast`/`exec`。
   - **测试 C（PP `PipelineCursor` 对齐三种循环模式）**：模拟 `third_party/sglang` `scheduler_pp_mixin.py` 的 `event_loop_pp`、`event_loop_pp_disagg_prefill`、`event_loop_pp_disagg_decode` 在 `(pp_size, pp_async_batch_depth) ∈ {(1,0), (2,0), (2,1), (4,2)}` 下跑满 3 个完整外层轮次：
     - 断言 `pp_loop_size == pp_size + pp_async_batch_depth`；
     - 断言每一步 `recv_requests()` 产出的 `{round, slot, pp_loop_size, has_batch}` 与外层循环变量 `(round_idx, mb_id, pp_size + depth, bool(cur_batch))` 100% 一致；
     - 断言 `NativeRequestReceiver.recv_requests()` 在无 `mb_id` 栈帧局部变量的任意调用栈下准确判定 `first_slot == (slot == 0)`（零 `sys._getframe`）；
     - 负测：`verify_launch_slot(wrong_mb_id)` 立即抛出 `ValueError`；`pp_loop_size` 偏离 `pp_size + pp_async_batch_depth` 立即抛出 `ValueError`。
   - **测试 D（`pages.free` 经验归类与无 `release_target_empty`）**：在空目标池与非空目标池两种状态下调用 `ResourceCalls.release`（native 与 control 双模式），断言两种状态产出的 `condition == {}`（绝对不含 `release_target_empty`、`noop`、`staged`）且参数/守卫完全一致。

---

## 六、实施顺序与原子验收建议（供后续编码 Agent 直接按步执行）

1. **Step 1（契约与错误码底座）**：新增 `src/shared/sglang_contract.json`、扩展 `diagnostic.hpp`、新增 `adapters/sglang/contract_data.hpp.in` + `contract.{hpp,cpp}`、新增 `prologue/common/sglang_contract.py` 并同步 `pyproject.toml` 与两套 Dockerfile；此时即可验证 `sglang_contract` C++/Python 双端哈希一致。
2. **Step 2（五层模板引擎与 `adapters/` 净室化）**：实现 `core/templates/{guard,rebinding}.{hpp,cpp}` 与重写全部 `core/templates/*`、`adapters/*`；物理删除 `supplement.cpp`、`families.cpp`、`ObservedBranch` 及 3 条旧 CLI；更新 `CMakeLists.txt` 目标分层与 `stage2_header_check`（确认逐头 `-fsyntax-only -H` 零 `<nlohmann/` 零告警编译通过）。
3. **Step 3（SGLang 无黑魔法归约与调用链对齐）**：重写 `rev_4e155ecc.py`、`shared/{selection,resources,pipeline_calls}.py`、`control/{requests,resources,scheduler}.py`、`observation/pipeline.py`、`ascend/host/services.py`、`host/libraries/{release,templates}.py`；同步 `stage1.py:245`。
4. **Step 4（确定性门禁落地）**：编写 `stage2_templates.cpp`、`stage2_contract.cpp`、`stage2.py`，更新 `self_check.py` 注册全部 5 项 CTest，在 Release 构建上验证 `prologue-cli self-check --build-dir build/release` 5/5 绿灯且总耗时 `< 5.0s`。
