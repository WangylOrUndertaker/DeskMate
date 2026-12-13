import QtQuick 2.15

// 任务进度气泡（需求单 5.1/5.2）。
// 只读取 petEngine 提供的任务属性，无业务逻辑。
// 尺寸由自身 implicitWidth/Height 决定，外部（Main.qml）用 width 约束最大宽度（T-905）。
//
// T-250：按 UI 设计规范 §9.4 改令牌（原来 8 处硬编码色值）：
//   · 底 cardBg、描边 borderCard、圆角 radiusCard
//   · 字阶归并 12→13、10→11（规范 §3 只有 5 级，12 与 13 分不出来）
//   · 尾巴与主体同时改描边宽度——只改主体会让尾巴边线粗细不一，接缝处看着断裂
Item {
    id: bubble

    ThemeTokens { id: theme }

    // petEngine 来自 C++ context property（全局注入），此处不再声明
    // （声明同名 property var 会遮蔽 context property，导致永远拿到 null）

    implicitWidth: contentRow.implicitWidth + 24
    implicitHeight: contentRow.implicitHeight + 16
    height: implicitHeight

    // 2px 硬投影（规范 §9.4：气泡贴纸感，但只用硬色块）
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
        color: theme.surfaceCard
        border.color: theme.borderCard
        border.width: theme.borderWidthCard
    }

    // 气泡尾巴（旋转的小方块）
    // 必须与主体用**相同**的 border.width / border.color，否则两者接缝处会露出
    // 一条粗细不一的线（T-250 之前主体 1px、尾巴也只有 1px，恰好一致才没暴露；
    // 一旦将来单独加粗主体而忘了尾巴，接缝立刻显形）。
    Rectangle {
        width: 12; height: 12
        rotation: 45
        color: theme.surfaceCard
        border.color: theme.borderCard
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
                text: petEngine ? petEngine.topTaskName : ""
                font.pixelSize: theme.fontBodySpec
                color: theme.inkPrimary
                elide: Text.ElideRight
                // 标题最长 160px，超出省略，保证进度环不被挤出气泡
                width: Math.min(implicitWidth, 160)
            }
            Text {
                text: petEngine ? (petEngine.topTaskDetail || "") : ""
                font.pixelSize: theme.fontCaptionSpec
                color: theme.inkSecondary
                elide: Text.ElideRight
                width: Math.min(implicitWidth, 160)
                visible: text.length > 0
            }
        }

        // 进度环
        Canvas {
            id: ring
            width: 34; height: 34

            Component.onCompleted: requestPaint()

            onPaint: {
                var ctx = getContext("2d");
                var pct = (petEngine ? petEngine.topTaskPercent : 0) / 100;
                var cx = width / 2;
                var cy = height / 2;
                var r = 14;
                ctx.reset();
                // 背景环
                ctx.strokeStyle = theme.borderCard;
                ctx.lineWidth = 4;
                ctx.beginPath();
                ctx.arc(cx, cy, r, 0, Math.PI * 2);
                ctx.stroke();
                // 进度弧（品牌橙，与其余 UI 同一色系；原来是孤立的蓝色 #4A90D9）
                ctx.strokeStyle = theme.accent;
                ctx.beginPath();
                ctx.arc(cx, cy, r, -Math.PI / 2, -Math.PI / 2 + Math.PI * 2 * pct);
                ctx.stroke();
            }

            Connections {
                target: petEngine
                function onTaskStateChanged() { ring.requestPaint() }
            }
        }
    }
}