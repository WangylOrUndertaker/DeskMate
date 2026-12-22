# DeskMate UI 设计规范（v1.0 · 软贴纸）

> **本文是 UI 视觉的唯一事实源。** 改任何颜色、圆角、尺寸、间距、按钮样式之前先读这里；
> 代码里的 `ThemeTokens.qml` 是本文的执行副本，**两者冲突时以本文为准**，并应同步修令牌。
>
> 制定：2026-12-13（D-44）　风格代号：**Soft Sticker（软贴纸）**
> 适用范围：主窗（导航 + 四页：对话/待办/功能/设置）、提醒气泡、托盘菜单。
> **宠物本体素材已整体删除（T-288），不在范围内**（见 §7 的历史说明）。
>
> ⚠ T-292 校正：本文档 2026-12-13 制定时对象是**宠物形态**（透明无边框小窗 + 自绘页头 +
> 三个独立浮窗）。T-286/T-288 改为主窗 + 托盘形态后：主窗**保留系统标题栏**
> （`AppShell.cpp:67` 显式 `setFlag(Qt::FramelessWindowHint, false)`），
> 四个页面嵌在外壳里由导航切换，不再有"独立浮窗"。
> 文中凡提到 `ChatPanel` / `SettingsPanel` / `FeatureManual` 的，都是**当时的实现**
> ——这三个文件仍在 `qml.qrc` 里但**已无实例化点**，条款本身（配色/字阶/圆角/状态/光标）
> 仍然有效且被 `check-ui-spec.py` 守着，只是**被约束的界面换了**。

---

## 〇 为什么要有这份规范（问题不是"不好看"，是"没有规则"）

用户原话："目前窗口的 UI 总感觉怪怪的……比如窗口需要描边，现在没有边界。还有一些按钮规范啊……选择图片按钮，和发送、清空等等按钮都很丑。需要统一样式。"

用户在 2026-12-13 本轮实测出的现状（不是印象，是 grep 全仓的结果）：

| 症状 | 实测数据 | 根因 |
|---|---|---|
| "按钮很丑" | 对话页 **7 个 Qt 原生 `Button`**（清空/最小化/关闭/图片/发送/停止/回到最新）＋设置页 1 个；项目已有 `PrimaryButton`/`SecondaryButton` 却只在设置页用 | 同一界面里并存**两套按钮**：Qt 默认灰白外观 vs 自绘橙色。这不是"配色差"，是"没有统一组件" |
| "没有边界" | 三个窗口全部 `FramelessWindowHint` + 不透明底色，**`border.width` 全为 0、无 `radius`** | 去掉系统标题栏时只删了边框，没有补自绘边框 |
| 圆角乱 | 代码里同时存在 **6 / 8 / 10 / 12 / 14** 五种非语义圆角，另有 26/31（圆形色块，合理） | 无层级规则，随手取值 |
| 字号乱 | 令牌外还散落 **10 / 11 / 12 / 14 / 15** 五种 | 无字阶规则 |
| 色值乱 | **全仓 27 处硬编码色值**：`ChatPanel` 7、`ReminderBubble` 8、`（已删）ProgressBubble` 6、`（已删）OnboardingBubble` 4、`SettingsPanel` 1、`ToggleSwitch` 1 | 令牌存在但没被强制使用 |
| 鼠标没手型 | 全仓 `cursorShape` 12 处，但**其中 10 处是窗口缩放/拖动的 `SizeHor`/`SizeVer`/`SizeAll`**，真正的 `PointingHandCursor` **只有 2 处**（对话页缩略图移除、设置页色块）。**按钮一个都没有** | 可点击元素没有指针反馈 |
| 键盘看不出焦点 | `activeFocus` 只用于 2 处「输入框描边变色」（`FormField`、对话输入框），**按钮聚焦环 0 处** | Tab 走一圈看不出焦点在哪 |

**规范的目的不是让界面"更好看"（那是主观的），而是让上面七条变成可检查的客观条款。**
每条规则都带"怎么检查"，能交给脚本或人一眼判定，不靠审美争论。

---

## 一 风格定义：Soft Sticker（软贴纸）

### 1.1 一句话

> **像一张贴在桌面上的贴纸，而不是一块浮在空中的玻璃。**

### 1.2 为什么选它（而不是苹果风 / Win11 风）

「贴纸」这个物理隐喻**来自宠物形态**（`breathing.png` 自带白色投影晕，贴在桌面上）。
T-292 补充说明：**宠物已删除，但隐喻保留**——主窗仍是卡片式、硬投影、圆角外壳，
与"贴纸"同源。当时选它的理由是"UI 与宠物的存在方式不能冲突"，
现在宠物没了，这个理由本身不再成立；**保留它的理由是另一条：不要一次性推翻已验收的视觉语言**。
若将来要改风格，那是一次独立的设计决策，不是"顺手对齐"。

软贴纸的三个特征让它和现有素材同源：

| 特征 | 软贴纸 | 玻璃/新拟态 | 纯扁平 |
|---|---|---|---|
| 边界 | **同色系深一档描边** | 1px 高光 + 模糊阴影 | 无边界或极淡 |
| 投影 | **2px 硬投影**（无模糊） | 大范围柔和阴影 | 无 |
| 圆角 | 中偏大（8~14px） | 大（16~24px） | 小（4~6px） |
| 成本 | **纯 Rectangle，零依赖** | 需模糊，GPU 开销 | 最低 |

### 1.3 三条铁律（违反即不合规范）

1. **描边不用黑色，用"同色系压暗两档"**。
   橙色按钮的描边是深橙（`#C4661F`），不是 `#000`。黑色描边会把界面压死，且与无描边的宠物冲突。
2. **投影不加模糊，只做位移色块**。
   `QtGraphicalEffects`（Qt 自带的模糊阴影模块）**未随安装包部署**，且每帧离屏渲染对常驻窗口不划算。
   硬投影（偏移 2px 的实心色块）零成本，且更贴纸。
3. **描边宽度随控件尺寸递减**，不搞一刀切：
   窗口 1.5 / 卡片 1 / 按钮 1.5 / 小图标按钮 1.2。

---

## 二 色彩系统

### 2.1 三层表面（surface）

