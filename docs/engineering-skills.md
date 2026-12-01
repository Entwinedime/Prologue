# 全局工程技能清单、安全审计与仓库迁移手册（`engineering-skills.md`）

> 本文档记录项目依赖的 **9 项全局外部工程 Skill**（及 1 项仓库内自定义范式 Skill），确保 **Gemini（Antigravity `agy`）** 与 **GPT（OpenAI `codex`）** 双栈无缝共享、按需渐进加载，并在跨机器迁移仓库时**无需在 Git 中 vendoring 第三方目录**即可一键复现。

---

## 一、统一工程目标（最高指导准则）

1. **以架构与不变量消解整类缺陷**：追求长期正确、完整、简洁、高效的工程实现；优先通过合理的架构、领域模型、数据结构与类型/状态不变量从根源消除整类问题，绝不靠不断叠加防御性检查、特殊分支和临时止血补丁维持运行。
2. **现代语言特性服务于真实工程质量**：C++20/23 与 Python 3.11+ 特性必须切实降低意外复杂度或强化编译期/边界证明，严禁为了形式上的“现代化”增加抽象层级与阅读负担（注意结合项目固定的 `GCC 13.3 -static` 与 `Python >= 3.11` 实测工具链包络裁剪，如禁用 GCC 13.3 缺失的 `<print>` / `ranges::to`）。
3. **关键设计坚持多方案权衡**：重要模块与边界重设应显式比较至少两种不同实现方案，综合评估**正确性、性能、复杂度与可维护性**后择优定案（Design It Twice）。
4. **验证证据先行**：任何实现、重构或完成声明必须具备充分、独立、可复现的验证证据支撑，严禁凭主观推断声称修复或达标。

---

## 二、已安装 Skill 全景台账（双端全局安装 + 仓库自定义保留）

- **GPT / Codex 全局发现目录**：`$CODEX_HOME/skills/`（默认 `~/.codex/skills/<skill-name>/`）
- **Gemini / Antigravity 全局发现目录**：`~/.gemini/config/skills/<skill-name>/`
- **已保留的自定义与既有全局 Skill（零覆盖、零重复）**：
  - 仓库内自定义范式：[`.agents/skills/modern-code-paradigm/`](../.agents/skills/modern-code-paradigm/SKILL.md)
  - 既有全局自定义：`~/.gemini/config/skills/academic-figure-prompt/`、`~/.codex/skills/{office-academic-skill,olcli-ustc,research-writing-skill,scientific-toolkit-skill}`

| 分类 | Skill 名称 | 上游仓库与固定 Commit SHA | 仓库内精确源路径 | 完整保留的 `references/` 与资源 |
| :--- | :--- | :--- | :--- | :--- |
| **1. 现代语言与深度验证** | `modern-cpp` | `trailofbits/skills` (`149d7b21f4067765b82e67029730b42d228ef4b4`) | `plugins/modern-cpp/skills/modern-cpp` | `references/{anti-patterns,compiler-hardening,cpp20-features,cpp23-features,cpp26-features,safe-idioms}.md` |
| **1. 现代语言与深度验证** | `modern-python` | `trailofbits/skills` (`149d7b21f4067765b82e67029730b42d228ef4b4`) | `plugins/modern-python/skills/modern-python` | `references/{dependabot,migration-checklist,pep723-scripts,prek,pyproject,ruff-config,security-setup,testing,uv-commands}.md`、`templates/*`、`agents/openai.yaml` |
| **1. 现代语言与深度验证** | `property-based-testing` | `trailofbits/skills` (`149d7b21f4067765b82e67029730b42d228ef4b4`) | `plugins/property-based-testing/skills/property-based-testing` | `references/{generating,interpreting-failures,libraries,refactoring,reviewing}.md`、`agents/openai.yaml` |
| **2. Python 高质量工程** | `python-dev` | `1y33/python-skills` (`f49f3d379dfad341e795c9e21f033eb59b89690f`) | `skills/python-dev` | `references/{async,external-io,fastapi,observability,patterns,pipelines,project-setup,security}.md` |
| **3. 架构与复杂度控制** | `codebase-design` | `mattpocock/skills` (`fe3b143d813e0d9f0b22531e4e4c5f239745d643`) | `skills/engineering/codebase-design` | `DEEPENING.md`、`DESIGN-IT-TWICE.md`、`agents/openai.yaml` |
| **4. 反过度工程化** | `ponytail` | `DietrichGebert/ponytail` (`ebd8654c2c627f721eb8f9c0d1bd4090a29f9e10`) | `skills/ponytail` | 独立自包含 `SKILL.md` |
| **5. 工程实施与根因修复** | `writing-plans` | `obra/superpowers` (`22f0b463e7a5e579904dd6211a520321035526f7`) | `skills/writing-plans` | 独立自包含 `SKILL.md` |
| **5. 工程实施与根因修复** | `systematic-debugging` | `obra/superpowers` (`22f0b463e7a5e579904dd6211a520321035526f7`) | `skills/systematic-debugging` | `root-cause-tracing.md`、`defense-in-depth.md`、`condition-based-waiting.md`、`condition-based-waiting-example.ts`、`find-polluter.sh` |
| **5. 工程实施与根因修复** | `verification-before-completion` | `obra/superpowers` (`22f0b463e7a5e579904dd6211a520321035526f7`) | `skills/verification-before-completion` | 独立自包含 `SKILL.md` |

