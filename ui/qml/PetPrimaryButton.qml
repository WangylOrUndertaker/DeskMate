import QtQuick 2.15
import QtQuick.Controls 2.15

// 主按钮（实心橙，T-216）。仍是 Button，text/enabled/onClicked 语义不变。
Button {
    id: control

    ThemeTokens { id: theme }

    implicitHeight: theme.controlHeight
    height: theme.controlHeight
    implicitWidth: Math.max(88, contentItem.implicitWidth + 32)

    contentItem: Text {
        text: control.text
        font.pixelSize: theme.fontOption
        color: control.enabled ? "#FFFFFF" : theme.textTertiary
        horizontalAlignment: Text.AlignHCenter
        verticalAlignment: Text.AlignVCenter
    }

    background: Rectangle {
        radius: theme.radiusSmall
        implicitHeight: theme.controlHeight
        color: !control.enabled ? "#E7E9ED"
             : control.down ? theme.accentPressed
             : control.hovered ? theme.accentHover : theme.accent
        Behavior on color { ColorAnimation { duration: 120 } }
    }
}
