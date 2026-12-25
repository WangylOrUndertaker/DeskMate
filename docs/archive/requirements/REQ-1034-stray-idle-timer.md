# REQ-1034 修复空闲超时误报：请求完成后残留计时器发假失败+真实卡住文案错误+探针被打断卡死

> 状态：已交付（T-1034 / D-139）
> 优先级：P0（P0~P1000，分级规则见 [ROADMAP](../ROADMAP.md)）
> 来源：D-139（用户指令，见 [DIRECTIVES](../../DIRECTIVES.md)）
> 对应任务：T-1034（见 [TASKS](../TASKS.md)）

---

## 1. 背景与问题

用户截图：对话页顶部模型标识「Qwen3」下方出现粉色错误条——「模型回答中途停住了（已输出 462 字后 30 秒无新内容）。请重试。」而当时并没有任何回复在输出，462 字是**上一条已完成回复**的残留字数。

根因有四层叠加（代码核对 + 现场数据 `/f/DeskMateCache/Cache/conn-state.json` 与日志时间线）：

1. **每个正常结束的请求都会留下一个 30 秒空闲计时器**（主因）：`OpenAiLlmClient::onFinished()` 先停两个计时器，再调 `onReadyRead()` 收尾解析残留最后一行；而 `onReadyRead()` 无条件执行 `m_idleTimer->setInterval(kIdleMs); m_idleTimer->start();`。于是请求结束后 `m_reply=nullptr / m_activeId=0`，计时器却还在跑。30 秒后超时 lambda 触发：`id = m_activeId`（=0）；`cancel()` 因 `m_reply == nullptr` 直接 `return`（不停表、不清 `m_fullText`、不清 `m_activeId`）；随后用残留的 `m_fullText`（上一条回复文本）发出 `failed(0, "模型回答中途停住了（已输出 N 字后 30 秒无新内容）。请重试。")`。
2. **真实卡住时的文案也是错的**：超时 lambda 先 `cancel()` 再判 `m_fullText.isEmpty()`；真实卡住时 `m_reply` 非空、`cancel()` 会 `resetRequestState()` 清空 `m_fullText` → 永远落进「模型迟迟没有开始回答（等待 90 秒无响应）」，而「中途停住（已输出 N 字）」在真实卡住时是死代码（只在根因 1 的残留状态里偶然出现）。
3. **`requestId == 0` 守卫漏洞**：对话层 `onFailed` 第一条判 `requestId == m_probe->requestId()`、第二条判 `requestId != m_activeRequest`；空闲时探针号默认 0、active 号也是 0，假事件 `id=0` 同时命中两者——探针号非 0 时漏进对话层（`setError` → 对话页粉色错误条，即截图）；探针号 0 时被送进 `ConnProbe::onFailed(0, msg)`（其守卫 `requestId != m_connCheckRequestId` 同样 0==0 通过）→ 写 `lastModelFailReason` 污染 `conn-state.json`（现场文件 14:55 那条「已输出 1604 字…」就是）。
4. **探针被新对话打断后卡死**：启动时自动探针（`restoreModelConnectionOnStartup` → `ConnProbe::check()`）在用户发消息时被 `sendChat()` 开头 `cancel()` 直接掐断（`cancel()` disconnect reply 且 abort，不触发 finished/failed），`ConnProbe` 的 `m_connChecking`/`m_connCheckRequestId`/`m_probeStep` 永不清零（`clearRequest()` 全仓无调用）→ 状态卡在「正在检查…」、请求号停在旧值；此后假事件不再匹配探针号，全部漏进对话层显示在对话页顶部。T-1033 把探针改成两步后耗时更长，被打断概率增大，问题因此暴露。

兼有隐患：`onFinished` 收尾那次 `onReadyRead()` 可能再 emit `deltaReceived` → 上层（如复读熔断）同步 `m_llm->cancel()` 把 `m_reply` 置空 → 返回 `onFinished` 后解引用 `m_reply` 崩溃。

该缺陷自 T-243 引入三段超时起就存在（初版 `onReadyRead` 即 `start()` 空闲计时器），不是 T-1033 引入；现有断言/单测未覆盖「答完后静置超时窗口」与「真实中途卡住」，故一直未暴露。

## 2. 目标

用户可见结果：回复正常结束后静置多久都不再凭空出现错误提示；真卡住时提示准确（首字不来报「迟迟没有开始回答」，输出一半断了报「中途停住（已输出 N 字后 30 秒无新内容）」且 N 为真实字数）；`conn-state.json` 不再被假事件污染；测试连接探针被新对话打断后能复位、不卡在「正在检查…」，之后仍可继续检查。

## 3. 用户故事

- 作为用户，我希望回复已经完整显示后，界面不会再突然跳出「模型回答中途停住了」的红色错误条。
- 作为用户，我希望模型真的讲到一半停住时，提示里的「已输出 N 字」是这条回复真实的字数，而不是上一条的。
- 作为用户，我希望「测试连接」在检查时我去发消息也不会让它卡在「正在检查…」不变。
- 作为用户，我希望修复只消除误报，正常对话、流式显示、工具调用、既有断言与单测都不受影响。

## 4. 验收标准（必须可自动化）

