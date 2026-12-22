# REQ-916 对话页体验修复与页内搜索（分页提示/切页不卡/更多搜索/工具20轮）

> 状态：已交付
> 优先级：P0（P0~P1000，分级规则见 [ROADMAP](../ROADMAP.md)）
> 来源：D-117（用户：上滑加载更早的提示太丑、太常驻；点对话切页前卡一下；要页内搜索（右上角更多按钮 + 独立窗口 + 日期查找 + 点击定位）；工具调用 5 轮太少改成 20 轮且撞上限时提示问是否继续；翻译文案要全部在 translate.json；截图纠错右上角改三点「更多」图标、菜单项文案改「搜索」）
> 对应任务：T-916（见 [TASKS](../TASKS.md)）

---

## 1. 背景与问题

用户反馈四类问题：① **加载更早消息的提示条一直挂在列表顶部**（「上滑加载更早的消息」/「加载中…」），未加载时也占位，视觉很丑；② **每次点「对话」切到对话页都会卡一下**，用户补充「把对话消息全部清除了，切换到对话就不卡了」→ 根因是切页重建 `ChatPage` 并全量渲染历史；③ 对话历史很长时**找不到之前说过的话**，需要页内搜索：右上角「更多」按钮 → 独立搜索窗口，支持关键词 + 起止日期，点结果定位到对应消息并高亮；④ **工具调用最多 5 轮**（`kMaxToolRounds = 5`）太少，很多多步查询做不完，用户要求改成 20 次，并在撞上限时给出提示问「是否继续」。另：用户截图纠错——信息栏右上角按钮应是**三点「更多」图标**（不是放大镜），菜单里唯一一项文案写「搜索」（不是「更多」），菜单项左侧搜索图标不改；还有「翻译文案不应该都放 translate.json 吗，怎么写在代码里头」。

## 2. 目标

① 加载提示**只在真正加载更早消息时出现**（滚动接近顶部触发加载才淡入显示，加载完/到最早即收起）；② 切页往返**不重建对话页**（草稿保留、实例恒 1）不再卡顿；③ 对话页右上角「更多」按钮（三点图标）→「搜索」菜单项 → 独立搜索窗口（关键词 + 起始/结束日期，全量历史搜索，摘要与时间），点击结果关闭窗口并定位高亮 + 滚动到对应行；④ 工具循环上限 20 轮，撞上限暂停并显示提示条（「已调用工具 20 次…是否继续」），可继续（保留上下文与已读结果）或停止（直呈已得结果）；⑤ 界面文案全部走 `ui/assets/translate.json`（QML 零中文正文、禁 `qsTr(`），新增/修改文案均入表。

## 3. 用户故事

- 作为用户，我希望对话页顶部不要常驻一个「加载更早消息」的丑条，只有我真的快滚到顶、系统在加载时才显示「加载中…」，加载完就消失。
- 作为用户，我希望点「对话」切到对话页不再卡顿，输入框里的草稿切走再回来还在。
- 作为用户，我希望在对话页点右上角「更多」（三点）→「搜索」，打开一个独立窗口，输入关键词和/或起止日期就能搜全部历史，点一条结果直接跳到那条消息并高亮它。
- 作为用户，我希望 AI 一次任务可以连续调用工具 20 轮；真的需要更多时程序停下来告诉我并问我要不要继续，选继续就把已有结果接着用，选停止就把已经查到的东西直接给我。
- 作为接手 AI，我希望这些都有可断言的诊断字段/命令与 E68/E69 断言，能自动化验证。

## 4. 验收标准（必须可自动化）

