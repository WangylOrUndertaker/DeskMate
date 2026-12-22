# 研发流程 WORKFLOW

> 任何 AI 或新成员接手后，按本文档完成"需求 → 评审 → 分支 → 开发 → 自测 → 测试 → 提交合并"全流程。
> 配套：[TASKS.md](TASKS.md)（任务从哪来）、[AI_WORK_GUIDE.md](../../AI_WORK_GUIDE.md)（入口文档：编码规范与铁律）、[TESTING.md](../test/TESTING.md)（怎么验）。

---

## 一、七阶段流程

**本文档是流程的唯一事实源。** 其他文档（总纲、检查清单）只做索引，不复述。

| 阶段 | 负责人 | 产出 | 门禁（不通过则回到上一阶段） |
|---|---|---|---|
| 1 需求 | 用户提出，AI 整理 | `docs/dev/requirements/REQ-###-<slug>.md` + TASKS.md 条目（状态：提出） | 需求单五类必备（背景/目标/验收/边界/风险）+ 三类可选（优先级/依赖/来源）；**验收标准必须可自动化**；**新功能四问必答**（放哪层/依赖谁/被谁依赖/如何整体删除，见 §六规则 3） |
| 2 评审 | AI 独立评估 | 需求单"评审记录"节；复杂任务另写 `PLAN-D-xx.md` | 评估完整性、遗漏风险、副作用；结论登记 DIRECTIVES.md |
| 3 分支 | AI | `feature/T-###-<slug>` 分支 | 基于最新 main；`tools/dev/branch.ps1 -Action New` |
| 4 开发 | AI | 代码 + 单元自测 + 文档更新 | 编译通过；`check-deps.py` 通过 |
| 5 自测 | AI | `--selftest` 日志 | 本次必跑集全 PASS（A 档恒跑；串行区/发版=E1~E71 全量）；**退出码 0**；环境检查当日摊销（D-89） |
| 6 测试 | AI | `unit-tests`（纯逻辑）+ `e2e_test.py`（跨进程）报告 | 无 FAIL（SKIP 需说明原因） |
| 7 提交 | AI | 合并到 main + DELIVERY/TASKS 更新 + 关联文档同步 + **推送 GitHub** | 本地 commit 已产生；TASKS 状态改为"已交付"；**提交门禁通过**（pre-commit 自动执行全部静态门禁，**项数以钩子脚本为准、此处不写死**——写死的数字必腐化，见 §四 sp.py 同理；另含自测证据指纹校验）；**推送成功**（`branch.ps1 -Merge` 自动执行，见 2.3） |

**门禁规则**：任一阶段不通过，回到阶段 4 修复；不得跳过任何阶段。

