# 隐式契约表（IMPLICIT-CONTRACTS）

> 建立：2026-12-16（T-951 / D-80，架构协作规范规则5 + 跨阶段建议①）
> 职责：**编译器不管的契约**集中登记——QML 上下文属性名、objectName 定位契约、
> 命令通道协议、信号接线、持久化文件格式。每项注明消费方与守护断言。
> 铁律：改动本表条目必须同步改对应断言；新增隐式契约必须登记在此。
>
> 为什么需要这张表（架构评审）：多 AI 事故高发区恰恰是编译器不管的契约——
> quit 信号漏接（回 ok 但进程不退）、petSettings 改名静默失效、E15 恒真断言，
> 全部属于这张表该管的事。它们改错不报错、只在运行时失效，是最难发现的一类。

---

## 一、QML 上下文属性（C++ → QML 注入）

注入点：`app/Bootstrap.cpp::setupUi`。**改名必须 C++ 与 QML 两侧同步**，
否则 QML 对不存在的标识符静默为 undefined（不报编译错），表现为控件点不动。

| 属性名 | C++ 类型 | 消费方（QML） | 守护断言 | 备注 |
|---|---|---|---|---|
| `petSettings` | SettingsStore | SettingsPage.qml（4 处：任务通知/开机自启开关） | E15（开关两态） | **pet 前缀刻意保留**（D-79/D-80）：改名风险=设置页静默失效，不为美观承担 |
| `conversation` | ConversationExtension | ChatPage.qml（消息/发送/配置）+ ChatSessionPanel.qml（会话列表/切换/重命名/删除/搜索：`sessionList`/`activeSessionId`/`activeSessionTitle`、`newSession/switchSession/renameSession/deleteSession/searchSessions`） | E7/E8（对话页加载）+ conv-send 真链路 + E70（多会话） | 必须在 engine.load() 前注入；只常驻元数据，激活会话正文懒加载 |
| `feishu` | FeishuExtension | SettingsEditDialog.qml（feishu 子窗口）+ SectionFeishu.qml + FeaturesPage.qml | feishu-status 命令 + E6 | T-923 挂回设置页（D-78 追认） |
| `featureManualModel` | FeatureManual | FeaturesPage.qml（分类条目） | E6（功能页加载）+ E45（五类固定/工具按 category 归位） | 名字不用 featureManual（与 QML 根窗口 id 冲突，会读到自己）；订阅 `entriesChanged` 刷新（D-100） |
| `appShell` | AppShell | MainWindow.qml + 四页（导航/待办/提醒） | E1~E14/E16~E24 | 外壳唯一业务宿主 |

---

## 二、objectName 定位契约（自动化截图/E2E 靠它找控件）

改名/删除必须同步改 `tools/test/capture_shell.py` 等脚本，否则定位失败。

| objectName | 文件 | 用途 |
|---|---|---|
| `chatInput` | ChatPage.qml | 对话输入框（截图/输入定位） |
| `msgList` | ChatPage.qml | 消息列表 |
| `todoInput` / `todoInputHint` / `todoList` | TodoPage.qml | 待办输入/提示/列表 |
| `navPane` / `contentArea` / `reminderBanner` | MainWindow.qml | 导航/内容区/提醒横幅 |
| `featureEntryList` | FeaturesPage.qml | 功能条目列表 |
| `setBaseUrl` / `setModel` / `setApiKey` / `setTestConnButton` | SettingsEditDialog.qml（ai 子窗口） | AI 模型编辑控件（D-123 宿主从主页面移入子窗口，原名保留；`setTestConnButton` 测试连接主按钮） |
| `setAutoStart` / `setTaskNotification` | settings/SectionGeneral.qml（SettingsRow 开关） | 通用开关行（D-123 行式，原名保留，即点即存） |
| `setSaveDir` / `setRuleDir` / `saveDirPick` / `ruleDirPick` | SettingsEditDialog.qml（saveDir/ruleDir 子窗口） | 路径编辑控件（D-123 移入子窗口，原名保留；保存才调 setSaveDirAsync/setRuleDir） |
| `setSearchEndpoint` / `setSearchKey` | SettingsEditDialog.qml（search 子窗口） | 搜索服务编辑控件（D-123 移入子窗口，原名保留） |
| `webTokenHost` / `webTokenScheme` / `webTokenAccess` / `webTokenValue` | SettingsEditDialog.qml（token 子窗口） | 站点令牌添加控件（D-123 移入子窗口，原名保留） |
| `webTokenRemove` / `webTokenAdd` | settings/SectionWeb.qml | 令牌列表行内移除 / 分区头部添加（D-123 行式） |
| `feishuAppIdField` / `feishuAppSecretField` / `feishuConnectButton` / `feishuDisconnectButton` / `feishuStateText` / `feishuErrorText` / `feishuRedirectHint` / `feishuAppReadyText` | SettingsEditDialog.qml（feishu 子窗口） | 飞书配置控件（D-123 宿主从 FeishuSetupCard 移入子窗口，原名保留；OAuth 连接子窗口内即发起） |
| `feishuLastOk` | settings/SectionFeishu.qml | 飞书上次连接成功行（D-123 行式摘要） |
| `settingsPage` / `settingsNav` / `settingsSearch` / `settingsScroll` | pages/SettingsPage.qml | 设置页根/左分类栏/搜索框/右栏 ScrollArea（D-123；settingsScroll 供 verify_scroll_unify） |
| `settingsEditDialog` / `settingsEditSave` / `settingsEditCancel` / `settingsEditClose` | SettingsEditDialog.qml | 编辑子窗口与保存/取消/关闭（D-123；草稿态保存才落盘） |
| `settingsTokenConfirm` | pages/SettingsPage.qml（ConfirmDialog） | 移除令牌二次确认（D-123 共享组件） |
| `todoDeleteConfirm` / `todoDeleteConfirmOk` / `todoDeleteConfirmCancel` | TodoPage.qml（ConfirmDialog） | 待办删除确认弹窗与确认/取消子按钮（T-982 改共享组件） |
| `chatClearConfirm` / `chatClearConfirmOk` / `chatClearConfirmCancel` | ChatPage.qml（ConfirmDialog） | 聊天清空确认弹窗与确认/取消子按钮（T-982 改共享组件） |
| `bubbleText_<index>` / `streamingText` | ChatPage.qml | 消息气泡（TextEdit RichText）与流式回复文本（Text RichText）（T-996 多格式渲染） |
| `skillMenuPopup` | ChatPage.qml（Popup） | / 技能菜单弹窗（T-996 固定高度：`skillRowH:64`、`skillMaxRows:6`，高 `skillMenuH`）；**Popup 是 QObject 非 QQuickItem**，查找用 `findChildren<QObject*>()` |
| `skillMenuScroll` | ChatPage.qml（ScrollArea） | / 技能菜单内部滚动区（T-996）；`skill-scroll <y>` 经 `ScrollArea.scrollToForTest` 驱动 |
| `moreSessionsItem` / `moreSessionsItemIcon` / `moreSessionsItemText` | ChatPage.qml（更多菜单） | 更多菜单「会话列表」项（T-914/D-118）；菜单 132×78 |
| `chatSessionPanel` | ChatSessionPanel.qml（Popup） | 会话面板（T-914/D-118）：`openPanel()/close()`、`searchForTest(kw)`、`activateRow(rowIndex)`、`createNewSession()`、`openRename(id,title)/commitRename()`、`askDelete(id,title,count)/confirmDelete()`；诊断 `sessionPanelVisible` 等 |
| `chatSessionNew` / `chatSessionSearch` / `chatSessionList` / `chatSessionResultLine` / `chatSessionEmpty` | ChatSessionPanel.qml | 面板内新建按钮 / 搜索框（FormField）/ 会话列表（ScrollArea，行内含重命名/删除小按钮）/ 搜索结果计数行 / 空态文案 |
| `chatSessionRenameDialog` / `chatSessionRenameField` / `chatSessionRenameSave` / `chatSessionRenameCancel` | ChatSessionPanel.qml（Popup） | 重命名弹窗与输入框/保存/取消（T-914） |
| `chatSessionDeleteConfirm` / `chatSessionDeleteConfirmOk` / `chatSessionDeleteConfirmCancel` | ChatSessionPanel.qml（ConfirmDialog） | 删除会话确认弹窗与确认/取消（T-914） |
| `chatInputArea` / `pendingStrip` / `pendingFileList` | ChatPage.qml | 对话输入区容器（高度 `inputAreaH` 随待发区自适应）/ 待发区（图片与附件预览、可单个移除）/ 待发附件列表（T-1000/D-119） |
| `chatDropArea` / `dropOverlay` | ChatPage.qml | 拖放区（接收本地文件/文件夹，拖入高亮 `dropActive`）/ 拖入时的遮罩提示（T-1000/D-119）；`findByObjectName(..., false)` 只查 QObject 树即可找到 |
| `bubbleFiles_<index>` | ChatPage.qml（Repeater delegate 内） | 气泡附件 chip 容器（T-1000/D-119）；**Repeater delegate 只挂在视觉树（`QQuickItem::childItems()`），不在 window 的 QObject 子树**——`findChildren<QObject*>` 找不到，须用 `AppShell` 的 `findVisualByObjectName(quickWin->contentItem(), ...)` 递归视觉树 |

