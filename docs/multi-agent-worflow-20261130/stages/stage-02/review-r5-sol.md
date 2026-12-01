# Stage 2 Step 4R-4 五轮终审销号报告 · reviewer-sol

## 一、五轮销号结论与封板裁决

**评级 A。`U4-MF-01`、`U4-MF-02`、`U4-MF-03` 全部销号，Stage 2 封板阻塞归零。建议立即签发 `stages/stage-02/verdict.md`。**

| 五轮复审范围 | Must Fix | Should Improve | Nice to Have | Leave Alone |
|---|---:|---:|---:|---:|
| 本轮新增发现 | 0 | 0 | 0 | 0 |
| 终裁递延及跨阶段结转 | 0 | 2 | 0 | 3 |

## 二、v5 制品与 Batch D 独立只读实证表

| 取证方式 | 核验项 | 结果 |
|---|---|---|
| 本机直接 | `build/clean-stage2/prologue` | `0555`，6,230,008 B，SHA-256 `bbd42d0191aa2a410bb3d8790857f318acab72473c0df84bbeb2be4facf7ac58`。 |
| 本机直接 | `build/clean-stage2/prologue_local_graphs` | `0555`，4,943,120 B，SHA-256 `e71384c8bff9446514a40f526009c38a1c26687e929b76a32d2234955edf297e`。 |
| 本机直接 | ELF 与版本 | 双 ELF 均为 ELF64 AArch64，`PT_INTERP`、`DT_NEEDED`、动态节和符号版本依赖各 0。两份 `--version-json` 均报告 ABI 1、contract 2。按 116 个输入重算得到 build ID `44130f10d32a8ffff39e270f835d10da8ec128309d54ccb8ccc05d60c82d29ad`，与两份响应一致。`src/engine/CMakeLists.txt:103`、`src/engine/CMakeLists.txt:116` |
| 本机直接 | 逐目标原始嵌入字节 | `prologue` 为 `(1,1)`，`prologue_local_graphs` 为 `(1,0)`。按契约、成本目录顺序合计 **`(1,1,1,0)`**。`sglang_contract.json` 为 14,585 B，SHA-256 `9cf2cd05396f2e3fc82e6d9f9807cae4a46a4d5b71526ce5c8a861dfbe1462da`。`cost_families.json` 为 521 B，SHA-256 `671453e4faad5240c268606666fd61295527c3386cf5cf0165b8c94900298199`。 |
| 本机直接 | 退役命令 | `supplement-template`、`template-evidence`、`join-observation` 在 `prologue` 上均以退出码 1 返回 `unknown command`。三者在 `prologue_local_graphs` 上也均以退出码 1 拒绝，诊断为该工具的用法。`src/engine/tests/stage2.py:1105`、`src/engine/tools/local_graphs.cpp:105` |
| 本机直接 | 编译、链接与测试注册 | 55/55 C++ TU 均带五个告警选项及 `-Werror`，`service_model.cpp` 带 `-ffp-contract=off`。Ninja 规则中 OpenSSL 引用为 0，两套 Stage 2 consumer 的链接规则均无 `prologue_core`。include trace 覆盖 25 头、27 TU，禁用 include 与告警均为 0。CTest 精确注册 `stage1_codec_digest`、`stage1_graph_trace`、`stage1_native_runner`、`stage2_template_closure`、`stage2_sglang_contract`。`build/clean-stage2/build.ninja:1120`、`build/clean-stage2/build.ninja:1153`、`build/clean-stage2/src/engine/CTestTestfile.cmake:7` |
| 本机直接 | 基线与变更范围 | HEAD 为 `f201084f3a7b192400c4d9ccda715006491735f3`，SGLang gitlink 与干净子模块均为 `4e155ecc31af486c2878af4943a41c8378f69525`。对照 v4，只有两份生产 C++ 文件、`stage2_templates.cpp` 和收据变更。其余 83 段已跟踪补丁和 19 个未跟踪文件摘要一致。`git diff --check`、Ruff 均通过，`src`、`example` 下 Python 缓存路径为 0。 |
| v5 收据 | 无网重编与墙钟 | Release 重编 68 步、149.822 s，零告警。独立 C++ 测试累计 0.021 s，CTest 5/5、外部墙钟 1.929 s，安装版 `self-check` 2.464 s。openEuler Stage 1、Stage 2 smoke 分别为 1.471 s、4.559 s。`docs/multi-agent-worflow-20261130/stages/stage-02/build-receipt.md:19`、`docs/multi-agent-worflow-20261130/stages/stage-02/build-receipt.md:23`、`docs/multi-agent-worflow-20261130/stages/stage-02/build-receipt.md:30` |
| v5 收据 | UID 65534 与跨环境一致性 | 增量构建 16.328 s。注入链接故障在 0.064 s 内退出，双 ELF 哈希和 inode 保持一致。恢复耗时 0.482 s，双 ELF 重新发布为 `0555`。Release 容器、UID 65534 与 openEuler 副本逐字节一致。`docs/multi-agent-worflow-20261130/stages/stage-02/build-receipt.md:15`、`docs/multi-agent-worflow-20261130/stages/stage-02/build-receipt.md:29` |

