# DeskMate 交付清单

> **本文件是唯一交付依据**。所有功能状态以此为准，任何开发/验收后必须同步更新本文件。
> 验证方（人或 AI）应按"验证方法"列逐项复现，不得仅凭本清单的书面状态判定通过。

- **版本**：v0.4.0（`CMakeLists.txt` 的 `project(VERSION)` 是唯一事实源）
- **最后更新**：2026-12-15
- **代码仓库**：https://github.com/WangylOrUndertaker/DeskMate
- **构建产物**：`build-ninja/bin/DeskMate.exe`（可执行文件名与仓库名一致）；安装包 `dist/DeskMate-Setup-<版本>.exe`
- **产品名**：DeskMate。**旧名 SpiritPet / 灵宠已全部弃用**，只在迁移锚点（注册表旧值、凭据旧前缀、旧令牌文件）里保留，见 D-66

> ⚠ **本文件的历史包袱与本次校正（T-292，2026-12-15）**
>
> 用户反馈「有些文件还是旧的」。核查后发现根因不在 HTML 生成脚本（它确实
> 每次都从本文件现算），而在**本文件自己的文案是过时的**——
> `gen-html-docs.py --check` 只验证"HTML 是否由脚本现算得到"，
> **文案写错照样判"一致"**。这是一条此前未被覆盖的盲区。
>
> 本次校正了四类问题：
> ① **断言编号复用**：E/F/G/H/I 各节引用的 E6/E7/E8/E9/E13/E14/E16/E18/E19~E2x
>    都是**宠物时代**的编号，而现在 E1~E20 描述的是主窗/托盘/导航/待办/提醒。
>    照旧引用等于指向**完全不同的东西**——这比"没写验证方法"更危险，
>    因为它看起来有据可查。
> ② **已删除的控件仍被写成可用**：配置文件拖放框、备用通道开关、
>    右键菜单、页头拖动、首启引导气泡、情绪联动、任务进度气泡。
> ③ **数据采了但没界面**：`features/workbuddy/` 仍在读进度文件与数据库快照，
>    但 `allTasks()` **没有任何调用方**，进度气泡与进度环控件已随宠物删除。
>    旧文案写"有任务时显示任务名+详情+进度环"，与实况相反。
> ④ **只有文案没有实现**：功能手册里的"网络查询"分类（天气/汇率）只有
>    示例话术，`features/` 下无任何实现。旧文案未作标注，读起来像已交付。

---

## 交付标准（总则）

判定"完成"的硬性标准（所有功能项的共同前提）：

| # | 标准 | 判定方式 |
|---|------|----------|
|  S1 | 代码在仓库中，且 clone 后按 README 步骤可编译通过 | 干净目录 clone → 构建 → exit=0 |
| S2 | 程序可启动，无崩溃、无 QML 报错 | 启动后观察日志/界面 |
| S3 | 功能可由验证者按本清单"验证方法"复现 | 按列操作并核对预期结果 |
| S4 | 用户可见行为有自动化自检（`--selftest` / `--snapshot`） | 运行自检命令看日志 |
| S5 | 内核无 WorkBuddy 专用逻辑（删除 `features/workbuddy/` 后本体照常） | 代码审查：`core/` 不 include workbuddy 头文件 |

---

## 一、P0 功能清单

### A. 主窗外观与渲染

> T-288：本节原为「形象与渲染」，对象是桌面宠物（卡通猫、透明窗、逐帧 sprite）。
> 宠物形态已整体删除，改按**主窗**重写。旧条目的验收结论保留在
> `docs/dev/requirements/REQ-288-remove-pet.md` 与 `TASKS.md` 的历史记录里，
> 本节只写**当前存在**的东西。

| ID | 功能 | 交付标准 | 验证方法 | 状态 |
|----|------|----------|----------|------|
| A1 | 主窗默认尺寸 | 980×680；最小 760×520（导航 180 + 内容 480 倒推） | `capture_shell.py` 截图实测；拖到最小看内容区是否仍完整 | ✅ 通过（截图 980×680） |
| A2 | 窗口背景与主题令牌 | 背景用 `theme.windowBg`；字阶 5 级、圆角 7 个令牌与 UI 规范一致 | `check-ui-spec.py`：令牌一致性检查 | ✅ 通过（自动门禁） |
| A3 | 四页内容区完整渲染 | 对话/待办/功能/设置四页切换后内容完整、无空白、无裁切 | `capture_shell.py` 逐页截图；`--selftest` E6/E8 | ✅ 通过（4 页截图 + E6/E8） |
| A4 | 提醒横幅不被裁切 | 横幅贴在内容区顶部，宽度完整、按钮行可见、不压左侧导航 | `reminderLayoutJson()` 报 `notClipped`/`clearsNav`/`aboveContent`；`capture_reminder.py` 真图 | ✅ 通过（三项判据 + 真图，含负向验证） |
| A5 | 关闭即隐藏到托盘 | 点窗口关闭按钮 → 窗口隐藏、进程存活；托盘点击可唤回 | `--selftest` E5：隐藏→唤回往返 | ✅ 通过（E5） |

### B. 托盘驻留

| ID | 功能 | 交付标准 | 验证方法 | 状态 |
|----|------|----------|----------|------|
| B1 | 托盘图标存在 | 启动后托盘中出现 DeskMate 图标，不占任务栏 | `--selftest` E2：进程内断言托盘已创建 | ✅ 通过（E2） |
| B2 | 托盘提示文字 | 悬停提示为 `DeskMate` | `--selftest` E3：断言 `trayTip()=="DeskMate"` | ✅ 通过（E3） |
| B3 | 应用图标可加载 | exe 内嵌 `IDI_APPICON` 能被 `LoadImage` 按名取到（不是退回系统默认白图标） | `--selftest` E4：断言图标句柄非空 | ✅ 通过（E4；T-287 修过 `RT_GROUP_ICON` 按名加载） |
| B4 | 托盘往返 | 收进托盘 → 点托盘 → 窗口回到前台且状态保留 | `--selftest` E5 | ✅ 通过（E5） |
| B5 | 开机自启 | 开启写 `HKCU\...\Run\DeskMate`，关闭移除；遗留旧值自动迁移 | 设置页开关 + 查注册表 | ✅ 通过（双向验证 + 遗留值迁移） |

### C. 主窗交互

| ID | 功能 | 交付标准 | 验证方法 | 状态 |
|----|------|----------|----------|------|
| C1 | 四页导航 | 左侧导航 4 项，点哪项切哪页；默认停在「对话」 | `--selftest` E6（4 页）/ E7（默认 chat） | ✅ 通过（E6/E7） |
| C2 | 切页生效 | 切换到待办/功能/设置后 `status.page` 随之变化，内容区加载对应页 | `--selftest` E8 | ✅ 通过（E8） |
| C3 | 非法页名被拒 | 传入不存在的页名时**保持原页**并告警，不出现空白内容区 | `--selftest` E9：`setCurrentPage("__no_such_page__")` 后页名不变 | ✅ 通过（E9；T-288 修的裸赋值缺陷） |
| C4 | 未知命令如实失败 | 命令通道对不认识的命令回 `ok=false` 并带回命令名，**不得**默认成功 | `probe_shell_cmd.py` 负向段：三条已删命令必须不返回 `ok=true` | ✅ 通过（探针 21/21，含 4 条负向） |
| C5 | 退出 | 托盘「退出」→ 进程完全结束，退出码 0 | `--selftest` 退出码；e2e C3 管道 quit | ✅ 通过（Release 退出码 0） |

### D. 设置页

> T-288：原「设置面板」是独立窗口，现已并入主窗第四页。换肤/切换大小两条随皮肤与尺寸删除（T-279 / T-236），此处不再列。

| ID | 功能 | 交付标准 | 验证方法 | 状态 |
|----|------|----------|----------|------|
| D1 | 打开设置页 | 导航点「设置」切到设置页（不再是独立窗口） | `--selftest` E6/E8；`capture_shell.py` 第 4 张 | ✅ 通过（E8 + 截图） |
| D2 | 行为开关 | 两个开关（任务完成系统通知 / 开机自启）均生效并持久化 | `--selftest` E15（通知开关开启时不被抑制）；`SettingsPanel.qml` 走 `petSettings` | ✅ 通过（E15 + 持久化） |
| D3 | 恢复默认 | 重置所有设置，磁盘无残留 | `petSettings.resetAll()` 按钮 | ✅ 通过（代码 + 手工核对） |
| D4 | AI 接口配置 | 三栏（地址/模型/密钥）改完即存；「检查连接」真发一次最小请求并显示"上次连接成功：X 前"，重启后仍可见 | `verify_conn_state.py`：成功时间、无残留失败原因、跨重启保留 | ✅ 通过（8/8 真机） |
| D5 | 飞书接入 | 填 App ID/Secret → 连接 → 浏览器授权；查不到时区分「没填凭证/没授权/网络问题」 | `verify_feishu*.py` 系列；人工走一次授权 | ✅ 通过（T-232 系列） |

### E. 已删除的能力（不留死配置）

> 本节由原「情绪与动画」改写。情绪状态机（Idle/Working/Sleepy/Sleep）、叠加情绪优先级、八种逐帧动画**全部随宠物删除**——不是隐藏，是代码与素材都不存在了。
> 列在这里是为了让验证方知道"这些不是漏了，是刻意没有"。

| ID | 已删除项 | 删除依据 | 现状 |
|----|----------|----------|------|
| E1 | 情绪状态机 + 叠加情绪 | T-288：唯一使用者是 `PetEngine` / `EmotionStateMachine`，两者整文件删除 | `EmotionStateMachine.*` 不存在；全仓 grep 为 0 |
| E2 | 八种逐帧动画 | T-288：`PetAnimationController` 删除，素材 `ui/assets/pet/` 删除 | `ui/assets/pet/` 目录不存在 |
| E3 | 皮肤切换（原 3 套） | T-279 收成灰蓝 1 套 → T-288 连素材一并删除 | 设置页无「外观」卡 |
| E4 | 宠物尺寸切换 | T-236 收成单一尺寸 → T-288 无对象 | 无尺寸设置项 |

### F. 任务联动（WorkBuddy 扩展）— **⚠ 数据仍在采集，但界面已没有出口**

> **这一节是本轮校正的重点，旧文案与实况相反。**
>
> T-288 删宠物时，`features/workbuddy/` 模块**被保留**（读进度文件、读 SQLite 快照、
> IPC 都在跑，`WorkBuddyLinkExtension` 也仍在 `AppCore::initialize()` 里注册）。
> 但**显示任务的那个界面随宠物一起删掉了**——原来它是宠物旁边的进度气泡，
> 现在主窗四页（对话/待办/功能/设置）没有任何一页显示 WorkBuddy 任务。
>
> 机械判据（可复现，不靠印象）：
> - `CapabilityBus::allTasks()` **零调用方**（`grep -rn "allTasks()" --include=*.cpp`）
> - `progressRing` / `progressBubble` / `taskProgress` 全仓 0 命中
> - `AppShell::notify()` 除定义处外**无调用方** → 任务完成通知没有触发点
>
> 也就是说：**数据链路是通的，用户看不见**。这不是"未完成"，是"删形态时漏了出口"。
> 已登记为 T-292 待决项（要不要把任务列表补进主窗，需用户拍板）。

| ID | 功能 | 交付标准 | 验证方法 | 状态 |
|----|------|----------|----------|------|
| F1 | 任务进度气泡 | ~~有任务时显示：任务名+详情+进度环~~ | — | ❌ **已随宠物形态删除**（进度环控件不存在） |
| F2 | 进度文件监听 | 文件变化 ≤2 秒更新本地任务表 | `mock-progress.exe "任务" 45 running` + 查 `allTasks()` | ✅ 通过（**采集侧**有效，但无界面消费） |
| F3 | 任务完成通知 | ~~任务完成弹系统通知~~ | `AppShell::notify()` 零调用方 | ❌ **无触发点**（函数还在，没人调） |
| F4 | 任务完成庆祝 | ~~完成时触发 celebrate 动画~~ | 全仓 `celebrate` 0 命中 | ❌ **已随宠物删除** |
| F5 | 数据库快照兜底 | 无进度文件时读 SQLite 快照 | `DatabaseSnapshotReader::readOnce` 由扩展调用 | ✅ 通过（采集侧） |
| F6 | 扩展可拆卸 | 删除 workbuddy 模块后本体照常 | `core/` 无 workbuddy include | ✅ 通过（架构保证） |

### G. 工程与架构

| ID | 功能 | 交付标准 | 验证方法 | 状态 |
|----|------|----------|----------|------|
| G1 | 双通道构建 | Ninja 与 VS2019 sln 均可构建 | 分别构建 | ✅ 通过 |
| G2 | 业务逻辑全在 C++ | QML 仅视图层 | 代码审查 qml/ | ✅ 通过 |
| G3 | 单实例运行 | 二次启动激活旧实例（管道名 **`DeskMate-app`**） | `python tools/dev/check-single-instance.py`：起两个实例 → 第二个 8s 内自行退出、首实例存活、可见窗口数不变 | ✅ 通过（正负向双验） |
| G4 | 首启引导 | ~~首次启动显示引导气泡~~ | `settings.onboardingDone` 在 QML 中**零引用** | ❌ **已随宠物删除**（设置项是死的，无任何界面读它） |

### H. 性能（红线）

| ID | 指标 | 交付标准 | 验证方法 | 状态 |
|----|------|----------|----------|------|
| H1 | 内存占用 | 空闲态 ≤ 300 MB | `tools/test/e2e_test.py` H1：GetProcessMemoryInfo 采样 5s | 🤖 脚本就绪，待沙箱外执行 |
| H2 | CPU 占用 | 空闲态 ≤ 5% | `tools/test/e2e_test.py` H2：GetProcessTimes 差分 5s | 🤖 脚本就绪，待沙箱外执行 |
| H3 | 启动时间 | 冷启动 ≤ 3 秒 | `tools/test/e2e_test.py` H3：进程创建 → 首个管道 status 响应 | 🤖 脚本就绪，待沙箱外执行 |

### I. 办公助手基座（集成层，D-09 / T-101~T-102）

> ⚠ **本节的"验证方法"列曾被整体标错（T-292 校正）**：I2/I3 写 `E6`、I6 写 `E7`、
> I7/I8 写 `E8`/`E9`——这些是**宠物时代**的断言编号。现在的 E6 是"导航 4 页"、
> E7 是"默认页=对话"、E8 是"切页生效"、E9 是"非法页名被拒绝"，
> 与被描述的功能**毫无关系**。
>
> 危险之处：编号看起来具体、可查，验证方会以为"有自动化证据"，
> 实际去跑却验的是另一件事。**这比留空更糟。**
> 下面的"验证方法"已改为**当时真实存在的证据**（E2E 脚本 / 命令 / 代码判据），
> 找不到对应自动化证据的如实写"编译 + 代码审查"。