| 令牌 | 值 | 用途 | 禁止用途 |
|---|---|---|---|
| `windowBg` | `#F5F3EF` | 窗口底（暖白，带一点纸感） | 不要用纯白，纯白没有"纸"感 |
| `cardBg` | `#FFFFFF` | 卡片底、气泡底 | — |
| `sunkenBg` | `#EFECE6` | 输入框底、禁用底（比窗底更深） | 不要用纯灰，会显脏 |

> **暖白是这套规范的底色基因。** 现在用的是 `#F2F3F5`（冷灰），和宠物的暖橙不搭——
> 冷灰底上的橙会显得脏。改成带黄相的暖白后，橙色才"甜"。

### 2.2 描边（border）——本次核心新增

| 令牌 | 值 | 用在哪 |
|---|---|---|
| `borderWindow` | `#D8D2C8` | 面板窗口外框（1.5px） |
| `borderCard` | `#E4DFD6` | 卡片（1px） |
| `borderField` | `#D6D0C6` | 输入框常态（1px） |
| `borderControl` | `#C9C2B6` | 次按钮、色块（1.5px） |
| `borderOnAccent` | `#C4661F` | 主按钮的描边（比 `accent` 深两档） |
| `borderFocus` | `#E8833A` | 聚焦态（同 accent） |

**规则**：任何"浮在别的东西上面的矩形"都必须有描边。
包括：窗口、卡片、按钮、气泡、弹出菜单、输入框、缩略图。
**例外**：纯装饰分隔线（用 `divider`，1px，无描边）。

### 2.3 强调色

| 令牌 | 值 | 说明 |
|---|---|---|
| `accent` | `#E8833A` | 品牌橙，主按钮、开关开态、选中态 |
| `accentHover` | `#F0924B` | 悬停（**变亮**，不是变暗） |
| `accentPressed` | `#D4722B` | 按下 |
| `accentSoft` | `#FBEBDF` | 淡橙底（选中行、提示底色） |
| `accentTextOn` | `#FFFFFF` | 橙底上的文字 |

### 2.4 语义色（**必须成对使用**）

| 语义 | 前景/文字 | 底色 | 描边 |
|---|---|---|---|
| 成功 | `#4B7C55` | `#EAF4EC` | `#C6DFCB` |
| 警告 | `#8A6427` | `#FBF1DE` | `#EBD9B4` |
| 危险 | `#A9443F` | `#FBEAE9` | `#EDC9C6` |
| 信息 | `#5A6472` | `#F2F0EC` | `#DFDAD2` |

**禁止**：只改文字色不改底色（在暖白底上 `#A9443F` 单用会显得像脏点）。

### 2.5 文字

| 令牌 | 值 | 层级 | 在 `#F5F3EF` 底上的对比度 |
|---|---|---|---|
| `textPrimary` | `#3A3630` | 正文、标题（**带暖调的深灰，不是纯黑**） | 10.83:1 ✅ |
| `textSecondary` | `#6E675E` | 辅助说明、空状态提示 | 5.03:1 ✅ |
| `textTertiary` | `#8C8579` | 占位符、极次要提示 | 3.30:1 ✅（大字级） |
| `textOnAccent` | `#FFFFFF` | 橙底上的字 | — |

**这三个值不是审美挑选，是按 WCAG AA 实测标定的**。初版 `#7A736A`（4.22:1）与
`#A8A199`（2.30:1）都低于门槛，其中 tertiary 几乎读不出来——这是"占位符像水印、
通道提示看不见"的直接原因，也是用户说"UI 看着怪"的一部分。

复算方法（改色前请自己跑一遍，别信文档里的数字）：

```
python -c "
def lin(c):
    c=c/255.0
    return c/12.92 if c<=0.03928 else ((c+0.055)/1.055)**2.4
def lum(h):
    h=h.lstrip('#'); return 0.2126*lin(int(h[0:2],16))+0.7152*lin(int(h[2:4],16))+0.0722*lin(int(h[4:6],16))
def cr(a,b):
    la,lb=lum(a),lum(b); hi,lo=max(la,lb),min(la,lb); return (hi+0.05)/(lo+0.05)
print(cr('#F5F3EF','#8C8579'))"
```

门槛：正文（13px）≥ **4.5:1**；大字（≥18px 或 ≥14px 加粗）及 place­holder ≥ **3.0:1**。

---

## 三 字阶（只有 5 级，禁止第六级）

| 令牌 | px | 字重 | 用途 |
|---|---|---|---|
| `fontPageTitle` | 19 | 600 | 窗口标题（"DeskMate设置"/"和DeskMate聊聊"） |
| `fontSection` | 14 | 600 | 卡片标题（"外观"/"AI 接口"） |
| `fontBody` | 13 | 400 | 正文、气泡、按钮文字 |
| `fontCaption` | 11 | 400 | 辅助说明、时间戳 |
| `fontMicro` | 10 | 400 | **仅**色块内的"橘/灰/粉"等极短标记 |

> **现有散落的 15 / 12 一律归并**：15→14（`fontSection`），12→11（`fontCaption`）。
> 归并理由：13 是正文，14 是标题，11 是辅助——12 和 13 差距太小，视觉上分不出来，
> 却让排版失去节奏。

**行高**：正文 `lineHeight: 1.45`，气泡内 `1.35`（气泡窄，行高太大会散）。

---

## 四 圆角（按层级，不按心情）

| 令牌 | px | 用在哪 |
|---|---|---|
| `radiusWindow` | 12 | 窗口外框（**见 §6 技术限制**） |
| `radiusCard` | 10 | 卡片、气泡、弹出菜单 |
| `radiusControl` | 8 | 按钮、输入框、缩略图 |
| `radiusPill` | 999 | 开关、圆形图标按钮 |

**规则**：嵌套时内层圆角 = 外层圆角 − 内边距。
卡片 10px、内边距 16px → 卡片内的控件用 8px（已是最近的档，不必再算）。
**禁止**：同一层级的两个控件圆角不同。

---

## 五 尺寸与间距

### 5.1 间距节奏（4 的倍数）

