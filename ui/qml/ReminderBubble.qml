import QtQuick 2.15

// 到点提醒卡片（REQ-204 / T-281 重构）。
// 只读取宿主传入的 title / body 属性，点击转发给 C++，无业务逻辑。
//
// ── T-288：为什么改成属性注入，不再直接读 petEngine ──────────────
// 改之前本文件硬编码 `petEngine.reminderTitle`。删宠物后提醒的宿主是
// AppShell（主窗），再读 petEngine 会拿到 null → 卡片永远是空的。
// 而这类故障**断言照样全绿**：C++ 侧 statusJson 报 reminder.visible=true，
// 只有真图能看出卡片里一个字都没有。
// 所以这里不猜宿主是谁：由调用方绑 title / body / 两个回调。

// 尺寸由自身 implicitWidth/Height 决定，外部（BubbleWindow.qml）用 width 约束最大宽度。
//
// ── T-281 为什么重做（用户 2026-12-14）──────────────────────────
// 用户原话："这种代办提醒的UI很难看，有没有其他什么交互"，选方案 A + C。
//
// A（已在 TodoExtension 完成）：待办到点不再同时发系统通知，只留这张卡片。
//   之前 onDue 两路并发，系统那条是 Windows balloon tip，样式锁死、
//   标题还是 DeskMate.exe，而且盖在自家卡片上面。
//
// C（本文件）：把"只读提示"改成"能直接处理的小卡片"。
//   改之前是「标题 + 正文 + 知道了」一行横排——看完只能收起，用户还得自己
//   去待办列表里找到这条把它删掉。提醒的意义是推动一件事被处理，
//   如果它只提供"我知道了"，那它只是个打扰。
//   改之后：标题行 → 正文 → 「稍后」+「完成」两个动作。
//   「完成」→ 发 completed 信号，由宿主真的把待办标掉（T-288 前是直接调
//     petEngine.completeReminder()，现在宿主可能是 AppShell）；
//   「稍后」→ 发 dismissed 信号，只收气泡不动数据。
//
// ── 为什么竖排而不是横排 ─────────────────────────────────────
// 横排时正文可用宽度被按钮挤到 180px，稍长的待办标题就 elide 成"…"，
// 用户看不到自己在被提醒什么。竖排把宽度让给文字本身：
// 320 卡片 - 左右 14×2 = 292，一行约 22 个汉字。
Item {
    id: reminderBubble

    ThemeTokens { id: theme }

    // ---- 宿主注入的四个输入（T-288）--------------------------------
    // 不写默认值以外的任何逻辑：谁提供数据、谁处理点击，都是调用方的事。
    property string title: ""
    property string body: ""
    // 点「稍后」：只收气泡，数据不动
    signal dismissed()
    // 点「完成」：真的处理掉这条待办
    signal completed()

    readonly property int padH: 14
    readonly property int padV: 12

    // 卡片理想宽度（T-281）：**由正文的自然宽度决定，不由按钮决定**。
    //
    // 第一版直接写 implicitWidth: contentColumn.implicitWidth + padH*2，
    // 实测出来只有 162px——因为 Column 的 implicitWidth 取「最宽子项」，
    // 而正文 Text 设了 width 之后**不参与 implicitWidth 计算**，
    // 于是宽度实际由「稍后 + 完成」那行动作决定（88 的按钮 + 文字按钮）。
    // 结果：一个本该 320 宽的卡片被两个按钮压成 162，正文只剩几个字一行。
    //
    // 现在用一块**不可见的测量副本**量正文的自然宽度：
    // 真正文的 width 是算出来的结果值，不能再被反过来读（那会成环）。
    // 测量副本不设 width、不换行，它的 implicitWidth 就是这段文字的理想宽度。
    readonly property real textNaturalWidth: Math.max(
        measureText.implicitWidth,
        titleText.implicitWidth + 12)     // +12 = 圆点 6 + 间距 6

    readonly property real actionRowWidth: actionRow.implicitWidth

    // 最小宽度 200（T-281）：内容决定宽度是对的，但当待办文本很短时
    // （如"交周报"），宽度会退化到由按钮行决定 = 162，
    // 「完成」按钮 88 宽就占了卡片的 54%，看着像"按钮撑满了整张卡"。
    // 200 让短文本时也有呼吸空间，长文本仍由 320 上限约束。
    readonly property real minWidth: 200

    implicitWidth: Math.min(Math.max(textNaturalWidth, actionRowWidth, minWidth) + padH * 2, 320)
    implicitHeight: contentColumn.implicitHeight + padV * 2
    height: implicitHeight

    // 尾巴朝向由 BubbleWindow 设置：气泡在宠物**下方**时尾巴朝上（指着宠物）。
    // 同窗时代做不到——尾巴位置固定死在顶部。
    property bool pointingUp: true

    // T-288：是否绘制尾巴。尾巴的语义是"指着宠物"，主窗里的横幅没有宠物可指，
    // 画出来就是一个孤零零的菱形——T-288 首次截图里它悬在正文与按钮之间，
    // 看着像渲染错位。默认 true 保持宠物路径不变，横幅侧显式关掉。
    property bool showTail: true

    // 测量副本：不参与布局、不可见、不设 width。
    // 与正文同字体同字号，唯一差别是它永远不换行也不 elide。
    // 放在这里（而非 contentColumn 里）是为了不被 Column 当子项参与排布。
    Text {
        id: measureText
        visible: false
        text: reminderBubble.body
        font.pixelSize: theme.fontBodySpec
        wrapMode: Text.NoWrap
    }

    // 2px 硬投影（规范 §6：软贴纸风，投影是硬边的，不加模糊）
    Rectangle {
        anchors.fill: body
        anchors.leftMargin: theme.shadowOffsetSticker
        anchors.topMargin: theme.shadowOffsetSticker
        radius: theme.radiusCardSpec
        color: theme.shadowSticker
    }

    Rectangle {
        id: body
        anchors.fill: parent
        radius: theme.radiusCardSpec
        color: theme.hintWarnBg
        border.color: theme.hintWarnBorder
        border.width: theme.borderWidthCard
    }

    // 气泡尾巴（旋转的小方块）。描边必须与主体一致，否则接缝会露线。
    Rectangle {
        visible: reminderBubble.showTail
        width: 12
        height: 12
        rotation: 45
        color: theme.hintWarnBg
        border.color: theme.hintWarnBorder
        border.width: theme.borderWidthCard
        anchors.horizontalCenter: parent.horizontalCenter
        y: reminderBubble.pointingUp ? -6 : reminderBubble.height - 6
    }

    Column {
        id: contentColumn
        anchors.left: parent.left
        anchors.right: parent.right
        anchors.top: parent.top
        anchors.leftMargin: padH
        anchors.rightMargin: padH
        anchors.topMargin: padV
        spacing: 8

        // ---- 标题行：小圆点 + 标题 ----
        // 用圆点而不是 emoji（规范 R1 禁用 emoji），也不额外引图标素材。
        Row {
            spacing: 6
            Rectangle {
                width: 6
                height: 6
                radius: width / 2
                color: theme.hintWarnText
                anchors.verticalCenter: parent.verticalCenter
            }
            Text {
                id: titleText
                text: reminderBubble.title
                font.pixelSize: theme.fontBodySpec
                font.bold: true
                color: theme.hintWarnText
                elide: Text.ElideRight
                width: Math.min(implicitWidth, contentColumn.width - 12)
            }
        }

        // ---- 正文：待办内容 ----
        // width 用 reminderBubble 的**已定宽度**减去左右内边距，而不是 parent.width。
        //
        // 为什么不能写 parent.width：卡片宽度算式里读了 bodyText.implicitWidth，
        // 而 implicitWidth 又受自身 width 影响 → 构成环，QML 会放弃整条绑定
        // （T-280 在 BubbleWindow 上已经踩过一次，症状是尺寸静默退回默认值）。
        // 这里用 reminderBubble.width - padH*2：它是本行上方算好的结果值，
        // 不再回读正文 → 单向，环断开。
        Text {
            id: bodyText
            text: reminderBubble.body
            font.pixelSize: theme.fontBodySpec
            color: theme.inkPrimary
            width: reminderBubble.width - padH * 2
            wrapMode: Text.WrapAtWordBoundaryOrAnywhere
            maximumLineCount: 3
            elide: Text.ElideRight
            lineHeight: theme.lineHeightBubble
            lineHeightMode: Text.ProportionalHeight
        }

        // ---- 动作行 ----
        // 右对齐：主操作"完成"落在右下角，是鼠标的自然停靠点。
        Row {
            id: actionRow
            anchors.right: parent.right
            spacing: 8

            // 「稍后」：只收气泡，不动待办数据。
            // 用文字按钮而非次按钮：两个同等重量的按钮会让人犹豫，
            // 次要动作用文字按钮，视觉主次才分得开。
            TextButton {
                text: tr.id("#000036")
                // neutral：紧邻橙色主按钮，退回中性色才分得出主次（T-281）
                neutral: true
                anchors.verticalCenter: parent.verticalCenter
                onClicked: reminderBubble.dismissed()
            }

            // 「完成」：真的把待办标掉（T-281 新增）。
            PrimaryButton {
                text: tr.id("#000037")
                implicitHeight: theme.controlHeightSm
                height: theme.controlHeightSm
                onClicked: reminderBubble.completed()
            }
        }
    }
}