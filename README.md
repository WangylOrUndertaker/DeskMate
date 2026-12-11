# 灵宠 Spirit Pet

> 一个 Windows 桌面办公助手。当前以桌面宠物的形态陪伴你工作：展示 WorkBuddy 任务进度、任务完成时提醒你、有情绪可互动。
> 产品定位是**办公助手**，桌面宠物是它的第一种表现形态；后期会连接飞书等办公系统，提供消息提醒、待办提醒等能力。

![灵宠预览](preview-final.png)

## 它现在能做什么

- **桌面悬浮**：透明窗口、始终置顶、任务栏无图标，可拖动并记住位置；重复启动不会出现第二只
- **卡通猫形象**：逐帧图片渲染（3 套皮肤各有一套完整序列帧，素材在 `ui/assets/pet/`），三档大小；有呼吸、敲键盘、打哈欠、庆祝等八种动画。橘猫皮肤为**超人猫**造型（红蓝战衣、胸口猫爪盾牌、披风随动作飘动）
- **和它聊天（AI 对话）**：右键 →「打开对话」弹出对话卡片，流式逐字回复、支持多行输入、微信式消息滚动。**默认走内置免费通道，装好即用、不需要密钥**；想用自己的接口就在设置页打开开关、导入配置文件
- **连飞书查东西**：右键 →「打开设置」→「飞书接入」→ 填员工号 → 点「连接飞书」，或在对话里直接说"查一下我上周的打卡"。**不需要填密钥、不需要去飞书后台申请权限、不需要扫码**（沿用你机器上已有的飞书登录态）。目前能查**考勤打卡、待办、日程**三类；查不到时会说清是没连、没权限还是网络问题。**注意：它不内置任何工时算法**——你要算工时，在对话里把规则告诉它，它按你说的算；你没说规则它会先问，不会自己假设一套然后给你一个看起来很准的数字
- **任务联动**：读取 WorkBuddy 任务进度，气泡显示任务名与进度环；任务完成时弹系统通知并庆祝
- **待办提醒**：告诉宠物"30 分钟后提醒我喝水"，到点弹出气泡与系统通知；重启后未到期待办不丢失（办公助手 M3 第一步）
- **情绪系统**：空闲 / 工作中 / 困倦 / 入睡自动切换，平时会呼吸、眨眼、摇尾巴；被点击时弹跳，被拖拽时有即时反应
- **设置面板**：分组卡片式布局；换肤、尺寸、全屏自动隐藏、任务通知、开机自启、AI 接口，即点即生效
- **两个子窗口都能拖动**（设置页/对话页无系统标题栏，按住页头拖动；子窗口缩放尚未修复，见 [待您处理](docs/todo/待您处理.md)）

## 怎么运行

### 方式一：安装包（推荐）

运行安装包 `dist\SpiritPet-Setup-<版本>.exe`，按向导安装即可。默认装到当前用户目录（不需要管理员权限），可勾选开机自启与桌面快捷方式；卸载时不会删除你的设置和待办数据。

