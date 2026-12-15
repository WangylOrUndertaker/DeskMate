import QtQuick 2.15

// 首启引导气泡（需求单 10.1）。
// 三步引导：认识DeskMate -> 了解互动 -> 知道如何打开设置。
// "开始使用"点击后调用 C++ 标记引导完成；具体状态由 petSettings.onboardingDone 决定。
//
// T-250：按 UI 设计规范 §9.4 全部改用令牌（原来 6 处硬编码色值 + 1 个原生 Button）：
//   · 底色 cardBg、描边 1.5px borderCard、圆角 radiusCard、2px 硬投影
//   · 字阶归并到 14/13（原 14/12，12→13 见规范 §3）
//   · 按钮换 PetPrimaryButton（R3：禁止原生 Button）
Item {
    id: onboarding

    ThemeTokens { id: theme }

    // 显隐由外部（Main.qml）依据 petSettings.onboardingDone 控制
    property int step: 0

    readonly property var steps: [
        { title: "你好，我是DeskMate", body: "我会悬浮在你的桌面上，陪你工作、提醒你任务进度。" },
        { title: "和我互动", body: "点击我会有反应，按住可以拖动我的位置。" },
        { title: "右键打开菜单", body: "右键点我可以打开对话、设置和退出；大小和皮肤都在设置里调。" }
    ]

    // 尺寸由自身 implicitWidth/Height 决定，外部（Main.qml）用 width 约束最大宽度（T-905）。
    // 正文固定 200px 换行，整体不会超过气泡区宽度。
    implicitWidth: content.implicitWidth + 32
    implicitHeight: content.implicitHeight + 28
    height: implicitHeight

    // 2px 硬投影（规范 §9.4：气泡要贴纸感，但只允许硬色块）
    Rectangle {
        anchors.fill: bubbleBody
        anchors.leftMargin: theme.shadowOffsetSticker
        anchors.topMargin: theme.shadowOffsetSticker
        radius: theme.radiusCardSpec
        color: theme.shadowSticker
    }

    Rectangle {
        id: bubbleBody
        anchors.fill: parent
        radius: theme.radiusCardSpec
        color: theme.surfaceCard
        border.width: theme.borderWidthCard
        border.color: theme.borderCard
    }

    Column {
        id: content
        anchors.centerIn: parent
        spacing: 8

        Text {
            text: onboarding.steps[onboarding.step].title
            font.pixelSize: theme.fontSectionSpec
            font.bold: true
            color: theme.inkPrimary
        }
        Text {
            text: onboarding.steps[onboarding.step].body
            font.pixelSize: theme.fontBodySpec
            color: theme.inkSecondary
            width: 200
            wrapMode: Text.Wrap
            lineHeight: theme.lineHeightBody
        }

        Row {
            spacing: 8
            Repeater {
                model: onboarding.steps.length
                Rectangle {
                    width: 8; height: 8; radius: width / 2
                    color: index === onboarding.step ? theme.accent : theme.borderCard
                    // 当前步的圆点用橙色 + 略放大，弱视也能分辨（规范 §2.4 不只靠颜色）
                    scale: index === onboarding.step ? 1.15 : 1.0
                }
            }
        }

        // T-250（R3）：原生 Button 换成主按钮。引导气泡里"下一步"是唯一主操作。
        PetPrimaryButton {
            text: onboarding.step < onboarding.steps.length - 1 ? "下一步" : "开始使用"
            implicitHeight: theme.controlHeightSm
            height: theme.controlHeightSm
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