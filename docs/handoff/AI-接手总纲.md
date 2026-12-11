# 灵宠 Spirit Pet · AI 接手总纲

> **这一篇是给「下一个接手这个项目的 AI」的总入口。**
> 读完这篇你应该能回答：这个项目是什么、现在做到哪、代码在哪、按什么流程干活、什么东西绝对不能碰、
> 遇到疑问往哪写。**细节不在本篇**——本篇负责「让你知道该去读哪份文档」，并把你最容易搞错的地方先讲清楚。
>
> 编写时间：2026-12-10　编写者：上一任 AI（本项目第 1 任 AI 接手者）
> 适用仓库：<https://github.com/WangylOrUndertaker/Spirit-Pet>　本地代码：`F:\桌面宠物\`

---

## 〇 先读这 5 条，不然一定会返工

这 5 条是上一任 AI 用真实返工换来的，**违反任何一条都会被用户要求重做**：

| # | 铁律 | 违反后的真实后果 |
|---|---|---|
| 1 | **只做用户要的，不自作主张**。用户明确划过边界：**UI 视觉不由你改**（只做功能；视觉后期交外部 AI）。改"让功能可用的交互机制"（如窗口拖动）可以，但要标注。 | 上一任 AI 多次被要求"不要自己创造乱七八糟的东西" |
| 2 | **不许"代码写完就说完成"**。每个交付必须有自动化证据（selftest 断言 / 截图 / 脚本），退出码必须为 0。 | 曾把"接口存在、调用不报错"当成功能可用，实际用户点了没反应，漏了两轮 |
| 3 | **不许把测试留给用户**。用户只提需求、做体验判断，不承担测试劳动。确实无法自动化的（沙箱拦截输入注入）要写成 🤖 + 一键命令 + 拦截原因。 | 用户会直接拒绝"待人工确认"这种交付 |
| 4 | **文档是流程副产物，不是等用户开口才写**。需求单、指令登记、任务表、交付清单、测试文档要同步更新，最后跑 `check-doc-sync.py` 自动校验。 | 用户会问"README 现在还是旧的呀" |
| 5 | **有疑问写进文档，不要在对话里反复追问**。用户原话："所有疑问你放文档里就行，后期我来确认。" | 打断用户节奏 |

> 完整铁律 18 条在 [`docs/dev/AI_WORK_GUIDE.md`](../dev/AI_WORK_GUIDE.md) 第一章，**必须全部读完**，本篇只是摘要。

---

## 一、项目是什么

**灵宠是一个 Windows 桌面办公助手。** 当前以"桌面宠物"作为第一种表现形态：一只待在你桌面上的卡通猫，会呼吸、会做表情、能显示 WorkBuddy 任务进度、能设待办提醒、能直接和它聊天（AI 对话）。

- **产品定位是办公助手，不是玩具**。表现形态（宠物/面板）、外部系统（WorkBuddy/飞书）都是可替换的；内核与集成框架要保持稳定。
- 现在能做什么、每个功能怎么用 → 打开根目录的 [`功能介绍.html`](../../功能介绍.html)（**由脚本生成，不要手改**）。
- 接下来要做什么、哪些在等用户拍板 → [`需求路线图.html`](../../需求路线图.html)（同样由脚本生成）。

### 1.1 技术栈（不要换）

| 项 | 值 |
|---|---|
| GUI | Qt 5.15.2 `msvc2019_64` + QML（**QML 只做视图，零业务逻辑**） |
| 语言 | C++17 |
| 构建 | CMake ≥ 3.21 + Ninja（`F:\Qt\Tools\Ninja\ninja.exe`） |
| 编译器 | MSVC 2019（`D:\product\VC\Tools\MSVC\14.29.30133`） |
| Win SDK | `D:\Windows Kits\10`（10.0.22621.0） |
| 平台 | 仅 Windows。exe 是 **GUI 子系统**（`WIN32_EXECUTABLE TRUE`），双击不弹控制台 |

**规模参考**：66 个 C++ 文件约 8900 行；13 个 QML 文件约 2000 行；34 份 Markdown 约 5600 行（文档量接近代码量，这是刻意的——文档是给接手 AI 看的）。

### 1.2 代码长什么样（六层单向依赖）