---

## 三、命令通道协议（管道 `\\.\pipe\DeskMate-app`）

事实源：`core/CommandChannel.cpp`。协议表见 `docs/test/TESTING.md §5`。
**新增/改名命令必须同步 TESTING 协议表**（check-doc-sync 校验）。

- 请求/响应均单行 JSON，`\n` 结尾。
- 未知命令回 `{"ok":false,"cmd":"<原命令>","error":"未知命令"}`（不再假成功）。
- 关键命令：`status` / `quit`（两条退出路径之一，必须真退出）/ `todo-say` / `tasks-say`（T-946）/
  `conv-send` / `conv-send-images` / `feishu-query` / `feishu-status` / `open-chat|todo|features|settings` /
  `conv-inject`（`\n` 转义解码为真换行，T-996）/ `conv-html <index>`（只读诊断：返回消息 format 与渲染 HTML，T-996）/
  `skill-menu-state`（含固定高度与内部滚动几何，T-996）/ `skill-scroll <y>`（菜单滚动区滚到指定 contentY，T-996）。
- **多会话命令（T-914/D-118，14 条）**：`conv-session-state`（会话总览+分页窗口口径）/ `conv-session-list`（只元数据）/ `conv-session-new` / `conv-session-switch <id>` / `conv-session-rename <id>|<title>` / `conv-session-delete <id>` / `conv-session-search <keyword>`；UI 驱动：`chat-sessions-open <1|0>` / `chat-session-pick <row>` / `chat-session-new` / `chat-session-search <keyword>` / `chat-session-rename <row>|<title>` / `chat-session-delete-ask <row>` / `chat-session-delete-do <1|0>`。详情见 TESTING.md §5 协议表。
- **quit 信号接线**：`AppCore::quitRequested` → `app.quit()`（Bootstrap.cpp）。
  T-288 曾漏接这条 → quit 回 ok=true 但进程不退（e2e C3 表现为超时）。**两条退出路径分别接线**。

---

## 四、信号接线（CapabilityBus → 订阅方）

事实源：`core/CapabilityBus.h` signals 段。守护：check-capability-sync B1（死信号检测）。

| 信号 | 发射方 | 订阅方 | 守护断言 |
|---|---|---|---|
| `notificationPosted` | 扩展经 bus->notify() | AppShell::onNotificationPosted（T-934 接通） | E25（完成待办触发通知真链路）+ E15（开关两态） |
| `reminderPosted` | TodoExtension 到点 | AppShell::onReminderPosted | E18/E19（到点弹提醒/指向正确待办） |
| `reminderCleared` | 提醒被确认/撤销 | AppShell::onReminderCleared | E20（完成后收起气泡） |
| `tasksChanged` | 扩展经 emitTasksChanged() | （预留扩展点；T-946 查任务走 allTasks() 拉取而非订阅） | E27（任务查询真链路） |

---

## 五、持久化文件格式（用户机器上的状态）

**存储收口（D-111/T-994）**：运行时文件一律落 `<保存根>`（`DataPaths::saveRoot()`，默认 `%LOCALAPPDATA%/DeskMate`，设置页可改），文件名已去 pet 旧前缀。旧 `~/.workbuddy/pet*.json` 仅作首次启动一次性迁移源（`migrateLegacy`），不再是当前落盘位置。唯一事实源 `platform/DataPaths`。

