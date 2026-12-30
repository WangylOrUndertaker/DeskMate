# DeskMate 交付清单

> **本文件是唯一交付依据**。所有功能状态以此为准，任何开发/验收后必须同步更新本文件。
> 验证方（人或 AI）应按"验证方法"列逐项复现，不得仅凭本清单的书面状态判定通过。

- **版本**：v0.4.0（`CMakeLists.txt` 的 `project(VERSION)` 是唯一事实源）
- **最后更新**：2026-12-28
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
>    都是**宠物时代**的编号，而现在 E1~E90 描述的是主窗/托盘/导航/待办/提醒/通知/可观测性/任务查询。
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
> 宠物形态已整体删除，改按**主窗**重写。旧条目的验收结论见 `TASKS.md` 的 T-288 行，
> 本节只写**当前存在**的东西。

| ID | 功能 | 交付标准 | 验证方法 | 状态 |
|----|------|----------|----------|------|
| A1 | 主窗默认尺寸 | 1080×760；最小 820×560（T-923 加宽，导航 188 + 内容区填满） | `capture_shell.py` 截图实测；拖到最小看内容区是否仍完整 | ✅ 通过（截图 1080×760） |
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
| D2 | 行为开关 | 两个开关（任务完成系统通知 / 开机自启）均生效并持久化 | `--selftest` E15（**T-926 重写**：真正跑开关两态——关掉必须被抑制、打开必须放行，旧版是恒真常量断言）；界面控件在 `SettingsPage.qml`（`objectName: setTaskNotification` / `setAutoStart`，走 `petSettings`） | ✅ 通过（E15 两态 + 持久化） |
| D3 | 恢复默认 | 重置所有设置，磁盘无残留 | `petSettings.resetAll()` 按钮 | ✅ 通过（代码 + 手工核对） |
| D4 | AI 接口配置 | T-1013 改「AI 模型」分类值行+「编辑」子窗口：地址/模型/密钥填齐点保存才生效；「测试连接」真发一次最小请求并显示结果与时间；密钥只存凭据管理器 | `verify_conn_state.py`：成功时间、无残留失败原因、跨重启保留；`--selftest` **E74**（子窗口保存语义） | ✅ 通过（T-1013/D-123 子窗口化） |
| D5 | 飞书接入 | 填 App ID/Secret → 连接 → 浏览器授权；查不到时区分「没填凭证/没授权/网络问题」。**配置卡片在设置页**（T-923 挂回，D-78 追认）。**考勤查询缺日期先反问「查哪几天？」**（T-943/D-79，不再默默查 7 天）；日期说法补齐（上周五/下周一/N月N日/近N天），单日优先于整周 | `verify_feishu*.py` 系列；设置页卡片可完成配置；`unit-tests` 飞书日期 9 条用例（单日优先/区间/近N天/无日期） | ✅ 通过（T-232 系列；入口已可达；日期解析 T-943） |
| D6 | 本地路径配置 | T-986 / T-988 / T-1013 | 设置页「存储与路径」分类值行：保存路径（程序数据根；用户文件固定落其下「用户文件」）+ 规则目录（外部业务规则），默认 %LOCALAPPDATA%/DeskMate 与 DeskMateRule；D-123 改「更改」子窗口编辑、保存才生效+恢复默认；改保存路径后台自动迁移（D-111）；空配置回落默认不落空路径。**D-105「选择」按钮**：弹系统文件夹选择框免手输（纯 Win32 IFileOpenDialog），取消不改配置 | `--selftest` **E51**（默认值/可设可回读/空恢复默认）+ **E74**（子窗口保存语义）；`path-state`/`path-config` 命令 | ✅ 通过（T-986/D-103，T-988/D-105，T-1013/D-123） |
| D7 | 设置页左分类+行式 | T-1013 | 左分类栏176（最小窗44图标栏）：通用/AI 模型/飞书/联网与搜索/存储与路径/关于；组可折叠、折叠态与当前分类落 settings.json 重启保持；右栏行式三型（开关/值/列表行区），一屏看清一类，取代一功能一卡 | `--selftest` **E74**（分类切换/折叠持久化/行式结构）；check-ui-spec **R12** 禁栅格回潮 | ✅ 通过（T-1013/D-123） |
| D8 | 编辑进子窗口 | T-1013 | AI 接口/飞书/搜索服务/站点令牌/路径编辑在居中模态子窗口：草稿不即时落盘、保存才生效、取消/Esc 丢弃；测试连接与必填校验在子窗口内；飞书 OAuth 连接子窗口内即发起；开关行仍即点即存 | `--selftest` **E74**（草稿-保存-取消语义）；objectName 契约保留（IMPLICIT-CONTRACTS §二） | ✅ 通过（T-1013/D-123） |
| D9 | 设置项搜索 | T-1013 | 左栏顶部搜索框按标题/描述/分类名过滤，命中高亮+自动展开所在组，无命中空态，清空恢复 | `--selftest` **E74**（搜索命中/清空恢复） | ✅ 通过（T-1013/D-123） |

### E. 已删除的能力（不留死配置）

> 本节由原「情绪与动画」改写。情绪状态机（Idle/Working/Sleepy/Sleep）、叠加情绪优先级、八种逐帧动画**全部随宠物删除**——不是隐藏，是代码与素材都不存在了。
> 列在这里是为了让验证方知道"这些不是漏了，是刻意没有"。

| ID | 已删除项 | 删除依据 | 现状 |
|----|----------|----------|------|
| E1 | 情绪状态机 + 叠加情绪 | T-288：唯一使用者是 `PetEngine` / `EmotionStateMachine`，两者整文件删除 | `EmotionStateMachine.*` 不存在；全仓 grep 为 0 |
| E2 | 八种逐帧动画 | T-288：`PetAnimationController` 删除，素材 `ui/assets/pet/` 删除 | `ui/assets/pet/` 目录不存在 |
| E3 | 皮肤切换（原 3 套） | T-279 收成灰蓝 1 套 → T-288 连素材一并删除 | 设置页无「外观」卡 |
| E4 | 宠物尺寸切换 | T-236 收成单一尺寸 → T-288 无对象 | 无尺寸设置项 |

### F. 任务联动（WorkBuddy 扩展）— 数据采集在跑，对话查询出口已接通（T-946）

> T-288 删宠物时，`features/workbuddy/` 模块**被保留**（读进度文件、读 SQLite 快照、
> IPC 都在跑，`WorkBuddyLinkExtension` 也仍在 `AppCore::initialize()` 里注册）。
> 进度气泡界面随宠物删除（`progressRing` / `progressBubble` / `taskProgress` 全仓 0 命中），
> 但**任务查询出口已由 T-946 接通**：对话里问「我有什么任务」→ 任务查询桥经
> `CapabilityBus::allTasks()` 列真实任务（程序直接回复，不经模型）。
>
> 机械判据（可复现，不靠印象）：
> - `CapabilityBus::allTasks()` 有调用方（`core/AppCore.cpp` 任务查询桥；E27 守真链路）
> - `progressRing` / `progressBubble` / `taskProgress` 全仓 0 命中（进度环控件确已删）
> - `AppShell::notify()` 经总线 `notificationPosted` 触发（T-934 接通，E25 守真链路）
>
> 也就是说：**数据链路通、对话能查到、完成有通知**。独立的「任务列表页」属新需求
> （T-207 拆出的候选），等用户排期，不阻塞当前对话查询出口。

| ID | 功能 | 交付标准 | 验证方法 | 状态 |
|----|------|----------|----------|------|
| F1 | 任务进度气泡 | ~~有任务时显示：任务名+详情+进度环~~ | — | ❌ **进度环控件已随宠物形态删除**；但「我有什么任务」对话查询出口已接通（T-946，E27 守真链路，程序列真实任务） |
| F2 | 进度文件监听 | 文件变化 ≤2 秒更新本地任务表 | `mock-progress.exe "任务" 45 running` + 查 `allTasks()` | ✅ 通过（**采集侧**有效，但无界面消费） |
| F3 | 任务完成通知 | 待办完成 / WorkBuddy 任务完成 → 总线 `notificationPosted` → 外壳订阅 → 抑制规则 → 系统通知（T-934 接通，D-78） | `--selftest` **E25**（完成待办触发通知真链路）+ **E15**（开关两态走总线） | ✅ 通过（E25 + E15，T-934） |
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
| G5 | 分层物理隔离 | 按层拆静态库（dm_features/integration/core/platform/interfaces），链接级强制依赖方向 | CMake add_library + target_link_libraries；构建图 dm_core 不依赖 dm_features | ✅ 通过（T-947） |
| G6 | main.cpp 纯装配 | main ≤150 行，装配/适配/诊断/自检各自独立单元 | main 80 行；Bootstrap/TodoAdapter/Diagnostics/selftest 拆分 | ✅ 通过（T-947） |
| G7 | 默认日志+崩溃取证 | 双击即落盘滚动日志（2MB 上限+版本头+线程ID）；崩溃落 minidump | E26 + crash_probe.py（dump+旁注齐全） | ✅ 通过（T-948） |
| G8 | 网络无嵌套事件循环 | HttpClient 请求在 worker 线程执行，调用线程条件变量等待；LLM 图下载 QtConcurrent 后台 | integration 调用线程嵌套 QEventLoop 清零；飞书真链路查到考勤数据 | ✅ 通过（T-949） |
| G9 | 单元测试层 | QTest unit-tests 无头可跑（TodoIntent/飞书日期/设置迁移/错误解析） | unit-tests 28 PASS | ✅ 通过（T-938/T-950） |
| G10 | CI 静态门禁 | push/PR 自动跑全部 Python 静态门禁（含能力对账/意图覆盖） | .github/workflows/ci.yml | ✅ 通过（T-944/T-950） |
| G11 | 能力声明对账门禁 | 信号订阅/qrc可达/图标落点/索引收录/回写语境（B5 全文档+能力事实短语） | check-capability-sync.py（负向验证篡改落点/注入过时短语必 FAIL） | ✅ 通过（T-950/T-956） |
| G12 | 推送前门禁（API 直传路径） | git_push_history.py 真推送前跑同源 GATES，门禁不过不写远端；豁免须≥6字理由进台账 | push_gate.py（负向验证：文档失同步时推送中止；缺理由豁免 exit 2） | ✅ 通过（T-956） |
| G13 | 多AI协作规范制度化 | 共享文件串行区/新功能四问/显式契约先冻结/交叉评审制度化 | WORKFLOW §六 + 需求单模板四问节 + PROCESS-CHECKLIST 检查项 | ✅ 通过（T-957） |
| G14 | 状态一致性根治门禁 | 断言范围全量finditer/任务状态对账B5c/命令表对账/任务卡强制 | check-doc-sync[1]+check-capability-sync B5c+check-command-table+check-task-card（四道负向验证全拦截） | ✅ 通过（T-959~963/D-83） |
| G15 | 操作指引三锚点对账门禁 | 断言区/注入/组合根文件位置，指引所述vs代码签名对账 | check-guide-anchors.py（三向负向验证全拦截）+ GUIDE三处误指订正 | ✅ 通过（T-965/D-84） |
| G16 | 测试分层与提速（固定流程·强制约束） | 三档分层（A核心18恒跑/B触发13/C候选登记）+真定向（--only真跳过）+环境按日摊销（.envcheck-passed当日+环境指纹）+证据口径（指纹+必跑集⊆通过集）+稳定编号退役登记（注册表唯一事实源，连续性解除）；串行区改动自动升级全量 | assertion_registry.py + selftest.ps1 -Full/-Only + check-gate selftest/envcheck + check-doc-sync[1]注册表驱动；负向G1/G2/G4/G5/G6全红；完整E1~E90全PASS退出码0 | ✅ 通过（T-971/D-89） |
| G17 | 页面滚动规则统一（共享组件+门禁强制） | 四页可滚动容器全走共享 ScrollArea（Flickable+Column）+AppScrollBar（规范§9.5）；删聊天页 WheelHandler/定时器/自动跟随；保留发送/进页/回复结束置底+读历史不打扰；R9 门禁强制新页面走 ScrollArea；设置页卡片断绑定环 | verify_scroll_unify.py（四页可达+注入30条精确贴底+静置零漂移）+ verify_scroll_reply.py（**用户真实流程**：发送→回复完成自动置底 atBottom=True→滚到中间内容增高不被抢→切页往返正常；负向注入旧自动跟随必红）；四页截图零 WARN；E1~E90 全 PASS | ✅ 通过（T-973/D-90） |
| G18 | 插件化收敛（工具注册表+function calling+/技能菜单+文案静态化） | CapabilityBus 工具注册表为能力唯一事实源（AI function calling 与 /技能菜单共用 handler）；OpenAiLlmClient tools/tool_calls 流式累积+工具循环≤5轮；免费通道彻底删除（仅付费接口+未配置引导）；待办选项①（对话=function calling，本地解析留待办页+/提醒）；首个插件 localfiles（read_file/list_dir）；功能页"本地技能"分类自动派生；TextCatalog 全仓话术静态化；新插件核心零改动 | verify_plugin_tools.py 15项全过（注册表四工具+/菜单弹出收起+read_file边界+create_todo自然语言/缺时间反问+list_tasks直呈+未知工具拒绝+/读取文件经对话入口）；E27改写+E32/E33新增；selftest E1~E90全PASS；preflight全绿 | ✅ 通过（T-975/D-92） |
| G19 | 通用智能匹配+输入框复制粘贴规则 | 四层分离：命令识别（/前缀+aliases别名表）/参数提取（params kind：path正则/nl剩余，不整串吞）/问句路由（leftover有AI交模型/无AI附提示）/无/无AI别名命中或引导；菜单只填纯命令不填占位符；描述全精炼；R10门禁所有输入框selectByMouse | verify_smart_match.py 全过（截图场景混合输入路径提取不报错+别名/读文件命中+纯命令+菜单弹出）；R10负向/正向/豁免三态；selftest E1~E90全PASS；preflight全绿 | ✅ 通过（T-976/D-93） |
| G20 | 对话稳定性反馈严谨化 | 正常回复清旧错误（修截图误报）+工具续问前清错误+撞上限直呈已得结果+中途关闭区分网络错误且部分正文不丢；反馈文案六维度"原因+下一步"精炼 | E34（注入错误→正常回复→lastError空）；verify_stable_feedback全过（正常回复后错误条空+未知技能提示精炼）；selftest E1~E90全PASS；preflight全绿 | ✅ 通过（T-977/D-94） |
| G21 | 意图匹配架构+富chip+扩展强制门禁 | IntentResolver意图层（同义/模糊/bigram/否定询问否决/上下文/置信仲裁/候选兜底）+Ph2有AI否决+Ph3富chip原子对象+菜单卡片+Ph4本地学习表；门禁B6（synonyms/examples必填）/R11（禁纯文本填命令） | E35-E40全PASS（同义命中≥4/5+否定询问0误执行+相似异义区分+上下文承接+学习命中+纠正降权）；verify_intent_match/verify_chip_edit；B6/R11负向必红；selftest E1~E90全PASS；preflight全绿 | ✅ 通过（T-978/D-95） |
| G22 | 新增能力有门禁（扩展不走样） | T-978 / T-979 | 新技能必须声明 synonyms≥1 + examples≥1（门禁 **B6**，check-capability-sync）；`/命令` 必须走 CommandChip（门禁 **R11**，check-ui-spec）；示例从 examples 派生同源；新插件核心零改动（任务卡白名单）。文档四规则门禁 check-doc-rules（D-96） | B6/R11 **负向验证**：缺声明→红、纯文本填命令→红、chip 状态→放行；check-doc-rules 四规则全过 | ✅ 通过（T-978/T-979） |
| G23 | 文档更新四规则门禁 | T-979 | `tools/dev/check-doc-rules.py`：R1 流程图与定义一致 + 流程变更联动；R2 用户面三文档只含结果性描述 + 新功能必有功能条目；R3 任务卡「同步检查」四项逐项（无需更新须带原因）；R4 todo 条目含问题与下一步。挂 pre-commit + preflight | 首跑即命中真实违规（12+ 处历史内容、任务卡缺同步检查），修正后全过；负向：注入历史词/缺项必红 | ✅ 通过（T-979/D-96） |
| G24 | 能力工具化门禁（新增功能必须注册） | T-980 | 门禁 **B7（G-TOOL）**：`CAPABILITY_TOOL_MAP` 能力→工具清单对账——新增 `features/<模块>/` 未登记即红；面向用户的能力缺 `registerTool` 即红；豁免须在 `EXEMPT_REASON` 写理由（manual 只供 QML 手册、conversation 是宿主）。判据来源：飞书事故证明「能力存在≠模型能用，没注册=对用户不存在」 | **负向验证**：新增未登记模块→红、能力缺工具→红、真实仓库 13 工具→放行；`--selftest` **E41** | ✅ 通过（T-980/D-97） |
| G25 | 结果流向门禁（取数交AI/动作直呈） | T-981 | 门禁 **B8（G-FLOW）**：取数类必须 directResult=false（原始数据交 AI 加工，不吐给用户）；动作回执类必须 true（做没做成直呈防编造）；**新工具必须在 FETCH_TOOLS/ACTION_TOOLS 之一表态**；禁 tool 消息整体序列化 {ok,result} 信封回传模型。系统提示同步禁贴原始数据/JSON | **负向 5/5**：取数设直呈→红、动作未直呈→红、新工具未表态→红、信封回传→红、真实仓库→放行；`--selftest` **E44**；实测读文件无 JSON 壳、查考勤给分析结论而非原始表 | ✅ 通过（T-981/D-98） |
| G26 | 设置页紧凑布局+共享确认弹窗（D-99） | T-982 | 设置页改响应式小卡片栅格（每功能一卡：开通飞书/AI 模型/任务通知/开机自启；可用宽≥760 两列、<760 单列；卡片最大宽 520、内容上限 1056 居中；输入框只占卡片剩余宽、按钮按文字常规宽度）；三卡统一「左标签 84 + 右输入框、失焦自动保存」；删「保存凭证」按钮改失焦自动存；新增共享 `ConfirmDialog.qml` 替换待办删除/聊天清空两处弹窗（危险确认保持品牌橙，Esc=取消，取消后可再次弹出）；`ToggleSwitch` 自带 implicitWidth 修右侧裁切；新 QML 三处注册 | check-ui-spec 20 QML 全过 + check-deps 通过 + `T-286-shell-settings.png` 两列紧凑/开关完整 + `T-982-todo-confirm.png` 与 `T-982-chat-confirm.png` 弹窗样式一致 + 缩窄 820 自动退单列 + selftest E1~E90 全 PASS + preflight 全绿 | ✅ 通过（T-982/D-99） |
| G27 | 网络出口闸门门禁 | T-984 / T-992 | 门禁 **B10（G-NET）**：features/ 下凡用 HttpClient 的模块必须经 WebPolicy（evaluateWebUrl），否则协议/开关/私有IP防护被绕过；豁免须行内 `capability-allow B10: ≥6字理由`。D-109 起去白名单/限额，保留全网开关（关→仅已配令牌host，开→任意公网）+http/https 协议校验+私有网段 IP 拒绝（防 SSRF） | **负向验证**：造一个含 HttpClient 无闸门的假模块→红；真实仓库→放行 | ✅ 通过（T-984/D-101，T-992/D-109） |
| G28 | 站点无关+令牌读写分离 | T-985 | 全工程零具体站点名（用户明令）；站点 API 适配改用户配置 URL 模板（占位符映射，代码零站点知识）；令牌分只读/只写（凭据键 .access 后缀，抓取只用 read，旧键自动迁移）；设置页读写选择（模板只在规则目录「站点模板规则.md」里配） | 门禁 **B11** 全仓扫描零残留（负向：造含站点名文件→红）；`--selftest` **E50**；用户站点经通用模板真读到页面 | ✅ 通过（T-985/D-102） |
| G29 | 隐私信息零入库门禁 | T-991 | 门禁 **B12（G-SECRET）**：全仓文本扫凭据形态串（已知令牌前缀+长随机串 / 敏感键赋值≥16位字母数字 / Bearer·Basic后≥20位串），代码/测试/文档/脚本零残留；豁免须行内 `secret-allow B12: ≥6字理由`（测试假凭证/演练占位符）。令牌/密钥只经 ICredentialStore（R7），能力上下文只注入元数据不含令牌值 | **负向验证**：`--self-check` 注入假令牌前缀串/赋值型假密钥→必红，占位符→不误报；真实仓库→放行；E55 断言上下文不含令牌值 | ✅ 通过（T-991/D-108） |
| G30 | 能力路由规则+门禁 | T-991 / T-992 | 路由唯一事实源 `docs/dev/CAPABILITY-ROUTING.md`：用户自配能力优先（规则文件→令牌站点检索→网页→飞书→本地文件→模型知识兜底）；门禁 **B13（G-ROUTE）** 守①路由表覆盖全部注册工具（新增不补表即拒）②提示词含优先级句+「不得声称」③上下文四源注入（令牌站点/规则目录/飞书/保存目录） | B13 全过（13 工具覆盖）；`--selftest` **E55**；漏登工具/缺提示词关键句/缺上下文源→红（判据可失败） | ✅ 通过（T-991/D-108，T-992/D-109） |
| G27 | 功能页分类规则统一 + 新增自动归入门禁（D-100） | T-983 | 功能页按「用户要做什么」固定四类（待办提醒 / 本地文件 / 飞书办公 / 任务进度，顺序固定），不展示「对话 AI」（详见归档 [G27](../archive/delivery/G27.md)） | 门禁 B9 通过（8 工具→4 类）+ B3 通过；`--selftest` **E45**（四类固定 / 各工具归位 / 无不可用条目 / open-features 同口径）；`T-286-shell-features.png` 四分类无对话 AI；selftest E1~E90 全 PASS；preflight 全绿 | ✅ 通过（T-983/D-100） |

