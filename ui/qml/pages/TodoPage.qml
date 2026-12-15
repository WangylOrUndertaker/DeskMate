import QtQuick 2.15
import QtQuick.Layouts 1.15
// 目录导入：同 ChatPage.qml 的说明——pages/ 子目录需要显式挂上父目录。
import ".."

// 待办页（T-286 外壳版）
//
// 数据全部经 appShell 的适配方法取（见 AppShell.h 注释：能力层不该为
// 某个界面改变形状，适配放在外壳）。本页**不判断**什么算逾期、怎么排序，
// 那些由 TodoExtension::listJson 决定。
Item {
    id: page

    ThemeTokens { id: theme }

    // 待办列表快照。为什么要存一份而不是绑定 appShell.todos()：
    // Q_INVOKABLE 方法在 QML 里不是可绑定属性，调用一次就定住了；
    // 必须由 todosChanged 信号驱动重新拉取。
    property var items: []
    function reload() { items = appShell ? appShell.todos() : [] }

    Component.onCompleted: reload()
    Connections {
        target: appShell
        function onTodosChanged() { page.reload() }
    }

    ColumnLayout {
        anchors.fill: parent
        spacing: 0

        // ---- 页头 ----
        Item {
            Layout.fillWidth: true
            Layout.preferredHeight: 56
            Layout.leftMargin: 24
            Layout.rightMargin: 24

            Text {
                anchors.verticalCenter: parent.verticalCenter
                text: qsTr("待办")
                font.pixelSize: theme.fontPageTitle
                font.bold: true
                color: theme.textPrimary
            }

            Text {
                anchors.right: parent.right
                anchors.verticalCenter: parent.verticalCenter
                text: page.items.length > 0 ? page.items.length + qsTr(" 项") : qsTr("暂无待办")
                font.pixelSize: theme.fontHint
                color: theme.textSecondary
            }
        }

        Rectangle {
            Layout.fillWidth: true
            Layout.preferredHeight: 1
            Layout.leftMargin: 24
            Layout.rightMargin: 24
            color: theme.cardBorder
        }

        // ---- 列表 ----
        ListView {
            id: list
            objectName: "todoList"
            Layout.fillWidth: true
            Layout.fillHeight: true
            Layout.leftMargin: 24
            Layout.rightMargin: 24
            Layout.topMargin: 12
            clip: true
            spacing: 8
            model: page.items

            delegate: Rectangle {
                width: list.width
                height: 60
                radius: theme.radiusMedium
                color: theme.cardBg
                border.width: 1
                border.color: theme.cardBorder

                RowLayout {
                    anchors.fill: parent
                    anchors.leftMargin: 14
                    anchors.rightMargin: 10
                    spacing: 12

                    // 完成勾选框（点它 = 完成，不是删除）
                    Rectangle {
                        width: 18
                        height: 18
                        radius: theme.radiusSmall
                        color: "transparent"
                        border.width: 1
                        border.color: checkHover.hovered ? theme.accent : theme.fieldBorder

                        HoverHandler { id: checkHover; cursorShape: Qt.PointingHandCursor }

                        MouseArea {
                            anchors.fill: parent
                            cursorShape: Qt.PointingHandCursor
                            onClicked: if (appShell) appShell.completeTodo(modelData.id)
                        }
                    }

                    ColumnLayout {
                        Layout.fillWidth: true
                        spacing: 3

                        Text {
                            Layout.fillWidth: true
                            text: modelData.title
                            font.pixelSize: theme.fontBody
                            color: theme.textPrimary
                            elide: Text.ElideRight
                        }
                        Text {
                            // dueText 由 C++ 适配层格式化（今天/明天/月日 + 时分）。
                            // 原来直接用 dueAt 会显示 2026-12-16T09:00:00 这种
                            // 原始 ISO 串——截图核对时发现的真实缺陷。
                            text: modelData.dueText || ""
                            font.pixelSize: theme.fontHint
                            color: modelData.overdue ? theme.error : theme.textTertiary
                        }
                    }

                    // 删除：与"完成"分开。完成是"我做完了"，删除是"这条不要了"，
                    // 两者语义不同，合并成一个会让人不敢点。
                    Rectangle {
                        width: 24
                        height: 24
                        radius: theme.radiusSmall
                        color: delHover.hovered ? theme.fieldBg : "transparent"

                        HoverHandler { id: delHover; cursorShape: Qt.PointingHandCursor }

                        // T-917：改用图标字体字形，替换原先的字符 "×"。
                        // 理由：字符 "×" 在不同字体下宽高比和粗细都不同，
                        // 而它旁边就是自绘的"完成"圆圈，两者风格对不上。
                        IconGlyph {
                            anchors.centerIn: parent
                            name: "action-delete"
                            size: 14
                            color: delHover.hovered ? theme.error : theme.textTertiary
                        }

                        MouseArea {
                            anchors.fill: parent
                            cursorShape: Qt.PointingHandCursor
                            onClicked: if (appShell) appShell.removeTodo(modelData.id)
                        }
                    }
                }
            }
        }

        // 空状态：列表为空时不要留一片空白，否则用户会以为界面坏了
        Text {
            Layout.fillWidth: true
            Layout.preferredHeight: page.items.length === 0 ? 120 : 0
            visible: page.items.length === 0
            horizontalAlignment: Text.AlignHCenter
            verticalAlignment: Text.AlignVCenter
            text: qsTr("还没有待办。\n在对话里说「明天九点提醒我交周报」试试。")
            font.pixelSize: theme.fontBody
            color: theme.textTertiary
            lineHeight: 1.6
        }

        // ---- 新增 ----
        Rectangle {
            Layout.fillWidth: true
            Layout.preferredHeight: 52
            Layout.margins: 16
            radius: theme.radiusMedium
            color: theme.cardBg
            border.width: 1
            border.color: newInput.activeFocus ? theme.fieldBorderFocus : theme.fieldBorder

            TextInput {
                id: newInput
                objectName: "todoInput"
                anchors.fill: parent
                anchors.margins: 14
                anchors.rightMargin: 84
                verticalAlignment: TextInput.AlignVCenter
                font.pixelSize: theme.fontBody
                color: theme.fieldText

                onAccepted: {
                    if (text.trim() !== "")
                        page.addFromInput()
                }
            }

            // 占位符：Qt5 的 TextInput **没有** placeholderText 属性
            // （那是 Qt 6 才加的，照抄会报 "Cannot assign to non-existent property"）。
            // 因此用一个兄弟 Text 自绘：无文字且未聚焦时显示。
            Text {
                anchors.left: parent.left
                anchors.leftMargin: 14
                anchors.verticalCenter: parent.verticalCenter
                visible: newInput.text === ""
                text: qsTr("添加待办，回车确认…")
                font.pixelSize: theme.fontBody
                color: theme.fieldPlaceholder
            }

            Rectangle {
                anchors.right: parent.right
                anchors.verticalCenter: parent.verticalCenter
                anchors.rightMargin: 10
                width: 60
                height: 30
                radius: theme.radiusSmall
                color: addHover.hovered ? theme.accentHover : theme.accent

                HoverHandler { id: addHover; cursorShape: Qt.PointingHandCursor }

                Text {
                    anchors.centerIn: parent
                    text: qsTr("添加")
                    font.pixelSize: theme.fontOption
                    color: theme.textOnAccent
                }

                MouseArea {
                    anchors.fill: parent
                    cursorShape: Qt.PointingHandCursor
                    onClicked: page.addFromInput()
                }
            }
        }
    }

    function addFromInput() {
        if (!appShell) return
        const t = newInput.text.trim()
        if (t === "") return
        // 默认 1 小时后提醒：不弹时间选择器是为了让「随手记一条」足够快。
        // 精确时间仍可在对话里用自然语言指定（那条路走 TodoIntent 解析）。
        const due = new Date(Date.now() + 3600 * 1000)
        if (appShell.addTodo(t, due) !== "") {
            newInput.text = ""
            reload()
        }
    }
}