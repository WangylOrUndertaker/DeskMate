import QtQuick 2.15

// 主题令牌（需求单 9.1/9.2；T-216 扩充为完整设计系统）：
// 颜色/字号/间距统一从此处取，QML 内禁止散落魔法色值。
// 旧令牌全部保留（ChatPanel 等在用），新令牌供设置页等现代化界面使用。
QtObject {
    id: theme

    // ---- 品牌色 ----
    readonly property color brandOrange: "#E8833A"
    readonly property color brandBlue: "#4A90D9"
    readonly property color brandGreen: "#7BB661"

    // ---- 功能色 ----
    readonly property color success: "#5BA469"
    readonly property color warning: "#C98A2B"
    readonly property color error: "#D0605B"

    // ---- 中性色（旧）----
    readonly property color textPrimary: "#3B3F45"
    readonly property color textSecondary: "#8A9199"
    readonly property color surface: "#FFFFFF"
    readonly property color surfaceDark: "#3B3F45"
    readonly property color divider: "#E5E8EB"

    // ---- 气泡 ----
    readonly property color bubbleBackground: "#FFFFFF"
    readonly property color bubbleBorder: "#E5E8EB"

    // ---- 字号（旧）----
    readonly property int fontCaption: 11
    readonly property int fontBody: 13
    readonly property int fontTitle: 15

    // ---- 圆角与尺寸（旧）----
    readonly property int radiusSmall: 6
    readonly property int radiusMedium: 10
    readonly property int radiusLarge: 16

    // ============================================================
    // T-216 现代化设计系统（设置页 / 对话页使用）
    // ============================================================

    // 层级背景：窗口浅灰底 + 白色卡片（Windows 11 / macOS 设置观感）
    readonly property color windowBg: "#F2F3F5"
    readonly property color cardBg: "#FFFFFF"
    readonly property color cardBorder: "#ECEEF1"

    // 三级文字
    readonly property color textTertiary: "#A8AEB6"
    readonly property color textOnAccent: "#FFFFFF"

    // 主强调色（开关打开、主按钮、选中描边、聚焦边框）
    readonly property color accent: "#E8833A"
    readonly property color accentHover: "#F0924B"
    readonly property color accentPressed: "#D4722B"
    readonly property color accentSoft: "#FBEADE"        // 选中底色/淡橙底

    // 输入控件
    readonly property color fieldBg: "#F7F8FA"
    readonly property color fieldBgReadOnly: "#F0F2F5"
    readonly property color fieldBorder: "#DDE1E6"
    readonly property color fieldBorderFocus: "#E8833A"
    readonly property color fieldText: "#2F343A"
    readonly property color fieldPlaceholder: "#A8AEB6"

    // 开关（自定义 Switch 外观）
    readonly property color trackOn: "#E8833A"
    readonly property color trackOff: "#CDD2D9"
    readonly property color knob: "#FFFFFF"

    // 次级 / 危险按钮
    readonly property color btnSecondaryBg: "#FFFFFF"
    readonly property color btnSecondaryBorder: "#D8DCE1"
    readonly property color btnSecondaryText: "#4A5058"
    readonly property color btnDangerText: "#C0504B"
    readonly property color btnDangerBorder: "#E6C2BF"

    // 状态提示底色/文字（免费通道琥珀、自定义绿色、错误红）
    readonly property color hintInfoBg: "#F4F6F9"
    readonly property color hintInfoText: "#5A6472"
    readonly property color hintWarnBg: "#FBF1DE"
    readonly property color hintWarnText: "#8A6427"
    readonly property color hintOkBg: "#EAF4EC"
    readonly property color hintOkText: "#4B7C55"
    readonly property color hintErrorBg: "#FBEAE9"
    readonly property color hintErrorText: "#A9443F"

    // 拖放区
    readonly property color dropBg: "#FAF8F5"
    readonly property color dropBorder: "#C9C3BA"
    readonly property color dropBorderActive: "#E8833A"
    readonly property color dropText: "#6B7280"

    // ---- 间距节奏 ----
    readonly property int spaceXs: 4
    readonly property int spaceSm: 8
    readonly property int spaceMd: 12
    readonly property int spaceLg: 16
    readonly property int spaceXl: 20
    readonly property int cardPadding: 16
    readonly property int cardGap: 14

    // ---- 控件尺寸 ----
    readonly property int controlHeight: 36
    readonly property int fieldHeight: 36
    readonly property int switchW: 42
    readonly property int switchH: 25

    // ---- 排版层级 ----
    readonly property int fontPageTitle: 19
    readonly property int fontSection: 14
    readonly property int fontOption: 13
    readonly property int fontHint: 11
}
