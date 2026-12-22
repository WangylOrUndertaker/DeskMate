# 图标系统

> 图标字体 `DeskMate Icons`，25 个字形，`U+E900`–`U+E918`。
> **唯一渲染入口是 [`ui/qml/IconGlyph.qml`](../../ui/qml/IconGlyph.qml)**——不要在别处直接写码点。

---

## 一、为什么是图标字体（这个决定别再推翻）

改图标时一定会有人问「为什么不用 SVG / PNG」。三条路都试过或评估过，只有字体这条路在本项目成立：

| 方案 | 为什么不行 |
|---|---|
| **QtQuick.Shapes** | 部署目录 `build-ninja/bin/QtQuick/` 下只有 `Controls.2` / `Layouts` / `Templates.2` / `Window.2` 四个模块，**没有 Shapes**。自测直接报 `module QtQuick.Shapes is not installed`。只看 Qt 安装目录里存在就以为能用——「文件存在」和「运行时加载得到」是两件事（D-44） |
| **SVG** | 打包时主动裁掉了 `Qt5Svg*.dll` 与 `qsvg.dll`（[`build-installer.ps1:65-67`](../../tools/dev/build-installer.ps1)）。运行时渲染不出来，界面上会是空白 |
| **PNG** | 需要 `ColorOverlay`（`ShaderEffect`）才能染色，深色主题下会发灰；且每个尺寸要单独出图，高 DPI 屏还得配 @2x/@3x |

字体是**矢量 + `color` 直接生效 + 零新依赖 + 单文件**。四件事同时成立的只有它。

> 顺带说明：`IconButton.qml` 当年用 11 个 `Rectangle` 拼线画垃圾桶/关闭/加号，就是被上面三条逼的。这套手绘代码已随 T-917 删除。

---

## 二、码点表

字形顺序与字体文件里的 `cmap` 严格一致，**不要插队改顺序**——插一个就要重排后面全部码点，而码点数已被历史文档引用。

| 码点 | 名字 | 中文名 | 视觉框 | 当前落点 |
|---|---|---|---|---|
| `U+E900` | `nav-chat` | 对话 | 17 | `MainWindow.qml` 导航第 1 项 |
| `U+E901` | `nav-todo` | 待办 | 17 | 导航第 2 项 |
| `U+E902` | `nav-features` | 功能 | 17 | 导航第 3 项 |
| `U+E903` | `nav-settings` | 设置 | 17 | 导航第 4 项 |
| `U+E904` | `nav-quit` | 退出 | 16 | **无落点**（退出键 T-923 已删，见 §四） |
| `U+E905` | `win-minimize` | 最小化 | 16 | **无活调用点**（原 ChatPanel 用，已删；主窗走原生标题栏） |
| `U+E906` | `win-close` | 关闭 | 16 | `ChatPage.qml` 待发图片撤销按钮（T-941） |
| `U+E907` | `action-clear` | 清空对话 | 16 | `ChatPage.qml` 消息右键菜单「清空列表」（T-967） |
| `U+E908` | `action-plus` | 新增 | 16 | **无活调用点**（IconButton 组件零实例化；待办新增走输入框回车，T-950 审计） |
| `U+E909` | `action-delete` | 删除单条 | 14 | `TodoPage.qml` 待办条右侧 |
| `U+E90A` | `action-send` | 发送 | 14 | `ChatPage.qml` 提交按钮 |
| `U+E90B` | `action-jump-bottom` | 回到最新消息 | 16 | `ChatPage.qml` 消息右键菜单「置底」（T-970 从页面浮层搬入） |
| `U+E90C` | `hint-info` | 说明提示 | 14 | `HintIcon.qml`（设置页 9 处） |
| `U+E90D` | `cat-reminder` | 时间提醒 | 11 | `FeaturesPage.qml`「待办提醒」分类页签（`catIconName` 字面量） |
| `U+E90E` | `cat-web` | 网页读取 | 11 | FeaturesPage 分类图标（D-101 联网直读落地，web 分类启用） |
| `U+E90F` | `cat-feishu` | 飞书办公 | 11 | `FeaturesPage.qml`「飞书办公」分类页签（`catIconName` 字面量） |
| `U+E910` | `cat-ai` | 对话 AI | 11 | **无落点**（D-100 起「对话 AI」分类取消，功能页不展示） |
| `U+E911` | `brand-mark` | 品牌标记 | 17 | `MainWindow.qml` 左上角方形 logo |
| `U+E912` | `search` | 搜索 | 14 | `ChatPage.qml` 更多菜单「搜索」项图标（T-916 页内搜索入口） |
| `U+E913` | `calendar` | 日历 | — | `FeaturesPage.qml`「任务进度」分类页签（`catIconName` 字面量，D-100） |
| `U+E914` | `doc` | 文档 | 14 | `FeaturesPage.qml`「本地文件」分类页签（`catIconName` 字面量，D-100） |
| `U+E915` | `image` | 图片附件 | — | **预留**（对话发图） |
| `U+E916` | `retry` | 重试 | — | **预留**（请求失败重发） |
| `U+E917` | `help` | 帮助 | — | **预留**（关于/帮助入口） |
| `U+E918` | `more` | 更多（三点） | 14 | `ChatPage.qml` 信息行右上角「更多」按钮（T-916 更多菜单入口） |