### H. 性能（红线）

| ID | 指标 | 交付标准 | 验证方法 | 状态 |
|----|------|----------|----------|------|
| H1 | 内存占用 | 空闲态 ≤ 300 MB | `tools/test/e2e_test.py` H1：GetProcessMemoryInfo 采样 5s | ✅ 通过（e2e-report.json H1 PASS） |
| H2 | CPU 占用 | 空闲态 ≤ 5% | `tools/test/e2e_test.py` H2：GetProcessTimes 差分 5s | ✅ 通过（e2e-report.json H2 PASS） |
| H3 | 启动时间 | 冷启动 ≤ 3 秒 | `tools/test/e2e_test.py` H3：进程创建 → 首个管道 status 响应 | ✅ 通过（e2e-report.json H3 PASS，2.09s） |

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
| I7 | 通知出口 | T-105 / T-934 | 通知统一走 `CapabilityBus::notify()` → `notificationPosted` → 外壳订阅 → `AppShell::notify()` 抑制规则（开关关 → 返回 false 不出声图）。`INotificationSink` 接口与 sink 死参数已删（T-934，通知不再需要第二条注入路径） | `--selftest` **E15**（开关两态走总线）+ **E25**（完成待办触发真链路） | ✅ 通过（T-934 接通，E15+E25） |
| I6 | 凭据存储 | T-103 | WindowsCredentialStore：token 落操作系统凭据管理器（加密、随用户账户），不落明文文件 | `tools/test/e2e_test.py` **I4**：Python 写入 → 进程读回 + `state.json` 无 token（🤖 需沙箱外执行）；C++ 侧由 `feishu-cred-selftest` 命令验往返 | ✅ 通过（编译 + 代码审查）；🤖 E2E I4 |
| I8 | 待办提醒 | T-204 / T-934 | `features/todo/TodoExtension`（IFeature 扩展，构造注入 bus + IScheduler；sink 死参数已删）；到点弹自绘气泡（T-281 起唯一到点出口）；**完成时经总线发任务完成系统通知**（T-934）；删除后不提醒；未到期项跨进程持久到 `<保存根>/todos.json`（默认 %LOCALAPPDATA%/DeskMate，D-111 收口） | `--selftest` **E10~E14** + **E18~E20** + **E25**（完成触发通知）；E2E I5 需沙箱外执行 | ✅ 通过（E10~E14 + E18~E20 + E25） |
| I11 | 待办解析层：词表驱动 + 不确定就问（T-276，D-56） | T-276 | features/todo/TodoIntent（纯函数，不依赖 QObject/AI）：动作词表 + 时间词表 → 抽…（详见归档 [I11](../archive/delivery/I11.md)） | 待办解析层单测：① 纯函数五类各一条（Ready/NeedTime/NeedTitle/Ambiguous/Ignore），校验 title 与 dueAt 的**具体值**；② 真实链路经 `todo-say` → `invokeTodoBridgeForTest` → 对话里**同一份** `m_todoBridge`，验「缺时间→反问且数量不变」「补时间→真的 +1」。**真机** `verify_todo_chain.py` 4/4（反问不建 / 补时间建成 / 一句两槽直接建 / 闲聊不触发）。**负向 2 组**：缺时间默认明天九点、去掉动作词闸门，均须 FAIL | ✅ 通过（真机 4/4；解析层无独立断言编号） |
| I10 | 意图匹配的精准度（T-275，D-56） | T-275 | 两处根因：① `isFeishuStatusQuery` 判据写成 `if (!mentionsFeishu && !mentionsConnect) return false;`，用 `&&` 等于「提到一个就放行」，而状态词表里又有「连接」，一词自相命中即放行；② 关键词表把 `任务`／`安排` 当飞书专用词。**修法**：改为「必须提到飞书」单条件；删除通用词，并立下准入标准——**脱离飞书语境也极常用的词不得单独作触发条件** | 真机脚本 `verify_feishu_chat_reply.py`：`连接`/`连接好了吗`/`我要连接一下网络` 不触发，`我今天的任务好多`/`这个安排挺好` 返回空意图；正例 4 条（含「飞书」）仍须命中。**负向 2 组**：判据改回 `&&`、把「任务」加回词表，均须 FAIL | ✅ 通过（真机 6/6） |
| I9 | 飞书连接与通用查询（T-232/233/234，D-32 → D-33） | T-232 / T-233 / T-234 | 能连上飞书并在对话里问飞书的事（详见归档 [I9](../archive/delivery/I9.md)） | **真机脚本** `verify_conn_state.py`（状态跨重启 8/8）+ `verify_feishu_chat_reply.py`（如实作答 6/6）+ 经命令通道驱动真实程序：授权链接生成、回调端口可连、state 校验、换 token 全链（假 code 返回「授权码已失效」）。状态机与能力表另由假后端注入 + 代码审查保证 | ✅ 通过（真机链路）；🤖 **完整授权闭环需用户先登记回调地址** |

### I-3. 连接状态与超时修复（D-37 / T-243）

| ID | 功能 | 对应任务 | 交付标准 | 验证方法 | 状态 |
|----|------|----------|----------|----------|------|
| I-16 | 模型超时不再误报 | T-243 | 根因不是网络慢，是**计时器没归位**：`m_connectTimer`(10s) 与 `m_idleTimer`(30s) 在 `chat()` 里同时启动，`onReadyRead()` 只刷 idleTimer **从不停止 connectTimer** → 慢首包被「连接超时」误杀。**修**：① 首包一到立即 `connectTimer->stop()`；② 超时改三段语义——连接 15s / 首字 90s（推理型模型思考 20~60s 是常态）/ 流中途 30s；③ 失败文案区分「模型迟迟没开始回答」与「回答中途停住」 | 真实对话连续提问均正常返回；`verify_conn_state.py` 的自检请求在 100s 内正常结束 | ✅ 通过（真机 8/8） |
| I-17 | 飞书连接状态跨重启保持 | T-243 | `FeishuConnector::m_state` 只活在内存，每次启动都是 `Disconnected`；而设置页显示「已连接」读的是另一套（token / authorizedUser）→ 两套状态各说各话。**修**：启动时若本地有 token，`restoreSessionOnStartup()` **静默**探一次恢复状态（**静默 = 失败不留红字**，没网或被撤销就是「未连接」）。另显示「上次连接成功：X 前」（`feishu-session.json`）与「此刻状态」分开——只有此刻状态时，用户分不清「从来没配好」和「临时断网」 | `verify_conn_state.py` 8/8：杀进程重启后飞书状态两次一致；`feishu-check` 返回可读结论 | ✅ 通过（8/8 真机） |
| I-18 | 问"飞书连上了吗"必须如实作答 | T-243 | 用户实测：设置页显示已连接，对话问「飞书连接成功了吗」却回「我本身不支持接入飞书」。**根因**：这类问法不含「考勤/待办/日历」任何关键词 → `matchFeishuIntent` 为空 → bridge 不触发 → 问题被当普通聊天原文丢给模型，**那句话是模型编的，不是程序写的**。**修**：新增 `isFeishuStatusQuery()` 独立判定（**不塞进能力表**——能力表描述「能查什么数据」，要 scopes 要 API；「你连上了吗」没有数据可查），命中则由 `describeStatus()` 如实作答并给下一步 | `verify_feishu_chat_reply.py` 6/6：用用户实际打过的三句话真实发送，断言回复里**不得出现**「不支持接入飞书/没有接入飞书/打开飞书 App」等编造，且必须落到真实状态 | ✅ 通过（6/6 真机） |
| I-19 | 设置页直观显示模型连通性 | T-243 | `checkModelConnection()` 发一次**最小真实请求**（「在吗」，限定只回一个字）——**配置齐 ≠ 能用**，密钥过期/地址写错/模型名不存在/额度用尽只有真请求才知道。结果显示「上次连接成功：刚刚 / 3 小时前」并持久化到 `<保存根>/conn-state.json`（D-111 收口）。自检请求单独标记：不进对话历史、不触发情绪。另判一条——**接口通了但一个字都没回不算成功**（多半被限流或拒答） | `verify_conn_state.py`：自检记录成功时间、成功时无残留失败原因、**结论跨重启保留** | ✅ 通过（8/8 真机） |
| I-20 | 飞书考勤查询参数与 token 落盘 | T-248 | 两个问题一起修（详见归档 [I-20](../archive/delivery/I-20.md)） | `verify_cred_chunking.py` 11/11：2560 可写 / 2561 报 1783 / 4000 与 8000 字节分片读写一致 / 覆盖写不残留 / 删除干净。`feishu-cred-selftest` 命令直调真实 C++ 凭据层：3165 与 9884 字节均 `writeOk/roundTrip=True`（旧代码这两个尺寸必然 1783） | ✅ 通过（11/11 + 字段往返 + 负向验证） |
| I-21 | 配过就自动连（AI + 飞书，含重启） | T-249 | 用户要求「上一次配置了就自动连上，飞书也别每次都要授权」（详见归档 [I-21](../archive/delivery/I-21.md)） | verify_startup_guard.py 5/5（自定义通道会查 / 免费通道不查，含负向）+ verify_au…（详见归档 [I-21](../archive/delivery/I-21.md)） | ✅ 通过（11/11 + 5/5 + 10/10 + 8/8 真机 + 重启复验） |

### I-2. 界面收敛与图片输入（D-36 / T-236~T-241）

| ID | 功能 | 对应任务 | 交付标准 | 验证方法 | 状态 |
|----|------|----------|----------|----------|------|
| I-10 | 宠物尺寸固定为单一小尺寸 | T-236 | 三档（small/medium/large）全删，`Main.qml` 固定 `petSize=110`，`PetView.sizeScale` 恒 1.0。`PetModel::setSize()` **强制落回 small 而非空实现**——旧配置存着 medium/large，空实现会让旧值继续生效。`PetEngine::cyclePetSize()` 与 `kSizeCycle[]` 整块删除 | `--selftest` **E11** 三重断言：控件不存在（`findChild("sizeRepeater")==nullptr`）+ 值固定（`sizeId()=="small"`）+ API 已移除（`indexOfMethod("cyclePetSize()")<0`）；STEP3 设 large 后读回仍须为 small | ✅ 通过（E11 + STEP3） |
| I-11 | 砍掉拖入密钥导入，只留手动输入 | T-237 | 删设置页整块拖入导入（`llmDropArea`/`llmImportButton`/`llmPathField`/`llmImportStatus`）与后端 `importCustomConfig`/`importError`/`customDirty`/`m_pendingApiKey`/`importResult` 整套；命令通道 `conv-import` → `conv-set-api`。理由：D-34 已让三字段可编辑 + 自动落盘，拖入成了第二套入口——同一件事两个入口必然有一个先坏 | `--selftest` E15/E16（通道切换语义不变）；**真机**：`conv-set-api` 设置后 `conv-status` 回读一致；`verify_persist.py` 跨重启读回 | ✅ 通过 |
| I-12 | 宠物窗口不得超出屏幕范围（**用户第二次报同一问题**） | T-238 | 根因不是算法写错，是同一件事有两份实现：PetEngine::clampToScreen（kMinVisiblePx=8…（详见归档 [I-12](../archive/delivery/I-12.md)） | `--selftest` **E10**：正向跟手 + 反向 + 抗窗口漂移 + 持久化 + **整窗在屏内** + **负向越界恢复**（强摆到屏外再 clamp 必须拉回）。**注意**：原 E10 断言把缺陷当了正确行为（只校验左上角留 80px），所以超屏一路绿灯 | ✅ 通过（E10 含负向用例） |
| I-13 | 对话支持图片（用户发图 + 模型看图） | T-239 | 三层贯通：ChatMessage.imagePaths → OpenAiLlmClient 构造多模态 content …（详见归档 [I-13](../archive/delivery/I-13.md)） | `verify_images.py`（真机）5 项：通道能力判定 / 免费通道带图被拒 / 超大图报大小（实测 11MB）/ 不存在图片明确拒绝 / `images` 字段传给 QML。`--selftest` E14 + E18 确保面板未因新增模块整体加载失败 | ✅ 通过（5 项真机 + E14/E18） |
| I-14 | 校验前置：门禁 52s → 6.6s | T-240 | 实测三项慢检查合计 46s（`check-selftest-restore` 33.9s + `check-no-console` 6.3s + `check-single-instance` 5.6s），而这三项**在 `selftest.ps1` 完整模式里已跑过**，门禁再跑是纯重复。改为：自测通过写 `build-ninja/.selftest-passed`（时间戳 + HEAD + 三项结论），门禁读标记并用 `stamp-age.py` 校验时效；**标记过期或 HEAD 不匹配强制重跑** | 实测门禁 52s → **6.6s（-87%）**；`stamp-age.py` 时效判定（过期强制重跑）；HEAD 变更后重跑验证 | ✅ 通过 |
| I-15 | 工作区冗余体检与清理 | T-241 | 183M → 85M（-54%）。**156M 是构建产物**（`build-debug`/`installer-staging`/`CMakeFiles`，可再生）已清，`bin/DeskMate.exe` 按用户选择保留。<br>**但"变慢"的真因不是仓库体积，是会话语境 18MB**——每轮请求全量带上。按用户"教我怎么做，我自己决定"，只给方法（`docs/todo/待您处理.md` 第五节），**不擅自删个人会话数据** | `du -sh` 前后对比；清理清单逐项核对可再生成性 | ✅ 完成 |



