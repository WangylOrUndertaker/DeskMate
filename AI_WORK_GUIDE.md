# AI 协作工作指南（AI Work Guide）

> **这是 AI 接手本项目的唯一入口文档。** 用户把项目交给新的 AI 时，**只发这一个文件**。
> 你从这一篇出发，按 §〇 的阅读顺序逐层展开，就能完整掌握项目：它是什么、现在做到哪、
> 下一步做什么、规则是什么、坑在哪。
>
> 本文档目标：**无需用户逐步指挥，AI 可按本标准独立执行开发任务**。
> 配合 [WORKFLOW.md](docs/dev/WORKFLOW.md)（研发流程）、[ARCHITECTURE.md](docs/dev/ARCHITECTURE.md)（架构）、[DELIVERY.md](docs/test/DELIVERY.md)（交付标准）、[TESTING.md](docs/test/TESTING.md)（测试方法）、[DIRECTIVES.md](docs/DIRECTIVES.md)（用户指令台账）使用。
>
> **读这份文档的第一件事**：跑 `python tools/dev/sp.py status` 看现在在哪，跑 `python tools/dev/sp.py preflight` 看门禁是否全绿。两条命令能省掉大量读文档的时间（D-50）。

---

## 项目速览（先看这 20 行，再往下读）

**DeskMate 是一个 Windows 桌面办公助手。** 形态是**常驻主窗 + 托盘**：左侧导航切换四页（对话 / 待办 / 功能 / 设置），关窗最小化到托盘不退出，能聊天（AI 文字对话）、设待办提醒、连飞书查考勤/待办/日程。

> ⚠ **两处"能力在、入口不在"的现状**（改主窗时的未迁移项，不是文档写错，别当缺陷重报）：
> ① **AI 对话发图**：C++ 侧多模态与 `ChatPanel.qml` 都有，但**对话页 `ChatPage.qml` 没有图片入口**（`grep image ui/qml/pages/ChatPage.qml` 为空）；
> ② **飞书凭证配置**：`FeishuSetupCard.qml` 只挂在 `FeatureManual.qml`，而那个独立窗口没有实例化点。
> 两者都已记入 `docs/todo/待您处理.md`。

- **产品定位是办公助手，不是玩具**。表现形态、外部系统（WorkBuddy/飞书）都可替换；内核与集成框架要保持稳定。
- **宠物形态已整体删除**（T-286 改为主窗，T-288 删代码与素材）。看旧文档时若遇到"桌宠 / 卡通猫 / 拖拽宠物 / 情绪动画"，那是**历史记录**，不代表当前产品——先看本章的目录树与 `ui/qml/pages/`。
- 能做什么 → 根目录 [`功能介绍.html`](功能介绍.html)（**脚本生成，不要手改**）；接下来做什么 → [`需求路线图.html`](需求路线图.html)（同样脚本生成）

**六层单向依赖**（只能向下，禁止反向）：

```
表现层  ui/qml                        ← QML 视图：MainWindow + pages/ 四页
能力层  features/<name>/              ← 一功能一目录：workbuddy / todo / conversation / feishu
集成层  integration/                  ← 大模型、HTTP、凭据、调度、飞书（只实现接口）
内核    core/                         ← 生命周期、主窗外壳（AppShell）、设置、事件总线、扩展管理
契约    interfaces/                   ← 纯虚接口，不依赖任何实现
平台层  platform/                     ← Win32：置顶、穿透、自启、单实例、无边框拖动
```

`core/` 里绝不能出现 `#include "features/..."`——内核需要外部能力时由组合根 `app/main.cpp` 注入，由 `check-deps.py` 自动校验。

**当前状态**（数字由 `check-doc-facts.py` 自动校验，改代码后必须同步，否则提交被拒）：

| 维度 | 现状 |
|---|---|
| 版本 | **v0.4.0**（`CMakeLists.txt` 的 `project(VERSION)` 是唯一事实源） |
| 任务表 | 见 `docs/dev/TASKS.md`（`python tools/dev/sp.py status` 会打印分布） |
| 交付清单 | 见 `docs/test/DELIVERY.md`（哪些 ✅、哪些 🤖 待沙箱外执行） |
| 自动化断言 | **E1~E20**，全 PASS、退出码 0 |
| 分支 | `main`。**交付即推送**：合并到 main 后自动同步远端（D-71），本地与远端保持一致是正常状态 |

**这个项目最特殊的一点**：它的核心不是代码，是**流程的可执行性**——每条规则都有执行点（脚本/门禁），每个交付都有自动化证据，每个决策都有台账。所以下面 §一 的铁律不是"建议"，是**门禁会拒收的硬约束**。

---

## 〇、接手阅读顺序（必读，按此顺序）

> **这是全项目唯一的阅读顺序表。** 其他文档（README、检查清单）都指向这里，不再各写一份。
> **本文就是入口**：用户把项目交给新 AI 时只发这一份，剩下的从下表展开。
> 表中**顺序即优先级**，表**带链接的共 12 项**、加起来约 40 分钟。别跳。
> 第 0 行是本文自身、第 8 行是本文余下部分，这两行不产生跳转。
> **一个例外**：5b `SCRIPTS.md` 是"备用"不是"必读"——先跑 `sp.py status` / `sp.py preflight`，
> 它们给不出答案时才去看它（见 D-50：用户要求减少频繁查文档的 token 开销）。

| 顺序 | 文件 | 读什么 |
|------|------|--------|
| 0 | （本文，不需要再跳转） | 项目是什么 → 当前状态 → 铁律 → **用户边界（§一之二）** → 流程 → 坑。**本文自包含**，读完就能开工 |
| 0b | [AI 接手总纲](docs/handoff/AI-接手总纲.md) | **补充视角**（不是必读）：同一批信息的另一种组织方式，讲"哪些已经做完别重做""哪些还没做别当缺陷报""三种把用户话说错的形态"。**与本文冲突时以本文和代码为准** |
| 1 | [DIRECTIVES.md](docs/DIRECTIVES.md) | 用户下过的全部指令和偏好——理解"为什么是现在这个样子" |
| 2 | [ROADMAP.md](docs/dev/ROADMAP.md) | 产品定位声明与优先级总览——理解"我们要去哪" |
| 3 | [TASKS.md](docs/dev/TASKS.md) | 任务表——找状态为"排期"或"开发中"的条目，那就是你的工作 |
| 4 | [ARCHITECTURE.md](docs/dev/ARCHITECTURE.md) | 分层规则与集成层接口——决定代码放哪一层 |
| 4b | [UI-DESIGN-SPEC.md](docs/design/UI-DESIGN-SPEC.md) | **改任何 QML 视觉之前必读**：唯一视觉事实源（软贴纸风的三条铁律、色板/字阶/圆角/按钮四态、R1~R7 可脚本检查的硬规则）。与本文冲突时以规范为准。**不读就会凭感觉改 UI**——那正是 T-250 一轮改造前的状态 |
| 5 | [WORKFLOW.md](docs/dev/WORKFLOW.md) | 七阶段研发流程、分支策略、自测分级、脚本全表——决定怎么推进 |
| 5b | [SCRIPTS.md](docs/dev/SCRIPTS.md) | **决策表**："我要做什么 → 跑哪条命令"。**只在 `python tools/dev/sp.py status` / `preflight` 给不出答案时才查**——它是备用，不是必读。脚本清单不必读文档：`python tools/dev/sp.py list` 运行时现算 |
| 5c | [PROCESS-CHECKLIST.md](docs/dev/PROCESS-CHECKLIST.md) | 责任矩阵与"什么时候需要用户出面" |
| 6 | [DELIVERY.md](docs/test/DELIVERY.md) | 当前交付状态——哪些 ✅、哪些 🤖 待沙箱外执行 |
| 7 | [TESTING.md](docs/test/TESTING.md) | 怎么验证（selftest 断言 / E2E 脚本 / 命令通道协议） |
| 7b | [待您处理.md](docs/todo/待您处理.md) | 当前有哪些事必须用户出面（拍板 / 沙箱外测试 / 说要不要推 GitHub）——交付后要更新它 |
| 8 | 本文余下部分 | 铁律、工作量标准、操作手册 |

读完后应能回答：项目是什么、现在做到哪、下一步做什么、怎么验证、代码放哪一层、按什么流程交付。

---

## 接手后第一件事（照这个顺序做，5 分钟对齐）

