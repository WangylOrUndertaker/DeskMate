# 研发流程 WORKFLOW

> 任何 AI 或新成员接手后，按本文档完成"需求 → 评审 → 分支 → 开发 → 自测 → 测试 → 提交合并"全流程。
> 配套：[TASKS.md](TASKS.md)（任务从哪来）、[AI_WORK_GUIDE.md](AI_WORK_GUIDE.md)（编码规范与铁律）、[TESTING.md](../test/TESTING.md)（怎么验）。

---

## 一、七阶段流程

| 阶段 | 负责人 | 产出 | 门禁（不通过则回到上一阶段） |
|---|---|---|---|
| 1 需求 | 用户提出，AI 整理 | `docs/dev/requirements/REQ-###-<slug>.md` + TASKS.md 条目（状态：提出） | 需求单 8 个字段齐全；**验收标准必须可自动化** |
| 2 评审 | AI 独立评估 | 需求单"评审记录"节；复杂任务另写 `PLAN-D-xx.md` | 评估完整性、遗漏风险、副作用；结论登记 DIRECTIVES.md |
| 3 分支 | AI | `feature/T-###-<slug>` 分支 | 基于最新 main；`tools/dev/branch.ps1 -Action New` |
| 4 开发 | AI | 代码 + 单元自测 + 文档更新 | 编译通过；`check-deps.py` 通过 |
| 5 自测 | AI | `--selftest` 日志 | E1~E21 全 PASS；**退出码 0** |
| 6 测试 | AI | `e2e_test.py` 报告 | 无 FAIL（SKIP 需说明原因） |
| 7 提交 | AI | 合并到 main + GitHub 同步 + DELIVERY/TASKS 更新 + 关联文档同步 | 远端 commit 可查；TASKS 状态改为"已交付"；**提交门禁通过**（pre-commit 自动执行 check-deps + check-doc-sync + HTML 文档一致性 + 环境检查三项：无控制台/单实例/兜底还原） |

**门禁规则**：任一阶段不通过，回到阶段 4 修复；不得跳过任何阶段。

### 责任矩阵（谁做什么，详见 [PROCESS-CHECKLIST.md](PROCESS-CHECKLIST.md)）

| 阶段 | 需要用户出面？ | 说明 |
|---|---|---|
| 1 需求 | ✅ 提需求 | 一句话即可，AI 整理成需求单 |
| 2 评审 | ⚠️ 仅当有决策分叉 | AI 给出选项，用户拍板 |
| 3 分支 | ❌ | 全自动 |
| 4 开发 | ❌ | 全自动，文档同步更新 |
| 5 自测 | ❌ | 全自动 |
| 6 测试 | ⚠️ 仅沙箱拦截时 | 用户在普通 PowerShell 跑一次 e2e |
| 7 提交 | ✅ 本地 commit（**推送 GitHub 仅在用户指令时**，D-38） | token 在用户手里 |

**文档是流程的副产物**：每个阶段必须产出对应文档（见 PROCESS-CHECKLIST 第三章），不依赖用户开口要求。

---

## 二、分支策略

### 2.1 硬约束

本机 `git push` 被网络策略阻断（github.com:443 不通），仅 `api.github.com` 可达。远端同步走 `tools/dev/github_sync.py`（Git Data API）。

### 2.2 两档方案

| 档位 | 方案 | 状态 |
|---|---|---|
| **立即可用** | 本地 git 分支完整可用：`feature/*` 开发、`git merge --no-ff` 合并、提交历史可追溯。远端仍只同步 main | ✅ 已落地 |
| **已扩展** | `github_sync.py -b <branch>` 支持指定分支名，远端 feature 分支可见 | ✅ 本轮落地 |

### 2.3 命名规范

| 类型 | 分支名 | 提交信息 |
|---|---|---|
| 功能 | `feature/T-###-<slug>` | `feat(T-###): <描述>` |
| 缺陷 | `fix/T-###-<slug>` | `fix(T-###): <描述>` |
| 文档 | `docs/T-###-<slug>` | `docs(T-###): <描述>` |
| 重构 | `refactor/T-###-<slug>` | `refactor(T-###): <描述>` |

提交类型：feat / fix / docs / refactor / test / chore。

### 2.4 操作示例

```powershell
# 新建任务（需求单 + TASKS 条目 + 分支，一步到位）
.\tools\dev\new-task.ps1 -Id T-205 -Title "日历摘要" -Priority P1 -Type 功能 -Layer 能力

# 开始开发：创建分支
.\tools\dev\branch.ps1 -Action New -Id T-205 -Slug calendar-summary

# 自测（分级见下）
.\tools\dev\selftest.ps1

# 合并回 main
.\tools\dev\branch.ps1 -Action Merge -Id T-205 -Slug calendar-summary

# 推远端：**只在用户说"推 GitHub"时才做**（D-38），平时合并完就结束
python tools\dev\github_sync.py . -m "feat(T-205): 日历摘要"
```

