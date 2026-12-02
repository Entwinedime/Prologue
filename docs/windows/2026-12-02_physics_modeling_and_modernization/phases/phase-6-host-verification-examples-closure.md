# Phase 6：宿主编排、验证层与示例全收口闭包

**代码闭包（Closure E）**：`src/python/prologue/host/`（除 Phase 2 已完成的 `host/performance/`：`cli/`、`workflow/`、`libraries/`、`acquisition/`、`runtime/`、`registry.py`）+ `src/python/prologue/verification/` + `src/python/prologue/{__init__.py,__main__.py}` + `example/` + 同步 `docker/` 与静态设计文档（全闭包 105 个文件 / 约 19,777 行；本阶段完成后达成 **全仓 100% 源码（341/341 文件）完整梳理完毕**）

---

## 一、问题背景与为什么走这一步

本闭包覆盖 Prologue 整个上层宿主编排、双库存储、采集工作流、验证体系与公开示例，也是全仓**历史包袱最重、减法瘦身红利最大**的最后一块拼图：

1. **验证层体量极度臃肿且存在旧轨双轨**：`verification/` 一个包就高达 56 个文件 / 1.34 万行（占全仓 Python 近三分之一），其中大量代码服务于历史重型固定图验证轨道（拿无插桩成本硬比带重插桩的固定图真值，不仅耗时巨大且口径天然失真），并堆砌了密集的跨模块重复校验与超长解析函数；
2. **宿主层存在隐式动态路由、纯逻辑与运维混写、自写自查防御**：`host/registry.py` 为单一框架/单一平台做动态包发现；`host/libraries/store.py` 连自己刚写的临时文件都要逐字符校验；`host/workflow/` 与 `host/acquisition/` 把纯数据计算、文件锁和 Docker 调用揉在一起；
3. **低开销批量补采工作流尚未最终收口**：Phase 4 在引擎侧提供了 `--collect-gaps` 轻量全缺口扫描，Phase 2/5 提供了三档共享硬件库与微探针原语，需要在本阶段的 `host/acquisition/` 与 `host/workflow/` 中连成“一次扫描全缺口 → 按三档共享域与最小物理锚点归并 → 成批补齐发布”的完整闭环；
4. **静态设计与示例同步收口**：需要清理过时的公开示例脚本与与最新 `AGENTS.md` / Python 3.11 基线冲突的静态设计文档。

完成本闭包后，**全仓从最底层的 C++ 探针到最外层的 CLI、验证和示例，100% 全部完成现代化、瘦身与彻底去防御**，以最轻快干净的状态迎接 Phase 7 大范围实证。

---

## 二、核心架构与双重改造逻辑

### 1. 验证体系大瘦身：聚焦“结构 + 端到端无插桩盲测”双主线
- **果断清理历史旧轨与冗余**：明确正式验证围绕**结构保真度（`structure`）+ 端到端无插桩盲测（`autonomous`）**两条主线展开，彻底审计 `verification/fixed/`（2.4k 行）、`verification/core/`（7.3k 行）与 `verification/structure/`（2.6k 行）：
  - 已被替代的旧固定图强制轨道、重复状态机、过时协议适配和冗余核验脚本整链删除（仅在确实有排障需要时保留极薄的按需诊断能力，绝不维护平行验证巨兽）；
  - 消除验证层内部对同仓产物层层重查的防御疤痕，按深模块原则合并碎切文件。

### 2. 宿主编排、双库存储与批量低开销补采闭环（`host/`）
- **打通全链路批量补采与三档共享库管理**：
  - 在 `host/acquisition/` 与 `host/workflow/` 对接 Phase 4 引擎 `--collect-gaps` 能力，实现一次预测扫描汇总全部缺口、按“全硬件共享 / 同拓扑共享 / 本模型独享”三档自动分流，优先复用共享硬件原语库，剩余缺口按最小物理锚点成批调度补齐，彻底告别遇一缺一的串行启停；
  - 顺手修清零存储配额（`storage_bytes == 0`）等编排边界缺陷。
- **拆除 `host/registry.py` 动态插件发现**：与 Phase 5 的 `bindings.py` 呼应，去掉针对单一框架/单一平台的 `iter_modules` 动态发现与隐式上下文装配，改用清晰显式的装配入口。
- **纯内核与薄外壳彻底分离**：把 `host/workflow/`、`host/acquisition/` 与 `host/libraries/` 中的纯算法逻辑（需求归并、锚点规划、发布状态演算、指标汇总）与薄运维外壳（CLI 参数边界、文件锁、原子目录切换、Docker 容器拉起）清晰剥离。
- **保留真正必要的原子性安全，删掉内部猜忌防御**：保留双库发布所需的原子切换、文件锁与用户输入 CLI 校验；删掉 `store.py` 自写自查 `.pending.json` 这类同仓内部猜忌代码。

