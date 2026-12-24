# REQ-1022 思考过程铺满页面且无法滚动（思考归位 + 限高可滚）

> 对应任务：T-1022
> 优先级：P0
> 来源：D-132（用户指令，见 [DIRECTIVES](../DIRECTIVES.md)）
> 状态：已评审

## 1. 背景与问题

用户截图实证：使用自建 vLLM 部署的 Qwen3（`http://192.168.69.22:8000/v1`）对话时，模型输出思维链阶段整页被英文思考文本铺满，**没有输入框、也滚不动**。

实测两层根因：

| 层 | 事实 | 后果 |
|---|---|---|
| 输入形态 | vLLM 侧未启用 reasoning 解析时，思维链落在 `content` 里（`<think>…</think>` 包裹）。会话记录 `a3e7f83a-…json` 16:42:29 的 assistant 消息 `content` 以整段中文思考 + `</think>` 开头，`reasoning` 字段为空 | 现有解析只认 `reasoning`/`reasoning_content` 字段 → 思考和正文混在一起；结束后正文里也带着思考 |
| 界面 | `ChatPage.qml` 的流式区 `streamRow` 在根 `ColumnLayout` 内，`Layout.preferredHeight = max(28, streamText.implicitHeight + 10)`，**无上限**；且在 `ScrollArea` **之外** | 思考几千字时 `streamRow` 无限增高 → 消息区（`fillHeight`）被压成 0、输入框被挤出窗口底部；又因为不在滚动区里，**没有任何可滚动的地方** |

对照：更早使用 `reasoning` 字段的模型（15:23 的消息 `reasoning` 8927 字符、`content` 1569 字符）走折叠卡片，从未出现此问题。

## 2. 目标

1. 思考内容与回复正文分离：结束后思考进 `reasoning` 折叠卡片，`content` 只留正文。
2. 流式期间：思考进「思考中」独立面板（限高、可滚、自动跟最新、可收起），正文单独流式显示。
3. 流式区整体有高度上限，消息区与输入框始终可见；任何长度的输出都能滚动。
4. 历史已存的脏消息（`content` 带 `</think>`）渲染时同样剥离，不改文件、不迁移。

## 3. 用户故事

- 作为用户，用 Qwen3 对话时，模型思考阶段我仍能看到消息列表和输入框，思考文本收在一个不抢屏的小面板里，我想看可以展开。
- 作为用户，回复结束后气泡里只有答案，点击「思考过程」折叠卡片能回顾完整思考。
- 作为用户，之前已经被思考文本污染的历史消息，重新打开后也变干净。

## 4. 验收标准

| # | 判据 | 验证方式 |
|---|---|---|
| 1 | 纯函数 `splitThinkOut` 正确切分：`<think>A</think>B` → thinking=A, answer=B；只有 `</think>` 的兜底；未闭合的流式中间态 → thinking=除标签外文本, answer 为空；无标签 → thinking 空, answer=原文 | 单测 |
| 2 | 回复结束落盘：`content` 不含 `<think>`/`</think>` 内容，思考进 `reasoning`；老链路 `reasoning` 字段存在时不重复处理 | 单测 + 自测断言 |
| 3 | 流式期间界面：流式区高度有上限（不超过窗口约一半），思考区独立限高可滚，输入框始终位于窗口内可见 | 自测断言（E79） |
| 4 | 流式中间态（未闭合）不判空回复；结束后正常显示答案 | 单测 + E79 |
| 5 | 历史脏消息渲染时剥离 `<think>`/`</think>` | 单测 + E79 |
| 6 | 回归全绿 | `selftest.ps1 -Full` E1~E79 全 PASS + 单测全 PASS + preflight 全绿 |

## 5. 架构四问

1. **纯函数放哪层？** `splitThinkOut(const QString &raw)` 放 `integration/ConversationFormat`（仅 QtCore、无头可测），与 `normalizeOutgoingMessages` 同属出站/展示文本规范化。返回结构 `ThinkSplit { QString thinking; QString answer; bool hasThink; }`。
2. **调用点？** ①`ConversationExtension::onFinished`/`cancel`/`onToolCalls` 落盘前切分；②`MessageFacade::makeRow` 渲染历史时切分（不写文件）；③`ConversationExtension` 新增 `streamingThinking`/`streamingAnswer` 只读属性供 QML 流式显示。
3. **为什么不改 `OpenAiLlmClient`？** 出站只做 `system` 归一化；`<think>` 是**服务端输出形态**的问题，应该在接收/展示侧处理。客户端保留原文可避免影响「原文复制/上下文」。
4. **界面怎么保证不铺满？** `streamRow` 改为内部 `Flickable`（限高 `min(内容高, 窗口高 * 0.45)`）+ 思考面板限高（约 120px，内部滚动/尾部跟随，可收起）；正文在下方正常流式。输入区保持独立布局项，不受流式文本高度影响。

## 6. 范围外

- 不改 `OpenAiLlmClient` 的 SSE 解析（`reasoning`/`reasoning_content` 字段链路不变）。
- 不迁移历史会话文件（只在渲染时剥离）。
- 不改工具循环、意图匹配、飞书桥。
- 不做「思考内容实时折叠卡片」的持久化结构变更（复用现有 `reasoning` 字段）。

## 7. 依赖

- D-116/T-999：思考折叠卡片（`msgReasoning`）与消息模型。
- D-117/T-916：流式响应态 `streamRow`。
- D-131/T-1021：同模型 `system` 顺序修复（同批问题）。
- `ui/assets/translate.json` 文案 key 化门禁（新增文案必须 key 化）。

## 8. 风险

- 流式区布局改动可能影响已有滚动断言（E67/E68）→ 自测断言需重跑全量。
- `<think>` 可能因服务端只给 `</think>` 或分片切在标签中间而误判 → `splitThinkOut` 需处理未闭合与只有闭合标签两种情况。
- 历史脏消息的 `content` 若含 `</think>` 但后半段为空（思考后没正文）→ 回退用思考文本，避免空消息被隐藏。

## 9. 优先级理由

P0：用户在正常对话路径（自建 Qwen3）上完全无法使用——消息区被挤没、输入框消失、页面不可滚动；且思考混入正文影响可读性。属于「功能不可用」级缺陷，优先于其他优化。
