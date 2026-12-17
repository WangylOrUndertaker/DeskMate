import QtQuick 2.15
import QtQuick.Layouts 1.15
import QtQuick.Controls 2.15
// 目录导入：同 ChatPage.qml 的说明。
import ".."

// 设置页（T-286 外壳版）
//
// 当前只搬入用户明确要求的两项：
//   ① 自定义模型（接口地址 / 模型 / 密钥 / 连接自检）
//   ② 基础项（开机自启）
// 皮肤、宠物尺寸等「宠物形态专属」设置随宠物一起删除（T-288），
// 不再出现在这里——留着它们等于给已经不存在的宠物留配置项。
Item {
    id: page

    ThemeTokens { id: theme }

    // D-90：改用统一 ScrollArea（Flickable+Column）。此前是 ScrollView +
    // 手写 contentHeight 漂移补偿；现在"内容增高保持视口"由 ScrollArea 统一处理，
    // 滚动条/边界/行为与其余三页一致（R9 门禁强制）。
    ScrollArea {
        objectName: "settingsScroll"
        anchors.fill: parent
        anchors.leftMargin: 24
        anchors.rightMargin: 24
        anchors.topMargin: 20
        anchors.bottomMargin: 20
        spacing: 16

        ColumnLayout {
            id: settingsCol
            width: parent.width
            spacing: 16

            // ---- 飞书连接卡片（T-923 恢复）----
            //
            // ⚠ 这块**必须**出现在设置页，不要再搬走。
            //
            // 历史：T-277 把它从设置页整体搬进了「功能手册」页（当时的意图是
            // 「飞书接入放在第二个功能手册里面」）。但 T-286 把外壳换成主窗+
            // 四页之后，功能手册那个**独立窗口已经没有实例化点**（T-919），
            // 于是这张卡片跟着一起变成了孤儿——界面上没有任何路径能打开它。
            // 后果不是"少个配置项"，而是：填不了 App ID/Secret → 飞书能力
            // 一条都用不了，而交付清单里它是"已交付"（T-918 记录了这件事）。
            //
            // 用户 2026-12-15 的原话：「目前连接飞书这个功能没有了，不知道在哪去配置」。
            //
            // 为什么放设置页而不是功能页：
            //   它是**凭证配置**，不是功能本身。用户找"在哪填 App ID"时，
            //   第一反应是设置页；功能页的语义是"我有哪些能力"。
            //   这也与 AI 模型配置（同样在设置页）一致——两类"要先配才能用"的东西
            //   待在一起，用户只需要记住一个地方。
            //
            // 组件本身原样复用 FeishuSetupCard.qml（objectName 全部保留，
            // E2E 与截图脚本引用的名字不变）。它的 host 属性是可选的
            //（只用于 HintIcon 弹气泡），不传也能正常工作。
            Loader {
                id: feishuCardLoader
                Layout.fillWidth: true
                // 高度由卡片自身的 implicitHeight 决定。Loader 默认不传递
                // implicitHeight，必须显式接上，否则会被压扁成 0。
                Layout.preferredHeight: item ? item.implicitHeight : 0
                source: "qrc:/qml/FeishuSetupCard.qml"
                // 飞书未注入时不加载，避免卡片里读 feishu.xxx 报 undefined
                active: typeof feishu !== "undefined" && feishu !== null
            }

            // ---- 模型卡片 ----
            // D-90：内部用普通 Column（非 ColumnLayout）。ColumnLayout 锚定 parent
            // 左右后宽度依赖 Rectangle，而 Rectangle 高度又读其 implicitHeight → 绑定环。
            // Column 的 implicitHeight 纯由子项累加、不反向依赖 parent，环从根上断开。
            Rectangle {
                Layout.fillWidth: true
                implicitHeight: modelCol.implicitHeight + 32
                radius: theme.radiusLarge
                color: theme.cardBg
                border.width: 1
                border.color: theme.cardBorder

                Column {
                    id: modelCol
                    x: 16
                    y: 16
                    width: parent.width - 32
                    spacing: 12

                    Text {
                        text: qsTr("AI 模型")
                        font.pixelSize: theme.fontSection
                        font.bold: true
                        color: theme.textPrimary
                    }
                    Text {
                        width: parent.width
                        text: qsTr("不填也能用：默认通道免费且无需配置。想换成自己的模型时，打开下面的开关并填入地址、模型名与密钥。")
                        font.pixelSize: theme.fontHint
                        color: theme.textSecondary
                        wrapMode: Text.Wrap
                        lineHeight: 1.5
                    }

                    // 自定义接口开关
                    RowLayout {
                        width: parent.width
                        spacing: 10

                        Text {
                            Layout.fillWidth: true
                            text: qsTr("使用自定义接口")
                            font.pixelSize: theme.fontOption
                            color: theme.textPrimary
                        }

                        Rectangle {
                            width: 40
                            height: 22
                            radius: height / 2
                            color: conversation && conversation.customEnabled ? theme.accent : theme.fieldBorder

                            Rectangle {
                                width: 18
                                height: 18
                                radius: height / 2
                                y: 2
                                x: conversation && conversation.customEnabled ? parent.width - width - 2 : 2
                                color: theme.cardBg
                                Behavior on x { NumberAnimation { duration: 120 } }
                            }

                            MouseArea {
                                anchors.fill: parent
                                cursorShape: Qt.PointingHandCursor
                                onClicked: if (conversation)
                                    conversation.setCustomEnabled(!conversation.customEnabled)
                            }
                        }
                    }

                    // 三个字段：未开启自定义时置灰且不可编辑。
                    Column {
                        width: parent.width
                        spacing: 8
                        enabled: conversation !== null && conversation.customEnabled
                        opacity: enabled ? 1.0 : 0.45

                        Rectangle {
                            width: parent.width
                            height: 40
                            radius: theme.radiusSmall
                            color: theme.fieldBg
                            border.width: 1
                            border.color: urlField.activeFocus ? theme.fieldBorderFocus : theme.fieldBorder

                            TextInput {
                                id: urlField
                                objectName: "setBaseUrl"
                                anchors.fill: parent
                                anchors.leftMargin: 11
                                anchors.rightMargin: 11
                                anchors.topMargin: 6
                                anchors.bottomMargin: 6
                                verticalAlignment: TextInput.AlignVCenter
                                font.pixelSize: theme.fontOption
                                color: theme.fieldText
                                clip: true
                                text: conversation ? conversation.apiBaseUrl : ""
                                onEditingFinished: if (conversation)
                                    conversation.saveApiConfig(text, modelField.text, keyField.text)
                            }
                            Text {
                                anchors.left: parent.left
                                anchors.leftMargin: 11
                                anchors.verticalCenter: parent.verticalCenter
                                visible: urlField.text === ""
                                text: qsTr("接口地址，如 https://ark.cn-beijing.volces.com/api/v3")
                                font.pixelSize: theme.fontOption
                                color: theme.fieldPlaceholder
                            }
                        }

                        Rectangle {
                            width: parent.width
                            height: 40
                            radius: theme.radiusSmall
                            color: theme.fieldBg
                            border.width: 1
                            border.color: modelField.activeFocus ? theme.fieldBorderFocus : theme.fieldBorder

                            TextInput {
                                id: modelField
                                objectName: "setModel"
                                anchors.fill: parent
                                anchors.leftMargin: 11
                                anchors.rightMargin: 11
                                anchors.topMargin: 6
                                anchors.bottomMargin: 6
                                verticalAlignment: TextInput.AlignVCenter
                                font.pixelSize: theme.fontOption
                                color: theme.fieldText
                                clip: true
                                text: conversation ? conversation.apiModel : ""
                                onEditingFinished: if (conversation)
                                    conversation.saveApiConfig(urlField.text, text, keyField.text)
                            }
                            Text {
                                anchors.left: parent.left
                                anchors.leftMargin: 11
                                anchors.verticalCenter: parent.verticalCenter
                                visible: modelField.text === ""
                                text: qsTr("模型名称，如 glm-5-3-flash")
                                font.pixelSize: theme.fontOption
                                color: theme.fieldPlaceholder
                            }
                        }

                        Rectangle {
                            width: parent.width
                            height: 40
                            radius: theme.radiusSmall
                            color: theme.fieldBg
                            border.width: 1
                            border.color: keyField.activeFocus ? theme.fieldBorderFocus : theme.fieldBorder

                            TextInput {
                                id: keyField
                                objectName: "setApiKey"
                                anchors.fill: parent
                                anchors.leftMargin: 11
                                anchors.rightMargin: 11
                                anchors.topMargin: 6
                                anchors.bottomMargin: 6
                                verticalAlignment: TextInput.AlignVCenter
                                echoMode: TextInput.Password
                                font.pixelSize: theme.fontOption
                                color: theme.fieldText
                                clip: true
                                onEditingFinished: if (conversation && text.length > 0) {
                                    conversation.saveApiConfig(urlField.text, modelField.text, text)
                                    text = ""
                                }
                            }
                            Text {
                                anchors.left: parent.left
                                anchors.leftMargin: 11
                                anchors.verticalCenter: parent.verticalCenter
                                visible: keyField.text === ""
                                text: conversation && conversation.apiKeySet
                                      ? qsTr("密钥已保存（留空则不变）") : qsTr("接口密钥")
                                font.pixelSize: theme.fontOption
                                color: theme.fieldPlaceholder
                            }
                        }
                    }

                    // 连接自检 + 结果
                    RowLayout {
                        width: parent.width
                        spacing: 10

                        Rectangle {
                            width: 84
                            height: 32
                            radius: theme.radiusSmall
                            color: testHover.hovered ? theme.accentHover : theme.accent
                            opacity: conversation && !conversation.connChecking ? 1.0 : 0.5

                            HoverHandler { id: testHover; cursorShape: Qt.PointingHandCursor }

                            Text {
                                anchors.centerIn: parent
                                text: conversation && conversation.connChecking
                                      ? qsTr("检测中…") : qsTr("测试连接")
                                font.pixelSize: theme.fontHint
                                color: theme.textOnAccent
                            }

                            MouseArea {
                                anchors.fill: parent
                                cursorShape: Qt.PointingHandCursor
                                onClicked: if (conversation && !conversation.connChecking)
                                    conversation.checkModelConnection()
                            }
                        }

                        Text {
                            Layout.fillWidth: true
                            text: conversation ? conversation.connCheckText : ""
                            font.pixelSize: theme.fontHint
                            color: theme.textSecondary
                            wrapMode: Text.Wrap
                        }
                    }
                }
            }

            // ---- 基础项（T-926 补回）----
            // ⚠ 为什么必须在这里：本文件开头注释原本就写着「② 基础项（开机自启）」，
            //   但实现只搬进了 AI 模型一项。而 README 第 19 行与 DELIVERY D2 都把
            //   「任务通知 / 开机自启」记为**可用功能**（D2 的验证方法甚至指向
            //   旧 SettingsPanel.qml 已删 T-935）——文档说有、界面没有，
            //   用户找不到开关，是比"少了功能"更难自查的缺陷。
            //   这一条由外部 AI 读 AI_WORK_GUIDE 时发现（补充清单第 3 条），
            //   属于"文档宣称与实际不符"，不是新需求。
            Rectangle {
                Layout.fillWidth: true
                // D-90：同模型卡片，内部用普通 Column 断绑定环。
                implicitHeight: baseCol.implicitHeight + 40
                radius: theme.radiusCardSpec
                color: theme.cardBg

                Column {
                    id: baseCol
                    x: 20
                    y: 20
                    width: parent.width - 40
                    spacing: 14

                    Text {
                        width: parent.width
                        text: qsTr("基础项")
                        font.pixelSize: theme.fontSection
                        color: theme.textPrimary
                    }

                    // 任务通知：到点提醒时是否弹系统通知
                    RowLayout {
                        width: parent.width
                        spacing: 10

                        ColumnLayout {
                            Layout.fillWidth: true
                            spacing: 2
                            Text {
                                text: qsTr("任务通知")
                                font.pixelSize: theme.fontOption
                                color: theme.textPrimary
                            }
                            Text {
                                Layout.fillWidth: true
                                text: qsTr("待办到点时弹出系统通知；关闭后只在应用内提醒")
                                font.pixelSize: theme.fontHint
                                color: theme.textSecondary
                                wrapMode: Text.Wrap
                            }
                        }

                        ToggleSwitch {
                            objectName: "setTaskNotification"
                            leftPadding: 0
                            rightPadding: 0
                            text: ""
                            checked: petSettings ? petSettings.taskNotification : true
                            onToggled: if (petSettings) petSettings.setTaskNotification(checked)
                        }
                    }

                    // 开机自启
                    RowLayout {
                        width: parent.width
                        spacing: 10

                        ColumnLayout {
                            Layout.fillWidth: true
                            spacing: 2
                            Text {
                                text: qsTr("开机自启")
                                font.pixelSize: theme.fontOption
                                color: theme.textPrimary
                            }
                            Text {
                                Layout.fillWidth: true
                                text: qsTr("登录 Windows 后自动启动 DeskMate")
                                font.pixelSize: theme.fontHint
                                color: theme.textSecondary
                                wrapMode: Text.Wrap
                            }
                        }

                        ToggleSwitch {
                            objectName: "setAutoStart"
                            leftPadding: 0
                            rightPadding: 0
                            text: ""
                            checked: petSettings ? petSettings.autoStart : false
                            onToggled: if (petSettings) petSettings.setAutoStart(checked)
                        }
                    }
                }
            }
        }
    }
}