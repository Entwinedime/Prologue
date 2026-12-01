# Stage 0 权威命题：全仓逐模块去留盘点与全局目标架构总契约锁死

## 一、本阶段使命（`0 卡秒` · 纯架构设计与契约锁死，不修改 `src/` 代码）

在动第一行重构代码前，对 `refactor/clean-architecture` 分支（干净基线 `4bd4bca`）上的全仓 **100% 子系统**（`src/engine/`、`src/probes/`、`src/shared/`、`src/python/`、`docker/`、`example/`、`docs/design/`）执行一次彻底的第一性原理盘点与顶层目标架构设计，最终收敛产出全局唯一权威蓝图 `docs/multi-agent-worflow-20261130/global-blueprint.md`（并经三方对抗审查通过后封板）。

> **重要背景注意**：当前基线 `4bd4bca` 是 Stage 2 提交态；此前旧窗口未提交的探索与全景病灶剖析位于本地文件 `docs/windows/2026-11-29_performance_and_cost_optimization/overview-2026-11-30-2110.md`（如需对照历史尝试细节，也可只读查阅 `archive/pre-clean-refactor` 分支，但严禁把历史补丁原样搬回）。

---

## 二、规划与对抗辩论必须回答的六大核心问题

双核规划组（`planner-gemini` × `planner-codex`）在独立盲规（Round 1）与交叉质询（Round 2）中，必须具体、精确、无死角地给出以下六部分设计：

1. **全仓逐目录/逐模块去留与重构裁决表**
   - 覆盖 `src/engine/core/{contracts,graph,templates,serving,performance}`、`src/engine/{adapters,tools}`、`src/probes/{ascend,pytorch}`、`src/shared/`、`src/python/prologue/{common,host,workers,verification,integrations}`、`docker/`、`example/`、`docs/design/` 全部目录；
   - 对每个子模块明确判定：**`Keep & Purify`（保留并提纯）**、**`Merge & Rewrite`（合并重写）** 或 **`Delete`（彻底裁撤）**，并给出最小性/最优性理由（严禁以“原本能跑”豁免结构层、模板层或控制层）。

2. **统一基础契约与原子粗图/二次粗化公理（对应后续 Stage 1）**
   - 如何统一 C++ JSON 读写与类型安全边界，彻底消除 `nlohmann::json` 红黑树比较键与隐式位置多态数组编码；
   - 如何在保持 `GraphWork` **100% 原子纯净**（绝不引入 `parts` 切片数组或双模态开关）的前提下，设计数学上严格满足**扫描顺序对称性与单调性**的多级异步提交管线（`Control Thread -> Driver Queue Thread -> Device Stream`）双边因果三明治粗化公理，并消除对输入数组顺序/事件整数 ID 的隐式假设。

3. **参数化模板、跨语言单一真源与无黑魔法结构降维契约（对应后续 Stage 2）**
   - C++ `templates/` 如何清理死分支（如零调用的 `supplement-template` / `ObservedBranch`）并精简跨库导入契约；
   - 如何彻底消灭 Python 侧运行期源码 AST 反编译 `exec`、`sys.settrace` 逐行局部变量嗅探、`sys._getframe` 栈帧窥探以及过度敏感的瞬态容器状态 `condition` 分支（如 `pages.free` 空列表切口、`prebuilt_*` 逐成员数硬编码），并将 C++/Python 双写的控制端口与信号契约收敛入 `src/shared/`。

4. **单一全功能常驻仿真引擎与闭环敏感度透明化契约（对应后续 Stage 3）**
   - 如何将 `serve`/`serve-batch` 与 `PredictionProcess`/`PredictionSession` 彻底合并为唯一全功能常驻协议（支持 `trace`、`execution-inputs`、惰性缺口扫描），移除 `stdio` 死分支与每步 $O(T)$ 膨胀的 `replay` 历史树载荷；
   - 如何固化 `KvPool` 物理页状态位图、`Timeline` 同纳秒并发到期事件排空序、`observation`/`pending` 显式保活生命周期，以及非阻塞轮询边界的**轮询悬崖裕度（Polling Cliff Margin）**输出格式。

5. **无锁分段仿射观测时钟与“结构 ↔ 性能”物理签名窄契约（对应后续 Stage 4 & Stage 5）**
   - 如何砍掉叠床架屋的在线补偿探针模式、`dumper.patch` 私有 ABI 强耦合与跨运行启发式树配对，统一主机/设备周期采样分段仿射时钟校准、无锁线程局部缓冲、昇腾原生编译监控与确定性动作标识计时对齐；
   - **核心分界线重设**：如何彻底废除按 `(整图 TemplateDefinition JSON, 数组位置下标 interval)` 绑死微模型的位置耦合，定义清晰、正交的**物理算子/工作语义签名（Primitive / Work Signature）**契约，配合无死锁的多元/超定物理线性选型与 **100% 拒绝单点空 `bounds: {}` 静默外推**的诚实有效边界。

6. **声明式双库构建、零重放原语直驱采集与精炼三柱验证契约（对应后续 Stage 6）**
   - 如何用“无模型资源/分配器原语全分支微探针（`< 1s` 穷举 `pages.free`/`RadixCache`）+ 正交微流锚点 + 跨 Rank 合组常驻算子批探针”彻底取代 `recipes/scheduler.py` 全历史步重放与 `dense_worker` 硬编码限制；
   - 如何精炼 `verification/`（处置沉重的 `verification/fixed/` 内核唤醒重放包袱、消除局部模板同源 C++ 循环自证、打通 `verify envelope` 动态干跑预检），以及全仓 `< 5s` 无 Mock 确定性契约自检体系的目录与运行入口设计。

---

## 三、交付物与门控标准

1. **双核规划阶段产出**：
   - `stages/stage-00/plan-gemini.md`（`planner-gemini` 独立盲出）
   - `stages/stage-00/plan-codex.md`（`planner-codex` 驱动 `gpt-6.2-sol xhigh` 独立盲出）
   - `stages/stage-00/critique-by-gemini.md` 与 `stages/stage-00/critique-by-codex.md`（交叉质询举证）
   - 经 `coordinator` 综合裁定生成 `stages/stage-00/spec.md`
2. **构建与审查阶段产出**：
   - `builder-codex` 基于 `spec.md` 核对全仓真实源码路径与接口细节，编写正式的 `docs/multi-agent-worflow-20261130/global-blueprint.md` 与 `stages/stage-00/build-receipt.md`（Stage 0 不改动业务代码）；
   - 三方审查庭（`reviewer-gemini-a`、`reviewer-gemini-b`、`reviewer-codex`）按 `docs/review-contract.md` 对 `global-blueprint.md` 执行独立盲审与交叉举证辩论（重点审查：是否有漏网模块、是否有未砍净的旧包袱、新接口是否在跨模块边界上严丝合缝自洽、是否混入了新的过度设计），产出 `stages/stage-00/review-debate.md`；
   - `Must Fix = 0` 后由 `coordinator` 签发 `stages/stage-00/verdict.md` 并推进 Stage 1。