```
表现层  ui/qml + features/pet         ← QML 视图、宠物本体
能力层  features/<name>/              ← 一功能一目录：workbuddy / todo / conversation
集成层  integration/                  ← 大模型、HTTP、凭据、调度（只实现接口）
内核    core/                         ← 生命周期、情绪、设置、事件总线、扩展管理
契约    interfaces/                   ← 纯虚接口，不依赖任何实现
平台层  platform/                     ← Win32：置顶、穿透、自启、单实例、无边框窗口拖动
```

**只能向下依赖，禁止反向**。`core/` 里绝不能出现 `#include "features/..."` 或 `#include "integration/..."`——内核需要外部能力时，由组合根 `app/main.cpp` 注入（`std::function` 或抽象指针，架构规则 R8）。这条规则由 `python tools/dev/check-deps.py` 自动校验，违规直接拒绝提交。

完整分层规则、接口定义、目录归属速查见 [`docs/dev/ARCHITECTURE.md`](../dev/ARCHITECTURE.md)。

---

## 二、当前状态（接手时先对齐这里）

| 维度 | 现状 |
|---|---|
| 版本 | **v0.3.0**（`CMakeLists.txt` 的 `project(VERSION)` 是唯一事实源，改版本只改这里） |
| 安装包 | `dist\SpiritPet-Setup-0.3.0.exe`（约 13.8 MB） |
| 任务表 | 64 个任务：49 已交付 / 6 提出 / 1 已评审 / 1 方案待评估 / 5 搁置 / 2 已撤销 |
| 交付清单 | 59 项功能条目：49 项完全自动化通过；10 项标注 🤖（4 项已有进程内断言、另需真实输入注入复核；5 项仅 E2E 可验；1 项为飞书真实查询，需正常桌面会话），待沙箱外执行 |
| 自动化断言 | **E1~E20**，全 PASS、退出码 0 |
| 分支 | `main`（已同步远端，最新提交 `1144e63`） |

### 2.1 已经做完的大块（不要重做）

- 桌面宠物 P0：透明悬浮、置顶、任务栏隐藏、拖动、位置记忆、开机自启、三皮肤×三尺寸、八种逐帧动画
- 办公助手基座：六层架构、任务表、需求池、七阶段流程、脚本工具链、提交门禁
- WorkBuddy 任务联动、待办提醒、凭据存储（Windows 凭据管理器）、通知出口
- **AI 对话**：内置免费通道（开箱即用）+ 自定义接口（手动开启）+ 备用通道 + 微信式消息交互
- **飞书连接与通用查询**：`IConnector` 状态机 + 可替换后端（`IFeishuBackend`，当前实现借本机 `lark-cli` 授权）+ 能力表（考勤/待办/日程）+ 设置页卡片 + 对话入口（本地意图识别，不用 function calling）。**产品不含任何工时口径**（D-32 用户明确要求删除）
- 安装包、应用图标、单实例、无控制台、设置页/对话页去系统标题栏且可拖动

### 2.2 还没做的（用户已知，别当缺陷报）

| 事项 | 状态 |
|---|---|
| 飞书连接器（T-232/233/234） | ✅ **已交付**：借本机 `lark-cli` 登录态，用户零配置；能力表 3 项（考勤/待办/日程）；对话入口本地意图识别。**注意**：`attendance` 的 `--as bot` 仍缺 `attendance:task:readonly`，走用户身份不受影响 |
| 飞书消息提醒（T-202/203） | 提出但**已推迟**：长连接是未公开 protobuf 私有帧协议，无 C++ SDK，工作量为查询数倍 |
| 子窗口**缩放** | `startSystemResize` 与已修复的拖动同源（`WM_SYSCOMMAND`/`SC_SIZE`），大概率同样失效；按用户边界"窗口优化外发"暂未修 |
| 设置页/对话页视觉精修 | 已外发，交接书 `docs/handoff/T-218/交接书-设置页对话页UI精修.md` |
| T-902 CMake QML 依赖跟踪 | 已知缺陷，现状是"改 QML 后手工删 `build-ninja/qrc_qml.cpp`" |

---

## 三、必读顺序（照这个顺序读，不要跳）