| ID | 功能 | 对应任务 | 交付标准 | 验证方法 | 状态 |
|----|------|----------|----------|----------|------|
| I1 | 集成层接口定义 | T-101 | `integration/` 下 IConnector / IHttpClient / ICredentialStore / IScheduler / INotificationSink 五个纯虚接口 | 头文件存在；`python tools/dev/check-deps.py` 退出码 0 | ✅ 通过 |
| I2 | 调度器实现 | T-102 | Scheduler：延迟任务按时触发、取消后不触发 | 代码判据：`IScheduler` 延迟/取消两条路径；本项**无 selftest 断言覆盖**（原标注 E6 是误引） | ✅ 通过（编译 + 代码审查） |
| I3 | 示例连接器 | T-102 | MockConnector：connect → Connected，disconnect → Disconnected | 代码判据：`MockConnector` connect→Connected / disconnect→Disconnected；本项**无 selftest 断言覆盖**（原标注 E6 是误引） | ✅ 通过（编译 + 代码审查） |
| I4 | HTTP 客户端 | T-102 | HttpClient：QNetworkAccessManager 同步封装，超时返回 nullopt 并记录 lastError | 编译通过（运行时断言需本地 HTTP 服务，P1 补充） | ✅ 通过（编译 + 代码审查） |
| I5 | 分层依赖规则 | T-004 | 六层单向依赖；内核/平台不依赖集成层与功能层 | `python tools/dev/check-deps.py` 退出码 0 | ✅ 通过 |
| I7 | 通知出口 | T-105 | `INotificationSink`（归 interfaces/）由 PetEngine 实现；统一抑制规则：勿扰或用户关闭开关 → 返回 false 不产生视觉/声音；任务完成通知改走此路径 | 代码判据：`INotificationSink` 的抑制规则（勿扰 / 开关关闭 → 返回 false）；⚠ 当前 `AppShell::notify()` **无调用方**，见 F 节。本项**无 selftest 断言覆盖**（原标注 E8 是误引） | ⚠ 实现存在但无触发点 |
| I6 | 凭据存储 | T-103 | WindowsCredentialStore：token 落操作系统凭据管理器（加密、随用户账户），不落明文文件 | `tools/test/e2e_test.py` **I4**：Python 写入 → 进程读回 + `state.json` 无 token（🤖 需沙箱外执行）；C++ 侧由 `feishu-cred-selftest` 命令验往返 | ✅ 通过（编译 + 代码审查）；🤖 E2E I4 |
| I8 | 待办提醒 | T-204 | `features/todo/TodoExtension`（IFeature 扩展，构造注入 bus + IScheduler + INotificationSink）；到点气泡 + 系统通知（经统一抑制规则）；删除后不提醒；未到期项跨进程持久到 `~/.workbuddy/pet-todos.json` | `--selftest` **E10~E14**（新增返回 id / 出现在列表 / 完成 / 完成后移除 / 删除后移除）+ **E18~E20**（到点弹提醒 / 提醒指向正确待办 / 完成后气泡收起且数据已变）；E2E I5 需沙箱外执行 | ✅ 通过（E10~E14 + E18~E20） |
| I11 | 待办解析层：词表驱动 + 不确定就问（T-276，D-56） | T-276 | **用户原话**：「我如果模糊的说一个事情，它如果不懂可以问我，而不是自己就去做」。<br>`features/todo/TodoIntent`（纯函数，不依赖 QObject/AI）：动作词表 + 时间词表 → 抽成 (事由, 时间) 两槽。<br>**四类路径**：两槽齐 → 直接建并明确告知建了什么；缺时间 → 反问"什么时候提醒你？"；缺事由 → 反问"提醒你做什么？"；时间模糊（月底/年底）→ 反问确认。<br>**反问是一等公民**：猜错的代价是"用户以为办成了、到点没反应、而他不去验证"；反问只是一轮对话。故模糊时间**绝不猜**。<br>**待办不依赖 AI 配置**：`sendMessage` 里待办分支放在 `isConfigured()` 检查**之前**——建待办是纯本地功能，用户没配接口时也该能用（这恰是最基础的功能）。<br>**动作词闸门防骚扰**：必须先命中"提醒我/记得/别忘"才进入解析，否则聊十句被问八次。 | `--selftest` **E10~E14 / E18~E20 同源链路**；待办解析层单测：① 纯函数层五类各一条（Ready/NeedTime/NeedTitle/Ambiguous/Ignore），并校验 title 与 dueAt 的**具体值**；② 真实链路层经命令 `todo-say` → `ConversationExtension::invokeTodoBridgeForTest` → 对话里**同一份** `m_todoBridge`，验"缺时间→反问且数量不变"与"补时间→真的 +1"。<br>**真机验证** `tools/test/verify_todo_chain.py` **4/4 全 PASS**：反问不建 / 补时间建成 `2026-12-15T09:00` / 一句两槽直接建 / 闲聊不触发。<br>**负向验证 2 组**：缺时间改成"默认明天九点" → FAIL；去掉动作词闸门 → "我今天好累"被误判 → FAIL。 | ✅ 通过（真机 4/4；解析层无独立 selftest 编号——原标注 E2x 越界，当前只有 E1~E20） |
| I10 | 意图匹配的精准度（T-275，D-56） | T-275 | **用户原话**：「我说连接这个词语，其实跟飞书没有任何关系，它自动就跟飞书关联在一起了……匹配需要更加精准一些」。<br>**两处根因（都不是设计如此）**：① `isFeishuStatusQuery` 判据写反——`if (!mentionsFeishu && !mentionsConnect) return false;` 用 `&&` 等于"提到一个就放行"，而状态词表里又有「连接」，一词自相命中直接返回 true；② 关键词表把 `任务`／`安排` 当飞书专用词，「我今天的任务好多」「这个安排挺好」都被拽去查飞书。<br>**修法**：① 改为"必须提到飞书"单条件，`mentionsConnect` 不再参与放行；② 删除通用词，并在词表旁写下**准入标准**——"脱离飞书语境也极常用"的词不得单独作触发条件；③ 同时把原来那条要求「连接好了吗」必须命中的旧断言**移到反例组**（它正是被用户点名的错误行为）。 | 意图判定为纯函数，**真机脚本** `tools/test/verify_feishu_chat_reply.py` 覆盖：`连接/连接好了吗/我要连接一下网络` 不触发，`我今天的任务好多/这个安排挺好` 返回空意图；正例 4 条（含「飞书」归属词）仍须命中。**负向验证 2 组**：判据改回 `&&` → `通用词不触发=0` FAIL；把「任务」加回词表 → 同样 FAIL。 | ✅ 通过（真机 6/6；原标注 E2x 越界，当前只有 E1~E20） |
| I9 | 飞书连接与通用查询（T-232/233/234，D-32 → D-33） | T-232 / T-233 / T-234 | **能连上飞书，并在对话或设置页问飞书上的事**。① `integration/FeishuConnector` 实现 `IConnector` 状态机，`connect()` 做**真实探测**；② **未连接时 `query()` 必须拒绝**，不返回空数据冒充"没数据"；③ 能力表数据驱动，本期 `attendance` / `todo` / `calendar` 三项，未知 id 报中文错；④ 错误分类给出**可操作*中文**：20003 授权码失效 / 20029 回调地址未登记（直接告诉用户要登记哪个地址）/ 20002 Secret 错 / 99991672 缺权限；⑤ **授权由DeskMate自己完成**（D-33）：`FeishuOAuthBackend` 走 OAuth 授权码 + `127.0.0.1:38217` 本地回环回调，token 存 Windows 凭据管理器；**不依赖任何外部程序**（原 `LarkCliBackend` 已删——lark-cli 是 WorkBuddy 装的，别人机器上没有）；⑥ 对话入口走 `FeishuBridge` + 本地意图识别（不用 function calling）；⑦ **产品不含任何工时口径**，也不要求填员工号（按授权用户的 `open_id` 查） | **真机脚本** `tools/test/verify_conn_state.py`（连接状态跨重启一致 8/8）+ `verify_feishu_chat_reply.py`（问"连上了吗"如实作答 6/6）；状态机/能力表的假后端注入由编译期与代码审查保证。**真机验证（已做）**：启动真实程序经命令通道驱动 —— 授权链接正确生成、回调端口真实可连、state 不匹配被拒、state 匹配走到换 token 并返回准确中文原因（假 code → "授权码已失效或被重复使用"）。正是真机验证揪出两个自测发现不了的缺陷：`HttpClient::send()` 遇 HTTP 4xx 丢弃响应体、`describeApiError()` 只读 `msg` 漏掉 OAuth 的 `error` 字段 | ✅ 通过（真机链路验证；原标注 E19/E20 已指向待办与提醒，属误引）；🤖 **完整授权闭环需用户先登记回调地址** |

### I-3. 连接状态与超时修复（D-37 / T-243）

| ID | 功能 | 对应任务 | 交付标准 | 验证方法 | 状态 |
|----|------|----------|----------|----------|------|
| I-16 | 模型超时不再误报 | T-243 | 根因不是网络慢，是**计时器没归位**：`m_connectTimer`(10s) 与 `m_idleTimer`(30s) 在 `chat()` 里同时启动，`onReadyRead()` 只刷 idleTimer **从不停止 connectTimer** → 慢首包（几秒才出第一个字）被"连接超时"误杀。<br>修：① 首包一到立即 `connectTimer->stop()`（首包到达本身即证明连接成功）；② 超时改三段语义——连接 15s / 首字 90s（推理型模型思考 20~60s 是常态）/ 流中途 30s；③ 失败文案区分"模型迟迟没开始回答"与"回答中途停住"，不再一律说"模型响应超时" | 真实对话验证：连续提问均正常返回；`tools/test/verify_conn_state.py` 中自检请求在 100s 内正常结束 | ✅ 通过（真机 8/8） |
| I-17 | 飞书连接状态跨重启保持 | T-243 | `FeishuConnector::m_state` 只活在内存，每次启动都是 `Disconnected`；而设置页显示"已连接"读的是另一套（token / authorizedUser）。两套状态各说各话 → "设置页绿点、一对话说没接入"。<br>修：启动时若本地有 token，`restoreSessionOnStartup()` **静默**探一次恢复状态（后端本就支持 refresh_token 续期，只是从没在启动时调用）。静默 = 失败不留红字，没网/被撤销就是"未连接"，具体原因等用户点「重新检查连接」。<br>另显示"上次连接成功：X 前"（`feishu-session.json`），与"此刻状态"分开——只有此刻状态时用户没法区分"从来没配好"和"临时断网" | **`tools/test/verify_conn_state.py` 8/8 PASS**：杀掉进程重启后飞书状态两次一致；`feishu-check` 命令返回可读结论 | ✅ 通过（8/8 真机） |
| I-18 | 问"飞书连上了吗"必须如实作答 | T-243 | 用户实测：设置页显示已连接，对话问"飞书连接成功了吗"却回"我本身不支持接入飞书，你可以打开飞书 App 去打卡"。<br>**根因**：这类问法不含"考勤/待办/日历"任何关键词 → `matchFeishuIntent` 为空 → bridge 不触发 → **问题被当普通聊天原文丢给模型**，模型不知道DeskMate有飞书能力，就按通用知识编了一句。**那句话是模型编的，不是程序写的**。<br>修：新增 `isFeishuStatusQuery()` 独立判定（**不塞进能力表**——能力表描述"能查什么数据"，要 scopes 要 API；"你连上了吗"没有数据可查也不该占权限），命中则 `describeStatus()` 由程序如实作答，区分"没填凭证/填了没授权/有 token 但失效"三种情况给三种下一步；system 提示明确告知模型"你已接入飞书，不要声称不能接入" | **`tools/test/verify_feishu_chat_reply.py`（新）6/6 PASS**：用用户实际打过的三句话真实发送，断言回复里**不得出现**"不支持接入飞书/没有接入飞书/打开飞书 App"等编造，且必须落到真实状态。修复后回答变为"App 凭证已填好，但还没完成授权，请到设置页点「连接飞书」"。<br>本项**没有任何 selftest 断言覆盖**（原标注 E2x 不存在，当前只到 E20）——证据只有真机脚本 | ✅ 通过（6/6 真机） |
| I-19 | 设置页直观显示模型连通性 | T-243 | 用户要求"设置页直观知道是否连接成功模型，比如上一次连接成功模型"。<br>做法：`checkModelConnection()` 发一次**最小真实请求**（"在吗"，限定只回一个字）——**配置齐 ≠ 能用**，密钥过期/地址写错/模型名不存在/额度用尽只有真请求才知道。结果显示"上次连接成功：刚刚 / 3 小时前"并持久化到 `~/.workbuddy/pet-conn-state.json`，重启后仍可见。<br>自检请求用 `m_connCheckRequestId` 单独标记：不进对话历史、不触发宠物情绪。另判一条——**接口通了但一个字都没回，不算成功**（多半被限流或模型拒答），否则用户拿去对话一样是空的 | `verify_conn_state.py` 断言：自检记录成功时间、成功时无残留失败原因、**结论跨重启保留**（实测 before="上次连接成功：刚刚" after 相同） | ✅ 通过（8/8 真机） |
| I-20 | 飞书考勤查询参数与 token 落盘 | T-248 | **"设置页说连上了、查询却报英文错" + "每次重启都要重新授权"两个问题一起修。**<br>① `employee_type=open_id` 非法——飞书 `field_violations` 原文写明 `options: [employee_id,employee_no]`；本产品其他接口都用 open_id，唯独考勤不收。<br>② `user_ids` 塞了 open_id——即使类型改对也查不到人。正解传**空数组＝查本人**，顺带绕开"该取 user_id 还是 employee_no"（两者在 user_info 里都要额外字段权限）。<br>③ 身份必须是**用户身份**——文档请求头写 `tenant_access_token` 是给应用身份的路，照抄会得到 99991672；用户身份授权时 scope 里已带 `attendance:task:readonly`，直接可用。<br>④ **超长 token 写不进凭据管理器**：Windows 单条目 blob 上限 2560 字节，超了 `CredWriteW` 失败 errno=1783；飞书 DPoP token 远超此限，旧 `saveTokens()` 又把 5 次 `set()` 的返回值全丢弃 → 两个 token 键静默失败、短值全成功 → 当次会话正常、**重启必须重新授权**，日志毫无痕迹。修：凭据层透明分片（>2560 按 512 字符切块存 `<key>#<i>`，`<key>#count` 记块数，读取拼回，旧整块仍可读、覆盖写先清旧分片），`saveTokens` 逐项查返回值并记 `m_persistError`。<br>另：`describeApiError` 补 99992402，把 `field_violations` 的字段名与合法值挖出来给人看 | **`tools/test/verify_cred_chunking.py`（新）11/11 PASS**：2560 可写 / 2561 报 1783 / 4000 与 8000 字节分片读写一致 / 覆盖写不残留 / 删除干净。**`feishu-cred-selftest` 命令**直接调真实 C++ 凭据层：3165 与 9884 字节均 `writeOk/roundTrip=True`（旧代码这两个尺寸必然 1783）。本项 selftest 断言**已随宠物删除**（原编号不存在，当前只到 E20），现有证据为两个真机脚本 | ✅ 通过（11/11 + 字段往返 + 负向验证） |
| I-21 | 配过就自动连（AI + 飞书，含重启） | T-249 | 用户要求"上一次配置了就自动连上，不需要我每次都主动说一句，飞书也别每次都要授权"。<br>**飞书半：代码早就有，但一直没生效**。`restoreSessionOnStartup()` 本身逻辑正确（只在有 token 时才探、静默探测、失败呈现"未连接"而不是红字），可它读的 `hasToken()` 走凭据管理器，而 token 从来没写进去过（I-20 ④号根因）。**问题在它依赖的前置条件上，不在它自己**，所以这一侧一行代码没改，I-20 修好后它就自然成立。<br>**AI 半：确实缺**。`checkModelConnection()` 只挂在调试命令 `conv-check-model` 上，只有验证脚本会调，用户点开程序时从没跑过——"上次连接成功：X 前"于是永远停在脚本跑过的那一次。新增 `restoreModelConnectionOnStartup()`，`AppCore::initialize()` 末尾调用（飞书那次之后）。**关键一句是"走内置免费通道就直接返回"**：`checkModelConnection()` 配置不全时会写"接口配置不完整"并落盘，启动时照它跑，会让一个从没配置过的用户开机第一眼看到红字——那不是错误，是"还没开始"。<br>**第一版判据写错、差点交出去**：用的是 `m_llm->isConfigured()`，而内置通道 `authOptional=true` 让 `isComplete()` 恒真 → 对首次安装用户也返回 true，保护为零（启动照样真发请求、失败还落红字）。正确判据是 `m_usingDefault`。**这个缺陷只在"未配自定义接口"状态下成立，开发机永远已配置，非真机切通道测不出来。**可直接同步调用，不必挪进定时器：它是**异步**的（`chat()` 返回 requestId、结果走信号回来），不阻塞窗口出现；飞书那次是同步 probe，时序不同。 | **`tools/test/verify_startup_guard.py`（新）5/5 PASS**（自定义通道会查 / 免费通道不查，含负向验证）+ **`tools/test/verify_autoconnect.py`（新）11/11 PASS**：AI `lastModelOkAt` 启动后被刷新（19:22:00→19:22:27，证明真发了请求，不是只读了旧记录）；飞书启动即 `state=2 已连接`、`authorizedUser=王懿伦`；凭据里 `accessToken` 分片 **6 块 / 合计 2649 字节**——**只超出 2560 上限 89 字节**，这就是旧代码必然失败的全部距离；杀进程重启后仍已连接、用户名仍记得；重启后真查考勤返回 **13 条**记录。。**另修**：完整模式下 E11 偶发 `toggles=0/2`（`-Quick` 连跑 5 次全过）——打开面板后只等固定 100ms 就去合成点击，与启动自检的网络请求叠加时布局还没完成，点击落空；改为等"窗口可见 + 控件有非零尺寸"再点。**还抓到一条更严重的**：自测 E20 造「未连接」状态时调 `disconnectFeishu()`（它按语义会清 token，对用户点「断开」是对的），却从不还原——**跑一次自测就删掉用户真实授权**，正好抵消本诉求。修：断言前快照、断言后写回，并把「还原成功」纳入 E20 判定。**这条修完还验不了**（本机授权已被删、E20 只打「无需还原」），故另写两个脚本注入假 token 独立取证：`verify_auth_snapshot.py` 10/10（快照→清空→还原逐字段一致，含负向）、`verify_selftest_keeps_auth.py` 8/8（注入→跑完整自测→凭据里 6 块/3000 字节原样还在，含负向） | ✅ 通过（11/11 + 5/5 + 10/10 + 8/8 真机 + 重启复验） |

### I-2. 界面收敛与图片输入（D-36 / T-236~T-241）

| ID | 功能 | 对应任务 | 交付标准 | 验证方法 | 状态 |
|----|------|----------|----------|----------|------|
| I-10 | 宠物尺寸固定为单一小尺寸 | T-236 | 三档（small/medium/large）全删，`Main.qml` 固定 `petSize=110`（原 small=130，按用户"再小一点"再降 20），`PetView.sizeScale` 恒 1.0。`PetModel::setSize()` **强制落回 small 而非空实现**——旧配置文件存着 medium/large，空实现会让旧值继续生效。`PetEngine::cyclePetSize()` 与 `kSizeCycle[]` 整块删除 | `--selftest` **E11** 三重断言：控件不存在（`findChild("sizeRepeater")==nullptr`）+ 值固定（`sizeId()=="small"`）+ API 已移除（`indexOfMethod("cyclePetSize()")<0`）；STEP3 设 large 后读回必须仍为 small | ✅ 通过（E11 + STEP3） |
| I-11 | 砍掉拖入密钥导入，只留手动输入 | T-237 | 删设置页整块拖入导入（`llmDropArea`/`llmImportButton`/`llmPathField`/`llmImportStatus`）与后端 `importCustomConfig`/`importError`/`customDirty`/`m_pendingApiKey`/`importResult` 整套；命令通道 `conv-import` → `conv-set-api`。理由：D-34 已让三字段可编辑 + 自动落盘，拖入成了第二套入口——同一件事两个入口必然有一个先坏 | `--selftest` E15/E16（通道切换语义不变）；**真机**：`conv-set-api` 设置后 `conv-status` 回读一致；`verify_persist.py` 跨重启读回 | ✅ 通过 |
| I-12 | 宠物窗口不得超出屏幕范围（**用户第二次报同一问题**） | T-238 | 根因**不是算法写错，是同一件事有两份实现**：`PetEngine::clampToScreen`（`kMinVisiblePx=80`）与 `WindowDragHelper::clampToScreen`（`kMinVisiblePx=60`），常量不一致且都只保证"左上角附近留点可见"。用户存档 `x=1828`、屏宽 1920、窗宽 260 → 右边界超 168px，只留左上角 80px 在屏内，宠物图形完全在屏外。<br>修法：① 删 `PetEngine` 那份，只留 `WindowDragHelper` 一份，前者委托；② 语义改**整窗完整落在 `availableGeometry()` 内**；③ 补 `resetPositionToCenter()` 自救入口（右键菜单「把宠物挪回屏幕中央」）——窗口真出屏时连右键菜单都点不到，没这个只能改配置文件 | `--selftest` **E10**：正向跟手 + 反向 + 抗窗口漂移 + 持久化 + **整窗在屏内** + **负向越界恢复**（强摆到屏外再 clamp 必须被拉回）。<br>**关键反省**：原 E10 断言 `x <= avail.right() - kMinVisiblePx + 1` 把缺陷当成了正确行为，所以超屏一路绿灯 | ✅ 通过（E10 含负向用例） |
| I-13 | 对话支持图片（用户发图 + 模型看图） | T-239 | 三层贯通：`ChatMessage.imagePaths` → `OpenAiLlmClient` 构造多模态 content 数组（`{"type":"text"}` + `{"type":"image_url","image_url":{"url":"data:image/png;base64,…"}}`）→ QML 待发缩略图预览/移除按钮/气泡缩略图。<br>**base64 内联不走图床**：用户发的图不该上传第三方；体积 ×1.37，单图上限 10MB，最多 4 张。<br>**先拦而不是假装支持**：实测免费通道 `text.pollinations.ai` 返回 `{"error":{"message":"This model does not support image input"}}`，故免费通道下直接拒绝并说明原因，选图按钮按 `supportsImages()` 置灰 + ToolTip——不让人点了才被拒。<br>**校验顺序**：先判通道能力，再判文件存在性（否则免费通道下传相对路径会报"图片不存在"而非真正原因）。不存在的图片必须明确拒绝，不静默降级成纯文本。<br>**选图对话框**：`Qt.labs.platform` 未部署 → `module not installed` → 整个 ChatPanel 加载失败（E14/E18 真 FAIL）；最终用纯 Win32 `GetOpenFileNameW`，0 新增体积 | **`tools/test/verify_images.py`（新，真机驱动）4 项**：通道能力判定 / 免费通道带图被拒 / 超大图拒绝并报大小（实测 11MB → "图片太大（11 MB），请选择 10 MB 以内的图片"）/ 不存在的图片明确拒绝（实测报出具体路径）/ 消息 `images` 字段传给 QML。<br>`--selftest` E14（气泡渲染）+ E18（对话页可拖动）确保 ChatPanel 未因新增模块整体加载失败 | ✅ 通过（4 项真机 + E14/E18） |
| I-14 | 校验前置：门禁 52s → 6.6s | T-240 | 实测三项慢检查合计 46s（`check-selftest-restore` 33.9s + `check-no-console` 6.3s + `check-single-instance` 5.6s），而这三项**在 `selftest.ps1` 完整模式里已经跑过**，门禁再跑是纯重复。改为：自测通过写 `build-ninja/.selftest-passed`（时间戳 + HEAD + `restore=ok console=ok single=ok`），门禁读标记 + `tools/dev/stamp-age.py` 校验时效。**标记过期或 HEAD 不匹配强制重跑**，不放过脏状态。配套修 `build.ps1`：原先只在目录不存在时 configure，删了 `CMakeFiles` 但目录还在 → `rules.ninja` 加载失败 | 实测门禁耗时 52s → **6.6s（-87%）**；`stamp-age.py` 时效判定（过期强制重跑）；HEAD 变更后重跑验证 | ✅ 通过 |
| I-15 | 工作区冗余体检与清理 | T-241 | 183M → 85M（-54%）。**156M 是构建产物**（`build-debug`/`installer-staging`/`CMakeFiles`，可再生）已清，`bin/DeskMate.exe` 按用户选择保留。<br>**但"变慢"的真因不是仓库体积，是会话语境 18MB**——每轮请求全量带上。按用户"教我怎么做，我自己决定"，只给方法（`docs/todo/待您处理.md` 第五节），**不擅自删个人会话数据** | `du -sh` 前后对比；清理清单逐项核对可再生成性 | ✅ 完成 |



