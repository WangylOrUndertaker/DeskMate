import QtQuick 2.15
import QtQuick.Layouts 1.15
// T-970：批量删除确认用到 Popup，它属于 Controls。
import QtQuick.Controls 2.15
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
    function reload() {
        items = appShell ? appShell.todos() : []
        // ⚠ 重载后必须把选择集与现存 id 求交，否则：
        // 用户选了 5 条 → 其中 2 条到点被自动完成（todosChanged 触发重载）
        // → selectedIds 里留着 2 个已不存在的 id，计数显示 "已选 5 项，共 3 项"
        // 这种自相矛盾的文案，且删除时会拿废弃 id 去调 removeTodo。
        var alive = {}
        for (var i = 0; i < items.length; i++)
            alive[items[i].id] = true
        var kept = page.selectedIds.filter(function (id) { return alive[id] === true })
        if (kept.length !== page.selectedIds.length)
            page.selectedIds = kept
    }

    // T-970：多选删除的选择集（存 id 而不是下标——列表会因完成/新增而重排，
    // 下标会指到别的一条上去）。
    property var selectedIds: []
    // 批量删除的二次确认（与清空对话同一设计原则：破坏性且不可撤销，先问一次）
    property bool confirmDeleteSelected: false

    function deleteSelected() {
        if (!appShell) return
        // 逐个删除：TodoExtension 只暴露单条 remove，批量是视图层的组合动作。
        // 倒序无意义（按 id 删，与顺序无关），故直接正序遍历。
        var ids = selectedIds.slice()
        for (var i = 0; i < ids.length; i++)
            appShell.removeTodo(ids[i])
        selectedIds = []
        confirmDeleteSelected = false
        reload()
    }

    Component.onCompleted: reload()
    Connections {
        target: appShell
        function onTodosChanged() { page.reload() }
    }

    ColumnLayout {
        anchors.fill: parent
        spacing: 0

        // ---- 信息行 + 批量操作（T-970：新增全选删除）----
        // 布局说明：左边是计数（原有信息），右边是「全选」与「删除所选」。
        // 为什么放在标题行而不是列表里每行加勾选框：
        //   ① 每行加勾选框会让"完成"/"删除"之外多出第三个可点区域，
        //      三种语义挤在 60px 高的行里必然点错；
        //   ② 用户要的是"清空这一批"，勾选粒度到行没有额外价值。
        // 因此做成"全选 → 删除所选"两步，勾选态只存在于顶部工具条。
        Item {
            id: todoHeader
            Layout.fillWidth: true
            Layout.preferredHeight: 40
            Layout.leftMargin: 24
            Layout.rightMargin: 24

            // 是否处于多选态。false 时只显示计数，界面保持干净；
            // 用户点「管理」才展开两个按钮，避免日常看到一堆红字。
            property bool selecting: false
            property bool allSelected: page.items.length > 0
                                       && page.selectedIds.length === page.items.length

            Text {
                anchors.left: parent.left
                anchors.verticalCenter: parent.verticalCenter
                text: page.items.length > 0
                      ? (todoHeader.selecting
                         ? qsTr("已选 ") + page.selectedIds.length + qsTr(" 项，共 ")
                           + page.items.length + qsTr(" 项")
                         : page.items.length + qsTr(" 项待办"))
                      : qsTr("暂无待办")
                font.pixelSize: theme.fontHint
                color: theme.inkTertiary
            }

            Row {
                anchors.right: parent.right
                anchors.verticalCenter: parent.verticalCenter
                spacing: 8

                // 「管理」/「取消」：进入或退出多选态
                Rectangle {
                    width: 56; height: 26
                    radius: theme.radiusSmall
                    visible: page.items.length > 0
                    color: manageHover.hovered ? theme.btnSecondaryHover
                                               : theme.btnSecondaryBg
                    border.width: 1
                    border.color: theme.borderControl

                    HoverHandler { id: manageHover; cursorShape: Qt.PointingHandCursor }

                    Text {
                        anchors.centerIn: parent
                        text: todoHeader.selecting ? qsTr("取消") : qsTr("管理")
                        font.pixelSize: theme.fontOption
                        color: theme.btnSecondaryText
                    }

                    MouseArea {
                        anchors.fill: parent
                        cursorShape: Qt.PointingHandCursor
                        onClicked: {
                            todoHeader.selecting = !todoHeader.selecting
                            // 退出多选时清掉选择，避免下次进来看到上次的选择态
                            if (!todoHeader.selecting)
                                page.selectedIds = []
                        }
                    }
                }

                // 「全选」/「取消全选」：一键切换
                Rectangle {
                    width: 64; height: 26
                    radius: theme.radiusSmall
                    visible: todoHeader.selecting && page.items.length > 0
                    color: selectAllHover.hovered ? theme.btnSecondaryHover
                                                  : theme.btnSecondaryBg
                    border.width: 1
                    border.color: theme.borderControl

                    HoverHandler { id: selectAllHover; cursorShape: Qt.PointingHandCursor }

                    Text {
                        anchors.centerIn: parent
                        text: todoHeader.allSelected ? qsTr("取消全选") : qsTr("全选")
                        font.pixelSize: theme.fontOption
                        color: theme.btnSecondaryText
                    }

                    MouseArea {
                        anchors.fill: parent
                        cursorShape: Qt.PointingHandCursor
                        onClicked: {
                            // 全选时把当前所有 id 抄进 selectedIds；
                            // 已是全选则清空。判据用长度比对而非遍历，
                            // 因为 items 与 selectedIds 都由本页维护，不会不同步。
                            if (todoHeader.allSelected)
                                page.selectedIds = []
                            else
                                page.selectedIds = page.items.map(function (t) { return t.id })
                        }
                    }
                }

                // 「删除所选」：只在有选择时可点
                Rectangle {
                    width: 72; height: 26
                    radius: theme.radiusSmall
                    readonly property bool armed: page.selectedIds.length > 0
                    visible: todoHeader.selecting
                    color: !armed ? theme.btnSecondaryBg
                         : (delSelHover.hovered ? theme.error : theme.hintErrorBg)
                    border.width: 1
                    border.color: armed ? theme.error : theme.borderControl

                    HoverHandler { id: delSelHover; cursorShape: Qt.PointingHandCursor }

                    Text {
                        anchors.centerIn: parent
                        text: qsTr("删除所选")
                        font.pixelSize: theme.fontOption
                        color: parent.armed ? theme.textOnAccent : theme.inkTertiary
                    }

                    MouseArea {
                        anchors.fill: parent
                        enabled: parent.armed
                        cursorShape: Qt.PointingHandCursor
                        onClicked: page.confirmDeleteSelected = true
                    }
                }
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

                // ── T-970：**删掉了原来的"滚轮兜底"，它是"乱动滚动条"的元凶** ──
                // 原代码：
                //   WheelHandler {
                //       onWheel: {
                //           list.contentY = ... 手动算式 ...
                //           event.accepted = true
                //       }
                //   }
                //
                // 为什么必须删（用户原话：「不要乱操作滚动条，莫名其妙的弹来弹去」）：
                //   ① 它**手动设 contentY**，用自己的算式（每格 60px、线性）
                //      顶替 Flickable 的原生滚动（带像素级平滑、惯性、边界处理）。
                //   ② `event.accepted = true` 把事件**吃掉**，原生滚动就收不到。
                //   ③ 但 Qt 的输入路由不保证每次都先给它——一旦某次原生滚动
                //      也执行了，两者就在同一帧里各改一次 contentY，
                //      表现正是"弹来弹去"。
                //   ④ 它写的 `contentY - step` 方向是对的，但**没有阻尼/惯性**，
                //      与旁边页面（设置页走原生）手感不一致。
                //
                // 那为什么当初加它：T-969 遇到过"ListView 收不到滚轮"
                // （ListView 直接做 ColumnLayout 子项时的真实缺陷）。
                // 但那个问题**已经在外层用 Item 包住 + anchors.fill 修好了**，
                // 兜底就成了纯粹的干扰源——修复到位后仍留着的补丁，
                // 迟早会和新行为打架。这条写进 D-88。

                delegate: Rectangle {
                // ── T-970：选中态（用户要求"菜单项需要展示被选中态"）──────
                // 用户原话：「代办页面一键全选功能，下面菜单项需要展示被选中态，
                // 这个是正常的交互，你需要考虑到」。
                //
                // 为什么必须有：全选之后如果列表看起来毫无变化，用户无法确认
                // "到底选了哪些"——只能靠顶部那句"已选 N 项"去猜，
                // 而 N 是否等于"我以为的那些"完全不可见。
                // 选中态是把**状态**变成**可见事实**，不是装饰。
                id: todoRow
                readonly property bool checked:
                    page.selectedIds.indexOf(modelData.id) >= 0

                width: list.width
                height: 60
                radius: theme.radiusMedium
                // 选中时用浅橙底 + 橙边，与左导航的选中态同一套语言
                // （theme.accentSoft / accent），用户不用学第二套配色含义。
                color: todoRow.checked ? theme.accentSoft : theme.cardBg
                border.width: 1
                border.color: todoRow.checked ? theme.accent : theme.cardBorder

                // 整行可点（仅多选态）。单选态下点击行没有明确定义，
                // 不做事比"猜一个行为"更安全。
                MouseArea {
                    anchors.fill: parent
                    enabled: todoHeader.selecting
                    cursorShape: enabled ? Qt.PointingHandCursor : Qt.ArrowCursor
                    onClicked: {
                        var arr = page.selectedIds.slice()
                        var i = arr.indexOf(modelData.id)
                        if (i >= 0)
                            arr.splice(i, 1)
                        else
                            arr.push(modelData.id)
                        page.selectedIds = arr
                    }
                }

                RowLayout {
                    anchors.fill: parent
                    anchors.leftMargin: 14
                    anchors.rightMargin: 10
                    spacing: 12

                    // 完成勾选框（点它 = 完成，不是删除）
                    // T-970：多选态下这个框改为显示**选中态**（橙色实心 + 勾），
                    // 并让点击变成"切换选中"。理由：多选态里用户的目标是选，
                    // 不是完成；这时还让圆圈去"完成待办"会造成误操作。
                    Rectangle {
                        width: 18
                        height: 18
                        radius: theme.radiusSmall
                        color: todoRow.checked ? theme.accent : "transparent"
                        border.width: 1
                        border.color: todoRow.checked ? theme.accent
                                    : (checkHover.hovered ? theme.accent : theme.fieldBorder)

                        HoverHandler { id: checkHover; cursorShape: Qt.PointingHandCursor }

                        // 勾：选中才显示。
                        // ⚠ 这里不用 IconGlyph：图标字体只有 24 个字形
                        //（U+E900~E917，见 IconGlyph.qml 的码点表），
                        // 里面**没有对勾**。硬写一个不存在的 name 会静默
                        // 返回空串 → 选中态看不见勾，而日志一片干净
                        //（这正是本项目反复出现的"静默失效"形态）。
                        // 加字形要改 .ttf 与码点表，为一个 12px 的勾不值得；
                        // 用两条 2px 线段自绘，颜色仍走令牌。
                        Item {
                            anchors.centerIn: parent
                            visible: todoRow.checked
                            width: 10
                            height: 10

                            // 圆角写 height / 2 而不是 1：这表达的是
                            // "两端是半圆"，与 R6「圆用推导式、不写死数字」
                            // 的判据一致。值恰好也是 1，但意图可读。
                            Rectangle {
                                x: 0; y: 4
                                width: 5; height: 2
                                radius: height / 2
                                color: theme.textOnAccent
                                rotation: 45
                                transformOrigin: Item.Center
                            }
                            Rectangle {
                                x: 3; y: 4
                                width: 8; height: 2
                                radius: height / 2
                                color: theme.textOnAccent
                                rotation: -45
                                transformOrigin: Item.Center
                            }
                        }

                        MouseArea {
                            anchors.fill: parent
                            cursorShape: Qt.PointingHandCursor
                            onClicked: {
                                if (todoHeader.selecting) {
                                    var arr = page.selectedIds.slice()
                                    var i = arr.indexOf(modelData.id)
                                    if (i >= 0)
                                        arr.splice(i, 1)
                                    else
                                        arr.push(modelData.id)
                                    page.selectedIds = arr
                                } else if (appShell) {
                                    appShell.completeTodo(modelData.id)
                                }
                            }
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
                            //
                            // T-970：无时间的待办 dueText 为空串。留空会让行高
                            // 塌陷、列表节奏突然不齐，所以给一句"无期限"
                            // 明确告知：不是忘了写时间，是它本来就没有时间。
                            text: modelData.dueText || qsTr("无期限")
                            font.pixelSize: theme.fontHint
                            // 逾期红、其余灰 —— 无期限同样用灰：
                            // 它没有"逾期"概念，标红会让人误以为出问题了。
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

    // ---- T-970：批量删除确认 ----
    // 为什么必须二次确认：这是一次性删掉多条，且 TodoExtension 没有撤销栈。
    // 与 ChatPage 的清空确认同一设计原则（破坏性 + 不可撤销 → 先问）。
    Popup {
        id: delSelDialog
        objectName: "todoDeleteConfirm"
        visible: page.confirmDeleteSelected
        modal: true
        padding: 0
        closePolicy: Popup.CloseOnEscape
        parent: Overlay.overlay
        anchors.centerIn: Overlay.overlay

        background: Rectangle {
            implicitWidth: 320
            implicitHeight: delSelCol.implicitHeight + 40
            radius: theme.radiusMedium
            color: theme.cardBg
            border.width: 1
            border.color: theme.cardBorder
        }

        contentItem: Column {
            id: delSelCol
            spacing: 12
            padding: 20

            Text {
                text: qsTr("删除所选待办？")
                font.pixelSize: theme.fontBodySpec
                font.weight: Font.Medium
                color: theme.textPrimary
            }
            Text {
                width: 280
                text: qsTr("将删除 %1 项待办，无法恢复。").arg(page.selectedIds.length)
                font.pixelSize: theme.fontHint
                color: theme.inkTertiary
                wrapMode: Text.Wrap
                lineHeight: 1.4
            }
            Row {
                anchors.right: parent.right
                spacing: 8

                Rectangle {
                    width: 64; height: 30
                    radius: theme.radiusSmall
                    color: cancelDelHover.hovered ? theme.btnSecondaryHover : theme.btnSecondaryBg
                    border.width: 1
                    border.color: theme.borderControl
                    HoverHandler { id: cancelDelHover; cursorShape: Qt.PointingHandCursor }
                    Text {
                        anchors.centerIn: parent
                        text: qsTr("取消")
                        font.pixelSize: theme.fontOption
                        color: theme.btnSecondaryText
                    }
                    MouseArea {
                        anchors.fill: parent
                        cursorShape: Qt.PointingHandCursor
                        onClicked: page.confirmDeleteSelected = false
                    }
                }

                Rectangle {
                    width: 64; height: 30
                    radius: theme.radiusSmall
                    color: okDelHover.hovered ? theme.accentHover : theme.accent
                    HoverHandler { id: okDelHover; cursorShape: Qt.PointingHandCursor }
                    Text {
                        anchors.centerIn: parent
                        text: qsTr("删除")
                        font.pixelSize: theme.fontOption
                        color: theme.textOnAccent
                    }
                    MouseArea {
                        anchors.fill: parent
                        cursorShape: Qt.PointingHandCursor
                        onClicked: page.deleteSelected()
                    }
                }
            }
        }
    }
}
