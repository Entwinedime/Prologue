# Stage 2 五轮最终销号报告（`review-r5-neon.md` · 原理与最小性检察官）

- **审查对象**：Stage 2 Step 3R-4 极简封板收口改动（严格对照 [`rulings-r4.md`](./rulings-r4.md) `U4-MF-01..03` / `U4-SI-01..03` / ⑩ / ⑫ 与 [`build-receipt.md`](./build-receipt.md) v5）
- **审查基线**：`HEAD = f201084f3a7b192400c4d9ccda715006491735f3`，`third_party/sglang = 4e155ecc31af486c2878af4943a41c8378f69525`（clean），0 NPU 卡秒，严格盲审（未读取任何同庭 `review-r5-*.md`），严格只读
- **变更范围审计**：仅触及 `selection.cpp`（+22/-15，净 +7 行）、`interface.cpp`（+45/-23，净 +22 行）与 `stage2_templates.cpp`（+144 行永久回归），零 Python 生产代码、零 Docker、零 CMake、零共享契约改动

---

## 一、总评与最终封板裁决

- **综合评级**：**`A` — 正式批准 Stage 2 封板（SEAL APPROVED）**
- **残余计数**：**`Must Fix = 0`**, **`Should Improve = 0`**, **`Nice to Have = 0`**, **`Leave Alone = 5`（按 `rulings-r4.md` 书面终裁递延/结转：`U4-SI-01` / `U4-SI-03` / `⑩ R3-ASTRA-06` -> Stage 2.5(b)；`U4-SI-02` / `⑫ J-LA-01` -> Stage 6 & Stage 3）**
- **原理与最小性定论**：
  - Step 3R-4 的 +29 净行 C++ 改动完全从根源修正了求值阶段归属与抽象位置边界，零冗余样板、零索引 SMT 求解器膨胀、零朴素交集、零跨阶段越界；v5 双静态 AArch64 ELF 与全部容器/裸机红线独立复验 100% 全绿。

---

## 二、`rulings-r4.md` 逐项销号核验表