### J. 大模型接入与界面（⚠ 本节整体重写，原条目描述的对象多已不存在）

> ⚠ **本节曾是全文件错误最集中处（T-292 校正）**。三类问题叠加：
>
> ① **断言编号全部错位**。原 J1 写 `E13`、J2a 写 `E15`、J3/J8 写 `E14`、
>    J6/J12 写 `E16`、J11 写 `E18`、J14 写 `E2x`——现在的 `E13` 是"完成后从列表移除"、
>    `E15` 是"任务通知开关开启时不被抑制"、`E14` 是"删除待办从列表移除"、
>    `E16` 是"无提醒时收起是空操作"、`E18` 是"到点待办弹出提醒"，
>    **与被描述的功能毫无关系**；`E2x` 干脆不存在（当前只到 E20）。
> ② **描述的对象已不再被实例化**。`ChatPanel.qml`（982 行独立窗口）、
>    `SettingsPanel.qml`、`FeatureManual.qml` 三个文件仍留在 `qml.qrc` 里，
>    但**全仓没有任何一处 `ChatPanel { }` 之类的实例化**。当前界面是
>    `MainWindow.qml` 的导航 4 页 + `pages/` 下四个嵌入式页面（Loader 按需加载）。
> ③ **已删除的控件仍写成可用**：配置文件拖放框、备用通道开关、页头拖动。
>
> 本节按"当前真实存在的东西"重写。判据一律写**可复现的命令/文件位置**，
> 找不到自动化证据的如实写"代码审查"。

| ID | 功能 | 对应任务 | 交付标准 | 验证方法 | 状态 |
|----|------|----------|----------|----------|------|
| J1 | 大模型接入（OpenAI 兼容流式） | T-205 | `integration/OpenAiLlmClient`：`POST {baseUrl}/chat/completions`（`stream:true`），SSE 增量经 `deltaReceived` 逐段报出、结束发 `finished`；可取消；错误转用户可读中文（401 密钥无效 / 429 额度用尽 / 404 地址错误 / 超时 / 5xx） | `--selftest` E5 只覆盖"托盘往返"，**与本项无关**（原标注 E13 是误引，E13 现为"完成后从列表移除"）。本项真实证据：`tools/test/verify_persist.py` 跨重启读回配置；流式与错误分类为**代码审查**（`OpenAiLlmClient.cpp` 的 `onReadyRead` / `describeHttpError`） | ✅ 实现存在（编译 + 代码审查 + verify_persist） |
| J2 | 接口配置可随时更改 | T-205 / T-210 / T-211 | 自定义接口不从安装包、也不从代码预置，只由用户在**设置页**（`pages/SettingsPage.qml`）填写 baseUrl / model / apiKey 三项，点保存后落盘并对下一次请求生效。密钥只存 Windows 凭据管理器（`DeskMate/llm.apiKey`），不落明文。<br>⚠ **原文写的"虚线拖放框导入配置文件"已删除**（T-237 / D-34）：`llmDropArea` / `llmImportTitle` / `llmImportButton` 全仓 **0 命中**。现在是三字段手工填写 | 代码审查 `pages/SettingsPage.qml` 三个 `FormField` + `AppCore` 的 `conv-set-api`/`conv-save` 命令；`python tools/test/verify_persist.py`：写入 → 重启 → 读回一致 | ✅ 通过（三字段手工填写；拖放框已删） |
| J2a | 自定义接口需手动开启（默认免费） | T-210 | 默认始终使用内置免费通道。设置页有"使用自定义接口"开关（`Switch` + `conversation.customEnabled`），**默认关闭**；未开启时下方自定义区域整体 `enabled: false` 并置灰。**"是否使用自定义接口"只由这个开关决定**：即使本地已存有完整自定义配置，只要开关没打开就仍走免费通道 | `conv-status` 命令返回 `customEnabled` / `usingDefault` 两个字段（`AppCore.cpp:669`）；`conv-custom <0|1>` 命令可直接翻转开关供脚本验证。**负向验证**：改判据为"配置完整就用自定义" → `customEnabled=false` 时 `usingDefault` 仍须为 true | ✅ 通过（命令通道可验；原标注 E15 是误引） |
| J3 | 对话页（嵌入式，导航第 1 页） | T-206 / T-286 / T-912 / T-913 | `ui/qml/pages/ChatPage.qml`（233 行）：页头 + 消息列表 + 输入框 + 发送/停止。回复逐字出现；发送中可"停止"。**当前只有主路径**——发图、清空按钮、滚动跟随、"回到最新消息"按钮**尚未迁入**（迁移路径见该文件头部注释：T-287 起逐条搬，搬完删 `ChatPanel.qml`）。<br>⚠ 原文写的"点击宠物弹出侧边窗口 340×440"已不成立：宠物已删，本页是主窗内嵌页 | 代码审查 `pages/ChatPage.qml`；`--selftest` **E7**（默认页 = chat）+ **E8**（切页生效）保证本页能被导航加载。**E14 是"删除待办"，与本项无关**（原文误引） | ⚠ 主路径可用；发图/清空未迁入 |
| J4 | 情绪联动 | T-206 | ~~回复完成后按内容极性触发宠物动画（Happy / Confused）~~ | 全仓 `celebrate` 0 命中；宠物动画体系已随 `PetModel` 删除。**本项已不存在** | ❌ **已随宠物删除** |
| J5 | 对话历史持久化 | T-206 | 最近 **50** 条消息存 `~/.workbuddy/pet-conversation.json`（`kMaxMessages = 50`，`QSaveFile` 原子写）；重启后对话页恢复历史 | 代码审查 `features/conversation/ConversationExtension.h:281`（`kMaxMessages`）+ `.cpp:63`（路径）；`verify_persist.py` 跨重启读回。⚠ **"清空"按钮在 `ChatPanel.qml` 里有（`chatClear`，两段式确认），但那 个窗口没被实例化**，所以当前界面上**没有清空入口** | ⚠ 持久化在跑；清空按钮不在当前界面 |
| J6 | 备用通道 | T-206 / T-212 | ~~备用通道默认关闭；额度用尽时不自动切换到计费接口；开启后额度用尽自动切到备用通道重发~~ | 全仓 `fallbackSwitch` **0 命中**，`fallbackEnabled` / `fallbackActive` / `canUseFallback()` 均已删除（仅 `ChatPanel.qml:718` 留一句注释说明属性被删）。**本项已不存在** | ❌ **已删除**（D-34） |
| J7 | 内置免费通道（开箱即用） | T-209 / T-210 / T-211 | 安装包与代码只自带内置免费通道（Pollinations，无需密钥），装好即可直接聊天，这也是默认通道。设置页如实告知当前通道，并可一键"恢复内置免费通道"。**权衡（已在界面告知）**：内置通道是第三方公共服务，对话内容会发送到外部服务器，不保证稳定性和速度 | 零配置启动 → `conv-status` 返回 `usingDefault=true`；`conv-send <文本>` → 收到回复。⚠ 原文此处写"把配置文件拖进虚线框"已不成立，见 J2 | ✅ 通过（命令通道实测） |
| J8 | 托盘菜单与窗口控件 | T-213 / T-214 | 主窗**保留系统标题栏**（`AppShell.cpp:67`：`setFlag(Qt::FramelessWindowHint, false)`），最小化/关闭/拖动都由 Windows 原生处理。<br>托盘右键菜单（`AppShell::showTrayMenu()`）：**打开 DeskMate / 隐藏到托盘 / 退出**三项（`core/AppShell.cpp:265-268`）。<br>⚠ 原文写的"对话窗口三个常驻按钮（清空/最小化/关闭）"在 `ChatPanel.qml` 里存在但**该窗口未实例化**；"单击宠物不再弹卡片"随宠物删除已无意义 | 代码审查 `AppShell::showTrayMenu()` 的 `AppendMenuW` 三行；`--selftest` **E5**（收进托盘→再唤回）+ **E2**（托盘图标已创建）。**E14 是"删除待办"，与本项无关**（原文误引） | ✅ 通过（托盘菜单 + E2/E5） |
| J9 | 单实例（重复启动不产生第二个窗口） | T-220 | 已有实例在跑时，再次启动**不会出现第二个主窗**：新进程发激活消息给旧实例后自行退出（退出码 0），旧实例窗口被提到前面 | `python tools/dev/check-single-instance.py`：起两个实例 → 第二个 8s 内自行退出、首实例存活、可见窗口数不变。负向验证：`tryLock()` 改回「先 `removeServer` 再 `listen`」→ 8s 仍未退出，精确 FAIL | ✅ 通过（正负向双验） |
| J10 | 测试分级（按改动选择验证范围） | T-221 | 日常改动不必等全套：`selftest.ps1 -Quick` 只跑行为断言（约 5s）；完整模式覆盖 **E1~E20** + 三项环境检查；`plan-tests.py` 按 git 改动推导该跑哪些断言；`-Quick -Only E9,E11` 可只跑指定编号 | `.\tools\dev\selftest.ps1 -Quick` 通过；`.\tools\dev\selftest.ps1` 完整模式全绿；`python tools/dev/plan-tests.py` 输出与改动相符。⚠ `-SkipHeavy` 参数**已删除**（它跳的 E11 皮肤/尺寸段已随 PetModel 消失，留着只能跳过不存在的东西） | ✅ 通过 |
| J11 | 窗口拖动 | T-222 | ⚠ **本项已不成立**。主窗保留系统标题栏，拖动由 Windows 原生完成，无需自绘拖拽。<br>`platform/WindowDragHelper` 类仍存在，`ChatPanel.qml` / `SettingsPanel.qml` / `FeatureManual.qml` 里也仍有 `if (windowDrag) windowDrag.begin(...)` 的调用，但 **`windowDrag` 从未注册到 QML 上下文**（`AppShell`/`AppCore` 均无 `setContextProperty("windowDrag", ...)`），因此这些代码是**死代码**；而这三个窗口本身也未被实例化 | 代码审查：`grep -rn '"windowDrag"' --include=*.cpp` → **0 命中**；`AppShell.cpp:67` 的 `FramelessWindowHint=false`。**E18 现为"到点待办弹出提醒"，与本项无关**（原文误引） | ❌ **不再适用**（原生标题栏） |
| J12 | 免费通道下备用通道开关禁用 | T-223 | ~~免费通道下「启用备用通道」开关禁用且无法强开~~ | 备用通道整体已删（见 J6），本项随之不存在。全仓 `fallbackAvailable` 0 命中 | ❌ **已删除** |
| J13 | 皮肤/尺寸切换按需测试 | T-224 | ~~`--skip-heavy` 跳过 E11 的皮肤/尺寸切换段~~ | 皮肤与尺寸已随 `PetModel` 删除；`selftest.ps1` 的 `-SkipHeavy` 参数**已移除**（头部注释写明"留着一个只能跳过不存在的东西的开关，比没有更容易误导"）。`sizeRepeater` / `cyclePetSize` 全仓 0 命中 | ❌ **已删除** |
| J14 | 功能页（导航第 3 页） | T-277 / T-286 | `ui/qml/pages/FeaturesPage.qml`（206 行）：左侧分类 + 右侧条目，数据来自 `features/manual/FeatureManual`（C++ 注入为 `featureManualModel`）。**四个固定分类**：时间提醒 / 网络查询 / 飞书办公 / 对话 AI。**飞书条目不写死，遍历 `feishuCapabilities()` 动态生成**；配置卡片在 `FeishuSetupCard.qml`，设置页不再有飞书区块。<br>❌ **T-292 查出：飞书配置界面当前无法触达（真实功能缺口，不是文档问题）**。`FeishuSetupCard.qml` **只被 `FeatureManual.qml:456` 引用**，而 `FeatureManual.qml` 是 T-286 之后**没有实例化点**的旧独立窗口；`pages/FeaturesPage.qml` 只渲染分类列表与条目（全文仅 1 个可点控件 = 切换分类，**零个输入框**）。托盘菜单也只有 4 项（打开/隐藏/分隔/退出）。结论：`FeishuExtension::saveAppCredentials()` 在 API 层完整可用，但**没有任何 QML 界面能调到它**——用户按 README 说的「设置 → 飞书接入 → 填 App ID」走不通，**设置页和功能页都没有这块 UI**。本项原判 ✅ 的依据是「代码存在 + E6/E8 通过」，而 **E6 只验『导航有 4 页』、E8 只验『切页生效』，都不看页内有什么**——这正是它能被误判为通过的原因。已在 README 与待您处理中如实标注为待补齐。<br>`available` 与 `needsSetup` 是两个字段：网络查询 4 条当前 `available=false`，界面显示「开发中」而非「未开通」。<br>⚠ 原文写的"右键菜单「查看功能」→ 打开独立页面"已不成立：现在是导航栏切页，`FeatureManual.qml` 那个独立窗口未被实例化 | 代码审查 `features/manual/FeatureManual.cpp`（四个分类 id：`reminder`/`web`/`feishu`/`ai`；`webEntries()` 四条 `available=false`）；`--selftest` **E6**（导航 4 页）+ **E8**（切页生效）。**E2x 不存在**（原文误引，当前只到 E20） | ⚠ **降级为「部分通过」**：功能页结构 ✅（E6/E8 只覆盖「导航有 4 页」「切页生效」，**验不到页内内容**）；**飞书配置入口 ❌ 缺失**（T-292） |

---

## 二·五、🤖 标记说明：E2E 脚本就绪，待沙箱外执行

`tools/test/e2e_test.py` 已实现（纯 Python 3 + ctypes，无需第三方库），覆盖 B3/C1/C2/C5/G3/H1/H2/H3/I4/I5。
**开发环境沙箱策略禁止"后台启动 GUI 进程 + 外部进程注入输入/通信"**（`subprocess.Popen`/`Start-Process`/`Start-Job` 均被拦截），
因此这些用例无法在开发沙箱内执行，需在普通 PowerShell 中运行一次：

```powershell
cd F:\桌面宠物
python tools\test\e2e_test.py            # 全部用例，约 30 秒；报告写入 e2e-report.json
python tools\test\e2e_test.py --only B3,C1,C2   # 只跑输入注入类
python tools\test\e2e_test.py --only I4,I5     # 只跑跨进程持久化类
```

退出码：0=全部 PASS；1=有 FAIL（产品缺陷）；2=有 SKIP（SendInput 被拒，非产品缺陷）。
已在沙箱内完成的替代验证：B1/B2/C4/C3/G3 的进程内断言（`--selftest` E1~E5）。

### 2026-12-11（**T-232/233/234：飞书连接与通用查询——D-32 方向纠偏后重做**）