| # | 判定条件 | 验证方式 |
|---|---|---|
| 1 | 正常回复完成后静置超过空闲超时窗口，不再出现任何 `failed` 事件、`isBusy()` 为假；随后新请求照常成功 | E83 ①（本地假服务 + 缩短超时注入） |
| 2 | 服务端只发部分 SSE 后保持连接不发 `[DONE]`（真实中途卡住）→ 报「中途停住（已输出 N 字后 …秒无新内容）」，N 为真实已输出字数，不是 90 秒首字文案；带正确请求号、只报一次 | E83 ② |
| 3 | 服务端接受连接但不回任何字节（首字不来）→ 报「迟迟没有开始回答」，不带「中途停住」；带正确请求号、只报一次 | E83 ③ |
| 4 | `id<=0` 的失败事件被对话层与 ConnProbe 拒绝：不写 `lastError`（不显示顶部错误条）、不写 `conn-state.json` 的 `lastModelFailReason` | E83 ④ + 单元断言（`ConnProbe::onFailed(0,…)` 被忽略） |
| 5 | 探针进行中发新消息：对话可发出、探针状态复位（`connChecking()` 为假、文案不再是「正在检查…」）、不写失败、之后再次「测试连接」能正常完成 | E83 ⑤ |
| 6 | 回归：`selftest.ps1 -Full` E1~E83 全 PASS、退出码 0；unit-tests 全过；check-doc-sync / check-doc-rules / check-text-id / check-ui-spec / check-command-table / check-guide-anchors / gen-html-docs --check 全绿 | `selftest.ps1 -Full` 日志与门禁输出 |

## 5. 架构四问（新功能必答，WORKFLOW §六规则 3）

| 问 | 答 |
|---|---|
| 放哪一层？ | 超时/计时器/请求生命周期修复在 `integration/OpenAiLlmClient`；请求号守卫与探针复位在 `features/conversation/ConversationExtension.cpp`（`onToolCalls/onReasoning/onFailed`、`dispatchChat`）、`features/conversation/ConversationLoopGuard.cpp`（`onDelta/onFinished`、`abortActiveProbe`）、`features/conversation/ConnProbe`（`abortCheck` 与三回调 `<=0` 守卫）。不新增文件、不改 CMake |
| 依赖谁？ | 仅既有依赖：`features/` → `integration/`、`interfaces/`；无新跨层/跨模块依赖 |
| 被谁依赖？ | `ConversationExtension` 既有装配不变；`OpenAiLlmClient` 为唯一 LLM 客户端实现，`FakeLlmClient` 沿用同一 `ILlmClient` 信号契约；`CommandChannel` 只读透出不变 |
| 如何整体删除？ | 纯行为修复，无新接口面：回退 `OpenAiLlmClient`（`parseReadyRead(bool)`、超时 lambda 快照、`cancel()` 恒停表、`setIdleTimeoutsForTest`）、`ConnProbe::abortCheck` 与 `<=0` 守卫、对话层 `<=0` 守卫与 `abortActiveProbe`、E83 断言及注册表条目即可，其余功能零依赖 |

## 6. 范围外

- 不改三段超时的阈值数值（连接 15s / 首字 90s / 空闲 30s 仍为默认；仅测试注入可缩短）。
- 不改错误文案内容与 UI 样式；不新增 `translate.json` key。
- 不改探针两步协议与 `conn-state.json` 字段结构（不清理历史脏数据，仅确保不再写坏）。
- 不重构 `OpenAiLlmClient` 的请求/取消模型（不引入多请求并发）。

## 7. 依赖

- 无前置任务；基于 T-243（三段超时）、T-1033（两步探针与 `onDelta/onFinished` 拆分）既有实现。

## 8. 风险

- 缩短超时注入仅测试接口，默认行为由常量决定；须确认默认路径回归（E74/E81/E82 与「首字 90 秒/空闲 30 秒」语义不变）。
- `cancel()` 改为恒停表恒清态后，需确认「同 id 重发降级」「探针被打断后重发」「上轮取消后立刻发新一轮」不被误伤（E81 ⑦、E82、E83 ④⑤ 覆盖）。
- 探针被打断的 `abortCheck` 不写失败、不写 `conn-state.json`：草稿模式回到「未测」而非「失败」，避免把「用户打断」误报为模型失败。
- 断言新增需同步注册表/TESTING/全范围 E1~E83（README/GUIDE/WORKFLOW/PROCESS-CHECKLIST/DELIVERY/TESTING/selftest.ps1 注释/gen-flowchart.py）。
- 本次不碰串行区 `CMakeLists.txt`；但改动 `integration/OpenAiLlmClient` 与 `features/conversation/` 触发 E34/E38/E39/E40/E55/E60/E61/E78/E79/E80/E81/E82/E83 等多条，收尾仍跑 `-Full` 全量作为交付证据。

## 9. 优先级与理由

P0：这是用户截图实证的误报——已完成的回复静置 30 秒必然弹出错误条，且真实卡住时文案误导（90 秒首字 vs 30 秒中途）；同时探针被打断会让连接状态永久卡住、`conn-state.json` 被假失败污染。四层修复均为低风险局部收口、不改变正常路径语义。

---

## 变更记录

| 日期 | 变更 | 说明 |
|---|---|---|
| 2026-12-25 | 创建并交付 | D-139 / T-1034：残留计时器/超时快照/永不触发空 cancel 停表/`<=0` 守卫/探针打断复位，E83 断言 |
