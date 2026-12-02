# Phase 5：Python 公共底座与 SGLang 框架适配闭包

**代码闭包（Closure D）**：`src/python/prologue/common/` + `src/python/prologue/workers/` + `src/python/prologue/integrations/{__init__.py,bindings.py}` + `src/python/prologue/integrations/frameworks/sglang/`（全闭包 90 个文件 / 约 17,495 行）

---

## 一、问题背景与为什么走这一步

本闭包是全仓 Python 代码中体量最大、目录最深、也是直接连接原生推理框架（SGLang）与底层运行时的核心枢纽（占全仓 Python 代码四成以上）。当前存在四类突出问题，必须作为一整块逻辑闭包系统性解决：

1. **框架观察侧尚未原生直出标准物理原语**：Phase 2 已经定好了“执行粗节点 → 抽象物理原语 + 本地维度”的解耦契约，但 SGLang 观察与采集代码仍停留在按旧匿名区间输出，尚未从框架模块层自然沉淀出标准原语语义（`gemm`、`paged_attention`、`rmsnorm`、`silu_mul`、`allreduce`、`embedding`、`moe_grouped_gemm`）及其精确本地几何表达式；
2. **过度动态化与隐式全局状态**：全仓只有单一框架（`sglang`）和单一平台（`ascend`），但 `integrations/bindings.py` 维护了一套基于 `ContextVar`、`os.environ` 与字符串拼接 `import_module` 的隐式动态路由体系，导致静态类型检查与代码跳转全部失效、底层函数隐藏真实依赖；
3. **目录过深、文件过度碎切与历史配方膨胀**：`frameworks/sglang/` 一个适配层就拆出 75 个文件、深达 5 层目录，包含大量几十行的薄转发文件、相互复制的胶水代码，以及早期残留的局部采样配方缺陷（如不等长 Attention 配方问题）；
4. **裸字典透传与跨端重复防御泛滥**：`common/` 与 `sglang/` 绝大多数函数缺少类型标注，裸字典满天飞；`common/workload.py` 等入口和 C++ 侧反复互查同一份数据，子模块间充满 `isinstance` 与字段存在性盘查。

---

## 二、核心架构与双重改造逻辑

### 1. SGLang 观察层原生原语直出与采样配方收口
- **标准原语自动语义标注**：在 SGLang 观察层（`observation/`）沿 Phase 2 确立的 `WorkDescriptor` 契约，为占 NPU 耗时主体的大头模块（线性投影、Attention、Norm、激活、MoE 专家计算、集合通信、Embedding）直接记录标准抽象原语语义与本地几何参数表达式（忠实于真实运行时的融合形态）；零碎胶水小算子诚实归入配置私有残余项，不为极少数边缘 op 强写特例。
- **采集配方减负与纠偏**：在 `sglang/acquisition/` 中理顺独立冷缓存微探针（服务全硬件与同拓扑共享原语）与最小物理锚点采样配方（服务仅本模型独享项），修复不等长 Attention 等已知配方缺陷；坚决不新增逆向构造框架内部状态机的调度特例，严格守住搁置模板泛化性的边界。

### 2. 拆除隐式全局路由与单一实现假想抽象
- **彻底替代 `ContextVar` + 字符串 `import_module`**：清理 `integrations/bindings.py` 中隐藏在全局上下文与环境变量后的隐式路由；在无第二套真实框架/平台前，改为清晰显式的依赖传参与静态分发（仍保留与 `sglang`/`control` 容器的进程启动契约清晰整洁，不破坏双镜像运行域隔离）。
- **剥离共享逻辑与容器入口**：理顺 `common/`（公共契约、I/O、观测、workload）、`workers/`（容器入口插件）与 `sglang/{abi,shared,control,observation,acquisition}` 之间的依赖方向，杜绝反向导入和循环依赖。

### 3. 全闭包深化合并、Python 3.11 现代化与彻底去防御（90 个文件无遗漏）
- **由碎变深、由深变平**：系统性审计并合并 `sglang/` 下的 75 个文件——把只做透传的小文件与拆分过细的辅助模块合并为内聚的深模块，压平不必要的目录层级，使追踪“控制代理”、“原生观察”、“采集配方”三条主链路一眼清晰。
- **Python 3.11 强类型契约全覆盖**：逐模块补齐函数类型签名，用不可变领域数据类（`dataclass(frozen=True, slots=True)`）、强类型枚举（`StrEnum`）与结构化 `match` 取代内部裸 `dict` 透传和满屏 `.get(...)`；确保全闭包严格遵守 Python 3.11 语法基线，在 `sglang`/`control`（3.11）与 `modeling`（3.12）双容器中无缝运行。
- **彻底清除内部兄弟猜忌防御**：把外部输入校验（如用户 workload JSON 解析）唯一收口在最外边界（`common/workload.py` 等唯一所有者），下游内部模块与容器工作进程之间互信领域契约，果断清除所有重复的 `isinstance`、`type(...) is`、字段白名单与防“不可能状态”分支；同步清理 `docker/images/{sglang,control}/Dockerfile` 中对应的目录复制清单。

