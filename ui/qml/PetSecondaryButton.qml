import QtQuick 2.15
import QtQuick.Controls 2.15

// 次按钮（白底描边，T-216）。仍是 Button。
// 当 highlighted=true（尺寸选择器选中项）时显示橙色描边/文字。
Button {
    id: control

    ThemeTokens { id: theme }

    implicitHeight: theme.controlHeight
    height: theme.controlHeight
    implicitWidth: Math.max(88, contentItem.implicitWidth + 32)

    contentItem: Text {
        text: control.text
        font.pixelSize: theme.fontOption
        font.bold: control.highlighted
        color: control.highlighted ? theme.accent : theme.btnSecondaryText
        horizontalAlignment: Text.AlignHCenter
        verticalAlignment: Text.AlignVCenter
    }

    background: Rectangle {
        radius: theme.radiusSmall
        implicitHeight: theme.controlHeight
        color: !control.enabled ? "#F3F5F7"
             : control.down ? "#F1F3F5"
             : control.hovered ? "#FAFBFC" : theme.btnSecondaryBg
        border.width: control.highlighted ? 1.6 : 1
        border.color: control.highlighted ? theme.accent : theme.btnSecondaryBorder
        Behavior on color { ColorAnimation { duration: 120 } }
    }
}
