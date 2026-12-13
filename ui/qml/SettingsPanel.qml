import QtQuick 2.15
import QtQuick.Controls 2.15
import QtQuick.Layouts 1.15

// 设置面板（T-216 视觉重做）。
// 设计取向：Windows 11 / macOS 系统设置——浅灰窗口底 + 白色分组卡片 + 三级排版 +
// 统一控件（PetSwitch / PetField / PetPrimaryButton / PetSecondaryButton）。
// 只换外观，不改任何行为：
//   · 所有 objectName 原样保留（selftest E11/E15/E16 靠它合成点击/定位）
//   · 所有 setter 调用、enabled 置灰、onEditingFinished 逻辑不变
//   · QML 不保存业务状态，只展示与转发 petSettings / conversation。
//   · 拖放导入已在 T-237 删除（用户："只需要手动输入就行"）。
ApplicationWindow {
    id: settingsPanel
    objectName: "settingsPanel"

    // petSettings / petEngine / conversation 来自 C++ context property（全局注入）

    width: 360
    height: 640
    minimumWidth: 340
    minimumHeight: 480
    title: "灵宠设置"
    // T-250：窗口本体透明，可见边界交给内层的圆角外壳（软贴纸风）。
    // 原因：Qt 的 Window 不支持 radius，只有"透明窗口 + 内画圆角"才能做出圆角与硬投影。
    color: "transparent"
    // T-218：去掉系统标题栏（原生标题条与自绘卡片 UI 风格割裂，用户两轮反馈）。
    // 标题改由页面内的"灵宠设置"页头承担，并提供拖动区与关闭按钮。
    flags: Qt.Window | Qt.FramelessWindowHint | Qt.WindowStaysOnTopHint

    ThemeTokens { id: theme }

    // ---- 截图探针（T-257，仅自动化截图使用）----
    // 由 C++ 侧按环境变量 SPIRITPET_HINT_PROBE 注入图标名，值为空时**完全无行为**。
    // 存在的唯一理由：本环境注入不了真实鼠标移动，hover 无法端到端触发，
    // 而"气泡是否出界/被裁"这类布局缺陷只能靠截图发现（规范 §10.4）。
    property string hintProbeName: ""
    onHintProbeNameChanged: {
        if (hintProbeName.length === 0)
            return
        // 等一帧，确保图标已完成布局（mapToItem 需要真实几何）
        Qt.callLater(function() { settingsPanel.probeHint(hintProbeName) })
    }

    // ---- 设置页外壳（T-250，与对话页同一套软贴纸语言）----
    // 结构：windowShell → 硬投影 + shellBody（圆角 + 1px 同色系描边 + clip）
    // 所有原有控件都挂到 shellBody 里，视觉边界从"窗口"变成"外壳"。
    readonly property int shellMargin: 5

    // ============ hover 提示（T-257）============
    //
    // 用户 2026-12-13："设置页面有很多文字注释嘛，这种方式有没有优化空间，
    // 比如添加一个图标，我hover上去就可以直接显示注释信息"。
    //
    // 改造原则（不是"把字都藏起来"，而是区分两类文字）：
    //   · **说明类**（为什么这样、去哪拿 key、留空会怎样）→ 收进 hover 提示。
    //     这类文字用户只在"第一次配"或"出问题时"才需要，常驻等于每次都在挡路。
    //   · **状态类**（当前在用哪个通道、连接检查结果、错误原因）→ **必须常驻**。
    //     它们本身就是"此刻的事实"，藏起来等于藏起设置页的核心价值。
    //     这条边界是本轮改动的关键判断，不是偷懒全藏。
    //
    // 实现为什么自己画气泡、不用 Controls 的 ToolTip：见 PetHintIcon.qml 头注释
    //（透明圆角窗口 + Overlay 层定位冲突，以及 Basic 样式与软贴纸不兼容）。
    property string hintText: ""
    property var hintAnchorItem: null

    // 由 PetHintIcon 调用。anchorItem 是图标本身，用于定位。
    function showHint(text, anchorItem) {
        hintText = text
        hintAnchorItem = anchorItem
    }
    function hideHint(anchorItem) {
        // 只有"当前显示的那个图标"才能关掉气泡。
        // 否则鼠标快速划过两个图标时，后一个的 exited 会关掉前一个刚打开的气泡
        //（enter/exit 的到达顺序不保证与视觉顺序一致），表现为"提示闪一下就没"。
        if (hintAnchorItem === anchorItem) {
            hintText = ""
            hintAnchorItem = null
        }
    }

    // 按 objectName 找图标并显示其提示。**仅供自动化截图使用**（tools/test/capture_hint.py）。
    // 为什么需要它：本环境注入不了真实鼠标移动，hover 无法端到端触发；
    // 而布局类缺陷（气泡出界、被裁）只能靠真机截图发现（规范 §10.4）。
    // 它走的是与 hover 完全相同的 showHint() 路径，差别只在触发源。
    function probeHint(name) {
        var item = findHintByName(name)
        if (!item)
            return false
        scrollIntoView(item)
        // 滚动后布局要过一帧才更新，否则 mapToItem 拿到的是滚动前的坐标
        Qt.callLater(function() { showHint(item.hint, item) })
        return true
    }

    // 把控件滚进可视区。截图探针需要它：底部的图标（飞书重定向那条）不滚动就拍不到，
    // 而"气泡靠近窗口底时是否上翻"正是本轮要验的布局行为之一。
    function scrollIntoView(item) {
        var p = item.parent
        while (p) {
            // ScrollView 的内容容器是 Flickable，用 contentY 滚动
            if (p.contentY !== undefined && p.contentHeight !== undefined
                    && p.height !== undefined && p.contentHeight > p.height) {
                var pos = item.mapToItem(p, 0, 0).y
                var target = p.contentY + pos - p.height / 2
                if (target < 0) target = 0
                var maxY = p.contentHeight - p.height
                if (target > maxY) target = maxY
                p.contentY = target
                return true
            }
            p = p.parent
        }
        return false
    }

    // 递归按 objectName 找 PetHintIcon。为什么不用 findChild：
    // 那是 C++ 的接口，QML 侧没有；而 Repeater/Layout 里的子项必须递归才找得到。
    function findHintByName(name) {
        function walk(node) {
            if (!node || !node.children)
                return null
            for (var i = 0; i < node.children.length; ++i) {
                var c = node.children[i]
                if (c.objectName === name && c.hint !== undefined)
                    return c
                var r = walk(c)
                if (r)
                    return r
            }
            return null
        }
        return walk(settingsPanel.contentItem ? settingsPanel.contentItem : settingsPanel)
    }

    Item {
        id: windowShell
        anchors.fill: parent
        anchors.margins: settingsPanel.shellMargin

        // 硬投影：右下 3px 实心色块（QtGraphicalEffects 未部署，只能用硬投影）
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
            clip: true    // 圆角处必须裁切，否则内部方角区域会从圆角露出来

            // ============ 固定底部操作栏（主操作恒在可视区，自动化点击必命中）============
            Rectangle {
                id: footer
                anchors.left: parent.left
                anchors.right: parent.right
                anchors.bottom: parent.bottom
                height: 60
                color: theme.surfaceWindow

                RowLayout {
                    anchors.fill: parent
                    anchors.leftMargin: theme.spaceLg
                    anchors.rightMargin: theme.spaceLg
                    spacing: theme.spaceMd

                    PetSecondaryButton {
                        objectName: "buttonResetAll"
                        text: "恢复默认"
                        Layout.fillWidth: true
                        onClicked: petSettings.resetAll()
                    }
                    PetPrimaryButton {
                        objectName: "buttonClose"
                        text: "关闭"
                        Layout.fillWidth: true
                        onClicked: settingsPanel.close()
                    }
                }
            }

            ScrollView {
                id: scroller
                anchors.top: parent.top
                anchors.left: parent.left
                anchors.right: parent.right
                anchors.bottom: footer.top
                anchors.margins: theme.spaceLg
                anchors.bottomMargin: theme.spaceSm
                contentWidth: availableWidth
                clip: true
                ScrollBar.vertical.policy: ScrollBar.AsNeeded

                ColumnLayout {
                    width: scroller.width - 4
                    spacing: theme.cardGap

            // ---- 页头 ----
            // T-218：无边框后这既是标题也是拖动区（原生标题栏已去掉）。
            // T-222：整块页头（标题 + 副标题）作为一个不参与布局的容器，拖动热区铺满它。
            //   直接在 ColumnLayout 的子项上写 anchors.fill 会触发
            //   "Detected anchors on an item that is managed by a layout" 告警
            //   （布局子项的坐标由布局接管，anchors 属未定义行为）。
            Item {
                objectName: "settingsHeader"
                Layout.fillWidth: true
                Layout.topMargin: 2
                // 页头高度 = 标题 + 副标题 + 间距，随字体缩放自适应
                Layout.preferredHeight: headerColumn.implicitHeight

                ColumnLayout {
                    id: headerColumn
                    anchors.fill: parent
                    spacing: 2
                    Text {
                        objectName: "settingsTitleText"
                        text: "灵宠设置"
                        font.pixelSize: theme.fontPageTitle
                        font.bold: true
                        color: theme.textPrimary
                    }
                    Text {
                        text: "外观、行为与 AI 接口偏好"
                        font.pixelSize: theme.fontCaption
                        color: theme.textSecondary
                    }
                }

                // T-222：拖动热区覆盖整个页头，而不是只压在"灵宠设置"四个字的字形上
                //（原实现可用面积不到 20×90px，用户体感就是"拖不动"）。
                //
                // 关键：这里在 ScrollView 里，Flickable 默认会把按下+移动当成滚动手势抢走
                // → 必须 preventStealing，否则收不到 onPositionChanged，表现依然是"拖不动"。
                MouseArea {
                    objectName: "settingsTitleDrag"
                    anchors.fill: parent
                    preventStealing: true
                    cursorShape: Qt.SizeAllCursor
                    onPressed: if (windowDrag) windowDrag.begin(settingsPanel)
                    onPositionChanged: if (windowDrag) windowDrag.moveStep()
                    onReleased: if (windowDrag) windowDrag.end()
                    onCanceled: if (windowDrag) windowDrag.end()
                }
            }

            // ================= 卡片 1：外观 =================
            Rectangle {
                Layout.fillWidth: true
                color: theme.cardBg
                radius: theme.radiusLarge
                border.width: 1
                border.color: theme.cardBorder
                implicitHeight: appearanceCol.implicitHeight + theme.cardPadding * 2

                ColumnLayout {
                    id: appearanceCol
                    anchors.fill: parent
                    anchors.margins: theme.cardPadding
                    spacing: theme.spaceMd

                    Text {
                        Layout.fillWidth: true
                        text: "外观"
                        font.pixelSize: theme.fontSection
                        font.bold: true
                        color: theme.textPrimary
                    }

                    Text {
                        Layout.fillWidth: true
                        text: "皮肤"
                        font.pixelSize: theme.fontOption
                        color: theme.textSecondary
                    }
                    Row {
                        Layout.alignment: Qt.AlignHCenter
                        Layout.preferredHeight: 56
                        spacing: 18
                        Repeater {
                            // E11 经 itemAt(index) 取 delegate，objectName 必须保留
                            objectName: "skinRepeater"
                            model: ["orange", "grayblue", "pink"]
                            Rectangle {
                                width: 52; height: 52
                                radius: width / 2
                                // T-250（R1）：原来三个皮肤色是硬编码魔数，
                                // 改由 ThemeTokens.skinBodyColor() 提供（令牌里有镜像说明）。
                                color: theme.skinBodyColor(modelData)
                                border.color: petSettings && petSettings.skin === modelData ? theme.accent : "transparent"
                                border.width: 3
                                scale: petSettings && petSettings.skin === modelData ? 1.07 : 1.0
                                Behavior on scale { NumberAnimation { duration: 130; easing.type: Easing.OutCubic } }

                                Rectangle {
                                    anchors.centerIn: parent
                                    width: parent.width + 10; height: parent.height + 10
                                    radius: width / 2
                                    color: "transparent"
                                    border.width: petSettings && petSettings.skin === modelData ? 2 : 0
                                    border.color: theme.accentSoft
                                    visible: petSettings && petSettings.skin === modelData
                                }
                                Text {
                                    anchors.centerIn: parent
                                    text: modelData === "orange" ? "橘" : modelData === "grayblue" ? "灰" : "粉"
                                    // T-250（R6 字阶）：原来 15px 不在 5 级字阶里（规范 §3），
                                    // 15 与 14 的差别肉眼分不出，只会让排版失去节奏。归并到 fontSection。
                                    font.pixelSize: theme.fontSectionSpec
                                    font.bold: true
                                    color: theme.textOnAccent
                                }
                                MouseArea {
                                    // E11 经 Repeater::itemAt 拿到色块后向下找此 MouseArea
                                    objectName: "skinSwatchMouseArea"
                                    anchors.fill: parent
                                    cursorShape: Qt.PointingHandCursor
                                    onClicked: petSettings.setSkin(modelData)
                                }
                            }
                        }
                    }

                    // 尺寸切换已砍掉（T-236，用户 2026-12-11："设置页面大小切换这个功能砍掉，
                    // 我们需要的尺寸就是最小的尺寸，再小一点"）。现固定为唯一尺寸，
                    // 具体像素在 C++（PetModel::petSizePx）与 Main.qml 里，用户无需选择。
                }
            }

            // ================= 卡片 2：行为 =================
            Rectangle {
                Layout.fillWidth: true
                color: theme.cardBg
                radius: theme.radiusLarge
                border.width: 1
                border.color: theme.cardBorder
                implicitHeight: behaviorCol.implicitHeight + theme.cardPadding * 2

                ColumnLayout {
                    id: behaviorCol
                    anchors.fill: parent
                    anchors.margins: theme.cardPadding
                    spacing: theme.spaceMd

                    // T-257：卡片标题 + 提示图标（图标只在该卡片确有"需要解释的东西"时才加）
                    RowLayout {
                        Layout.fillWidth: true
                        spacing: 5
                        Text {
                            Layout.fillWidth: true
                            text: "行为"
                            font.pixelSize: theme.fontSection
                            font.bold: true
                            color: theme.textPrimary
                        }
                        PetHintIcon {
                            objectName: "hintBehavior"
                            host: settingsPanel
                            hint: "全屏应用时自动隐藏：看视频/演示时不让宠物挡画面。\n"
                                  + "任务完成系统通知：长任务结束时弹 Windows 通知。\n"
                                  + "开机自启：登录 Windows 后自动运行灵宠。"
                        }
                    }

                    // 三个开关显式声明（不用 Repeater）：E11 用 findChild 按 objectName
                    // 合成点击，Repeater delegate 不在父子树上会找不到。
                    PetSwitch {
                        objectName: "toggleHideOnFullscreen"
                        Layout.fillWidth: true
                        text: "全屏应用时自动隐藏"
                        checked: petSettings ? petSettings.hideOnFullscreen : true
                        onToggled: petSettings.setHideOnFullscreen(checked)
                    }
                    PetSwitch {
                        objectName: "toggleTaskNotification"
                        Layout.fillWidth: true
                        text: "任务完成系统通知"
                        checked: petSettings ? petSettings.taskNotification : false
                        onToggled: petSettings.setTaskNotification(checked)
                    }
                    PetSwitch {
                        objectName: "toggleAutoStart"
                        Layout.fillWidth: true
                        text: "开机自启"
                        checked: petSettings ? petSettings.autoStart : false
                        onToggled: petSettings.setAutoStart(checked)
                    }
                }
            }

            // ================= 卡片 3：AI 对话接口 =================
            Rectangle {
                Layout.fillWidth: true
                color: theme.cardBg
                radius: theme.radiusLarge
                border.width: 1
                border.color: theme.cardBorder
                implicitHeight: llmCol.implicitHeight + theme.cardPadding * 2

                ColumnLayout {
                    id: llmCol
                    anchors.fill: parent
                    anchors.margins: theme.cardPadding
                    spacing: theme.spaceSm

                    RowLayout {
                        Layout.fillWidth: true
                        spacing: 5
                        Text {
                            Layout.fillWidth: true
                            text: "AI 对话接口"
                            font.pixelSize: theme.fontSection
                            font.bold: true
                            color: theme.textPrimary
                        }
                        PetHintIcon {
                            objectName: "hintLlm"
                            host: settingsPanel
                            hint: "不开启自定义接口时，用的是内置免费通道（无需配置，但不保证稳定性）。\n"
                                  + "开启后填自己的地址 / 模型 / 密钥，改完自动保存并立即生效。\n"
                                  + "密钥只存进本机 Windows 凭据管理器，不进配置文件。"
                        }
                    }

                    // 当前生效通道（T-257 改造）
                    //
                    // 用户举例的正是这一条："比如当前使用你导入的自定义接口，这种提示信息
                    // 有优化空间"。所以判据不是"状态类一律常驻"，而是：
                    //   · **状态结论**保留常驻 —— 用户随时要能一眼看到"现在用的是什么"。
                    //     藏起来等于把答案藏起来，那不是简化，是功能退化。
                    //   · **解释性长句**（会发到第三方 / 不保证稳定性）挪进 hover 图标。
                    //     这类话读一次就够了，每次都在卡片顶上占三行是净损失。
                    // 结果：原来 47 字两行 → 现在 11 字一行 + 一个 ⓘ。
                    RowLayout {
                        Layout.fillWidth: true
                        spacing: 5
                        Rectangle {
                            Layout.fillWidth: true
                            implicitHeight: channelHint.implicitHeight + 12
                            radius: theme.radiusSmall
                            color: conversation && conversation.usingDefault ? theme.hintWarnBg : theme.hintOkBg
                            Text {
                                id: channelHint
                                objectName: "llmActiveChannelHint"
                                anchors.fill: parent
                                anchors.margins: 6
                                verticalAlignment: Text.AlignVCenter
                                wrapMode: TextEdit.WordWrap
                                text: conversation && conversation.usingDefault
                                      ? "当前：内置免费通道"
                                      : "当前：你导入的自定义接口"
                                color: conversation && conversation.usingDefault ? theme.hintWarnText : theme.hintOkText
                                font.pixelSize: theme.fontHint
                            }
                        }
                        PetHintIcon {
                            objectName: "hintActiveChannel"
                            host: settingsPanel
                            // 说明文案随通道变化——用户看到"内置免费通道"时想知道的是
                            // "数据会发到哪、稳不稳"，看到"自定义接口"时想知道的是"改在哪生效"。
                            hint: conversation && conversation.usingDefault
                                  ? "内置免费通道无需任何配置，开箱可用。\n"
                                    + "代价：对话内容会发送到第三方公共服务，且不保证服务稳定性。\n"
                                    + "如果你有自己的接口，打开下方「使用自定义接口」开关即可替换。"
                                  : "自定义接口的地址 / 模型 / 密钥填在下方的输入框里，改完自动保存并立即生效，不需要点保存。\n"
                                    + "密钥只存进本机 Windows 凭据管理器。"
                        }
                    }

                    // ---- 连通性自检（T-243）----
                    // 用户诉求原话："设置页面能直观知道是否连接成功模型，比如上一次
                    // 连接成功模型"。所以这里显示的不是"配好了"而是"真的通了 / 上次什么时候通的"。
                    // 必须真发一次请求才算数：配置齐 ≠ 能用，密钥过期、模型名写错、
                    // 额度用尽都只有真请求才知道。
                    Rectangle {
                        Layout.fillWidth: true
                        visible: conversation !== null
                        implicitHeight: connCol.implicitHeight + 14
                        radius: theme.radiusSmall
                        color: conversation && conversation.lastModelFailReason.length > 0
                               ? theme.hintWarnBg
                               : (conversation && conversation.lastModelOkAt.length > 0
                                  ? theme.hintOkBg : theme.cardBg)
                        border.width: 1
                        border.color: theme.divider

                        ColumnLayout {
                            id: connCol
                            anchors.fill: parent
                            anchors.margins: 7
                            spacing: 6

                            Text {
                                objectName: "llmConnStatus"
                                Layout.fillWidth: true
                                wrapMode: TextEdit.WordWrap
                                text: conversation ? conversation.connCheckText : ""
                                color: conversation && conversation.lastModelFailReason.length > 0
                                       ? theme.hintWarnText
                                       : (conversation && conversation.lastModelOkAt.length > 0
                                          ? theme.hintOkText : theme.textSecondary)
                                font.pixelSize: theme.fontHint
                            }

                            // T-250（R3）：原 Qt 原生 Button 在暖白底上是一块系统灰方角块，
                            // 和软贴纸语言完全不搭。换成统一的次级按钮。
                            // 但这里它在语义提示框内部（绿/黄底），标准次按钮的白底+描边
                            // 会变成"框套框"→ 用 inlineInHint 变体（规范 §8.1.1）。
                            PetSecondaryButton {
                                objectName: "llmCheckButton"
                                inlineInHint: true
                                implicitHeight: theme.controlHeightSm
                                height: theme.controlHeightSm
                                Layout.alignment: Qt.AlignLeft
                                text: conversation && conversation.connChecking
                                      ? "检查中…" : "检查连接"
                                enabled: conversation !== null && !conversation.connChecking
                                onClicked: if (conversation) conversation.checkModelConnection()
                            }
                        }
                    }


                    // 总开关（默认关闭）
                    PetSwitch {
                        id: llmCustomSwitch
                        objectName: "llmCustomSwitch"
                        Layout.fillWidth: true
                        text: "使用自定义接口"
                        font.bold: true
                        checked: conversation ? conversation.customEnabled : false
                        onToggled: if (conversation) conversation.setCustomEnabled(checked)
                    }
                    // 未开启提示（T-257 改造）
                    // 原来是 43 字两行常驻黄条。但它传达的信息其实就是"开关没开"——
                    // 而开关本身就在它上面 2px 处、且置灰区域已经说明了后果。
                    // 改成一行短句 + 图标：短句保留"能看见"（REQ-210 验收项 6 要求
                    // 明示不可用），长解释挪进 hover。
                    RowLayout {
                        Layout.fillWidth: true
                        visible: conversation !== null && !conversation.customEnabled
                        spacing: 5
                        Rectangle {
                            Layout.fillWidth: true
                            implicitHeight: lockedHint.implicitHeight + 12
                            radius: theme.radiusSmall
                            color: theme.hintWarnBg
                            Text {
                                id: lockedHint
                                objectName: "llmCustomLockedHint"
                                anchors.fill: parent
                                anchors.margins: 6
                                verticalAlignment: Text.AlignVCenter
                                wrapMode: TextEdit.WordWrap
                                text: "未开启：下方区域不可用"
                                color: theme.hintWarnText
                                font.pixelSize: theme.fontHint
                            }
                        }
                        PetHintIcon {
                            objectName: "hintCustomLocked"
                            host: settingsPanel
                            hint: "自定义接口未开启时，只能使用内置免费通道。\n"
                                  + "打开上方「使用自定义接口」开关后，下方的地址 / 模型 / 密钥才能编辑并生效。"
                        }
                    }

                    // 自定义接口区域：未开启时整块置灰且真正不可操作
                    ColumnLayout {
                        id: llmCustomArea
                        objectName: "llmCustomArea"
                        Layout.fillWidth: true
                        spacing: theme.spaceSm
                        enabled: conversation !== null && conversation.customEnabled
                        opacity: enabled ? 1.0 : 0.45

                        // T-237（用户 2026-12-11）："拖入密钥这个功能砍掉，只需要手动输入就行"。
                        // 原先是 DropArea + 路径输入框 + 导入按钮（为绕开 Qt Widgets 依赖而做的拖放方案），
                        // 现整块删除，只保留下方三个可直接编辑的输入框。
                        // D-34：地址/模型/密钥都可直接编辑，改完自动保存并立即生效，
                        // 重启后继续沿用（不需要再点"保存"才生效）。
                        PetField {
                            id: llmBaseUrlField
                            objectName: "llmBaseUrlField"
                            Layout.fillWidth: true
                            placeholderText: "接口地址，例如 https://ark.cn-beijing.volces.com/api/v3"
                            text: conversation ? conversation.apiBaseUrl : ""
                            onEditingFinished: if (conversation) conversation.saveApiConfig(
                                                    text, llmModelField.text, llmApiKeyField.text)
                        }
                        PetField {
                            id: llmModelField
                            objectName: "llmModelField"
                            Layout.fillWidth: true
                            placeholderText: "模型名称，例如 glm-5-3-flash-260828"
                            text: conversation ? conversation.apiModel : ""
                            onEditingFinished: if (conversation) conversation.saveApiConfig(
                                                    llmBaseUrlField.text, text, llmApiKeyField.text)
                        }
                        PetField {
                            id: llmApiKeyField
                            objectName: "llmApiKeyField"
                            Layout.fillWidth: true
                            echoMode: TextInput.Password
                            // 密钥不显示明文，也不回填：留空 = 保持已保存的密钥不变
                            placeholderText: conversation && conversation.apiKeySet
                                           ? "密钥已保存（留空则保持不变）" : "接口密钥"
                            onEditingFinished: if (conversation && text.length > 0) {
                                conversation.saveApiConfig(llmBaseUrlField.text, llmModelField.text, text)
                                text = ""
                            }
                        }
                        PetPrimaryButton {
                            objectName: "llmSaveButton"
                            text: "立即保存"
                            Layout.fillWidth: true
                            enabled: conversation !== null
                            onClicked: if (conversation) {
                                conversation.saveApiConfig(llmBaseUrlField.text, llmModelField.text, llmApiKeyField.text)
                                llmApiKeyField.text = ""
                            }
                        }
                        // T-257：原 38 字两行。三种情况合并成一句短话 + 图标说明。
                        // 保留常驻是因为它是**负向状态**（"还差东西，现在不生效"）——
                        // 用户填了半天不生效时，必须立刻看到原因，不能要求他去 hover 找。
                        RowLayout {
                            Layout.fillWidth: true
                            visible: conversation !== null && !conversation.customReady
                            spacing: 5
                            Text {
                                objectName: "llmCustomReadyHint"
                                Layout.fillWidth: true
                                text: "还缺少配置，暂未生效"
                                color: theme.hintWarnText
                                font.pixelSize: theme.fontHint
                                wrapMode: TextEdit.WordWrap
                            }
                            PetHintIcon {
                                objectName: "hintCustomReady"
                                host: settingsPanel
                                hint: "地址、模型、密钥三项都填好才会生效。\n"
                                      + "改完自动保存，不用点「立即保存」；密钥留空表示保持已保存的那一份不变。"
                            }
                        }
                        PetSecondaryButton {
                            objectName: "llmUseDefaultButton"
                            text: "恢复内置免费通道"
                            Layout.fillWidth: true
                            onClicked: if (conversation) {
                                conversation.setCustomEnabled(false)
                                conversation.clearApiKey()
                                conversation.saveApiConfig("", "", "")
                            }
                        }
                    }
                }
            }

            // ================= 卡片 4：飞书接入（REQ-232 / D-33）=================
            // 用户诉求："能在灵宠上连上飞书，然后自己去问数据"。
            // 这里只做连接与状态展示，不提供任何工时口径——口径由用户在对话里交代。
            Rectangle {
                Layout.fillWidth: true
                color: theme.cardBg
                radius: theme.radiusLarge
                border.width: 1
                border.color: theme.cardBorder
                implicitHeight: fsCol.implicitHeight + theme.cardPadding * 2

                ColumnLayout {
                    id: fsCol
                    anchors.fill: parent
                    anchors.margins: theme.cardPadding
                    spacing: theme.spaceSm

                    RowLayout {
                        Layout.fillWidth: true
                        spacing: 5
                        Text {
                            Layout.fillWidth: true
                            text: "飞书接入"
                            font.pixelSize: theme.fontSection
                            font.bold: true
                            color: theme.textPrimary
                        }
                        PetHintIcon {
                            objectName: "hintFeishu"
                            host: settingsPanel
                            // 这段话原来是一行常驻正文（"当前方式：xxx"），但它解释的是
                            // "这个连接是干什么用的"，属于说明类，不是状态。
                            hint: feishu !== null
                                  ? ("接入方式：" + feishu.backendName + "\n"
                                     + "连上之后可以在对话里直接问考勤、审批这类数据。\n"
                                     + "凭证存进 Windows 凭据管理器，不进代码、不进配置文件。")
                                  : "飞书连接组件未加载，该功能不可用。"
                        }
                    }

                    // 状态灯 + 状态文字
                    RowLayout {
                        Layout.fillWidth: true
                        spacing: theme.spaceSm
                        Rectangle {
                            width: 8; height: 8; radius: width / 2
                            color: feishu === null ? theme.textSecondary
                                   : (feishu.connected ? theme.accent
                                      : (feishu.connecting ? theme.hintWarnText
                                                           : theme.textSecondary))
                        }
                        Text {
                            objectName: "feishuStateText"
                            Layout.fillWidth: true
                            text: feishu !== null ? feishu.stateText : "不可用"
                            font.pixelSize: theme.fontBody
                            color: theme.textPrimary
                        }
                    }

                    // T-243：上次成功连接的时间。用户要的是"我上次连成功过没有"，
                    // 这与"此刻通不通"是两件事——只有此刻的状态，用户没法判断
                    // 是从来没配好还是临时断网。
                    Text {
                        objectName: "feishuLastOk"
                        Layout.fillWidth: true
                        visible: feishu !== null && feishu.lastConnectedAt.length > 0
                        text: feishu !== null && feishu.lastConnectedAt.length > 0
                              ? ("上次连接成功：" + feishu.lastConnectedAt.replace("T", " ").substring(0, 16))
                              : ""
                        font.pixelSize: theme.fontHint
                        color: theme.textSecondary
                        wrapMode: Text.WordWrap
                    }

                    // 应用凭证（D-33）：灵宠自己发起 OAuth，用户填一次即可长期有效。
                    // 凭证存进 Windows 凭据管理器，不进代码、不进配置文件。
                    // 注意 PetField 就是 TextField，属性名是 placeholderText（没有 label/placeholder）
                    //
                    // T-257：原来这行 26 字常驻，把"去哪拿凭证"这条**一次性说明**
                    // 摊在每次打开设置页时。改成"标签 + ⓘ"：标签留 4 个字指明填什么，
                    // 路径解释进 hover。用户第一次找路径时会自然去 hover 那个图标。
                    RowLayout {
                        Layout.fillWidth: true
                        spacing: 5
                        Text {
                            Layout.fillWidth: true
                            text: "应用凭证"
                            font.pixelSize: theme.fontHint
                            color: theme.textSecondary
                            wrapMode: Text.WordWrap
                        }
                        PetHintIcon {
                            objectName: "hintFeishuCred"
                            host: settingsPanel
                            hint: "在飞书开放平台 → 你的企业自建应用 → 「凭证与基础信息」里可以拿到。\n"
                                  + "填一次即可长期有效，凭证存进本机 Windows 凭据管理器。"
                        }
                    }
                    PetField {
                        id: feishuAppIdField
                        objectName: "feishuAppIdField"
                        Layout.fillWidth: true
                        placeholderText: "App ID（cli_ 开头）"
                        text: feishu !== null ? feishu.appId : ""
                    }
                    PetField {
                        id: feishuAppSecretField
                        objectName: "feishuAppSecretField"
                        Layout.fillWidth: true
                        echoMode: TextInput.Password
                        placeholderText: "App Secret（只会存进本机凭据管理器）"
                    }
                    // 这一步必须让用户看见：飞书要求回调地址事先登记，否则授权页直接报
                    // 20029 redirect_uri 请求不合法。地址端口固定，所以可以提前展示。
                    //
                    // T-257：**地址本身必须常驻**——它是用户要复制走的东西，
                    // 藏在 hover 里等于让人看不见就要复制，反而更难。所以改成：
                    // 结论一句（"授权前先登记"）+ 地址单独一行（可选中复制）+ 路径进 hover。
                    // 判断依据：**要复制的文本永远不进 hover**。
                    Rectangle {
                        Layout.fillWidth: true
                        visible: feishu !== null
                        implicitHeight: redirectCol.implicitHeight + 12
                        radius: theme.radiusSmall
                        color: theme.hintWarnBg
                        border.width: 1
                        border.color: theme.hintWarnBorder

                        ColumnLayout {
                            id: redirectCol
                            anchors.fill: parent
                            anchors.margins: 6
                            spacing: 3
                            RowLayout {
                                Layout.fillWidth: true
                                spacing: 5
                                Text {
                                    objectName: "feishuRedirectHint"
                                    Layout.fillWidth: true
                                    text: "授权前需登记重定向 URL"
                                    font.pixelSize: theme.fontHint
                                    color: theme.hintWarnText
                                    wrapMode: Text.WordWrap
                                }
                                PetHintIcon {
                                    objectName: "hintFeishuRedirect"
                                    host: settingsPanel
                                    hint: "在飞书开放平台 → 你的应用 → 安全设置 → 重定向 URL 里添加下面那条地址。\n"
                                          + "不登记的话，点「连接飞书」后授权页会直接报 20029（redirect_uri 请求不合法）。"
                                }
                            }
                            // 地址单独一行：可选中复制。
                            // 用 TextEdit 而不是 Text —— Text 的 selectByMouse 在 Qt 5.15 的
                            // Text 上不生效（那是 TextEdit/TextInput 的属性）。
                            //
                            // ⚠ T-257 踩坑：TextEdit 是**基础类型**（QtQuick），没有 `background` /
                            // `padding` 属性——那是 QtQuick.Controls 的 TextArea 才有的。
                            // 写成 `background: null` 会让整个 SettingsPanel **加载失败**，
                            // 而构建完全成功、退出码 0，只有日志里有一行 load failed。
                            // 症状是"打开设置没反应"（窗口根本没被创建），极易误判成 IPC 问题。
                            TextEdit {
                                Layout.fillWidth: true
                                readOnly: true
                                selectByMouse: true
                                text: feishu !== null ? feishu.redirectUriHint : ""
                                font.pixelSize: theme.fontHint
                                color: theme.inkPrimary
                                wrapMode: TextEdit.WrapAnywhere
                                selectByKeyboard: true
                                // 基础 TextEdit 没有默认边框/背景，不需要清；
                                // 聚焦时的虚线框由下面的 activeFocusOnPress 关掉。
                                activeFocusOnPress: false
                            }
                        }
                    }

                    PetSecondaryButton {
                        objectName: "feishuSaveAppButton"
                        Layout.fillWidth: true
                        text: "保存凭证"
                        enabled: feishu !== null && feishuAppIdField.text.length > 0
                                 && feishuAppSecretField.text.length > 0
                        onClicked: if (feishu !== null) {
                            feishu.saveAppCredentials(feishuAppIdField.text, feishuAppSecretField.text)
                            feishuAppSecretField.text = ""
                        }
                    }
                    // T-257：19 字 → 10 字。后半句"保存后才能发起授权"是因果解释，
                    // 用户看一眼"还没保存凭证"就知道该做什么了。
                    Text {
                        objectName: "feishuAppReadyText"
                        Layout.fillWidth: true
                        visible: feishu !== null && !feishu.appCredentialsReady
                        text: "还没保存凭证"
                        font.pixelSize: theme.fontHint
                        color: theme.hintWarnText
                        wrapMode: Text.WordWrap
                    }

                    RowLayout {
                        Layout.fillWidth: true
                        spacing: theme.spaceMd
                        PetPrimaryButton {
                            objectName: "feishuConnectButton"
                            // 未授权 → 发起授权（开浏览器）；已授权 → 重新探测连接
                            text: feishu !== null && feishu.connected ? "重新检查连接"
                                  : (feishu !== null && feishu.appCredentialsReady ? "连接飞书（去授权）"
                                                                                 : "连接飞书")
                            Layout.fillWidth: true
                            enabled: feishu !== null && !feishu.connecting && !feishu.authorizing
                                     && feishu.appCredentialsReady
                            onClicked: if (feishu !== null) {
                                if (feishu.connected) feishu.connectFeishu()
                                else feishu.startAuthorization()
                            }
                        }
                        PetSecondaryButton {
                            objectName: "feishuDisconnectButton"
                            text: "断开"
                            Layout.fillWidth: true
                            enabled: feishu !== null && (feishu.connected || feishu.connecting)
                            onClicked: if (feishu !== null) feishu.disconnectFeishu()
                        }
                    }

                    // 失败原因：必须可见。飞书这边最常见的失败就是"缺权限"，
                    // 直接把原因和授权指引摆在界面上，用户才能自己解决。
                    Text {
                        objectName: "feishuErrorText"
                        Layout.fillWidth: true
                        visible: text.length > 0
                        text: feishu !== null ? feishu.lastError : ""
                        font.pixelSize: theme.fontHint
                        color: theme.hintWarnText
                        wrapMode: Text.WordWrap
                    }

                    // 能力清单：告诉用户"连上之后能查什么、哪项还差授权"
                    Text {
                        Layout.fillWidth: true
                        Layout.topMargin: 4
                        text: "可查询的内容"
                        font.pixelSize: theme.fontHint
                        font.bold: true
                        color: theme.textSecondary
                    }
                    Repeater {
                        objectName: "feishuCapabilityRepeater"
                        model: feishu !== null ? feishu.capabilityList : []
                        delegate: Text {
                            Layout.fillWidth: true
                            text: "· " + modelData.name + "——" + modelData.description
                            font.pixelSize: theme.fontHint
                            color: theme.textSecondary
                            wrapMode: Text.WordWrap
                        }
                    }

                    // T-257：删掉这行 27 字用法说明，合并进飞书卡片的 ⓘ（hintFeishu）。
                    // 保留一个占位注释说明"它去哪了"，避免下一个 AI 以为漏了功能。
                }
            }

            Item { Layout.fillWidth: true; Layout.preferredHeight: 4 }
                }
            }

            // ---- 无边框窗口的缩放热区（T-218 / T-250 重算锚点）----
            // T-250：从"贴窗口边缘"改为"贴外壳边缘"。外壳比窗口内缩 5px，
            // 若仍贴窗口边缘，用户抓到的是透明区，手感像抓空。
            // 注意：这四条必须放在 shellBody 内部且 z 最高，否则会被 ScrollView 盖住。
            MouseArea {
                objectName: "settingsResizeLeft"
                anchors.left: parent.left
                anchors.top: parent.top
                anchors.bottom: parent.bottom
                width: 4
                z: 100
                cursorShape: Qt.SizeHorCursor
                onPressed: settingsPanel.startSystemResize(Qt.LeftEdge)
            }
            MouseArea {
                objectName: "settingsResizeRight"
                anchors.right: parent.right
                anchors.top: parent.top
                anchors.bottom: parent.bottom
                width: 4
                z: 100
                cursorShape: Qt.SizeHorCursor
                onPressed: settingsPanel.startSystemResize(Qt.RightEdge)
            }
            MouseArea {
                objectName: "settingsResizeTop"
                anchors.top: parent.top
                anchors.left: parent.left
                anchors.right: parent.right
                height: 4
                z: 100
                cursorShape: Qt.SizeVerCursor
                onPressed: settingsPanel.startSystemResize(Qt.TopEdge)
            }
            MouseArea {
                objectName: "settingsResizeBottom"
                anchors.bottom: parent.bottom
                anchors.left: parent.left
                anchors.right: parent.right
                height: 4
                z: 100
                cursorShape: Qt.SizeVerCursor
                onPressed: settingsPanel.startSystemResize(Qt.BottomEdge)
            }

            // ============ hover 提示气泡（T-257）============
            //
            // 定位策略：**贴图标左侧或右侧，永不超出外壳**。
            // 设置页卡片宽度只有 ~300px，气泡最大 220px，所以：
            //   · 图标在外壳右半边 → 气泡挂左边（向左展开）
            //   · 图标在外壳左半边 → 气泡挂右边
            // 这样不需要"气泡跑到窗口外再翻边"的复杂逻辑，也不会被 shellBody 的
            // clip 裁掉（这是不用 ToolTip 的另一个理由：它在 Overlay 层，clip 管不着，
            // 反而可能盖住窗口圆角外的透明区）。
            //
            // z 必须高于滚动区与缩放热区（100），否则气泡会被压在下面看不见。
            Rectangle {
                id: hintBubble
                objectName: "settingsHintBubble"
                visible: settingsPanel.hintText.length > 0
                z: 200

                readonly property Item anchorItem: settingsPanel.hintAnchorItem
                readonly property bool anchorReady: anchorItem !== null && anchorItem !== undefined
                // 图标中心相对 shellBody 的 x。mapToItem 的三个参数缺一不可，
                // 少传就是 ReferenceError（且只在运行时暴露）。
                readonly property real anchorX: anchorReady
                        ? anchorItem.mapToItem(shellBody, anchorItem.width / 2, 0).x
                        : 0
                readonly property real anchorY: anchorReady
                        ? anchorItem.mapToItem(shellBody, 0, anchorItem.height).y
                        : 0
                // 图标在右半边 → 气泡向左展开；否则向右
                readonly property bool toLeft: anchorReady
                        && anchorX > shellBody.width / 2

                width: Math.min(bubbleText.implicitWidth + 16, 220)
                height: bubbleText.implicitHeight + 14
                radius: theme.radiusControlSpec
                color: theme.surfaceCard
                border.width: theme.borderWidthCard
                border.color: theme.borderControl
                // 硬投影（QtGraphicalEffects 未部署，只能硬色块，见规范铁律 2）
                // 单独画会多一层，这里用"描边 + 底色"已足够区分，故不加投影。

                x: {
                    if (!anchorReady) return 0
                    var target = toLeft ? anchorX - width - 8 : anchorX + 8
                    // 夹在壳内，留 6px 边距（外壳有 1px 描边 + clip）
                    if (target < 6) target = 6
                    if (target + width > shellBody.width - 6) target = shellBody.width - width - 6
                    return target
                }
                y: {
                    if (!anchorReady) return 0
                    var target = anchorY + 4
                    // 图标靠近底部时气泡往上翻，避免被窗口底裁掉
                    if (target + height > shellBody.height - 6)
                        target = shellBody.height - height - 6
                    if (target < 6) target = 6
                    return target
                }

                Text {
                    id: bubbleText
                    anchors.fill: parent
                    anchors.margins: 8
                    text: settingsPanel.hintText
                    color: theme.inkPrimary
                    font.pixelSize: theme.fontCaptionSpec
                    lineHeight: theme.lineHeightBody
                    wrapMode: TextEdit.WordWrap
                }
            }
        }
    }
}