| 项 | 内容 |
|---|---|
| 缘起 | 用户 D-32 明确纠正方向："我不是让你算工时，我是需要你支持连接飞书……工时什么规则你跟不要关……工时规则你也不需要保留"。**产品职责重定为"连得上 + 查得到 + 说得清"，不含任何口径**。同时用户拒绝重复授权："别让我在管理员那里重复重复授权了，之前授权规则就行"；查询范围要求"一次做通用飞书查询" |
| 认证方案（免用户操作） | 不自建 OAuth、不要求 App Secret、不要求去后台申请权限，**直接借本机 `lark-cli` 已有登录态**。用户在设置页点一下「连接飞书」或对话里说"连一下飞书"即可。代价：lark-cli 由 WorkBuddy 安装、不随DeskMate分发 → 用 `IFeishuBackend` 接口隔离，后端可替换（自建 token / 别的 CLI 只加实现） |
| 分层落位 | `interfaces/IConnector`（已有）← `integration/FeishuConnector` ← `integration/LarkCliBackend`（实现 `IFeishuBackend`）← `features/feishu/FeishuExtension`（IFeature）→ 由 `AppCore` 组合根装配。`check-deps.py` exit 0，无跨层反向依赖 |
| 状态机 | `Disconnected → Connecting → Connected / Error`。**`connect()` 做真实探测**（实际调一次 `lark-cli auth status`）而非读本地标志；探测失败进 `Error` 并保留可读原因。`query()` 在非 `Connected` 状态**直接拒绝**，返回"尚未连接飞书，请先在设置里连接，或对我说\"连一下飞书\""——**不允许返回空数据冒充"没数据"** |
| 能力表（数据驱动） | `FeishuCapability{id, displayName, description, scopes, keywords, requiresRange, readOnly}`，非 if 链。本期 3 项：`attendance`（考勤/打卡/上下班/出勤/加班）、`todo`（待办）、`calendar`（日程）。未知 capability 返回明确中文错误而非空结果。加能力 = 加一行表项 + 后端一个分支 |
| 对话入口（不用 function calling） | `FeishuBridge`（`std::function`，由 `AppCore` 注入到 `ConversationExtension`，**避免 feature 直接依赖 integration**）。链路：用户输入 → `matchFeishuIntent` 本地关键词匹配（最长命中优先）→ 真实查询 → 结果作为系统消息注入对话上下文 → 模型组织人话。选本地匹配的理由：内置免费通道不支持 `tools` 字段，本地匹配零依赖、可单测、不依赖模型能力 |
| 产品不给口径（写进提示词） | 对话中若用户问工时但未交代规则，系统消息要求模型**必须先问清规则再算，绝不能自行假设一套规则并给出看起来很确定的数字**。理由：算错比查不到更糟——用户会当成真的 |
| 踩坑①：可执行文件定位（四次误判） | ① npm 目录下 `lark-cli` 是**无扩展名 sh 脚本**（shebang），QProcess 直接拉起静默无输出；② 自套 `cmd.exe /c` 补引号 → `The filename, directory name, or volume label syntax is incorrect`；③ `.cmd` 内部调裸 `node`，而DeskMate进程 PATH 里没有 node（BuildKit 版 node 在 `~/.workbuddy/binaries/node/versions/`）；④ **最终用 `node_modules/@larksuite/cli/bin/lark-cli.exe`（50MB 原生 exe）成功**——线索来自 lark-cli 自己的日志里 `cmdline=...\bin\lark-cli.exe`。`resolveLarkCli()` 按"原生 exe → node+run.js → .cmd"优先级回退 |
| 踩坑②：Windows 引号吞字符 | JSON 参数直接进命令行会被引号转义搞坏（尤其中文与嵌套引号）。改走 `@file`：写入 `QTemporaryDir` 下的 JSON 文件，命令行传 `@path`。实测 31/77 字节内容完整 |
| 踩坑③：**受限环境识别（关键）** | 在 WorkBuddy 代理进程内**任何子进程都无法启动**：连 `cmd.exe /c echo hi` 都是 `exit=5` 且 stdout/stderr 全空。排查时先后误判为"路径含空格/用了 .cmd/HOME 未设置/GUI 子系统/JSON 内容错"，逐个做最小实验证伪后才定性。**修复**：`stdoutBytes.isEmpty() && stderrBytes.isEmpty() && exitCode != 0` → 明确提示"当前环境似乎禁止程序启动子进程（例如安全沙箱限制），请在正常桌面环境运行DeskMate"，**不误报成"lark-cli 版本不匹配"** |
| 权限错误分类 | `99991672` / `missing_scope` → 中文"缺少飞书权限：X" + `authHint()` 返回一行可复制的 `lark-cli auth login --scope "..."`。不把权限错误说成网络错误 |
| 删除旧方向代码 | `core/WorkHoursCalculator.h/.cpp`（硬编码午休 11:45–13:00、周均÷天数×5、差额 9.3×天数）、`tools/test/data/e19-attendance-2026-11.json`、`app/main.cpp` 里 E19 工时断言（106 行）、`CMakeLists.txt` 条目。**断言范围保持 E1~E20 不变**（旧 E19 编号让给新 E19） |
| 设置页入口 | 新增第 5 张卡片「飞书接入」：后端名、状态点 + 状态文字、员工号输入框（`placeholderText`）、连接/断开按钮、错误行、能力表项列表。控件名 `feishuCard` / `feishuEmployeeField` / `feishuConnectButton` / `feishuDisconnectButton` / `feishuErrorText` / `feishuCapabilityRepeater` |
| 断言 E19（连接器六项） | ① 状态机完整（断开→连接中→已连接→断开）；② **未连接时 `query()` 必须被拒**；③ 能力表可枚举且 3 项齐全；④ 未知 capability 报错且错误文案包含 id；⑤ 权限错误（99991672）分类为权限而非网络；⑥ 后端失败进 `Error` 且 `lastError` 可读。用 `FakeBackend` 注入，不依赖真实网络 |
| 断言 E20（对话入口） | 意图命中：`查一下我上周的打卡` → `attendance`；`帮我看看待办` → `todo`；`明天有什么会` → `calendar`；`今天天气怎么样` → 空（不误触发）。未连接时对话返回引导语而非报错 |
| 负向验证 | ① 去掉 `FeishuConnector::query()` 的 `Connected` 判断 → E19 子项 ② FAIL；② 去掉 `matchFeishuIntent` 的"无命中返回空"（改成默认返回 `attendance`）→ E20 的"天气"用例 FAIL。两处均精确复现，证明断言有效 |
| 验证 | `--selftest` **E1~E20 全 PASS、退出码 0**；`check-deps.py` / `check-doc-sync.py` / `check-doc-facts.py` 三项 exit 0；`grep -ri "WorkHoursCalculator\|1.25h\|9.3"` 在 `core/ integration/ features/ app/ ui/` 零命中 |
| **未做（环境所限，如实记录）** | **无法在代理沙箱内端到端验证真实飞书查询**（子进程全被拦截）。已由用户在正常桌面会话验证——见 `docs/todo/待您处理.md` 第一节。代码按正常桌面环境编写，沙箱内的失败会被正确识别并提示，不会伪装成成功 |
| 文件 | `integration/IFeishuBackend.h`（新）、`integration/FeishuCapabilities.h/.cpp`（新）、`integration/LarkCliBackend.h/.cpp`（新）、`integration/FeishuConnector.h/.cpp`（新）、`features/feishu/FeishuExtension.h/.cpp`（新）、`core/AppCore.h/.cpp`、`features/conversation/ConversationExtension.h/.cpp`、`app/main.cpp`、`ui/qml/SettingsPanel.qml`、`CMakeLists.txt`、`tools/dev/selftest.ps1`、`docs/test/TESTING.md`、删除 `core/WorkHoursCalculator.h/.cpp` + `tools/test/data/e19-attendance-2026-11.json` |

### 2026-12-11（T-230：工时计算核心算法 — **❌ 已撤销，见上方 T-232 条**）

> **本条保留作历史记录，功能已按 D-32 全部删除。** 下面描述的代码与断言在原地已不存在。

| 项 | 内容 |
|---|---|
| 范围 | `core/WorkHoursCalculator`（纯算法、零 IO、零网络）+ `--selftest` **E19**。飞书网络层未做——无权限无法端到端验证，写了也只会是假 PASS |
| 断言 E19 | ① **黄金样本**：真实历史考勤快照（2026-11-01~11-24，24 天，`tools/test/data/e19-attendance-2026-11.json`）走真实计算路径，断言五项：工作日 **145.92h** / 周末 **5.59h** / 天数 **16** / 合计 **151.51h** / 周均 **47.35h** / 差额 **−2.71h**（期望值取自 `工时统计规则.md` §7，非实现自算）；② **午休三边界**：09–18→净 7.75h、07–11:30→4.50h、08–12:30→3.75h；③ **单边卡不计入**：只有上班卡 → 返回失败且 `workdayCount==0`，进入 `incomplete` 待提示 |
| 负向验证 | 两组均精确 FAIL：① 午休改"固定扣 1.25h" → `sample=0 lunch=0`，周均 46.57（期望 47.35）、差额 −0.21；② 周末日也 `++workdayCount` → `天数=18(期望16)`，周均 42.09、差额 15.89。证明断言既验"算得对不对"也验"天数有没有算错" |
| 数据时点教训 | 同一区间的 9 份历史快照逐一比对，只有 `attendance_nov4.json`（11/24 14:22 拉取）精确复现基准；更晚的 `nov5`（20:08）因多了一天完整打卡而算成 153.80h / 17 天。**快照不锁死，断言就不稳定**——这与口径文档 §6.1"必须用当下最新数据、不得用历史缓存"是同一件事的两面 |
| 跨天班段 | 口径未定义（如夜班跨 24:00），实现**保守返回 0 并在 `note` 标注**，不擅自猜测时长，避免"看起来算了但算错" |
| 权限核实副产品 | 用户提供的 221 个权限码经实测属**用户身份**页签；**应用身份**页签仍缺 `attendance:task:readonly`（`--as bot` → 99991672）。反向验证：`im:chat:read` 是 bot 有、user 无，坐实两套独立。详见 `REQ-201 §6.1` |
| 验证 | 完整自测 **E1~E19 全 PASS、退出码 0**；`check-doc-sync` / `check-doc-facts` / `gen-html-docs --check` / `check-deps` 四项 exit 0 |
| 文件 | `core/WorkHoursCalculator.h`（新）、`core/WorkHoursCalculator.cpp`（新）、`tools/test/data/e19-attendance-2026-11.json`（新）、`app/main.cpp`、`CMakeLists.txt`、`tools/dev/selftest.ps1`、`docs/test/TESTING.md` |

### 2026-12-11（T-229：流程门禁加固——把可绕过的规则变成强限制）

| 项 | 内容 |
|---|---|
| 缘起 | 用户指出"规则由人定，AI 不一定遵守"，要求核查是否每次都真按门禁执行；若不是，就把门禁完善到强限制 |
| 核查方法 | **构造绕过场景实测**，而非读代码推断。三个缺口全部靠实测发现 |
| 缺口①：校验对象错误（最危险） | 门禁脚本用 `open(path)` 读**工作区**，而 `git commit` 写入的是 **index**。实测：README 改「99 项」→ `git add` → 工作区还原「58 项」→ 门禁报 "✅ 关联文档同步" 并放行，**但仓库里存的是 99 项**。属完全静默的绕过，比没有门禁更误导 |
| 缺口②：不检查分支 | 实测 main 直提，门禁 7 项全过。**这正是 T-226"跳过阶段 3"的结构性原因**——`WORKFLOW` 写了"不得跳过"，但物理上无任何拦阻 |
| 缺口③：不检查自测 | 实测改 `core/PetEngine.cpp` 后零自测照样放行 |
| 覆盖面 | 七阶段中门禁原本只守阶段 4、7 共 3 项；阶段 1/2/3/5/6 无物理约束 |
| 交付 | ① 新增 `tools/dev/check-gate.py`（`branch`/`staged-docs`/`selftest` 三项）；② `pre-commit` 接入**暂存区文档校验**与**自测证据**两项；③ **分支约束独立为 `commit-msg` 钩子**（因 pre-commit 阶段读不到本次提交信息，`[direct-main]` 豁免只能在 commit-msg 判定）；④ `selftest.ps1` 完整模式通过后写 `build-ninja\.selftest-passed`（含时间 + HEAD） |
| 放行与豁免 | main 上存在 `MERGE_HEAD` → 放行合并提交（否则 `branch.ps1 -Action Merge` 直接失效）；直提 main 可用提交信息 `[direct-main]` 或 `DESKMATE_ALLOW_MAIN_COMMIT=1` 留痕豁免；纯文档提交不要求自测（避免逼人 `--no-verify`，那会连其他 9 项一起跳过） |
| 明确不做 | 阶段 1/2/6 的内容质量判断不做自动判定：硬做只能查"文件是否存在"，会诱导补空 REQ 通过，沦为形式主义。已写入 `REQ-229` §5 |
| 验证 | **反向**：main 直提被拒（输出修复命令）、暂存区错值被拒（精确报「声明 99 项 / 实际 58 行」）、改代码无标记被拒；**正向**：干净状态放行、纯文档放行、合并提交放行（本任务合作为回归） |

### 2026-12-11（T-228：台账数字订正 + 阶段 3 分支脚本缺陷修复）

| 项 | 内容 |
|---|---|
| 缘起 | 用户要求核查 T-226 是否严格按 `WORKFLOW.md` 七阶段执行。结果：**未严格执行**，查出 4 项问题 |
| ① 阶段 3 违规（根因是工具缺陷） | T-226 未建特性分支、直提 main。实测确认 `tools/dev/branch.ps1` 旧版**必然崩溃**：开头 `$ErrorActionPreference='Stop'` 把 git 写到 stderr 的正常提示（`Switched to branch 'main'`）当成 `NativeCommandError` 并中止脚本（崩在 `branch.ps1:26`）。**流程文档承诺的阶段 3 在本机对任何 AI 都是死路**。已新增 `Invoke-Git` 包装（临时降 `$ErrorActionPreference`、改用 `$LASTEXITCODE` 判成败），实测 `-Action New` 成功建出 `feature/T-998-tmp-probe` 并正确切换 |
| ② 台账残留错数字 | T-226 中途误改的 `55/42`、`57/48` 只从 README/总纲改回，台账 6 处仍留错值，现已全部订正：`TASKS.md` T-226 描述、`DIRECTIVES.md` D-27 落地②/④与状态行、`REQ-226` 验收③/风险行/优先级段。**事实基准**：交付条目实为 **58 行 = 49 纯 ✅ + 9 🤖**（58=49+9 自洽，原值本来正确，未变更）；任务实为 **58 条 / 44 已交付** |
| ③ e2e 未说明 | 本轮纯文档 + 工具脚本，无交互、无 C++ 改动，e2e **不适用**（此前属"漏跑且未说明"，现明确记录） |
| ④ Debug 未重建 | DoD 要求 Release + Debug 双配置，`build-debug` 曾停在 12-10；本轮按 DoD 重建 |
| 执行点（铁律 18） | `check-doc-facts.py` 新增第 **[6] 台账叙述中的数字**：禁止 `TASKS.md` / `DIRECTIVES.md` / `REQ-226` 残留已订正的错误串，命中时打印**文件:行号 + 正确值**。原 5 项只覆盖"权威声明处"，覆盖不到过程记录，正是这次漏改的成因 |
| 验证 | `check-doc-facts.py` 六项全过（exit=0）；**负向验证三组**：TASKS 改回 `55/42` → 报 `TASKS.md:79`、DIRECTIVES 改回 `55 / 42` → 报 `:381`、REQ-226 改回"57 行/48 行" → 报 `:36`，三组均 exit=1、还原后 exit=0 |
| 流程示范 | 本任务自身走完整七阶段，含**上次跳过的阶段 3**：`feature/T-228-ledger-number-fix` 分支开发 → `--no-ff` 合并 → 远端同步，作为修复的真实回归用例 |

### 2026-12-11（T-226：文档事实漂移修正 + 数字校验脚本）

| 项 | 内容 |
|---|---|
| 缘起 | 新接手 AI 按总纲 §三 读完全部必读文档后，**用脚本核对代码与台账实况**（而非采信文档自述），发现 5 处事实漂移，其中 3 处位于"接手第一份必读"的总纲内。 |
| 修正 | ① `README.md` 阅读文档「共 9 项」→ **10 项**（`AI_WORK_GUIDE` 阅读顺序实为 10 行）；② 总纲任务数「54/41」→ **57/43**；③ 总纲「58 个 C++ 文件」→ **57**；④ `TESTING.md` T2 右键菜单「打开设置/切换大小/退出」→ **打开对话/打开设置/退出**（补"单击宠物不弹面板"步骤）；⑤ 交付条目数与状态分布按实况校准（**58 项 = 49 纯 ✅ + 9 🤖**，口径为 DELIVERY 表实际行数，含已划掉的 C4）。 |
| **过程中的自我纠正（重要）** | 初版校验脚本用 `^\|([A-J]\d+)` 匹配表格首列，**漏掉了 `~~C4~~` 这种删除线行**，于是把 58 行算成 57 行、"证明"了文档写错——差点把**本来正确**的 58/49 改成错误的 57/48。修正脚本（去 `~~` 后再匹配）后，58 = 49 + 9 恰好自洽，才确认是脚本错、文档对。**这条印证了铁律：验证工具自身必须先对一个已知正确的对象跑通，否则会把工具缺陷当成产品缺陷，去改一堆没坏的东西。** 同理修正另两处口径：`49` 是"纯 ✅（不含 🤖）"而非"含 ✅ 全部"；阅读顺序只计带链接的行（`5b`/`7b` 计入，"本文余下部分"不计）。 |
| 执行点（铁律 18） | 新增 `tools/dev/check-doc-facts.py`：解析 `TASKS.md`（行数 + 状态分布）、实扫 C++ 文件数、解析 `DELIVERY.md`（行数 + 纯 ✅ / 🤖）、解析 `PetMenu.qml` 菜单文案、数 `AI_WORK_GUIDE` 阅读顺序行数，逐项与 README / 总纲 / TESTING 的声明比对。**接入 `check-doc-sync.py` 第 [6] 项**，从而自动进入提交门禁与 selftest。 |
| 验证 | `check-doc-facts.py` exit=0；`check-doc-sync.py` 六项全通过（exit=0）；`gen-html-docs.py --check` 通过。**负向验证三组**：① 总纲改回「54 个任务」→ 精确报「声明 54 / 实际 57」exit=1；② README 改「60 项 / 51 项」→ 精确报「声明 60 / 实际 58 行」；③ T2 把"打开对话"改成"切换大小"→ 精确报「仍把已不存在的菜单项当作可点操作」。三组还原后均 exit=0。 |
| 顺带处置 | 删除根目录 `nul` 垃圾文件（`vcvars64.bat` 调用失败的报错残留，`.gitignore` 早已忽略、从未入库）。**未做**：`CMakeLists.txt` 仍链接 `Qt5::Quick3D` 但代码零引用，已登记 T-227，属技术债不在本轮范围。 |
| 关联 | `docs/dev/requirements/REQ-226-doc-fact-drift.md`（新）、`tools/dev/check-doc-facts.py`（新）、`tools/dev/check-doc-sync.py`、`README.md`、`docs/handoff/AI-接手总纲.md`、`docs/test/TESTING.md`、`docs/dev/TASKS.md`、`docs/dev/WORKFLOW.md`、`docs/dev/AI_WORK_GUIDE.md`、`docs/dev/PROCESS-CHECKLIST.md` |

### 2026-12-10（T-225：AI 接手总纲 + 全量内容更新）

