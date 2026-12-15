# 交接任务书 · DeskMate Spirit Pet 设置页 / 对话页 UI 精修（第二轮）

> 本文档是给**外部 AI / 外包开发者**的任务书。**读完这一篇就能开工，不需要读项目其他文档。**
> 提出方：项目负责人（用户）　编写方：项目内 AI　日期：2026-12-10
>
> **上一轮**（T-215/T-216，宠物图片化 + 设置页卡片化）已完成并合入，本文是**第二轮**：
> 用户对上一轮结果仍不满意，原话是"设置页面和聊天页面感觉还是很奇怪，比如又标题栏，按钮很丑，你需要有设计感一点"。

> ## ⚠️ 结构已变更（D-35 / D-36，2026-12-12 更新）
>
> 本文最初写于 2026-12-10。**之后两轮改动删掉了设置页的整块内容，动手前务必看这一节**，否则会照着已不存在的控件做设计：
>
> | 已删除 | 说明 | 依据 |
> |---|---|---|
> | **宠物尺寸切换（一整块）** | `sizeRepeater` 及三档按钮全部删除。尺寸已固定为单一值（`Main.qml` 的 `petSize = 110`，比原"小"还小）。**不要再设计"小/中/大"三个按钮** | D-36 ① |
> | **拖入配置文件导入（一整块）** | `llmDropArea` / `llmDropHint` / `llmImportTitle` / `llmImportStatus` / `llmPathField` / `llmImportButton` 全部删除。地址/模型/密钥改由三个**可编辑输入框**直接填写 + `onEditingFinished` 自动落盘 | D-36 ② |
> | **备用通道卡片（一整块）** | `llmFallbackSwitch` 及整张卡片删除。现在只有「内置免费通道」和「自定义接口」两条 | D-34 |
>
> **新增**：对话页有图片输入区（待发缩略图预览 + 移除按钮 + 气泡内缩略图），`objectName` 分别为 `chatPendingImages` / `chatPickImage`。设计对话页时请把它一起考虑。
>
> 本文档其余部分（视觉规范、色板、间距、组件清单、禁忌）**仍然有效**。

---

## 〇 一句话说清要做什么

这是 Windows 桌面宠物程序（Qt 5.15.2 + QML），有**两个独立窗口**：

| 窗口 | 文件 | 用户的话 |
|---|---|---|
| 设置页 | `ui/qml/SettingsPanel.qml` | "布局、样式都不好，我需要更好的UI，更加真实" |
| 对话页 | `ui/qml/ChatPanel.qml` | "按钮很丑，需要有设计感一点" |

**你要做的就是把这两个窗口做得好看、精细、像一个真的桌面产品。功能一个都不能变。**

### 已经替你做掉的部分（你不用管）

- **系统标题栏已去掉**（`Qt.FramelessWindowHint`），窗口拖动/缩放已实现（`startSystemMove` / `startSystemResize`）
- 主题令牌 `ThemeTokens.qml` 已扩充为完整设计系统
- 分组卡片结构、浅灰底 + 白卡片的分层已建立

### 你要解决的核心问题

用户说"按钮很丑、没有设计感"。**上一轮的失败点在于：只换了布局，没换视觉语言。** 具体表现：

1. **按钮是 Qt 默认外观**——即便包了一层 `Rectangle`，圆角/字重/内边距/悬停态/禁用态都没做精细，看起来像"积木"
2. **窗口没有"头"**——去掉系统标题栏后，顶部只剩一行小字，没有视觉重心（专业应用的标题区通常有明确的层级、留白、可能还有图标/品牌色）
3. **控件之间缺乏呼吸感**——卡片内元素等距堆叠，没有"分组内的子分组"
4. **对话气泡太素**——纯色圆角矩形，没有尾巴、没有时间戳、没有角色区分度
5. **输入区是裸的 `TextArea`**——没有"输入框应当有的"聚焦环、发送按钮也没有主次

**你的任务就是把这五条彻底解决。**

---

## 一 项目基本情况（开工前必读）

### 1.1 技术栈

