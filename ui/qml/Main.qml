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

    // 尺寸档位 -> 窗口边长（模型本身也会缩放，窗口随之调整避免留白/裁切）
    // 2026-12-09 按用户要求整体缩至原 2/3：190/240/300 -> 130/160/200
    readonly property real windowSize: {
        if (!petModel) return 160;
        switch (petModel.sizeId) {
        case "small":  return 130;
        case "large":  return 200;
        default:       return 160;
        }
    }

    width: windowSize
    height: windowSize
    minimumWidth: windowSize
    minimumHeight: windowSize
    visible: true
    color: "transparent"
    flags: Qt.FramelessWindowHint | Qt.WindowStaysOnTopHint | Qt.Tool

    // 首启引导显隐（纯 UI 状态；完成标记由 petSettings 持久化）
    readonly property bool onboardingVisible: petSettings && !petSettings.onboardingDone

    onWindowSizeChanged: {
        // 尺寸变化时保持窗口中心不动（避免切换大小后位置漂移）
        // 由 C++ 侧记录的位置在恢复时生效，这里不做持久化
    }

    // ---- 3D 视图 ----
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

    // ---- 任务进度气泡（显示在宠物下方，窗口内可见；
    //      注意：透明窗口会裁切超出窗口的内容，气泡不能锚在窗口外）----
    // 提醒气泡可见时任务气泡让位（两者锚定同一位置，同帧出现会重叠——T-901）
    ProgressBubble {
        anchors.horizontalCenter: parent.horizontalCenter
        anchors.top: parent.verticalCenter
        anchors.topMargin: 40
        visible: (!petEngine || !petEngine.reminderTitle || petEngine.reminderTitle.length === 0)
                 && petEngine && petEngine.hasRunningTasks
    }

    // ---- 到点提醒气泡（REQ-204）：与任务气泡同位，优先级更高 ----
    ReminderBubble {
        anchors.horizontalCenter: parent.horizontalCenter
        anchors.top: parent.verticalCenter
        anchors.topMargin: 40
    }

    // ---- 首启引导（同样显示在窗口内下方，不遮挡宠物脸部）----
    OnboardingBubble {
        visible: main.onboardingVisible
        anchors.horizontalCenter: parent.horizontalCenter
        anchors.top: parent.verticalCenter
        anchors.topMargin: 40
    }

    // ---- 右键菜单 ----
    PetMenu {
        id: contextMenu
    }

    // ---- 交互层 ----
    // 左键：按下记录偏移，移动时拖动窗口（视图层只转发，行为在 C++）
    // 右键：打开菜单
    MouseArea {
        anchors.fill: parent
        acceptedButtons: Qt.LeftButton | Qt.RightButton

        property point pressPos: Qt.point(0, 0)
        property bool dragging: false
        property point pressWinPos: Qt.point(0, 0)

        onPressed: function(mouse) {
            if (mouse.button === Qt.RightButton) {
                contextMenu.popup()
                return;
            }
            pressPos = Qt.point(mouse.x, mouse.y)
            pressWinPos = Qt.point(main.x, main.y)
            dragging = false
            if (petEngine) petEngine.simulateClickInteraction()
        }
        onPositionChanged: function(mouse) {
            const dx = mouse.x - pressPos.x
            const dy = mouse.y - pressPos.y
            if (Math.abs(dx) + Math.abs(dy) > 4)
                dragging = true
            if (dragging) {
                main.x = pressWinPos.x + dx
                main.y = pressWinPos.y + dy
            }
        }
        onReleased: {
            if (dragging && petSettings) {
                petSettings.setPetPosition(Qt.point(main.x, main.y))
            }
        }
        onClicked: function(mouse) {
            if (mouse.button === Qt.RightButton)
                contextMenu.popup()
        }
    }
}
