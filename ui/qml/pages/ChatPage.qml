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
    // D-92：免费通道已删，是否支持图片由付费服务端如实报错；
    // supportsImages() 恒 true，此处保留调用以便将来按通道细分。
    property string pasteHint: ""
    function pasteImage() {
        if (!conversation) return
        if (pendingImages.length >= maxImages) {
            pasteHint = tr.id("#000066").arg(maxImages)
            return
        }
        if (!conversation.supportsImages()) {
            pasteHint = tr.id("#000067")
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

    // 置底（D-90）：右键菜单「置底」/ 发送时调用。
    // 延迟一帧确保新消息的 delegate 已创建、contentHeight 已含它，置底落在最终位置。
    // 不设任何"自动跟随"副作用：置底只是"我现在想看最新"，用户下次上翻读历史仍不打扰。
    function jumpToBottom() {
        Qt.callLater(msgList.scrollToBottom)
    }

    // T-967：清空确认状态。用户拍板"彻底清空含历史"，不可撤销 →
    // 必须二次确认（DESIGN-SPEC 的破坏性操作用例）。
    property bool confirmClear: false

    function doClear() {
        if (!conversation) return
        conversation.clearHistory()
        confirmClear = false
    }

    // ---- D-92：/技能菜单 ----
    // 输入 / 弹出可本地执行的技能列表（无 AI 配置也能用）。
    // 数据源 = conversation.localSkills()（CapabilityBus 工具注册表，
    // 与 AI function calling 同一份事实源）。选中把用法模板填进输入框，
    // 用户补参数后 Enter 执行（sendMessage 内部识别 / 前缀走 runSlashCommand）。
    property bool skillMenuOpen: false
    property var skillList: []
    property int skillIndex: 0

    // ---- T-996（D-113）：模型回复多格式渲染（Markdown/富文本/代码块/表格/链接…）----
    // 颜色/字号不写死在 C++：这里把 ThemeTokens 令牌组装成主题对象，传 C++ 纯函数
    // （integration/MarkdownRender）产出受控 HTML；气泡/流式用 RichText 展示。
    readonly property var mdTheme: ({
        "text": theme.textPrimary,
        "link": theme.mdLink,
        "codeBg": theme.mdCodeBg,
        "codeText": theme.mdCodeText,
        "inlineCodeBg": theme.mdInlineCodeBg,
        "inlineCodeText": theme.mdInlineCodeText,
        "quoteText": theme.mdQuoteText,
        "quoteBg": theme.mdQuoteBg,
        "tableBorder": theme.mdTableBorder,
        "tableHeadBg": theme.mdTableHeadBg,
        "rule": theme.mdRule,
        "imageLabel": tr.id("#000459"),
        "bodyPx": theme.fontBody,
        "headingMaxPx": theme.mdHeadingMaxPx
    })
    function messageHtml(content, format) {
        if (!conversation) return ""
        return conversation.renderMessageHtml(content, format, page.mdTheme)
    }
    function openLink(url) {
        if (conversation) conversation.openExternalLink(url)
    }

    // ---- T-996：/技能菜单滚动 + 固定（最大）高度 ----
    // 原来 height = 条数 * 64（13 条 → 844px，比窗口还高，弹出就被裁）。
    // 现在最多显示 skillMaxRows 行，超出在菜单内滚动（共享 ScrollArea，D-90/R9）；
    // 头部说明固定在滚动区上方不随内容滚走。
    readonly property int skillRowH: 64
    readonly property int skillMaxRows: 6
    readonly property int skillPadV: 6
    readonly property int skillHeadH: 20
    readonly property int skillVisibleRows: Math.min(Math.max(page.skillList.length, 0), page.skillMaxRows)
    readonly property real skillListH: page.skillVisibleRows * page.skillRowH
    readonly property real skillMenuH: page.skillPadV * 2 + page.skillHeadH + 2 + page.skillListH
    // 键盘上下移动选中项时把该项滚进视口（纯写 ScrollArea 的既有测试接口，不改滚动逻辑）。
    function ensureSkillVisible(idx) {
        if (idx < 0 || !skillScroll) return
        var top = idx * page.skillRowH
        var bottom = top + page.skillRowH - 2
        var curY = skillScroll.contentY
        var vh = skillScroll.viewportHeight
        if (top < curY)
            skillScroll.scrollToForTest(top)
        else if (bottom > curY + vh)
            skillScroll.scrollToForTest(bottom - vh)
    }

    // ---- D-95 Ph3：富 chip 状态（命令词=原子对象，与普通文本分离）----
    property string chipCommand: ""      // 当前 chip 命令显示名（空=无 chip）
    property string chipToolName: ""     // chip 对应工具稳定名
    property string chipParamHint: ""    // 参数占位提示（如"粘贴或输入文件路径"）
    property bool chipMissing: false     // 缺必填参数 → warning

    function openSkillMenu() {
        if (!conversation) return
        skillList = conversation.localSkills()
        skillIndex = 0
        skillMenuOpen = skillList.length > 0
    }
    function closeSkillMenu() { skillMenuOpen = false }
    function pickSkill(idx) {
        if (idx < 0 || idx >= skillList.length) return
        // D-95 Ph3：选中菜单项 → 插入命令 chip（原子对象），**不再填纯文本**。
        // 命令词进 chip，参数区清空待用户补；占位提示告诉用户补什么。
        var sk = skillList[idx]
        page.chipCommand = sk.title
        page.chipToolName = sk.name
        page.chipParamHint = sk.paramHint || tr.id("#000068")
        page.chipMissing = false
        inputArea.text = ""
        closeSkillMenu()
        inputArea.forceActiveFocus()
    }
    function clearChip() {
        page.chipCommand = ""
        page.chipToolName = ""
        page.chipParamHint = ""
        page.chipMissing = false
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
            // D-92：免费通道已删——配置齐全显示模型名，否则提示去设置页配置。
            Text {
                id: modelHint
                anchors.left: parent.left
                anchors.verticalCenter: parent.verticalCenter
                text: conversation && conversation.configured
                      ? conversation.apiModel
                      : tr.id("#000069")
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

            // ── D-90：消息列表改用统一 ScrollArea（Flickable+Column）──────────
            // 此前是 ListView + WheelHandler + 16ms jumpSync 定时器 + followBottom
            // 自动跟随。自动跟随与用户滚动抢同一个 contentY，是"发消息后滚轮卡死、
            // 切页恢复"的根源（D-88：取消竞争，不要调和竞争）。
            //
            // 现在：ScrollArea 立即创建全部消息（Column），contentHeight 一次到位，
            // scrollToBottom() = contentHeight - height 恒对，不再与懒创建搏斗。
            // 滚轮交给 Flickable 原生处理，**没有任何 WheelHandler/定时器改 contentY**。
            //
            // 置底语义（保留 D-88 用户拍板）：
            //   · 进页 / 发送 / 对方回复结束（busy true→false）→ scrollToBottom()。
            //   · 流式增量期间：stickToBottom 仅在用户本就在底部时贴底；
            //     用户上翻读历史 → 不碰 contentY，不打扰。
            //   · 右键菜单「置底」手动触发（常驻项，不随状态显隐）。
            ScrollArea {
                id: msgList
                objectName: "msgList"
                anchors.fill: parent
                anchors.leftMargin: 20
                anchors.rightMargin: 20
                anchors.topMargin: 12
                spacing: 12
                stickToBottom: true

                // 首屏：用户还没滚动过，处于底部是合理预期。
                // D-109：仅会话首次加载置底；切页往返重建时外壳标志已 true，不再抢滚动。
                Component.onCompleted: {
                    if (appShell && !appShell.chatBottomSettled) scrollToBottom()
                }

                // D-109：打开即在对话底部（用户原话「界面一打开就在对话顶部，
                // 我们需要在对话底部」）。根因：历史消息在 initialize/load 时已进
                // m_history，但 Repeater 的 delegate 逐帧创建，Component.onCompleted
                // 那一刻 contentHeight 还没含全部历史，scrollToBottom 落在旧高度
                //（≈顶部）。修法：**仅会话首次加载**（appShell.chatBottomSettled=false）
                // delegate 计数变化时补置底，直到历史全部创建完成（Timer 150ms 无新增
                // 即把外壳标志置 true）；之后切页往返重建 ChatPage 读到 true 就不再补置底，
                // 用户上翻读历史不被抢（守 D-88/D-90，verify_scroll_reply 核心判据）。
                // 标志放外壳（会话级单例）而非页内 property：Loader 切页销毁重建会重置
                // 页内 property，导致往返后误判"首次加载"又抢滚动。
                // 新消息到达时的贴底由 stickToBottom + 发送/回复结束置底负责（既有逻辑）。
                Connections {
                    target: msgRepeater
                    function onCountChanged() {
                        if (appShell && !appShell.chatBottomSettled) {
                            Qt.callLater(msgList.scrollToBottom)
                            settleTimer.restart()
                        }
                    }
                }
                // 首屏加载完成判定：delegate 计数连续 150ms 不再变化即认为历史已
                // 全部创建，把外壳标志置 true（会话级保持，切页往返不再补置底）。
                Timer {
                    id: settleTimer
                    interval: 150
                    onTriggered: if (appShell) appShell.chatBottomSettled = true
                }

                Repeater {
                    id: msgRepeater
                    model: conversation ? conversation.messages : []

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

                            // 气泡上的右键 = 清空对话（与空白处同一个菜单）。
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
                            Column {
                                id: bubbleCol
                                x: 14
                                y: 12
                                width: bubble.textW
                                spacing: theme.spaceSm

                                // 可拖选复制（T-967）。TextEdit 基础类型，显式给 height。
                                // T-996（D-113）：按消息 format 渲染受控 HTML（assistant=Markdown，
                                // user/本地直呈=plain）。渲染结果是安全白名单子集：正文已转义、
                                // 链接仅 http(s)、无 img/script/style；纯文本仍是纯文本不丢换行。
                                TextEdit {
                                    id: bubbleText
                                    objectName: "bubbleText_" + index
                                    width: parent.width
                                    text: page.messageHtml(modelData.content, modelData.format || "")
                                    textFormat: TextEdit.RichText
                                    wrapMode: TextEdit.Wrap
                                    readOnly: true
                                    selectByMouse: true
                                    selectionColor: theme.selectionBg
                                    selectedTextColor: theme.textPrimary
                                    font.pixelSize: theme.fontBody
                                    color: theme.textPrimary
                                    height: contentHeight
                                    visible: text.length > 0
                                    activeFocusOnTab: false
                                    cursorVisible: false
                                    onLinkActivated: function(link) { page.openLink(link) }
                                }

                                // 用户消息的图片缩略图（T-941）。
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
            }

            // ── D-90：对方回复结束（busy true→false）自动置底 ──────────────────
            // 用户原话：「对方完整回复后，你自己调用下置底接口」「回复完成消息后，
            // 自动置底，主动触发一次」。
            // 只在下降沿置底一次；流式增量期间由 ScrollArea.stickToBottom 处理
            //（用户本就在底部才跟随，读历史不打扰）。
            //
            // ⚠ 用 Qt.callLater 延迟一帧：busyChanged 信号到达时，最后一条消息虽已
            // 进 messages 列表，但 Repeater 创建 delegate / Column 更新 implicitHeight
            // 是下一帧的事。立即置底会落在旧高度上。延迟一帧确保 contentHeight 已含
            // 最后一条，置底才落在最终位置。
            Connections {
                target: conversation
                function onBusyChanged() {
                    if (conversation && !conversation.busy)
                        Qt.callLater(msgList.scrollToBottom)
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
                          ? tr.id("#000070") : tr.id("#000071")
                    font.pixelSize: theme.fontHint
                    color: theme.inkTertiary
                }
            }

            // T-996（D-113）：流式回复是模型输出（Markdown），每次增量重算整段受控 HTML
            // 用 RichText 展示（标题/加粗/列表/代码块/链接与最终消息一致，不再"流式纯文本、
            // 落盘后变富文本"闪一下）。Text 的 RichText 支持 linkActivated。
            Text {
                id: streamText
                objectName: "streamingText"
                anchors.left: parent.left
                anchors.right: parent.right
                anchors.top: streamHead.bottom
                anchors.topMargin: 4
                text: {
                    if (!conversation || conversation.streamingText === "")
                        return ""
                    return conversation.renderStreamingHtml(conversation.streamingText, page.mdTheme)
                }
                textFormat: Text.RichText
                font.pixelSize: theme.fontBody
                color: theme.inkSecondary
                wrapMode: Text.Wrap
                lineHeight: 1.5
                visible: text.length > 0
                onLinkActivated: function(link) { page.openLink(link) }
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

            // D-95 Ph3：命令 chip（原子对象）显示在输入区左侧。
            // 有 chip 时输入框左移让位；chip 外参数区是普通文本（R10 保持）。
            CommandChip {
                id: cmdChip
                objectName: "commandChip"
                anchors.left: parent.left
                // D-95 Ph3：chip 与参数首行文字同线（顶对齐），多行输入时不脱节。
                anchors.top: inputArea.top
                anchors.leftMargin: 12
                visible: page.chipCommand !== ""
                commandTitle: page.chipCommand
                commandName: page.chipToolName
                missing: page.chipMissing
                onRemoveRequested: {
                    page.clearChip()
                    inputArea.forceActiveFocus()
                }
            }

            TextArea {
                id: inputArea
                objectName: "chatInput"
                anchors.left: cmdChip.visible ? cmdChip.right : parent.left
                anchors.right: parent.right
                anchors.bottom: parent.bottom
                anchors.top: page.pendingImages.length > 0 ? pendingStrip.bottom : parent.top
                anchors.margins: 12
                anchors.leftMargin: cmdChip.visible ? 6 : 12
                // D-109：全网开关按钮在输入框内（发送按钮左侧），rightMargin 让位 130
                //（发送68+间距+联网28+边距），输入文字不被按钮遮住。
                anchors.rightMargin: 130
                placeholderText: page.chipCommand !== "" ? page.chipParamHint
                                                         : tr.id("#000072")
                font.pixelSize: theme.fontBody
                color: theme.fieldText
                wrapMode: TextArea.Wrap
                selectByMouse: true   // R10（D-93）：输入框必须支持拖选复制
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

                // D-92：输入 / 弹技能菜单；删掉 / 或清空则收起。
                onTextChanged: {
                    if (text === "/")
                        page.openSkillMenu()
                    else if (page.skillMenuOpen && !text.startsWith("/"))
                        page.closeSkillMenu()
                    // D-95 Ph3：开始输入参数 → 清除缺参 warning。
                    if (page.chipMissing && text.trim() !== "")
                        page.chipMissing = false
                }

                // Enter 发送、Shift+Enter 换行、Ctrl+V 贴图或贴文字（T-941 / T-967）。
                // 用 Keys 而不是 onAccepted：TextArea 的 accepted 只在单行模式下触发。
                // D-92：/技能菜单打开时，上下键选择、Enter 选中、Esc 关闭。
                Keys.onPressed: function(ev) {
                    // D-95 Ph3：Backspace 在参数空时 → 整体删 chip（原子对象）。
                    if (ev.key === Qt.Key_Backspace && page.chipCommand !== ""
                        && inputArea.text === "") {
                        ev.accepted = true
                        page.clearChip()
                        return
                    }
                    if (page.skillMenuOpen) {
                        if (ev.key === Qt.Key_Down) {
                            ev.accepted = true
                            page.skillIndex = (page.skillIndex + 1) % page.skillList.length
                            page.ensureSkillVisible(page.skillIndex)
                            return
                        }
                        if (ev.key === Qt.Key_Up) {
                            ev.accepted = true
                            page.skillIndex = (page.skillIndex - 1 + page.skillList.length) % page.skillList.length
                            page.ensureSkillVisible(page.skillIndex)
                            return
                        }
                        if (ev.key === Qt.Key_Return || ev.key === Qt.Key_Enter) {
                            ev.accepted = true
                            page.pickSkill(page.skillIndex)
                            return
                        }
                        if (ev.key === Qt.Key_Escape) {
                            ev.accepted = true
                            page.closeSkillMenu()
                            return
                        }
                    }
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

            // ---- D-109：全网开关按钮（保留，默认关）----
            // 用户明令「我们要全网开关，只是不要白名单」：开关关→只在配置的地方查；
            // 开关开→按路由决策树走全网搜/任意网页。挪在输入框内部右下角（发送按钮左侧），
            // 与输入区融为一体。点一下开/关，hover 提示"联网"。
            Item {
                id: netBtn
                objectName: "netToggle"
                anchors.right: sendBtn.left
                anchors.bottom: parent.bottom
                anchors.rightMargin: 6
                anchors.bottomMargin: 12
                width: theme.iconBtnHitSize
                height: 32

                readonly property bool on: petSettings ? petSettings.webOpenNet : false

                Rectangle {
                    anchors.fill: parent
                    radius: theme.radiusSmall
                    color: netBtn.on ? theme.accentSoft
                         : netMouse.containsMouse ? theme.hoverOverlay : "transparent"
                    Behavior on color { ColorAnimation { duration: theme.animFast } }
                }
                IconGlyph {
                    anchors.centerIn: parent
                    name: "cat-web"
                    size: 16
                    color: netBtn.on ? theme.accent
                         : netMouse.containsMouse ? theme.inkPrimary : theme.inkTertiary
                    Behavior on color { ColorAnimation { duration: theme.animFast } }
                }
                MouseArea {
                    id: netMouse
                    anchors.fill: parent
                    hoverEnabled: true
                    cursorShape: Qt.PointingHandCursor
                    onClicked: if (petSettings) petSettings.setWebOpenNet(!netBtn.on)
                }

                // hover 提示气泡（自包含）。弹在按钮上方右对齐，不遮输入文字。
                Rectangle {
                    id: netTip
                    visible: netMouse.containsMouse
                    anchors.right: parent.right
                    anchors.bottom: parent.top
                    anchors.bottomMargin: 6
                    width: tipText.implicitWidth + 16
                    height: tipText.implicitHeight + 10
                    radius: theme.radiusSmall
                    color: theme.surfaceDark
                    Rectangle {
                        anchors.fill: parent
                        anchors.margins: -theme.shadowOffsetSticker
                        anchors.leftMargin: theme.shadowOffsetSticker
                        anchors.topMargin: theme.shadowOffsetSticker
                        radius: theme.radiusSmall
                        color: theme.shadowSticker
                        z: -1
                    }
                    Text {
                        id: tipText
                        anchors.centerIn: parent
                        text: netBtn.on ? tr.id("#000073") : tr.id("#000074")
                        font.pixelSize: theme.fontHint
                        color: theme.textOnAccent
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
                        text: conversation && conversation.busy ? tr.id("#000075") : tr.id("#000076")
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
        // D-95 Ph3：有 chip 时，组合 "/命令 参数" 发送（结构化→文本，
        // 后端 runSlashCommand 按命令词识别+extractArgs 提取参数）。
        var fullText = text
        if (page.chipCommand !== "") {
            // 缺必填参数（参数区空且该命令需要参数）→ warning，不发送。
            if (text === "" && page.chipParamHint !== "") {
                page.chipMissing = true
                return
            }
            fullText = "/" + page.chipCommand + (text !== "" ? " " + text : "")
        }
        if ((fullText === "" && imgs.length === 0) || conversation.busy) return
        const ok = imgs.length > 0
                   ? conversation.sendMessageWithImages(fullText, imgs)
                   : conversation.sendMessage(fullText)
        if (ok) {
            inputArea.text = ""
            page.clearChip()
            page.pendingImages = []
            page.pasteHint = ""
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
                        text: tr.id("#000077")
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
                        text: tr.id("#000078")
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

    // ---- D-92：/技能菜单；T-996：固定（最大）高度 + 内部滚动 ----
    // 输入 / 弹出，列出可本地执行的技能（无 AI 也能用）。
    // 尺寸给死值（T-969 教训：background.implicitWidth 反推 contentItem 会成环，
    // 菜单静默缩成 12×12）。
    //
    // T-996 用户原话："这个技能列表，你需要支持滚动啊，然后固定高度，现在这个太长了"。
    // 之前 height = 条数 * 64（13 条 = 844px，比 760px 窗口还高，超窗部分直接看不见）。
    // 现在：高度只跟可见行数走（最多 skillMaxRows 行，13 条 → 6 行，约 420px），
    // 头部说明固定在上方，列表放进共享 ScrollArea（D-90/R9：统一滚动条/边界/滚轮），
    // 键盘上下键选中项超出视口时由 page.ensureSkillVisible 滚进可见区。
    Popup {
        id: skillMenu
        objectName: "skillMenuPopup"
        visible: page.skillMenuOpen
        padding: 0
        closePolicy: Popup.CloseOnEscape | Popup.CloseOnPressOutside
        parent: Overlay.overlay

        readonly property int menuW: 300
        readonly property int rowH: page.skillRowH   // D-95 Ph3：三行卡片（命令+标签/说明/示例）
        width: menuW
        height: page.skillMenuH

        // 弹在输入框正上方（左对齐输入区）。mapToItem 到 overlay 再夹进窗口。
        onVisibleChanged: {
            if (!visible) return
            var ov = parent
            var p = inputArea.mapToItem(ov, 0, 0)
            x = Math.max(4, Math.min(p.x, ov.width - width - 4))
            y = Math.max(4, p.y - height - 8)
        }
        onClosed: page.closeSkillMenu()

        background: Rectangle {
            radius: theme.radiusControlSpec
            color: theme.cardBg
            border.width: 1
            border.color: theme.cardBorder
        }

        contentItem: Column {
            id: skillCol
            spacing: 2
            topPadding: page.skillPadV
            bottomPadding: page.skillPadV
            leftPadding: 6
            rightPadding: 6

            // D-98：说清菜单是**可选的浏览入口**，不是"必须先添加技能"。
            // 用户实测疑问："我不添加也能用吧？" —— 是的，直接描述需求即可，
            // 菜单只是帮你发现有哪些能力、看真实示例。
            Text {
                width: skillMenu.menuW - 12
                height: page.skillHeadH
                text: tr.id("#000079")
                font.pixelSize: theme.fontHint
                color: theme.inkTertiary
                leftPadding: 4
                bottomPadding: 2
                elide: Text.ElideRight
            }

            // 列表滚动区：高度 = 可见行数 * 行高（由 page.skillMenuH 约定），
            // 条目全部塞进共享 ScrollArea 的 Column（D-90：立即创建、无懒加载高度漂移）。
            ScrollArea {
                id: skillScroll
                objectName: "skillMenuScroll"
                width: skillMenu.menuW - 12
                height: page.skillListH
                spacing: 2

                Repeater {
                    model: page.skillList
                    delegate: Rectangle {
                        width: skillScroll.width
                        height: page.skillRowH - 2
                        radius: theme.radiusSmall
                        // 键盘高亮项与悬停项同一套语言（选中=浅橙底）
                        color: (index === page.skillIndex || skillHover.hovered)
                               ? theme.accentSoft : "transparent"

                        HoverHandler { id: skillHover; cursorShape: Qt.PointingHandCursor }

                        Column {
                            anchors.left: parent.left
                            anchors.right: parent.right
                            anchors.leftMargin: 10
                            anchors.rightMargin: 10
                            anchors.verticalCenter: parent.verticalCenter
                            spacing: 2

                            // D-95 Ph3：结构化卡片——命令名 + 分类标签。
                            Row {
                                spacing: 6
                                Text {
                                    text: "/" + modelData.title
                                    font.pixelSize: theme.fontBody
                                    font.bold: true
                                    color: theme.textPrimary
                                }
                                Rectangle {
                                    anchors.verticalCenter: parent.verticalCenter
                                    width: tagText.implicitWidth + 8
                                    height: 16
                                    radius: theme.radiusSmall
                                    color: theme.accentSoft
                                    Text {
                                        id: tagText
                                        anchors.centerIn: parent
                                        text: tr.id("#000080")
                                        font.pixelSize: theme.fontHint
                                        color: theme.accent
                                    }
                                }
                            }
                            // 一句话说明（description，精炼）。
                            Text {
                                width: parent.width
                                text: modelData.description
                                font.pixelSize: theme.fontHint
                                color: theme.inkTertiary
                                elide: Text.ElideRight
                            }
                            // D-95：真实示例（examples 派生，G-SRC 同源）。
                            Text {
                                width: parent.width
                                text: modelData.example ? tr.id("#000081") + modelData.example : ""
                                font.pixelSize: theme.fontHint
                                color: theme.fieldPlaceholder
                                elide: Text.ElideRight
                                visible: (modelData.example || "") !== ""
                            }
                        }

                        MouseArea {
                            anchors.fill: parent
                            cursorShape: Qt.PointingHandCursor
                            onClicked: page.pickSkill(index)
                        }
                    }
                }
            }
        }
    }

    // ---- T-967：清空确认；T-982（D-99）：改用共享 ConfirmDialog ----
    // 彻底清空不可撤销（用户拍板含模型历史），必须先问一次。
    ConfirmDialog {
        id: confirmDialog
        objectName: "chatClearConfirm"
        title: tr.id("#000082")
        message: tr.id("#000083")
        confirmText: tr.id("#000084")
        cancelText: tr.id("#000002")
        danger: true
        onConfirmed: page.doClear()
        onCancelled: page.confirmClear = false
    }

    // 弹窗打开/关闭由外部状态驱动（Esc 关闭也统一回写状态标志）。
    onConfirmClearChanged: {
        if (page.confirmClear) confirmDialog.open()
        else confirmDialog.close()
    }
    Component.onCompleted: {
        if (page.confirmClear) confirmDialog.open()
    }
}