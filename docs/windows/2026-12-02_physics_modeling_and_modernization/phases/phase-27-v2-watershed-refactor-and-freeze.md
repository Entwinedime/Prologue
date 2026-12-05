# Phase 27：【大阶段 IV / v2.0 分水岭】双准则全仓终审重构（≥ 3 轮串行）与发布冻结

**轨道**：大阶段 IV 终审分水岭重构与发布冻结轨（全仓库 `src/` + `tests/` + `example/` + `docker/` + `docs/design/`；**至少执行 3 轮串行独立迭代 `iter-1 → iter-2 → iter-3+`**，直至收敛并落盘 v2.0 不可变冻结清单）  
**执行模式与模型编制**：动态服从 [status.md](../status.md)（规程见 [swarm-workflow.md](../swarm-workflow.md)）

---

## 一、定位与重构目标

在进入 Phase 28 零代码改动纯冻结 v2.0 大考前，完成全仓库最终一轮深度双准则审视重构与不可变发布冻结：

1. **吸收 Phase 24–26 建议蓄水池（Inbox）+ 全仓双准则终审（≥ 3 轮串行）**：
   - 全面清算组合开关、异步重叠、投机解码与动态流量驱动引入的跨层接缝、配置复杂度与潜在冗余；
   - 同步更新全部 `docs/design/` 静态设计文档与 `example/` 公开示例，确保文档与单源实现 100% 一致。
2. **Pre-Freeze 体验与效率准入门禁 + v2.0 不可变冻结**：
   - 全量 CPU 隔离门禁（Engine + Ascend Probes Release/ASan+UBSan、`clang-format`、`ruff`、`src/` 0 测试文件、三镜像单测与 `.py`/`.so` 100% 一致）全绿；
   - 通过代表性小流统一入口效率准入门禁后，落盘不可变 `data/phase27/freeze-manifest.json`（锁定代码 SHA、Release 二进制与三镜像 Digest），为 Phase 28 纯冻结大考立下铁律屏障。

---

## 二、施行前探索

须在 **Phase 26 PASS** 后，汇总 Phase 24–26 建议蓄水池并独立通读最新全仓起草 `phase27/iter-1/plan.md`。
