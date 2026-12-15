import QtQuick 2.15
import QtQuick.Layouts 1.15
import QtQuick.Controls 2.15
// 目录导入：pages/ 是子目录，进不来父目录的类型（ThemeTokens 等）。
// 用相对目录 import 把上一层挂进来——这是 QML 的标准做法，
// 比为每个页面复制一份 ThemeTokens 或改成绝对模块名都更可靠。
import ".."

// 对话页（T-286 外壳版）
//
// ── 与旧 ChatPanel.qml 的关系 ───────────────────────────────────────
// ChatPanel.qml 是独立窗口（982 行，27 个 objectName 是 E14 断言的定位契约）。
// 本页是**嵌入式**重新实现，只覆盖「看着能聊」这条主路径：
// 消息列表 + 输入框 + 发送/停止。
//
// 为什么不直接把 ChatPanel 塞进来：它是 Window（带自己的标题栏、拖拽、
// 最小化按钮），与外壳的导航栏重复，且它的 27 个 objectName 断言全部
// 基于「它是独立窗口」这一前提。硬塞会让两套断言互相打架。
//
// 迁移路径：T-287 起把 ChatPanel 的能力（发图、重试、清空、滚动跟随）
// 逐条搬进本页，搬完再删 ChatPanel.qml。当前先把主路径跑通。
Item {
    id: page

    // conversation 由 C++ 注入（ConversationExtension）
    ThemeTokens { id: theme }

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
                text: qsTr("对话")
                font.pixelSize: theme.fontPageTitle
                font.bold: true
                color: theme.textPrimary
            }

            // 模型标识放在页头右侧：用户需要随时知道「现在用的是哪个模型」，
            // 藏在设置里会让人怀疑「我配的模型生效了吗」。
            Text {
                anchors.right: parent.right
                anchors.verticalCenter: parent.verticalCenter
                text: conversation && conversation.configured
                      ? (conversation.usingDefault ? qsTr("默认通道 · ") + conversation.defaultModel
                                                   : conversation.apiModel)
                      : qsTr("未配置模型")
                font.pixelSize: theme.fontHint
                color: conversation && conversation.configured ? theme.textSecondary : theme.warning
            }
        }

        Rectangle {
            Layout.fillWidth: true
            Layout.preferredHeight: 1
            Layout.leftMargin: 24
            Layout.rightMargin: 24
            color: theme.cardBorder
        }

        // ---- 消息区 ----
        ListView {
            id: msgList
            objectName: "msgList"
            Layout.fillWidth: true
            Layout.fillHeight: true
            Layout.leftMargin: 24
            Layout.rightMargin: 24
            Layout.topMargin: 12
            clip: true
            spacing: 12
            model: conversation ? conversation.messages : []

            // 停留在底部时跟随新消息；用户上翻阅读时不打断。
            // 判据用 atYEnd 而不是「新消息到达就滚」——后者会把正在
            // 回翻历史的用户硬拽回底部，是很烦人的体验。
            onCountChanged: if (atYEnd) positionViewAtEnd()
            Component.onCompleted: positionViewAtEnd()

            delegate: Item {
                width: msgList.width
                // 行高必须容纳气泡（旧 ChatPanel 的 E14 契约同理）。
                // ⚠ 读的是 bubble.height 这个**结果值**，不是 implicitHeight——
                // 见下面气泡的说明，用 implicit 会成环。
                height: bubble.height

                Rectangle {
                    id: bubble
                    // 用户消息靠右、助手消息靠左（对话类界面通用约定）
                    readonly property bool isUser: modelData.role === "user"
                    // 气泡最宽占列宽的 72%：再宽会失去"谁在说话"的左右暗示。
                    readonly property real maxBubbleW: msgList.width * 0.72
                    // 文字可用宽度。**这是唯一一处算宽度的地方**（单向）。
                    readonly property real textW: Math.min(maxBubbleW - 28,
                                                           bubbleText.implicitWidth)

                    x: isUser ? parent.width - width : 0
                    width: textW + 28
                    height: bubbleText.implicitHeight + 24
                    radius: theme.radiusMedium
                    color: isUser ? theme.accentSoft : theme.cardBg
                    border.width: isUser ? 0 : 1
                    border.color: theme.cardBorder

                    // ⚠⚠ 这里**绝不能**写 anchors.fill: parent。
                    // 那会让 bubbleText.implicitWidth 依赖 bubble.width，
                    // 而 bubble.width 又依赖 bubbleText.implicitWidth →
                    // QML 检测到循环绑定后**静默放弃整条绑定**，delegate 高度
                    // 随之算错，结果就是界面上所有消息叠在同一点（T-286 实测
                    // 真图才发现；11 项断言全绿，因为它们不检查像素）。
                    // 与 T-280 的「160×160 透明方块」是同一类坑。
                    //
                    // 正确写法：width 由 textW 给定（单向），height 读 implicitHeight
                    // （它对 width 有依赖，但方向是 width→height，不成环）。
                    Text {
                        id: bubbleText
                        x: 14
                        y: 12
                        width: bubble.textW
                        text: modelData.content
                        textFormat: Text.PlainText
                        wrapMode: Text.Wrap
                        font.pixelSize: theme.fontBody
                        color: theme.textPrimary
                        lineHeight: 1.5
                    }
                }
            }
        }

        // 流式增量：正在生成的文字单独显示，不塞进 messages
        // （塞进去会让「已完成的对话」和「正在说的话」混在一起，
        //  一旦中断就分不清哪句是最终结果）。
        Item {
            Layout.fillWidth: true
            Layout.preferredHeight: conversation && conversation.streamingText !== "" ? 44 : 0
            visible: Layout.preferredHeight > 0
            Layout.leftMargin: 24
            Layout.rightMargin: 24

            Text {
                anchors.left: parent.left
                anchors.verticalCenter: parent.verticalCenter
                text: conversation ? conversation.streamingText : ""
                font.pixelSize: theme.fontBody
                color: theme.textSecondary
            }
        }

        // ---- 输入区 ----
        Rectangle {
            Layout.fillWidth: true
            Layout.preferredHeight: 96
            Layout.margins: 16
            radius: theme.radiusMedium
            color: theme.cardBg
            border.width: 1
            border.color: inputArea.activeFocus ? theme.fieldBorderFocus : theme.fieldBorder

            TextArea {
                id: inputArea
                objectName: "chatInput"
                anchors.fill: parent
                anchors.margins: 12
                anchors.rightMargin: 96
                placeholderText: qsTr("说点什么…  Enter 发送 / Shift+Enter 换行")
                font.pixelSize: theme.fontBody
                color: theme.fieldText
                wrapMode: TextArea.Wrap
                background: Item {}

                // Enter 发送、Shift+Enter 换行：这是聊天输入框的默认预期。
                // 用 Keys 而不是 onAccepted：TextArea 的 accepted 只在单行模式下触发。
                Keys.onPressed: function(ev) {
                    if (ev.key === Qt.Key_Return || ev.key === Qt.Key_Enter) {
                        if (ev.modifiers & Qt.ShiftModifier) return   // 让 TextArea 自己插入换行
                        ev.accepted = true
                        page.send()
                    }
                }
            }

            // 发送 / 停止 二合一：忙碌时同一个位置变成「停止」。
            // 分开两个按钮会让用户在生成过程中犹豫该点哪个。
            Rectangle {
                id: sendBtn
                anchors.right: parent.right
                anchors.bottom: parent.bottom
                anchors.margins: 12
                width: 68
                height: 32
                radius: theme.radiusSmall
                color: sendHover.hovered ? theme.accentHover : theme.accent
                opacity: inputArea.text.trim() !== "" || (conversation && conversation.busy) ? 1.0 : 0.45

                HoverHandler { id: sendHover; cursorShape: Qt.PointingHandCursor }

                // T-917：图标 + 文字。原来是纯文字"发送"，加图标是因为
                // 这是整个界面唯一的主动作（primary action），按 Material 与
                // Windows 11 的惯例都带图形。忙碌态换成"停止"文字并隐藏图标——
                // 停止没有对应字形（设计稿只给了 24 个），且"停止"二字已经够清楚。
                Row {
                    anchors.centerIn: parent
                    spacing: 6

                    IconGlyph {
                        anchors.verticalCenter: parent.verticalCenter
                        name: "action-send"
                        size: 14
                        color: theme.textOnAccent
                        visible: !(conversation && conversation.busy)
                    }
                    Text {
                        anchors.verticalCenter: parent.verticalCenter
                        text: conversation && conversation.busy ? qsTr("停止") : qsTr("发送")
                        font.pixelSize: theme.fontOption
                        color: theme.textOnAccent
                    }
                }

                MouseArea {
                    anchors.fill: parent
                    cursorShape: Qt.PointingHandCursor
                    onClicked: {
                        if (!conversation) return
                        if (conversation.busy) conversation.cancel()
                        else page.send()
                    }
                }
            }
        }
    }

    function send() {
        if (!conversation) return
        const text = inputArea.text.trim()
        if (text === "" || conversation.busy) return
        if (conversation.sendMessage(text)) {
            inputArea.text = ""
        }
    }
}