| 文件 | 内容 | 版本策略 | 守护 |
|---|---|---|---|
| `<保存根>/settings.json` | 设置（开关/AI 配置/保存路径/站点令牌域等） | schemaVersion=5 + 前向迁移（v1 补版本号/v2 去白名单限额/v3 站点键规范化/v4 站点模板迁入规则文档/v5 清除废的 `userFilesDir` 键，D-137） | unit-tests settingsLoadLegacyFile（旧文件可读、save 后写 v5）+ settingsUserFilesDir（v4 旧键迁 v5 被清） |
| `<保存根>/todos.json` | 待办列表 | 无版本号（字段稳定） | E10~E14（待办往返）+ I5（跨进程持久） |
| `<保存根>/intent-learn.json` | 意图学习表（确认过的说法；D-125 v2：version+entries+patterns，旧扁平格式兼容） | v2（version 字段；旧格式无版本号可读） | E35~E40+E75（意图匹配） |
| `<保存根>/conn-state.json` | 模型连通性自检结论（含 T-1033/D-138 新增 `toolCallsSupported`：布尔，仅两步探针第二步给出已知结论时写入，`true`=支持原生函数调用 / `false`=返回文本未发起 `tool_calls`；旧文件无该键读为未知 `-1`，对外 `-1/0/1` 三态；T-1034/D-139：探针被新对话打断（`abortCheck`）与 `requestId<=0` 的假事件一律不写入，不再出现收尾残留计时器误写 `lastModelFailReason`） | 无版本号（新增可选键向后兼容） | verify_conn_state.py（跨重启保留）+ E82（支持/不支持/未知/持久化跨重启一致）+ E83 ④⑤（id<=0 不写 / 探针打断不写） |
| `<保存根>/feishu-session.json` | 飞书连接状态快照 | 无版本号 | verify_auth_snapshot.py |
| `<保存根>/logs/DeskMate.log` | 默认滚动日志（T-948） | 2MB 上限滚一代（.1），会话头带版本 | E26 + crash_probe.py |
| `<保存根>/crash/DeskMate-<版本>-<时间>.dmp` | 崩溃 minidump（T-948） | 文件名带版本+时间 | crash_probe.py |
| `~/.workbuddy/desk-pet-progress.json` | WorkBuddy 进度快照（**跨产品**，B14 豁免） | 外部写入，只读 | F2/F5 |
| `~/.workbuddy/pet-task-snapshot.db` | WorkBuddy 任务快照库（**跨产品**，B14 豁免） | 外部写入，只读 URI（mode=ro&immutable=1） | F2/F5 |
| Windows 凭据管理器 | 飞书 token / AI apiKey / 站点令牌 / 搜索 Key | 不落明文（ICredentialStore） | cred-probe / feishu-cred-selftest |
| `<保存根>/conversation.json` | AI 配置（baseUrl/model/sessionStorage=conversations）；旧单会话数据（含 `messages`/`baseUrl`）作为首次启动迁移源 | T-914：无 index 且含 `messages`/`baseUrl` → 先备份 `conversation.json.bak` 再迁为 `default` 会话（幂等）；`storagePath()` 兼容 E60/E61 | E60/E61/E70 |
| `<保存根>/conversations/index.json` | 会话元数据索引（`{activeId,sessions:[{id,title,createdAt,updatedAt,count}]}`，只存元数据不存正文） | T-914 新格式 | E70 |
| `<保存根>/conversations/sessions/<id>.json` | 单会话正文（`{id,title,createdAt,updatedAt,messages:[...]}`）；**仅激活会话载入内存**，切换先存当前再按需读目标；非激活会话搜索逐个读后即释放 | T-914 新格式；`<id>` 白名单校验（防路径穿越） | E70 |
| `<保存根>/conversations/...`（迁移） | `DataPaths::relocate` ② 段递归搬 `logs/crash/images/cache/conversations`（含子目录，目标不覆盖、迁成功删旧） | T-914 更新 | E61/E70 |

---

## 五点五、自检命令行契约（D-89 / T-971）

| 参数 | 行为 | 消费方 |
|---|---|---|
| `--selftest` | 进程内行为断言，跑完 app.exit(0/1) | selftest.ps1 |
| `--only E28,E29` | **真定向**：只跑 A 档核心契约（恒跑）+ 指定编号，其余真跳过（打 SKIP） | selftest.ps1 -Only / 自动定向 |
| `--log <file>` | 日志落盘（GUI 子系统无 stdout） | selftest.ps1 |

**档位事实源**：`tools/dev/assertion_registry.py`（CORE/TRIGGERS/RETIRED/SERIAL_ZONE）。
C++ `app/selftest.cpp` 的 `kCore` 是其执行副本，`check-doc-sync [1]` 对账两侧一致。
**新增/删除断言必须同步注册表**；退役须登记 RETIRED + TESTING 退役表（编号可留空档）。

---

## 五点六、滚动容器契约（D-90 / T-973）

| 契约 | 内容 | 消费方 | 守护 |
|---|---|---|---|
| 页面级滚动唯一入口 | `ScrollArea.qml`（Flickable+Column）+ `AppScrollBar.qml`；pages/ 禁裸 ListView/Flickable/ScrollView/WheelHandler | 四页 QML | check-ui-spec R9 |
| ScrollArea 只读属性 | contentY/contentHeight/viewportHeight/atBottom/scrollable；方法 scrollToBottom()/scrollToTop()；stickToBottom 开关 | 页面 + C++ scrollStateJson | scroll-state 命令 |
| 滚动几何诊断 | `scroll-state` IPC 读当前页 ScrollArea（objectName: msgList/todoList/featureEntryList/settingsScroll） | verify_scroll_unify.py | check-command-table |
| 设置页卡片断环 | 卡片 Rectangle.implicitHeight ← 内部普通 Column.implicitHeight（非 ColumnLayout，避免锚定 parent 成环） | SettingsPage | 日志零 Binding loop |

**新增可滚动页面必须用 ScrollArea**（R9 强制），不得各写一套滚动条/行为。

---

## 五点七、工具注册表契约（D-92 / T-975）