```powershell
1. python tools\dev\sp.py status        # 现在在哪：分支 / 任务分布 / 自测新鲜度 / 待办数
2. python tools\dev\sp.py preflight     # 门禁是否全绿（项数以 sp.py 的 GATES 为准，一次跑完）
3. .\tools\dev\selftest.ps1             # 确认基线是绿的：E1~E20 全 PASS、退出码 0
4. 打开 docs\todo\待您处理.md            # 有哪些事在等用户（别去问用户，先看这里）
5. 打开 docs\dev\TASKS.md                # 找状态"排期"/"已评审"的任务
   - 有 → 一行告知用户"认领 T-### <标题>，验收标准：<...>"，然后走 §二 的五步
   - 没有 → 问用户下一个需求（**这是唯一主动找用户的时机**）
```

然后按 §〇 的顺序把 12 项读完（约 40 分钟）。**别跳**——跳过的那一项，通常就是别人返工的原因。

---

## 一、项目铁律（不可违反）

1. **交付前必须自验**。任何功能改动，交付前必须跑通对应的自动化自检或截图验证。禁止"代码写完就说完成"。
2. **需求与交付分离，各一个事实源**。需求（要做什么、优先级）只记录在 `TASKS.md`；交付状态（做完了没有、怎么证明）只记录在 `docs/test/DELIVERY.md`，且必须通过任务 ID 引用 TASKS.md。同一需求不得在两处各写一份描述。
3. **内核零 WorkBuddy 依赖**。`core/` 目录不得出现 `#include "features/workbuddy/..."`。任务数据一律经 `CapabilityBus`。
4. **QML 零业务逻辑**。QML 只做布局和属性绑定；状态判断、数据转换、持久化全部在 C++。
5. **不吞错误**。文件读写失败、解析失败要有日志或降级处理，不得静默失败。
6. **保护用户数据**。数据库只读打开（URI 模式）；设置写入用 QSaveFile 原子写；注册表只写 HKCU。
7. **交付即推送 GitHub（D-71）**。合入 `main` 即等于同步远端——`tools/dev/branch.ps1 -Action Merge` 成功后**自动调用** `sync-github.ps1`，不需要任何人开口。理由已经量化：`git push` 实测 3.5~8 秒（T-290/T-291 修完前是 4~5 分钟的 API 全量），推送成本低到不值得为它设计一套"什么时候推"的判断。**"不推"因此成了一个需要理由的例外**：`-NoPush` 必须配 `-NoPushReason`（≥6 字，铁律 20）。见"七、GitHub 同步"。

   > 历史：D-38（2026-12-12）曾规定"默认不推、只在用户明说时推"，那是因为当时每次推送要 4~5 分钟。**该前提已被 T-290/T-291 消除，D-71 取代 D-38。**
8. **指令必须登记**。用户每下达新指令，执行前先登记到 `docs/DIRECTIVES.md`，执行后更新落地状态。禁止口头接受指令不留痕。
9. **Plan 先行，独立评估，再执行**。用户指令可能考虑不全面。任何非平凡任务（新功能/重构/改名/架构调整）必须：① 先写 Plan（步骤、影响面、验证方式）；② 以独立视角评估 Plan 的合理性（完整性、遗漏风险、副作用），把评估结论写进 DIRECTIVES.md 对应条目；③ 再执行。禁止拿到指令直接动手。
10. **改动必须完整**。一个改名/重构必须覆盖所有涉及面：代码标识、配置、文档、用户机器上的持久化状态（注册表/配置文件）、历史遗留值。以"不区分大小写 grep 清零"作为完整性证据，不以肉眼检查为准。
11. **测试自动化，零人工测试**。用户只负责体验和提建议，不承担测试劳动。所有验证场景必须想方设法自动化（自检模式、快照、E2E 脚本、Win32 API 断言）。"人工确认"不是可接受的交付状态——确实无法在开发沙箱内自动化的项（如外部进程输入注入被安全策略拦截）必须在 DELIVERY.md 中以 🤖 标注**脚本已就绪 + 被拦截的具体原因 + 用户一键执行命令**，不得回退为"待人工确认"。
12. **析构顺序即正确性**。QObject 子对象按**创建顺序**销毁（`deleteChildren` 正序遍历），不是逆序。任何持有其他子对象裸指针的对象，都必须在 `AppCore::~AppCore()`（派生类析构体，子对象尚未销毁时）显式解除引用。扩展必须实现 `IFeature::shutdown()`。验证标准：`--selftest` 退出码必须为 0，非 0 即为缺陷。
13. **对用户只汇报三件事**。用户只对需求负责，不对过程负责。汇报只包含：响应了哪条需求、交付结果（做成什么 + 验证结论 + 产物位置）、无法解决的疑问。过程、调试细节、改动清单留在 docs 与 git 记录中，不向用户展开。（铁律 15 补充：交付后另附"验收步骤"，见下。）
14. **流程文档自动产出，不等用户开口**。每个开发阶段必须同步产出对应文档（需求单、评审记录、架构变更、测试断言、交付条目），文档是流程的副产物而非用户的请求。用户"一般不看文档"不等于"不需要文档"——文档的受众是接手的 AI。每个阶段结束前对照 [PROCESS-CHECKLIST.md](docs/dev/PROCESS-CHECKLIST.md) 第三章自检，缺一不得进入下一阶段。
15. **认领即告知，交付附验收**。AI 认领任何新任务（含缺陷）时，须先用一行告知用户：认领了哪个任务、标题、验收标准是什么——用户不应在事后才知道 AI 在做什么。交付汇报在"需求 / 交付结果 / 疑问"三段之外，**必须附"验收步骤"段**：用户按步骤操作即可亲眼确认结果（例如"点右上角关闭，窗口应缩进托盘；再点托盘图标，应回到前台且还是刚才那一页"），不以自动化证据替代用户体验。
16. **需要用户做的事，集中写在 `docs/todo/待您处理.md`**。凡是 AI 做不了、必须用户出面的事（同步 GitHub、沙箱外跑测试、提供凭证、拍板决策），一律登记到该文件，按"需要操作 / 需要拍板"分组，每项附一键可复制的命令或明确的决策问题，不写技术细节。汇报时只需告诉用户文件位置，不在对话里展开。用户处理完即删除对应条目；技术性待办仍只在 TASKS.md，不得混入该文件。
    **这条有门禁**（`check-doc-sync.py [8]`，2026-12-14 用户要求补上）：判据是 ① 全文 ≤60 行；② 正文不出现开发过程词（根因/教训/自测/断言/门禁/编译/重构/提交号/「我一开始」/「第 N 次」）与独立出现的任务编号。
    用户原话是 **"这个文件目的是处理我需要做的东西，你这个文件里包含了很多开发过程，这个很杂乱……不要将这个文档做的大而全，需要关键和精确"**——他是在纠正我：我把"我做了什么、错在哪、为什么"都写进去，那些内容对写的人有表达欲，对读的人全是噪音。**222 行 → 31 行。**
    **为什么值得做成门禁**：这个文件的天花板由"读者的耐心"决定，而读者的耐心不会在代码里留下痕迹。不设上限，下一轮我又会往里加。
