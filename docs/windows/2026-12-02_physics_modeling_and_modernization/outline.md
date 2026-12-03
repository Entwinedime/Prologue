# 物理性能层重构、Host 粗化、全仓闭包现代化与大范围实证 — 窗口纲领（Outline）

**开始日期**　2026-12-02（起点基线：`4bd4bca`；2026-12-03 完成 Phase 1–4 后于 `54b2658` 按四层审查宪法重划后续全 `src/` 闭包；多 Agent 协作规程见 [swarm-workflow.md](swarm-workflow.md)）

---

## 一、双主线战略与四层评判宪法

与现有主流 LLM 推理模拟器（人工重写简化调度器 + 静态迭代公式）相比，Prologue 的核心护城河在于**无卡运行原生推理框架控制面（SGLang）+ 自动投影因果执行图 + 时间线动态闭环驱动**。本窗口围绕两大并重主线推进：

1. **第一重点（能力与泛化突破）**：构建彻底解耦的 18 原语三档物理性能层、因果保真 Host 异步突发粗化、低畸变轻量探针、框架观察层原生原语直出与宿主批量三档补采，最终在大范围真实长流与跨配置实证中检验系统价值。
2. **第二重点（全仓 `src/` 深度精简与现代重塑）**：严格遵循 [swarm-workflow.md](swarm-workflow.md) §4 **四层宪法**——① 顶层架构与物理/业务主线正确性；② 高门槛功能/支线/接口删减（坚决不要任何历史兼容性）；③ 底层代码精简度与清除防御噪音（彻底告别“网络安全审计式”找畸形反例与兄弟猜忌校验）；④ 现代 C++23 / Python 3.11 设计美感与充足段落空行可读性。

---

## 二、十阶段宏观路线与全仓 100% 闭包矩阵

- **Phase 1–4（已完成 PASS，基线 `54b2658`）**：完成 910B 物理摸底、性能层与 Host 粗化核心能力落地、探针硬化与 C++ 核心零 JSON 框架搭建；
- **Phase 5–8（2026-12-03 按四层宪法重建，覆盖完整 `src/` + `example/` + `docker/` + `docs/design/`）**：先清最上层历史验证与示例旧轨（Phase 5），再做 C++ 全量去防御瘦身与 18 原语接缝准备（Phase 6），接着分 `7A`/`7B` 两块清爽粒度重塑 Python 底座/平台与 SGLang（打通 18 原语直出），最后收口 Host 编排与 `--collect-gaps` 批量三档补采（Phase 8）；
- **Phase 9（全仓库串行 ≥3 轮独立代码质量优化，Phase 5–8 收尾总结）**：在全仓逐闭包重建完成后，串行开展至少 3 轮独立全仓库质量提纯（Plan / Review 维持双独立 `gemini-4-neon-xhigh` + 仲裁，**Impl 改用 `gemini-4-carbon-high`**，每轮独立起盘、`PASS` 后 `commit + push`）；
- **Phase 10（大范围实证收官，位于停止屏障之后）**。