| 项 | 内容 |
|---|---|
| 用户反馈 | ① "我让你更新所有内容，比如 README 现在就是旧的呀"；② "这个页面的上下文太长了，我打算将这个任务交给其他 ai 去做，你整理一个文档……最重要的是，让其他 ai 严格按照我们这套标准走，不要自己创造乱七八糟的东西。" |
| 交付 | **新增 `docs/handoff/AI-接手总纲.md`**（384 行，10 章 + 3 附录）：必读 5 条红线 → 项目是什么（技术栈/六层架构）→ 当前状态（版本/任务/交付/断言/未做项）→ 必读顺序（10 份）→ 七阶段流程与汇报格式 → 测试体系（三层分级、E1~E18 覆盖、自动化不了的部分）→ 提交与同步（两条门禁路径）→ 已知坑（静默失败/渲染/环境三类）→ 用户边界与偏好 → 疑问处理路径 → 接手后第一件事 → 一键命令速查 / 文档地图 / 一句话交接 |
| 修正的旧内容 | ① **README 交付数字**：写"36 项自动化通过"实为 58 项功能条目（49 项纯自动化 + 9 项 🤖）；② **README 测试耗时** 55s → 52s（实测值）；③ **README 功能列表缺 AI 对话**（已上线但未写），补入并说明默认免费通道；④ **README 预览图** `preview-final.png` 是 3D 时期的旧形象，已用 `--snapshot` 重新生成（超人猫）——**该文件已于 T-292 删除**，因为它换成的仍是宠物，而 T-288 把宠物整套删了；README 现直接引用主窗真图 `T-286-shell.png`；⑤ **`AI_WORK_GUIDE` 操作手册整段过时**：「改形象/配色」还在讲 `DirectionalLight` 光照与球面 z 坐标、「加一种动画」还在讲 `NumberAnimation`、自验表还在讲 `eulerRotation`——这些代码在 T-215 图片化时已全部删除。已改写为逐帧素材流程（素材路径/帧数三处对齐/qrc 登记）。⑥ README 阅读顺序"读六份文档"→ 实为 10 项 |
| 接入 | 总纲登记进三处：`AI_WORK_GUIDE` 阅读顺序第 0 行、README 文档地图、PROCESS-CHECKLIST 文档地图（铁律 17） |
| 验证 | `python tools/dev/check-doc-sync.py` 全通过（阅读顺序 10 行链接有效 / 断言编号 E18 一致 / 目录树 15 项完整 / 门禁已启用 / 42 条任务可追溯，指令 26 条、需求单 10 份）；`gen-html-docs.py --check` 通过 |

### 2026-12-10（T-222 ~ T-224）

| 项 | 内容 |
|---|---|
| 用户反馈 | ① 设置页/对话页**拖不动**（必须支持拖动）；② 默认走免费通道时，备用通道开关**应禁用**，实际默认启用；③ 大中小与皮肤切换**不必重复测**；④ 所有文档/用例/GitHub/安装包同步到最新，清理无用产物 |
| 修复 | ① **T-222**：新增 `platform/WindowDragHelper`（按全局光标算位移，与宠物拖动同算法），两窗口拖动热区扩到整块页头/标题行，设置页补 `preventStealing`；② **T-223**：新增 `fallbackAvailable() = customEnabled && customReady()`，`setFallbackEnabled(true)` 不可用时直接拒绝，`load()` 迁移历史不一致状态；③ **T-224**：`--skip-heavy` / `-SkipHeavy` 跳过皮肤/尺寸段（日志如实标注已跳过） |
| 验证 | E18（拖动，设置页+对话页，正负向）、E16（备用通道准入，正负向）均通过；全量自测 **E1~E18 全 PASS、0 FAIL、退出码 0**；`-SkipHeavy` 模式日志正确标注跳过段 |
| 版本与安装包 | 修正版本号不一致：文档声明 **v0.3.0**，而 `CMakeLists.txt` 仍是 `0.2.0`（安装包也随之是 0.2.0）。已统一为 **0.3.0**，重新生成 `dist\DeskMate-Setup-0.3.0.exe` |
| **顺带清理（打包 3D 残留）** | 安装包仍在打包 **QtQuick3D + qsgd3d12backend + assimp** 等 3D 组件——T-215 起宠物已改为逐帧 sprite sheet，`Main.qml` 不再 `import QtQuick3D`、`PetView.qml` 根节点也已从 `Node` 改为 `Item`，这些全是死重量。补进裁剪表后安装包 **16.99MB → 13.77MB**（少 3.2MB）。**验证方式**：用裁剪后的 `installer-staging` 目录直接跑 `--selftest`，20 项 PASS、0 FAIL，确认没裁错 |
| **本轮的验收教训** | T-218 的验收只证明了"标题栏没了、控件没改"（`WS_CAPTION` 不存在 + 63 objectName 零变更），**没有任何一条证明"窗口还能被拖动"**。于是 `startSystemMove()` 在 `WS_POPUP` 窗口上的静默失败被漏了两轮。**涉及"能不能操作"的交付，必须构造一次真实操作路径来验证，不能只验结构符合预期。** |

### 2026-12-10（T-213/T-214 之后）的执行结论

**本轮 e2e 未能在开发沙箱内执行**——按铁律 11 如实登记，不记为"已通过"：

| 项 | 内容 |
|---|---|
| 尝试命令 | `python tools\test\e2e_test.py` |
| 结果 | **被沙箱安全策略拦截**（提示"命令被安全策略拦截"），零用例执行、零报告产出 |
| 拦截原因 | 沙箱禁止 `subprocess.Popen` / `Start-Process` / `Start-Job` 等后台启动 GUI 进程的方式；e2e 脚本需要自己拉起并驱动宠物进程 |
| 本轮受影响用例 | **C2（右键菜单）** ——菜单项已从「打开设置/切换大小/退出」改为「打开对话/打开设置/退出」，需靠 C2 验证弹出菜单存在；**C1（点击互动）** ——单击不再弹对话面板，需确认点击仍触发 Happy 叠加态 |
| 沙箱内替代覆盖 | C2 的菜单项改动无进程内断言可替代（QML 右键菜单不经过 C++ 命令通道）；**C1 有替代**：`--selftest` E12 断言连续点击触发 `overlayRetriggerCount` +1，E14 断言单击不弹面板且情绪叠加态仍生效 |
| 用户一键命令 | `cd F:\桌面宠物; python tools\test\e2e_test.py --only C1,C2`（约 15 秒，报告写入 `e2e-report.json`） |

> 说明：本项已在 `docs/todo/待您处理.md` 登记，属"必须用户出面"的第 3 类情形（沙箱外跑测试）。按铁律 11，不得因为"跑不了"就把它当作可接受的交付状态，也不得回退为"待人工确认"。

---

## 二、P0 范围外（不在本次交付）

- 守护进程自愈、跨设备迁移、皮肤商店、语音交互
- 音效/语音、托盘菜单完整交互、Alt+Tab 隐藏
- 代码签名、自动更新（安装包本身已交付，见 T-904）
- glb 模型资产替换（当前为程序化占位形象）
- 性能降级策略（P0 未含）

---

## 三、已知限制

1. ~~**`--snapshot` 模式退出时段错误**~~：**已修复**（2026-12-09）。根因为扩展析构时访问已销毁的 CapabilityBus（QObject 子对象按创建顺序销毁），修复方式为 `AppCore` 析构体先行调用 `ExtensionManager::shutdownAll()`。现 Release/Debug 的 `--selftest` / `--snapshot` 退出码均为 0。
2. ~~**气泡位置重叠**~~：**已修复**（2026-12-09，T-905）。窗口改为"宠物区 + 气泡预留区"纵向布局，三种气泡互斥显示于独立气泡区，不再争抢同一锚点；同时解决了气泡被窗口边缘裁切的问题。
3. **CMake QML 依赖跟踪失效**：改 QML 后需删除 `build-ninja/qrc_qml.cpp` 强制重新生成。
4. ~~**托盘图标为系统默认图标**~~：**已修复**（2026-12-10，T-903）。新增品牌图标 `ui/assets/deskmate.ico`（T-287 前名为 `spiritpet.ico`；由 `tools/dev/gen-icon.py` 按品牌色矢量生成，7 个尺寸），经 `ui/assets/app.rc` 内嵌进 exe；托盘与 exe 文件图标均使用它。
5. ~~**无安装包**~~：**已修复**（2026-12-10，T-904）。运行 `tools\dev\build-installer.ps1` 一键生成 `dist\DeskMate-Setup-<版本>.exe`（Inno Setup 6，用户级安装无需管理员权限，卸载保留用户数据）。
6. **安装包未做代码签名**：Windows SmartScreen 首次运行可能提示"未知发布者"，需用户点"仍要运行"。
7. ~~**启动时弹出控制台窗口**~~：**已修复**（2026-12-10，T-217）。根因为 CMake 默认 CONSOLE 子系统（PE `Subsystem=3`），改为 `WIN32_EXECUTABLE TRUE`（`Subsystem=2`）。**日志获取方式随之变更**：GUI 子系统无 stdout 承载，自动化改经 `--log <file>` 落盘读取（`tools/dev/selftest.ps1` 已同步）。
8. **设置页/对话页的精细视觉仍未重做**：T-218 本轮只完成"去系统标题栏 + 拖动/缩放"（机制层），按钮/气泡/输入区的视觉精修已外发，交接书见 `docs/handoff/T-218/交接书-设置页对话页UI精修.md`，待外部 AI 执行后由本项目验收。

---

## 四、变更记录

