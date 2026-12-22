# REQ-999 对话列表性能与体验优化（分页加载/每次打开置底/滚动条/时间分隔/工具思考折叠）

> 状态：已交付
> 优先级：P0（P0~P1000，分级规则见 [ROADMAP](../ROADMAP.md)）
> 来源：D-116（用户：每次进入/打开对话页都触发一轮首屏置底；页面要展示滚动条；列表全量加载卡顿，往上滚动才动态加载；支持 P0 分页加载更早历史 + 加载提示、日期/时间分隔 + 消息时间、工具调用/思考过程折叠卡片）
> 对应任务：T-999（见 [TASKS](../TASKS.md)）

---

## 1. 背景与问题

用户反馈两件事：① 进入/打开对话页时列表并不在底部，页面也**看不到滚动条**；② 对话消息**全量一次性加载渲染**，历史越长越卡顿；用户要求往上滚动时才动态加载更早历史（分页），并补齐 P0 体验：分页加载更早历史 + 加载提示、日期/时间分隔 + 消息时间、工具调用/思考过程折叠卡片。

根因：`ChatPage.qml` 的列表直接绑定全量 `conversation.messages`（模型每次全量重建），历史全量渲染；共享 `AppScrollBar` 空闲全透明/`AsNeeded` 策略导致滚动条看不见；`ScrollArea` 在内容高度 0→N 时不贴底，切页重建后不置底。

## 2. 目标

对话页打开（每次进入/切回）首屏即置底，页面滚动条始终可见；列表只渲染最近一屏（首屏 30 条）并按「上滑到顶再扩一页 25 条」分页加载更早历史（带加载提示与位置锚点）；历史容量上限 500 条（FIFO 截断最旧）；每条带时间的消息显示 `HH:mm`，按天插入日期分隔（今天/昨天/日期，且分页窗口首行兜底正确）；本轮思考过程与工具调用步骤以**折叠卡片**随模型回复展示；全量 `messages()` 仍完整（诊断/持久化不受窗口影响）。

## 3. 用户故事

- 作为用户，我希望每次进入或切回对话页都直接看到最新消息在底部，不用手动往下翻。
- 作为用户，我希望页面右侧的滚动条一直看得见，知道当前在列表的什么位置、还能不能继续上滑。
- 作为用户，我希望历史很长时对话页打开不再卡顿：只渲染最近一屏，往上滑到顶时再加载更早的消息并给出「加载中」提示，滑动位置不跳。
- 作为用户，我希望消息按日期分组、每条有发送时间，翻旧消息时知道是哪天哪一刻说的。
- 作为用户，我希望模型这一轮的思考过程和调用过哪些工具能一眼看到「做了哪些步骤」，也能折叠收起不干扰正文。
- 作为接手 AI，我希望分页窗口/窗口模型/渲染缓存/折叠卡片元数据都有可断言的纯逻辑与诊断命令，能自动化验证。

## 4. 验收标准（必须可自动化）

| # | 判定条件 | 验证方式 |
|---|---|---|
| 1 | 历史容量 500 条（FIFO 丢最旧）；首屏窗口 30 条（`loadedStart = 总条数 - 30`、`hasMoreOlder=true`）；`loadOlder()` 默认 +25 且顺序正确可扩到最早（`hasMoreOlder=false`、窗口=全量），到最早再调返回 0；`messages()` 仍全量、`visibleMessages()` = 当前窗口 | E67（①） |
| 2 | 日期/时间：带时间的消息出 `timeLabel`（`HH:mm`）；跨天首条出 `dateLabel`（昨天=`#000460`、今天=`#000442`、其他日期按日期文案），同日非首条 `dateLabel` 空但 `dateText` 有值（分页窗口首行兜底分隔） | E67（②） |
| 3 | 思考过程/工具步骤折叠卡片数据：本轮思考增量累积、工具步骤（名称/参数摘要/结果摘要/成功标记）随 assistant 消息落盘并在 `messages()` 可见，正文不被污染；本轮落盘后清空不跨轮残留；清空对话后历史为空 | E67（③） |
| 4 | 渲染缓存：`renderMessageHtml` 同输入同主题结果一致且二次命中；主题变化缓存失效（换主题重渲染） | E67（④） |
| 5 | 增量模型 `ConversationMessageModel`：`resetRows`/`appendRow`/`prependRows`/`removeFirst`/`clearAll` 行数与顺序正确，`roleNames` 暴露 `msgDateLabel` 等角色 | E67（⑤） |
| 6 | 真实 QML 路径：打开对话页注入 50 条后 `scroll-state` 的 `ScrollArea` 可达且可滚、`atBottom=true` 且与目标底距 ≤2px、`thumbOpacity > 0`（滚动条可见）；`conv-page-state` 初始 `loadedCount=30/total=50/hasMoreOlder=true`；滚到顶触发分页（`loadedCount>=50`、`loadedStart=0`）；切到待办页再回对话页再次置底 | E67（⑥⑦） |
| 7 | 命令通道：新增 `conv-inject-time`/`conv-sim-reasoning`/`conv-sim-tool`/`conv-finish`/`conv-page-state`，`scroll-state` 增 `thumbOpacity`/`nearTop`；TESTING 命令协议表全登记（代码命令数=表登记数） | `check-command-table.py` / `sp.py preflight` |
| 8 | 界面文案一律走 key（QML 零中文、无 `qsTr(`）；新增 `#000460`/`#000465`/`#000466`/`#000469`/`#000470`/`#000472`/`#000473`，文案表 148 条 | `check-text-id.py` + E63 |
| 9 | 既有功能不破坏 | 单测通过；`selftest.ps1 -Full` E1~E67 全 PASS 退出码 0；`sp.py preflight` 全绿；文档门禁全绿 |