17. **关联场景必须同步修改**。任何新增/删除/改名都不是孤立改动，必须同步所有"引用它"的地方。最小关联清单（按改动类型对照）：**新增目录** → README 目录树、本文第八章目录归属表；**新增/修改 selftest 断言** → TESTING.md 断言表、WORKFLOW/PROCESS-CHECKLIST 门禁中的断言编号、README 当前状态、`selftest.ps1` 范围；**新增文档** → 至少被一份主手册（README / DIRECTIVES / 本文 / PROCESS-CHECKLIST）链接引用，AI 必读的再加进 §〇 阅读顺序表；**新增脚本** → 无需登记清单（`sp.py list` 运行时扫描，自动出现）；但必须写 ≥8 字摘要，并在 WORKFLOW 脚本表补一行**如果它属于高频用法**；**新增命令通道协议** → TESTING.md 协议节、本文第 4 步自验表。提交前执行 `python tools/dev/check-doc-sync.py` 自动校验，不得以"我记得改过了"为准。
18. **规则必须带执行点，否则不算落地**。本项目出现过"规则写进文档、但实际没照做"（D-15）：文档是靠记忆去读的，长任务或上下文压缩后，"去对照清单"这一步最先被跳过。因此：① 任何能自动判定的规则，必须做成脚本并接入**提交门禁**（`tools/dev/hooks/pre-commit`），让它物理上无法被跳过，而不是写进清单等人执行；② 不能自动化的规则（汇报格式、Plan 先行等判断类）要如实归入"靠自觉"一类，新增此类规则时必须说明为何无法自动化；③ **今后每新增一条铁律，必须同时给出它的执行点**（接入哪个脚本/门禁，或注明"靠自觉 + 原因"），没有执行点的铁律不予登记。执行点对照表见下表。
19. **新增文档必须被主手册引入，否则等于没写**（D-45）。文档的价值取决于"下一个 AI 会不会读到它"。写在 `docs/` 里但没有任何主手册链接的文档，实际效果与不存在相同——T-250 产出的 `UI-DESIGN-SPEC.md`（"唯一视觉事实源"）就漏在这条上：全仓只有三处任务台账提到它，阅读顺序表里没有，于是读完 40 分钟清单的 AI 依然不知道有这份规范。判据由脚本执行：`check-doc-sync.py [7]` 要求 `docs/` 下每个 md 至少被 README / DIRECTIVES / AI_WORK_GUIDE / PROCESS-CHECKLIST 之一链接引用（`requirements/`、`handoff/` 由台账索引，豁免）。
20. **豁免必须留痕，否则不算豁免**（D-46，2026-12-13 用户要求）。用户原话：**"就要做成硬性限制，不需要给我们开发中太多自定义的空间"**。任何"允许这一次例外"的开关（环境变量、`-Skip*` 参数、白名单条目、行内标注）都必须同时给出**可被第三方读到、可被事后审计**的理由，否则脚本直接拒绝执行：
    - `check-ui-spec.py`：行内 `// ui-spec-allow R<n>: 理由`，写在被豁免那一行或紧邻上一行；**不接受"整段豁免"**（那等于整段免检）。
    - `check-gate.py`：`DESKMATE_SELFTEST_OK=1` 必须配 `DESKMATE_SELFTEST_REASON`（≥6 字）；`DESKMATE_ALLOW_MAIN_COMMIT` 同理。
    - `sync-github.ps1`：`-SkipGate` 必须配 `-SkipGateReason "<≥6 字>"`。
    **为什么这条值得成为铁律**：一个可以静默按下的开关等于没有门禁——按下的成本是零，事后也查不到谁按的、为什么。判据是"这个开关被按下时，有没有第二个人能知道原因"，不是"这个开关存不存在"。
22. **写文档只写关键点，流水账不要**（D-73，2026-12-15 用户要求）。用户原话：**"我们只看关键点，流水账内容不需要，但是关键点都需要保留，不能遗漏。另外没有用的文档删掉就行。"** 这条覆盖**所有**文档，包括给用户看的 `README.md` / `功能介绍.html` / `需求路线图.html`。

    **三档处理**（按信息性质分，不按文件长短）：
    - **必须一条不改**：门禁、流程约束、踩坑得出的长期技术结论、执行点。这类"具体"不是"冗长"，压掉等于拆门禁。
    - **只留三样**：过程性内容（谁先猜了什么、试了几次、错在哪）→ **关键节点 + 结果 + 一句硬约束**。
    - **只留一行**：已被推翻的方案 → **结论 + 为什么推翻**，不写推翻过程。

    **两条判据**（判断某段该不该留）：
    - 问「删掉它，后来人会不会重犯同一个错」——会就留，不会就删。
    - 问「这是索引还是叙述」——哪个功能是哪个任务做的、哪个断言覆盖哪个页面，**必须留一处**，否则删除等于丢功能；纯叙述删。

    **为什么必须做成铁律**：文档的读者是下一个 AI 和他的上下文窗口。上下文被流水账占满时，最先被丢掉的恰好是门禁条款——**冗长不是风格问题，是会让规则失效的结构问题**。反过来，删过头会让人重犯已解决的错，所以"关键点不能遗漏"和"流水账不要"是同一条的两面，不能只执行一半。

    **执行点**：靠自觉 + `check-doc-facts.py` 兜数字（任务数/交付条目/代码规模/版本号无法被删错而不报错）；文件级去留由 AI 评估后报用户确认（无机械判据——"这份文档还有没有用"是判断，不是规则）。

    > 落地示例（T-299）：三份台账压掉 60%~81% 的过程叙事，73 条指令与 121 条任务一条不删；已交付需求单 19 份删除，功能记录收进 `ROADMAP §4.1`。
21. **重复的事必须脚本化，脚本必须能被直接发现、直接调用**（D-50，2026-12-13 用户要求）。用户原话：**"频繁的 ai 交互太消耗 token 了，你把能直接脚本化的东西，都脚本化吧……你可以写一个手册，但是需要注意，避免频繁查询手册，我感觉这个也是个消耗。"**
    三个要求，缺一不可：
    - **该脚本化的不许留给人做**。判据：一件事如果步骤固定、判据机械，就不该每一次都靠 AI 现想、现拼命令。
    - **脚本必须能被直接发现**：单一入口 `python tools/dev/sp.py`（`list` / `status` / `preflight` / `help <名>`）。清单**运行时扫描**、不落盘——落盘就是第二处要同步、迟早腐化的地方。
    - **查手册不能成为新的开销**。这是最容易被做错的一条：写一份更全的手册解决不了它，手册越全读一遍越贵。正解是**把判断下沉到脚本**（`sp.py preflight` 一条命令回答"能不能提交"，判据在脚本里、不占上下文），文档只留一张短的决策表 `docs/dev/SCRIPTS.md`（"我要做什么 → 跑什么"）。**判据下沉到脚本 = 判据不占 token。**
    **门禁**：`check-scripts.py` 第二段强制两条机械判据——① 每个脚本有 ≥8 字摘要（否则"有脚本但没人知道它能干什么"）；② 读 `sys.argv` / `param()` 的必须带参数守卫。**为什么这条能做成门禁**：这两项都是 100% 可静态判定的，与 D-46 同源——判断一条规则该不该做成门禁，不看它重不重要，看它能不能被机械判定。

**铁律执行点对照表**（每条规则靠什么保证——"靠自觉"的是已知弱点，不是控制）：

| 铁律 | 执行点 | 类型 |
|---|---|---|
| 1 交付前自验 / 12 析构顺序 | `--selftest` 退出码 0（selftest.ps1 断言） | 自动 |
| 2 需求与交付单一事实源 | check-doc-sync [5] 校验已交付任务的来源可追溯 | 半自动 |
| 3 内核零依赖 / 六层单向依赖 | `check-deps.py` → 提交门禁 [1] | 自动 |
| **4 QML 零业务逻辑** | `check-invariants.py [3]`（`XMLHttpRequest`/`fetch`/`require`/`process.*`/`createQmlObject`）+ `check-ui-spec.py` R8（网络 IO）→ 提交门禁 [1b]/[2b] | 自动 |
| **5 不吞错误** | `check-invariants.py [2]`：空 `catch (...) {}` 块即 FAIL（块内只有注释视为已留痕） | 自动 |
| **6 保护用户数据** | `check-invariants.py [1]`：注册表只写 HKCU（HKLM/HKCR/HKEY_USERS 即 FAIL）；原子写与只读数据库由代码评审 + E17/E6 断言覆盖 | 半自动 |
| 7 交付即推送（D-71） | **`branch.ps1 -Action Merge` 成功后自动调用 `sync-github.ps1`**（合并 → 删分支 → 推送，一步做完）；`sync-github.ps1` 自身仍强制先跑门禁（D-20：不让推送成为绕过门禁的暗道）；`-NoPush` 必须带 ≥6 字理由 | 自动 |
| 8 指令必须登记 | check-doc-sync [5]：已评审/开发中/已交付任务的来源列必须能追溯到真实存在的 D-xx 或 REQ-xxx（写「AI 建议」的除外） | 自动 |
| 9 Plan 先行 / 10 改动完整 | — | 靠自觉（**判据是"有没有先想清楚"，用"存在 PLAN-*.md"来判会退化成形式主义**；改动完整性由 check-doc-sync 关联校验覆盖） |
| 11 测试自动化 | `--selftest` 覆盖 + DELIVERY 中 🤖 标注规范 | 半自动 |
| 13 三段式汇报 / 15 认领即告知 | — | 靠自觉（发生在对话里，不进仓库，物理上无法静态判定） |
| 14 文档自动产出 / 17 关联改动同步 | `check-doc-sync.py` → 提交门禁 [2] | 自动 |
| **19 新增文档必须被主手册引入** | `check-doc-sync.py [7]` 孤儿文档检测 → 提交门禁 [2] | 自动 |
| D-27 文档事实一致（散文数字不脱节） | `check-doc-facts.py` → `check-doc-sync.py` [6] → 提交门禁 | 自动 |
| 16 用户待办集中 | `check-doc-sync.py [8]`：≤60 行 + 不许出现开发过程词/任务编号 | 自动 |
| **WORKFLOW 阶段 1「需求单 8 字段」** | `check-doc-sync.py [9]`：每份需求单必须含背景/目标/验收/边界/风险五类信息（**按语义判，不按标题格式**——实测按章节号判会误报 2 份其实齐全的单子） | 自动 |
| 18 规则必须带执行点 | `check-doc-sync.py` [4] + selftest.ps1 自动启用 hooksPath + **sync-github.ps1 同步前门禁** | 自动 |
| **UI 视觉规范（D-44 R1~R8）** | `check-ui-spec.py` → **4 个执行点**：提交门禁 [2b] / sync-github [2b] / selftest（`-Quick` 也跑）/ `check-gate.py staged-docs`。零例外硬判（例外只能写在代码行内，见铁律 20） | 自动 |
| **20 豁免必须留痕**（D-46） | `check-ui-spec.py` 的行内 `// ui-spec-allow`；`check-gate.py` 的 `DESKMATE_SELFTEST_REASON` / `DESKMATE_ALLOW_MAIN_COMMIT_REASON`；`sync-github.ps1` 的 `-SkipGateReason`——**三处都强制理由 ≥6 字，缺理由即拒绝执行** | 自动 |
| **脚本语法可解析**（T-260） | `check-scripts.py` → 提交门禁 [2c] / sync-github [2c] / selftest。**判据：语法错误是 100% 可自动判定的**，包括那些极少被执行到的脚本——`sync-github.ps1` 一年只跑几次，它坏了要等推的时候才知道 | 自动 |
| **21 脚本必须能被发现、能正确调用**（D-50） | `check-scripts.py` 第二段：① 每个脚本有 ≥8 字摘要（`sp.py list` 靠它，否则"有脚本但没人知道它能干什么"）；② 读 `sys.argv` 或 `param()` 的必须带参数守卫（argparse / `_cliargs` / 显式 `return 3` / `[CmdletBinding()]`）——否则未知参数被静默吞掉 | 自动 |
| **断言表编号连续** | `check-doc-sync.py [1]`：编号必须是 1..max 的连续整数。只比最大值查不出"中间少登一条"——E18 曾漏登而 8 项门禁全绿 | 自动 |
| D-16 HTML 文档实时维护 | `gen-html-docs.py --check` → 提交门禁 [4] + selftest.ps1 | 自动 |
| **22 写文档只写关键点**（D-73） | 靠自觉 + `check-doc-facts.py` 兜数字（**无机械判据**：「这段该不该留」是判断，不是规则；强行做成"字数上限"会逼人把门禁条款也删掉）。文件级去留由 AI 评估后报用户确认 | 靠自觉（原因如上） |

