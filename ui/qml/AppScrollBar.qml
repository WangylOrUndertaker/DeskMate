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
    // 装不下时常态淡显，悬停/拖动加深——不常驻一条抢眼的灰条，但要让用户
    // 一眼看出"这页还能滚"。
    policy: ScrollBar.AsNeeded
    // 悬浮在内容上，不占布局宽度（规范 §9.5）。
    // ScrollBar 默认就是 overlay 模式，这里不额外占位。
    // T-999（D-116）：开启悬停检测——原来没开 hoverEnabled，bar.hovered 恒 false，
    // 加上 idle 时 bar.active 也是 false，opacity 判据恒 0，滚动条整条看不见。
    hoverEnabled: true

    // T-999：供 C++ 诊断（scroll-state）读取当前滚动条实际透明度。
    readonly property real thumbOpacity: contentItem ? contentItem.opacity : 0.0

    contentItem: Rectangle {
        objectName: bar.objectName.length > 0 ? bar.objectName + "Thumb" : ""
        implicitWidth: theme.scrollBarWidth
        implicitHeight: theme.scrollBarWidth
        radius: width / 2
        color: bar.pressed || bar.hovered ? theme.scrollThumbHover : theme.scrollThumb
        // 显隐逻辑（T-999 / D-116）：
        //   · size >= 1（内容装得下，不需要滚）→ 隐藏
        //   · 推着/悬停/滚动中 → 1.0（加深反馈）
        //   · 其余可滚状态 → 0.55 淡显，让用户知道这里能滚
        // 原判据 `policy===AlwaysOn || active` 在 AsNeeded 空闲态恒 0，
        // 于是"页面有滚动条"这个能力实际上从来没显示过。
        opacity: bar.size >= 1.0 || !bar.visible ? 0.0
                 : (bar.pressed || bar.hovered || bar.active ? 1.0 : 0.55)
        Behavior on opacity { NumberAnimation { duration: theme.animFast } }
        Behavior on color { ColorAnimation { duration: theme.animFast } }
    }
}
