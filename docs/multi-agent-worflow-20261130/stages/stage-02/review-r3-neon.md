# Stage 2 三轮独立盲审报告（`reviewer-neon` · 原理与最小性检察官）

- **审查对象**：Stage 2 Step 3R-2 收口改动（对照 `rulings-r2.md` 的 **Guardrails 1–5**、**`U2-MF-01..09`**、**`U2-SI-01..05`**、**`J-LA-01`** 与 `build-receipt.md` v3）
- **审查基线**：`HEAD = f201084f3a7b192400c4d9ccda715006491735f3`，`third_party/sglang = 4e155ecc31af486c2878af4943a41c8378f69525`（clean），0 NPU 卡秒，严格盲审（未读取任何同庭 `review-r3-*.md`）
- **独立复验环境**：离线无网容器 `prologue-modeling:ubuntu24.04`（`--runtime runc --network none`）+ openEuler 22.03 裸机实测 + 8 组定向反例探针 + Docker 24.0.7 上下文/Dockerfile 实测

---

## 一、总评与裁决建议

- **综合评级**：**`A-`（有条件封板：仅余 1 项低成本高确定性 `Must Fix` 打包阻断缺陷，其余全数通过）**
- **缺陷计数**：**`Must Fix = 1`**, **`Should Improve = 0`**, **`Nice to Have = 0`**, **`Leave Alone = 1`（延续 `J-LA-01`）**
- **核心结论**：
  1. `rulings-r2.md` 指定的 **全部 5 条架构护栏（Guardrails 1–5）**、**全部 9 项 `U2-MF-01..09`** 以及 **`U2-SI-01/02/03/05`** 已从源码原理、容器实测与裸机对抗探针三个维度 **100% 闭环**，无过度设计、无架构退化、无旧债回流。
  2. **唯一新暴露的 1 项实测 `Must Fix`（`MF-R3-01`）**：`docker/images/sglang/Dockerfile:12-14` 与 `.dockerignore:1` 配合 `patch_4e155ecc.py:168-170` 存在 **100% 确定性的真实 Docker 镜像构建必败缺陷**——`.dockerignore` 仅忽略仓库根 `.git` 而未忽略子模块 `third_party/sglang/.git`（46 B gitfile），导致 `COPY third_party/sglang /tmp/sglang-build/checkout` 把 `.git` 原样拷入暂存树，紧接着第 14 行 `patch_4e155ecc.py` 立即触发 `(parent / ".git").exists() and (parent / PREFIX).is_dir()` 并以 `ValueError` 中止全部 `prologue-sglang:ubuntu22.04`（及下游 `prologue-control:ubuntu22.04`）真实镜像构建。该问题已在 Docker 24.0.7 三种模式（default / `DOCKER_BUILDKIT=0` / `DOCKER_BUILDKIT=1`）下 100% 复现，且修复仅需 2 行配置改动（零 C++ 重编成本，不影响已密封 ELF）。

---

## 二、唯一 `Must Fix` 缺陷单

### `MF-R3-01` · `D2 能力完备性 / D4 交付边界`：`docker/images/sglang/Dockerfile` 因 `.dockerignore` 未排除子模块 `.git` 在真实构建第 14 行 100% 必败

