import QtQuick 2.15
import QtQuick.Window 2.15
import QtQuick.Controls 2.15
import QtQuick.Layouts 1.15

// AI 对话卡片（D-19 / T-206）：点击宠物弹出的侧边对话窗口。
// 视图层：只展示 conversation 扩展的状态并转发输入，全部逻辑在 C++（ConversationExtension）。
// 逐字输出 = 绑定 streamingText；回复期间显示"正在输入"光标动画。
Window {
    id: chatPanel
    objectName: "chatPanel"

    // conversation 来自 C++ context property（main.cpp 注入）
    width: 340
    height: 440
    minimumWidth: 280
    minimumHeight: 320
    title: "和灵宠聊聊"
    color: "#FFFFFF"
    flags: Qt.Window | Qt.WindowTitleHint | Qt.WindowCloseButtonHint | Qt.WindowStaysOnTopHint

    // Esc 关闭
    Shortcut { sequence: "Esc"; onActivated: chatPanel.close() }

    // 主题令牌
    ThemeTokens { id: theme }

    ColumnLayout {
        anchors.fill: parent
        anchors.margins: 12
        spacing: 8

        // ---- 消息流 ----
        ScrollView {
            objectName: "chatScroll"
            Layout.fillWidth: true
            Layout.fillHeight: true
            clip: true

            ListView {
                objectName: "chatList"
                anchors.fill: parent
                spacing: 6
                model: conversation ? conversation.messages : []
                // 新消息到达时自动滚到底部
                onCountChanged: positionViewAtEnd()
                onHeightChanged: positionViewAtEnd()

                delegate: Item {
                    width: ListView.view.width
                    height: bubble.implicitHeight + 8

                    // 三种消息样式：用户右对齐（品牌色）/ 助手左对齐（浅灰）/ 流式临时气泡
                    readonly property bool mine: modelData.role === "user"

                    Rectangle {
                        id: bubble
                        anchors.right: mine ? parent.right : undefined
                        anchors.left: mine ? undefined : parent.left
                        width: Math.min(implicitWidth, ListView.view.width * 0.82)
                        height: implicitHeight
                        radius: 10
                        color: mine ? "#E8833A" : "#F3F4F6"
                        // 用户气泡的小尾巴省略（简化）；助手气泡左侧留视觉锚点
                        Rectangle {
                            visible: !mine
                            width: 6; height: 6; radius: 3
                            color: "#E8833A"
                            anchors.left: parent.left
                            anchors.leftMargin: 8
                            anchors.top: parent.top
                            anchors.topMargin: 8
                            z: 1
                        }
                        Text {
                            anchors.fill: parent
                            anchors.margins: 8
                            text: modelData.content
                            textFormat: TextEdit.PlainText
                            wrapMode: TextEdit.Wrap
                            font.pixelSize: theme.fontBody
                            color: mine ? "#FFFFFF" : theme.textPrimary
                        }
                    }
                }

                // 流式回复中的临时气泡（不进入 model，直到完成）
                footer: Item {
                    width: ListView.view.width
                    height: conversation && (conversation.busy || conversation.streamingText.length > 0)
                           ? streamingBubble.implicitHeight + 8 : 0
                    visible: height > 0

                    Rectangle {
                        id: streamingBubble
                        anchors.left: parent.left
                        width: Math.min(implicitWidth, parent.width * 0.82)
                        height: implicitHeight
                        radius: 10
                        color: "#F3F4F6"
                        Text {
                            anchors.fill: parent
                            anchors.margins: 8
                            text: (conversation ? conversation.streamingText : "") + (conversation && conversation.busy ? "▍" : "")
                            wrapMode: TextEdit.Wrap
                            font.pixelSize: theme.fontBody
                            color: theme.textPrimary
                        }
                    }
                }
            }
        }

        // ---- 错误提示 ----
        Text {
            objectName: "chatError"
            Layout.fillWidth: true
            visible: conversation && conversation.lastError.length > 0
            text: conversation ? conversation.lastError : ""
            color: "#D96C6C"
            font.pixelSize: theme.fontCaption
            wrapMode: TextEdit.Wrap
        }

        // ---- 输入区 ----
        RowLayout {
            objectName: "chatInputRow"
            Layout.fillWidth: true
            spacing: 8

            TextField {
                objectName: "chatInput"
                Layout.fillWidth: true
                placeholderText: conversation && conversation.configured
                                  ? "跟灵宠说点什么…（Enter 发送）" : "尚未配置 AI 接口，请先在设置里填写"
                enabled: conversation && conversation.configured && !conversation.busy
                onAccepted: {
                    if (conversation && text.length > 0) {
                        conversation.sendMessage(text)
                        text = ""
                    }
                }
            }

            Button {
                objectName: "chatSend"
                text: "发送"
                enabled: conversation && conversation.configured && !conversation.busy
                       && chatInput.text.length > 0
                onClicked: {
                    conversation.sendMessage(chatInput.text)
                    chatInput.text = ""
                }
            }

            Button {
                objectName: "chatCancel"
                text: "停止"
                visible: conversation && conversation.busy
                onClicked: conversation.cancel()
            }
        }
    }
}
