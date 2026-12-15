import QtQuick 2.15
import QtQuick.Window 2.15

// 气泡窗口（T-280）：把三种气泡从宠物窗里搬出来，独立成一个 toast 式小窗。
//
// 用户原话（2026-12-14）："我觉得气泡应该是另一个单独的控件，不和宠物本体在一起，
// 有点像 toast 提示"。
//
// ── 为什么必须是独立窗口，而不是"在同一个窗口里把气泡挪近一点" ──────────
// 改之前气泡和宠物同窗，窗口高度 = 宠物 110 + 气泡预留区 170 = 280。
// 那 170px 是**按最高气泡（引导气泡）预留的常驻空间**，没气泡时它就是一片透明。
// 结果：宠物在顶部，气泡垂直居中于下方 170px 区，两者之间必然隔着一大段空白。
// 这段空白不是间距参数写错了，而是"同窗 + 按最高气泡预留"这个结构决定的——
// 只要还同窗，无论怎么调 anchors 都无法消除（用户截图里那段距离就是它）。
//
// 独立成窗后，气泡自身高度就是窗口高度（无预留），宠物窗也只剩宠物本体，
// 两者的距离改由 C++ 的摆放规则决定，可以做到紧贴。
//
// ── 尺寸与位置 ─────────────────────────────────────────────────
//   · 尺寸：由内容决定（width/height 绑定 implicit），窗口 = 气泡本身，无空白。
//   · 位置：**C++ 管**（PetEngine::layoutBubbleWindows）。理由是这个位置依赖
//     宠物窗的屏幕位置、屏幕可用区域、气泡自身尺寸三方，且要跟随拖拽实时更新——
//     在 QML 里做会变成第二份坐标计算，与 PetEngine 的 clampToScreen 打架。
//     铁律 4：QML 零业务逻辑，只负责画。
//
// ── 为什么要三个都保留在同一个窗口里 ─────────────────────────────
// 三种气泡互斥显示（优先级：引导 > 提醒 > 任务进度），同一时刻最多一个可见。
// 因此一个窗口装三个、谁可见谁撑开窗口就够，不需要开三个窗口。
Window {
    id: bubbleWindow

    // 三种气泡的可见性判定，与改之前 Main.qml 的规则逐条一致（搬过来，不改语义）
    // 提醒优先于任务进度；引导优先于两者。
    readonly property bool onboardingVisible: petSettings && !petSettings.onboardingDone
    readonly property bool reminderVisible: petEngine && petEngine.reminderTitle.length > 0
    readonly property bool taskVisible: !reminderVisible && !onboardingVisible
                                        && petEngine && petEngine.hasRunningTasks

    // 谁可见谁决定窗口尺寸；都没有时窗口高度为 0（C++ 侧会同时隐藏窗口）
    readonly property Item activeBubble: onboardingVisible ? onboardingBubble
                                        : (reminderVisible ? reminderBubble
                                                           : (taskVisible ? taskBubble : null))

    // 气泡最大宽度：320px。
    // 改之前这个上限是 Main.qml 的 `Math.max(petSize, 260) - 16 = 244`——那个数被
    // petSize 绑架了（"气泡不能比宠物区宽"），而现在两者已不同窗，没有理由再牵连。
    // 取 320：提醒气泡含"标题 + 正文 + 知道了按钮"三件，244 会把正文挤到频繁 elide；
    // 320 能在 1080p 上留足边距，也远小于任何屏幕宽度，不会撑爆。
    readonly property real bubbleMaxWidth: 320

    // T-281：气泡是否摆在宠物**上方**（触底翻转时）。由 C++ 在 layoutBubbleWindow
    // 里通过 setProperty 写入，QML 只读。默认 false = 摆在下方 = 尾巴朝上。
    // 用属性而不是让 QML 自己算：摆放结果是 C++ 的，QML 再算一遍必然与它不一致。
    property bool bubbleAbovePet: false

    // 宽度只能在这里算一次（单向：气泡 implicitWidth → 窗口 width）。
    // **不能**再让子项的 width 绑回窗口宽度——那会构成循环引用
    // （子项 implicitWidth 受自身 width 影响 → 窗口 width 又读它），
    // QML 检测到环后直接放弃整条绑定，窗口静默退回 Qt 默认的 160×160。
    // 这正是本文件第一版的实际故障：窗口 160×160、气泡缩在左上角、
    // 下方留一大片透明——**gapToPet 还是 5，数字全对**，只有真图能看出来。
    //
    // 修正方式：子项不设 width（保持 implicit），窗口宽度取 min(implicit, 上限)，
    // 再让子项用 fillWidth 跟随窗口。宽度上限靠 BubbleWindow 自己的裁剪保证。
    width: activeBubble ? Math.min(activeBubble.implicitWidth, bubbleMaxWidth) : 0
    height: activeBubble ? activeBubble.implicitHeight : 0

    // 无气泡时**必须把窗口藏掉**，不能只把宽高设成 0。
    // Qt 不接受 0 尺寸的窗口：绑定求值为 0 时它不报错、也不变成 0，
    // 而是套用默认的 160×160 —— 于是桌面上凭空多出一块 160×160 的透明方块，
    // 里面只有左上角一个缩小到 160 里的气泡，下方一大片空白。
    // 这个故障极隐蔽：statusJson 的 gapToPet 读的是窗口几何，**数字全对**，
    // E26 全部通过，只有真图能看出来（本轮实际踩到）。
    // 因此正确做法是 visible:false 让它整个不出现，尺寸是多少都无所谓。
    //
    // 尺寸仍给出非零下限，避免某些平台上"0 尺寸窗口"触发额外告警；
    // 它不参与可见性判断。
    minimumWidth: 1
    minimumHeight: 1

color: "transparent"
    flags: Qt.FramelessWindowHint | Qt.WindowStaysOnTopHint | Qt.Tool
    // 不用 Qt.ToolTip：那会让窗口跟随鼠标、且抢不到正常的置顶层级行为。
    // 用与宠物窗同一套 flags，保证它和宠物在同一个置顶层级。

    visible: activeBubble !== null



    // ---- 三种气泡互斥显示 ----
    // 只让 activeBubble 参与尺寸计算：它用 implicit 撑开窗口；
    // 另外两个 visible:false 的不参与布局，也不会互相挤压。
    // 不用 anchors.fill: parent —— 那会让「隐式尺寸→窗口尺寸」这条链路绕成环
    // （父窗口尺寸又来自子项），QML 会报 binding loop。
    ProgressBubble {
        id: taskBubble
        visible: bubbleWindow.taskVisible
        x: 0
        y: 0
    }

    ReminderBubble {
        id: reminderBubble
        visible: bubbleWindow.reminderVisible
        x: 0
        y: 0
        // T-288：数据与动作由宿主注入（宠物路径注入 petEngine）。
        // 不在这里写 petEngine 兜底：写成 `petEngine ? ... : ""` 会让
        // 外壳路径下静默显示空卡片，而不是在加载期就暴露"没接线"。
        title: petEngine ? petEngine.reminderTitle : ""
        body: petEngine ? petEngine.reminderBody : ""
        onDismissed: if (petEngine) petEngine.dismissReminder()
        onCompleted: if (petEngine) petEngine.completeReminder()
        // T-281：尾巴要指着宠物。气泡在宠物**下方**时尾巴朝上（默认），
        // 触底翻到上方时朝下。朝向由 C++ 决定（它才知道摆放结果），
        // QML 只负责画——铁律 4。
        pointingUp: bubbleWindow.bubbleAbovePet === false
    }

    OnboardingBubble {
        id: onboardingBubble
        visible: bubbleWindow.onboardingVisible
        x: 0
        y: 0
    }
}