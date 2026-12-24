# REQ-1021 修复自建 Qwen3 对话报 System message must be at the beginning

> 状态：已评审
> 优先级：P0（P0~P1000，分级规则见 [ROADMAP](../ROADMAP.md)）
> 来源：D-131
> 对应任务：T-1021（见 [TASKS](../TASKS.md)）

---

## 1. 背景与问题

用户在设置里配置公司自建 vLLM 服务（`http://192.168.69.22:8000/v1`，API Key 任意、模型名 `Qwen3`）后，
**对话发送失败**，界面显示「连接模型服务失败：{...400 JSON...}」。同一模型配到 WorkBuddy 正常，
其他外部模型在 DeskMate 里也能正常连接 —— 说明不是配置错、不是网络不通。

排查实测（curl 对照 + 日志 + 会话记录）：

| 现象 | 实测结果 |
|---|---|
| 「测试连接」探针 | **成功**（`conn-state.json` 15:37:02 有 ok 记录）；探针只发 `[system, user]` 两条 |
| 对话路径 | 失败；会话记录里「查询本月工时」两条只落 user 无 assistant |
| system 在 messages 末尾 | vLLM/Qwen3 返回 400 `System message must be at the beginning.` |
| 两条 system 都放在开头 | **同样 400**（服务端只接受唯一一条 system） |
| 合并成一条 system 置顶 | 200 正常 SSE |

根因：`features/conversation/ConversationExtension.cpp::startFeishuBridgeAsync` 在飞书桥命中
（「查询本月工时」含关键词「工时」→ 命中 `attendance`）后，把一条 `role="system"` 的飞书上下文
**追加到上下文末尾**；`OpenAiLlmClient::sendChat` 原样按序发出，出站 messages 里出现
非开头的 system → 严格服务端（vLLM/Qwen3）直接 400。而上层 `llmFriendlyError` 对 400 落到
兜底分支 `Text::Llm::kConnFail.arg(raw)`，用户看到的就是「连接模型服务失败：{...}」。

## 2. 目标

任何 OpenAI 兼容服务端都能正常对话：出站请求永远只有**一条 system 且位于最前**，
飞书桥附加上下文、多来源 system 均被合并置顶，不再因消息顺序/条数被服务端 400 拒绝。

## 3. 用户故事

- 作为配置自建 OpenAI 兼容服务（vLLM / Qwen3 等严格实现）的用户，我希望配好后就能正常对话，
  不因为消息里 system 的位置被服务端 400 拒绝。
- 作为对话里问到飞书数据的用户，我希望飞书上下文仍能注入并得到回答，而不是整条消息失败。

## 4. 验收标准（必须可自动化）

| # | 判定条件 | 验证方式 |
|---|---|---|
| 1 | 出站请求 messages 中最多一条 system 且 index 为 0 | E78（真实 `OpenAiLlmClient` 对本地假服务检查请求体） |
| 2 | 末尾 system（飞书桥场景）被合并置顶后请求成功收到回复 | E78（构造 [system, user, system] 发出，假服务只认单条置顶 system） |
| 3 | 空 system 内容不产生空消息；无 system 的上下文保持原样（user/assistant/tool 顺序与条数不变） | E78 纯函数逻辑断言 + 单测 `convFormatNormalizeOutgoing` |
| 4 | 飞书桥注入后发送成功（上下文含飞书事实且只有一条 system） | E78（session 内注入飞书桥替身，走 sendMessage） |
| 5 | 回归：E1~E79 全 PASS、退出码 0；单测全 PASS | `selftest.ps1 -Full` / `unit-tests.exe` |

## 5. 架构四问（新功能必答，WORKFLOW §六规则 3）

| 问 | 答 |
|---|---|
| 放哪一层？ | 归一化纯函数放 `integration/ConversationFormat`（对话格式纯函数层，仅 QtCore）；调用点在 `integration/OpenAiLlmClient::sendChat`（出站前）；飞书桥调用点改在 `features/conversation/ConversationExtension.cpp` |
| 依赖谁？ | `ConversationFormat` → `integration/ILlmClient.h`（ChatMessage 结构，同层） + QtCore；`OpenAiLlmClient` → `ConversationFormat`（同层）；`ConversationExtension` 已有 include `integration/ConversationFormat.h` |
| 被谁依赖？ | `OpenAiLlmClient::sendChat`（所有模型请求的唯一出口）；`ConversationExtension::startFeishuBridgeAsync`；单测 `tools/test/unit_tests.cpp`；selftest E78。组合根无需新接线（已注入 `m_llm`） |
| 如何整体删除？ | 删 `normalizeOutgoingMessages` 声明/实现 + `sendChat` 中一行调用 + 飞书桥改为原 `ctx.append`（回退），删 E78 与单测；无新增文件、无新增编译单元，删除后仍可全量编译通过 |

## 6. 范围外

- 不改 `llmFriendlyError` 对 400 的分类文案（本次只保证不再产生 400；错误文案优化另议）
- 不改飞书桥的关键词匹配（「工时」命中 `attendance` 是 D-32 既有设计，本次不动）
- 不改 `OpenAiLlmClient` 的流式解析与工具循环
- 不做「多条 system 分别保留」——vLLM 明确只收一条，合并是唯一兼容形态

## 7. 依赖

- 无前置任务。相关前序：D-92（工具循环/OpenAI 兼容协议，`OpenAiLlmClient`）、T-1012（`ConversationFormat` 纯函数层拆分）、
  T-1014（`ConversationExtension` 拆单元，飞书桥在门面内）。

## 8. 风险

| 风险 | 说明与对策 |
|---|---|
| 合并 system 改变提示词语义顺序 | 主 system（人设/时间/能力上下文）在前，附加 system（飞书上下文等）以 `\n` 追加在后，语义等价于「额外事实在后」；E78 与单测均断言合并内容含两段且只有一条 |
| 其他厂商可能依赖多个 system | 只收单条 system 是 OpenAI 兼容的保守形态（多数实现支持多条，合并后单条同样被支持）；不回归任何正常厂商 |
| 飞书桥仍把 system 放首位之外 | 双保险：飞书桥并入首条 system（源头不再产生末尾 system）+ 出站归一化兜底（任何调用方都不会产生非法形态） |

## 9. 优先级与理由

**P0**。用户当前主用模型是自建 Qwen3，配置后完全无法对话（且报错文案误导为「连接失败」），
属主链路不可用；修复是纯函数归一化+调用点合并，改动面小、风险低、可自动化验收。

---

## 变更记录

| 日期 | 变更 | 说明 |
|---|---|---|
| 2026-12-24 | 创建 | 初版，D-131 根因定位与方案登记 |
