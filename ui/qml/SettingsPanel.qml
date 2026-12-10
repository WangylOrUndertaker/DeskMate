import QtQuick 2.15
import QtQuick.Controls 2.15
import QtQuick.Layouts 1.15

// 设置面板（需求单 9.2；T-302 重构：全部控件带 objectName 供 selftest E11 合成点击验证）。
// 所有修改直接调用 petSettings 的 Q_INVOKABLE setter，C++ 侧持久化并发出
// settingsChanged -> PetEngine 同步皮肤/尺寸到模型 -> 视图即时刷新。
// QML 不保存任何业务状态，只做展示与转发。
ApplicationWindow {
    id: settingsPanel
    objectName: "settingsPanel"

    // petSettings / petEngine 来自 C++ context property（全局注入），此处不再声明

    width: 320
    height: 480
    title: "灵宠设置"
    color: "#FFFFFF"

    ScrollView {
        anchors.fill: parent
        contentWidth: availableWidth

        ColumnLayout {
            width: parent.width
            anchors.margins: 16
            spacing: 10

            // ---- 外观 ----
            Text {
                Layout.fillWidth: true
                text: "外观"
                font.pixelSize: 14
                font.bold: true
                color: "#3B3F45"
            }

            Text {
                Layout.fillWidth: true
                text: "皮肤"
                font.pixelSize: 12
                color: "#8A9199"
            }
            Row {
                Layout.alignment: Qt.AlignHCenter
                Layout.preferredHeight: 44
                spacing: 8
                Repeater {
                    // 供 selftest E11 经 itemAt(index) 取 delegate：Repeater 的 delegate 不在
                    // QObject 父子树上（由 QQmlContext 持有），findChild 遍历不到，只能经 Repeater 访问
                    objectName: "skinRepeater"
                    // 选中态绑定 petSettings.skin（Q_PROPERTY，设置变化时自动刷新）
                    model: ["orange", "grayblue", "pink"]
                    Rectangle {
                        width: 44; height: 44
                        radius: 8
                        color: modelData === "orange" ? "#EF9648"
                             : modelData === "grayblue" ? "#9AA7B5"
                             : "#EFA8BC"
                        border.color: petSettings && petSettings.skin === modelData ? "#3B3F45" : "transparent"
                        border.width: 2

                        Text {
                            anchors.centerIn: parent
                            text: modelData === "orange" ? "橘" : modelData === "grayblue" ? "灰" : "粉"
                            font.pixelSize: 12
                            font.bold: true
                            color: "#FFFFFF"
                        }
                        MouseArea {
                            // 静态 objectName 可靠（不含 modelData）；C++ 经 Repeater::itemAt(index)
                            // 拿到 delegate 后再用此名定位真正的点击接收者
                            objectName: "skinSwatchMouseArea"
                            anchors.fill: parent
                            onClicked: petSettings.setSkin(modelData)
                        }
                    }
                }
            }

            Text {
                Layout.fillWidth: true
                text: "尺寸"
                font.pixelSize: 12
                color: "#8A9199"
            }
            Row {
                Layout.alignment: Qt.AlignHCenter
                spacing: 8
                Repeater {
                    // 供 selftest E11 经 itemAt(index) 取 delegate（delegate 不在 QObject 父子树上，
                    // findChild 遍历不到，只能经 Repeater 访问）
                    objectName: "sizeRepeater"
                    model: ["small", "medium", "large"]
                    Button {
                        text: modelData === "small" ? "小" : modelData === "medium" ? "中" : "大"
                        checkable: false
                        highlighted: petSettings && petSettings.petSize === modelData
                        onClicked: petSettings.setPetSize(modelData)
                    }
                }
            }

            // ---- 行为 ----
            Text {
                Layout.fillWidth: true
                text: "行为"
                font.pixelSize: 14
                font.bold: true
                color: "#3B3F45"
            }
            CheckBox {
                objectName: "toggleHideOnFullscreen"
                Layout.fillWidth: true
                text: "全屏应用时自动隐藏"
                checked: petSettings ? petSettings.hideOnFullscreen : true
                onToggled: petSettings.setHideOnFullscreen(checked)
            }
            CheckBox {
                objectName: "toggleTaskNotification"
                Layout.fillWidth: true
                text: "任务完成系统通知"
                checked: petSettings ? petSettings.taskNotification : false
                onToggled: petSettings.setTaskNotification(checked)
            }
            CheckBox {
                objectName: "toggleAutoStart"
                Layout.fillWidth: true
                text: "开机自启"
                checked: petSettings ? petSettings.autoStart : false
                onToggled: petSettings.setAutoStart(checked)
            }

            // ---- AI 对话接口（T-205 / T-209 / T-210 / T-211）----
            // 默认走内置免费通道，开箱即用。自定义接口默认不可用，必须由用户打开下方开关；
            // 未开启时自定义区域整块置灰、不可操作，并明确标注"未开启"。
            // 程序与安装包只带免费通道、不含任何自定义配置：自定义配置经"导入配置文件"读入，
            // 密钥只存 Windows 凭据管理器（C++ 侧），界面不回显。
            Text {
                Layout.fillWidth: true
                text: "AI 对话接口"
                font.pixelSize: 14
                font.bold: true
                color: "#3B3F45"
            }
            // 如实告知当前实际生效的通道，避免"以为在用自己的接口、其实走的是免费通道"
            Text {
                objectName: "llmActiveChannelHint"
                Layout.fillWidth: true
                visible: conversation !== null
                text: conversation && conversation.usingDefault
                      ? "当前使用内置免费通道（无需配置）。对话内容会发送到第三方公共服务，且不保证服务稳定性。"
                      : "当前使用你导入的自定义接口。"
                color: conversation && conversation.usingDefault ? "#8A6D3B" : "#5A7F5A"
                font.pixelSize: 11
                wrapMode: TextEdit.Wrap
            }
            // 总开关（T-210）：默认关闭 = 只用内置免费通道。自定义接口必须由用户主动打开。
            CheckBox {
                id: llmCustomSwitch
                objectName: "llmCustomSwitch"
                Layout.fillWidth: true
                text: "使用自定义接口"
                checked: conversation ? conversation.customEnabled : false
                onToggled: if (conversation) conversation.setCustomEnabled(checked)
            }
            // 未开启时明确告诉用户：自定义接口当前不可用
            Text {
                objectName: "llmCustomLockedHint"
                Layout.fillWidth: true
                visible: conversation !== null && !conversation.customEnabled
                text: "未开启：自定义接口当前不可用，只能使用内置免费通道。打开上方开关后，才能导入并使用自己的接口。"
                color: "#8A6D3B"
                font.pixelSize: 11
                wrapMode: TextEdit.Wrap
            }
            // 自定义接口区域：未开启时整块置灰且不可操作
            ColumnLayout {
                id: llmCustomArea
                objectName: "llmCustomArea"
                Layout.fillWidth: true
                spacing: 6
                enabled: conversation !== null && conversation.customEnabled
                opacity: enabled ? 1.0 : 0.45

                Text {
                    objectName: "llmImportTitle"
                    Layout.fillWidth: true
                    text: "把配置文件拖到下面的虚线框里"
                    font.pixelSize: 11
                    color: "#3B3F45"
                }
            // 导入自定义配置（T-211）：不使用系统文件选择框（QtQuick.Dialogs 会引入 Qt Widgets，
            // 安装包体积翻倍），改为"把配置文件拖进下面的区域"或"粘贴文件路径后点导入"。
            // 程序与安装包自身不带任何自定义配置，只读取用户指定的文件。
            DropArea {
                id: llmDropArea
                objectName: "llmDropArea"
                Layout.fillWidth: true
                Layout.preferredHeight: 64
                keys: ["text/uri-list"]
                onDropped: if (drop.hasUrls && conversation)
                    llmImportStatus.lastOk = conversation.importCustomConfig(drop.urls[0].toString().replace(/^file:\/\/\//, ""))
                // 虚线框 + 提示文字（拖放的目标区域）
                Rectangle {
                    anchors.fill: parent
                    anchors.margins: 2
                    radius: 6
                    color: "#FAF8F5"
                    border.color: llmDropArea.containsDrag ? "#EF9648" : "#C9C3BA"
                    border.width: llmDropArea.containsDrag ? 2 : 1
                }
                Text {
                    objectName: "llmDropHint"
                    anchors.centerIn: parent
                    width: parent.width - 24
                    horizontalAlignment: Text.AlignHCenter
                    wrapMode: TextEdit.Wrap
                    font.pixelSize: 12
                    color: "#6B7280"
                    text: "把「灵宠-自定义AI接口配置.json」拖到这里"
                }
            }
            // 导入结果：读取成功提示去保存；失败显示具体原因
            Text {
                id: llmImportStatus
                objectName: "llmImportStatus"
                Layout.fillWidth: true
                font.pixelSize: 11
                color: conversation && conversation.customDirty ? "#5A7F5A" : "#B04A3A"
                wrapMode: TextEdit.Wrap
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
                    // 导入结束：区分成功/失败，决定上面显示哪句话
                    function onImportResult() { llmImportStatus.importFailed = !conversation.customDirty }
                }
            }
            RowLayout {
                Layout.fillWidth: true
                spacing: 6
                TextField {
                    id: llmPathField
                    objectName: "llmPathField"
                    Layout.fillWidth: true
                    placeholderText: "或把配置文件的路径粘贴到这里"
                }
                Button {
                    objectName: "llmImportButton"
                    text: "导入"
                    enabled: conversation !== null && llmPathField.text.length > 0
                    onClicked: if (conversation) conversation.importCustomConfig(llmPathField.text)
                }
            }
                // 读取到的接口地址与模型（只用于核对，修改请重新导入配置文件）
                TextField {
                    objectName: "llmBaseUrlField"
                    Layout.fillWidth: true
                    enabled: false
                    placeholderText: "接口地址（由导入的配置文件提供）"
                    text: conversation ? conversation.apiBaseUrl : ""
                }
                TextField {
                    objectName: "llmModelField"
                    Layout.fillWidth: true
                    enabled: false
                    placeholderText: "模型名称（由导入的配置文件提供）"
                    text: conversation ? conversation.apiModel : ""
                }
                Button {
                    objectName: "llmSaveButton"
                    text: "保存"
                    enabled: conversation !== null && conversation.customDirty
                    onClicked: if (conversation) conversation.saveApiConfig(conversation.apiBaseUrl, conversation.apiModel, "")
                }
                Text {
                    objectName: "llmCustomReadyHint"
                    Layout.fillWidth: true
                    visible: conversation !== null && !conversation.customReady
                    text: "还没有可用的自定义配置：请先导入配置文件并保存。"
                    color: "#8A6D3B"
                    font.pixelSize: 11
                    wrapMode: TextEdit.Wrap
                }
                // 关掉开关并清空自定义配置，回到内置免费通道
                Button {
                    objectName: "llmUseDefaultButton"
                    text: "恢复内置免费通道"
                    onClicked: if (conversation) {
                        conversation.setCustomEnabled(false)
                        conversation.clearApiKey()
                        conversation.saveApiConfig("", "", "")
                        llmImportStatus.importFailed = false
                    }
                }
            }

            // ---- 备用通道（T-212：默认关闭，需手动开启；额度用尽时自动切换，直接计费）----
            Text {
                Layout.fillWidth: true
                Layout.topMargin: 8
                text: "备用通道（额度用尽时自动切换，按量计费）"
                font.pixelSize: 13
                font.bold: true
                color: "#3B3F45"
            }
            CheckBox {
                id: llmFallbackSwitch
                objectName: "llmFallbackSwitch"
                text: "启用备用通道"
                checked: conversation ? conversation.fallbackEnabled : false
                onToggled: if (conversation) conversation.setFallbackEnabled(checked)
            }
            Text {
                objectName: "llmFallbackLockedHint"
                Layout.fillWidth: true
                visible: conversation !== null && !conversation.fallbackEnabled
                text: "未开启：额度用尽时会直接提示，不会自动切换（备用通道按量计费，需你主动开启）。"
                font.pixelSize: 12
                color: "#8A6D3B"
                wrapMode: Text.WordWrap
            }
            ColumnLayout {
                id: llmFallbackArea
                objectName: "llmFallbackArea"
                Layout.fillWidth: true
                spacing: 6
                enabled: conversation !== null && conversation.fallbackEnabled
                opacity: enabled ? 1.0 : 0.45
                TextField {
                    objectName: "llmFallbackBaseUrlField"
                    Layout.fillWidth: true
                    placeholderText: "备用接口地址，如 https://ark.cn-beijing.volces.com/api/v3"
                    text: conversation ? conversation.fallbackBaseUrl : ""
                    onEditingFinished: if (conversation) conversation.saveFallbackConfig(text, llmFallbackModelField.text, "")
                }
                TextField {
                    objectName: "llmFallbackModelField"
                    Layout.fillWidth: true
                    placeholderText: "备用模型名称（以服务商提供的接入点为准）"
                    text: conversation ? conversation.fallbackModel : ""
                    onEditingFinished: if (conversation) conversation.saveFallbackConfig(llmFallbackBaseUrlField.text, text, "")
                }
                TextField {
                    objectName: "llmFallbackKeyField"
                    Layout.fillWidth: true
                    placeholderText: "备用 API Key（留空保持不变）"
                    echoMode: TextInput.Password
                    onEditingFinished: if (conversation && text.length > 0) {
                        conversation.saveFallbackConfig(llmFallbackBaseUrlField.text, llmFallbackModelField.text, text)
                        text = ""
                    }
                }
                Text {
                    objectName: "llmFallbackReadyHint"
                    Layout.fillWidth: true
                    visible: conversation !== null && !conversation.fallbackReady
                    text: "备用配置还不完整：地址、模型、密钥三项都填好，开启后才会生效。"
                    font.pixelSize: 12
                    color: "#B26A00"
                    wrapMode: Text.WordWrap
                }
            }

            Item { Layout.preferredHeight: 8 }

            RowLayout {
                Layout.alignment: Qt.AlignHCenter
                spacing: 8
                Button {
                    objectName: "buttonResetAll"
                    text: "恢复默认"
                    onClicked: petSettings.resetAll()
                }
                Button {
                    objectName: "buttonClose"
                    text: "关闭"
                    onClicked: settingsPanel.close()
                }
            }
        }
    }
}
