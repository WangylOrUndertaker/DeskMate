import QtQuick 2.15
import QtQuick.Controls 2.15

// 统一滚动容器（D-90 / T-973）——所有可滚动页面的唯一入口。
//
// ── 为什么是 Flickable + Column，而不是 ListView ──────────────────────
// 此前四页各用一套（ListView / Flickable / ScrollView），聊天页还用
// ListView 的 delegate 懒创建：contentHeight 在创建过程中是估算值、不断变化，
// 于是"算一个贴底位置写进去"的瞬间对、布局一跑就作废——上一任 AI 五次返修
// 全死在这（交接文档 §6）。Column **立即创建全部子项**，contentHeight 一次到位、
// 不再变化，scrollToBottom() = contentHeight - height 恒对，问题从定义上消失。
// 代价是长列表不做复用；当前消息/待办/功能条目都是几十条量级，完全可接受。
//
// ── 统一规则（新增页面自动继承，R9 门禁强制走本组件）──────────────────
//   · 滚动条：AppScrollBar（规范 §9.5：6px/圆角/令牌色/按需显隐/悬浮）。
//   · 边界：StopAtBounds，到边即停，不回弹（四页一致手感）。
//   · 滚轮：交给 Flickable 原生处理（带像素级平滑/惯性）。
//     **禁止** WheelHandler / 定时器抢 contentY——那是"弹来弹去/卡死"的根源（D-88）。
//   · 内容增高保持视口：内容异步长高时按 delta 补偿 contentY，用户看到的绝对位置不漂移
//     （设置页飞书卡片异步加载、待办新增等场景）；贴底时跟随。
//
// ── 用法 ──────────────────────────────────────────────────────────────
//   ScrollArea {
//       anchors.fill: parent
//       spacing: 12
//       // 子项直接丢进来（default property），宽度用 parent.width
//       Rectangle { width: parent.width; height: 60; ... }
//   }
//   聊天页：stickToBottom: true + 发送/进页/回复结束时调 scrollToBottom()。
Item {
    id: root

    // 子项进 Column。用 alias 暴露 data，页面写法与裸 Column 一致。
    default property alias content: col.data
    // 子项间距（聊天 12 / 待办 8 / 功能 10 / 设置 16，各页按需给）。
    property alias spacing: col.spacing
    // 内容左右内边距（滚动条悬浮不占位，这里给内容留呼吸）。
    property real horizontalPadding: 0

    // 贴底跟随（聊天用）：内容增高且用户本就在底部 → 自动贴底；
    // 用户上翻读历史 → 不碰 contentY（不打扰）。默认 false（设置/待办/功能不跟随）。
    property bool stickToBottom: false

    // 只读暴露滚动状态，供页面/测试读（不暴露 Flickable 本体，避免页面乱改 contentY）。
    readonly property real contentY: flick.contentY
    readonly property real contentHeight: flick.contentHeight
    readonly property real viewportHeight: flick.height
    readonly property bool atBottom: flick.contentY >= flick.contentHeight - flick.height - 1
    readonly property bool scrollable: flick.contentHeight > flick.height

    // 置底/置顶：高度稳定（Column 立即创建），算式恒对。
    function scrollToBottom() {
        flick.contentY = Math.max(0, flick.contentHeight - flick.height)
    }
    function scrollToTop() {
        flick.contentY = 0
    }
    // 测试用：把视图滚到指定 contentY（模拟用户滚动，夹到合法范围）。
    // 仅供 verify_scroll_reply.py 复现"回复后滚动是否被程序抢占"。
    function scrollToForTest(y) {
        flick.contentY = Math.max(0, Math.min(y, flick.contentHeight - flick.height))
    }

    Flickable {
        id: flick
        anchors.fill: parent
        clip: true
        contentWidth: width
        contentHeight: col.implicitHeight
        boundsBehavior: Flickable.StopAtBounds
        // 内容装得下就不拦截滚轮（与分类栏旧行为一致）。
        interactive: contentHeight > height

        ScrollBar.vertical: AppScrollBar {}

        // ── 内容增高保持视口（统一行为，取代各页手写补偿）──────────────
        // Flickable 在 contentHeight 增大时会按比例把 contentY 往下带，
        // 用户滚到顶后内容再长高就被"推下去"（设置页实测 0.148/0.125 漂移）。
        // 这里按像素 delta 补偿回去，保住用户当前看到的绝对位置；
        // 贴底（stickToBottom 且本就在底部）时改为跟随到最新。
        property real lastContentHeight: 0
        onContentHeightChanged: {
            var now = contentHeight
            var delta = now - lastContentHeight
            if (lastContentHeight > 0 && delta > 0) {
                if (root.stickToBottom && atBottomBefore()) {
                    // 贴底跟随：仅当用户本就在底部时，内容长高才把视图带到最新。
                    // 用户上翻读历史（不在底部）→ 不碰 contentY，不打扰（D-88/D-90）。
                    contentY = Math.max(0, now - height)
                } else if (!root.stickToBottom) {
                    // 非跟随页：保住绝对位置，不被内容长高推走。
                    contentY = Math.max(0, contentY - delta)
                }
                // stickToBottom 但用户不在底部（读历史）：不碰 contentY，不打扰。
            }
            lastContentHeight = now
        }
        // 补偿前的"是否在底部"判据（用补偿前的 contentY 算，避免自指）。
        function atBottomBefore() {
            return contentY >= lastContentHeight - height - 1
        }

        Column {
            id: col
            width: flick.width - root.horizontalPadding * 2
            x: root.horizontalPadding
            spacing: 12
        }
    }
}