> **2026-12-14 的改造**（用户："我们之前制定的规则是否都可以按预期执行……我们只是需要进行强门禁"）：
> 铁律 4/5/6 原先标为「靠自觉」，复核后发现**三项都是 100% 可静态判定的**，于是做成 `check-invariants.py`。
> 判断一条规则该不该做成门禁，**不看它重不重要，看它能不能被机械判定**（D-46）——
> 反过来，铁律 9/13/15 仍然留在"靠自觉"，不是因为不重要，而是因为它们的判据在对话里、不在仓库里。

> **D-20 教训（必须记住）**：本项目日常不走 `git commit`，而用 Git Data API 直传远端。`pre-commit` 只对 `git commit` 生效——**所以在给 `sync-github.ps1` 补上"同步前门禁"之前，所有"提交门禁"对真实提交路径从未生效过**。任何新增的"靠门禁保证"的规则，都要确认它同时接入两条路径：`git commit` 钩子 **和** GitHub 同步脚本。

---

## 一之二、用户边界（比铁律更容易违反的一类，因为它们是"没说出口的要求"）

> 铁律是"用户明说要你遵守的"；这一节是**"用户没明说、但违反了会被当场批评"的**。
> 它们全部来自真实事故，代价可从"删掉整轮代码"到"用户重新填一次密钥"。
> **阅读顺序表第 0 行说本文含"用户边界"，指的就是这一节。**

| # | 边界 | 为什么（真实代价） |
|---|---|---|
| 1 | **用户举例 ≠ 产品需求** | D-32：用户说"我让他查看**工时**"举例说明"要能查飞书数据"，我据此做了整套工时计算功能 → 用户推翻，整轮代码删除。**用户用某个名词举例时，问清"你要的是这个功能，还是这类能力"** |
| 2 | **绝不把自己的评估说成"用户定的约束"** | D-36 期间我把"我判断该这样"写成"用户要求固定尺寸"。文档里凡写"约束"，必须能区分**我评估 / 用户要求**——否则下一个 AI 会当铁律执行，而没人记得它其实没被拍板 |
| 3 | **工时/绩效类口径是用户的知识，不是产品该定义的** | D-33：产品只需**取到数据并说清取到什么**，不要自己发明"净工时=扣午休 1.25h"这类规则。没说就先问，绝不假设 |
| 4 | **别让用户重复授权 / 重复配置** | D-36 收尾：验证脚本把用户真实填好的 App Secret 清掉，用户被迫重填。**能用已有登录态/凭据就用**；任何"清理"必须是"恢复原状"而不是"清空" |
| 5 | **视觉可以自己改，但只能在规范内改** | D-44 用户亲选"先做样板"→ 我获得了 QML 视觉自主权。边界仍在：**按 `UI-DESIGN-SPEC.md` 改，改规范本身要用户拍板**；`objectName` 一个不丢、自测全绿 |
| 6 | **别在对话里追问，疑问写进 `docs/todo/待您处理.md`** | 用户不承担过程沟通。任何一个"要不要……?"都占了用户一次决策，而它往往可以自己判断或先做再报 |
| 7 | **用户提的规则，自动做成门禁，不要每次请示** | D-46 用户原话：**"以后这种门禁不需要我来说，对于我说的规则，你自动做了就行"**。配套的是"不需要给我们开发中太多自定义的空间"——任何放行开关都必须带理由留痕（铁律 20） |

---

## 二、接手项目的标准流程

### 第 1 步：环境确认（5 分钟）

按顺序检查，缺一不可：

- [ ] Qt 5.15.2 msvc2019_64（本机在 `F:\Qt\5.15.2\msvc2019_64`）
- [ ] MSVC 2019 工具集（本机 `D:\product\VC\Tools\MSVC\14.29.30133`）
- [ ] Windows SDK（本机 `D:\Windows Kits\10`，含 10.0.22621.0）
- [ ] CMake ≥ 3.21

**构建（只用这一条，别自己拼 cmake）**：

```powershell
.\tools\dev\build.ps1              # Release（默认）
.\tools\dev\selftest.ps1 -Quick    # 日常自测（~22s）
.\tools\dev\selftest.ps1           # 提交前/每天（~52s）
```

**为什么不要直接跑 `cmake`**：`build.ps1` 会先加载 MSVC 环境变量再调 cmake。
裸跑 `cmake --build` 时环境变量不在，报的错看起来像"编译器找不到"，容易误判成环境坏了。

**本机构建速查**（`build.ps1` 内部做的就是这个；手写时 PowerShell 无需 vcvars）：

```powershell
$msvc = "D:\product\VC\Tools\MSVC\14.29.30133"; $sdk = "D:\Windows Kits\10"; $sdkVer = "10.0.22621.0"
$env:INCLUDE = "$msvc\include;$sdk\Include\$sdkVer\ucrt;$sdk\Include\$sdkVer\um;$sdk\Include\$sdkVer\shared;$sdk\Include\$sdkVer\winrt"
$env:LIB = "$msvc\lib\x64;$sdk\Lib\$sdkVer\ucrt\x64;$sdk\Lib\$sdkVer\um\x64"
$env:Path = "$msvc\bin\Hostx64\x64;$sdk\bin\$sdkVer\x64;$env:Path"   # 必须含 rc.exe 目录，否则 CMake 配置阶段链接 manifest 失败
cmake --build "F:\桌面宠物\build-ninja" --target DeskMate
```

已知坑：
- **改过 QML 文件后**，必须先删除 `build-ninja/qrc_qml.cpp` 再构建，否则资源不更新
- 本机沙箱禁止 cmd.exe / reg.exe，vcvars64.bat 不可用，用上面的显式环境变量方案
- MSBuild 生成 sln 前须移除 http_proxy/HTTP_PROXY 等代理环境变量（否则 MSB6001）
- **提交门禁**：`git config core.hooksPath tools/dev/hooks` 启用（不在版本库里，clone/重装后需重新启用；跑一次 `selftest.ps1` 会自动修复）。提交被拒绝时按提示补齐，**不得用 `--no-verify` 绕过**

### 第 2 步：读任务表，明确任务边界