| 契约 | 内容 | 消费方 | 守护 |
|---|---|---|---|
| 能力唯一事实源 | `CapabilityBus::registerTool(ToolSpec)`；ToolSpec={name,title,description,paramsJson,aliases,params,localCallable,slashUsage,directResult,category,handler}。插件 initialize() 注册、setEnabled(false)/shutdown() 注销 | AI 工具循环 + /技能菜单 + 功能页 | E32 + tool-list |
| 工具分类（D-100） | 每个注册工具必须声明 `ToolSpec.category`（合法值恰为功能页五类 id：todo/files/feishu/task/web（D-101 扩））；功能页按 category 过滤工具注册表自动派生条目（注册顺序即类内顺序），新增工具只声明一行即自动归位；飞书条目按 `feishuCapabilities()` 逐条生成、`query_feishu` 不单独成条 | FeatureManual + FeaturesPage | check-capability-sync B9 + E45 |
| 一份 handler 两条路 | AI 侧 buildToolsJson() 转 OpenAI tools；本地侧 runSlashCommand() 经 resolveCommand()+extractArgs() → invokeTool。**不得各写一份逻辑** | ConversationExtension | E32/E33 |
| 通用智能匹配（D-93） | ①命令识别=/前缀+aliases 别名表（resolveCommand：title→name→aliases）；②参数提取=按 params[].kind（path 正则提取/nl 取剩余），**不整串吞**（extractArgs 返回 args+leftover）；③问句路由=leftover 有AI交模型/无AI附提示；④无/无AI=含完整别名才命中否则引导。菜单只填纯命令不填占位符 | ConversationExtension + CapabilityBus | verify_smart_match |
| directResult 直呈 | create_todo/list_tasks 结果直呈用户不经模型转述（防编造，D-80）；取数工具（read_file）为 false | onToolCalls | E27/E32 |
| 工具循环上限 | kMaxToolRounds=5；取消/失败须清 m_toolContext 中断循环 | ConversationExtension | 代码评审 |
| 新插件最小变更 | 目录 + AppCore 登记表一行 + CMake + 测试；声明 aliases+params 即获智能匹配，核心零改动 | features/localfiles 样板 | diff 核验 |
| 话术静态化 | 用户可见文案在 interfaces/TextCatalog（具名常量）；解析词表/匹配关键词留原处 | 全仓 | grep 零散落花束 |
| 输入框复制粘贴（R10） | 所有 TextInput/TextArea/TextEdit 必须 selectByMouse:true（用户规则）；新输入框自动遵循 | 全 QML | check-ui-spec R10 |
| 意图匹配层（D-95；D-125 增强） | IntentResolver：normalize→学习表/模式表命中→SlashChannel(模糊命令)→RuleChannel(同义词表+窗口bigram)→否定询问否决（别/不要/不用须后接动作词）→ContextStore(TTL5min)→三信号置信度（残渣率+锚定强度扣分）→Arbiter(≥0.8执行/0.5-0.8候选/<0.5澄清)→Fallback候选。规则有否决权；单字同义词须本域锚点/路径token才0.9；有AI路径 tryAiAssist 承接/学习直达+限流冷却降级；唯一维护文档 docs/dev/INTENT-MATCHING.md（常驻不归档） | ConversationExtension/LocalSkillRouter | E35-E40+E75 |
| 工具意图语料（G-INTENT/B6+B6b） | 新工具必须声明 synonyms≥1+examples≥1，注册即纳入匹配；菜单/兜底示例从 examples 派生（G-SRC 同源）；**B6b（D-125）：synonyms 禁单字词**（单字通用词误匹配面大），豁免须行内 capability-allow B6b+≥6字理由 | 全插件 | check-capability-sync B6/B6b |
| 富 chip（G-CHIP/R11） | /命令必须走 CommandChip 原子对象（整体删/样式区分），禁纯文本填命令；参数区普通文本 R10 保持 | ChatPage | check-ui-spec R11 |
| 本地学习表（Ph4；D-125 v2） | learn 正映射/correct 负样本降权；**v2 含 patterns 段**（patternOf 掩码路径/URL/数字→{*}，learnPattern/correctPattern），落盘 **saveRoot/intent-learn.json**（DataPaths::intentLearnFile，D-111），旧扁平格式兼容读，**只存本地不上传**；会话切换/测试隔离经 resetIntentMemory+loadLearned 重载 | IntentResolver/LocalSkillRouter | E39/E40+E75+E60 |
| 文档四规则（D-96） | ①流程变更必重生成 `流程图/`；②功能新增必同步 功能介绍/需求路线图/README，**这三份只写结果性与当前状态**（历史留在 TASKS/DIRECTIVES，渲染层 result_only 剥离）；③不确定/待确认必记 docs/todo 含问题+下一步；④AI 文档按变更同步。**任务卡必写「## 同步检查」四项逐项**，「无需更新」须带原因 | 全仓文档 | check-doc-rules R1-R4 |
| 用户面文档生成 | `功能介绍.html`/`需求路线图.html` 由 gen-html-docs.py 生成，**禁手改**；已下线能力（gone）整条不渲染；功能类任务卡须声明 feature_ids 且条目在 FEATURE_GROUPS | gen-html-docs.py | --check + check-doc-rules R2 |
| 能力必须工具化（D-97 B7） | 面向用户的能力必须 `registerTool`；**能力存在≠模型能用**——buildToolsJson 只声明注册表，没注册=对用户不存在（飞书事故）。新增 features/ 模块须在 CAPABILITY_TOOL_MAP 登记（做工具 or 写 EXEMPT_REASON） | 全插件 | check-capability-sync B7 + E41 |
| 考勤可查上界（D-97） | 飞书 attendance 接口只收 [2019-07-01, 昨天]；越界整单拒（1220001）。clampAttendanceRange 钳制并**把缺失区间写进 note 随数据交模型**，绝不静默少算 | FeishuExtension | E42 |
| 结果流向（D-98 B8） | **取数类**（read_file/list_dir/list_tasks/list_todos/query_feishu/fetch_url）directResult=false，结果是给 AI 的原料，禁原样吐给用户；**动作回执类**（create/complete/remove_todo）=true 直呈防编造。tool 消息只传业务正文，不得序列化 {ok,result} 信封（模型会照念） | 全工具 | check-capability-sync B8 + E44 |
| 业务规则外置（D-103） | 工时口径等业务规则不硬编码，从规则目录加载；match_rule 只按目录列表+文件名匹配（不读内容），命中给完整路径供 read_file 解析；未匹配/目录不存在如实报+引导，绝不猜规则。规则目录默认 %LOCALAPPDATA%/DeskMateRule 可配 | features/rules + SettingsStore | E52/E54 + RuleMatch单测 |
| 本地文件写入（D-103） | write_file 相对名落固定用户文件目录（`保存根/用户文件`，DataPaths 唯一事实源、不可配置；D-137），纯文件名按扩展名分子文件夹、带子目录相对路径尊重结构；目录不存在自动创建；QSaveFile 原子写；..逃逸/空内容/超256KB拒绝；动作回执直呈。保存路径设置页可改可恢复默认（用户文件目录随之固定在保存根下，不单独配置） | features/localfiles + DataPaths + SettingsStore | E51/E53/E77 |
| 路径选择对话框（D-105） | 保存路径/规则目录「选择」按钮走 platform/NativeFolderDialog（纯 Win32 IFileOpenDialog，门禁禁 QtQuick.Dialogs）；经 Bootstrap 注入 systemDialog 上下文；取消/失败返回空串，调用方不改配置（绝不把空串当路径写入） | platform/NativeFolderDialog + SettingsEditDialog（saveDir/ruleDir 子窗口） | 截图核对 |
| 网络出口闸门（D-101 B10；D-109 重构） | features/ 下用 HttpClient 的模块必须经 WebPolicy；豁免须行内 capability-allow B10 ≥6字。**D-109 去白名单/每日限额，保留全网开关（默认关）**：开关关→仅已配令牌host放行（在配置的地方查），开关开→任意公网放行；http/https 协议校验+私有网段 IP 拒绝恒在（防 SSRF） | features/webread + integration/WebPolicy | E46/E48 + B10 |
| 站点令牌（D-101） | 令牌本体只存凭据管理器（键 web.token.<host>，R7）；元数据 host→scheme 存 SettingsStore；站点个人令牌 只对 REST API 生效（HTML 仍跳登录墙），配令牌的 配置了 API 模板的域走 REST 取正文 | WebReadExtension | 实测 Software Team 页 |
| 站点无关（D-102 B11） | 全工程禁具体站点名/公司域名；站点 API 适配只能用户配 URL 模板（{scheme}/{host}/{path}/{seg:N}/{title}）；令牌分 read/write（键 web.token.<host>.<access>，抓取只用 read，旧键自动迁移） | 全仓 + WebReadExtension | B11 + E50 |
| 凭据零入库（D-108 B12） | 凭据形态串（已知前缀+长串/敏感键赋值≥16位/Bearer后≥20位）全仓零残留；豁免行内 `secret-allow B12: ≥6字理由`；令牌/密钥只经 ICredentialStore（R7），上下文注入只含元数据不含令牌值 | 全仓 + AppCore 能力上下文 | B12 + E55 |
| 能力路由（D-108 B13；D-109 多层语义） | 路由唯一事实源 CAPABILITY-ROUTING.md 覆盖全部注册工具+搜索场景决策树（全网搜/站内搜/先站内后站外/查AI）；kSystemPrompt 含优先级句+「不得声称」+四层语义关键句；buildContext 注入 kCapabilityCtx（源：令牌站点/搜索Key/规则目录/飞书/保存目录/网页口径） | ConversationExtension + AppCore | B13 + E55 |
| 站点检索默认化（D-108；D-109；D-115 模板来源） | search_site 配只读令牌即可搜：规则目录站点模板规则文档里的 webSearchTemplate 优先，空=内置通用默认模板 {scheme}://{host}/search?q={query}（不再拒绝「未配检索模板」）；带只读令牌经 WebPolicy 闸门，结果交模型再 fetch_url；检索模板只在规则目录规则文档里配（web-search-set 已无），命令通道不再提供写模板命令 | WebReadExtension + SettingsStore + SiteTemplateDoc | E56/E57/E66 + check-command-table |
| 全网免费搜索（D-109） | web_search 接百度千帆百度搜索 API（每月1500次免费，POST /v2/ai_search/web_search，Bearer Key，search_source=baidu_search_v2）；**须全网开关开+配Key**（开关关拒绝含「全网开关」引导）；Key 只进凭据管理器（web.searchKey）；服务地址可配（webSearchEndpoint 默认千帆）；取数类B8交AI再fetch_url；web-open-net/web-search-key-set/web-search-endpoint-set 命令 | WebReadExtension + SettingsStore + SectionWeb/SettingsEditDialog | E58 + verify_web_search |
| 对话打开置底（D-109） | ChatPage msgList settled 标志+Connections(msgRepeater.onCountChanged) 首屏布局阶段补置底+Timer(150ms)锁定；布局完成后静默不打扰读历史（守D-88/D-90）；ScrollArea内置AppScrollBar | ChatPage + ScrollArea | verify_scroll_reply |
| 本地时间注入（D-101） | buildContext 注入当前本地时间+星期（kTimeCtx），相对时间以本机为准 | ConversationExtension | E49 |
| 工具执行线程模型（D-110） | 工具 handler 一律经 CapabilityBus.invokeToolAsync 在专属 worker 线程执行（禁 GUI 同步 invokeTool 网络工具）；结果 QueuedConnection 回调用方线程；投递目标须 moveToThread 到 worker 的上下文对象（QThread 对象本身在 GUI）；共享状态（配置/凭据/待办/飞书态/任务表）递归锁；HttpClient 请求队列多调用方排队；Scheduler 跨线程 BlockingQueuedConnection marshal 回 GUI；cancel 自增代号作废迟到回调；bus 析构先 join worker | CapabilityBus + ConversationExtension + CommandChannel + HttpClient + Scheduler | E59 + 约束27 |
| 存储收口（D-111） | 运行时路径一律经 DataPaths（saveRoot 读引导文件 data-root.json，唯一固定锚点）；禁自拼 ~/.workbuddy/系统temp/QStandardPaths 可写位置；改保存路径 relocate 迁移已有内容（新数据不覆盖、**迁成功删旧**）再写引导文件；迁移走后台线程（启动 std::thread+waitMigration，改路径 QtConcurrent）不卡界面+完成系统通知；QML 缓存经 QML_DISK_CACHE_PATH 落 cache/；凭据只进凭据管理器；跨产品读取须 storage-allow B14 ≥6字理由；迁移幂等（.legacy-migrated 标记）只动 DeskMate 前缀文件（logs 与 WorkBuddy 共用不整搬）；integration 回复图目录经组合根注入（不依赖 platform） | DataPaths + SettingsStore + AppCore + Bootstrap + main + 各 features | E60/E61/E62 + B14 + 约束28 |
| 界面文案 key 化（D-112） | `ui/assets/translate.json` 扁平 `{key:value}`（`#`+6 位数字，141 条）为界面文案唯一事实源，编译进 qrc `:/assets/translate.json`；QML 用上下文属性 `tr`（TextBridge，Bootstrap 在 engine.load 前注入）`tr.id("#xxxxxx")`，C++ 用 `TextBridge::t("#xxxxxx")`；占位符 `%1` 原样保留由调用方 `.arg()`，`\n` 为真换行；未知 key 返回 key 本身并 warn；QML 代码零 CJK、禁 `qsTr(`；`text-id-allow: <≥6字理由>` 可豁免；TextCatalog/安装器 .iss 不在此范围 | TextBridge + Bootstrap + translate.json + QML | E63 + check-text-id T1~T5 + 约束29 |
| 对话列表分页与置底（D-116） | 历史保留上限 500（FIFO），首屏窗口 30、分页 25；QML 只绑定 `conversation.visibleMessages`/`messageModel`，`messages()` 仍全量（诊断/持久化/上下文用全量）；`ScrollArea` `nearTop` 触发 `loadOlder()`（`loadingOlder` 防重入、`_initialBottomDone` 前不触发），头部插数据记锚点+`contentY` 补偿；每次进入/打开对话页（页面重建）触发一轮首屏置底，托盘唤起/重新显示主窗不补触底；滚动条空闲可见（`thumbOpacity>0`） | ConversationExtension + ConversationMessageModel + ScrollArea + AppScrollBar + ChatPage | E67 + 约束33 |
| 思考/工具元数据（D-116） | 消息对象可选字段 `time`（ISO）/`timeLabel`/`dateLabel`/`dateText`；assistant 消息带 `reasoning`（思考过程）与 `tools`（`{name,args,result,ok}`）——不进入正文、不参与上下文拼装，落盘后清空本轮元数据不跨轮残留；旧历史缺字段按空处理；`dateLabel` 只在跨天首条出现、`dateText` 每条带时间消息都有（分页窗口首行兜底分隔） | ConversationExtension + ChatPage | E67 + 约束33 |
| 模型回复多格式渲染（D-113） | 消息结构 `{role, content, format, images?}`：`format` 只认 `markdown`/`plain`，assistant 缺省 markdown、其余 plain，未知非空值 warn 回退 plain，旧历史 `messages()` 现算兼容，渲染不落盘，复制/上下文用原文；渲染走 `integration/MarkdownRender` 纯函数（仅 QtCore，白名单标签、原始 HTML 全转义、永不 `<img>`、链接仅 http/https 经 `isSafeExternalUrl`、6000 行截断、坏输入降级记 `warnings`）；`ConversationExtension::renderMessageHtml/renderStreamingHtml/openExternalLink`（拒 `javascript:`/`file:`/`data:`/`//`）；ChatPage 气泡/流式 RichText + `onLinkActivated`；诊断 `skill-menu-state` 增几何字段、`skill-scroll <y>`；`translate.json` `#000459`=「[图片]」 | MarkdownRender + ConversationExtension + ChatPage + ThemeTokens | E64 + unit_tests(46) + verify_markdown_render + 约束30 |
| 站点读搜能力增强（D-114 / T-997） | 站点键/凭据键/检索 host 一律 `normalizeWebHost`（trim、无协议补 http、取 host 小写、默认端口不带、非默认 `host:port`）；设置 v2→v3 迁移规范化四个站点映射键、提取显式协议入 `webSiteSchemes`、旧凭据键记入 `webLegacyCredentialHosts`（幂等）；`WebReadExtension::initialize` 调 `migrateLegacyCredentialKeys` 把旧键搬到 `web.token.<规范host>.<access>`（新键已有值不覆盖）；`integration/SiteSearchFormat` 纯函数（`cleanSiteText`/`formatSiteSearchJson`/`siteSearchHitsToText`/`resolveSiteScheme`/`expandSearchUrl`/`expandSiteApiTemplate` 含 `{param:name}`）；API 模板支持 `{scheme}/{host}/{path}/{query}/{param:name}/{seg:N}/{title}`；`results[].content` 包装识别；`fetch_url` 撞 302/登录墙/登录外壳空壳页且已配令牌无模板时追加「配置读取 API 模板」引导；`web-state` 增 `tokenHosts`（规范 host→scheme/access/siteScheme/apiTemplateSet/searchTemplateSet，绝不含令牌值） | SettingsStore + SiteSearchFormat + WebReadExtension + CommandChannel | E65 + unit_tests(56) + verify_site_search + 约束31 |
| 站点模板规则文档（D-115） | 模板唯一来源=规则目录（`SettingsStore::ruleDir()`）下固定文件 `站点模板规则.md`，每次启动读取（`WebReadExtension::initialize()` 调 `siteTemplateDocState()`），按规则目录+文件 mtime+大小惰性重读；`core/SiteTemplateDoc` 纯函数：`<!-- -->`/独立行 `//`、`#` 注释剥离、```` ```json ```` 围栏或裸写 JSON、顶层 `sites` 包装或直接 host 映射、对象项（`apiTemplate`/`searchTemplate`/`scheme`，简写 `api`/`search`，未知键/空项忽略）或字符串简写（=检索模板）、host 同 `normalizeWebHost` 口径；坏 JSON/结构不完整→空映射+error（`siteTemplateDocState` 报 `{path,error,sites}`）；`SettingsStore` 删除模板 setter、`webApiTemplate`/`webSearchTemplate` 只来自规则文档、`webSiteScheme` settings 优先空则回落文档 `scheme`、`kSchemaVersion=4` 迁移删旧 `webApiTemplates`/`webSearchTemplates`（保留 `webSiteSchemes`）；`CommandChannel` 删 `web-api-set`/`web-search-set`、`web-state` 增 `siteTemplateDoc`；`RulesExtension::match_rule` 排除 `站点模板规则.md`；界面只配令牌（`SectionWeb` 无高级选项，D-123）、`translate.json` 141 条；规则目录没配模板只配令牌读不了/检索走默认模板属预期 | SettingsStore + SiteTemplateDoc + WebReadExtension + RulesExtension + CommandChannel + SectionWeb | E66 + unit_tests(62) + verify_site_search + verify_web_search + 约束32 |
| 技能菜单非必需（D-98） | / 菜单是**可选浏览入口**，不是使用前置步骤；纯自然语言即可触发全部能力（有AI走function calling，无AI走IntentResolver） | ChatPage / ConversationExtension | E35-E40 + 实测三例 |

**免费通道已彻底删除**：仅付费 OpenAI 兼容接口；configured=customReady（地址+模型+密钥齐全）；未配置给引导，/技能仍可用。defaultBaseUrl/customEnabled/usingDefault/authOptional/conv-custom 不得复活。

---

## 五点八、多会话接口契约（T-914 / D-118）

`ConversationExtension` QML 面新增（QML 只读 `sessionList/activeSessionId/activeSessionTitle`，调用 `Q_INVOKABLE`）：

- 属性：`sessionList`（`QVariantList`，每项 `{id,title,createdAt,updatedAt,count,updatedLabel,active}`）、`activeSessionId`、`activeSessionTitle`。
- 方法：`newSession()`（新建并激活，返新 id）、`switchSession(id)`（先存当前再懒加载目标，返 bool）、`renameSession(id,title)`、`deleteSession(id)`（删唯一会话自动建空默认会话）、`searchSessions(keyword)`（返 `[{id,title,titleMatch,matchCount,firstIndex,snippet,count,updatedLabel}]`，摘要≤74；非激活会话逐个读文件不驻留）、`sessionState()`（诊断用）。
- 信号：`sessionsChanged()`（元数据变化）、`activeSessionChanged()`（激活会话变化；ChatPage 监听并复位页面态）。
- 诊断（`AppShell::chatUxStateJson` 新增）：`moreSessionItemFound/Text`、`sessionPanelFound/Visible/Width/Height/X`、`sessionListCount/Empty`、`sessionEmptyText`、`sessionSearching`、`sessionKeyword`、`sessionRenameOpen/Text/TargetId`、`sessionDeleteTargetId/Title/Count/ConfirmVisible`、`sessionActiveId/Title`、`sessionListItems`（按 `searching` 取搜索结果或列表项）。
- 测试钩子（`AppShell`）：`chatSessionsOpenForTest`、`chatSessionPickForTest`、`chatSessionNewForTest`、`chatSessionSearchForTest`、`chatSessionRenameForTest`、`chatSessionDeleteAskForTest`、`chatSessionDeleteDoForTest`。
- `DataPaths` 新增：`conversationsDir()`、`conversationsIndexFile()`、`conversationSessionsDir()`；`relocate` 递归搬 `conversations`。

---

## 五点九、对话附件与时间角标契约（T-1000 / D-119）

- **消息字段**：每条消息可带 `files`（`QList<QVariantMap>`，每项 `{path,name,kind,size,isDir}`，`kind∈text/folder/doc/binary/image/missing`）落盘；图片仍走 `images`（不进 `files`）；附件文本内容不落盘，`ConversationExtension::buildContext()` 现读现拼；`LocalFilesExtension::read_file` 新增 `offset/limit` 参数与 `kReadOffsetNote/kReadMoreNote/kFormatUnsupported/kReadBadRange/kOffsetBeyond` 文案。
- **模型角色**：`ConversationMessageModel` 新增 `MsgFilesRole`（角色名 `msgFiles`，`QVariantList`，无附件为空列表）；气泡绑定 `model.msgFiles` 渲染 `bubbleFiles_<index>` chip。
- **`ConversationExtension` QML 面新增**：`kMaxImageCount=10`、`kMaxAttachFiles=20`、`kMaxAttachTextBytes=64*1024`；`Q_INVOKABLE sendMessageWithAttachments(text, imagePaths, filePaths)`（带附件发送；本地自然语言/意图否决分支要求 `filePaths.isEmpty()` 才走）、`classifyPaths(paths)`（返 `[{path,name,kind,size,isDir,error}]`，`kind∈missing/folder/image/doc/binary/text`，去重；不可用时 `error` 为原因文案，图片 >10MB 记 `kImgTooLarge`）、`maxImages()`、`maxAttachFiles()`；`timeLabel` 改由 `timeBadgeLabel` 生成（今日 `HH:mm`／昨天 `昨天 HH:mm`／同年更早 `M月d日 HH:mm`／跨年 `yyyy年M月d日 HH:mm`）。
- **`TextCatalog` 新增常量**：`Conv::kImgTooMany/kAttachPlaceholder/kAttachTooMany/kAttachMissing/kAttachIntro/kAttachTextHeader/kAttachTextTruncated/kAttachTextBinary/kAttachTextMissing/kAttachFolder/kAttachDoc`、`Local::kFormatUnsupported/kReadBadRange/kOffsetBeyond/kReadOffsetNote/kReadMoreNote`；`translate.json` 新增 `#000510/#000511/#000512`（185 条）并改 `#000066`。
- **诊断（`AppShell::chatUxStateJson` 新增）**：`pendingImageCount/pendingImagePaths/pendingFileCount/pendingFiles/pendingHasFiles/maxImages/maxAttachFiles/dropActive/pasteHint/inputAreaHeight/pendingStripVisible/inputAreaFound/inputAreaActualHeight/dropAreaFound/dropAreaWidth/dropAreaHeight/bubbleFilesFound`。
- **测试钩子（`AppShell`）**：`chatDropForTest(QStringList urlsOrPaths)`、`chatPasteImageForTest()`、`chatRemovePendingImageForTest(int index)`、`chatRemovePendingFileForTest(int index)`、`chatSendForTest()`。
- **视觉树查找**：`Repeater` delegate 上的 `objectName` 只能沿 `QQuickItem::childItems()` 找；`findVisualByObjectName` 为本契约专用递归（见 §二 `bubbleFiles_<index>`）。