| 项 | 版本 / 位置 |
|---|---|
| Qt | 5.15.2（msvc2019_64），Qt Quick 2.15、Qt Quick Controls 2.15、Qt Quick Layouts 1.15 |
| 编译器 | MSVC 2019（`D:\product\VC\Tools\MSVC\14.29.30133`） |
| 构建 | CMake + Ninja（`F:\Qt\Tools\Ninja\ninja.exe`） |
| 构建目录 | `F:\桌面宠物\build-ninja` |
| 源码 | `F:\桌面宠物\` |
| 语言 | C++17 + QML |

### 1.2 你会碰到的文件

```
F:\桌面宠物\
├─ ui/qml/
│  ├─ SettingsPanel.qml      ← 重点 1
│  ├─ ChatPanel.qml          ← 重点 2
│  ├─ ThemeTokens.qml        ← 设计令牌（颜色/字号/间距，改视觉优先改这里）
│  ├─ PetSwitch.qml          ← 开关控件（可重做外观，但不能改对外属性）
│  ├─ PetField.qml           ← 输入框控件
│  ├─ PetPrimaryButton.qml   ← 主按钮
│  ├─ PetSecondaryButton.qml ← 次按钮
│  ├─ PetMenu.qml            ← 右键菜单（可一并美化）
│  └─ qml.qrc                ← QML 文件清单（新增 .qml 必须登记）
└─ ui/assets/                ← 图标等素材
```

### 1.3 构建（必须能跑通，这是验收前提）

```powershell
# 在 PowerShell 里执行（本机 vcvars64.bat 不可用，环境变量必须手动给）
$env:INCLUDE = "D:\product\VC\Tools\MSVC\14.29.30133\include;D:\Windows Kits\10\Include\10.0.22621.0\ucrt;D:\Windows Kits\10\Include\10.0.22621.0\um;D:\Windows Kits\10\Include\10.0.22621.0\shared;D:\Windows Kits\10\Include\10.0.22621.0\winrt"
$env:LIB = "D:\product\VC\Tools\MSVC\14.29.30133\lib\x64;D:\Windows Kits\10\Lib\10.0.22621.0\ucrt\x64;D:\Windows Kits\10\Lib\10.0.22621.0\um\x64"
$env:Path = "D:\product\VC\Tools\MSVC\14.29.30133\bin\Hostx64\x64;" + $env:Path
& "F:\Qt\Tools\Ninja\ninja.exe" -C "F:\桌面宠物\build-ninja"
```

**改了 `.qml` 必须先删掉 `build-ninja/qrc_qml.cpp` 再构建**（否则 QML 不会重新打包进 exe）：

```powershell
Remove-Item "F:\桌面宠物\build-ninja\qrc_qml.cpp" -ErrorAction SilentlyContinue
```

### 1.4 自测（硬门槛，改完必须全绿）

```powershell
cd F:\桌面宠物
powershell -NoProfile -ExecutionPolicy Bypass -File "tools\dev\selftest.ps1"
```

必须看到：

```
✅ 自测通过：STEP1~5 + E1~E16 全 PASS，退出码 0，文档同步，HTML 文档最新，提交门禁启用
```

**任何一条 FAIL 都不算交付。** 其中：

- `E11` 专门测设置页——它用 `findChild(objectName)` 定位控件并**合成鼠标点击**，改 `objectName` 或改变控件层级会让它直接挂
- `E14` 专门测对话页——它检查消息气泡的几何（行高 ≥ 气泡高度、相邻行不重叠）和按钮路径

### 1.5 看实际界面（自测过了不代表好看）

```powershell
& "F:\桌面宠物\build-ninja\bin\DeskMate.exe"
# 右键宠物 → 打开设置 / 打开对话
```

窗口是**无边框**的：拖标题区移动、拖四边缩放。

---

## 二 必须遵守的硬契约（违反了直接打回）

### 2.1 `objectName` 一个都不能改、不能删

自动化靠 `objectName` 定位控件。**下面是当前完整清单，改完必须逐项还在**（新加控件请另起名字，不要复用）：

**设置页 `SettingsPanel.qml`**

| objectName | 类型 | 作用 |
|---|---|---|
| `settingsPanel` | ApplicationWindow | 窗口根 |
| `settingsHeader` | ColumnLayout | 页头容器（T-218 新增） |
| `settingsTitleText` | Text | 页头标题「DeskMate设置」 |
| `settingsTitleDrag` | MouseArea | 标题区拖动（调 `startSystemMove()`，**逻辑不能删**） |
| `settingsResizeLeft` / `settingsResizeRight` / `settingsResizeTop` / `settingsResizeBottom` | MouseArea | 四边缩放（各 4px 细条，调 `startSystemResize()`，**逻辑不能删**） |
| `buttonResetAll` | Button | 恢复默认 |
| `buttonClose` | Button | 关闭设置页 |
| `skinRepeater` | Repeater | 皮肤色块列表（E11 经 `itemAt(index)` 取 delegate） |
| `skinSwatchMouseArea` | MouseArea | 色块点击接收者（**必须在每个 delegate 内部**） |
| `toggleHideOnFullscreen` | PetSwitch | 全屏自动隐藏 |
| `toggleTaskNotification` | PetSwitch | 任务完成通知 |
| `toggleAutoStart` | PetSwitch | 开机自启 |
| `llmActiveChannelHint` | Text | 当前通道提示 |
| `llmCustomSwitch` | PetSwitch | **使用自定义接口** 总开关 |
| `llmCustomLockedHint` | Text | 未开启提示 |
| `llmCustomArea` | ColumnLayout | 自定义区域容器（**靠 `enabled` 整体置灰**） |
| `llmBaseUrlField` | PetField | **可编辑**：接口地址 |
| `llmModelField` | PetField | **可编辑**：模型名 |
| `llmKeyField` | PetField | **可编辑**：密钥（`echoMode: Password`，留空=保持原值） |
| `llmSaveButton` | Button | 立即保存 |
| `llmCustomReadyHint` | Text | 配置不完整提示 |
| `llmUseDefaultButton` | Button | 恢复内置免费通道 |
| `llmFallbackLockedHint` | Text | 备用未开启提示 |
| `llmFallbackArea` | ColumnLayout | 备用区域容器（靠 `enabled` 置灰） |
| `llmFallbackBaseUrlField` | PetField | 备用接口地址 |
| `llmFallbackModelField` | PetField | 备用模型 |
| `llmFallbackKeyField` | PetField | 备用密钥（密码态） |
| `llmFallbackReadyHint` | Text | 备用配置不完整提示 |

**对话页 `ChatPanel.qml`**

| objectName | 类型 | 作用 |
|---|---|---|
| `chatPanel` | Window | 窗口根 |
| `chatResizeLeft` / `chatResizeRight` / `chatResizeTop` / `chatResizeBottom` | MouseArea | 四边缩放（各 4px 细条，调 `startSystemResize()`，**逻辑不能删**） |
| `chatToolbar` | RowLayout | 顶部工具栏 |
| `chatTitleText` | Text | 标题文字 |
| `chatTitleDrag` | MouseArea | 标题区拖动（**逻辑不能删**） |
| `chatClear` | Button | 清空（两段式确认，逻辑不能改） |
| `chatMinimize` | Button | 最小化 |
| `chatClose` | Button | 关闭 |
| `chatMessageArea` | Item | 消息区容器 |
| `chatList` | Flickable | 消息滚动区（**必须是 Flickable，不能换回 ListView**，见 4.3） |
| `messageColumn` | Column | 消息列 |
| `chatStreamingFooter` | Item | 流式回复临时气泡 |
| `chatEmptyHint` | Column | 空状态提示（T-250 起为「图标+主句+副句」，不再是单行 Text） |
| `chatJumpLatest` | Button | 「回到最新消息」 |
| `chatVBar` | ScrollBar | 竖向滚动条 |
| `chatDefaultChannelHint` | Text | 免费通道提示 |
| `chatStatus` | Text | 发送中 / 错误状态行 |
| `chatInputRow` | RowLayout | 输入区行 |
| `chatInputScroll` | ScrollView | 输入框滚动容器 |
| `chatInput` | TextArea | 输入框（**Enter 发送 / Shift+Enter 换行逻辑不能改**） |
| `chatSend` | Button | 发送 |
| `chatCancel` | Button | 停止 |

> **自查命令**（提交前自己跑一遍，确认一个都没少）：
> ```bash
> # 与改造前对比（把 <HEAD> 换成你开工时记下的提交）
> grep -oE 'objectName: *"[a-zA-Z0-9_]+"' ui/qml/SettingsPanel.qml | sort > /tmp/new.txt
> git show <HEAD>:ui/qml/SettingsPanel.qml | grep -oE 'objectName: *"[a-zA-Z0-9_]+"' | sort > /tmp/old.txt
> diff /tmp/old.txt /tmp/new.txt   # 只允许新增行，不允许出现 "<" 开头的删除行
> ```

### 2.2 交互逻辑不能变（这些是"行为"，不是"外观"）

**设置页**

- 开关 → `conversation.setCustomEnabled(checked)` / `setFallbackEnabled(checked)`，**默认都是关闭**
- 未开启时区域必须 `enabled: false`（**真正不可操作**，不只是看着灰）+ `opacity` 降低 + 显示"未开启…"提示
- 输入框回车（`onEditingFinished`）触发保存
- "保存"按钮只在 `customDirty` 为真时可用
- 皮肤色块 → `petSettings.setSkin(modelData)`；尺寸 → `petSettings.setPetSize(modelData)`

**对话页**

- 清空是**两段式确认**：点一次变"确认清空"，4 秒内再点才真清空（`armed` 属性 + Timer）
- Enter 发送、Shift+Enter（或 Ctrl+Enter）换行
- 消息不满一屏时**整体贴底**；超过一屏自动跟随最新；用户上翻时**不打断**并显示「回到最新消息」
- 发送按钮 `enabled` 条件：`conversation.configured && !conversation.busy && 输入非空`
- 「停止」按钮仅在 `conversation.busy` 时可见

### 2.3 窗口拖动/缩放逻辑不能删

`settingsTitleDrag` / `chatTitleDrag` 的 `onPressed: xxx.startSystemMove()` 和四条 `*Resize*` 的 `startSystemResize(...)` **是窗口唯一能拖动/缩放的方式**（系统标题栏已去掉）。你可以换外观、挪位置，但**不能删掉这些调用**，否则窗口就变成拖不动的死窗口。

> 这两个方法在 Qt 5.15 的 `QtQuick/Window` 插件里已确认存在（`plugins.qmltypes` 的 `startSystemMove` / `startSystemResize`）。**不要改成手工累加 `x/y` 的写法**——那会有抖动和拖出屏幕的问题。

### 2.4 不要新增 Qt 模块依赖

- **`QtQuick.Dialogs`（FileDialog）绝对不能用**——它 `depends QtQuick.PrivateWidgets`（属 Qt Widgets），本项目没链接，运行时报 `module not installed`；引入会让安装包从 16MB 涨到 36MB。选文件用现有 `DropArea` + 路径粘贴。
- 新增 `import` 前先确认模块在 `F:\Qt\5.15.2\msvc2019_64\qml\` 下存在。
- **`QtQuick.Shapes` 可以用**（Qt 5.15 自带，无额外依赖），适合画非矩形装饰。
- 新增素材/新增 `.qml` 必须登记 `ui/qml/qml.qrc`，否则构建能过、运行白图。

### 2.5 不要碰 C++

`core/`、`features/`、`integration/`、`app/` 全部不要动。需要 C++ 配合的写进交付说明，由项目方评估。

---

## 三 设计任务（这才是重点，请认真做）

### 3.1 设计基调

**参考气质**：macOS 系统设置、Windows 11 设置、Linear、Raycast、Arc 浏览器的偏好面板。

**关键词**：克制、有呼吸感、精细、有层次。**不要花哨**——这是一个常驻桌面的小工具，不是营销页。

**一条硬要求**：所有视觉细节必须**成体系**——同一个"可点击元素"，在设置页和对话页必须长得一致（圆角、内边距、字重、悬停/按下/禁用态行为都一样）。

### 3.2 任务 A：按钮与控件的视觉语言重建（最核心）

用户唯一明确点名的问题就是"**按钮很丑**"。当前四个基础控件（`PetSwitch` / `PetField` / `PetPrimaryButton` / `PetSecondaryButton`）都只是"包了一层 Rectangle"，你要把它们做成真正的设计系统组件。

#### A1 按钮（`PetPrimaryButton` / `PetSecondaryButton`）

必须补齐这些状态，缺一不可：

| 状态 | 必须的视觉反馈 |
|---|---|
| 默认 | 主按钮：品牌橙实心；次按钮：白底 + 1px 描边 |
| 悬停（hover） | 底色/描边变化，**用 `Behavior on color { ColorAnimation { duration: 120 } }` 平滑过渡** |
| 按下（pressed） | 明显下沉：底色加深 + 可选 `scale: 0.98` |
| 聚焦（activeFocus） | **可见的聚焦环**（外发光或 2px 描边偏移 2px），键盘用户必须看得出来 |
| 禁用（!enabled） | 底色降到 45% 不透明度 + 文字变灰，**且光标不变手型** |
| 加载中（可选） | 主按钮内嵌小转圈（`BusyIndicator`）|

细节要求：

- **高度统一 36px**（`theme.controlHeight`），左右内边距 16px
- **圆角 8px**（不是现在的 10~16 混用），同类控件圆角必须一致
- 字重：主按钮 `Medium`(500)，次按钮 `Normal`(400)
- **不要用 emoji 当图标**——要图标就用 `QtQuick.Shapes` 画细线图标，或用 `ui/assets/` 里的 PNG
- 按钮里若有图标，图标与文字的间距固定 6px

#### A2 开关（`PetSwitch`）

当前是"圆角轨道 + 圆点"，你要做到 iOS/macOS 级：

- 轨道：开 #E8833A / 关 #CDD2D9；**关态也要有 1px 内描边**（否则浅底上看不清边界）
- 圆点：白色 + **极轻的投影**（用两层 Rectangle 或 `DropShadow` 效果模拟，不要用 Qt5Compat 的 DropShadow——那个模块可能没装）
- **滑动动画 160ms + `Easing.OutCubic`**，圆点在端点时不能压住轨道圆角
- 整行可点击（现在是 `Layout.fillWidth` + 文字，确认点文字也能切）
- 禁用态：轨道降透明度 + 圆点变灰

#### A3 输入框（`PetField`）

- 高度 36px，圆角 8px，底色 #F7F8FA，1px 描边 #DDE1E6
- **聚焦时**：描边变品牌橙 + 外扩 3px 的淡橙光晕（`Rectangle { color: transparent; border... }` 叠一层，或 `MultiEffect`）
- placeholder 颜色比正文浅两档
- **只读态**（`llmBaseUrlField` / `llmModelField` 是只读的）：底色略深 + 文字用次要色 + 光标不变 I 型
- 密码态（`llmFallbackKeyField`）：确认显示的是圆点而不是明文

#### A4 滑块 / 分段控件（尺寸选择现在是三个并排按钮）

**建议改成 iOS 风格的「分段控件」（segmented control）**：

- 一个整体胶囊底槽（#F0F2F5），内部三等分
- 选中项：白色小块 + 轻投影 + 品牌橙文字，**带 160ms 滑动动画**
- 这样比三个独立按钮更"高级"，也更省空间

> 注意：`sizeRepeater` 的 delegate 必须是**可被合成点击**的元素（E11 会 `itemAt(index)` 后发鼠标事件）。改成动画胶囊时，确保 delegate 根节点仍是可点击的 `QQuickItem`，且 `setPetSize` 在点击时被调用。

#### A5 皮肤色块

现在是三个带文字的圆。建议升级：

- 圆形色块 + **选中态：外圈 2px 品牌橙 + 内圈留白 3px**（类似 macOS 选色）
- 悬停：轻微放大 1.05
- 色块内不要放"橘/灰/粉"文字（太小太挤），把名称放到色块下方小字，或选中时才显示

### 3.3 任务 B：窗口"头部"设计

去掉系统标题栏后，现在顶部只有一行小字 —— 没有视觉重心。要求：

**设置页页头**（`settingsHeader`）

- 高度约 56px，与内容有明确分隔（细分割线或底色差异）
- 左侧：可选一个小图标（猫爪/齿轮，用 `QtQuick.Shapes` 画）+ 标题「DeskMate设置」17~19px 半粗
- 右侧：**一个明确的关闭按钮**（现在关闭按钮在底部，用户可能找不到）
  - **注意**：底部 `buttonClose` 必须保留（E11 会点它），你可以**两处都放**——底部那份是"主操作"（恢复默认 / 完成），顶部那份是"随手关闭"
- 整个页头（除关闭按钮）可拖动

**对话页页头**（`chatToolbar`）

- 高度约 48px
- 左侧：宠物头像（42px 圆角方块，可用 `ui/assets/pet/orange/breathing.png` 第一帧裁剪显示）+ 标题「和DeskMate聊聊」+ 下方一行小字（"内置免费通道"或"你的自定义接口"）
- 右侧：清空 / 最小化 / 关闭三个按钮
  - **这三个现在是最丑的**（默认 `Button` + 文字 "清空"、"—"、"✕"）
  - 改成**圆形图标按钮**（28×28，悬停显现浅灰底），图标用 `QtQuick.Shapes` 画细线：
    - 清空：垃圾桶或"斜线圆圈"
    - 最小化：一条横线
    - 关闭：十字
  - 关闭按钮悬停时**变红**（#E5484D）——这是桌面应用的通用约定
- 整个页头（除按钮）可拖动

### 3.4 任务 C：对话气泡重做

现在是纯色圆角矩形，太素。要求：

1. **区分角色**——自己的消息（右侧，品牌橙）与宠物回复（左侧，浅灰 #F3F4F6）现在只靠颜色区分，可加强：
   - 宠物侧加一个**小头像**（24px，圆形，用宠物素材裁一帧）
   - 自己的消息不加头像（微信/iMessage 惯例）
2. **气泡尾巴**——用 `QtQuick.Shapes` 画一个小三角，或用 3 个重叠圆角矩形叠加模拟。**不要用 `Rectangle` 的 `radius` 拼**（拼不出干净的角）
3. **最大宽度 78%**（现在是 80%，略宽）
4. **行距**：气泡内上下内边距 10px、左右 14px；行高（`lineHeight`）1.35
5. **圆角**：所有角 14px，**靠头像那一侧的角改成 4px**（这是 Telegram/iMessage 的做法，能显著提升精致度）
6. **消息间距 10px**；同一发送者的连续消息间距 4px
7. **流式气泡**（`chatStreamingFooter`）——正在打字时显示三个跳动的点，不要只显示一条竖线 `▍`
8. **可选**：消息时间戳（小字，悬停才显示）——**但不要动 `conversation.messages` 的数据结构**，模型里没有时间字段就不要硬做

### 3.5 任务 D：输入区重做

现在是裸 `TextArea` + 两个默认按钮。

- 输入框做成**一体化输入区**：圆角 12px 的容器，内含 `TextArea` + 右侧发送按钮
- 发送按钮：**圆形 32px**，实心品牌橙，内含向上箭头图标（`QtQuick.Shapes` 画）；输入为空时降为浅灰不可点
- 聚焦时整个容器描边变橙 + 淡光晕
- 「停止」按钮（`chatCancel`，仅 busy 时显示）放在发送位置，改成方形"停止"图标
- 底部一行小字保留（"由内置免费通道提供回复 · 可在设置里换成自己的接口"）

### 3.6 任务 E：细节打磨清单

这些是"高级感"的来源，逐条做：

- [ ] **所有可点击元素都有 `cursorShape: Qt.PointingHandCursor`**（或在 `HoverHandler` 里设）
- [ ] **所有状态切换都有过渡动画**（120~180ms，`Easing.OutCubic`），不要有生硬的跳变
- [ ] **卡片之间间距 14px、卡片内边距 16px、卡片内元素间距 12px**（已有令牌 `cardGap` / `cardPadding` / `spaceMd`，统一用）
- [ ] **滚动条美化**——现在是系统默认粗滚动条。做一个 6px 宽、圆角、半透明、悬停加深的细滚动条
- [ ] **禁用区域**：整体 `opacity: 0.45` 之外，加一个"锁"图标或斜纹底提示（可选）
- [ ] **提示条**（琥珀色/绿色/红色那几条）统一：左侧 3px 色条 + 圆角 8px + 内边距 10/12px
- [ ] 字号严格分三级：页标题 19 / 区块标题 14 / 正文 13 / 辅助 11（令牌已有，**不要再出现 15、12 这种散落值**）
- [ ] 阴影只用于两处：卡片（极轻）、浮层按钮（如「回到最新消息」）。**不要给每个控件都加阴影**——那会显脏

---

## 四 已踩过的坑（照做可以少走弯路）

### 4.1 QML 通用

1. **`Rectangle` 不要自引用 `implicitWidth/implicitHeight`**——无内容时恒为 0，界面空白。尺寸由内部 `Text`/`Column` 的 implicit 尺寸决定。
2. **控件只设 `objectName` 不够**——别的控件若按 `id` 引用它，必须同时给 `id`，否则 `ReferenceError` **静默失败**（界面莫名空白）。
3. **`Button` 有默认 `implicitWidth`**——在 `RowLayout` 里不显式限宽会挤掉旁边的标题（本项目实际发生过：标题被压成"和…"）。标题用 `Layout.fillWidth`，按钮用 `Layout.preferredWidth`。
4. **`context property` 在 `engine.load()` 之前注入**——这是 C++ 侧的事，但要知道：QML 加载时解析标识符，晚注入等于不存在。
5. **独立窗口 QML（根节点 `Window`/`ApplicationWindow`）必须 `import QtQuick.Window 2.15`**，否则报 `Window is not a type`，且 `QQmlComponent::create()` **静默失败**（连错误都不打印）。

### 4.2 窗口相关

6. **去掉 `Qt.FramelessWindowHint` 后，窗口默认拖不动**——本项目的做法是标题区 `onPressed: xxx.startSystemMove()`，四边 MouseArea `startSystemResize(edges)`。**这两个调用不能删**。
7. **不要手工累加 `x/y` 做拖动**——会抖、会拖出屏幕。用 `startSystemMove()` 交给系统。
8. **全屏 `MouseArea` 判断"是否命中边缘"行不通**——它会盖住内部控件，`z: -1` 又收不到事件。用四条 4px 细条。

### 4.3 对话列表（**改动风险最高，务必读**）

9. **`chatList` 必须是 `Flickable`，不能换回 `ListView`**。原因：本项目需要"消息不满一屏时整体贴底"，`ListView` 的高度绑定会和 `contentHeight` 形成循环（QML 告警）。
10. **`Flickable` 没有 `count` 属性**——换控件类型后旧属性引用会静默变 `undefined`（本项目曾因此让"回到最新"按钮永不显示）。子项数用 `messageColumn.children.length`。
11. **`Flickable.contentY` 不能为负**——负值贴底会被边界夹回导致内容区全白。正确写法：`topMargin: Math.max(0, height - contentHeight)` + `contentY = contentHeight - height`。
12. **delegate 行高必须取气泡的 `height`，不能用 `implicitHeight`**——`Rectangle` 的 `implicitHeight` 无内容时恒为 0，会导致每行只有 8px、所有气泡层叠（本项目实际发生过，用户截图报障）。**E14 就是为了防这个**。
13. **`Repeater` 的 delegate 不在 QObject 父子树上**——`findChild` 遍历不到，E11 必须经 `Repeater::itemAt(index)` 取。所以你改 delegate 结构时，**`skinRepeater`/`sizeRepeater` 本身必须保持是 `Repeater` 类型**（不能换成 `Column`/`Row` 里手写多个子项）。

### 4.4 素材与资源

14. **新增图片必须登记 `ui/qml/qml.qrc`**——否则构建通过、运行时白图。
15. **Qt 5.15 的 `Image` 没有 `sourceRect`**（Qt6 才有）。要裁 sprite sheet 的一帧，用「clip 视口 + 整张图左移」：`Image.width = viewport.width * 帧数`、`x = -frameIndex * viewport.width`。
16. **DWM 窗口阴影会成为截图伪影**——`PrintWindow` 抓到左右各 8px 黑边是阴影，不是 UI 缺陷。核验 UI 时裁掉再判断。

---

## 五 交付要求（照做，不要自己发挥）

### 5.1 硬约束

1. **功能不变**：所有 C++ 接口、所有 `objectName`、所有交互行为保持原样。只改 `.qml` 和 `ui/assets/`。
2. **不新增重依赖**（见 2.4）。
3. **不动 C++**（见 2.5）。
4. **不改文件名**，`qml.qrc` 里的别名不变。
5. **自行验证，附真实证据**（见 5.2）。

### 5.2 自验（不做这一步一律退回）

```powershell
# 1) 改了 QML 先删缓存
Remove-Item "F:\桌面宠物\build-ninja\qrc_qml.cpp" -ErrorAction SilentlyContinue

