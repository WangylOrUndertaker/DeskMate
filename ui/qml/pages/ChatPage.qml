import QtQuick 2.15
import QtQuick.Layouts 1.15
import QtQuick.Controls 2.15
// 目录导入：pages/ 是子目录，进不来父目录的类型（ThemeTokens 等）。
// 用相对目录 import 把上一层挂进来——这是 QML 的标准做法，
// 比为每个页面复制一份 ThemeTokens 或改成绝对模块名都更可靠。
import ".."

// 对话页（T-286 外壳版；T-953 去掉重复页头；T-923 补响应态）
//
// ── 与旧 ChatPanel.qml 的关系（已删，T-935）─────────────────────────
// 旧 ChatPanel.qml 是独立窗口，T-935 已删除（git 历史可找回）。
// 本页是**嵌入式**实现：消息列表 + 输入框 + 发送/停止 + 粘贴发图（T-941）。
// 发图入口 = 输入框 Ctrl+V 贴图（最多 4 张可撤销），无独立"图片"按钮（D-45）。
// 清空/回到最新消息尚未迁入，需要时参考 git 历史里的旧 ChatPanel 实现。
//
// ── T-953：删掉重复的页头 ────────────────────────────────────────────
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
//      发不出去时界面上什么都不显示（旧 ChatPanel 曾渲染它，已删 T-935）。
//   ② 缺反馈：请求发出到首个字符到达之间有 1~3 秒空窗，期间界面毫无变化，
//      用户无法区分"在等"和"死了"。补一个脉动的三点指示器。
Item {
    id: page

    // conversation 由 C++ 注入（ConversationExtension）
    ThemeTokens { id: theme }

    // T-941：待发图片路径列表（Ctrl+V 贴入，发送时随消息带走）。
    // 最多 4 张（与旧 ChatPanel 一致）；用 JS 数组 + 重新赋值触发 QML 刷新。
    property var pendingImages: []
    readonly property int maxImages: 4

    // 粘贴：调 C++ saveClipboardImage 落临时文件，成功则加入待发列表。
    // 免费通道不支持图片——粘贴前就拦（supportsImages），给本地提示，
    // 避免用户贴了图、等到发送才被拒（体验上像"发出去失败了"）。
    property string pasteHint: ""
    function pasteImage() {
        if (!conversation) return
        if (pendingImages.length >= maxImages) {
            pasteHint = qsTr("最多 %1 张图片").arg(maxImages)
            return
        }
        if (!conversation.supportsImages()) {
            pasteHint = qsTr("当前免费通道不支持图片，请在设置里改用支持图片的接口")
            return
        }
        pasteHint = ""
        const path = conversation.saveClipboardImage()
        if (path && path.length > 0) {
            const arr = pendingImages.slice()
            arr.push(path)
            pendingImages = arr
        } else if (conversation.lastError && conversation.lastError.length > 0) {
            pasteHint = conversation.lastError   // 剪贴板无图/超大等，C++ 已给原因
        }
    }

    function removeImage(idx) {
        const arr = pendingImages.slice()
        arr.splice(idx, 1)
        pendingImages = arr
    }

    // T-967：滚动到底部。
    // T-970：现在改由右键菜单的「置底」调用——**手动触发才置底**。
    // 注意这里不设任何 "followBottom = true" 的副作用：
    // 置底只是"我现在想看到最新"，不等于"以后新消息都自动把我拽下来"。
    // 用户下次上翻读历史时依然不该被打扰。
    function jumpToBottom() {
        msgList.jumpToBottom()
    }

    // T-967：清空确认状态。用户拍板"彻底清空含历史"，不可撤销 →
    // 必须二次确认（DESIGN-SPEC 的破坏性操作用例）。
    property bool confirmClear: false

    function doClear() {
        if (!conversation) return
        conversation.clearHistory()
        confirmClear = false
    }

    ColumnLayout {
        anchors.fill: parent
        spacing: 0

        // ---- 信息行（原页头，T-953 去掉了与导航重复的标题）----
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
        // T-967：这一块是"发消息就跳到顶部"的修复点，改动逻辑见下方 onCountChanged 注释。
        Item {
            id: msgArea
            Layout.fillWidth: true
            Layout.fillHeight: true

            // ── T-970：空白区域右键 = 清空对话 ────────────────────────────
            // 用户原话：「右键菜单在背景没办法使用啊，把右键菜单的复制功能去掉吧，
            // 现在功能交互有问题，你要支持空白区域打开右键菜单然后清空对话」。
            //
            // 为什么改成"只在空白处右键"：
            // 原来把右键挂在**每条消息气泡**上，但气泡只占行宽的一部分，
            // 同一行左右两侧全是空白——用户想清空对话时下意识会在空白处右键，
            // 那里没有任何 MouseArea，于是"右键毫无反应"。
            // 而复制功能（T-967 加的）又让这个菜单变成"点消息才有、点空白没有"
            // 的割裂交互：用户分不清哪些地方能右键。
            //
            // 现在：**整个消息区都能右键**，菜单只有「清空对话」一项。
            // 复制改由"拖选文字 + Ctrl+C"承担（T-967 已实现 selectByMouse），
            // 这是文本选择的标准交互，比右键菜单更符合直觉，也不再和右键抢入口。
            //
            // ⚠ 层级要点：这个 MouseArea 必须**先声明、且 z 低于 ListView**，
            // 并且只吃右键盘（acceptedButtons: Qt.RightButton），
            // 否则会盖住 delegate 里的左键拖选与滚动。
            // 气泡上的 MouseArea 仍保留 RightButton——它会先命中并
            // **自己弹同一个菜单**，所以点在气泡上也能打开（体验一致）；
            // 那层只是"就近响应"，不是唯一入口。
            MouseArea {
                anchors.fill: parent
                acceptedButtons: Qt.RightButton
                cursorShape: Qt.ArrowCursor
                onClicked: function(mouse) {
                    ctxMenu.popupAt(mouse.x, mouse.y, msgArea)
                }
            }

            ListView {
                id: msgList
                objectName: "msgList"
                anchors.fill: parent
                anchors.leftMargin: 20
                anchors.rightMargin: 20
                anchors.topMargin: 12
                clip: true
                spacing: 12
                model: conversation ? conversation.messages : []

                // ── T-970：**彻底移除"自动贴底跟随"**（第三次返修，用户拍板）──
                // 用户原话：「我是感觉你设计的功能有问题，一键置底怎么会和页面滚动
                // 有冲突，页面置底你就把他当作一个常驻按钮放在右键菜单吧，
                // 不需要做到页面上，手动触发时，再置底。」
                //
                // 为什么这才是正解（前三次修法全错在这里）：
                // 前三版（stickyToBottom → bottomRetries → bottomDeadline）都在
                // 「自动跟随」这个**前提**里打补丁。而冲突正是这个前提造成的：
                //   自动跟随要不断 positionViewAtEnd() 改 contentY，
                //   用户滚动也要改 contentY，
                //   两者抢**同一个属性**，只能靠"谁先谁后"的时序去调和。
                //   而时序又依赖 delegate 懒创建、流式增量、窗口拉伸……
                //   只要有一条路径没想到（本次就是 contentHeightChanged
                //   在用户滚动时被自己触发），就表现为"用户滚不动"。
                // 改成**只有用户主动置底才置底**之后，用户滚动期间
                // 没有任何代码去改 contentY —— 冲突从根上消失，无需再调和。
                //
                // 保留的 followBottom **不驱动滚动**，只回答一个问题：
                // "新消息到达时，该不该把视图带到最新"。
                // 用户正在上翻读历史时必须回答 false，否则新消息会把他拽走。
                property bool followBottom: true

                // ── 为什么置底要重试，而不是调一次 positionViewAtEnd() ──
                // T-967 实测：首次截图时列表停在第 11 条（共 15 条）。
                // 原因是 delegate **懒创建**——调用那一刻只有前若干条有真实高度，
                // 后面的还是估算值，滚到估算位置后真实高度撑开，位置又偏了。
                //
                // ── 为什么这个重试不会像以前那样失控 ──────────────────
                // **没有任何信号会重新启动它**。唯一入口是 jumpToBottom()
                // （用户点菜单「置底」/ 点发送 / 首次进页面），
                // 截止时间在那里一次性写死；定时器自己不续期，外部也无人续期。
                // 以前的 bottomSync 是被 onContentHeightChanged 反复 restart() 的，
                // 那才是"永不停止、每 16ms 抢一次 contentY"的根源。
                property double jumpDeadline: 0

                function jumpToBottom() {
                    jumpDeadline = Date.now() + 320
                    positionViewAtEnd()
                    jumpSync.restart()
                }

                Timer {
                    id: jumpSync
                    interval: 16
                    repeat: true
                    running: false
                    onTriggered: {
                        // 到顶或超时即停。atYEnd 为真是最理想的退出条件。
                        if (msgList.atYEnd || Date.now() >= msgList.jumpDeadline) {
                            running = false
                            return
                        }
                        msgList.positionViewAtEnd()
                    }
                }

                // ── 滚轮/拖动：只记录"用户是否在看历史"，**绝不改 contentY** ──────
                // 这是与前三版最本质的区别：现在没有任何 handler 在滚动时
                // 调 positionViewAtEnd()，用户滚到哪就停在哪。
                //
                // followBottom 的唯一作用：新消息到达时决定要不要把视图
                // 带到最新。用户正在上翻读历史 → false → 新消息不打扰他。
                // 用户滚回底部 → true → 下次新消息自动可见。
                // （这不是"自动跟随"，是"新消息不打扰正在读历史的人"。）
                WheelHandler {
                    onWheel: function(event) {
                        // 向上（看历史）立刻停掉 follow，不等计时器；
                        // 向下交给 wheelIntent 按最终位置定——滚到一半时
                        // 不能就说"回到底部了"，否则新消息会在半途把他拽走。
                        if (event.angleDelta.y > 0)
                            msgList.followBottom = false
                        wheelIntent.restart()
                        event.accepted = false   // 让 ListView 自己处理滚动
                    }
                }
                Timer {
                    id: wheelIntent
                    interval: 140
                    onTriggered: {
                        // 停在底部 → 恢复"新消息可打扰"；停在中间 → 保持不打扰。
                        msgList.followBottom = msgList.atYEnd
                    }
                }

                // ── T-970：信号只用来"决策是否跟随"，不再用来"驱动滚动" ──
                // 以前这里是 syncToBottom()，一旦窗口没关就会 positionViewAtEnd()
                // 抢滚动。现在最多只调一次 jumpToBottom()——
                // 且**只在 followBottom 为真**（用户本就在底部）时才调，
                // 用户在读历史时这条路完全不碰 contentY。
                onCountChanged: {
                    if (followBottom)
                        jumpToBottom()
                }

                // 首屏：用户还没滚动过，处于底部是合理预期。
                Component.onCompleted: {
                    followBottom = true
                    jumpToBottom()
                }

                // 拖动/甩动结束：按最终位置更新 followBottom（同样不动 contentY）。
                onMovementEnded: {
                    followBottom = atYEnd
                }

                delegate: Item {
                    width: msgList.width
                    // 行高读 bubble.height 结果值（不用 implicitHeight，防循环绑定）。
                    height: bubble.height

                    Rectangle {
                        id: bubble
                        readonly property bool isUser: modelData.role === "user"
                        readonly property var imgs: modelData.images || []
                        readonly property bool hasImgs: imgs.length > 0
                        readonly property real maxBubbleW: msgList.width * 0.78
                        // 文字可用宽度（单向，唯一算宽度处）。有图时至少给缩略图留宽。
                        readonly property real textW: Math.min(maxBubbleW - 28,
                                                               Math.max(bubbleText.implicitWidth,
                                                                        hasImgs ? 168 : 0))

                        x: isUser ? parent.width - width : 0
                        width: textW + 28
                        height: bubbleCol.implicitHeight + 24
                        radius: theme.radiusMedium
                        color: isUser ? theme.accentSoft : theme.cardBg
                        border.width: isUser ? 0 : 1
                        border.color: theme.cardBorder

                        // ── T-970：气泡上的右键 = 清空对话（与空白处同一个菜单）──
                        // 气泡保留这层是为了"点哪都能开"，不是复制入口。
                        // 复制功能已移除（理由见 msgArea 上方注释）：
                        // 菜单只有「清空对话」一项，右键在哪都做同一件事，
                        // 交互才不会有"这块能点那块不能点"的割裂感。
                        // 只用 acceptedButtons=RightButton，左键留给拖选文字。
                        MouseArea {
                            anchors.fill: parent
                            acceptedButtons: Qt.RightButton
                            cursorShape: Qt.ArrowCursor
                            onClicked: function(mouse) {
                                ctxMenu.popupAt(mouse.x, mouse.y, this)
                            }
                        }

                        // ⚠ 绝不 anchors.fill: parent（会让 implicitWidth 依赖 width 成环，
                        // QML 静默放弃绑定 → 消息叠在同一点，T-286 实测坑）。
                        // width 由 textW 单向给定，height 读 Column.implicitHeight。
                        Column {
                            id: bubbleCol
                            x: 14
                            y: 12
                            width: bubble.textW
                            spacing: theme.spaceSm

                            // T-967：可拖选 —— 原来只有 Text 不能选，用户无法复制片段。
                            // TextEdit + readOnly 而不是 TextArea：TextArea 自带背景/内边距，
                            // 会把气泡高度和宽度算歪（§6.2 实测过 TextArea 的坑）。
                            // 这里用 TextEdit（基础类型），显式给 height，不让它撑参数。
                            TextEdit {
                                id: bubbleText
                                width: parent.width
                                text: modelData.content
                                // 纯文本渲染，避免消息里的 <b> 之类被当富文本解析
                                textFormat: TextEdit.PlainText
                                wrapMode: TextEdit.Wrap
                                readOnly: true
                                selectByMouse: true
                                // 选中高亮用系统色，避免 R1（颜色字面量）约束
                                selectionColor: theme.selectionBg
                                selectedTextColor: theme.textPrimary
                                font.pixelSize: theme.fontBody
                                color: theme.textPrimary
                                // lineHeight 在 TextEdit 上不受支持（Text 才有），
                                // 用行高令牌换算成像素高度差会比硬编码更脆，故不设。
                                height: contentHeight
                                visible: text.length > 0
                                // 拖选时不要把它当成可聚焦控件抢走 Tab 焦点
                                activeFocusOnTab: false
                                cursorVisible: false
                            }

                            // T-941：用户消息的图片缩略图（file:// 读本地临时文件）。
                            Flow {
                                width: parent.width
                                spacing: theme.spaceXs
                                visible: bubble.hasImgs
                                Repeater {
                                    model: bubble.imgs
                                    Image {
                                        source: "file:///" + modelData
                                        width: 80
                                        height: 80
                                        fillMode: Image.PreserveAspectCrop
                                        asynchronous: true
                                        clip: true
                                    }
                                }
                            }
                        }
                    }
                }
            }

            // ── T-970：页面上的悬浮置底按钮**已移除**，改为右键菜单里的常驻项 ──
            // 用户原话：「页面置底你就把他当作一个常驻按钮放在右键菜单吧，
            // 不需要做到页面上，手动触发时，再置底。」
            //
            // 为什么删掉悬浮按钮是对的：
            // 它是"自动跟随"这套设计的配套件——因为有自动跟随，才会有
            // "跟随被中断了、需要用户手动恢复"这个状态，才需要一个按钮
            // 在 atBottom 为 false 时冒出来提示。既然自动跟随整个去掉了，
            // 这个按钮的**存在理由也随之消失**。
            // 留在页面上只会变成一个"平常看不见、突然冒出来"的干扰物，
            // 而且和滚动共用右下角区域。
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
            // 有待发图时加高容纳预览条（T-941）
            Layout.preferredHeight: page.pendingImages.length > 0 ? 168 : 96
            Layout.margins: 16
            radius: theme.radiusMedium
            color: theme.cardBg
            border.width: 1
            border.color: inputArea.activeFocus ? theme.fieldBorderFocus : theme.fieldBorder

            // T-941：待发图片预览条（Ctrl+V 贴入，点 × 撤销，最多 4 张）
            Flow {
                id: pendingStrip
                anchors.left: parent.left
                anchors.right: parent.right
                anchors.top: parent.top
                anchors.margins: 12
                spacing: theme.spaceSm
                visible: page.pendingImages.length > 0
                Repeater {
                    model: page.pendingImages
                    Item {
                        width: 56
                        height: 56
                        Image {
                            anchors.fill: parent
                            source: "file:///" + modelData
                            fillMode: Image.PreserveAspectCrop
                            asynchronous: true
                            clip: true
                        }
                        // 撤销按钮（右上角 ×）
                        Rectangle {
                            anchors.right: parent.right
                            anchors.top: parent.top
                            width: 18
                            height: 18
                            radius: width / 2
                            color: theme.surfaceDark
                            IconGlyph {
                                anchors.centerIn: parent
                                name: "win-close"
                                size: 10
                                color: theme.textOnAccent
                            }
                            MouseArea {
                                anchors.fill: parent
                                cursorShape: Qt.PointingHandCursor
                                onClicked: page.removeImage(index)
                            }
                        }
                    }
                }
            }

            // 粘贴提示（免费通道不支持/超 4 张等）
            Text {
                id: pasteHintText
                anchors.left: parent.left
                anchors.right: parent.right
                anchors.top: parent.top
                anchors.margins: 12
                text: page.pasteHint
                font.pixelSize: theme.fontHint
                color: theme.hintErrorText
                wrapMode: Text.Wrap
                visible: page.pasteHint.length > 0 && page.pendingImages.length === 0
            }

            TextArea {
                id: inputArea
                objectName: "chatInput"
                anchors.left: parent.left
                anchors.right: parent.right
                anchors.bottom: parent.bottom
                anchors.top: page.pendingImages.length > 0 ? pendingStrip.bottom : parent.top
                anchors.margins: 12
                anchors.rightMargin: 96
                // T-967：原文案只写"Ctrl+V 贴图"，而实际行为是"有图贴图、无图粘文字"，
                // 用户看到提示会以为贴文字不生效。改成两种都说清楚。
                placeholderText: qsTr("说点什么…  Enter 发送 / Shift+Enter 换行 / Ctrl+V 粘贴图片或文字")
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

                // Enter 发送、Shift+Enter 换行、Ctrl+V 贴图或贴文字（T-941 / T-967）。
                // 用 Keys 而不是 onAccepted：TextArea 的 accepted 只在单行模式下触发。
                Keys.onPressed: function(ev) {
                    if (ev.key === Qt.Key_Return || ev.key === Qt.Key_Enter) {
                        if (ev.modifiers & Qt.ShiftModifier) return   // 让 TextArea 自己插入换行
                        ev.accepted = true
                        page.send()
                        return
                    }
                    if (ev.key === Qt.Key_V && (ev.modifiers & Qt.ControlModifier)) {
                        // ── T-967：这里原来是**无条件** `ev.accepted = true` 后调
                        // pasteImage()，于是剪贴板里是文字时也把它吞掉了：
                        // pasteImage() 拿不到图就 return，文字既没进输入框也没提示，
                        // 用户体感就是"编辑框不支持复制"。
                        //
                        // 现在先问"有没有图"：有图才贴图（并吃掉事件），
                        // 没图就**不 accepted**，把 Ctrl+V 原样交还 TextArea 正常粘贴。
                        // 链接/多行文档/任意文字因此都走系统默认粘贴，不需要特判。
                        if (conversation && conversation.clipboardHasImage()) {
                            ev.accepted = true
                            page.pasteImage()
                        }
                        return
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
                opacity: inputArea.text.trim() !== "" || page.pendingImages.length > 0 || (conversation && conversation.busy) ? 1.0 : 0.45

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
        const imgs = page.pendingImages
        if ((text === "" && imgs.length === 0) || conversation.busy) return
        // T-941：有待发图走 sendMessageWithImages，纯文字走 sendMessage。
        const ok = imgs.length > 0
                   ? conversation.sendMessageWithImages(text, imgs)
                   : conversation.sendMessage(text)
        if (ok) {
            inputArea.text = ""
            page.pendingImages = []
            page.pasteHint = ""
            // T-967：发出后无条件回到"贴底跟随"。
            // 用户主动发了消息，语义上就是"我要看最新"，此时即使他刚才在上翻，
            // 也应回到最新（微信/Telegram 同样是这个行为）。
            page.jumpToBottom()
        }
    }

    // ---- T-970：消息区右键菜单（只剩「清空对话」）----
    // 为什么自绘而不 import QtQuick.Controls 的 Menu：项目没有现成菜单组件，
    // 而 Controls 的 Menu 默认样式（阴影、圆角、高亮色）与 UI-DESIGN-SPEC 不符，
    // 且 R1/R2/R6 要求所有颜色/字号/圆角走令牌——自绘反而更容易合规。
    //
    // T-970 变更：**移除「复制」**。用户原话：「把右键菜单的复制功能去掉吧，
    // 现在功能交互有问题」。复制改由"拖选文字 + Ctrl+C"承担（TextEdit.selectByMouse），
    // 这是文本选择的标准交互，比右键菜单更符合直觉。
    // 菜单只剩一项，`targetIndex` / `targetHasText` 随之删除——
    // 清空是对整个列表的操作，与"右键在哪条消息上"无关。
    Popup {
        id: ctxMenu

        // ── 尺寸必须在这里给死值，不能在 background 里由 contentItem 反推 ──
        // ❌ 初版写法（错，T-969 实测发现）：
        //      background.implicitWidth: menuCol.implicitWidth + 12
        //      contentItem 的子项:       width: menuCol.width - 12
        //    这构成环：
        //      menuCol.width ← Popup.width ← background.implicitWidth
        //        ← menuCol.implicitWidth ← 子项 width ← menuCol.width
        //    QML 解不开这种环，只能停在初值上——**菜单实际只有 12×12**，
        //    贴在窗口左上角，肉眼等同"没弹出来"。而它**不报任何错**：
        //    绑定环只是静默不生效，运行时日志一片干净。
        //    这正是"日志无 TypeError 但界面没变化"的原因。
        // ✅ 正确做法：宽度用常量（菜单项宽度 = menuW - 12），高度按行数算死。
        //    T-970 起菜单有**两项**（置底 / 清空），故 height = 6+32+2+32+6 = 78。
        //    行距 2 与 contentItem 的 spacing 一致，改任一处必须同步。
        readonly property int menuW: 132
        width: menuW
        height: 78
        padding: 0
        closePolicy: Popup.CloseOnEscape | Popup.CloseOnPressOutside
        parent: Overlay.overlay

        // T-970：不再需要 onClosed 清引用——菜单只剩"清空"一项，
        // 它不依赖"当前指向哪条消息"，故 page 侧不再持有 ctxMenu 引用。
        // （原 onClosed 是为了避免 page.ctxMenu 指向已关闭的菜单。）

        // 在 item 内的 (px,py) 处弹出。
        // 为什么要自己算坐标：parent 是 Overlay.overlay，Popup 的 x/y 是**相对 overlay** 的，
        // 不给就默认 0,0（弹在窗口左上角，看起来像"没弹"）。
        // 用 mapToItem 而不是 mouse.x/y 直接用：delegate 里的坐标是气泡局部的，
        // 必须先映射到 overlay，再夹到窗口内——否则点右侧气泡时菜单会顶出右边界。
        function popupAt(px, py, item) {
            // ⚠ 这里必须用 parent，不能写 `overlay`：
            //    `overlay` 只是 Popup 的**附加属性名**（Overlay.overlay），
            //    不是能直接引用的标识符。写成 overlay 会抛
            //      ReferenceError: overlay is not defined
            //    而这个 Popup 已经 `parent: Overlay.overlay`，所以 parent 就是它。
            var ov = parent
            var p = item.mapToItem(ov, px, py)
            var ow = ov ? ov.width : 0
            var oh = ov ? ov.height : 0
            var gx = Math.max(4, Math.min(p.x, ow - width - 4))
            var gy = Math.max(4, Math.min(p.y, oh - height - 4))
            x = gx
            y = gy
            open()
        }

        background: Rectangle {
            radius: theme.radiusControlSpec
            color: theme.cardBg
            border.width: 1
            border.color: theme.cardBorder
        }

        contentItem: Column {
            id: menuCol
            spacing: 2
            topPadding: 6
            bottomPadding: 6
            leftPadding: 6
            rightPadding: 6

            // ── 菜单项 1：置底（T-970：从页面悬浮按钮搬到这里）──────────
            // 用户要求「当作一个常驻按钮放在右键菜单里，手动触发时再置底」。
            // "常驻"= 不根据 atYEnd 显隐，永远在，用户不用猜它什么时候在。
            Rectangle {
                id: jumpItem
                width: ctxMenu.menuW - 12
                height: 32
                radius: theme.radiusSmall
                color: jumpItemHover.hovered ? theme.btnSecondaryHover : "transparent"

                HoverHandler {
                    id: jumpItemHover
                    cursorShape: Qt.PointingHandCursor
                }

                Row {
                    anchors.left: parent.left
                    anchors.leftMargin: 10
                    anchors.verticalCenter: parent.verticalCenter
                    spacing: 8

                    IconGlyph {
                        anchors.verticalCenter: parent.verticalCenter
                        name: "action-jump-bottom"
                        size: 14
                        color: theme.inkSecondary
                    }
                    Text {
                        anchors.verticalCenter: parent.verticalCenter
                        text: qsTr("置底")
                        font.pixelSize: theme.fontBody
                        color: theme.textPrimary
                    }
                }

                MouseArea {
                    anchors.fill: parent
                    cursorShape: Qt.PointingHandCursor
                    onClicked: {
                        ctxMenu.close()
                        page.jumpToBottom()
                    }
                }
            }

            // 菜单项：图标 + 文字，悬停变色。
            // 为什么手写而不是 Repeater 遍历数组：图标名若写成 modelData.icon，
            // check-capability-sync 的 B3 静态扫描抓不到字面量，会误判「图标无落点」。
            // 图标落点必须可被门禁验证，故宁可重复这十几行。
            Rectangle {
                id: clearItem
                width: ctxMenu.menuW - 12
                height: 32
                radius: theme.radiusSmall
                color: clearItemHover.hovered ? theme.btnSecondaryHover : "transparent"

                HoverHandler {
                    id: clearItemHover
                    cursorShape: Qt.PointingHandCursor
                }

                Row {
                    anchors.left: parent.left
                    anchors.leftMargin: 10
                    anchors.verticalCenter: parent.verticalCenter
                    spacing: 8

                    IconGlyph {
                        anchors.verticalCenter: parent.verticalCenter
                        name: "action-clear"
                        size: 14
                        color: theme.inkSecondary
                    }
                    Text {
                        anchors.verticalCenter: parent.verticalCenter
                        text: qsTr("清空对话")
                        font.pixelSize: theme.fontBody
                        color: theme.textPrimary
                    }
                }

                MouseArea {
                    anchors.fill: parent
                    cursorShape: Qt.PointingHandCursor
                    onClicked: {
                        ctxMenu.close()
                        page.confirmClear = true
                    }
                }
            }
        }
    }

    // ---- T-967：清空确认 ----
    // 彻底清空不可撤销（用户拍板含模型历史），必须先问一次。
    Popup {
        id: confirmDialog
        visible: page.confirmClear
        modal: true
        padding: 0
        closePolicy: Popup.CloseOnEscape
        parent: Overlay.overlay
        anchors.centerIn: Overlay.overlay

        background: Rectangle {
            implicitWidth: 320
            implicitHeight: confirmCol.implicitHeight + 40
            radius: theme.radiusMedium
            color: theme.cardBg
            border.width: 1
            border.color: theme.cardBorder
        }

        contentItem: Column {
            id: confirmCol
            spacing: 12
            padding: 20

            Text {
                text: qsTr("清空聊天列表？")
                font.pixelSize: theme.fontBodySpec
                font.weight: Font.Medium
                color: theme.textPrimary
            }
            Text {
                width: 280
                text: qsTr("所有消息和对话上下文都会被删除，无法恢复。")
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
                    color: cancelHover.hovered ? theme.btnSecondaryHover : theme.btnSecondaryBg
                    border.width: 1
                    border.color: theme.borderControl
                    HoverHandler { id: cancelHover; cursorShape: Qt.PointingHandCursor }
                    Text {
                        anchors.centerIn: parent
                        text: qsTr("取消")
                        font.pixelSize: theme.fontOption
                        color: theme.btnSecondaryText
                    }
                    MouseArea {
                        anchors.fill: parent
                        cursorShape: Qt.PointingHandCursor
                        onClicked: page.confirmClear = false
                    }
                }

                Rectangle {
                    width: 64; height: 30
                    radius: theme.radiusSmall
                    color: clearHover.hovered ? theme.accentHover : theme.accent
                    HoverHandler { id: clearHover; cursorShape: Qt.PointingHandCursor }
                    Text {
                        anchors.centerIn: parent
                        text: qsTr("清空")
                        font.pixelSize: theme.fontOption
                        color: theme.textOnAccent
                    }
                    MouseArea {
                        anchors.fill: parent
                        cursorShape: Qt.PointingHandCursor
                        onClicked: page.doClear()
                    }
                }
            }
        }
    }
}