| # | 判定条件 | 验证方式 |
|---|---|---|
| 1 | 加载更早提示非常驻：注入 120 条撑高列表后初始在底部 `hasMoreOlder` 但 `olderHint` 不可见且 `opacity<=0.01`；`scroll-to 0` 触发加载 → `nearTop && loadingOlder && olderHintVisible`，40ms 后 `opacity>0.01`；350ms 后 `!loadingOlder`、`loadedCount` 增加、提示收起；循环加载到 `!hasMoreOlder`，再卷顶仍不显示提示 | E68（③） |
| 2 | 切页不卡/keepAlive：`chatPageInstances==1`；输入草稿 → 切待办页 → 切设置页 → 回对话页 → 实例仍 1 且输入框草稿保留 | E68（⑤） |
| 3 | 更多入口与图标文案：信息栏右上角按钮 `objectName=chatMoreBtn`，图标 `more`（QChar 0xE918，字体 ready）；点开菜单 132×44，唯一项「搜索」图标仍 `search`（0xE912）、文案 `moreSearchItemText=="搜索"`；再点关闭 | E68（①②） |
| 4 | 页内搜索纯逻辑：关键词全量历史匹配（大小写不敏感）、`snippet` 含关键词且 ≤74 字带 `…`、结果带 `timeLabel` 与全量 `index`；纯关键词 / 纯日期 / 关键词+日期均正确；非法日期（`2026/12/22` / `2026-13-40`）与起止颠倒 → `dateInvalid=true` 且 0 结果；全空 → 非 `dateInvalid` 且空；`revealMessage(-1/9999)==-1` | E68（④） |
| 5 | 搜索弹窗与定位：`chat-search-open 1` → 520×460、三项条件清空；`chat-search-do` 后 `searchSearched && searchResultCount` 正确、关键词回读；点结果（`chat-search-pick`）→ 弹窗关闭、`highlightIndex/highlightRow` 对应、窗口前扩（`loadedCount` 覆盖该条）、`contentY` 滚到目标行；`conv-search`/`conv-reveal` 命令通道同入口 | E68（④） |
| 6 | 工具循环 20 轮真链路（FakeLlmClient 21×`list_tasks`）：第 21 次 `toolCallsReceived` 撞上限 → `toolLimitReached=true`、`busy=false`、`lastError` 空、不落盘 `totalCount==1`、`fake.seen.size()==21`、首轮 tools 含 `list_tasks` 声明、`maxToolRounds()==20`、QML 提示条可见且文案含「20」 | E69（①②） |
| 7 | 停止/继续：`stopToolLoop()` 后 `!toolLimitReached && !busy`、落盘 1 条 assistant（正文非空、`tools.size()==20`、首条 name=`list_tasks`）、提示条隐藏、重复调用无副作用；`continueToolLoop()` 返回 true、`!toolLimitReached`、`waitUntil(!busy)`、`fake.seen` 只 +1、上下文 42 条（其中 20 条 role==tool）、最终答复落盘 `totalCount==2`、末条 content 为最终答复、`lastError` 空、再继续返回 false | E69（③④） |
| 8 | 图标字体：`IconGlyph` 追加 `more`（U+E918），`deskmate-icons.ttf` 14472 B、26 字形（25 图标 + .notdef）、码点连续 U+E900–U+E918、全表 checksum 与整文件 `0xB1B0AFBA` 校验通过；`docs/dev/ICONS.md` 登记；`check-capability-sync.py` B2/B3 通过 | 字体校验 + B2/B3 |
| 9 | 文案 key 化：`translate.json` 162 条，`#000474`=搜索；QML 零中文/无 `qsTr(`；`check-text-id.py` 通过 | `check-text-id.py` |
| 10 | 既有功能不破坏 | 单测通过；`selftest.ps1 -Full` E1~E69 全 PASS 退出码 0；`sp.py preflight` 全绿；文档门禁全绿 |

## 5. 架构四问（新功能必答，WORKFLOW §六规则 3）

| 问 | 答 |
|---|---|
| 放哪一层？ | 搜索/分页状态/20 轮工具循环在 `features/conversation/ConversationExtension.*`；弹窗在 `ui/qml/ChatSearchDialog.qml`（新），页面在 `ui/qml/pages/ChatPage.qml`，keepAlive 在 `ui/qml/MainWindow.qml`，滚动 nearTop 在 `ui/qml/ScrollArea.qml`；图标在 `ui/qml/IconGlyph.qml` + `ui/assets/fonts/deskmate-icons.ttf`；诊断 `core/AppShell.*`（`chatUxStateJson` 图标/文案字段）+ `core/CommandChannel.cpp`（`conv-search`/`conv-reveal`/`chat-search-*`/`conv-tool-limit-sim`/`chat-ux-state`）；文案例 `ui/assets/translate.json` + `interfaces/TextCatalog.*` |
| 依赖谁？ | ConversationExtension 依赖 `ILlmClient`/`MarkdownRender`（既有）与 `ConversationMessageModel`；QML 只依赖 `IconGlyph`/`ScrollArea`/`tr` 文案桥；不反向依赖 features→core |
| 被谁依赖？ | `app/selftest.cpp`（E68/E69 + FakeLlmClient 替身）；`core/AppShell`（对话页诊断读取）；`core/CommandChannel`（命令入口）；组合根在既有 `AppShell`/`CommandChannel` 接线，无新扩展 |
| 如何整体删除？ | 删 `ChatSearchDialog.qml`（qrc/qmldir 同步）+ ChatPage 更多菜单/搜索高亮/olderHint 显隐逻辑 + MainWindow keepAlive + ScrollArea nearTop（若不再用则保留组件）+ ConversationExtension 的 `searchMessages/revealMessage/continueToolLoop/stopToolLoop/kMaxToolRounds=20` 恢复 5 + IconGlyph 的 `more`（字体码点保留末尾不插队、只删 QML case 与 ICONS 登记）+ AppShell/CommandChannel 诊断字段与命令 + 注册表 TRIGGERS[68]/[69]（先退役登记）与 E68/E69 断言 + 文案 key；历史数据格式不变，删除后无迁移 |