### 自测分级（T-221）

全套 52s 里，行为断言只占 14.2s，其余 35s 是三项**环境检查**（兜底还原 23s / 无控制台 6.2s / 单实例 5.7s）。这类检查与具体业务改动无关，一天跑一次足够。因此：

| 模式 | 命令 | 耗时 | 何时用 |
|------|------|------|--------|
| L1 快速 | `.\tools\dev\selftest.ps1 -Quick` | ~22s | 每次改完代码 |
| L1 定向 | `.\tools\dev\selftest.ps1 -Quick -Only E9,E11` | ~22s | 只看相关断言（信噪比更好） |
| L1 最省 | `.\tools\dev\selftest.ps1 -Quick -SkipHeavy` | ~15s | 再跳过皮肤/尺寸切换段（已稳定） |
| L2 完整 | `.\tools\dev\selftest.ps1` | ~52s | **提交前 / 每天一次** |
| L3 全量 | L2 + `e2e_test.py` | 沙箱外 | 里程碑 / 发版 |

不确定该跑哪几条：`python tools\dev\plan-tests.py` 按 git 改动自动推导（规则表在脚本的 `RULES`）。

**底线：不删断言。** 分级只砍"环境检查"的重复执行，行为断言（E1~E21）在任何模式下都完整执行。`-Quick` 通过时会明确提示"提交前请跑完整模式"。

`-SkipHeavy` 是**唯一的例外**，且边界很窄：只跳过用户明确判定"已稳定、出问题再单独验"的皮肤/尺寸切换段（E11 的一部分）。跳过的段在日志里标注「皮肤/尺寸段已跳过」，**不当作通过**；断言代码完整保留，去掉该参数即恢复全量。不要把它扩展成"日常少测几条保险"的借口。

---

## 三、遗留项内部化

用户指令 ⑤：遗留问题由 AI 内部处理。规则：

1. 开发中发现的缺陷/待办，**不单独向用户汇报**，登记到 TASKS.md（类型=缺陷，状态=提出，来源写明发现场景）。
2. 每轮开发开始前，AI 先扫 TASKS.md 中 P0~P2 的缺陷项：能修则顺手修，不能修则在当前需求单"风险"节说明。
3. 用户只在 README"当前状态"看到汇总数字（如"已知缺陷 4 个"）。

---

## 四、脚本工具链

全部脚本零第三方依赖（PowerShell + Python 标准库）；唯 `build-installer.ps1` 需要本机装有 Inno Setup 6 与 Pillow（生成图标）。

