# 交接任务书 · DeskMate 主窗设置页 / 对话页 UI 精修（第二轮）

> 本文档是给**外部 AI / 外包开发者**的任务书。**读完这一篇就能开工，不需要读项目其他文档。**
> 提出方：项目负责人（用户）　编写方：项目内 AI
> 初版：2026-12-10　**全面改写：2026-12-14**（形态从"两个独立窗口"改为主窗四页）

> ## ⚠️ 这份文档被重写过，请只信这一版
>
> 初版写于 2026-12-10，当时 DeskMate 还是**桌面宠物 + 两个独立窗口**的形态。
> 之后 `T-286`（外壳重构）与 `T-288`（删除宠物）两次改动**把整个交互形态换掉了**：
> 现在是**一个主窗 + 左侧导航 + 四页内容**，宠物已经不存在。
>
> 初版里描述的 `ChatPanel.qml` / `SettingsPanel.qml`、宠物尺寸、皮肤色块、
> 拖入配置文件导入等**全部不再是你要改的东西**。若你手上还有旧版文档，丢掉。

---

## 〇 一句话说清要做什么

这是 Windows 桌面 AI 助手 **DeskMate**（Qt 5.15.2 + QML），**一个主窗、左侧导航、右侧四页**：

```
┌──────────┬──────────────────────────────────┐
│ DeskMate │  对话                            │
│          │  ┌────────────────────────────┐  │
│ ▸ 对话   │  │  消息列表                   │  │
│   待办   │  │                            │  │
│   功能   │  └────────────────────────────┘  │
│   设置   │  ┌────────────────────────────┐  │
│          │  │  输入框          [发送]     │  │
│          │  └────────────────────────────┘  │
└──────────┴──────────────────────────────────┘
```

| 页 | 文件 | 用户的话 |
|---|---|---|
| 设置页 | `ui/qml/pages/SettingsPage.qml`（270 行） | "布局、样式都不好，我需要更好的UI，更加真实" |
| 对话页 | `ui/qml/pages/ChatPage.qml`（233 行） | "按钮很丑，需要有设计感一点" |

**你要做的就是把这两页做得好看、精细、像一个真的桌面产品。功能一个都不能变。**

外壳（`MainWindow.qml`，左侧导航 + 窗口框架）**本轮不在范围内**，但如果导航项看着与你的新页面不搭，可以在交付说明里提出来，不要自己改。

### 已经替你做掉的部分（你不用管）

- **系统标题栏已去掉**（`Qt.FramelessWindowHint`），主窗拖动/缩放已实现（`startSystemMove` / `startSystemResize`）
- **左侧导航已建成**（`MainWindow.qml`，`ListView` + 四个导航项，含选中态）
- 主题令牌 `ThemeTokens.qml` **已是一套完整设计系统**（70+ 令牌，见第六节），`check-ui-spec.py` 门禁在守
- 基础控件封装已有雏形：`PrimaryButton` / `SecondaryButton` / `IconButton` / `TextButton` / `ToggleSwitch` / `FormField` / `HintIcon`

### 你要解决的核心问题

用户说"按钮很丑、没有设计感"。**上一轮的失败点在于：只换了布局，没换视觉语言。** 具体表现（这些在当前代码里仍然存在）：

1. **按钮是手搓的 `Rectangle` + `MouseArea`** —— `SettingsPage.qml` 里"测试连接"按钮就是 `Rectangle{width:84;height:32}` 套一个 `Text`，没有聚焦环、没有按下态、没有禁用态的视觉区分（只有 `opacity: 0.5`）
2. **页面没有"头"的层级** —— 页头只有一行 19px 的标题 `Text`，没有副标题、没有与内容区的分隔，视觉重心全无
3. **控件之间缺乏呼吸感** —— 卡片内元素等距堆叠（`spacing: 12` 一路到底），没有"分组内的子分组"
4. **对话气泡太素** —— `ChatPage.qml:95` 的 delegate 是纯色圆角 `Rectangle`，没有尾巴、没有角色头像、没有时间戳
5. **输入区是裸的 `TextArea`** —— 聚焦环靠 `border.color` 硬切，发送按钮是 `Rectangle` 套 `Text`

**你的任务就是把这五条彻底解决。** 不要只调间距和颜色——那正是上一轮失败的原因。

---

## 一 项目基本情况（开工前必读）

### 1.1 技术栈

