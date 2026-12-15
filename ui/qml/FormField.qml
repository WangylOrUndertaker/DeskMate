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
    // ── T-926：文字不能贴到边框上 ────────────────────────────────────────
    // 用户截图实测：App Secret 这种超长文本会把可见区**从左到右铺满**，
    // 光标顶在描边内侧，看起来像"文字超出输入框"。根因是 TextField 默认
    // 的 padding 只有左右各 6，且**滚动出现时光标行会贴边**。
    //   这里把左右内边距统一提到 12（视觉上与卡片内其它字段对齐），
    //   并显式给 topPadding/bottomPadding —— 只给 left/right 时，
    //   垂直方向仍由主题的行高决定，在 13px 字号 + 36px 框高下会略微上浮。
    leftPadding: 12
    rightPadding: 12
    topPadding: 0
    bottomPadding: 0
    verticalAlignment: TextInput.AlignVCenter
    selectByMouse: true
    // 长文本必须能左右滚动，否则只能看到前半截；ScrollView 由 TextField 自身提供，
    // 这里只需保证文字不被 background 的圆角切掉。
    clip: true
    color: theme.fieldText
    placeholderTextColor: theme.fieldPlaceholder
    font.pixelSize: theme.fontOption
    // 密码框的圆点比中文窄很多，超长时一屏能塞上百个点，
    // 但那属于"内容本来就长"，不该靠缩小字号去塞——保持字号，允许滚动。

    background: Rectangle {
        implicitHeight: theme.fieldHeight
        radius: theme.radiusSmall
        color: control.enabled ? theme.fieldBg : theme.fieldBgReadOnly
        border.width: control.activeFocus ? 1.6 : 1
        border.color: control.activeFocus ? theme.fieldBorderFocus : theme.fieldBorder
        // 边框宽度变化时（1 → 1.6）内轮廓会吃掉内容区，clip 到圆角避免文字压线
        clip: true
    }
}
