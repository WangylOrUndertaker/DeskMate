import QtQuick 2.15

// 圆形图标按钮（T-250 / UI 设计规范 §8.1「图标按钮」）。
//
// 用途：对话页工具栏（清空 / 最小化 / 关闭）、以及任何"只有一个图标"的操作。
// 为什么需要它：原来这三个位置用的是 Qt 原生 Button + 文字（"清空"、"—"、"✕"），
// 与旁边自绘的橙色按钮并存两套外观，用户评价"按钮很丑"。
//
// ⚠️ 图标为什么用 Rectangle 拼线，而【不是】QtQuick.Shapes：
//   我最初用 Shapes 画，自测直接报 "module QtQuick.Shapes is not installed"。
//   原因：部署目录 build-ninja/bin/QtQuick/ 下只有 Controls.2 / Layouts /
//   Templates.2 / Window.2 四个模块，**没有 Shapes**（按实际用到裁的）。
//   我当时只看到 Qt 安装目录里存在 Shapes 就以为能用——"文件存在"和
//   "运行时加载得到"是两件事。教训已记进 docs/DIRECTIVES.md D-44。
//   现改用若干 1.5px 细 Rectangle 拼装：零额外依赖，且在 26px 尺寸下
//   视觉上与矢量细线无差别（本来就只有横竖斜三笔）。
//
// 对外接口：
//   icon        —— "clear" | "minimize" | "close" | "plus"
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
    readonly property int lineWidth: 2   // 描线粗细（视觉 1.5px 在整数像素下取 2 更实）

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

        // ---- 图标区（14×14 视觉框，居中）----
        Item {
            anchors.centerIn: parent
            width: 14
            height: 14

            // ---------- 最小化：一条横线 ----------
            Rectangle {
                anchors.centerIn: parent
                width: 10
                height: control.lineWidth
                radius: height / 2
                color: control.iconColor
                visible: control.icon === "minimize"
            }

            // ---------- 关闭：两笔交叉斜线 ----------
            // 45° 斜线用 width 当长度、rotation 旋转；两条互成 90°
            Rectangle {
                anchors.centerIn: parent
                width: 11
                height: control.lineWidth
                radius: height / 2
                color: control.iconColor
                rotation: 45
                visible: control.icon === "close"
            }
            Rectangle {
                anchors.centerIn: parent
                width: 11
                height: control.lineWidth
                radius: height / 2
                color: control.iconColor
                rotation: -45
                visible: control.icon === "close"
            }

            // ---------- 清空：垃圾桶（盖 + 桶身两竖 + 底）----------
            // 桶盖（顶部横线）
            Rectangle {
                x: 1
                y: 3
                width: 12
                height: control.lineWidth
                radius: height / 2
                color: control.iconColor
                visible: control.icon === "clear"
            }
            // 提手（盖上方小凸起）
            Rectangle {
                x: 5
                y: 1
                width: 4
                height: control.lineWidth
                radius: height / 2
                color: control.iconColor
                visible: control.icon === "clear"
            }
            // 桶身左壁（略微内收，像梯形）
            Rectangle {
                x: 3
                y: 6
                width: control.lineWidth
                height: 8
                radius: width / 2
                color: control.iconColor
                visible: control.icon === "clear"
            }
            // 桶身右壁
            Rectangle {
                x: 9
                y: 6
                width: control.lineWidth
                height: 8
                radius: width / 2
                color: control.iconColor
                visible: control.icon === "clear"
            }
            // 桶底
            Rectangle {
                x: 3
                y: 12.5
                width: 8
                height: control.lineWidth
                radius: height / 2
                color: control.iconColor
                visible: control.icon === "clear"
            }

            // ---------- 加号：横 + 竖 ----------
            Rectangle {
                anchors.centerIn: parent
                width: 11
                height: control.lineWidth
                radius: height / 2
                color: control.iconColor
                visible: control.icon === "plus"
            }
            Rectangle {
                anchors.centerIn: parent
                width: control.lineWidth
                height: 11
                radius: width / 2
                color: control.iconColor
                visible: control.icon === "plus"
            }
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