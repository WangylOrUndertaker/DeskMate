import QtQuick 2.15

// 主题令牌（需求单 9.1/9.2）：颜色与字体统一从此处取，QML 内禁止散落魔法色值。
QtObject {
    id: theme

    // ---- 品牌色 ----
    readonly property color brandOrange: "#E8833A"
    readonly property color brandBlue: "#4A90D9"
    readonly property color brandGreen: "#7BB661"

    // ---- 功能色 ----
    readonly property color success: "#7BB661"
    readonly property color warning: "#E8B33A"
    readonly property color error: "#D96C6C"

    // ---- 中性色 ----
    readonly property color textPrimary: "#3B3F45"
    readonly property color textSecondary: "#8A9199"
    readonly property color surface: "#FFFFFF"
    readonly property color surfaceDark: "#3B3F45"
    readonly property color divider: "#E5E8EB"

    // ---- 气泡 ----
    readonly property color bubbleBackground: "#FFFFFF"
    readonly property color bubbleBorder: "#E5E8EB"

    // ---- 字号 ----
    readonly property int fontCaption: 11
    readonly property int fontBody: 13
    readonly property int fontTitle: 15

    // ---- 圆角与尺寸 ----
    readonly property int radiusSmall: 6
    readonly property int radiusMedium: 10
    readonly property int radiusLarge: 16
}