打开 `TASKS.md`：
- 认领状态为"排期"的最低优先级（P 数字最小）条目，用 `.\tools\dev\branch.ps1 -Action New -Id T-### -Slug <slug> -Type feature` 创建分支
  （**`-Action` 不能省略**：`branch.ps1` 的 `$Action` 是 Mandatory + ValidateSet，写成 `-New T-xxx slug` 会报
  `Cannot validate argument on parameter 'Action'`——因为 `-New` 会被当成 `$Action` 的值。2026-12-14 实测踩到）
- 新需求先登记到 TASKS.md（状态"提出"）并写需求单，不要直接开发
- 任务完成后：TASKS 状态改为"已交付"，DELIVERY.md 中对应条目更新为 ✅

### 第 3 步：编码

编码规范：
- C++17；Qt 信号槽用函数指针语法（`connect(obj, &Class::signal, ...)`）
- 类成员命名 `m_xxx`；常量 `kXxx`；每个类头文件顶部写一句职责注释
- 对 QML 暴露的接口用 `Q_PROPERTY`（带 NOTIFY）+ `Q_INVOKABLE`
- **禁止**在 QML 组件内声明与 context property 同名的 `property var`（会遮蔽注入导致 null，本项目踩过坑）

### 第 4 步：自验（硬性要求）

按改动类型执行对应验证：

| 改动类型 | 必须执行的验证 |
|----------|----------------|
| QML 视觉改动 | 构建 → `capture_shell.py` 逐页截图（四页各一张）→ 用图像工具核对。**四条当前仍然有效的经验**：① 静态截图证明不了"内容不被裁切"，四页都要看内容区右下角有没有被切断（`--selftest` E6/E8 只证明页切过去了，不证明画全了）；② **涉及"能不能操作"的改动（拖动/点击/滚动）必须构造真实操作路径**——只验"结构符合预期"会漏掉静默失败（T-218→T-222 的 `startSystemMove` 就因此漏了两轮）；③ QML 里写错标识符**不会编译报错**，只在运行时变成 `undefined`，表现为"开关点不动"，所以改设置页要顺手点一遍；④ 只在 QML 加文件时必须同步 `ui/qml/qml.qrc`（rcc 只读 qrc，`CMakeLists.txt` 的 `PET_QML` 只供 IDE 索引，漏了不会构建失败但运行时会找不到） |
| 交互/设置逻辑 | 构建 → `--selftest` → 核对 **E1~E20 全 PASS + 退出码 0**。**新增/删除设置项时必须 grep 确认有读取方**：只有 setter 没有 getter 调用的开关是死开关（T-911 教训） |
| 用户可感知的行为（动画/反馈/交互） | 自动化只能证明"状态变了"，证明不了"用户看得见"。交付汇报的验收步骤里必须写明"用户应在几秒内看到什么"，并把该项如实标为待用户确认 |
| 窗口样式/系统能力 | 在 `--selftest` 的 E 断言区新增进程内 Win32 断言（GetWindowLongPtrW 读自己的窗口样式） |
| 任务数据链路 | `mock-progress` 写入 → 经命令通道查 `allTasks()`。⚠ **当前没有界面出口**（进度气泡已删），只能验数据侧；要验"用户能看见"必须先做界面（见 DELIVERY F 节） |
| 开机自启/注册表 | 开启后用 PowerShell 查注册表实际值，再关闭验证删除 |
| 输入注入/全屏/性能 | `tools/test/e2e_test.py`（需沙箱外普通 PowerShell 执行）→ 看 `e2e-report.json` |
| 新功能无自检覆盖 | 先补 `--selftest` 断言（`app/main.cpp` 的断言区），再交付。**禁止把验证留给用户**。⚠ `--snapshot` 参数已随宠物删除（T-288），不存在了 |

**自验的退出码红线**：`--selftest` 与 `selftest.ps1` 的进程退出码必须为 0。非 0 一律视为缺陷，用 docs/test/TESTING.md 2b 节的 cdb 方法定位后再交付。

### 第 5 步：更新交付清单 + 关联文档 + 提交

- 更新 `docs/test/DELIVERY.md` 对应条目状态（✅ 通过 / 🤖 脚本就绪待沙箱外执行 / ❌ 未完成）和验证方法；更新 `TASKS.md` 任务状态为"已交付"
- **关联文档同步**（铁律 17）：对照铁律 17 的最小关联清单逐项核对，然后执行 `python tools/dev/check-doc-sync.py` 自动校验
- 有需要用户出面的事 → 登记到 `docs/todo/待您处理.md`（铁律 16）
- 提交信息格式：`<类型>(T-###): <描述>`，类型用 feat/fix/docs/refactor/test/chore
- **必须在特性分支提交**（WORKFLOW 阶段 3，`check-gate.py branch` 硬拦）：在 `main` 上直接 `git commit` 会被
  `commit-msg` 钩子拒绝。分支名必须是 `feature/` `fix/` `docs/` `refactor/` `test/` `chore/` 之一 + `T-###-<slug>`。
  确需直改 main 时只有两条留痕路径：提交信息加 `[direct-main]`，或 `DESKMATE_ALLOW_MAIN_COMMIT=1` **同时**给出
  `DESKMATE_ALLOW_MAIN_COMMIT_REASON`（≥6 字，铁律 20）。**别用 `--no-verify` 跳过**
- **改了产品代码（`.cpp`/`.h`/`.qml`/`.qrc`/`CMakeLists.txt`）就必须有自测证据**（`check-gate.py selftest` 硬拦）：
  它读 `build-ninja/.selftest-passed`，按**内容指纹**校验是不是"当前这版代码跑出来的"——
  所以**自测必须在提交前跑，且跑完不能再改产品代码**。只改文档的提交不受此限
- **推送是合并的一部分，不是额外一步**（铁律 7 / D-71）：`.\tools\dev\branch.ps1 -Action Merge -Id T-### -Slug <slug>` 会在合并成功后自动调 `sync-github.ps1`（内部先跑门禁再 push，约 5 秒）。**不要手动再推一次**，也不要为了"稳妥"先 `-NoPush` 再补推
- 确实不能推时用 `-NoPush -NoPushReason "<≥6 字>"`，脚本会明确告知远端未更新并给补推命令
- 推送前确认 `.gitignore` 生效（build 目录、exe、pdb 不得入库）

---

## 三、工作量评估标准

接到任务时按下表评估并向用户报告（单位：AI 执行轮次，1 轮 ≈ 一次完整的读-改-验循环）：

| 任务规模 | 判定特征 | 预估轮次 | 示例 |
|----------|----------|----------|------|
| XS | 单文件 <30 行改动，无新依赖 | 1~2 | 改文案、调颜色、调尺寸常量 |
| S | 单模块改动，有现成自检验证 | 2~4 | 加一个设置开关、加一个菜单项 |
| M | 跨 2~3 个模块，需新增验证手段 | 4~8 | 新增一种动画、接入新任务源 |
| L | 新模块/新架构组件，需设计+实现+验证 | 8~15 | 守护进程、托盘菜单系统 |
| XL | 涉及外部系统联调或多模块重构 | 15+ | WorkBuddy 主程序实时 IPC、安装包制作 |

**报告格式**（每次接任务时先输出再动手）：

```
任务理解：<一句话>
规模评估：M（约 5 轮）
拆解：1) xxx  2) xxx  3) xxx
验证方式：<自检/截图/人工>
风险：<如有>
```

超过 L 的任务必须先拆解成多个 ≤M 的子任务，逐个交付。

---

## 四、常见任务操作手册

### 加一个新的托盘菜单项

1. `core/AppShell.cpp` 的 `showTrayMenu()` 里加一行 `AppendMenuW(menu, MF_STRING, kMenuXxx, L"...")`
2. 同步加 `kMenuXxx` 常量（和既有三个放在一起），并在 `TrackPopupMenu` 返回后分发
3. 常量表与菜单项**必须一一对应**——漏一个的表现是"菜单能点但什么都不发生"
4. 自验：`--selftest` E2/E5（托盘图标存在、托盘往返）保证托盘本身没坏；
   菜单项本身靠人工点一次确认（没有自动化覆盖，如实写在 DELIVERY）

> ⚠ **不存在自绘右键菜单**（`PetMenu.qml` 已随宠物删除）。窗口右键菜单由 Windows 原生提供。

### 加一个导航页面

1. `ui/qml/pages/` 下新建 `XxxPage.qml`，根节点用 `Item`（**不要用 `Window`**——
   外壳要的是嵌进内容区的一页，独立窗口会和导航栏重复）
2. `ui/qml/MainWindow.qml` 的 `pageLoader` 里 `case` 加一条映射
3. **`core/AppShell.cpp` 的 `pages()` 必须同步加页名**——`setCurrentPage()` 用
   `pages().contains(page)` 做白名单，漏了这一步的表现是"页能显示但切不过去"
