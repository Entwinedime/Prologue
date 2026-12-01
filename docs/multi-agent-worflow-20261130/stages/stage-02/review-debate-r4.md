# Stage 2 Step 4R-3 四轮四方联合审查报告

## 一、四轮联合裁决摘要与极简收口结论

**联合门控评级 D，暂缓封板。建议启动极小 Step 3R-4，收口三项多数或全票 `Must Fix`。** `U4-MF-01` 和 `U4-MF-02` 各获 **4/4**，`U4-MF-03` 获 **3/4**。生产改动限于 `selection.cpp` 与 `interface.cpp`，预计约 **15–25 行 C++**，另补三项 C++ 回归。建议本轮保持 Python、Docker、构建配置和契约资产稳定。⑥与⑦各保留一张少数派 `Must Fix` 票，由协调者分别终裁。`docs/review-contract.md:243–267`、`docs/multi-agent-worflow-20261130/stages/stage-02/debate-r4-neon.md:65–77`、`docs/multi-agent-worflow-20261130/stages/stage-02/debate-r4-carbon.md:120–123`、`docs/multi-agent-worflow-20261130/stages/stage-02/debate-r4-sol.md:20–27`、`docs/multi-agent-worflow-20261130/stages/stage-02/debate-r4-astra.md:17–26`

**Batch D v4 制品及既有构建门控获四方确认。** 两份 ELF 均为 `0555` 静态 AArch64 制品，`PT_INTERP`、`DT_NEEDED`、动态段和符号版本依赖均为零，构建摘要为 `44bf9dcc84bc9f7300f088a6c7af6e7e801250c8cb47b3bd877b83b6766643bc`。按目标顺序统计契约及成本目录的完整原始字节串，结果为 **`(1,1,1,0)`**。v4 记录 68 步离线零警告重编、25 个公开头与 27 个净室 TU、双独立消费者、UID 65534 链接失败保全及恢复、openEuler 裸机 smoke 和离线安装资产一致性均通过。`docs/multi-agent-worflow-20261130/stages/stage-02/build-receipt.md:7–31`、`docs/multi-agent-worflow-20261130/stages/stage-02/build-receipt.md:56–66`

| 实测来源 | 仓库根无网冷建 `sglang-patched` | 已构建 C++ 测试累计 | 五套 CTest | 完整 self-check |
|---|---:|---:|---:|---:|
| Neon | `rc=0`，`5.632 s` | `0.0195 s` | `5/5`，外部 `1.9378 s` | `2.4372 s` |
| Carbon | `rc=0`，约 `3.8 s` | `21.59 ms` | `5/5`，内部 `1.89 s` | `2.461 s` |
| v4 收据 | BuildKit 首轮 `5.523 s`、复验 `4.330 s`，legacy `12.746 s`，均 `rc=0` | `0.022 s` | `5/5`，外部 `1.896 s` | `2.445 s` |

根上下文冷建证明根及子模块 `.git` 均被排除，六个补丁文件的哈希及重复施补通过。冷建时间按原测量保留，其中 Neon 的 `5.632 s` 高于 `5 s`，完整 self-check 单独按其墙钟门验收。四方确认 **①③⑤⑦⑧⑨⑪的既定验收全部闭环**，涵盖冷建、KV 中继收窄、合法串行成员尾到头、无溢出商余容量界、ABI 原地变异锁存、双 PP rank 回读和空根桶参数检查。④原单候选向量与⑥归档双向篡改回归继续有效。`docs/multi-agent-worflow-20261130/stages/stage-02/review-r4-neon.md:23–33`、`docs/multi-agent-worflow-20261130/stages/stage-02/review-r4-neon.md:42–49`、`docs/multi-agent-worflow-20261130/stages/stage-02/review-r4-carbon.md:18–25`、`docs/multi-agent-worflow-20261130/stages/stage-02/build-receipt.md:33–52`、`docs/multi-agent-worflow-20261130/stages/stage-02/build-receipt.md:74–84`

## 二、四轮 100% 编号映射与四方投票总表

`MF` 为 `Must Fix`，`SI` 为 `Should Improve`，`LA` 为 `Leave Alone`。按交叉辩论书的最终逐项定级计票。Neon 对②a、②b的编号与联合编号互换，Carbon 将两项合报，Astra 将两项单列。Sol `MF-1` 与 Astra `MF-1a` 归并一次。

