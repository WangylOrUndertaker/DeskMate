import QtQuick 2.15

// 任务进度气泡（需求单 5.1/5.2）。
// 只读取 petEngine 提供的任务属性，无业务逻辑。
// 尺寸由自身 implicitWidth/Height 决定，外部（Main.qml）用 width 约束最大宽度（T-905）。
Item {
    id: bubble

    // petEngine 来自 C++ context property（全局注入），此处不再声明
    // （声明同名 property var 会遮蔽 context property，导致永远拿到 null）

    implicitWidth: contentRow.implicitWidth + 24
    implicitHeight: contentRow.implicitHeight + 16
    height: implicitHeight

    Rectangle {
        anchors.fill: parent
        radius: 10
        color: "#FFFFFF"
        border.color: "#E5E8EB"
        border.width: 1
    }

    // 气泡尾巴（旋转的小方块）
    Rectangle {
        width: 12; height: 12
        rotation: 45
        color: "#FFFFFF"
        border.color: "#E5E8EB"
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
                font.pixelSize: 12
                color: "#3B3F45"
                elide: Text.ElideRight
                // 标题最长 160px，超出省略，保证进度环不被挤出气泡
                width: Math.min(implicitWidth, 160)
            }
            Text {
                text: petEngine ? (petEngine.topTaskDetail || "") : ""
                font.pixelSize: 10
                color: "#8A9199"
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
                ctx.strokeStyle = "#E5E8EB";
                ctx.lineWidth = 4;
                ctx.beginPath();
                ctx.arc(cx, cy, r, 0, Math.PI * 2);
                ctx.stroke();
                // 进度弧
                ctx.strokeStyle = "#4A90D9";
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
