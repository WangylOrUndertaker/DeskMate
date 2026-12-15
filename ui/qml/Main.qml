import QtQuick 2.15
import QtQuick.Window 2.15

// DeskMate主窗口 = **只剩宠物本体**（T-280）。
// 职责：只负责宠物区的布局与交互转发，不含任何业务逻辑。
// 所有数据与行为来自 C++ 注入的 petEngine / petModel / petSettings。
//
// ── T-280 改了什么（用户 2026-12-14）─────────────────────────────────
// 用户原话："我觉得气泡应该是另一个单独的控件，不和宠物本体在一起，有点像 toast
// 提示"／"猫咪大小可以再小1/3"。
//
// 改之前：窗口 260×280，宠物只占顶部 110×110，下面 170px 是**常驻空白的气泡预留区**。
// 那个空白正是用户截图里宠物和气泡之间那一大段距离的来源——它不是间距没调好，
// 而是"气泡和宠物同窗"这个结构逼出来的：窗口必须按最高气泡预留高度，宠物就只能
// 贴在顶部，两者之间的空隙无法消除。
//
// 改之后：本窗口 = 纯宠物，尺寸就是 petSize（110 → 73）。气泡搬到 BubbleWindow.qml
// 独立成窗，由 C++ 贴在宠物旁边。**间距不再由布局决定，而是由摆放规则决定**——
// 结构上不可能再出现那种大空白。
Window {
    id: main

    // petEngine / petModel / petSettings 来自 C++ context property，此处不再声明
    // （声明 property var xxx: null 会覆盖 context 注入，导致子组件拿到 null！）

    // ---- 尺寸模型 ----
    // T-236（用户 2026-12-11）："设置页面大小切换这个功能砍掉，我们需要的尺寸就是
    // 最小的尺寸，再小一点" → 固定单一尺寸 110。
    // T-280（用户 2026-12-14）："猫咪大小可以再小1/3" → 110 × 2/3 ≈ 73。
    // 数值取 73 而非 74：用户说的是"小 1/3"，73 正好是 110 的 2/3 向下取整。
    readonly property real petSize: 73

    // 窗口 = 宠物区，一像素都不多。气泡不在这个窗口里。
    // 宠物形象四周留 6px：素材是 512×512 居中、四周有安全边距，
    // 但 73px 缩下来后硬边（耳朵尖、尾巴）容易贴窗，留一点余量避免视觉上被"切"。
    width: petSize + 12
    height: petSize + 12
    minimumWidth: width
    minimumHeight: height
    visible: true
    color: "transparent"
    flags: Qt.FramelessWindowHint | Qt.WindowStaysOnTopHint | Qt.Tool

    // 宠物区：铺满窗口（含 6px 余量）
    Item {
        id: petArea
        objectName: "petArea"   // 供 --selftest E10/E14 合成鼠标事件定位（拖拽、点击断言）
        anchors.fill: parent

        // T-215：由 Qt Quick 3D 代码猫改为逐帧图片驱动（PetView 内部自带帧时钟）。
        // 透明窗口下 PNG 自带阴影，无需相机/灯光/环境。
        PetView {
            anchors.fill: parent
        }
    }

    // T-282：右键菜单已搬出本窗口，独立成 PetMenu.qml（顶层窗口）。
    // 这里**不再内嵌 PetMenu**：内嵌时它是 Popup，可用空间被本窗口夹死
    // （85×85 装不下 5 项菜单，被裁成 2 项），且必然盖住宠物。
    // 现在右键只转发一次调用，菜单的创建、摆放、显隐全在 C++。

    // ---- 交互层 ----
    // 左键：按下/移动/松开全部转发给 C++（拖拽位移在 PetEngine 用屏幕坐标计算，T-906）
    // 右键：打开菜单
    // QML 不做任何位移计算——旧版在这里用 mouse.x/y 算 delta，窗口一动参考系就漂移，
    // 导致拖拽不跟手；现在视图层只转发事件（铁律 4：QML 零业务逻辑）。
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
                // T-282：菜单是独立窗口，不再 popup()。
                // 也**不**在这里调 beginDrag()：右键不该触发拖拽。
                if (petEngine) petEngine.toggleMenuWindow()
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