| 脚本 | 作用 | 用法 |
|---|---|---|
| `tools/dev/build.ps1` | 设置 MSVC 环境 + cmake 构建 | `.\tools\dev\build.ps1 [-Config Release\|Debug]` |
| `tools/dev/build-installer.ps1` | 一键生成安装包：构建 Release → windeployqt 部署 → 裁剪无用组件 → Inno Setup 编译，产出 `dist\SpiritPet-Setup-<版本>.exe`（T-904） | `.\tools\dev\build-installer.ps1 [-SkipBuild]` |
| `tools/dev/gen-icon.py` | 按品牌色矢量绘制猫头，生成 `ui/assets/spiritpet.ico`（7 尺寸）与 `spiritpet.png` | `python tools\dev\gen-icon.py` |
| `tools/dev/selftest.ps1` | 构建 + 运行 `--selftest` + 断言。**日志经 `--log <file>` 落盘读取**（T-217：exe 是 GUI 子系统，stdout 无控制台承载）。**支持分级**（T-221/T-224）：`-Quick` 跳过三项环境检查，`-SkipHeavy` 跳过已稳定的皮肤/尺寸切换段（日志标注已跳过），`-Only E9,E11` 收窄断言范围 | `.\tools\dev\selftest.ps1 [-Quick] [-SkipHeavy] [-Only E9,E11]` |
| `tools/dev/plan-tests.py` | **按改动推导该测什么**（T-221）：读 git 改动文件 → 匹配 `RULES` 表 → 输出命中的断言编号与可直接复制的命令。未命中规则的产品代码保守升级为全跑 | `python tools\dev\plan-tests.py` |
| `tools/dev/check-single-instance.py` | **验证单实例机制**（T-220）：启动两个实例，断言第二个 8s 内自行退出、首实例存活、窗口数不变。负向验证：改回旧写法必须 FAIL | `python tools\dev\check-single-instance.py` |
| `tools/dev/check-selftest-restore.py` | **验证自测不污染用户数据**（T-219）：强杀 selftest 后再次启动，断言用户设置被完整还原 | `python tools\dev\check-selftest-restore.py` |
| `tools/dev/branch.ps1` | 创建/合并分支。**T-228 修复**：旧版在 `$ErrorActionPreference='Stop'` 下会把 git 的正常 stderr 提示当成错误并中止（阶段 3 因此对所有人都是死路），现改用 `$LASTEXITCODE` 判成败 | `-Action New -Id <T-###> -Slug <slug>` / `-Action Merge -Id <T-###> -Slug <slug>` |
| `tools/dev/new-task.ps1` | 需求单 + TASKS 条目 + 分支 | `-Id <T-###> -Title <标题> [选项]` |
| `tools/dev/check-deps.py` | 分层依赖规则检查 | `python tools\dev\check-deps.py` |
| `tools/dev/check-no-console.py` | **验证不弹控制台**（T-217）：PE 头 `Subsystem` 静态判据 + 运行时 `conhost.exe` 子进程判据，并对 `cmd.exe` 做负向验证确认判据有效 | `python tools\dev\check-no-console.py` |
| `tools/dev/check-doc-sync.py` | 关联文档同步检查（断言编号一致性 / 目录树完整性 / 文档地图链接有效性 / 提交门禁启用 / 任务可追溯性 / 文档事实一致性，共 6 项） | `python tools\dev\check-doc-sync.py` |
| `tools/dev/check-doc-facts.py` | **文档事实校验**（D-27/D-28）：散文里的"可核对数字"（任务数/状态分布、C++ 文件数、交付条目数与 ✅/🤖 计数、阅读文档项数）与右键菜单项，逐项比对 `TASKS.md` / `DELIVERY.md` / `PetMenu.qml` / `AI_WORK_GUIDE.md` 实况；第 [6] 项另查**台账叙述**（TASKS 描述列 / DIRECTIVES 落地行 / REQ 验收表）是否残留已订正的错误数字。不一致即 FAIL。由 `check-doc-sync.py` 第 [6] 项调用 | `python tools\dev\check-doc-facts.py` |
| `tools/dev/gen-html-docs.py` | 从 DELIVERY / TASKS / ROADMAP 生成根目录 `功能介绍.html` 与 `需求路线图.html`（D-16）；`--check` 只比对不写入 | `python tools\dev\gen-html-docs.py [--check]` |
| `tools/dev/hooks/pre-commit` | **提交门禁**（铁律 18）：每次 commit 自动跑 check-deps + check-doc-sync + HTML 文档一致性 + 禁止入库文件 + 三项环境检查（无控制台 T-217 / 单实例 T-220 / 兜底还原 T-219）+ **暂存区文档校验 / 自测证据**（T-229），不通过则拒绝提交 | 自动执行；启用 `git config core.hooksPath tools/dev/hooks` |
| `tools/dev/hooks/commit-msg` | **分支约束门禁**（T-229）：禁止在 main 直提，`MERGE_HEAD` 存在时放行合并。**必须独立成钩子**——pre-commit 运行时提交信息尚未生成，无法识别 `[direct-main]` 豁免标记（开发时踩过：写了标记仍被拒） | 自动执行 |
| `tools/dev/check-gate.py` | **流程门禁强限制**（T-229）：`branch` 禁止在 main 直提（`MERGE_HEAD` 时放行合并；可用提交信息 `[direct-main]` 或 `SPIRITPET_ALLOW_MAIN_COMMIT=1` 留痕豁免）；`staged-docs` 用 `git checkout-index` 导出 index 后校验**暂存区内容**（防止"工作区改对了、暂存区还是错的"）；`selftest` 要求改动产品代码时存在完整自测通过标记 | `python tools\dev\check-gate.py {branch\|staged-docs\|selftest\|all} [提交信息文件]` |
| `tools/dev/github_sync.py` | Git Data API 同步远端 | `GH_TOKEN=... python tools\dev\github_sync.py . -b main -m "..."` |
| `tools/dev/sync-github.ps1` | **一键同步 GitHub**（自动从仓库外读取令牌）。**仅在用户明确要求推送时执行**，默认不跑（D-38） | `.\tools\dev\sync-github.ps1 -Message "feat: ..."` |
| `tools/test/e2e_test.py` | E2E 黑盒测试 | `python tools\test\e2e_test.py` |

---

## 五、完成定义（DoD）

一个任务"已交付"必须同时满足：

- [ ] 编译通过（Release + Debug 双配置）
- [ ] `check-deps.py` 退出码 0
- [ ] `--selftest` E1~E21 全 PASS，退出码 0
- [ ] 涉及交互的改动：`e2e_test.py` 对应用例 PASS（或 🤖 脚本就绪 + 拦截原因）
- [ ] TASKS.md 状态 → 已交付；DELIVERY.md 新增/更新条目
- [ ] 关联文档已同步，提交门禁通过（pre-commit 自动执行 check-deps + check-doc-sync + HTML 文档一致性，铁律 17/18 + D-16）
- [ ] 本地 commit 已产生（**不用推 GitHub**；用户明确要求时才推，D-38）