| 顺序 | 文件 | 读它解决什么问题 |
|---|---|---|
| 0 | **本篇** | 知道该读什么、哪些坑已经踩过 |
| 1 | [`docs/DIRECTIVES.md`](../DIRECTIVES.md) | 用户下过的 25 条指令和偏好——**理解"为什么现在是这个样子"**，避免把已否决的方案又提一遍 |
| 2 | [`docs/dev/ROADMAP.md`](../dev/ROADMAP.md) | 产品定位声明 + 优先级分级规则 + 里程碑 |
| 3 | [`docs/dev/TASKS.md`](../dev/TASKS.md) | 任务表——找状态"排期"或"已评审"的条目，那就是你的活 |
| 4 | [`docs/dev/ARCHITECTURE.md`](../dev/ARCHITECTURE.md) | 代码放哪一层、层间依赖规则 |
| 5 | [`docs/dev/WORKFLOW.md`](../dev/WORKFLOW.md) | **七阶段流程**与分支策略——你干活的主线 |
| 6 | [`docs/dev/PROCESS-CHECKLIST.md`](../dev/PROCESS-CHECKLIST.md) | 每阶段该产出什么、什么时候需要用户出面 |
| 7 | [`docs/dev/AI_WORK_GUIDE.md`](../dev/AI_WORK_GUIDE.md) | **18 条铁律 + 编码规范 + 操作手册 + 环境排错**（最重要的一份） |
| 8 | [`docs/test/DELIVERY.md`](../test/DELIVERY.md) | 交付状态与验证方法（唯一交付依据） |
| 9 | [`docs/test/TESTING.md`](../test/TESTING.md) | 怎么测：E1~E20 每条断言覆盖什么、命令通道协议 |
| 10 | [`docs/todo/待您处理.md`](../todo/待您处理.md) | 当前有哪些事必须用户出面——**每轮交付后你要更新它** |

读完应能回答：项目是什么、现在做到哪、下一步做什么、怎么验证、代码放哪层、按什么流程交付。

---

## 四、干活的标准流程（七阶段，一步不能少）

这是本项目最容易被压缩掉的部分——**上下文一长，前三阶段和第六阶段最先丢**，因为它们不产出代码。请把它们当作硬性动作，不是可选项。

| 阶段 | 你要做的 | 产出（缺一不可） |
|---|---|---|
| **1 需求** | 把用户一句话需求整理成需求单 | `docs/dev/requirements/REQ-###-<slug>.md`（8 字段，模板 `TEMPLATE.md`）+ TASKS.md 新增一行（状态"提出"） |
| **2 评审** | 独立评估完整性/风险/副作用，别直接动手 | 需求单"评审记录"节；复杂任务另写 `PLAN-D-xx.md`；**DIRECTIVES.md 登记 D-xx** |
| **3 分支** | 基于最新 main 建分支 | `feature/T-###-<slug>`（`tools/dev/branch.ps1 -Action New -Id T-### -Slug <slug>`）。**注意**：脚本要求工作区**完全干净**（含未跟踪文件），否则直接报错；该脚本曾因 git 的 stderr 被误判为错误而必然崩溃（T-228 已修），若再次遇到"建分支莫名失败"，先查此处 |
| **4 开发** | 编码 + 同步更新文档 | 代码；分层变动写进 ARCHITECTURE |
| **5 自测** | 跑自动化断言 | `.\tools\dev\selftest.ps1` → E1~E20 全 PASS + **退出码 0** |
| **6 测试** | 黑盒 E2E | `python tools\test\e2e_test.py`（沙箱内会被拦，见 §6.3） |
| **7 提交** | 合并 + 同步 + 更新清单 | DELIVERY 条目 + TASKS 状态改"已交付" + 关联文档同步 + 提交门禁通过 + 远端 commit 可查 |

### 4.1 三个最容易漏的动作（务必执行）

1. **认领任务先告知用户一行**：任务 ID + 标题 + 验收标准。用户原话要求——不能让他事后才知道你在做什么。
2. **需求单 + DIRECTIVES 登记**：不写这两样，`check-doc-sync.py` 的 [5] 检查会拒绝提交（它会校验任务来源列能追溯到真实存在的 D-xx / REQ-xxx）。
3. **E2E 阶段如实登记**：沙箱跑不了不是缺陷，但要写清"被什么拦住 + 用户一键命令"，登记到 `docs/todo/待您处理.md`。