| 令牌 | px | 用途 |
|---|---|---|
| `spaceXs` | 4 | 图标与文字间隙、紧凑行间距 |
| `spaceSm` | 8 | 同组控件间距 |
| `spaceMd` | 12 | 卡片内元素间距 |
| `spaceLg` | 16 | 卡片内边距 |
| `spaceXl` | 20 | 卡片之间间距 |

> 现在的 `cardGap: 14` 不在 4 的倍数上，**改为 20**。理由：14 和 16 肉眼看不出差别，
> 但 20 能让卡片"分组"感明确——这正是用户说的"缺乏呼吸感"。

### 5.2 控件尺寸

| 令牌 | px | 说明 |
|---|---|---|
| `controlHeight` | 36 | 标准按钮、输入框 |
| `controlHeightSm` | 28 | 图标按钮、工具栏小按钮 |
| `iconBtn` | 26 | 圆形图标按钮（清空/最小化/关闭） |
| `switchW / switchH` | 42 / 24 | 开关 |

> **重要：Qt 的 `border.width` 是内描边**，2px 描边会吃掉内容区。
> 所以 `controlHeight: 36` 指**视觉总高**，内容区实际是 36 − 描边×2。
> 规范里所有尺寸都按**视觉总尺寸**标定，实现时用 `implicitHeight` 而非 `height` 累加。

---

## 六 窗口规范（用户点名的问题）

### 6.1 面板窗口（设置页、对话页）

| 属性 | 规范值 | 现状 |
|---|---|---|
| 外描边 | **1.5px `borderWindow`** | ❌ 0px（这就是"没有边界"） |
| 外圆角 | **12px `radiusWindow`** | ❌ 0px |
| 投影 | **3px 偏移硬投影，色 `#0000000E`** | ❌ 无 |
| 底色 | `windowBg` `#F5F3EF` | ⚠️ `#F2F3F5`（冷灰，改暖） |
| 标题区高度 | 52 | 现在约 40（无明确值） |
| 标题区下分割线 | 1px `divider` | ❌ 无 |

### 6.2 ⚠️ 窗口圆角的技术限制（**必须知道，否则会白做**）

现在 `ChatPanel` / `SettingsPanel` 的窗口 `color` 是不透明白色，**四角是方的**。
`Window` 本身不支持 `radius`。要做出 12px 圆角外框，**必须改成透明窗口 + 内部画圆角容器**：

```qml
// 现状（方角）
Window { color: "#FFFFFF" }

// 规范要求（圆角）——结构改造
Window {
    color: "transparent"
    flags: Qt.Window | Qt.FramelessWindowHint | Qt.WindowStaysOnTopHint
    Rectangle {                    // 新增：真正的窗口外壳
        anchors.fill: parent
        anchors.margins: 4         // 留出投影空间
        radius: theme.radiusWindow
        color: theme.windowBg
        border.width: 1.5
        border.color: theme.borderWindow
    }
}
```

**代价与风险**（必须由用户拍板，不擅自做）：
- 改透明窗口后，**四边 4px 的缩放手柄位置要跟着改**（现在贴窗口边缘，透明边距会导致点不到）
- **投影会被裁掉**：透明窗口外面就是桌面，投影画在窗口内会占内容空间；画在窗口外需要扩大窗口
- 现有 `*Resize*` 四条 MouseArea 的 `anchors` 全部要重算
- **E11/E14 断言的坐标会变**（它们用 `mapRectToScene` 算点击点，窗口 margin 变化会偏移）

> **结论**：描边可以先做（零风险，`border` 画在现有矩形上）；
> **圆角 + 投影属于结构改造，单独排一个任务，且必须先跑通 E11/E14。**

### 6.3 主窗（MainWindow.qml）

主窗是**标准应用窗口**，不是透明浮窗：有系统标题栏、正常背景色、内容区矩形边界。
不需要"加不加边框"的讨论——它本来就有边框。

**唯一需要留意的**：主窗内容区内部不要再套一层模拟窗口的圆角/投影框架。
那会让「窗口」和「卡片」两个层级看起来一样高，分组失去意义（见 §4 卡片规则）。

---

## 七 已删除的形态（原「宠物素材的边界」）

> **本节原内容整体失效。** 原文规定"宠物 sprite 是纯扁平色块、零描边，
> 不得加边框"，以及"对话页气泡头像要加 1.5px 描边进入 UI 规则"——
> 这些讨论的对象（`ui/assets/pet/**` 素材、宠物头像）随 T-288 一并删除。
>
> 保留本节标题是为了让读过旧版规范的人知道**这里不是漏了，是刻意没有**：
> 现在不存在任何宠物素材，也就不存在"素材与 UI 规则之间怎么衔接"的问题。

---

## 八 按钮规范（用户点名的"图片/发送/清空很丑"）

### 8.1 按钮层级（只有四种，禁止派生第五种）

| 类型 | 外观 | 用途 | 组件 |
|---|---|---|---|
| **主按钮** | 橙底 + 深橙描边 + 白字 | 一个区域内**只有一个**（发送、保存） | `PrimaryButton` |
| **次按钮** | 白底 + 描边 + 深灰字 | 并列的次要操作（图片、恢复默认） | `SecondaryButton` |
| **图标按钮** | 透明底 + 圆形悬停底 + 细线图标 | 工具栏、导航页头 | `IconButton`（T-288 前的名字是 `PetIconButton`，去 Pet 前缀） |
| **文字按钮** | 无底无框，仅文字变色 | 极轻量（"回到最新消息"） | `TextButton`（**新增**） |

**绝对禁止**：直接使用 Qt 原生 `Button`。
现有对话页 7 个原生 `Button` 必须全部替换（`objectName` 保留不变）。

#### 8.1.1 嵌在语义提示框里的操作（次按钮变体，不是第五种）

场景：`SettingsPanel` 的「检查连接」——它长在绿/黄色提示框**内部**，旁边是状态文字。

这里**不能直接放标准次按钮**：次按钮是「白底 + 描边」，套进带底色的提示框里会变成
**框套框**（截图上就是一块白方块压在绿底上，边界打架）。规则：

