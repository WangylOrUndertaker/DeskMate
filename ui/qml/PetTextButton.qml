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

    // 色调（T-281）：默认 accent（品牌橙），可切 neutral（中性灰）。
    //
    // 为什么需要这个：文字按钮原本只有 accent 一种色，用在对话页"回到最新消息"
    // 这类**唯一动作**上是对的。但提醒卡片里它紧邻一个橙色实心主按钮，
    // 两个橙色并排 → 主次分不开，用户要点"完成"时会先看到"稍后"也是橙的。
    // neutral 让次要动作退回中性色，主按钮才是唯一的强调点。
    property bool neutral: false

    readonly property bool hovered: mouseArea.containsMouse

    implicitWidth: label.implicitWidth + 16
    implicitHeight: label.implicitHeight + 10

    Text {
        id: label
        anchors.centerIn: parent
        font.pixelSize: theme.fontCaptionSpec
        // neutral 时用 inkSecondary（5.03:1，过 AA），悬停加深到 inkPrimary。
        // 不用 inkTertiary：它是"禁用态"专用色，用于可点按钮会显得点不动。
        color: !control.enabled ? theme.inkTertiary
             : control.neutral ? (control.hovered ? theme.inkPrimary : theme.inkSecondary)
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