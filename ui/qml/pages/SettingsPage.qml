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

    ScrollView {
        anchors.fill: parent
        anchors.leftMargin: 24
        anchors.rightMargin: 24
        anchors.topMargin: 20
        anchors.bottomMargin: 20
        clip: true

        // ⚠ 这一行不能删。
        // ScrollView 的 contentItem 是 Flickable，它的宽度默认绑定到
        // **内容的 implicitWidth**；而里面 ColumnLayout 又写 width: parent.width
        // → 互相依赖成环，QML 静默放弃绑定，整张卡片被压成最小宽度。
        // 实测症状：卡片只有 ~60px 宽，输入框里的地址/模型名全被截断
        // （截图里显示成 "atiible-mode/v1"、"eek-v4.1-flash"），
        // 而 11 项断言依然全绿——它们不检查像素。
        //
        // 正解：把 contentWidth 钉到可视宽度，环就断了。
        // 与 T-280「QML 循环绑定 → 160×160 透明方块」是同一类坑。
        contentWidth: availableWidth

        ColumnLayout {
            width: parent.width
            spacing: 16

            Text {
                text: qsTr("设置")
                font.pixelSize: theme.fontPageTitle
                font.bold: true
                color: theme.textPrimary
            }

            // ---- 模型卡片 ----
            Rectangle {
                Layout.fillWidth: true
                Layout.preferredHeight: modelCol.implicitHeight + 32
                radius: theme.radiusLarge
                color: theme.cardBg
                border.width: 1
                border.color: theme.cardBorder

                ColumnLayout {
                    id: modelCol
                    anchors.fill: parent
                    anchors.margins: 16
                    spacing: 12

                    Text {
                        text: qsTr("AI 模型")
                        font.pixelSize: theme.fontSection
                        font.bold: true
                        color: theme.textPrimary
                    }
                    Text {
                        Layout.fillWidth: true
                        text: qsTr("不填也能用：默认通道免费且无需配置。想换成自己的模型时，打开下面的开关并填入地址、模型名与密钥。")
                        font.pixelSize: theme.fontHint
                        color: theme.textSecondary
                        wrapMode: Text.Wrap
                        lineHeight: 1.5
                    }

                    // 自定义接口开关
                    RowLayout {
                        Layout.fillWidth: true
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
                    // 置灰而不是隐藏——用户需要看到"这里有什么可填"，
                    // 隐藏会让他以为不支持自定义模型。
                    ColumnLayout {
                        Layout.fillWidth: true
                        Layout.topMargin: 4
                        spacing: 8
                        enabled: conversation !== null && conversation.customEnabled
                        opacity: enabled ? 1.0 : 0.45

                        Rectangle {
                            Layout.fillWidth: true
                            Layout.preferredHeight: 40
                            radius: theme.radiusSmall
                            color: theme.fieldBg
                            border.width: 1
                            border.color: urlField.activeFocus ? theme.fieldBorderFocus : theme.fieldBorder

                            TextInput {
                                id: urlField
                                objectName: "setBaseUrl"
                                anchors.fill: parent
                                anchors.margins: 11
                                verticalAlignment: TextInput.AlignVCenter
                                font.pixelSize: theme.fontOption
                                color: theme.fieldText
                                text: conversation ? conversation.apiBaseUrl : ""
                                onEditingFinished: if (conversation)
                                    conversation.saveApiConfig(text, modelField.text, keyField.text)
                            }
                            // Qt5 的 TextInput 没有 placeholderText（Qt6 才有），
                            // 用兄弟 Text 自绘占位符。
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
                            Layout.fillWidth: true
                            Layout.preferredHeight: 40
                            radius: theme.radiusSmall
                            color: theme.fieldBg
                            border.width: 1
                            border.color: modelField.activeFocus ? theme.fieldBorderFocus : theme.fieldBorder

                            TextInput {
                                id: modelField
                                objectName: "setModel"
                                anchors.fill: parent
                                anchors.margins: 11
                                verticalAlignment: TextInput.AlignVCenter
                                font.pixelSize: theme.fontOption
                                color: theme.fieldText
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
                            Layout.fillWidth: true
                            Layout.preferredHeight: 40
                            radius: theme.radiusSmall
                            color: theme.fieldBg
                            border.width: 1
                            border.color: keyField.activeFocus ? theme.fieldBorderFocus : theme.fieldBorder

                            TextInput {
                                id: keyField
                                objectName: "setApiKey"
                                anchors.fill: parent
                                anchors.margins: 11
                                verticalAlignment: TextInput.AlignVCenter
                                echoMode: TextInput.Password
                                font.pixelSize: theme.fontOption
                                color: theme.fieldText
                                onEditingFinished: if (conversation && text.length > 0) {
                                    conversation.saveApiConfig(urlField.text, modelField.text, text)
                                    text = ""
                                }
                            }
                            // 密钥的占位文字随状态变化（已保存/未保存），
                            // 这一点必须保留：用户需要知道"留空会怎样"。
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
                        Layout.fillWidth: true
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
        }
    }
}