## 6. 范围外

- **多会话管理**（新建/会话列表/切换/重命名/删除/搜索历史会话）：用户在 D-117 之前提出需求（「这个交互你需要考虑下，先设计个需求」），本轮只做设计稿 [REQ-914](REQ-914-multi-session.md)/T-914，不在本轮实现。
- 不做页内搜索的**上下跳转（上一个/下一个命中）**、搜索高亮正文关键词（只高亮整条消息），不做 Ctrl+F 全局快捷键（仅入口按钮）。
- 不改历史保留上限 500/首屏 30/分页 25 的分页口径（沿用 D-116）；不改托盘唤起不补触底。
- 不改 `translate.json` 之外的其他文案机制；不把任何界面文案写进代码。
- 不改站点读搜/飞书/待办等既有能力。

## 7. 依赖

- 无硬依赖。复用 `ConversationMessageModel`/分页窗口（D-116）、`ScrollArea`（D-90）、`IconGlyph` 图标字体（T-917）、`TextBridge` 文案 key 化（D-112）、`assertion_registry` 与 `selftest.ps1`（D-89）、`ILlmClient`/`OpenAiLlmClient`（D-19）、`CapabilityBus` 工具表（D-92）。

## 8. 风险

- **R1 QML 动画时序**：`olderHint.opacity` 有 120ms `Behavior`，而 `loadingOlder` 只持续约 80ms；断言不能等动画再读 opacity（会读到 0 或已结束）。E68 改为「立即读 `visible`（与 loadingOlder 同事件循环）+ 40ms 读 opacity>0.01 + 350ms 读加载结束」。
- **R2 图标字体码点只能追加末尾**：`more` 必须排在 U+E918（现有最大码点之后），不能插队；否则已登记的码点全错位。字形只加 1 个（glyph 25），`loca` 只在末尾追加终点、`maxp.numGlyphs` 25→26、`cmap` 加范围、`OS/2.usLastCharIndex`、`post` v2 名字表同步，并重算表 checksum 与整文件 `0xB1B0AFBA`。
- **R3 真链路驱动依赖 LLM**：E69 必须用 `FakeLlmClient`（`ILlmClient` 替身）驱动真实工具循环，走 `ConversationExtension` 的 `onToolCalls`→上限暂停→继续/停止全路径；测试消息避开飞书关键词（否则会走飞书桥分支）。
- **R4 `--only` 上界**：`app/main.cpp` 原 `n<=31` 会静默丢弃 E32+（E68/E69 永远跑不到），本轮改为 `n<=999` 并注释原因。
- **R5 页内搜索与分页窗口交互**：`revealMessage` 必须前扩窗口并 `resetRows`，否则定位到不在窗口内的消息会滚不到；E68 断言 `loadedCount` 覆盖目标 index 且 `contentY` 到目标行。
- **R6 切页 keepAlive 与初次置底冲突**：保留实例后 `Component.onCompleted` 不会再次触发，需保持「进入页面时置底」由显式调用/信号负责，不靠重建；E68 断言实例恒 1 与草稿保留，E67 断言切页回来自置底仍 PASS。
- **R7 文案重复值**：`#000474` 改值为「搜索」后与 `#000479` 重复，`check-text-id.py` 允许（判据按 key 命中、不按值唯一）。

## 9. 优先级与理由

P0。三项都是用户直接指出的体验缺陷（提示条常驻丑、切页卡顿、找不到历史消息）与能力上限（工具只跑 5 轮做不完多步任务）；页内搜索与 20 轮工具循环都直接影响日常可用性，不做则用户明确反馈的问题仍在。

---

## 变更记录

| 日期 | 变更 | 说明 |
|---|---|---|
| 2026-12-22 | 创建 | 初版（骨架） |
| 2026-12-22 | 已交付 | T-916 实现：olderHint 非常驻（仅 loadingOlder 可见）；MainWindow 对话页 Loader keepAlive；更多菜单三点图标 `more`(U+E918) + 文案「搜索」+ 搜索图标不变；ChatSearchDialog（关键词/日期/摘要/定位高亮）+ ConversationExtension `searchMessages/revealMessage`；`kMaxToolRounds=20` + 提示条 + `continueToolLoop/stopToolLoop`；IconGlyph/字体 14472 B；`--only` 上界 999；AppShell 图标文案诊断；E68/E69；translate.json 162 条；文档同步 |