「视觉框」是该图标在界面上实际占的像素尺寸，不是画布尺寸——一律按 24×24 设计，渲染时缩放。

---

## 三、怎么用

```qml
IconGlyph {
    name: "nav-chat"          // 必须是上表里的名字
    size: 17                   // 视觉框尺寸，改这一个数就整体缩放
    color: theme.accent        // 染色，与 Text 的 color 语义完全一样
}
```

约束与注意：

- **`IconGlyph` 是 `Item`，不是图片**。它的 `implicitWidth/Height` = `size`，可以直接放进 `Row` / `RowLayout`。
- **放进 `RowLayout` 时**要显式给 `Layout.preferredWidth`/`Height`（`Item` 没有 intrinsic size 提示），或用 `Row` 这类按 `implicitWidth` 排布的容器。
- **名字写错不会静默空白**：`console.warn("[IconGlyph] 未知图标名：", name, ...)`。跑 `--selftest --log <file>` 时日志里能看到。
- **字体没加载完不渲染**（`visible: root.ready`），避免首帧出现豆腐块。`FontLoader` 是异步的，正常几十毫秒。
- 渲染用 `Text.NativeRendering`：图标是小字号单色字形，原生渲染更锐；`QtRendering` 在 11px 下发虚。
- **新增 QML 组件必须同时注册 `ui/qml/qmldir`**（T-917 真踩过）：通过 `qmldir` 作为模块加载的组件（如旧 `FeatureManual.qml` 引用 `IconGlyph`，该文件已删 T-935）**只在 qmldir 里找类型**，本地目录里放着也解析不到。漏注册的表现是**静默失败的空白占位类型**——不报错、不警告、就是不显示。`qmldir` 与 `qml.qrc`、`PET_QML` 三处都要齐。

`IconButton` 对外仍收**语义名**（`clear` / `minimize` / `close` / `plus`），内部映射到码点名（见 `glyphName`）。这样调用点写的是业务语义（「清空对话」），改图形时只动 `IconButton` 一处。

---

## 四、待处理（唯一的遗留问题）

### 1. 无落点字形（T-935 删死 QML 后更新）

`nav-quit`（退出键 T-954 已删）、`win-minimize`（原 ChatPanel 的 IconButton，死文件已删，主窗走原生标题栏）、`cat-ai`（D-100 分类重构后无落点）当前没有活调用点；`cat-web` 已由 D-101 接上（web 分类）。`win-close` 已有活调用点（ChatPage 待发图片撤销按钮，T-941，见表内）。**`action-jump-bottom`、`action-clear` 已由 T-967/T-970 接上**：`action-jump-bottom` 是 ChatPage 消息右键菜单的「置底」（T-970 由页面浮层搬入，见 D-88），`action-clear` 是同一菜单的「清空对话」。

**`doc` 已接上**：D-100 起 `FeaturesPage.qml` 的「本地文件」分类页签用它（`catIconName` 字面量映射）。`calendar` 同批接上（「任务进度」分类页签）。

> ⚠ **这个坑我踩过一次**：一开始把分类图标加在旧 `FeatureManual.qml`（无实例化点，已删 T-935），改完截图**毫无变化**，排查半天以为是 qmldir 或 Row 布局问题。真正原因是**改错了文件**——当前功能页是 `pages/FeaturesPage.qml`。
> **教训：改任何 QML 之前先 grep 确认它有实例化点**（`grep "组件名 {"` 看有没有调用方）。无实例化点的文件，改了等于没改，而且连"没生效"都看不出来。
> 三个无实例化点的旧窗口（ChatPanel/SettingsPanel/FeatureManual）已删除（T-935/D-78）；FeishuSetupCard 是活文件（设置页 Loader 触达），保留。

这个图标本身是有效的（`U+E90B`，码点已注册、字体里也有字形），**只是对应的能力还没迁到主窗的 `ChatPage.qml`**。