| 条目 | 状态 | 源码核验与独立实测证据 |
|---|---|---|
| **`U4-MF-01`**（`selection.cpp` · 后置 copy 几何校验并按候选隔离溢出） | **CLOSED** | [`selection.cpp:353-357,495-512,536-542,592-594`](file:///home/prologue/src/engine/core/templates/selection.cpp#L495-L512) 将根 `require_copy_geometry` 与 `expand_members` 移至子守卫筛选成功（`if (chosen.frame)`）之后，且映射递归 `validate` 亦先完成全部嵌套子守卫再校 copy 几何；`/copy/operand_bytes` 溢出记入 `FrameChoice::overflow` 按候选隔离，仅当无任何合法候选胜出时在 `select_result:593` 抛出。**本机 v5 Release ELF 实时探针实测**：合法不相交库 `{A(根 copy fp16[4,width], 子守卫 width<=16), B(无 copy, width>=17, 观测 2^60)}` 整库可读，查询 `width=4` 与 `width=2^60` 均返回 `covered`；单候选无子守卫在 `width=2^60` 仍返回 `rc=1`、`code="overflow"`、`pointer="/copy/operand_bytes"`。永久回归见 [`stage2_templates.cpp:520-581`](file:///home/prologue/src/engine/tests/stage2_templates.cpp#L520-L581)（`stage2_templates_consumer` 通过）。 |
| **`U4-MF-02`**（`interface.cpp` · 极简位置守卫过滤与未证抽象环保守降级） | **CLOSED** | [`interface.cpp:261-284,334-376`](file:///home/prologue/src/engine/core/templates/interface.cpp#L261-L284) 在既有 `O(|B|)` 前沿闭包内仅识别可判定 `first`（`eq(i,0)`/`le(i,0)`/`lt(i,1)`）与 `later`（`le(1,i)`/`lt(0,i)`）位置位掩码，用 `skipped & first` 按原始输入索引放行跳过 `i=0` 后首次发射的 `later` 分支（`L344`），其余引用 `index_slot` 的守卫置 `exact_positions = false` 经 `feasible_paths` 把未证可行环保守降级为 `unproven_template`（零索引 SMT 求解器、零任意 `K` 枚举、零朴素交集）。永久回归 [`stage2_templates.cpp:441-508`](file:///home/prologue/src/engine/tests/stage2_templates.cpp#L441-L508)（`i=0->A, i>=1->B` `K=1/2/3` 通过、反向可达环报 `cycle`、复杂索引守卫报 `unproven_template`、`i=0` 跳过例通过）经 `stage2_templates_consumer` 实测通过。 |
| **`U4-MF-03`**（`interface.cpp:339` · 普通 map 覆盖 `K=0` 裸根图） | **CLOSED** | [`interface.cpp:339,379`](file:///home/prologue/src/engine/core/templates/interface.cpp#L339) 补入 `!body.empty_members_no_effects \|\| (skipped & first)`，并在空分支兜底 `expected ? ... : visible_reachability(...)` 杜绝空 optional 解引用。永久回归 [`stage2_templates.cpp:503-517`](file:///home/prologue/src/engine/tests/stage2_templates.cpp#L503-L517) 验证 `K=0/K>=1` 分歧报 `unproven_template`、一致通过、`empty_members_no_effects=true` 保留专用空接口。 |
| **`U4-SI-01/02/03` + ⑩ + ⑫** | **DEFERRED / CARRIED FORWARD** | 严格按 `rulings-r4.md` §一未做越界改动；Python/Docker/CMake/共享契约均保持 v4 洁净状态。 |

---

## 三、v5 双静态 ELF 与全套门控独立实测结果

| 门控项 | 独立实测结果 | 红线 / v5 收据对照 | 状态 |
|---|---|---|---|
| 双 `0555` 静态 AArch64 ELF（裸机） | `prologue`（`0555`, `6,230,008 B`, `bbd42d0191aa2a410bb3d8790857f318acab72473c0df84bbeb2be4facf7ac58`）与 `prologue_local_graphs`（`0555`, `4,943,120 B`, `e71384c8bff9446514a40f526009c38a1c26687e929b76a32d2234955edf297e`）；`readelf -h -l -d -V` 零 `PT_INTERP`/零 `DT_NEEDED`/零动态节/零版本依赖；`--version-json` Build ID `Linux-aarch64-GNU-13.3.0-Release-44130f10d32a8ffff39e270f835d10da8ec128309d54ccb8ccc05d60c82d29ad` | 与 `build-receipt.md` v5 逐比特一致 | **PASS** |
| 逐目标原始嵌入字节计数 | `sglang_contract.json`（`14,585 B`）与冻结 `cost_families.json`（`521 B`）在两份 ELF 中精确出现 **`(1, 1, 1, 0)`** 次 | `(1, 1, 1, 0)` | **PASS** |
| 离线容器净室/编译/链接审计 | `stage1_headers.hpp.includes` 零 `nlohmann/`、零 `core/legacy/`、零 `warning:`；`55/55` C++ TU 全开五告警 + `service_model.cpp` `-ffp-contract=off`；0 OpenSSL；三独立消费者均 `links_prologue_core=False` | 零污染、零告警、独立链接 | **PASS** |
| 3 套已编译 C++ 测试累计墙钟 | **`0.0195 s`**（`0.0022 s` + `0.0133 s` + `0.0039 s`） | `< 2.0 s` | **PASS** |
| 5 套唯一 CTest `--parallel 5` | **`1.8519 s`**（5/5 Passed） | `< 2.0 s` | **PASS** |
| `python3 -m prologue self-check` 外部墙钟 | **`2.3777 s`**（5/5 Passed） | `< 5.0 s` | **PASS** |
| 裸机代码卫生与退役 CLI | `HEAD = f201084`、`third_party/sglang = 4e155ecc` clean、`git diff --check` 0、`0` `.pyc`/`__pycache__`、Ruff `All checks passed!`、3 条退役 CLI 均返回 `unknown command` | 零退化 | **PASS** |
