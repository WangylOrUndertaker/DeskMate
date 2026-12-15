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

    // ---- 窗口骨架 ----
    // 尺寸参考同类工具窗口：够宽能同时容下导航和对话，又不至于
    // 在 1366 屏上铺满。最小尺寸按「导航 180 + 内容 480」倒推。
    width: 980
    height: 680
    minimumWidth: 760
    minimumHeight: 520
    // ⚠ 不在这里写 visible: true。
    // 由 C++ 在 attachWindow 完成后显式 show()：QML 自己 visible: true 时
    // 窗口在 load() 期间就显示了，那时 C++ 还没来得及把图标、flags 设好，
    // 用户会看到一帧"默认图标 + 错误窗口类型"的闪烁。
    visible: false
    title: qsTr("DeskMate")
    color: theme.windowBg

    // ---- 窗口类型（T-917）----
    // 必须是 Qt.Window：它对应 Win32 的"普通应用窗口"，
    // **会在任务栏出现一个按钮**。用 Qt.Tool（宠物形态当年用的）时
    // Windows 会打上 WS_EX_TOOLWINDOW，窗口**不进任务栏**——用户
    // 最小化或切走之后就找不回来了，只能从托盘再点一次。
    //
    // ⚠ 这里**必须**在 QML 声明，不能只靠 C++ 的 setFlag：
    // QQuickWindow 在 visible 变 true 时会按 QML 的 flags 属性重新应用
    // 一遍窗口标志，把 C++ 里改过的覆盖掉。C++ 侧那句 setFlag 仍然留着
    // （双保险 + 说明意图），但真正生效的是这一行。
    flags: Qt.Window | Qt.WindowMinMaxButtonsHint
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
                    text: qsTr("DeskMate")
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
                    { key: "chat",     icon: "nav-chat",     label: qsTr("对话") },
                    { key: "todo",     icon: "nav-todo",     label: qsTr("待办") },
                    { key: "features", icon: "nav-features", label: qsTr("功能") },
                    { key: "settings", icon: "nav-settings", label: qsTr("设置") }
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

            // ---- 底部：退出 ----
            // 为什么放这里而不是只留托盘菜单：用户关窗只是隐藏，
            // 有些人会找不到「怎么真正退出」——留一个明确出口。
            Rectangle {
                Layout.fillWidth: true
                Layout.leftMargin: 10
                Layout.rightMargin: 10
                Layout.preferredHeight: 34
                radius: theme.radiusMedium
                color: quitHover.hovered ? theme.fieldBg : "transparent"

                HoverHandler { id: quitHover; cursorShape: Qt.PointingHandCursor }

                RowLayout {
                    anchors.fill: parent
                    anchors.leftMargin: 12
                    spacing: 10
                    IconGlyph {
                        name: "nav-quit"
                        size: 16
                        color: theme.textTertiary
                    }
                    Text {
                        text: qsTr("退出")
                        font.pixelSize: theme.fontBody
                        color: theme.textSecondary
                    }
                    Item { Layout.fillWidth: true }
                }

                MouseArea {
                    anchors.fill: parent
                    cursorShape: Qt.PointingHandCursor
                    onClicked: if (appShell) appShell.requestQuit()
                }
            }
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

        // 宽度取自身内容宽度（ReminderBubble 的 implicitWidth 已算好）。
        width: implicitWidth
        height: implicitHeight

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
    Item {
        id: contentArea
        objectName: "contentArea"
        anchors.left: nav.right
        anchors.right: parent.right
        anchors.bottom: parent.bottom
        // 提醒出现时内容区整体下移，把横幅的高度让出来。
        // 用 visible 参与算式（而不是只在有提醒时改 anchor）：
        // 隐藏时 banner 高度仍可读，若直接用 height 会让内容区永久下移。
        anchors.top: reminderBanner.bottom
        anchors.topMargin: reminderBanner.active ? 16 : 0

        // 各页用 Loader 按需加载：设置页和功能页都不小，
        // 一次性全建会让启动变慢且常驻内存。切走时不销毁（keepAlive），
        // 避免来回切页时丢失滚动位置和输入内容。
        Loader {
            id: pageLoader
            anchors.fill: parent
            asynchronous: false
            source: {
                if (!appShell) return ""
                switch (appShell.currentPage) {
                case "chat":     return "pages/ChatPage.qml"
                case "todo":     return "pages/TodoPage.qml"
                case "features": return "pages/FeaturesPage.qml"
                case "settings": return "pages/SettingsPage.qml"
                default:         return "pages/ChatPage.qml"
                }
            }
        }
    }
}