import QtQuick 2.15
import QtQuick.Controls 2.15

// 统一外观的文本输入框（T-216 设计系统）。
// 仍是 TextField：text/placeholderText/echoMode/enabled/onEditingFinished 等语义不变。
// 只读/禁用时显示更灰的底；聚焦橙色描边。
TextField {
    id: control

    ThemeTokens { id: theme }

    implicitHeight: theme.fieldHeight
    height: theme.fieldHeight
    leftPadding: 10
    rightPadding: 10
    verticalAlignment: TextInput.AlignVCenter
    selectByMouse: true
    color: theme.fieldText
    placeholderTextColor: theme.fieldPlaceholder
    font.pixelSize: theme.fontOption

    background: Rectangle {
        implicitHeight: theme.fieldHeight
        radius: theme.radiusSmall
        color: control.enabled ? theme.fieldBg : theme.fieldBgReadOnly
        border.width: control.activeFocus ? 1.6 : 1
        border.color: control.activeFocus ? theme.fieldBorderFocus : theme.fieldBorder
    }
}
