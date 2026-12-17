# DeskMate

> 一个 Windows 桌面办公助手。常驻主窗 + 托盘，左侧导航四页：对话、待办、功能、设置。
> 定位是**办公助手**，已接入 AI 对话与飞书查询。

![DeskMate 主窗](docs/design/screenshots/T-286-shell.png)

<sub>真图由 `tools/test/capture_shell.py` 从进程截取。四页见 `docs/design/screenshots/T-286-shell-{chat,todo,features,settings}.png`。</sub>

## 它现在能做什么

| 能力 | 说明 |
|---|---|
| **常驻主窗 + 托盘** | 关窗收进托盘不退出，点托盘图标唤回；重复启动不会开出第二个（会把已开的唤到前台） |
| **四页导航** | 对话 / 待办 / 功能 / 设置，切页保留各自状态 |
| **AI 对话** | 流式逐字回复、多行输入（Enter 发送 / Shift+Enter 换行）、一键回到最新、右键清空/复制、消息可拖选复制、Ctrl+V 贴图（最多 4 张可撤销）。在设置页填地址 / 模型 / 密钥即可用自己的 OpenAI 兼容接口，密钥只存 Windows 凭据管理器 |
| **听得懂相似说法** | 「读一下 / 打开 / 看看 / 瞧一眼 这个文件」都命中同一能力；「我不想读文件」「读取文件是什么意思」不会被当成执行指令；「再读一遍」「换另一个」接上下文；没听懂时给最接近的技能与真实示例 |

| **网页直读（给链接就抓）** | 把网页链接发给它，直接抓正文交给 AI 分析，不花搜索服务的钱。设置页「联网查询」开关**默认关**；白名单可配多条域名（含子目录）；全网模式另有开关且每日限额。GitLab/GitHub/Confluence 等需登录的站按域名配令牌即可读（令牌只存 Windows 凭据管理器）。登录墙/空壳页/断网如实报，不编内容 |
| **直接说需求就行** | 不用先选技能。把要做的事说清楚，它自己选对应能力并执行；输入 `/` 只是**可选浏览**（看有哪些能力、真实示例）。读文件/查飞书这类取数，原始数据交给 AI 分析，给你的是**结论而不是 JSON 或原始表**；建/完成/删待办这类动作直接回执确定结果 |
| **本地技能（无需配置 AI）** | 输入 `/` 弹技能菜单：读取文件、列出目录、设提醒、查任务。命令词是独立标签（整体删除、参数占位提示、缺参标黄），每条技能带说明与真实示例 |
| **越用越准** | 确认过的说法记进本机学习表，下次同表述直接命中；说「不对」即纠正。学习表只存本地 |
| **飞书直查（授权即用）** | 授权一次后，对话里直接问**考勤打卡、待办、日程**，或输入 `/查飞书`。数据由程序直接列出，不经模型转述；未授权时给设置页引导，不编数据。**考勤只能查到昨天**（当天数据尚未同步），查「本月」时会把区间收到可查范围并**明确标出取不到的天**，不静默少算。**不内置工时算法**——要算工时，在对话里告诉它规则；没说它会先问。配置入口在设置页：填 App ID / Secret → 连接 → 浏览器授权 |
| **待办提醒** | 待办页加「30 分钟后提醒我喝水」，到点顶部弹横幅，可「完成」或「稍后」；重启后未到期的不会丢。对话里也能查全部待办、标完成、删除（`/查待办`、`/完成待办`、`/删待办`） |
| **设置页** | 分组卡片；任务通知 / 开机自启 / AI 接口即改即生效。「检查连接」会真发一次最小请求并显示结果与时间 |

## 怎么运行

**日常就用这个**——保证产物与源码一致后直接跑：

```powershell
.\tools\dev\build.ps1
build-ninja\bin\DeskMate.exe
```