# 2) 构建
$env:INCLUDE = "D:\product\VC\Tools\MSVC\14.29.30133\include;D:\Windows Kits\10\Include\10.0.22621.0\ucrt;D:\Windows Kits\10\Include\10.0.22621.0\um;D:\Windows Kits\10\Include\10.0.22621.0\shared;D:\Windows Kits\10\Include\10.0.22621.0\winrt"
$env:LIB = "D:\product\VC\Tools\MSVC\14.29.30133\lib\x64;D:\Windows Kits\10\Lib\10.0.22621.0\ucrt\x64;D:\Windows Kits\10\Lib\10.0.22621.0\um\x64"
$env:Path = "D:\product\VC\Tools\MSVC\14.29.30133\bin\Hostx64\x64;" + $env:Path
& "F:\Qt\Tools\Ninja\ninja.exe" -C "F:\桌面宠物\build-ninja"

# 3) 自测（必须全绿）
cd F:\桌面宠物
powershell -NoProfile -ExecutionPolicy Bypass -File "tools\dev\selftest.ps1"
```

**再加人工截图**（自测过了不代表好看，这条是给你自己看的）：

```powershell
& "F:\桌面宠物\build-ninja\bin\DeskMate.exe"
# 右键宠物 → 打开设置 → 截图（滚到顶 + 滚到底各一张）
# 右键宠物 → 打开对话 → 截图（有消息的状态）
```

### 5.3 必须附的证据（**缺一项即退回**）

> 上一轮（T-215/T-216）的交付方声称附了"设置页改后截图"，实际两张都是**桌面照，设置面板根本不在画面里**。这次请务必确认截图上**确实有你要交付的界面**。

| # | 证据 | 要求 |
|---|---|---|
| 1 | 设置页截图 | 滚到顶部一张（要能看见页头）+ 滚到中间/底部一张 |
| 2 | 对话页截图 | **有消息的状态**（至少 3 条来回），能看清气泡与输入区 |
| 3 | 按钮状态截图 | 悬停态、按下态、禁用态各一张（可拼图） |
| 4 | `selftest.ps1` 完整输出 | 必须含 `✅ 自测通过：…E1~E16 全 PASS` |
| 5 | `objectName` diff 结果 | 见 2.1 末尾的自查命令，贴出"无删除行"的结果 |

### 5.4 交付说明必须写清

1. 改了哪些文件（逐个列出）
2. `objectName` 是否有任何增删（**答"无删除"**，若有新增请列出新增项）
3. 是否新增 `import`、是否新增 qrc 条目、是否新增素材文件
4. 五个设计任务（A 控件视觉 / B 页头 / C 气泡 / D 输入区 / E 细节）**分别做到什么程度**，逐项说明
5. 有哪一项没做到 / 有妥协，如实写（**项目方接受"没做完但说清楚"，不接受"声称完成实则没做"**）

### 5.5 会被打回的做法

- 改了/删了任何 `objectName`
- 删掉 `startSystemMove()` / `startSystemResize()` 调用（窗口变死窗口）
- 把 `chatList` 从 `Flickable` 换成 `ListView`
- 把 `skinRepeater` / `sizeRepeater` 从 `Repeater` 换成别的类型
- 引入 `QtQuick.Dialogs` 或其他重依赖
- 新增素材未登记 `qml.qrc`
- 只改 `SettingsPanel.qml` 却不跑 selftest
- 声称"完成"但 E11 / E14 / E15 / E16 有 FAIL
- 附了截图但截图里没有目标界面
- 顺手"重构"了 C++ 逻辑

---

## 六 附：现有设计令牌（可以直接用，建议扩充而非另起）

`ui/qml/ThemeTokens.qml` 已有（摘录）：

```
品牌/强调  accent #E8833A   accentHover #F0924B   accentPressed #D4722B   accentSoft #FBEADE
背景      windowBg #F2F3F5   cardBg #FFFFFF   cardBorder #ECEEF1
文字      textPrimary #3B3F45   textSecondary #8A9199   textTertiary #A8AEB6
输入      fieldBg #F7F8FA   fieldBorder #DDE1E6   fieldBorderFocus #E8833A
开关      trackOn #E8833A   trackOff #CDD2D9   knob #FFFFFF
提示      hintWarnBg #FBF1DE / hintOkBg #EAF4EC / hintErrorBg #FBEAE9
间距      spaceXs 4  spaceSm 8  spaceMd 12  spaceLg 16  spaceXl 20
         cardPadding 16  cardGap 14
尺寸      controlHeight 36  switchW 42  switchH 25
字号      fontPageTitle 19  fontSection 14  fontOption 13  fontHint 11  fontBody 13
圆角      radiusSmall 6  radiusMedium 10  radiusLarge 16
```

**改视觉请优先扩充这个文件**，不要在控件里散落硬编码色值（本项目已因此出现过配色不一致）。

---

## 七 有问题问什么

本任务书已覆盖：**要做什么 / 不能改什么 / 怎么验证 / 怎么交付 / 哪些坑已踩过**。

若仍有疑问：**先跑一遍 `selftest.ps1` 确认基线全绿**，再带具体问题（附截图或报错原文）来问。不要凭猜测动 C++ 层。
