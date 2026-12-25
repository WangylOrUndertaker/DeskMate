# REQ-1033 对话防死循环：流式复读熔断+伪工具调用识别与纠偏+请求体参数+原生tool_calls探针+同签名熔断

> 状态：已交付（T-1033 / D-138）
> 优先级：P1（P0~P1000，分级规则见 [ROADMAP](../../dev/ROADMAP.md)）
> 来源：D-138（用户指令，见 [DIRECTIVES](../../DIRECTIVES.md)）
> 对应任务：T-1033（见 [TASKS](../../dev/TASKS.md)）

---

## 1. 背景与问题

用户发来截图与长文本实证：对话中模型正文反复输出「（执行）list_dir (path: "F:/DeskMateCache/Data") …（假设 C:\Users 读到了）（下一步）…」无限循环；另一轮反复 `(执行) list_dir (path: "\\192.168.69.223\Develop\Software\Public") … (等待)`。

三个独立根因叠加：
1. **模型把工具调用写成了普通文字**（伪工具调用）：服务端未开原生 function calling（如 vLLM 未加 `--enable-auto-tool-choice --tool-call-parser hermes`），模型只能用 `（执行）tool (path: ...)` 这类文本「假装执行」，从不真正发起 `tool_calls`，于是不断自问自答。
2. **重复输出无熔断**：流式增量不论重复多少次都原样累积，用户只能干等或手动停止。
3. **工具同签名反复执行无熔断**：模型每轮发起参数完全相同的 `tool_calls`（如 `{}`），工具循环按 20 轮上限跑满仍继续问是否继续，用户看到的是「一直在读同一个目录」。

另：请求体缺少 `max_tokens`、`frequency_penalty`、`presence_penalty` 三个通用护栏参数，模型容易长输出/复读；而部分自建服务端（严格参数校验）对未知参数会 400，护栏参数不能无条件硬发；设置页「测试连接」只发了一条文本请求，无法告诉用户「服务端到底支不支持原生函数调用」。

## 2. 目标

对话里不再出现「反复执行 / 反复复读」的死循环：流式重复内容自动熔断并报错说明；模型把工具调用写成文字时自动纠偏一次、再犯即明确提示（含 vLLM 启动参数引导）；同一工具同参数连续第 3 次即暂停并问是否继续；请求体自动带通用护栏参数、服务端不支持时自动降级一次并不再带；测试连接两步探针如实告知原生函数调用是否可用并持久化。做成后，用户可验证：截图中的循环不再出现，且正常对话、普通工具调用、已有断言与单测均不回归。

## 3. 用户故事

- 作为用户，我希望模型反复吐同一段话时对话自动中止并告诉我，而不是占着界面刷屏。
- 作为用户，我希望模型「假装调用工具」时程序自动纠正它一次、还不行就明确告诉我服务端没开函数调用以及怎么开。
- 作为用户，我希望同一个工具被用相同参数反复调用时停下来问我是否继续，而不是空转 20 轮。
- 作为用户，我希望设置页「测试连接」能直接告诉我这个模型能不能正常发起原生函数调用。
- 作为用户，我希望普通对话、正常流式回复、不同参数的工具链、既有功能都不因这些护栏而受影响。

## 4. 验收标准（必须可自动化）

| # | 判定条件 | 验证方式 |
|---|---|---|
| 1 | 流式复读检测纯函数：典型重复块（≥20 字行 ×6、单字×300、「ab」×200、60 字块×3、2 行块×4）命中；正常两行、20 行不同内容、分隔线、表格、短叠词、空串不命中 | 单测 `convFormatRepeatTail` + E81 ① |
| 2 | 真实扩展流式复读：重复增量第 N 段触发熔断（未满 20 段）、报错含「重复输出」、流式区清空、不落盘、底层请求取消、不卡 busy；随后正常流式回复仍正常显示并落盘、无残留错误 | E81 ② |
| 3 | 伪工具调用纯函数：`<tool_call>`、`（执行）list_dir (path: …)`、`（下一步）read_file`、`list_dir (path:…)`、JSON 形态含 name+arguments、含 `"tool_calls"` 命中；未知工具名、讲解文字、空工具表不命中 | 单测 `convFormatPseudoToolCall` + E81 ① |
| 4 | 真实扩展纠偏：首次伪调用自动重试一次（上下文追加 assistant 原文 + 纠偏提示、不重复保存用户消息），第二次正常答复落盘；持续伪调用只重试一次即终止并提示 `--enable-auto-tool-choice --tool-call-parser hermes`，不落盘垃圾、不卡 busy；讲解类正文不误报 | E81 ③④⑤ |
| 5 | 同签名熔断（真实主窗）：同工具同参数第 3 次不执行、暂停 `toolLimitReached` 且 `toolLimitReason=="repeat"`、不落盘、`toolLimitBarVisible` 且文案含「反复调用同一个工具」、`conv-tool-state.toolLimitReason=="repeat"`；继续后重置计数（同签名可再调 2 次）；不同参数连续 20 轮仍正常执行、第 21 次原因为 `rounds` | 单测 `toolLoopRepeatFuse` + E81 ⑥ + E69 改判 |
| 6 | 请求体护栏：正常服务端收到 `max_tokens=4096`、`frequency_penalty=0.3`、`presence_penalty=0.2` 且 `tools/tool_choice` 不变；服务端回 400 明确不支持三键时自动去三键重发一次并成功；同一实例后续请求不再带三键（只降级一次） | E81 ⑦ |
| 7 | 两步探针：第一步文本、第二步带 `__desk_probe__` 工具；支持→文案含「已支持原生函数调用」、`toolCallsSupported=1`；不支持→文案含「没有返回原生函数调用」及 vLLM 启动参数、`toolCallsSupported=0`；第二步失败（tools 参数被拒）→连通成功无后缀、`-1`；持久化 `conn-state.json` 的 `toolCallsSupported`（仅已知时写 bool），新建实例读回一致（跨重启） | E82 ①~④ |
| 8 | 回归：E1~E82 全量 PASS、退出码 0；unit-tests 85 passed；check-doc-sync / check-ui-spec / check-text-id / check-doc-rules 等门禁全绿 | `selftest.ps1 -Full` 日志与门禁输出 |