| 属性 | 标准次按钮 | 提示框内的次按钮 |
|---|---|---|
| 底 | `#FFFFFF` | **`#FFFFFF` 但不透明于提示框底色之上时改为提示框底色的提亮版** |
| 描边 | `1px borderControl` | **不要描边**（提示框自己已经有 1px 描边） |
| 圆角 | 8 | 8（不变） |
| 尺寸 | 36 高 | **28 高**（不与状态文字抢视觉重量） |

实现方式：`SecondaryButton` 的 `inlineInHint: true`（默认 `false`），
配合 `implicitHeight: theme.controlHeightSm` 使用。
**判断标准只有一条**：放进提示框后，还能不能一眼看出"提示框是一个整体"。
如果看起来像提示框里贴了一块白纸，就是错的。

> ### ⚠️ 派生的 Button 组件里**不能重新声明基类已有的属性名**
>
> 实测：给 `SecondaryButton` 加 `property bool flat` 会报
> `Cannot override FINAL property`（`QtQuick.Controls` 的 `Button` 把整套属性标了 FINAL），
> **`SecondaryButton` 整个组件不可用** → `SettingsPanel` 与 `ChatPanel` 同时加载失败
> → E11 / E14 / E18 连带 FAIL，而报错只在日志里，界面上只表现为"窗口没打开"。
>
> 所以这里的属性叫 `inlineInHint` 而不是直觉上的 `flat`。
> **教训**：给 Qt Quick Controls 派生组件加属性前，先确认基类没有同名属性；
> "取一个自然的英文名"和"这个基类允许我取"是两件事。

### 8.2 四种状态（每个按钮都必须有）

| 状态 | 主按钮 | 次按钮 | 图标按钮 |
|---|---|---|---|
| 默认 | 橙底 `accent`，描边 `borderOnAccent` | 白底，描边 `borderControl` | 透明，图标 `textSecondary` |
| 悬停 | 底 `accentHover` | 底 `#FBFAF7` | 圆底 `#0000000F`，图标 `textPrimary` |
| 按下 | 底 `accentPressed`，**且整体下移 1px** | 底 `#F2EFE9`，下移 1px | 圆底 `#0000001A`，图标 `textPrimary` |
| 禁用 | 底 `#E8E4DC`，字 `textTertiary`，**无描边**，**光标不变手型** | 同左 | 图标 `textTertiary`，无悬停底 |

**额外要求**：
- **聚焦环**：`activeFocus` 时外扩 2px 的 2px 淡橙描边（`#E8833A` 30% 透明）。键盘用户必须看得见。
- **过渡动画**：`Behavior on color { ColorAnimation { duration: 120 } }`，**不要给 `scale` 也加动画**（会让按钮显得"弹"）。
- **下移 1px** 比 `scale: 0.98` 更适合贴纸风格：贴纸被按下时就该是"压进桌面 1px"。
- **最小点击区 28×28**：图标按钮视觉 26px，但点击热区必须 ≥28px（`MouseArea` 可以比视觉大）。

### 8.3 对话页工具栏（清空/最小化/关闭）的具体改法

现在是三个原生 `Button`，文字分别是"清空"、"—"、"✕"——**这是全界面最丑的三处**。

| 按钮 | 规范 |
|---|---|
| `chatClear` | `IconButton` 26px，细线垃圾桶图标。**两段式确认逻辑保持不变**（点一次变红 + 变"确认清空"文字态） |
| `chatMinimize` | `IconButton` 26px，一条横线 |
| `chatClose` | `IconButton` 26px，十字。**悬停时底变 `#E5484D` 15%、图标变 `#E5484D`**（桌面应用通用约定） |

**图标怎么画**：用若干 **1.5px 细 `Rectangle` 拼装**（横线、45° 旋转的斜线、垃圾桶的两竖一底）。
**不要用 emoji**（"—" "✕" 是文字，跨字体渲染会歪），**不要新增 PNG**（要登记 qrc，且不同 DPI 会糊）。

> ### ⚠️ `QtQuick.Shapes` 在本项目**不可用**（本规范 v1.0 初稿写错了，T-250 实测纠正）
>
> 初稿写"`QtQuick.Shapes` 是 Qt 5.15 自带模块，无额外打包依赖"——**这个结论只查了 Qt 安装目录，
> 没查部署目录**。实际 `build-ninja/bin/QtQuick/` 下只有 `Controls.2` / `Layouts` /
> `Templates.2` / `Window.2` 四个模块，**没有 `Shapes`**（按实际 import 裁剪的）。
>
> 用 `import QtQuick.Shapes 1.15` 的组件会在**运行时**报
> `module "QtQuick.Shapes" is not installed`，导致该 QML 组件整个加载失败
> （对话页打不开、E14/E18 连带 FAIL）。
>
> **结论：图标一律用 `Rectangle` 拼。** 在 26px 尺寸下本来就只有横竖斜三笔，
> 视觉上与矢量细线无差别，且依赖为 0。
> **教训**：判断"某个 Qt 模块能不能用"，必须看 `build-ninja/bin/QtQuick/` 下的实际部署，
> 不是看 `F:\Qt\5.15.2\msvc2019_64\qml\` 下的源目录。**"文件存在"和"运行时加载得到"是两件事。**

### 8.4 对话页输入区（选图片 + 发送）

现在：`图片` 是原生 `Button`、`发送` 是原生 `Button`、`停止` 是原生 `Button`。

| 控件 | 规范 |
|---|---|
| `chatPickImage` | `SecondaryButton`，36px 高，左侧配 1.5px 细线回形针图标，图标与文字间距 6px。禁用态（免费通道不支持图片）必须**同时**降透明度 + 光标不变手型 + ToolTip 说明原因 |
| `chatSend` | 换成 `PrimaryButton`，并**显式 `Layout.preferredWidth: 64`**。注意 `PrimaryButton` 的默认 `implicitWidth` 是 `Math.max(88, 文字宽+32)`——88 在 380px 宽的对话窗里和输入框抢位，必须显式收窄 |
| `chatCancel` | `SecondaryButton`，与发送**同位置替换**（不要上下堆叠，会让输入区高度跳动） |

**输入框容器**：规范要求"一体化"——`TextArea` 外面套一个 `radiusControl` 的容器，
内含输入框 + 右侧按钮，**聚焦时整个容器描边变橙**，而不是只有 `TextArea` 自己的边框变。
现在 `ChatPanel.qml:570-574` 是裸 `TextArea` 自带边框，聚焦时只有它自己变色，和外框脱节。

---

## 九 其他控件

### 9.1 输入框（`FormField`）

| 状态 | 底 | 描边 |
|---|---|---|
| 默认 | `sunkenBg` `#EFECE6` | 1px `borderField` |
| 悬停 | 同上 | 1px `#C9C2B6`（略深） |
| 聚焦 | `cardBg` 白（**聚焦变白，是"被激活"的隐喻**） | 1.5px `accent` + 外扩 3px 的 `#E8833A` 18% 光晕 |
| 只读 | `#E8E4DC` | 1px `#DDD8CE`，文字用 `textSecondary` |
| 禁用 | `#E8E4DC` | 无描边，文字 `textTertiary` |

