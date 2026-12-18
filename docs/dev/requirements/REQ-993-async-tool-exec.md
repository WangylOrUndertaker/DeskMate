# REQ-993 工具执行多线程化——查询不再冻结界面

> 状态：已交付
> 优先级：P1（P0~P1000，分级规则见 [ROADMAP](../ROADMAP.md)）
> 来源：D-110（用户指令：界面卡死，需多线程）
> 对应任务：T-993（见 [TASKS](../TASKS.md)）

---

## 1. 背景与问题

用户发消息查询时界面直接冻结数十秒（不闪退），CPU/内存占用却不高。截图实证：站内搜索两次 15s 超时期间整个窗口卡死不能动。

根因：工具 handler（fetch_url/search_site/web_search/query_feishu）经 IHttpClient 同步等待网络（最长 15~25s/条），而 ConversationExtension.onToolCalls 在 **GUI 主线程**直接 invokeTool——条件变量把主线程钉死，事件循环停转，界面冻结。CPU/内存不高正因为主线程在睡等不是在算。/技能命令、自然语言本地命中、sendMessage 飞书桥、tool-run 命令同样在 GUI 同步执行网络工具。

## 2. 目标

查询/工具执行期间界面保持流畅可交互（可滚动、可点停止、可切页），网络等待全部在后台线程完成。

## 3. 用户故事

- 作为用户，我希望发消息查询时界面不卡死，以便等待结果时仍能操作软件。

## 4. 验收标准（必须可自动化）

| # | 判定条件 | 验证方式 |
|---|---|---|
| 1 | 工具 handler 在 worker 线程执行（线程 id ≠ GUI） | selftest E59 |
| 2 | 工具结果回调回到 GUI 线程 | selftest E59 |
| 3 | handler 阻塞期间 GUI 事件循环不冻结（定时器仍触发） | selftest E59 |
| 4 | 既有功能不回归 | selftest E1~E59 全 PASS 退出码 0 |
| 5 | 网络工具异步真链路可用 | verify_web_read/web_search/feishu_tools/rules_files 全过 |

## 5. 架构四问（新功能必答，WORKFLOW §六规则 3）

| 问 | 答 |
|---|---|
| 放哪一层？ | core（CapabilityBus worker）+ features/conversation（异步链）+ integration（HttpClient 队列/Scheduler marshal/各锁） |
| 依赖谁？ | core 依赖 interfaces（ITaskSource）；features 依赖 core/integration；integration 依赖 interfaces；均单向 |
| 被谁依赖？ | ConversationExtension/CommandChannel 经 CapabilityBus.invokeToolAsync 调用；组合根 AppCore 创建 bus |
| 如何整体删除？ | worker 与异步入口内聚在 CapabilityBus，删 invokeToolAsync 回退同步 invokeTool 即恢复旧形态（不推荐）；各锁为独立增量，移除不影响单线程正确性 |

## 6. 范围外

- 不改 IHttpClient 同步接口语义（调用方仍同步等，只是调用方从 GUI 换成 worker）。
- 不改 LLM 流式客户端（OpenAiLlmClient 本就异步信号驱动，不阻塞 GUI）。
- 不做工具并行执行（同一轮工具仍串行排队，保证上下文顺序与取消语义简单）。

## 7. 依赖

- D-92 工具注册表（CapabilityBus.invokeTool）；D-98 结果流向（取数交 AI/动作直呈）不变。

## 8. 风险

- 共享状态并发：配置/凭据/待办/飞书态/任务表被 worker 与 GUI 同时访问 → 加递归锁；HttpClient 多调用方 → 请求队列；Scheduler 跨线程 → marshal 回 GUI（QTimer 线程亲和）。
- 取消语义：worker 在途请求无法立即中止 → cancel 自增代号作废迟到回调，完成后按代号失配丢弃，不续问不写历史。
- 析构顺序：bus 析构先 join worker 再删上下文对象，回调不悬空。

## 9. 优先级与理由

P1：界面卡死是用户直接感知的严重体验缺陷（"界面直接死了"），但不丢数据、不闪退，故 P1 而非 P0。不修则每次联网查询都冻结数十秒，软件不可用。

---

## 变更记录

| 日期 | 变更 | 说明 |
|---|---|---|
| 2026-12-18 | 创建 | 初版 |
| 2026-12-18 | 已交付 | CapabilityBus worker + 异步链 + 线程安全加固 + E59；E1~E59 全 PASS + 四真链路全过 |