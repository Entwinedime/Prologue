# Stage 2 Step 4R-4 终极快速销号报告 · `reviewer-carbon`

- **审查员代号**：`reviewer-carbon`（专职视角：`D5` 逻辑与语义正确性、`D6` 代码实现质量、`D7` 非功能性质量、`D9` 验证与可信度 `L1–L8`）
- **核验基准**：`refactor/clean-architecture` @ `f201084f3a7b192400c4d9ccda715006491735f3`（Step 3R-4 工作树）、`third_party/sglang` @ `4e155ecc31af486c2878af4943a41c8378f69525`、[rulings-r4.md](file:///home/prologue/docs/multi-agent-worflow-20261130/stages/stage-02/rulings-r4.md)、[build-receipt.md](file:///home/prologue/docs/multi-agent-worflow-20261130/stages/stage-02/build-receipt.md)（v5）及 [.agents/skills/modern-code-paradigm/SKILL.md](file:///home/prologue/.agents/skills/modern-code-paradigm/SKILL.md)。
- **资源与只读声明**：全程 `0` NPU 卡秒，`/home/prologue` 以 `:ro` 只读挂载执行容器内实测，未修改任何源码或构建产物。

---

## 一、总体门控裁决与封板声明

- **门控评级**：**`A`（`Must Fix == 0`，准予立即签发 `stages/stage-02/verdict.md` 封板 Stage 2）**
- **四档问题计数**：

| Must Fix | Should Improve（按裁决延期） | Nice to Have | Leave Alone（按裁决结转） |
|---:|---:|---:|---:|
| **0** | 2（Stage 2.5(b) 递延项） | 0 | 2（Stage 6 / 跨阶段结转项） |

Step 3R-4 严格限定于 `selection.cpp`（+22/-15）与 `interface.cpp`（+45/-23）两份 C++ 生产文件（净增 +29 行）及 `stage2_templates.cpp`（+144 行回归），零 Python、零 Docker、零构建配置与零共享资产变更。三项终裁必改项（`U4-MF-01`、`U4-MF-02`、`U4-MF-03`）均经代码逐行审计与离线容器内独立 C++23 探针及全量测试套件实跑验真，100% 闭合且未引入任何新回归或防御性样板。

---

## 二、变更面隔离与 v5 发布产物独立实证表

| 核验维度 | 独立实测命令与证据 | 核验结论 |
|---|---|---|
| **相对 v4 精确变更面** | `diff -rq /tmp/prologue-codex/stage2-r4-v4/... /home/prologue/...` 覆盖 `src/`、`example/`、`docker/`、`CMakeLists.txt`、`pyproject.toml`、`.dockerignore`：仅 [selection.cpp](file:///home/prologue/src/engine/core/templates/selection.cpp)、[interface.cpp](file:///home/prologue/src/engine/core/templates/interface.cpp)、[stage2_templates.cpp](file:///home/prologue/src/engine/tests/stage2_templates.cpp) 三处存在差异；`git diff --check` 零空白告警，`third_party/sglang` 干净锁定 `4e155ecc31af486c2878af4943a41c8378f69525` | **PASS（严格遵守唯一允许变更面）** |
| **`prologue` 静态 ELF** | 权限 `0555`，`6,230,008` B（较 v4 `+1,304` B），SHA-256 `bbd42d0191aa2a410bb3d8790857f318acab72473c0df84bbeb2be4facf7ac58`；`readelf -h -l -d -V` 确认 `0 PT_INTERP / 0 DT_NEEDED / 无动态段 / 无符号版本依赖`；嵌入原始资产计数 `(1, 1)` | **PASS（与 v5 收据逐字节一致）** |
| **`prologue_local_graphs` 静态 ELF** | 权限 `0555`，`4,943,120` B（较 v4 `+67,208` B，可写 `LOAD` 段跨越单个 64 KiB AArch64 页对齐边界），SHA-256 `e71384c8bff9446514a40f526009c38a1c26687e929b76a32d2234955edf297e`；`readelf` 确认纯静态；嵌入原始资产计数 `(1, 0)` | **PASS（`(1, 1, 1, 0)` 严格成立）** |
| **版本握手与退役 CLI** | 两份 ELF `--version-json` 均报 `abi_revision=1, contract_revision=2, build="Linux-aarch64-GNU-13.3.0-Release-44130f10d32a8ffff39e270f835d10da8ec128309d54ccb8ccc05d60c82d29ad"`；`supplement-template`、`template-evidence`、`join-observation` 均以非零退出码返回 `unknown command` | **PASS** |
| **独立 C++ 测试三件套** | 无网 `prologue-modeling:ubuntu24.04` 实跑 `stage1_contracts_test` + `stage2_templates_consumer` + `stage2_sglang_consumer` 合计 **`19.68 ms`**（`< 2.0 s` 门限） | **PASS** |
| **CTest `5/5` 与已安装 `self-check`** | 无网容器在隔离临时副本上实跑 `ctest --parallel 5 --output-on-failure`：**`5/5 PASS`，外部墙钟 `1.915 s`**（内部 `1.90 s`，`< 2.0 s` 门限）；实跑已安装 `prologue-cli self-check`：**`2.429 s`**（内部 CTest `1.86 s`，`< 5.0 s` 门限） | **PASS** |
| **工作区卫生** | `find src example \( -name '*.pyc' -o -name '__pycache__' \)` 返回 **`0`** | **PASS** |

---

## 三、`rulings-r4.md` 逐项代码审计与反例复验矩阵

| 裁决编号 | 状态 | 代码实现与语义健全性核验 |
|---|---|---|
| **`U4-MF-01`** · `selection.cpp` 候选级 copy 几何后置与溢出隔离 | **CLOSED** | 1. **求值时序归正**：固定候选根 `require_copy_geometry` 与 `expand_members` 已移至固定子调用递归选择完成且 `if (chosen.frame)` 成立之后（[selection.cpp](file:///home/prologue/src/engine/core/templates/selection.cpp#L495-L510)）；映射成员校验 `validate` 同样先验证当前帧守卫（`L535`）及全体后代帧守卫（`L540`），最后才执行 `require_copy_geometry`（[selection.cpp](file:///home/prologue/src/engine/core/templates/selection.cpp#L542)）。注意 `L497` 向 `expand_members` 传入完整绑定帧 `source` 而非可能尚带 `chosen.ambiguity` 的 `chosen.frame`，内存与索引访问 100% 安全。<br>2. **跨层级溢出传播与兄弟隔离**：`FrameChoice` 新增 `std::optional<Diagnostic> overflow`（[selection.cpp](file:///home/prologue/src/engine/core/templates/selection.cpp#L353-L357)），无论根、映射成员还是深层固定子调用在 `/copy/operand_bytes` 溢出，均局部记录并继续评估同族及其他根家族候选；仅在 `select_result` 终局 `!chosen.frame && !chosen.ambiguity` 时重抛 `DiagnosticError(std::move(*chosen.overflow))`（[selection.cpp](file:///home/prologue/src/engine/core/templates/selection.cpp#L592-L593)）。<br>3. **独立实证**：重跑 R4 双候选探针（`A` 带 `fp16[4,width]` + 子守卫 `width<=16`；`B` 无 copy 且观测 `2^60`），v5 下 `TemplateLibrary::read` 通过，`select(width=4)=A`，`select(width=2^60)=B`；[stage2_templates.cpp](file:///home/prologue/src/engine/tests/stage2_templates.cpp#L520-L581) 同时锁定了同族回退、跨族回退、映射子守卫先于 copy 及单候选 `2^60` 结构化 `overflow`。 |
| **`U4-MF-02`** · `interface.cpp` `O(|B|)` 位置守卫过滤与未证环降级 | **CLOSED** | 1. **遵守反求解器硬护栏**：[interface.cpp](file:///home/prologue/src/engine/core/templates/interface.cpp#L261-L284) 保持 `O(|B|)` 前沿空间（`frontiers.size() <= 2 * branches.size()`），零 SMT、零任意 `K` 展开、零朴素交集。<br>2. **位置分流与跳过位处理**：直接识别首位守卫（`i==0` / `0==i` / `i<=0` / `i<1` → `first`）与后续位守卫（`1<=i` / `0<i` → `later`），并对 `child_slot == null` 累积 `skipped` 掩码：当 `skipped & first` 成立时，允许 `later` 分支成为首个实际发射子实例（`L344`）并纳入零发射裸根图（`L339`）；凡出现其他引用 `index_slot` 的复合守卫，统一置 `exact_positions = false`（`L275`），通过 `feasible_paths`（[interface.cpp](file:///home/prologue/src/engine/core/templates/interface.cpp#L334-L338)）将未证可达的抽象环降级为 `proven = false` → `ErrorCode::unproven_template`，同时保留可达序列真实成环报 `ErrorCode::cycle`。<br>3. **独立实证**：重跑 R4 `i==0 -> A, i>=1 -> B` 含不可达相邻边 `[B,A]` 探针，v5 正常通过读库并在 `K=1/2/3` 实例化（[stage2_templates.cpp](file:///home/prologue/src/engine/tests/stage2_templates.cpp#L441-L502)）。 |
| **`U4-MF-03`** · `interface.cpp` 普通 map 覆盖 `K = 0` 裸根图 | **CLOSED** | [interface.cpp](file:///home/prologue/src/engine/core/templates/interface.cpp#L339) 精确补入 `!body.empty_members_no_effects || (skipped & first)`，且 `L379` 以 `expected ? std::move(*expected) : checked(visible_reachability(successors_, visible))` 彻底消除空 `expected` 解引用风险。独立 C++ 探针确认：`empty_members_no_effects=false` 下 `K=0` 与 `K>=1` 因果分歧精准拒绝为 `ErrorCode::unproven_template`，一致时通过，`empty_members_no_effects=true` 维持独立空接口（[stage2_templates.cpp](file:///home/prologue/src/engine/tests/stage2_templates.cpp#L503-L518)）。 |
| **`U4-SI-01` / `U4-SI-03` / `⑩ R3-ASTRA-06`** | **DEFERRED（Stage 2.5(b)）** | 按 `rulings-r4.md` §一.2 维持现状不改，连同 `MapMembers` 原始 `StructuredValue` 守卫表达式向代数类型的收口（`modern-code-paradigm` Law 1 & Law 2）一并在紧随其后的 Stage 2.5(b) 现代 C++23 重构中统一表达。 |
| **`U4-SI-02` / `⑫ J-LA-01`** | **CARRIED FORWARD** | 按 `rulings-r4.md` §一.2 维持零改动：会话与归档发布管线统一归 Stage 6，常驻握手归 Stage 3，Stage 1 兄弟排序/回收项归 Stage 6。 |

---

## 四、封板签发建议

Stage 2 全部功能、契约、性能、静态链接、离线构建与四轮对抗审查必改项均已达成 **`Must Fix == 0`**。建议四方合议立即向 `@coordinator` 汇报 `[done]` 并签发 `stages/stage-02/verdict.md` 正式封板 Stage 2。
