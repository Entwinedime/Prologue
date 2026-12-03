# Phase 8：宿主编排、批量三档补采闭环与静态文档全收口

**代码闭包**：`src/python/prologue/host/`（全量，含 `cli/`、`workflow/`、`acquisition/`、`libraries/`、`runtime/`、`registry.py` 及 `host/performance/` 润色）+ `src/python/prologue/{__init__.py,__main__.py}` + `docs/design/` 静态设计文档同步

---

## 一、定位与问题背景

本阶段是全仓 `src/` 深度重建的收官闭包，完成最后一块业务闭环与全仓统一收口：

1. **批量三档补采尚未在宿主侧闭环**：Phase 4 已在 C++ 引擎交付 `--collect-gaps`，Phase 2/7B 已交付三档物理性能库与 18 原语采集，但宿主侧 `cli/`、`workflow/`、`performance/requirements.py`、`acquisition/` 与 `libraries/increment.py` 仍停留在单缺口串行循环，且未将新采原语样本汇入三档共享模型；
2. **宿主层存在平行重复编排、动态路由与过度仪式**：`host/registry.py` 为单框架单平台做动态发现；`acquisition/costs.py` 与 `replenishment.py` 平行重复实现两套编排；`prediction.py` 残留死双轨 `local_core`；`runtime/workspace.py` 与 `libraries/` 存在反复复制二进制自哈希、`.pending.json` 自查、刚写完资产就拉 Docker 容器复查等典型自查防御；
3. **`host/performance/` 排版与细节收尾**：需接入批量 `cost-gaps.json` 分档规划、清理少量内部自查与 `isinstance`，并重排其高密度零空行代码块；
4. **静态设计文档过时**：`docs/design/` 仍记载已删除的 `fixed-graph`、旧 Python 3.10 基线、旧 CLI 与旧验证架构，须在全仓收口时一并同步为唯一事实源。

---

## 二、核心方向（四层准则）

1. **第一层（打通批量三档补采闭环与纯核/薄壳分离）**：
   - 全链接通 `--collect-gaps` / `--gap-fallback-ns`、`predict explore` 外推与拓扑参数、以及三档共享库（`hardware_global` / `topology_link` / `config_private`）批量规划、拟合与增量发布；
   - 将纯规划/归并/状态演算与 CLI/文件锁/原子发布/Docker 运维外壳清晰分离，统一 `storage_bytes == 0` 语义。
2. **第二层（高门槛删减，零历史兼容）**：
   - 拆除 `host/registry.py` 动态发现、CLI 2-phase `configure=` 与 `--framework/--platform` 路由戏法、`local_core` 死双轨、`BinarySnapshot` 与多余 `.staging` 仪式、废弃采集/成本子命令及旧参数；
   - 合并 `acquisition/costs.py` 与 `replenishment.py` 为单一批量补采流水线，压平 `cli/`、`workflow/`、`runtime/` 碎文件。
3. **第三层（守住原子持久化底线，清光自查防御）**：保留双库单写者文件锁、原子 `current.json` 指针切换、CLI 边界与 Docker 子进程异常；彻底删除对自家磁盘文件与刚拟合产物的重复哈希、自查与拉容器重验。
4. **第四层（现代 Python 3.11 美感、空行呼吸感与静态文档唯一事实源）**：全量补齐类型标注，润色 `host/performance/` 段落空行与 `match` 风格，并将 `docs/design/` 静态设计文档全面对齐最新架构、CLI、三镜像与双主线验证。

---

## 三、阶段边界与施行前探索

- **阶段交接**：本阶段通过后，全仓 `src/` + `example/` + `docker/` + `docs/design/` 完成逐闭包重塑，随后进入 **Phase 9（至少 3 轮串行独立全仓库代码质量优化与 Phase 5–8 收尾总结）**。
- **独立规划探索锚点**：起草 `phase8/plan.md` 前，独立盘点 Phase 5–7B 落地后的全部接口与 `host/` 全部文件，核对 `docs/design/` 各篇静态文档的过时段落，独立形成清晰可执行的收口计划与端到端回归门禁。