4. 需要 QML 读数据时用 `engine.rootContext()->setContextProperty`（在 `main.cpp`），
   且**必须在 `engine.load()` 之前**注入
5. 自验：`--selftest` E6（导航 4 页 → 数字要跟着改）+ E8（切页生效）；
   `capture_shell.py` 截图核验布局

> ⚠ **改页数必须同时改 E6 的断言数字**（`shell->pages().size() == 4`），
> 否则自测会红——这是好事，它保证了"加页时不会忘记登记"。

### 接入新的任务数据源（新扩展）

1. `features/<新模块名>/` 下新建，实现 `interfaces/IFeature.h`（manifest/initialize/setEnabled/shutdown）
2. 在 `setEnabled(true)` 时向 `CapabilityBus::registerTaskSource()` 注册 provider
3. **必须实现 `shutdown()`**：在其中调用 `setEnabled(false)` 并把 `m_bus` 等内核指针置空。原因：CapabilityBus 比 ExtensionManager 先创建即先销毁，若不在 bus 销毁前解除引用，扩展析构时会访问悬空总线导致退出崩溃（铁律 12）
4. `core/AppCore.cpp` 的 `setupExtensions()` 注册一行
5. ⚠ **注意：任务数据目前没有界面出口**。`CapabilityBus::allTasks()` 零调用方，
   进度气泡与进度环控件已随宠物删除。新接入的数据源同样只在内存里，
   **要显示必须先在主窗里做出入口**（当前没有，见 DELIVERY F 节）
6. 自验：`--selftest` 退出码为 0；数据侧用 `mock-progress.exe` 造一条再查 `allTasks()`

### 改配色 / 加设计令牌

1. **所有颜色只在 `ui/qml/ThemeTokens.qml` 一个文件里定义**，别处一律写 `theme.xxx`。
   `check-ui-spec.py` 的 R1 零例外硬判：`color: "#..."` 出现在别的文件里直接失败
2. 加新令牌：`ThemeTokens.qml` 加 `readonly property color xxx`，
   再在 `UI-DESIGN-SPEC.md` 的令牌表登记（两侧不一致会被门禁比对出来）
3. 字号只用 5 级、圆角只用 7 个既有令牌（R2/R6）；`radius: width / 2` 这类
   **可推导的表达式**合法，裸字面量 `radius: 9` 违规
4. 自验：`python tools\dev\check-ui-spec.py`（约 0.1s，`-Quick` 也会跑）

> ⚠ **没有皮肤切换这回事**（皮肤随宠物删除，D-36 之后本就只有一套）。
> 也没有逐帧动画素材（`ui/assets/pet/` 已删）——界面动效一律用 QML 属性动画实现。


### 全量改名（标识符 / 产品名 / 可执行文件名）

1. **先盘点变体**：`grep -ri -n <旧名> --include="*.h" --include="*.cpp" --include="*.qml" --include="*.txt" --include="*.md"`，按大小写/上下文分组（命名空间、exe、注册表值、管道名、日志标签、QML 模块名）
2. **区分运行时语义点**（不能只做文本替换）：注册表值名→需遗留值迁移；IPC 管道名→改名期间新旧实例互不可见；配置文件路径→需迁移或保留
3. **批量替换**代码与配置（`sed`），文档单独处理：**当前事实必改，历史指令原文不改**（`docs/DIRECTIVES.md` 中的引用是台账记录）
4. **整删 build 目录重建**（目标名变了，旧产物会干扰）
5. **清零验证**：不区分大小写 grep 代码层必须为 0；文档层只允许历史引用
6. **回归**：Release + Debug 双配置 `--selftest`，退出码必须均为 0
7. 更新 docs/test/DELIVERY.md 变更记录 + DIRECTIVES.md 登记

---

## 五、交付沟通标准

**先说清这套格式的由来**，否则会和铁律 13 看起来冲突：
铁律 13（来自 D-09 用户原话）规定**"对用户只说三件事：需求 / 交付结果 / 无法解决的疑问"**——
它的意思是**不要向用户讲过程**。下面的四段式**全部落在"交付结果"这一段内部**，是对"交付结果"
该含哪些证据的展开，**不是另加四段给用户念**。写法：先一句话讲交付结果，证据用短列表附在后面，
过程与调试细节留在 `DELIVERY.md` 和 git 提交信息里。

每一次任务完成的汇报，其「交付结果」段必须包含（缺一不可）：

1. **改了什么**：文件列表 + 一句话说明
2. **怎么验的**：执行了哪些自检/截图，结果是什么（贴关键日志）
3. **交付清单状态**：DELIVERY.md 哪些条目发生了状态变化
4. **遗留与风险**：没覆盖到的、需要人工确认的、已知限制

外加铁律 15 要求的一段：**验收步骤**（用户照做就能亲眼确认，例如"点右上角关闭，窗口应缩进托盘；再点托盘图标，应回到前台且还是刚才那一页"）。

禁止的汇报方式：
- ❌ "功能已完成"（没有验证证据）
- ❌ "应该可以"（不确定就去做验证）
- ❌ 只列改动不提验证结果
- ❌ 把调试过程、试错弯路、被推翻的方案讲给用户（那些进 `DELIVERY.md` / 提交信息）

---

## 六、常见坑（总表）

**这是全项目的坑清单。** 总纲只列最致命的几条并指向这里；TESTING.md 记录与测试相关的坑。
每一条都是真实踩过并付了代价的——不是"可能的注意事项"。

### 6.1 静默失败类（代码看着对、跑起来是零）

| 坑 | 表现 | 正确做法 |
|---|---|---|
| **`startSystemMove()` / `startSystemResize()` 对无边框窗口无效** | 调用返回 `true`，窗口纹丝不动。Qt 在 Windows 把它实现为 `PostMessage(WM_SYSCOMMAND, SC_DRAGMOVE)`，依赖窗口有可拖动非客户区，而 `FramelessWindowHint` = `WS_POPUP` 没有 | 用 `platform/WindowDragHelper`（按 `QCursor::pos()` 算位移） |
| **`ScrollView`/`Flickable` 偷走拖动手势** | 拖动区在滚动容器里时收不到 `onPositionChanged`，表现同样是"拖不动" | `preventStealing: true` |
| **拖动热区只压在文字字形上** | 可用面积不到 20×90px，用户体感"拖不动" | 把标题+副标题包成 `Item`，`MouseArea` 铺满整块 |
| **QML `objectName` ≠ `id`** | 只写 `objectName` 再按 id 引用 → `ReferenceError`，动作静默失效，**面板能正常打开，看不出坏在哪** | 要引用就必须写 `id`；`objectName` 只给 C++ `findChild` 用 |
| **Positioner（Flow/Row/Column）内的隐式作用域查找不可靠** | 同一父属性，`visible: xxx.length` 能解析，`Repeater { model: xxx }` 却报未定义。**一半能解析一半不能，就是不可靠的证据** | 一律写显式 `id.property` |
| **删了 C++ 属性但 QML 还在读** | 不报编译错，运行时 `Unable to assign [undefined]`，自测常常抓不到 | 删属性后**全仓 grep 属性名** |
| **`QLatin1String("中文")` 与 QString 永不相等** | 中文比较永远 false | 中文一律 `QStringLiteral` |
| **QML 绑定的 C++ 属性缺 `Q_PROPERTY`** | QML 侧读到 `undefined`，绑定静默失效 | 补 `Q_PROPERTY` + NOTIFY |
| **独立窗口（根 `Window`）缺 `import QtQuick.Window`** | "Window is not a type"，组件创建失败 | 补 import |
| **`context property` 注入晚于 `engine.load()`** | QML 加载时标识符不可见 | 注入必须在 `load()` 之前 |
| **QML 组件内声明与 context property 同名的 `property var`** | 遮蔽注入导致 null | 不要重名 |
| **只有 setter 没有 getter 的开关** | 死开关，改了没效果 | 新增/删除设置项时 grep 确认有读取方（T-911） |
| **删了 C++ 属性但 QML 仍在引用（本轮再犯）** | 同"删了属性"条，`fallbackUsed` 曾让"思考中"文案永远走不到正确分支 | 同上：删属性后全仓 grep |

### 6.2 数据/渲染类

