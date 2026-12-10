import QtQuick 2.15
import QtQuick.Window 2.15
import QtQuick.Controls 2.15
import QtQuick.Layouts 1.15

// AI 对话卡片（D-19 / T-206）：点击宠物弹出的侧边对话窗口。
// 视图层：只展示 conversation 扩展的状态并转发输入，全部逻辑在 C++（ConversationExtension）。
//
// 消息列表交互参考微信（T-912 / T-913）：
//   - 旧消息在上、新消息在下；消息不足一屏时整体贴底显示
//   - 停留在底部时，新消息与流式增量自动跟随；用户上翻阅读时不打断，并显示"回到最新"按钮
//   - 鼠标滚轮可上翻历史
//   - 输入框支持多行：Enter 发送、Shift+Enter 换行
Window {
    id: chatPanel
    objectName: "chatPanel"

    // conversation 来自 C++ context property（main.cpp 注入）
    width: 380
    height: 520
    minimumWidth: 300
    minimumHeight: 360
    title: "和灵宠聊聊"
    color: "#FFFFFF"
    flags: Qt.Window | Qt.WindowTitleHint | Qt.WindowCloseButtonHint | Qt.WindowMinimizeButtonHint | Qt.WindowStaysOnTopHint

    // Esc 关闭
    Shortcut { sequence: "Esc"; onActivated: chatPanel.close() }

    // 主题令牌
    ThemeTokens { id: theme }

    ColumnLayout {
        anchors.fill: parent
        anchors.margins: 12
        spacing: 8

        // ---- 工具栏（T-214：清空对话 / 最小化 / 关闭）----
        // 用户要求"窗口至少需要一个清空列表、最小化、关闭"：
        // 系统标题栏只有关闭按钮（且随 Windows 主题变化），这里给出三个常驻、明确的按钮。
        //
        // 布局坑（已踩）：Button 有默认 implicitWidth，若不显式限宽，三个按钮会同 RowLayout
        // 抢空间，把左边的标题挤成"和…"。必须给标题 Layout.fillWidth + 按钮固定宽度。
        RowLayout {
            objectName: "chatToolbar"
            Layout.fillWidth: true
            spacing: 6

            Text {
                objectName: "chatTitleText"
                Layout.fillWidth: true
                Layout.minimumWidth: 80
                text: "和灵宠聊聊"
                color: theme.textPrimary
                font.pixelSize: theme.fontBody
                font.bold: true
                elide: Text.ElideRight
            }
            Button {
                objectName: "chatClear"
                // 两段式确认：首次点击变成"确认清空"，4 秒内再点才真清空，避免误点清掉历史
                property bool armed: false
                text: armed ? "确认清空" : "清空"
                Layout.preferredWidth: armed ? 76 : 52
                flat: true
                padding: 6
                font.pixelSize: theme.fontCaption
                onClicked: {
                    if (armed) {
                        if (conversation)
                            conversation.clearHistory()
                        armed = false
                        chatClearArmTimer.stop()
                    } else {
                        armed = true
                        chatClearArmTimer.restart()
                    }
                }
                Timer {
                    id: chatClearArmTimer
                    interval: 4000
                    onTriggered: chatClear.armed = false
                }
            }
            Button {
                objectName: "chatMinimize"
                text: "—"
                Layout.preferredWidth: 32
                flat: true
                padding: 6
                onClicked: chatPanel.showMinimized()
            }
            Button {
                objectName: "chatClose"
                text: "✕"
                Layout.preferredWidth: 32
                flat: true
                padding: 6
                onClicked: chatPanel.close()
            }
        }

        // ---- 消息区 ----
        Item {
            objectName: "chatMessageArea"
            Layout.fillWidth: true
            Layout.fillHeight: true
            clip: true

            // 微信式消息列表（Flickable + Column 实现）：
            //   - 旧消息在上、新消息在下
            //   - 内容不足一屏时整体贴底：用 topMargin 在内容上方留出空白，并把 contentY 定位到 -topMargin
            //   - 超过一屏后 topMargin 为 0，正常滚动
            // 不用 ListView：其贴底所需的高度绑定会与 contentHeight 形成循环（QML 会告警）。
            Flickable {
                id: chatList
                objectName: "chatList"
                anchors.fill: parent
                // 右侧给滚动条留出位置，避免滚动条压在气泡上
                anchors.rightMargin: 6
                clip: true
                contentWidth: width
                contentHeight: messageColumn.height + 12
                // 内容不足一屏时，顶部补足空白 → 内容整体贴底
                topMargin: Math.max(0, height - contentHeight)

                // ---- 自动跟随最新消息 ----
                // follow=true：新内容到达时自动滚到最新；用户上翻后 follow=false，不再打断阅读。
                property bool follow: true

                function isAtBottom(): bool {
                    return contentY >= contentHeight - height - 2
                }
                function followToEnd() {
                    // 最新消息在底部：contentY 定位到内容末尾
                    contentY = contentHeight - height
                    follow = true
                }

                onContentHeightChanged: if (follow) followToEnd()
                onHeightChanged: if (follow) followToEnd()
                onMovementEnded: follow = contentHeight <= height || isAtBottom()
                // 用户拖动/滚轮上翻时暂停跟随（moving 期间不覆盖 follow，由 movementEnded 统一判定）
                onContentYChanged: {
                    if (!moving && contentHeight > height)
                        follow = isAtBottom()
                }
                Component.onCompleted: followToEnd()

                Column {
                    id: messageColumn
                    objectName: "messageColumn"
                    width: chatList.width
                    spacing: 10

                    // ---- 历史消息 ----
                    Repeater {
                        model: conversation ? conversation.messages : []
                        delegate: Item {
                            id: msgRoot
                            width: messageColumn.width
                            // 行高 = 气泡高度（旧版取 Rectangle 的 implicitHeight——它恒为 0，
                            // 导致每行只有 8px、气泡全部层叠）
                            height: bubble.height
                            readonly property bool mine: modelData.role === "user"

                            Rectangle {
                                id: bubble
                                anchors.top: parent.top
                                anchors.right: msgRoot.mine ? parent.right : undefined
                                anchors.left: msgRoot.mine ? undefined : parent.left
                                // 宽度由文字自然宽度决定，超过列表 80% 则换行
                                width: Math.min(bubbleText.implicitWidth + 28, messageColumn.width * 0.80)
                                // 高度取 Text 的实际排版高度（含换行后的多行）
                                height: bubbleText.paintedHeight + 20
                                radius: 10
                                color: msgRoot.mine ? theme.brandOrange : "#F3F4F6"

                                Text {
                                    id: bubbleText
                                    x: 14
                                    y: 10
                                    width: parent.width - 28
                                    text: modelData.content
                                    textFormat: TextEdit.PlainText
                                    wrapMode: TextEdit.Wrap
                                    font.pixelSize: theme.fontBody
                                    color: msgRoot.mine ? "#FFFFFF" : theme.textPrimary
                                }
                            }
                        }
                    }

                    // ---- 流式回复的临时气泡（完成前不进入 model，完成后转为正式消息）----
                    Item {
                        objectName: "chatStreamingFooter"
                        width: messageColumn.width
                        height: visible ? streamingBubble.height : 0
                        visible: conversation && (conversation.busy || conversation.streamingText.length > 0)

                        Rectangle {
                            id: streamingBubble
                            anchors.left: parent.left
                            anchors.top: parent.top
                            width: Math.min(streamingText.implicitWidth + 28, messageColumn.width * 0.80)
                            height: streamingText.paintedHeight + 20
                            radius: 10
                            color: "#F3F4F6"

                            Text {
                                id: streamingText
                                x: 14
                                y: 10
                                width: parent.width - 28
                                text: (conversation ? conversation.streamingText : "") + (conversation && conversation.busy ? " ▍" : "")
                                textFormat: TextEdit.PlainText
                                wrapMode: TextEdit.Wrap
                                font.pixelSize: theme.fontBody
                                color: theme.textPrimary
                            }
                        }
                    }
                }

                // 竖向滚动条
                ScrollBar.vertical: ScrollBar {
                    objectName: "chatVBar"
                    policy: ScrollBar.AsNeeded
                }
            }

            // 空状态引导
            Text {
                objectName: "chatEmptyHint"
                anchors.centerIn: parent
                visible: messageColumn.children.length === 0
                text: "有什么想聊的，直接在下面输入就好～"
                color: theme.textSecondary
                font.pixelSize: theme.fontBody
            }

            // "回到最新"：用户上翻离开底部时出现
            Button {
                objectName: "chatJumpLatest"
                anchors.horizontalCenter: parent.horizontalCenter
                anchors.bottom: parent.bottom
                anchors.bottomMargin: 8
                visible: messageColumn.children.length > 0 && !chatList.follow
                text: "↓ 回到最新消息"
                z: 5
                // 半透明底 + 圆角：浮在消息上方时不遮挡阅读
                background: Rectangle {
                    radius: 14
                    color: "#E8833A"
                    opacity: 0.92
                }
                contentItem: Text {
                    text: parent.text
                    color: "#FFFFFF"
                    font.pixelSize: theme.fontCaption
                    horizontalAlignment: Text.AlignHCenter
                    verticalAlignment: Text.AlignVCenter
                }
                padding: 6
                onClicked: chatList.followToEnd()
            }
        }

        // ---- 通道提示：使用内置免费通道时如实告知（用户有权知道对话发往哪里）----
        Text {
            objectName: "chatDefaultChannelHint"
            Layout.fillWidth: true
            visible: conversation !== null && conversation.usingDefault
            text: "由内置免费通道提供回复 · 可在设置里换成自己的接口"
            color: theme.textSecondary
            font.pixelSize: theme.fontCaption
        }

        // ---- 状态行：发送中 / 错误，让用户清楚知道当前卡在哪一步 ----
        Text {
            objectName: "chatStatus"
            Layout.fillWidth: true
            visible: conversation && (conversation.busy || conversation.lastError.length > 0)
            text: {
                if (!conversation)
                    return ""
                if (conversation.busy)
                    return conversation.fallbackUsed
                            ? "⏳ 主通道额度已用尽，已切换备用通道，正在思考…"
                            : "⏳ 已发送，灵宠正在思考…"
                if (conversation.lastError.length > 0)
                    return "⚠ " + conversation.lastError
                return ""
            }
            color: conversation && conversation.busy ? theme.textSecondary : theme.error
            font.pixelSize: theme.fontCaption
            wrapMode: TextEdit.Wrap
        }

        // ---- 输入区 ----
        RowLayout {
            objectName: "chatInputRow"
            Layout.fillWidth: true
            spacing: 8

            // 多行输入框：高度随内容增长（最多约 5 行），超出后内部滚动
            ScrollView {
                id: inputScroll
                objectName: "chatInputScroll"
                Layout.fillWidth: true
                Layout.preferredHeight: Math.min(chatInput.implicitHeight + 8, 110)
                Layout.alignment: Qt.AlignBottom

                TextArea {
                    id: chatInput
                    objectName: "chatInput"
                    width: inputScroll.width
                    placeholderText: "跟灵宠说点什么…（Enter 发送，Shift+Enter 换行）"
                    selectByMouse: true
                    wrapMode: TextEdit.Wrap
                    font.pixelSize: theme.fontBody
                    leftPadding: 8
                    rightPadding: 8
                    topPadding: 6
                    bottomPadding: 6
                    background: Rectangle {
                        color: "#F7F8FA"
                        radius: theme.radiusSmall
                        border.color: chatInput.activeFocus ? theme.brandOrange : theme.divider
                    }

                    // Enter 发送 / Shift+Enter（或 Ctrl+Enter）换行
                    Keys.onReturnPressed: {
                        if ((event.modifiers & Qt.ShiftModifier) || (event.modifiers & Qt.ControlModifier)) {
                            chatInput.insert(chatInput.cursorPosition, "\n")
                            event.accepted = true
                            return
                        }
                        if (text.length > 0 && conversation && conversation.sendMessage(text))
                            text = ""
                        event.accepted = true
                    }
                    Keys.onEnterPressed: {
                        if ((event.modifiers & Qt.ShiftModifier) || (event.modifiers & Qt.ControlModifier)) {
                            chatInput.insert(chatInput.cursorPosition, "\n")
                            event.accepted = true
                            return
                        }
                        if (text.length > 0 && conversation && conversation.sendMessage(text))
                            text = ""
                        event.accepted = true
                    }
                }
            }

            ColumnLayout {
                spacing: 4
                Layout.alignment: Qt.AlignBottom
                Button {
                    objectName: "chatSend"
                    text: "发送"
                    enabled: conversation && conversation.configured && !conversation.busy
                           && chatInput.text.length > 0
                    onClicked: {
                        if (conversation.sendMessage(chatInput.text))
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
}