## 5. 架构四问（新功能必答，WORKFLOW §六规则 3）

| 问 | 答 |
|---|---|
| 放哪一层？ | 分页窗口/日期时间/思考工具元数据/渲染缓存/增量模型在 `features/conversation/ConversationExtension.*` + 新增 `features/conversation/ConversationMessageModel.h/.cpp`（QAbstractListModel，仅 QtCore/QtGui 角色模型）；滚动容器在 `ui/qml/ScrollArea.qml` + `ui/qml/AppScrollBar.qml`；页面在 `ui/qml/pages/ChatPage.qml`；诊断 `core/AppShell.*`（`scrollStateJson` 优先可见实例 + `thumbOpacity`/`nearTop`）+ `core/CommandChannel.cpp`（5 个测试命令）；LLM 流式回调扩展 `integration/ILlmClient.h`/`OpenAiLlmClient.*`（reasoning/tool 事件） |
| 依赖谁？ | ConversationExtension 依赖 `ConversationMessageModel`、`integration/MarkdownRender`（既有）、`ILlmClient` 回调；QML 只依赖 `ScrollArea`/`AppScrollBar` 与 `tr` 文案桥；不反向依赖 features→core |
| 被谁依赖？ | `app/selftest.cpp`（E67，含 ConversationMessageModel 单测）；QML `ChatPage.qml` 经 `conversation.visibleMessages/loadOlder/pageChanged/totalCount/hasMoreOlder` 绑定；`core/CommandChannel`（`conv-page-state` 等诊断）；无新扩展，全部在既有组合根接线 |
| 如何整体删除？ | 删 `features/conversation/ConversationMessageModel.h/.cpp` + CMake 注册 + ConversationExtension 分页窗口/日期时间/思考工具/渲染缓存接口 + ChatPage 分页与折叠卡片 QML + ScrollArea/AppScrollBar 的 `thumbOpacity`/`nearTop`/锚点补偿 + AppShell/CommandChannel 诊断命令 + 注册表 TRIGGERS[67]（先登记退役）与 E67 断言 + 文案 key；历史数据格式向后兼容（新元数据字段缺省为空） |

## 6. 范围外

- 不做**托盘唤起/隐藏后重新显示主窗时**补发触底信号（用户明确「不需要」；页面重建/进入对话页才触发首屏置底）。
- 本期不做其余 P0/P1/P2 体验能力，已登记到 [ROADMAP 第五节候选需求池](../ROADMAP.md)（R-197~R-208）：新消息提示条、悬停单条复制、页内搜索、代码块语言标签+复制、长消息展开全文、消息状态/重试、图片灯箱、导出对话、多会话管理、编辑重发/重新生成、引用回复/来源卡片、日期跳转/滚动条小地图。
- 不改对话落盘格式的既有字段语义（`role`/`content`/`format`/`images` 不变，仅增可选元数据 `time`/`reasoning`/`tools`）。
- 不改站点读搜/工具链路/设置迁移等既有能力。

## 7. 依赖

- 无硬依赖。复用 `integration/MarkdownRender`（D-113）、`ScrollArea`/`AppScrollBar` 共享滚动组件（D-90）、`TextBridge` 文案 key 化（D-112）、`assertion_registry` 与 `selftest.ps1` 定点/全量机制（D-89）、`CommandChannel` 诊断命令模式。

## 8. 风险

- **R1 历史窗口与持久化口径分离**：只改 QML 渲染窗口，全量 `messages()` 仍是唯一持久化/上下文来源（测试 ① 断言两者分离），避免上下文/导出缺消息。
- **R2 分页插入位置跳动**：`ScrollArea` 记锚点（`beginPrependAnchor/endPrependAnchor`）+ `contentY` 补偿，扩页后视口不跳；E67 断言顺序与置底。
- **R3 滚动条「看不见」回归**：`AppScrollBar` 改可见策略（`AsNeeded`）+ 空闲不透明度 > 0，诊断 `scroll-state.thumbOpacity` 为可失败判据（非恒真）。
- **R4 首屏置底被诊断实例干扰**：切页后 Loader 旧实例可能残留，`AppShell::scrollStateJson/scrollToForTest` 改为优先可见实例（`isVisible()` 优先、否则 fallback）。
- **R5 思考/工具元数据污染正文或跨轮残留**：正文与元数据字段分离（E67 ③ 断言正文不含思考/结果）；落盘后清空本轮元数据（断言下一条普通回复为空）。
- **R6 QML 绑定告警**：`dateShown` 判空避免 `Unable to assign [undefined] to QString` 告警刷屏。

## 9. 优先级与理由

P0。用户直接反馈对话页打开不在底部、看不到滚动条、历史全量加载卡顿，并明确要求分页加载 + 日期时间 + 思考/工具折叠；不做则长对话页卡顿且体验残缺。

---

## 变更记录

| 日期 | 变更 | 说明 |
|---|---|---|
| 2026-12-21 | 创建 | 初版（骨架） |
| 2026-12-21 | 已交付 | T-999 实现：ConversationExtension 分页窗口（500/30/25）+ 日期时间 + 思考/工具元数据 + 渲染缓存 + ConversationMessageModel 增量模型；ScrollArea 初置底/锚点补偿/nearTop，AppScrollBar 可见；ChatPage 分页/日期时间/折叠卡片/每次进入置底；AppShell 优先可见实例 + thumbOpacity/nearTop；CommandChannel 5 诊断命令；E67；文案 148 条；文档同步 |
