import QtQuick 2.15

// 到点提醒气泡（REQ-204）。
// 只读取 petEngine 的 reminderTitle / reminderBody 属性，点击"知道了"转发给 C++，无业务逻辑。
// 尺寸由自身 implicitWidth/Height 决定，外部（Main.qml）用 width 约束最大宽度（T-905）。
//
// T-250：按 UI 设计规范 §9.4 改令牌（原来 10 处硬编码色值）：
//   · 提醒是语义气泡 → 用 hintWarn* 三件套，不自造 #FFF8E6/#F0C96B
//   · 字阶归并 12→13、11→11、10→11（规范 §3）
//   · "知道了"从裸 Rectangle 改成 PetSecondaryButton（R3：不再自造按钮）
Item {
    id: reminderBubble

    ThemeTokens { id: theme }

    // petEngine 来自 C++ context property（全局注入），此处不再声明
    implicitWidth: contentRow.implicitWidth + 24
    implicitHeight: contentRow.implicitHeight + 16
    height: implicitHeight

    // 2px 硬投影
    Rectangle {
        anchors.fill: body
        anchors.leftMargin: theme.shadowOffsetSticker
        anchors.topMargin: theme.shadowOffsetSticker
        radius: theme.radiusCardSpec
        color: theme.shadowSticker
    }

    Rectangle {
        id: body
        anchors.fill: parent
        radius: theme.radiusCardSpec
        color: theme.hintWarnBg
        border.color: theme.hintWarnBorder
        border.width: theme.borderWidthCard
    }

    // 气泡尾巴（旋转的小方块）。描边必须与主体一致，否则接缝会露线。
    Rectangle {
        width: 12; height: 12
        rotation: 45
        color: theme.hintWarnBg
        border.color: theme.hintWarnBorder
        border.width: theme.borderWidthCard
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
                font.pixelSize: theme.fontBodySpec
                font.bold: true
                color: theme.hintWarnText
                elide: Text.ElideRight
            }
            Text {
                text: petEngine ? petEngine.reminderBody : ""
                font.pixelSize: theme.fontCaptionSpec
                color: theme.inkPrimary
                elide: Text.ElideRight
                width: Math.min(implicitWidth, 180)
            }
        }

        // "知道了"按钮：只调用 petEngine.dismissReminder()
        // T-250：原来是自造的 Rectangle + 10px 文字，点了没有手型光标、没有键盘可用性。
        // 改用统一的次按钮（28 高，与对话页「图片」同一规格）。
        PetSecondaryButton {
            text: "知道了"
            implicitHeight: theme.controlHeightSm
            height: theme.controlHeightSm
            onClicked: if (petEngine) petEngine.dismissReminder()
        }
    }
}