- **不是图标问题**，是「ChatPanel 整体待迁移/待删除」的遗留（T-286 收尾）。
- **已由 T-967 接上**：ChatPage 右下角「回到最新消息」浮层按钮用的就是它。下面这条待办已闭环。
- 早期做法备忘：迁移 ChatPage 补上「回到最新消息」时，直接用 `IconGlyph { name: "action-jump-bottom" }` 即可，无需改字体。
- 已登记在 `docs/dev/TASKS.md`。

### 2. 预留图标暂无落点

`image` / `retry` / `help` 是为需求池里**已明确要做、但代码还没有**的入口预留的。

「预留」的意义是**风格锚点**，不是提前把活干完：同一套图标分两次画，第二次一定和第一次不像（不是能力问题，是两次的提示词和参考图不一样）。这 3 个覆盖图片/重试/帮助三类最常见语义（`calendar`/`doc` 已由功能页分类页签接上、`search` 已由对话页「更多」入口接上），剩下的等真要做时按同风格补。

**不影响任何功能**，用到时直接写名字。

---

## 四点五、应用图标四处统一（桌面 / 任务栏 / 标题栏 / 托盘）

界面内的字形走字体；**应用级图标**（用户看到的"这个程序长什么样"）走 ico，四处必须一致：

| 位置 | 由谁决定 | 落到哪 |
|---|---|---|
| 桌面 / 资源管理器里的 exe 文件 | `ui/assets/app.rc` 的 `IDI_APPICON ICON "deskmate.ico"` | 编进 PE 资源 |
| 任务栏按钮 + 标题栏左上角 | `QWindow::setIcon()`（`AppShell::attachWindow`） | `WM_SETICON` 的 ICON_BIG |
| Alt+Tab 列表 | 同上（同一次调用的 ICON_SMALL 槽位） | `WM_SETICON` 的 ICON_SMALL |
| 系统托盘 | `Shell_NotifyIconW` 的 `hIcon`（`AppShell::setupTray`） | `LoadImageW` 取 exe 内嵌 |

**三处都指向同一个 `ui/assets/deskmate.ico`（10 档：16/20/24/32/40/48/64/96/128/256）。换图标只改这一个文件。**

### 两个曾经的缺陷（都已修，记下机制免得再犯）

**① 任务栏看不到程序。** 症状是"切走就找不回来，只能从托盘再点一次"。根因不是没设图标，而是窗口类型是 `Qt::Tool`——Windows 给它打 `WS_EX_TOOLWINDOW`，**这类窗口不进任务栏**。宠物形态用 `Tool` 是对的（贴桌面小窗），换成常驻主窗后必须改。

修法本身有个坑：`attachWindow` 在 `engine.load()` **之后**调用，此时原生窗口已创建。Qt 对 `setFlag()` 的处理是「销毁旧原生窗口 → 重建」，实测结果进程里出现了**两个** DeskMate 窗口：

```
hwnd=A  exstyle=0x0   可见=0   ← 重建后的，但没显示
hwnd=B  exstyle=0x80  可见=1   ← 残留的旧窗口，带 TOOLWINDOW
```

界面看着一切正常，任务栏什么都没有。**结论：窗口显示之后不要再改 flags，要在 QML 的 `flags` 属性里声明。**

**② 窗口图标是系统默认图。** 从来没调用过 `QWindow::setIcon()`——exe 在资源管理器里图标是对的，任务栏却是白方块，很容易以为没问题。E4 当年只查"exe 里有没有图标资源"，**不查窗口有没有用它**，所以一直是绿的。现补 E21~E23 三条断言覆盖这个盲区。

### ⚠ 换图标之后必须重编 rc —— 有三个坑，一个比一个隐蔽

这一轮用户连报三次"图标还是旧的"，前两次我都在查代码，其实代码一直是对的。三个坑串在一起：

**坑一：CMake 不知道 `.rc` 引用了图标。** `app.rc` 里写的是 `IDI_APPICON ICON "deskmate.ico"`，但 CMake **不解析 .rc 内容**，`target_sources(... app.rc)` 生成的规则输入只有 `app.rc` 一个。换图标后 rc.exe 不重跑，旧的 `.res` 被直接链进 exe。修法：

```cmake
set_source_files_properties(ui/assets/app.rc PROPERTIES
    OBJECT_DEPENDS "${CMAKE_CURRENT_SOURCE_DIR}/ui/assets/deskmate.ico")
```

