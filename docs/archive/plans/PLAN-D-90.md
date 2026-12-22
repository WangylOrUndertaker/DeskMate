# PLAN-D-90 页面滚动规则统一（T-973）

> 来源 D-90。铁律 9：先 Plan、独立评估、再执行。评估结论已写回 D-90。
> 基线：HEAD 61e8fd6（T-971 合并后），用户已回退上一任 AI 半成品。

## 一、根因（实际代码核验）

| 页面 | 容器 | 问题 |
|---|---|---|
| ChatPage | ListView + WheelHandler + jumpSync(16ms) + wheelIntent(140ms) + followBottom | 自动跟随抢 contentY → 发消息卡死、切页恢复 |
| TodoPage | 裸 ListView | 无滚动条样式/边界 |
| FeaturesPage 条目 | 裸 ListView | 同上 |
| FeaturesPage 分类 | Flickable + 未样式化 ScrollBar | 系统默认粗滚动条（违反 §9.5） |
| SettingsPage | ScrollView + 手写漂移补偿 | 容器/行为又一套 |

共性：**没有共享滚动组件**，每页各写一套；聊天页用定时器调和"自动跟随 vs 用户滚动"的竞争（D-88 已判此路必败）。

## 二、设计

### ScrollArea.qml（共享，Flickable+Column）
- `default property alias content: col.data`——页面把子项丢进来即可。
- Flickable：contentWidth=width；contentHeight=col.implicitHeight；boundsBehavior=StopAtBounds；clip=true；**原生滚轮，禁 WheelHandler/定时器**。
- Column 立即创建全部子项 → contentHeight 一次到位（根治 ListView 懒创建高度漂移）。
- 统一"增高保持视口"：onContentHeightChanged 按 delta 补偿 contentY（设置页/待办页内容异步长高时不漂移）；贴底时跟随。
- `property bool stickToBottom`（聊天用）：内容增高且用户在底部 → 贴底。
- `function scrollToBottom()`：contentY = max(0, contentHeight-height)（高度稳定，恒对）。
- `function scrollToTop()`。
- AppScrollBar.vertical 统一挂载。

### AppScrollBar.qml（共享，规范 §9.5）
- ScrollBar 封装：宽 6、圆角 width/2、色 theme.scrollThumb/scrollThumbHover、AsNeeded、悬浮不占布局。

### 聊天置底语义（保留 D-88）
- 进页/发送/回复结束（busy true→false）→ scrollToBottom。
- 用户上翻读历史 → 不自动拽（无 followBottom 定时器）；右键菜单"置底"手动触发（保留）。
- 流式增量期间：stickToBottom 仅在用户本就在底部时贴底，读历史时不碰 contentY。

### R9 门禁（check-ui-spec.py）
- pages/ 下禁止裸 `ListView {` / `Flickable {` / `ScrollView {` / `WheelHandler`（豁免须行内 ui-spec-allow R9 + ≥6字理由）。
- 强制可滚动容器走 ScrollArea → 新增页面自动遵循。

## 三、改动面
- 新增 ui/qml/ScrollArea.qml、AppScrollBar.qml（+qrc/qmldir/PET_QML 登记）。
- 改四页 QML 用 ScrollArea；删聊天页 WheelHandler/jumpSync/wheelIntent/followBottom。
- ThemeTokens 增 scrollThumb/scrollThumbHover 令牌。
- check-ui-spec.py 增 R9；UI-DESIGN-SPEC §9.5 补统一条款；IMPLICIT-CONTRACTS 补 ScrollArea 契约。
- 验证脚本 tools/test/verify_scroll_unify.py（IPC 读几何+截图，不注入滚轮）。

## 四、验证（含负向）
- 正向：四页截图滚动条样式一致；聊天注入消息后 lastItem 底边在视口内；静置 contentY 不变；selftest -Full 全 PASS；preflight 全绿。
- 负向：R9 注入裸 ListView 必红；聊天置底判据用 lastItemOverflow（非 atYEnd）。

## 五、风险
- 超长列表性能（当前量级无虞）；本环境滚轮注入失效→用 IPC+截图验证。
