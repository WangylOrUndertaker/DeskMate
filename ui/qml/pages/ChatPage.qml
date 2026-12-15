import QtQuick 2.15
import QtQuick.Layouts 1.15
import QtQuick.Controls 2.15
// 目录导入：pages/ 是子目录，进不来父目录的类型（ThemeTokens 等）。
// 用相对目录 import 把上一层挂进来——这是 QML 的标准做法，
// 比为每个页面复制一份 ThemeTokens 或改成绝对模块名都更可靠。
import ".."

// 对话页（T-286 外壳版；T-923 去掉重复页头 + 补响应态）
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
// ── T-923：删掉重复的页头 ────────────────────────────────────────────
// 原页头写着「对话」两个大字，而左侧导航当前选中的也是「对话」——
// 同一个信息说两遍，用户明确指出「右侧不需要重复左边什么」。
// 但页头这一行不能整个删掉：它右侧挂着**模型标识**
//（「默认通道 · openai」/「未配置模型」），那是必须保留的信息。
// 所以行高保留、只删标题文字，把右侧信息改成左对齐的「次级信息行」。
//
// ── T-923：为什么必须有「正在响应」提示 ──────────────────────────────
// 用户原话：「我们在聊天界面发送消息，对面没回复了，也没有对方正在相应中的提示」。
// 两层问题都要修：
//   ① 真正的无回复：见下方 errorBar——`lastError` 之前**根本没被渲染**，
//      发不出去时界面上什么都不显示（只有已废弃的 ChatPanel.qml 渲染过它）。
//   ② 缺反馈：请求发出到首个字符到达之间有 1~3 秒空窗，期间界面毫无变化，
//      用户无法区分"在等"和"死了"。补一个脉动的三点指示器。
Item {
    id: page

    // conversation 由 C++ 注入（ConversationExtension）
    ThemeTokens { id: theme }

    ColumnLayout {
        anchors.fill: parent
        spacing: 0

        // ---- 信息行（原页头，T-923 去掉了与导航重复的标题）----
        Item {
            Layout.fillWidth: true
            Layout.preferredHeight: 40
            Layout.leftMargin: 20
            Layout.rightMargin: 20

            // 模型标识：用户需要随时知道「现在用的是哪个模型」，
            // 藏在设置里会让人怀疑「我配的模型生效了吗」。
            Text {
                id: modelHint
                anchors.left: parent.left
                anchors.verticalCenter: parent.verticalCenter
                text: conversation && conversation.configured
                      ? (conversation.usingDefault
                         ? qsTr("默认通道 · ") + conversation.defaultModel
                         : conversation.apiModel)
                      : qsTr("未配置模型")
                font.pixelSize: theme.fontHint
                color: conversation && conversation.configured
                       ? theme.inkTertiary : theme.warning
            }
        }

        // ---- 错误条（T-923 新增）----
        // 为什么必须有：`ConversationExtension` 在发不出去时会设 `lastError`
        // 并发 `errorChanged`，但**主窗这条链路上没有任何 QML 读它**——
        // 用户点了发送，界面上什么都不发生，看起来就是"对面没回复"。
        // 实测触发条件很常见：开过「使用自定义接口」但地址没填 → customEnabled=true
        // 而 baseUrl 为空 → isConfigured() 为假 → 直接 return false，一个字节都没发。
        Rectangle {
            Layout.fillWidth: true
            Layout.leftMargin: 20
            Layout.rightMargin: 20
            Layout.bottomMargin: 8
            Layout.preferredHeight: errText.implicitHeight + 20
            visible: errText.text.length > 0
            radius: theme.radiusControlSpec
            color: theme.hintErrorBg
            border.width: 1
            border.color: theme.hintErrorBorder

            Text {
                id: errText
                anchors.fill: parent
                anchors.margins: 10
                text: conversation ? conversation.lastError : ""
                font.pixelSize: theme.fontHint
                color: theme.hintErrorText
                wrapMode: Text.Wrap
                lineHeight: 1.4
            }
        }

        Rectangle {
            Layout.fillWidth: true
            Layout.preferredHeight: 1
            Layout.leftMargin: 20
            Layout.rightMargin: 20
            color: theme.cardBorder
        }

        // ---- 消息区 ----
        ListView {
            id: msgList
            objectName: "msgList"
            Layout.fillWidth: true
            Layout.fillHeight: true
            Layout.leftMargin: 20
            Layout.rightMargin: 20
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
                    // 气泡最宽占列宽的 78%（T-923：原 72%）。
                    // 72% 在 980 宽的窗口里只有约 500px，长回答会被切成
                    // 很多短行、右侧还空出一大片；78% 更接近主流聊天工具的手感。
                    // 不取更高：超过 80% 后气泡会顶到列表右边缘，"谁在说话"
                    // 的左右区分反而变弱。
                    readonly property real maxBubbleW: msgList.width * 0.78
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

        // ---- 正在响应 / 流式增量（T-923 重做）----
        // 原来只有一个裸 Text 显示 streamingText，长度 44、没有前缀，
        // 用户看不出"这是它正在说的话"还是"一条已完成的旧消息"。
        //
        // 现在三态：
        //   ① busy 且还没有任何增量 → 脉动三点 + 「正在响应…」
        //      ★ 这是用户明确要求补的那个提示。它填的是"发出去到首字到达"
        //        之间那 1~3 秒的空窗，没有它用户无法区分"在等"和"卡死"。
        //   ② 有增量 → 「正在响应…」+ 已生成的内容（逐字增长）
        //   ③ 都没有 → 整块高度为 0，不占位
        Item {
            id: streamRow
            Layout.fillWidth: true
            Layout.leftMargin: 20
            Layout.rightMargin: 20
            Layout.preferredHeight: visible ? Math.max(28, streamText.implicitHeight + 10) : 0
            visible: conversation && (conversation.busy || conversation.streamingText !== "")

            Row {
                id: streamHead
                anchors.left: parent.left
                anchors.top: parent.top
                spacing: 7

                // 三条竖点脉动。不用动画图片/图标：常驻窗口里每个动画都占 CPU，
                // 三条 Rectangle + 错开相位的纵向缩放足够表达"它在动"，且零依赖。
                Row {
                    anchors.verticalCenter: parent.verticalCenter
                    spacing: 3
                    Repeater {
                        model: 3
                        Rectangle {
                            width: 4
                            height: 4
                            // 整圆：半径必须等于 width/2（UI 规范 R6 认可的写法），
                            // 写死 2 会在尺寸调整时退化成圆角方块。
                            radius: width / 2
                            color: theme.accent
                            opacity: 0.35
                            y: 0
                            SequentialAnimation on y {
                                running: conversation && conversation.busy
                                loops: Animation.Infinite
                                // 相位错开：三个点各延迟 140ms，形成波浪
                                PauseAnimation { duration: index * 140 }
                                NumberAnimation { to: -3; duration: 320; easing.type: Easing.InOutQuad }
                                NumberAnimation { to: 0;  duration: 320; easing.type: Easing.InOutQuad }
                                PauseAnimation { duration: 420 }
                            }
                            SequentialAnimation on opacity {
                                running: conversation && conversation.busy
                                loops: Animation.Infinite
                                PauseAnimation { duration: index * 140 }
                                NumberAnimation { to: 1.0; duration: 320 }
                                NumberAnimation { to: 0.35; duration: 320 }
                                PauseAnimation { duration: 420 }
                            }
                        }
                    }
                }

                Text {
                    anchors.verticalCenter: parent.verticalCenter
                    text: conversation && conversation.busy
                          ? qsTr("正在响应…") : qsTr("已停止")
                    font.pixelSize: theme.fontHint
                    color: theme.inkTertiary
                }
            }

            Text {
                id: streamText
                anchors.left: parent.left
                anchors.right: parent.right
                anchors.top: streamHead.bottom
                anchors.topMargin: 4
                text: conversation ? conversation.streamingText : ""
                font.pixelSize: theme.fontBody
                color: theme.inkSecondary
                wrapMode: Text.Wrap
                lineHeight: 1.5
                visible: text.length > 0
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
                // T-926：TextArea 默认自带约 6px 内边距，再叠加 anchors.margins: 12
                // 会让首行文字偏低、右侧贴住发送按钮区。这里显式归零，
                // 只由 anchors 控制位置——一处控制比两处叠加好推理。
                leftPadding: 0
                rightPadding: 0
                topPadding: 0
                bottomPadding: 0
                // 长文本超出行高时允许内部纵向滚动，但不许画出输入框外
                clip: true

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