| Phase | 独立宏观指导 | 执行子目录 | 负责的逻辑代码闭包 | 核心产出 |
| :--- | :--- | :--- | :--- | :--- |
| **Phase 1** | [Ascend 910B 物理规律摸底](phases/phase-1-ascend-physics-probing.md) | `phase1/` | *探索阶段（不改主仓闭包）* | 实测 910B 物理曲线、冷/热 L2 差异、共享边界与 24/24 无插桩长流标尺（已完成） |
| **Phase 2** | [解耦式物理性能层闭包](phases/phase-2-performance-layer-closure.md) | `phase2/` | **Closure A**：`src/shared/` + `core/performance/` + `host/performance/` | 18 原语事实源、三档共享域、纯标准库 NNLS/CV 拟合与 0 ns 跨语言对齐（已完成） |
| **Phase 3** | [图粗化、探针与硬件平台底层闭包](phases/phase-3-graph-probes-platform-closure.md) | `phase3/` | **Closure B**：`core/graph/` + `src/probes/` + `platforms/` + `runtimes/` | 因果保真两级 Host 粗化、探针并发硬化与 `--performance-timing` 轻采集（已完成） |
| **Phase 4** | [C++23 仿真引擎全核心收口闭包](phases/phase-4-cpp-engine-core-closure.md) | `phase4/` | **Closure C**：`core/{contracts,templates,serving}/` + `adapters/` + `tools/` + CMake | 74/74 零 JSON 核心、`yyjson` 热路径直解、`std::expected` 与 `--collect-gaps`（已完成） |
| **Phase 5** | [验证层与示例清场重建](phases/phase-5-verification-examples-rebuild.md) | `phase5/` | `verification/` + `example/` + `host/cli/commands/verify.py` | 整删 `fixed/`、自审模块、`scipy`/`sympy` LP 与过时示例；收敛为极简 `structure` + `autonomous` 双主线 |
| **Phase 6** | [C++ 引擎与探针全量瘦身提纯](phases/phase-6-cpp-engine-probes-diet.md) | `phase6/` | `src/engine/` + `src/probes/` + `src/shared/` + 根 `CMakeLists.txt` | 删零调用/旧轨 CLI 与探针钩子、移除 `OpenSSL`、大砍冗余 `throw` 与 `*_io` 样板、补空行并开放 18 原语接缝 |
| **Phase 7A** | [Python 底座、平台与 SGLang 控制面重建](phases/phase-7a-python-core-platform-control-rebuild.md) | `phase7a/` | `common/` + `workers/` + `integrations/{bindings,platforms,runtimes}` + `sglang/{abi,shared,control}` + `control` Dockerfile | 拆全部单实现动态路由；删 `ascend/reference/` 与 `--service-reference`；压平控制面与清除兄弟防御 |
| **Phase 7B** | [SGLang 观察层 18 原语与采集配方重建](phases/phase-7b-sglang-observation-acquisition-rebuild.md) | `phase7b/` | `sglang/{observation,acquisition}` + `sglang` Dockerfile | **打通 18 原语原生直出**；删旧 attention/embedding/copy 配方与碎目录；**保留并精简 `--local-shards` 单卡模拟能力** |
| **Phase 8** | [宿主编排、批量补采与静态文档收口](phases/phase-8-host-orchestration-docs-closure.md) | `phase8/` | `host/`（全量含 `host/performance/` 润色）+ `prologue/__main__` + `docs/design/` | 贯通 `--collect-gaps` 三档批量补采；删 `host/registry.py`、`local_core` 与双库自查；同步静态设计文档 |
| **Phase 9** | [全仓库串行代码质量优化（≥3 轮）](phases/phase-9-repo-quality-polish.md) | `phase9/` | *全仓库全局收尾总结（`src/` + `example/` + `docker/` + `docs/design/`）* | 至少 3 轮串行独立全仓四层提纯（Impl 改用 `gemini-4-carbon-high`），清跨闭包毛刺并产出 Phase 5–9 质量总账 |
| **Phase 10** | [大范围实验验证与跨配置实证](phases/phase-10-large-scale-validation.md) | `phase10/` | *全系统实证收官（停止屏障之后）* | 真实生产长流、多维参数外推扫描、跨模型/跨拓扑选型排序与全维度瘦身总账 |

---

## 三、明确取舍与科学纪律

1. **明确搁置“模板泛化性”**：跨未见控制流分支的模板抽象属长期研究课题，本窗口不手写逆向调度特例。
2. **彻底零历史兼容**：不做对外版本升级，不为迁就旧格式、旧匿名样本、旧固定图轨道或人工畸形负例保留双轨胶水与冗余防御。
3. **拒绝局部补丁与盲测污染**：严禁手调倍率、残差补偿表或看留出残差回调模型；端到端盲测先离线封存无卡纯预测、再对照独立无插桩真机参考。
4. **独立按现状规划**：每个 Phase 启动前由规划 Agent 独立审视最新源码制定 `plan.md`，确保每步决策基于实时代码事实而非过时假设。
