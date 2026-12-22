import QtQuick 2.15

// 图标字形的唯一渲染入口（T-917）。
//
// ## 为什么要做成一个组件，而不是每处各写一个 Text
//
// 项目原先的图标有三类实现，散在 8 个文件里：
//   · emoji / 字符顶替（导航栏 💬☑▦⚙、待办删除 ×、退出 ⏻）——字体一换就变样，
//     而且不同机器上渲染出来的形状不一样
//   · `Rectangle` 手拼（IconButton 的最小化/关闭/清空/加号）——每根线都靠
//     width + rotation 写死
//   · 完全没有图标（发送按钮只有文字「发送」、功能页 4 个分类纯文字）
//
// 统一到 IconGlyph 之后，**染色、尺寸、基线三件事只有一处实现**。
// 各调用点只关心"我要哪个语义图标、多大、什么颜色"。
//
// ## 为什么用字体而不是 SVG / PNG
//
// 打包时主动裁掉了 SVG 支持（tools/dev/build-installer.ps1 删 Qt5Svg*.dll、
// qsvgreenderer），所以运行时渲染不出 SVG。PNG 要染色得叠 ColorOverlay
// （ShaderEffect，多一层 GPU 且深色主题下发灰）。
// **图标字体是唯一"矢量 + 零成本染色 + 不增加依赖"的路**：
// `Text { color: ... }` 就是全部染色代码，与项目原有写法一模一样。
//
// ## 码点表（与 ui/assets/fonts/deskmate-icons.ttf 严格对应）
//
// 字体 U+E900–U+E918 连续 25 个字形。**这张表是唯一事实源**，
// 改字形顺序必须同时改这里，否则图标会串位（而串位看起来"只是图标变了个样"，
// 不会报错——这类静默错误已经在本项目出现过多次）。
//
// | 语义            | 码点     | | 语义             | 码点     |
// |-----------------|----------|-|------------------|----------|
// | nav-chat        | U+E900   | | action-jump-bottom| U+E90B  |
// | nav-todo        | U+E901   | | hint-info         | U+E90C  |
// | nav-features    | U+E902   | | cat-reminder      | U+E90D  |
// | nav-settings    | U+E903   | | cat-web           | U+E90E  |
// | nav-quit        | U+E904   | | cat-feishu        | U+E90F  |
// | win-minimize    | U+E905   | | cat-ai            | U+E910  |
// | win-close       | U+E906   | | brand-mark        | U+E911  |
// | action-clear    | U+E907   | | search            | U+E912  |
// | action-plus     | U+E908   | | calendar          | U+E913  |
// | action-delete   | U+E909   | | doc               | U+E914  |
// | action-send     | U+E90A   | | image             | U+E915  |
// |                 |          | | retry             | U+E916  |
// |                 |          | | help              | U+E917  |
// |                 |          | | more              | U+E918  |
//
// ## 字体加载
//
// FontLoader 指向 qrc（ui/assets/assets.qrc）。字体注册是**进程级**的，
// 但要等 FontLoader 加载完才能用，所以有 ready 判断——未就绪时先不显示，
// 而不是显示成豆腐块（□）。豆腐块最坏的地方是它看起来像"字体没装"，
// 而实际只是时序问题，排查方向会被带偏。
//
// 用法：
//   IconGlyph { name: "nav-chat"; size: 24; color: theme.inkPrimary }
//   IconGlyph { name: "win-close"; size: 16; color: theme.closeHover }

Item {
    id: root

    ThemeTokens { id: theme }

    // ---- 对外接口 ----
    property string name: ""
    property int size: 24
    // 默认用令牌而不是写死 #000000（UI 规范 R1：颜色必须来自 ThemeTokens）。
    // 虽然当前所有调用点都显式传色，但"所有调用点都传"不是理由——
    // 漏传时应当是主题里正确的墨色，而不是纯黑（纯黑比正文还重，会盖过文字）。
    property color color: theme.inkPrimary
    // 视觉重心微调：字体基线不等于几何中心，图标字重偏上，
    // 这里允许调用点按需下移 1px（默认 0，多数场景不需要）
    property int offsetY: 0

    readonly property bool ready: fontLoader.status === FontLoader.Ready
    // 字形可用性：名字不在表里时**明确报错到控制台**，而不是画个空白。
    // 空白图标在现场看起来像"没渲染出来"，而实际是名字拼错了。
    readonly property string glyph: {
        if (!ready)
            return ""
        var cp = root.codepoint()
        if (cp === "")
            console.warn(tr.id("#000022"), name,
                         tr.id("#000023"))
        return cp
    }

    implicitWidth: size
    implicitHeight: size
    // ⚠ width/height 必须绑到 size，不能只给 implicitWidth：
    // Row / Column / Flow 这些 Positioner **只按 width/height 排布，不读 implicit**，
    // 而 Item 默认 width=0 → 整个图标被压成 0×0、**不报任何警告**，
    // 表现就是"图标没显示"。（T-917 在功能页分类页签上真踩过。）
    //
    // 代价：**调用点不许再用 anchors.fill / anchors.*Width 去撑它**——
    // 锚点与显式 width 同时给，QML 会告警且锚点胜出、size 失效。
    // 需要占满父项时改传 size（例如 size: parent.width），或把父项尺寸给它。
    width: size
    height: size

    function codepoint() {
        switch (name) {
        case "nav-chat":           return "\ue900"
        case "nav-todo":           return "\ue901"
        case "nav-features":       return "\ue902"
        case "nav-settings":       return "\ue903"
        case "nav-quit":           return "\ue904"
        case "win-minimize":       return "\ue905"
        case "win-close":          return "\ue906"
        case "action-clear":       return "\ue907"
        case "action-plus":        return "\ue908"
        case "action-delete":      return "\ue909"
        case "action-send":        return "\ue90a"
        case "action-jump-bottom": return "\ue90b"
        case "hint-info":          return "\ue90c"
        case "cat-reminder":       return "\ue90d"
        case "cat-web":            return "\ue90e"
        case "cat-feishu":         return "\ue90f"
        case "cat-ai":             return "\ue910"
        case "brand-mark":         return "\ue911"
        case "search":             return "\ue912"
        case "calendar":           return "\ue913"
        case "doc":                return "\ue914"
        case "image":              return "\ue915"
        case "retry":              return "\ue916"
        case "help":               return "\ue917"
        case "more":               return "\ue918"
        default:                   return ""
        }
    }

    FontLoader {
        id: fontLoader
        source: "qrc:/assets/fonts/deskmate-icons.ttf"
    }

    Text {
        anchors.centerIn: parent
        anchors.verticalCenterOffset: root.offsetY
        text: root.glyph
        visible: root.ready && root.glyph !== ""
        font.family: fontLoader.name
        // pixelSize 取整数：图标字体在整数尺寸下笔画最实，
        // 非整数（如 23.5）会让 1.5 单位的描边摊到两行像素上，看起来发灰。
        font.pixelSize: root.size
        color: root.color
        // 关闭文本渲染的 hinting 干扰：图标是图形，不是字
        renderType: Text.NativeRendering
        horizontalAlignment: Text.AlignHCenter
        verticalAlignment: Text.AlignVCenter
    }
}