### J. 大模型接入与界面（⚠ 本节整体重写，原条目描述的对象多已不存在）

> ⚠ **本节曾是全文件错误最集中处（T-292 校正）**。三类问题叠加：
>
> ① **断言编号全部错位**。原 J1 写 `E13`、J2a 写 `E15`、J3/J8 写 `E14`、
>    J6/J12 写 `E16`、J11 写 `E18`、J14 写 `E2x`——现在的 `E13` 是"完成后从列表移除"、
>    `E15` 是"任务通知开关开启时不被抑制"、`E14` 是"删除待办从列表移除"、
>    `E16` 是"无提醒时收起是空操作"、`E18` 是"到点待办弹出提醒"，
>    **与被描述的功能毫无关系**；`E2x` 干脆不存在（T-292 校正时断言只到 E20；现已扩到 E27，见 TESTING 断言表）。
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
| J1 | 大模型接入（OpenAI 兼容流式） | T-205 | `integration/OpenAiLlmClient`：`POST {baseUrl}/chat/completions`（`stream:true`），SSE 增量经 `deltaReceived` 逐段报出、结束发 `finished`；可取消；错误转用户可读中文（401 密钥无效 / 429 额度用尽 / 404 地址错误 / 超时 / 5xx） | **E5 是「托盘往返」，与本项无关**（原标注 E13 已是「完成后从列表移除」）。真实证据：`verify_persist.py` 跨重启读回配置；流式与错误分类为代码审查（`OpenAiLlmClient.cpp` 的 `onReadyRead` / `describeHttpError`） | ✅ 实现存在（编译 + 代码审查 + verify_persist） |
| J2 | 接口配置可随时更改 | T-205 / T-210 / T-211 | 自定义接口不从安装包、不从代码预置，只由用户在**设置页**（`pages/SettingsPage.qml`）填 baseUrl / model / apiKey 三项，保存后落盘并对下一次请求生效。密钥只存 Windows 凭据管理器（`DeskMate/llm.apiKey`），不落明文。**拖放框已删除**（T-237）：`llmDropArea` 等全仓 0 命中 | 代码审查 `pages/SettingsPage.qml` 三个 `FormField` + `conv-set-api`/`conv-save` 命令；`verify_persist.py`：写入 → 重启 → 读回一致 | ✅ 通过（三字段手工填写） |
| J2a | 自定义接口需手动开启（默认免费） | T-210 | 默认始终走内置免费通道。设置页有「使用自定义接口」开关（`Switch` + `conversation.customEnabled`），**默认关闭**；未开启时下方自定义区域 `enabled: false` 并置灰。**是否使用自定义接口只由这个开关决定**：即使本地已存完整自定义配置，开关没开就仍走免费通道 | `conv-status` 返回 `customEnabled` / `usingDefault` 两字段；`conv-custom 0` 或 `conv-custom 1` 可直接翻转开关供脚本验证。**负向**：判据改成「配置完整就用自定义」→ `customEnabled=false` 时 `usingDefault` 仍须为 true | ✅ 通过（命令通道可验；原标注 E15 是误引） |
| J3 | 对话页（嵌入式，导航第 1 页） | T-206 / T-286 / T-912 / T-913 / T-941 / **T-967** | ui/qml/pages/ChatPage.qml：信息行 + 消息列表 + 输入框 + 发送/停止 + 粘贴发图（T-…（详见归档 [J3](../archive/delivery/J3.md)） | 代码审查 `pages/ChatPage.qml`；`--selftest` **E7**（默认页 = chat）+ **E8**（切页生效）+ **E28~E31**（粘贴判据/复制接口/彻底清空）；滚动位置与置底按钮为 🤖 `python tools/test/verify_chat_scroll.py`（注入 15 条后截图核对，沙箱内可跑）；发图能力见 I-13 | ✅ 主路径 + 发图可用（T-941）；**清空与一键置底已迁入（T-967）** |
| J4 | 情绪联动 | T-206 | ~~回复完成后按内容极性触发宠物动画（Happy / Confused）~~ | 全仓 `celebrate` 0 命中；宠物动画体系已随 `PetModel` 删除。**本项已不存在** | ❌ **已随宠物删除** |
| J5 | 对话历史持久化 | T-206 | 历史保留上限 **500** 条（`kMaxMessages=500`，FIFO 截旧），存 `<保存根>/conversations/`（激活会话正文 `sessions/<id>.json` + 元数据 `index.json`，D-111/D-118 收口；`QSaveFile` 原子写），重启后对话页恢复历史 | 代码审查 `ConversationExtension`；`verify_persist.py` 跨重启读回 | ✅ 通过（代码审查 + verify_persist） |
| J6 | 备用通道 | T-206 / T-212 | ~~备用通道默认关闭；额度用尽时不自动切换到计费接口；开启后额度用尽自动切到备用通道重发~~ | 全仓 `fallbackSwitch` **0 命中**，`fallbackEnabled` / `fallbackActive` / `canUseFallback()` 均已删除（仅 `ChatPanel.qml:718` 留一句注释说明属性被删）。**本项已不存在** | ❌ **已删除**（D-34） |
| J7 | 内置免费通道（开箱即用） | T-209 / T-210 / T-211 | 安装包与代码只自带内置免费通道（Pollinations，无需密钥），装好即可直接聊天，这也是默认通道。设置页如实告知当前通道，并可一键"恢复内置免费通道"。**权衡（已在界面告知）**：内置通道是第三方公共服务，对话内容会发送到外部服务器，不保证稳定性和速度 | 零配置启动 → `conv-status` 返回 `usingDefault=true`；`conv-send <文本>` → 收到回复。⚠ 原文此处写"把配置文件拖进虚线框"已不成立，见 J2 | ✅ 通过（命令通道实测） |
| J8 | 托盘菜单与窗口控件 | T-213 / T-214 | 主窗**保留系统标题栏**（`AppShell.cpp:67`：`FramelessWindowHint=false`），最小化/关闭/拖动都由 Windows 原生处理。托盘右键菜单（`AppShell::showTrayMenu()`）三项：**打开 DeskMate / 隐藏到托盘 / 退出**。<br>⚠ 「对话窗口三个常驻按钮」随旧 ChatPanel.qml 删除（T-935），主窗走原生标题栏 | 代码审查 `AppShell::showTrayMenu()` 的 `AppendMenuW` 三行；`--selftest` **E5**（收进托盘再唤回）+ **E2**（托盘已创建）。**E14 是「删除待办」，与本项无关** | ✅ 通过（托盘菜单 + E2/E5） |
| J9 | 单实例（重复启动不产生第二个窗口） | T-220 | 已有实例在跑时，再次启动**不会出现第二个主窗**：新进程发激活消息给旧实例后自行退出（退出码 0），旧实例窗口被提到前面 | `python tools/dev/check-single-instance.py`：起两个实例 → 第二个 8s 内自行退出、首实例存活、可见窗口数不变。负向验证：`tryLock()` 改回「先 `removeServer` 再 `listen`」→ 8s 仍未退出，精确 FAIL | ✅ 通过（正负向双验） |
| J10 | 测试分级（按改动选择验证范围） | T-221 | 按改动选验证范围：`selftest.ps1 -Quick` 只跑行为断言（约 5s）；完整模式覆盖 **E1~E90** + 两项环境检查（无控制台/单实例；原第三项兜底还原已随 T-288 删除）；`plan-tests.py` 按 git 改动推导；`-Quick -Only E9,E11` 只跑指定编号。**`-SkipHeavy` 已删除** | `selftest.ps1 -Quick` 通过；完整模式全绿；`plan-tests.py` 输出与改动相符 | ✅ 通过 |
| J11 | 窗口拖动 | T-222 | ⚠ **本项已不成立**：主窗保留系统标题栏，拖动由 Windows 原生完成。`platform/WindowDragHelper` 仍存在但 **`windowDrag` 从未注册到 QML 上下文**（无 `setContextProperty`），是**死代码**；原引用它的三个旧窗口已删（T-935） | 代码审查：`grep -rn '"windowDrag"' --include=*.cpp` → **0 命中**；`AppShell.cpp:67` 的 `FramelessWindowHint=false`。**E18 现为「到点待办弹出提醒」，与本项无关** | ❌ **不再适用**（原生标题栏） |
| J12 | 免费通道下备用通道开关禁用 | T-223 | ~~免费通道下「启用备用通道」开关禁用且无法强开~~ | 备用通道整体已删（见 J6），本项随之不存在。全仓 `fallbackAvailable` 0 命中 | ❌ **已删除** |
| J13 | 皮肤/尺寸切换按需测试 | T-224 | ~~`--skip-heavy` 跳过 E11 的皮肤/尺寸切换段~~ | 皮肤与尺寸已随 `PetModel` 删除；`selftest.ps1` 的 `-SkipHeavy` 参数**已移除**（头部注释写明"留着一个只能跳过不存在的东西的开关，比没有更容易误导"）。`sizeRepeater` / `cyclePetSize` 全仓 0 命中 | ❌ **已删除** |
| J14 | 功能页（导航第 3 页） | T-277 / T-286 / T-923 / T-983 | ui/qml/pages/FeaturesPage.qml（256 行）：左侧分类 + 右侧条目，数据来自 featur…（详见归档 [J14](../archive/delivery/J14.md)） | 代码审查 `features/manual/FeatureManual.cpp`（五类 id 与派生逻辑）；`--selftest` **E6** + **E8**（导航/切页）+ **E45**（五类固定 / 各工具按 category 归位 / 无不可用条目 / open-features 同口径）；门禁 **B9**（G-CAT，每个工具必须声明合法分类）；功能页截图核对；配置入口见 D5 | ✅ 通过（功能页分类规则 + 飞书配置入口已可达） |
| J15 | 听得懂相似说法（意图匹配） | T-978 | `core/IntentResolver`：normalize（全角/空白归一）+ 同义词表 + 模糊命令（编辑距离≤2）+ 字符 bigram 相似度（离线零依赖）。「读一下/打开/看看/瞧一眼/查看」均命中 read_file | `--selftest` **E35**（同义表述 ≥4/5 命中且置信≥0.8）；`tools/test/intent_corpus.json` 正例集；`verify_intent_match.py` | ✅ 通过（T-978/D-95） |
| J16 | 接上下文（指代承接） | T-978 | ContextStore 记上轮工具与参数，TTL 5 分钟；「再/又/重新」复用参数，「换/另一个」复用工具待补参数；仅当前句无新意图时承接 | `--selftest` **E38**（remember 后「再读一遍」→ source=context）；多轮语料 | ✅ 通过（T-978/D-95） |
| J17 | 越用越准（本地学习表） | T-978 | learn 正映射（weight+1 封顶 3）/ correct 负样本降权（≤-2 移除），落盘用户目录 `deskmate-intent-learn.json`，**只存本地不上传**；exportLearned 可导出供并入 synonyms | `--selftest` **E39**（learn 后 source=learned）+ **E40**（correct 后不再命中） | ✅ 通过（T-978/D-95） |
| J18 | 不确定给候选（兜底不瞎执行） | T-978 | Arbiter 置信仲裁：≥0.8 执行 / 0.5-0.8 候选 / <0.5 澄清；否定/询问（不想/别/是什么/怎么用）有**否决权**，降级澄清不执行；候选 top1-3 带真实示例 | `--selftest` **E36**（否定询问 0 误执行）+ **E37**（相似异义区分）；`verify_intent_match.py` 有 AI 否定句实测模型只问答不调工具 | ✅ 通过（T-978/D-95） |
| J19 | 读取本地文件（无需 AI） | T-975 / **T-1000** / **T-1035** | `features/localfiles`：read_file 读文本（单次 256KB 软上限，支持 `offset/limit` 分段续读、单次最大 1MB，带偏移/剩余提示），NUL 判二进制拒绝，绝对路径校验；不存在/相对路径/二进制如实报错不编造。**T-1035 起 docx/xlsx/pptx/pdf 真抽取正文**（`integration/DocumentText`：Word 段落/制表、Excel 按工作表行列、PPT 按页、PDF 文本层与 ToUnicode；按**字符**分段续读带前后提示与截断说明）；旧版 `.doc/.xls/.ppt` 提示另存新格式、加密文档（PDF `/Encrypt`/OLE 容器）、扫描件无文字层（不支持 OCR）、损坏/非 ZIP/非 `%PDF` 均如实报中文原因 | `--selftest` **E33**（三种边界均 ok=false）+ **E71**（分段读取/续读提示/四类损坏文档按实际错误拒绝/既有错误语义不破）+ **E84**（docx/xlsx/pptx/pdf 真读正文、按字符分段与越界、旧版/加密/扫描件/损坏如实报）；单测 `docExtract*` 等 7 槽；`verify_plugin_tools.py` 15 项 | ✅ 通过（T-975/D-92；T-1000/D-119 分段；T-1035/D-140 正文抽取） |
| J20 | 列出目录（无需 AI） | T-975 | list_dir 列目录下文件与子目录（≤200 条），绝对路径校验，不存在如实报错 | `verify_plugin_tools.py`；`tool-list` 四工具就位（**E32**） | ✅ 通过（T-975/D-92） |
| J21 | 设提醒（自然语言建待办） | T-975 | create_todo：`/设提醒` 走 parseTodoIntent（与待办页同一解析器）；AI 路径由模型提槽，缺时间必须追问不假设 | `--selftest` **E32**（自然语言建成 + 缺时间反问不猜） | ✅ 通过（T-975/D-92） |
| J22 | 查任务（程序直呈不经模型） | T-975 | list_tasks：directResult=true 直呈真实任务与进度，不经模型转述（防编造，D-80） | `--selftest` **E27**（经注册表执行返回真实状态） | ✅ 通过（T-975/D-92） |
| J23 | /命令是独立标签（富 chip） | T-978 | `ui/qml/CommandChip.qml` 原子对象：accentSoft 底 / accent 字 / ✕ 整体删 / Backspace 参数空时整体删 / 缺参 warning 描边 / 与首行同线；菜单结构化卡片（命令 + 分类标签 + 说明 + 真实示例，示例从 ToolSpec.examples 派生） | `verify_chip_edit.py`（chip 插入 / 可见 / 命令词不在纯文本里 / 参数区可输入）；截图 `T-978-chip.png`、`T-978-menu.png` 逐张核对；门禁 **R11** 禁纯文本填命令 | ✅ 通过（T-978/D-95） |
| J24 | 飞书数据直查（授权即用） | T-980；**T-1035** | `query_feishu` 注册为工具：飞书已授权能力（考勤/待办/日历等表内能力）经注册表供 AI function calling 与 `/查飞书` 共用同一 handler；`directResult=false` 取数交 AI 加工（D-98）；未授权返回设置页引导。**根治**：此前飞书只走关键词桥不在注册表，模型看到的工具清单没有它，故如实回答「我没有考勤工具」；**T-1035/D-140** 能力表补 `docsearch`（飞书云文档/知识库正文搜索，见 G61） | `--selftest` **E41**（13 工具全注册含 query_feishu）+ **E43**（未授权给引导/已授权返真实数据）；`verify_feishu_tools.py`；`tool-list` 实测 13 条 + **E85**（docsearch 能力/意图/请求体/格式化/反问/权限指引） | ✅ 通过（T-980/D-97） |
| J25 | 待办全操作可对话调用 | T-980 | 补齐 `list_todos`/`complete_todo`/`remove_todo` 三工具（此前只有 create_todo）：查待办、标记完成、删除均可经对话或 `/命令` 调用，同一 handler 一份事实源 | `--selftest` **E41**；`tool-list` 实测含三条；E10-E14 待办真链路仍全过 | ✅ 通过（T-980/D-97） |
| J26 | 缺失区间如实说明（不静默少算） | T-980 | `clampAttendanceRange` 纯函数把考勤区间钳进接口可查窗口 [2019-07-01, 昨天]，note 写清「实际查了哪段/哪段取不到/请当缺失区间不要当 0 工时」，**成功路径也随数据交给模型**。根治查「本月」撞 1220001 整单被拒 | `--selftest` **E42**（固定 today=2026-12-21，本月→钳到 12-20 且 note 含缺失日与「不含」；合法区间不动且 note 空） | ✅ 通过（T-980/D-97） |
| J27 | 直接说需求即可（技能菜单非必需） | T-981 | 技能菜单只是**可选浏览入口**：纯自然语言即可触发全部能力（有 AI 走 function calling，无 AI 走 IntentResolver 同义匹配）。输入框占位与菜单顶部文案已说清「直接说需求就行，输入 / 可浏览，非必需」 | 实测三条纯自然语言全过：「我有哪些待办」→列出、「看看 <路径>」→读到内容、「查一下我这个月的打卡」→真拉到 12 月打卡；`--selftest` E35-E40 意图层 | ✅ 通过（T-981/D-98） |
| J28 | 直读网页（给链接就抓正文） | T-984 | `fetch_url` 工具：用户给 URL 直接 GET 抓正文交 AI 分析，**零搜索 API 成本**（用户拍板不接搜索服务）。HtmlToText 剥脚本样式+实体解码+12000 字符截断（截断告知模型）；证据头带来源 URL+抓取时间+标题；登录墙/SPA 空壳/3xx/断网如实报不编造，失败降级本地知识 | `--selftest` **E47/E48**；`verify_web_read.py` 真抓 https 站点拿到正文；**用户 站点令牌实测读到 Software Team 页面真实内容** | ✅ 通过（T-984/D-101） |
| J29 | 全网开关决定查询范围（去白名单/限额） | T-984 / T-987 / T-992 | **保留全网开关（默认关）**，去白名单/每日限额/白名单卡片（D-109 用户拍板「要全网开关只是不要白名单」）：开关关→仅已配令牌host放行（在配置的地方查），开关开→任意公网放行；WebPolicy 留 openNet+hostConfigured+协议校验+私有网段 IP 拒绝（防 SSRF 恒在）；Qt5.15 不跟随重定向（3xx 如实报）。ChatPage netBtn 保留 | `--selftest` **E46/E48**（开关开/关判据+协议+私有IP）；`verify_web_read.py` 开关开公网放行/开关关未配拒绝/私有IP拒绝 | ✅ 通过（T-992/D-109） |
| J30 | 站点令牌（GitLab/GitHub/内网知识库） | T-984 | 按域名配令牌（bearer/token/private-token/basic/cookie/自定义头），**只存 Windows 凭据管理器**（键 web.token.<host>，R7 不落明文）；设置页卡片可增删；站点 API 模式：PAT 只对 REST API 生效，配令牌的 配置了 API 模板的域自动走 REST 取正文（HTML 页面仍跳登录墙，实测） | 用户提供的 站点个人令牌 实测：`/display/SOF/Software+Team` 经 REST 读到真实正文（Team Members 等）；令牌失效时如实报「令牌可能失效或权限不足」 | ✅ 通过（T-984/D-101） |
| J31 | 写入本地文件 | T-986；T-1032 / D-137 | `write_file` 工具：把文本写入本地文件，相对文件名落到固定用户文件目录（保存根/用户文件）并按类别分文件夹，带子目录的相对路径落到该目录下对应子目录（目录不存在自动创建）；绝对路径原样用；QSaveFile 原子写；..逃逸/空内容/超256KB拒绝，同名覆盖告知。动作回执类直呈防编造 | `--selftest` **E53**（相对名落固定用户文件目录自动创建+读回一致/..逃逸拒绝/空内容拒绝）；`verify_rules_files.py` 真落盘读回 | ✅ 通过（T-986/D-103，T-1032/D-137） |
| J32 | 按文件名匹配外部规则 | T-986 | `match_rule` 工具：业务规则（工时口径等）不硬编码，从规则目录加载。只按目录列表+文件名匹配（归一+完全一致>包含>关键词>bigram相似度，top3），不读内容；命中给完整路径供 read_file 读取解析。目录不存在/空/未匹配如实报+引导，绝不猜规则 | `--selftest` **E52/E54**；RuleMatch 无头单测；`verify_rules_files.py`（目录不存在/命中含路径/未匹配列文件） | ✅ 通过（T-986/D-103） |
| J33 | 业务规则外置不硬编码 | T-986 | 系统提示词加业务规则流程：涉及工时/考勤口径先 match_rule 匹配规则文件→read_file 读取解析→严格按规则执行；未匹配如实报请用户提供规则，绝不凭记忆假设口径。规则文件由用户放入规则目录（文本格式，文件名含业务关键词） | `--selftest` **E49**（提示词分界）+ E54；实测规则目录放工时规则.txt 后 match_rule 命中 | ✅ 通过（T-986/D-103） |
| J34 | 按关键词搜站点文档（通用检索） | T-991 | search_site 工具：用户为域名配只读令牌，在规则目录「站点模板规则.md」里为该域名配检索模板（{scheme}/{host}/{query}，query 自动编码）后，按关键词搜该站点，返回候选标题+链接交模型，再 fetch_url 读正文。代码零站点知识，任意 REST 站点同法适配；未配令牌如实报+引导；检索经 WebPolicy 闸门（私有 IP 拒绝，全网开关含范围）；没配检索模板走内置默认模板 | `--selftest` **E56/E57**；`verify_web_search.py` 外部真链路（缺令牌/缺query/闸门拒绝）；check-command-table 51 命令全登记 | ✅ 通过（T-991/D-108） |
| J35 | 对话知道真实已配能力 | T-991 | buildContext 每轮注入程序现算的「当前已配置的能力」清单（站点令牌域+鉴权+规则文档模板有无（读取 API 模板/自定义检索模板）、规则目录、飞书状态、保存目录），只含元数据不含令牌值；kSystemPrompt 加能力路由优先级+「不得声称没有配置」。修截图实证缺陷：已配令牌但模型声称「没有API Token/没有检索权限」 | `--selftest` **E55**（上下文含已配域/模板有无/四源、不含令牌值、提示词优先级）；门禁 **B13** 守路由表覆盖+提示词+四源注入 | ✅ 通过（T-991/D-108） |
| J36 | 全网免费搜索 | T-992 | web_search 工具接百度千帆百度搜索 API（每月 1500 次免费/按天约 50 次，POST /v2/ai_…（详见归档 [J36](../archive/delivery/J36.md)） | `--selftest` **E58**（未配Key/缺query/开关关引导/配Key+开关开经闸门/取数类B8）；`verify_web_search.py` 外部真链路；设置页 SearchServiceCard | 🤖 待沙箱外执行（需真实搜索 Key） |
| G31 | 全网开关+安全闸门 | T-992 | 去白名单/每日限额/白名单卡片（D-109 用户拍板），**保留全网开关（默认关）**：开关关→仅已配令牌host（在配置的地方查），开关开→任意公网；WebPolicy 留 openNet+hostConfigured+协议校验+私有网段 IP 拒绝（防 SSRF 恒在）；删 WebSetupCard 卡片+SettingsStore web 限制项（留 webOpenNet）；ChatPage netBtn 保留；新联网出口仍须经 WebPolicy（B10 门禁不变） | `--selftest` **E46/E48**（开关开/关+协议+私有IP判据）；门禁 **B10**；代码审查无白名单/限额残留 | ✅ 通过（T-992/D-109） |
| J37 | 查询不卡界面（工具多线程） | T-993 | 工具 handler（抓网页/站内搜/全网搜/查飞书）一律在 CapabilityBus 专属 worker 线程执行，GUI 只发起与收结果——发消息查询时界面保持流畅（可滚动/可点停止/可切页），不再冻结数十秒。onToolCalls 异步批处理、/技能/自然语言/飞书桥/tool-run 真实 socket 全异步；共享状态（配置/凭据/待办/飞书态/任务表）加锁，HttpClient 多调用方排队，Scheduler 跨线程 marshal 回 GUI；cancel 作废迟到回调。修用户截图实证「界面直接死了」 | `--selftest` **E59**（handler在worker线程+回调回GUI+阻塞期间GUI定时器仍触发）；E1~E90 全 PASS 退出码0；`verify_web_read.py` 开关开异步真抓腾讯网正文、`verify_feishu_tools.py` 已授权返真实考勤、`verify_web_search.py`/`verify_rules_files.py` 全过 | ✅ 通过（T-993/D-110） |
| G32 | 工具执行线程模型约束 | T-993 | 约束27（D-110）：工具 handler 禁止 GUI 线程同步 invokeTool 网络工具，一律 invokeToolAsync 投 worker；结果回调回 GUI；共享状态加递归锁、HttpClient 请求队列、Scheduler 跨线程 marshal。CapabilityBus 析构先 join worker 再删上下文（回调不悬空） | `--selftest` **E59** 三项分解全真；代码审查 GUI 路径无同步 invokeTool 网络工具；分层依赖/不变量门禁全绿 | ✅ 通过（T-993/D-110） |
| J38 | 数据全在自己地盘（存储收口） | T-994 | 设置/对话/待办/学习表/连接状态/日志/崩溃/贴图/QML缓存全落在您设置页配的保存路径（默认 %LOCALAPPDATA%/DeskMate），不再碰 ~/.workbuddy（撞 WorkBuddy 目录）与系统 temp/系统缓存目录；文件名去宠物旧名。旧数据首次启动**后台自动搬**新位置（不卡界面）、搬完旧路径内容清理、成功给系统提示；**改保存路径后已有内容后台自动迁新目录、迁完旧路径清理、新增内容也存新目录**（新数据不覆盖）。凭据（密钥/token）仍在 Windows 凭据管理器加密存储 | `--selftest` **E60**（路径全在保存根+去旧名+无外部目录+迁移幂等+保存根可配）+**E61**（改路径迁移+迁成功删旧+新数据不覆盖）+**E62**（迁移后台线程不卡界面+完成通知）；E1~E90 全 PASS 退出码0；`verify_web_read.py`/`verify_feishu_tools.py` 真链路全过 | ✅ 通过（T-994/D-111） |
| G33 | 存储收口+外部目录门禁 | T-994 | 约束28（D-111）：platform/DataPaths 存储根唯一事实源（固定引导文件 data-root.jso…（详见归档 [G33](../archive/delivery/G33.md)） | 门禁 **B14** 负向注入必红/豁免必绿/真实仓库绿三验；`--selftest` **E60/E61**；`check-deps.py` 分层全绿 | ✅ 通过（T-994/D-111） |
| G34 | 界面文案 key 化+门禁 | T-995 | 界面文案统一走 `translate.json`（141 条：QML 引用 113 个 key、C++ 引用 32 个 key，其中 4 个两边共用）；QML 写 `tr.id("#xxxxxx")`（Bootstrap 注入上下文属性 tr），C++ 写 `TextBridge::t("#xxxxxx")`；QML 零中文、无 `qsTr(`；门禁 T1~T5（check-text-id.py）守 QML 零中文/禁 qsTr/键可解析/JSON 结构+占位符合法/C++ 键可解析，`text-id-allow: <≥6字理由>` 可豁免；未知 key 回退 key 本身并 warn | 门禁 **T1~T5** 负向注入必红（裸中文/悬空 key/坏 JSON）+真实仓库绿；`--selftest` **E63**；E1~E90 全 PASS 退出码 0；preflight 全绿 | ✅ 通过（T-995/D-112） |
| J39 | 模型回复多格式渲染 | T-996 | 对话窗口按 Markdown 排版显示模型回复：标题、加粗/斜体/删除线、行内代码、代码块（等宽+底色）、表格（含右对齐）、有序/无序/任务列表（勾选框）、引用、分割线、自动链接；原始 HTML 一律按文字显示（不执行脚本），图片不内联显示（以占位提示呈现），链接仅 http/https 可点开、其余协议不生成可点链接；用户输入按纯文本显示；旧历史消息无格式标记照常显示。消息数据结构新增 `format`（markdown / plain，缺省按角色判定：模型回复→markdown，其余→plain；未知值回退 plain）；气泡与流式回复同一套渲染，复制与发给模型的内容仍是原文 | --selftest E64（① Markdown 纯函数全套：标题/强调/代码块转义 <script>/永不 <img…（详见归档 [J39](../archive/delivery/J39.md)） | ✅ 通过（T-996/D-113） |
| G35 | 技能菜单滚动+固定高度 | T-996 | `/` 技能菜单固定最大高度（最多显示 6 行技能，超出部分在菜单内滚动，可用滚轮/键盘上下选择并自动滚到可见条目）；技能不足 6 条时不出现滚动条，菜单随条数收缩；菜单收起后输入框清空 | --selftest E64（③ 真实 QML 路径：open-chat→chat-input /→skill-menu…（详见归档 [G35](../archive/delivery/G35.md)） | ✅ 通过（T-996/D-113） |
| J40 | 站点读搜能力增强（地址规范化+响应净化） | T-997 | 站点填成完整网址（带 http/https 与尾斜杠）也能识别已配的访问令牌，旧配置与旧凭据自动迁移到规范域名，不用重新配置；站内搜索返回干净的编号候选（标题、链接、摘要，去掉高亮标记与网页实体）；读取正文支持按链接里的查询参数（如 `{param:pageId}`）套「读取 API 模板」取正文，页面正文按纯文本呈现；配了令牌但网页本身仍要求登录时，提示可在规则目录的「站点模板规则.md」里为该域名配置「读取 API 模板」；站点差异全部走配置，站点无关 | --selftest E65（① 纯函数：normalizeWebHost/cleanSiteText/formatSi…（详见归档 [J40](../archive/delivery/J40.md)） | ✅ 通过（T-997/D-114） |
| J41 | 站点模板规则文档（界面只配令牌） | T-998 | 新站点接入只需在设置页「站点令牌」配令牌；读取 API 模板、检索模板、站点协议统一写在规则目录的「站点模板规则.md」里（文件头部注释说明作用，配置为 JSON，支持注释与 ```` ```json ```` 围栏），程序每次启动读取，改完文件自动生效；设置页只保留令牌列表与新增，不再有模板编辑入口；规则目录配了对应模板即可读正文、按检索模板搜；规则目录没配模板、只配了令牌时，读网页撞登录墙如实提示并引导、站内检索走内置默认模板（属预期）；规则文档不参与业务规则文件名匹配 | --selftest E66（① 纯函数：文件名/注释与围栏解析/sites 包装与简写/坏 JSON 报错/无文件为空（详见归档 [J41](../archive/delivery/J41.md)） | ✅ 通过（T-998/D-115） |
| J42 | 对话列表性能与体验（分页加载/每次打开置底/滚动条/时间分隔/工具思考折叠） | T-999 | 对话页每次进入/打开都在最新消息（底部），上翻读历史不被抢滚动；右侧滚动条始终可见；历史很长也不再一次性全量渲染卡顿：只渲染最近 30 条，上滑到顶自动加载更早的 25 条（带「上滑加载更早消息/加载中…」提示，滚动位置不跳），历史最多保留 500 条（满后丢最旧的）；消息按天分隔（今天/昨天/日期，仅该日首条）、每条带时间 HH:mm；模型本轮思考过程与工具调用步骤以折叠卡片显示在回复下方（成功/失败标记，不污染正文、不串到下一轮） | --selftest E67（① 分页窗口 500/30/25 + FIFO + 扩到最早 + 顺序 + 全量 mess…（详见归档 [J42](../archive/delivery/J42.md)） | ✅ 通过（T-999/D-116） |
| J43 | 对话页体验（加载提示非常驻/更多搜索/页内搜索/切页不卡/工具20轮） | T-916 | 对话页右上角「更多」（三点图标）→「搜索」打开独立搜索窗口（520×460）：关键词 + 起始/结束日期即可搜全部历史（大小写不敏感，日期非法/起止颠倒如实提示无结果），每条结果带摘要（≤72 字）与时间，点一条关闭窗口并定位高亮该消息（窗口自动前扩、滚动到该行）；「上滑加载更早消息」提示只在加载中显示（滚动接近顶部触发才淡入，加载完/到最早收起，不再常驻）；切页往返不重建对话页（实例恒 1、输入草稿保留、不卡顿）；AI 一次任务连续调用工具上限 20 轮，撞上限暂停并显示提示条问是否继续：继续保留上下文与已读结果续问、停止把已得结果直呈为一条回复（含工具步骤），非暂停态无副作用 | --selftest E68、E69（E68 ①更多按钮图标 more U+E918 + 菜单项图标仍 search U…（详见归档 [J43](../archive/delivery/J43.md)） | ✅ 通过（T-916/D-117） |
| J44 | 多会话管理（新建/会话列表/切换/重命名/删除/搜索） | T-914 | 对话页右上角「更多」→「会话列表」滑出左侧面板（不占常驻空间）：顶部「新建会话」+ 搜索框 + 会话列表（标题/最近时间…（详见归档 [J44](../archive/delivery/J44.md)） | --selftest E70（① 会话 CRUD/切换隔离/上下文不串/生成中切换保留已得部分/重启恢复/删唯一会话自动…（详见归档 [J44](../archive/delivery/J44.md)） | ✅ 通过（T-914/D-118） |
| J45 | 对话附件拖放与粘贴、图片最多 10 张、时间角标与 read_file 分段 | T-1000 | 把本地文件/文件夹拖进对话页（或粘贴图片）进入待发区：图片最多 10 张走图片通路；文本/代码类文件发送时内容嵌入上下文…（详见归档 [J45](../archive/delivery/J45.md)） | --selftest E71（① 时间角标四档 + dateLabel/dateText 不变（详见归档 [J45](../archive/delivery/J45.md)） | ✅ 通过（T-1000/D-119） |
| J46 | 通用词不乱触发（意图词表治理+否决收窄+模糊命令确认） | T-1015 | 「我今天的任务好多」「看看这天气」「帮我写一首诗」这类闲聊不会被当成执行指令（单字同义词须本域锚点/路径才执行）；「别/不要/不用」后接动作才拦，「别人发的文件」「不用谢」不误拦；命令打错一两个字（如 /读一下文件）给「你是想 /读取文件 吗」确认提示，不直接执行也不报错 | --selftest E75（①词表治理②否决收窄⑦slash-fuzzy）；intent_corpus.json noise/negation_narrow/slash_fuzzy 语料；B6b 门禁负向 | ✅ 通过（T-1015/D-125） |
| J47 | 换个说法也认得（模式化学习+有AI承接+限流降级） | T-1015 | 确认过的说法记在本机学习表（存你配置的保存路径，v2 含模式段），换个路径/数字的同模式新句直接命中；有 AI 时「再查一遍」承接上一轮本地直达，不用重复说全；接口限流冷却时新消息先给提示不空等；长句里的触发短语不被整句稀释（窗口化相似度） | --selftest E75（④模式学习⑤v2落盘⑥窗口bigram⑧有AI承接⑨限流降级）；单测 intentPatternOf/intentWindowBigram/llmRetryAfterParse | ✅ 通过（T-1015/D-125） |
| J48 | 对话就能检索/查询，不用背命令（自动选站+短表述直达+默认目录） | T-1017 | 「查询下，客户端设计文档」直接搜你配了令牌的内网站点（多站就逐站搜合并），不再要你给域名；「我有什么任务」「待办」「搜索 夸克」直接执行不摆菜单；「查看我们本地有哪些仓库」直接列目录（没给路径就列保存目录）；命令打错字带了参数也按纠正后的命令执行；拿不准时给你一句可直接回复的话，/ 只是查看能力清单；设置页左栏分组不再折叠 | --selftest E76（①短表述②动词名词③自动选站④默认目录⑤对话式澄清⑥学习跨会话）+E74；verify_intent_match 全过 | ✅ 通过（T-1017/D-127） |
| J49 | 写的文件自动归类、与程序数据分开 | T-1018；T-1032 / D-137 | 只给文件名写文件→存到保存根/用户文件（固定目录）并按类别分文件夹（文档/表格/图片/代码/数据/其他）；自带子目录的路径尊重你的结构；会话说「把总结写成 报告.md」即可 | --selftest E77；对话页说「把总结写成 报告.md」 | ✅ 通过（T-1018/D-128，T-1032/D-137） |
| D10 | 用户文件与程序数据分开存 | T-1018；T-1032 / D-137 | 你让助手写的文件固定落保存路径下「用户文件」文件夹，与程序自己的会话/设置/日志分开；目录内按类别自动分文件夹，不平铺；固定目录不设配置项，设置页存储分类只有保存路径/规则目录两行 | --selftest E77⑦ | ✅ 通过（T-1018/D-128，T-1032/D-137） |
| G36 | 台账分片归档+门禁固化（减少上下文摄入） | T-1002 | 三张主台账「历史正文」迁出：DIRECTIVES 长指令落地过程、TASKS 长验收叙述迁 docs/archive/（…（详见归档 [G36](../archive/delivery/G36.md)） | 门禁 **S1~S6** 负向注入必红（平铺文件/长指令无指针/指针悬空三验）+真实仓库绿；`sp.py preflight` 15 项全绿；`check-doc-facts` 任务数 212/状态分布一致；`sp.py ledger D-71`/`T-1000` 聚合现算正确；归档 134 文件按 directives/tasks/delivery 三类无平铺（DELIVERY 亦分片 106→94KB） | ✅ 通过（T-1002/D-120） |
| G37 | selftest 独立 exe + CI 构建冒烟 + 隔离门禁 | T-1003 | selftest.cpp（4348 行）移出产品 DeskMate.exe，独立成 deskmate-selftest.…（详见归档 [G37](../archive/delivery/G37.md)） | `deskmate-selftest.exe` 独立构建成功 + `selftest.ps1 -Full` **E1~E90 全 71 PASS / 0 FAIL** 退出码 0、指纹标记 scope=FULL；产品 DeskMate.exe 构建成功（不含 selftest）；`unit-tests` 62 passed；门禁 **S7** 三判据绿；`sp.py preflight` 15 项全绿、指纹一致；ci.yml windows job 结构就绪 | ✅ 通过（T-1003/D-120） |
| G38 | 历史文档归档+完成即归档门禁（索引按需查询） | T-1004 | 已交付需求单 30 份→`docs/archive/requirements/`、已交付历史任务卡 38+1 张→`docs/archive/tasks/`（dev/tasks 只留最近 1 张供 R3）、已完成 PLAN 6 份→`docs/archive/plans/`；原位留索引指针，ROADMAP/TASKS/DIRECTIVES/TESTING/WORKFLOW 交叉引用自动同步；未交付需求单（REQ-001/002/003/004/967）+REQ-POOL+TEMPLATE+未完成 PLAN 留外头。**门禁固化** check-ledger-shard.py S8「完成即归档」（已交付内容必须归档、未完成留外）+ ARCHIVE_CATEGORIES 登记 requirements/plans 分类；后期 AI 通过索引按需查询（sp.py ledger），不需要的内容不进上下文。Markdown 接手份数 62→26 | 门禁 **S8** 负向注入必红（历史卡回流 tasks/）+真实仓库绿；`archive-docs.py all` 迁移 30+38+6；`sp.py preflight` 15 项全绿；`check-doc-sync` 链接/可追溯性全绿；`sp.py ledger T-1000`/`D-89` 认归档新路径聚合正确；归档分类无平铺 | ✅ 通过（T-1004/D-120） |
| G39 | 流程优化：状态自动回写+主表索引化+全规则门禁化 | T-1005 | `deliver-task.py` 任务交付一条命令现算回写 GUIDE/README/TASKS 统计表全部数字（任务数/状态分布/交付计数，与 check-doc-facts 同口径），不再手工抄 4 处；TASKS 验收列彻底索引化（>40 字压缩为摘要+指针，完整叙述迁卡/归档，74→62KB）；门禁 S9「验收列索引化」固化，S1~S9 挂 pre-commit/preflight/CI；七阶段卡点全保留，AI 每阶段读骨架+按需聚合（sp.py ledger）；WORKFLOW DoD 补自动回写+完成即归档条；流程图联动重生成 | `deliver-task.py` 负向验证（取一提出态任务试改已交付，计数自动 +1 后恢复，数字同步正确）；S9 门禁绿；`sp.py preflight` 15 项全绿、指纹一致；`gen-flowchart --check` 绿；TASKS 验收列无长叙述滞留 | ✅ 通过（T-1005/D-120） |
| G40 | 流程图文字层叠修复（总览短摘要+子图换行+宽度自适应） | T-1006 | 总览门禁改 gate_summary 短摘要（≤14 字）按列宽换行，不再单行超长横向溢出叠字；长门禁明细移子图，wrap_detail 按分隔符贪心换行、画布高度随明细行数动态扩展、准出/输出随之下移；rounded_rect/diamond/parallelogram 宽度自适应换行防未来溢出；总览加「明细见子图」提示 | 程序化校验 SVG：总览各列摘要≤列宽无叠字、子图 4 明细 8 行无越界；`gen-flowchart --check` 绿；`sp.py preflight` 15 项全绿 | ✅ 通过（T-1006） |
| G41 | sp.py 解析器修复+假测试改真+版本单源 | T-1007 | pending 兼容###小标题（不再漏决策项）、status 精确匹配节标题排除「需要您知道」bullets（待办计数 10→4 真实）；settingsMigratesLegacyFile 改真调 migrateSettingsJson（v0→v4+幂等）；版本经 DESKMATE_VERSION 宏（CMake PROJECT_VERSION）注入 main/selftest_main，check-doc-facts 禁手写副本 | pending 输出 3 决策项+阻塞链；status 待您处理 4 条；单测真迁移 PASS；check-doc-facts 版本单源绿 | ✅ 通过（T-1007/D-122） |
| G42 | 决策队列量化+R4 门禁 | T-1008 | 待您处理.md 每项加「登记：日期｜阻塞：…」；sp.py pending 按积压天数降序输出阻塞链；check-doc-rules R4 强制登记日期+阻塞字段，缺即红 | pending 输出积压 9/1/1/0 天+阻塞链；R4 负向（删登记行）必红 | ✅ 通过（T-1008/D-122） |
| G43 | SSRF 补全+网络出口统一策略钩子 | T-1009 | HttpClient 手动重定向（ManualRedirectPolicy）逐跳过闸门+QHostInfo 解析后私网复核（防 DNS rebinding，60s 缓存）；组合根 Bootstrap 注入 WebPolicy 钩子，每 hop 强制评估，新插件不可能忘过闸门；安全边界从约定变结构 | E72 PASS（私网IP/localhost/非http/钩子拒）；E1~E90 全 PASS；B10 保留 | ✅ 通过（T-1009/D-122） |
| G44 | 截图不入库+文档引用清理 | T-1010 | 删 docs/design/screenshots 全部 11 张 png（用户拍板不需要）；README 首屏截图块移除、UI-DESIGN-SPEC 改「capture 脚本现截、用完即弃」口径；截图随界面腐化不入库 | check-doc-sync 图片引用绿；check-doc-file-names 绿；已提交推送远端 | ✅ 通过（T-1010/D-122） |
| G45 | 命令通道注册表+生产鉴权+管道ACL | T-1011 | 81 if 链→CommandSpec 注册表（reg(name,readonly,handler)），handleCommand 只做解析/鉴权/分发/回执；生产默认只读开放，写命令需 auth <token>（saveRoot/.cmd-token 仅当前用户可读）或 selftest 信任；管道 DACL 限当前用户；check-command-table 对账注册表（82 命令） | E73 PASS（只读开放/写未握手拒/错token拒/握手后放行）；E1~E90 全 PASS；命令表 82 一致 | ✅ 通过（T-1011/D-122） |
| G46 | Conversation 拆分+TodoIntent 下沉+同层门禁 | T-1012 | TodoIntent 下沉 integration（修 conversation→todo 跨 feature 违约 R5）；ConversationExtension 纯函数层拆出 integration/ConversationFormat（时间格式/附件分类/摘要，可单测）；check-deps 增 features 跨模块 include 拦截 | 单测 68 PASS（含 6 个 ConversationFormat）；E1~E90 全 PASS；check-deps 同层规则绿；ConversationExtension 2750→2486 行 | ✅ 通过（T-1012/D-122） |
| G47 | 设置页改版：左分类导航+行式设置+编辑子窗口（方案A） | T-1013 | 参照 WorkBuddy：左分类栏176（最小窗44图标栏）+组折叠持久化+每次打开回通用+搜索过滤高亮；右栏行式三型（开关即点即存/值行摘要+编辑/令牌列表行区）；SettingsEditDialog 页内模态（草稿保存才落盘、取消/Esc 丢弃，飞书 OAuth 例外）；声明式 Section*.qml 扩展；删 4 旧卡片（无实例化点）；objectName 契约保留只换宿主；处理逻辑零变化；覆盖 D-99 栅格规则 | E74 PASS（分类切换/折叠持久化/搜索/子窗口草稿-保存-取消/行式/逐分类含关于不塌陷）；真实鼠标点击逐分类+重启回通用实测；E1~E90 全 74 PASS；单测 68；check-ui-spec R12 禁栅格回潮 | ✅ 通过（T-1013/D-123） |
| G48 | ConversationExtension 拆四单元+滚动下沉+解析器接口化（P0-1） | T-1014 | 2486 行热点拆七单元（SessionStore/AttachmentIntake/ToolLoopController/MessageFacade/ChatScrollController/LocalSkillRouter/ConnProbe，各≤1000 行，门槛用户拍板 800→1000），门面只装配协调；ChatPage 滚动/置底时序下沉 C++ ChatScrollController（QML 传 ScrollArea 几何桥+读状态）；TodoIntent 经 interfaces/ITextIntent+integration/TodoIntentParser 由 AppCore 注入，conversation 不再 include TodoIntent（修 R5 残留）；check-deps 同层跨模块拦截+check-ledger-shard S10 行数门禁；外部行为/objectName/E 断言不变 | E1~E90 全 74 PASS；单测 68；check-deps 绿；S10 绿（最大门面 939 行）；verify_scroll_unify 绿 | ✅ 通过（T-1014/D-124） |
| G49 | 意图匹配增强：词表治理+三信号置信度+有AI承接+模式化学习+窗口语义+slash-fuzzy | T-1015 | A 单字同义词治理（须本域锚点/路径 token 才执行，通用词干扰句降候选）+否决收窄（别/不要/不用须后接动作词）；B 三信号置信度（残渣率+锚定强度扣分）；D 有 AI 承接/学习直达+工具执行回记+限流冷却窗口降级（llmRetryAfterSeconds）；E 模式化学习（patternOf 掩码路径/URL/数字，学习表 v2 entries+patterns 存 saveRoot/intent-learn.json，旧格式兼容）；F 窗口化 bigram 长句不稀释；G slash-fuzzy 接通（模糊命令确认提示不直接执行）；INTENT-MATCHING.md 唯一维护文档常驻不归档；B6b 单字同义词门禁强制后期拓展遵循 | E75 九段全 PASS；E35~E40 回归全 PASS；E1~E90 全 75 PASS；单测 72（+4 意图/限流用例）；B6b --self-check 负向必红；15 门禁绿 | ✅ 通过（T-1015/D-125） |
| G50 | 修复已配令牌内网站点被 SSRF 解析后拦截误杀 | T-1016 | T-1009 的 resolvesToPrivate 无条件拦解析到私网的域名，把用户已配令牌的内网站点（域名解析到 192.168.x.x）误杀，与 D-109/D-115「配令牌就能读内网站」冲突。修：HttpClient 增 setTrustedHostPredicate（组合根注入已配令牌域谓词），解析后私网拦截对已信任域豁免；IP 字面量直连私网恒拒（信任不扩散）、未配域仍恒拒（防 rebinding 底线不放松）；重定向逐跳按当跳域判信任；E72 补正向断言（配令牌后不再报「内网」） | E72 含正向全 PASS；E46/E48 闸门不回归；E1~E90 全 75 PASS；15 门禁绿；B11 站点无关绿 | ✅ 通过（T-1016/D-126） |
| G51 | 意图交互修复：自动选站搜+短表述直达+默认目录+对话式澄清+设置页去折叠 | T-1017 | 用户实证 T-1015 把整句式短表述误降候选、search_site 逼背域名。向前修不整体回退：search_site 缺 host 自动搜已配令牌站点（多站合并按站标注）+query 标点语气词清洗+kind=host 句首提参；B 句首豁免只给整句式触发（泛动词/裸通用词仍走残渣/锚定信号，搜索类剩余即 query 不扣）；补≥2字无歧义词+最长命中；动词+名词组合让名词选工具；list_dir 无路径默认保存目录；slash-fuzzy 带参直执行无参确认；候选改可直接回复话术（/ 仅查看）；forgetContext 只清承接不清学习表；设置页左栏去折叠整链路删除分类常显 | E76 六段全 PASS；E74 改判分组不折叠常显；E35~E40/E75 不回归；E1~E90 全 76 PASS；单测 74；verify_intent_match 4/4（ipc_authed 握手+多会话读法）；15 门禁绿 | ✅ 通过（T-1017/D-127） |
| G52 | 用户文件目录固定+按类别分组落盘 | T-1018；T-1032 / D-137 | 用户文件目录固定为保存根/用户文件（DataPaths 唯一事实源，不设配置项），与程序数据区分；设置页存储分类只有保存路径/规则目录两行、无该编辑子窗口；write_file 纯文件名按扩展名路由六类子文件夹（文档/表格/图片/代码/数据/其他）不平铺，带子目录相对路径尊重用户结构、绝对原样、.. 逃逸拒；list_dir 缺省列用户目录；能力上下文注入固定用户目录行 | E77 七段全 PASS；E53 改判固定用户目录类别落盘；单测 settingsUserFilesDir；E1~E90 全 77 PASS；15 门禁绿 | ✅ 通过（T-1018/D-128，T-1032/D-137） |
| G53 | 门禁脚本共享库（工具自身单一事实源） | T-1019 | tools/dev 脚本里重复的仓库根定位/文本读取/Markdown 表格切分/✅❌报告/文本写入收口到 tools/lib（repokit/mdtable/report），26 脚本改 import 删本地副本；读取口径逐调用点保留原编码/路径/行列表语义；行为不一致的同名函数不合并 | 18 项静态门禁退出码+输出行集合=重构前基线；11 个工具脚本=HEAD 原版 dry-run/只读输出；preflight 全绿；脚本净减 123 行 | ✅ 通过（T-1019/D-129） |
| G54 | 出站消息 system 归一化（自建 Qwen3 对话不再 400） | T-1021 | `ConversationFormat::normalizeOutgoingMessages` 把出站上下文全部 `role=="system"` 合并为一条置顶（空内容丢弃；无 system 原样返回，user/assistant/tool 顺序与条数不变）；`OpenAiLlmClient::sendChat` 出站前统一归一化（所有模型请求的唯一出口，兜底任何调用方）；`startFeishuBridgeAsync` 飞书上下文并入首条 system，不再追加末尾。根因：vLLM/Qwen3 只接受恰好一条且在最前的 system，末尾/两条开头均 400 `System message must be at the beginning.` | E78 PASS（纯函数归一化 4 项 + 真实客户端对本地假服务只认单条置顶 system 不再 400 + 飞书桥并入首条 system 含取数结果）；单测 76（含 `convFormatNormalizeOutgoing`）；E1~E90 全 78 PASS；15 门禁绿 | ✅ 通过（T-1021/D-131） |
| G55 | 思考过程铺满页面且无法滚动（思考归位+限高可滚+结束折叠） | T-1022 | 根因两层：① vLLM/Qwen3 未开 reasoning 解析时思维链落在 `content`（带 `<think>…</think>`），旧链路只认 `reasoning` 字段；② 流式区 `streamRow` 在 `ColumnLayout` 内按内容无限增高且在 `ScrollArea` 之外，把消息区压成 0、输入区挤出窗口、整页无法滚。修：`ConversationFormat` 新增纯函数 `splitThinkOut`（四态：闭合/只有 `</think>`/未闭合中间态/无标签 + 前后缀拼接）与 `finalizeAssistantOutput`（content 只留正文、思考进 reasoning 并换行合并已有 reasoning、只有思考时回退正文）；`ConversationExtension` 结束/取消/工具轮次落盘前拆开并新增只读属性 `streamingThinking/streamingAnswer`；`MessageFacade::makeRow` 渲染时剥离历史脏消息的 think 标签（不改会话文件）；`ChatPage` 流式区整体限高（`max(140, 对话页高 45%)`）内部走共享 `ScrollArea`（贴底跟随），思考进「思考中」独立面板（限高 120、贴底跟随、点标题收起/展开），正文单独流式；文案 `#000562`；E79 断言 + 单测 79 + 真实主窗几何断言 | E79 PASS（纯函数四态/finalize四态；真实落盘 content 无标签 reasoning 有思考；历史脏消息原记录不改写、展示行剥离；真实主窗：流式区 ≤ max(140, 页面高 45%)、内部可滚、思考面板限高 150、正文单独流式、输入区在窗口内、收起≤27/再展开、结束隐藏且内容归位）；单测 79（含 `convFormatSplitThinkOut`/`convFormatFinalizeAssistantOutput`）；E1~E90 全 PASS；门禁绿 | ✅ 通过（T-1022/D-132） |
| G56 | 构建产物分层：产品目录与测试工具目录分开 | T-1023 | `build-ninja\bin\` 只放产品运行所需（`DeskMate.exe` + Qt 运行库/插件），全部测试与开发工具 exe（`deskmate-selftest`、`unit-tests`、`todo-intent-test`、`mock-progress`）收进 `build-ninja\bin\tools\`；`build.ps1` 产物检查按目标映射（`DeskMate`→`bin\`，其余→`bin\tools\`）、构建失败时打印 cmake/ninja 真实错误摘要、构建后清理旧位置 `bin\deskmate-selftest.exe(.manifest)` 残留；`selftest.ps1` 从 `bin\tools\` 启动并把 `bin\` 注入 `PATH`/`QT_PLUGIN_PATH`/`QML2_IMPORT_PATH`；安装包暂存天然不含测试程序 | 目录核对：`bin\` 仅 `DeskMate.exe` 一个 exe、`bin\tools\` 四个工具 exe 齐全、旧位置零残留；`selftest.ps1 -Full` 从新路径 E1~E90 全 79 PASS 退出码 0；`unit-tests.exe` 79 passed、`todo-intent-test.exe` 26 PASS；`DeskMate.exe` 重建新鲜度自检通过；`sp.py preflight` 全绿 | ✅ 通过（T-1023/D-133） |
| G57 | 思考步骤时间线（流式与历史同一套折叠步骤，带用时） | T-1024 | 工具调用不再清空上一轮思考：`ToolLoopController` 维护按发生顺序的步骤数组（每轮思考 / 每次工具调用各一步，`think` 带 `text`+`ms`、`tool` 带 `name/args/result/ok`+`ms`），流式区 `streamingSteps` 实时显示已完成步骤（进行中思考仍走「思考中」面板）；回复结束/取消/工具轮次把当前思考封口成步，落盘新增可选 `steps` 字段（兼容字段 `reasoning`/`tools` 照写）；`ConversationFormat::normalizeSteps` 清洗新字段并为旧消息按 `reasoning`+`tools` 兜底（不改历史文件）。流式区与历史卡片共用同一套折叠步骤：每步一行标题（`思考 · N 字 · X.Xs` / `工具名 · 成功|失败 · X.Xs`），默认折叠可点单步展开；正文出现后整组自动收起为「思考过程 · N 步」，用户手点后本轮内尊重其选择；新一轮开始复位。文案 `#000563`~`#000569` | E80 PASS（`normalizeSteps` 清洗/兜底；真实扩展步骤有序带用时、流式增量不丢步骤、落盘 `steps` 3 步、旧消息不回写由展示行兜底；真实主窗：整组自动收起/`chat-stream-steps` 开合/历史卡片 `metaStepList` 3 步默认折叠/新一轮复位/输入区在窗口内）；单测 81（含 `convFormatNormalizeSteps`/`toolLoopStepsOrderAndSeal`）；E1~E90 全 PASS；门禁绿 | ✅ 通过（T-1024/D-134） |
| G58 | 对话防死循环：复读熔断+伪工具调用纠偏+参数护栏+原生函数调用探针+同签名熔断 | T-1033 | 根因三层：服务端未开原生函数调用（vLLM 需 `--enable-auto-tool-choice --tool-call-parser hermes`）时模型把工具调用写成普通文字反复自答；流式重复增量无熔断；同工具同参数 `tool_calls` 反复执行无熔断。修：① `ConversationFormat::detectRepeatTail` 纯函数（块级/行级重复：实义字符+重复次数+跨距三重判据）+ `ConversationExtension::onDelta` 节流检测，命中即中止（作废活动请求/取消底层/停流式定时器/清流式区/pending/取消工具循环/`setBusy(false)`/`setError(kRepeatAborted)`，不落盘垃圾），实现迁入新文件 `features/conversation/ConversationLoopGuard.cpp`（守 S10）；② `looksLikePseudoToolCall` 纯函数 + `onFinished` 识别伪工具调用后首次自动纠偏重试一次（上下文追加 assistant 原文 + `kPseudoRetryHint`、不重复保存用户消息），再犯终止并报 `kPseudoToolCallUnsupported`（含 vLLM 启动参数），讲解文字/未知工具名不误报；③ `ToolLoopController` 同签名熔断 `kMaxSameCallRepeats=3`（`toolCallSignature`=名字+规范化 JSON 参数，键序/空白归一），第 3 次不执行该批直接暂停 `toolLimitReason="repeat"`，`continueToolLoop` 清计数重置预算、20 轮上限与 `rounds` 不变，提示条按原因切文案 `#000570`；④ `OpenAiLlmClient` 请求体护栏 `max_tokens=4096/frequency_penalty=0.3/presence_penalty=0.2`，服务端 400 明确不支持三键之一时自动去三键同 id 重发一次并记住不再带；⑤ `ConnProbe` 两步探针（文本 + `__desk_probe__` 工具）→ `toolCallsSupported` -1/0/1 持久化 `conn-state.json`（仅已知时写 bool），文案按结果追加「已支持原生函数调用」/不支持提示（含 vLLM 启动参数）/无后缀；⑥ `CommandChannel` 透出 `conv-tool-state.toolLimitReason`、`conn-check-state.toolCallsSupported` | E81 PASS（纯函数正负例；真实扩展流式复读熔断不落盘+正常流式不误伤；伪调用一次纠偏/持续伪调用终止/误报防护；真实主窗同签名第 3 次熔断 `repeat`+提示条文案+继续重置+不同参数 20 轮仍 `rounds`；本地假服务请求体三参护栏+不支持自动降级一次）；E82 PASS（两步探针支持/不支持/未知/草稿，持久化与跨重启一致）；E69 改不同参数并增 `rounds` 断言、E74 ④c 探针计数 +2/+3；单测 85（含 `convFormatRepeatTail`/`convFormatPseudoToolCall`/`convFormatToolSignature`/`toolLoopRepeatFuse`）；E1~E90 全 PASS；门禁绿 | ✅ 通过（T-1033/D-138） |
| G59 | 空闲超时误报修复：请求完成后残留计时器幽灵失败+真实卡住字数错误+id<=0 守卫+探针被打断复位 | T-1034 | 根因四层：① `OpenAiLlmClient::onFinished()` 先停计时器再调 `onReadyRead()` 收尾解析残留行，而 `onReadyRead()` 无条件 `m_idleTimer->setInterval(kIdleMs); start();` → 每个正常结束的请求都残留一个 30 秒空闲计时器；到点后 `m_activeId=0`、`m_reply=nullptr`，`cancel()` 因 `m_reply` 为空直接 return（不停表、不清 `m_fullText`），随后用残留 `m_fullText` 发 `failed(0, "中途停住（已输出 N 字后 30 秒无新内容）")`（N=上一条字数，即用户截图的 462）；② 超时 lambda 先 cancel 再判 `m_fullText.isEmpty()`：真实中途卡住时 cancel 清空 `m_fullText` → 永远报「迟迟没有开始回答」，「中途停住」只在残留状态偶然出现；另有隐患：收尾 `onReadyRead()` 再发 `deltaReceived` 时上层同步 cancel 会把 `m_reply` 置空，返回 `onFinished` 后解引用崩溃；③ `requestId==0` 守卫漏洞：对话层 `onFailed` 先比探针号（默认 0）再比 active 号（默认 0），假事件 `id=0` 同时命中——探针号非 0 时漏进对话页显示粉条，探针号 0 时进 `ConnProbe::onFailed(0,…)` 写坏 `conn-state.json`；④ 启动自动探针被发消息的 `cancel()` 掐断（不触发 finished/failed），`ConnProbe` 的 `m_connChecking/m_connCheckRequestId/m_probeStep` 永不清零 → 卡「正在检查…」、请求号停旧值。修：`parseReadyRead(bool armIdle)`（`onFinished` 收尾不重启空闲计时器，其后 `if (!m_reply) return;`）；超时 lambda 先快照 `id=m_activeId` 与 `produced=m_fullText.size()`、`id<=0` 直接 return，再 cancel 后按快照分支（`produced==0` 首字文案 / 否则「中途停住（已输出 N 字后 M 秒无新内容）」），连接超时同样 `id<=0` return；`cancel()` 无论 `m_reply` 是否为空先停两个计时器 + `resetRequestState()/m_activeId=0`；运行时阈值 `m_firstTokenMs/m_idleMs`（默认常量不变）与测试注入 `setIdleTimeoutsForTest`；对话层 `onDelta/onFinished/onToolCalls/onReasoning/onFailed` 与 `ConnProbe` 三回调统一 `requestId <= 0` 拒绝（先于探针/active 比较）；`dispatchChat()` 开头 `abortActiveProbe()`、`ConnProbe::abortCheck()` 清请求号/checking/step/okAt、草稿回未测、不写失败不写 `conn-state.json` | E83 PASS（① 正常完成静置超时窗口无幽灵失败、后续请求照常成功；② 真中途卡住报「中途停住」「已输出 2 字」且非首字文案、请求号正确、只报一次；③ 首字不来报「迟迟没有开始回答」；④ `failed(0)` 被对话层拒绝：`lastError()` 空、`conn-state.json` 无 `lastModelFailReason`；⑤ 探针进行中注入 `failed(0)` 被拒且不打断 → `sendMessage` 打断探针后 `!connChecking()`、文案不再是「正在检查…」、不写 `conn-state.json`、`emitFinished` 正常落盘 2 条无错误 → 再次 `checkModelConnection()` 完成并显示「成功」）；单测 85（未新增）；E1~E90 全 PASS；门禁绿 | ✅ 通过（T-1034/D-139） |
| G60 | 文档正文抽取：docx/xlsx/pptx/pdf 真读正文 + 按字符分段 + 旧版/加密/扫描件/损坏如实报错 | T-1035 | 新增 `integration/DocumentText.*`（纯 QtCore、零第三方依赖：自实现 raw-deflate inflate + ZIP EOCD/中央目录解析）：docx 抽 `word/document.xml`（`w:t/w:tab/w:br/w:cr/w:p/w:tc`，实体解码，空行压缩）；xlsx 共享字符串 + `workbook→rels→sheetN.xml` 映射（兜底数字排序，单元格四型，行换行列制表，每表 `【工作表：名】`）；pptx 按 `slideN.xml` 页码数字序（每页 `【第 N 页幻灯片】`）；PDF 对象扫描（`/FlateDecode` zlib 头或裸流、跳过不支持滤镜、`/Encrypt` 判加密、`ToUnicode` CMap bfchar/bfrange、`/Font` 字典绑定、`Tj/TJ/Td/TD/T*/Tm/Tf` 提取、TJ 负字距补空格），无文字层判扫描件；错误如实分类：加密 / 无文字层 / 损坏（非 ZIP、缺部件、非 `%PDF`）/ ZIP64 与不支持压缩 / 旧版 `.doc/.xls/.ppt` / 超上限截断；`read_file` 文档分支改真抽取并按**字符**分段（`offset/limit`、前后提示、越界报错、截断提示），`Text::Local::kDoc*` 新增 14 条文案，`kAttachDoc` 改为提示调用 `read_file` 读正文 | E84 PASS（docx 实体解码与制表、xlsx 工作表名与行列、pptx 页码序、PDF 文本层、按字符分段与越界、`.doc` 旧格式、OLE 加密、扫描件无文字层）；E71 四类损坏文档按实际错误断言；单测 98（新增 `docInflateRaw/docExtractDocx/Xlsx/Pptx/Pdf/PdfToUnicode/Errors/TruncateAndHeaders` 等）；E1~E90 全 PASS；门禁绿 | ✅ 通过（T-1035/D-140） |
| G61 | 飞书云文档/知识库正文搜索（docsearch）：按正文全文检索 + 高亮清洗 + 缺词反问 + 权限指引 | T-1035 | 调研确认飞书开放平台 `POST /open-apis/search/v2/doc_wiki/search`（scope `search:docs:read`，`doc_filter`/`wiki_filter` 的 `only_title:false` 即按正文全文检索，返回 `res_units` 标题/摘要/类型/链接）；新增 `integration/FeishuDocSearch.*`（纯 QtCore）：关键词抽取去触发词/引号/语气词、请求体构造（双 filter 均 `only_title:false`、`page_size≤20`）、响应格式化（编号条目：标题/类型/链接/摘要，WIKI 标 `知识库·<doc_types>`，空/非 JSON/`code≠0` 如实报中文原因）、`cleanFeishuHighlight`（去 `<h>/<hb>`、解码实体、块级标签换空格）；`FeishuCapabilities` 增 `docsearch`（scope `search:docs:read`、keywords 云文档/知识库/飞书文档、只读、无需区间）；`FeishuOAuthBackend` 发真实 POST（Bearer + JSON，25s），`99991672/99991679` 映射权限缺失 + `authHint`（开通 `search:docs:read` 并发布版本后重新点「连接飞书」授权）；`FeishuExtension` 增 `queryCapability(...,query)`/`runIntent("docsearch",...)`（缺词反问、权限失败附指引）；`ConversationExtension` 对反问直回不调模型、结果并入系统上下文；`AppCore` 飞书桥与 `CommandChannel` `feishu-query` 透传 query；`FeatureManual`/`translate.json` `#000571` 同步 | E85 PASS（能力表/意图、POST 路径与请求体 `only_title:false`/`page_size`、Bearer 与 JSON 头、剥高亮与实体、缺词反问不发请求、99991672 权限指引含 `search:docs:read` 与「连接飞书」、对话反问直回且模型未调用、正常结果入上下文）；单测新增 `feishuDocSearchQuery/Body/Format/CleanHighlight` 等 4 槽；E1~E90 全 PASS；门禁绿 | ✅ 通过（T-1035/D-140） |
| G62 | 推理型模型长任务被单轮输出上限截断修复：请求体去 max_tokens + finish_reason=length 四类分流 + 残缺工具调用不执行 | T-1036 | 根因：T-1033 给请求体加了 `max_tokens=4096`，对推理型模型（现场 `deepseek-v4.1-flash`）该上限同时限制「思考 + 正文」总输出，长任务多轮思考撞上限 → 服务端以 `finish_reason="length"` 截断；而全仓不读 `finish_reason`，截断被当正常结束——只有思考没有正文时 `onFinished` 空正文分支误抛 `kReasoningOnly`「请换个模型后重试」（即用户截图），半截思考/正文被当完整回复落盘，残缺 `tool_calls` 参数可能被执行。修：`OpenAiLlmClient` 请求体移除 `max_tokens`（保留 `frequency_penalty=0.3`/`presence_penalty=0.2` 与「服务端 400 明确不支持两惩罚键 → 去两参数同 id 重发一次并记住」降级，`looksLikeUnsupportedGuardParam` 只认两惩罚键）；新增 `m_finishReason`（`resetRequestState` 重置、`parseReadyRead` 取最后一次非空值）；`onFinished` 判 `truncated = (m_finishReason == "length")` 后四类分流：工具调用轮截断 → `failed(kToolCallTruncated)` 且不发 `toolCallsReceived`（残缺参数不执行）；空正文且截断 → `kReasoningTruncated`（有思考）/`kTruncatedEmpty`（无思考），不再让用户换模型；有正文且截断 → `finished(m_fullText + "\n\n" + kTruncatedPartial)` 如实说明可能不完整；非截断空正文维持原 `kReasoningOnly`/`kNoContent`；截断时打 `qWarning` 记 reasoning/正文/工具数。`TextCatalog` 新增 4 条文案（`kReasoningTruncated`/`kTruncatedEmpty`/`kTruncatedPartial`/`kToolCallTruncated`）；断言 **E81 ⑦ 改判**（请求体不含 `max_tokens`、两惩罚保留、降级包两者都不含）+ 新增 **E86**（本地假服务 7 场景：去 max_tokens 且带两惩罚正常回复无附加说明 / 思考被 length 截断报上限文案且不含「换个模型」 / 思考+stop 仍报 kReasoningOnly / 空正文+length 报 kTruncatedEmpty / 半截正文+length 附说明 / 残缺 tool_calls 不执行 / 正常 tool_calls 仍发起），`assertion_registry.py` TRIGGERS 增 86。 | E81 ⑦ 改判 + E86 PASS（7 场景全过，4 条 `[Llm] finish_reason=length` 警告如预期）；单测 98 passed；E1~E90 全 PASS；门禁绿 | ✅ 通过（T-1036/D-141） |
| G63 | 本地命令与文件读取五处缺陷修复：待办提参 id / 写入文件裸文件名 / 空文件读取 / 大文档续读 / 工具压制不残留 | T-1037 | 5 条缺陷全部核实属实：① `core/AppCore.cpp` 注册 `complete_todo`/`remove_todo` 时本地提参 `name` 误写 `"nl"`（handler 读 `args["id"]`）→ `/完成待办`、`/删待办` 本地命令必失败；改 `name="id"`。② `CapabilityBus::extractArgs` 的 `path` 只认盘符/UNC/引号，`write_file` 支持的裸文件名/相对路径提取不到 → `/写入文件 报告.txt 你好` 永远报缺文件名；新增 `kind="file"`：`pathRe` 优先，未命中按空白 token 扫第一个「含 `/`/`\` 或 主名.扩展名（字母开头、≤12 位）」的 token（排除 `1.2` 这类小数），只摘该 token 其余留给 `nl`，`kind="path"` 行为不变；`write_file` 的 `path` 改 `kind="file"`，`localToolList` 提示同步。③ `LocalFilesExtension` 文本分支：0 字节文件 `offset=0` 直接返回 `ok=true, result=""`（`offset>0` 仍 `kOffsetBeyond`，非空文件 `offset==total` 仍拒绝）。④ 文档分支：`extractDocumentText(path, suffix, 0)` 不截断（内部先构完整正文再按 `maxBytes` 裁剪，写死 256KB 会让 `totalChars` 成截断后长度、大文档续读永远越界），`totalChars` 为完整字符数，按字符 `offset/limit` 切片（默认首段 262144 字符、1M 封顶）。⑤ `ConversationExtension` 的 `m_suppressTools`/`m_lastUserText`/`m_pseudoRetry` 从「纯文本+无图无附件」分支移到公共路径，所有消息形态发请求前按本轮 `trimmed` 重算（空文本=纯图片/附件→不压制），不再跨消息残留。 | E87 PASS（① 待办提参 `name=="id"`、`extractArgs("3")` 得 `id=3` 无 `nl` 键、`/完成待办 <id>` 消息「待办 <id> 已标记完成。」且待办移除、`/删待办 <id>` 消息「待办 <id> 已删除。」且待办移除；② `write_file` `params[0] name=path/kind=file`、`paramHint` 含「文件名」、`extractArgs` 裸名/相对路径/自然语言/小数各例正确、`read_file`（`kind=path`）不吞裸名、`/写入文件 e87_probe.txt 你好` 真落 `用户文件/文档/e87_probe.txt` 内容 `你好`；③ 0 字节文件 `offset=0` → `ok` 且空，`offset=1` → `kOffsetBeyond.arg(0).arg(1)`；④ 300014 字 docx 默认读 262144 字 + `kDocReadMoreNote`、`offset=262144` → `kDocReadOffsetNote` + 尾段含 `E87_TAIL_MARKER` 且不再提示继续读、`offset==总长` → `kDocOffsetBeyond`；⑤ 隔离实例询问句 tools 空 → 带附件/纯附件/普通文本 tools 均含 `list_dir`）；单测 100（新增 `extractArgsFileKind`/`extractArgsTodoIdKind`/`docExtractTruncateAndHeaders` 追加 `maxBytes=0` 段）；E1~E90 全 PASS；门禁绿 | ✅ 通过（T-1037/D-142） |
| G64 | 上下文治理：长对话历史预算裁剪＋较早消息摘要压缩 | T-1038 | 根因：`ConversationExtension::buildContext()` 每次只取最近 20 条历史、全文原样送模型——无总字符预算，第 21 条起静默丢弃（模型拿不到任何「前面聊过什么」的线索），长对话越聊越长、请求体膨胀变慢并被服务端以「上下文过长」拒收。修：新增 `integration/ContextBudget.*` 纯函数单元（零 UI/零 I/O，只依赖 `ChatMessage` 与 `TextCatalog` 文案），`buildContext()` 只改调用点（全量历史构造后一次 `applyContextBudget`）。默认预算 20 条 / 12000 总字符 / 单条 3000 / 摘要 1200（每条摘要行 ≤120、含 `用户: `/`助手: ` 前缀）；**最近一条消息硬豁免**（不受条数、总字符、单条上限影响，保 E71 的 64KB 附件注入）；其余历史从倒数第二条起由近到远累计，单条超 3000 截头并附截断说明，剩余预算放不下者及其更早整条丢弃；被整条丢弃的较早消息从最近者往回取压成一段本地规则摘要并入**首条 system 消息末尾**（带「根据更早对话整理的摘要（较早 N 条已省略）」说明），出站仍恰好一条 system 置顶；任何情况至少保留系统提示与最近一条消息。不做：调模型生成摘要、摘要落盘/缓存、改会话落盘格式与 500 条上限、改流式协议、设置页暴露预算参数、工具回传预算（归 REQ-1030）。守「长对话不再越聊越长/被拒收，较早内容以摘要形式保留，最新消息与附件永远完整」 | 单测 108 passed（新增 8 槽 `contextBudgetNoop/CountCap/CharCap/KeepsLast/Summary/MergedSystem/SummaryBudget/Edges`）；E88 PASS；E69/E71 无回归；`selftest.ps1 -Full` E1~E90 全 PASS；preflight 全绿 |
| G65 | 错误分型与可操作建议：请求失败说清原因并给出下一步 | T-1039 | 根因：失败提示只有单行笼统文案（「连接模型服务失败：原文」/「网络错误」），DNS/拒连/断流/SSL/鉴权/上下文过长/限流/5xx 不分，用户不知道下一步怎么做；限流冷却还靠匹配「频率限制」字面量。修：`integration/LlmErrorText.*` 扩为 16 类 `LlmErrorKind`（DNS/拒连/连接中断/SSL/连接超时/首字无响应/中途停住/鉴权/地址或模型名/上下文过长/请求过频/额度限流/服务端 5xx/其它 4xx/截断四类/空回复与工具调用异常）+ 分类纯函数 `llmClassifyError(raw, httpCode, netError)`、`llmClassifyIdleTimeout`、`llmClassifyConnectTimeout`、`llmClassifyMessage`，每类「主提示 + 一行可操作建议」；`OpenAiLlmClient` 把 `QNetworkReply::NetworkError` 枚举传入分类，首字超时/中途停住两条硬编码迁入 `TextCatalog`（文案关键词不变）；`ILlmClient` 新增 `errorClassified(requestId, kind, advice)`（failed 之前同步发，旧替身不发时对话层按文本回退分类），`ConversationExtension` 新增 `lastErrorAdvice` 属性、限流冷却按结构化类别启动（解除「频率限制」字面量耦合）；`ChatPage` 错误条显示「主提示 + 换行 + 建议」，无建议只显示主提示；`lastError` 纯文本契约保留。不做：额外按钮（重试/新开会话）、改失败重试策略、改设置页。守「失败原因说清楚、每类给下一步、既有文案关键词与旧断言不回归」 | 单测 110 passed（新增 `llmErrorClassifySixteen`/`llmErrorClassifyMessageFallback`）；新增 E90 PASS（真实本地假服务：拒连/连接中断/首字超时/中途停住/400 上下文过长/402 限流冷却/401 错误条主提示+建议/清空契约）；E83/E86/E75/E89 无回归；`selftest.ps1 -Full` E1~E90 全 PASS；preflight 全绿 |
---

## 二·五、🤖 标记说明：E2E 脚本就绪，待沙箱外执行

`tools/test/e2e_test.py` 已实现（纯 Python 3 + ctypes，无需第三方库），覆盖 **C3/G3/H1/H2/H3/I4/I5** 七项（B3/C1/C2/C5 已随宠物形态删除，脚本头注释有说明）。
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

> 本表只记「这一轮改成了什么 + 证据在哪」。**根因分析、排查过程、失败尝试不在这里**
> ——那属于 `TASKS.md` 的验收列（可判定判据）与 `DIRECTIVES.md`（结论与教训）。

### 4.1 交付时间线（按版本形态）

| 日期 | 变更 | 结果与证据 |
|------|------|------------|
| 2026-12-09 | 工程基座与首次自动化 | 改名 lingchong → DeskMate；修退出崩溃（扩展析构访问已销毁总线 → `ExtensionManager::shutdownAll()`）；命令通道 + `--selftest` E1~E5；`e2e_test.py` 黑盒脚本；`integration/` 五接口骨架。证据：E6~E9 PASS |
| 2026-12-09 | 办公助手三件套 | 凭据存储（Credential Manager）、Scheduler/通知出口（统一勿扰抑制）、待办提醒（`TodoExtension`）。证据：E7/E8/E9 PASS + E2E I4/I5 |
| 2026-12-09 | 两个用户报告的缺陷 | **文字遮挡**：气泡改独立预留区，不再被窗口边缘裁切。**拖拽不跟手**：位移计算从 QML 局部坐标移到 C++ 屏幕坐标（原方案只能追上约 10%）。证据：E10 正/反向 |
| 2026-12-09 | 宠物消失（T-907） | 保存的位置 `(2139,1208)` 超出 1920×1080 屏，窗口被放到屏幕外。新增 `clampToScreen()` 约束到 `availableGeometry` 内（≥80px 可见）。证据：E10 子断言 ⑤，负向验证禁用 clamp 后跑到 `(5419,3731)` |
| 2026-12-10 | 消除控制台窗口（T-217） | 根因：`add_executable` 未设 `WIN32_EXECUTABLE`，CMake 默认按 CONSOLE 链接。**连带风险**：GUI 子系统无 stdout，而 E1~E16 全靠解析 stdout → 同步改 `--log <file>` 落盘。证据：`check-no-console.py` 双判据（PE 头 + 无 `conhost.exe`）并对 `cmd.exe` 做负向验证 |
| 2026-12-10 | AI 对话（T-205/T-206） | `OpenAiLlmClient`（SSE 流式、可取消、错误转中文）+ `ConversationExtension`（历史 50 条落盘）。证据：E13 用本地 QTcpServer mock 覆盖正常/401/断流/取消四路径 |
| 2026-12-10 | 对话三处用户可见缺陷 | ① 历史以 `QJsonArray` 暴露给 QML，Qt 5.15 当单对象处理 → ListView 恒空，改 `QVariantList`；② 输入框缺 `id`，发送按钮绑定静默失败；③ 气泡宽高写成自引用 `implicitWidth`（无内容恒 0）→ 界面全白。证据：E14 + 几何子断言（8px 行 + 33px 气泡必须 FAIL） |
| 2026-12-10 | 消息层叠 + 微信式交互 + 免费通道 | 行高取 `bubble.implicitHeight+8` 而 `Rectangle` 无内容时恒 0 → 每行 8px、气泡全叠。改取 `bubble.height`。消息区为贴底显示改 `Flickable+Column`（`contentY` 不能为负）。内置免费通道（Pollinations，无需密钥）。证据：E14 几何断言，负向验证补充「气泡高度 ≤ 行高」后才抓到 |
| 2026-12-10 | 安装包 + 应用图标 | `DeskMate.iss` + `build-installer.ps1`（解析版本 → 构建 → windeployqt → 裁剪 251 项 → ISCC）。用户级安装、双语、卸载保留用户数据。**自启项不走 `[Registry]`**（Inno 会记进卸载日志并无条件删除），改由 `[Code]` 写入。证据：静默装后跑 `--selftest` 全 PASS；三种自启场景均通过 |
| 2026-12-13 | 文档门禁补反向校验（T-252） | `check-doc-sync [7]`：`docs/` 每份 md 必须被主手册引用。**查出的第一个孤儿是 `UI-DESIGN-SPEC.md` 自己**。证据：新建 `ZZZ-orphan-probe.md` → 点名且 exit 1 |
| 2026-12-13 | 对话四项能力（T-253~255） | 粘贴发图（剪贴板 URL 优先、4K 缩到 2048）、链接可点（`StyledText` 而非 `RichText`，防模型写 `<img src=file:///…>`）、AI 回复含图（`delta.content` 多模态数组原会静默变空串）。转义与协议白名单放 C++ 而非 QML——**安全边界必须能被断言覆盖**。证据：六项渲染安全子断言；该断言首跑即抓到「中文句号被粘进 href」 |
| 2026-12-13 | UI 规范脚本化门禁（T-256） | `check-ui-spec.py` R1~R8 零例外硬判，接入 4 个执行点。**零例外不列白名单**：例外清单会腐化（今天 4 处、三个月后 15 处）。R6 只禁裸字面量，`radius: width/2` 合法。证据：五条负向验证全做 |
| 2026-12-14 | 功能手册页（T-277） | `FeatureManual`（C++ 单一事实源，四分类）+ `FeatureManual.qml`。**飞书条目遍历 `feishuCapabilities()` 生成**——手册教的词与程序认的词天然同源。踩坑：`Flow` 是 Positioner（`Layout.*` 无效）、`ScrollView` 没有 `contentY`、注入的 context property 不能与 QML 根 `id` 同名。证据：六项断言 + 真图核对（抓到 2 个断言抓不到的缺陷） |
| 2026-12-15 | **形态大改版：删宠物，只剩主窗（T-286~289）** | 桌面不再有宠物，改常驻主窗 + 托盘驻留（关窗=收进托盘）。左侧导航 4 页，Loader 按需加载。托盘用 Win32 `Shell_NotifyIconW` 而非 `QSystemTrayIcon`（后者属 Widgets，+5.5MB）。删除：`PetEngine`(914 行)、`EmotionStateMachine`、`ui/assets/pet/`、`main.cpp` 2898→443 行。断言集 28→20 条。证据：E1~E20 全 PASS + `probe_shell_cmd.py` 21/21（含 4 条负向）+ 四页真图 |
| 2026-12-15 | 推送纳入门禁（T-290/291，D-71） | 「反复修连接问题」真因是**本机代理端口在漂**（一天内 12298→5279→12900），三种报错措辞同一个原因。新增 `find-proxy.py` 双重确认。`branch.ps1 -Action Merge` 成功后自动推送，`-NoPush` 须配理由。**推送失败不 throw**（分支已删、合并已成，抛异常会让人以为白干） |
| 2026-12-15 | 文档与代码事实对齐（T-292/293） | 根因：`gen-html-docs --check` 只验「HTML 是否现算」，**文案写错照样判一致**。修四类：断言编号复用、已删控件仍写成可用、数据在采但无界面出口、只有文案没有实现。新增 `audit-doc-refs.py` 机械列 6 类引用（靠注意力覆盖 44 份文档必然漏）。**查出真实功能缺口**：飞书配置界面完全无法触达 → J14 降级 |
| 2026-12-15 | 图片核对与归档（T-292 续） | README 首屏仍是「超人猫」`preview-final.png`。19 张截图 13 张旧形态，其中 `T-277-manual-reminder.png` 与 `-default` MD5 相同（当初并未真正切分类就按了快门，不算证据）。13 张 `git mv` 到 `screenshots/history/` + `README.txt` 逐张对照（**不直接删**：台账按路径引用，删了变静默死链）。`check-ui-spec.py` 由 `os.listdir` 改 `os.walk`：14→18 个 QML，四页零违规（证明是覆盖漏了，不是规范有问题） |
| 2026-12-15 | 删品牌迁移代码（T-294） | 推翻 T-293 的「四处必须保留」判断——其共同前提「存在需迁移的存量用户」**我从未核实过**。「将来会不会出问题」和「现在有没有用」是两个问题。顺带修一处误导注释：`doGet` 末尾写「旧版整块条目」，实际那是**所有 ≤`kMaxBlob` 值的唯一读路径**，照注释删会让短 token 立刻读不出。证据：编译通过 + E1~E20 全 PASS |
| 2026-12-15 | 安装包三个独立缺陷（T-295） | ① `AppId` GUID 与「灵宠」完全相同 → 装 DeskMate 会走「升级灵宠」路径；② 灵宠卸载漏下孤儿自启项，**每次开机弹错**；③ 卸载完成无条件 `MsgBox`，静默卸载被挂住（改 `if not UninstallSilent`，实测 4.2 秒）。另修正一条误判：Inno Setup 实际装在 `%LOCALAPPDATA%\Programs`，之前只查了 `Program Files` |
| 2026-12-15 | 构建脚本从未产出 Release（T-296） | `build.ps1` 在 Release 时不传 `CMAKE_BUILD_TYPE`，而 Ninja 沿用缓存里的 `Debug` → **一直产出 Debug exe**，只在 `windeployqt --release` 时炸（Debug exe + Release 插件 → QML 拒载 → 秒退）。修法：永远显式传 + 构建前比对缓存并与期望值校验（判据是「缓存里的值等于我传的值」，不是「我传了参数」）。安装包 14.7→13.96 MB |
| 2026-12-15 | 图标脚本改「只校验」（T-297） | `gen-icon.py` 从生成改为校验。`app.rc` 原注释写「由脚本生成，不要手工替换」，图标改由外部 AI 接手后这句会**主动误导人**。图标接入暂缓（用户：别的 AI 还在生成）。证据：对当前 7 档能正确报出缺 20/40/96 三档 |
| 2026-12-15 | 交付物口径改为「build-ninja 最新」（T-298） | 用户：不用每次打安装包，只需 `build-ninja` 产物最新。DoD 增加该条；安装包仅发版时打（D-72）。新增 `check-doc-facts [6][7]`（版本号 / 候选需求条数），篡改后 exit 1 |
| 2026-12-18 | 界面文案 key 化（T-995） | 12 个 QML 文件 134 处中文/qsTr + 7 个 C++ 文件 28 处界面字全部改为按 key 取 `ui/assets/translate.json`（149 条：116 中文 + 5 英文/URL 占位串 + 28 C++ 界面字）；新增 `interfaces/TextBridge`（tr 上下文/C++ 静态入口）+ 门禁 T1~T5 `check-text-id.py` + 断言 E63；`check-ui-spec.py` R1 排除文案 key；B14 自测隔离收进 `DataPaths::enableSelfTestIsolation()`。证据：门禁负向三验必红 + E63 PASS + `check-deps.py` 通过 |
| 2026-12-18 | 模型回复多格式渲染 + 技能菜单滚动固定高度（T-996） | 新增 `integration/MarkdownRender`（仅 QtCore 纯函数：白名单标签、原始 HTML 转义、永不 `<img>`、链接仅 http/https 经 `isSafeExternalUrl`）；消息结构增 `format`（markdown/plain，assistant 缺省 markdown、旧历史现算兼容、未知回退 plain、复制/上下文用原文）；`ConversationExtension` 增 `renderMessageHtml/renderStreamingHtml/openExternalLink`；`ChatPage` 气泡/流式 RichText + 链接白名单，`/` 技能菜单改固定最大高度（`skillRowH:64`、`skillMaxRows:6`）+ 内部 `ScrollArea`（`skillMenuScroll`）可滚可回顶；`ThemeTokens` 增 md* 令牌、`translate.json` 增 `#000459`；诊断 `skill-menu-state` 补几何字段 + 新增 `skill-scroll <y>`；断言 E64 + 单测 46 passed + `tools/test/verify_markdown_render.py`。证据：E64 三部分 PASS + 64 PASS/0 FAIL + preflight 全绿 |
| 2026-12-21 | 站点读搜能力增强（T-997） | 新增 `integration/SiteSearchFormat`（仅 QtCore 纯函数：`cleanSiteText` 去高亮/实体/零宽、`formatSiteSearchJson` 识别 `results[].content` 与 `items`、相对链接补全、非列表回退原文、`siteSearchHitsToText`、`resolveSiteScheme`、`expandSearchUrl`、`expandSiteApiTemplate` 含 `{param:name}/{seg:N}/{title}`）；`core/SettingsStore` 导出 `normalizeWebHost`，站点元数据键统一规范化，设置 v2→v3 迁移规范化键+提取显式协议入 `webSiteSchemes`+旧凭据键备忘（幂等）；`WebReadExtension` 启动搬迁旧凭据键、`search_site` 净化输出、`fetch_url` 兼容 `results[].content` 与 `{param:name}`、登录墙/302/空壳页追加「读取 API 模板」引导（`TextCatalog::kLoginWallApiHint`/`kSearchMoreNote`）；`web-state` 增 `tokenHosts` 诊断（不含令牌值）；`translate.json` `#000064`/`#000065` 文案订正；断言 E65 + 单测 56 passed + `tools/test/verify_site_search.py`。证据：E65 PASS + 65 PASS/0 FAIL + verify 全过 + 真实站点只读实测 + preflight 全绿 |
| 2026-12-21 | 站点模板配置迁入规则目录规则文档（T-998） | 新增 `core/SiteTemplateDoc`（仅 QtCore 纯函数：规则目录固定文件 `站点模板规则.md`，`<!-- -->`/独立行 `//`、`#` 注释剥离，```` ```json ```` 围栏或裸写 JSON，顶层 `sites` 包装或直接 host 映射，对象项 `apiTemplate`/`searchTemplate`/`scheme` 与简写 `api`/`search`、字符串简写，host 归一，坏 JSON/结构不完整报 error）；`SettingsStore` 模板来源改为规则文档（启动/按 mtime+大小惰性重读、`webSiteScheme` 回落文档 `scheme`、`siteTemplateDocState()` 诊断态、删除模板 setter、`kSchemaVersion=4` 迁移删旧 `webApiTemplates`/`webSearchTemplates`）；`CommandChannel` 删 `web-api-set`/`web-search-set`、`web-state` 增 `siteTemplateDoc`；`WebReadExtension::initialize()` 启动加载；`RulesExtension::match_rule` 排除模板文档；`SiteTokenCard.qml` 去「高级选项」整块、`translate.json` 150→141 条；`TextCatalog`/`SiteSearchFormat`/`AppCore` 引导话术指向规则目录「站点模板规则.md」；断言 E66 + 单测 62 passed + `verify_site_search.py`/`verify_web_search.py` 改规则目录临时文档；用户规则目录已放置 `站点模板规则.md`（仓库内无）。证据：E66 PASS + 66 PASS/0 FAIL + 单测 62 passed + verify 全过 + 实机 web-state 读到真实规则文档 + preflight 全绿 |
| 2026-12-21 | 对话列表性能与体验优化（T-999） | 分页窗口（容量 500/首屏 30/分页 25）+ 新 `ConversationMessageModel` 增量模型 + 渲染缓存；`ScrollArea` 初置底/nearTop/锚点补偿 + `AppScrollBar` 可见策略（`thumbOpacity`）；`ChatPage` 分页/日期分隔/时间/思考工具折叠卡片/每次进入置底；`AppShell` 优先可见实例 + `CommandChannel` 5 诊断命令；断言 E67；文案 148 条。证据：`selftest.ps1 -Full` E1~E80 全 PASS 退出码 0 |
| 2026-12-22 | 多会话管理（T-914） | `ConversationExtension` 会话实体（`sessionList`/`activeSessionId`/`activeSessionTitle` 、`newSession/switchSession/renameSession/deleteSession/searchSessions`）+ 懒加载（只常驻元数据，正文按 `conversations/sessions/<id>.json` 按需读，仅激活会话进 `m_history/m_allRows/m_model`）；`conversations/index.json` 元数据索引、`conversation.json` 保留为配置与旧单会话迁移源（先备份 `.bak` 迁为「默认会话」、幂等）；`cancel()` 先作废请求号再通知客户端（生成中切换保留已得部分）；`DataPaths` 增 `conversationsDir/conversationsIndexFile/conversationSessionsDir` 且 `relocate` 递归搬 `conversations`；新增 `ChatSessionPanel.qml`（方案 A：更多菜单「会话列表」→ 左侧滑出面板，新建/搜索/列表/重命名弹窗/删除确认/空态）+ 更多菜单 132×44→132×78；`AppShell` 诊断字段与 7 个会话钩子、`CommandChannel` 14 个会话命令、`translate.json` 162→182 条；断言 E70（TRIGGERS[70]）；E1~E80 全 PASS 退出码 0 |
| 2026-12-22 | 对话附件拖放与粘贴、图片上限10张、时间角标与read_file分段（T-1000） | 消息时间角标与日期分隔同规则（今日/昨天/同年/跨年）且 `dateLabel/dateText` 不变；图片上限 4→10 张、输入区高度自适应；`read_file` 支持 `offset/limit` 分段（单次 1MB 上限、256KB 软上限）并对 docx/xlsx/pptx/pdf 如实拒绝；`ChatPage` 增 `DropArea` 与待发区（图片≤10、附件≤20），拖放/粘贴本地文件与文件夹：文本/代码类嵌入上下文（64KB 软上限）、图片走 `images` 通路、文件夹只给路径、docx 等只落 `files` 路径引用并在气泡渲染 `bubbleFiles_<index>` chip；`ConversationMessageModel` 新增 `msgFiles` role；断言 E71，translate 185 条；E1~E80 全 PASS | ✅ 通过（T-1000/D-119） |

### 4.2 断言集的两次重写（追溯用）

| 时点 | 编号范围 | 说明 |
|---|---|---|
| 2026-12-13 前 | 旧编号集（宠物期，已废弃） | 编号随功能堆叠，包含情绪叠加态、帧动画、拖拽跟手、点击穿透、皮肤、尺寸、气泡/菜单窗几何等 |
| 2026-12-15（T-288） | **E1~E20** | 缩减并重写。消失的 8 条只对宠物有意义；替代覆盖是「用户每天会用到的动作」一条没少（窗口托盘/页面切换/待办往返/提醒往返） |
| 2026-12-15（T-917） | **E21~E24** | 窗口图标/任务栏可见/托盘图标尺寸 |
| 2026-12-16（T-934） | **E25** | 完成待办触发任务完成通知（总线真链路） |
| 2026-12-16（T-948） | **E26** | 可观测性基建：崩溃处理器已装+默认日志通道就绪 |
| 2026-12-16（T-946） | **E27** | 任务查询真链路：我有什么任务→程序列任务 |

> ⚠ **翻阅旧记录时注意**：宠物期旧编号集（超出当时 E20 的部分）已全部废弃，与现在的
> `E<n>` **指向完全不同的东西**。`check-doc-sync.py` 现同时校验 `TASKS.md` 与
> `DELIVERY.md` 的引用不越界（2026-12-15 补，此前只查 DELIVERY，TASKS 里 6 处越界一直没被发现）。

### 4.3 已撤销的方向（保留结论，避免重做）

| 方向 | 结论 | 为什么推翻 |
|---|---|---|
| 工时计算（T-230，`core/WorkHoursCalculator`） | **已撤销，代码全删** | D-32：把用户私人口径（午休 11:45–13:00、周均÷天数×5、差额 9.3×天数）硬编码进产品。产品职责是「连得上 + 查得到 + 说得清」，**口径由用户当场交代，模型不得假设** |
| 借本机 `lark-cli` 授权（T-232 初版 `LarkCliBackend`） | **已删** | D-33：lark-cli 是 WorkBuddy 装的，DeskMate 要分发给别人的机器上不会有它。改为 `FeishuOAuthBackend` 自己完成 OAuth |
| 备用通道（额度用尽自动切计费接口） | **整体删除** | 免费通道额度用尽时只给一句中文提示，不擅自产生费用 |
| 宠物形态（T-288 前的一切） | **整体删除** | D-67：换产品形态，不是加功能。代码与素材一并删除，不是隐藏 |

### 4.4 沙箱内无法执行的部分（如实登记，不记为"已通过"）

`tools/e2e_test.py` 需自行拉起 GUI 进程并注入输入，而**开发沙箱禁止**
`subprocess.Popen` / `Start-Process` / `Start-Job`。以下用例只能在普通 PowerShell 跑一次：

```powershell
cd F:\桌面宠物
python tools\test\e2e_test.py                 # 全部，约 30 秒；报告写 e2e-report.json
python tools\test\e2e_test.py --only C3,G3      # 退出/单实例类
python tools\test\e2e_test.py --only I4,I5     # 跨进程持久化类
```

退出码：0=全 PASS；1=有 FAIL（产品缺陷）；2=有 SKIP（SendInput 被拒，非产品缺陷）。
沙箱内已完成的替代覆盖：B1/B2/C4/C3/G3 的进程内断言（`--selftest` E1~E5）。
**e2e 实测**：`e2e-report.json` 9 行全 PASS（C3/G3/H1/H2/H3/I4×2/I5×2），用户已在沙箱外执行。
| 2026-12-25 | 对话防死循环：流式复读熔断+伪工具调用识别纠偏+请求体护栏+原生tool_calls探针+同签名熔断（T-1033） | `ConversationFormat` 新增 `detectRepeatTail`/`looksLikePseudoToolCall`/`canonicalJsonArgs`/`toolCallSignature`；新 `features/conversation/ConversationLoopGuard.cpp` 承载 `onDelta/onFinished`（流式复读命中即中止不落盘、伪工具调用一次纠偏/再犯提示 vLLM 启动参数）；`ToolLoopController` 同签名第 3 次熔断 `repeat`（继续清计数）；`OpenAiLlmClient` 请求体护栏三参+不支持自动降级一次；`ConnProbe` 两步探针并持久化 `toolCallsSupported`（-1/0/1）；`TextCatalog` 新增 8 条文案、`translate.json` `#000570`；`CommandChannel` 透出 `toolLimitReason`/`toolCallsSupported`；断言 E81/E82，E69/E74 改判；单测 85；E1~E82 全 PASS | ✅ 通过（T-1033/D-138） |
| 2026-12-25 | 修复空闲超时误报：请求完成后残留计时器幽灵失败+真实卡住字数错误+id<=0 守卫+探针被打断复位（T-1034） | 根因四层：`onFinished` 收尾解析重启空闲计时器（正常结束必残留 30s 误报失败，文案字数取上一条）；超时 lambda 先 cancel 后判空致真实卡住永远报 90 秒首字文案；`requestId==0` 双 0 命中漏进对话页并写坏 `conn-state.json`；启动探针被新对话 cancel 掐断后状态永不清零卡「正在检查…」。修：`parseReadyRead(bool armIdle)`、超时 lambda 快照 id/字数、`cancel()` 恒停表清态、对话层/`ConnProbe` 统一 `requestId<=0` 拒绝、`ConnProbe::abortCheck()` 探针复位、测试注入 `setIdleTimeoutsForTest`；断言 E83；单测 85；E1~E86 全 PASS | ✅ 通过（T-1034/D-139） |
| 2026-12-25 | 文档正文抽取（docx/xlsx/pptx/pdf）+ 飞书云文档/知识库正文搜索（T-1035） | 新增 `integration/DocumentText.*` 真抽取四类文档正文（ZIP/inflate 自实现、PDF 文本流与 ToUnicode），`read_file` 文档分支按字符分段并如实报旧版/加密/扫描件/损坏；新增 `integration/FeishuDocSearch.*` 与 `docsearch` 能力，`POST /open-apis/search/v2/doc_wiki/search` + `only_title:false` 正文检索、剥高亮、缺词反问、权限指引、结果入上下文；断言 E84/E85；单测 98；E1~E86 全 PASS | ✅ 通过（T-1035/D-140） |
| 2026-12-25 | 推理型模型长任务被单轮输出上限截断修复：请求体去 max_tokens + finish_reason=length 分流 + 残缺工具调用不执行（T-1036） | 根因：`OpenAiLlmClient` 请求体 `max_tokens=4096` 同时限制推理型模型的思考+正文，长任务思考撞上限 → 服务端 `finish_reason="length"` 截断，而客户端从不读该字段，导致思考-only 被误报 `kReasoningOnly`「换个模型」、半截内容落盘、残缺工具调用照常执行；修：去 `max_tokens`（保留两惩罚 + 400 降级一次）、记 `m_finishReason`、截断四类分流（思考截断/空正文截断/半截正文附说明/残缺工具调用不执行）、新增 4 条文案；E81 改判 + 新增 E86；单测 98；E1~E86 全 PASS | ✅ 通过（T-1036/D-141） |
| 2026-12-28 | 本地命令与文件读取五处缺陷修复：待办提参 id / 写入文件裸文件名 / 空文件读取 / 大文档续读 / 工具压制不残留（T-1037） | 5 条缺陷全部核实属实：`AppCore` 待办提参 `name` 误写 `"nl"` 致 `/完成待办`、`/删待办` 本地命令必失败（改 `id`）；`extractArgs` 的 `path` 只认绝对路径致 `/写入文件 报告.txt 你好` 取不到裸文件名（新增 `kind="file"` + `write_file` 改用）；`read_file` 文本分支 `offset>=total` 对 0 字节文件误报越界（返回空内容）；文档分支抽取写死 256KB 致大文档续读永远越界（`maxBytes=0` 不截断、完整字符数切片）；`m_suppressTools` 只在纯文本分支重算导致跨消息残留（移到公共路径）；E87 五组 + 单测 100；E1~E87 全 PASS | ✅ 通过（T-1037/D-142） |
| 2026-12-30 | 上下文治理：长对话历史预算裁剪＋较早消息摘要压缩（T-1038） | 新增 `integration/ContextBudget.*` 纯函数（默认 20 条/12000 字符/单条 3000/摘要 1200，最近一条硬豁免），`buildContext()` 改为全量历史 + 预算治理，被丢弃的较早消息压成规则摘要并入首条 system；单测 8 槽、E88、E1~E90 全 PASS |
| 2026-12-30 | 错误分型与可操作建议：16 类错误分类 + 每类主提示与可操作建议 + 错误条两行展示（T-1039） | `integration/LlmErrorText.*` 扩为 16 类 + 分类纯函数（HTTP 码/网络错误枚举/原文关键字）；`ILlmClient::errorClassified` 结构化信号；`ConversationExtension` 记录 `lastErrorAdvice` 并按类别启动限流冷却；`ChatPage` 错误条显示「主提示 + 换行 + 建议」；`TextCatalog` 新增主提示与建议 key、首字超时/中途停住迁入；新增 E90 与 2 槽单测；全量 E1~E90 PASS。 |
| 2026-12-30 | 工具循环哨兵：九类模型异常守卫回归矩阵 + 聚合断言 E89（T-1040） | TESTING 新增 2a-5「工具循环哨兵回归矩阵」九行（流式复读/伪工具调用/同签名重复/轮次上限/请求体参数降级/原生函数调用探针/空闲超时误报三态/推理截断四类/工具压制残留，逐行标触发条件、守卫代码位置、既有用例与缺口）；新增 **E89** 聚合断言（隔离保存根 + 假模型客户端，一次跑完九类最小复现，逐项输出 `[哨兵 n/9] PASS/FAIL`，任一失效即红）；补齐缺口：复读阈值边界与熔断不落盘、伪调用再犯关键词与每轮复位、同签名不同参数不计数与继续后清零、20 轮上限继续后上下文 42 条完整、二次 400 不再重发、探针支持/不支持两态、空闲超时三态与 id≤0 守卫、截断四类、工具压制连续序列；不改产品行为；全量 E1~E90 PASS。 |
