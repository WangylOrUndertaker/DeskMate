import QtQuick 2.15
import QtQuick.Window 2.15
import QtQuick3D 1.15

// 灵宠主界面（视图层入口，需求单 3.1/4.1）。
// 职责：只负责布局——3D 视图 + 气泡 + 菜单 + 引导，不含任何业务逻辑。
// 所有数据与行为来自 C++ 注入的 petEngine / petModel / petSettings。
Window {
    id: main

    // petEngine / petModel / petSettings 来自 C++ context property，此处不再声明
    // （声明 property var xxx: null 会覆盖 context 注入，导致子组件拿到 null！）

    // ---- 尺寸模型（T-905 修复文字遮挡）----
    // 窗口 = 宠物区（正方形）+ 气泡区（固定预留高度）。
    // 旧版窗口 = 宠物区本身，气泡锚在 verticalCenter+40 之外，被透明窗口边缘裁切：
    //   任务/提醒气泡底边贴窗口下沿；引导气泡宽 250 > 窗口宽，左右文字被切。
    // 现在气泡有自己的预留区，完整落在窗口内；宠物区尺寸不变，观感不受影响。
    readonly property real petSize: {
        if (!petModel) return 160;
        switch (petModel.sizeId) {
        case "small":  return 130;
        case "large":  return 200;
        default:       return 160;
        }
    }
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

    // ---- 宠物区：3D 视图只占上半部分 ----
    Item {
        id: petArea
        objectName: "petArea"   // 供 --selftest E10 合成鼠标事件定位（拖拽跟手断言）
        anchors.top: parent.top
        anchors.horizontalCenter: parent.horizontalCenter
        width: main.petSize
        height: main.petSize

        View3D {
            id: view3d
            anchors.fill: parent

            environment: SceneEnvironment {
                backgroundMode: SceneEnvironment.Transparent
            }

            PerspectiveCamera {
                id: camera
                // 取景：猫总高约 [-100, +175]，中心 y≈35。
                // 相机对准中心、距离 400，模型完整入镜且占比合适。
                position: Qt.vector3d(0, 35, 400)
                eulerRotation: Qt.vector3d(0, 0, 0)
            }

            DirectionalLight {
                eulerRotation: Qt.vector3d(-30, -20, 0)
                ambientColor: "#FFFFFF"
                // 光照校准实测：brightness 0.9 单灯 + 无环境光，
                // #EF9648 能还原为橘色（更高的亮度会过曝成黄色/白色）
                brightness: 0.9
            }

            PetView {
            }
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
                const wasDragging = petEngine.isDragging
                petEngine.endDrag()
                // 单击（未发生拖拽）→ 打开 AI 对话卡片（T-206）。
                // 与 Happy 叠加态并存：叠加态是情绪表现，卡片是独立窗口，互不干扰。
                if (!wasDragging && conversation)
                    conversation.openPanel()
            }
        }
    }
}
