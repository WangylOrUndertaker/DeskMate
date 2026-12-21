import QtQuick 2.15

// 主题令牌（需求单 9.1/9.2；T-216 扩充为设计系统；T-250 对齐 UI 设计规范 v1.0）
//
// 【唯一视觉事实源】docs/design/UI-DESIGN-SPEC.md（软贴纸 Soft Sticker）。
// 本文件是该规范在代码里的【执行副本】，两者冲突时以规范为准，并应同步修这里。
// QML 内禁止散落魔法色值（规范硬规则 R1）与魔法字号（R2）。
//
// 旧令牌全部原样保留（ChatPanel / SettingsPanel / 三种气泡在用），新令牌供规范版界面使用。
// 改值的地方都标了「v1.0 改」，便于回溯是规范带来的变化。
QtObject {
    id: theme

    // ---- 品牌色 ----
    readonly property color brandOrange: "#E8833A"
    readonly property color brandBlue: "#4A90D9"
    readonly property color brandGreen: "#7BB661"

    // ---- 功能色 ----
    readonly property color success: "#5BA469"
    readonly property color warning: "#C98A2B"
    readonly property color error: "#D0605B"

    // ---- 中性色（旧）----
    readonly property color textPrimary: "#3B3F45"
    readonly property color textSecondary: "#8A9199"
    readonly property color surface: "#FFFFFF"
    readonly property color surfaceDark: "#3B3F45"
    readonly property color divider: "#E5E8EB"

    // ---- 气泡 ----
    readonly property color bubbleBackground: "#FFFFFF"
    readonly property color bubbleBorder: "#E5E8EB"

    // ---- 字号（旧）----
    readonly property int fontCaption: 11
    readonly property int fontBody: 13
    readonly property int fontTitle: 15

    // ---- 圆角与尺寸（旧）----
    readonly property int radiusSmall: 6
    readonly property int radiusMedium: 10
    readonly property int radiusLarge: 16

    // ============================================================
    // T-216 现代化设计系统（设置页使用）
    // ============================================================

    // 层级背景：窗口浅灰底 + 白色卡片
    readonly property color windowBg: "#F2F3F5"
    readonly property color cardBg: "#FFFFFF"
    readonly property color cardBorder: "#ECEEF1"

    // 三级文字
    readonly property color textTertiary: "#A8AEB6"
    readonly property color textOnAccent: "#FFFFFF"

    // 主强调色（开关打开、主按钮、选中描边、聚焦边框）
    readonly property color accent: "#E8833A"
    readonly property color accentHover: "#F0924B"
    readonly property color accentPressed: "#D4722B"
    readonly property color accentSoft: "#FBEADE"

    // T-967：消息文本的拖选高亮底色。
    // 为什么必须做成令牌而不是直接写色值：R1 禁止 QML 出现颜色字面量，
    // 而 TextEdit 的 selectionColor 没有默认值可继承（不设就是未定义色）。
    // 取主强调色的淡版，与气泡底色（accentSoft 用于用户气泡）相比更淡一档，
    // 保证"选中区域"在两种气泡上都看得出边界。
    readonly property color selectionBg: "#F5D2B8"

    // 输入控件
    readonly property color fieldBg: "#F7F8FA"
    readonly property color fieldBgReadOnly: "#F0F2F5"
    readonly property color fieldBorder: "#DDE1E6"
    readonly property color fieldBorderFocus: "#E8833A"
    readonly property color fieldText: "#2F343A"
    readonly property color fieldPlaceholder: "#A8AEB6"

    // 开关
    readonly property color trackOn: "#E8833A"
    readonly property color trackOff: "#CDD2D9"
    readonly property color knob: "#FFFFFF"
    // T-256：滑块内描边。原本直接写在 ToggleSwitch 里当魔数（`#00000012`），
    // 规范 §9.2 要求这个内描边，但"规范要求"不等于"允许 QML 里出现色值字面量"——
    // R1 的判据是"UI 配色必须集中在一处"，不是"哪些魔数算合法"。
    // 归到令牌后 R1 可以做成零例外的硬门禁（不再需要例外清单）。
    readonly property color knobBorder: "#00000012"

    // 次级 / 危险按钮
    readonly property color btnSecondaryBg: "#FFFFFF"
    readonly property color btnSecondaryBorder: "#D8DCE1"
    readonly property color btnSecondaryText: "#4A5058"
    readonly property color btnDangerText: "#C0504B"
    readonly property color btnDangerBorder: "#E6C2BF"

    // 状态提示底色/文字
    readonly property color hintInfoBg: "#F4F6F9"
    readonly property color hintInfoText: "#5A6472"
    readonly property color hintWarnBg: "#FBF1DE"
    readonly property color hintWarnText: "#8A6427"
    readonly property color hintOkBg: "#EAF4EC"
    readonly property color hintOkText: "#4B7C55"
    readonly property color hintErrorBg: "#FBEAE9"
    readonly property color hintErrorText: "#A9443F"

    // 拖放区
    readonly property color dropBg: "#FAF8F5"
    readonly property color dropBorder: "#C9C3BA"
    readonly property color dropBorderActive: "#E8833A"
    readonly property color dropText: "#6B7280"

    // ---- 间距节奏 ----
    readonly property int spaceXs: 4
    readonly property int spaceSm: 8
    readonly property int spaceMd: 12
    readonly property int spaceLg: 16
    readonly property int spaceXl: 20
    readonly property int cardPadding: 16
    readonly property int cardGap: 14

    // ---- 控件尺寸 ----
    readonly property int controlHeight: 36
    readonly property int fieldHeight: 36
    readonly property int switchW: 42
    readonly property int switchH: 25

    // ---- 排版层级 ----
    readonly property int fontPageTitle: 19
    readonly property int fontSection: 14
    readonly property int fontOption: 13
    readonly property int fontHint: 11

    // ============================================================
    // T-250：UI 设计规范 v1.0（软贴纸 Soft Sticker）执行副本
    // 规范 §2 色彩 / §3 字阶 / §4 圆角 / §5 尺寸 / §8 按钮
    // 以下是规范版界面（对话页样板起）使用的令牌。
    // ============================================================

    // ---- 表面三层（规范 §2.1）----
    // v1.0 改：窗口底从冷灰 #F2F3F5 改回暖白 #F5F3EF。
    // 原因：宠物是暖橙色，冷灰底上的橙显脏——这是"看着怪"的一部分（规范 §0）。
    readonly property color surfaceWindow: "#F5F3EF"
    readonly property color surfaceCard: "#FFFFFF"
    readonly property color surfaceSunken: "#EFECE6"

    // ---- 描边（规范 §2.2）----
    // 铁律：描边不用黑色，用同色系压暗；宽度随控件尺寸递减。
    readonly property color borderWindow: "#D8D2C8"
    readonly property color borderCard: "#E4DFD6"
    readonly property color borderField: "#D6D0C6"
    readonly property color borderControl: "#C9C2B6"
    readonly property color borderOnAccent: "#C4661F"
    readonly property color borderFocus: "#E8833A"

    // 描边宽度。Qt 的 Rectangle.border.width 是 int（不支持 1.5），
    // 且是【内描边】→ 会吃掉内容区，故尺寸一律按视觉总尺寸标定（规范 §5.2）。
    readonly property int borderWidthWindow: 1
    readonly property int borderWidthCard: 1
    readonly property int borderWidthControl: 1

    // ---- 语义色成对（规范 §2.4）----
    readonly property color hintInfoSurface: "#F2F0EC"
    readonly property color hintWarnBorder: "#EBD9B4"
    readonly property color hintOkBorder: "#C6DFCB"
    readonly property color hintErrorBorder: "#EDC9C6"
    readonly property color hintInfoBorder: "#DFDAD2"

    // ---- 规范版文字（规范 §2.5，带暖调的深灰，不是纯黑）----
    // v1.0 修正：这三级的对比度已按 WCAG AA 实测标定（底色 #F5F3EF）。
    // 初版 inkSecondary/#7A736A 只有 4.22:1、inkTertiary/#A8A199 只有 2.30:1，
    // 两者都在暖白底上"看着脏、读不出"——真实截图核对时才发现（规范 §2.5 已补表）。
    readonly property color inkPrimary: "#3A3630"     // 10.83:1
    readonly property color inkSecondary: "#6E675E"   //  5.03:1（原 4.22，未过 AA）
    readonly property color inkTertiary: "#8C8579"    //  3.30:1（原 2.30，几乎看不见）

    // ---- 贴纸投影（规范铁律 2：2px 位移硬色块，不用模糊）----
    // 为什么不用 QtGraphicalEffects：未随安装包部署（build-installer.ps1 瘦身白名单），
    // 且每帧离屏渲染对常驻窗口不划算。硬投影零依赖，且更像贴纸。
    readonly property color shadowWindow: "#0000000E"
    readonly property color shadowSticker: "#0000000F"
    readonly property int shadowOffsetWindow: 3
    readonly property int shadowOffsetSticker: 2

    // ---- 交互态叠色（规范 §8.2）----
    readonly property color hoverOverlay: "#0000000F"
    readonly property color pressOverlay: "#0000001A"
    readonly property color btnSecondaryHover: "#FBFAF7"
    readonly property color btnSecondaryPressed: "#F2EFE9"
    readonly property color btnDisabledBg: "#E8E4DC"
    readonly property color closeHover: "#E5484D"
    readonly property color closeHoverSoft: "#E5484D26"

    // ---- 圆角（规范 §4，按层级不按心情）----
    readonly property int radiusWindow: 12
    readonly property int radiusCardSpec: 10
    readonly property int radiusControlSpec: 8
    readonly property int radiusPillSpec: 999

    // ---- 间距（规范 §5.1，4 的倍数）----
    // v1.0 改：卡片间距 14 → 20。14 与 16 肉眼看不出差别，20 才让分组感明确。
    readonly property int cardGapSpec: 20

    // ---- 控件尺寸（规范 §5.2）----
    readonly property int controlHeightSm: 28
    readonly property int iconBtnSize: 26
    readonly property int iconBtnHitSize: 28

    // ---- 字阶（规范 §3，只有 5 级）----
    readonly property int fontMicro: 10
    readonly property int fontCaptionSpec: 11
    readonly property int fontBodySpec: 13
    readonly property int fontSectionSpec: 14
    readonly property int fontPageTitleSpec: 19

    // 行高（规范 §3）
    readonly property real lineHeightBody: 1.45
    readonly property real lineHeightBubble: 1.35

    // ---- 动画时长（规范 §8.2 / §10.2）----
    readonly property int animFast: 120
    readonly property int animNormal: 160

    // ---- 滚动条（规范 §9.5；D-90 统一 AppScrollBar 唯一用色处）----
    // 6px 宽、圆角 width/2、悬浮不占布局。常态淡、悬停/拖动加深。
    // 为什么做成令牌：R1 禁止 QML 色值字面量，滚动条颜色必须集中在此。
    readonly property color scrollThumb: "#00000024"
    readonly property color scrollThumbHover: "#0000003D"
    readonly property int scrollBarWidth: 6

    // ---- Markdown / 富文本消息令牌（T-996 / D-113）----
    // 模型回复的 Markdown 渲染由 integration/MarkdownRender.{h,cpp} 纯函数产出
    // 受控 HTML；颜色/字号不写死在 C++，由对话页把这里的令牌组装成主题对象传入。
    // 这样"唯一视觉事实源"仍是本文件：改主题只改这里，不动渲染逻辑。
    // 色值均与暖白体系（surfaceCard/ink/border）同色系，不是冷灰。
    readonly property color mdLink: "#2F6FB0"          // 链接色（白底对比度 ≥ 4.5:1）
    readonly property color mdCodeBg: "#F0EDE7"        // 代码块整卡底色
    readonly property color mdCodeText: "#3A3630"      // 代码块文字
    readonly property color mdInlineCodeBg: "#F1EEE8"  // 行内代码底色
    readonly property color mdInlineCodeText: "#5A4A3C" // 行内代码文字
    readonly property color mdQuoteText: "#6E675E"     // 引用文字
    readonly property color mdQuoteBg: "#F3F1EC"       // 引用整卡底色
    readonly property color mdTableBorder: "#D8D2C8"   // 表格边框
    readonly property color mdTableHeadBg: "#F0EDE7"   // 表头底色
    readonly property color mdRule: "#D8D2C8"          // 分割线
    readonly property int mdHeadingMaxPx: 18           // 一级标题字号上限（h1=18 … h6=正文字号）

    // ---- 皮肤色（T-279 起已移除）----
    // 这三个令牌原本是宠物调色板在 QML 侧的镜像，唯一用途是给设置页的皮肤色块
    // 上色（不让色块写魔数）。T-279 删除皮肤选择后色块不存在了，
    // 令牌也就没有使用者——按「删干净、不留死配置」一并移除。
    //
    // 宠物本身的配色不在这里，也不该在这里：唯一事实源是
    // features/pet/PetModel.cpp 的 kSkins 表，由 C++ 经 petModel.bodyColor 等
    // 属性暴露给 QML。原来那份镜像正是"两处维护同一事实"的来源，现已消除。

    // ---- 宠物兜底色：已删除（T-288）----
    // 这里原有 petFallbackBody / Belly / Accent / Scarf 四个令牌（T-256），
    // 用途是 PetView 在 petModel 尚未注入时有个可画的颜色。
    // T-288 删除 PetView 与 PetModel 后，**四个令牌零使用者**——
    // 实测全仓 grep 只有定义处，没有任何引用。
    // 按「删干净、不留死配置」一并移除：留着会让人以为还有宠物视图在读它们。
    //
    // 顺带纠正上一版注释里的一处事实错误：它写"宠物配色唯一事实源是
    // PetModel.cpp 的 kSkins 表"——那个文件已不存在了。当前产品没有宠物，
    // 也就没有宠物配色这回事。
}