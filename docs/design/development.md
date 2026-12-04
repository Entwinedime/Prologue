# 构建环境、公共入口与日常开发

## 三镜像与编译

| 镜像 | 职责 | 运行边界 |
| --- | --- | --- |
| `prologue-modeling:ubuntu24.04` | GCC 13.3 / libstdc++ 的 C++23 Release、Python 3.12 离线拟合与验证 | `--runtime runc --network none` |
| `prologue-control:ubuntu22.04` | SGLang 原生控制、CPU tensor/Gloo 和虚拟控制接口 | `--runtime runc --network none`，无需设备 |
| `prologue-sglang:ubuntu22.04` | Python 3.11、Ascend SDK 与原生观测 | 真机采集使用 `--runtime ascend` |

宿主包支持 Python ≥ 3.11。模型、配置、镜像与二进制均由调用方显式传入。控制镜像和推理镜像仅部署各自工作入口及运行依赖。C++ 核心以值类型持有业务状态，在工具边界使用 nlohmann-json ≥ 3.11 和 yyjson 完成序列化。

```bash
git submodule update --init third_party/sglang
docker build -t prologue-sglang-env:ubuntu22.04 docker/images/base/sglang
./docker/build_inference.sh
docker compose -f docker/compose/inference.yml build modeling
mkdir -p build/coarse-graph
docker run --rm --runtime runc --network none \
  -v "$PWD:/repo:ro" -v "$PWD/build/coarse-graph:/build" \
  prologue-modeling:ubuntu24.04 bash -c \
  'cmake -S /repo -B /build -DCMAKE_BUILD_TYPE=Release && cmake --build /build --parallel 8 && ctest --test-dir /build --output-on-failure'
```

## 公开入口

宿主入口是 [host/cli.py](../../src/python/prologue/host/cli.py)。`PYTHONPATH=src/python python3 -m prologue` 与 `prologue-cli` 共用 5 域 13 命令。每个子命令提供 `--help`。

| 命令域 | 命令 |
| --- | --- |
| `predict` | `run`、`explore` |
| `library` | `inspect`、`acquire`、`bootstrap`、`publish` |
| `capture` | `run`、`project` |
| `cost` | `extract-device`、`extract-host`、`fit` |
| `verify` | `structure`、`autonomous` |

[引擎入口](../../src/engine/tools/commands.cpp) 提供 10 个 C++23 命令。

| 命令 | 职责 |
| --- | --- |
| `project` | 原生事实投影到粗图，可包含证据 |
| `action-layouts` | 粗图输出用于独立对照的动作与区间布局 |
| `templates` | 由粗图编译模板，可选择根调用 |
| `work-identities` | 导出成本需求，支持拓扑上下文 |
| `cost-points` | 批量验证成本覆盖与可选绑定，接收外推策略 |
| `link-templates` | 从编译结果清单生成关联模板目录 |
| `query-template` | 查询模板选择或缺口 |
| `join-observation` | 把局部观察合入已有 worker 模板 |
| `serve` | 单任务执行，支持 `--collect-gaps <path>` |
| `serve-batch` | 在常驻控制进程中逐任务执行，支持 `--collect-gaps` |

[采集 worker](../../src/python/prologue/workers/capture.py) 保持 `capture`、`interpret` 与 `export` 三个容器内操作。宿主负责镜像调度与文件与预算生命周期。

## 捕获、发布与预测

先用 `capture run --input ... --deployment ... --output ... --timeout ... --budget-seconds ... --attempt-limit ...` 取得原生记录。默认采集详细结构，可单选 `--resource-trace`、`--latency-only`、`--host-timing` 或 `--performance-timing`。单卡分片使用 `--local-shards` 权重桥，共用逻辑拓扑与请求。

```bash
prologue-cli capture project --capture capture-dir --output production-dir \
  --binary build/coarse-graph/prologue --budget-seconds 600 --product templates
prologue-cli cost fit --primitive-samples primitive-samples.json --output costs.json
prologue-cli library publish --libraries fixed-release --from-production production-dir --costs costs.json
prologue-cli library inspect --libraries fixed-release
prologue-cli predict run --input target.json --libraries fixed-release \
  --output prediction --binary build/coarse-graph/prologue --timeout 180 \
  --collect-gaps --gap-fallback-ns 100000 --extrapolation controlled
```

`--from-release` 用已有模板与新的 `--costs` 构建固定发布。`--from-session` 将 `library acquire` 的合格产品与原始 `--query` 写入库存储。`--query` 和 `cost fit --gap` 都接受批量缺口。拟合可结合 `--samples`、`--shared`、`--demand` 或独立留出的 `--check`。

`predict explore --deployment` 对目标缺口分档合并，依次补结构、硬件、链路、配置原语与残差。提供卡时、后处理、次数和存储额度。设 `--storage-bytes 0` 可完成只读预测并保留预算耗尽状态。任务内以输入、发布依据和策略定位缓存。可写库以单写者锁、不可变发布和原子指针前移协调。

常青示例见 [run.py](../../example/coarse_graph/run.py)、[azure_workload.py](../../example/coarse_graph/azure_workload.py) 和 [input.json](../../example/coarse_graph/input.json)。结构对照与自主评分的独立流程见 [verification.md](verification.md)。

## 测试治理

[AGENTS.md](../../AGENTS.md) 定义统一根 [tests/](../../tests/) 治理。测试按职责存放于 `tests/engine/`、`tests/probes/` 和 `tests/python/`。源树与一次性开发脚本独立，临时验证完成即清理。对 C++ 变更（覆盖 `src/` 与 `tests/{engine,probes}/`）使用既有 `.clang-format`，对 Python 使用 `ruff` 的 Py3.11 目标。

| CTest 目标 | 验证职责 |
| --- | --- |
| `prologue_graph_tests` | 粗图与因果投影 |
| `prologue_performance_tests` | 模型求值与缺口 |
| `prologue_templates_tests` | 模板编译、连接及实例化 |
| `prologue_serving_tests` | serving 的资源与时间线 |
| `runtime_timing_test` | 原生计时合同、非对称 `membarrier` 同步与缓冲区预留 |
| `native_calls_test` | Ascend 底层队列与生命周期钩子、计时模式事件过滤（提供 `PROLOGUE_ASCEND_INCLUDE_DIR` 时启用，支持在探针镜像内独立配置 `tests/probes`） |

改动任何观测钩子、C++ 探针或 `dumper.patch` 时，除通过下方 CPU 隔离测试与镜像字节一致校验外，须在真机复跑分层消融门禁（验证 `--host-timing` 稳态解码原始膨胀 `< 10%`、`lost == false`、`unpaired == 0` 且无多卡启动偏斜）。

```bash
ruff check --target-version py311 --no-cache src example tests
ruff format --check --no-cache tests/python
docker run --rm --runtime runc --network none -v "$PWD:/repo:ro" \
  -e PYTHONPATH=/repo/src/python -e PROLOGUE_BINARY=/repo/build/coarse-graph/prologue \
  prologue-modeling:ubuntu24.04 python3 -m unittest discover -s /repo/tests/python -v
```
