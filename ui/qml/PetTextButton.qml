import QtQuick 2.15

// 文字按钮（T-250 / UI 设计规范 §8.1「文字按钮」）。
//
// 用途：极轻量的操作，不该有框（如对话页的"回到最新消息"）。
// 为什么单独做一个：原来 chatJumpLatest 用的是 Qt 原生 Button（有边框/底色），
// 在消息区上方浮着很突兀，而它本质只是"一个能点的文字"。
//
// 对外接口：text / clicked() / enabled。用法与 Button 一致，便于替换。
Item {
    id: control

    ThemeTokens { id: theme }

    property alias text: label.text
    signal clicked()

    readonly property bool hovered: mouseArea.containsMouse

    implicitWidth: label.implicitWidth + 16
    implicitHeight: label.implicitHeight + 10

    Text {
        id: label
        anchors.centerIn: parent
        font.pixelSize: theme.fontCaptionSpec
        color: !control.enabled ? theme.inkTertiary
             : control.hovered ? theme.accentPressed
             : theme.accent
        Behavior on color { ColorAnimation { duration: theme.animFast } }
    }

    MouseArea {
        id: mouseArea
        anchors.fill: parent
        hoverEnabled: true
        cursorShape: control.enabled ? Qt.PointingHandCursor : Qt.ArrowCursor
        onClicked: control.clicked()
    }

    // 键盘聚焦：文字按钮没有底，用下划线表示焦点，不叠边框
    Rectangle {
        anchors.horizontalCenter: label.horizontalCenter
        anchors.top: label.bottom
        anchors.topMargin: 1
        width: label.width
        height: 1
        color: theme.accent
        visible: control.activeFocus
    }

    Keys.onPressed: {
        if (event.key === Qt.Key_Return || event.key === Qt.Key_Enter
                || event.key === Qt.Key_Space) {
            control.clicked()
            event.accepted = true
        }
    }
    focus: false
}