- **`QJsonArray` 不能直接作 ListView model**（Qt 5.15 当单个对象处理）→ 转 `QVariantList`
- **`Rectangle` 不能自引用 `implicitWidth/Height`**（无内容恒为 0）→ 由内部 `Text` 尺寸决定
- **delegate 行高取 `bubble.height` 不是 `implicitHeight`**（曾导致每行 8px、气泡全部层叠）
- **`Repeater` 的 delegate 不在 QObject 父子树上** → `findChild` 找不到，用 `Repeater::itemAt()`
- **`ChatPanel` 是独立顶层窗口** → `findChild` 遍历不到，用 `QGuiApplication::allWindows()`
- **`Flickable` 没有 `count` 属性**（换控件后旧属性失效）→ 用 `column.children.length`
- **Qt 5.15 的 `Image` 没有 `sourceRect`**（Qt6 才有）→ 切帧用「clip 视口 + 整张 sheet 平移」
- **QML 循环绑定会被静默放弃**：子项 `width: bubble.width` 而窗口 `width` 又读子项 `implicitWidth`，QML 检测到环后**整条绑定作废、退回默认值**（160×160 透明方块凭空出现），而读窗口几何的断言照样全绿。**宽度只在一个方向上算一次**，子项不设 width
- **Qt 不接受 0 尺寸窗口**：`width: 0` 不生效，仍会按默认尺寸显形 → 显隐必须 `setVisible(false)`，不要指望宽度绑定
- **`Rectangle.implicitWidth` / `Column.implicitWidth` 不能读自身 contentWidth**：正文设了 `width` 后不参与 `implicitWidth` 计算，卡片宽度会塌成按钮行那么宽 → 用不可见文本副本量自然宽度，并加 `minWidth` 兜底
- **`Window` 没有 `implicitWidth/implicitHeight`**（`Item`/`Popup` 才有）→ 从 `Menu`/`Popup` 迁到 `Window` 时照抄会让 QML **拒绝加载**
- **`TextEdit` 是基础类型，没有 `background`/`padding`**（那是 Controls 的 `TextArea`）→ 写了会让**整个面板加载失败**，而构建成功、退出码 0
- **QML 加载失败默认静默**：`main.cpp` 若把 `QQmlError` 降级成告警，界面上完全看不出坏在哪。排查时用 `QT_ASSUME_STDERR_HAS_CONSOLE=1` + `QT_FORCE_STDERR_LOGGING=1` 把那行 `load failed` 逼出来
- **`Flow`/`Row`/`Column` 是 Positioner，`Layout.*` 附加属性对它们完全无效** → 要缩进/填宽必须外套一层 `Layout.fillWidth: true` 的 `Item`
- **`ScrollView` 没有 `contentY`**（那是 `Flickable` 的）→ `contentScroll.contentItem.contentY`；写错只进日志、不影响断言 PASS，最容易被留着
- **注入的 context property 不能与 QML 根 `id` 同名** → 会冲突导致列表/数据全空
- **UI 数据正确 ≠ 界面正确**：涉及 UI 的交付必须断言渲染结果或截图核对

### 6.3 工程/环境类