### 4.2 汇报格式（严格三段 + 验收步骤）

```
需求：<响应了哪条需求>
交付结果：<做成什么 + 验证结论 + 产物位置>
验收步骤：<用户按步骤操作能亲眼确认什么>
疑问：<无法解决的，或需要用户拍板的>
```

**禁止**："功能已完成"（无证据）、"应该可以"（不确定就去验证）、只列改动不提验证结果。

---

## 五、测试体系（这是本项目最独特的部分）

### 5.1 三层测试，按改动范围选

| 模式 | 命令 | 耗时 | 何时用 |
|---|---|---|---|
| L1 快速 | `.\tools\dev\selftest.ps1 -Quick` | ~22s | **每次改完代码** |
| L1 定向 | `.\tools\dev\selftest.ps1 -Quick -Only E9,E11` | ~22s | 只看相关断言 |
| L1 最省 | `.\tools\dev\selftest.ps1 -Quick -SkipHeavy` | ~15s | 跳过已稳定的皮肤/尺寸切换段 |
| L2 完整 | `.\tools\dev\selftest.ps1` | ~52s | **提交前 / 每天一次** |
| L3 全量 | L2 + `python tools\test\e2e_test.py` | 沙箱外 | 里程碑 / 发版 |

不确定该跑哪几条：`python tools\dev\plan-tests.py` 会按 git 改动文件推导（规则在脚本的 `RULES` 表，新增模块要加一行）。

**底线：不删断言。** 分级只砍"环境检查"的重复执行（兜底还原 23s / 无控制台 6.2s / 单实例 5.7s，与业务改动无关），行为断言 E1~E20 在任何模式下都完整执行。

### 5.2 E1~E20 断言族（每条都是某个真实缺陷的"照妖镜"）

| 断言 | 覆盖 | 抓的是哪类问题 |
|---|---|---|
| E1~E5 | 窗口置顶/任务栏/穿透/statusJson/管道回环 | 系统能力 |
| E6 | 调度器 + MockConnector | 集成层骨架 |
| E7 | 凭据存储 | 密钥读写 |
| E8 | 通知出口 | 通知抑制 |
| E9 | 待办提醒 | 定时链路 |
| E10 | 拖拽跟手 | 用局部坐标算位移会漂移 |
| E11 | 设置面板 | 合成点击真实 QML 控件（不是直接调 setter） |
| E12 | 点击重触发 | 同一叠加态必须重播 |
| E13 | 对话流式 | SSE 拼接/401/断流/取消四路径 |
| E14 | 对话卡片 | 单击不弹面板 + 气泡渲染不层叠 |
| E15 | 自定义接口开关 | "默认只用免费通道" |
| E16 | 备用通道准入 | "不许在用户不知情下自动扣费" |
| E17 | 自测兜底还原 | 强杀后用户设置必须还原 |
| E18 | 子窗口可拖动 | 注入假光标断言窗口真位移 |
| E19 | 飞书连接器 | 状态机 / 未连接必须拒查询 / 能力表 / 未知能力报错 / 权限错误分类 / 失败态 |
| E20 | 飞书对话入口 | 意图命中（打卡/待办/日程）与不误触发（天气）+ 未连接引导 |

**新增断言时必须做两件事**：① **负向验证**——故意把功能改坏，确认该断言 FAIL（否则断言是假的）；② 断言对前置状态鲁棒——先显式归零，不要依赖"启动时恰好是什么状态"。

### 5.3 自动化不了的部分

本机自动化会话**投递不了鼠标拖拽/点击注入**（用相同 `SendInput` 逻辑拖记事本，位移同为 0——已实测）。因此：

- 输入注入类用例写成 `tools/test/e2e_test.py`，标 🤖，登记到 `待您处理.md` 让用户跑一次
- 窗口逻辑改为**进程内注入假光标**（E10/E18 的手法），验证"窗口位置是否真被改变"这条真实路径

> **规则：验证方法本身必须先对一个已知正确的对象跑通。** 否则会把环境限制误判为产品缺陷，去改一堆没坏的东西。

