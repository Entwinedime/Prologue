# Phase 9：全仓库串行独立代码质量优化（≥3 轮，Phase 5–8 收尾总结）

**定位**：在 Phase 5–8 逐闭包重建全部收官之后、正式进入 Phase 10 大范围实验验证之前，对**完整仓库**（`src/` + `example/` + `CMakeLists.txt` + `docker/` + `docs/design/`）开展**至少 3 轮串行、相互独立的全局代码质量优化**，作为 Phase 5–8 重塑工程的最终收尾总结与全局提纯。

---

## 一、为什么在 Phase 8 之后独立设 ≥3 轮全局优化

逐闭包推进（Phase 5 → 6 → 7A → 7B → 8）虽然保证了每一步聚焦可控，但也天然存在三类只有站在“全仓已完成”全局视角下才能彻底看清的问题：

1. **跨闭包接缝与全局一致性残留**：Phase 5–8 为避免互相越界而保留的过渡接口、跨层命名风格差异、重复工具函数、跨语言契约边角冗余，只有在全部闭包落定后才能一次性彻底对齐与化简；
2. **多轮复审后的残余噪音与隐性冗余**：各 Phase 独立瘦身后，仍会残留局部未删净的支线、低价值防御校验、过长函数、不够优雅的控制流或不够舒展的空行排版，需要站在全仓尺度反复“过筛子”；
3. **单轮无法穷尽深层提纯**：第 1 轮往往扫清最显眼的跨闭包冗余与全局接口毛刺；第 2 轮在更干净的底座上才看得见更深层的结构合并与抽象简化；第 3 轮完成全仓现代 C++23 / Python 3.11 风格、命名、空行呼吸感与零死代码终审（若第 3 轮仍发现实质全局质量项，可继续第 4 轮直至收敛）。

---

## 二、执行协议与模型分工（严格串行 ≥3 轮）

- **串行独立轮次**：至少执行 **Iter 1 → Iter 2 → Iter 3**（共 `K >= 3` 轮）；**每一轮都在上一轮 `PASS` 并 `commit + push` 后的最新完整代码库上重新独立起盘**，严禁提前把 3 轮打包成 1 份计划。
- **Agent 配置**（与主流程一致，**仅 Impl 换用 `gemini-4-carbon-high`**）：
  - **Plan**：双独立并行 `gemini-4-neon-xhigh`（`p9-k-plan-a` || `p9-k-plan-b`）各自通盘审视全仓并撰写 `phase9/iter-k/plan.{a,b}.md` → 第三独立 `gemini-4-neon-xhigh`（`p9-k-plan-merge`）仲裁合入 `phase9/iter-k/plan.md` 并删除临时草稿；
  - **Impl**：原生 **`gemini-4-carbon-high`**（`p9-k-impl-rN`，**不使用 GPT**）严格按定稿 `phase9/iter-k/plan.md` 与四层宪法实施并运行全仓验证；
  - **Review**：双独立并行 `gemini-4-neon-xhigh`（`p9-k-rev-a-rN` || `p9-k-rev-b-rN`）按四层宪法独立审查并输出 `phase9/iter-k/reviews/review-rN.{a,b}.md` → 第三独立 `gemini-4-neon-xhigh`（`p9-k-rev-merge-rN`）仲裁定稿 `phase9/iter-k/reviews/review-rN.md` 并删除临时草稿；
  - **Closure**：每轮 `PASS` 后由 `coordinator` 显式 `git commit` + `git push`，随即启动下一轮 `iter-(k+1)`；≥3 轮全部 `PASS` 且收敛后，在 `phase9/summary.md` 汇总 Phase 5–9 全仓瘦身与代码质量收尾总账。

---

## 三、每轮四层优化重心（不加新功能，只做全局提纯）

1. **第一层（全局架构与跨层边界）**：核查全仓 `src/shared` ↔ `src/engine` ↔ `src/probes` ↔ `src/python` ↔ `example` ↔ `docker` ↔ `docs/design` 的端到端主线与三镜像物理隔离，彻底消除跨闭包过渡缝与概念割裂；
2. **第二层（全局功能/接口/死代码终审）**：站在全仓视角二次检索全仓库零调用符号、孤立辅助模块、重复小工具与低必要度接口/参数，零历史兼容一律清零；
3. **第三层（底线精简与去防御终审）**：逐目录复查残余冗余 `throw`/`raise`/`isinstance`、多余样板与过度防御，严守真实外部边界底线；
4. **第四层（现代设计感、统一审美、空行可读性与 `tests/` 统一收口）**：
   - 统一全仓 C++23 / Python 3.11 惯用法、类型精度、命名克制度与段落空行呼吸感；严禁为凑指标破坏可读性或引入回归；
   - **全仓测试统一迁出 `src/` 并高质量重写收口**：将此前散落在 `src/engine/core/*/tests.cpp`、`src/probes/ascend/tests/` 与 `src/python/prologue/verification/tests*.py` 的全部长期测试统一迁入仓库根目录 `tests/{engine,probes,python}/`（让 `src/` 100% 回归纯净生产源码），删除一次性阶段测试与冗余防御负例桩，剩余正式测试按同等四层工程代码质量标准维护并统一接入根 `CMakeLists.txt` (`ctest`)、`clang-format` 与 `ruff`。

---

## 四、验收与交接

- 每轮均须通过全仓隔离容器回归（GCC 13.3 Release/ASan+UBSan/TSan、GCC 11.4 探针、33/33 核心头零 JSON、`clang-format`、`ruff py311`、Python 3.11/3.12 三镜像导入隔离、全量 C++/Python 单测与核心离线主线回归）；
- 收尾产出 [phase9/summary.md](../phase9/summary.md)（对比 `4bd4bca`、`54b2658` 与 Phase 9 终态的全仓文件数、行数、防御检查、外部依赖与质量跃迁总账），移交 **Phase 10（大范围实验验证与跨配置实证）**。
