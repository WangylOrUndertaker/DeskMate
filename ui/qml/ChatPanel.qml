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
//   · QtQuick.Dialogs 的 FileDialog 会拉进 Qt5Widgets，成本 +5.5MB（不是"翻倍"，
//     这句纠正见 docs/DIRECTIVES.md D-36——原先把评估写成了项目约束）。
// C++ 侧只在用户点按钮时才弹原生对话框，不增加任何打包依赖。

// AI 对话卡片（D-19 / T-206）：点击宠物弹出的侧边对话窗口。
// 视图层：只展示 conversation 扩展的状态并转发输入，全部逻辑在 C++（ConversationExtension）。
//
// 消息列表交互参考微信（T-912 / T-913）：
//   - 旧消息在上、新消息在下；消息不足一屏时整体贴底显示
//   - 停留在底部时，新消息与流式增量自动跟随；用户上翻阅读时不打断，并显示"回到最新"按钮
//   - 鼠标滚轮可上翻历史
//   - 输入框支持多行：Enter 发送、Shift+Enter 换行
//
// ============================================================
// T-250：按 docs/design/UI-DESIGN-SPEC.md（软贴纸 Soft Sticker）重做视觉。
// 本次解决的问题（用户原话："窗口需要描边，现在没有边界""图片/发送/清空按钮都很丑"）：
//   ① 窗口原本 border.width=0、无圆角 → 现改透明窗口 + 内画圆角外壳（1px 描边 + 硬投影）；
//   ② 原本 7 个 Qt 原生 Button（清空/最小化/关闭/图片/发送/停止/回到最新）与设置页的
//      自绘橙色按钮并存两套外观 → 全部换成 Pet*Button 系列，一套外观；
//   ③ 原本 7 处硬编码色值 → 全部走 ThemeTokens（规范硬规则 R1）；
//   ④ 原本按钮无手型光标、无聚焦环 → 补齐（R4 / §8.2）；
//   ⑤ 输入框原先是裸 TextArea 自带边框，聚焦时与外框脱节 → 改一体化容器。
//
// 硬契约（改这个文件前必读）：
//   · 27 个 objectName 一个都不能改/删（E14 靠 chatList/messageColumn 定位）；
//   · chatList 必须是 Flickable（不能换 ListView：贴底所需的高度绑定会与 contentHeight 循环）；
//   · 每条消息的行高必须容纳其内部最高子项（E14 断言 bubbleH ≤ row.height）。
//     所以气泡【不加投影】——投影会向下溢出 2px，直接踩这条断言。气泡是行内内容，
//     不是浮层，加边框已足够表达边界（规范 §9.3 也只给窗口和浮层加投影）。
// ============================================================
Window {
    id: chatPanel
    objectName: "chatPanel"

    // conversation 来自 C++ context property（main.cpp 注入）
    width: 380
    height: 520
    minimumWidth: 300
    minimumHeight: 360
    title: "和灵宠聊聊"

    // T-250：窗口必须透明，圆角外壳由内部 Rectangle 画。
    // Window 本身不支持 radius，若保留不透明底色，四角永远是方的。
    color: "transparent"
    flags: Qt.Window | Qt.FramelessWindowHint | Qt.WindowStaysOnTopHint

    // T-254：正文转安全富文本（链接可点）由 C++ 实现——`conversation.renderMessageBody()`。
    // 为什么不在 QML 里写：安全边界必须能被自动断言覆盖（TESTING.md E23），
    // 放 QML 里 C++ 自测够不着，只能靠人肉看截图——而"链接注入"恰恰看不出来。
    // 三个步骤的顺序与各自原因见该函数的 C++ 注释。

    // 外壳四周留出的空隙，给硬投影用（投影画在窗口内，否则会被窗口边缘裁掉）
    readonly property int shellMargin: 5

    // T-253：粘贴图片时的即时提示（例如"当前通道不支持图片输入"）。
    // 为什么需要它：删掉"图片"按钮后，用户唯一的发图入口就是 Ctrl+V，
    // 而免费通道不支持图片输入——若不在此刻说明，用户会反复粘贴、以为程序坏了。
    property string pasteHint: ""

    Timer {
        id: pasteHintTimer
        interval: 3200
        onTriggered: chatPanel.pasteHint = ""
    }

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

    // 主题令牌
    ThemeTokens { id: theme }

    // ---- 窗口外壳（T-250 新增）----
    // 软贴纸的核心：可见边界 + 圆角 + 硬投影。
    // 投影用纯 Rectangle 实现（QtGraphicalEffects 未随安装包部署，见规范铁律 2）。
    Item {
        id: windowShell
        anchors.fill: parent
        anchors.margins: chatPanel.shellMargin

        // 硬投影：向右下偏移 3px 的实心色块，无模糊（规范 §2 / 铁律 2）
        Rectangle {
            anchors.fill: parent
            anchors.leftMargin: theme.shadowOffsetWindow
            anchors.topMargin: theme.shadowOffsetWindow
            radius: theme.radiusWindow
            color: theme.shadowWindow
        }

        // 外壳本体
        Rectangle {
            id: shellBody
            anchors.fill: parent
            radius: theme.radiusWindow
            color: theme.surfaceWindow
            border.width: theme.borderWidthWindow
            border.color: theme.borderWindow
            // 圆角窗口必须裁切，否则内部的方角工具栏/消息区会从圆角处露出来
            clip: true

            // ---- 无边框窗口的交互层（T-218 / T-250 重算坐标）----
            // 去掉系统标题栏后，窗口默认既拖不动也缩不了，必须自己补。
            //
            // T-222 修正：原版用 startSystemMove()/startSystemResize()，二者在 Windows 上
            // 都是 PostMessage(WM_SYSCOMMAND)，依赖窗口具备可拖动的非客户区；
            // FramelessWindowHint 的 WS_POPUP 窗口没有，调用返回 true 但毫无反应
            // ——静默失败。拖动已改由 C++（windowDrag，按全局光标算位移）接管；
            // 缩放仍留在 QML，用四条细条探测 + startSystemResize。
            //
            // T-250：四条细条从"贴窗口边缘"改为"贴外壳边缘"——外壳比窗口内缩 5px，
            // 若仍贴窗口边缘，用户抓到的会是透明区，手感像抓空。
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

            ColumnLayout {
                anchors.fill: parent
                anchors.margins: 12
                spacing: 8

                // ---- 工具栏（T-214：清空对话 / 最小化 / 关闭）----
                // 用户要求"窗口至少需要一个清空列表、最小化、关闭"。
                //
                // 布局坑（已踩）：Button 有默认 implicitWidth，若不显式限宽，三个按钮会同 RowLayout
                // 抢空间，把左边的标题挤成"和…"。必须给标题 Layout.fillWidth + 按钮固定宽度。
                RowLayout {
                    objectName: "chatToolbar"
                    Layout.fillWidth: true
                    spacing: 4

                    Text {
                        objectName: "chatTitleText"
                        Layout.fillWidth: true
                        Layout.minimumWidth: 80
                        text: "和灵宠聊聊"
                        color: theme.inkPrimary
                        font.pixelSize: theme.fontSectionSpec
                        font.weight: Font.Medium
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

                    // 清空（T-250：图标按钮 + 两段式确认保留）
                    // 两段式确认是【行为契约】，不能因为换外观而丢：
                    // 首次点击变成"确认清空"，4 秒内再点才真清空，避免误点清掉历史。
                    //
                    // ⚠️ id 与 objectName 必须都写：
                    //   objectName 只供 C++ 的 findChild 定位（E11/E14 靠它），
                    //   **不会**在 QML 作用域里生成可引用的名字。只写 objectName 再按名字引用
                    //   → ReferenceError，且面板照样能打开，看不出坏在哪（本项目踩过两次）。
                    Item {
                        id: chatClearCtrl
                        objectName: "chatClear"
                        Layout.preferredWidth: chatClearCtrl.armed ? 72 : theme.iconBtnHitSize
                        Layout.preferredHeight: theme.iconBtnHitSize
                        Layout.alignment: Qt.AlignVCenter

                        property bool armed: false

                        // 常态：垃圾桶图标
                        PetIconButton {
                            anchors.centerIn: parent
                            icon: "clear"
                            visible: !chatClearCtrl.armed
                            onClicked: {
                                chatClearCtrl.armed = true
                                chatClearArmTimer.restart()
                            }
                        }

                        // 确认态：红色药丸 + 文字（图标按钮表达不了"危险且需要再点一次"）
                        Rectangle {
                            anchors.fill: parent
                            visible: chatClearCtrl.armed
                            radius: height / 2
                            color: theme.closeHoverSoft
                            border.width: 1
                            border.color: theme.closeHover

                            Text {
                                anchors.centerIn: parent
                                text: "确认清空"
                                font.pixelSize: theme.fontCaptionSpec
                                color: theme.closeHover
                            }

                            MouseArea {
                                anchors.fill: parent
                                hoverEnabled: true
                                cursorShape: Qt.PointingHandCursor
                                onClicked: {
                                    if (conversation)
                                        conversation.clearHistory()
                                    chatClearCtrl.armed = false
                                    chatClearArmTimer.stop()
                                }
                            }
                        }

                        Timer {
                            id: chatClearArmTimer
                            interval: 4000
                            onTriggered: chatClearCtrl.armed = false
                        }
                    }

                    PetIconButton {
                        objectName: "chatMinimize"
                        icon: "minimize"
                        Layout.alignment: Qt.AlignVCenter
                        onClicked: chatPanel.showMinimized()
                    }

                    PetIconButton {
                        objectName: "chatClose"
                        icon: "close"
                        dangerHover: true
                        Layout.alignment: Qt.AlignVCenter
                        onClicked: chatPanel.close()
                    }
                }

                // 工具栏与消息区的分隔线（细 1px，弱化存在感）
                Rectangle {
                    Layout.fillWidth: true
                    Layout.preferredHeight: 1
                    color: theme.borderCard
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
                        // 底部留出 12px 呼吸空间。
                        // T-250 修正：这 12px 曾经加在 contentHeight 上（`messageColumn.height + 12`），
                        // 结果 followToEnd() 把 contentY 顶到 contentHeight-height 时，这 12px
                        // 会吃掉可视区最后 12px —— 最后一条"我的"气泡被 clip 裁到只剩 2px，
                        // 在窗口底部表现为一条贯穿的橙色横线（真机截图才发现的）。
                        // 正确做法：留白归 bottomMargin（滚动区之外的真实内边距），contentHeight 只算内容。
                        contentHeight: messageColumn.height
                        bottomMargin: 12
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
                                        radius: theme.radiusCardSpec
                                        // T-250：自己=品牌橙（白字）；对方=白底 + 描边（暖白窗底上靠边框立边界）
                                        color: msgRoot.mine ? theme.accent : theme.surfaceCard
                                        border.width: theme.borderWidthCard
                                        border.color: msgRoot.mine ? theme.borderOnAccent : theme.borderCard

                                        Text {
                                            id: bubbleText
                                            x: 14
                                            y: 10
                                            width: parent.width - 28
                                            // T-254：链接可点。renderMessageBody 负责转义 + 只放行 http(s)，
                                            // 明细（为什么不用 RichText、为什么先转义）见该函数注释。
                                            text: conversation ? conversation.renderMessageBody(modelData.content) : modelData.content
                                            textFormat: Text.StyledText
                                            wrapMode: TextEdit.Wrap
                                            font.pixelSize: theme.fontBodySpec
                                            lineHeight: theme.lineHeightBubble
                                            // 点链接用系统默认浏览器打开；手型光标由 linkAt 判定给出
                                            onLinkActivated: Qt.openUrlExternally(link)
                                            color: msgRoot.mine ? theme.textOnAccent : theme.inkPrimary

                                            MouseArea {
                                                anchors.fill: parent
                                                acceptedButtons: Qt.NoButton
                                                cursorShape: bubbleText.linkAt(mouseX, mouseY).length > 0
                                                             ? Qt.PointingHandCursor : Qt.ArrowCursor
                                            }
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
                                                        radius: theme.radiusControlSpec
                                                        color: msgRoot.mine ? theme.hoverOverlay : theme.surfaceSunken
                                                        Text {
                                                            anchors.centerIn: parent
                                                            text: "图片已不在本地"
                                                            font.pixelSize: theme.fontCaptionSpec
                                                            color: msgRoot.mine ? theme.textOnAccent : theme.inkSecondary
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
                                    radius: theme.radiusCardSpec
                                    color: theme.surfaceCard
                                    border.width: theme.borderWidthCard
                                    border.color: theme.borderCard

                                    Text {
                                        id: streamingText
                                        x: 14
                                        y: 10
                                        width: parent.width - 28
                                        // T-254：流式期间同样支持链接（复用同一 C++ 转义/放行函数）
                                        text: conversation
                                              ? conversation.renderMessageBody(
                                                    conversation.streamingText
                                                    + (conversation.busy ? " ▍" : ""))
                                              : ""
                                        textFormat: Text.StyledText
                                        wrapMode: TextEdit.Wrap
                                        font.pixelSize: theme.fontBodySpec
                                        lineHeight: theme.lineHeightBubble
                                        color: theme.inkPrimary
                                        onLinkActivated: Qt.openUrlExternally(link)
                                    }
                                }
                            }
                        }

                        // 竖向滚动条（T-250：换成 6px 细条，不再用系统粗滚动条）
                        // 注意 id：下面 contentItem 里要按 id 引用 pressed 状态，
                        // 只写 objectName 会 ReferenceError（见 chatClear 那处说明）。
                        ScrollBar.vertical: ScrollBar {
                            id: chatVBarCtrl
                            objectName: "chatVBar"
                            policy: ScrollBar.AsNeeded
                            width: 6
                            contentItem: Rectangle {
                                implicitWidth: 6
                                radius: width / 2
                                color: chatVBarCtrl.pressed ? theme.pressOverlay : theme.hoverOverlay
                            }
                            background: Item {}
                        }
                    }

                    // 空状态引导
                    // T-250：原来只有一行淡字（inkSecondary 4.22:1 在暖白底上几乎看不见，
                    // 真机截图核对时发现"中间像有块脏印子"）。现改为「图标 + 主句 + 副句」，
                    // 主句用 inkSecondary(5.03:1) 过 AA，副句用 inkTertiary 做弱引导。
                    Column {
                        objectName: "chatEmptyHint"
                        anchors.centerIn: parent
                        anchors.verticalCenterOffset: -8
                        width: parent.width - 60
                        spacing: 10
                        // 判据必须是"数据为空"，不能是 children.length：
                        // Column 的子项里除消息外还有 Repeater 自身和流式气泡占位，
                        // 即使一条消息都没有，children.length 也恒 ≥ 1 →
                        // 旧的 `children.length === 0` 让空状态从未显示过（真机截图才发现的死角）。
                        readonly property bool hasMessages: conversation
                                                            && conversation.messages
                                                            && conversation.messages.length > 0
                        visible: !hasMessages

                        // 极简线性图标：一个圆角对话泡 + 三个点。
                        // 不用 QtQuick.Shapes（未部署，规范 §10.0），纯 Rectangle 拼。
                        //
                        // 尾巴的正确画法（T-250 实测修正）：旋转 45° 的小方块如果只是
                        // "放在气泡下方"，会得到一个**完整的描边菱形**，看起来像两颗分离的形状
                        // （6 倍放大可见：菱形四边都有线，和气泡之间还有缝隙）。
                        // 贴纸风的尾巴必须是**连体**的：
                        //   ① 先画一个不带描边的方块（与气泡底色同色）压住气泡底边线 → 咬出开口
                        //   ② 再画两条斜线（旋转方块的圆角版）补出尾巴轮廓
                        // 这里用更省事的等价做法：小方块向上移动使其中一半与气泡底边重叠，
                        // 且**不画描边**，再用两条细矩形描左右两个斜边。
                        Item {
                            anchors.horizontalCenter: parent.horizontalCenter
                            width: 46
                            height: 44

                            Rectangle {
                                id: iconBody
                                anchors.top: parent.top
                                width: 42
                                height: 32
                                radius: theme.radiusCardSpec
                                color: "transparent"
                                border.width: 1
                                border.color: theme.borderControl
                            }

                            // 尾巴：旋转方块 + clip，只露出菱形的**下半部**。
                            // 位置：紧贴气泡底边、向**下**突出（不是往上钻进气泡里）。
                            // 坐标系：tail 的 y=0 就在 iconBody 底边上。
                            Item {
                                id: iconTail
                                anchors.horizontalCenter: iconBody.horizontalCenter
                                anchors.top: iconBody.bottom
                                width: 14
                                height: 7
                                clip: true      // 只露菱形下半，得到两条斜边收拢的"V"

                                // 先盖住气泡底边在开口处的那一小段——
                                // 不盖的话，气泡的底边横线会穿过 V 形开口，看起来像三条线交叉。
                                Rectangle {
                                    x: 0
                                    y: 0
                                    width: parent.width
                                    height: 2
                                    color: theme.surfaceWindow
                                    z: 2
                                }

                                Rectangle {
                                    width: 9
                                    height: 9
                                    rotation: 45
                                    anchors.horizontalCenter: parent.horizontalCenter
                                    // 菱形中心对齐 tail 顶边 → 上半被 clip 掉，下半留在 tail 区
                                    y: -width / 2
                                    color: "transparent"
                                    border.width: 1
                                    border.color: theme.borderControl
                                    z: 1
                                }
                            }

                            Row {
                                anchors.centerIn: iconBody
                                spacing: 4
                                Repeater {
                                    model: 3
                                    Rectangle {
                                        width: 4
                                        height: 4
                                        radius: width / 2
                                        color: theme.borderControl
                                    }
                                }
                            }
                        }

                        Text {
                            width: parent.width
                            horizontalAlignment: Text.AlignHCenter
                            text: "有什么想聊的，直接在下面输入就好～"
                            color: theme.inkSecondary
                            font.pixelSize: theme.fontBodySpec
                            wrapMode: Text.Wrap
                        }

                        Text {
                            width: parent.width
                            horizontalAlignment: Text.AlignHCenter
                            text: "也可以先发张图，让我看看你在忙什么"
                            color: theme.inkTertiary
                            font.pixelSize: theme.fontCaptionSpec
                            wrapMode: Text.Wrap
                        }
                    }

                    // "回到最新"：用户上翻离开底部时出现
                    // T-250：原来是 Qt 原生 Button 自绘背景，现在改成"药丸 + 硬投影"的浮层
                    // （规范 §9.3：投影只给窗口外框和浮层，"回到最新"正属于浮层）。
                    Item {
                        objectName: "chatJumpLatest"
                        anchors.horizontalCenter: parent.horizontalCenter
                        anchors.bottom: parent.bottom
                        anchors.bottomMargin: 8
                        width: jumpLabel.implicitWidth + 24
                        height: 28
                        visible: conversation && conversation.messages
                                 && conversation.messages.length > 0 && !chatList.follow
                        z: 5

                        // 硬投影
                        Rectangle {
                            anchors.fill: jumpPill
                            anchors.leftMargin: theme.shadowOffsetSticker
                            anchors.topMargin: theme.shadowOffsetSticker
                            radius: height / 2
                            color: theme.shadowSticker
                        }

                        Rectangle {
                            id: jumpPill
                            anchors.fill: parent
                            radius: height / 2
                            color: theme.accent
                            border.width: theme.borderWidthControl
                            border.color: theme.borderOnAccent

                            Text {
                                id: jumpLabel
                                anchors.centerIn: parent
                                text: "↓ 回到最新消息"
                                color: theme.textOnAccent
                                font.pixelSize: theme.fontCaptionSpec
                            }
                        }

                        MouseArea {
                            anchors.fill: parent
                            hoverEnabled: true
                            cursorShape: Qt.PointingHandCursor
                            onClicked: chatList.followToEnd()
                        }
                    }
                }

                // ---- 通道提示：使用内置免费通道时如实告知（用户有权知道对话发往哪里）----
                Text {
                    objectName: "chatDefaultChannelHint"
                    Layout.fillWidth: true
                    visible: conversation !== null && conversation.usingDefault
                    text: "由内置免费通道提供回复 · 可在设置里换成自己的接口"
                    color: theme.inkTertiary
                    font.pixelSize: theme.fontCaptionSpec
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
                    color: conversation && conversation.busy ? theme.inkSecondary : theme.hintErrorText
                    font.pixelSize: theme.fontCaptionSpec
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
                            radius: theme.radiusControlSpec
                            color: theme.surfaceSunken
                            border.width: theme.borderWidthControl
                            border.color: theme.borderControl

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
                                radius: width / 2
                                anchors.right: parent.right
                                anchors.top: parent.top
                                anchors.rightMargin: -4
                                anchors.topMargin: -4
                                color: theme.closeHover
                                Text {
                                    anchors.centerIn: parent
                                    text: "×"
                                    color: theme.textOnAccent
                                    font.pixelSize: theme.fontCaptionSpec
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

                // ---- 输入区（T-250 一体化容器）----
                // 规范 §8.4：TextArea 外面套一个圆角容器，内含输入框 + 右侧按钮，
                // 聚焦时【整个容器】描边变橙。原来是裸 TextArea 自带边框，
                // 聚焦时只有它自己变色，和外框脱节——看起来像"两个框"。

                // T-253：粘贴图片失败/被拒时的即时提示。
                // 没有这个的话，删掉"图片"按钮后用户无从知道"为什么粘不进来"。
                Rectangle {
                    objectName: "chatPasteHint"
                    Layout.fillWidth: true
                    visible: chatPanel.pasteHint.length > 0
                    height: visible ? hintLabel.implicitHeight + 10 : 0
                    radius: theme.radiusControlSpec
                    color: theme.hintWarnBg
                    border.width: theme.borderWidthControl
                    border.color: theme.hintWarnBorder

                    Text {
                        id: hintLabel
                        anchors.fill: parent
                        anchors.margins: 5
                        text: chatPanel.pasteHint
                        textFormat: Text.PlainText
                        wrapMode: Text.Wrap
                        font.pixelSize: theme.fontCaptionSpec
                        color: theme.hintWarnText
                    }
                }

                RowLayout {
                    objectName: "chatInputRow"
                    Layout.fillWidth: true
                    spacing: 8

                    Rectangle {
                        id: inputShell
                        Layout.fillWidth: true
                        Layout.alignment: Qt.AlignBottom
                        // 高度跟随输入框（最多约 5 行），再留出容器内边距
                        Layout.preferredHeight: Math.min(chatInput.implicitHeight + 10, 116)
                        radius: theme.radiusControlSpec
                        color: theme.surfaceCard
                        border.width: chatInput.activeFocus ? 2 : 1
                        border.color: chatInput.activeFocus ? theme.borderFocus : theme.borderField
                        Behavior on border.color { ColorAnimation { duration: theme.animFast } }

                        RowLayout {
                            anchors.fill: parent
                            anchors.margins: 4
                            spacing: 4

                            // 选图片按钮已删除（T-253，用户："发送图片按钮完全不需要，通过粘贴就行"）。
                            // 唯一的发图入口是输入框里的 Ctrl+V，实现在 chatInput 的 Keys.onPressed。
                            // 保留的理由说明：删掉按钮少一个控件，也少一层"点了才被拒"的挫败感；
                            // 但免费通道不支持图片输入这件事仍需在**粘贴那一刻**告知，
                            // 故提示文案挂在输入区下方（见 pasteHintLabel）。
                            // C++ 的 pickImageFile() 保留未删——tools/test 里的验证脚本仍在用。

                            // 多行输入框：高度随内容增长（最多约 5 行），超出后内部滚动
                            ScrollView {
                                id: inputScroll
                                objectName: "chatInputScroll"
                                Layout.fillWidth: true
                                Layout.fillHeight: true
                                Layout.preferredHeight: Math.min(chatInput.implicitHeight + 4, 106)
                                Layout.alignment: Qt.AlignBottom
                                clip: true

                                TextArea {
                                    id: chatInput
                                    objectName: "chatInput"
                                    width: inputScroll.width
                                    placeholderText: "跟灵宠说点什么…"
                                    placeholderTextColor: theme.inkTertiary
                                    selectByMouse: true
                                    wrapMode: TextEdit.Wrap
                                    color: theme.inkPrimary
                                    font.pixelSize: theme.fontBodySpec
                                    leftPadding: 6
                                    rightPadding: 6
                                    topPadding: 4
                                    bottomPadding: 4
                                    // T-250：输入框不再自带底色和边框，由外层 inputShell 统一表达
                                    background: Item {}

                                    // T-253：Ctrl+V 粘贴图片。
                                    // 为什么在这里拦而不是靠 TextArea 默认行为：
                                    //   默认粘贴只处理文本，剪贴板里若是位图（截图工具 / QQ / 微信
                                    //   放进去的都是位图，没有文件路径），**什么都不发生**，
                                    //   用户会以为程序坏了。这里先问剪贴板有没有图，有就转成待发图片，
                                    //   没有就交回默认文本粘贴（不 accepted）。
                                    //
                                    // 通道能力在这里就判，不等发送：免费通道实测不支持图片输入
                                    // （"This model does not support image input"）。若等到发送才拒，
                                    // 图已经进了待发区，观感像"发出去失败了"。
                                    Keys.onPressed: {
                                        if (event.key !== Qt.Key_V || !(event.modifiers & Qt.ControlModifier))
                                            return
                                        if (!conversation)
                                            return
                                        if (!conversation.supportsImages()) {
                                            // 不 accepted：文本粘贴照常生效，同时说明为什么没粘上图
                                            chatPanel.pasteHint = "当前通道不支持图片输入，请先在设置里换成支持图片的接口"
                                            pasteHintTimer.restart()
                                            return
                                        }
                                        if (chatPendingImages.pendingImages.length >= 4) {
                                            chatPanel.pasteHint = "最多只能附带 4 张图片"
                                            pasteHintTimer.restart()
                                            return
                                        }
                                        var p = conversation.saveClipboardImage()
                                        if (p && p.length > 0) {
                                            var arr = chatPendingImages.pendingImages.slice()
                                            arr.push(p)
                                            chatPendingImages.pendingImages = arr
                                            event.accepted = true   // 别让同一张图再被粘成文本
                                        }
                                        // p 为空 = 剪贴板里没有图片，交回默认文本粘贴
                                    }

                                    // Enter 发送 / Shift+Enter 换行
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
                        }
                    }

                    // 发送 / 停止 占用同一个位置：
                    // 上下堆叠会让输入区高度随 busy 跳动，所以二者互斥显示。
                    Item {
                        Layout.alignment: Qt.AlignBottom
                        Layout.preferredWidth: 64
                        Layout.preferredHeight: theme.controlHeight

                        PetPrimaryButton {
                            objectName: "chatSend"
                            anchors.fill: parent
                            text: "发送"
                            visible: !(conversation && conversation.busy)
                            enabled: conversation && conversation.configured && !conversation.busy
                                   && (chatInput.text.length > 0
                                       || chatPendingImages.pendingImages.length > 0)
                            onClicked: {
                                if (sendCurrent())
                                    chatInput.text = ""
                            }
                        }

                        PetSecondaryButton {
                            objectName: "chatCancel"
                            anchors.fill: parent
                            text: "停止"
                            visible: conversation && conversation.busy
                            onClicked: conversation.cancel()
                        }
                    }
                }
            }
        }
    }
}