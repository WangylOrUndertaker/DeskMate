# REQ-1036 推理型模型长任务被单轮输出上限截断修复（请求体去 max_tokens + finish_reason=length 分流 + 残缺工具调用不执行）

> 状态：已交付（T-1036 / D-141）
> 优先级：P0（P0~P1000，分级规则见 [ROADMAP](../ROADMAP.md)）
> 来源：D-141（用户指令，见 [DIRECTIVES](../../DIRECTIVES.md)）
> 对应任务：T-1036（见 [TASKS](../TASKS.md)）

---

## 1. 背景与问题

用户反馈：「我们做一些任务量比较大的任务时，会进行多次思考，中间会异常中断，我推测是模型还需要思考，但是软件自己就结束了，没有正文输出，其实对于模型来说，一般都是正常的，只有在我们软件上会出现这个问题」。附截图：对话页出现错误条「这条通道的模型只返回了思考过程、没有返回正文，请换个模型后重试」（`Text::Llm::kReasoningOnly`）。

排查定位（代码 + 现场会话文件 `conversations/sessions/a3e7f83a-….json` 时间线闭环）：

1. **根因在产品侧强塞 `max_tokens=4096`**：T-1033（D-138，15:15 提交）为避免模型输出失控，在 `OpenAiLlmClient::sendChat` 请求体加入 `max_tokens=4096`。对推理型模型（现场 `deepseek-v4.1-flash`），该上限同时限制「思考 + 正文」总输出：长任务需要多轮思考，思考本身就把 4096 撑满，服务端以 `finish_reason="length"` 截断，正文一个字都还没开始写。
2. **客户端完全不读 `finish_reason`**：全仓没有任何代码判断 `finish_reason == "length"`，于是「被平台截断」被当成「模型正常结束」处理：
   - reasoning 有增量、正文为空 → `onFinished` 的空正文分支命中 `m_sawReasoningOnly` → 抛 `kReasoningOnly`「请换个模型后重试」，把服务端的输出上限问题误报成「模型不返回正文、换模型」；
   - 半截思考或半截正文被当完整回复落盘；
   - 残缺的 `tool_calls` 参数（JSON 半截）还可能被照常解析执行。
3. **现场证据**：T-1033 上线前 message 42（14:46）`reasoning=18183` 正常返回正文；上线后 message 54/59 只吐长思考或思考混入正文；message 74（16:14「`F:\桌面宠物` 了解下这个仓库内容，看有没有什么bug」）之后无 assistant 消息；message 67 用户追问「为啥没返回正文」。时间线与 T-1033 上线高度吻合，可解释「只有在我们软件上出现」。

## 2. 目标

做成后：

1. 长任务多轮思考不再因为产品侧的 `max_tokens` 上限被腰斩；请求体仍保留防死循环的频率/存在惩罚护栏，并在服务端 400 明确不支持时自动降级重发一次。
2. 服务端一旦以 `finish_reason="length"` 截断，界面**如实说明**（达到单轮输出上限、建议拆小任务或发送「继续」），不再误报「请换个模型后重试」。
3. 截断的半截内容不再被当成完整回复：正文可能不完整时附说明；工具调用参数残缺时**不执行**并提示。
4. 非截断场景行为完全不变（正常 `stop`、思考-only + `stop` 仍走原 `kReasoningOnly`）。

## 3. 用户故事

- 作为处理长任务的用户，我希望模型在需要多轮思考时能想完再答，而不是思考到一半被软件自己掐断、还被告知「换个模型」。
- 作为排查问题的用户，如果服务端确实达到了输出上限，我希望界面直接告诉我「达到单轮输出上限、请把任务拆小一些再试」，而不是让我白费时间换模型。
- 作为谨慎的用户，我希望被截断的半截内容有明确提示，残缺的工具调用不会被执行。

## 4. 验收标准（必须可自动化）