| 联合编号及原始发现 | Neon | Carbon | Sol | Astra | 精确票型 |
|---|---|---|---|---|---|
| **`U4-MF-01`** · ④ `R3-ASTRA-04` · `Sol-MF-2`，Astra 称 `Sol-R4-01` | `U4-MF-01` · MF | `U4-MF-01` · MF | MF | MF | **4 MF** |
| **`U4-MF-02`** · ②a `R3-ASTRA-02` + `R3-MF-04` · `Sol-MF-1` + `Astra-MF-1a`，Astra 称 `Sol-R4-02 / MF-1a` | `U4-MF-03` · MF，附保守验收护栏 | `U4-MF-02` 的 1a · MF | MF | MF | **4 MF** |
| **`U4-MF-03`** · ②b · `Astra-MF-1b` | `U4-MF-02` · MF | `U4-MF-02` 的 1b · MF | SI | MF | **3 MF / 1 SI** |
| **`U4-SI-01`** · ⑤ `R3-MF-03` · `Astra-MF-2` | LA，递延 | `C4-SI-01` · SI | SI | SI | **4/4 非阻塞，3 SI / 1 LA** |
| **`U4-SI-02`** · ⑥ `R3-MF-02` + `R3-ASTRA-01` · `Astra-MF-3` | 驳回 | `C4-LA-01` · LA | MF | SI | **3/4 非阻塞，1 MF** |
| **`U4-SI-03`** · ⑦ `R3-MF-01` · `Astra-MF-4` | 驳回，按 LA 口径归类 | `C4-LA-02` · LA | SI | MF，限诊断 | **3/4 非阻塞，1 MF** |
| **⑩ `R3-ASTRA-06`** · 等价子族记忆化 | LA | `C4-SI-02` · SI | SI | LA | **4/4 递延 Stage 2.5(b)** |
| **⑫ `J-LA-01`** · 冻结项及跨阶段结转 | LA | `C4-LA-03` · 结转 | LA | LA | **4/4 维持结转** |

⑤的联合处置为 SI 并递延，**Neon 的书面原票为 LA**。因此，四方一致的是非阻塞及递延方向，书面定级为三票 SI、一票 LA。⑫维持 Stage 1 `SI-R4-01/02` 结转 Stage 6、常驻握手归 Stage 3，以及固定 SGLang gitlink 和 521 B 成本目录。`docs/multi-agent-worflow-20261130/stages/stage-02/debate-r4-neon.md:65–75`、`docs/multi-agent-worflow-20261130/stages/stage-02/debate-r4-carbon.md:25–33`、`docs/multi-agent-worflow-20261130/stages/stage-02/debate-r4-sol.md:20–27`、`docs/multi-agent-worflow-20261130/stages/stage-02/debate-r4-astra.md:17–26`、`docs/multi-agent-worflow-20261130/stages/stage-02/rulings-r3.md:15`

## 三、三项多数或全票 Must Fix 的精准修复与护栏

