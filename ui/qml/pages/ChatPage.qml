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
// 发图入口 = 输入框 Ctrl+V 贴图（T-1000 起最多 10 张可撤销）+ 拖放文件/文件夹
//（T-1000/D-119：文本/代码文件嵌内容、文件夹与 docx/xlsx/pptx/pdf 只给路径引用）。
// 无独立"图片"按钮（D-45）。清空/回到最新消息尚未迁入，需要时参考 git 历史里的旧 ChatPanel 实现。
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

    // T-1014：滚动/置底时序下沉 C++ ChatScrollController。QML 只负责把 ScrollArea
    // 的几何/动作经回调接给控制器，并读控制器状态驱动视图；时序逻辑（首屏置底重试/
    // 稳定判定/加载锚点/高亮清除）全在 C++，可独立测试。
    // T-1014：ScrollArea 几何/动作桥（C++ 控制器经 invokeMethod 调用这些 JS 方法）。
    QtObject {
        id: scrollBridge
        function scrollToBottom() { Qt.callLater(msgList.scrollToBottom) }
        function scrollToIndex(row) { Qt.callLater(function() { msgList.scrollToIndex(row) }) }
        function beginPrependAnchor() { msgList.beginPrependAnchor() }
        function endPrependAnchor() { msgList.endPrependAnchor() }
        function loadOlder(n) { return conversation.loadOlder(n) }
        function hasMoreOlder() { return conversation ? conversation.hasMoreOlder : false }
        function contentY() { return msgList.contentY }
        function nearTopThreshold() { return msgList.nearTopThreshold }
        function atBottom() { return msgList.atBottom }
    }
    // wireScroll 在下方唯一的 Component.onCompleted 里调用（QML 不允许重复赋值）。

    // T-941：待发图片路径列表（Ctrl+V 贴入，发送时随消息带走）。
    // T-1000（D-119）：上限 4 → 10 张（C++ maxImages() 同一常量）；
    // 用 JS 数组 + 重新赋值触发 QML 刷新。
    property var pendingImages: []
    readonly property int maxImages: 10

    // T-1000（D-119）：待发文件/文件夹附件（拖放加入；[{path,name,kind,size,isDir}]）。
    // 发送时交 C++ 分类落盘：文本/代码嵌内容，文件夹与文档只给路径引用。
    property var pendingFiles: []
    readonly property int maxAttachFiles: 20
    // 拖入悬停态（拖放高亮覆盖层显隐）；诊断字段 dropActive 也用这个。
    property bool dropActive: false
    // 待发区内容是否非空（自适应高度与输入框定位的唯一判据）。
    readonly property bool hasPending: pendingImages.length > 0 || pendingFiles.length > 0
    // 待发图片按行折算（56 缩略图 + 8 间距，行宽按窗口 600 估 540 可用宽 → 每行 8 张，留余量）；
    // 待发文件每项一行（文件名 chip 一行一个，长名省略）。
    readonly property int pendingImageRows: pendingImages.length > 0
                                           ? Math.ceil(pendingImages.length / 8) : 0
    readonly property real stripTopH: page.pendingImageRows > 0
                                    ? page.pendingImageRows * 64 + 4 : 0
    readonly property real pendingListH: stripTopH
                                       + (pendingFiles.length > 0 ? pendingFiles.length * 30 + 4 : 0)
    readonly property real inputAreaH: 96 + (page.hasPending ? page.pendingListH + 8 : 0)

    // T-1000（D-119）：处理拖入的本地路径（file:// URL 或本地路径统一交 C++ 分类）。
    // 图片 → 待发图片（受 10 张上限）；文本/文件夹/文档/二进制 → 待发附件（去重、受 20 个上限）。
    // 缺失/超大等不可用项 → pasteHint 如实提示（不静默丢弃）。
    function acceptPaths(paths) {
        if (!conversation || !paths || paths.length === 0) return
        const metas = conversation.classifyPaths(paths)
        var imgs = page.pendingImages.slice()
        var files = page.pendingFiles.slice()
        var hint = ""
        for (var i = 0; i < metas.length; i++) {
            const m = metas[i]
            if (m.error && m.error.length > 0) {
                if (hint === "") hint = m.error
                continue
            }
            if (m.kind === "image") {
                if (imgs.length >= page.maxImages) {
                    if (hint === "") hint = tr.id("#000066").arg(page.maxImages)
                    continue
                }
                if (imgs.indexOf(m.path) < 0) imgs.push(m.path)
                continue
            }
            if (files.length >= page.maxAttachFiles) {
                if (hint === "") hint = tr.id("#000510").arg(page.maxAttachFiles)
                continue
            }
            var dup = false
            for (var j = 0; j < files.length; j++) {
                if (files[j].path === m.path) { dup = true; break }
            }
            if (!dup) files.push({ "path": m.path, "name": m.name, "kind": m.kind,
                                   "size": m.size || 0, "isDir": !!m.isDir })
        }
        page.pendingImages = imgs
        page.pendingFiles = files
        page.pasteHint = hint
    }

    // 拖放事件入口（DropArea 调用；测试钩子 chatDropForTest 也走这里）。
    // urls 为 QUrl 列表/字符串列表；只取本地文件（http 等非 file 链接忽略）。
    // file:// URL 由 C++ classifyPaths 统一转成本地路径（QML 不做路径解析）。
    function dropUrls(urls) {
        if (!urls) return
        var list = []
        for (var i = 0; i < urls.length; i++) {
            var s = ("" + urls[i])
            if (s.indexOf("file:") === 0 || (s.length > 0 && s.indexOf("://") < 0))
                list.push(s)
        }
        if (list.length > 0) page.acceptPaths(list)
    }

    function removeFile(idx) {
        const arr = page.pendingFiles.slice()
        arr.splice(idx, 1)
        page.pendingFiles = arr
    }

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
        if (conversation) conversation.jumpToBottom()
    }

    // ---- T-999（D-116）：分页加载更早历史 / 折叠卡片 ----
    // 每次进入/打开对话页都触发一轮首屏置底（用户拍板：切页往返、重开都置底；
    // 托盘唤起/隐藏后重新显示主窗时页面不重建，不补触底）。
    // _initialBottomDone 只在「本次页面实例」的首屏置底期间为 false，
    // 稳定 150ms 后置 true，本次打开内不再抢滚动（之后由发送/回复结束/手动置底负责）。
    // T-1014：时序状态读 C++ 控制器（首屏置底/加载/高亮），QML 不再自持时序。
    readonly property bool _initialBottomDone: conversation ? conversation.initialBottomDone : false
    readonly property bool loadingOlder: conversation ? conversation.loadingOlder : false
    readonly property bool canLoadOlder: conversation ? conversation.hasMoreOlder : false

    // ---- T-916（D-117）：页内搜索定位 + 高亮（状态在 C++ 控制器）----
    readonly property int highlightIndex: conversation ? conversation.highlightIndex : -1
    readonly property int highlightRow: (page.highlightIndex >= 0 && conversation)
                                            ? page.highlightIndex - conversation.loadedStart : -1

    // keepAlive（T-916）：页面不再随切页销毁重建，改由 currentPage/可见性变化触发
    // "每次进入/打开对话页都触发一轮首屏置底"（保持 D-116 语义：切页往返也置底）。
    function enterChat() {
        if (!msgList || !conversation) return
        conversation.enterChat()
    }

    // ---- T-916（D-117）：信息行「更多」菜单 / 搜索弹窗 / 定位 ----
    function openMoreMenu() { moreMenu.popupAt(moreBtn) }
    function openSearchDialog() { chatSearchDialog.openDialog() }
    // T-914（D-118）：会话面板入口
    function openSessionPanel() { chatSessionPanel.openPanel() }
    // T-914（D-118）：会话切换后的页面态复位（高亮/首屏置底/滚动锚点都按新会话重来）
    function resetChatForSession() {
        // T-1000（D-119）：待发附件/待发图片属于当前会话草稿，切会话时清空。
        page.pendingImages = []
        page.pendingFiles = []
        page.pasteHint = ""
        if (conversation) conversation.resetChatForSession()
    }
    function revealFromSearch(msgIndex) {
        if (!conversation || msgIndex < 0) return
        conversation.revealFromSearch(msgIndex)
    }

    function metaTitle(reasoning, tools) {
        var parts = []
        if (reasoning && reasoning.length > 0)
            parts.push(tr.id("#000465"))
        if (tools && tools.length > 0)
            parts.push(tr.id("#000466").arg(tools.length))
        return parts.join(" · ")
    }

    // 靠近顶部时向 C++ 扩一页（loadOlder 默认 25 条），插入前记锚点、插入后补回：
    // 原来看的那条消息在视口里的位置不动（不会一加载就跳到最顶）。
    function requestLoadOlder() {
        if (conversation) conversation.requestLoadOlder()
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

    // ---- T-1022（D-132）：流式区/思考面板限高与收起态 ----
    // 用户截图实证：vLLM/Qwen3 思维链很长时流式区按内容无限增高，把消息区压成 0、
    // 输入区挤出窗口，且整页没有可滚区域。现在：
    //   · 流式区整体限高 streamMaxH（窗口高 45%，至少 140），内部走共享 ScrollArea 滚动；
    //   · 思考进「思考中」独立面板（限高 thinkMaxH、尾部跟随、点标题可收起）；
    //   · 正文单独流式（streamingAnswer），不再和思考混在一段里。
    readonly property real streamMaxH: Math.max(140, page.height * 0.45)
    readonly property real thinkMaxH: 120
    property bool streamThinkCollapsed: false
    function toggleStreamThink() { page.streamThinkCollapsed = !page.streamThinkCollapsed }

    // ---- T-1024（D-134）：步骤时间线折叠状态 ----
    // 规则（用户拍板「默认折叠、可手动展开」）：
    //   · 已完成步骤逐个是一行标题（思考 · N 字 · Xs / 工具名 · 成功|失败 · Xs），默认折叠；
    //   · 进行中的思考仍走「思考中」面板（streamThinkCollapsed 控，E79 既有契约）；
    //   · 正文一出现（hasAnswer）→ 已完成步骤整组自动收起成一行「思考过程 · N 步」；
    //   · 用户手点过组标题 → 本轮内尊重用户（不再被自动规则抢回去）；
    //   · 单步展开：streamStepOpen 映射（key=步骤下标），手点即永久展开直到本轮结束。
    property bool streamStepsUserToggled: false
    property bool streamStepsOpen: false
    property var streamStepOpen: ({})
    property var histStepOpen: ({})
    function streamStepExpanded(idx, active) {
        if (active) return true
        return page.streamStepOpen[idx] === true
    }
    function toggleStreamStep(idx, active) {
        if (active) return
        var m = page.streamStepOpen
        m[idx] = !(m[idx] === true)
        page.streamStepOpen = m
    }
    function setStreamStepsUserOpen(open) {
        page.streamStepsUserToggled = true
        page.streamStepsOpen = open
    }
    function streamExpandedStepCount() {
        var n = 0
        for (var k in page.streamStepOpen)
            if (page.streamStepOpen[k] === true) n += 1
        return n
    }
    function resetStreamSteps() {
        page.streamStepsUserToggled = false
        page.streamStepsOpen = false
        page.streamStepOpen = ({})
        page.histStepOpen = ({})
        page.streamThinkCollapsed = false
    }
    function stepSecLabel(ms) { return tr.id("#000566").arg((Math.max(0, ms || 0) / 1000).toFixed(1)) }
    function stepThinkText(step) {
        return tr.id("#000569").arg((step.text || "").length).arg((Math.max(0, step.ms || 0) / 1000).toFixed(1))
    }
    function stepToolLabel(step) {
        var okText = step.ok ? tr.id("#000472") : tr.id("#000473")
        return (step.name || "") + " · " + okText + " · " + page.stepSecLabel(step.ms || 0)
    }
    function stepTitleText(step) {
        if (step.kind === "think")
            return page.stepThinkText(step)
        return page.stepToolLabel(step)
    }
    function historyStepKey(msgTime, idx) { return String(msgTime || "") + "#" + idx }
    function historyStepExpanded(msgTime, idx) { return page.histStepOpen[page.historyStepKey(msgTime, idx)] === true }
    function toggleHistoryStep(msgTime, idx) {
        var k = page.historyStepKey(msgTime, idx)
        var m = page.histStepOpen
        m[k] = !(m[k] === true)
        page.histStepOpen = m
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

            // T-916（D-117）：右侧「更多」按钮 → 菜单（「搜索」；T-914/D-118 增「会话列表」）。
            // 用户要求「对话窗口有一个更多按钮，比如在右上角，里面有一些功能」。
            Item {
                id: moreBtn
                objectName: "chatMoreBtn"
                anchors.right: parent.right
                anchors.verticalCenter: parent.verticalCenter
                width: theme.iconBtnHitSize
                height: theme.iconBtnHitSize

                Rectangle {
                    anchors.centerIn: parent
                    width: theme.iconBtnSize
                    height: theme.iconBtnSize
                    radius: width / 2
                    color: moreMouse.containsMouse ? theme.hoverOverlay : "transparent"
                    Behavior on color { ColorAnimation { duration: theme.animFast } }
                }
                IconGlyph {
                    anchors.centerIn: parent
                    name: "more"
                    size: 14
                    color: moreMouse.containsMouse ? theme.inkPrimary : theme.inkSecondary
                }
                MouseArea {
                    id: moreMouse
                    anchors.fill: parent
                    hoverEnabled: true
                    cursorShape: Qt.PointingHandCursor
                    onClicked: page.openMoreMenu()
                }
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
                objectName: "errorBarText"
                anchors.fill: parent
                anchors.margins: 10
                // T-1039（D-143）：错误条展示「主提示 + 换行 + 一行可操作建议」，
                // lastError 纯文本契约不变（建议走 lastErrorAdvice）。
                text: conversation
                      ? (conversation.lastError
                         + ((conversation.lastErrorAdvice && conversation.lastErrorAdvice.length > 0)
                            ? "\n" + conversation.lastErrorAdvice : ""))
                      : ""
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

            // ── T-999（D-116）：消息列表（共享 ScrollArea + 增量模型）──────────
            // 数据源是 conversation.messageModel（QAbstractListModel 增量模型）：
            //   · 新消息 append 一行 → 已有 delegate 全部保留（不再整列重建）；
            //   · 分页加载更早历史 prepend N 行 → 视口锚点按高度差补回；
            //   · 初始只渲染最近 30 条（C++ 窗口），滚到顶再向 C++ 要更早一页。
            // 滚动行为仍守 D-88/D-90：滚轮交 Flickable 原生处理，无 WheelHandler/定时器抢 contentY。
            //
            // 置底语义（T-999 用户拍板）：
            //   · 每次进入/打开对话页都触发一轮首屏置底（页面重建即触发，含切页往返）；
            //   · 发送 / 对方回复结束（busy true→false）→ scrollToBottom()；
            //   · 流式增量期间 stickToBottom 仅在用户本就在底部时贴底，读历史不打扰；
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

                // T-1014：时序全在 C++ ChatScrollController；QML 只把几何变化通知控制器。
                Component.onCompleted: {
                    if (conversation) conversation.enterChat()
                }
                Connections {
                    target: msgList
                    function onContentHeightChanged() {
                        if (conversation) conversation.onScrollContentHeightChanged()
                    }
                    function onNearTopChanged() {
                        if (msgList.nearTop && conversation) conversation.onScrollNearTop()
                    }
                    function onContentYChanged() {
                        if (msgList.nearTop && conversation) conversation.onScrollNearTop()
                    }
                }

                Repeater {
                    id: msgRepeater
                    model: conversation ? conversation.messageModel : null

                    delegate: Item {
                        id: msgRow
                        width: msgList.width
                        height: msgCol.implicitHeight

                        readonly property bool isUser: msgRole === "user"
                        readonly property var imgs: msgImages || []
                        readonly property var files: msgFiles || []
                        readonly property bool hasFiles: files.length > 0
                        readonly property var tools: msgTools || []
                        readonly property string reasoning: msgReasoning || ""
                        // T-1024（D-134）：步骤时间线（新消息 steps 字段；旧消息由 makeRow 兜底组装）。
                        readonly property var steps: msgSteps || []
                        readonly property bool hasMeta: steps.length > 0
                        // T-916（D-117）：页内搜索定位命中的行（全量下标与当前窗口行号）。
                        readonly property bool isHighlight: page.highlightIndex >= 0
                                                            && (page.highlightIndex - conversation.loadedStart) === index
                        // 折叠卡片展开态（每条消息独立，默认收起）。
                        property bool cardExpanded: false

                        Column {
                            id: msgCol
                            width: parent.width
                            spacing: 6

                            // ── 日期分隔行（今天/昨天/M月d日）：该日第一条消息前显示 ──
                            // T-999：窗口首行（index===0）即使 dateLabel 为空，也用 dateText 兜底画分隔
                            //——分页窗口的起点常常不是全量历史里「该日第一条」（否则顶部看起来没分组）。
                            readonly property string dateShown:
                                (msgDateLabel && msgDateLabel.length > 0) ? msgDateLabel
                                : ((index === 0 && msgDateText) ? msgDateText : "")
                            Item {
                                width: parent.width
                                height: visible ? 22 : 0
                                visible: msgCol.dateShown !== ""
                                Row {
                                    anchors.centerIn: parent
                                    spacing: 8
                                    Rectangle {
                                        width: 36
                                        height: 1
                                        color: theme.cardBorder
                                        anchors.verticalCenter: parent.verticalCenter
                                    }
                                    Text {
                                        text: msgCol.dateShown
                                        font.pixelSize: theme.fontHint
                                        color: theme.inkTertiary
                                    }
                                    Rectangle {
                                        width: 36
                                        height: 1
                                        color: theme.cardBorder
                                        anchors.verticalCenter: parent.verticalCenter
                                    }
                                }
                            }

                            // ── 气泡 ──
                            Item {
                                width: parent.width
                                height: bubble.height

                                Rectangle {
                                    id: bubble
                                    readonly property bool isUser: msgRow.isUser
                                    readonly property var imgs: msgRow.imgs
                                    readonly property bool hasImgs: imgs.length > 0
                                    readonly property bool hasFiles: msgRow.hasFiles
                                    readonly property real maxBubbleW: msgList.width * 0.78
                                    // 文字可用宽度（单向，唯一算宽度处）。有图/有折叠卡片时给最小宽。
                                    // T-1000（D-119）：有附件路径引用时给最小宽，避免 chip 被挤成一列。
                                    readonly property real textW: Math.min(maxBubbleW - 28,
                                                                           Math.max(bubbleText.implicitWidth,
                                                                                    hasImgs ? 168 : 0,
                                                                                    msgRow.hasFiles ? 240 : 0,
                                                                                    msgRow.hasMeta ? 220 : 0))

                                    x: isUser ? parent.width - width : 0
                                    width: textW + 28
                                    height: bubbleCol.implicitHeight + 24
                                    radius: theme.radiusMedium
                                    color: isUser ? theme.accentSoft : theme.cardBg
                                    // T-916：搜索定位命中行加高亮描边（品牌橙，2px）
                                    border.width: msgRow.isHighlight ? 2 : (isUser ? 0 : 1)
                                    border.color: msgRow.isHighlight ? theme.accent : theme.cardBorder
                                    Behavior on border.color { ColorAnimation { duration: theme.animFast } }

                                    // 气泡上的右键 = 清空对话（与空白处同一个菜单）。
                                    // 只用 acceptedButtons=RightButton，左键留给拖选文字。
                                    MouseArea {
                                        anchors.fill: parent
                                        acceptedButtons: Qt.RightButton
                                        cursorShape: Qt.ArrowCursor
                                        z: -1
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

                                        // ── T-999：思考过程 / 工具调用折叠卡片 ──
                                        // 默认收起：只显示一行标题（思考过程 · 工具调用 N 次），
                                        // 点标题展开看思考文本与每步工具（名称/参数摘要/结果摘要/成败）。
                                        // 只是展示元数据，不参与复制正文，也不发回模型。
                                        Rectangle {
                                            id: metaCard
                                            visible: msgRow.hasMeta
                                            width: parent.width
                                            height: visible ? metaCol.implicitHeight + 16 : 0
                                            radius: theme.radiusSmall
                                            color: theme.surfaceSunken
                                            border.width: 1
                                            border.color: theme.cardBorder

                                            Column {
                                                id: metaCol
                                                x: 10
                                                y: 8
                                                width: parent.width - 20
                                                spacing: theme.spaceXs

                                                Item {
                                                    width: parent.width
                                                    height: 20

                                                    Text {
                                                        id: metaArrow
                                                        anchors.verticalCenter: parent.verticalCenter
                                                        width: 12
                                                        text: msgRow.cardExpanded ? "▾" : "▸"
                                                        font.pixelSize: theme.fontCaptionSpec
                                                        color: theme.inkSecondary
                                                    }
                                                    Text {
                                                        anchors.left: metaArrow.right
                                                        anchors.leftMargin: 4
                                                        anchors.right: parent.right
                                                        anchors.verticalCenter: parent.verticalCenter
                                                        text: page.metaTitle(msgRow.reasoning, msgRow.tools)
                                                        elide: Text.ElideRight
                                                        font.pixelSize: theme.fontHint
                                                        color: theme.inkSecondary
                                                    }
                                                    MouseArea {
                                                        anchors.fill: parent
                                                        cursorShape: Qt.PointingHandCursor
                                                        onClicked: msgRow.cardExpanded = !msgRow.cardExpanded
                                                    }
                                                }

                                                // ── T-1024（D-134）：步骤时间线（与流式区同一套）──
                                                // 每步一行：思考 · N 字 · Xs / 工具名 · 成功|失败 · Xs；
                                                // 点单步行展开/收起该步内容（默认折叠，可手动展开）。
                                                Column {
                                                    id: metaSteps
                                                    objectName: "metaStepList"
                                                    readonly property int stepCount: msgRow.steps.length
                                                    visible: msgRow.cardExpanded && msgRow.steps.length > 0
                                                    width: parent.width
                                                    spacing: theme.spaceXs
                                                    Repeater {
                                                        model: msgRow.steps
                                                        Column {
                                                            width: parent.width
                                                            spacing: 2
                                                            readonly property bool stepOpen:
                                                                page.historyStepExpanded(msgTime, index)
                                                            readonly property bool isThink:
                                                                modelData.kind === "think"
                                                            Item {
                                                                width: parent.width
                                                                height: 20
                                                                Text {
                                                                    id: histStepArrow
                                                                    anchors.verticalCenter: parent.verticalCenter
                                                                    width: 10
                                                                    text: parent.parent.stepOpen ? "▾" : "▸"
                                                                    font.pixelSize: theme.fontMicro
                                                                    color: theme.inkTertiary
                                                                }
                                                                Text {
                                                                    anchors.left: histStepArrow.right
                                                                    anchors.leftMargin: 4
                                                                    anchors.right: parent.right
                                                                    anchors.verticalCenter: parent.verticalCenter
                                                                    text: page.stepTitleText(modelData)
                                                                    elide: Text.ElideRight
                                                                    font.pixelSize: theme.fontCaptionSpec
                                                                    color: theme.inkSecondary
                                                                }
                                                                MouseArea {
                                                                    anchors.fill: parent
                                                                    cursorShape: Qt.PointingHandCursor
                                                                    onClicked: page.toggleHistoryStep(msgTime, index)
                                                                }
                                                            }
                                                            Text {
                                                                visible: parent.stepOpen && parent.isThink
                                                                width: parent.width
                                                                text: modelData.text || ""
                                                                wrapMode: Text.Wrap
                                                                font.pixelSize: theme.fontCaptionSpec
                                                                color: theme.inkSecondary
                                                                lineHeight: 1.4
                                                            }
                                                            Text {
                                                                visible: parent.stepOpen && !parent.isThink
                                                                         && (modelData.args || "").length > 0
                                                                width: parent.width
                                                                text: modelData.args || ""
                                                                elide: Text.ElideRight
                                                                font.pixelSize: theme.fontMicro
                                                                color: theme.inkTertiary
                                                            }
                                                            Text {
                                                                visible: parent.stepOpen && !parent.isThink
                                                                         && (modelData.result || "").length > 0
                                                                width: parent.width
                                                                text: modelData.result || ""
                                                                wrapMode: Text.Wrap
                                                                font.pixelSize: theme.fontMicro
                                                                color: theme.inkTertiary
                                                                lineHeight: 1.3
                                                            }
                                                        }
                                                    }
                                                }
                                            }
                                        }

                                        // 可拖选复制（T-967）。TextEdit 基础类型，显式给 height。
                                        // T-996（D-113）：按消息 format 渲染受控 HTML（assistant=Markdown，
                                        // user/本地直呈=plain）。渲染结果是安全白名单子集：正文已转义、
                                        // 链接仅 http(s)、无 img/script/style；纯文本仍是纯文本不丢换行。
                                        TextEdit {
                                            id: bubbleText
                                            objectName: "bubbleText_" + index
                                            width: parent.width
                                            text: page.messageHtml(msgContent || "", msgFormat || "")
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

                                        // T-1000（D-119）：附件路径引用 chip（文件/文件夹只显示路径引用，
                                        // 不把文本内容落进消息正文；模型读不到时由工具如实说明）。
                                        Column {
                                            id: bubbleFiles
                                            objectName: "bubbleFiles_" + index
                                            width: parent.width
                                            spacing: theme.spaceXs
                                            visible: bubble.hasFiles
                                            Repeater {
                                                model: bubble.files
                                                Rectangle {
                                                    width: bubbleFiles.width
                                                    height: 26
                                                    radius: theme.radiusSmall
                                                    color: theme.surfaceSunken
                                                    IconGlyph {
                                                        id: bfIcon
                                                        anchors.left: parent.left
                                                        anchors.leftMargin: 6
                                                        anchors.verticalCenter: parent.verticalCenter
                                                        name: "doc"
                                                        size: 13
                                                        color: theme.inkSecondary
                                                    }
                                                    Text {
                                                        anchors.left: bfIcon.right
                                                        anchors.leftMargin: 6
                                                        anchors.right: parent.right
                                                        anchors.rightMargin: 6
                                                        anchors.verticalCenter: parent.verticalCenter
                                                        text: {
                                                            const it = modelData || {}
                                                            const kindLabel = it.isDir ? tr.id("#000511") : ""
                                                            const nm = it.name || it.path || ""
                                                            const full = it.path || ""
                                                            return (kindLabel.length > 0 ? kindLabel : "")
                                                                   + nm + (full.length > nm.length ? "  " + full : "")
                                                        }
                                                        font.pixelSize: theme.fontMicro
                                                        color: theme.inkSecondary
                                                        elide: Text.ElideMiddle
                                                    }
                                                }
                                            }
                                        }
                                    }
                                }
                            }

                            // ── 消息时间（HH:mm，气泡下方小字）──
                            Item {
                                width: parent.width
                                height: visible ? 14 : 0
                                visible: (msgTimeLabel || "").length > 0
                                Text {
                                    x: msgRow.isUser ? parent.width - width : 0
                                    text: msgTimeLabel || ""
                                    font.pixelSize: theme.fontMicro
                                    color: theme.inkTertiary
                                }
                            }
                        }
                    }
                }
            }

            // ── T-916（D-117）：分页加载提示（改版：非常驻、仅接近顶部且还有更早历史时显示）──
            // 用户原话：「上滑加载更早的消息 UI 太丑了……滚动到消息接近顶部时，才显示加载中，
            // 按钮不要常驻展示」。旧实现条件里带 hasMoreOlder 恒显示，列表一开就在顶上挂着
            // 一块「上滑加载更早消息」的常驻条。现在只在两种时刻出现：
            //   · 内容已填满首屏（_initialBottomDone）且滚到 nearTop 还有更早历史；
            //   · 正在向 C++ 要更早一页（loadingOlder）。
            // 视觉：浅色胶囊 + 三点脉动（与 streamHead 同一套脉动语言）+「加载中…」。
            Rectangle {
                id: olderHint
                objectName: "olderHint"
                anchors.horizontalCenter: parent.horizontalCenter
                anchors.top: parent.top
                anchors.topMargin: 6
                z: 5
                width: hintRow.implicitWidth + 28
                height: 28
                radius: theme.radiusPillSpec
                color: theme.hintInfoSurface
                border.width: 1
                border.color: theme.hintInfoBorder
                opacity: visible ? 1.0 : 0.0
                visible: page.loadingOlder
                         || (conversation && conversation.hasMoreOlder
                             && msgList.nearTop && page._initialBottomDone)
                Behavior on opacity { NumberAnimation { duration: theme.animFast } }

                Row {
                    id: hintRow
                    anchors.centerIn: parent
                    spacing: 8

                    Row {
                        anchors.verticalCenter: parent.verticalCenter
                        spacing: 3
                        Repeater {
                            model: 3
                            Rectangle {
                                width: 4
                                height: 4
                                radius: width / 2
                                color: theme.hintInfoText
                                opacity: 0.35
                                y: 0
                                SequentialAnimation on y {
                                    running: olderHint.visible
                                    loops: Animation.Infinite
                                    PauseAnimation { duration: index * 140 }
                                    NumberAnimation { to: -3; duration: 320; easing.type: Easing.InOutQuad }
                                    NumberAnimation { to: 0;  duration: 320; easing.type: Easing.InOutQuad }
                                    PauseAnimation { duration: 420 }
                                }
                                SequentialAnimation on opacity {
                                    running: olderHint.visible
                                    loops: Animation.Infinite
                                    PauseAnimation { duration: index * 140 }
                                    NumberAnimation { to: 0.9; duration: 320 }
                                    NumberAnimation { to: 0.35; duration: 320 }
                                    PauseAnimation { duration: 420 }
                                }
                            }
                        }
                    }

                    Text {
                        id: hintText
                        anchors.verticalCenter: parent.verticalCenter
                        text: tr.id("#000470")
                        font.pixelSize: theme.fontHint
                        color: theme.hintInfoText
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
                        conversation.jumpToBottom()
                    // T-1022（D-132）：新一轮开始 → 思考面板回到展开态（收起只对当轮有效）
                    // T-1024（D-134）：步骤折叠状态也按「只对当轮有效」复位（组展开/单步展开清空）。
                    if (conversation && conversation.busy)
                        page.resetStreamSteps()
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

        // ---- 正在响应 / 流式增量（T-923 重做；T-1022/D-132 限高可滚 + 思考归位）----
        // 三态不变：
        //   ① busy 且还没有任何增量 → 脉动三点 + 「正在响应…」
        //   ② 有增量 → 头部 + 限高可滚的流式体（「思考中」面板 + 正文）
        //   ③ 都没有 → 整块高度为 0，不占位
        //
        // T-1022（D-132）修的两个问题：
        //   · 原来流式区按 streamText.implicitHeight 无限增高、且在 msgList（ScrollArea）之外 →
        //     思考几千字把消息区压成 0、输入区挤出窗口，整页没法滚。现在整体高度封顶
        //     page.streamMaxH（窗口高 45%），超出部分在流式区内部用共享 ScrollArea 滚（贴底跟随）。
        //   · 自建 vLLM/Qwen3 未开 reasoning 解析时思维链落在 content 里（带 <think> 标签），
        //     原来整段当正文画。现在 conversation.streamingThinking 进「思考中」独立面板
        //     （限高 page.thinkMaxH、尾部跟随、点标题可收起），conversation.streamingAnswer 单独流式。
        Item {
            id: streamRow
            objectName: "streamRow"
            Layout.fillWidth: true
            Layout.leftMargin: 20
            Layout.rightMargin: 20
            readonly property real headH: 20
            readonly property bool hasThinking: conversation
                                               ? conversation.streamingThinking.trim().length > 0 : false
            readonly property bool hasAnswer: conversation
                                             ? conversation.streamingAnswer.length > 0 : false
            // T-1024（D-134）：已完成步骤时间线（think/tool 有序，各带用时 ms）。
            readonly property var steps: conversation ? conversation.streamingSteps : []
            readonly property int stepsCount: steps ? steps.length : 0
            // 组折叠：正文出现 → 已完成步骤整组自动收起；用户手点过 → 本轮内尊重用户选择。
            readonly property bool stepsGroupCollapsed: page.streamStepsUserToggled
                                                        ? !page.streamStepsOpen : hasAnswer
            // 流式体高度 = min(内容自然高, 上限 - 头部)：preferredHeight 恒受 streamMaxH 约束。
            readonly property real bodyH: Math.min(streamScroll.contentHeight,
                                                   Math.max(0, page.streamMaxH - headH - 4))
            Layout.preferredHeight: visible ? headH + 4 + bodyH : 0
            visible: conversation && (conversation.busy || conversation.streamingText !== "")

            Row {
                id: streamHead
                anchors.left: parent.left
                anchors.right: parent.right
                anchors.top: parent.top
                height: streamRow.headH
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

            // 流式体（共享 ScrollArea，D-90/R9）：贴底跟随；高度由 streamRow.bodyH 给定（≤ 上限）。
            ScrollArea {
                id: streamScroll
                objectName: "streamingScroll"
                anchors.left: parent.left
                anchors.right: parent.right
                anchors.top: streamHead.bottom
                anchors.topMargin: 4
                height: streamRow.bodyH
                spacing: 6
                stickToBottom: true

                // ── T-1024（D-134）：已完成步骤时间线（流式区与历史卡片同一套）──
                // 每步一行：标题（思考 · N 字 · Xs / 工具名 · 成功|失败 · Xs），默认折叠，
                // 点单步行展开该步内容；正文出现后整组自动收起为「思考过程 · N 步」一行人。
                // 进行中的思考仍走下方「思考中」面板（streamThinkPanel，E79 契约不变）。
                Column {
                    id: streamStepList
                    objectName: "streamStepList"
                    readonly property int stepCount: streamRow.stepsCount
                    readonly property bool groupCollapsed: streamRow.stepsGroupCollapsed
                    visible: streamRow.stepsCount > 0
                    width: parent.width
                    spacing: 4

                    Item {
                        id: streamStepsHeader
                        objectName: "streamStepsHeader"
                        visible: streamStepList.visible
                        width: parent.width
                        height: 22
                        Text {
                            id: streamStepsArrow
                            anchors.verticalCenter: parent.verticalCenter
                            width: 12
                            text: streamRow.stepsGroupCollapsed ? "▸" : "▾"
                            font.pixelSize: theme.fontCaptionSpec
                            color: theme.inkSecondary
                        }
                        Text {
                            anchors.left: streamStepsArrow.right
                            anchors.leftMargin: 4
                            anchors.right: parent.right
                            anchors.verticalCenter: parent.verticalCenter
                            text: tr.id("#000563").arg(streamRow.stepsCount)
                            elide: Text.ElideRight
                            font.pixelSize: theme.fontHint
                            color: theme.inkSecondary
                        }
                        MouseArea {
                            anchors.fill: parent
                            cursorShape: Qt.PointingHandCursor
                            onClicked: page.setStreamStepsUserOpen(streamRow.stepsGroupCollapsed)
                        }
                    }

                    Column {
                        id: streamStepRows
                        objectName: "streamStepRows"
                        // Repeater 自身也占一个 child，行数取 Repeater.count 才准确。
                        readonly property int rowCount: streamStepRepeater.count
                        visible: !streamRow.stepsGroupCollapsed
                        width: parent.width
                        spacing: 4
                        Repeater {
                            id: streamStepRepeater
                            model: streamRow.steps
                            Rectangle {
                                id: streamStepRow
                                objectName: "streamStepRow"
                                readonly property bool stepExpanded: page.streamStepExpanded(index, false)
                                readonly property bool isThink: modelData.kind === "think"
                                width: parent.width
                                height: streamStepCol.implicitHeight + 8
                                radius: theme.radiusSmall
                                color: theme.surfaceSunken
                                border.width: 1
                                border.color: theme.cardBorder

                                Column {
                                    id: streamStepCol
                                    x: 8
                                    y: 4
                                    width: parent.width - 16
                                    spacing: 2
                                    Item {
                                        width: parent.width
                                        height: 20
                                        Text {
                                            id: streamStepArrow
                                            anchors.verticalCenter: parent.verticalCenter
                                            width: 10
                                            text: streamStepRow.stepExpanded ? "▾" : "▸"
                                            font.pixelSize: theme.fontMicro
                                            color: theme.inkTertiary
                                        }
                                        Text {
                                            anchors.left: streamStepArrow.right
                                            anchors.leftMargin: 4
                                            anchors.right: parent.right
                                            anchors.verticalCenter: parent.verticalCenter
                                            text: page.stepTitleText(modelData)
                                            elide: Text.ElideRight
                                            font.pixelSize: theme.fontCaptionSpec
                                            color: theme.inkSecondary
                                        }
                                        MouseArea {
                                            anchors.fill: parent
                                            cursorShape: Qt.PointingHandCursor
                                            onClicked: page.toggleStreamStep(index, false)
                                        }
                                    }
                                    Text {
                                        visible: streamStepRow.stepExpanded && streamStepRow.isThink
                                        width: parent.width
                                        text: modelData.text || ""
                                        wrapMode: Text.Wrap
                                        font.pixelSize: theme.fontCaptionSpec
                                        color: theme.inkSecondary
                                        lineHeight: 1.4
                                    }
                                    Text {
                                        visible: streamStepRow.stepExpanded && !streamStepRow.isThink
                                                 && (modelData.args || "").length > 0
                                        width: parent.width
                                        text: modelData.args || ""
                                        elide: Text.ElideRight
                                        font.pixelSize: theme.fontMicro
                                        color: theme.inkTertiary
                                    }
                                    Text {
                                        visible: streamStepRow.stepExpanded && !streamStepRow.isThink
                                                 && (modelData.result || "").length > 0
                                        width: parent.width
                                        text: modelData.result || ""
                                        wrapMode: Text.Wrap
                                        font.pixelSize: theme.fontMicro
                                        color: theme.inkTertiary
                                        lineHeight: 1.3
                                    }
                                }
                            }
                        }
                    }
                }

                // ── 「思考中」独立面板（T-1022/D-132）──
                // 思考文本不能无限占高：限高 page.thinkMaxH（120）、内部贴底跟随最新思考、
                // 点标题行收起/展开（收起态只剩一行标题，不占视图）。
                Rectangle {
                    id: streamThinkPanel
                    objectName: "streamThinkPanel"
                    readonly property bool collapsed: page.streamThinkCollapsed
                    visible: streamRow.hasThinking
                    width: parent.width
                    height: visible ? (26 + (collapsed ? 0 : 4 + thinkScroll.height)) : 0
                    radius: theme.radiusSmall
                    color: theme.surfaceSunken
                    border.width: 1
                    border.color: theme.cardBorder

                    Item {
                        id: thinkHead
                        objectName: "streamThinkHead"
                        anchors.left: parent.left
                        anchors.right: parent.right
                        anchors.top: parent.top
                        height: 26

                        Text {
                            id: thinkArrow
                            anchors.verticalCenter: parent.verticalCenter
                            x: 8
                            width: 12
                            text: page.streamThinkCollapsed ? "▸" : "▾"
                            font.pixelSize: theme.fontCaptionSpec
                            color: theme.inkSecondary
                        }
                        Text {
                            anchors.left: thinkArrow.right
                            anchors.leftMargin: 4
                            anchors.right: parent.right
                            anchors.rightMargin: 8
                            anchors.verticalCenter: parent.verticalCenter
                            // 正文还没出来 = 仍在思考（「思考中…」）；正文已开始 = 「思考过程」
                            text: streamRow.hasAnswer ? tr.id("#000465") : tr.id("#000562")
                            elide: Text.ElideRight
                            font.pixelSize: theme.fontHint
                            color: theme.inkSecondary
                        }
                        MouseArea {
                            anchors.fill: parent
                            cursorShape: Qt.PointingHandCursor
                            onClicked: page.toggleStreamThink()
                        }
                    }

                    ScrollArea {
                        id: thinkScroll
                        objectName: "streamThinkScroll"
                        anchors.left: parent.left
                        anchors.right: parent.right
                        anchors.top: thinkHead.bottom
                        anchors.topMargin: 4
                        anchors.leftMargin: 8
                        anchors.rightMargin: 8
                        visible: streamThinkPanel.visible && !page.streamThinkCollapsed
                        height: visible ? Math.min(page.thinkMaxH, thinkText.implicitHeight) : 0
                        spacing: 0
                        stickToBottom: true

                        Text {
                            id: thinkText
                            objectName: "streamingThinking"
                            width: parent.width
                            text: conversation ? conversation.streamingThinking : ""
                            wrapMode: Text.Wrap
                            font.pixelSize: theme.fontCaptionSpec
                            color: theme.inkSecondary
                            lineHeight: 1.4
                        }
                    }
                }

                // T-996（D-113）：流式回复是模型输出（Markdown），每次增量重算整段受控 HTML
                // 用 RichText 展示。T-1022：只画正文（streamingAnswer），思考已在上面面板里。
                Text {
                    id: streamText
                    objectName: "streamingText"
                    visible: streamRow.hasAnswer
                    width: parent.width
                    text: {
                        if (!conversation || conversation.streamingAnswer === "")
                            return ""
                        return conversation.renderStreamingHtml(conversation.streamingAnswer, page.mdTheme)
                    }
                    textFormat: Text.RichText
                    font.pixelSize: theme.fontBody
                    color: theme.inkSecondary
                    wrapMode: Text.Wrap
                    lineHeight: 1.5
                    onLinkActivated: function(link) { page.openLink(link) }
                }
            }
        }

        // ---- T-916（D-117）：工具循环达上限提示条 ----
        // 撞上限（kMaxToolRounds=20）不是错误：不弹红条、不丢上下文，暂停等用户选
        // 「继续」（保留上下文续问模型）/「停止」（已读到的工具结果直呈为回复）。
        Rectangle {
            id: toolLimitBar
            objectName: "toolLimitBar"
            Layout.fillWidth: true
            Layout.leftMargin: 20
            Layout.rightMargin: 20
            Layout.bottomMargin: 8
            Layout.preferredHeight: visible ? toolLimitCol.implicitHeight + 20 : 0
            visible: conversation && conversation.toolLimitReached
            radius: theme.radiusControlSpec
            color: theme.hintWarnBg
            border.width: 1
            border.color: theme.hintWarnBorder

            Column {
                id: toolLimitCol
                anchors.left: parent.left
                anchors.right: parent.right
                anchors.verticalCenter: parent.verticalCenter
                anchors.leftMargin: 10
                anchors.rightMargin: 10
                spacing: 6

                Text {
                    id: toolLimitTitle
                    objectName: "toolLimitText"
                    width: parent.width
                    text: conversation && conversation.toolLimitReason === "repeat"
                          ? tr.id("#000570")
                          : tr.id("#000482").arg(conversation ? conversation.maxToolRounds : 0)
                    font.pixelSize: theme.fontHint
                    color: theme.hintWarnText
                    wrapMode: Text.Wrap
                }
                Text {
                    width: parent.width
                    text: tr.id("#000484")
                    font.pixelSize: theme.fontHint
                    color: theme.inkTertiary
                    wrapMode: Text.Wrap
                }
                Row {
                    spacing: theme.spaceSm
                    PrimaryButton {
                        objectName: "toolLimitContinueBtn"
                        text: tr.id("#000483")
                        onClicked: if (conversation) conversation.continueToolLoop()
                    }
                    SecondaryButton {
                        objectName: "toolLimitStopBtn"
                        text: tr.id("#000075")
                        onClicked: if (conversation) conversation.stopToolLoop()
                    }
                }
            }
        }

        // ---- 输入区 ----
        Rectangle {
            objectName: "chatInputArea"
            Layout.fillWidth: true
            // T-1000（D-119）：高度自适应——待发图片按行数折算 + 待发文件 chip 逐项；
            // 无待发项时回到 96（与旧版一致）。
            Layout.preferredHeight: page.inputAreaH
            Layout.margins: 16
            radius: theme.radiusMedium
            color: theme.cardBg
            border.width: 1
            border.color: inputArea.activeFocus ? theme.fieldBorderFocus : theme.fieldBorder

            // T-941：待发图片预览条（Ctrl+V 贴入/拖入，点 × 撤销，最多 10 张）
            Flow {
                id: pendingStrip
                objectName: "pendingStrip"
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

            // T-1000（D-119）：待发文件/文件夹附件 chip 列表（每项一行，带 × 撤销）。
            // 显示文件名；文件夹带「目录」小标，docx/xlsx/pptx/pdf 等按原扩展名显示。
            Column {
                id: pendingFileList
                objectName: "pendingFileList"
                anchors.left: parent.left
                anchors.right: parent.right
                anchors.top: pendingStrip.visible ? pendingStrip.bottom : parent.top
                anchors.leftMargin: 12
                anchors.rightMargin: 12
                anchors.topMargin: pendingStrip.visible ? 4 : 12
                spacing: 4
                visible: page.pendingFiles.length > 0
                Repeater {
                    model: page.pendingFiles
                    Rectangle {
                        width: pendingFileList.width
                        height: 26
                        radius: theme.radiusSmall
                        color: theme.surfaceSunken
                        IconGlyph {
                            id: fileIcon
                            anchors.left: parent.left
                            anchors.leftMargin: 6
                            anchors.verticalCenter: parent.verticalCenter
                            name: "doc"
                            size: 13
                            color: theme.inkSecondary
                        }
                        Text {
                            anchors.left: fileIcon.right
                            anchors.leftMargin: 6
                            anchors.right: fileClose.left
                            anchors.rightMargin: 6
                            anchors.verticalCenter: parent.verticalCenter
                            text: {
                                const it = modelData || {}
                                const kindLabel = it.isDir ? tr.id("#000511") : ""
                                return (kindLabel.length > 0 ? kindLabel : "") + (it.name || it.path || "")
                            }
                            font.pixelSize: theme.fontHint
                            color: theme.textPrimary
                            elide: Text.ElideMiddle
                        }
                        Item {
                            id: fileClose
                            anchors.right: parent.right
                            anchors.rightMargin: 4
                            anchors.verticalCenter: parent.verticalCenter
                            width: 18
                            height: 18
                            IconGlyph {
                                anchors.centerIn: parent
                                name: "win-close"
                                size: 10
                                color: theme.inkTertiary
                            }
                            MouseArea {
                                anchors.fill: parent
                                cursorShape: Qt.PointingHandCursor
                                onClicked: page.removeFile(index)
                            }
                        }
                    }
                }
            }

            // 粘贴/拖放提示（超 10 张/超附件上限/文件不可用等）
            Text {
                id: pasteHintText
                anchors.left: parent.left
                anchors.right: parent.right
                anchors.top: page.hasPending
                             ? (pendingFileList.visible ? pendingFileList.bottom : pendingStrip.bottom)
                             : parent.top
                anchors.margins: 12
                anchors.topMargin: page.hasPending ? 4 : 12
                text: page.pasteHint
                font.pixelSize: theme.fontHint
                color: theme.hintErrorText
                wrapMode: Text.Wrap
                visible: page.pasteHint.length > 0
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
                // T-1000（D-119）：输入框顶边跟随待发区（图片缩略图 + 文件 chip + 提示）
                anchors.top: page.hasPending
                             ? (pendingFileList.visible ? pendingFileList.bottom
                                                        : pendingStrip.visible ? pendingStrip.bottom
                                                                               : parent.top)
                             : (pasteHintText.visible ? pasteHintText.bottom : parent.top)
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
                opacity: inputArea.text.trim() !== "" || page.hasPending || (conversation && conversation.busy) ? 1.0 : 0.45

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
        const files = page.pendingFiles.map(function(it) { return it.path })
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
        if ((fullText === "" && imgs.length === 0 && files.length === 0) || conversation.busy) return
        var ok = false
        // T-1000（D-119）：有附件走统一带附件发送；只有图片走原多模态通路；纯文字走原入口。
        if (files.length > 0 || imgs.length > 0)
            ok = conversation.sendMessageWithAttachments(fullText, imgs, files)
        else
            ok = conversation.sendMessage(fullText)
        if (ok) {
            inputArea.text = ""
            page.clearChip()
            page.pendingImages = []
            page.pendingFiles = []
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

    // ---- T-916（D-117）：信息行「更多」菜单（搜索；T-914/D-118 增会话列表）----
    // 自绘 Popup（与 ctxMenu 同一套尺寸/圆角/描边语言）；尺寸常量给死
    //（T-969 教训：background.implicitWidth 反推 contentItem 会成环缩成 12×12）。
    Popup {
        id: moreMenu
        objectName: "chatMoreMenu"
        readonly property int menuW: 132
        width: menuW
        // 高度 = 上下内边距 6+6 + 两项 32×2 + 间距 2 = 78（改项数必须同步）
        height: 78
        padding: 0
        closePolicy: Popup.CloseOnEscape | Popup.CloseOnPressOutside
        parent: Overlay.overlay

        // 相对「更多」按钮定位：弹在按钮正下方、右对齐（夹进窗口内）。
        function popupAt(item) {
            var ov = parent
            var p = item.mapToItem(ov, 0, 0)
            var ow = ov ? ov.width : 0
            var oh = ov ? ov.height : 0
            var gx = Math.max(4, Math.min(p.x + item.width - width, ow - width - 4))
            var gy = Math.max(4, Math.min(p.y + item.height + 4, oh - height - 4))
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
            spacing: 2
            topPadding: 6
            bottomPadding: 6
            leftPadding: 6
            rightPadding: 6

            Rectangle {
                id: moreSearchItem
                objectName: "moreSearchItem"
                width: moreMenu.menuW - 12
                height: 32
                radius: theme.radiusSmall
                color: moreSearchHover.hovered ? theme.btnSecondaryHover : "transparent"

                HoverHandler {
                    id: moreSearchHover
                    cursorShape: Qt.PointingHandCursor
                }

                Row {
                    anchors.left: parent.left
                    anchors.leftMargin: 10
                    anchors.verticalCenter: parent.verticalCenter
                    spacing: 8

                    IconGlyph {
                        objectName: "moreSearchItemIcon"
                        anchors.verticalCenter: parent.verticalCenter
                        name: "search"
                        size: 14
                        color: theme.inkSecondary
                    }
                    Text {
                        objectName: "moreSearchItemText"
                        anchors.verticalCenter: parent.verticalCenter
                        text: tr.id("#000474")
                        font.pixelSize: theme.fontBody
                        color: theme.textPrimary
                    }
                }

                MouseArea {
                    anchors.fill: parent
                    cursorShape: Qt.PointingHandCursor
                    onClicked: {
                        moreMenu.close()
                        page.openSearchDialog()
                    }
                }
            }

            // T-914（D-118）：「会话列表」项——左侧滑出多会话面板（方案 A）。
            Rectangle {
                id: moreSessionsItem
                objectName: "moreSessionsItem"
                width: moreMenu.menuW - 12
                height: 32
                radius: theme.radiusSmall
                color: moreSessionsHover.hovered ? theme.btnSecondaryHover : "transparent"

                HoverHandler {
                    id: moreSessionsHover
                    cursorShape: Qt.PointingHandCursor
                }

                Row {
                    anchors.left: parent.left
                    anchors.leftMargin: 10
                    anchors.verticalCenter: parent.verticalCenter
                    spacing: 8

                    IconGlyph {
                        objectName: "moreSessionsItemIcon"
                        anchors.verticalCenter: parent.verticalCenter
                        name: "doc"
                        size: 14
                        color: theme.inkSecondary
                    }
                    Text {
                        objectName: "moreSessionsItemText"
                        anchors.verticalCenter: parent.verticalCenter
                        text: tr.id("#000490")
                        font.pixelSize: theme.fontBody
                        color: theme.textPrimary
                    }
                }

                MouseArea {
                    anchors.fill: parent
                    cursorShape: Qt.PointingHandCursor
                    onClicked: {
                        moreMenu.close()
                        page.openSessionPanel()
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
        if (conversation) conversation.wireScroll(scrollBridge)
        if (page.confirmClear) confirmDialog.open()
    }

    // ---- T-916（D-117）：页内搜索弹窗（独立 modal 窗口，支持关键词 + 日期）----
    ChatSearchDialog {
        id: chatSearchDialog
        objectName: "chatSearchDialog"
        onSearchActivated: function(msgIndex) {
            page.revealFromSearch(msgIndex)
        }
    }

    // ---- T-914（D-118）：会话面板（左侧滑出；新建/列表/切换/重命名/删除/搜索）----
    ChatSessionPanel {
        id: chatSessionPanel
        objectName: "chatSessionPanel"
        onSessionActivated: function(id, revealIndex) {
            page.resetChatForSession()
            if (revealIndex >= 0)
                page.revealFromSearch(revealIndex)
        }
    }

    // ---- T-1000（D-119）：拖放文件/文件夹到对话页 → 加入待发区 ----
    // DropArea 覆盖整页（含消息区与输入区）：拖入本地文件/文件夹，图片进待发图片（≤10），
    // 文本/代码/文件夹/doc 类进待发附件（≤20）。拖入悬停时显示高亮层提示可松开。
    DropArea {
        id: chatDropArea
        objectName: "chatDropArea"
        anchors.fill: parent
        z: 50
        onEntered: function(drag) {
            if (drag && drag.urls && drag.urls.length > 0)
                page.dropActive = true
        }
        onExited: page.dropActive = false
        onDropped: function(drop) {
            page.dropActive = false
            if (drop && drop.urls && drop.urls.length > 0)
                page.dropUrls(drop.urls)
            if (drop)
                drop.acceptProposedAction()
        }
    }

    // 拖入悬停高亮层（只做视觉提示，不吃鼠标事件）
    Rectangle {
        objectName: "dropOverlay"
        anchors.fill: parent
        z: 49
        visible: page.dropActive
        color: theme.accentSoft
        opacity: 0.6
        border.width: 2
        border.color: theme.accent
        Text {
            anchors.centerIn: parent
            text: tr.id("#000512")
            font.pixelSize: theme.fontSection
            color: theme.accent
        }
    }

    // 会话切换/新建/删除导致激活会话变化：页面态（高亮/首屏置底/滚动锚点）按新会话重来
    Connections {
        target: conversation
        function onActiveSessionChanged() {
            page.resetChatForSession()
        }
    }

    // ---- T-916（D-117）：四页常驻（keepAlive）后，进入对话页的置底改由切页信号触发 ----
    // D-116 语义不变：每次进入/打开对话页（切页往返）触发一轮首屏置底；
    // 托盘唤起/隐藏主窗不改 currentPage → 不补触底（与 T-999 拍板一致）。
    Connections {
        target: appShell
        function onCurrentPageChanged() {
            if (appShell.currentPage === "chat")
                page.enterChat()
        }
    }
}