| 日期 | 变更 | 说明 |
|------|------|------|
| 2026-12-10 | 消除启动控制台窗口 + UI 二轮（T-217 / T-218，用户报告与要求） | **T-217 控制台窗口**：根因是 `CMakeLists.txt` 的 `add_executable` 未设 `WIN32_EXECUTABLE`，CMake 默认按 CONSOLE 子系统链接（PE 可选头 0x5C 处 `Subsystem=3`），Windows 启动时必然为进程分配控制台，用户双击即见黑窗。修复为 `set_target_properties(DeskMate PROPERTIES WIN32_EXECUTABLE TRUE)`（`Subsystem` 3→2）。**连带风险（本次关键）**：GUI 子系统没有控制台承载 stdout，而 E1~E16 全部靠解析 stdout 断言——只改一行 CMake 会让自测静默失效。同步新增 `--log <file>` 日志落盘（`qInstallMessageHandler` + `QMutex` 串行化），`selftest.ps1` 改为读日志文件断言并在失败时打印日志路径。**新增验证脚本** `tools/dev/check-no-console.py`：两条独立判据（① PE 头 `Subsystem` 静态值 ② 运行中进程是否派生 `conhost.exe` 子进程），并对 `cmd.exe` 做**负向验证**确认判据有效。**T-218 去系统标题栏**：`SettingsPanel.qml` / `ChatPanel.qml` 改 `Qt.FramelessWindowHint`，由自绘页头承担标题与关闭；窗口拖动经 `startSystemMove()`、缩放经四边 4px 细条 `startSystemResize()`（Qt 5.15 的 QML `Window` 已暴露这两个方法，已在 `plugins.qmltypes` 确认）。63 个 `objectName` 零变更，E11/E14 仍 PASS。**视觉精修外发**：按用户要求「UI 输出文档给其他 AI、逻辑自己做」，产出自包含交接书 `docs/handoff/T-218/交接书-设置页对话页UI精修.md`（五类设计任务、57 项不可改契约、6 个已踩坑、5 项必附证据、10 条打回条件）。**验证**：`check-no-console.py` 双判据 + 负向均通过；`--selftest` E1~E16 全 PASS、退出码 0；两窗口 `WS_CAPTION` 均为 False；交接书 63 个 `objectName` 经脚本逐项核对与代码完全一致 |
| 2026-12-09 | 全量改名 lingchong → DeskMate | 命名空间、exe/目标名、applicationName、日志标签、IPC 管道名、数据库连接名、注册表值名、QML 模块名、全部文档；历史遗留注册表值自动迁移清理；`grep -ri lingchong` 代码层清零 |
| 2026-12-09 | 修复退出崩溃（0xC0000374 / 0xC0000005） | 扩展析构访问已销毁总线；新增 `IFeature::shutdown()` 与 `ExtensionManager::shutdownAll()`，由 `AppCore` 析构体在子对象销毁前调用；托盘图标在 `aboutToQuit` 时 `NIM_DELETE` |
| 2026-12-09 | 测试自动化（D-08） | 本地命令通道（activate/status/set-clickthrough/snapshot/quit）；`--selftest` 新增 E1~E5 进程内断言；`tools/test/e2e_test.py` 黑盒脚本（B3/C1/C2/C5/G3/H1~H3）；B1/B2/C4 转为自动化通过 |
| 2026-12-09 | 调度器/通知出口（T-104/T-105） | T-104 Scheduler 已在 D-09 阶段 5 实现并经 E6 验证，本轮补登状态；T-105 `INotificationSink` 迁至 interfaces/，PetEngine 实现，`notify()` 统一勿扰/开关抑制；`--selftest` E8 PASS |
| 2026-12-09 | 凭据存储（T-103） | `integration/WindowsCredentialStore`（Credential Manager，`CRED_PERSIST_LOCAL_MACHINE`）；内核经 `std::function` 注入凭据读取器（不依赖 integration/）；命令通道新增 `cred-probe`；`--selftest` E7 PASS；E2E 新增 I4 跨进程持久化用例 |
| 2026-12-09 | 待办提醒（T-204） | 新建 `features/todo/TodoExtension`（办公助手 M3 第一个能力模块，IFeature 注册即接入）；`CapabilityBus` 新增 reminders 扩展点（`postReminder/clearReminder`）；`PetEngine` 新增 `reminderTitle/Body` 属性与 `dismissReminder()`；调度器经组合根 `setScheduler()` 注入（R8）；命令通道新增 `todo-add/todo-list/todo-remove`；`ui/qml/ReminderBubble.qml`；`--selftest` 新增 E9 PASS；E2E 新增 I5 |
| 2026-12-09 | UI 缺陷修复（T-905 / T-906，D-12） | **文字遮挡**：窗口由"正方形=宠物区"改为"宠物区 + 气泡预留区(170px)"纵向布局（宽 max(宠物,260)），三种气泡互斥显示于独立气泡区并限制最大宽度——任务/提醒气泡底边不再贴窗口边缘，引导气泡左右文字不再被切。**拖拽不跟手**：位移计算从 QML（`mouse.x/y` 窗口局部坐标，窗口一动参考系漂移，实测只能追上约 10%）移至 `PetEngine::beginDrag/moveDrag/endDrag`（C++ 屏幕坐标，与窗口位置解耦）；光标来源可注入供 selftest。`--selftest` 新增 E10（正向/反向/抗窗口漂移/持久化）PASS；顺带解决 T-901 气泡重叠 |
| 2026-12-09 | 办公助手基座（D-09） | 文档体系重组（docs/dev + docs/test 二分，README 重写）；需求体系（ROADMAP/TASKS/需求池）；研发流程（WORKFLOW 七阶段 + 5 个开发脚本）；ARCHITECTURE.md 六层分层；`integration/` 集成层骨架（5 接口 + Scheduler/HttpClient/MockConnector）；`--selftest` 新增 E6 集成层断言 PASS |
| 2026-12-09 | 设置面板自动化验证（T-302，D-13） | `SettingsPanel.qml` 全部控件补 `objectName`（皮肤色块内加"橘/灰/粉"文字标识）；`--selftest` 新增 **E11**（合成鼠标事件点击真实控件：开关翻转 / 皮肤尺寸 / 落盘 / 恢复默认），D1~D5 由"人工操作"全部转为自动化通过。**顺带修复两个潜伏缺陷**：① selftest 的 2000ms 回调按引用捕获 `if(selfTest)` 块局部变量（`statePath/stateBackup/autoStartBefore`），块退出后即悬空——退出阶段偶发 `0xC0000374`/`0xC0000005` 的真正根因，改为按值捕获；② selftest 会污染用户设置（改皮肤/尺寸、"恢复默认"清空 `onboardingDone`/`petPosition`），新增启动时备份 + 退出前还原（自启经 `setAutoStart` 恢复注册表，其余直接写回并 `load()`） |
| 2026-12-09 | 宠物消失修复（T-907，用户报告） | **现象**：双击 exe 只有控制台、看不到宠物。**根因**：保存的宠物位置 `(2139,1208)` 超出 1920×1080 屏幕，窗口被放到屏幕外——而 selftest 的拖拽测试会把窗口拖到边缘并把越界位置持久化，层层累积。**修复**：新增 `PetEngine::clampToScreen()`，启动恢复位置与拖拽过程都约束到 `availableGeometry` 内（至少 80px 可见，不要求完全在屏内以免多显示器边缘拖动卡住）。`--selftest` E10 新增子断言 ⑤（向屏外拖 3000px 后窗口仍在屏内），负向验证：禁用 clamp 后窗口跑到 `(5419,3731)`、断言 FAIL |
| 2026-12-10 | 安装包 + 应用图标（T-904 / T-903，用户要求） | **安装包**：新增 `installer/DeskMate.iss`（Inno Setup 6）与一键脚本 `tools/dev/build-installer.ps1`（解析版本号 → 构建 Release → windeployqt 部署 → 裁掉 251 项用不到的组件 → ISCC 编译），产出 `dist\DeskMate-Setup-<版本>.exe`（约 16 MB）。设计：用户级安装到 `{localappdata}\Programs\DeskMate`（无需管理员）；中文+英文双语；开机自启/桌面图标为可选任务且默认不勾选；卸载保留 `~/.workbuddy/` 用户数据。**自启项保护**：自启不写入 `[Registry]`（Inno 会把它记入卸载日志、卸载时无条件删除），改由 `[Code]` 写入——安装时不覆盖已指向别处的自启项，卸载时只删"仍指向本安装目录"的值。**图标**：`tools/dev/gen-icon.py` 按品牌色矢量绘制猫头 → `deskmate.ico`（16~256 共 7 尺寸）+ `deskmate.png`（T-287 前名为 `spiritpet.*`），经 `app.rc` 内嵌；托盘改用 `LoadImageW` 加载内嵌图标（失败回退系统图标）。**顺带修复**：`EmotionStateMachine::onDragStarted` 此前无任何调用方，拖拽叠加态从未进入——现在 `moveDrag` 确认拖拽后进入 Dragged、`endDrag` 清除。E12 断言相应增加 `dragged/cleared` 两个子断言，并用一次微型拖拽做前置归零，使其不依赖启动阶段是否被真实鼠标点过。**验证**：静默安装后从安装目录运行 `--selftest` E1~E12 全 PASS；三种自启场景（不勾选+已有他指向 / 卸载保留他指向 / 勾选后写入并在卸载时清除）均通过；E12 负向验证（撤掉重触发信号 → `0->0` FAIL；撤掉拖拽态进入 → `dragged=false` FAIL） |
| 2026-12-10 | 交互四项修复（T-908~T-911，用户报告） | **T-908 再点没反应**：`EmotionStateMachine::setOverlay` 对同一叠加态只刷新计时、不发信号，Happy 5 秒内再点动画不重播。修复：新增 `overlayRetriggered` 信号 → `PetAnimationController::overlayRetriggerCount` 计数 → QML `onRetriggerChanged` 调 `restart()`；`--selftest` 新增 **E12**（连续两次点击计数必须 +1）。**T-909 看不出情绪/动画**：根因有两个——① 敲键盘/打哈欠/歪头/拖拽动画写的是 `NumberAnimation on rotation.x`，而 Node 的 `rotation` 是**四元数**，`rotation.x` 不是俯仰角，这些动画从未正确播放；改为 `eulerRotation`。② 所有动画只是整机微动（呼吸 ±2%、跳 12px），部件（眼睛/耳朵/尾巴）零动画。修复：呼吸幅度加大到 4%、Happy 跳 30px×3、Celebrate 跳 45px×4、Confused 摆 ±14°；新增部件级动画——待机眨眼（3~5 秒随机）、尾巴持续摇摆（工作时加速）、耳朵偶发抖动、睡眠闭眼低头、醒来睁眼。**T-910 勿扰模式死锁**：`WS_EX_TRANSPARENT` 让鼠标穿过整个窗口，右键菜单再也点不开，没有任何解除入口。按用户要求移除菜单项；底层穿透能力保留给自动化测试（E3/E8/E2E C4）。**T-911 陪伴微行为开关**：`companionBehavior` 没有任何代码读取，是死开关；按用户要求移除（SettingsStore 属性/setter、设置面板开关、statusJson 字段、E11 断言同步），微行为改为默认常开 |
| 2026-12-10 | AI 对话（T-205 / T-206，D-19） | **大模型接入**：新增 `integration/ILlmClient.h`（接口）+ `OpenAiLlmClient.h/.cpp`（OpenAI 兼容 SSE 流式实现：baseUrl 自动补 `/chat/completions`、可取消、连接/首包分段超时、错误转中文、401 时拒绝认证挑战避免请求挂起）。**对话扩展**：新建 `features/conversation/ConversationExtension`（IFeature注册即接入，构造注入 `ILlmClient*` + `ICredentialStore*`，实现 `shutdown()`）；历史持久化到 `~/.workbuddy/pet-conversation.json`（最近 50 条）；配置保存后立即生效，密钥只进凭据管理器。**对话卡片**：`ui/qml/ChatPanel.qml`（消息流 + 输入框 + 流式光标 + Esc 关闭）；点击宠物（未拖拽）打开。**情绪联动**：新增 `PetEngine::triggerConfusedOverlay()`，扩展经 `std::function` 回调触发 Happy/Confused，不直接依赖内核。**设置面板**：新增"AI 对话接口"三个输入框。**预置配置**：从仓库外引导文件读取（密钥不入库）。**自检**：`--selftest` 新增 **E13**（本地 QTcpServer 非阻塞 mock：正常拼接 / 401 错误 / 无 [DONE] 断流 / 取消四路径），负向验证（撤掉增量累加 → `joined=0` FAIL）；兜底定时器 8s → 14s。**顺带修复**：E10 起点改为屏幕内安全位置（宠物停在屏幕下方时下拉被 clamp 截断曾误报 FAIL）。**交付后修复（用户报告"点击宠物无法打开对话框"）**：两个根因——① `ChatPanel.qml` 缺 `import QtQuick.Window`（根节点 `Window` 无法解析，组件创建失败）；② `conversation` context property 注入晚于 `engine.load()`（QML 加载时标识符不可见）。两处修复后真实点击验证通过；新增 `conv-status` / `conv-send` 命令通道用于自动化验证对话链路 |
| 2026-12-10 | 对话交互修复 + 备用通道（T-206 后续，用户报告"内容无法发送"） | **对话卡片四处缺陷**（用户视角"编辑了内容但无法发送，不知道有没有发出去"）：① 历史以 `QJsonArray` 暴露给 QML，Qt 5.15 把它当作单个对象，ListView 恒为空——改为 `QVariantList`；② 输入框只有 `objectName` 没有 `id`，发送按钮的启用绑定与点击处理里 `chatInput` 未定义、静默失败——补上 `id: chatInput`；③ delegate 里 `ListView.view.width` 初始化时可能为 null——改为显式 `id: chatList`；④ **气泡 Rectangle 的宽高写成了自引用 `implicitWidth/Height`**（无内容时恒为 0）——数据里有消息但界面完全空白，改为由内部 `Text` 的尺寸决定。**交互改进**：新增状态行（思考中"⏳ 已发送，DeskMate正在思考…" / 失败"⚠ 具体原因"），发送失败**不清空输入框**，思考中仍可继续输入。**备用通道**：主通道额度用尽时自动切备用计费通道重发，下轮自动切回；设置面板新增"备用通道"区；密钥存 `DeskMate/llm.apiKey.backup`。排查中发现并修复 `QLatin1String("额度")` 与中文字符串永不相等的问题（改 `QStringLiteral`）。**自检**：`--selftest` 新增 **E14**（合成点击宠物 → 面板请求计数 +1 → 注入测试消息 → 断言气泡真实渲染），负向验证通过；全部断言范围文档 E13→E14 同步 |
| 2026-12-10 | 消息层叠修复 + 微信式交互 + 内置免费通道（T-912 / T-913 / T-209，用户报告与要求） | **T-912 消息层叠覆盖（用户附截图报告）**：根因是 delegate 行高写成 `bubble.implicitHeight + 8`，而 `Rectangle` 的 implicitHeight 无内容时恒为 0——每行只有 8px，33px 的气泡全部溢出行外叠在一起。修复为行高取 `bubble.height`（由内部 `Text` 的 `paintedHeight` 决定）。**T-913 微信式消息交互（用户要求）**：消息区由 ListView 改为 `Flickable + Column + Repeater`——消息不满一屏时贴底显示（`topMargin` 方案；`contentY` 不能为负，负值贴底会被边界夹回导致消息区全白）；超过一屏自动跟随到最新；向上翻看历史时不被新回复拽回底部，此时显示"↓ 回到最新消息"按钮；输入框支持多行（Enter 发送 / Shift+Enter 换行）。排查中发现并修复 `saveApiConfig` 只写文件不同步内存缓存的回归（表现为"文件正确但界面误显示走内置通道"）。**T-209 内置免费通道（用户要求"提供默认的 AI 入口，免费，用户有需要再自己配"）**：未配置自己的接口时自动走内置通道（Pollinations OpenAI 兼容端点，无需密钥），装好即可聊天；`LlmConfig` 新增 `authOptional`，客户端仅在 apiKey 非空时发送 Authorization 头；设置面板新增"当前通道"如实提示与"恢复内置免费通道"按钮；用户配置（地址 + 模型 + 密钥）优先于内置通道。**自检**：E14 新增几何子断言（每个 delegate 行高必须容纳内部气泡、相邻行不重叠）；负向验证第一轮暴露了断言自身缺陷（只比较行间不重叠时，8px 行 + 10px 间距仍"不重叠"而误判通过），补充"气泡高度 ≤ 行高"后 `h=8, bubble=33 → noOverlap=0 FAIL`。命令通道新增 `conv-inject` / `conv-truncate`（测试专用）与 `conv-status.usingDefault` 字段 |
| 2026-12-10 | 视觉改造合入（T-215 / T-216，外部 AI 交付） | **T-215 宠物形象图片化**：`PetView.qml` 由 Qt Quick 3D 程序化几何整体改为逐帧 PNG sprite sheet 驱动（根节点 `Node`→`Item`，`Main.qml` 移除 `View3D`/相机/灯光与 `import QtQuick3D`）。素材 `ui/assets/pet/<skin>/<state>.png`：3 套皮肤 × 8 个状态 = 24 张横向 sheet，单帧 512×512，共约 1.3 MB（qrc alias `pet/<skin>/<state>.png`）。三套皮肤各出一套完整序列帧，色值严格对齐 `PetModel.cpp` 的 `kSkins[]`，因此未引入运行时调色与 `MultiEffect`/`ColorOverlay`。**切帧手法**：Qt 5.15 的 `Image` 没有 `sourceRect`（Qt6 才有），改用「clip 视口 + 整张 sheet 左移」（`Image.width = viewport.width * 帧数`、`x = -frameIndex * viewport.width`）；帧推进用独立 `Timer`，`activeState` 变化与 `overlayRetriggerCount` 变化都调 `restartPlayback()`（一次性情绪播完停末帧，由 C++ 定时收回）。接口零变更：`currentAnimation`/`overlayAnimation`/`overlayRetriggerCount`/`sizeId`/`skinId` 语义不变，`sizeScale` 与四个毛色属性保留读取（颜色已烘焙进素材）。**T-216 设置页重做**：`ThemeTokens.qml` 扩充为完整设计令牌（旧令牌全保留，ChatPanel 仍在用）；新增 4 个可复用控件 `PetSwitch`/`PetField`/`PetPrimaryButton`/`PetSecondaryButton`（均派生自标准 Controls2 类型，行为不变）；外观/行为/AI 接口/备用通道四张白色圆角卡片 + 浅灰窗口底 + 三级排版；「恢复默认/关闭」改为底部固定栏（旧版放在超长滚动末尾，曾导致 E11 `reset=0`）；未开启自定义/备用通道时对应区域 `enabled:false` + `opacity:0.45` + 琥珀提示条。**契约核验（AI 独立复核，不采信对方自述）**：31 个 `objectName` 与改造前逐项零差异；未改任何 C++/CMake；QML 模块依赖未新增（仍只有 QtQuick/Controls/Window/Layouts，未引入 `QtQuick.Dialogs`）；24 张 sheet 尺寸均等于「帧数 × 512」且帧参数与 `generate_pet_assets.py` 的 `STATES` 完全一致；三套皮肤 × 三档尺寸实测无裁切；呼吸态连拍 6 帧均有像素变化（帧确实在推进）。`--selftest` STEP1~5 + E1~E16 全 PASS、退出码 0。**发现并纠正的交付问题**：对方交付说明里 `after_settings_full.png` / `before_settings_full.png` 两张「设置页」截图实际都是桌面照（设置面板根本不在画面内），已由本项目自行截图核验替代 |
| 2026-12-13 | 文档门禁反向校验 + 对话四项能力（T-252~T-255，D-45） | **T-252 文档门禁补反向校验**：`check-doc-sync.py` 新增第 `[7]` 项——`docs/` 下每个 md 必须被一份主手册（README / DIRECTIVES / AI_WORK_GUIDE / PROCESS-CHECKLIST）链接引用，否则 FAIL 并点名；`requirements/`、`handoff/` 由台账索引故豁免。**这一项查出的第一个孤儿是 `UI-DESIGN-SPEC.md` 自己**（全仓只有三处任务台账提到它，阅读顺序表里没有）——即"唯一视觉事实源"对读完 40 分钟清单的 AI 不可见，与定规范的初衷相反。同时修掉铁律 17 指向的 `PROCESS-CHECKLIST 第四章文档地图`（该章节实际不存在，与 README"完整文档地图只有一份"互相矛盾），新增铁律 19 与 `UI-DESIGN-SPEC` 进阅读顺序 4b 项。**负向验证**：故意新建 `docs/dev/ZZZ-orphan-probe.md` → 脚本点名该文件且退出码 1；删除即恢复 PASS。<br>**T-253 粘贴发图**：新增 `ConversationExtension::saveClipboardImage()`——先试剪贴板 URL（资源管理器复制的图，保原路径不重编码），再退回位图（截图工具/QQ/微信 放的都是位图，没有路径），4K 截图先缩到长边 2048 再落临时 PNG；QML 在 `TextArea.Keys.onPressed` 拦 Ctrl+V，剪贴板无图时不 accepted 交回默认文本粘贴。**删掉"图片"按钮**（用户："发送图片按钮完全不需要，通过粘贴就行"），`pickImageFile()` 保留给验证脚本。**免费通道不支持图片输入**（服务端实测 `This model does not support image input`）这件事改在**粘贴那一刻**提示，不等发送——否则图已进待发区，观感像发失败。<br>**T-254 链接可点**：气泡 `textFormat` 由 `PlainText` 改 `StyledText`（**不用 `RichText`**：那是完整 HTML 子集，模型被诱导写 `<img src="file:///C:/...">` 就会让 Qt 读本地文件），加 `onLinkActivated: Qt.openUrlExternally`，正文与流式气泡各一处。转义与协议白名单放在 `ConversationExtension::renderMessageBody()` **而不是 QML**——安全边界必须能被断言覆盖，QML 的 JS 函数 C++ 自测够不着。<br>**T-255 AI 回复含图**：`OpenAiLlmClient` 的 `delta.content` 原先直接 `.toString()`，模型返回多模态数组时**静默变成空串**（气泡空白、日志无异常）。新增 `consumeContent()` 兼容字符串/数组两种形态，`image_url` 支持 `data:` 内联与 `http(s)` 下载（`file:` 一律拒绝），落临时文件后经新增 `ILlmClient::imageReceived` 信号上报，`finished` 时随 assistant 消息落盘。QML 渲染层原本已支持 `modelData.images`，一行未改。<br>**新增渲染安全断言（六项子断言，编号见当时版本）**：转义 / 换行转 `<br>` / http(s) 变 `<a>` / 句末标点不吞进链接 / **危险协议 `file:` `javascript:` `data:` 不许变链接** / `<img>` 注入不能穿透。断言范围同步 8 处（selftest.ps1、WORKFLOW、PROCESS-CHECKLIST、AI_WORK_GUIDE、TESTING、README、plan-tests 映射、UI-DESIGN-SPEC）。**负向验证**：去掉转义三行 → `转义=0 img注入=0` FAIL；该断言首跑即抓到我自己写的 bug——中文句号 `。` 未被当作句末标点，会被粘进 `href` 使链接打不开。<br>**自查抓到一个回归**：改 `StyledText` 后 E14 行高从 `213.05` 掉到 `177.95`（正好少 2 行）——富文本排版把裸 `\n` 折叠成空格，模型回复的段落分隔会全部挤在一起。修行（`\n` → `<br>`）后行高恢复到与改动前**完全一致**（`213.05 / 177.95 / 160.4`），并把"换行必须转 `<br>`"写进该断言的第 ② 项。真机截图三张（对话/空状态/设置页）核对无异常。**全量断言 PASS**（当时上界为 23）（含完整模式三项环境检查），退出码 0 |
| 2026-12-13 | UI 规范脚本化门禁 + 设置页 hover 提示 + 门禁假保护修复（T-256~T-259，D-46） | **T-256 `check-ui-spec.py`（新）**：R1~R8 零例外硬判，接入 **4 个执行点**（`hooks/pre-commit [2b]`、`sync-github.ps1 [2b]`、`selftest.ps1`（`-Quick` 也跑，约 0.1s）、`check-gate.py staged-docs`）。用户原话："**这个需要做，以后这种门禁不需要我来说，对于我说的规则，你自动做了就行**"。<br>**为什么必须做**：R1/R3/R6 的清零（27→0 / 7→0 / 5→0）是一次性人工改造，没有任何东西守着不回退——正是 T-215/T-216/T-218 三轮"改了还是觉得怪"的成因。<br>**覆盖 R1~R8**：色值字面量 / 字号令牌（规范版与 T-216 遗留版**同值视作合法**，否则一次性改名会误伤 40 处）/ 原生控件（封装层 4 个文件例外，它们本来就是包装）/ 光标（可点用 `PointingHand`、hover 用 `WhatsThis`、拖动用 `SizeAll`）/ 状态四态 + `activeFocus` / 圆角字面量 / 禁用模块（`QtQuick.Shapes`、`QtGraphicalEffects`、`QtQuick.Dialogs`、`Qt.labs.platform`、`QtQuick3D`）/ **R8 QML 不得做网络文件 IO**（`XMLHttpRequest`/`LocalStorage`/`WebSocket`，铁律 4 的可判定子集——它是绕过 C++ 集成层的暗道：不走统一超时、不记错误、无法被自测覆盖）。<br>**关键决定：零例外，不列白名单**。原计划给 R1 留 5 处"合法例外"（`PetSwitch` 的 `#00000012`、`PetView` 4 处皮肤兜底），理由分别是"规范 §9.2 要求"和"不是 UI 配色"——**这个理由站不住**：R1 的判据是"UI 配色必须集中在一处"，不是"哪些魔数算合法"。**例外清单会腐化**：今天 4 处、三个月后 15 处，且没人记得第 5 处何时加的。故 5 处全部收进令牌（`theme.knobBorder`、`theme.petFallback*`），R1 可零例外硬判。**R6 判据是"可推导 vs 拍脑袋"**：`radius: 3` 违规（看不出意图），`radius: width / 2` 合法（表达"这是个圆"）——只禁裸字面量，允许一切表达式。<br>**五条负向验证全做**：① 注入 `QtQuick.Shapes` + `"#123456"` → 2 处错、退出码 1；② 探针文件（`pixelSize:17`/`radius:9`/无光标 MouseArea/`XMLHttpRequest`/`theme.fontBogus`）→ 5 处错，**而同一文件里的 `radius: width / 2` 被正确放行**（证明 R6 没误伤）；③ 行内豁免标注两种写法（行尾 / 上一行）均放行；④ 删 `PetTextButton` 的 `activeFocus` → 报缺状态；⑤ 改一字节并 `git add` → 指纹 FAIL。<br>**T-257 设置页 hover 提示**：新增 `PetHintIcon.qml`（14px 圆 + "i"，`MouseArea` 外扩 6px，`WhatsThisCursor`——点了什么都不发生，不用手型）。**判据修正（重要）**：我最初分类"说明类→hover，状态类→常驻"，而**用户点名的例子"当前使用你导入的自定义接口"恰好被我归进"必须常驻"**，说明判据太粗。改为：**状态结论常驻**（"现在用的是什么"是安全感来源）+ **解释性长句进 hover**；该提示 **47 字两行 → 11 字一行 + 1 个 ⓘ**。**反向规则：要复制的文本永不进 hover**——飞书重定向 URL 改为"结论一句 + 地址单独一行可选中 + 路径进 hover"，藏起来等于让人看不见就要复制。**不用 `ToolTip`**：① 它在 window 的 Overlay 层渲染，而本项目是"透明窗口 + 内缩 5px 圆角外壳"（T-251），会落到圆角外被裁；② Basic 样式与软贴纸语言不兼容。改面板自绘气泡挂 `shellBody`、`z:200`、贴图标左右并夹紧不越界、靠底自动上翻；`hideHint` 比对 anchorItem，否则快速划过两图标时前后互相关（表现为"提示闪一下就没"）。共 **7 个提示图标**，原 9 条常驻长文（最长 47 字）全部压缩，**`objectName` 一个不丢**。<br>**验证手法**：本环境注入不了真实 hover，用环境变量探针 `DESKMATE_HINT_PROBE` → `main.cpp` `setProperty` → QML `probeHint()`，走**与 hover 完全相同的渲染与定位路径**（不另写展示逻辑）；`capture_hint.py` 拍两张——中部（验左右夹紧）+ 底部（验上翻不被裁），**第二张不可省**：中部那条永远碰不到下边界，而"会不会被窗口底裁掉"正是最可能出问题的地方。<br>**T-258 门禁假保护修复**：查出 **3 个真实漏洞，全是"名字对、语义错"**。① **12 小时宽限（最严重）**：`check-gate.py selftest` 原记录 `HEAD=<sha>` 并要求与当前 HEAD 相等，但**自测必然跑在提交之前、HEAD 必然不同** → 判据在正常流程里永不成立 → 当年退让成"HEAD 不同就宽限 12 小时" → 门禁实际退化为「12 小时内跑过一次自测」，**与要提交的代码毫无关系**（与 D-43 的 `isConfigured()` 同类：判据在它要保护的那个状态下恒真，保护为零）。② `DESKMATE_SELFTEST_OK` / `DESKMATE_ALLOW_MAIN_COMMIT` 静默放行。③ `sync-github.ps1 -SkipGate` 静默跳过。<br>**修法**：改记**产品代码内容指纹**（`.cpp/.h/.qml/.qrc` + `CMakeLists.txt`），与"哪个提交""多久以前"完全解耦——改一字节就变，跑的是这份代码就相等，**顺序问题自然消失、宽限通道不需要存在**。三处豁免强制理由 ≥6 字。`stamp-age.py` 无调用点，保留仅作历史留痕并注明废弃原因。<br>**实现指纹踩的两个坑（都会让门禁变成永不放行）**：① **CRLF**——本机 `core.autocrlf=true`，工作区 CRLF、仓库 LF，手工 sha1 让 **47 个文件全被判"内容不同"**（看上去像用户改了很多）；改 `git hash-object`（按 git 同一套规则归一化）+ `git rev-parse :<path>`，未改动文件两边哈希完全一致。② **路径集合两边不一致**——index 侧 `git ls-files -s`（只含已跟踪）vs 工作区 `git ls-files`，本轮新增的 `PetHintIcon.qml` 在 `git add` 前一边"不存在" → 指纹永不等；统一为 `git ls-files` + `--others` 并集，**未跟踪文件必须算进去**（自测跑的是工作区）。另把路径本身也喂进哈希，防"两文件互换名字"。<br>**T-259 工作流豁免留痕**：凡"允许这一次例外"的开关都必须带**可被第三方读到、可事后审计**的理由，否则脚本拒绝执行。判据是"开关被按下时有没有第二个人能知道原因"，不是"开关存不存在"——可以静默按下的开关等于没有门禁。沉淀为**铁律 20**（`AI_WORK_GUIDE`），执行点对照表新增一行；**UI 规范那行从「已知弱点／靠自觉」改为「自动」**。<br>**全程**：全量断言 PASS（完整模式含三项环境检查），`check-ui-spec.py` 16 个 QML 通过 + 令牌一致性通过，`check-doc-sync.py` 七项全过，`check-doc-facts.py` 六项全过 |
| 2026-12-14 | 功能手册页（T-277，D-58 落地） | **用户拍板 Q1**："主界面里的一个页面，和设置平级。表格和配置在同一个界面里"；"这个表格需要进行分类……不要全部都揉在一起"；"飞书接入让在我说的第二个功能手册里面"。<br>**新增** `features/manual/FeatureManual.h/.cpp`（能力表 C++ 单一事实源，四个固定分类 `reminder`/`web`/`feishu`/`ai`）+ `ui/qml/FeatureManual.qml`（430 行，`ApplicationWindow` 520×620，同设置页圆角外壳 + 硬投影范式）+ `ui/qml/FeishuSetupCard.qml`（从 `SettingsPanel.qml` 整块搬出的飞书卡片，唯一差别是 `PetHintIcon` 的 `host` 改为可注入）。`SettingsPanel.qml` 1049→798 行，原位只留一段迁移说明注释。<br>**核心决定：飞书条目动态生成而非手写**。`FeatureManual.cpp` 遍历 `feishuCapabilities()` 生成条目，示例话术由各能力的 `keywords` 拼出——**手册教的词与程序认的词天然同一批**。若在 QML 里另写一份，必然与词表漂移，而"手册教用户说一个程序听不懂的词"比没有手册更糟（D-56 教训）。同理，`available` 与 `needsSetup` 分成两个字段：「未开通」（去下面配置就能用）与「开发中」（现在配置也没用）必须让用户一眼分清，否则 T-278 的条目会误导。<br>**用 Repeater + 固定列宽（96px）而非 TableView**：Basic 样式画不出表格线，单元格内又要换行；这里"表格"的价值是**对齐**，不是控件名。<br>**三个踩到的坑（都留在代码原位注释里）**：① `Flow` 是 Positioner，`Layout.leftMargin`/`Layout.fillWidth` 对它完全无效，示例话术缩进必须外套一层 `Layout.fillWidth: true` 的 `Item`；② `ScrollView` 没有 `contentY`（那是 `Flickable` 的属性），正确路径是 `contentScroll.contentItem.contentY`——**写错只进日志、不影响 PASS，最容易被留着**；③ 注入 QML 上下文属性不能叫 `featureManual`，会与 QML 根 id 冲突导致分类列表为空。<br>**真图核对抓到两个断言抓不到的缺陷**：缩进未生效；`todo-list` 条目写的「我还有哪些待办」「把明天九点那个删掉」在 `TodoIntent.cpp` 词表里没有对应词——整条删除并把原因留在原位。再次证明 §10.4「看起来对不对必须看截图」不是客套。<br>**新增功能页断言（六项，编号见当时版本）**：分类结构 / 条目完整性 / 飞书同源 / 配置迁出 / 真实链路开窗 / **引导文字不指错路**。第 ⑥ 项因一次真实事故而加：飞书配置搬家后，`FeishuExtension` 与 `FeishuConnector` 里 **7 处**提示仍写「请到设置页 →「飞书接入」」——**功能是好的、只是指引指向了已不存在的入口，任何功能断言都抓不到**。全部改为「右键菜单「查看功能」→「飞书办公」」。<br>**截图脚本** `tools/test/capture_manual.py`（新建）：自写 `grab_by_hwnd()`（PrintWindow + 手写 PNG）与 `FindWindowW` 定位。调试中出现三轮"找不到窗口"，实为三个叠加原因——`stop_app()` 后旧实例未退干净（新进程被单实例保护静默挡掉）、`status` 返回后立刻 `open` 窗口创建来不及、`EnumWindows` 在独立脚本进程里枚举不到目标窗。分别用 `sleep(1.5)` ×2 与改用 `FindWindowW` 解决。五张分类截图已入库 `docs/design/screenshots/history/T-277-manual-*.png`（T-292 归档；其中 `-reminder` 与 `-default` 的 MD5 相同，即当初并未真正切到「时间提醒」分类就按了快门，不算有效证据）。<br>**负向验证**：手写飞书假数据 + 复原设置页飞书控件 → `飞书同源=0 迁出=0`、条目数 11→9、该断言 FAIL；恢复后全绿。<br>**验证**：`selftest.ps1` 完整模式 **全量断言 PASS（当时上界为 25）、退出码 0**，日志 `分类=1(reminder/web/feishu/ai) 条目=10 坏条目=0 飞书同源=1 需开通=1 迁出=1 窗口[命令ok=1 条目=10/10 窗口=1 页签=1] \|指引=1`；`check-doc-facts.py` / `check-doc-sync.py` / `check-ui-spec.py`（18 个 QML）/ HTML 一致性全过 |
| 2026-12-15 | **形态大改版：删宠物，只剩主窗（T-286~T-289）** | **用户原话**：「我们不要宠物形态了，我们就做成类似workbuddy的这种，在托盘里面可以，任务列表也可以，需要一个主界面，然后自定义模型，以及聊天功能都要，功能列表也需要，功能一样，只是集成在一个窗口内了」。<br>**这不是加功能，是换产品形态**——桌面不再有宠物，改成常驻主窗 + 托盘驻留：关窗=收进托盘不退出，点托盘图标唤回。左侧导航 4 页（对话/待办/功能/设置），内容区按需 Loader 加载。<br>**新增** `core/AppShell.h/.cpp`（窗口显隐/托盘/导航/待办适配）+ `ui/qml/MainWindow.qml` + `ui/qml/pages/` 四页。托盘用 Win32 `Shell_NotifyIconW` + `QAbstractNativeEventFilter` 而非 `QSystemTrayIcon`——后者属 Qt Widgets，本项目刻意不链接（+5.5MB）。<br>**删除清单**：`PetEngine`（914 行）、`EmotionStateMachine`、`features/pet/` 四文件、`ui/assets/pet/` 全部帧图、`Main.qml`/`PetView`/`BubbleWindow`/`OnboardingBubble`/`ProgressBubble`/`PetMenu`；`main.cpp` 2898→443 行。六个 `Pet*` 封装控件去掉前缀。<br>**断言集从 28 条缩减为 20 条并重写**：消失的 8 条只对宠物有意义（情绪叠加态、帧动画、拖拽跟手、点击穿透、皮肤、尺寸、气泡/菜单窗几何）；替代覆盖是"用户每天会用到的动作"一条没少（窗口托盘/页面切换/待办往返/提醒往返）。<br>**同时删掉的开关**（都是"只能跳过不存在的东西"）：`--skip-heavy`/`-SkipHeavy`（跳的正是皮肤尺寸段）、`--snapshot`、`-SkipHeavy` 相关文档。`check-selftest-restore.py` 整脚本删除（自测已不改用户设置，没有可"还原"的东西）。<br>**四处「断言全绿但界面是坏的」全靠真图才发现**：① 页面因 QML import 错误根本没渲染（`TextArea is not a type`）；② 对话气泡全叠在同一点（`width` 读子项 `implicitWidth` 而子项 `anchors.fill: parent`，循环绑定被 QML 静默放弃）；③ 设置页卡片被压成 60px；④ 待办显示原始 ISO 串。<br>**挖出三个假判据**：① 命令通道末尾对任何不认识的命令都回 `ok=true`，导致 `open-menu`/`snapshot` 删掉后**仍然"成功"**；② `AppCore::m_window` 恒为 null（`main.cpp` 只调了 `shell->attachWindow()` 没调 `petApp.attachWindow()`）→ 用户重复双击 exe 只会"没反应"且日志无错；③ `quit` 命令回 `ok=true` 但进程永不退出（两个同名 `quitRequested` 信号，删宠物时连错了）。<br>**验证**：`selftest.ps1` 完整模式 E1~E20 全 PASS；`probe_shell_cmd.py` 21/21（含 4 条负向：三条已删命令必须不返回 ok=true）；`e2e_test.py` 9 PASS/0 FAIL；四页真图逐张核对 |
| 2026-12-15 | **推送方式改回 git push + 纳入流程门禁（T-290~T-291，D-71 取代 D-38）** | **用户原话**：「既然每次执行github推送这么快，需要定在流程门禁内，代码修改完就直接推送github……一次处理好，下次别老反复修改github连接问题了」。<br>**「反复修连接问题」的真因**：不是 GitHub 网站的问题，是**本机代理端口在漂**——一天内 `12298` → `5279` → `12900`。端口变了而 `HTTPS_PROXY` 没变时，git 报 `CONNECT tunnel failed, response 502` / `OpenSSL SSL_read: unexpected eof` / `Failed to connect ... 21094 ms`——**三种措辞、同一个原因**，看起来分别像「GitHub 挂了」「证书有问题」「被墙了」。此前每次都在修症状。<br>**处置**：新增 `tools/dev/find-proxy.py`（TCP 探通 + 真实请求 `api.github.com/rate_limit` 双重确认，0.4s），`sync-github.ps1` 自动调用并只在本进程内改写 `$env:HTTPS_PROXY`。实测把变量强制指向死端口 5279，脚本输出「⚠ 代理端口已变：…5279 → 实际可用 127.0.0.1:12900」并正常推送；压测 10/10 成功，每次 4~6 秒。<br>**推送纳入门禁**：`branch.ps1 -Action Merge` 成功后**自动**调用推送脚本（合并 → 删分支 → 推送，一步做完）。「不推」改为需要理由的例外：`-NoPush` 必须配 `-NoPushReason`（≥6 字，铁律 20）。**推送失败不 throw**——分支已删、合并已成，抛异常会让人以为整轮白干，重跑合并必然报「找不到分支」。<br>**T-290 修的是另一个 1 字节问题**：GitHub 服务端强制剥掉提交信息末尾的 `\n`，而 git 本地 146/146 条全部以 `\n` 结尾 → 远端重建的 commit 少 1 字节 → sha 必然不同 → 增量判断永不生效 → 每次全量重建（1~3 小时）。改用「内容指纹 + 信息文本」比对后，实测第二次推送 **3 秒内返回「没有新提交」**。<br>**顺带修两个真缺陷**：① `sync-github.ps1` 的 `Set-Location` 会**泄漏给调用者**（整个 runspace 共享），被 `branch.ps1` 用 `&` 调用后会把调用者 cwd 悄悄改掉，统一走 `Exit-Sync` 先恢复再退出；② `-NoPush` 的参数校验原先在合并**之后**，参数写错要等分支已被删才被告知，已前移到任何破坏性操作之前。<br>**纠正一条传言**：实测确认 `&` 调用的 `.ps1` 里 `exit N` **只退出该脚本自身**，不会杀掉调用方 |
| 2026-12-15 | **文档与代码事实对齐（T-292，本文件自身校正）** | **用户原话**：「检查 F://桌面宠物//docs 下全部文档……目前很明显功能介绍.html就是旧的，删除或更新与当前项目状态不一致的旧内容。这项任务你没有做完啊，你仔细排查下呢，我现在就发现有些文件还是旧的」。<br>**根因不在 HTML 生成脚本**（`gen-html-docs.py` 确实每次都从本文件现算），而在**本文件自己的文案是过时的**——`gen-html-docs.py --check` 只验证"HTML 是否由脚本现算得到"，**文案写错照样判"一致"**。这是此前未被覆盖的门禁盲区。<br>**四类问题**：① **断言编号复用**——E/F/G/H/I/J 各节引用的 旧编号（E6~E9、E13/E14/E16/E18 及更高）都是宠物时代编号，而现 E1 是"主窗默认可见"、E13 是"完成后从列表移除"、E18 是"到点待办弹出提醒"，照旧引用等于指向完全不同的东西。**这比留空更危险，因为它看起来有据可查**；② **已删除的控件仍写成可用**——配置文件拖放框、备用通道开关、页头拖动、首启引导、情绪联动、任务进度气泡；③ **数据采了但没界面**——`features/workbuddy/` 仍在读进度文件与数据库快照，但 `allTasks()` 零调用方；④ **只有文案没有实现**——功能页"网络查询"4 条如实标 `available=false`（界面显示「开发中」），旧文案未标注。<br>**另发现一个文档没写的事实**：`ChatPanel.qml`/`SettingsPanel.qml`/`FeatureManual.qml` 三个独立窗口仍在 `qml.qrc` 里，但**全仓没有任何一处实例化**——当前界面是 `pages/` 下四个嵌入式页面。旧文档把它们写成"点击宠物弹出""右键菜单打开"，全部不成立。<br>**补一条门禁**（防再次漂移）：`check-doc-sync.py` 新增校验——本文件引用的 `E<n>` 编号必须存在于 `app/main.cpp` 且 ≤ 当前上界，越界即 FAIL |
| 2026-12-15 | **图片全量核对（T-292 续篇，用户补刀「README 里面不要有旧的图片残留」）** | **为什么会有这一轮**：上一轮声称「全量核对」，实际只核了**文字**，一张图都没看。用户打开 README 第一屏就看见 `preview-final.png`——一张 260×300 的**超人猫**。宠物在 T-288 已整体删除，这张图在说「产品长这样」，与现状正好相反。<br>**查下去发现三个层次的问题**：<br>① **旧图被当证据引用**。`docs/design/screenshots/` 19 张里 13 张是旧形态：`T-250-settings-panel.png` / `T-257-settings-hints*.png` 图上写着**旧产品名「灵宠」**、还画着**皮肤三色圆点**（T-287 改名、T-288 删皮肤）；`T-280-bubble-near-pet.png` 是气泡**贴在宠物头上**；`T-282-menu-beside-pet.png` 是右键菜单**浮在宠物旁边**；`T-277-manual-*.png` 是独立手册窗。它们被 `UI-DESIGN-SPEC.md` §11「验收 P0 样板的判定标准」和 4 处台账当**证据**引用。**关键点：这些引用全都「解析成功」**（文件确实在），所以 `[3]`/`[3b]` 的链接校验一条都不会响——**问题不是死链，是活链指向过时内容**，这类问题机械判不了，只能人看图。<br>② **一张从未有效的证据**。`T-277-manual-reminder.png` 与 `T-277-manual-default.png` 的 **MD5 完全相同**（`d954699b…`）——当初标注「手册·时间提醒分类」的那张，实际根本没切到该分类就按了快门。它被当作「五张分类截图」之一计数，等于把一个分类的验收建立在另一张图上。<br>③ **门禁在守死代码、放着现役页面不管**。`check-ui-spec.py` 用 `os.listdir(qml_dir)`，**不递归**：被检查的 14 个 QML 里 `ChatPanel.qml`/`SettingsPanel.qml`/`FeatureManual.qml` **已无任何实例化点**，而真正在跑的 `ui/qml/pages/` 四页（Chat/Todo/Features/Settings）**从来没被检查过**。门禁一直是绿的，但绿得没有意义。<br>**处理**：<br>• README 预览图换为主窗真图 `docs/design/screenshots/T-286-shell.png`（996×719，`capture_shell.py` 从真实进程截取），删除 `preview-final.png`。<br>• 13 张旧图 **git mv 到 `screenshots/history/`**，附 `README.txt` 逐张对照（「当时是什么 → 现在对应什么」）。**没有直接删**：台账仍按路径引用它们，删了会变成静默死链，而台账不在 `[3b]` 的 CORE 覆盖内，坏了没人知道。<br>• `screenshots/` 顶层此后**只放当前界面**，并在 `UI-DESIGN-SPEC.md` §10.1 写明「看现状只认现役目录，归档目录不作依据」。<br>• `check-ui-spec.py` 由 `os.listdir` 改 `os.walk` 递归：14 → **18** 个 QML，四页**零违规**（说明规范本身没问题，是覆盖漏了）。<br>• `check-doc-sync.py` 新增 `[11]` 图片引用存在性（全仓 md 的图片链接目标必须存在）。**负向验证通过**：注入假路径 → 报错并点名。<br>• 四处 `preview-final.png` 的历史记录（TASKS / DIRECTIVES×2 / DELIVERY）全部加「T-292 已删」，避免后来者按图索骥去找一个不存在的文件。<br>**顺带修**：本文件最后两条变更记录之间夹着一对空行（`^M$`），把 Markdown 表格截断，导致后两条在渲染时掉出表格——已删除。<br>**验证**：`check-doc-sync.py` 11 项全过（图片引用 1 处可达）、`check-ui-spec.py` 18 个 QML 全过、`check-doc-facts.py` 6 项全过；README 图片路径实测可达 |
| 2026-12-15 | **全仓文档逐条审计（T-293）** | **用户原话**：「这个是我提出的，还有很多我没有提出的，你需要逐个检查一遍，图片，文字，描述信息」。<br>**前两轮为什么做不完**：第一次点 `功能介绍.html` 旧→改文案，第二次点 README 图片旧→换图，两次都是**凭印象抽查**，查完就报「已全量核对」。44 份文档几百处引用，靠注意力覆盖必然漏。**这次先造工具再改文档**：`tools/dev/audit-doc-refs.py` 机械列出 6 类引用并区分「已标注历史/裸声明」。首跑 555 处全是噪音——回查发现是自己判据错：① 裸文件名当路径查；② 断言上界用 `\"E(\d+)` 数，只匹配到错误提示里的 `\"E1 未 PASS\"`，把上界算成 E1，于是 419 处合法引用被报越界。收严后降到 95 处可处理。<br>**查出 10 处「描述与代码不符」**，最重的一条是**功能缺口而非文档缺口**：<br>🔴 **飞书配置界面完全无法触达**。`FeishuSetupCard.qml` 只被 `FeatureManual.qml:456` 引用，而那个独立窗口 T-286 后**没有实例化点**；`pages/FeaturesPage.qml` 全文仅 1 个可点控件、**0 个输入框**；托盘菜单只有打开/隐藏/分隔/退出。`saveAppCredentials()` 在 C++ 层完整可用，但**没有任何 QML 能调到它**。README 原写「设置 →「飞书接入」→ 填 App ID」——这条路走不通。已授权用户仍可查询，**新用户配不了**。已降级 J14 为「部分通过」并写入 README / 待您处理。**它此前能被判 ✅，是因为依据是 E6（导航有 4 页）+ E8（切页生效）——这两个断言都不看页内有什么**。<br>其余 9 处：② `IPanelProvider` 从未存在（ARCHITECTURE「新的扩展点」的举例）；③ `NotificationBubble.qml` 从未存在（同表「新的视觉组件」）；④ `spiritpet-llm-bootstrap.json` 从未存在（AI_WORK_GUIDE，全仓 C++ `bootstrap` 0 命中）；⑤ **`installer/DeskMate.iss` 11 处仍是「DeskMate Spirit Pet」**（AppName/Publisher/开始菜单/桌面快捷方式/卸载列表），两个 URL 还指向已改名的旧仓库——**用户装完在开始菜单看到的就是旧名**；⑥ `dist/` 里的实际包是 `SpiritPet-Setup-0.3.0.exe`，而文档写 `DeskMate-Setup-0.3.0.exe`（`dist/` 不入库，那是改名前的产物）；⑦ WORKFLOW 把已删的 `-SkipHeavy` 仍写作可用参数；⑧ `check_remote.py` 只读旧令牌文件名，而 `sync-github.ps1` 是双查——按文档新建 `deskmate-gh-token` 的人在这里会读到空串，**表现为未认证调用而非报错**；⑨ `PetIconButton` 等旧组件名 5 处 + 9.4 节仍称「三个气泡」（实际只剩 `ReminderBubble`）；⑩ `spiritpet.ico` 两处（实际 `deskmate.ico`）。<br>**同时确认「看着可疑但其实正确」的（不动）**：`SpiritPet/` 凭据前缀、`SpiritPet` 自启值名、`SpiritPet-pet3d` 管道名——**四处必须保留的迁移锚点**，删了会导致开机启动项失效、token 丢失；`spiritpet-gh-token` 旧文件名保留同理。<br>**新增门禁**：`check-doc-file-names.py`（文档点名的文件名必须存在；台账/需求单/交接书整份豁免，因为记录「那一轮改了什么」是本职），已接入 `sp.py preflight` 与 `pre-commit [2c]`。<br>**验证**：`check-doc-sync` 11 项 / `check-doc-facts` 6 项 / `check-doc-file-names` 116 处 / `check-ui-spec` 18 QML / `check-scripts` 45 脚本 / `check-deps` / `check-invariants` / HTML 一致性全过；`iss` 静态核对 9 项关键配置且 `AppId` GUID 原样保留（本机无 Inno Setup，未实编译） |
| 2026-12-15 | **删除全部品牌名迁移兼容代码（T-294）** | **用户原话**：「这些旧名都是故意保留的兼容代码，用于迁移老用户数据，例如凭据前缀、自启值名、管道名，它们是正确的，不能删。**你提到的这一点不对，没有老用户，所以你可以直接修改，全部都替换为最新的。**」<br>**这条起因是我判断错了**：T-293 我把四处旧名判为「必须保留的迁移锚点」。四条理由（开机启动项失效 / token 读不到 / 双实例抢 settings / 推送脚本找不到令牌）在抽象层面都成立，但它们共同依赖一个**我从没核实过**的前提——存在需要迁移的存量用户。**「将来会不会出问题」和「现在有没有用」是两个问题，我只回答了前一个。**<br>**删除的四处**：① `kLegacyTargetPrefix`（凭据旧前缀 `SpiritPet/`）；② `kLegacyValueNames` + `removeLegacyValues()` + 只读旧值的 `isEnabledOrLegacy()` 整个函数；③ `kLegacyServerName`（管道旧名 `SpiritPet-pet3d`，`tryLock()` 的 for 双名遍历随之退回单名）；④ 令牌文件双查 → 单查。<br>**保留的**：`doSet/doGet/doRemove(prefix, ...)` 的参数化结构（让分片/清残留只存在一处，与迁移无关）；`build.ps1` 的旧构建产物清理（判据是 `CMakeCache.txt` 的 `CMAKE_PROJECT_NAME`，防有人双击跑旧 exe，不是用户数据迁移）。<br>**顺带修掉一处会误导人的注释**：`doGet` 末尾原写「旧版整块条目（升级前的存量数据）」，实际那是**所有 ≤kMaxBlob 的值的唯一读路径**——我复查时差点照注释删掉，删了所有短 token 立刻读不出来。**注释写「这是旧代码」比不写更危险，后来者会照着删。**<br>**本机数据处理**：`spiritpet-gh-token` → 先 `cp` 成 `deskmate-gh-token` 并校验 sha256 一致，再删旧文件（40 字符令牌读回验证通过）。**删代码不碰用户数据，删令牌文件是**——所以先复制校验、后删。<br>**验证**：`build.ps1 -Config Debug` 编译通过（三个改动文件全部重编 + 链接）；`selftest.ps1` **E1~E20 全 PASS / 0 FAIL、退出码 0**；`check-doc-sync` 11 项、`check-ui-spec` 18 QML、HTML 一致性全过。 |
| 2026-12-15 | **图标脚本改「只校验」+ 图标接入暂缓（T-297）** | **用户原话**：「任务栏、桌面图标、托盘、安装包图标都有了，你选择就行…」→「算了，全都用猫头吧」→「**你先不需要做，别的 AI 还在生成**」。<br>**只交付一件事**：`tools/dev/gen-icon.py` 从「生成」改为「只校验」。`app.rc` 原注释写「由 gen-icon.py 生成，不要手工替换」——图标改由外部 AI 接手后这句会**主动误导人**，下一个人可能真去跑它、把设计稿覆盖成脚本画的几何简笔猫头，**且不会有任何报错**；删掉脚本又会让注释变成死链接。保留文件名、改掉职责同时消掉这两条路径：现在只打印档位与各场景取档，不写文件，依赖降到纯标准库。<br>**图标接入没有做**：`deskmate.ico` 已退回 T-287 原版（7 档 64876B），`DeskMate.iss` 不带 `IconFilename`。<br>**中途弯路（值得记）**：我曾把外部第一版图标接进项目并推送，随后外部又交付第二版（青色线稿猫头），用户直接制止「你先不需要做，别的 AI 还在生成」。**教训**：对方明说还在生成期间，接入一次就多一次返工和一次误导性提交——**草稿不该进主干**。已 `git revert` 退回。<br>**外部交付现状（接入时参考）**：`App主图标/` 有两套 —— ① `deskmate-*` 首版（小尺寸猫头、大尺寸全身猫）；② `cathead-*` 第二版（**全尺寸统一猫头**，青色多边形线稿 + 纯黑圆角底）。两套都档位齐全、六场景可精确取档，接入时用 `gen-icon.py` 校验后替换 `deskmate.ico` 即可，**不需要改代码**。<br>**验证**：`gen-icon.py` 对当前 7 档原版能正确报出缺 20/40/96 三档——说明校验逻辑没有因为「都能过」而形同虚设；`sp.py preflight` 全过。 |
| 2026-12-15 | **重打安装包 + 卸载旧版灵宠 + 静默卸载修复（T-295）** | **用户原话**：「重新生成一个安装包，还配置需要卸载包，之前安装的灵宠都没办法卸载，你看咋样给我卸载一下，然后DeskMate需要卸载包。这个加入需求池」<br>**三个独立缺陷，不是「包旧了重打一个」**：<br>① **`AppId` GUID 与改名前「灵宠 Spirit Pet」完全一样**（`{{B7E3F2A1-…}}`）。`AppId` 是 Inno 判定「同一个产品」的唯一依据——共用等于向系统声明「我和灵宠是同一个程序」，装 DeskMate 会走「升级灵宠」路径、接管它的安装记录，两边卸载互相牵扯。已换为新 GUID（用户确认无老用户）。<br>② **孤儿自启项** `SpiritPet` 指向 T-287 改名后已不存在的 exe，**每次开机弹错误**且新版设置里看不见。是灵宠的卸载程序漏的（自启项由程序运行时写，不在安装器卸载日志里）。已清，删前确认目标文件为空。<br>③ **卸载完成时无条件 `MsgBox`**，静默卸载会被挂住。改为 `if not UninstallSilent then`。实测修复前挂住、修复后 **4.2 秒**完成。<br>**一个此前误判的环境结论**：一直以为本机没装 Inno Setup，实际在 `%LOCALAPPDATA%\Programs\Inno Setup 6\ISCC.exe`——正是 `build-installer.ps1:19` 找的那条路径，之前只查了 `Program Files` 两处。**查依赖要查脚本实际会用的路径。**<br>**旧版卸载**：跑它自己的 `unins000.exe /SILENT`（退出码 0），清掉 48MB 安装目录、开始菜单、卸载注册表项。<br>**刻意没改的正确逻辑**：「只删仍指向本安装目录的自启项」——保证卸载安装版不会误删用户手工指向开发版的自启项，实测保留 ✅；用户数据目录不在 `[UninstallDelete]` 范围。<br>**验证（装→卸闭环跑两轮）**：`DeskMate-Setup-0.4.0.exe` 14.7 MB（**体积虚高，原因见 T-296：混进了 Debug 运行库**），`ProductName`/`CompanyName`=DeskMate、`FileVersion`=0.4.0；静默装 → 161 文件/65.15MB、卸载项 `DisplayName=DeskMate`+新 GUID；静默卸 → 4.2s、目录/卸载项/开始菜单全清、开发版自启项保留。测试目录与日志已清理，旧包 `SpiritPet-Setup-0.3.0.exe` 已删。<br>**需求池**：新建 REQ-294；ROADMAP J 组新增 R-170（已交付）/R-171/R-172/R-173。 |
| 2026-12-15 | **构建脚本从未真正产出 Release 版（T-296）** | **怎么发现的**：装完包后从安装目录启动，进程秒退、无控制台输出、退出码 -1（`0xFFFFFFFF`）。加 `--log` 才看到真话：`plugin cannot be loaded for module "QtQuick": 插件…使用了不兼容的Qt库。(不能混合使用库的调试版本和发布版本。)`<br>**根因**：`tools/dev/build.ps1` 里写的是 `$extra = if ($Config -eq 'Debug') { '-DCMAKE_BUILD_TYPE=Debug' } else { '' }` —— **Release 时不传 `CMAKE_BUILD_TYPE`**。这在 CMake 里不等于「默认 Release」：单配置生成器（Ninja）会沿用缓存值，而本仓库 `build-ninja/CMakeCache.txt` 里恰好是 `CMAKE_BUILD_TYPE=Debug`（历史遗留）。于是 `-Config Release` **一直产出 Debug 版 exe**（链接 `MSVCP140D.dll` / `ucrtbased.dll`）。<br>**为什么长期没人发现**：Debug exe 单独跑完全正常，自测也全绿——20 条断言没有一条看 CRT 版本或构建类型。它只在 `build-installer.ps1` 里炸：那边用 `windeployqt --release` 部署 **Release 版 Qt 库**，于是「Debug exe + Release 插件」混合 → QML 插件拒载 → `engine.rootObjects().isEmpty()` → `main.cpp` `return -1` → 秒退。**更恶劣的是第二个坑**：光修那行不够。那段代码只在 `$needConfigure` 为真时执行（目录已存在且 `rules.ninja` 在就跳过），所以**已有目录连重配都不会发生**，改参数也无效。<br>**修法**：① 永远显式传 `-DCMAKE_BUILD_TYPE=$Config`；② 新增「构建类型一致性检查」——每次构建前比对 `CMakeCache.txt` 里的实际值与本次要求，不一致就重配。判据是「缓存里的值等于我传的值」，不是「我传了参数」。<br>**验证**：修后首次构建打印 `⚠ build-ninja 的构建类型是 'Debug'，本次要 'Release' —— 重新配置`，随后**全量重编 32 个文件**（证明确实一直在用 Debug 缓存）；exe 的 CRT 引用从 `MSVCP140D`/`VCRUNTIME140D` 变为 `MSVCP140`/`VCRUNTIME140`。**最终交付前用修好的脚本重打一遍并做完整闭环复验**：`DeskMate-Setup-0.4.0.exe` **13.96 MB**（原 14.7 MB，少的 0.75 MB 就是混进去的 Debug DLL）→ 静默装到全新目录（退出码 0，56.79 MB）→ **从安装目录启动存活**：内存 93.3 MB、主窗口标题 `DeskMate`、6 秒不退（修复前必秒退）→ 从安装目录跑 `--selftest --log`：**20 PASS / 0 FAIL、退出码 0** → 单实例 ✅（第二实例立即退出、第一个不受影响）→ 静默卸载 **3.3 秒**、退出码 0 → 目录/卸载注册表项/开始菜单**全清**。**注意**：卸载后自启项仍在——但指向的是开发版 `build-ninja` 下的 exe，不是被卸载的安装目录，正是「只删指向本安装目录的自启项」这条逻辑在生效，**不是残留缺陷**；该开发版自启项本身是测试足迹，已一并清掉。本机复查：无卸载登记项、无自启项、无开始菜单项。<br>**顺带修掉一处门禁误报（同一个根因类别：判据比事实宽）**：提交前 `check-doc-sync` 报「DELIVERY.md 引用了不存在的断言编号」并点名一个三位数编号。查下去发现 **文档没错，判据错了**——上面那句 CRT 库名 `VCRUNTIME140D` 中，「E + 140」这一段被 `re.findall(r"E(\d+)")` 当成了断言引用。原判据在**任意位置**找 `E<数字>`，既不看左边界也不看右边界，于是任何含 `E` 后跟数字的英文单词都会中招（`0xFFFFFFFF` 这类十六进制只是侥幸没被误判）。**修法**：编号两侧加字母/数字/下划线边界（`E_REF_RE` / `E_SPAN_RE`），并保留区间 `E1~E20`、`E10～E14`、斜杠 `E6/E8`、以及表格行首的 `E11` 四类真实写法。**做双向验证**（8 个用例）：`VCRUNTIME140D` 不抓、`0xFFFFFFFF` 不抓、`E1~E20` 得 [1,20]、`E6/E8` 得 [6,8]、`E10～E14` 得 [10,14]、裸 `E13` 得 [13]、真越界的编号仍报、表格行首的编号仍抓得到。**教训**：门禁误报比漏报更消耗信任，它要求人去改一段本来正确的文档——发现门禁报错时，先确认「事实真的错了」还是「判据错了」，而这一例如果直接去改文档（把 `VCRUNTIME140D` 写成别的），就会把一条有效的验证证据抹掉。 |
| 2026-12-15 | **全仓审计对齐 DeskMate 定义 + 交付物口径改为「build-ninja 最新」（T-298）** | **用户原话**：「最后检查 F:/桌面宠物 下所有文档和代码，删除或更新与当前项目状态不一致的旧内容……另外，不用每次打安装包啊，只需要每次将 F:/桌面宠物/build-ninja 产物变成最新的就行。」<br>**查出并修掉 5 类与现状不一致的内容**：① 版本号漂移（两份核心文档还写 v0.3.0，实为 0.4.0）；② 候选需求条数 127 vs 实际 131；③ `gen-icon.py` 三处描述仍是「生成图标」（T-297 已改只校验），顺带清掉过时的 Pillow 依赖说法；④ 生成的 HTML 页面露出字面 `**粗体**`（路线图 24 处 + 功能介绍 1 处 + 模板硬编码 1 处）；⑤ D5/I9 把「飞书配置」写成可点路径、三份文档称「支持图片输入」，而两者入口实际都不存在。<br>**新增两项自动校验并双向验证**：`check-doc-facts.py` 的 [6] 产品版本号（含安装包名）与 [7] 候选需求条数；篡改后退出码均为 1，还原后为 0。<br>**流程变更**：DoD 增加「`build-ninja\bin\` 最新」，安装包改为仅发版时打（D-72 / WORKFLOW §5.1）。<br>**清理**：删除 `dist/` 里被打断的旧包（14.03 MiB，不是已验证的 13.96 MB 那个），README 注明当前 `dist/` 为空。<br>**验证**：`sp.py preflight` 8 项全绿；`gen-html-docs.py --check` 一致。 | T-297 / T-293 | D-72 |