**安装包**（`dist\DeskMate-Setup-<版本>.exe`，用户级安装、无需管理员）：日常不每次打包，只保证 `build-ninja\bin\` 最新（D-72）。需要时：

```powershell
.\tools\dev\build-installer.ps1              # 构建 + 部署 Qt 运行库 + 打包
.\tools\dev\build-installer.ps1 -SkipBuild   # 只改安装脚本时跳过编译
```

需要先装 [Inno Setup 6](https://jrsoftware.org/isinfo.php)（`winget install --id JRSoftware.InnoSetup --exact`）。
**卸载**：开始菜单「卸载 DeskMate」或 Windows 设置 → 应用。卸载只删程序，**设置与待办数据保留在** `%USERPROFILE%\.workbuddy\`（完成时会弹窗告知路径）。

**从源码构建**：Qt 5.15.2（msvc2019_64）、VS2019、Windows SDK 10.0.22621.0、CMake ≥ 3.21。在 "x64 Native Tools Command Prompt for VS 2019" 中：

```powershell
cmake -S . -B build-ninja -G Ninja -DCMAKE_PREFIX_PATH="F:\Qt\5.15.2\msvc2019_64"
cmake --build build-ninja --target DeskMate
F:\Qt\5.15.2\msvc2019_64\bin\windeployqt.exe build-ninja\bin\DeskMate.exe --qmldir ui\qml --no-translations
```

环境排错见 [AI 工作指南](AI_WORK_GUIDE.md)。

## 当前状态

| 维度 | 状态 |
|---|---|
| 版本 | v0.4.0（常驻主窗形态；AI 对话文字+贴图可用；意图匹配与本地技能可用；飞书查询可用、配置入口在设置页、缺日期先反问） |
| 自动化验证 | `--selftest` 进程内断言 **E1~E49 全 PASS**，退出码 0 |
| 交付项 | 103 项功能条目：89 项完全自动化通过；2 项 🤖 待沙箱外执行（见 [交付清单](docs/test/DELIVERY.md)） |
| 安装包 | 约 13.96 MB，已验证完整安装→启动→自测→静默卸载闭环。`dist/` 不入库，默认是空的 |
| 已知缺陷 | 见 [TASKS.md](docs/dev/TASKS.md) 缺陷节（`sp.py status` 可看分布）；安装包未做代码签名（SmartScreen 会提示"未知发布者"） |

**日常怎么测**（分级方案见 [研发流程 · 自测分级](docs/dev/WORKFLOW.md#自测分级d-89--t-971-重写源-t-221)）：

```powershell
python tools\dev\plan-tests.py        # 按本次改动+注册表推导必跑集
.\tools\dev\selftest.ps1              # 常规提交：自动定向（A 档恒跑+按改动触发，环境当日摊销，约 6-8s）
.\tools\dev\selftest.ps1 -Quick       # 日常改完就测（跳过环境，约 5s）
.\tools\dev\selftest.ps1 -Full        # 串行区/架构变更/发版：E1~E49 全量+环境实跑（约 17s）
```

**底线（D-89）：不删守有效契约的断言**——A 档核心契约（18 条）任何模式都跑；分级砍的是重复执行与无关断言的执行。死测试可凭退役登记正常删除。

## 文档地图

**完整文档地图只有一份**：[AI 工作指南 · 接手阅读顺序](AI_WORK_GUIDE.md#〇接手阅读顺序必读按此顺序)，顺序即优先级，不在别处维护第二份。

您（用户）通常只需要这三处：

| 你想知道 | 看这里 |
|---|---|
| 每个功能是什么、怎么用 | [功能介绍.html](功能介绍.html)（脚本生成，勿手改） |
| 接下来做什么、哪些等您拍板 | [需求路线图.html](需求路线图.html)（脚本生成，勿手改） |
| 有没有需要您出面的事 | [待您处理](docs/todo/待您处理.md) |

## 目录结构

```
├── README.md             ← 唯一的人读入口
├── 功能介绍.html          ← 每个功能是什么（gen-html-docs.py 生成）
├── 需求路线图.html        ← 接下来做什么（同上）
├── 流程图/               ← 研发全流程图（gen-flowchart.py 生成，index.html 直达）
├── app/                  程序入口
├── core/                 内核：生命周期、主窗外壳、设置、能力总线（CapabilityBus）
├── platform/             Windows 平台集成：置顶、自启、单实例
├── interfaces/           扩展契约
├── integration/          集成层：大模型 / HTTP / 凭据 / 调度 / 飞书连接器
├── features/             功能模块：workbuddy / todo / conversation / feishu / manual（能力表数据源）
├── ui/                   QML 视图与设计资产（qml/pages/ 为主窗四页）
├── installer/            DeskMate.iss（Inno Setup）
├── dist/                 安装包输出（不入库）
├── tools/dev/            开发脚本 + 提交门禁（hooks/）
├── tools/test/           测试脚本与模拟数据
└── docs/
    ├── DIRECTIVES.md     指令台账（为什么是现在这样）
    ├── design/           UI 设计规范（唯一视觉事实源）
    ├── dev/              路线图 / 任务表 / 需求池 / 架构 / 流程
    ├── handoff/          对外交接书（交给外部 AI，自包含）
    ├── test/             交付清单 / 测试指南
    └── todo/             待您处理（只有用户能做的事）
```

## 参与开发

开始前先读 **[AI 工作指南](AI_WORK_GUIDE.md)**——**唯一入口文档**，项目全貌、铁律、流程、常见坑、用户边界都在里面。**把项目交给新 AI 时只需发这一份。** 它是**自包含**的：当前状态（任务数/交付条目/代码规模/版本号）也在其中，无第二份副本可读。

四条硬规矩：**交付前必须自验**（自动化，不留人工测试）、**需求只在任务表维护一次**、**交付即推送 GitHub**（合并到 main 自动推，D-71）、**规则必须带执行点**（能自动检查的已做成提交门禁，不靠记忆）。

---

代码仓库：https://github.com/WangylOrUndertaker/DeskMate