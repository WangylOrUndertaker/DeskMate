import QtQuick 2.15

// 提示图标（T-257）：一个小圆圈里一个 "i"，hover 时由宿主面板弹出说明气泡。
//
// 为什么需要它（用户 2026-12-13 原话）：
//   "我们设置页面有很多文字注释嘛，这种方式有没有优化空间，比如添加一个图标，
//    我hover上去就可以直接显示注释信息"
//   设置页原有 9 条常驻说明文字，最长 47 字，把卡片撑得很高，而且真正需要看的时候
//   已经读完了——常驻说明的实际效果是"每次都挡在眼前"，而不是"需要时能看到"。
//
// 为什么不用 QtQuick.Controls 的 ToolTip：
//   ① 它在 window 的 Overlay 层渲染，而本项目的窗口是"透明窗口 + 内缩 5px 的圆角外壳"
//      （T-251）。ToolTip 相对整个 window 定位，可能落到外壳圆角外被裁掉；
//   ② ToolTip 的 Basic 样式外观与软贴纸语言（同色系深描边 + 2px 硬投影）不兼容，
//      要全部重写 background/contentItem——那还不如自己画一个。
//   所以气泡由宿主面板统一绘制（见 SettingsPanel 的 hintBubble），本文件只负责"图标 + 悬停信号"。
//
// 为什么不用 Button 派生：
//   Controls 的 Button 属性是 FINAL，派生时要小心不能重名（规范 §10.3，T-250 踩过）。
//   这里用最朴素的 Item + MouseArea，零继承风险。
//
// 交互边界：**只在 hover 时出提示，不响应点击**。
//   提示气泡一旦能点开，就会有"点开了怎么关"的问题（再点一次？点空白处？Esc？），
//   而设置页已有足够多的可点元素。hover 是零成本的：鼠标离开就消失，无状态残留。
Item {
    id: control

    ThemeTokens { id: theme }

    // 要显示的说明文字。空串表示没有说明（图标仍显示，但不弹气泡）。
    property string hint: ""

    // 宿主面板（SettingsPanel）。由调用点显式传，不做隐式作用域查找——
    // Positioner/Repeater 里的隐式查找不可靠（T-239 教训）。
    property var host: null

    signal hoverEntered()
    signal hoverExited()

    implicitWidth: 14
    implicitHeight: 14

    // T-917：字形本身就是一个"圆圈 + i"（设计稿的 hint-info），
    // 所以不再需要"画圆环 + 填字符 i"两步。原实现还有个隐性问题：
    // 圆环 border 1px + 内部 14px 字符，两者居中基准不同，字会看着偏。
    // objectName 后缀 "Glyph" 保留——虽当前没有断言引用它，
    // 但它是这个文件唯一可被自测定位的锚点，删了以后想加断言就没抓手。
    IconGlyph {
        id: ring
        objectName: control.objectName + "Glyph"
        // 不用 anchors.fill：IconGlyph 内部 width 绑定 size，两者同时给会冲突。
        // 这里本来就只要 14×14 居中，直接给尺寸更明确。
        anchors.centerIn: parent
        name: "hint-info"
        size: 14
        color: mouse.containsMouse ? theme.accent : theme.inkTertiary
        Behavior on color { ColorAnimation { duration: theme.animFast } }
    }

    MouseArea {
        id: mouse
        anchors.fill: parent
        hoverEnabled: true
        // 帮助语义的光标：问号。不用手型——手型表示"可以点，会跳转"，
        // 这里点了什么都不发生，用错光标比没有光标更误导。
        cursorShape: Qt.WhatsThisCursor
        // 命中区域稍放大：14px 的圆太小，鼠标要精准对上去才出提示，
        // 实际使用中会让人觉得"时灵时不灵"。外扩 6px 手感立刻正常。
        anchors.margins: -6
        onEntered: {
            if (control.hint.length === 0)
                return
            control.hoverEntered()
            if (control.host && control.host.showHint)
                control.host.showHint(control.hint, control)
        }
        onExited: {
            control.hoverExited()
            if (control.host && control.host.hideHint)
                control.host.hideHint(control)
        }
    }
}
