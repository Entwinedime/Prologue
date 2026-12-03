# Phase 7A：Python 公共底座、平台/运行时底层与 SGLang 控制面重建

**代码闭包**：`src/python/prologue/common/` + `src/python/prologue/workers/` + `src/python/prologue/integrations/{__init__.py,bindings.py}` + `src/python/prologue/integrations/platforms/` + `src/python/prologue/integrations/runtimes/` + `src/python/prologue/integrations/frameworks/sglang/{__init__.py,abi/,shared/,control/}` + `docker/images/control/Dockerfile`

---

## 一、定位与问题背景

在验证旧轨（Phase 5）与 C++ 底座（Phase 6）彻底轻量化之后，本阶段集中重整 Python 公共底座、Ascend/PyTorch 底层桥接以及 SGLang 公共定义与无卡控制面：

1. **单实现动态路由泛滥**：全仓只有单一框架（`sglang`）与单一平台（`ascend`），却层层叠了 `bindings.py`（`ContextVar` + `import_module` + `RuleName`）、`common/components.py`、`common/interfaces.py`、`workers/registry.py`、`abi/registry.py` 与 `ascend/backend.py` 等多套动态发现与懒加载代理；
2. **Phase 5 释放的平台重型遗留**：`platforms/ascend/reference/` 与 `--service-reference` 相关内核 tracepoint 代码在旧验证退场后已成无主包袱；同时 `platforms/ascend/` 与 `runtimes/pytorch/` 仍残留大量同仓兄弟猜忌校验；
3. **跨镜像边界污染与目录碎切**：`common/observation.py` 混杂四个无关领域并被整体打入无卡 `prologue-control` 镜像；`sglang/{abi,shared,control}` 存在过度碎切、裸 `dict` 透传、重复校验以及大量缺少类型标注的函数。

---

## 二、核心方向（四层准则）

1. **第一层（清晰分层与三镜像隔离）**：理顺 `common/` → `integrations/{platforms,runtimes,frameworks/sglang}` → `workers/` 的单向静态依赖，严守 `prologue-control`（无卡无 `torch_npu`）、`prologue-sglang`（含硬件观察与探针）与 `prologue-modeling` 的物理隔离边界，同步理顺 `docker/images/control/Dockerfile`。
2. **第二层（高门槛删减，零历史兼容）**：
   - 拆除上述全部单实现动态路由、包扫描器与空 Protocol，改为直白显式的静态导入与轻量契约；
   - 收割无主的 `platforms/ascend/reference/`、`--service-reference` 平台分支、重复拷贝探针与手写冗余解析；
   - 合并压平 `sglang/abi/`（去除冗余 profile 目录与死脚手架）、`sglang/shared/`（剥离非控制面杂物）与 `sglang/control/` 的碎小文件。
3. **第三层（底线精简与去防御）**：将用户输入校验收敛至单一外部入口，果断清光 `common/`、`platforms/ascend/analysis/`、`runtimes/pytorch/`、`sglang/{shared,control}/` 中对自家探针、自家控制端与自家 JSON 的重复 `raise` / `isinstance` / `type() is`。
4. **第四层（现代 Python 3.11 优雅设计与空行可读性）**：全闭包补齐 Python 3.11 兼容类型签名、`StrEnum`、`dataclass(frozen=True, slots=True)` 与 `match`，彻底消除密集代码墙并补足段落空行。

---

## 三、阶段边界与施行前探索

- **不越界**：本阶段聚焦上述闭包，与 `sglang/{observation,acquisition}`、`host/` 的最小静态导入适配保持清晰过渡，不越界重写 `observation/`、`acquisition/` 或 `host/` 业务本体（分别归 Phase 7B 与 Phase 8）。
- **独立规划探索锚点**：起草 `phase7a/plan.md` 前，基于 Phase 6 后的最新源码独立核验每个文件的真实调用方、`docker/images/control/Dockerfile` 打包清单与 `prologue-control` 容器导入边界，独立制定详细重构方案与验证矩阵。
