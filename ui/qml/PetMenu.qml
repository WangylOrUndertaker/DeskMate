import QtQuick 2.15
import QtQuick.Window 2.15

// 宠物右键菜单（T-282 重构为独立窗口）。
//
// ── 为什么必须改成独立窗口 ────────────────────────────────────
// 用户原话（2026-12-14）："点击宠物后，弹出右键菜单，右键菜单没办法一个页面
// 展示完全，另外，弹出菜单时，把宠物遮挡了，以后这种弹窗能不能做成独立窗口啊，
// 或者其他形式，不要遮挡或者公用一个区域"，并附截图——菜单里只剩两项。
//
// 根因和 T-280 是同一类：`Menu` 是 Popup，**它的可用空间被父窗口夹死**。
// 宠物窗在 T-280 后只有 85×85（= 73 宠物 + 四周 6px），而菜单有 5 项
// （打开对话 / 查看功能 / 打开设置 / 分隔线 / 退出 DeskMate）。
// 5 项 + 分隔线约 150px 高，85px 的窗口装不下，于是被裁剪成截图里那两项。
//
// ── 为什么不是"把菜单挪个位置" ────────────────────────────────
// Popup 的尺寸上限由父窗口决定，不是由 x/y 决定。挪位置只能改变它出现在
// 窗口内的哪一角，装不下的项照样看不到。这与 T-280 那个"气泡与宠物之间
// 一大段空白"是同一个性质：**结构决定的，不是参数没调好**。
//
// ── 为什么也不改成系统原生菜单（QMenu）────────────────────────
// 原生菜单不受窗口尺寸限制，但字体、圆角、hover 色全跟随系统主题，
// 与产品的软贴纸风（暖白底 + 1px 描边 + 2px 硬投影）脱节。
// 用户要的是"别裁切、别遮挡"，不是"换成 Windows 风格"。独立窗口两件事都能满足。
//
// ── 摆放与显隐 ─────────────────────────────────────────────
// 位置由 C++ 决定（PetEngine::layoutMenuWindow）：它要知道宠物窗位置、
// 屏幕可用区域、菜单自身尺寸三方，且必须避开宠物本体。QML 只负责画（铁律 4）。
Window {
    id: menuWindow

    objectName: "petMenu"

    readonly property int padV: 6
    readonly property int menuWidth: 168

    // 高度按内容算，不写死：将来加/减菜单项时窗口自动跟随。
    // **Window 没有 implicitWidth/implicitHeight**——那是 Item / Popup 才有的属性。
    // 第一次迁移时照抄了 Popup 的写法，QML 直接拒绝加载整个文件
    // （Cannot assign to non-existent property "implicitHeight"），
    // 结果是右键菜单完全不出现，且因为我在 main.cpp 里把"加载失败"降级成告警，
    // 界面上没有任何提示——只有把错误写到文件里才看见。
    // 现在只用 width/height 绑定 contentColumn 的隐式高度，效果一样。
    width: menuWidth
    height: contentColumn.implicitHeight + padV * 2

    color: "transparent"
    flags: Qt.FramelessWindowHint | Qt.WindowStaysOnTopHint | Qt.Tool
    // 与气泡窗同一套 flags，保证和宠物在同一置顶层级。
    // **不用 Qt.Popup**：那会让它重新变回"依附父窗口的弹出层"，
    // 又回到被父窗口尺寸裁剪的老问题——这正是本任务要修的。
    // **不用 Qt.ToolTip**：那会跟随鼠标、抢不到正常置顶行为（T-280 同款教训）。

    // 显隐由 C++ 完全驱动（PetEngine::toggleMenuWindow / layoutMenuWindow）。
    // 这里**不写 visible: false**：写了之后 QML 的赋值会成为"单次求值"，
    // C++ 用 setVisible(true) 打开、QML 内部的 dismiss() 关闭，两条路都走 setVisible，
    // 不能有一条是绑定表达式——否则打开之后绑定立刻覆盖回来。
    // 初始不显示由 creation 时的 setVisible(false) 保证（见 attachMenuWindow）。

    ThemeTokens { id: theme }

    // 2px 硬投影（规范 §6：软贴纸风，投影是硬边、不加模糊）
    Rectangle {
        anchors.fill: panel
        anchors.leftMargin: theme.shadowOffsetSticker
        anchors.topMargin: theme.shadowOffsetSticker
        radius: theme.radiusCardSpec
        color: theme.shadowSticker
    }

    Rectangle {
        id: panel
        anchors.fill: parent
        radius: theme.radiusCardSpec
        color: theme.surfaceCard
        border.color: theme.borderCard
        border.width: theme.borderWidthCard
    }

    Column {
        id: contentColumn
        anchors.left: parent.left
        anchors.right: parent.right
        anchors.top: parent.top
        anchors.topMargin: padV

        // 菜单项组件：抽出来是为了 5 个项行为一致（悬停色、内边距、点击）。
        // 内联写 5 遍的话，"悬停色"这种细节迟早有一项写错。
        component MenuRow: Item {
            id: row
            width: parent.width
            height: 34

            property string label: ""
            signal activated()

            // 悬停底色：整行铺满，左右各留 4px 让圆角不顶到面板边缘
            Rectangle {
                anchors.fill: parent
                anchors.leftMargin: 4
                anchors.rightMargin: 4
                anchors.topMargin: 1
                anchors.bottomMargin: 1
                radius: theme.radiusControlSpec
                color: theme.surfaceWindow
                visible: rowMouse.containsMouse
            }

            Text {
                anchors.verticalCenter: parent.verticalCenter
                anchors.left: parent.left
                anchors.leftMargin: 14
                text: row.label
                font.pixelSize: theme.fontBodySpec
                color: theme.inkPrimary
            }

            MouseArea {
                id: rowMouse
                anchors.fill: parent
                hoverEnabled: true
                cursorShape: Qt.PointingHandCursor
                onClicked: row.activated()
            }
        }

        MenuRow {
            objectName: "menuOpenChat"
            label: "打开对话"
            onActivated: {
                if (conversation) conversation.openPanel()
                menuWindow.dismiss()
            }
        }
        // T-277 / REQ-277 / D-58：功能手册的入口。
        // 放在"打开设置"之前是刻意的：手册是"这软件能干什么"，设置是"怎么调我喜欢的"，
        // 新用户先看到的应该是前者。
        MenuRow {
            objectName: "menuOpenFeatures"
            label: "查看功能"
            onActivated: {
                if (petEngine) petEngine.openFeatures()
                menuWindow.dismiss()
            }
        }
        MenuRow {
            objectName: "menuOpenSettings"
            label: "打开设置"
            onActivated: {
                if (petEngine) petEngine.openSettings()
                menuWindow.dismiss()
            }
        }

        // 分隔线：1px 细线 + 上下留白，比 MenuSeparator 更可控
        Item {
            width: parent.width
            height: 9
            Rectangle {
                anchors.verticalCenter: parent.verticalCenter
                anchors.left: parent.left
                anchors.right: parent.right
                anchors.leftMargin: 10
                anchors.rightMargin: 10
                height: 1
                color: theme.borderCard
            }
        }

        MenuRow {
            objectName: "menuQuit"
            label: "退出 DeskMate"
            onActivated: {
                if (petEngine) petEngine.requestQuit()
                menuWindow.dismiss()
            }
        }
    }

    // ── 为什么删掉了 onActiveChanged（原来的"失焦即关"）────────────
    // 它**看起来**能满足"点别处就消失"，实际漏了最常见的几种情况：
    // 点桌面空白处、点宠物本体、点另一个同样置顶的无边框窗口——这些都不一定
    // 触发焦点转移，菜单就赖着不走（用户实测报告：「菜单不要常驻，比如我点击
    // 其他地方你就消失就好」）。"点了别处"是个**几何事实**，用坐标判定比用焦点可靠。
    // 现在由 PetEngine::eventFilter 接管，判据是"按下的位置是否落在菜单矩形外"。
    //
    // 收起菜单。
    //
    // **显隐的唯一真相在 C++**（铁律 4）：这里不再自己写 `visible = false`，
    // 而是调 petEngine.dismissMenuWindow()。原因：T-283 之前 QML 直接改 visible，
    // 与 C++ 的 setVisible 形成两条写路径，一旦原生窗口的真实可见状态与
    // Qt 认为的不一致（hideFromTaskbar 的 SW_SHOW 副作用就造成过这种错位），
    // 这两条路会互相掩盖，菜单就赖着不走。
    // 现在只有一个出口，C++ 里 setVisible(false) 的语义是确定的。
    function dismiss() {
        if (petEngine)
            petEngine.dismissMenuWindow()
        else
            visible = false
    }
}