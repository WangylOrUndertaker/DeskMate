import QtQuick 2.15
import QtQuick.Controls 2.15

// 统一滚动条（D-90 / T-973；UI-DESIGN-SPEC §9.5 的唯一执行组件）。
//
// 为什么必须共享：此前四页各用一套滚动条——分类栏是系统默认粗滚动条
//（8px+、带箭头、不可染色），其余页面干脆没有滚动条。规范 §9.5 要求
// 6px 宽、圆角、令牌色、悬浮不占布局、按需显隐。把这些写进一个组件，
// 所有 ScrollArea 挂同一个，样式才可能真正一致，新增页面也自动继承。
//
// 用法：ScrollBar.vertical: AppScrollBar {}（ScrollArea 已内置，页面无需再写）。
ScrollBar {
    id: bar

    ThemeTokens { id: theme }

    // 按需显隐：内容装得下时不画（ScrollArea 用 policy 控制），
    // 装不下时滚动/悬停才出现——不常驻一条灰条占视觉。
    policy: ScrollBar.AsNeeded
    // 悬浮在内容上，不占布局宽度（规范 §9.5）。
    // ScrollBar 默认就是 overlay 模式，这里不额外占位。

    contentItem: Rectangle {
        implicitWidth: theme.scrollBarWidth
        implicitHeight: theme.scrollBarWidth
        radius: width / 2
        color: bar.pressed || bar.hovered ? theme.scrollThumbHover : theme.scrollThumb
        // 显隐淡入淡出，避免"突然冒出一条"。
        opacity: bar.policy === ScrollBar.AlwaysOn || bar.active ? 1.0 : 0.0
        Behavior on opacity { NumberAnimation { duration: theme.animFast } }
        Behavior on color { ColorAnimation { duration: theme.animFast } }
    }
}
