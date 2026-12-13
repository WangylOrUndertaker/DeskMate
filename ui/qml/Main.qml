import QtQuick 2.15
import QtQuick.Window 2.15

// 灵宠主界面（视图层入口，需求单 3.1/4.1）。
// 职责：只负责布局——2D 逐帧宠物 + 气泡 + 菜单 + 引导，不含任何业务逻辑。
// 所有数据与行为来自 C++ 注入的 petEngine / petModel / petSettings。
Window {
    id: main

    // petEngine / petModel / petSettings 来自 C++ context property，此处不再声明
    // （声明 property var xxx: null 会覆盖 context 注入，导致子组件拿到 null！）

    // ---- 尺寸模型（T-905 修复文字遮挡 / T-236 固定为单一尺寸）----
    // 窗口 = 宠物区（正方形）+ 气泡区（固定预留高度）。
    // 旧版气泡锚在宠物区之外，被透明窗口边缘裁切；现在气泡有自己的预留区。
    //
    // T-236（用户 2026-12-11）："设置页面大小切换这个功能砍掉，我们需要的尺寸就是
    // 最小的尺寸，再小一点"。故删除三档切换，固定一个尺寸；
    // 数值取原来的 "small"(130) 再缩小到 110 —— 这是用户明确要求的"再小一点"。
    readonly property real petSize: 110
    // 气泡区：按最高的气泡（引导气泡 ≈ 160）预留，其余气泡垂直居中于此区
    readonly property real bubbleAreaHeight: 170
    // 气泡最大宽度：留 8px 两侧内边距，防止贴边裁切
    readonly property real bubbleMaxWidth: Math.max(petSize, 260) - 16

    width: Math.max(petSize, 260)
    height: petSize + bubbleAreaHeight
    minimumWidth: width
    minimumHeight: height
    visible: true
    color: "transparent"
    flags: Qt.FramelessWindowHint | Qt.WindowStaysOnTopHint | Qt.Tool

    // 首启引导显隐（纯 UI 状态；完成标记由 petSettings 持久化）
    readonly property bool onboardingVisible: petSettings && !petSettings.onboardingDone
    // 当前是否有提醒气泡显示（任务气泡据此让位，T-901）
    readonly property bool reminderVisible: petEngine && petEngine.reminderTitle.length > 0

    onWidthChanged: {
        // 尺寸变化时保持宠物区中心不动（避免切换大小后位置漂移）。
        // 水平：宠物区始终居中，宽度变化量平分到两侧，这里把窗口左移一半差值。
        // 由 C++ 侧记录的位置在恢复时生效，这里不做持久化。
    }

    // ---- 宠物区：2D 逐帧形象只占上半部分 ----
    Item {
        id: petArea
        objectName: "petArea"   // 供 --selftest E10 合成鼠标事件定位（拖拽跟手断言）
        anchors.top: parent.top
        anchors.horizontalCenter: parent.horizontalCenter
        width: main.petSize
        height: main.petSize

        // T-215：由 Qt Quick 3D 代码猫改为逐帧图片驱动（PetView 内部自带帧时钟）。
        // 透明窗口下 PNG 自带阴影，无需相机/灯光/环境。
        PetView {
            anchors.fill: parent
        }
    }

    // ---- 气泡区：宠物下方预留区域，三种气泡互斥地显示于此 ----
    Item {
        id: bubbleArea
        anchors.top: petArea.bottom
        anchors.left: parent.left
        anchors.right: parent.right
        height: main.bubbleAreaHeight

        // 任务进度气泡：提醒气泡可见时让位
        ProgressBubble {
            id: taskBubble
            anchors.centerIn: parent
            width: Math.min(implicitWidth, main.bubbleMaxWidth)
            visible: !main.reminderVisible && !main.onboardingVisible
                     && petEngine && petEngine.hasRunningTasks
        }

        // 到点提醒气泡（REQ-204）：优先级高于任务气泡
        ReminderBubble {
            id: reminderBubble
            anchors.centerIn: parent
            width: Math.min(implicitWidth, main.bubbleMaxWidth)
            visible: main.reminderVisible
        }

        // 首启引导：显示时优先于其他两种气泡
        OnboardingBubble {
            id: onboardingBubble
            anchors.centerIn: parent
            width: Math.min(implicitWidth, main.bubbleMaxWidth)
            visible: main.onboardingVisible
        }
    }

    // ---- 右键菜单 ----
    PetMenu {
        id: contextMenu
    }

    // ---- 交互层 ----
    // 左键：按下/移动/松开全部转发给 C++（拖拽位移在 PetEngine 用屏幕坐标计算，T-906）
    // 右键：打开菜单
    // QML 不做任何位移计算——旧版在这里用 mouse.x/y 算 delta，窗口一动参考系就漂移，
    // 导致拖拽不跟手；现在视图层只转发事件（铁律 4：QML 零业务逻辑）。
    // 只有落在宠物区内的按下才触发拖拽/点击，气泡区的点击留给按钮。
    MouseArea {
        id: petMouseArea
        objectName: "petMouseArea"
        anchors.fill: petArea
        acceptedButtons: Qt.LeftButton | Qt.RightButton

        // T-256（R4）：可拖拽元素必须有光标提示。
        // 这里不用手型：手型表达"可点击跳转"，而宠物是"可拖动的实体"，
        // 四个方向箭头才对应"能拖"。与设置页页头拖动区（settingsTitleDrag）保持同一语义。
        cursorShape: Qt.SizeAllCursor

        onPressed: function(mouse) {
            if (mouse.button === Qt.RightButton) {
                contextMenu.popup()
                return
            }
            if (petEngine) {
                petEngine.beginDrag()
                petEngine.simulateClickInteraction()
            }
        }
        onPositionChanged: {
            if (pressed && petEngine) petEngine.moveDrag()
        }
        onReleased: {
            if (petEngine) {
                petEngine.endDrag()
                // T-213：单击宠物**不再**弹出对话卡片（用户反馈太容易误触）。
                // 打开对话改由右键菜单"打开对话"触发；点击只保留情绪反应。
            }
        }
    }
}
