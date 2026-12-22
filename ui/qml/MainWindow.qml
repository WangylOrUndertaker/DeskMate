import QtQuick 2.15
import QtQuick.Window 2.15
import QtQuick.Controls 2.15
import QtQuick.Layouts 1.15

// DeskMate 主窗口（T-286）
//
// ── 这是什么 ────────────────────────────────────────────────────────
// 产品从「桌面宠物」改为「常驻主窗 + 托盘」后的主界面：
//   左侧导航（对话 / 待办 / 功能 / 设置） + 右侧内容区。
//
// ── 为什么是侧边导航而不是顶部 Tab ──────────────────────────────────
// 顶部 Tab 在页数增加时会横向溢出（要么挤成小字、要么折叠进「更多」）；
// 侧边导航高度方向天然可扩展，且与 WorkBuddy / VS Code 这类工具的
// 心智一致——用户已经习惯「左边选模块，右边干活」。
//
// ── QML 零业务逻辑（铁律 4）──────────────────────────────────────────
// 本文件只做两件事：① 画界面；② 把用户操作转发给 C++（appShell）。
// 页面显隐判据用 shell.currentPage，它由 C++ 持有并持久化，
// QML 不自己存一份——否则「谁说了算」立刻变成两处真相。
Window {
    id: root

    // appShell 由 C++ 注入（context property），此处**不能**再声明
    // property var appShell: null —— 那会覆盖注入值，子组件全拿到 null
    // （T-206 踩过：设置面板整页读不到配置）。

    // ---- 窗口骨架 (T-952 放大) ----
    // 尺寸参考同类工具窗口：够宽能同时容下导航和对话，又不至于
    // 在 1366 屏上铺满。最小尺寸按「导航 180 + 内容 520」倒推。
    //
    // T-952 从 980×680 加到 1080×760：用户明确说「右侧页面要填满区域，
    // 不要留空那么多」。原来 980 宽里导航占 188、左右各 24 边距，正文只剩
    // 约 700；而消息气泡最宽只占 72%，实际可用不到 500——在 1920 的屏上
    // 看着就是"一小条内容飘在大片空白里"。
    //
    // 加宽到 1080 + 边距降到 20 + 气泡上限提到 78%，正文实际宽度约 640。
    // 没有直接铺满 1920：聊天类界面的单行文字超过 700px 就会难以换行阅读
    // （这是 typography 的常见结论，不是审美偏好），所以"填满"的目标是
    // **把留白消掉**，不是"把窗口拉满屏"。
    width: 1080
    height: 760
    minimumWidth: 820
    minimumHeight: 560
    // ⚠ 不在这里写 visible: true。
    // 由 C++ 在 attachWindow 完成后显式 show()：QML 自己 visible: true 时
    // 窗口在 load() 期间就显示了，那时 C++ 还没来得及把图标、flags 设好，
    // 用户会看到一帧"默认图标 + 错误窗口类型"的闪烁。
    visible: false
    title: tr.id("#000454")
    color: theme.windowBg

    // ---- 窗口类型（T-917 / T-923）----
    // 必须是 Qt.Window：它对应 Win32 的"普通应用窗口"，
    // **会在任务栏出现一个按钮**。用 Qt.Tool（宠物形态当年用的）时
    // Windows 会打上 WS_EX_TOOLWINDOW，窗口**不进任务栏**——用户
    // 最小化或切走之后就找不回来了，只能从托盘再点一次。
    //
    // ⚠ 这里**必须**在 QML 声明，不能只靠 C++ 的 setFlag：
    // QQuickWindow 在 visible 变 true 时会按 QML 的 flags 属性重新应用
    // 一遍窗口标志，把 C++ 里改过的覆盖掉。
    //
    // ⚠⚠ 必须有 WindowTitleHint，否则窗口没有标题栏（T-923 实测）。
    //   历史写法是 `Qt.Window | Qt.WindowMinMaxButtonsHint | Qt.WindowCloseButtonHint`，
    //   看起来"最小化/最大化/关闭都给了"，实测 Win32 样式是：
    //       WS_POPUP ✅  WS_MINIMIZEBOX ✅  WS_MAXIMIZEBOX ✅
    //       WS_CAPTION ❌  WS_SYSMENU ❌        ← 没有标题栏！
    //   原因是 **WS_CAPTION 与 WS_SYSMENU 由 WindowTitleHint / WindowSystemMenuHint
    //   单独决定**，三个 ButtonHint 只置各自的 BOX 位，不会补上 CAPTION。
    //   后果：窗口看起来是个无边框弹窗——**拖不动**、右上角**没有三个按钮**，
    //   用户只能去点左侧那个"退出"键（所以他才会说"退出键根本不需要"）。
    //
    //   修法就是补上这两项。四类 hint 一起给，才是一个正常的应用主窗。
    flags: Qt.Window | Qt.WindowTitleHint | Qt.WindowSystemMenuHint
           | Qt.WindowMinimizeButtonHint | Qt.WindowMaximizeButtonHint
           | Qt.WindowCloseButtonHint

    // 关闭按钮 = 隐藏到托盘，不退出（用户明确要求常驻）。
    // ⚠ 这里必须走 C++：QML 直接 visible=false 会让「窗口是否可见」
    // 出现两个真相（Qt 的 + QML 的），托盘再点开时状态就错位。
    onClosing: function(close) {
        close.accepted = false
        if (appShell) appShell.hideToTray()
    }

    ThemeTokens { id: theme }

    // ================================================================
    // 左侧导航
    // ================================================================
    Rectangle {
        id: nav
        objectName: "navPane"
        width: 188
        anchors.left: parent.left
        anchors.top: parent.top
        anchors.bottom: parent.bottom
        color: theme.cardBg

        // 右侧 1px 分隔线：白色导航与浅灰内容区之间不留线会「糊」在一起
        Rectangle {
            width: 1
            anchors.right: parent.right
            anchors.top: parent.top
            anchors.bottom: parent.bottom
            color: theme.cardBorder
        }

        ColumnLayout {
            anchors.fill: parent
            anchors.topMargin: 16
            anchors.bottomMargin: 12
            spacing: 0

            // ---- 品牌区 ----
            RowLayout {
                Layout.leftMargin: 18
                Layout.rightMargin: 18
                Layout.bottomMargin: 18
                spacing: 9

                Rectangle {
                    width: 26
                    height: 26
                    radius: theme.radiusSmall
                    color: theme.accent
                    IconGlyph {
                        anchors.centerIn: parent
                        name: "brand-mark"
                        size: 17
                        color: theme.textOnAccent
                    }
                }
                Text {
                    text: tr.id("#000454")
                    color: theme.textPrimary
                    font.pixelSize: theme.fontSection
                    font.bold: true
                }
                Item { Layout.fillWidth: true }
            }

            // ---- 导航项 ----
            // 图标走 IconGlyph（图标字体），不再用 emoji：
            // emoji 在 Windows 上是彩色字形，**染不了色**——选中态想变橙也变不了，
            // 而且不同系统字体回退差异大（💬 有的机器渲染成方块）。
            // 字体字形是单色矢量，color 直接生效，与选中态配色天然一致。
            Repeater {
                model: [
                    { key: "chat",     icon: "nav-chat",     label: tr.id("#000032") },
                    { key: "todo",     icon: "nav-todo",     label: tr.id("#000033") },
                    { key: "features", icon: "nav-features", label: tr.id("#000034") },
                    { key: "settings", icon: "nav-settings", label: tr.id("#000035") }
                ]

                delegate: Rectangle {
                    id: navItem
                    objectName: "nav_" + modelData.key
                    Layout.fillWidth: true
                    Layout.leftMargin: 10
                    Layout.rightMargin: 10
                    Layout.preferredHeight: 38
                    radius: theme.radiusMedium

                    // 选中态：浅橙底 + 橙字；悬停态只加浅灰底。
                    // 两者用不同颜色区分「我现在在这里」和「我鼠标划过」，
                    // 否则用户分不清哪个是真选中。
                    readonly property bool selected: appShell && appShell.currentPage === modelData.key
                    color: selected ? theme.accentSoft
                         : (hover.hovered ? theme.fieldBg : "transparent")

                    HoverHandler { id: hover; cursorShape: Qt.PointingHandCursor }

                    RowLayout {
                        anchors.fill: parent
                        anchors.leftMargin: 12
                        anchors.rightMargin: 12
                        spacing: 10
                        IconGlyph {
                            name: modelData.icon
                            size: 17
                            color: navItem.selected ? theme.accent : theme.textSecondary
                        }
                        Text {
                            text: modelData.label
                            font.pixelSize: theme.fontBody
                            font.bold: navItem.selected
                            color: navItem.selected ? theme.accent : theme.textPrimary
                        }
                        Item { Layout.fillWidth: true }
                    }

                    MouseArea {
                        anchors.fill: parent
                        cursorShape: Qt.PointingHandCursor
                        onClicked: if (appShell) appShell.currentPage = modelData.key
                    }
                }
            }

            Item { Layout.fillHeight: true }

            // ---- 底部：退出（T-954 已删除）----
            // 原来这里有一个「⏻ 退出」按钮。删掉的理由是用户明确要求：
            // 「窗口都需要保持右上角有最大化、最小化、关闭按钮，**而不是一个退出键，
            //   退出键根本不需要**」。
            //
            // 那个按钮当初存在，是因为窗口**没有标题栏**（flags 缺 WindowTitleHint，
            // 见上方注释）——关掉窗口就只能从托盘再点一次，用户找不到"怎么真正退出"，
            // 所以才在导航底部补一个出口。标题栏修好之后，这个出口就是多余的：
            //   · 原生 ✕  = 隐藏到托盘（onClosing 已实现，符合常驻语义）
            //   · 托盘右键 = 真正退出（AppShell 已有入口）
            // 两个动作都已有着落，再加第三个按钮只会让用户犹豫"哪个才是真退出"。
            //
            // ⚠ 不要因为有这条注释就把 onClosing 一起删了——它们解决的是
            //   完全不同的问题：onClosing 管"关窗不退出进程"，这里删的只是 UI 冗余。
        }
    }

    // ================================================================
    // 到点提醒（T-288）
    // ================================================================
    // 为什么做成贴在内容区顶部的横幅，而不是沿用宠物时代的浮动气泡：
    //   · 浮动气泡在宠物身边才有意义（它指着那只宠物）。主窗是正经应用窗口，
    //     一个飘在窗口外的气泡会脱离窗口拖拽、也盖不住其他应用——用户可能
    //     正在别处工作，根本看不到它。
    //   · 横幅在窗口内，用户切回 DeskMate 就一定看得见，且不遮挡导航。
    //
    // 为什么放在 contentArea 而不是 Window 根：放在根上要自己算
    // nav 宽度、窗口内边距，等于把布局知识抄第二份。挂到 contentArea
    // 内部就自动对齐内容区，改导航宽度时不用同步改这里。
    //
    // 可见性完全由 appShell.reminderVisible 决定（C++ 持有唯一真相）。
    // QML 不判断"该不该提醒"——那属于业务（铁律 4）。
    ReminderBubble {
        id: reminderBanner
        objectName: "reminderBanner"

        // 外壳路径才有提醒；宠物路径的提醒走 BubbleWindow
        readonly property bool active: appShell ? appShell.reminderVisible : false
        visible: active

        // 定位：竖向钉在窗口顶部；横向在**内容区**范围内居中。
        //
        // ⚠ 两个都不能写：
        //   · anchors.horizontalCenter: root.horizontalCenter
        //     root 是整个窗口，水平中心落在导航栏一侧（窗口 996 宽、导航占 188），
        //     横幅会整体左移并盖住品牌名与导航——T-288 实际踩到，截图里
        //     「DeskMate」和「对话」都被遮住了。
        //   · anchors.horizontalCenter: contentArea.horizontalCenter
        //     contentArea.top 依赖本项 bottom，互相引用成环，QML 放弃整条绑定。
        //
        // 因此只用 x 显式算：导航宽度 + (内容区宽 - 卡片宽)/2。
        // x 不参与 contentArea 的 top 绑定，方向单一，不成环。
        anchors.top: root.top
        anchors.topMargin: 16
        x: nav.width + (contentArea.width - width) / 2

        // ⚠ 宽度/高度必须在不可见时归零（T-953 删页头后的布局约束）。
        //
        // 原来写的是 width: implicitWidth / height: implicitHeight。
        // 因为 ReminderBubble 的 implicitHeight 是按其内容算出来的固定值
        //（标题 + 正文 + 按钮行，约 100px），**即使 visible: false 它仍然占位**。
        // 而 contentArea 的 anchors.top 绑的是本项的 bottom →
        // 内容区被永久顶下去 100px。症状就是截图里那一条空荡荡的顶部带：
        // 用户看到"右侧上面空了一大块"，但界面上找不到任何占据它的东西
        //（横幅本身 visible 为 false，画不出来，却实实在在占着位置）。
        //
        // 修法：不可见时把 height 也压成 0。用 active 作为唯一判据，
        // 与下面 contentArea 的 topMargin 用同一个变量，两处不会各判一套。
        width: active ? implicitWidth : 0
        height: active ? implicitHeight : 0

        title: appShell ? appShell.reminderTitle : ""
        body: appShell ? appShell.reminderBody : ""

        // 「稍后」只收气泡、「完成」真的处理待办——两条语义的差别
        // 由 AppShell 保证（它是唯一宿主）。
        onDismissed: if (appShell) appShell.dismissReminder()
        onCompleted: if (appShell) appShell.completeReminder()

        // 主窗里的提醒不需要尾巴（尾巴是"指着宠物"的语义，这里没有宠物）。
        pointingUp: false
        showTail: false

        // ⚠ 本块写在 contentArea 之前，而 QML 里同 z 的兄弟项**后声明的画在上面**
        // ——contentArea 会整个盖住横幅的下半部分（只露出页面顶部透明的一段）。
        // 这个故障断言抓不到：statusJson 报 reminder.visible=true，
        // 截图里也确实"看得见标题和正文"，只有动作按钮点不到。
        // T-288 首次截图就是这样——真图才发现按钮行被盖住了。
        //
        // 修法不是简单 z: 10 压上去。压上去等于让横幅**遮住对话内容**，
        // 而提醒应当"插进来把内容往下挤"，不遮挡任何东西。
        // 因此：横幅保持默认层序，contentArea 按横幅高度让位（见下方 topMargin）。
        // 这样两者永不重叠，也就不依赖 z 的胜负。

        // 出现时轻微上浮，避免"突然一块东西砸在页面上"
        Behavior on opacity { NumberAnimation { duration: 120 } }
        opacity: visible ? 1 : 0
    }

    // ================================================================
    // 右侧内容区
    // ================================================================
    // T-953：右侧必须有**自己的背景**，否则和左侧导航糊成一片。
    //
    // 原来的写法是一个裸 `Item`，完全透明 → 透出 Window 的 `color: theme.windowBg`。
    // 而导航栏是 `theme.cardBg`（纯白），窗口底是 `#F2F3F5`（近白）——
    // 两者明度只差一点点，截图里几乎看不出边界，用户的原话是
    // 「界面样式太丑了，比如左侧是功能栏，但是右侧页面，至少需要个背景」。
    //
    // 现在改成三层，让"左边是导航、右边是内容"在视觉上真的成立：
    //   窗口底(#F5F3EF 暖白)  →  内容区(微凹 #EFECE6)  →  消息气泡/卡片(纯白)
    // 内凹色比窗口底深一档，内容区因此像"嵌进去的一块面板"，
    // 白色气泡浮在它上面时层次明确（规范 §2.1 的 surfaceSunken 就是为此存在的）。
    //
    // ⚠ 为什么加 radius 和左侧内边距而不是铺满：
    //   铺满到窗口边缘会和导航栏的 1px 分隔线贴死，看起来像被切了一刀。
    //   留 8px 间距 + 圆角，才有"面板"的形状；也因此分隔线可以删掉——
    //   颜色差 + 间距已经足够区分，再加一条线是三重强调。
    Rectangle {
        id: contentArea
        objectName: "contentArea"
        anchors.left: nav.right
        anchors.right: parent.right
        anchors.bottom: parent.bottom
        anchors.top: reminderBanner.bottom
        anchors.leftMargin: 8
        anchors.rightMargin: 8
        anchors.bottomMargin: 8
        // 提醒出现时内容区整体下移，把横幅的高度让出来。
        // 用 active 参与算式（而不是直接读 height）：隐藏时 banner 高度仍可读，
        // 若直接用 height 会让内容区永久下移。
        anchors.topMargin: reminderBanner.active ? 16 : 8

        radius: theme.radiusCardSpec
        color: theme.surfaceSunken
        clip: true

        // ── T-916（D-117）：四页常驻（keepAlive）────────────────────────────
        // 用户反馈"点对话按钮切到对话页前会卡一下"，且清空消息后就不卡——
        // 根因是旧实现用单个 Loader 按 currentPage 切 source：切走销毁、切回重建，
        // 每次点「对话」都要重新实例化 ChatPage 并同步创建首屏 30 条富文本 delegate，
        // 消息越多越卡。现在四页各一个 Loader：首次进入才加载（active 置 true），
        // 之后保持常驻、切页只改 visible（不销毁、不重建）：
        //   · 对话页切回不再重建 delegate（切页顺滑）；
        //   · 天然保留输入草稿与页内状态；
        //   · 非当前页 visible=false（诊断读数优先当前可见页）。
        // 数据刷新仍靠各页自己订阅的信号（待办/功能 entriesChanged，设置页属性绑定）。
        // ⚠ active 用命令式懒激活（ensureLoaded 只置真不回退），**不能**写成
        //   `active: keep || currentPage === "x"` + `onActiveChanged: keep = true`：
        //   监听里改 keep 会反向触发 active 绑定重算，QML 报 Binding loop。
        //   也不能写成 visible 参与 active：首次切到时 keep 还是 false，永不激活。
        function activatePage(name) {
            if (name === "chat") chatPageLoader.ensureLoaded()
            else if (name === "todo") todoPageLoader.ensureLoaded()
            else if (name === "features") featuresPageLoader.ensureLoaded()
            else if (name === "settings") settingsPageLoader.ensureLoaded()
        }
        Connections {
            target: appShell
            function onCurrentPageChanged() { contentArea.activatePage(appShell.currentPage) }
        }
        Component.onCompleted: activatePage(appShell ? (appShell.currentPage || "chat") : "chat")

        Loader {
            id: chatPageLoader
            anchors.fill: parent
            asynchronous: false
            active: false
            source: "pages/ChatPage.qml"
            visible: appShell && appShell.currentPage === "chat"
            function ensureLoaded() { if (!active) active = true }
        }
        Loader {
            id: todoPageLoader
            anchors.fill: parent
            asynchronous: false
            active: false
            source: "pages/TodoPage.qml"
            visible: appShell && appShell.currentPage === "todo"
            function ensureLoaded() { if (!active) active = true }
        }
        Loader {
            id: featuresPageLoader
            anchors.fill: parent
            asynchronous: false
            active: false
            source: "pages/FeaturesPage.qml"
            visible: appShell && appShell.currentPage === "features"
            function ensureLoaded() { if (!active) active = true }
        }
        Loader {
            id: settingsPageLoader
            anchors.fill: parent
            asynchronous: false
            active: false
            source: "pages/SettingsPage.qml"
            visible: appShell && appShell.currentPage === "settings"
            function ensureLoaded() { if (!active) active = true }
        }
    }
}