## 五点十、文档正文抽取与飞书云文档搜索契约（T-1035 / D-140）

- **`DocumentText`（`integration/DocumentText.h`）**：`DocumentTextResult{ok,encrypted,noText,truncated,text,error}`；`isDocumentSuffix/isLegacyDocSuffix/documentKindName`；`extractDocumentBytes(bytes,suffixLower,maxBytes)`、`extractDocumentText(path,suffixLower,maxBytes)`、`inflateRawForTest(in,out,maxOut)`。扩展名口径：docx/xlsx/pptx/pdf 可抽取，doc/xls/ppt 仅报旧版不支持；`read_file` 文档分支抽取传 `maxBytes=0`（不截断，T-1037/D-142 起；此前传 `kMaxReadBytes`=256KB 会让 `totalChars` 变成截断后长度、大文档续读永远越界），`totalChars` 为完整字符数，`offset/limit` 按**字符**切分（默认首段 262144 字符、`kMaxReadChunkBytes`=1M 封顶；文本仍按字节）。0 字节文本文件 `offset=0` 返回 `ok=true` 且空内容（`offset>0` 仍 `kOffsetBeyond`）。
- **`FeishuDocSearch`（`integration/FeishuDocSearch.h`）**：`extractFeishuDocSearchQuery(text)`（空串=反问）、`buildFeishuDocSearchBody(query,pageSize=15)`（`doc_filter`/`wiki_filter` 均 `only_title:false`）、`formatFeishuDocSearchResult(body,query,&text,&error)`、`cleanFeishuHighlight(raw)`。接口常量：`POST https://open.feishu.cn/open-apis/search/v2/doc_wiki/search`，scope `search:docs:read`。
- **飞书能力 `docsearch`**：`findFeishuCapability("docsearch")`（scope `search:docs:read`、readOnly、requiresRange=false、keywords 云文档/知识库/飞书文档）；`FeishuExtension::queryCapability(capability,fromDate,toDate,query)` 第 4 参数为关键词（空→反问 `kFeishuDocSearchClarify`，权限失败附 `hint`）；`runIntent("docsearch",userText,&data,&err)` 抽词失败返回 false 且 error 为反问文案。
- **命令通道**：`feishu-query <capability> | <from> | <to> | <query>`（第 4 段为关键词，docsearch 必填；回复 `data` 为格式化文本、`hint` 为权限指引）。
- **对话层**：`ConversationExtension::startFeishuBridgeAsync` 遇反问文案（`feishuDateClarification()` 或 `kFeishuDocSearchClarify`）直接以助手消息回复、不调模型；其余结果并入首条 system 上下文。
- **文案常量**：`Text::Conv::kFeishuDocSearchToolDesc/Clarify/Empty/Head/Item/More`、`Text::Local::kDocNotZip/Zip64/Corrupt/UnsupportedCompression/Encrypted/NoText/PdfNoText/LegacyUnsupported/SheetHeader/SlideHeader/TruncatedNote/ReadOffsetNote/ReadMoreNote/OffsetBeyond`；`translate.json` `#000571`=「搜索云文档」。