**复制粘贴规则（D-93 / R10 门禁强制）**：所有场景的输入框（`TextInput`/`TextArea`/`TextEdit`）
必须 `selectByMouse: true`，支持拖选复制与 Ctrl+V 粘贴。`TextInput` 默认 false，须显式写明；
新增输入框自动遵循（check-ui-spec R10 拦截缺失）。豁免须行内 `ui-spec-allow R10: ≥6字理由`。

**/命令富 chip 规则（D-95 / R11 门禁强制）**：/命令词是**原子对象**（`CommandChip.qml`），
不是普通文本。样式：`accentSoft` 底 + `accent` 字 + `radiusSmall` 圆角 + ✕ 整体删除；
缺必填参数时描边变 `warning`。光标不可进入 chip 内部；Backspace 在参数空时整体删 chip。
chip 外参数区是普通文本（R10 复制粘贴保持）+ `fieldPlaceholder` 占位提示。
菜单为结构化卡片（命令名 + 分类标签 + 一句话说明 + 真实示例，示例从 ToolSpec.examples 派生）。
禁止把命令用法当纯文本填输入框（check-ui-spec R11 拦截）。新命令=新 ToolSpec，chip/菜单自动派生。

### 9.2 开关（`ToggleSwitch`）

现有实现已经不错（140ms OutCubic 滑动）。需补：
- 关态轨道加 **1px 内描边 `#00000012`**（浅底上现在边界不清）
- 圆点加 **2px 硬投影**（贴纸感，不用模糊）
- 整行可点：文字也要能触发（现在 `leftPadding` 已留出滑块位，但点文字区域无效）

### 9.3 卡片

```
底色 cardBg / 圆角 10 / 描边 1px borderCard / 内边距 16 / 卡片间距 20
不用投影——卡片在窗口内是"平铺"，不是"浮起"
```

**投影只给两个地方**：① 窗口外框；② 浮层（右键菜单、"回到最新"按钮）。
**不要给每个卡片都加阴影**——那会显脏（这是上一轮交接书里已经写过的教训）。

> **T-292 校正**：本节原写「三个气泡文件」——`ProgressBubble`（任务进度环）
> 与 `OnboardingBubble`（首启引导）**已随宠物整体删除（T-288）**，全仓 0 引用。
> 现在只剩 `ReminderBubble.qml` 一个气泡，且它挂在主窗顶部
> （`MainWindow.qml:218`），不再是"贴宠物的小浮窗"。下表的令牌要求对它仍然有效。

#### 9.3.1 设置页左分类导航 + 行式设置 + 编辑子窗口（T-1013 / D-123，覆盖 D-99 栅格）

用户拍板方案 A（参照 WorkBuddy 设置页）：**左分类导航 + 右行式设置 + 编辑进子窗口**。
D-99 的「一功能一卡」响应式栅格已被覆盖——卡片粒度=功能导致开关也占整卡、密度低、
扩展=加卡。现改为分类→行两级，`check-ui-spec` R12 禁栅格回潮。处理逻辑不变
（开关即点即存/凭据零入库/改路径后台迁移/飞书 OAuth）。

| 属性 | 规范 |
|---|---|
| 左分类栏 | 宽 176（`settingsNav`）；页面宽 < 700 收 44px 图标栏（`iconRail`）；组标题（设置/功能/数据）可折叠，折叠态与当前分类落 settings.json（`settingsNavCollapsed`/`settingsNavCurrent`，重启保持） |
| 分类条目 | 行高 36、圆角 `radiusControlSpec`；选中 `accentSoft` 底 + `accent` 字；搜索未命中置灰（opacity 0.45） |
| 搜索 | 栏顶 `settingsSearch`（FormField）；纯 QML 过滤行标题/描述/分类名；命中高亮（`accentSoft`）+ 自动展开命中组；无命中右栏空态文案 |
| 右栏分区 | 同主题 `surfaceCard` 圆角容器，**内部是行不是卡**：`SettingsRow` 行高 ≥48、1px `borderCard` 分隔线、容器内边距 8 |
| 行三型 | 开关行（左标题+描述，右 ToggleSwitch，即点即存）；值行（左标题+描述，右值摘要+「编辑/更改」TextButton，密钥只显已配置/未配置）；列表行区（站点令牌每域一行+行内移除+头部添加） |
| 编辑子窗口 | `SettingsEditDialog`（页内模态 Popup，宽 480、高 ≤560）；草稿态**保存才落盘**、取消/Esc 丢弃；飞书 OAuth「连接」子窗口内即发起（外部浏览器不可草稿化）；测试连接/必填校验在子窗口内 |
| 破坏性操作 | 移除令牌/断开飞书走共享 `ConfirmDialog` 二次确认（不得手搓 Popup） |
| 右栏滚动 | 走共享 `ScrollArea`（objectName `settingsScroll` 保留，R9/verify_scroll_unify 契约） |
| 扩展方式 | 每分类一个 `ui/qml/settings/Section*.qml` 声明式行模型；新增项只改所属 section、新增分类加导航数组一行，不碰框架 |
| 字段行（子窗口内） | 左标签 84px + 右 `FormField` 占剩余宽；按钮按文字常规宽，不拉满 |

#### 9.3.2 确认弹窗（`ConfirmDialog`，T-982 / D-99）

