import QtQuick 2.15
import QtQuick.Controls 2.15

// 次按钮（白底描边，T-250 / UI 设计规范 §8.1「次按钮」）。
//
// 仍是 Button，text / enabled / onClicked / highlighted 语义不变。
// 当 highlighted=true（尺寸选择器选中项）时显示橙色描边/文字。
//
// 四种状态（规范 §8.2）：
//   默认  白底 + 1px borderControl 描边 + 深灰字
//   悬停  底变 btnSecondaryHover（极淡暖白），描边不变
//   按下  底变 btnSecondaryPressed，色块下移 1px
//   禁用  底 btnDisabledBg，字 inkTertiary，光标箭头
Button {
    id: control

    ThemeTokens { id: theme }

    // flat：用于"嵌在语义提示框内部"的次按钮（规范 §8.1.1）。
    // 提示框自己已有底色 + 1px 描边，按钮再带白底加边框就成了"框套框"——
    // 真机截图里「检查连接」压在绿色提示框上，看起来像贴了一块白纸。
    // 打开 flat 后：无描边、底色透明（露出提示框自己的底色），只留悬停/按下的轻反馈。
    //
    // ⚠ 不能命名为 `flat`：QtQuick.Controls 的 Button 已把一整套属性声明为 FINAL，
    // 在派生组件里重新声明会报 "Cannot override FINAL property"，组件整个加载失败
    // （实测导致设置页与对话页同时打不开，E11/E14/E18 连带 FAIL）。
    property bool inlineInHint: false

    implicitHeight: theme.controlHeight
    height: theme.controlHeight
    implicitWidth: control.inlineInHint ? contentItem.implicitWidth + 20
                                : Math.max(88, contentItem.implicitWidth + 32)

    padding: 0
    hoverEnabled: true

    contentItem: Text {
        text: control.text
        font.pixelSize: theme.fontBodySpec
        font.weight: control.highlighted ? Font.Medium : Font.Normal
        color: !control.enabled ? theme.inkTertiary
             : control.highlighted ? theme.accent
             : theme.btnSecondaryText
        horizontalAlignment: Text.AlignHCenter
        verticalAlignment: Text.AlignVCenter
        elide: Text.ElideRight
    }

    background: Item {
        Rectangle {
            anchors.fill: parent
            anchors.topMargin: control.down ? 1 : 0
            radius: theme.radiusControlSpec
            // flat 态：默认全透明（露出提示框自己的底色），只保留悬停/按下的轻反馈
            color: !control.enabled ? (control.inlineInHint ? "transparent" : theme.btnDisabledBg)
                 : control.down ? (control.inlineInHint ? theme.pressOverlay : theme.btnSecondaryPressed)
                 : control.hovered ? (control.inlineInHint ? theme.hoverOverlay : theme.btnSecondaryHover)
                 : (control.inlineInHint ? "transparent" : theme.btnSecondaryBg)
            border.width: control.enabled && !control.inlineInHint ? theme.borderWidthControl : 0
            border.color: control.highlighted ? theme.accent : theme.borderControl
            Behavior on color { ColorAnimation { duration: theme.animFast } }
        }

        // 聚焦环（规范 §8.2）
        Rectangle {
            anchors.fill: parent
            anchors.margins: -2
            radius: theme.radiusControlSpec + 2
            color: "transparent"
            border.width: 1
            border.color: theme.borderFocus
            opacity: 0.55
            visible: control.activeFocus && control.enabled
        }

        // 手型光标（规范 §8.2 / R4）。
        // Button / AbstractButton / Control 三个基类都没有 cursorShape 属性
        // （写在 Button 上会报 "Cannot assign to non-existent property"，
        // 导致整个 SettingsPanel 加载失败、E11/E18 连带 FAIL）。
        // 这里用只接管悬停的 MouseArea，不设 onClicked，不抢 Button 的点击。
        MouseArea {
            anchors.fill: parent
            hoverEnabled: true
            acceptedButtons: Qt.NoButton
            cursorShape: control.enabled ? Qt.PointingHandCursor : Qt.ArrowCursor
        }
    }
}