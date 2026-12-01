# Stage 1 权威终裁与阶段封板书 · `verdict.md`

- **签发者**：`coordinator`（`gemini-4-carbon-high`）
- **封板时间**：`2026-12-01T14:15:00+08:00`
- **基线提交**：`refactor/clean-architecture` @ `f296662384c4bc4ca3b12bb28bf26311c29310a2`
- **终裁结论**：**准予封板（APPROVED & SEALED — 采纳 `review-debate-r4.md` 选项 1 多数推荐） · 门控评级 `A-` · `Must Fix = 0`（结转 2 项非阻塞 `Should Improve`） · 硬件消耗 `0 卡秒`**

---

## 一、全链路对抗收敛轨迹

1. **Step 2（双核盲规与交叉质询，`#46–#50`）**：
   - `planner-gemini` 与 `planner-codex`（`gpt-6.2-sol xhigh`）独立产出规划并完成交叉挑刺（`critique-by-gemini.md` C-01..C-07、`critique-by-codex.md` F01..F19），由 `coordinator` 仲裁签发 `stages/stage-01/spec.md`（在动代码前即拦截 `ServingAction` `nlohmann` 污染、临时 `expected::operator->` 悬垂借用、`Expression` 双轨风险、`sampling.py:68` 与 `production.py:95` 崩溃点）。
2. **Step 3 → Step 4R-3（隔离构建与四轮实机穿透复审，`#51–#85`）**：
   - `builder-codex`（`gpt-6.2-sol xhigh`）完成全仓 150+ 文件同批切换与双 `-static` AArch64 Release ELF 构建；
   - 三方审查庭（`reviewer-gemini-a`、`reviewer-gemini-b`、`reviewer-codex`）在真实容器与 openEuler 22.03 宿主机裸机上连续构造反例实测，驱动必修项按 **`9 -> 4 -> 2 -> 0`** 严格单调收敛：
     - **R1 (`rulings-r1.md`)**：闭环 C++ `quoted()` 控制字符小写 `\u00xx` 对齐、两趟无损粗化与完整 span 铁律、`GraphContents`/`ActionBoundaries` `repeat_count` 比较、全链 `int64` `overflow` 保真、封闭 schema 拒绝 `parts`/`parts_ns` 与未引用坏计数、`DigestDomain::manifest` `"kind"` 校验、逐头净室 `-fsyntax-only -H` 审计与 UID `65534` 增量重链保护；
     - **R2 (`rulings-r2.md`)**：闭环双端移除无 `work_point` Host 跨 span 重复豁免、`SourceEvidence` 内部保护接缝拦截、`canonical_utf8` `work_point` 比较、显式外部 `scope`/`resource` ID 映射、嵌套候选动作最近外层 `owner_action_slot` 归属与 `WNOWAIT` 组长占位；
     - **R3 (`rulings-r3.md`)**：闭环 Python `GraphContents.paths()` 单真源局部语义排序、C++ `action_layout()` 规范 `state_slots` + 配对 `state.access` 排序锚点、`OwnedContainers.stop()` 瞬态重试与持续失败外显（保留外层 `finally` 防孤儿）及宽限循环二次中断保底回收。
3. **终局分歧裁定（`review-debate-r4.md` §三、§四）**：
   - **全部 Stage 1 C++ 核心交付、`rulings-r3.md` 条款与便携双静态 ELF 获 3/3 全票闭环**。
   - 针对 `SI-R4-01`（Python `verification/core/graph_contents.py` 中两同级无端口全同构子作用域仅凭父悬空 `tensor.writer`/`allocation` 入向指针区分的合成高阶同构角例：2/3 多数评 `Should Improve`，保留 `reviewer-codex` 1/3 `Must Fix` 异议）：`coordinator` 依据《项目深度质量审查契约》反过拟合准则与阶段职责边界，**正式采纳选项 1（2/3 多数推荐）**——真实观测图中写/分配张量的子作用域必持有共享 `storage` 端口并已由 `aliases["storage"]` 区分，且 `verification/` 整体归属 Stage 6 净室重构；将该项与 3/3 一致非阻塞的 `SI-R4-02`（`native.py` 外部提前 reap 触发 `ECHILD` 后排空后代超时上限）正式登记入 Stage 6 收口台账，即刻封板 Stage 1。

---

## 二、封板硬性门控实证摘要

- **净室隔离与编译**：`prologue-modeling:ubuntu24.04`（`--runtime runc --network none`）51/51 C++ TU 开启五项严格告警 **0 警告 0 错误**；`contracts/` 与 `graph/` 全部 14 个自研公开头逐头 `-fsyntax-only -H` **0 `<nlohmann/`**；`OpenSSL::Crypto` 彻底清零；删除旧 `json_io.{hpp,cpp}` 与 `context_values.hpp`。
- **便携双 `-static` AArch64 ELF 与 openEuler 22.03 裸机实测**：
  - `prologue`（`5,954,704 B`，SHA-256 `ae784b338a0bdf23695c1a4506f8ce47b62c28b394ef7df353e17e94eeefbc11`）
  - `prologue_local_graphs`（`5,516,984 B`，SHA-256 `80585a9954f03f8ae1c4f281ab912c56c6e1de967493776de91b3d401a44b213`）
  - `readelf -h -l -d -V` 确认 `0 PT_INTERP / 0 DT_NEEDED / 无动态段`；宿主机裸机 `--version-json`、`project`、`action-layouts`、`link-templates`、`local_graphs actions|expand`、CPU `AF_UNIX serve` 与 `serve-batch` 全绿。
- **确定性自检与代码卫生**：`ctest --show-only=json-v1` 精确注册 3 套必测用例；`ctest --parallel 3` **1.728–1.796 s**（`< 2.0 s`），`prologue-cli self-check` **2.273–2.334 s**（`< 5.0 s`）；`/root/.local/bin/ruff check --no-cache src example` 全绿，111 模块无环且零 Torch/设备 SDK 顶层导入，`git diff --check` 通过，源码树零 `.pyc` / `__pycache__`。

---

## 三、结转台账（Carry-Forward to Stage 6）与下一阶段授权

- **登记至 Stage 6 收口台账**：
  1. `SI-R4-01`：Stage 6 净室化 `verification/` 时，在 `graph_contents.py` 将入向 `tensor.writer`/`allocation` 引用角色并入同级子作用域排序键；
  2. `SI-R4-02`：Stage 6 收口 `host/runtime/native.py` 时，为外部提前 reap 触发 `ECHILD` 后的后代排空补充单调截止上限。
- **阶段封板与推进**：在 `refactor/clean-architecture` 执行 Stage 1 本地 `git commit`（零 `git push`），立即签发 `stages/stage-02/mandate.md` 启动 **Stage 2：五层参数化模板引擎（`templates/`）、`src/shared/sglang_contract.json` 单一真源与无黑魔法 SGLang 结构降维层（`adapters/sglang/` + `sglang/{abi,shared}/`）全量重构与旧嫁接旁路整链裁撤**。