---

## 六、提交与同步（两条路径，都有门禁）

### 6.1 本地提交

```powershell
# 门禁已启用（core.hooksPath = tools/dev/hooks），git commit 会自动跑：
#   分层依赖 / 关联文档同步 / HTML 最新 / 无控制台 / 单实例 / 兜底还原 / 禁止入库文件
git commit -m "feat(T-###): 描述"
```

被门禁拒绝时**按提示补齐，禁止 `--no-verify`**。hooksPath 不在版本库里，clone/重装后需重新启用——跑一次 `selftest.ps1` 会自动修复。

### 6.2 同步 GitHub

```powershell
.\tools\dev\sync-github.ps1 -Message "「单行中文说明」"
```

- 令牌从 `%USERPROFILE%\.workbuddy\spiritpet-gh-token` 读取（**仓库之外，绝不入库**）；用户已授权 AI 自行同步。
- 走 GitHub Git Data API（本机 git 协议被网络策略阻断，`git push` 不可用）。
- **脚本内置门禁**：同步前强制跑 check-deps + check-doc-sync + HTML 一致性，任一失败即中止。`-SkipGate` 只用于自举。
- **`-Message` 不能含英文双引号**（PS 5.1 会丢引号）→ 用「」，且写成单行。
- 同步后工作区可能留下 `MM` 状态，属正常（LF/CRLF 差异）。核对远端用 `git hash-object` 比对 blob，**禁止 `reset --hard`**。

### 6.3 E2E（沙箱内跑不了）

```powershell
# 在普通 PowerShell（不是受限沙箱）里执行
cd F:\桌面宠物
python tools\test\e2e_test.py --only C1,C2
```

沙箱禁止 `subprocess.Popen` / `Start-Process` / `Start-Job` 后台启动 GUI 进程。跑不了就如实登记 🤖，**不要假装通过**。

---

## 七、已知坑（照着躲，别重新踩）

这些坑都已实测确认，全部写在 [`AI_WORK_GUIDE.md`](../dev/AI_WORK_GUIDE.md)、[`TESTING.md`](../test/TESTING.md) 和需求单里，这里只列最致命的：

### 7.1 静默失败类（代码看着对、跑起来是零）

| 坑 | 表现 | 正确做法 |
|---|---|---|
| **`startSystemMove()` / `startSystemResize()` 对无边框窗口无效** | 调用返回 `true`，窗口纹丝不动。Qt 在 Windows 把它实现为 `PostMessage(WM_SYSCOMMAND, SC_DRAGMOVE)`，依赖窗口有可拖动非客户区，而 `FramelessWindowHint` = `WS_POPUP` 没有 | 用 `platform/WindowDragHelper`（按 `QCursor::pos()` 算位移） |
| **`ScrollView`/`Flickable` 偷走拖动手势** | 拖动区在滚动容器里时收不到 `onPositionChanged`，表现同样是"拖不动" | `preventStealing: true` |
| **拖动热区只压在文字字形上** | 可用面积不到 20×90px，用户体感"拖不动" | 把标题+副标题包成 `Item`，`MouseArea` 铺满整块 |
| **Qt 5.15 的 `Image` 没有 `sourceRect`** | 逐帧动画想用 `sourceRect` 切帧 → 属性不存在 | 「clip 视口 + 整张 sheet 平移」 |
| **`QLatin1String("中文")` 与 QString 永不相等** | 中文比较永远 false | 中文一律 `QStringLiteral` |
| **QML 绑定的 C++ 属性缺 `Q_PROPERTY`** | QML 侧读到 `undefined`，绑定静默失效 | 补 `Q_PROPERTY` + NOTIFY |
| **独立窗口（根 `Window`）缺 `import QtQuick.Window`** | "Window is not a type"，组件创建失败 | 补 import |
| **`context property` 注入晚于 `engine.load()`** | QML 加载时标识符不可见 | 注入必须在 `load()` 之前 |

### 7.2 数据/渲染类