要生成安装包，在项目根目录执行（需要先装 [Inno Setup 6](https://jrsoftware.org/isinfo.php)，`winget install --id JRSoftware.InnoSetup --exact`）：

```powershell
.\tools\dev\build-installer.ps1          # 构建 + 部署 Qt 运行库 + 生成安装包
.\tools\dev\build-installer.ps1 -SkipBuild   # 只改了安装脚本时，跳过编译直接重新打包
```

### 方式二：直接运行已构建版本

```powershell
build-ninja\bin\SpiritPet.exe
```

### 方式三：从源码构建

环境要求：Qt 5.15.2（msvc2019_64）、Visual Studio 2019、Windows SDK 10.0.22621.0、CMake ≥ 3.21。

```powershell
# 在 "x64 Native Tools Command Prompt for VS 2019" 中执行
cmake -S . -B build-ninja -G Ninja -DCMAKE_PREFIX_PATH="F:\Qt\5.15.2\msvc2019_64"
cmake --build build-ninja --target SpiritPet
F:\Qt\5.15.2\msvc2019_64\bin\windeployqt.exe build-ninja\bin\SpiritPet.exe --qmldir ui\qml --no-translations
build-ninja\bin\SpiritPet.exe
```

详细的构建说明、环境排错（MSVC 环境变量、代理变量冲突等）见 [AI 工作指南](docs/dev/AI_WORK_GUIDE.md)。

## 当前状态

| 维度 | 状态 |
|---|---|
| 版本 | v0.3.0（桌面宠物 P0 已交付；办公助手基座 M1 已完成；待办提醒 M3 已起步；**AI 对话已上线**；**飞书连接与通用查询已上线**） |
| 安装包 | `dist\SpiritPet-Setup-0.3.0.exe`（约 13.8 MB，已裁掉全部 3D 组件） |
| 自动化验证 | `--selftest` 五步 + 进程内断言 E1~E21 全部通过，退出码 0 |
| 测试耗时 | 完整自测 ~52s（提交前/每天）；日常改动可用 `-Quick` 只跑行为断言 ~22s，再省可用 `-Quick -SkipHeavy` ~15s |
| 交付项 | 59 项功能条目：49 项完全自动化通过；10 项标注 🤖（其中 4 项已有进程内断言、另需真实输入注入复核；5 项仅 E2E 可验；1 项为飞书真实查询，需正常桌面会话），待沙箱外执行 |
| 已知缺陷 | 见 [交付清单](docs/test/DELIVERY.md) 第三章（1 项：QML 缓存；另安装包未做代码签名、子窗口缩放待定） |

**日常怎么测**（改了代码不想等全套时）：

```powershell
python tools\dev\plan-tests.py        # 按本次改动自动推导该测哪些断言，并给出可复制的命令
.\tools\dev\selftest.ps1 -Quick       # 只跑行为断言（约 22s，跳过 3 项环境检查）
.\tools\dev\selftest.ps1 -Quick -SkipHeavy   # 再跳过已稳定的皮肤/尺寸切换段
.\tools\dev\selftest.ps1              # 完整（约 52s），提交前/每天一次
```

分级只砍"环境类检查"的重复执行，**行为断言 E1~E21 在任何模式下都完整执行**；
`-SkipHeavy` 只跳过用户明确判定稳定的皮肤/尺寸切换，且日志会标注"已跳过"，不会假装通过。
详见 [测试指南](docs/test/TESTING.md) 第 2 节。

> 想快速了解产品？打开 [功能介绍.html](功能介绍.html)（每个功能是什么、怎么用）和 [需求路线图.html](需求路线图.html)（接下来要做什么）——两份页面由项目数据源自动生成，始终与代码状态一致。

## 文档地图

| 你想了解… | 看这里 |
|---|---|
| **每个功能是什么、怎么用**（人读） | [功能介绍.html](功能介绍.html) |
| **接下来要做什么、哪些在等我拍板**（人读） | [需求路线图.html](需求路线图.html) |
| **产品要做什么、优先级如何** | [路线图 ROADMAP](docs/dev/ROADMAP.md) · [任务表 TASKS](docs/dev/TASKS.md) |
| **某条需求的具体定义与验收标准** | [需求池 docs/dev/requirements/](docs/dev/requirements/) |
| **做完了没有、怎么证明** | [交付清单 DELIVERY](docs/test/DELIVERY.md) |
| **怎么测试** | [测试指南 TESTING](docs/test/TESTING.md) |
| **代码怎么分层、模块怎么解耦** | [架构设计 ARCHITECTURE](docs/dev/ARCHITECTURE.md) |
| **研发流程（需求→评审→开发→测试→提交）** | [研发流程 WORKFLOW](docs/dev/WORKFLOW.md) |
| **每个阶段谁做什么、什么时候需要我出面** | [流程检查清单 PROCESS-CHECKLIST](docs/dev/PROCESS-CHECKLIST.md) |
| **有没有需要我处理的事** | [待您处理](docs/todo/待您处理.md)（只有您能做的事：同步 GitHub、沙箱外测试、需要拍板的决策） |
| **要交给外部 AI 做视觉改造** | [UI 精修交接书（第二轮）](docs/handoff/T-218/交接书-设置页对话页UI精修.md)（设置页/对话页控件、页头、气泡、输入区，功能不变）<br>[视觉改造交接书（第一轮，已完成）](docs/handoff/T-215-T-216-视觉改造交接书.md)（T-215 图片素材化 + T-216 设置页初版） |
| **AI 接手项目要读什么、遵守什么** | [AI 接手总纲](docs/handoff/AI-接手总纲.md)（**接手第一份读这个**：项目全貌、当前状态、流程、测试、边界、已知坑、一键命令）<br>[AI 工作指南](docs/dev/AI_WORK_GUIDE.md)（18 条铁律 + 编码规范 + 环境排错） |
| **用户下达过哪些指令、为什么是现在这样** | [指令台账 DIRECTIVES](docs/DIRECTIVES.md) |

## 目录结构

```
├── README.md                 ← 本文件，唯一的人读入口
├── 功能介绍.html              ← 每个功能是什么、怎么用（由 gen-html-docs.py 自动生成）
├── 需求路线图.html            ← 接下来要做什么（由 gen-html-docs.py 自动生成）
├── CMakeLists.txt
├── app/                      程序入口
├── core/                     内核：生命周期、情绪、设置、事件总线
├── platform/                 Windows 平台集成：置顶、穿透、自启、单实例
├── interfaces/               扩展契约
├── integration/              集成层：大模型（OpenAI 兼容流式）/ HTTP / 凭据 / 调度 / 飞书连接器（lark-cli 后端，可替换）
├── features/                 功能模块：pet（宠物本体）、workbuddy（任务联动）、todo（待办提醒）、conversation（AI 对话）、feishu（飞书查询装配）
├── ui/                       QML 视图与设计资产（assets/ 含应用图标 spiritpet.ico 及其生成脚本产物；assets/pet/ 含桌宠逐帧动画素材与生成脚本）
├── installer/                安装包定义：SpiritPet.iss（Inno Setup 脚本）+ 简体中文语言文件
├── dist/                     安装包输出目录（由 build-installer.ps1 生成，不入库）
├── tools/dev/                开发脚本：构建、打包、图标生成、分支、同步、新建任务、规则校验、提交门禁（hooks/）
├── tools/test/               测试脚本：E2E 黑盒测试、模拟数据
└── docs/
    ├── DIRECTIVES.md         指令台账
    ├── dev/                  开发文档（路线图 / 任务表 / 需求池 / 架构 / 流程 / AI 指南）
    ├── handoff/              对外交接书（交给外部 AI / 外包的任务书，自包含）
    ├── test/                 测试文档（交付清单 / 测试指南）
    └── todo/                 待您处理（只有用户能做的事：同步 GitHub / 沙箱外测试 / 拍板）
```

## 参与开发

无论是人还是 AI，开始前请按 [AI 工作指南](docs/dev/AI_WORK_GUIDE.md) 的"接手阅读顺序"把该读的文档读完（共 10 项，约 40 分钟），再按 [研发流程](docs/dev/WORKFLOW.md) 的七阶段推进。
项目有四条硬规矩：**交付前必须自验**（自动化，不留人工测试）、**需求只在任务表维护一次**、**推 GitHub 只在明确指令时做**（默认本地提交即交付终点，D-38）、**规则必须带执行点**（能自动检查的规则已做成提交门禁，提交时自动拦截违规，不靠记忆）。

---

代码仓库：https://github.com/WangylOrUndertaker/Spirit-Pet
