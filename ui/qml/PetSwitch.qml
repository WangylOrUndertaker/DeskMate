import QtQuick 2.15
import QtQuick.Controls 2.15

// 现代风格开关（T-216 设计系统）：CheckBox 的定制外观。
// 仍是 CheckBox —— checked/onToggled/enabled 语义与合成点击行为完全不变。
// 自定义 indicator/contentItem 在本文件内联，Controls 会向其上下文注入 "control"。
CheckBox {
    id: control

    ThemeTokens { id: theme }

    spacing: 10
    padding: 0
    // Controls2 用 padding 摆放 contentItem：左侧为滑块预留 switchW+spacing，
    // 文字就不会压到滑块上。
    leftPadding: theme.switchW + 10
    rightPadding: 0
    topPadding: 0
    bottomPadding: 0

    indicator: Rectangle {
        implicitWidth: theme.switchW
        implicitHeight: theme.switchH
        width: theme.switchW
        height: theme.switchH
        x: 0
        y: (control.height - height) / 2
        radius: height / 2
        color: !control.enabled ? theme.trackOff
                                : (control.checked ? theme.trackOn : theme.trackOff)
        opacity: control.enabled ? 1.0 : 0.55
        Behavior on color { ColorAnimation { duration: 130 } }

        Rectangle {
            width: 19; height: 19; radius: width / 2
            color: theme.knob
            border.color: theme.knobBorder
            border.width: 1
            anchors.verticalCenter: parent.verticalCenter
            x: control.checked ? parent.width - width - 3 : 3
            Behavior on x { NumberAnimation { duration: 140; easing.type: Easing.OutCubic } }
        }
    }

    contentItem: Text {
        text: control.text
        verticalAlignment: Text.AlignVCenter
        font.pixelSize: theme.fontOption
        font.bold: control.font.bold
        color: control.enabled ? theme.textPrimary : theme.textTertiary
    }
}