## 5. 架构四问（新功能必答，WORKFLOW §六规则 3）

| 问 | 答 |
|---|---|
| 放哪一层？ | 纯函数（复读检测/伪调用/参数签名）放 `integration/ConversationFormat`；流式熔断与伪调用纠偏放 `features/conversation/ConversationLoopGuard.cpp`（`ConversationExtension` 成员实现，单列一文件守 S10 行数门禁）；同签名熔断放 `features/conversation/ToolLoopController`；两步探针放 `features/conversation/ConnProbe`；请求体护栏与降级放 `integration/OpenAiLlmClient`；文案放 `interfaces/TextCatalog`；UI 文案切换放 `ui/qml/pages/ChatPage.qml` |
| 依赖谁？ | `features/` 依赖 `integration/`（ConversationFormat/OpenAiLlmClient）与 `interfaces/`（TextCatalog）；`integration/` 只依赖 QtCore/QtNetwork；不新增跨层或跨 feature 依赖 |
| 被谁依赖？ | `ConversationExtension` 的 `onDelta/onFinished` 与 `ToolLoopController` 回调由 `features/conversation` 内组合；`ConnProbe` 由 `ConversationExtension` 装配并暴露 `toolCallsSupported`；`CommandChannel` 只读透出 `toolLimitReason`/`toolCallsSupported`；组合根接线不变 |
| 如何整体删除？ | 删 `ConversationLoopGuard.cpp`（从 `CMakeLists.txt` 的 `DESKMATE_FEATURES_SOURCES` 移除）、恢复 `ConversationExtension.cpp` 的 `onDelta/onFinished` 原实现；`ConversationFormat` 四个纯函数、`ToolLoopController` 的 `kMaxSameCallRepeats`/`m_sigCounts`/`m_toolLimitReason`、`ConnProbe` 两步探针、`OpenAiLlmClient` 三参/降级分支、`TextCatalog` 八条文案、`ChatPage.qml` 的 `toolLimitReason` 分支、`translate.json` `#000570` 与 E81/E82 断言可逐处删除，其余功能零依赖 |

## 6. 范围外

- 不把「伪工具调用」文本反向解析成真正的 `tool_calls` 代为执行（模型没发起调用就不替它执行工具）。
- 不自动改写用户的模型地址/模型名/启动参数，vLLM 参数只做提示。
- 不改工具循环 20 轮上限、不改 `kSystemPrompt` 路由关键句、不新增/下线工具。
- 不区分「内容本身就该重复」的极端正当场景（如用户明确要求输出 6 遍同一句话）：超过阈值同样熔断，用户可重发。
- 不引入新的 UI 页面/新对话框；工具上限提示条沿用既有条目只按原因切换文案。

## 7. 依赖

- 无前置任务（基于既有 `ConversationFormat`/`ToolLoopController`/`ConnProbe`/`OpenAiLlmClient`/`CommandChannel` 链路）。
- 服务端能力依赖：原生函数调用需模型服务开启（如 vLLM `--enable-auto-tool-choice --tool-call-parser hermes`），本需求只探测与提示，不改变服务端。

## 8. 风险

- 复读检测误报：阈值取「重复块实义字符 + 重复次数 + 跨距」三重判据，并用 5 组正例/6 组负例单测与 E81 ⑤ 误报防护覆盖；极端正当重复会熔断（范围外已声明，可重发）。
- 伪调用误报：仅当工具名来自当前可用工具表或出现明确结构标记（`<tool_call>`/`"tool_calls"`/`（执行）名字 (`/`名字 (参数:`）才判；讲解文字与未知工具名不命中（单测 + E81 ⑤ 覆盖）。
- 降级重试幂等：用 `m_guardSent` 状态守卫，仅「200 以外且响应明确提到三键之一不支持」才降级，重发同 id 只一次，`cancel()` 清状态；E81 ⑦ 用本地假服务验证请求次数与后续请求 body。
- 探针失败语义：第二步失败不判连通失败（网络/服务差异），仅把 `toolCallsSupported` 记 `-1`（未知）且不加后缀；旧 `conn-state.json` 无该键读为 `-1`（向后兼容）。
- 串行区改动（`CMakeLists.txt`）→ 最终自测必须 `-Full`（scope=FULL）且 digest 与暂存区一致。
- 文案新增需同步 `translate.json` 与 `check-text-id`；断言新增需同步注册表/TESTING/各文档 E1~E82。

## 9. 优先级与理由

P1：用户实证的对话死循环是核心链路可用性问题（对话页卡在循环里，用户只能手动停止或换模型），三档修法均为低风险局部护栏、不改变正常路径语义；不做则自建 vLLM/Qwen3 等未开原生函数调用的服务端一遇到工具调用意图就进入循环，且无任何提示。

---

## 变更记录

| 日期 | 变更 | 说明 |
|---|---|---|
| 2026-12-25 | 创建并交付 | D-138 / T-1033：三档防死循环 + 请求体护栏 + 两步探针，E81/E82 断言 |