## 五点十一、模型请求体护栏与 finish_reason 截断契约（T-1036 / D-141）

- **请求体护栏（`OpenAiLlmClient::sendChat`）**：`frequency_penalty=0.3`、`presence_penalty=0.2` 两键（`kFrequencyPenalty`/`kPresencePenalty`）；**不再带 `max_tokens`**（T-1036/D-141 移除：对推理型模型该上限同时限制思考+正文，长任务会被截断成「只有思考没有正文」）。服务端 400 明确不支持两惩罚键之一 → `looksLikeUnsupportedGuardParam` 只认两键、去两参数同 id 重发一次并记 `m_guardParamsAllowed=false`（之后不再带）。E81 ⑦、E86 ① 守。
- **`finish_reason` 记录**：`m_finishReason` 每轮 `resetRequestState` 清空，`parseReadyRead` 取 `choice.finish_reason` 最后一次非空值；`"length"` = 单轮输出到上限被服务端截断（思考/正文/工具参数都可能是半截）。
- **`onFinished` 截断分流（`truncated = m_finishReason == "length"`）**：
  - 工具调用轮且截断 → `failed(id, Text::Llm::kToolCallTruncated)`，**不** emit `toolCallsReceived`（残缺参数不执行）；
  - 空正文且截断 → `failed(id, m_sawReasoningOnly ? Text::Llm::kReasoningTruncated : Text::Llm::kTruncatedEmpty)`（不再报「换个模型」）；
  - 有正文且截断 → `finished(id, m_fullText + "\n\n" + Text::Llm::kTruncatedPartial)`；
  - 非截断空正文维持原 `kReasoningOnly`（有思考）/ `kNoContent`；正常 `stop` 原样 `finished(id, m_fullText)`；截断时打 `qWarning`（reasoning/fullText/toolCalls 字数）。
