import QtQuick 2.15
import QtQuick.Controls 2.15

// 现代风格开关（T-216 设计系统）：CheckBox 的定制外观。
// 仍是 CheckBox —— checked/onToggled/enabled 语义与合成点击行为完全不变。
// 自定义 indicator/contentItem 在本文件内联，Controls 会向其上下文注入 "control"。
//
// ── T-982（D-99）：修"开关被右缘裁掉一半"────────────────────────────
// 根因：实例把 leftPadding/rightPadding/text 清零后，CheckBox 的 implicitWidth
// 退化成 0，而 indicator 仍从 x=0 画 42px 宽 → 超出 RowLayout 被外层
// contentArea(clip:true) 裁掉。修法：**组件自己给出 implicitWidth / implicitHeight**
// （空文字时恒 ≥ switchW），调用方不再需要改 padding 清零。
CheckBox {
    id: control

    ThemeTokens { id: theme }

    spacing: 10
    padding: 0
    // 左侧给滑块让位；有文字时再加一个间距，文字就不会压到滑块上。
    leftPadding: theme.switchW + (control.text.length > 0 ? spacing : 0)
    rightPadding: 0
    topPadding: 0
    bottomPadding: 0

    implicitWidth: leftPadding + (control.text.length > 0 ? label.implicitWidth : 0)
    implicitHeight: theme.switchH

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
        // 规范 §9.2：关态轨道补 1px 内描边（浅底上边界不清）。
        border.width: control.checked || !control.enabled ? 0 : 1
        border.color: theme.knobBorder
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
        id: label
        text: control.text
        verticalAlignment: Text.AlignVCenter
        font.pixelSize: theme.fontOption
        font.bold: control.font.bold
        color: control.enabled ? theme.textPrimary : theme.textTertiary
    }
}
