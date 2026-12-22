import QtQuick 2.15
import QtQuick.Controls 2.15

// 统一滚动容器（D-90 / T-973）——所有可滚动页面的唯一入口。
//
// ── T-999（D-116）分页/窗口化配合 ──────────────────────────────────────
// 聊天消息历史现在最多 500 条但初始只渲染最近 30 条（ConversationExtension.visibleMessages）。
// 页面滚到 nearTop（≤120px）时向 C++ loadOlder() 扩一页 25 条，扩完用
// compensateContentDelta() 把 contentY 按"内容高度差"补回去，原来看的内容不动。
// ⚠ 仍然不是"懒创建 delegate"：delegate 数量由页面给的窗口决定（最多 ~30+页长），
// 不会因 FIFO 估算高度漂移——那是上上任 AI 五次返修的老坑（见下）。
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

    // ── T-999（D-116）：靠近顶部 / 前置加载锚点补偿 ──────────────────────
    // nearTop：距顶 ≤ 阈值（分页加载更早历史用）；只读，滚动逻辑仍在 Flickable。
    property real nearTopThreshold: 120
    readonly property bool nearTop: flick.contentY <= nearTopThreshold
    // 滚动条实际透明度（0=不可见）：C++ scroll-state 诊断读它证明「有滚动条」。
    // 滚动条是 Flickable.ScrollBar.vertical 附加属性，AppScrollBar 暴露 thumbOpacity。
    readonly property real thumbOpacity:
        flick.ScrollBar.vertical ? flick.ScrollBar.vertical.thumbOpacity : 0.0
    // 前置加载视口锚点（T-999）：内容前置（prepend）后 contentHeight 变大，
    // 调用方在插入前 beginPrependAnchor() 记下离底距离、插入后 endPrependAnchor()
    // 把 contentY 按"新高度 - 旧离底距离"补回去，原来看的内容仍在原处。
    property real _anchorFromBottom: 0
    function beginPrependAnchor() {
        _anchorFromBottom = Math.max(0, flick.contentHeight - flick.height - flick.contentY)
    }
    function endPrependAnchor() {
        var target = Math.max(0, flick.contentHeight - flick.height - _anchorFromBottom)
        flick.contentY = target
        // 同步内部高度基线，避免 onContentHeightChanged 的补偿与本次锚点补偿叠加。
        flick.lastContentHeight = flick.contentHeight
    }
    // 预留：按内容高度差直接改 contentY（视口内容不动）。
    function compensateContentDelta(beforeHeight) {
        var delta = flick.contentHeight - beforeHeight
        if (delta !== 0)
            flick.contentY = Math.max(0, flick.contentY + delta)
    }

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

    // ── T-916（D-117）：按行下标滚动（页内搜索定位用）────────────────────
    // itemAt(index)：Column 立即创建全部子项，children 顺序 == 行顺序（无懒创建）。
    function itemAt(i) {
        if (i < 0 || i >= col.children.length)
            return null
        return col.children[i]
    }
    // 把第 i 行滚到视口内（尽量置顶一点，让命中行上方也能看到上下文）；
    // 返回是否成功（下标越界/行不存在返回 false）。同步高度基线，防高度变化补偿叠加。
    function scrollToIndex(i) {
        var it = itemAt(i)
        if (!it)
            return false
        var target = Math.max(0, Math.min(it.y - 8, flick.contentHeight - flick.height))
        flick.contentY = Math.max(0, target)
        flick.lastContentHeight = flick.contentHeight
        return true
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
            if (delta > 0) {
                // T-999：贴底页的判据不再要求 lastContentHeight > 0——
                // 清空对话后内容高度归零再灌入新消息（0→N）时，用户就在底部，
                // 应直接贴到最新；旧判据会卡在 contentY=0（顶部）。
                if (root.stickToBottom && atBottomBefore()) {
                    // 贴底跟随：仅当用户本就在底部时，内容长高才把视图带到最新。
                    // 用户上翻读历史（不在底部）→ 不碰 contentY，不打扰（D-88/D-90）。
                    contentY = Math.max(0, now - height)
                } else if (!root.stickToBottom && lastContentHeight > 0) {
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