改完要**删掉旧的 `app.rc.res` 再构建**，否则新规则不生效（CMake 重新配置不会顺手删掉已存在的目标文件）。判据：`grep app.rc.res build-ninja/build.ninja` 应能看到 `| …deskmate.ico`。

**坑二：`build.ps1` 的新鲜度自检不含 `.ico`。** 它原本只扫 `.cpp/.h/.qml/.js/.qrc/.rc`，于是"产物 22:11 晚于 .rc 19:57"判为新鲜，而 `.ico` 是 21:39——**图标比产物新，检查却说没问题**。已加入 `.ico`、`.ttf`。

**坑三（最容易误判）：Windows 图标缓存。** exe 里图标确实换了、`LoadImageW` 取出来也对，但资源管理器显示的还是旧的。这不是产品缺陷，是 Explorer 的 `iconcache_*.db` 缓存。修法：

```powershell
Get-ChildItem "$env:LOCALAPPDATA\Microsoft\Windows\Explorer" -Filter "iconcache*.db" | Remove-Item -Force
Stop-Process -Name explorer -Force; Start-Sleep 2; Start-Process explorer.exe
```

**教训**：断言只能证明"资源在"，证明不了"图案对不对"。要确认图案，只能把 exe 里的 HICON 取出来存成 PNG 肉眼比对——`LoadImageW` + `DrawIconEx` + DIB 保存，别写半截 PE 解析（这一轮手工解析资源目录反复出错，反而制造了假阴性）。

### 验证命令

```powershell
python tools\test\verify_window_icon.py    # 窗口/任务栏：外部进程读 WM_GETICON 与 WS_EX_TOOLWINDOW
python tools\test\dump_app_icon.py         # 图标图案：把 exe 里的图标导成 PNG，肉眼看
```

输出三项 `WM_GETICON`（BIG / SMALL / SMALL2）与 `WS_EX_TOOLWINDOW`，全绿才算四处都对。

**这条不能省**：`--selftest` 里的 E21~E23 是进程内读自己的窗口，而 `verify_window_icon.py` 从**外部进程**用 EnumWindows 读——后者能发现"有两个窗口"这类进程内看不见的问题。

**`dump_app_icon.py` 解决的问题不一样**：前两条都只能证明"图标存在、尺寸对"，**证明不了图案是新图**。它把 `RT_GROUP_ICON "IDI_APPICON"` 里真实的每一档取出来，`DrawIconEx` 画到 DIB，存 PNG。换图标后跑一次、打开 PNG 看一眼，是唯一能排除"仍是旧图"的方法。

---

## 五、字体文件本身

| 项 | 值 |
|---|---|
| 路径 | `ui/assets/fonts/deskmate-icons.ttf` |
| 打包方式 | `ui/assets/assets.qrc`（`prefix="/assets"`，QML 侧 `qrc:/assets/fonts/deskmate-icons.ttf`） |
| 大小 | 14472 B |
| Family name | `DeskMate Icons` |
| 字形数 | 26（25 图标 + `.notdef`） |
| UPM | 1024 |

**为什么 `assets.qrc` 不并进 `qml.qrc`**：`qml.qrc` 的语义是「QML 源文件清单」，CMake 的 `PET_QML` 变量也逐条列着它们。字体不是 QML，混进去会让「哪些是视图代码、哪些是二进制资产」分不清——而 T-288 删宠物时正是靠 `qml.qrc` 才发现有 QML 还挂着，这个分辨能力值得保住。

**验字体是否完整**（改了 ttf 之后跑一次）：

```powershell
python -c "import struct;d=open('ui/assets/fonts/deskmate-icons.ttf','rb').read();n=struct.unpack('>H',d[4:6])[0];print('tables',n);print('size',len(d))"
```

正常应输出 `tables 10` 与 `size 14472`。

---

## 六、变更记录

| 日期 | 内容 | 指令 |
|---|---|---|
| 2026-12-15 | 图标系统落地：字体 + `IconGlyph.qml` + 8 处调用点替换；手绘 `Rectangle` 图标与 emoji 字符全部清除 | T-917 |
| 2026-12-15 | 应用图标四处统一（桌面/任务栏/标题栏/托盘）；修 `WS_EX_TOOLWINDOW` 与 `QWindow::setIcon` 缺失 | T-917 |
| 2026-12-15 | 修 `.rc` 图标变更不触发重编（CMake `OBJECT_DEPENDS` + `build.ps1` 扩展名补 `.ico`）；清 Explorer 图标缓存 | T-922 |
| 2026-12-22 | 字号追加 `more`（U+E918，三点）供对话页「更多」按钮使用；菜单项文案由「更多」改为「搜索」 | T-916 |