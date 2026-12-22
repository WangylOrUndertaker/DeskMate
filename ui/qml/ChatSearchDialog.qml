import QtQuick 2.15
import QtQuick.Controls 2.15
import QtQuick.Layouts 1.15

// 对话搜索弹窗（T-916 / D-117）——独立 modal 窗口：关键词 + 日期区间筛选，
// 点击结果 → 关闭并让对话页定位到该消息（signal searchActivated(historyIndex)）。
//
// 为什么做成独立组件而不是塞进 ChatPage.qml：
//   · ChatPage 已 1600+ 行，搜索的「输入区 + 结果列表 + 无结果/日期错误态」独立成块；
//   · 组件只做界面与调用（铁律 4）：真正的匹配/日期校验/摘要截取在 C++
//     ConversationExtension::searchMessages，定位扩窗在 revealMessage——
//     QML 不自己遍历历史（拿不到全量：分页窗口只给最近一段）。
//
// 用法（ChatPage.qml 实例化）：
//   ChatSearchDialog { id: chatSearchDialog; onSearchActivated: page.revealFromSearch(idx) }
//   chatSearchDialog.openDialog()   // 重置输入并打开
//
// ⚠ 尺寸给死值（T-969 教训）：不在 background 里由 contentItem 反推宽高，
//    否则 QML 解不开绑定环、静默缩成 12×12。
Popup {
    id: dlg

    ThemeTokens { id: theme }

    // conversation 是 C++ 注入的 context property（与 ChatPage.qml 同一份），
    // ⚠ 不要在这里声明同名 property——会遮住注入值（Mock 成 null，搜索永远无结果）。
    // 结果列表（searchMessages 返回的 results：{index, role, time, timeLabel, dateText, snippet}）
    property var results: []
    // 日期格式非法 / 起止颠倒
    property bool dateInvalid: false
    // 是否已执行过至少一次搜索（区分"还没搜"与"搜了没有结果"）
    property bool searched: false
    // 结果条数（C++ 诊断读数直接读 int，不去解析 JS 数组）
    readonly property int resultCount: dlg.results.length
    // 诊断读数：三项输入当前值（C++ 读 property，不遍历子对象）
    readonly property string keywordText: keywordField ? keywordField.text : ""
    readonly property string fromText: fromField ? fromField.text : ""
    readonly property string toText: toField ? toField.text : ""

    // 点击结果：带全量历史下标（ChatPage 据此 revealMessage/滚动/高亮）
    signal searchActivated(int msgIndex)

    readonly property int dlgW: 520
    readonly property int dlgH: 460
    readonly property int resultRowH: 56
    readonly property int resultListH: 236
    readonly property int fieldH: theme.fieldHeight

    width: dlgW
    height: dlgH
    padding: 0
    modal: true
    closePolicy: Popup.CloseOnEscape
    parent: Overlay.overlay
    anchors.centerIn: Overlay.overlay

    // 打开前重置状态（上次的搜索条件/结果不残留）
    function openDialog() {
        keywordField.text = ""
        fromField.text = ""
        toField.text = ""
        dlg.results = []
        dlg.dateInvalid = false
        dlg.searched = false
        open()
        keywordField.forceActiveFocus()
    }

    // 执行搜索：把三项输入交给 C++，拿回 results/dateInvalid。
    function runSearch() {
        if (!conversation)
            return
        const r = conversation.searchMessages(keywordField.text.trim(),
                                                  fromField.text.trim(),
                                                  toField.text.trim())
        dlg.dateInvalid = r && r.dateInvalid === true
        dlg.results = (r && r.results) ? r.results : []
        dlg.searched = true
    }

    // 测试钩子（AppShell 经 invokeMethod 调用）：写三项输入并立即搜索。
    function searchForTest(kw, fromD, toD) {
        keywordField.text = kw || ""
        fromField.text = fromD || ""
        toField.text = toD || ""
        runSearch()
    }

    function activateResult(i) {
        if (i < 0 || i >= dlg.results.length)
            return
        const msgIndex = dlg.results[i].index
        dlg.close()
        dlg.searchActivated(msgIndex)
    }

    // 回车 = 搜索（三个输入框都支持）
    function handleEnter(ev) {
        if (ev.key === Qt.Key_Return || ev.key === Qt.Key_Enter) {
            ev.accepted = true
            dlg.runSearch()
        }
    }

    background: Rectangle {
        radius: theme.radiusCardSpec
        color: theme.surfaceCard
        border.width: theme.borderWidthCard
        border.color: theme.borderCard
    }

    contentItem: Item {
        // 标题行 + 关闭
        Item {
            id: head
            anchors.left: parent.left
            anchors.right: parent.right
            anchors.top: parent.top
            anchors.leftMargin: theme.spaceXl
            anchors.rightMargin: theme.spaceXl
            anchors.topMargin: theme.spaceLg
            height: 28

            Text {
                anchors.left: parent.left
                anchors.verticalCenter: parent.verticalCenter
                text: tr.id("#000486")
                font.pixelSize: theme.fontSectionSpec
                font.weight: Font.Medium
                color: theme.inkPrimary
            }
            Text {
                anchors.right: closeHit.left
                anchors.rightMargin: theme.spaceSm
                anchors.verticalCenter: parent.verticalCenter
                visible: dlg.searched && !dlg.dateInvalid
                text: tr.id("#000487").arg(dlg.results.length)
                font.pixelSize: theme.fontHint
                color: theme.inkTertiary
            }
            // 关闭（「关闭」文字按钮，Esc 也可关）
            Item {
                id: closeHit
                anchors.right: parent.right
                anchors.verticalCenter: parent.verticalCenter
                width: closeText.implicitWidth + 16
                height: 28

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

        // 筛选区：关键词 + 起止日期 + 搜索按钮
        ColumnLayout {
            id: filterCol
            anchors.left: parent.left
            anchors.right: parent.right
            anchors.top: head.bottom
            anchors.leftMargin: theme.spaceXl
            anchors.rightMargin: theme.spaceXl
            anchors.topMargin: theme.spaceMd
            spacing: theme.spaceSm

            FormField {
                id: keywordField
                objectName: "chatSearchKeyword"
                Layout.fillWidth: true
                placeholderText: tr.id("#000476")
                onAccepted: dlg.runSearch()
                Keys.onPressed: function(ev) { dlg.handleEnter(ev) }
            }

            RowLayout {
                Layout.fillWidth: true
                spacing: theme.spaceSm

                FormField {
                    id: fromField
                    objectName: "chatSearchFrom"
                    Layout.fillWidth: true
                    Layout.preferredHeight: dlg.fieldH
                    placeholderText: tr.id("#000477")
                    onAccepted: dlg.runSearch()
                    Keys.onPressed: function(ev) { dlg.handleEnter(ev) }
                }
                FormField {
                    id: toField
                    objectName: "chatSearchTo"
                    Layout.fillWidth: true
                    Layout.preferredHeight: dlg.fieldH
                    placeholderText: tr.id("#000478")
                    onAccepted: dlg.runSearch()
                    Keys.onPressed: function(ev) { dlg.handleEnter(ev) }
                }
                PrimaryButton {
                    objectName: "chatSearchGo"
                    Layout.preferredWidth: 88
                    text: tr.id("#000479")
                    onClicked: dlg.runSearch()
                }
            }
        }

        // 错误/空态提示行（日期格式错误 / 无结果）
        Text {
            id: msgLine
            objectName: "chatSearchMsg"
            anchors.left: parent.left
            anchors.right: parent.right
            anchors.top: filterCol.bottom
            anchors.leftMargin: theme.spaceXl
            anchors.rightMargin: theme.spaceXl
            anchors.topMargin: theme.spaceSm
            height: visible ? implicitHeight : 0
            visible: dlg.dateInvalid || (dlg.searched && dlg.results.length === 0)
            text: dlg.dateInvalid ? tr.id("#000481") : tr.id("#000480")
            font.pixelSize: theme.fontHint
            color: dlg.dateInvalid ? theme.hintErrorText : theme.inkTertiary
            wrapMode: Text.Wrap
        }

        // 结果列表（共享 ScrollArea：统一滚动条/边界/滚轮，R9）
        ScrollArea {
            id: resultScroll
            objectName: "chatSearchResults"
            anchors.left: parent.left
            anchors.right: parent.right
            anchors.top: msgLine.bottom
            anchors.bottom: parent.bottom
            anchors.leftMargin: theme.spaceXl
            anchors.rightMargin: theme.spaceXl
            anchors.topMargin: theme.spaceSm
            anchors.bottomMargin: theme.spaceLg
            spacing: 2
            visible: dlg.results.length > 0

            Repeater {
                model: dlg.results
                delegate: Rectangle {
                    id: resultRow
                    width: resultScroll.width
                    height: dlg.resultRowH
                    radius: theme.radiusSmall
                    color: resHover.hovered ? theme.btnSecondaryHover : "transparent"

                    HoverHandler {
                        id: resHover
                        cursorShape: Qt.PointingHandCursor
                    }

                    Column {
                        anchors.left: parent.left
                        anchors.right: parent.right
                        anchors.leftMargin: 10
                        anchors.rightMargin: 10
                        anchors.verticalCenter: parent.verticalCenter
                        spacing: 2

                        Row {
                            spacing: 8
                            Text {
                                text: (modelData.timeLabel || "") + " " + (modelData.role === "user"
                                      ? tr.id("#000488") : tr.id("#000489"))
                                font.pixelSize: theme.fontHint
                                color: theme.inkTertiary
                            }
                            Text {
                                text: modelData.dateText || ""
                                font.pixelSize: theme.fontHint
                                color: theme.inkTertiary
                                visible: (modelData.dateText || "").length > 0
                            }
                        }
                        Text {
                            width: parent.width
                            text: modelData.snippet || ""
                            font.pixelSize: theme.fontBody
                            color: theme.textPrimary
                            elide: Text.ElideRight
                            maximumLineCount: 2
                            wrapMode: Text.Wrap
                        }
                    }

                    MouseArea {
                        anchors.fill: parent
                        cursorShape: Qt.PointingHandCursor
                        onClicked: dlg.activateResult(index)
                    }
                }
            }
        }
    }
}