- **文案常量（`Text::Llm`）**：`kReasoningTruncated`、`kTruncatedEmpty`、`kTruncatedPartial`、`kToolCallTruncated`；原 `kReasoningOnly`/`kNoContent`/`kBadToolCall` 保留。
- **守护断言**：E81 ⑦（请求体不含 `max_tokens` + 两惩罚 + 降级包不含两者）、E86（7 场景覆盖上述四类分流 + 正常 stop / 正常 tool_calls 不误伤）。

---

## 五点十二、本地工具提参与文件读取契约（T-1037 / D-142）

- **待办本地提参（`core/AppCore.cpp`）**：`complete_todo`、`remove_todo` 的 `params` 为 `[{name:"id", kind:"nl"}]`（`name` 必须与 handler 读取的 `args["id"]` 一致；T-1037 前误写 `"nl"` 导致 `/完成待办`、`/删待办` 本地命令必失败）。`paramsJson` 仍声明 `id` 给模型，两路同键。
- **`CapabilityBus::extractArgs` 的 `kind` 口径**：
  - `kind="path"`：只认盘符 `X:/…`、UNC `\\…`、引号包裹路径（`pathRe`），用于 `read_file`/`list_dir` 等只接受绝对路径的能力；
  - `kind="file"`：同 `path` 优先；未命中时按空白分隔 token 扫**第一个**「含 `/` 或 `\`」或「`主名.扩展名`（扩展名首字符字母、总长 ≤12 位，`fileTokenRe`）」的 token（去引号），只摘掉该 token，前后剩余文本原样留给后续 `nl`（`content`）；`1.2` 这类小数不误当文件名；找不到则插空串由 handler 如实报错。用于 `write_file`（纯文件名/相对路径由 `userFileTarget` 落 `保存根/用户文件/<类别>/`）；
  - `kind="host"`：句首域名；`kind="nl"`：取剩余全部文本。
  - `localToolList()` 的 `paramHint` 按 `kind` 生成：`path`→「粘贴或输入文件/目录路径」、`file`→「输入文件名或路径，如 报告.txt」、`nl`→「输入内容，如「明天九点 交周报」」。
- **本地命令链路**：`LocalSkillRouter::runSlashCommand` → `extractArgs(*spec, argStr)` → `invokeToolAsync`（与 `IntentResolver` 共用同一提参）；`/完成待办 <id>`、`/删待办 <id>`、`/写入文件 <文件> <内容>` 均走此链路。守：E87 ① ②、单测 `extractArgsFileKind`/`extractArgsTodoIdKind`。
- **`ConversationExtension` 工具压制**：`m_suppressTools = trimmed.isEmpty() ? false : m_skills->isNegationOrQuery(trimmed)`、`m_lastUserText = trimmed`、`m_pseudoRetry = false` 在 `sendMessageWithAttachments` 公共路径（校验图片/附件与 AI 配置之后、所有消息形态）按本轮文本重算，不再只在「纯文本+无图无附件」分支赋值；空文本（纯图片/附件）固定不压制。守：E87 ⑤。
- **`DocumentText` 抽取上限**：`extractDocumentBytes/extractDocumentText(bytes/path, suffixLower, maxBytes)` 中 `maxBytes=0` 表示不截断；`read_file` 文档分支传 0，`doc.truncated` 恒 false（`Text::Local::kDocTruncatedNote` 常量保留为死代码）。

---


## 六、维护规则

1. 新增隐式契约（上下文属性/objectName/命令/信号/持久化文件）→ 登记到对应节。
2. 改动契约条目 → 同步改守护断言 + 消费方，跑 selftest 验证。
3. 本表由 `check-capability-sync.py` 部分守护（信号订阅/qrc 可达）；
   objectName/命令协议的「含义相符」仍需人读（半自动，如实标注）。
