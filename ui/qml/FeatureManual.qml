import QtQuick 2.15
import QtQuick.Controls 2.15
import QtQuick.Layouts 1.15

// 功能手册页（T-277 / REQ-277 / D-58）。
//
// 用户原话（决定了本页的全部形态）：
//   "支持查询什么你可以在右键菜单中增加一个查看功能的入口，比如一个表格形式，
//    用户也可以看到支持查询什么东西，后期也可以扩展。但是这个表格需要进行分类……
//    这个表格有点像用户手册，然后用户手册有支持配置，不要全部都揉在一起"
//   "Q1 B：主界面里的一个页面，和设置平级。表格和配置在同一个界面里。"
//
// ---- 与设置页的职责分工（D-58 明文）----
//   设置页只放"我的偏好"（外观、行为）；
//   本页放"我会做什么 + 怎么开通"。
//   所以飞书授权从设置页整体搬到了这里——它属于"怎么开通"，不是"偏好"。
//
// ---- 结构 ----
//   外壳（圆角 + 硬投影，与设置页同一套软贴纸语言）
//     ├ 页头：标题 + 副标题 + 拖动热区
//     ├ 分类页签行（水平，4 个）
//     └ 内容区（ScrollView）
//          ├ 当前分类的说明
//          ├ 条目卡片（表格形态：名称 | 说明 | 你可以这么说）
//          └ 该分类有 needsSetup 条目时，内嵌配置区（目前只有飞书）
//
// ---- 为什么用"页签切换"而不是"四段纵向排列" ----
// 用户说"不要全部都揉在一起"。四段全铺开的话，飞书配置会把整页撑得很长，
// 而用户打开手册的目的通常只有一个（"我想知道有什么"或"我要开通飞书"）。
// 页签让每次只看一类，配置就贴在它所属的那一类下面——这才是"同一界面内"的正解。
//
// ---- 样式约束（规范 §10.1 硬规则 R1~R8）----
//   · 色值/字号/圆角一律用 theme 令牌，不写字面量
//   · 不用 Qt 原生 Button（用 PrimaryButton / SecondaryButton）
//   · 每个 MouseArea 都有 cursorShape
//   · 不做任何网络/文件 IO（QML 零业务逻辑）
//   · 只用已部署的模块：QtQuick / Window / Layouts / Controls
ApplicationWindow {
    id: featureManual
    objectName: "featureManualRoot"

    // petSettings / feishu / featureManualModel 来自 C++ context property
    // （T-288：这里原本还列了 petEngine，已随宠物删除，不要再写它）

    width: 520
    height: 620
    minimumWidth: 460
    minimumHeight: 420
    title: "DeskMate能做什么"
    color: "transparent"
    flags: Qt.Window | Qt.FramelessWindowHint | Qt.WindowStaysOnTopHint

    ThemeTokens { id: theme }

    // 当前分类 id。默认时间提醒——它是用户最常用、也最容易验证的一类。
    property string currentCategory: "reminder"

    // 外壳内缩（与设置页一致：窗口透明，可见边界交给内层圆角外壳）
    readonly property int shellMargin: 5

    // ---- hover 提示（与设置页同一机制，供 HintIcon 调用）----
    // 这里的提示内容很少（只有飞书配置区两三个），但机制必须一致，
    // 否则 HintIcon 的 host 契约就分叉了。
    property string hintText: ""
    property var hintAnchorItem: null

    function showHint(text, anchorItem) {
        hintText = text
        hintAnchorItem = anchorItem
    }
    function hideHint(anchorItem) {
        // 只有"当前显示的那个图标"才能关掉气泡（与设置页同款防抖，原因见 SettingsPanel）
        if (hintAnchorItem === anchorItem) {
            hintText = ""
            hintAnchorItem = null
        }
    }

    // ---- 当前分类的元信息 ----
    readonly property var categoryList: featureManualModel !== null
                                          ? featureManualModel.categoriesForUi() : []

    function categoryIndex(id) {
        for (var i = 0; i < categoryList.length; ++i) {
            if (categoryList[i].id === id)
                return i
        }
        return 0
    }
    function categoryTitle(id) {
        var i = categoryIndex(id)
        return categoryList.length > i ? categoryList[i].title : ""
    }
    function categorySubtitle(id) {
        var i = categoryIndex(id)
        return categoryList.length > i ? categoryList[i].subtitle : ""
    }

    // 当前分类的条目。每次绑定刷新时重取——条目数不会变，
    // 但 available 字段会随飞书连接状态变（未连接→已连接要立刻反映）。
    readonly property var currentEntries: {
        // 依赖 feishu.connected 让绑定在连接状态变化时重算
        var connected = (feishu !== null && feishu.connected)
        var raw = featureManualModel !== null
                    ? featureManualModel.entriesOf(currentCategory) : []
        // 飞书条目：静态层 available=true 只表示"已实现"，
        // 此刻是否真的能用要看连接状态。这里覆盖，不修改 C++ 表——
        // 表描述"能力存在"，界面描述"此刻可用"，两者是不同的东西。
        if (currentCategory === "feishu") {
            for (var i = 0; i < raw.length; ++i)
                raw[i].available = connected
        }
        return raw
    }

    // 当前分类是否需要显示配置区（有 needsSetup 条目才显示）
    readonly property bool needsSetupSection: {
        if (featureManualModel === null)
            return false
        var es = featureManualModel.entriesOf(currentCategory)
        for (var i = 0; i < es.length; ++i) {
            if (es[i].needsSetup)
                return true
        }
        return false
    }

    Item {
        id: windowShell
        anchors.fill: parent
        anchors.margins: featureManual.shellMargin

        // 硬投影（QtGraphicalEffects 未部署，只能实心色块，规范铁律 2）
        Rectangle {
            anchors.fill: parent
            anchors.leftMargin: theme.shadowOffsetWindow
            anchors.topMargin: theme.shadowOffsetWindow
            radius: theme.radiusWindow
            color: theme.shadowWindow
        }

        Rectangle {
            id: shellBody
            anchors.fill: parent
            radius: theme.radiusWindow
            color: theme.surfaceWindow
            border.width: theme.borderWidthWindow
            border.color: theme.borderWindow
            clip: true

            ColumnLayout {
                anchors.fill: parent
                anchors.margins: theme.spaceLg
                spacing: theme.spaceMd

                // ================= 页头 =================
                // 整块页头是拖动热区（无边框窗口的必需件）。
                // 注意 preventStealing 在下面的 ScrollView 里才需要；页头不在滚动区内，
                // 但保持同款写法以免以后挪位置时漏掉。
                Item {
                    objectName: "featureManualHeader"
                    Layout.fillWidth: true
                    Layout.preferredHeight: headerColumn.implicitHeight

                    ColumnLayout {
                        id: headerColumn
                        anchors.fill: parent
                        spacing: 2
                        Text {
                            objectName: "featureManualTitle"
                            text: "DeskMate能做什么"
                            font.pixelSize: theme.fontPageTitleSpec
                            font.bold: true
                            color: theme.inkPrimary
                        }
                        Text {
                            Layout.fillWidth: true
                            // 这句话说明"手册是说明书，不是控制台"——
                            // 用户点条目不会执行任何操作，只看到说法。
                            // 不写清楚的话，用户会以为点一下就触发。
                            text: "按分类查看。下面每一条都可以直接照着说。"
                            font.pixelSize: theme.fontCaptionSpec
                            color: theme.inkSecondary
                            wrapMode: Text.WordWrap
                        }
                    }

                    MouseArea {
                        objectName: "featureManualHeaderDrag"
                        anchors.fill: parent
                        preventStealing: true
                        cursorShape: Qt.SizeAllCursor
                        onPressed: if (windowDrag) windowDrag.begin(featureManual)
                        onPositionChanged: if (windowDrag) windowDrag.moveStep()
                        onReleased: if (windowDrag) windowDrag.end()
                        onCanceled: if (windowDrag) windowDrag.end()
                    }
                }

                // ================= 分类页签 =================
                // 用 Repeater 而不是写死 4 个：分类由 C++ 表决定，
                // 页签只是它的投影。以后加分类不用改这里。
                RowLayout {
                    objectName: "featureManualTabs"
                    Layout.fillWidth: true
                    spacing: theme.spaceSm

                    Repeater {
                        objectName: "featureManualTabRepeater"
                        model: featureManual.categoryList
                        delegate: Rectangle {
                            // 页签宽度按内容自适应，剩余空间由末尾的填充项吃掉，
                            // 这样 4 个页签不会因为均分而在宽屏上显得空旷。
                            Layout.preferredWidth: tabLabel.implicitWidth + theme.spaceMd * 2
                            implicitHeight: theme.controlHeightSm
                            radius: theme.radiusPillSpec > height ? height / 2
                                                                  : theme.radiusControlSpec
                            color: featureManual.currentCategory === modelData.id
                                   ? theme.accent : theme.surfaceCard
                            border.width: theme.borderWidthControl
                            border.color: featureManual.currentCategory === modelData.id
                                          ? theme.borderOnAccent : theme.borderControl

                            Text {
                                id: tabLabel
                                anchors.centerIn: parent
                                text: modelData.title + " " + modelData.count
                                font.pixelSize: theme.fontCaptionSpec
                                font.weight: featureManual.currentCategory === modelData.id
                                             ? Font.Medium : Font.Normal
                                color: featureManual.currentCategory === modelData.id
                                       ? theme.textOnAccent : theme.inkSecondary
                            }

                            MouseArea {
                                objectName: "featureManualTab_" + modelData.id
                                anchors.fill: parent
                                cursorShape: Qt.PointingHandCursor
                                onClicked: {
                                    featureManual.currentCategory = modelData.id
                                    // 切分类要回到顶部，否则从"网络查询"（4 条）切到
                                    // "对话 AI"（1 条）时会停在一个越界的滚动位置，
                                    // 表现为"这页是空的"。
                                    //
                                    // ⚠ 不能写 contentScroll.contentY：
                                    // ScrollView 本身没有 contentY，它是 Flickable 的属性。
                                    // 直接写会报 "Cannot assign to non-existent property"，
                                    // 而且**只进日志、不影响 PASS**——这类告警最容易一直留着。
                                    // ScrollView 的 contentItem 才是那个 Flickable。
                                    if (contentScroll.contentItem)
                                        contentScroll.contentItem.contentY = 0
                                }
                            }
                        }
                    }
                    Item { Layout.fillWidth: true }
                }

                // ================= 内容区 =================
                ScrollView {
                    id: contentScroll
                    objectName: "featureManualScroll"
                    Layout.fillWidth: true
                    Layout.fillHeight: true
                    contentWidth: availableWidth
                    clip: true
                    ScrollBar.vertical.policy: ScrollBar.AsNeeded

                    ColumnLayout {
                        width: contentScroll.width - 4
                        spacing: theme.cardGapSpec

                        // ---- 分类说明 ----
                        Text {
                            objectName: "featureManualCategorySubtitle"
                            Layout.fillWidth: true
                            text: featureManual.categorySubtitle(featureManual.currentCategory)
                            font.pixelSize: theme.fontBodySpec
                            color: theme.inkSecondary
                            wrapMode: Text.WordWrap
                            lineHeight: theme.lineHeightBody
                        }

                        // ---- 条目表格 ----
                        // 形态：每行一条能力，三列（名称 / 说明 / 你可以这么说）。
                        // 为什么不用 TableView：它需要 QtQuick.Controls 的完整样式，
                        // 本项目只有 Basic 样式（规范 §10.0），表格线画不出来；
                        // 且内容要换行，"表格"在这里的价值是**对齐**，不是网格线。
                        //
                        // 用 Repeater + 固定列宽实现对齐，"表头"单独画一行。
                        Rectangle {
                            objectName: "featureManualTable"
                            Layout.fillWidth: true
                            color: theme.surfaceCard
                            radius: theme.radiusCardSpec
                            border.width: theme.borderWidthCard
                            border.color: theme.borderCard
                            implicitHeight: tableColumn.implicitHeight + theme.cardPadding * 2

                            ColumnLayout {
                                id: tableColumn
                                anchors.fill: parent
                                anchors.margins: theme.cardPadding
                                spacing: theme.spaceMd

                                // 表头
                                RowLayout {
                                    Layout.fillWidth: true
                                    spacing: theme.spaceMd
                                    Text {
                                        Layout.preferredWidth: 96
                                        text: "功能"
                                        font.pixelSize: theme.fontCaptionSpec
                                        font.bold: true
                                        color: theme.inkTertiary
                                    }
                                    Text {
                                        Layout.fillWidth: true
                                        text: "说明"
                                        font.pixelSize: theme.fontCaptionSpec
                                        font.bold: true
                                        color: theme.inkTertiary
                                    }
                                }

                                // 表头与行之间的分隔线（1px，用令牌色）
                                Rectangle {
                                    Layout.fillWidth: true
                                    implicitHeight: theme.borderWidthCard
                                    color: theme.borderCard
                                }

                                Repeater {
                                    objectName: "featureManualEntryRepeater"
                                    model: featureManual.currentEntries
                                    delegate: ColumnLayout {
                                        Layout.fillWidth: true
                                        spacing: theme.spaceXs

                                        RowLayout {
                                            Layout.fillWidth: true
                                            spacing: theme.spaceMd

                                            // 列 1：功能名 + 状态标记
                                            ColumnLayout {
                                                Layout.preferredWidth: 96
                                                spacing: 2

                                                Text {
                                                    objectName: "entryName_" + modelData.id
                                                    Layout.fillWidth: true
                                                    text: modelData.name
                                                    font.pixelSize: theme.fontBodySpec
                                                    font.weight: Font.Medium
                                                    // 不可用的条目标灰：用户一眼看出"这个还没做/还没开通"，
                                                    // 而不是照着说话然后没反应（那正是 T-276 要避免的失败模式）
                                                    color: modelData.available
                                                           ? theme.inkPrimary : theme.inkTertiary
                                                    wrapMode: Text.WordWrap
                                                }

                                                // 状态小标：只在不可用时出现，可用时不加噪声。
                                                // 两种不可用要区分清楚：
                                                //   needsSetup && !available → "未开通"（去下面配置就能用）
                                                //   !needsSetup && !available → "开发中"（现在配置也没用）
                                                Text {
                                                    objectName: "entryBadge_" + modelData.id
                                                    Layout.fillWidth: true
                                                    visible: !modelData.available
                                                    text: modelData.needsSetup ? "未开通" : "开发中"
                                                    font.pixelSize: theme.fontMicro
                                                    color: modelData.needsSetup
                                                           ? theme.hintWarnText : theme.inkTertiary
                                                    wrapMode: Text.WordWrap
                                                }
                                            }

                                            // 列 2：说明
                                            Text {
                                                objectName: "entrySummary_" + modelData.id
                                                Layout.fillWidth: true
                                                text: modelData.summary
                                                font.pixelSize: theme.fontBodySpec
                                                color: modelData.available
                                                       ? theme.inkSecondary : theme.inkTertiary
                                                wrapMode: Text.WordWrap
                                                lineHeight: theme.lineHeightBody
                                            }
                                        }

                                        // 列 3：示例话术。单独一行、缩进对齐"说明"列，
                                        // 因为它可能有多条，塞进 RowLayout 会把行撑歪。
                                        //
                                        // ⚠ 这里必须套一层 Item 来产生左边距：
                                        // Flow 是 Positioner，**不参与 Layout**，
                                        // 它的 Layout.leftMargin / Layout.fillWidth 全部无效
                                        //（真图核对时踩到：标签贴在卡片左边缘，没和"说明"列对齐）。
                                        // 套一个 Layout.fillWidth 的 Item 当容器，
                                        // 再让 Flow 在容器里 anchors.left 留白，缩进才生效。
                                        Item {
                                            Layout.fillWidth: true
                                            Layout.preferredHeight: examplesFlow.implicitHeight
                                            Layout.leftMargin: 96 + theme.spaceMd

                                            Flow {
                                                id: examplesFlow
                                                anchors.left: parent.left
                                                anchors.right: parent.right
                                                spacing: theme.spaceXs

                                                Repeater {
                                                    model: modelData.examples
                                                    delegate: Rectangle {
                                                        implicitHeight: exampleLabel.implicitHeight + 8
                                                        implicitWidth: Math.min(
                                                            exampleLabel.implicitWidth + theme.spaceSm * 2,
                                                            tableColumn.width - 96 - theme.spaceMd - theme.spaceSm)
                                                        radius: theme.radiusControlSpec
                                                        color: theme.hintInfoSurface
                                                        border.width: theme.borderWidthCard
                                                        border.color: theme.hintInfoBorder

                                                        Text {
                                                            id: exampleLabel
                                                            anchors.fill: parent
                                                            anchors.leftMargin: theme.spaceSm
                                                            anchors.rightMargin: theme.spaceSm
                                                            text: "「" + modelData + "」"
                                                            font.pixelSize: theme.fontCaptionSpec
                                                            color: theme.inkSecondary
                                                            elide: Text.ElideRight
                                                            verticalAlignment: Text.AlignVCenter
                                                        }
                                                    }
                                                }
                                            }
                                        }
                                    }
                                }
                            }
                        }

                        // ---- 配置区（仅当该分类有 needsSetup 条目）----
                        // 飞书配置整体内嵌在这里。**这是它唯一的存在位置**——
                        // 设置页已删干净（REQ-277 验收 5 用脚本 grep 守着）。
                        Loader {
                            objectName: "featureManualSetupLoader"
                            Layout.fillWidth: true
                            active: featureManual.needsSetupSection
                            visible: active
                            sourceComponent: feishuSetupComponent
                        }

                        Component {
                            id: feishuSetupComponent
                            FeishuSetupCard {
                                host: featureManual
                            }
                        }

                        Item { Layout.fillWidth: true; Layout.preferredHeight: 4 }
                    }
                }

                // ================= 底部操作栏 =================
                // 只留「关闭」。手册没有"恢复默认"——它不存任何偏好，
                // 放一个无效按钮只会让用户以为手册有可改的东西。
                RowLayout {
                    Layout.fillWidth: true
                    spacing: theme.spaceMd
                    Item { Layout.fillWidth: true }
                    SecondaryButton {
                        objectName: "featureManualClose"
                        text: "关闭"
                        Layout.preferredWidth: 96
                        onClicked: featureManual.close()
                    }
                }
            }

            // ---- 无边框窗口缩放热区（与设置页同款，贴外壳边缘）----
            MouseArea {
                objectName: "featureManualResizeLeft"
                anchors.left: parent.left
                anchors.top: parent.top
                anchors.bottom: parent.bottom
                width: 4
                z: 100
                cursorShape: Qt.SizeHorCursor
                onPressed: featureManual.startSystemResize(Qt.LeftEdge)
            }
            MouseArea {
                objectName: "featureManualResizeRight"
                anchors.right: parent.right
                anchors.top: parent.top
                anchors.bottom: parent.bottom
                width: 4
                z: 100
                cursorShape: Qt.SizeHorCursor
                onPressed: featureManual.startSystemResize(Qt.RightEdge)
            }
            MouseArea {
                objectName: "featureManualResizeTop"
                anchors.top: parent.top
                anchors.left: parent.left
                anchors.right: parent.right
                height: 4
                z: 100
                cursorShape: Qt.SizeVerCursor
                onPressed: featureManual.startSystemResize(Qt.TopEdge)
            }
            MouseArea {
                objectName: "featureManualResizeBottom"
                anchors.bottom: parent.bottom
                anchors.left: parent.left
                anchors.right: parent.right
                height: 4
                z: 100
                cursorShape: Qt.SizeVerCursor
                onPressed: featureManual.startSystemResize(Qt.BottomEdge)
            }

            // ---- hover 提示气泡（与设置页同一套定位策略）----
            Rectangle {
                id: hintBubble
                objectName: "featureManualHintBubble"
                visible: featureManual.hintText.length > 0
                z: 200

                readonly property Item anchorItem: featureManual.hintAnchorItem
                readonly property bool anchorReady: anchorItem !== null && anchorItem !== undefined
                readonly property real anchorX: anchorReady
                        ? anchorItem.mapToItem(shellBody, anchorItem.width / 2, 0).x
                        : 0
                readonly property real anchorY: anchorReady
                        ? anchorItem.mapToItem(shellBody, 0, anchorItem.height).y
                        : 0
                readonly property bool toLeft: anchorReady && anchorX > shellBody.width / 2

                width: Math.min(bubbleText.implicitWidth + 16, 240)
                height: bubbleText.implicitHeight + 14
                radius: theme.radiusControlSpec
                color: theme.surfaceCard
                border.width: theme.borderWidthCard
                border.color: theme.borderControl

                x: {
                    if (!anchorReady) return 0
                    var target = toLeft ? anchorX - width - 8 : anchorX + 8
                    if (target < 6) target = 6
                    if (target + width > shellBody.width - 6) target = shellBody.width - width - 6
                    return target
                }
                y: {
                    if (!anchorReady) return 0
                    var target = anchorY + 4
                    if (target + height > shellBody.height - 6)
                        target = shellBody.height - height - 6
                    if (target < 6) target = 6
                    return target
                }

                Text {
                    id: bubbleText
                    anchors.fill: parent
                    anchors.margins: 8
                    text: featureManual.hintText
                    color: theme.inkPrimary
                    font.pixelSize: theme.fontCaptionSpec
                    lineHeight: theme.lineHeightBody
                    wrapMode: Text.Wrap
                }
            }
        }
    }
}