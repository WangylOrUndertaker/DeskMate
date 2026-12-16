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

    // T-967：滚动到底部并恢复"贴底跟随"。
    // 只 positionViewAtEnd() 不改 stickyToBottom 的话，下一帧 onAtYEndChanged
    // 虽然会把 sticky 置回 true，但在快速连续消息下可能又被打断，故显式置位。
    function jumpToBottom() {
        msgList.stickyToBottom = true
        msgList.bottomRetries = 0
        msgList.positionViewAtEnd()
        // 一次可能没到底（delegate 懒创建），交给 listView 内同一个校正定时器收尾
        msgList.syncToBottom()
    }

    // T-967：当前打开的上下文菜单（同一时刻只允许一个）
    property var ctxMenu: null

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
            Layout.fillWidth: true
            Layout.fillHeight: true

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

                // ── T-967：为什么会"发一条就跳回顶部" ──────────────────────
                // `messages` 是 Q_PROPERTY(QVariantList)，`messagesChanged` 每次都由
                // ConversationExtension::messages() **重新构造整个列表**返回。
                // ListView 拿到的是"一个新 model"，于是把滚动位置重置为 0 ——
                // 原写法 `onCountChanged: if (atYEnd) positionViewAtEnd()` 因此永远无效：
                // atYEnd 是在 model 已被替换（contentY 已归零）之后才求值的，
                // 此时列表在顶部，atYEnd 恒为 false，`positionViewAtEnd()` 一次也不会执行。
                //
                // 修法：**在 model 变化之前**把"用户是否停在底部"记下来。
                // `aboutToChange` 没有现成信号，所以用两个互补的判据：
                //   ① 每次滚动/尺寸变化时刷新 stickyToBottom（用 atYEnd 的实时值）；
                //   ② onCountChanged 时如果 stickyToBottom 为真就回到底部，
                //      否则保持不动（用户正在上翻读历史，不能被拽回来）。
                // stickyToBottom 默认 true：首次进页面、以及用户从未滚动过时，
                // 期望"新消息出现在眼前"而不是停在第一屏。
                property bool stickyToBottom: true
                readonly property bool atBottom: atYEnd

                // ── 为什么 positionViewAtEnd() 一次不够（T-967 实测）────────
                // 首次截图核验时列表**停在第 11 条**（共 15 条），置底按钮亮着——
                // 说明 positionViewAtEnd() 跑了但没到底。原因是 ListView 的
                // delegate 是**懒创建**的：调用那一刻只有前若干条有真实高度，
                // 后面的还是估算值，滚到估算位置后真实高度撑开，位置又偏了。
                //
                // ⚠ 这里踩过一次自己的坑，记下来免得后人重犯：
                // 一开始还写了 `onAtYEndChanged: stickyToBottom = atYEnd`，
                // 结果**正是它把修复废掉的**——positionViewAtEnd() 没真正到底时
                // atYEnd 仍是 false，于是这行把 stickyToBottom 置回 false，
                // 重试逻辑随即失效（syncToBottom 一进门就 return），列表永远停在中途。
                //
                // 正确分工：**stickyToBottom 只表达"用户意图"，不由几何自动推导。**
                //   · 用户滚轮/拖动后 → 按滚动结果决定（见 WheelHandler / onMovementEnded）
                //   · 用户发消息、点置底按钮 → 强制置 true
                //   · 程序自己滚动（含 model 整体替换）→ 一律不改它
                property int bottomRetries: 0
                function syncToBottom() {
                    if (!stickyToBottom)
                        return
                    positionViewAtEnd()
                    bottomRetries = 0
                    bottomSync.restart()
                }

                // 布局稳定前反复校正。atYEnd 一旦为真就停，不会空转。
                Timer {
                    id: bottomSync
                    interval: 16
                    repeat: true
                    running: false
                    onTriggered: {
                        if (!msgList.stickyToBottom || msgList.atYEnd
                                || msgList.bottomRetries >= 8) {
                            running = false
                            return
                        }
                        msgList.bottomRetries++
                        msgList.positionViewAtEnd()
                    }
                }

                // 滚轮：让 ListView 自己滚动（accepted 保持 false），滚完再按结果定意图。
                //
                // ── T-969：为什么"有时候发完消息就滚不动"──────────────────
                // 原来这里只有 wheelIntent（140ms 后才把 stickyToBottom 更新为 atYEnd），
                // 而 `onContentHeightChanged: syncToBottom()` 是**同步**的。
                // 于是下面这条时序会出现：
                //   t=0    用户滚轮向上 → ListView 开始滚 → onWheel 启动 140ms 计时
                //   t=0    同帧内 contentHeight 因 delegate 懒创建/流式回复变了
                //          → syncToBottom() 读到 stickyToBottom 还是 **true**
                //          → positionViewAtEnd() 把列表**拽回底部**
                //   t=140  wheelIntent 触发，此时 atYEnd 为 true → stickyToBottom 保持 true
                // 结果：用户怎么滚都被弹回底部，看起来就是"页面滚不动了"。
                // 打字发消息时 contentHeight 恰好在高频变化，所以这个 bug 表现为
                // "有些时候发送消息后不能滚动"——不是随机，是**恰好撞上 contentHeight 变化**。
                //
                // 修法：**滚轮一发生就立刻把意图置 false**（同步、不等计时器），
                // 让整个 140ms 窗口内的 syncToBottom() 都不再动手；
                // 计时器只负责在滚动停下来之后，按**最终**位置重新校准一次意图
                // （滚回底部时它要能恢复 true，否则下次新消息不会自动跟随）。
                // 方向：只要是"向上"就一定是想离开底部；向下则交给计时器按 atYEnd 定。
                WheelHandler {
                    onWheel: function(event) {
                        if (event.angleDelta.y > 0)
                            msgList.stickyToBottom = false
                        else if (event.angleDelta.y < 0)
                            msgList.stickyToBottom = true
                        wheelIntent.restart()
                        event.accepted = false
                    }
                }
                Timer {
                    id: wheelIntent
                    interval: 140
                    onTriggered: msgList.stickyToBottom = msgList.atYEnd
                }

                // 内容高度变化（新消息、窗口拉伸、delegate 布局落定）时跟着贴底。
                // 用 contentHeight 而非 count：同一条消息的流式增量也会改变布局。
                onContentHeightChanged: syncToBottom()

                onCountChanged: syncToBottom()
                Component.onCompleted: syncToBottom()

                // 拖动/甩动结束：这一次是用户主动滚的，按结果更新意图。
                onMovementEnded: stickyToBottom = atYEnd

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

                        // T-967：消息右键菜单（复制全文 / 清空列表）。
                        // 用 MouseArea 的 acceptedButtons=RightButton 单独接管右键，
                        // 不干扰左键（左键要留给拖选文字）。
                        MouseArea {
                            anchors.fill: parent
                            acceptedButtons: Qt.RightButton
                            cursorShape: Qt.ArrowCursor
                            onClicked: function(mouse) {
                                page.ctxMenu = ctxMenu
                                ctxMenu.targetIndex = index
                                ctxMenu.targetHasText = (modelData.content || "").length > 0
                                // ⚠ T-969 修了两处，**两处都让菜单"看起来没反应"**：
                                //
                                // ① 原来写的是 ctxMenu.popup()。QtQuick.Controls 2 的
                                //    Popup 只有 open()/close()，`popup` 是**属性**
                                //    （popup(item,...) 静态辅助属于 Menu 一系），
                                //    对它调用 () 直接抛
                                //      TypeError: Property 'popup' of object Popup_... is not a function
                                //
                                // ② 就算改对 open()，也只会在 (0,0) 弹一个 12×12 的点
                                //    （尺寸环形绑定的问题，见 ctxMenu 定义处注释）。
                                //
                                // 这条链能一路躲过交付，是因为 QML 运行时错误**只进日志、
                                // 界面上什么都不显**；E28~E31 又全是 C++ 判据。
                                // 教训：UI 入口必须按真实点击验证（verify_ctxmenu_scroll.py）。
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

            // ---- T-967：一键置底（复用了预留图标 action-jump-bottom，T-921 无落点项）----
            // 只在用户上翻、看不到最新消息时出现。悬浮在右下角，点击回到底部并恢复贴底跟随。
            Rectangle {
                id: jumpBottomBtn
                objectName: "jumpBottomBtn"
                anchors.right: parent.right
                anchors.bottom: parent.bottom
                anchors.rightMargin: 28
                anchors.bottomMargin: 12
                width: 32
                height: 32
                radius: width / 2
                color: jumpHover.hovered ? theme.btnSecondaryHover : theme.cardBg
                border.width: 1
                border.color: theme.cardBorder
                visible: !msgList.atBottom
                opacity: visible ? 1 : 0

                HoverHandler { id: jumpHover; cursorShape: Qt.PointingHandCursor }

                IconGlyph {
                    anchors.centerIn: parent
                    name: "action-jump-bottom"
                    size: 16
                    color: theme.inkSecondary
                }

                MouseArea {
                    anchors.fill: parent
                    cursorShape: Qt.PointingHandCursor
                    onClicked: page.jumpToBottom()
                }

                Behavior on opacity { NumberAnimation { duration: theme.animFast } }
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

    // ---- T-967：消息上下文菜单 ----
    // 为什么自绘而不 import QtQuick.Controls 的 Menu：项目没有现成菜单组件，
    // 而 Controls 的 Menu 默认样式（阴影、圆角、高亮色）与 UI-DESIGN-SPEC 不符，
    // 且 R1/R2/R6 要求所有颜色/字号/圆角走令牌——自绘反而更容易合规。
    Popup {
        id: ctxMenu
        // 目标消息下标与"有没有文字可复制"。图片消息也可能有文字，两者独立判断。
        property int targetIndex: -1
        property bool targetHasText: false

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
        //    菜单是固定两项，行数不会变，估算成死值是安全的。
        readonly property int menuW: 132
        width: menuW
        height: 88
        padding: 0
        closePolicy: Popup.CloseOnEscape | Popup.CloseOnPressOutside
        parent: Overlay.overlay

        // 关闭后清掉引用，避免 page.ctxMenu 指向一个已关的菜单
        onClosed: if (page.ctxMenu === ctxMenu) page.ctxMenu = null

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

            // 菜单项：图标 + 文字，悬停变色。
            // 为什么手写两条而不是 Repeater 遍历数组：图标名若写成 modelData.icon，
            // check-capability-sync 的 B3 静态扫描抓不到字面量，会误判「图标无落点」。
            // 图标落点必须可被门禁验证，故宁可重复这十几行。两条菜单项各自独立，
            // 也免去为"哪一项禁用"再传一个 enabled 字段。
            Rectangle {
                id: copyItem
                width: ctxMenu.menuW - 12
                height: 32
                radius: theme.radiusSmall
                color: copyHover.hovered && ctxMenu.targetHasText ? theme.btnSecondaryHover : "transparent"
                opacity: ctxMenu.targetHasText ? 1 : 0.45

                HoverHandler {
                    id: copyHover
                    cursorShape: ctxMenu.targetHasText ? Qt.PointingHandCursor : Qt.ArrowCursor
                }

                Row {
                    anchors.left: parent.left
                    anchors.leftMargin: 10
                    anchors.verticalCenter: parent.verticalCenter
                    spacing: 8

                    IconGlyph {
                        anchors.verticalCenter: parent.verticalCenter
                        name: "doc"
                        size: 14
                        color: theme.inkSecondary
                    }
                    Text {
                        anchors.verticalCenter: parent.verticalCenter
                        text: qsTr("复制")
                        font.pixelSize: theme.fontBody
                        color: theme.textPrimary
                    }
                }

                MouseArea {
                    anchors.fill: parent
                    enabled: ctxMenu.targetHasText
                    cursorShape: ctxMenu.targetHasText ? Qt.PointingHandCursor : Qt.ArrowCursor
                    onClicked: {
                        ctxMenu.close()
                        if (conversation)
                            conversation.copyMessageToClipboard(ctxMenu.targetIndex)
                    }
                }
            }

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
                        text: qsTr("清空列表")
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