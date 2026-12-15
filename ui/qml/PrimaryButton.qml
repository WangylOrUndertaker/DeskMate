import QtQuick 2.15
import QtQuick.Controls 2.15

// 主按钮（实心橙，T-250 / UI 设计规范 §8.1「主按钮」）。
//
// 仍是 Button：text / enabled / onClicked / highlighted 语义完全不变，
// 这样既有调用点（设置页 llmSaveButton 等）零改动即可获得新外观。
//
// 规范要求补齐的四种状态（§8.2）：
//   默认  橙底 accent + 深橙描边 borderOnAccent + 白字
//   悬停  底变亮 accentHover（贴纸"被照亮"，不是变暗）
//   按下  底变深 accentPressed，底色块下移 1px（贴纸被压进桌面，比 scale 更像贴纸）
//   禁用  底变灰 btnDisabledBg，字 inkTertiary，无描边，光标不变手型
// 另加聚焦环（键盘可用性，规范 §8.2）。
//
// 为什么加 1px 深橙描边：软贴纸铁律是"描边用同色系压暗，不用黑"。
// 无描边的实心橙在暖白底上边界发虚，这正是用户说的"没有边界"的一部分。
//
// 为什么按下只下沉底色块、不动文字：整体位移会让文字在 1px 上下抖，读起来"跳"。
// 贴纸被按下的感觉来自色块边缘的位移，1px 已足够。
Button {
    id: control

    ThemeTokens { id: theme }

    implicitHeight: theme.controlHeight
    height: theme.controlHeight
    implicitWidth: Math.max(88, contentItem.implicitWidth + 32)

    padding: 0
    hoverEnabled: true

    contentItem: Text {
        text: control.text
        font.pixelSize: theme.fontBodySpec
        font.weight: Font.Medium
        color: control.enabled ? theme.textOnAccent : theme.inkTertiary
        horizontalAlignment: Text.AlignHCenter
        verticalAlignment: Text.AlignVCenter
        elide: Text.ElideRight
    }

    background: Item {
        Rectangle {
            anchors.fill: parent
            anchors.topMargin: control.down ? 1 : 0
            radius: theme.radiusControlSpec
            color: !control.enabled ? theme.btnDisabledBg
                 : control.down ? theme.accentPressed
                 : control.hovered ? theme.accentHover
                 : theme.accent
            border.width: control.enabled ? theme.borderWidthControl : 0
            border.color: theme.borderOnAccent
            Behavior on color { ColorAnimation { duration: theme.animFast } }
        }

        // 聚焦环：键盘用户必须看得见（规范 §8.2）。
        // 1px 细线 + 低透明度，避免在暖白底上糊成一团"发光"。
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
        // 为什么放在 background 里：Button / AbstractButton / Control 三个基类
        // **都没有 cursorShape 属性**（我第一版直接写在 Button 上，运行时直接报
        // "Cannot assign to non-existent property cursorShape"，整个设置页加载失败）。
        // MouseArea 只负责光标，不设 onClicked → 不会抢走 Button 自己的点击处理；
        // 且它铺在 background（Button 内容之下），不遮挡 contentItem。
        MouseArea {
            anchors.fill: parent
            hoverEnabled: true
            acceptedButtons: Qt.NoButton   // 只接管悬停，不接管点击
            cursorShape: control.enabled ? Qt.PointingHandCursor : Qt.ArrowCursor
        }
    }
}