| # | 判定条件 | 验证方式 |
|---|---|---|
| 1 | 请求体不再含 `max_tokens`，仍带 `frequency_penalty=0.3` 与 `presence_penalty=0.2`；服务端 400 明确不支持两惩罚键时去除两参数同 id 重发一次并记住（之后不再带），重发体同样不含 `max_tokens` | selftest **E81** ⑦ + **E86** ① |
| 2 | 正常 `reasoning` + 正文 + `finish_reason="stop"`：`finished` 文本等于原文、无附加截断说明，不报失败 | selftest **E86** ① |
| 3 | 只有思考、且 `finish_reason="length"`：报 `kReasoningTruncated`（含「上限」、不含「换个模型」），失败一次且 id>0 | selftest **E86** ② |
| 4 | 只有思考、`finish_reason="stop"`：维持原 `kReasoningOnly`（不误伤「换模型」判据） | selftest **E86** ③ |
| 5 | 空输出 + `finish_reason="length"`：报 `kTruncatedEmpty`（不含「换个模型」） | selftest **E86** ④ |
| 6 | 有正文且 `finish_reason="length"`：`finished` 以原文开头并含 `kTruncatedPartial` 说明，不报失败 | selftest **E86** ⑤ |
| 7 | 工具调用参数被截断（`finish_reason="length"`）：不 emit `toolCallsReceived`，报 `kToolCallTruncated` | selftest **E86** ⑥ |
| 8 | 正常工具调用（`finish_reason="tool_calls"`）：仍正常 emit `toolCallsReceived`（工具名/参数正确），无失败 | selftest **E86** ⑦ |
| 9 | 全量门禁：`selftest.ps1 -Full` E1~E86 全 PASS 退出码 0；`unit-tests` 98 项全过；各 `check-*.py` 全绿 | 收尾验证记录 |

## 5. 架构四问（新功能必答，WORKFLOW §六规则 3）

| 问 | 答 |
|---|---|
| 放哪一层？ | 全在既有层内改：`integration/OpenAiLlmClient`（请求体与 SSE 收尾分流）、`interfaces/TextCatalog`（文案 4 条）、`app/selftest.cpp`（断言 E86 + E81 改判）。不新增模块。 |
| 依赖谁？ | 仍仅依赖既有的 JSON/网络抽象与 `TextCatalog`；无新增第三方依赖。 |
| 被谁依赖？ | `ConversationExtension`/`ToolLoopController` 通过既有 `finished`/`failed`/`toolCallsReceived` 信号消费结果，接口未变；只改「何时发哪个信号/发什么文案」。 |
| 如何整体删除？ | 回退本次提交即可：恢复 `kMaxTokens=4096` 与请求体写入、删 `m_finishReason` 与四类截断分流、删 4 条文案、删 E86 并还原 E81 ⑦；无跨模块残留。 |

## 6. 范围外

- 不改 `ConversationFormat` 的 `<think>` 解析（`splitThinkOut`）与 `ToolLoopController` 的工具循环逻辑；不新增「继续生成」按钮（用户可自行发送「继续」）。
- 不做按任务长度动态计算 `max_tokens`、不做「思考预算」参数适配（不同服务端参数名各异，属模型侧配置）。
- 不改 `ConnProbe` 两步探针与 `toolCallsSupported` 持久化（属 D-138）。
- 不处理服务端非 `length` 的其他结束原因（`content_filter` 等仍按原样当正常结束）。

## 7. 依赖

- T-1033/D-138（引入 `max_tokens` 与强制降级逻辑、`finish_reason=="tool_calls"` 判定）、T-1034/D-139（同文件 `onFinished` 拆分与 `parseReadyRead(bool armIdle)`）。
- 现场需要推理型模型服务（用户环境 `deepseek-v4.1-flash`）；自动验证用本地假服务模拟 `finish_reason="length"`，不依赖外网模型。

## 8. 风险

- **服务端自身上限**：去掉 `max_tokens` 后，若模型/网关侧另有输出上限仍可能返回 `length`；此时界面如实提示「达到单轮输出上限，请把任务拆小一些再试」并提示可发送「继续」，不会静默截断。
- **长输出成本/耗时**：没有 `max_tokens` 后单轮回复可能更长（这是修复非回归：原本长输出会被直接掐断）；既有复读熔断、同签名熔断、空闲超时仍兜底。
- **400 降级**：仅对 `frequency_penalty`/`presence_penalty` 两键判断不支持（不再匹配 `max_tokens` 字样），避免把不相关的参数错误误判为护栏不支持而反复降级。
- **截断半截工具参数**：已改为直接 `failed(kToolCallTruncated)` 并不发 `toolCallsReceived`，不执行不完整调用。

## 9. 优先级与理由

P0：用户现场已实证「长任务在思考阶段被软件自己中断且无正文输出」，直接阻断「让模型读仓库/查 bug/长分析」这类核心用法，且现有文案还会误导用户去换模型。修复面集中在 `OpenAiLlmClient` 一个文件与 4 条文案，无新模块、不改接口，回归风险低，E86 把 `finish_reason=length` 的全部行为用本地假服务固化。

---

## 变更记录

| 日期 | 变更 | 说明 |
|---|---|---|
| 2026-12-25 | 创建并交付 | D-141 / T-1036：请求体去 `max_tokens` + `finish_reason=length` 四类分流 + 残缺工具调用不执行；断言 E81 改判 + 新增 E86；单测 98 |
