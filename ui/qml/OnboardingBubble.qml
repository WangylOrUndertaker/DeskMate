import QtQuick 2.15
import QtQuick.Controls 2.15

// 首启引导气泡（需求单 10.1）。
// 三步引导：认识灵宠 -> 了解互动 -> 知道如何打开设置。
// “开始使用”点击后调用 C++ 标记引导完成；具体状态由 petSettings.onboardingDone 决定。
Item {
    id: onboarding


    // 显隐由外部（Main.qml）依据 petSettings.onboardingDone 控制
    property int step: 0

    readonly property var steps: [
        { title: "你好，我是灵宠", body: "我会悬浮在你的桌面上，陪你工作、提醒你任务进度。" },
        { title: "和我互动", body: "点击我会有反应，按住可以拖动我的位置。" },
        { title: "右键打开菜单", body: "右键点我可以打开对话、设置和退出；大小和皮肤都在设置里调。" }
    ]

    // 尺寸由自身 implicitWidth/Height 决定，外部（Main.qml）用 width 约束最大宽度（T-905）。
    // 正文固定 200px 换行，整体不会超过气泡区宽度。
    implicitWidth: content.implicitWidth + 32
    implicitHeight: content.implicitHeight + 28
    height: implicitHeight

    Rectangle {
        anchors.fill: parent
        radius: 12
        color: "#FFFFFF"
        border.color: "#E5E8EB"
    }

    Column {
        id: content
        anchors.centerIn: parent
        spacing: 8

        Text {
            text: onboarding.steps[onboarding.step].title
            font.pixelSize: 14
            font.bold: true
            color: "#3B3F45"
        }
        Text {
            text: onboarding.steps[onboarding.step].body
            font.pixelSize: 12
            color: "#8A9199"
            width: 200
            wrapMode: Text.Wrap
        }

        Row {
            spacing: 8
            Repeater {
                model: onboarding.steps.length
                Rectangle {
                    width: 8; height: 8; radius: 4
                    color: index === onboarding.step ? "#E8833A" : "#E5E8EB"
                }
            }
        }

        Button {
            text: onboarding.step < onboarding.steps.length - 1 ? "下一步" : "开始使用"
            onClicked: {
                if (onboarding.step < onboarding.steps.length - 1) {
                    onboarding.step += 1
                } else if (petSettings) {
                    petSettings.setOnboardingDone(true)
                }
            }
        }
    }
}