破坏性操作前的二次确认统一走共享组件 `ui/qml/ConfirmDialog.qml`（Popup 派生），
**不得再手搓一份内联 Popup**。调用方只传标题/正文/按钮文案，并用 `open()/close()`
驱动（不要把 `visible` 绑到外部状态：Esc 内部关闭会打断绑定）。

| 属性 | 规范 |
|---|---|
| 宽度 | 360（`width`）；高度 = 内容 `implicitHeight` + 上下内边距（禁止 `背景高 + 内容 padding` 双重累加，底部不再多空一块） |
| 内边距 / 间距 | `padding: spaceXl`；正文与按钮行间距 `spaceMd`（按钮行上方 `topMargin: spaceXs`） |
| 标题 | `fontSectionSpec` + `Font.Medium` + `inkPrimary`，`wrapMode: Text.Wrap` |
| 正文 | `fontBodySpec` + `inkSecondary` + `lineHeight: lineHeightBody` |
| 按钮行 | 右对齐：`SecondaryButton`（取消，宽 88）+ `PrimaryButton`（确认，宽 88），间距 `spaceSm` |
| 确认按钮配色 | **始终品牌橙**（`PrimaryButton` 默认色）；`danger: true` 只是语义标记，不另造红色按钮（D-99 用户拍板） |
| 关闭语义 | `closePolicy: Popup.CloseOnEscape`；Esc / 外部关闭一律按「取消」处理（`onClosed` 统一回写标志） |
| objectName | 根 `xxxConfirm`，子按钮自动派生化名 `xxxConfirmCancel` / `xxxConfirmOk`（如 `todoDeleteConfirm` / `chatClearConfirm`） |

### 9.4 气泡（现仅 ReminderBubble）

`ReminderBubble.qml` 原先硬编码 `#FFFFFF` / `#E5E8EB` / `#F0C96B` 等，**必须全部改令牌**（已改完）。

| 属性 | 规范 |
|---|---|
| 底色 | `cardBg` |
| 描边 | 1.5px `borderCard`（**比现在 1px 粗，因为气泡小、需要更明确边界**） |
| 圆角 | 10 `radiusCard` |
| 投影 | 2px 硬投影 `#0000000F` |
| 尾巴 | 沿用现有"旋转 45° 小方块"（成本 0），但要**同时改描边色和宽度**，否则尾巴和主体的边线会错位 |
| 语义气泡 | 提醒气泡用 `hintWarnBg` + `hintWarnBorder`，不要自造 `#FFF8E6` |

### 9.5 滚动条与滚动行为（D-90 统一）

**唯一入口是共享组件 `ScrollArea.qml` + `AppScrollBar.qml`**——所有可滚动页面必须用它，
不得各写一套（R9 门禁强制：pages/ 下禁裸 ListView/Flickable/ScrollView/WheelHandler）。

滚动条样式（AppScrollBar 统一实现）：
- 宽 6px（`theme.scrollBarWidth`），圆角 `width / 2`，色 `theme.scrollThumb`（`#00000024`），
  悬停/拖动加深到 `theme.scrollThumbHover`（`#0000003D`）
- 悬浮在内容上（不占布局宽度），按需显隐（`ScrollBar.AsNeeded`），淡入淡出
- 用 `ScrollBar { contentItem: Rectangle {...} }` 覆盖，无新增依赖

滚动行为（ScrollArea 统一实现）：
- 容器 = Flickable + Column（**立即创建全部子项**，contentHeight 一次到位，
  根治 ListView 懒创建导致的高度漂移——置底算式 `contentHeight - height` 恒对）
- 边界 `StopAtBounds`，到边即停不回弹（四页一致手感）
- 滚轮交给 Flickable 原生处理（像素级平滑/惯性）；**禁止 WheelHandler/定时器抢 contentY**
  （那是"发消息卡死/弹来弹去"的根源，D-88：取消竞争不调和竞争）
- 内容增高保持视口：内容异步长高时按 delta 补偿 contentY，用户看到的绝对位置不漂移；
  `stickToBottom: true`（聊天）时贴底跟随，读历史时不打扰
- 置底/置顶用 `scrollToBottom()` / `scrollToTop()`（高度稳定，恒对）

---

## 十 必须遵守的通用规则（可脚本检查）

### 10.0 可用的 QML 模块（改 UI 前必核对，否则组件整个加载失败）

判断标准是 **`build-ninja/bin/QtQuick/` 下实际部署了什么**，不是 Qt 安装目录里有什么。

| 模块 | 可用 | 备注 |
|---|---|---|
| `QtQuick` / `QtQuick.Window` / `QtQuick.Layouts` | ✅ | 基础 |
| `QtQuick.Controls`（**仅 Basic 样式**） | ✅ | 部署时删了 Imagine/Material/Universal/Fusion |
| `QtQuick.Templates` | ✅ | Controls 的基类 |
| **`QtQuick.Shapes`** | ❌ | **未部署**。写 `import QtQuick.Shapes 1.15` 运行时报 `module not installed`，组件整个加载失败 |
| `QtGraphicalEffects` | ❌ | 未部署（安装包瘦身白名单）→ 模糊阴影不可用 |
| `QtQuick.Dialogs` | ❌ | 会拉进 Qt5Widgets（+5.5MB），项目已弃用 |
| `Qt.labs.platform` | ❌ | 开发目录没有，整个 ChatPanel 会加载失败 |
| `QtQuick3D` | ❌ | T-215 图片化后已删 |

**这条规则是血的教训**：T-250 初稿我写"Shapes 可用"，依据只是 `F:\Qt\5.15.2\msvc2019_64\qml\` 下有这个目录。实际部署目录没有，导致对话页加载失败、E14/E18 FAIL。**"文件存在"和"运行时加载得到"是两件事**——与 §0 那个"没查到 ≠ 不存在"同源。

### 10.1 硬规则

| # | 规则 | 检查方法 |
|---|---|---|
| R1 | QML 内**不得出现色值字面量**（`#RRGGBB` / `#AARRGGBB`），除 `ThemeTokens.qml` 本身 | `check-ui-spec.py`（门禁） |
| R2 | QML 内**不得出现硬编码 `font.pixelSize` 数值** | 同上 |
| R3 | **不得使用 Qt 原生 `Button`**（必须用 `Pet*Button`） | 同上 |
| R4 | 每个接管交互的 `MouseArea` 必须有 `cursorShape` | 同上 |
| R5 | 每个按钮必须有 4 种状态 + 聚焦环 | **半自动**：脚本只判结构存在与否，"看起来对不对"必须看截图 |
| R6 | 圆角只用 §4 的令牌；圆形元素用 `width / 2` 这类**推导式** | `check-ui-spec.py`（门禁） |
| R7 | 字号只用 §3 的 5 级 | 同上（校验令牌名是否在字阶表内） |
| R8 | **QML 不得做网络/文件 IO**（`XMLHttpRequest` / `LocalStorage` / `WebSocket`） | 同上（铁律 4 的可判定子集） |