### 3. 公开示例精简与全仓静态文档最终对齐
- **精简 `example/`**：清理过时硬编码与废弃调用路径，使其简洁直观地展示最新预测、批量补采与多配置探索工作流，全部满足 Python 3.11 基线与 `ruff` 检查。
- **全仓收口一致性检查**：核对 `docker/` 打包清单及 `docs/design/` 静态设计文档（特别是清除 `engineering_constraints.md` 等文件中过时的 Python 3.10 基线、旧固定图强门禁与旧性能层查表描述），确保代码、镜像、示例与静态文档成为唯一一致的事实源。

---

## 三、关键风险、误区与应对思路

- **风险 1：删除 `verification/fixed/` 或精简 `verification/core/` 时误删 `structure` / `autonomous` 仍在共用的基础组件**
  - *应对*：先完整绘制 `structure` 与 `autonomous` 两条正式验证主线的真实依赖图，只把共用核心下沉到极简清晰模块，其余无主旧轨连同其 CLI/文档/示例一并彻底删净，不留半死不活的孤岛代码。
- **风险 2：精简 `host/libraries/` 时伤及双库原子发布与并发读隔离**
  - *应对*：双库发布时的原子指针切换、并发读者不变性与单写者文件锁属于真实持久化安全边界，必须完整保留；清理的仅是内部重复格式盘查与冗余包装。
- **风险 3：大范围清理最后一块闭包时产生局部漏网文件**
  - *应对*：本阶段完成后对全仓 `src/` 与 `example/` 做一次全量收口盘点，确认从 Phase 2 到 Phase 6 全部文件无一遗漏地通过了现代化、去冗余与去防御审视。

---

## 四、期望达成的逻辑效果与阶段交接

- **期望达成的逻辑效果**：
  - **全仓 100% 源码完整梳理收官**：`verification/` 体积与复杂度实现跨越式大幅瘦身，`host/` 与 `example/` 清晰平直、类型完备、纯内核与薄外壳分明，全仓兄弟猜忌式防御与单实现过度动态化彻底清零；
  - 批量缺口补采与三档共享库工作流端到端闭环，新配置接入与长流补库操作简洁、开销显著下降；
  - 全仓 `ruff`（`py311`）、C++23 编译、ASan/UBSan、双镜像打包与 Phase 1 真实长流标尺对照全部干净通过。
- **交接给 Phase 7**：
  - 交付一座“架构解耦、物理泛化、探针轻量、全仓 100% 现代化瘦身完毕”的全新 Prologue 系统；
  - Phase 7 在最健康稳定的系统底座上放手开展大范围真实实验实证。

---

## 五、施行前探索

起草 `phase6/plan.md` 前，逐块核查本闭包 105 个文件的真实调用关系：

- **验证层大瘦身摸底（56 文件 / 13,409 行）**：
  - [verification/fixed/](../../../../src/python/prologue/verification/fixed)（8 文件 / 2,417 行，含 `fixed_context.py` 666L、`fixed_reference.py` 576L）——核对全部外部调用方，确定整链删减或极简诊断收敛边界；
  - [verification/core/](../../../../src/python/prologue/verification/core)（25 文件 / 7,325 行，含 `cpu_protocol.py` 624L、`source.py` 615L、`pd_payload.py` 122L `inspect()` 等）——识别只为 `fixed` 服务的代码与过度碎切模块；
  - [verification/structure/](../../../../src/python/prologue/verification/structure)（15 文件 / 2,643 行）与 [verification/autonomous/](../../../../src/python/prologue/verification/autonomous)（5 文件 / 528 行）——保留核心语义、清理裸 dict 与重复校验。
- **宿主层与示例摸底（49 文件 / 6,368 行）**：
  - [host/registry.py](../../../../src/python/prologue/host/registry.py)（140 行动态发现）、[host/libraries/store.py](../../../../src/python/prologue/host/libraries/store.py)（`.pending.json` 自查与发布接口）、[host/acquisition/](../../../../src/python/prologue/host/acquisition)（11 文件 / 1,898 行，重点对接 `--collect-gaps` 与三档共享库）、[host/workflow/](../../../../src/python/prologue/host/workflow)（7 文件 / 763 行）、[host/cli/](../../../../src/python/prologue/host/cli)（9 文件 / 540 行）、[host/runtime/](../../../../src/python/prologue/host/runtime)（4 文件 / 339 行）；
  - [example/](../../../../example)（8 文件 / 1,947 行）以及 `docs/design/` 中需要同步更新的静态文档清单。