- **精确证据**：
  - [`.dockerignore:1`](file:///home/prologue/.dockerignore#L1)：仅写 `.git`（Docker `patternmatcher` 仅匹配上下文根 `.git`，不匹配子目录 `third_party/sglang/.git`）。
  - [`third_party/sglang/.git`](file:///home/prologue/third_party/sglang/.git)：真实存在的 46 B 子模块 gitfile（`gitdir: ../../.git/modules/third_party/sglang`）。
  - [`docker/images/sglang/Dockerfile:12-16`](file:///home/prologue/docker/images/sglang/Dockerfile#L12-L16)：
    ```dockerfile
    COPY third_party/sglang /tmp/sglang-build/checkout
    COPY src/python/prologue/integrations/frameworks/sglang/abi/patch_4e155ecc.py /tmp/sglang-build/patch_4e155ecc.py
    RUN PYTHONDONTWRITEBYTECODE=1 python3 /tmp/sglang-build/patch_4e155ecc.py /tmp/sglang-build/checkout --revision "$SGLANG_REVISION" \
     && mv /tmp/sglang-build/checkout /opt/prologue/sglang \
     && rm /tmp/sglang-build/patch_4e155ecc.py && rmdir /tmp/sglang-build
    ```
  - [`src/python/prologue/integrations/frameworks/sglang/abi/patch_4e155ecc.py:165-170`](file:///home/prologue/src/python/prologue/integrations/frameworks/sglang/abi/patch_4e155ecc.py#L165-L170)：
    ```python
    if tree != absolute or ".git" in tree.parts or any((parent / ".git").exists() and (parent / PREFIX).is_dir()
                               for parent in (tree, *tree.parents)):
        raise ValueError("SGLang patch target must be an unaliased build copy outside an SGLang checkout")
    ```
  - [`src/engine/tests/stage2.py:355-358`](file:///home/prologue/src/engine/tests/stage2.py#L355-L358)：CPU 测试仅单文件拷贝 `native.FILES` 6 个 `.py`，未拷贝 `third_party/sglang/.git`，故未能拦截该真实镜像构建断裂。
- **100% 独立复现证据（Docker 24.0.7，`--no-cache --network none`）**：
  - 使用仓库真实 `.dockerignore` + 真实 `third_party/sglang/.git` + 真实 6 个上游 `.py` + 真实 `patch_4e155ecc.py` + `Dockerfile:12-16` 同构指令执行 `docker build`：
    1. `default` / `DOCKER_BUILDKIT=0` / `DOCKER_BUILDKIT=1` 三模式下，`/tmp/sglang-build/checkout/.git`（`-rw-r--r-- 46 B`）均被拷入镜像层；
    2. 执行 `patch_4e155ecc.py /tmp/sglang-build/checkout --revision "4e155ecc31af486c2878af4943a41c8378f69525"` 稳定返回 `rc=1`：
       ```text
       File "/tmp/sglang-build/patch_4e155ecc.py", line 170, in apply
         raise ValueError("SGLang patch target must be an unaliased build copy outside an SGLang checkout")
       ```
- **为什么必须现在修（而非留到后续阶段）**：
  - Wave 4 的核心交付是将运行时源码改写迁移为 `docker/images/sglang/Dockerfile` 构建期静态哈希补丁；且 [`docker/images/control/Dockerfile:1-2`](file:///home/prologue/docker/images/control/Dockerfile#L1-L2) 直接 `FROM prologue-sglang:ubuntu22.04`。若不修，Stage 3+ 重建 `sglang` / `control` 双镜像会在第 14 行 100% 硬阻断。
  - 同时已核对 [`third_party/sglang/python/pyproject_npu.toml:153-154`](file:///home/prologue/third_party/sglang/python/pyproject_npu.toml#L153-L154) 已原生声明 `fallback_version = "0.0.0.dev0"`（注释：`Allow editable installs even when .git metadata is not available`），且容器内拷贝进去的 `gitdir: ../../.git/modules/third_party/sglang` 本就是悬空坏指针，移除 `.git` 完全符合上游 `install_sglang.sh` 预期。
- **最小且不弱化安全边界的修复方案（严禁放松 `patch_4e155ecc.py` 的 `.git` 拦截！）**：
  1. 将 [`.dockerignore:1`](file:///home/prologue/.dockerignore#L1) 由 `.git` 改为 `**/.git`（从根源杜绝主库与所有子模块的 `.git` 元数据渗入任何镜像构建上下文）；
  2. 在 [`docker/images/sglang/Dockerfile:14`](file:///home/prologue/docker/images/sglang/Dockerfile#L14) 补丁命令前增加纵深清理 `rm -rf /tmp/sglang-build/checkout/.git &&`（即使脱离 `.dockerignore` 也能稳健构建，且不残留悬空 gitfile）；
  3. 保持 `patch_4e155ecc.py:165-170` 的严格保护一字不动，并在 `stage2.py` 补一条校验 `.dockerignore` 含 `**/.git` 且 `Dockerfile` 清理 `.git`（或以含 `.git` 的拷贝复现 `apply` 拒接）的快速检查；无需重编 C++ ELF（`prologue` / `prologue_local_graphs` 零变更）。

---

## 三、`rulings-r2.md` 逐项闭环追踪表（Guardrails 1–5 + `U2-MF-01..09` + `U2-SI-01..05`）

| 编号 | 审查结论 | 源码落点与实测证据 |
|---|---|---|
| **Guardrail 1** | **PASS** | [`production.cpp:429-442,493-498`](file:///home/prologue/src/engine/core/templates/production.cpp#L429-L442) 为线性 copy 维度生成 `["le", 0, dim]`（严守 `0 <= dim`，保留 `dim=0`）；[`selection.cpp:188-237,246,712-731`](file:///home/prologue/src/engine/core/templates/selection.cpp#L188-L237) + [`guard.cpp:217-229`](file:///home/prologue/src/engine/core/templates/guard.cpp#L217-L229) 在几何/溢出异常返回 `std::nullopt` 时严格落为 `unproven_template`。裸机 Probe 4 实测 `n=0` 与 `n=4` 均 `covered` 且守卫仅含 `["le",0,"n"]`。 |
| **Guardrail 2** | **PASS** | [`validation.cpp:45-46`](file:///home/prologue/src/engine/core/templates/validation.cpp#L45-L46) 与 [`release.py:177-178`](file:///home/prologue/src/python/prologue/host/libraries/release.py#L177-L178) 双端拦截非根帧 `map_members`；[`selection.cpp:506-563`](file:///home/prologue/src/engine/core/templates/selection.cpp#L506-L563) 按方案 A 校验串行资源相邻 `Order` 边与子实参/子 Guard。裸机 Probe 5a 实测 `K=1 -> K=2` 无相邻 `Order` 边返回 `unmatched_conditions`（消除“查询 `covered`、展开崩”）。 |
| **Guardrail 3** | **PASS** | [`interface.cpp:210-227`](file:///home/prologue/src/engine/core/templates/interface.cpp#L210-L227) 按非 `0` 守卫分支分别构图并强制投影到根的可见因果一致（不一致即抛 `unproven_template`，杜绝朴素交集抹除环路径）；[`identity.cpp:156-195`](file:///home/prologue/src/engine/core/templates/identity.cpp#L156-L195) 递归投影所有子帧对父公开 `state_slots` 的读写至 `boundary_effects`（`!empty_members` 隔离空/非空）。 |
| **Guardrail 4** | **PASS** | [`workers/plugin.py:1-23`](file:///home/prologue/src/python/prologue/workers/plugin.py#L1-L23) 与 [`workers/registry.py:1-22`](file:///home/prologue/src/python/prologue/workers/registry.py#L1-L22) 100% 框架无关（AST 验零 `sglang` 导入）且通过 `deactivate()`/`activation_failure()` 传播派发前失败；[`observation/plugin.py:11`](file:///home/prologue/src/python/prologue/integrations/frameworks/sglang/observation/plugin.py#L11) 与 [`hooks.py:42,64,92,116`](file:///home/prologue/src/python/prologue/integrations/frameworks/sglang/abi/hooks.py#L42) 全面锁存（`scoped` 用外层 `ExitStack` 保全异常回滚）；[`native_patch.py:90-119`](file:///home/prologue/src/python/prologue/integrations/frameworks/sglang/abi/native_patch.py#L90-L119) 以 `O(1)` 身份元组覆盖全部 7 模块 + 11 受监符号/owner/`__wrapped__`；[`hooks.py:74-80`](file:///home/prologue/src/python/prologue/integrations/frameworks/sglang/abi/hooks.py#L74-L80) 与 [`native_callbacks.py:15-115`](file:///home/prologue/src/python/prologue/integrations/frameworks/sglang/abi/native_callbacks.py#L15-L115) 废除 `checked=True` 并入口必检。裸机 Probe 6 全通过。 |
| **Guardrail 5** | **PASS** | [`sglang_contract.json:175-185`](file:///home/prologue/src/shared/sglang_contract.json#L175-L185) 精确补登 `transfer_receive_wait` 与 `transfer_send_wait`（45 动作，`8/3/2/1` 集合不变，14,585 B）；[`contract.cpp:24-37`](file:///home/prologue/src/engine/adapters/sglang/contract.cpp#L24-L37) 与 [`sglang_contract.py:55-58,119-144,171`](file:///home/prologue/src/python/prologue/common/sglang_contract.py#L55-L58) 完成非空与类型预检。裸机 Probe 2 验证 `signals[0].port_id=[]`、`action_kinds[0].id=""`、`control_ports[0].use=[]`、`resource_calls[0].operation=""`、`ipc.management_opcodes=[[]]` 全部返回 `ContractError(INVALID_VALUE)`。 |
| **`U2-MF-01`** | **PASS** | [`selection.cpp:188-260,410-445,640-642`](file:///home/prologue/src/engine/core/templates/selection.cpp#L188-L260) 完整求值 copy/port 几何、子 Guard 先行、`vector` 全量合并消解顺序依赖、有序 `member_inputs` 与候选独立 `constants`。Probe 4 实测 512B vs 1024B copy 正确报 `ambiguous_template`。 |
| **`U2-MF-02`** | **PASS** | [`release.py:482-530`](file:///home/prologue/src/python/prologue/host/libraries/release.py#L482-L530) `LibraryRelease.summarize()` 复用 `read_manifest(..., projection=True)` 与 `template_projection(...)` 并统一定义摘要口径。Probe 1 实测 v2 正常摘要通过、篡改 manifest 稳定拒接。 |
| **`U2-MF-03`** | **PASS** | [`release.py:32-281`](file:///home/prologue/src/python/prologue/host/libraries/release.py#L32-L281) 落实 `_strict_equal`、`_index`、守卫禁 `bool`、`_check_receipts`、`bindings` 全字段校验及 v1 `require_action`；[`library.cpp:26-47,468-481`](file:///home/prologue/src/engine/core/templates/library.cpp#L26-L47) 校验 `import_receipts` 并全量规范回比；[`serving.cpp:118`](file:///home/prologue/src/engine/tools/serving.cpp#L118) 补齐旧格式 `require_action`。Probe 3 实测双端一致拒接。 |
| **`U2-MF-04`** | **PASS** | 见 Guardrail 5 + Probe 2 + CTest `stage2_sglang_contract`（含 `TransferWork` 产生 `transfer_send_wait`/`transfer_receive_wait` 端到端链路）。 |
| **`U2-MF-05`** | **PASS** | [`bindings.cpp:150-154,227-235`](file:///home/prologue/src/engine/core/templates/bindings.cpp#L150-L154) + [`instance.cpp:424`](file:///home/prologue/src/engine/core/templates/instance.cpp#L424) + [`validation.cpp:74-84`](file:///home/prologue/src/engine/core/templates/validation.cpp#L74-L84)（所有 KV/slot 访问必有对应 `state_slots`，故非认证委托子帧必然触发物化坐标 `state_inputs`、`verify_pool` 与绝对 KV 切片坐标校验）。 |
| **`U2-MF-06`** | **PASS** | 见 Guardrail 2 + [`state.cpp:142-147`](file:///home/prologue/src/engine/core/graph/state.cpp#L142-L147)（Probe 3d 实测 `work.members={}` 命中 `/work/members` `invalid_value`）+ [`production.cpp:322-326`](file:///home/prologue/src/engine/core/templates/production.cpp#L322-L326) 全字段比较 `row_call`（且因同 `definition` ID 已保证 `imports` 同步为空）。 |
| **`U2-MF-07`** | **PASS** | [`validation.cpp:157-159`](file:///home/prologue/src/engine/core/templates/validation.cpp#L157-L159) + [`release.py:160-163`](file:///home/prologue/src/python/prologue/host/libraries/release.py#L160-L163) 在结构验证阶段即拦截无 `map_members` 或含固定子帧的 `empty_members_no_effects`。Probe 5b 实测命中 `/empty_members_no_effects` `invalid_value`。 |
| **`U2-MF-08`** | **PASS** | 见 Guardrail 3。 |
| **`U2-MF-09`** | **PASS** | 见 Guardrail 4 + Probe 6（迟加载坏 `allocator_npu`、同模块 `schedule_batch.alloc_for_extend` 替换、直接原生回调 `allocator_choice`、`HookTable.scoped` 回滚与锁存、`workers/plugin.py` 派发前失败锁存全部通过）。 |
| **`U2-SI-01`** | **PASS** | [`interface.cpp:29-31`](file:///home/prologue/src/engine/core/templates/interface.cpp#L29-L31) 匿名出口仅允许同资源类唯一匿名出口匹配，消除顺序依赖。 |
| **`U2-SI-02`** | **PASS** | [`calls.py:348-350`](file:///home/prologue/src/python/prologue/integrations/frameworks/sglang/shared/calls.py#L348-L350) 在正常返回前校验 `frame.prebuilt_next == len(members)`；[`native_callbacks.py:76`](file:///home/prologue/src/python/prologue/integrations/frameworks/sglang/abi/native_callbacks.py#L76) 校验 `pp_size > 0` 与 `depth >= 0`。Probe 7 实测通过。 |
| **`U2-SI-03`** | **PASS** | [`stage2.py:1309-1386,1718-1799`](file:///home/prologue/src/engine/tests/stage2.py#L1309-L1386) 与 [`templates.py:54-68`](file:///home/prologue/src/python/prologue/host/libraries/templates.py#L54-L68) 打通符号区间 `unseen_work`、初始化 worker 链接回读与双 worker 失败原子回滚，CTest `stage2_template_closure` 实测全通过。 |
| **`U2-SI-04`** | **部分未闭环 -> `MF-R3-01`** | `patch_4e155ecc.py:168` 拒接 `.git` 路径组件（Probe 8 通过）、`Dockerfile:15-16` 清理 `/tmp/sglang-build`、`stage1.py:1449` 预建目录均已落地；但 **`Dockerfile:12-14` + `.dockerignore:1` 导致真实构建必败（见 `MF-R3-01`）**。 |
| **`U2-SI-05`** | **PASS** | 裸机逐字节核对确认：`sglang_contract.json`（`14,585 B`，SHA-256 `9cf2cd05...`，shared `c9e468f0...`）在 `prologue` 与 `prologue_local_graphs` 中各嵌入 **`1`** 份；冻结 `cost_families.json`（`521 B`，SHA-256 `671453e4...`）在 `prologue` 中嵌入 **`1`** 份、在 `prologue_local_graphs` 中嵌入 **`0`** 份，与 `build-receipt.md` v3 完全一致。 |
| **`J-LA-01`** | **维持原判** | `HEAD = f201084`、`third_party/sglang = 4e155ecc` clean、`cost_families.json = 521 B` 冻结不动。 |

---

## 四、独立容器与裸机实测门控摘要

| 门控项 | 独立实测结果 | 红线 / 预期 | 状态 |
|---|---|---|---|
| 离线容器头与净室审计（`stage1_headers.hpp.includes`） | `0` `<nlohmann/`、`0` `core/legacy/`、`0` `warning:`；`55/55` C++ TU 全开 5 告警旗标 + `service_model.cpp` `-ffp-contract=off`；`0` OpenSSL；三独立消费者（`stage1_contracts_test` / `stage2_templates_consumer` / `stage2_sglang_consumer`）均 `links_prologue_core=False` | 零污染、零告警、独立链接 | **PASS** |
| 3 个已编译 C++ 测试累计墙钟 | **`0.0181s`**（`0.0023s` + `0.0119s` + `0.0038s`） | `< 2.0s` | **PASS** |
| 5 套唯一 CTest `--parallel 5` | **`1.9079s`**（5/5 Passed） | `< 2.0s` | **PASS** |
| `python3 -m prologue self-check` 外部单调墙钟 | **`2.4185s`**（5/5 Passed） | `< 5.0s` | **PASS** |
| 双静态 AArch64 ELF 校验（裸机） | `prologue`（`0555`, `6,226,280 B`, SHA-256 `031c9e97...`）与 `prologue_local_graphs`（`0555`, `4,873,304 B`, SHA-256 `a4c7cde9...`）：`0 PT_INTERP` / `0 DT_NEEDED`、`--version-json` Build ID 与 `build-receipt.md` v3 一致；3 条退役 CLI 均返回 `unknown command` | 静态零动态依赖、与收据逐比特一致 | **PASS** |
| 裸机代码卫生 | `git diff --check` clean、`0` `.pyc`/`__pycache__`、Ruff `All checks passed!`、12 核心模块零 Torch 急切导入无环、0 非法 `eval`/`exec`/`getsource`/`__import__` | 零退化 | **PASS** |
| 真实 `docker/images/sglang/Dockerfile:12-16` 构建探针 | **FAIL（`rc=1`：`ValueError: SGLang patch target must be an unaliased build copy outside an SGLang checkout`）** | 应成功完成镜像内静态补丁 | **FAIL (`MF-R3-01`)** |