### 10.1.1 门禁已落地（T-256，2026-12-13）

用户原话：**"以后这种门禁不需要我来说，对于我说的规则，你自动做了就行"**。

`tools/dev/check-ui-spec.py` 已写好并接入三处，**不再需要人工记忆**：

| 接入点 | 覆盖场景 |
|---|---|
| `tools/dev/hooks/pre-commit` [2b] | 每次 `git commit` |
| `tools/dev/sync-github.ps1` [2b] | 每次推 GitHub（D-20 教训：两条路径都要接） |
| `tools/dev/selftest.ps1` | 每次自测（很便宜，`-Quick` 也跑） |
| `check-gate.py staged-docs` | 校验**暂存区版本**而非工作区（防"改对了没 add"） |

**为什么这次把"合法例外"全部消灭了**（R1 原来记了两个例外条款：`ToggleSwitch` 的
`#00000012`、`PetView` 的 4 处兜底色）。上一版把它们写成"别把这两处当违规改掉"。
本轮改成**收进令牌**（`knobBorder` / `petFallbackBody` 等 4 个），理由：

> **例外清单会腐化**。今天 4 处、有明确理由；三个月后 15 处，而且没人记得
> 第 5 处是什么时候加的。判据一旦开始有例外，"这条是规范要求的还是有人图方便"
> 就无法从代码判断了。**全部收进令牌后 R1 可以零例外硬判**——代价只有 5 个令牌，
> 收益是这条规则从此不需要人来解释。

同理 R6 的 8 处圆形元素（滚动条 `radius: 3`、关闭按钮 `radius: 8` 等）全部改写为 `radius: width / 2`。
**判据是"能不能推导"，不是"是不是数字"**：`3` 只能靠猜，`width / 2`
明确表达"这是个圆"，改尺寸时也不会错。

### 10.1.2 需要豁免时怎么写（唯一的例外通道）

不给脚本加白名单，改为**在代码里就地标注**，因此豁免可见、可 grep、可审计：

```qml
// ui-spec-allow R1: 这一处必须直接给色值，因为 <具体原因>
property color probeColor: "#123456"
```

- 标注必须在**同一行行尾**或**紧邻上一行**（不允许跨区块豁免——
  那等于整段免检，与关闭规则没有区别）；
- 必须写明规则编号（`R1`~`R8`）与理由；
- 门禁日志里出现豁免标注时不会静默——它只在代码里留痕，
  评审时 `grep -rn "ui-spec-allow" ui/qml/` 即可看到全部豁免。

### 10.3 派生 Qt Quick Controls 组件的三条硬限制（T-250 实测）

这三条都是"代码看着完全正常、报错只在运行日志里、界面上只表现为窗口打不开"的类型，
而且会让**不相关的断言连带 FAIL**（E11/E14/E18 一起红，看着像三个 bug）。

| 限制 | 症状 | 正确做法 |
|---|---|---|
| **基类属性是 `FINAL`，不能重新声明** | `Cannot override FINAL property` → 组件不可用 → 引用它的面板全部加载失败 | 自定义属性必须换名。实测给 `SecondaryButton` 加 `property bool flat` 直接炸，改名 `inlineInHint` 才好 |
| **`Button`/`AbstractButton`/`Control` 都没有 `cursorShape`** | `Cannot assign to non-existent property "cursorShape"` → 整个面板加载失败 | 在 `background` 里放 `MouseArea { acceptedButtons: Qt.NoButton; cursorShape: ... }`，只接管光标不抢点击 |
| **`objectName` ≠ QML `id`** | `xxx is not defined` → `ReferenceError`，但**面板照样打开**，只是那处逻辑静默失效（如清空按钮的确认态、滚动条颜色） | 要用名字引用就先给 `id`。只写 `objectName` 是给 C++ `findChild` 用的 |

> **判断依据**：改完 QML 后**必须跑一次自测**，不能只看"构建成功"。
> QML 是运行时加载，构建通过不代表语法/属性名对。
> 而且要看日志里有没有 `load failed` / `ReferenceError`——它们不会让退出码变红。

### 10.4 布局类缺陷只能靠真机截图发现

自测断言能证明"控件存在、几何关系成立"，**证明不了"看起来对"**。
T-250 这一轮靠截图抓到三个自测全绿却真实存在的缺陷：

| 缺陷 | 自测为何抓不到 | 根因 |
|---|---|---|
| 底部一条 2px 橙色横线 | E14 只断言"气泡高度 ≤ 行高且不重叠"，被裁到最后 2px 的气泡完全满足 | `contentHeight = 消息列高 + 12` 把这 12px 算进内容，`followToEnd()` 顶到底时它吃掉可视区最后 12px，把最后一条气泡裁了 |
| 空状态提示从未显示 | 没有任何断言检查它 | 判据写成 `messageColumn.children.length === 0`，而 Column 里还有 Repeater 和流式气泡占位，`children.length` 恒 ≥ 1 |
| 尾巴像浮着的小菱形 | 无 | 旋转方块只"放在气泡下方"，得到完整描边菱形 |

**结论**：视觉改造的完成标准必须包含"截图看一眼"。
截图脚本与裁剪工具：`tools/test/capture_shell.py`（主窗四页，T-286 起）、
`tools/test/capture_reminder.py`（提醒横幅，T-288 起）、
`tools/test/crop_png.py`（局部放大，无 PIL 依赖）。

