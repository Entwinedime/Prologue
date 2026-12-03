# Phase 7B：SGLang 观察层 18 原语贯通与采集配方重建

**代码闭包**：`src/python/prologue/integrations/frameworks/sglang/{observation/,acquisition/}` + `docker/images/sglang/Dockerfile`（及必要时与 Phase 6 C++ `describe_work()` 的极薄原语对接同步）

---

## 一、定位与问题背景

本阶段承担第一重心最后一段关键业务主线，同时彻底重塑全仓体量最大的 SGLang 观察与采集子树（45 文件 / 1 万余行）：

1. **18 类物理原语尚未从框架观察侧全链贯通**：Phase 2 已确立 18 类抽象原语（含 9 类核心计算原语与 6 类传输原语），但当前 SGLang 观察层仅覆盖少量粗边界，大量算子仍落入匿名 `config_residual`，必须从框架模块层原生直出标准物理原语语义与精确本地符号几何，无缝对接 C++ `work_features`；
2. **过时采集模式与旧单缺口配方堆积**：历史上为修补旧性能层堆积了 `--service-reference`、`--attention-sites` / `LocalAttention`（且不等长多成员存在缺陷）、重复 `--batch-timing`、碎切的 `observation/probes/` 目录以及面向单缺口串行补采的多套局部配方；
3. **明确保留单卡分片能力（`--local-shards`）**：用户明确要求保留 `--local-shards`（单卡分片模拟多卡拓扑与 `libprologue_ascend_weights.so`），保证在单卡硬件受限环境下仍可执行模拟（允许受单卡限制产生明确的功能 fallback）；对其进行现代化、强类型与去防御精简，但**不得删除**；
4. **高密度防御噪音与代码碎切**：`observation/` 与 `acquisition/` 是全仓兄弟猜忌 `raise`（对自家采集产物逐层复查）与长函数代码墙的重灾区。

---

## 二、核心方向（四层准则）

1. **第一层（主线贯通：18 原语直出 + 低畸变双模协作）**：
   - 在 `sglang/observation/` 为核心计算与通信模块原生记录 Phase 2 标准物理原语与符号化局部几何（严格遵循真实融合形态，零碎胶水诚实归入 `config_residual`，严守 `--performance-timing` 轻量模式下零重型回调开销）；
   - 将 `sglang/acquisition/` 收敛为清晰、服务三档共享原语微探针与最小配置私有锚点的简洁采集接口，彻底修复不等长 Attention 等配方缺陷，严守不手写框架调度逆向特例的边界。
2. **第二层（高门槛删减，零历史兼容）**：
   - 删除 `--service-reference`、`--attention-sites`/`sampling-cuts`/旧 `LocalAttention`、独立 `--batch-timing`、`observation/probes/` 碎目录、`acquisition/{reference,endpoints}.py` 等废弃模式与薄包装；
   - **保留并精简 `--local-shards` 单卡分片模拟主路径**（保持与 `libprologue_ascend_weights.so` 的清晰衔接，清理多余内部防御，允许单卡受限时显式 fallback）；
   - 同步精简 `docker/images/sglang/Dockerfile` 并补齐 `src/shared/performance_catalog.json` 打包。
3. **第三层（彻底去防御）**：保留进程/HTTP/硬件真实异常与诚实领域结果 `EvidenceGap`，彻底清光 `kv_evidence`、`readback`、`host_samples`、`evidence`、`recipes` 等模块中对同仓采集文件的重复校验。
4. **第四层（深模块压平、Python 3.11 强类型与空行可读性）**：将 `observation/` 与 `acquisition/` 从 45 个碎文件压平为清晰内聚的深模块集合，拆分超长函数，全面补齐 Python 3.11 类型签名与段落空行。

---

## 三、阶段边界与施行前探索

- **不越界**：专注 `sglang/{observation,acquisition}` 与 `docker/images/sglang/Dockerfile`（以及与 Phase 6 C++ `describe_work()` 的最小原语对齐）；宿主侧批量调度编排留待 Phase 8 收口。
- **独立规划探索锚点**：起草 `phase7b/plan.md` 前，独立核查 Phase 6 后的 C++ `work_features` / `graph_io` 契约、Phase 7A 后的 `sglang/{abi,shared}` 与 `platforms/ascend/` 接口、`host/` 对 `acquisition` 的最小调用点，以及 `--local-shards` 的全部实际依赖，独立制定完整计划与（含必要 910B 实证在内的）验证矩阵。