1. **`U4-MF-01` · 将 copy 溢出归属于候选。** Neon、Sol 以 v4 ELF 复现，Carbon 以离线 C++ 探针独立复现。A 的根 copy 在 `width=2^60` 会溢出，其固定子守卫本应先淘汰 A。v4 读库复验 B 的合法观测时提前抛错，连本次 `width=4` 请求也被阻断。把根 `require_copy_geometry` 移到 `selection.cpp:505` 附近，在子调用选择完成、有 `chosen.frame` 且归并前执行。映射递归同样先完成子守卫筛选。固定及映射路径只按候选记录 `/copy/operand_bytes` 的 `overflow`，继续评估同族及其他根家族。最终没有合法赢家或真实歧义时，再按原结构化诊断对外报错。保留空成员无作用分支和单候选临界值行为。`src/engine/core/templates/selection.cpp:428–447`、`src/engine/core/templates/selection.cpp:487–506`、`src/engine/core/templates/selection.cpp:525–536`、`src/engine/core/templates/selection.cpp:572–588`、`src/engine/core/templates/validation.cpp:311–323`、`docs/multi-agent-worflow-20261130/stages/stage-02/debate-r4-neon.md:27–34`、`docs/multi-agent-worflow-20261130/stages/stage-02/debate-r4-carbon.md:51–65`、`docs/multi-agent-worflow-20261130/stages/stage-02/debate-r4-sol.md:22`
2. **`U4-MF-02` · 确定 `cycle` 须有可行发射序列。** `i=0` 选 A、`i>=1` 选 B 时，合法非空序列为 `AB*`，`[B,A]` 转移不可达。有限闭包忽略位置守卫后仍可能把该转移报成确定环。保留 `O(|B|)` 前沿摘要，对可直接判定的首位与后续位条件作极简过滤，按原始输入索引处理可能跳过发射的分支。其余含 `index_slot` 且可行性未证的抽象环走现有 `unproven_template`。单槽、终止转移及继续扩展使用同一判据，保留可达 `[A,B]` 加根反边时报 `cycle`，以及原可达关系不一致时的拒绝。**禁用通用索引 SMT 求解器、任意 `K` 枚举和朴素可达关系交集。** Astra 明确要求简单位置守卫样本在 `K=1/2/3` 通过，验收应保留这一正例。`src/engine/core/templates/member_map.cpp:124–141`、`src/engine/core/templates/interface.cpp:261–269`、`src/engine/core/templates/interface.cpp:319–356`、`src/engine/core/templates/production.cpp:396–402`、`docs/multi-agent-worflow-20261130/stages/stage-02/debate-r4-astra.md:19–21`、`docs/multi-agent-worflow-20261130/stages/stage-02/debate-r4-astra.md:30–34`
3. **`U4-MF-03` · 普通 map 的共享接口须覆盖 `K=0`。** 默认 `empty_members_no_effects=false` 时，单槽非空实例可有 `in→out`，空实例未发射成员边，两个独立根事件之间没有该路径。查询仍选择普通接口摘要。将 `!body.empty_members_no_effects ||` 加入 `interface.cpp:319` 的裸根图纳入条件，复用既有比较和 `unproven_template`。普通裸根图保留根 work、根边及固定子调用保证，显式 `true` 的专用空接口继续使用既有路径。Sol 的 SI 票依据是②原文聚焦 `K>=1`，且现役编译器显式写入 `true`。多数票依据是公开默认格式已返回失真的接口 ID，修补可局限于一个条件。`src/engine/core/templates/library.cpp:215–216`、`src/engine/core/templates/interface.cpp:82–121`、`src/engine/core/templates/interface.cpp:313–319`、`src/engine/core/templates/selection.cpp:628–633`、`src/engine/core/templates/production.cpp:238–240`、`docs/multi-agent-worflow-20261130/stages/stage-02/debate-r4-sol.md:25`、`docs/multi-agent-worflow-20261130/stages/stage-02/debate-r4-astra.md:34–36`

## 四、三项非阻塞事项与待协调者确认项