## 三、逐项销号矩阵

| 项目 | 裁决 | 源码与测试断言 |
|---|---|---|
| `U4-MF-01` | **销号** | 根候选先完成固定子调用选择和映射展开，再校验 copy 几何。映射成员在递归通过子守卫后校验。仅 `/copy/operand_bytes` 的 `overflow` 按候选记录，同族及跨族继续选择。合并后先判真实歧义，最终无合法帧时才返回所记录的溢出。回归断言 A+B 整库可读，`width=4` 选 A、`width=2^60` 选 B，并覆盖同族回退、跨族回退、映射后代守卫与单候选原诊断。`src/engine/core/templates/selection.cpp:236`、`src/engine/core/templates/selection.cpp:355`、`src/engine/core/templates/selection.cpp:469`、`src/engine/core/templates/selection.cpp:495`、`src/engine/core/templates/selection.cpp:531`、`src/engine/core/templates/selection.cpp:585`、`src/engine/tests/stage2_templates.cpp:541`、`src/engine/tests/stage2_templates.cpp:574` |
| `U4-MF-02` | **销号** | 首位和后续位掩码过滤可判定位置，跳过索引 0 时允许后续位分支成为首个发射成员。实际展开保留原输入索引。闭包最多保留 `2|B|` 个前沿并比较完整可达关系，符合三项硬护栏。断言覆盖 `A B*` 在 `K=1/2/3` 的读库、选择与实例化，可达反边为 `cycle`，未证的索引相关抽象环为 `unproven_template`。`src/engine/core/templates/interface.cpp:261`、`src/engine/core/templates/interface.cpp:334`、`src/engine/core/templates/interface.cpp:340`、`src/engine/core/templates/interface.cpp:352`、`src/engine/core/templates/member_map.cpp:127`、`src/engine/tests/stage2_templates.cpp:480`、`src/engine/tests/stage2_templates.cpp:501` |
| `U4-MF-03` | **销号** | `!body.empty_members_no_effects` 将普通 map 的 `K=0` 裸根图纳入共享因果比较。测试断言空、非空因果分歧时返回 `unproven_template`，一致时通过。显式 `empty_members_no_effects=true` 的专用空接口仍独立计算并生成接口标识。`src/engine/core/templates/interface.cpp:249`、`src/engine/core/templates/interface.cpp:339`、`src/engine/core/templates/interface.cpp:377`、`src/engine/core/templates/identity.cpp:219`、`src/engine/tests/stage2_templates.cpp:503` |
| `U4-SI-01` | 递延 | ⑤ 已关闭，内部串行全序链表达归 Stage 2.5(b)。`docs/multi-agent-worflow-20261130/stages/stage-02/rulings-r4.md:9` |
| `U4-SI-02` | Leave Alone | 会话与归档发布统一归 Stage 6。`docs/multi-agent-worflow-20261130/stages/stage-02/rulings-r4.md:10` |
| `U4-SI-03` | Leave Alone | packing 共同见证诊断归 Stage 2.5(b)。`docs/multi-agent-worflow-20261130/stages/stage-02/rulings-r4.md:11` |
| `⑩ R3-ASTRA-06` | 递延 | 等价子族记忆化归 Stage 2.5(b)。`docs/multi-agent-worflow-20261130/stages/stage-02/rulings-r3.md:15` |
| `⑫ J-LA-01` | 结转 | Stage 1 `SI-R4-01/02` 归 Stage 6，常驻握手归 Stage 3。固定 gitlink 和 521 B 冻结目录均经本机复核。`docs/multi-agent-worflow-20261130/stages/stage-02/rulings-r3.md:15`、`docs/multi-agent-worflow-20261130/stages/stage-02/build-receipt.md:48` |

## 四、新发现、残余事项与封板声明

本轮无新增发现。两份生产 C++ 文件合计 `+67/-38`，净增 29 行，变更范围符合终裁。三项回归均由 C++ consumer 入口调用。五项历史事项按矩阵递延或结转，当前封板门槛已满足。`src/engine/tests/stage2_templates.cpp:959`、`docs/multi-agent-worflow-20261130/stages/stage-02/build-receipt.md:54`

本轮复审严格遵循只读要求，未修改仓库源码，设备耗用为 **0 NPU 卡秒**；三项回归以源码与断言逐行核验，容器构建、测试执行及墙钟沿用 v5 构建收据。