> T-288：`capture_ui.py` / `capture_hint.py` / `capture_manual.py` 已删除。
> 它们按窗口标题（"和DeskMate聊聊"/"DeskMate设置"）找窗口，而那些独立窗口
> 随宠物形态一起消失，主窗标题现在是 `DeskMate` —— 脚本会**一直等下去**，
> 不报错也不退出。留着比删掉危险：将来有人跑会以为产品坏了。

> **截图不入库（T-1010 用户拍板删除）。** 界面真图由 `tools/test/capture_shell.py` /
> `capture_reminder.py` 按需现截，用完即弃，不再把 png 放进仓库——截图会随界面演进
> 腐化，入库反而暗示"现在长这样"。需要核对界面时现跑脚本截取，不以仓库旧图为依据。

### 10.2 软规则（需人工判断）

- 同一屏内**主按钮不超过 1 个**
- 卡片内元素间距必须一致（不要 8 和 12 混用）
- 所有状态切换必须有 120~180ms 过渡，无生硬跳变
- 图标风格统一：**全部 1.5px 细线，线性，不用填充图标**

---

## 十一 执行方式与优先级

用户 2026-12-13 先说"先做一页样板，验收后再铺开"，随后改口：**"A 贴纸风 挺好的，你就先做吧，圆角也一起做，都做了"**
→ 即**取消样板验收环节，一次做到位**（本表状态已按实况更新）。

| 阶段 | 内容 | 风险 | 状态 |
|---|---|---|---|
| **P0 样板** | 对话页（`ChatPanel.qml`）按本规范全量改造 | 中 | ✅ **已完成**（含圆角） |
| P1 | 新增 `IconButton`（当时名 `PetIconButton`）/ `TextButton` + 扩充 `ThemeTokens` | 低 | ✅ **已完成** |
| P2 | 设置页（`SettingsPanel.qml`）对齐规范 | 中 | ✅ **已完成**（含圆角外壳） |
| P3 | 三个气泡 + 右键菜单去硬编码 | 低 | ✅ **气泡已完成**；右键菜单未动（见下） |
| P4 | 窗口描边（零风险） | 低 | ✅ **已完成** |
| **P5** | **窗口圆角 + 投影** | **高** | ✅ **已完成**（用户明确要求一起做） |
| **P6** | `check-ui-spec.py` 门禁脚本 | 低 | ✅ **已完成**（T-256，R1~R8 全自动，接入 4 个执行点） |

### R1/R3/R4/R6 收敛结果（2026-12-13 实测，T-256 后零例外）

| 规则 | 改造前 | 现在 | 说明 |
|---|---|---|---|
| R1 色值字面量 | 27 处 | **0 处** | 含原记为"合法例外"的 5 处（`ToggleSwitch` 1 + `PetView` 4）也已收进令牌 |
| R2/R7 字号 | 5 种散落 | **0 处** | 15→14、12→13、10→11 全部归并，令牌白名单校验 |
| R3 原生 `Button` | 7 处 | **0 处** | 只剩两个封装层的 `Button` 基类（正确用法） |
| R4 光标 | 1 处缺（宠物拖动区） | **0 处** | 改用 `SizeAllCursor`——手型表示"可点击跳转"，拖动该用四向箭头 |
| R6 圆角魔数 | 8 处 | **0 处** | 圆形元素全改 `width / 2`，非圆形用令牌 |

**收敛方式**：脚本首跑就会把这几处点出来，逐条改成令牌/推导式，然后脚本转绿。
**没有"先写例外让它变绿"**——那会让门禁从第一天起就带着洞。

### 验收 P0 样板的判定标准（全部达成）

> ⚠ T-292 校正：以下 6 条是 **2026-12-13 对宠物形态对话页**的一次性验收记录，
> 原样保留作为历史。其中第 1/4 条的对象 `ChatPanel.qml` 已无实例化点，
> 第 5 条的编号已随断言集重写失效，第 6 条的截图已归档。
> **当前有效的等价验收**见本节末「现状对应」。

1. 对话页**没有任何 Qt 原生 `Button`** ✅
2. 所有按钮 4 种状态肉眼可辨 ✅（`capture_shell.py` 现截核对）
3. 窗口有 1px 可见描边 + 12px 圆角 ✅
4. `grep 'color: *"#' ChatPanel.qml` 为空 ✅
5. **E1~E24 自测全 PASS**（`objectName` 一个不丢）✅ ← ~~编号已失效~~
6. 截图里**能看到目标界面** ✅（`T-250-chat-empty/with-messages/settings-panel.png` ← 已归档）

**现状对应（T-292，判断当前界面是否满足本规范看这几条）**：

| 原条目 | 现在怎么验 | 结果 |
|---|---|---|
| 1 无原生 `Button` | `python tools/dev/check-ui-spec.py` 的 R3（18 个 QML，含 `pages/` 四页） | ✅ 0 处 |
| 2 按钮四态可辨 | `capture_shell.py` 现截四页真图核对 | ✅ 可见 |
| 3 描边 + 圆角 | 同上，主窗 1px 描边在图上可辨；**圆角仍不适用**——主窗保留系统标题栏，四角由 Windows 画 | ⚠ 圆角不适用 |
| 4 无硬编码色值 | `check-ui-spec.py` 的 R1（含 `pages/` 四页） | ✅ 0 处 |
| 5 断言全 PASS | `.\tools\dev\selftest.ps1`，当前 **E1~E24** | ✅ 24 PASS / 0 FAIL |
| 6 截图能看到界面 | `capture_shell.py`/`capture_reminder.py` 现截（截图不入库，T-1010） | ✅ |

---

## 十二 与既有文档的关系（避免重复与冲突）

| 文档 | 关系 |
|---|---|
| `ui/qml/ThemeTokens.qml` | 本规范的**执行副本**。冲突以本规范为准 |
| `docs/handoff/T-218/交接书-设置页对话页UI精修.md` | **被本规范取代**。该交接书仍在等外部 AI，其视觉要求（见 §3.1~3.6）已并入本文。**保留原因**：里面的 objectName 清单、踩坑清单仍有效，不要删 |
| `docs/DIRECTIVES.md` D-44 | 本规范的决策记录（为什么选软贴纸、技术限制取舍） |
| `docs/dev/TASKS.md` T-250 | 本规范的落地任务 |