- **改过 QML 必须删 `build-ninja/qrc_qml.cpp`**，否则资源不更新（T-902 未修）
- **exe 是 GUI 子系统，stdout 没有承载者**：启动任意 exe 都要带 `--log <file>` 才能取日志
- `vcvars64.bat` 会调被沙箱拦截的 `reg.exe` → 用[第 1 步](#第-1-步环境确认5-分钟)的显式 INCLUDE/LIB 方案
- **本环境禁止启动任何子进程**（`cmd.exe /c echo hi` 也是 exit=5、输出全空）→ 任何调外部程序的代码都无法在此端到端验证
- **沙箱对启动方式也有区别**：Bash 里直接跑 exe 会被拦，改用 PowerShell 的 `&` 调用；`Start-Process` / `Add-Type` / `Start-Job` 同样被拦
- **本环境无法注入真实鼠标输入**（拖记事本同样失败）→ 拖拽/点击类 e2e 必定 FAIL，属环境限制
- **`LNK1104 无法打开 bin\DeskMate.exe`**：验证脚本启动的程序还占着 exe → 构建前先 `Get-Process DeskMate | Stop-Process -Force`
- **密钥绝不入库**（GitHub 密钥扫描会 422）：运行时密钥只存在凭据管理器 `DeskMate/llm.apiKey`（旧前缀 `SpiritPet/` 由 `WindowsCredentialStore` 自动迁移）。**代码里没有任何"预置配置文件"机制**——全仓 `bootstrap` 在 C++ 侧 0 命中，不要照着旧文档去造一个
- **文档不能写代码里没有的东西**：引用字段/命令前先 grep 确认
- **PowerShell 不能用反斜杠转义**：双引号串里写 `\"` 会**直接结束字符串**，后面的 `<` 被当成重定向操作符 → 整个 `.ps1` 无法解析。要嵌双引号写 `""`；要在字符串里传路径，改用环境变量（拼进 `-Command` 会让一批脚本全部误报 `path is not valid`）
- **`&` 调用 .ps1 时 `exit N` 只退出该脚本自身**，不会杀掉调用者（外层继续跑、`$LASTEXITCODE` 拿到 N）
- **`Set-Location` 是整个 runspace 共享的**：被 `&` 调用的脚本改 cwd 会**泄漏给调用者**，而输出上看不出区别 → 所有退出路径统一「先恢复进场 cwd 再 exit」
- **`QWindow::isVisible()` 会撒谎**：原生窗口已被 `SW_SHOW` 显示、Qt 仍以为隐藏时它返回 false → 判可见性用 `IsWindowVisible(hwnd)`
- **「点了别处」按全局坐标判定，不要靠失焦**：点桌面空白、点同进程的另一个置顶无边框窗都不会转移焦点。`eventFilter` 只对 `MouseButtonPress` 反应（对 Release 会把"点菜单项"误判成"点别处"），且**不 `return true`**（这次点击该给谁还得给谁）
- **`String.replace` 式的全局改名会漏非代码文件**：`.iss`、`.rc`、文档注释里的品牌名不在编译路径上，改代码不改它们照样带旧名发布
- **Windows 凭据管理器单条目上限 2560 字节**：超了 `CredWriteW` 返回 errno=`1783`（`ERROR_INVALID_PARAMETER`）。飞书 DPoP token 远超此限，而旧 `saveTokens()` 把 5 次 `set()` 的返回值全丢弃 → 长值静默失败、短值成功 → **当次会话正常、重启必须重新授权，日志毫无痕迹**。凭据层现做透明分片（>2560 按 512 字符切块存 `<key>#<i>`，`<key>#count` 记块数，读取拼回、旧整块仍可读、覆盖写先清旧分片）。**凡"写进去就以为成功了"的持久化，返回值必须逐项检查**
- **子进程封装要区分"环境不允许"和"工具出错"**：判据是 `stdout 空 && stderr 空 && exitCode != 0` → 报"当前环境似乎禁止程序启动子进程（安全沙箱限制）"，**不要误报成版本不匹配或参数错误**。曾经的排查弯路是连续猜了五个原因（路径含空格 → `.cmd` 包装 → `HOME` 未设置 → GUI 子系统 → JSON 转义），每个都改一遍代码都没解决——**正确做法是一条最小可判定实验**（`run("cmd.exe", {"/c","echo","hi"})`），一测就知道是环境不允许

### 6.4 断言自身会错（最隐蔽的一类）

- **断言写的是"我认为对的行为"**。E10 原断言把"超屏"写成了正确行为，缺陷一路绿灯。**改语义时必须同步改断言，并加负向用例**
- **新增断言必须做负向验证**：故意把功能改坏，确认断言 FAIL，否则断言是假的
- **断言对前置状态要鲁棒**：先显式归零，不要依赖"启动时恰好是什么状态"
- **检查脚本报 FAIL 时先问"被测对象真的运行起来了吗"**：本项目单实例机制会让新进程启动即退，把环境问题伪装成产品缺陷
- **验证脚本自身也会错**：断言参数名照记忆写错过（飞书是 `client_id` 不是 `app_id`）；文档声称的清理动作没写代码；脚本收集尾逻辑把用户真实凭证清了。**断言前先看真实返回**

---

## 七、GitHub 同步（**交付即推送**，见铁律 7 / D-71）

> **合并到 main 就会推。** `branch.ps1 -Action Merge` 成功后自动执行本节的脚本，不需要人开口。
> 想"先不推"必须显式 `-NoPush -NoPushReason "<理由>"`——那是个需要留痕的例外，不是默认路径。

### 7.1 现在的推送方式：`git push`（T-291，2026-12-15 改）

**旧文档说"本机 git 协议被阻断，只能用 API"——这个前提已经不成立了。** 同机同时刻实测：

| 方式 | 耗时 | 备注 |
|---|---|---|
| 直连 `git push` | **3.5~7.7s** | 天然增量、天然带真实历史 |
| 走代理 `git push` | 6.3s | |
| 直连 `git ls-remote` | 1.7s | |
| Git Data API 全量（旧路） | 约 400s | 串行、215 文件、每文件一次 POST /git/blobs |

**快约 70 倍。** 所以：

```powershell
# 正常交付：合并 + 删分支 + 推送，一步做完（推荐，D-71）
.\tools\dev\branch.ps1 -Action Merge -Id T-### -Slug <slug>

# 单独推一次（脚本被直接调用时；平时不需要，合并已自动推）
.\tools\dev\sync-github.ps1

# 只跑门禁 + 看会推什么，不上传（验证脚本行为时用这个）
.\tools\dev\sync-github.ps1 -DryRun

# 网络回退：git push 报 schannel / SSL_read / timed out 时改走 Git Data API（增量）
.\tools\dev\sync-github.ps1 -UseApi

# 明确本次不推（必须给理由，铁律 20）
.\tools\dev\branch.ps1 -Action Merge -Id T-### -Slug <slug> -NoPush -NoPushReason "本机无网络，明天补推"
```

脚本做的事：**先跑门禁**（分层依赖 / 代码不变量 / 文档同步 / UI 规范 / 脚本可解析 / HTML 一致性 / 无控制台 / 单实例，任一失败即中止。**项数以脚本里的 `$gateFailed` 为准**，别按文档数）→ `git push origin HEAD:main` → 打印耗时。

### 7.1b 「连接问题」的最终结论：**不是 GitHub 的问题，是本机代理端口在漂**

这一条单独成节，因为它是**反复返工的真实来源**——2026-12-15 一天内代理端口变了两次（`12298` → `5279` → `12900`）。端口一变，而 `HTTPS_PROXY` 没跟着变，症状是：

```
fatal: unable to access 'https://github.com/...': CONNECT tunnel failed, response 502
OpenSSL SSL_read: unexpected eof, errno 10054
Failed to connect to github.com port 443 after 21094 ms: Couldn't connect to server
```

**三种报错、三种措辞，同一个原因。** 看起来分别像"GitHub 挂了"、"证书有问题"、"被墙了"，实际都只是**打在一个已经没人监听的端口上**。此前每次都在修症状，没人去确认端口——所以同一个问题被"修好"了好几次又反复出现。

**现在的处置（T-292，代码在执行）**：`sync-github.ps1` 在门禁之后、取令牌之前，调 `tools/dev/find-proxy.py` 实测找出活着的代理（TCP 连通 + 真实请求 `api.github.com/rate_limit` 双重确认），**只在本进程内**改写 `$env:HTTPS_PROXY`。端口变了它自己会跟过去，并打印：

```
⚠ 代理端口已变：环境变量 http://127.0.0.1:5279 → 实际可用 127.0.0.1:12900
代理：127.0.0.1:12900 ✅
```

> 为什么不探 `github.com` 而是探 `api.github.com`：前者 12s、后者 0.4s，而两者**共用同一个代理**——用便宜的那个判断"代理活没活"就够，不必为一次探测付 12 秒。

排查顺序（下次再遇到，按这个走，别猜）：`python tools\dev\find-proxy.py` → 看它报的端口 → 与 `$env:HTTPS_PROXY` 对比 → 不一致就是这个问题，不必怀疑 GitHub。

### 7.2 三条必须知道的判据

1. **`-Message` 已废弃**。提交信息来自本地 git 提交本身，传了会打 WARNING 而不是静默忽略。
2. **`git push` 的进度写在 stderr**，而 PowerShell 5.1 在 `Stop` 模式下把原生程序的 stderr 当致命错误。
   脚本用 `Invoke-Git` 包装（临时放宽 `ErrorActionPreference`，finally 里恢复），
   **成败只看 `$LASTEXITCODE`，不看有没有红字**。
3. **验证远端不要用 WebFetch**（15 分钟缓存，会返回旧提交）。用 `urllib` 直接调 `api.github.com`（带 `User-Agent`）。

### 7.3 历史与分叉（2026-12-15 已对齐）

> 旧文档写"本地 main 与远端 main 历史本本来就不同，是双轨机制的正常产物"。
> **这条已作废**：API 全量覆盖确实会造成"内容相同、SHA 不同"的两套历史
> （GitHub 剥掉提交信息末尾换行，见 T-290），代价是 `git push` 永远报 non-fast-forward。
>
> 2026-12-15 已用本地历史覆盖远端 main（13 条提交 tree 逐条比对全部一致，确认无内容丢失），
> 覆盖前备份到远端分支 `backup/pre-history-align-20261215-164909`。
> **现在两边 SHA 完全一致，`git push` 正常增量。以后不要再走全量覆盖那条路。**

### 7.4 两个底层脚本，用途不同，不要混用

| 脚本 | 做什么 | 何时用 |
|---|---|---|
| `git_push_history.py` | 按本地 `git log` 逐条重建（增量 + 3 并发），携带真实历史 | `-UseApi` 时用；直接调用也行 |
| `github_sync.py` | 工作区**快照**打包成 1 条 commit，**不携带历史** | 只在"不在乎历史、只想备份"时用 |

> ⚠ `github_sync.py` 是历史断层的老根因，**不要用它做日常推送**。

### 7.5 其他实操坑（都真实踩过）

- **`-SkipGate` 只用于自举场景**（门禁脚本本身刚修好）。常规交付一律不带。
  ⚠ **不要用 `-SkipGate` 去"验证脚本行为"**——它会绕过门禁一路走到真上传（T-291 实际踩到）。
  验证请用 `-DryRun`。
- **正常推送失败不要重试超过 2 次**。链路层报错（502 / SSL_read / 连不上）重试 100 次也一样；
  先跑 `python tools\dev\find-proxy.py` 确认端口，再 `-UseApi` 兜底。
- **`sync-github.ps1` 会恢复 cwd**（`Exit-Sync`）。它被 `branch.ps1` 用 `&` 调用，
  而 `Set-Location` 是整个 runspace 共享的——不恢复就会把调用者的位置悄悄改掉。
- **不要在推送后 `reset --hard`**。核对远端用 `git rev-parse origin/main` 与 `git rev-parse HEAD` 对比。
- **令牌从 `%USERPROFILE%\.workbuddy\deskmate-gh-token` 读取**（仓库之外，绝不入库）。T-294 起**只认这个名字**——旧名 `spiritpet-gh-token` 的内容已复制过来并删除，没有回退分支。
  注意：`git push` 用的是 `credential.helper=store` 里已有的凭据，**与这个令牌无关**；令牌只给 `-UseApi` 用。

**提交信息格式**：`<类型>(T-###): <描述>`，类型用 feat / fix / docs / refactor / test / chore。

---

## 八、目录分层与归属判断

新增文件时按此判断放哪一层（完整的分层规则与依赖方向见 [ARCHITECTURE.md](docs/dev/ARCHITECTURE.md)）：

| 目录 | 放什么 | 判断标准 |
|------|--------|----------|
| `app/` | 程序入口 | 只有 main.cpp。注入、信号响应、自检模式都在这，不放业务 |
| `core/` | 内核 | 与具体平台/业务无关的生命周期逻辑。**不得** include platform/、integration/、features/ |
| `platform/` | 平台层 | Windows API 相关（置顶/穿透/注册表/全屏检测/单实例）。可被 core/ 调用，不得反向依赖 |
| `interfaces/` | 契约 | 扩展与内核之间的纯虚接口。不依赖任何实现 |
| `integration/` | 集成层 | 外部系统接入：飞书、WorkBuddy、HTTP、凭据、调度。只实现 interfaces 或 integration 内的抽象类；**不得**依赖 features/ |
| `features/` | 功能模块 | 一个子目录一个功能。可依赖 core/interfaces/platform/integration，内核不得反向依赖 |
| `ui/qml/` | 视图 | QML 文件。只读 context property，不含逻辑 |
| `ui/assets/` | 资产 | 设计令牌等 |
| `tools/dev/` | 开发脚本 | 构建、分支、同步、新建任务。不参与主程序编译 |
| `tools/test/` | 测试脚本 | E2E 黑盒测试、模拟数据工具 |
| `docs/dev/` | 开发文档 | 路线图、任务表、需求池、架构、流程、AI 指南 |
| `docs/test/` | 测试文档 | 交付清单、测试指南、测试报告 |
| `docs/DIRECTIVES.md` | 指令台账 | 用户指令与落地记录 |
| `docs/todo/` | 待用户处理 | 只有用户能做的事（同步 GitHub / 沙箱外测试 / 提供凭证 / 拍板）；非技术待办，不与 TASKS.md 混用 |

**扩展目录膨胀的处置**：当某个 `features/<模块>/` 超过约 10 个文件时，在其内部按"数据源/逻辑/模型"再分子目录，而不是把文件堆到 features/ 根下。