- **`U4-SI-01` · 串行菱形内链，4/4 非阻塞。** 四事件菱形的唯一首尾足以匹配成员间尾到头，成员自身却在 `K=1` 已违反串行连续性。现役编译前校验和实例化最终校验均会拒绝此图。Astra 自降 SI，并验证朴素 `out-degree=1` 会误拒合法的 `H→P→Q→T` 加 `H→Q`。Carbon 提议未来以 `m*(m-1)/2` 个正长度可达对检查全序，完整保证还须核对同资源连续事件的直接 `Order` 或 work 边及 work 终点。建议协调者维持⑤已关闭，将内部链验证递延到 Stage 2.5(b)。`src/engine/core/templates/interface.cpp:128–164`、`src/engine/core/templates/production.cpp:586–591`、`src/engine/core/graph/graph.cpp:766–789`、`docs/multi-agent-worflow-20261130/stages/stage-02/debate-r4-carbon.md:89–96`、`docs/multi-agent-worflow-20261130/stages/stage-02/debate-r4-astra.md:38`
- **`U4-SI-02` · `support`-only 会话增量，3/4 非阻塞，Sol 1/4 MF。** 无直接查询且无匹配 worker binding 时，该分片可以随索引提交，暂存 manifest 的原生读入排程为零。替身探针证实调度路径，尚无坏资产激活的证据。多数方指出，正式路径从已核对收据的 facts 在同一私有事务内经 C++ `compile-templates` 生成 v2，随后按内容寻址保存未经字段改写的文档。Neon 据此驳回，Carbon 记 LA，Astra 自降 SI。Sol 认为两类公开发布应统一保证**暂存后的** C++ 原生核验，故保留 MF。协调者可采多数票维持⑥归档验收并递延该加固，或采纳统一事务边界要求，另行将会话路径列入收口。后一选项复用现有 C++ 权威读口，并验证拒绝时旧发布保全。`src/python/prologue/host/libraries/increment.py:96–111`、`src/python/prologue/host/libraries/increment.py:138–145`、`src/python/prologue/host/libraries/templates.py:29–51`、`src/python/prologue/host/libraries/templates.py:70–80`、`src/python/prologue/host/libraries/templates.py:141–164`、`src/python/prologue/host/libraries/release.py:314–320`、`docs/multi-agent-worflow-20261130/stages/stage-02/debate-r4-carbon.md:100–108`、`docs/multi-agent-worflow-20261130/stages/stage-02/debate-r4-sol.md:23`、`docs/multi-agent-worflow-20261130/stages/stage-02/debate-r4-astra.md:23`
- **`U4-SI-03` · packing 共同见证，3/4 非阻塞，Astra 1/4 MF。** 用例满足 `16 <= 1 * 32`，两侧实际填充输入分别为 `{16}` 和 `{17}`，没有共同见证。Neon、Carbon 按 LA 口径维持既判边界，Sol 投 SI。多数依据是书面终裁只要求商余容量必要条件，现状仍 fail-closed。Astra 指出 `ambiguous_template` 中断寻址文档生成，`unproven_template` 可保留限定记录，因此只对**确定歧义的诊断语义**保留 MF，完整求解器仍延期。协调者可维持⑦闭环并递延，或追加限诊断的验收，要求空交例得到未证、共同合法 work 的真冲突仍报歧义。后一选项需要验证共同见证来源。`src/engine/core/templates/selection.cpp:188–202`、`src/engine/core/templates/selection.cpp:709–732`、`src/engine/core/graph/state.cpp:98–122`、`docs/multi-agent-worflow-20261130/stages/stage-02/rulings-r3.md:11–12`、`docs/multi-agent-worflow-20261130/stages/stage-02/debate-r4-astra.md:40`

## 五、Step 3R-4 至 Step 4R-4 终审封板路线图

1. **协调者确认两张少数派票的处置。** 建议采多数方案，将 Step 3R-4 锁定于两个 C++ 生产文件和约 20 行定点修补，保留原有 Python、Docker 和构建配置。⑩进入 Stage 2.5(b)，⑫按既定阶段结转。
2. **增补三项 C++ 回归。** 第一项验证 A+B 整库可读、B 的大宽度观测可选，以及真正的单候选溢出仍定位 `/copy/operand_bytes`。第二项验证简单位置守卫裁去不可达环，保留可达混合环及未证转移的诊断。第三项验证普通 map 的 `K=0` 因果分歧被拒，保留空与非空因果相同的普通 map，以及显式空接口正例。`src/engine/tests/stage2_templates.cpp:353–438`、`src/engine/tests/stage2.py:775–816`
3. **离线构建并生成 v5 收据。** 零警告重编 `prologue` 和 `prologue_local_graphs`，复核双 `0555` 静态 AArch64 ELF、零 `PT_INTERP`、零 `DT_NEEDED`、版本与哈希，并对最终 ELF 逐目标重计 **`(1,1,1,0)`**。已构建 C++ 测试累计 **`<2.0 s`**，五套 CTest **`5/5` 且外部墙钟 `<2.0 s`**，完整 self-check **`<5.0 s`**。按同一候选制品记录测试、构建、资产和墙钟证据至 `build-receipt.md` v5，全程 `0` NPU 卡秒。`docs/multi-agent-worflow-20261130/stages/stage-02/rulings-r3.md:34–36`、`docs/multi-agent-worflow-20261130/stages/stage-02/build-receipt.md:7–31`
4. **Step 4R-4 快速销号。** 四方核对三项反例、原有门控及两项分歧的书面终裁。以同版证据确认 **`Must Fix == 0`** 后立即封板，进入 **Stage 2.5(b) / Stage 3**。

---

本轮联合汇总严格只读，未修改仓库源码，设备耗用为 **0 NPU 卡秒**；冷建及容器计时沿用同行实测与 v4 构建收据。
