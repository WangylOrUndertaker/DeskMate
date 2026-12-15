import QtQuick 2.15

// 圆形图标按钮（T-250 / UI 设计规范 §8.1「图标按钮」）。
//
// 用途：对话页工具栏（清空 / 最小化 / 关闭）、以及任何"只有一个图标"的操作。
// 为什么需要它：原来这三个位置用的是 Qt 原生 Button + 文字（"清空"、"—"、"✕"），
// 与旁边自绘的橙色按钮并存两套外观，用户评价"按钮很丑"。
//
// ⚠️ 图标为什么用图标字体，而【不是】QtQuick.Shapes / SVG：
//   ① Shapes：自测直接报 "module QtQuick.Shapes is not installed"。部署目录
//      build-ninja/bin/QtQuick/ 下只有 Controls.2 / Layouts / Templates.2 /
//      Window.2 四个模块，**没有 Shapes**（按实际用到裁的）。"文件存在"和
//      "运行时加载得到"是两件事。教训见 docs/DIRECTIVES.md D-44。
//   ② SVG：打包时主动裁掉了 Qt5Svg*.dll 与 qsvg.dll（build-installer.ps1:65-67），
//      运行时渲染不出来。
//   ③ PNG：需要 ColorOverlay（ShaderEffect）才能染色，深色主题下发灰。
//   所以走图标字体（ui/assets/fonts/deskmate-icons.ttf）：矢量、color 直接生效、
//   零新依赖。原先的 11 个 Rectangle 拼线已随 T-917 删除。
//
// 对外接口：
//   icon        —— "clear" | "minimize" | "close" | "plus"
//                  （内部映射到 IconGlyph 的名字，见 glyphName）
//   dangerHover —— true 时悬停变红（关闭按钮用，桌面应用通用约定）
//   clicked()   —— 点击信号
//   enabled     —— 禁用态
//
// 点击热区：视觉 26×26，根节点 28×28（规范 §8.2 要求最小点击区 28）。
Item {
    id: control

    ThemeTokens { id: theme }

    property string icon: "close"
    property bool dangerHover: false
    signal clicked()

    readonly property bool hovered: mouseArea.containsMouse
    readonly property bool pressed: mouseArea.pressed
    // 对外仍用语义名（clear/minimize/close/plus），内部映射到字体码点名。
    // 为什么不直接让调用点写 "action-clear"：调用点是业务语义（"清空对话"），
    // 图标名是资产语义（"action-clear"）。两者将来不一定 1:1——比如清空
    // 换成垃圾桶以外的图形时，只改这里，调用点不动。
    readonly property string glyphName: icon === "minimize" ? "win-minimize"
                                      : icon === "close"    ? "win-close"
                                      : icon === "clear"    ? "action-clear"
                                      : icon === "plus"     ? "action-plus"
                                      : ""

    implicitWidth: theme.iconBtnHitSize
    implicitHeight: theme.iconBtnHitSize

    // 图标颜色：禁用 < 危险态悬停 < 普通悬停 < 常态
    readonly property color iconColor: !control.enabled ? theme.inkTertiary
                                      : (control.dangerHover && control.hovered) ? theme.closeHover
                                      : control.hovered ? theme.inkPrimary
                                      : theme.inkSecondary

    // 圆底：危险态优先，其次按下/悬停
    readonly property color bgColor: !control.enabled ? "transparent"
                                    : (control.dangerHover && control.hovered) ? theme.closeHoverSoft
                                    : control.pressed ? theme.pressOverlay
                                    : control.hovered ? theme.hoverOverlay
                                    : "transparent"

    // ---- 圆形悬停底 ----
    Rectangle {
        anchors.centerIn: parent
        width: theme.iconBtnSize
        height: theme.iconBtnSize
        radius: width / 2
        color: control.bgColor
        Behavior on color { ColorAnimation { duration: theme.animFast } }

        // ---- 图标字形（T-917 改用图标字体）----
        // 这里原先是 11 个 Rectangle 拼线（垃圾桶 5 笔 + 关闭 2 笔 + 加减各 2 笔）。
        // 改字体的理由：手绘线在 26px 尺寸下靠手工调 x/y，改一次尺寸就得重排全部坐标；
        // 字体字形自带 1024 UPM 度量，改 size 一个数就整体缩放。
        IconGlyph {
            id: glyph
            anchors.centerIn: parent
            name: control.glyphName
            size: 16
            color: control.iconColor
        }
    }

    // ---- 交互 ----
    MouseArea {
        id: mouseArea
        anchors.fill: parent
        hoverEnabled: true
        cursorShape: control.enabled ? Qt.PointingHandCursor : Qt.ArrowCursor
        onClicked: control.clicked()
    }

    // ---- 键盘聚焦环（规范 §8.2：键盘用户必须看得见）----
    // 细线小按钮不叠外发光（会脏），改为在圆底外画一圈 1px 淡橙。
    Rectangle {
        anchors.centerIn: parent
        width: theme.iconBtnSize + 4
        height: theme.iconBtnSize + 4
        radius: width / 2
        color: "transparent"
        border.width: 1
        border.color: theme.accent
        opacity: 0.55
        visible: control.activeFocus
    }

    // 键盘操作：Enter / Space 触发（图标按钮不是 Button，要自己补）
    Keys.onPressed: {
        if (event.key === Qt.Key_Return || event.key === Qt.Key_Enter
                || event.key === Qt.Key_Space) {
            control.clicked()
            event.accepted = true
        }
    }
    focus: false
}