**谁需要出面**见 [PROCESS-CHECKLIST · 责任矩阵](PROCESS-CHECKLIST.md#一七阶段责任矩阵)——那里是唯一事实源。

**文档是流程的副产物**：每个阶段必须产出对应文档，不依赖用户开口要求。

---

## 二、分支策略

### 2.1 硬约束

**推送是本流程的一部分，不是额外一步**（D-71，2026-12-15）。`git push` 实测 3.5~8 秒，成本低到不值得单列一道工序——合入 main 后由 `branch.ps1 -Action Merge` **自动推送**（见 2.3）。

> 旧文档这里写的是"本机 `git push` 被网络策略阻断（github.com:443 不通），仅 `api.github.com` 可达"——**那个前提已不成立**（T-291 实测推翻）。真正的反复故障来源是本机代理端口漂移，处置见 [AI_WORK_GUIDE 7.1b](../../AI_WORK_GUIDE.md#71b-连接问题的最终结论不是-github-的问题是本机代理端口在漂)。

**两个底层脚本，用途不同，不要混用**（混用会让远端历史再次分叉）。**日常交付不需要直接调它们**——`sync-github.ps1` 会选对路径：

| 脚本 | 推送内容 | 何时用 |
|---|---|---|
| `git_push_history.py` | **按本地 `git log` 逐条重建提交**，远端能看完整开发过程 | 只在 `-UseApi` 兜底时由 `sync-github.ps1` 调用 |
| `github_sync.py` | 工作区**快照**：全部文件打包成 1 条 commit 挂到分支头，**不携带历史** | 只在「不在乎历史、只想备份当前状态」时用 |

> 日常路径自 T-291 起是 **`git push`**（3.5~8s、天然增量、天然带真实历史），上面两个脚本是兜底与备份用途。旧文档把 `git_push_history.py` 写成"默认选它"，那是 git 协议被阻断时期的事。

> ⚠ `github_sync.py` 是历史断层的老根因：它每次只产出一条快照，远端 46 条与本地 131 条 `git merge-base` 找不到共同祖先。2026-12-15 已用 `git_push_history.py --allow-force` 覆盖为真实历史。
>
> ⚠ **不要再用 `--allow-force` 作为常规手段**（T-290）：它会把 148 条提交全部重建，实测要 1~3 小时，而且下次推送又重来。那个「每次都要 force」的死循环根因已修——GitHub 会剥掉提交信息末尾换行，使远端 sha 永远不等于本地，旧的 `sha == head` 判断因此从未命中过。现在改用内容指纹，正常推送只需推新增的几条（实测 6 条、秒级；没有任何新提交时 3 秒返回）。

> ⚠ **`sync-github.ps1` 已改走增量路径（T-291，2026-12-15）**。
> 它原先调用的是 `github_sync.py`——也就是上表里那个"只推快照、不带历史"的全量脚本。
> 后果有两层：
> **① 慢**：全量上传 215 个文件、串行、每文件一次 `POST /git/blobs`，单次往返实测 1.9s → 理论 400 秒以上（脚本注释里记录的"4~5 分钟/次"正是这个）。
> **② 错**：每推一次就在远端多一条与本地 `git log` 无关的孤立提交，历史持续分叉。
>
> 也就是说：**文档推荐 A，一键脚本却在跑 B**，用户每次推送都在跑那个又慢又错的分支。
> 现在的默认路径是 **`git push`**（T-291b 起），快约 70 倍且天然增量；
> `-UseApi` 保留为链路不稳时的兜底（走 `git_push_history.py`）。
> `-Message` 参数**已废弃**（提交信息来自本地 git 提交），传了会打警告而不是静默忽略。
> `-DryRun` 只演练不上传——**验证参数行为时不要用 `-SkipGate`**，
> 那会绕过门禁一路走到真上传（T-291 实际踩到）。

### 2.2 两档方案

| 档位 | 方案 | 状态 |
|---|---|---|
| **立即可用** | 本地 git 分支完整可用：`feature/*` 开发、`git merge --no-ff` 合并、提交历史可追溯。远端同步 main | ✅ 已落地 |
| **已扩展** | 远端按真实 git 历史重建（提交信息/作者/时间全保留），可增量运行 | ✅ T-285 落地 |

### 2.3 推送的自动执行点（D-71）

**为什么推送要写进流程门禁，而不是继续当一条"记得就做"的约定**：D-38 时期要求"只在用户明说时推"，那是因为每次要 4~5 分钟；T-290/T-291 把它降到 3.5~8 秒后，**继续保留人工触发只会产生两种结果**——要么忘了推、远端长期落后；要么用户每次都得说一遍"推一下"。两者都比自动执行差。

| 触发点 | 做什么 | 失败时 |
|---|---|---|
| `branch.ps1 -Action Merge` 成功 | 合并 → 删开发分支 → **调 `sync-github.ps1`**（内部先跑门禁再 push） | **不 throw**：合并与删分支已完成，只报"推送未成功"并给补推命令。避免误以为整轮白干（重跑合并会因分支已删而报"找不到分支"） |
| `sync-github.ps1 -NoPush` 不适用 | `-NoPush` 是 `branch.ps1` 的参数 | 缺 `-NoPushReason`（≥6 字）直接 `exit 1`，理由进日志（铁律 20） |

**不是**"先 `-NoPush` 再手动补推"——那等于把自动执行点又改回人工触发。

### 2.4 命名规范

| 类型 | 分支名 | 提交信息 |
|---|---|---|
| 功能 | `feature/T-###-<slug>` | `feat(T-###): <描述>` |
| 缺陷 | `fix/T-###-<slug>` | `fix(T-###): <描述>` |
| 文档 | `docs/T-###-<slug>` | `docs(T-###): <描述>` |
| 重构 | `refactor/T-###-<slug>` | `refactor(T-###): <描述>` |

提交类型：feat / fix / docs / refactor / test / chore。

### 2.5 操作示例

```powershell
# 新建任务（需求单 + TASKS 条目 + 分支，一步到位）
.\tools\dev\new-task.ps1 -Id T-205 -Title "日历摘要" -Priority P1 -Type 功能 -Layer 能力

# 开始开发：创建分支
.\tools\dev\branch.ps1 -Action New -Id T-205 -Slug calendar-summary

# 自测（分级见下）
.\tools\dev\selftest.ps1

# 合并回 main（合并成功后会**自动推送 GitHub**，D-71）
.\tools\dev\branch.ps1 -Action Merge -Id T-205 -Slug calendar-summary

# 本次明确不推（必须给理由；脚本会提示补推命令）
.\tools\dev\branch.ps1 -Action Merge -Id T-205 -Slug calendar-summary -NoPush -NoPushReason "本机无网络"

# 补推 / 单独推（合并之外的场合才需要）
.\tools\dev\sync-github.ps1

# 懒人版演练：跑门禁 + 列出会推什么，**不上传**（T-291）
.\tools\dev\sync-github.ps1 -DryRun

# 推之前想看会推哪些条（零网络写入）
python tools\dev\git_push_history.py . --dry-run

# 只核对远端与本地内容是否一致，不推送
python tools\dev\git_push_history.py . --verify

# 只想备份当前状态、不在乎历史时（会制造历史断层，慎用）：
python tools\dev\github_sync.py . -m "feat(T-205): 日历摘要"
```

### 自测分级（D-89 / T-971 重写，源 T-221）

**三档分层 + 真定向 + 环境按日摊销**（事实源 `tools/dev/assertion_registry.py`，详见 [TESTING · 测试分层与触发策略](../test/TESTING.md#测试分层与触发策略d-89--t-971固定流程强制约束)）：

| 模式 | 命令 | 耗时 | 何时用 |
|------|------|------|--------|
| 自动定向 | `.\tools\dev\selftest.ps1` | ~6-8s | **常规产品提交**（按 git 改动推导必跑集，A 档恒跑，环境当日复用） |
| 真定向 | `.\tools\dev\selftest.ps1 -Only E28,E29` | ~5s | 只看相关断言（C++ 真跳过，A 档恒跑，跳过环境） |
| 快速 | `.\tools\dev\selftest.ps1 -Quick` | ~5s | 日常改完就测（自动定向但跳过环境） |
| 全量 | `.\tools\dev\selftest.ps1 -Full` | ~17s | **串行区/架构变更/发版**（E1~E71 + 环境实跑） |
| L3 全量 | -Full + `e2e_test.py` | 沙箱外 | 里程碑 / 发版 |

不确定该跑哪几条：`python tools\dev\plan-tests.py` 按 git 改动 + 注册表自动推导必跑集与串行区升级。

**底线（D-89 改写 T-221「不删断言」）：不删守有效契约的断言。** 分级砍的是重复执行与无关断言的执行，A 档核心契约（18 条）任何模式都跑。死测试可凭退役登记正常删除（注册表 RETIRED + TESTING 退役表）。

**固定流程·强制约束**：必跑集 ⊆ 已通过集、串行区升级全量、环境当日+环境指纹绑定、定向真跳过——这些是硬门禁（G1-G8），违反即拒绝提交/推送。判断类（新增断言"能失败"、触发映射完整性）靠自觉，如实标注。

> ~~`-SkipHeavy` 参数仍保留~~ —— **该参数已于 T-288 删除**。~~`-Only` 必须配 `-Quick`~~ —— **D-89 起废除该限制**：`-Only` 真跳过执行，可独立使用。

---

## 三、遗留项内部化

用户指令 ⑤：遗留问题由 AI 内部处理。规则：

1. 开发中发现的缺陷/待办，**不单独向用户汇报**，登记到 TASKS.md（类型=缺陷，状态=提出，来源写明发现场景）。
2. 每轮开发开始前，AI 先扫 TASKS.md 中 P0~P2 的缺陷项：能修则顺手修，不能修则在当前需求单"风险"节说明。
3. 用户只在 README"当前状态"看到汇总数字（如"已知缺陷 4 个"）。

---

## 四、脚本工具链

全部脚本零第三方依赖（PowerShell + Python 标准库）；唯 `build-installer.ps1` 需要本机装有 Inno Setup 6（打包工具，非 Python 包）。图标校验脚本 `gen-icon.py` 在 T-297 改为只校验后**不再需要 Pillow**。

> **脚本清单不在本文维护。** 唯一的全量清单是 `python tools/dev/sp.py list`——它**运行时扫描** `tools/` 下的 38 个脚本并各取一行摘要，永不腐化。
> 本节只列**需要知道用法细节的高频脚本**，不追求覆盖全部。
>
> **为什么改掉原来的"本文是脚本的全表"**（2026-12-14）：那句话是假的。当时本文列了 20 个，
> 实际有 38 个——`audit-branches.py` / `check-invariants.py` / `verify_*.py` 等 18 个从未登记。
> 判据：**"全表"这种声明必须能被机械校验**，而它没有执行点，所以必然腐化。
> 反向（表里有、文件不存在）当时是干净的，说明腐化只发生在"新增脚本时忘了补"。
> 与其补 38 行再腐化一次，不如把"全表"这个职责交给运行时扫描。

> **多数时候不需要读这一节。** 先跑 `python tools/dev/sp.py status`（现在在哪）
> 和 `python tools/dev/sp.py preflight`（能不能提交），两者给不出答案时再看
> [SCRIPTS.md](SCRIPTS.md) 的决策表（D-50：用户要求减少频繁查文档的 token 开销）。

| 脚本 | 作用 | 用法 |
|---|---|---|
| **`sp.py`** | **单一入口**（D-50）：`list` 列全部脚本（运行时扫描，含一行摘要）/ `status` 现在在哪 / `preflight` 提交前一次性核查全部静态门禁（**项数以脚本内 `GATES` 为准，此处不写死数字**——写死的数字没有执行点，必腐化） / `help <名>` 看某脚本完整说明 / `doctor` 自检扫描是否为真 | `python tools\dev\sp.py [list\|status\|preflight\|help\|doctor]` |
| `_cliargs.py` | 共享参数守卫（T-266）：未知参数报错退出 3，不再被静默当成路径 | 供其他脚本 `import`，不单独运行 |

| 脚本 | 作用 | 用法 |
|---|---|---|
| `build.ps1` | 设置 MSVC 环境 + cmake 构建 | `.\tools\dev\build.ps1 [-Config Release\|Debug]` |
| `build-installer.ps1` | 构建 Release → windeployqt 部署 → 裁剪无用组件 → Inno Setup 打包，产出 `dist\DeskMate-Setup-<版本>.exe` | `.\tools\dev\build-installer.ps1 [-SkipBuild]` |
| `gen-icon.py` | **只校验、不生成**（T-297 改职责）：检查 `ui/assets/deskmate.ico` 的尺寸档是否齐全（16/20/24/32/48/256），并打印各场景实际取哪一档。图标本体由设计稿直接替换，脚本不再绘制 | `python tools\dev\gen-icon.py`（退出码 1 = 缺档） |
| `selftest.ps1` | 构建 + 运行 `--selftest` + 断言。日志经 `--log <file>` 落盘（exe 是 GUI 子系统，stdout 无承载）。支持分级，见下节 | `.\tools\dev\selftest.ps1 [-Quick] [-Only E9,E11]`（`-SkipHeavy` 已于 T-288 删除） |
| `plan-tests.py` | **按改动推导该测什么**：读 git 改动 → 匹配 `RULES` 表 → 输出命中的断言与可复制命令。未命中规则的产品代码保守升级为全跑 | `python tools\dev\plan-tests.py` |
| `branch.ps1` | 创建/合并分支。脚本要求工作区**完全干净**（含未跟踪文件）。**Merge 成功后自动推送 GitHub**（D-71，见 2.3） | `-Action New -Id <T-###> -Slug <slug>` / `-Action Merge -Id <T-###> -Slug <slug> [-NoPush -NoPushReason "<理由>"]`（完整示例见[二、分支策略](#二分支策略)） |
| `new-task.ps1` | 需求单 + TASKS 条目 + 分支，一步到位 | `-Id <T-###> -Title <标题> [选项]` |
| `check-deps.py` | 分层依赖规则检查 | `python tools\dev\check-deps.py` |
| `check-invariants.py` | **代码不变量**（铁律 4/5/6 的机械门禁）：① 注册表只写 HKCU（写 HKLM 在开发机上照样成功、装到普通用户机器才失败）；② 无空 catch 块（吞异常的形状）；③ QML 无 `XMLHttpRequest`/`fetch`/`require`/`process.*`/`createQmlObject`（R8 只查 `http` 字面量，这些写法绕过它）。三条均可 100% 静态判定 | `python tools\dev\check-invariants.py` |
| `check-doc-sync.py` | 关联文档同步（断言编号 / 目录树 / 文档地图链接 / 门禁启用 / 任务可追溯 / 文档事实 / **孤儿文档** / **待办精简** / **需求单完整性** / 入口位置 / 图片引用 / **待确认告知**；**项数以脚本输出为准，此处不写死**——写死的数字没有执行点，必腐化）。第 7 项反向校验孤儿文档；第 8 项管待您处理 ≤60 行+禁止词；第 9 项管需求单五类信息（按语义判）；第 12 项管「待确认」任务必须在待您处理有对应条目（双向指针）；**[1] 校验断言编号连续性** | `python tools\dev\check-doc-sync.py` |
| `check-doc-facts.py` | 文档事实校验：散文里的数字（任务数/代码规模/交付条目/阅读项数）逐项比对台账与代码实况。由 `check-doc-sync.py` [6] 调用 | `python tools\dev\check-doc-facts.py` |
| `gen-html-docs.py` | 从 DELIVERY / TASKS / ROADMAP 生成根目录 `功能介绍.html` 与 `需求路线图.html`（D-16） | `python tools\dev\gen-html-docs.py [--check]` |
| `gen-flowchart.py` | 研发流程可视化（D-91）：流程定义唯一事实源在脚本内，手写 SVG 零依赖，生成总览+7阶段子图+HTML索引到根目录 `流程图/`；改流程重跑即最新 | `python tools\dev\gen-flowchart.py [--check]` |
| `check-no-console.py` | 验证不弹控制台：PE 头 `Subsystem` 静态判据 + `conhost.exe` 子进程判据 | `python tools\dev\check-no-console.py` |
| `check-single-instance.py` | 验证单实例：启两个实例，断言第二个 8s 内退出、首实例存活 | `python tools\dev\check-single-instance.py` |
| `hooks/pre-commit` | **提交门禁**（铁律 18）：check-deps + check-doc-sync + **check-ui-spec** + HTML 一致性 + **check-doc-rules 四规则**（D-96）+ 禁止入库文件 + 两项环境检查（读自测标记，**按内容指纹校验**）+ 暂存区文档校验 / 自测证据 | 自动；启用 `git config core.hooksPath tools/dev/hooks` |
| `hooks/commit-msg` | **分支约束门禁**：禁止在 main 直提（`MERGE_HEAD` 时放行合并）。**必须独立成钩子**——pre-commit 运行时提交信息尚未生成，无法识别 `[direct-main]` 豁免标记 | 自动 |
| `check-gate.py` | 流程门禁强限制：`branch` 拦 main 直提、`staged-docs` 校验暂存区内容、`selftest` 要求改产品代码时**自测覆盖的正是这份代码**（按内容指纹比对，不再按 HEAD/时效）、`digest` 输出当前工作区产品代码指纹 | `python tools\dev\check-gate.py {branch\|staged-docs\|selftest\|digest\|all}` |
| `check-command-table.py` | **命令协议表↔代码 对账**（T-961/D-83）：CommandChannel.cpp 命令集与 TESTING 协议表双向比对，漏登/多余即红 | `python tools\dev\check-command-table.py` |
| `check-doc-rules.py` | **文档更新四规则门禁**（T-979/D-96）：R1 流程图与定义一致 + 流程变更必联动重生成；R2 用户面三文档（功能介绍/需求路线图/README）只含结果性与当前状态（禁历史/变更过程词）+ 新功能必有功能条目；R3 任务卡「## 同步检查」四项逐项结论（「无需更新」须带原因）；R4 docs/todo 条目含问题与下一步 | `python tools\dev\check-doc-rules.py [--staged]` |
| `check-ledger-shard.py` | **台账分片标准门禁**（D-120/T-1002）：S1 归档分类不平铺 + S2 主表骨架完整（TASKS 9 列/D-xx 标题/DELIVERY ID）+ S3 长指令已分片带指针 + S4 归档指针可达 + S5 归档溯源回指 + S6 归档分类命名。**后期 AI 维护台账必须按此标准：历史正文进归档分类目录、主表留骨架+指针，内容不得散开** | `python tools\dev\check-ledger-shard.py .` |
| `shard-ledger.py` | **台账分片迁移工具**（D-120/T-1002，一次性基建）：把主台账长正文迁归档/任务卡，主表留摘要+指针。`directives` 迁指令落地过程、`tasks` 迁验收标准列、`delivery` 迁验证细节；`--dry-run` 预览 | `python tools\dev\shard-ledger.py {directives\|tasks\|delivery} [--dry-run]` |
| `archive-docs.py` | **历史文档归档工具**（D-120/T-1004）：已交付需求单/已交付历史任务卡/已完成 PLAN 整份迁 `docs/archive/` 分类目录，原位留索引指针，交叉引用自动同步。`requirements`/`tasks`/`plans`/`all`；未完成留外头 | `python tools\dev\archive-docs.py {requirements\|tasks\|plans\|all} [--dry-run]` |
| `deliver-task.py` | **任务交付状态自动回写**（D-120/T-1005）：`deliver T-###` 改任务状态为已交付并现算回写 GUIDE/README/TASKS 统计表全部数字（任务数/状态分布/交付计数），与 check-doc-facts 同口径，改完即过门禁；`sync` 只回写数字。**交付任务统一用它，不再手工抄 4 处数字** | `python tools\dev\deliver-task.py deliver T-###`（或 `sync`） |
| `sp.py ledger` | **按需聚合追溯**（D-120/T-1002）：分片后追溯某条指令/任务，一条命令聚合「主表摘要+归档/任务卡完整正文」，减少上下文摄入 | `python tools\dev\sp.py ledger D-xx`（或 `T-###`） |
| `tools/test/verify_web_read.py` | **网页直读真链路验证**（D-101/T-984；D-109/T-992 放开）：公网 https 随时真抓/私有IP拒绝/非http拒绝/无效URL拒绝 | `python tools\test\verify_web_read.py` |
| `tools/test/verify_web_search.py` | **站点检索+全网搜索真链路验证**（D-108/T-991；D-109/T-992）：search_site 未配令牌拒绝/配只读令牌默认即可搜/缺query缺host拒绝；web_search 未配Key拒绝/配Key经闸门/取数类B8；测后恢复 | `python tools\test\verify_web_search.py` |
| `tools/test/verify_rules_files.py` | **外部规则+本地读写真链路验证**（D-103/T-986）：默认路径/写入读回/..逃逸拒绝/目录不存在/命中含路径/未匹配列文件；测后恢复配置 | `python tools\test\verify_rules_files.py` |
| `check-guide-anchors.py` | **操作指引三锚点↔代码 对账**（T-965/D-84）：断言区/注入/组合根文件位置，指引写错即红 | `python tools\dev\check-guide-anchors.py` |
| `check-ui-spec.py` | **UI 设计规范 R1~R8**（T-256）：色值/字号/圆角字面量、原生 Button、缺光标、禁用模块、QML 网络 IO。零例外硬判（豁免只能写在代码行内 `// ui-spec-allow R<n>: 理由`） | `python tools\dev\check-ui-spec.py` |
| `check-scripts.py` | **脚本语法可解析**（T-260）：`tools/` 与 `installer/` 下全部 `.py`（`ast.parse`）/ `.ps1`（PowerShell `Parser::ParseFile`）/ `.sh`（`bash -n`）。只解析、不执行。为什么要它：`sync-github.ps1` 只在推 GitHub 时才跑，它语法坏了要等推的时候才知道——本轮真实踩过（PowerShell 双引号字符串里 `\"` 会提前结束字符串，后续 `<` 变成重定向符 → ParseException → 推送直接失败，而 12 项门禁全绿） | `python tools\dev\check-scripts.py` |
| `git_push_history.py` | **按真实 git 历史推送**（T-285，推荐；T-290 修好增量）：逐条重建提交，保留信息/作者/时间。**同步位置按内容指纹判断**（tree + 去末尾换行的信息 + 归一到 UTC 的时间），不再依赖 sha——GitHub 会剥掉提交信息末尾换行，导致远端 sha 永远不等于本地。靠本地 blob sha 去重上传，建 tree 时若缺 blob 会自然报错，因此**不做存在性探测** | `GH_TOKEN=... python tools\dev\git_push_history.py .`（加 `--verify` 只核对不推送、`--dry-run` 看清单） |
| `github_sync.py` | Git Data API 同步远端（底层）。**⚠ 只推快照、不带历史**，与上一行不要混用 | `GH_TOKEN=... python tools\dev\github_sync.py . -b main -m "..."` |
| `sync-github.ps1` | 一键同步 GitHub（自动发现代理端口 + 读仓库外令牌 + 推送前跑门禁 + `git push`）。**由 `branch.ps1 -Merge` 自动调用**（D-71）；也可单独跑 | `.\tools\dev\sync-github.ps1 [-DryRun\|-UseApi]`（`-Message` 已废弃） |
| `find-proxy.py` | **探测本机活着的代理端口**（T-292）。本机代理重启会换端口，而 `HTTPS_PROXY` 不跟着变，症状是 502 / SSL_read / 连不上——看起来像 GitHub 挂了。先 TCP 探通、再真实请求 `api.github.com/rate_limit` 确认能到 GitHub | `python tools\dev\find-proxy.py`（`--list` 列候选端口探测过程） |
| `tools/test/e2e_test.py` | E2E 黑盒测试（需沙箱外执行） | `python tools\test\e2e_test.py` |

---

## 五、完成定义（DoD）

一个任务"已交付"必须同时满足：

- [ ] 编译通过（**日常 Release 即可**；全量改名 / 架构改动 / 动构建图时加 Debug 双配置——selftest 默认 Release，双配置是条件项不是每次必做）
- [ ] `check-deps.py` 退出码 0
- [ ] `--selftest` 本次必跑集全 PASS，退出码 0（A 档恒跑；串行区/架构变更/发版须 `-Full` E1~E71 全量，D-89）
- [ ] 涉及交互的改动：`e2e_test.py` 对应用例 PASS（或 🤖 脚本就绪 + 拦截原因）
- [ ] TASKS.md 状态 → 已交付；DELIVERY.md 新增/更新条目；**用 `python tools/dev/deliver-task.py deliver T-###` 自动回写 GUIDE/README/统计表数字**（D-120/T-1005，不手工抄 4 处）
- [ ] **完成即归档**（D-120/T-1004）：已交付需求单/历史任务卡/完成 PLAN 用 `archive-docs.py` 归档、原位留指针；TASKS 验收列索引化（`shard-ledger.py tasks`）；`check-ledger-shard.py` S1~S9 全绿
- [ ] 关联文档已同步，提交门禁通过（pre-commit 自动执行全部静态门禁，项数以钩子为准不写死，铁律 17/18 + D-16）
- [ ] **`build-ninja\bin\` 是最新的**（构建过一次、可运行即可，见下方 §5.1）
- [ ] **开发分支已删除，本地只剩 `main`**（`branch.ps1 -Action Merge` 会自动删；手工合并时补跑 `python tools\dev\audit-branches.py --delete-merged --yes`）
- [ ] **已推送到 GitHub 且远端 main 与本地一致**（`branch.ps1 -Action Merge` 自动完成；`-NoPush` 跳过时必须在交付说明里写明原因与补推命令）

### 5.1 交付物口径：`build-ninja` 最新即可，**不每次打安装包**（D-72，用户 2026-12-15 明确）

用户原话：

> 「另外，不用每次打安装包啊，只需要每次将 `F:\桌面宠物\build-ninja` 产物变成最新的就行。」

| 场合 | 要做的事 | 不做的事 |
|---|---|---|
| **每次任务交付**（常规） | `.\tools\dev\build.ps1` 保证 `build-ninja\bin\DeskMate.exe` 与当前源码一致 | **不打安装包**（不跑 `build-installer.ps1`） |
| **用户要看效果** | 直接跑 `build-ninja\bin\DeskMate.exe` | 不需要为了"好看"去装一遍 |
| **发版 / 用户明确要求安装包** | 才跑 `.\tools\dev\build-installer.ps1`，并按 DELIVERY 的安装-卸载闭环复验 | — |

**为什么过去每次都打**：`build-installer.ps1` 里含 `windeployqt` + 裁剪 + Inno Setup，一轮 2~4 分钟，而它验证的是"装到别人机器上能不能跑"——这件事实测过一次（T-294/T-296 的完整安装→卸载闭环）就已经证明，**每次重复只是在重复证明同一个结论**。真正的日常风险是"代码改了但 `build-ninja` 里的 exe 还是旧的"，那只要构建就能消除。

**这条规则有执行点吗**：有——`build.ps1` 是每个任务的必跑步骤（阶段 4 门禁"编译通过"就是它），
而安装包只在发版时列入清单。**没有把"不打安装包"做成门禁**，因为它是否定式规则（管"没做什么"），
硬拦会产生"该发版却被拦"的假阳性；改为在本文档与 README 写明口径，交付汇报里如实说明用了哪种。


---

## 六、多AI协作规范（T-957 / D-82 制度化，源架构评审第四章规则 2/3/4/9）

> 多 AI 没有茶水间沟通，一切协调必须落在仓库里的显式契约上。本节四条规范
> 把「并行不互相覆盖、功能可拆卸、接口不漂移、质量有人复核」从口号变成卡点。
> 每条标注执行点；判断类规则如实标「靠自觉」（三级判定法，不假装是控制）。

### 规则 2 · 共享文件串行区

被所有任务触碰的共享文件划为**串行区**：同一时刻只允许一个任务修改，
或由编排者统一合并。并行分工的任务卡（`docs/dev/tasks/T-###.md`）不得把
串行区文件同时写进两个任务的 `paths_allow`。

**串行区清单**（新增共享文件须同步本表）：

| 文件 | 为什么是串行区 |
|---|---|
| `CMakeLists.txt` | 构建图，所有层/目标/依赖都在这 |
| `core/AppCore.cpp` | 组合根，所有扩展装配接线 |
| `app/Bootstrap.cpp` | 注入 + QML 上下文 + 窗口接线 |
| `docs/dev/TASKS.md` | 任务表，所有任务都要改状态 |
| `AI_WORK_GUIDE.md` | 唯一入口文档，当前状态表 |
| `docs/DIRECTIVES.md` | 决策台账，所有拍板都登记 |
| `docs/test/DELIVERY.md` | 交付清单，所有交付都回写 |

**执行点**：`check-task-card.py` 路径白名单（越界即拒）守任务卡边界——**T-962/D-83 起强制**：feature 分支提交必须有任务卡（new-task.ps1 自动生成骨架），无卡即拒，原渐进采纳 0 张卡空转已修；
串行区「同一时刻一个任务」靠编排者调度（判断类，**靠自觉**——无法静态判定
两个并行任务是否同时改了同一文件，合并冲突时 git 会拦）。

### 规则 3 · 新功能先回答四问

新功能进开发阶段前，需求单必须回答四问（写进需求单「架构四问」节，
模板见 `requirements/TEMPLATE.md`）：

1. **放哪一层**？（features/integration/core/platform/interfaces/app，见 ARCHITECTURE 依赖表）
2. **依赖谁**？（列出要 include 的层/模块，不得反向依赖）
3. **被谁依赖**？（谁会调用它，组合根在哪接线）
4. **如何整体删除**？（删目录 + 构建清单移除后全量编译仍通过——扩展性试金石，R5 的机械化形式）

**四问答不全不进阶段 4 开发。** 「如何删除」一问尤其重要：答不出来说明
耦合没理清，删一个功能要震动半个仓库就是架构债。

**执行点**：`check-deps.py` 在提交时验证依赖方向（问题 2/3 的机械子集）；
四问完整性属需求评审（阶段 2），**靠评审自觉**——脚本能验依赖方向，
验不了「想清楚没有」。

### 规则 4 · 显式契约先冻结

并行开发前，跨模块接口（纯虚类、信号签名、数据结构）**先评审冻结**，
双方对着接口与 Mock 各自开发。接口变更必须附**消费方清单**（grep 证据）
并通知全部消费方任务，不得静默改签名。

- 冻结产物：接口头文件（`interfaces/I*.h`）+ 需求单「接口约定」节。
- 变更流程：改接口 → `grep -rn "接口名" --include=*.cpp --include=*.h` 列消费方
  → 逐个通知/同步改 → 消费方清单写进变更记录。
- 三件套：纯虚接口 + 构造注入 + Mock 实现（集成层 IConnector/IHttpClient/
  ICredentialStore/IScheduler 是合格样板）。

**执行点**：`check-deps.py` 守依赖方向；消费方清单完整性属接口评审，
**靠自觉**（grep 能列消费方，但「有没有通知到」无法静态判定）。
隐式契约（QML 上下文属性/objectName/命令协议/信号接线/持久化格式）
另见 [IMPLICIT-CONTRACTS.md](IMPLICIT-CONTRACTS.md)，改动须同步守护断言。

### 规则 9 · 交叉评审制度化

**非平凡任务**（跨层改动 / 新增扩展点 / 改共享接口 / 架构整改）由另一个 AI
以独立视角评审，产出「质疑清单」，实现方逐条回应（修复或说明不修的理由），
结论进 DIRECTIVES 台账。评审重点不是代码风格，而是：

- 断言是否恒真（什么错误实现会让它失败？答不出即重写，规则 12）；
- 文档与代码是否一致（能力声明↔实现，B1~B5 门禁的语义补充）；
- 有没有把推断当约束（AI 自己的评估不得写成「用户要求」，D-36 教训）；
- 隐式契约有没有被碰（IMPLICIT-CONTRACTS 对应条目 + 守护断言）。

平凡任务（单文件文案订正 / 单测补用例 / 文档回写）可免交叉评审，
但实现方仍须自验 + 门禁全绿。

**执行点**：评审结论登记 DIRECTIVES（`check-doc-sync` 校验 D 编号不悬空）；
「是否真的找了另一个 AI 评审」属流程纪律，**靠自觉**——已有成功实例
（D-76 外部 AI 13 条质疑逐条修复、D-82 检查报告复核抓出 7 处遗漏），
证明收益显著，固化为常规卡点而非偶发。
