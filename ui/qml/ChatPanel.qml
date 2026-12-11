import QtQuick 2.15
import QtQuick.Window 2.15
import QtQuick.Controls 2.15
import QtQuick.Layouts 1.15
// T-240：选图片走 C++ 侧的原生对话框（QFileDialog::getOpenFileName）。
//
// 为什么不用 QML 的文件对话框：
//   · Qt.labs.platform 需要 windeployqt 额外部署，**开发目录里没有** →
//     运行时直接报 "module Qt.labs.platform is not installed"，
//     整个 ChatPanel 加载失败、对话面板打不开（自测 E14/E18 真 FAIL 抓到的）。
//   · QtQuick.Dialogs 的 FileDialog 会拉进 Qt5Widgets，安装包翻倍（项目此前已因此弃用）。
// C++ 侧只在用户点按钮时才弹原生对话框，不增加任何打包依赖。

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
    // T-218：去掉系统标题栏。原生标题栏（白色标题条 + 系统按钮）与自定义 UI 风格割裂，
    // 用户两轮反馈"有标题栏、按钮很丑"。改 FramelessWindowHint 后由自绘工具栏承担
    // 标题/最小化/关闭，标题区可拖动（startSystemMove 由 Qt 5.15 的 QML Window 提供）。
    flags: Qt.Window | Qt.FramelessWindowHint | Qt.WindowStaysOnTopHint

    // Esc 关闭
    Shortcut { sequence: "Esc"; onActivated: chatPanel.close() }

    // 选图片（T-240）：调 C++ 弹系统原生对话框，返回所选路径。
    // 返回空字符串表示用户取消。最多 4 张——再多请求体和上下文都会失控。
    function pickImage() {
        if (!conversation)
            return
        if (chatPendingImages.pendingImages.length >= 4) {
            return
        }
        var p = conversation.pickImageFile()
        if (!p || p.length === 0)
            return
        var arr = chatPendingImages.pendingImages.slice()
        arr.push(p)
        chatPendingImages.pendingImages = arr
    }

    // 发送当前输入（文字 + 待发图片）。抽出来是因为 Enter / Shift+Enter / 发送按钮
    // 三处都要走同一逻辑，复制粘贴必然产生不一致。
    function sendCurrent() {
        if (!conversation)
            return false
        var imgs = chatPendingImages.pendingImages
        var ok
        if (imgs.length > 0)
            ok = conversation.sendMessageWithImages(chatInput.text, imgs)
        else
            ok = conversation.sendMessage(chatInput.text)
        if (ok)
            chatPendingImages.pendingImages = []
        return ok
    }

    // ---- 无边框窗口的窗口级交互（T-218）----
    // 去掉系统标题栏后，窗口默认既拖不动也缩不了，必须自己补。
    //
    // T-222 修正：原版用 startSystemMove() / startSystemResize()，二者在 Windows 上
    // 都是 PostMessage(WM_SYSCOMMAND, SC_DRAGMOVE / SC_SIZE)，依赖窗口具备可拖动的
    // 非客户区；FramelessWindowHint 的 WS_POPUP 窗口没有，调用返回 true 但毫无反应
    // ——静默失败，看代码完全看不出来。拖动已改由 C++（windowDrag，按全局光标算位移）
    // 接管；缩放仍留在 QML，但同样需要显式指定 edged 拖拽窗口边缘才算可靠，
    // 这里保留细条探测 + startSystemResize，仅作为缩放入口（缩放不阻塞主要诉求）。
    //
    // 为什么不是"一个全屏 MouseArea 判断命中边缘"：全屏 MouseArea 会盖住内部控件，
    // 把 z 调低又收不到事件。用四条细条最省事，且完全不干扰内部交互。
    MouseArea {
        objectName: "chatResizeLeft"
        anchors.left: parent.left
        anchors.top: parent.top
        anchors.bottom: parent.bottom
        width: 4
        cursorShape: Qt.SizeHorCursor
        onPressed: chatPanel.startSystemResize(Qt.LeftEdge)
    }
    MouseArea {
        objectName: "chatResizeRight"
        anchors.right: parent.right
        anchors.top: parent.top
        anchors.bottom: parent.bottom
        width: 4
        cursorShape: Qt.SizeHorCursor
        onPressed: chatPanel.startSystemResize(Qt.RightEdge)
    }
    MouseArea {
        objectName: "chatResizeTop"
        anchors.top: parent.top
        anchors.left: parent.left
        anchors.right: parent.right
        height: 4
        cursorShape: Qt.SizeVerCursor
        onPressed: chatPanel.startSystemResize(Qt.TopEdge)
    }
    MouseArea {
        objectName: "chatResizeBottom"
        anchors.bottom: parent.bottom
        anchors.left: parent.left
        anchors.right: parent.right
        height: 4
        cursorShape: Qt.SizeVerCursor
        onPressed: chatPanel.startSystemResize(Qt.BottomEdge)
    }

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

                // 标题区拖动（T-218 / T-222）：去掉系统标题栏后，用户仍需要能拖窗口。
                //
                // 为什么现在走 C++（windowDrag）而不是 startSystemMove()：
                //   startSystemMove 在 Windows 上是 PostMessage(WM_SYSCOMMAND, SC_DRAGMOVE)，
                //   依赖窗口有可拖动的非客户区；FramelessWindowHint 窗口是 WS_POPUP，没有，
                //   于是调用返回 true 但窗口纹丝不动（静默失败）。改成按全局光标算位移，
                //   不依赖窗口框架，行为与宠物本体拖动一致。
                MouseArea {
                    objectName: "chatTitleDrag"
                    anchors.fill: parent
                    preventStealing: true
                    cursorShape: Qt.SizeAllCursor
                    onPressed: if (windowDrag) windowDrag.begin(chatPanel)
                    onPositionChanged: if (windowDrag) windowDrag.moveStep()
                    onReleased: if (windowDrag) windowDrag.end()
                    onCanceled: if (windowDrag) windowDrag.end()
                }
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
                                // T-240：有图片时气泡宽度不再由文字决定，否则一张图配一句短话
                                // 会把图挤得很窄。固定上限宽度，图片按比例缩放。
                                readonly property bool hasImages: modelData.images
                                                                  && modelData.images.length > 0
                                width: hasImages
                                       ? Math.min(messageColumn.width * 0.80, 280)
                                       : Math.min(bubbleText.implicitWidth + 28, messageColumn.width * 0.80)
                                // 高度 = 文字实际排版高度 + 图片区高度
                                height: bubbleText.paintedHeight + 20
                                        + (hasImages ? (imagesCol.implicitHeight + 8) : 0)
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

                                // 消息附带的图片缩略图（T-240）。点一下用系统查看器打开原图。
                                Column {
                                    id: imagesCol
                                    x: 14
                                    y: bubbleText.paintedHeight + 14
                                    width: parent.width - 28
                                    spacing: 6

                                    Repeater {
                                        model: bubble.hasImages ? modelData.images : []
                                        delegate: Item {
                                            width: imagesCol.width
                                            // 按 4:3 估算高度，避免加载前高度为 0 导致排版跳动
                                            height: thumb.status === Image.Error
                                                    ? 34 : imagesCol.width * 0.75

                                            Image {
                                                id: thumb
                                                anchors.fill: parent
                                                source: "file:///" + String(modelData).replace(/\\/g, "/")
                                                fillMode: Image.PreserveAspectFit
                                                asynchronous: true
                                                cache: false
                                                visible: status !== Image.Error
                                            }

                                            // 图片文件已不在（用户删了原图、换机器、或清过临时目录）：
                                            // 显示一个说明占位，而不是留一块空白 + 一直刷
                                            // "QML Image: Cannot open" 警告。历史记录本身不删——
                                            // 它就是当时发生过的事实，只是素材没了。
                                            Rectangle {
                                                anchors.fill: parent
                                                visible: thumb.status === Image.Error
                                                radius: 6
                                                color: msgRoot.mine ? "#FFFFFF22" : "#E5E7EB"
                                                Text {
                                                    anchors.centerIn: parent
                                                    text: "图片已不在本地"
                                                    font.pixelSize: 11
                                                    color: msgRoot.mine ? "#FFFFFFCC" : theme.textSecondary
                                                }
                                            }
                                        }
                                    }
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
                // D-33：备用通道已删除，busy 时不再有"已切换备用通道"这一分支。
                // 原先这里读 conversation.fallbackUsed，属性删掉后成了 undefined，
                // 属漏改：QML 会报 "Unable to assign [undefined]"，且提示永远停在"思考中"。
                if (conversation.busy)
                    return "⏳ 已发送，灵宠正在思考…"
                if (conversation.lastError.length > 0)
                    return "⚠ " + conversation.lastError
                return ""
            }
            color: conversation && conversation.busy ? theme.textSecondary : theme.error
            font.pixelSize: theme.fontCaption
            wrapMode: TextEdit.Wrap
        }

        // ---- 待发送的图片预览（T-240）----
        // 用户选好图后先在这里显示缩略图，确认无误再随消息一起发出。
        Flow {
            // id 必须显式写：objectName 只供 C++ 的 findChild 查找，**不会**在 QML
            // 作用域里生成可引用的名字。上一版只写了 objectName，于是本文件里所有
            // chatPendingImages.xxx 全部报 "ReferenceError: chatPendingImages is not defined"，
            // 选图/发送/移除三个动作全部静默失效——而面板本身能打开，看不出坏在哪。
            id: chatPendingImages
            objectName: "chatPendingImages"
            Layout.fillWidth: true
            spacing: 6
            visible: chatPendingImages.pendingImages.length > 0

            property var pendingImages: []

            Repeater {
                // 用 id 显式限定，不靠隐式作用域查找。Positioner 内的 Repeater 对父项
                // 自定义属性的隐式解析会失配（实测报 "pendingImages is not defined"），
                // 而 visible 那行用同样的名字却能解析——这种一半能解析一半不能的情况
                // 正是隐式查找不可靠的证据，一律改成显式路径。
                model: chatPendingImages.pendingImages
                delegate: Rectangle {
                    width: 56
                    height: 56
                    radius: theme.radiusSmall
                    color: "#EEF0F3"
                    border.width: 1
                    border.color: theme.divider

                    Image {
                        anchors.fill: parent
                        anchors.margins: 2
                        source: "file:///" + modelData.replace(/\\/g, "/")
                        fillMode: Image.PreserveAspectCrop
                        clip: true
                        asynchronous: true
                    }
                    // 移除按钮：选了不想要的图要能撤掉
                    Rectangle {
                        width: 16
                        height: 16
                        radius: 8
                        anchors.right: parent.right
                        anchors.top: parent.top
                        anchors.rightMargin: -4
                        anchors.topMargin: -4
                        color: theme.error
                        Text {
                            anchors.centerIn: parent
                            text: "×"
                            color: "#FFFFFF"
                            font.pixelSize: 12
                        }
                        MouseArea {
                            anchors.fill: parent
                            cursorShape: Qt.PointingHandCursor
                            onClicked: {
                                const arr = chatPendingImages.pendingImages.slice()
                                arr.splice(index, 1)
                                chatPendingImages.pendingImages = arr
                            }
                        }
                    }
                }
            }
        }

        // ---- 输入区 ----
        RowLayout {
            objectName: "chatInputRow"
            Layout.fillWidth: true
            spacing: 8

            // 选图片按钮（T-240）。免费通道不支持图片输入，故按 supportsImages() 置灰，
            // 并在提示里说明原因——不让人点了才被拒。
            Button {
                objectName: "chatPickImage"
                Layout.alignment: Qt.AlignBottom
                text: "图片"
                enabled: conversation !== null && conversation.supportsImages()
                ToolTip.visible: hovered
                ToolTip.text: conversation && conversation.supportsImages()
                              ? "选一张图片一起发送"
                              : "当前通道不支持图片输入，请先在设置里换成支持图片的接口"
                onClicked: pickImage()
            }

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
                        if ((text.length > 0 || chatPendingImages.pendingImages.length > 0)
                                && conversation && sendCurrent()) {
                            text = ""
                        }
                        event.accepted = true
                    }
                    Keys.onEnterPressed: {
                        if ((event.modifiers & Qt.ShiftModifier) || (event.modifiers & Qt.ControlModifier)) {
                            chatInput.insert(chatInput.cursorPosition, "\n")
                            event.accepted = true
                            return
                        }
                        if ((text.length > 0 || chatPendingImages.pendingImages.length > 0)
                                && conversation && sendCurrent()) {
                            text = ""
                        }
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
                           && (chatInput.text.length > 0
                               || chatPendingImages.pendingImages.length > 0)
                    onClicked: {
                        if (sendCurrent())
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