---

## 三、第三方脚本与 Hooks 安全及兼容性审计记录

安装前已对上述 5 个仓库的全部插件配置、Shell/Node 脚本与生命周期 Hooks 完成源码级安全审查，处置如下：

1. **`trailofbits/skills` — 排除 `plugins/modern-python/hooks/`（高危环境劫持风险）**：
   - 上游插件外层附带 `setup-shims.sh` 及 `shims/{python,python3,pip,pipx,uv}`，会在会话启动时篡改 `PATH` 拦截原生 `python3`/`pip` 并强制要求 `uv`。这与本项目无网离线容器（`prologue-modeling:ubuntu24.04` / `prologue-sglang-env:ubuntu22.04` 原生 `python3 -m pip --no-build-isolation`）直接冲突。
   - **处置**：仅通过官方 `install-skill-from-github.py` 提取纯知识目录 `plugins/modern-python/skills/modern-python`（零自动执行脚本，保留完整 `references/`）；同时注意 `modern-cpp` 中提及的 C++23 `<print>` 在本仓固定的 GCC 13.3 下不可用，以 `.agents/skills/modern-code-paradigm/SKILL.md` 工具链红线为准。
2. **`DietrichGebert/ponytail` — 停用全局常驻插件 Hook，转为纯按需 Skill**：
   - 原 `~/.codex/config.toml` 中曾开启 `[plugins."ponytail@ponytail"] enabled = true` 及其 `claude-codex-hooks.json`（每轮启动执行 Node `ponytail-activate.js` / `ponytail-mode-tracker.js` 全局强制注入并附带 `ponytail-audit/debt/gain/help/review` 5 个无关子技能）。
   - **处置**：已在 `~/.codex/config.toml` 将 `ponytail@ponytail` 插件与 Hook 设为 `enabled = false`（消除重复安装、无关技能与强制全局注入），仅将核心 `skills/ponytail` 对称安装至 Codex 与 Gemini 全局技能目录，严格按需激活。
3. **`obra/superpowers` — 排除 `hooks/hooks.json` 与其余 12 个无关技能**：
   - 上游仓库共含 15 个技能及 `hooks/run-hook.cmd session-start` 强制会话注入钩子。
   - **处置**：不安装任何 Hook，仅精准提取指定的 `writing-plans`、`systematic-debugging`、`verification-before-completion` 3 个目录（`systematic-debugging/find-polluter.sh` 为被动示例脚本，无自动触发入口，安全无副作用）。
4. **`1y33/python-skills` & `mattpocock/skills` — 纯 Markdown + 声明式 `openai.yaml`**：
   - 仅提取 `skills/python-dev`（排除未请求的 `python-refactor`）与 `skills/engineering/codebase-design`（排除其余 39 个无关技能），内部无任何可执行脚本或 Hook，内部相对链接校验 `missing = []`。

---

## 四、按任务性质渐进激活路由表（严禁无差别全量加载）

遵循 Progressive Disclosure 原则，Agent 平时仅感知 YAML `description` 摘要，**仅在当前任务命中对应性质时按需加载指定 `SKILL.md` 及匹配的单个 `references/*.md` 子文档**：

