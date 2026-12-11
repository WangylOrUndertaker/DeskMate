import QtQuick 2.15
import QtQuick.Controls 2.15
import QtQuick.Layouts 1.15

// 设置面板（T-216 视觉重做）。
// 设计取向：Windows 11 / macOS 系统设置——浅灰窗口底 + 白色分组卡片 + 三级排版 +
// 统一控件（PetSwitch / PetField / PetPrimaryButton / PetSecondaryButton）。
// 只换外观，不改任何行为：
//   · 所有 objectName 原样保留（selftest E11/E15/E16 靠它合成点击/定位）
//   · 所有 setter 调用、enabled 置灰、onEditingFinished、customDirty、拖放逻辑不变
//   · QML 不保存业务状态，只展示与转发 petSettings / conversation。
ApplicationWindow {
    id: settingsPanel
    objectName: "settingsPanel"

    // petSettings / petEngine / conversation 来自 C++ context property（全局注入）

    width: 360
    height: 640
    minimumWidth: 340
    minimumHeight: 480
    title: "灵宠设置"
    color: theme.windowBg
    // T-218：去掉系统标题栏（原生标题条与自绘卡片 UI 风格割裂，用户两轮反馈）。
    // 标题改由页面内的"灵宠设置"页头承担，并提供拖动区与关闭按钮。
    flags: Qt.Window | Qt.FramelessWindowHint | Qt.WindowStaysOnTopHint

    ThemeTokens { id: theme }

    // ---- 无边框窗口的窗口级交互（T-218）----
    // 去掉标题栏后必须自己补"能拖、能缩"，否则用户只能靠关闭按钮重新打开。
    //   · 拖动：页头区域按下 → startSystemMove()
    //   · 缩放：四边各 4px 细条 → startSystemResize(edges)
    // 为什么不用"一个全屏 MouseArea 判断是否命中边缘"：全屏 MouseArea 会盖住内部控件，
    // 把 z 调低又收不到事件。四条细条最省事且完全不干扰内部交互。
    MouseArea {
        objectName: "settingsResizeLeft"
        anchors.left: parent.left
        anchors.top: parent.top
        anchors.bottom: parent.bottom
        width: 4
        cursorShape: Qt.SizeHorCursor
        onPressed: settingsPanel.startSystemResize(Qt.LeftEdge)
    }
    MouseArea {
        objectName: "settingsResizeRight"
        anchors.right: parent.right
        anchors.top: parent.top
        anchors.bottom: parent.bottom
        width: 4
        cursorShape: Qt.SizeHorCursor
        onPressed: settingsPanel.startSystemResize(Qt.RightEdge)
    }
    MouseArea {
        objectName: "settingsResizeTop"
        anchors.top: parent.top
        anchors.left: parent.left
        anchors.right: parent.right
        height: 4
        cursorShape: Qt.SizeVerCursor
        onPressed: settingsPanel.startSystemResize(Qt.TopEdge)
    }
    MouseArea {
        objectName: "settingsResizeBottom"
        anchors.bottom: parent.bottom
        anchors.left: parent.left
        anchors.right: parent.right
        height: 4
        cursorShape: Qt.SizeVerCursor
        onPressed: settingsPanel.startSystemResize(Qt.BottomEdge)
    }

    // ============ 固定底部操作栏（主操作恒在可视区，自动化点击必命中）============
    Rectangle {
        id: footer
        anchors.left: parent.left
        anchors.right: parent.right
        anchors.bottom: parent.bottom
        height: 60
        color: theme.windowBg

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
                                radius: 26
                                color: modelData === "orange" ? "#EF9648"
                                     : modelData === "grayblue" ? "#9AA7B5"
                                     : "#EFA8BC"
                                border.color: petSettings && petSettings.skin === modelData ? theme.accent : "transparent"
                                border.width: 3
                                scale: petSettings && petSettings.skin === modelData ? 1.07 : 1.0
                                Behavior on scale { NumberAnimation { duration: 130; easing.type: Easing.OutCubic } }

                                Rectangle {
                                    anchors.centerIn: parent
                                    width: parent.width + 10; height: parent.height + 10
                                    radius: 31
                                    color: "transparent"
                                    border.width: petSettings && petSettings.skin === modelData ? 2 : 0
                                    border.color: theme.accentSoft
                                    visible: petSettings && petSettings.skin === modelData
                                }
                                Text {
                                    anchors.centerIn: parent
                                    text: modelData === "orange" ? "橘" : modelData === "grayblue" ? "灰" : "粉"
                                    font.pixelSize: 15
                                    font.bold: true
                                    color: "#FFFFFF"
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

                    Text {
                        Layout.fillWidth: true
                        text: "尺寸"
                        font.pixelSize: theme.fontOption
                        color: theme.textSecondary
                    }
                    Row {
                        Layout.alignment: Qt.AlignHCenter
                        spacing: 10
                        Repeater {
                            objectName: "sizeRepeater"
                            model: ["small", "medium", "large"]
                            PetSecondaryButton {
                                text: modelData === "small" ? "小" : modelData === "medium" ? "中" : "大"
                                highlighted: petSettings && petSettings.petSize === modelData
                                implicitWidth: 86
                                onClicked: petSettings.setPetSize(modelData)
                            }
                        }
                    }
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

                    Text {
                        Layout.fillWidth: true
                        text: "行为"
                        font.pixelSize: theme.fontSection
                        font.bold: true
                        color: theme.textPrimary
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

                    Text {
                        Layout.fillWidth: true
                        text: "AI 对话接口"
                        font.pixelSize: theme.fontSection
                        font.bold: true
                        color: theme.textPrimary
                    }

                    // 当前生效通道
                    Rectangle {
                        Layout.fillWidth: true
                        visible: conversation !== null
                        implicitHeight: channelHint.implicitHeight + 14
                        radius: theme.radiusSmall
                        color: conversation && conversation.usingDefault ? theme.hintWarnBg : theme.hintOkBg
                        Text {
                            id: channelHint
                            objectName: "llmActiveChannelHint"
                            anchors.fill: parent
                            anchors.margins: 7
                            verticalAlignment: Text.AlignVCenter
                            wrapMode: TextEdit.WordWrap
                            text: conversation && conversation.usingDefault
                                  ? "当前使用内置免费通道（无需配置）。对话内容会发送到第三方公共服务，且不保证服务稳定性。"
                                  : "当前使用你导入的自定义接口。"
                            color: conversation && conversation.usingDefault ? theme.hintWarnText : theme.hintOkText
                            font.pixelSize: theme.fontHint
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
                    // 未开启提示
                    Rectangle {
                        Layout.fillWidth: true
                        visible: conversation !== null && !conversation.customEnabled
                        implicitHeight: lockedHint.implicitHeight + 14
                        radius: theme.radiusSmall
                        color: theme.hintWarnBg
                        Text {
                            id: lockedHint
                            objectName: "llmCustomLockedHint"
                            anchors.fill: parent
                            anchors.margins: 7
                            verticalAlignment: Text.AlignVCenter
                            wrapMode: TextEdit.WordWrap
                            text: "未开启：自定义接口当前不可用，只能使用内置免费通道。打开上方开关后，才能导入并使用自己的接口。"
                            color: theme.hintWarnText
                            font.pixelSize: theme.fontHint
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

                        Text {
                            objectName: "llmImportTitle"
                            Layout.fillWidth: true
                            text: "把配置文件拖到下面的虚线框里"
                            font.pixelSize: theme.fontHint
                            color: theme.textPrimary
                        }
                        // 不使用系统 FileDialog（QtQuick.Dialogs 依赖 Qt Widgets，会令安装包翻倍）：
                        // 改为拖放，或粘贴路径后点导入。
                        DropArea {
                            id: llmDropArea
                            objectName: "llmDropArea"
                            Layout.fillWidth: true
                            Layout.preferredHeight: 68
                            keys: ["text/uri-list"]
                            onDropped: if (drop.hasUrls && conversation)
                                llmImportStatus.lastOk = conversation.importCustomConfig(drop.urls[0].toString().replace(/^file:\/\/\//, ""))
                            Rectangle {
                                anchors.fill: parent
                                anchors.margins: 2
                                radius: theme.radiusSmall
                                color: theme.dropBg
                                border.color: llmDropArea.containsDrag ? theme.dropBorderActive : theme.dropBorder
                                border.width: llmDropArea.containsDrag ? 2 : 1
                            }
                            Text {
                                objectName: "llmDropHint"
                                anchors.centerIn: parent
                                width: parent.width - 24
                                horizontalAlignment: Text.AlignHCenter
                                wrapMode: TextEdit.WordWrap
                                font.pixelSize: theme.fontCaption
                                color: theme.dropText
                                text: llmDropArea.containsDrag ? "松手即可导入"
                                                               : "把「灵宠-自定义AI接口配置.json」拖到这里"
                            }
                        }
                        // 导入结果
                        Text {
                            id: llmImportStatus
                            objectName: "llmImportStatus"
                            Layout.fillWidth: true
                            font.pixelSize: theme.fontHint
                            color: conversation && conversation.customDirty ? theme.hintOkText : theme.hintErrorText
                            wrapMode: TextEdit.WordWrap
                            visible: text.length > 0
                            property bool importFailed: false
                            property bool lastOk: false
                            text: {
                                if (!conversation)
                                    return "";
                                if (importFailed)
                                    return "导入失败：" + conversation.importError;
                                if (conversation.customDirty)
                                    return "已读取配置。点下方「保存」后，自定义接口才会启用。";
                                return "";
                            }
                            Connections {
                                target: conversation
                                function onImportResult() { llmImportStatus.importFailed = !conversation.customDirty }
                            }
                        }
                        RowLayout {
                            Layout.fillWidth: true
                            spacing: theme.spaceSm
                            PetField {
                                id: llmPathField
                                objectName: "llmPathField"
                                Layout.fillWidth: true
                                placeholderText: "或粘贴配置文件路径"
                            }
                            PetSecondaryButton {
                                objectName: "llmImportButton"
                                text: "导入"
                                enabled: conversation !== null && llmPathField.text.length > 0
                                onClicked: if (conversation) conversation.importCustomConfig(llmPathField.text)
                            }
                        }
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
                        Text {
                            objectName: "llmCustomReadyHint"
                            Layout.fillWidth: true
                            visible: conversation !== null && !conversation.customReady
                            text: "还没有可用的自定义配置：地址、模型、密钥三项都填好才会生效（改完自动保存）。"
                            color: theme.hintWarnText
                            font.pixelSize: theme.fontHint
                            wrapMode: TextEdit.WordWrap
                        }
                        PetSecondaryButton {
                            objectName: "llmUseDefaultButton"
                            text: "恢复内置免费通道"
                            Layout.fillWidth: true
                            onClicked: if (conversation) {
                                conversation.setCustomEnabled(false)
                                conversation.clearApiKey()
                                conversation.saveApiConfig("", "", "")
                                llmImportStatus.importFailed = false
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

                    Text {
                        Layout.fillWidth: true
                        text: "飞书接入"
                        font.pixelSize: theme.fontSection
                        font.bold: true
                        color: theme.textPrimary
                    }
                    Text {
                        Layout.fillWidth: true
                        text: feishu !== null ? ("当前方式：" + feishu.backendName)
                                              : "飞书连接不可用"
                        font.pixelSize: theme.fontHint
                        color: theme.textSecondary
                        wrapMode: Text.WordWrap
                    }

                    // 状态灯 + 状态文字
                    RowLayout {
                        Layout.fillWidth: true
                        spacing: theme.spaceSm
                        Rectangle {
                            width: 8; height: 8; radius: 4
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

                    // 应用凭证（D-33）：灵宠自己发起 OAuth，用户填一次即可长期有效。
                    // 凭证存进 Windows 凭据管理器，不进代码、不进配置文件。
                    // 注意 PetField 就是 TextField，属性名是 placeholderText（没有 label/placeholder）
                    Text {
                        Layout.fillWidth: true
                        text: "飞书应用凭证（在企业自建应用的「凭证与基础信息」里）"
                        font.pixelSize: theme.fontHint
                        color: theme.textSecondary
                        wrapMode: Text.WordWrap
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
                    Text {
                        objectName: "feishuRedirectHint"
                        Layout.fillWidth: true
                        visible: feishu !== null
                        text: feishu !== null
                              ? ("授权前请先在飞书开放平台 → 你的应用 → 安全设置 → 重定向 URL 里，\n"
                                 + "添加这一条：" + feishu.redirectUriHint)
                              : ""
                        font.pixelSize: theme.fontHint
                        color: theme.hintWarnText
                        wrapMode: Text.WordWrap
                        textFormat: Text.PlainText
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
                    Text {
                        objectName: "feishuAppReadyText"
                        Layout.fillWidth: true
                        visible: feishu !== null && !feishu.appCredentialsReady
                        text: "还没保存凭证：保存后才能发起飞书授权。"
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

                    Text {
                        Layout.fillWidth: true
                        Layout.topMargin: 2
                        text: "连上之后，在对话里直接问就行，例如「查我这周的打卡」。"
                        font.pixelSize: theme.fontHint
                        color: theme.textSecondary
                        wrapMode: Text.WordWrap
                    }
                }
            }

            Item { Layout.fillWidth: true; Layout.preferredHeight: 4 }
        }
    }
}
