# PLAN-D-92 插件化收敛 + 工具注册表（T-975）

> Plan 先行 · 独立评估。本轮以需求梳理与架构方案起步，用户拍板方案A后进入实现。

## 一、现状核实（代码事实，非文档转述）

- 扩展骨架已具备：`IFeature`（manifest/initialize/setEnabled/shutdown）+ `ExtensionManager`（注册/启停持久化/shutdownAll 先于 bus 销毁）+ `CapabilityBus`（task-source/notify/reminder）。
- **零动态加载**：全仓 QPluginLoader/QLibrary/LoadLibrary 无命中；扩展编译进 dm_features 静态库。
- 新增 AI 可调用能力须改 5 处：AppCore::setupExtensions（注册+桥 lambda，含 200 行待办反问状态机）、ConversationExtension（3 个硬编码桥 taskQuery→todo→feishu→LLM）、CommandChannel（37 命令 if 链）、Bootstrap（逐个 setContextProperty）、CMake。
- 免费通道：defaultBaseUrl=text.pollinations.ai，authOptional=true 使 isConfigured 恒真；customEnabled 开关决定走自定义；supportsImages=!usingDefault；启动自检以 m_usingDefault 判"配过没有"。
- OpenAiLlmClient：SSE 流式、图片多模态、reasoning-only 判定、空回复显式失败；**无 tools/tool_calls**。
- E27 走 tasks-say→invokeTaskQueryBridgeForTest；todo-say 走 invokeTodoBridgeForTest（桥将删，命令随之删）。E24 现为托盘图标尺寸（旧待办桥断言已随 T-970 重排）。

## 二、目标架构（方案A）

```
插件(features/<id>) ──注册──> CapabilityBus 工具注册表（唯一事实源）
                                │
                 ┌──────────────┴──────────────┐
        AI 路径（付费配置后）            本地路径（无 AI 也可）
  ConversationExtension 工具循环      ChatPage /技能菜单
  OpenAI tools/tool_calls ≤5轮        tool-run IPC → 同一 handler
```

- **ToolSpec**：name（模型用英文名）/title（中文）/description/paramsJson（JSON-Schema）/localCallable/slashUsage（用法模板）/directResult（结果直呈防编造，list_tasks/create_todo 用）+ handler(std::function<QJsonObject(QJsonObject)>)。
- **注册时机**：插件 initialize() 注册；setEnabled(false)/shutdown() 注销。ExtensionManager 启停即工具可见性开关（权限=默认放行+可关）。
- **新插件最小变更**：目录 + AppCore 登记表一行 + CMake 源清单 + 测试。对话管线/CommandChannel 核心/Bootstrap/QML 页面零改动。

## 三、改动清单

1. CapabilityBus：ToolSpec + registerTool/unregisterTool/tools()/findTool/invokeTool + toolsChanged。
2. ILlmClient/OpenAiLlmClient：ChatMessage 增 toolCalls/toolCallId；chat(messages, tools=[])；SSE 累积 delta.tool_calls（按 index 拼 arguments）；finish_reason=tool_calls → toolCallsReceived 信号（空正文不再误判失败）。
3. ConversationExtension：删免费通道全部成员/属性/分支；configured=customReady；未配置 sendMessage 给引导；工具循环（onToolCalls→执行→tool 消息回传→续 chat，≤5轮）；directResult 工具结果直呈；飞书桥保留。
4. AppCore：删待办反问状态机/任务查询桥/相关成员；create_todo、list_tasks 注册为工具（组合根接线，属装配白名单）；localfiles 登记表一行。
5. CommandChannel：删 todo-say/tasks-say/conv-custom；增 tool-list/tool-run（诊断+/菜单执行入口）；conv-status 删 usingDefault/customEnabled。
6. features/localfiles：LocalFilesExtension（read_file ≤256KB 文本、list_dir ≤200 条；绝对路径校验、不存在如实报错）。
7. FeatureManual：增"本地技能"分类，条目由 bus->tools() 自动派生（功能页零 QML 改动展示）。
8. ChatPage：`/` 触发技能菜单（Popup+Column，令牌样式）；选中填 slashUsage；Enter 执行；未配置引导条。SettingsPage：删自定义开关，字段常开。
9. 测试：E27 改写（list_tasks 工具真链路）；新增 E32（工具注册表+/执行真链路）E33（read_file 边界）；unit_tests 增 ToolSpec/参数校验；verify_startup_guard/verify_images 适配去免费；verify_plugin_tools.py（IPC+/菜单截图）。

## 四、独立评估（完整性/遗漏/副作用）

- **免费通道拆除联动面**（最易漏）：设置页开关+字段置灰逻辑、ChatPage 头部"默认通道"文案、supportsImages、restoreModelConnectionOnStartup 判据（改 customReady）、conv-status/conv-custom、verify_startup_guard.py（整脚本围绕 customEnabled）、verify_images.py、TESTING 协议表、IMPLICIT-CONTRACTS。逐项核对，grep 零残留为准。
- **工具循环风险**：与流式/取消/空回复判定交互——tool_calls 轮正文为空是**正常**，不能走"空回复失败"；取消须中断循环；模型不支持 tools 时服务端报错→如实转述（不静默降级）。
- **E27 语义保持**：任务列表直呈（防编造，D-80）；list_tasks directResult=true。
- **/菜单 QML 静默失效**：Popup 尺寸给死值（T-969 教训）；截图+IPC 双证。
- **待办选项①交互回归**：对话侧缺槽追问改由模型承担（提示词写明"缺时间必须问，不许猜"）；本地 /提醒 与待办页解析器不动（D-56 词表准入保留）。
- **不做**：飞书桥迁移、提醒/通知、task-source、动态加载、沙箱、网页/截图/录屏插件。

## 五、强制约束（落门禁/断言）

| # | 标准 | 不通过条件 | 执行点 |
|---|---|---|---|
| P1 | 工具必须经注册表接入 | 对话管线出现新硬编码桥 | 评审+check-deps |
| P2 | 免费通道零残留 | grep defaultBaseUrl/customEnabled/usingDefault/authOptional 有产品代码命中 | 提交前 grep 核验 |
| P3 | 工具循环有上限 | 无轮数上限/取消不中断 | E32+代码评审 |
| P4 | /菜单无 AI 可用 | 未配置时菜单不弹或执行失败 | verify_plugin_tools 实测 |
| P5 | 新插件核心零改动 | localfiles 接入改了对话管线/CommandChannel 核心/Bootstrap | diff 核验 |

## 六、残余风险（如实）

- 飞书仍走旧桥（有意保留，后续迁移）；function calling 依赖付费模型支持 tools；跨轮反问体验依赖模型质量（提示词约束+本地 /提醒 兜底）。
