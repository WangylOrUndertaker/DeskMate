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

    // ---- 设置页外壳（T-250，与对话页同一套软贴纸语言）----
    // 结构：windowShell → 硬投影 + shellBody（圆角 + 1px 同色系描边 + clip）
    // 所有原有控件都挂到 shellBody 里，视觉边界从"窗口"变成"外壳"。
    readonly property int shellMargin: 5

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
                                radius: 26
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
                                    radius: 31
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
        }
    }
}
