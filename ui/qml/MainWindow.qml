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
    visible: true
    title: qsTr("DeskMate")
    color: theme.windowBg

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
                    Text {
                        anchors.centerIn: parent
                        text: "D"
                        color: theme.textOnAccent
                        font.pixelSize: theme.fontSection
                        font.bold: true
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
            // 每项 = 图标字 + 文字。这里用字符图标而不是图片资源：
            // 当前没有图标字体依赖，加一套 SVG 资源会让打包多一层，
            // 而导航项只有四个，字符足够区分。
            Repeater {
                model: [
                    { key: "chat",     glyph: "💬", label: qsTr("对话") },
                    { key: "todo",     glyph: "☑",  label: qsTr("待办") },
                    { key: "features", glyph: "▦",  label: qsTr("功能") },
                    { key: "settings", glyph: "⚙",  label: qsTr("设置") }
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
                        Text {
                            text: modelData.glyph
                            font.pixelSize: theme.fontBody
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
                    Text {
                        text: "⏻"
                        font.pixelSize: theme.fontBody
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
    // 右侧内容区
    // ================================================================
    Item {
        id: contentArea
        objectName: "contentArea"
        anchors.left: nav.right
        anchors.right: parent.right
        anchors.top: parent.top
        anchors.bottom: parent.bottom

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