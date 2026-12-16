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

        // ---- 信息行（T-953：去掉与左侧导航重复的"待办"标题）----
        // 左导航当前选中的就是"待办"，这里再写一遍是同一个信息说两次。
        // 只保留右侧的计数——那个是**新信息**（有多少项），不是重复。
        Item {
            Layout.fillWidth: true
            Layout.preferredHeight: 40
            Layout.leftMargin: 24
            Layout.rightMargin: 24

            Text {
                anchors.left: parent.left
                anchors.verticalCenter: parent.verticalCenter
                text: page.items.length > 0
                      ? page.items.length + qsTr(" 项待办")
                      : qsTr("暂无待办")
                font.pixelSize: theme.fontHint
                color: theme.inkTertiary
            }
        }

        Rectangle {
            Layout.fillWidth: true
            Layout.preferredHeight: 1
            Layout.leftMargin: 24
            Layout.rightMargin: 24
            color: theme.cardBorder
        }

        // ---- T-925：解析提示条 ----
        // 为什么要有：用户输入"下班"（没说时间）时，以前会**静默**建一条 1 小时后的待办，
        // 用户以为是自己说的时间生效了。现在明确告诉他缺什么，而不是偷偷猜。
        Text {
            id: inputHint
            objectName: "todoInputHint"
            Layout.fillWidth: true
            Layout.leftMargin: 20
            Layout.rightMargin: 20
            Layout.preferredHeight: text !== "" ? implicitHeight : 0
            visible: text !== ""
            text: ""
            font.pixelSize: theme.fontHint
            color: theme.hintErrorText
            wrapMode: Text.Wrap
            lineHeight: 1.4
        }

        // ---- 列表 ----
        // ⚠ T-969：用一个 Item 包住 ListView，Item 负责吃下布局，
        // ListView 用 anchors.fill 铺满它。
        //
        // 为什么改成这样（这是滚轮能不能用的根因）：
        // 原来 ListView 直接作为 ColumnLayout 的子项，用 Layout.fillHeight 撑高。
        // 这种写法下列表**能显示、能拖动**，但滚轮事件到不了它身上——
        // 实测 `WheelHandler.onWheel` 一次都没被调用（加 console.log 后日志 0 条）。
        // 而对话页的 ListView 是 `anchors.fill: parent` 铺在一个 Item 上，
        // 同一个滚轮消息就能滚。两页唯一的实质差异就是这一层。
        // 让布局只作用在 Item 上、ListView 走 anchors，两页结构才算一致。
        Item {
            Layout.fillWidth: true
            Layout.fillHeight: true
            Layout.leftMargin: 24
            Layout.rightMargin: 24
            Layout.topMargin: 12

            ListView {
                id: list
                objectName: "todoList"
                anchors.fill: parent
                clip: true
                spacing: 8
                model: page.items

                // 滚轮兜底：事件若已到 Flickable 会由它自己滚，这里不抢；
                // 万一在某些合成输入路径下 Flickable 没接到，这里补一次。
                WheelHandler {
                    onWheel: function(event) {
                        if (list.contentHeight > list.height) {
                            var step = event.angleDelta.y / 120 * 60
                            list.contentY = Math.max(0,
                                Math.min(list.contentHeight - list.height,
                                         list.contentY - step))
                            event.accepted = true
                        }
                    }
                }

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
            border.color: inputHint.text !== ""
                          ? theme.hintErrorBorder
                          : (newInput.activeFocus ? theme.fieldBorderFocus : theme.fieldBorder)

            TextInput {
                id: newInput
                objectName: "todoInput"
                anchors.fill: parent
                anchors.leftMargin: 14
                anchors.rightMargin: 84
                anchors.topMargin: 10
                anchors.bottomMargin: 10
                verticalAlignment: TextInput.AlignVCenter
                font.pixelSize: theme.fontBody
                color: theme.fieldText
                // T-926：长待办文本必须能在框内横向滚动，不能画到边框外。
                // 用户反馈的"编辑框文字超出区域"就是这个形态：TextInput 默认
                // clip=false，超长内容会溢出到圆角背景之外。
                clip: true
                // T-925：有提示时清掉，避免用户改字了提示还挂着
                onTextChanged: if (inputHint.text !== "") inputHint.text = ""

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
                // T-925：把用法写在占位符里。以前这里是"添加待办，回车确认…"，
                // 用户根本不知道可以带时间，于是默认值（固定 1 小时）就成了唯一结果。
                text: qsTr("说件事，带上时间，如「1分钟后下班」…")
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
        // ── T-925：不再固定 1 小时后 ─────────────────────────────────────
        // 原来这里是 `new Date(Date.now() + 3600 * 1000)`，也就是**不管用户
        // 写了什么都定在 60 分钟后**。用户原话：
        //   「我在待办中说我1s后下班或者1分钟后下班，它显示都是一小时」。
        // 现在改走 appShell.addTodoFromText()，内部用 parseTodoIntent ——
        // 和聊天里说"1分钟后提醒我下班"完全同一条解析路径，两处不会再有偏差。
        // 返回空串=已建成；非空是提示文案（缺时间/缺事由/时间有歧义）。
        const err = appShell.addTodoFromText(t)
        if (err === "") {
            newInput.text = ""
            inputHint.text = ""
            reload()
        } else {
            inputHint.text = err
        }
    }
}