| 当前任务性质 | 应按需激活的 Skill 组合 | 协同使用边界 |
| :--- | :--- | :--- |
| **模块边界、接口与深模块架构重设** | `codebase-design` + `ponytail` + 项目内 `modern-code-paradigm` | 用 `codebase-design`（`DESIGN-IT-TWICE.md` / `DEEPENING.md`）做深模块与多方案权衡，用 `ponytail` 砍掉无真实调用方的过度工程 |
| **制定多步阶段实施计划（`plan-*.md` / `spec.md`）** | `writing-plans` + `codebase-design` | 聚焦精确文件边界、类型签名与可验证测试判据（路径遵循本项目 `docs/multi-agent-worflow-*/` 规范） |
| **C++20/23 引擎与探针实现 / 审查** | 项目内 `modern-code-paradigm` + `modern-cpp` + `ponytail` | 按需查阅 `modern-cpp/references/{cpp20-features,cpp23-features,safe-idioms,anti-patterns}.md`；工具链能力边界受 `modern-code-paradigm` GCC 13.3 表约束 |
| **Python 3.11+ 服务、编解码与并发实现 / 审查** | 项目内 `modern-code-paradigm` + `python-dev`（配置/工具链变更时加 `modern-python`） | 按子域仅加载 `python-dev/references/{patterns,external-io,async,pipelines,project-setup}.md` 中相关的一篇 |
| **编解码对偶、规范化幂等、半格与代数不变量测试** | `property-based-testing` | 用于设计覆盖完整输入域的往返（round-trip）、幂等性、换序不变性与独立预言机对拍测试 |
| **测试失败、偶发回归或跨层异常定位** | `systematic-debugging` | 强制先经 `root-cause-tracing.md` 完成根因定位，严禁未明根因即在症状点叠加防御性 `if/try` 补丁 |
| **提交构建收据（`build-receipt.md`）或阶段封板前** | `verification-before-completion` | 强制在当前候选制品上实跑验证命令并核对原始退出码与输出后，方可宣布完成或签发封板 |

---

## 五、跨机器仓库迁移一键复现指南（零 Git 维护）

在新机器部署本仓库时，只需安装了 `codex` CLI（内置 `~/.codex/skills/.system/skill-installer`）与 `git`，直接执行以下脚本即可将全部 9 个外部 Skill 按完全一致的锁定 Commit SHA 对称安装至 Codex 与 Gemini 全局目录：

```bash
#!/usr/bin/env bash
set -euo pipefail

INSTALLER="${CODEX_HOME:-$HOME/.codex}/skills/.system/skill-installer/scripts/install-skill-from-github.py"
CODEX_DEST="${CODEX_HOME:-$HOME/.codex}/skills"
GEMINI_DEST="${HOME}/.gemini/config/skills"

mkdir -p "$CODEX_DEST" "$GEMINI_DEST"

for DEST in "$CODEX_DEST" "$GEMINI_DEST"; do
  python3 "$INSTALLER" --dest "$DEST" --repo trailofbits/skills \
    --ref 149d7b21f4067765b82e67029730b42d228ef4b4 \
    --path plugins/modern-cpp/skills/modern-cpp \
           plugins/modern-python/skills/modern-python \
           plugins/property-based-testing/skills/property-based-testing

  python3 "$INSTALLER" --dest "$DEST" --repo 1y33/python-skills \
    --ref f49f3d379dfad341e795c9e21f033eb59b89690f \
    --path skills/python-dev

  python3 "$INSTALLER" --dest "$DEST" --repo mattpocock/skills \
    --ref fe3b143d813e0d9f0b22531e4e4c5f239745d643 \
    --path skills/engineering/codebase-design

  python3 "$INSTALLER" --dest "$DEST" --repo DietrichGebert/ponytail \
    --ref ebd8654c2c627f721eb8f9c0d1bd4090a29f9e10 \
    --path skills/ponytail

  python3 "$INSTALLER" --dest "$DEST" --repo obra/superpowers \
    --ref 22f0b463e7a5e579904dd6211a520321035526f7 \
    --path skills/writing-plans \
           skills/systematic-debugging \
           skills/verification-before-completion
done
```
