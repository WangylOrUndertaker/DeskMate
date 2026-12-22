import QtQuick 2.15
import QtQuick.Controls 2.15
import QtQuick.Layouts 1.15

// 会话面板（T-914 / D-118）——对话页「更多」菜单「会话列表」入口点开的左侧滑出面板。
//
// 交互（方案 A，用户已授权按文档推荐方案执行）：
//   · 左侧滑出，不占对话页常驻空间；点面板外或 Esc 收起；
//   · 顶部「新建会话」+ 搜索框 + 会话列表（标题 / 条数 / 更新时间；当前项高亮）；
//   · 每行「重命名」「删除」；删除走共享 ConfirmDialog 二次确认；
//   · 点一行切换为当前会话并关闭面板；搜索命中消息时带首条命中下标，
//     由对话页切完会话后定位（复用 revealMessage 路径）。
//
// 组件只做界面与调用（铁律 4）：会话数据、懒加载、搜索都在
// ConversationExtension（sessionList / newSession / switchSession / renameSession /
// deleteSession / searchSessions）。列表里非激活会话只有元数据（id/标题/时间/条数），
// 正文不常驻内存——搜索由 C++ 逐个读文件、算完即释放。
//
// 用法（ChatPage.qml 实例化）：
//   ChatSessionPanel { id: chatSessionPanel; onSessionActivated: function(id, idx) { ... } }
//   chatSessionPanel.openPanel()
//
// ⚠ 尺寸给死值（T-969 教训）：不在 background 里由 contentItem 反推宽高，
//    否则 QML 解不开绑定环、静默缩成 12×12。
Popup {
    id: dlg

    ThemeTokens { id: theme }

    // conversation 是 C++ 注入的 context property（不要在此声明同名 property 遮住它）。
    // 会话元数据列表（只含 id/标题/时间/条数，不含正文）
    property var items: conversation ? conversation.sessionList : []
    // 会话搜索结果（searchSessions 返回：id/title/titleMatch/matchCount/firstIndex/snippet/count/updatedAt/updatedLabel）
    property var searchResults: []
    // 是否处于搜索结果视图
    property bool searching: false
    readonly property string activeId: conversation ? conversation.activeSessionId : ""
    readonly property string activeTitleText: conversation ? conversation.activeSessionTitle : ""
    readonly property string keywordText: searchField ? searchField.text : ""
    readonly property int listCount: dlg.searching ? dlg.searchResults.length : dlg.items.length
    readonly property bool emptyState: dlg.listCount === 0
    readonly property string emptyText: dlg.searching ? tr.id("#000493") : tr.id("#000507")
    readonly property bool resultShown: dlg.searching

    // 重命名弹窗状态（诊断读）
    property bool renameOpen: false
    property string renameTargetId: ""
    readonly property string renameText: renameField ? renameField.text : ""
    // 删除确认状态（诊断读）
    property string deleteTargetId: ""
    property string deleteTargetTitle: ""
    property int deleteTargetCount: 0
    readonly property bool deleteConfirmVisible: deleteConfirm ? deleteConfirm.opened : false

    // 点击一行切换会话后发出：id = 目标会话，revealIndex = 搜索命中首条消息下标（-1 无）
    signal sessionActivated(string id, int revealIndex)

    readonly property int panelW: 300
    readonly property int rowH: 64
    readonly property int headH: 34
    readonly property int fieldH: theme.fieldHeight

    width: panelW
    height: parent ? parent.height : 0
    x: 0
    y: 0
    padding: 0
    modal: true
    closePolicy: Popup.CloseOnEscape | Popup.CloseOnPressOutside
    parent: Overlay.overlay

    // 打开前重置：搜索条件/结果/重命名/确认框全部清掉（不残留上次状态）
    function openPanel() {
        searchField.text = ""
        dlg.searching = false
        dlg.searchResults = []
        dlg.renameOpen = false
        dlg.renameTargetId = ""
        if (renameDlg.opened)
            renameDlg.close()
        if (deleteConfirm.opened)
            deleteConfirm.close()
        open()
    }

    // 搜索：空关键词回到会话列表；非空走 C++ searchSessions（逐会话按需读文件）
    function runSearch(kw) {
        const k = (kw || "").trim()
        if (k.length === 0 || !conversation) {
            dlg.searching = false
            dlg.searchResults = []
            return
        }
        dlg.searchResults = conversation.searchSessions(k)
        dlg.searching = true
    }

    function searchForTest(kw) {
        searchField.text = kw || ""
        dlg.runSearch(searchField.text)
    }

    function createNewSession() {
        if (!conversation)
            return ""
        searchField.text = ""
        dlg.searching = false
        dlg.searchResults = []
        return conversation.newSession()
    }

    // 点一行：切换会话（先存后载在 C++），关闭面板，带命中下标给对话页定位
    function pickSession(id, revealIndex) {
        if (!conversation || !id)
            return false
        const ok = conversation.switchSession(id)
        if (!ok)
            return false
        dlg.close()
        dlg.sessionActivated(id, revealIndex === undefined ? -1 : revealIndex)
        return true
    }

    // 测试钩子：按当前显示列表的下标触发点击（搜索态取搜索结果，否则取会话列表）
    function activateRow(i) {
        const arr = dlg.searching ? dlg.searchResults : dlg.items
        if (i < 0 || i >= arr.length)
            return false
        const it = arr[i]
        return dlg.pickSession(it.id, it.firstIndex === undefined ? -1 : it.firstIndex)
    }

    function openRename(id, title) {
        dlg.renameTargetId = id || ""
        renameField.text = title || ""
        dlg.renameOpen = true
        renameDlg.open()
        renameField.forceActiveFocus()
    }

    function commitRename() {
        if (!conversation)
            return false
        const ok = conversation.renameSession(dlg.renameTargetId, renameField.text)
        if (!ok)
            return false
        dlg.renameOpen = false
        renameDlg.close()
        return true
    }

    function askDelete(id, title, count) {
        dlg.deleteTargetId = id || ""
        dlg.deleteTargetTitle = title || ""
        dlg.deleteTargetCount = count || 0
        deleteConfirm.open()
    }

    function confirmDelete() {
        if (!conversation)
            return false
        const ok = conversation.deleteSession(dlg.deleteTargetId)
        if (ok) {
            dlg.deleteTargetId = ""
            dlg.deleteTargetTitle = ""
            dlg.deleteTargetCount = 0
            dlg.renameOpen = false
        }
        return ok
    }

    function countLabel(n) {
        return (n || 0) > 0 ? tr.id("#000495").arg(n) : tr.id("#000494")
    }

    background: Rectangle {
        color: theme.surfaceCard
        border.width: theme.borderWidthCard
        border.color: theme.borderCard
    }

    contentItem: Item {
        // 顶部：标题 + 关闭
        Item {
            id: head
            anchors.left: parent.left
            anchors.right: parent.right
            anchors.top: parent.top
            anchors.leftMargin: theme.spaceLg
            anchors.rightMargin: theme.spaceLg
            anchors.topMargin: theme.spaceLg
            height: dlg.headH

            Text {
                anchors.left: parent.left
                anchors.verticalCenter: parent.verticalCenter
                text: tr.id("#000490")
                font.pixelSize: theme.fontSection
                font.weight: Font.Medium
                color: theme.inkPrimary
            }

            Item {
                id: closeHit
                anchors.right: parent.right
                anchors.verticalCenter: parent.verticalCenter
                width: closeText.implicitWidth + 16
                height: theme.controlHeightSm

                Rectangle {
                    anchors.fill: parent
                    radius: theme.radiusSmall
                    color: closeMouse.containsMouse ? theme.hoverOverlay : "transparent"
                }
                Text {
                    id: closeText
                    anchors.centerIn: parent
                    text: tr.id("#000485")
                    font.pixelSize: theme.fontBody
                    color: theme.inkSecondary
                }
                MouseArea {
                    id: closeMouse
                    anchors.fill: parent
                    hoverEnabled: true
                    cursorShape: Qt.PointingHandCursor
                    onClicked: dlg.close()
                }
            }
        }

        // 新建会话
        PrimaryButton {
            id: newBtn
            objectName: "chatSessionNew"
            anchors.left: parent.left
            anchors.right: parent.right
            anchors.top: head.bottom
            anchors.leftMargin: theme.spaceLg
            anchors.rightMargin: theme.spaceLg
            anchors.topMargin: theme.spaceMd
            text: tr.id("#000491")
            onClicked: dlg.createNewSession()
        }

        // 搜索框
        FormField {
            id: searchField
            objectName: "chatSessionSearch"
            anchors.left: parent.left
            anchors.right: parent.right
            anchors.top: newBtn.bottom
            anchors.leftMargin: theme.spaceLg
            anchors.rightMargin: theme.spaceLg
            anchors.topMargin: theme.spaceSm
            placeholderText: tr.id("#000492")
            onTextChanged: dlg.runSearch(text)
            onAccepted: dlg.runSearch(text)
        }

        // 搜索命中数
        Text {
            id: resultLine
            objectName: "chatSessionResultLine"
            anchors.left: parent.left
            anchors.right: parent.right
            anchors.top: searchField.bottom
            anchors.leftMargin: theme.spaceLg
            anchors.rightMargin: theme.spaceLg
            anchors.topMargin: theme.spaceSm
            height: visible ? implicitHeight : 0
            visible: dlg.searching
            text: tr.id("#000508").arg(dlg.searchResults.length)
            font.pixelSize: theme.fontHint
            color: theme.inkTertiary
        }

        // 空态 / 无匹配提示
        Text {
            id: emptyLine
            objectName: "chatSessionEmpty"
            anchors.left: parent.left
            anchors.right: parent.right
            anchors.top: resultLine.bottom
            anchors.leftMargin: theme.spaceLg
            anchors.rightMargin: theme.spaceLg
            anchors.topMargin: theme.spaceLg
            visible: dlg.emptyState
            text: dlg.emptyText
            font.pixelSize: theme.fontBody
            color: theme.inkTertiary
            wrapMode: Text.Wrap
        }

        // 会话列表（共享 ScrollArea：统一滚动条/边界/滚轮，D-90）
        ScrollArea {
            id: listScroll
            objectName: "chatSessionList"
            anchors.left: parent.left
            anchors.right: parent.right
            anchors.top: emptyLine.visible ? emptyLine.bottom : resultLine.bottom
            anchors.bottom: parent.bottom
            anchors.leftMargin: theme.spaceMd
            anchors.rightMargin: theme.spaceMd
            anchors.topMargin: theme.spaceSm
            anchors.bottomMargin: theme.spaceLg
            spacing: 4
            visible: !dlg.emptyState

            Repeater {
                model: dlg.searching ? dlg.searchResults : dlg.items
                delegate: Rectangle {
                    id: sessRow
                    width: listScroll.width
                    height: dlg.rowH
                    radius: theme.radiusSmall
                    color: (modelData.id === dlg.activeId) ? theme.accentSoft
                         : rowHover.hovered ? theme.btnSecondaryHover : "transparent"

                    HoverHandler {
                        id: rowHover
                        cursorShape: Qt.PointingHandCursor
                    }

                    Rectangle {
                        id: activeBar
                        visible: modelData.id === dlg.activeId
                        anchors.left: parent.left
                        anchors.verticalCenter: parent.verticalCenter
                        width: 3
                        height: 28
                        radius: width / 2
                        color: theme.accent
                    }

                    // 整行点击：切换会话（声明在动作按钮之前 → 位于下层，不抢「重命名/删除」的点击）
                    MouseArea {
                        anchors.fill: parent
                        hoverEnabled: true
                        cursorShape: Qt.PointingHandCursor
                        onClicked: dlg.pickSession(modelData.id,
                                                   modelData.firstIndex === undefined
                                                   ? -1 : modelData.firstIndex)
                    }

                    Column {
                        anchors.left: parent.left
                        anchors.leftMargin: 10
                        anchors.right: rowActions.left
                        anchors.rightMargin: 4
                        anchors.verticalCenter: parent.verticalCenter
                        spacing: 2

                        Text {
                            width: parent.width
                            text: modelData.title || ""
                            font.pixelSize: theme.fontBody
                            font.weight: modelData.id === dlg.activeId ? Font.Medium : Font.Normal
                            color: theme.inkPrimary
                            elide: Text.ElideRight
                        }
                        Row {
                            spacing: 6
                            Text {
                                visible: modelData.id === dlg.activeId
                                text: tr.id("#000504")
                                font.pixelSize: theme.fontHint
                                color: theme.accent
                            }
                            Text {
                                text: dlg.countLabel(modelData.count)
                                font.pixelSize: theme.fontHint
                                color: theme.inkTertiary
                            }
                            Text {
                                text: modelData.updatedLabel || ""
                                font.pixelSize: theme.fontHint
                                color: theme.inkTertiary
                                visible: (modelData.updatedLabel || "").length > 0
                            }
                            Text {
                                text: tr.id("#000509")
                                font.pixelSize: theme.fontHint
                                color: theme.accent
                                visible: dlg.searching && modelData.titleMatch === true
                            }
                        }
                        Text {
                            width: parent.width
                            visible: dlg.searching && (modelData.snippet || "").length > 0
                            text: modelData.snippet || ""
                            font.pixelSize: theme.fontHint
                            color: theme.inkSecondary
                            elide: Text.ElideRight
                        }
                    }

                    Row {
                        id: rowActions
                        anchors.right: parent.right
                        anchors.rightMargin: 8
                        anchors.verticalCenter: parent.verticalCenter
                        spacing: 2

                        Item {
                            width: renameTxt.implicitWidth + 10
                            height: 24

                            Text {
                                id: renameTxt
                                anchors.centerIn: parent
                                text: tr.id("#000497")
                                font.pixelSize: theme.fontHint
                                color: renameArea.containsMouse ? theme.accent : theme.inkSecondary
                            }
                            MouseArea {
                                id: renameArea
                                anchors.fill: parent
                                hoverEnabled: true
                                cursorShape: Qt.PointingHandCursor
                                onClicked: dlg.openRename(modelData.id, modelData.title || "")
                            }
                        }
                        Item {
                            width: delTxt.implicitWidth + 10
                            height: 24

                            Text {
                                id: delTxt
                                anchors.centerIn: parent
                                text: tr.id("#000498")
                                font.pixelSize: theme.fontHint
                                color: delArea.containsMouse ? theme.hintErrorText : theme.inkSecondary
                            }
                            MouseArea {
                                id: delArea
                                anchors.fill: parent
                                hoverEnabled: true
                                cursorShape: Qt.PointingHandCursor
                                onClicked: dlg.askDelete(modelData.id, modelData.title || "",
                                                         modelData.count || 0)
                            }
                        }
                    }
                }
            }
        }
    }

    // 重命名弹窗（小 modal）
    Popup {
        id: renameDlg
        objectName: "chatSessionRenameDialog"
        ThemeTokens { id: theme2 }
        width: 320
        height: 188
        padding: theme2.spaceXl
        modal: true
        closePolicy: Popup.CloseOnEscape
        parent: Overlay.overlay
        anchors.centerIn: Overlay.overlay

        onClosed: {
            if (dlg.renameOpen) {
                dlg.renameOpen = false
                dlg.renameTargetId = ""
            }
        }

        background: Rectangle {
            radius: theme2.radiusCardSpec
            color: theme2.surfaceCard
            border.width: theme2.borderWidthCard
            border.color: theme2.borderCard
        }

        contentItem: ColumnLayout {
            spacing: theme2.spaceMd

            Text {
                Layout.fillWidth: true
                text: tr.id("#000499")
                font.pixelSize: theme2.fontSection
                font.weight: Font.Medium
                color: theme2.inkPrimary
            }
            FormField {
                id: renameField
                objectName: "chatSessionRenameField"
                Layout.fillWidth: true
                Layout.preferredHeight: dlg.fieldH
                placeholderText: tr.id("#000500")
                onAccepted: dlg.commitRename()
            }
            RowLayout {
                Layout.fillWidth: true
                spacing: theme2.spaceSm

                Item { Layout.fillWidth: true }

                SecondaryButton {
                    objectName: "chatSessionRenameCancel"
                    Layout.preferredWidth: 80
                    text: tr.id("#000002")
                    onClicked: renameDlg.close()
                }
                PrimaryButton {
                    objectName: "chatSessionRenameSave"
                    Layout.preferredWidth: 80
                    text: tr.id("#000501")
                    onClicked: dlg.commitRename()
                }
            }
        }
    }

    // 删除确认（共享 ConfirmDialog：破坏性操作二次确认）
    ConfirmDialog {
        id: deleteConfirm
        objectName: "chatSessionDeleteConfirm"
        title: tr.id("#000502")
        message: tr.id("#000503")
        confirmText: tr.id("#000498")
        cancelText: tr.id("#000002")
        danger: true
        onConfirmed: dlg.confirmDelete()
        onCancelled: {}
    }
}
