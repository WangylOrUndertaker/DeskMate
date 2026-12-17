# PLAN-D-94 对话稳定性反馈严谨化（T-977）

> Plan 先行 · 独立评估。用户截图：模型正常回复，界面却弹"工具调用次数过多，已停止"红条=误报。
> 经澄清，"评估提示词"指**界面给用户的提示文案**，要更完整/严谨/可执行，覆盖多维度。

## 一、根因（代码事实）

`m_lastError.clear()` 只在发送入口（sendMessageWithImages）做。但：
- 工具循环续问（onToolCalls → m_llm->chat）**不经过发送入口**；
- onFinished 正常回复路径**不清 m_lastError**。

于是某轮撞工具上限设 `m_lastError=kToolLoopLimit` 后，后续模型正常回复（onFinished）红条仍挂着旧错误 → "模型正常却提示工具调用过多"。空回复分支设的 error 同理残留。

## 二、修复（校验机制加强）

1. **onFinished 正常回复清旧错误**：appendMessage 后若 m_lastError 非空则 clear+emit errorChanged。错误条只反映当前交互。
2. **工具续问前清旧错误**：onToolCalls 续问 chat 前清 m_lastError，避免跨轮残留。
3. **撞上限不浪费已得结果**：onToolCalls 撞 kMaxToolRounds 时，把 m_toolContext 里已成功的 tool 结果直呈给用户，再附精炼上限提示（而非只报错丢弃）。
4. **中途模型关闭区分**：OpenAiLlmClient onFinished 错误分支识别 RemoteHostClosedError/TemporaryNetworkFailureError/"connection closed"→kConnClosed（区别于一般网络错误）；**已收部分正文不丢弃**——把部分正文+kPartialReply 附末尾作为一条 finished 发出（不另发 failed，避免 requestId 失配被上层跳过）。

## 三、反馈文案严谨化（TextCatalog，每条"发生了什么+怎么办"）

| 维度 | 文案 | 判据 |
|---|---|---|
| 多轮一致 | 错误不跨轮残留（机制保证，非文案） | E34：注入错误→正常回复→lastError 空 |
| 异常输入 | kNoSkill「没有「%1」这个技能。输入 / 查看」/kExecFailed | 未知技能/执行失败如实告知 |
| 来源校验 | 工具结果直呈（D-80）；kLeftoverHint 无AI不编造 | directResult 工具不经模型转述 |
| 失败超时 | kConnectTimeout/kTimeout/kUnavailable/kTooFrequent/kQuota 分级 | llmFriendlyError 按 httpCode/raw 分级 |
| 边界错误 | kEmptyReply 空回复不入库（T-924）；kToolLoopLimit 上限+已得结果 | 空气泡不入库 |
| 中途关闭 | kConnClosed/kPartialReply | 区分网络错误，部分正文不丢 |

精炼原则：去掉空泛（"请换个说法重试"→"把问题说得更具体可减少调用"），每条说清原因+可操作下一步，不重复。

## 四、独立评估（风险/兜底）

- **清错误时机**：onFinished 清错误会不会把"本轮真实错误"也清掉？不会——本轮真实错误走 onFailed（设 error）或空回复分支（设 error 后 return，不走正常清错误路径）。正常清错误只在"确有正文回复"时。
- **部分回复附末尾**：kPartialReply 进历史会被下轮当上下文——可接受（它如实标记了中断），且 buildContext 只取 content 非空消息。
- **撞上限直呈**：partial 只取 ok=true 的 tool 结果，失败的不呈现（避免误导）。
- 不做：语义级稳定性打分（无裁判模型）；飞书桥迁移（D-92 例外）。

## 五、强制约束落点

| # | 标准 | 执行点 |
|---|---|---|
| F1 | 正常回复必清旧错误 | onFinished + E34 |
| F2 | 工具续问前清错误 | onToolCalls |
| F3 | 撞上限直呈已得结果 | onToolCalls 上限分支 |
| F4 | 中途关闭区分+部分正文不丢 | OpenAiLlmClient onFinished |
| F5 | 反馈文案"原因+下一步"精炼 | TextCatalog 评审 |
