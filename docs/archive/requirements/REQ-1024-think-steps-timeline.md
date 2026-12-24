# REQ-1024 思考步骤时间线：流式与历史同一套折叠步骤

> 状态：已交付（T-1024）
> 优先级：P0
> 来源：D-134（用户指令，见 [DIRECTIVES](../../DIRECTIVES.md)）
> 对应任务：T-1024（见 [TASKS](../TASKS.md)）

## 1. 背景与问题

用户反馈：思考模式下模型「不断生成、内容变多，然后突然又变少，然后继续输出」，怀疑上一次思考内容丢了。

核实结论：**不是模型重想，是我们自己的 bug**。

| 层 | 事实 | 后果 |
|---|---|---|
| 流式区 | `ConversationExtension::onToolCalls` 命中后走 `ToolLoopController::onToolCalls`，其中 `if (m_streamClear) m_streamClear();` 把 `m_streamingText` 整个清空 | 上一轮思考从流式区消失、面板高度归零重新累积 → 用户看到「变少」 |
| 思考保留 | `ConversationExtension::onToolCalls` 虽把上一轮思考 `appendReasoning` 进 `pendingReasoning`，但只在整轮回复结束后写进历史消息的 `reasoning` | 流式期间看不到已产生的思考；多轮工具调用时全部堆成一段无分隔文本 |
| 历史展示 | `metaCard` 是「一整段 reasoning + 一堆 tools」的整块卡片，只能整卡展开/收起 | 无法像 WorkBuddy 那样按「事件步骤」（每轮思考 / 每次工具调用）分别折叠 |

对照 WorkBuddy：按**事件步骤时间线**折叠——每轮思考、每次工具调用各是一个步骤，进行中自动展开、完成自动折叠、正文出现后整组收起，用户手点则本轮内尊重。

## 2. 目标

1. 一次对话轮次内，**每轮思考、每次工具调用都是一个独立步骤**，按发生顺序组成时间线；工具调用不再清空上一轮思考，只把上一轮思考「封口」为已完成步骤。
2. 流式区与历史折叠卡片共用同一套步骤时间线（全量，不区分新旧）。
3. 每个步骤带用时（秒）：思考步从首个思考增量到封口（`</think>` 出现 / 工具调用 / 结束），工具步从发起到回调。
4. 默认折叠、可手动展开：进行中步骤自动展开（限高 120、贴底跟随），完成后折成一行，正文出现后整组收起为「思考过程 · N 步」，用户手点本轮内尊重。
5. 落盘新增 `steps` 字段（可选）；旧消息无 `steps` 时由展示层用 `reasoning` + `tools` 兜底，**不改历史文件**。

## 3. 用户故事

- 作为用户，模型思考时我能看到「第 1 步思考（3.2s）」展开着滚动，它结束后自动折成一行，接着显示「工具 read_file · 成功 · 0.4s」，再下一轮思考重新展开——内容不会突然变少消失。
- 作为用户，回复正文出现后整个思考过程收成「思考过程 · 3 步」，我想看就点开，可以逐步展开每一步的完整内容。
- 作为用户，刷新历史会话后看到的折叠卡片和流式时是同一套步骤，旧消息也能看到思考与工具调用。
- 作为用户，我可以手动点开某一步，本轮内不会被自动折叠抢回去。

## 4. 验收标准（必须可自动化）

| # | 判定条件 | 验证方式 |
|---|---|---|
| 1 | 纯函数级：步骤数组按顺序记录 think/tool；思考封口后 `ms` 为真实计时；工具步 `ms` 从发起到回调 | 单测 |
| 2 | 工具调用不再清空上一轮思考：第 1 轮思考封口成步骤 1 保留，流式步骤数组长度递增、文本不减 | 单测 + E80 |
| 3 | 落盘 `steps` 字段：带思考与工具的消息写入 `steps`，`content` 只留正文、`reasoning` 仍保留兼容 | 单测 + E80 |
| 4 | 旧消息（无 `steps`）展示：`MessageFacade::makeRow` 用 `reasoning` + `tools` 兜底出步骤，不改历史文件 | 单测 + E80 |
| 5 | 流式区默认折叠规则：进行中步骤展开（限高 120 贴底）、完成折一行带用时（秒）、正文出现后整组收起、手点后本轮内尊重 | E80（真实主窗对象属性/几何） |
| 6 | 历史 `metaCard` 默认整卡折叠、展开后按步骤显示、单步可展开、显示用时（秒） | E80 |
| 7 | 回归全绿 | `selftest.ps1 -Full` E1~E80 全 PASS + 单测全 PASS + preflight 全绿 |

## 5. 架构四问

| 问 | 答 |
|---|---|
| 放哪一层？ | 步骤数据结构与顺序维护在 `features/conversation/ToolLoopController`（已有）、流式步骤只读属性在 `features/conversation/ConversationExtension`、样式与折叠在 `ui/qml/pages/ChatPage.qml`；纯函数（格式化用时/旧消息兜底组装）放 `integration/ConversationFormat` |
| 依赖谁？ | 仅 QtCore + 既有 `CapabilityBus`；不引入新依赖，不反向依赖 UI |
| 被谁依赖？ | `ConversationExtension` 持有 `ToolLoopController`、`MessageFacade` 读消息行、`ChatPage` 绑定 `streamingSteps` 与 `msgRow.steps`；组合根 `core/AppCore` 不变 |
| 如何整体删除？ | 去掉 `streamingSteps`/`steps` 读写与 QML 时间线分支，恢复 `reasoning`+`tools` 整卡展示即可；落盘多出的 `steps` 字段旧代码忽略（未知字段不报错），无迁移负担 |

## 6. 范围外

- 不改模型请求侧（SSE 解析、出站消息）；不改工具注册表与执行。
- 不迁移历史会话文件（旧消息展示兜底，不写回）。
- 不改 `reasoning`/`tools` 既有字段语义（继续写，供旧版本与兜底）。
- 不做步骤的持久化单独存储/搜索（步骤随消息存）。

## 7. 依赖

- 前序：D-132 / T-1022（思考归位、流式区限高可滚、`streamingThinking`/`streamingAnswer`）、D-117（折叠卡片 `metaCard`）、D-116（流式）。
- 相关：`features/conversation/ToolLoopController`（工具轮次与 `onToolCalls`）、`MessageFacade::makeRow`、`ChatPage.qml`、`ui/assets/translate.json`、`tools/dev/assertion_registry.py`（E80 登记）、`app/selftest.cpp`、`tools/test/unit_tests.cpp`。

## 8. 风险

| 风险 | 应对 |
|---|---|
| QML 步骤时间线增高导致「思考铺满页面」回归 | 流式区整体仍受 `page.streamMaxH` 限高；单步展开限高 `page.thinkMaxH`；整组收起后只占一行 |
| `ConversationExtension.cpp` 已 991 行（S10 上限 1000） | 新增逻辑尽量放 `ToolLoopController`（249 行）与 `ConversationFormat`，门面只加内联 getter/转发 |
| 旧消息无 `steps` 展示为空白 | `makeRow` 兜底：`reasoning` 非空出 think 步、`tools` 数组成 tool 步 |
| `E80` 断言与 QML 对象名耦合 | 关键节点补 `objectName`（`streamStepList`/`streamStepRow`/`metaStepList` 等），断言按 objectName 查属性与几何 |

## 9. 优先级理由

P0：用户直接反馈的可见缺陷（思考内容「变少」），且是流式对话主路径；D-132 刚落地，紧接着修成本最低。