---

## 三、关键风险、误区与应对思路

- **风险 1：重构 `sglang/` 和 `bindings.py` 破坏 `prologue-sglang` / `prologue-control` 双镜像边界**
  - *应对*：严格守住双容器的物理导入边界——`control` 镜像绝不导入设备运行时与重型观察模块，`sglang` 镜像完整包含观测与采集模块；合并或移动文件后同步核对双 Dockerfile 打包并实测容器启动。
- **风险 2：原生观察层挂接原语标注引入额外运行时开销或破坏原生控制流**
  - *应对*：保持观察钩子轻量、无副作用，严格与 Phase 3 轻量性能模式配合——轻量模式下不触发重型结构回调。
- **风险 3：在 `common/` / `sglang/` 中误用 Python 3.12 独有语法导致 `sglang/control` 容器导入报错**
  - *应对*：全程以 `ruff` `py311` 目标与真实 `prologue-control` / `prologue-sglang`（Python 3.11）容器导入测试双重把关。

---

## 四、期望达成的逻辑效果与阶段交接

- **期望达成的逻辑效果**：
  - **框架原语管线彻底闭环**：SGLang 运行时观察与微探针原生直出标准物理原语与精确本地维度，与 Phase 2 解耦性能层无缝咬合；
  - **全闭包显著瘦身提纯**：90 个文件（原 17.5k 行）经合并加深、去冗余胶水、去隐式全局路由与去内部兄弟防御后，文件数、代码体量与嵌套深度大幅收敛，静态分析与 IDE 跳转全链路畅通；
  - `sglang` / `control` 双容器与端到端长流标尺运行稳健，无任何行为或精度退化。
- **交接给 Phase 6**：
  - 交付干净、强类型、原生支持物理原语直出的公共层与 SGLang 适配闭包；
  - Phase 6 紧接清理全仓最后一块闭包（宿主编排、验证层与示例），完成全仓 100% 代码梳理收官。

---

## 五、施行前探索

起草 `phase5/plan.md` 前，重点核查以下具体源码锚点：

- **全闭包目录体量摸底（`4bd4bca` 基线）**：
  - [common/](../../../../src/python/prologue/common)（8 文件 / 1,090 行，含 `workload.py` 297 行重校验热点、`components.py`、`control_peer.py`、`cost.py`、`interfaces.py`、`io.py`、`observation.py`）；
  - [workers/](../../../../src/python/prologue/workers)（5 文件 / 51 行）与 [integrations/bindings.py](../../../../src/python/prologue/integrations/bindings.py)（109 行 `ContextVar` + `os.environ` + `import_module` 核心症结）；
  - [integrations/frameworks/sglang/](../../../../src/python/prologue/integrations/frameworks/sglang)（75 文件 / 16,245 行：`observation/` 28f 6,836L、`acquisition/` 17f 3,245L、`shared/` 11f 3,079L、`control/` 11f 2,511L、`abi/` 6f 574L）。
- **重点排查热点**：
  - [sglang/observation/](../../../../src/python/prologue/integrations/frameworks/sglang/observation) 中 `model_samples.py`（567L）、`scheduler_samples.py`（544L）、`native_session.py`（514L）的原语挂点与拆分/合并机会；
  - [sglang/acquisition/recipes/attention.py](../../../../src/python/prologue/integrations/frameworks/sglang/acquisition/recipes/attention.py)（`LocalAttention` 不等长序列缺陷）与 [host_samples.py](../../../../src/python/prologue/integrations/frameworks/sglang/acquisition/host_samples.py)（120 行大函数 `measure()`）；
  - [docker/images/control/Dockerfile](../../../../docker/images/control/Dockerfile) 与 [docker/images/sglang/Dockerfile](../../../../docker/images/sglang/Dockerfile) 中的逐路径 `COPY` 清单，规划目录压平后的同步改动。