- **`QJsonArray` 不能直接作 ListView model**（Qt 5.15 当单个对象处理）→ 转 `QVariantList`
- **`Rectangle` 不能自引用 `implicitWidth/Height`**（无内容恒为 0）→ 由内部 `Text` 尺寸决定
- **delegate 行高取 `bubble.height` 不是 `implicitHeight`**（曾导致每行 8px、气泡全部层叠）
- **`Repeater` 的 delegate 不在 QObject 父子树上** → `findChild` 找不到，用 `Repeater::itemAt()`
- **`ChatPanel` 是独立顶层窗口** → `findChild` 遍历不到，用 `QGuiApplication::allWindows()`
- **`Flickable` 没有 `count` 属性**（换控件后旧属性失效）→ 用 `column.children.length`
- **UI 数据正确 ≠ 界面正确**：涉及 UI 的交付必须断言渲染结果或截图核对

### 7.3 工程/环境类

- **改过 QML 必须删 `build-ninja/qrc_qml.cpp`**，否则资源不更新
- **exe 是 GUI 子系统，stdout 没有承载者**：启动任意 exe 都要带 `--log <file>` 才能取日志
- `vcvars64.bat` 会调被沙箱拦截的 `reg.exe` → 用 `AI_WORK_GUIDE.md` 第 1 步的显式 INCLUDE/LIB 方案
- **沙箱限制**：Bash 直接跑 exe 会被拦（用 PowerShell `&`）；`Start-Process`/`Add-Type`/`Start-Job` 被拦
- **密钥绝不入库**（GitHub 密钥扫描会 422）：运行时密钥在 Windows 凭据管理器 `SpiritPet/llm.apiKey`；预置配置放仓库外 `%USERPROFILE%\.workbuddy\spiritpet-llm-bootstrap.json`
- **文档不能写代码里没有的东西**：引用字段/命令前先 grep 确认

---

## 八、用户边界与偏好（重要，违反会返工）

### 8.1 用户明确划过的线

| 边界 | 原话/说明 |
|---|---|
| **UI 视觉不由 AI 改** | "窗口的优化，我不需要你来做，你只负责做功能，后期我让其他 ai 来做 UI"。允许改"让功能可用的交互机制"（拖动、去标题栏），但**不得改纯视觉**（按钮样式、配色、布局重排），且须在汇报中标注 |
| **不重复测已稳定的功能** | "大中小切换和皮肤切换这个功能我觉得不需要重复测试了，如果后期遇到问题我再让你测试" |
| **所有东西都要同步最新** | "文档啊，用例啊，github啊，md文件啊，都需要同步更新……安装包，文档，代码，所有东西。然后不需要的东西也清理干净" |
| **疑问写进文档** | "所有疑问你放文档里就行，后期我来确认" |

### 8.2 用户想要什么（从 25 条指令里归纳）

- 他要**能用的东西**，不要"看起来做了"的东西。验收靠他自己动手，所以你的证据必须能对上他的体感。
- 他讨厌**流程空转**（"规则写在文档里但不照做"）——本项目专门为此做了提交门禁（D-15）。
- 他讨厌**自己创造的东西**——不要加他没要的功能、不要改他没提的地方、不要引入他没批准的技术方案（换框架、换库、重排架构都要先问）。
- 他愿意为**正确的工程实践**买单（自动化、文档、门禁），但要看到它们真的在跑。

---

## 九、遇到疑问怎么办

按这个顺序处理，**不要直接去问用户**：

1. **先查**：`docs/DIRECTIVES.md`（是不是早就定过？）→ `TASKS.md` / 需求单 → 代码 grep
2. **能自己决定的**：按"最小改动、不越边界"的原则做，并在汇报里说明你的判断依据
3. **必须用户拍板的**：写进 `docs/todo/待您处理.md` 的"需要拍板"节，给 2~3 个明确选项 + 各自后果（不要写技术细节），汇报时只说"在 `待您处理.md` 里"
4. **技术性待办**（不是用户的事）：登记 `TASKS.md`，类型=缺陷/基建，状态=提出，来源写发现场景

### 9.1 `待您处理.md` 的维护规则

- 只放"必须用户出面"的事：同步 GitHub（token 在用户手里）、沙箱外跑测试、提供凭证、拍板决策
- 每项必须附**一键可复制的命令**或**明确的决策问题**
- 用户处理后删掉对应条目；已完成条目不超过一轮
- 每轮任务结束必须更新

