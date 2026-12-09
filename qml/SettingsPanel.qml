import QtQuick 2.15
import QtQuick.Controls 2.15
import QtQuick.Layouts 1.15

// 设置面板（需求单 9.2）。
// 所有修改直接调用 petSettings 的 Q_INVOKABLE setter，C++ 侧持久化并发出
// settingsChanged -> PetEngine 同步皮肤/尺寸到模型 -> 视图即时刷新。
// QML 不保存任何业务状态，只做展示与转发。
ApplicationWindow {
    id: settingsPanel

    // 由 main.cpp 通过 QQmlComponent 创建时注入上下文属性（petSettings 全局可用）

    width: 320
    height: 460
    title: "灵宠设置"
    color: "#FFFFFF"

    ScrollView {
        anchors.fill: parent
        contentWidth: availableWidth

        ColumnLayout {
            width: parent.width
            anchors.margins: 16
            spacing: 12

            Text {
                text: "外观"
                font.pixelSize: 14
                font.bold: true
                color: "#3B3F45"
            }

            Text {
                text: "皮肤"
                font.pixelSize: 12
                color: "#8A9199"
            }
            Row {
                spacing: 8
                Repeater {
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
                        MouseArea {
                            anchors.fill: parent
                            onClicked: petSettings.setSkin(modelData)
                        }
                    }
                }
            }

            Text {
                text: "尺寸"
                font.pixelSize: 12
                color: "#8A9199"
            }
            Row {
                spacing: 8
                Repeater {
                    model: ["small", "medium", "large"]
                    Button {
                        text: modelData === "small" ? "小" : modelData === "medium" ? "中" : "大"
                        checkable: false
                        highlighted: petSettings && petSettings.petSize === modelData
                        onClicked: petSettings.setPetSize(modelData)
                    }
                }
            }

            Text {
                text: "行为"
                font.pixelSize: 14
                font.bold: true
                color: "#3B3F45"
            }
            CheckBox {
                text: "全屏应用时自动隐藏"
                checked: petSettings ? petSettings.hideOnFullscreen : true
                onToggled: petSettings.setHideOnFullscreen(checked)
            }
            CheckBox {
                text: "任务完成系统通知"
                checked: petSettings ? petSettings.taskNotification : false
                onToggled: petSettings.setTaskNotification(checked)
            }
            CheckBox {
                text: "陪伴微行为"
                checked: petSettings ? petSettings.companionBehavior : true
                onToggled: petSettings.setCompanionBehavior(checked)
            }
            CheckBox {
                text: "开机自启"
                checked: petSettings ? petSettings.autoStart : false
                onToggled: petSettings.setAutoStart(checked)
            }

            Item { Layout.preferredHeight: 8 }

            RowLayout {
                Layout.alignment: Qt.AlignHCenter
                spacing: 8
                Button {
                    text: "恢复默认"
                    onClicked: petSettings.resetAll()
                }
                Button {
                    text: "关闭"
                    onClicked: settingsPanel.close()
                }
            }
        }
    }
}