| 项 | 版本 / 位置 |
|---|---|
| Qt | 5.15.2（msvc2019_64），Qt Quick 2.15、Qt Quick Controls 2.15、Qt Quick Layouts 1.15 |
| 编译器 | MSVC 2019（`D:\product\VC\Tools\MSVC\14.29.30133`） |
| 构建 | CMake + Ninja（`F:\Qt\Tools\Ninja\ninja.exe`），**统一走 `tools\dev\build.ps1`** |
| 构建目录 | `F:\桌面宠物\build-ninja` |
| 源码 | `F:\桌面宠物\`（⚠ 中文路径，构建脚本已处理，别自己写 ninja 命令） |
| 语言 | C++17 + QML |

### 1.2 你会碰到的文件

```
F:\桌面宠物\
├─ ui/qml/
│  ├─ MainWindow.qml          ← 外壳 + 左侧导航（本轮不改，但要看懂结构）
│  ├─ pages/
│  │  ├─ ChatPage.qml         ← 重点 1（对话页）
│  │  ├─ SettingsPage.qml     ← 重点 2（设置页）
│  │  ├─ TodoPage.qml         ← 参考：同项目其他页的写法
│  │  └─ FeaturesPage.qml     ← 参考
│  ├─ ThemeTokens.qml         ← 设计令牌（改视觉优先改这里）
│  ├─ PrimaryButton.qml       ← 主按钮封装
│  ├─ SecondaryButton.qml     ← 次按钮封装
│  ├─ IconButton.qml          ← 圆形图标按钮（已实现，可直接用）
│  ├─ TextButton.qml          ← 纯文字按钮
│  ├─ ToggleSwitch.qml        ← 开关（**未使用**，当前设置页是手搓的开关）
│  ├─ FormField.qml           ← 输入框封装（**未使用**，当前设置页是手搓的）
│  ├─ HintIcon.qml            ← 提示图标 + 悬停气泡
│  └─ qml.qrc                 ← QML 文件清单（新增 .qml 必须登记）
└─ ui/assets/                 ← 图标等素材
```

> **`ChatPanel.qml` / `SettingsPanel.qml` 是旧形态（独立窗口）的死代码**——
> 仍在 `qml.qrc` 与 `CMakeLists.txt` 里登记，但**没有任何 Loader 加载它们**。
> 不要改、不要参考、不要照着它们的 objectName 做设计。

### 1.3 构建（必须能跑通，这是验收前提）

```powershell
cd F:\桌面宠物
.\tools\dev\build.ps1
```

脚本会自动处理 MSVC 环境变量、中文路径、`qrc_qml.cpp` 重新生成——**不要手写 `ninja -C` 命令**（手工命令在这台机器上会因缺 `INCLUDE` 报 `C1083 无法打开包括文件: "memory"`）。

产物：`F:\桌面宠物\build-ninja\bin\DeskMate.exe`

### 1.4 自测（硬门槛，改完必须全绿）

```powershell
cd F:\桌面宠物
.\tools\dev\selftest.ps1
```

必须看到：

```
✅ 自测通过：E1~E20 全 PASS，退出码 0，无控制台窗口，单实例有效，文档同步，UI 规范，HTML 文档最新，提交门禁启用
```

**任何一条 FAIL 都不算交付。**

> ⚠️ **关于 E1~E20 的真实覆盖面，初版文档说错了，这里更正**：
> 现有 20 条断言测的是**主窗行为、托盘、四页导航、待办增删、提醒链路**（见 `app/main.cpp:367-463`），
> **没有一条测具体控件的 `objectName`**。E11 现在的含义是"新增后出现在待办列表"，不是"设置页"。
>
> 也就是说：**自测全绿并不证明你的 UI 没坏**。所以你还要跑 UI 规范门禁 + 人工截图：
>
> ```powershell
> python tools\dev\check-ui-spec.py      # R1~R8：色值字面量、字号、Button、cursorShape、radius、IO
> ```
>
> 这条会拦下这几类常见错误：QML 里直接写 `"#E8833A"`、写 `radius: 8`、写 `font.pixelSize: 15`、
> 用了裸 `Button {}`、可点击元素漏 `cursorShape`。

### 1.5 看实际界面（自测过了不代表好看）

```powershell
& "F:\桌面宠物\build-ninja\bin\DeskMate.exe"
# 左侧导航点四页各看一遍
```

主窗是**无边框**的：拖页头移动、拖四边缩放。缩到最小（760×520）再看一遍——**小尺寸最容易露馅**。

---

## 二 必须遵守的硬契约（违反了直接打回）

### 2.1 可点击控件的 `objectName` 一个都不能改

自动化脚本靠 `objectName` 定位。**下面是当前真实清单**（2026-12-14 实测 `grep`），改完必须逐项还在：

**设置页 `pages/SettingsPage.qml`**

| objectName | 类型 | 作用 |
|---|---|---|
| `setBaseUrl` | TextInput | 接口地址（`onEditingFinished` 即落盘） |
| `setModel` | TextInput | 模型名（同上） |
| `setApiKey` | TextInput | 密钥（`echoMode: Password`，**留空=保持原值**，保存后清空输入框） |

**对话页 `pages/ChatPage.qml`**

| objectName | 类型 | 作用 |
|---|---|---|
| `msgList` | ListView | 消息列表（**必须是 ListView**，见 4.3） |
| `chatInput` | TextArea | 输入框（**Enter 发送 / Shift+Enter 换行逻辑不能改**） |

其余三页（`todoList` / `todoInput` / `featureEntryList`）不在本轮范围，**也不许动**。

> **自查命令**（提交前跑一遍，确认一个都没少）：
> ```bash
> # 与开工前的提交对比（把 <BASE> 换成你开工时记下的 commit）
> git show <BASE>:ui/qml/pages/SettingsPage.qml | grep -oE 'objectName: *"[a-zA-Z0-9_]+"' | sort > /tmp/old.txt
> grep -oE 'objectName: *"[a-zA-Z0-9_]+"' ui/qml/pages/SettingsPage.qml | sort > /tmp/new.txt
> diff /tmp/old.txt /tmp/new.txt    # 只允许新增行，不允许出现 "<" 开头的删除行
> ```
> 对话页同理。

**新加控件请另起名字**（建议前缀 `ui`），不要复用上表里的名字，也不要复用已删除的旧名字。

### 2.2 交互逻辑不能变（这些是"行为"，不是"外观"）

**设置页**

- 三个输入框 `onEditingFinished` 即调 `conversation.saveApiConfig(url, model, key)` —— **不要改成"点保存才生效"**
- 密钥框保存后**必须清空**（`text = ""`），占位文字随 `conversation.apiKeySet` 在
  「接口密钥」/「密钥已保存（留空则不变）」之间切换——这是用户判断"我到底存没存上"的唯一依据
- 自定义开关 → `conversation.setCustomEnabled(!conversation.customEnabled)`
- 未开启自定义接口时，三个输入框所在区域必须 `enabled: false`（**真正不可操作**）+ `opacity` 降低（现在是 0.45）
  - **置灰而不是隐藏**——用户需要看到"这里有什么可填"，隐藏会让他以为不支持自定义模型
- 「测试连接」→ `conversation.checkModelConnection()`，且 `connChecking` 为真时**不可重复点击**
- 连接结果文字 `conversation.connCheckText` 原样显示，不要自己加工
- 模型标识必须始终可见：`conversation.configured ? (usingDefault ? "默认通道 · "+defaultModel : apiModel) : "未配置模型"`
  —— 用户需要随时知道「现在用的是哪个模型」，藏起来会让人怀疑配置没生效

**对话页**

- Enter 发送 / Shift+Enter 换行（`ChatPage.qml:181-190` 的 `Keys.onPressed` 逻辑不能改；TextArea 的 `onAccepted` 只在单行模式触发，所以用 `Keys`）
- 发送按钮 `enabled` 条件：`conversation.configured && !conversation.busy && 输入非空`
- 「停止」仅在 `conversation.busy` 时可见
- 消息列表滚动跟随：新消息到达自动贴底；用户上翻时不打断
- 页头右侧的模型标识不能删（同上，用户靠它确认通道）

### 2.3 窗口拖动/缩放逻辑不能删

`MainWindow.qml` 里页头的 `onPressed: xxx.startSystemMove()` 和四条 `*Resize*` 的 `startSystemResize(...)`
**是窗口唯一能拖动/缩放的方式**（系统标题栏已去掉）。你改页头外观时，**不能删掉这些调用**，否则窗口变成拖不动的死窗口。

> 这两个方法在 Qt 5.15 的 `QtQuick/Window` 插件里已确认存在。**不要改成手工累加 `x/y` 的写法**——那会有抖动和拖出屏幕的问题。

### 2.4 不要新增 Qt 模块依赖

- **`QtQuick.Dialogs`（FileDialog）绝对不能用**——它 `depends QtQuick.PrivateWidgets`（属 Qt Widgets），本项目没链接，运行时报 `module not installed`；引入会让安装包从 16MB 涨到 36MB。
- 新增 `import` 前先确认模块在 `F:\Qt\5.15.2\msvc2019_64\qml\` 下存在。
- **`QtQuick.Shapes` 可以用**（Qt 5.15 自带，无额外依赖），适合画非矩形装饰、气泡尾巴、细线图标。
- 新增素材/新增 `.qml` **必须登记 `ui/qml/qml.qrc`**，否则构建能过、运行白图。

### 2.5 不要碰 C++

`core/`、`features/`、`integration/`、`app/`、`platform/` 全部不要动。
需要 C++ 配合的写进交付说明，由项目方评估。

---

## 三 设计任务（这才是重点，请认真做）

### 3.1 设计基调

**参考气质**：macOS 系统设置、Windows 11 设置、Linear、Raycast、Arc 浏览器的偏好面板。

**关键词**：克制、有呼吸感、精细、有层次。**不要花哨**——这是一个常驻桌面的小工具，不是营销页。

**一条硬要求**：所有视觉细节必须**成体系**——同一个"可点击元素"，在设置页和对话页必须长得一致（圆角、内边距、字重、悬停/按下/禁用态行为都一样）。

**第二硬要求**：`check-ui-spec.py` 会拦下色值字面量、裸字号、裸 radius、裸 `Button`、漏 `cursorShape`。
先把 `ThemeTokens.qml` 读一遍，能复用就复用，确实缺令牌就**扩充令牌 + 同步 `docs/design/UI-DESIGN-SPEC.md`**。

### 3.2 任务 A：按钮与控件的视觉语言重建（最核心）

用户唯一明确点名的问题就是"**按钮很丑**"。当前两页里的按钮大量是手搓 `Rectangle` + `MouseArea`，而
`PrimaryButton.qml` / `SecondaryButton.qml` / `IconButton.qml` 已经存在但**没被用起来**。

#### A1 把基础控件做成真正的设计系统组件

`PrimaryButton` / `SecondaryButton` 必须补齐这些状态，缺一不可：

| 状态 | 必须的视觉反馈 |
|---|---|
| 默认 | 主按钮：品牌橙实心；次按钮：白底 + 1px 描边 |
| 悬停（hover） | 底色/描边变化，**用 `Behavior on color { ColorAnimation { duration: theme.animFast } }` 平滑过渡** |
| 按下（pressed） | 明显下沉：底色加深 + 可选 `scale: 0.98` |
| 聚焦（activeFocus） | **可见的聚焦环**（外发光或 2px 描边偏移 2px），键盘用户必须看得出来 |
| 禁用（!enabled） | 底色降到 45% 不透明度 + 文字变灰，**且光标不变手型** |

细节要求：

- **高度统一 `theme.controlHeightSm`（32）或 `controlHeight`（36）**，同一页里不许混
- **圆角统一 `theme.radiusControlSpec`**（不是现在的 `radiusSmall`/`radiusLarge` 随手用）
- 字重：主按钮 `Medium`(500)，次按钮 `Normal`(400)
- **不要用 emoji 当图标**——要图标就用 `QtQuick.Shapes` 画细线，或用 `ui/assets/` 里的 PNG
- 按钮里若有图标，图标与文字间距固定 `theme.spaceSm`（8）

#### A2 把设置页里的手搓控件换成封装组件

`SettingsPage.qml` 里这些要重做：

1. **自定义接口开关**（`SettingsPage.qml:92-114`）：40×22 的手搓 `Rectangle` 开关 → 换成 `ToggleSwitch` 并做精
   - 轨道：开 `theme.trackOn` / 关 `theme.trackOff`；**关态也要有 1px 内描边**（否则浅底上看不清边界，用 `theme.knobBorder`）
   - 圆点：白 `theme.knob` + 极轻投影
   - **滑动动画 `theme.animFast` + `Easing.OutCubic`**，圆点在端点时不能压住轨道圆角
   - 整行可点击（点文字也能切）
   - 禁用态：轨道降透明度 + 圆点变灰
2. **三个输入框**（`127-225`）：三份几乎一样的 `Rectangle` + `TextInput` + 占位 `Text` → 抽成 `FormField` 并做精
   - 高度 36px，圆角 `radiusControlSpec`，底色 `fieldBg`，1px 描边 `fieldBorder`
   - **聚焦时**：描边变 `fieldBorderFocus` + 外扩 3px 的淡色光晕（叠一层 translucent `Rectangle`，或用 `QtQuick.Shapes`）
   - placeholder 用 `fieldPlaceholder`（比正文浅两档）
   - **密码态必须是圆点而不是明文**（`echoMode: TextInput.Password`）
   - ⚠ Qt5 的 `TextInput` **没有 `placeholderText`**（Qt6 才有），必须用兄弟 `Text` 自绘——这个写法要保留
3. **「测试连接」按钮**（`233-256`）：84×32 手搓 `Rectangle` → 换成 `PrimaryButton`，补全四态
4. **置灰区域**（`ColumnLayout{enabled:false; opacity:0.45}`）：保留该行为，视觉上可再加"锁"图标或斜纹底提示（可选）

#### A3 皮肤/尺寸/导入等设置项已全部删除

不要再设计下面这些，**它们连同宠物一起没了**：

| 已删除 | 现状 | 依据 |
|---|---|---|
| **宠物尺寸切换** | 宠物已不存在 | T-288 |
| **皮肤色块** | 宠物已不存在 | T-288 |
| **拖入配置文件导入（整块）** | 已删除，改由三个输入框直接填 | D-36 ② |
| **备用通道卡片（整块）** | 已删除，C++ 侧 `setFallbackEnabled` 也零命中。现在只有「内置免费通道」和「自定义接口」两条 | D-34 |

设置页现在只有三块：**AI 模型卡片**、**基础项（开机自启 / 任务通知，在 `MainWindow` 的状态区）**、**飞书配置（在「功能」页）**。
**若你想扩充设置页的分组，只做"现有内容的重新分组"，不要凭空造设置项。**

### 3.3 任务 B：页面"头部"设计

去掉系统标题栏后，页头只有一行标题 —— 没有视觉重心。要求：

**两页共用的页头规范**

- 高度约 56px，与内容区有明确分隔（细分割线 `theme.divider` 或底色差异 `theme.surfaceWindow` vs `theme.surfaceCard`）
- 左侧：标题 `theme.fontPageTitleSpec`(19) 半粗 + **下方一行副标题** `theme.fontCaptionSpec`(11) 次要色
  - 建议副标题：设置页「所有设置自动保存，关窗即生效」；对话页可放通道说明
- 右侧：**必须保留现有信息**
  - 设置页：无（保持干净）
  - 对话页：**模型标识**（`默认通道 · xxx` / 自定义模型名 / `未配置模型`）—— 这个不能挪走也不能删
- 页头（除按钮与交互元素外）可拖动

> `MainWindow.qml` 已经实现了页头拖动与窗口缩放热区。你在 `pages/*.qml` 里改的是**页内标题行**，
> 不要试图重做窗口边框——那属于外壳，本轮不在范围。

### 3.4 任务 C：对话气泡重做

`ChatPage.qml:95` 的 delegate 现在是纯色圆角矩形，太素。要求：

1. **区分角色** —— 用户消息（右侧，`theme.accent` 底 + `theme.textOnAccent` 字）与助手回复（左侧，浅灰 `theme.surfaceSunken` 底 + 正文色）。当前只靠颜色区分，可加强：
   - 助手侧加一个**小头像**（24px，圆形；用 `QtQuick.Shapes` 画一个品牌色圆 + 首字母，或放 `ui/assets/` 里的图标）
   - 用户消息不加头像（微信/iMessage 惯例）
2. **气泡尾巴** —— 用 `QtQuick.Shapes` 画一个小三角，或用 2~3 个重叠圆角矩形叠加模拟。**不要用 `Rectangle` 的 `radius` 拼**（拼不出干净的角）
3. **最大宽度 78%**（现在是 `width * 0.8` 左右，略宽）
4. **行距**：气泡内上下内边距 10、左右 14；`lineHeight: theme.lineHeightBubble`
5. **圆角**：所有角 `theme.radiusLarge`，**靠头像那一侧的角改成 `theme.radiusSmall`**（Telegram/iMessage 的做法，显著提升精致度）
6. **消息间距** `theme.spaceMd`(12)；同一发送者的连续消息间距 `theme.spaceXs`(4)
7. **流式回复时**显示三个跳动的点，不要只显示一条竖线 `▍`
8. **可选**：消息时间戳（小字，悬停才显示）—— **但不要动 `conversation.messages` 的数据结构**，模型里没有时间字段就不要硬做

### 3.5 任务 D：输入区重做

`ChatPage.qml:159-220` 现在是 `Rectangle` 套裸 `TextArea` + `Rectangle` 套 `Text` 的发送按钮。

- 输入框做成**一体化输入区**：圆角容器（`theme.radiusLarge`），内含 `TextArea` + 右侧圆形发送按钮
- 发送按钮：**圆形 32px**，实心品牌橙，内含向上箭头图标（`QtQuick.Shapes` 画）；输入为空或未配置时降为浅灰不可点
- 聚焦时整个容器描边变 `fieldBorderFocus` + 淡光晕（**不要只改 `TextArea` 自己的描边**）
- 「发送 / 停止」是**同一个位置二合一**（现在就是这么做的，`ChatPage.qml:194` 的 `sendBtn`）——忙碌时变「停止」。
  分开两个按钮会让用户在生成过程中犹豫该点哪个，**保持二合一**
- 底部一行小字保留（"由内置免费通道提供回复 · 可在设置里换成自己的接口"这类说明）

> **关于图片输入**：C++ 侧 `ConversationExtension` 仍有 `sendMessageWithImages()` / `supportsImages()`，
> 但**当前 `ChatPage.qml` 没有接任何图片入口**（旧的 `ChatPanel.qml` 里那套 Ctrl+V 粘贴 + 缩略图预览，
> 在 T-286 迁移到主窗时**没有搬过来**）。
> **本轮不要求你补这个功能**——那是功能缺失，不是 UI 精修。若你顺手做了很好的粘贴交互，写进交付说明让项目方评估。

### 3.6 任务 E：细节打磨清单

这些是"高级感"的来源，逐条做：

- [ ] **所有可点击元素都有 cursorShape**（`cursorShape: Qt.PointingHandCursor`，或用 `HoverHandler`）—— 门禁 R4 会查
- [ ] **所有状态切换都有过渡动画**（`theme.animFast`~`theme.animNormal`，`Easing.OutCubic`），不要生硬跳变
- [ ] **卡片间距 `theme.cardGapSpec`、卡片内边距 `theme.cardPadding`、卡片内元素间距 `theme.spaceMd`** —— 全部用令牌
- [ ] **滚动条美化** —— 现在是系统默认粗滚动条。做 6px 宽、圆角、半透明、悬停加深的细滚动条
- [ ] **禁用区域**：整体 `opacity` 降低之外，加"锁"图标或斜纹底提示（可选）
- [ ] **提示条**（琥珀/绿/红那几条）统一：左侧 3px 色条 + `radiusMedium` + 内边距 10/12，颜色用 `hintWarnBg`/`hintOkBg`/`hintErrorBg` 系列
- [ ] **字号严格走 5 级字阶**：`fontPageTitleSpec` 19 / `fontSectionSpec` 14 / `fontBodySpec` 13 / `fontCaptionSpec` 11 / `fontMicro` 10。**不要再出现 15、12 这种散落值**（门禁 R2/R7 会拦）
- [ ] **阴影只用于两处**：卡片（`theme.shadowWindow` 极轻）、浮层元素。**不要给每个控件都加阴影**——那会显脏
- [ ] **空状态**：对话无消息时给一个"图标 + 主句 + 副句"的引导，不要只留一片空白

---

## 四 已踩过的坑（照做可以少走弯路）

### 4.1 QML 通用

1. **`Rectangle` 不要自引用 `implicitWidth/implicitHeight`** —— 无内容时恒为 0，界面空白。尺寸由内部 `Text`/`Column` 的 implicit 尺寸决定。
2. **控件只设 `objectName` 不够** —— 别的控件若按 `id` 引用它，必须同时给 `id`，否则 `ReferenceError` **静默失败**（界面莫名空白）。本项目实际踩过：`chatPendingImages` 只写了 `objectName`，导致选图/发送/移除三个动作全部失效而面板照常打开。
3. **`Button` 有默认 `implicitWidth`** —— 在 `RowLayout` 里不显式限宽会挤掉旁边的标题（本项目实际发生过：标题被压成"和…"）。标题用 `Layout.fillWidth`，按钮用 `Layout.preferredWidth`。
4. **`context property` 在 `engine.load()` 之前注入** —— 这是 C++ 侧的事，但要知道：QML 加载时解析标识符，晚注入等于不存在。
5. **`ScrollView` 的 `contentWidth` 必须钉住** —— 见 4.5，这是本项目最坑的一条。

### 4.2 窗口相关

6. **去掉 `Qt.FramelessWindowHint` 后，窗口默认拖不动** —— 本项目的做法是页头 `onPressed: xxx.startSystemMove()`，四边 MouseArea `startSystemResize(edges)`。**这两个调用不能删**。
7. **不要手工累加 `x/y` 做拖动** —— 会抖、会拖出屏幕。用 `startSystemMove()` 交给系统。
8. **全屏 `MouseArea` 判断"是否命中边缘"行不通** —— 它会盖住内部控件，`z: -1` 又收不到事件。用四条 4px 细条。

### 4.3 对话列表（**改动风险最高，务必读**）

9. **`msgList` 必须是 `ListView`** —— 当前实现就是 `ListView`（`ChatPage.qml:70`）。**不要换成 `Flickable` 或 `Column`**：
   它是消息区的唯一数据驱动容器，换掉等于重写整页逻辑，而 E1~E20 里没有一条会替你抓到"消息不显示了"。
10. **`delegate` 行高必须取气泡的 `height`，不能用 `implicitHeight`** —— `Rectangle` 的 `implicitHeight` 无内容时恒为 0，会导致每行只有 8px、所有气泡层叠（本项目实际发生过，用户截图报障）。
11. **`ListView` 的高度不要绑到 `contentHeight`** —— 会形成循环绑定。本项目曾因此出现"QML 循环绑定 → 160×160 透明方块"（T-280）。

### 4.4 素材与资源

12. **新增图片必须登记 `ui/qml/qml.qrc`** —— 否则构建通过、运行时白图。
13. **Qt 5.15 的 `Image` 没有 `sourceRect`**（Qt6 才有）。要裁 sprite sheet 的一帧，用「clip 视口 + 整张图左移」：`Image.width = viewport.width * 帧数`、`x = -frameIndex * viewport.width`。
14. **DWM 窗口阴影会成为截图伪影** —— `PrintWindow` 抓到四周黑边是阴影，不是 UI 缺陷。核验 UI 时裁掉再判断。

### 4.5 QML 布局三连坑（**这三条本项目全踩过，改之前先读**）

15. **`ScrollView` 的 `contentItem` 是 `Flickable`，宽度默认绑到内容的 `implicitWidth`** —— 而里面 `ColumnLayout` 又写 `width: parent.width`，互相依赖成环 → QML **静默放弃绑定**，整张卡片被压成最小宽度。
    实测症状：卡片只有 ~60px 宽，输入框里的地址/模型名全被截断（截图里显示成 `atiible-mode/v1`），
    而 11 项断言全绿（它们不检查像素）。
    **正解：`contentWidth: availableWidth`** —— 把环断掉。（`SettingsPage.qml:37` 已经这么写了，**别删**）
16. **QML 里写错标识符不会编译报错** —— 对不存在的属性只在运行时变成 `undefined`，表现为"开关点不动""文字不显示"。改完必须点一遍。
17. **`.qml` 改了但界面没变** —— 先删 `build-ninja\qrc_qml.cpp` 再构建（rcc 有时不感知 QML 内容变化）。`build.ps1` 已处理，但手工构建时要注意。

---

## 五 交付要求（照做，不要自己发挥）

### 5.1 硬约束

1. **功能不变**：所有 C++ 接口、2.1 里的 `objectName`、2.2 里的交互行为保持原样。只改 `.qml` 和 `ui/assets/`。
2. **不新增重依赖**（见 2.4）。
3. **不动 C++**（见 2.5）。
4. **不改文件名、不改 `qml.qrc` 里的别名**。
5. **不碰 `MainWindow.qml` 的窗口框架逻辑**（页内标题行可以改，窗口拖动/缩放热区不行）。
6. **自行验证，附真实证据**（见 5.2 / 5.3）。

### 5.2 自验（不做这一步一律退回）

```powershell
cd F:\桌面宠物

# 1) 构建
.\tools\dev\build.ps1

# 2) 自测（必须 E1~E20 全 PASS、退出码 0）
.\tools\dev\selftest.ps1

# 3) UI 规范门禁（必须 0 违规；你的改动最容易被这条拦）
python tools\dev\check-ui-spec.py
```

### 5.3 必须附的证据（**缺一项即退回**）

> 上一轮的交付方声称附了"设置页改后截图"，实际两张都是**桌面照，设置面板根本不在画面里**。这次请务必确认截图上**确实有你要交付的界面**。

| # | 证据 | 要求 |
|---|---|---|
| 1 | 设置页截图 | 完整一屏（要能看见页头）+ 自定义接口开启状态一张、关闭置灰状态一张 |
| 2 | 对话页截图 | **有消息的状态**（至少 3 条来回，含用户与助手），能看清气泡与输入区 |
| 3 | 按钮状态截图 | 悬停态、按下态、禁用态各一张（可拼图） |
| 4 | 最小尺寸截图 | 760×520 下两页各一张（小尺寸最容易露馅） |
| 5 | `selftest.ps1` 完整输出 | 必须含 `✅ 自测通过：E1~E20 全 PASS` |
| 6 | `check-ui-spec.py` 输出 | 必须含 0 违规 |
| 7 | `objectName` diff 结果 | 见 2.1 末尾的自查命令，贴出"无删除行"的结果 |

### 5.4 交付说明必须写清

1. 改了哪些文件（逐个列出）
2. `objectName` 是否有任何增删（**答"无删除"**，若有新增请列出新增项）
3. 是否新增 `import`、是否新增 qrc 条目、是否新增素材文件
4. 五个设计任务（A 控件视觉 / B 页头 / C 气泡 / D 输入区 / E 细节）**分别做到什么程度**，逐项说明
5. 新增/修改了哪些主题令牌，是否已同步 `docs/design/UI-DESIGN-SPEC.md`
6. 有哪一项没做到 / 有妥协，如实写（**项目方接受"没做完但说清楚"，不接受"声称完成实则没做"**）

### 5.5 会被打回的做法

- 改了/删了 2.1 里任何一个 `objectName`
- 删掉 `startSystemMove()` / `startSystemResize()` 调用（窗口变死窗口）
- 把 `msgList` 从 `ListView` 换成别的类型
- 把设置页的"改完即存"改成"点保存才生效"
- 把密钥框的"留空=保持原值 + 保存后清空"逻辑改掉
- 引入 `QtQuick.Dialogs` 或其他重依赖
- 自作聪明给对话页加回"发送图片按钮"（用户明确不要）
- 新增素材未登记 `qml.qrc`
- 只改 QML 却不跑 `selftest.ps1` + `check-ui-spec.py`
- 声称"完成"但 `selftest` 有 FAIL 或 `check-ui-spec` 有违规
- 附了截图但截图里没有目标界面
- 顺手"重构"了 C++ 逻辑

---

## 六 附：现有设计令牌（直接用，缺了就扩充）

`ui/qml/ThemeTokens.qml` 里的核心令牌（共 70+ 个，这里是常用部分）：

```
品牌/强调  accent #E8833A   accentHover   accentPressed   accentSoft
           brandOrange / brandBlue / brandGreen
背景      windowBg   cardBg   cardBorder   surface   surfaceDark
           surfaceWindow / surfaceCard / surfaceSunken（规范版）
文字      textPrimary #3B3F45   textSecondary   textTertiary   textOnAccent
           inkPrimary / inkSecondary / inkTertiary（规范版，同值不同名）
输入      fieldBg   fieldBgReadOnly   fieldBorder   fieldBorderFocus
           fieldText   fieldPlaceholder
开关      trackOn   trackOff   knob   knobBorder
按钮      btnSecondaryBg / btnSecondaryBorder / btnSecondaryText
           btnSecondaryHover / btnSecondaryPressed / btnDisabledBg
           btnDangerText / btnDangerBorder
提示      hintInfoBg/Text/Surface/Border   hintWarn...   hintOk...   hintError...
边框      borderWindow / borderCard / borderField / borderControl / borderFocus / borderOnAccent
           borderWidthWindow / borderWidthCard / borderWidthControl
间距      spaceXs 4  spaceSm 8  spaceMd 12  spaceLg 16  spaceXl 20
           cardPadding 16  cardGap 14  cardGapSpec
尺寸      controlHeight 36  controlHeightSm  fieldHeight  switchW  switchH
           iconBtnSize  iconBtnHitSize
字号      fontPageTitleSpec 19  fontSectionSpec 14  fontBodySpec 13
           fontCaptionSpec 11  fontMicro 10
           （历史别名 fontPageTitle / fontSection / fontOption / fontHint / fontBody 同值）
行高      lineHeightBody   lineHeightBubble
圆角      radiusSmall 6  radiusMedium 10  radiusLarge 16
           radiusWindow / radiusCardSpec / radiusControlSpec / radiusPillSpec（规范版）
动画      animFast  animNormal
阴影      shadowWindow  shadowSticker  shadowOffsetWindow  shadowOffsetSticker
交互      hoverOverlay  pressOverlay  closeHover  closeHoverSoft
分割      divider
```

**改视觉请优先扩充这个文件，不要在控件里散落硬编码色值** —— 门禁 R1 会直接拦下（本项目已因此出现过配色不一致）。

> ⚠️ **历史别名（`fontPageTitle` / `radiusSmall` 等）不要删**：旧文件还在用，删了会静默变 `undefined`。
> 新代码请用 `*Spec` 结尾的规范版令牌；同一页里不要两种混用。

---

## 七 有问题问什么

本任务书已覆盖：**要做什么 / 不能改什么 / 怎么验证 / 怎么交付 / 哪些坑已踩过**。

若仍有疑问：**先跑一遍 `.\tools\dev\selftest.ps1` 确认基线全绿**，再带具体问题（附截图或报错原文）来问。不要凭猜测动 C++ 层。