---

## 十、接手后第一件事做什么

```
1. 读 §三 的 10 份文档（约 40 分钟，别跳）
2. 跑一次 .\tools\dev\selftest.ps1，确认基线是绿的（E1~E20 全 PASS、退出码 0）
3. 看 docs/todo/待您处理.md，确认有哪些事在等用户
4. 看 TASKS.md 找状态"排期"/"已评审"的任务：
   - 有 → 一行告知用户"认领 T-### <标题>，验收标准：<...>"，然后走七阶段
   - 没有 → 问用户下一个需求（这是唯一主动找用户的时机）
5. 开工前确认 git 状态干净、门禁已启用（check-doc-sync.py [4] 会告诉你）
```

---

## 附录 A · 一键命令速查

```powershell
cd F:\桌面宠物

# 构建
.\tools\dev\build.ps1                          # Release（默认）
.\tools\dev\build.ps1 -Config Debug            # Debug

# 测试
.\tools\dev\selftest.ps1 -Quick                # 日常（~22s）
.\tools\dev\selftest.ps1                       # 提交前/每天（~52s）
python tools\dev\plan-tests.py                 # 按改动推导该测什么

# 规则校验（提交门禁会跑，也可手动）
python tools\dev\check-deps.py                 # 分层依赖
python tools\dev\check-doc-sync.py             # 关联文档同步
python tools\dev\gen-html-docs.py --check      # HTML 是否最新

# 其它验证
python tools\dev\check-no-console.py           # 不弹控制台
python tools\dev\check-single-instance.py      # 单实例
python tools\dev\check-selftest-restore.py     # 自测不污染用户数据

# 文档生成（改了 DELIVERY/TASKS/ROADMAP 后必跑）
python tools\dev\gen-html-docs.py

# 打包
.\tools\dev\build-installer.ps1                # 构建 + 打包 → dist\
.\tools\dev\build-installer.ps1 -SkipBuild     # 只改了 .iss 时

# 同步远端
.\tools\dev\sync-github.ps1 -Message "「单行中文」"
```

## 附录 B · 文档地图（谁读什么）

| 文档 | 受众 | 什么时候读 |
|---|---|---|
| `README.md` | **用户** | 了解产品现状 |
| `功能介绍.html` / `需求路线图.html` | **用户** | 功能怎么用 / 接下来做什么（**脚本生成，不手改**） |
| `docs/DIRECTIVES.md` | AI | 理解"为什么是现在这样" |
| `docs/dev/ROADMAP.md` | 用户 + AI | 方向与优先级 |
| `docs/dev/TASKS.md` | AI | 找活干（**需求唯一事实源**） |
| `docs/dev/requirements/` | AI | 开发前读对应需求单 |
| `docs/dev/WORKFLOW.md` | AI | 推进任务（七阶段） |
| `docs/dev/ARCHITECTURE.md` | AI | 决定代码放哪层 |
| `docs/dev/AI_WORK_GUIDE.md` | AI | 首次接手（**铁律 18 条**） |
| `docs/dev/PROCESS-CHECKLIST.md` | AI | 每阶段自检 |
| `docs/test/DELIVERY.md` | 用户 + AI | 查交付状态（**唯一交付依据**） |
| `docs/test/TESTING.md` | AI | 怎么测 |
| `docs/todo/待您处理.md` | **用户** | 有没有需要自己出面的事 |
| `docs/handoff/` | **外部 AI** | 接手外发任务（自包含，不需读其他文档） |
| **`docs/handoff/AI-接手总纲.md`（本篇）** | **下一个接手的 AI** | **第一份要读的** |

## 附录 C · 一句话交接

> 这个项目的核心不是代码，是**流程的可执行性**：每条规则都有执行点（脚本/门禁），每个交付都有自动化证据，每个决策都有台账。你的任务不是"写更多代码"，是**在这个体系里正确地推进**——不越用户划的边界，不把验证留给用户，不假装跑过了。

---

*本文档由上一任 AI 于 2026-12-10 编写。若你发现本文与代码/其他文档不一致，**以代码和 `check-doc-sync.py` 的检查结果为准**，并顺手修正本文。*
