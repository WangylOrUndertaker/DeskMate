import QtQuick 2.15

// 到点提醒气泡（REQ-204）。
// 只读取 petEngine 的 reminderTitle / reminderBody 属性，点击"知道了"转发给 C++，无业务逻辑。
// 尺寸由自身 implicitWidth/Height 决定，外部（Main.qml）用 width 约束最大宽度（T-905）。
Item {
    id: reminderBubble

    // petEngine 来自 C++ context property（全局注入），此处不再声明
    implicitWidth: contentRow.implicitWidth + 24
    implicitHeight: contentRow.implicitHeight + 16
    height: implicitHeight

    Rectangle {
        anchors.fill: parent
        radius: 10
        color: "#FFF8E6"
        border.color: "#F0C96B"
        border.width: 1
    }

    // 气泡尾巴（旋转的小方块）
    Rectangle {
        width: 12; height: 12
        rotation: 45
        color: "#FFF8E6"
        border.color: "#F0C96B"
        anchors.top: parent.top
        anchors.topMargin: -6
        anchors.horizontalCenter: parent.horizontalCenter
    }

    Row {
        id: contentRow
        anchors.centerIn: parent
        spacing: 8

        Column {
            spacing: 2
            Text {
                text: petEngine ? petEngine.reminderTitle : ""
                font.pixelSize: 12
                font.bold: true
                color: "#8A6D1F"
                elide: Text.ElideRight
            }
            Text {
                text: petEngine ? petEngine.reminderBody : ""
                font.pixelSize: 11
                color: "#3B3F45"
                elide: Text.ElideRight
                width: Math.min(implicitWidth, 180)
            }
        }

        // "知道了"按钮：只调用 petEngine.dismissReminder()
        Rectangle {
            width: knowBtn.implicitWidth + 16
            height: knowBtn.implicitHeight + 6
            radius: 8
            color: knowMouse.pressed ? "#F0C96B" : "#FFE9A8"
            border.color: "#F0C96B"

            Text {
                id: knowBtn
                anchors.centerIn: parent
                text: "知道了"
                font.pixelSize: 10
                color: "#5A4A12"
            }

            MouseArea {
                id: knowMouse
                anchors.fill: parent
                onClicked: if (petEngine) petEngine.dismissReminder()
            }
        }
    }
}
