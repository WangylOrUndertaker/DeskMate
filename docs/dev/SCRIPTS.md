# 脚本手册 SCRIPTS

> **这份文档的目标是"不用读它"。**
> 判断某件事该跑什么，先试 `python tools/dev/sp.py status`（3 行）；提交前试 `python tools/dev/sp.py preflight`（一条命令）。
> 两者给不出答案时，才往下读。
>
> 全集清单**不在这里**——`python tools/dev/sp.py list` 运行时现算，永不腐化。本文只写"什么时候用哪个"。

---

## 〇、三条命令覆盖 90% 场景

```powershell
python tools/dev/sp.py status      # 现在在哪：分支 / 任务分布 / 自测新鲜度 / 待办数
python tools/dev/sp.py preflight   # 能不能提交：全部静态门禁一次跑完（项数现算，见脚本 GATES）
python tools/dev/sp.py list        # 有哪些脚本（现算，含一行摘要）
```

`sp.py help <脚本名>` 看某个脚本的完整说明。

**按需查文档 / 看任务**（不整读大文档，省 token）：

```
python tools/dev/sp.py doc WORKFLOW             # 路径/标题/规模 + 小节目录 + 开头摘要
python tools/dev/sp.py doc WORKFLOW 自测分级     # 只看含该关键词的那一节（省掉整篇）
python tools/dev/sp.py doc README                # 同上；名字可省 .md，重名时给出完整路径
python tools/dev/sp.py tasks --todo              # 未交付任务一行一条（按状态分组）
python tools/dev/sp.py tasks --todo 提出         # 只看某个状态的未交付任务
```

---

## 一、决策表：我要做什么 → 跑什么

**按"我要达到什么结果"查，不按脚本名查。** 人的问题从来不是"我该跑哪个脚本"。

| 我要…… | 跑 | 耗时 |
|---|---|---|
| 看现在项目的状态 | `sp.py status` | <2s |
| 想读某份文档但不想整篇读 | `sp.py doc <名> [小节]` | <1s |
| 看还有哪些任务没交付 | `sp.py tasks --todo [状态]` | <1s |
| 判断能不能提交 | `sp.py preflight` | ~4s |
| 编译 | `.\tools\dev\build.ps1` | 增量 ~10s |
| 改完代码验证逻辑 | `.\tools\dev\selftest.ps1 -Quick` | ~5s |
| **提交前**完整验证 | `.\tools\dev\selftest.ps1` | ~17s |
| 不知道改动影响什么 | `python tools\dev\plan-tests.py` | ~1s |
| 新建一个任务 | `.\tools\dev\new-task.ps1 -Id T-xxx -Title "..."` | ~2s |
| 开分支 / 合分支（**合并后自动推 GitHub**，D-71） | `.\tools\dev\branch.ps1 -Action New/Merge ...` | ~1s（+5s 推送） |
| 看哪些分支能删 | `python tools\dev\audit-branches.py` | ~1s |
| 删掉已合并分支 | `python tools\dev\audit-branches.py --delete-merged --yes` | ~2s |
| 核对远端有没有我的代码 | `python tools\test\check_remote.py` | ~3s |
| 单独补推 / 排查推送问题 | `.\tools\dev\sync-github.ps1`（演练加 `-DryRun`） | **3.5~8 秒**（git push，T-291 起） |
| 推送报 502 / SSL_read / 连不上 | `python tools\dev\find-proxy.py` | ~2s |
| 改了 TASKS/DELIVERY/ROADMAP 的表格 | `python tools\dev\gen-html-docs.py` | ~1s |
| 截图核对主窗四页 | `python tools\test\capture_shell.py` | ~8s |
| 截图核对提醒横幅 | `python tools\test\capture_reminder.py` | ~10s |
| 放大看截图某个角落 | `python tools\test\crop_png.py <png> x y w h` | ~1s |

---

## 二、什么时候必须停手，不许自己猜

三条硬边界。越过它们做的事**无法由自测发现**，只能靠用户。

| 情况 | 为什么必须停 |
|---|---|
| 要动 `ui/qml/*.qml` 的视觉 | 只允许按 `docs/design/UI-DESIGN-SPEC.md` 改；改规范本身要用户拍板（D-44） |
| 要推远端 | **不再需要停手**——合并到 main 后自动推（D-71）。但推送失败时不要靠猜：先 `find-proxy.py` 看端口，再决定 `-UseApi` |
| 用户说"举个例子" | 那是说明，不是需求（D-32，代价是删掉整轮代码） |

---

## 三、门禁的执行点（为什么不用手动跑）

静态门禁**不是靠自觉**，是钩子里的硬拦截。所以下面这些**正常情况下不需要单独跑**：

| 门禁 | 何时自动跑 |
|---|---|
| `check-deps` / `check-doc-sync` / `check-ui-spec` / `check-scripts` / `check-intent-coverage` / `check-capability-sync` / `check-command-table` / `check-guide-anchors` / `check-task-card`（强制）/ HTML 一致性 | `git commit`（pre-commit）|
| `push_gate`（同源 GATES） | `git_push_history.py` 真推送前（API 直传路径，T-956）|
| 分支约束（不许 main 直提） | `git commit`（commit-msg）|
| 自测指纹与产品代码一致 | `git commit`（读 `build-ninja/.selftest-passed`）|
| 同上全部 + 额外两项 | `sync-github.ps1` 推送前 |

**只有两种时候需要手动跑**：① 想在提交前先知道结果；② 门禁本身刚被改过。两种都用 `sp.py preflight`。

**远程兜底（T-944）**：`.github/workflows/ci.yml` 在每次 push/PR 到 main 时自动跑同一批
静态门禁（纯 Python，无需 Qt）。本地钩子被 `--no-verify` 绕过时，CI 仍会拦。

---

## 四、扩展约定（新增脚本时照此办）

1. **docstring 第一段第一句**写清"干什么"，`sp.py list` 靠它生成摘要（≤78 字）。
   PowerShell 脚本用首行 `# ...` 注释。
2. **退出码统一**：0 通过 / 1 不通过 / 2 无法执行 / 3 参数错误。
3. **不接受未知参数**。脚本只读一个可选位置参数（根目录）时，用 `_cliargs.reject_unknown()` 守卫——
   否则 `--quiet` 会被当成路径（T-266 实测：报"找不到 QML 目录：F:\--quiet\ui\qml"，
   看起来像产品缺陷，骗走了排查方向）。
4. **不要往本文加命令清单**。加了就有两处要同步，第二处一定腐化。
   本文只加"决策行"（我要做什么 → 跑什么）。

---

## 五、为什么不是"一份更全的清单文档"

用户的原话是矛盾的：**要少查手册，但手册是唯一知道有哪些脚本的地方**。
"写得更全"解决不了它——越全越贵。所以拆成两半：

- **决策树（本文，稳定、短）** —— 人的意图在这里翻译成命令；
- **命令清单（`sp.py list`，易变、零成本）** —— 脚本自己说的，永远最新。

同一事实只维护一处，且**易变的那一半不占上下文**。