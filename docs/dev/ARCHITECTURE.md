# 架构设计 ARCHITECTURE

> 回答"代码放哪一层、层与层怎么依赖、外部系统怎么接入"。
> 本文是分层的**唯一事实源**；`tools/dev/check-deps.py` 按本文规则自动校验。
> 编译器不管的隐式契约（QML 上下文属性/objectName/命令协议/信号接线/持久化格式）见 [IMPLICIT-CONTRACTS.md](IMPLICIT-CONTRACTS.md)。
> 多AI协作规范（共享文件串行区/新功能四问/显式契约先冻结/交叉评审制度化）见 [WORKFLOW.md §六](WORKFLOW.md#六多ai协作规范t-957--d-82-制度化源架构评审第四章规则-2349)。

---

## 一、设计目标

| 目标 | 对应用户指令 | 实现手段 |
|---|---|---|
| 功能可增删 | ④ 功能解耦 | 一功能一目录，实现 `IFeature` 接口，内核零业务依赖 |
| 外部系统可替换 | ① 支持外部接口 | 集成层只暴露抽象接口，具体系统（飞书/WorkBuddy）是可替换实现 |
| 表现形态可替换 | ① 定位可能变化 | 表现层只依赖内核公开接口，不反向注入 |
| 缺陷可隔离 | ④ 后期大量缺陷修复 | 单向依赖 + 构造注入 + shutdown 契约，任一模块可独立替换 |

---

## 二、六层分层

```
┌──────────────────────────────────────────────────────┐
│  表现层 Presentation    ui/qml（主窗 + 四页）          │  主窗外壳 + 导航四页（宠物形态已删，T-288）
├──────────────────────────────────────────────────────┤
│  能力层 Features         features/<name>/             │  一功能一目录：workbuddy / feishu / todo / conversation / manual（能力表数据源，非 IFeature）
├──────────────────────────────────────────────────────┤
│  集成层 Integration      integration/                 │  IConnector / IHttpClient / ICredentialStore / IScheduler
├──────────────────────────────────────────────────────┤
│  内核 Core               core/                        │  生命周期、外壳与托盘、设置、能力总线（CapabilityBus）、扩展管理
├──────────────────────────────────────────────────────┤
│  平台层 Platform         platform/                    │  Win32：自启、单实例
├──────────────────────────────────────────────────────┤
│  契约 Interfaces         interfaces/                  │  纯虚接口：IFeature / ITaskSource
└──────────────────────────────────────────────────────┘
```

⚠ **本图的纵向顺序 = 依赖方向，越靠下越底层**（箭头一律向下）。
所以 `interfaces/` 必须在 `platform/` 之下——依赖表里 `platform → interfaces` 说的就是这件事。
历史版本的图把 Interfaces 画在 Platform 之上，与依赖表**自相矛盾**，会让接手方以为
"interfaces 可以依赖 platform"（外部 AI 核对时发现，补充清单第 11 条）。以本图 + 下表为准。

`app/main.cpp` 不在图里：它是**表现层入口**，允许依赖全部层。注意真正的**组合根**
（`new` 各 features 并连线）在 `core/AppCore.cpp`，见依赖表下方的例外说明。

### 物理隔离（T-947 / D-80，架构 P1-3）

分层不再只靠 `check-deps.py` 扫文本——**按层拆静态库，用链接关系焊死依赖方向**：

```
dm_features    → dm_integration dm_core dm_interfaces
dm_integration → dm_core dm_interfaces Qt5::Network/Sql/Concurrent
dm_core        → dm_platform dm_interfaces Qt5::Gui/Quick（AppShell 欠账已登记）
dm_platform    → dm_interfaces Qt5::Core/Gui/Network
dm_interfaces  → Qt5::Core（header-only）
DeskMate(app)  → 全部（组合根表面，唯一知道所有层的地方）
```

反向依赖在**链接期**失败（脚本可被绕过，链接器绕不过）。exe 只编 app 层
（main/Bootstrap/TodoAdapter/Diagnostics/selftest），其余各层经静态库链接。
组合根例外（AppCore/CommandChannel include features/integration）在静态库形态下
天然成立：core 库不链接 features，扩展符号由最终 exe 链接时解析。

**依赖规则（只能向下，禁止反向）**：

| 层 | 允许依赖 | 禁止依赖 |
|---|---|---|
| app | 全部 | — |
| 表现层（ui/qml、app/main.cpp） | core / platform / interfaces / integration | 其他 features |
| 能力层（features/*） | core / platform / interfaces / integration | 其他 features |
| 集成层 | interfaces | core / platform / features / app |
| 内核 | interfaces / platform | features / integration / app |
| 契约 | 无 | 全部 |
| 平台层 | interfaces | core / features / integration |

**两个必须知道的例外（否则规则与代码永远对不上）**：

1. **组合根例外**：`core/AppCore.cpp` 的 `setupExtensions()` 直接 `new` 各 features 并
   include 其头文件——它就是事实上的组合根。`core/CommandChannel.cpp`（T-937 抽离的命令通道，
   AppCore 友元）按命令分发到具体扩展，同属组合根表面。这两条已在 `check-deps.py` 的
   `COMPOSITION_ROOT` 白名单里**显式登记**，只对这两个文件生效，不外溢到整个 `core/`。
   其它 `core/` 文件（如 `AppShell.cpp`）仍严格禁止依赖 features；需要跨层能力时走
   回调注入（正例：`AppShell::setTodoSource` 的 `parseFn`，它让 core 不依赖
   `features/todo/TodoIntent.h` 也能用上自然语言解析）。

2. **Win32 欠账**：`core/AppShell.cpp` 直接 `#include <windows.h>`，负责托盘
   （`Shell_NotifyIconW`）、图标（`LoadImageW`）、托盘菜单（`AppendMenuW`），约 12 处调用。
   所以「`platform/` 是唯一 Win32 依赖点」**不成立**。托盘与主窗生命周期强耦合
   （隐藏/唤回都经托盘），硬拆到 `platform/` 只多一层纯转发，故暂不拆；
   但**真做跨平台时，`AppShell.cpp` 的托盘代码同样要重写**，不能只替换 `platform/`。

---

## 三、集成层接口定义（阶段 5 实现骨架）

全部为纯虚类。**归属规则**：被内核实现的接口放 `interfaces/`；只被能力层/集成层实现的放 `integration/`。能力层只依赖接口，不依赖任何具体外部系统。（`INotificationSink` 已删 T-934：通知统一走 `CapabilityBus::notify()` → 外壳订阅，不再需要第二条注入路径。）

### 3.1 IConnector — 统一外部系统接入

```cpp
class IConnector {
public:
    virtual ~IConnector() = default;
    virtual QString id() const = 0;              // "feishu" / "workbuddy" / ...
    virtual ConnectorState state() const = 0;    // Disconnected / Connecting / Connected / Error
    virtual void connect() = 0;
    virtual void disconnect() = 0;
    virtual QStringList capabilities() const = 0; // 该连接器提供的能力，如 {"messages", "calendar"}
};
```

### 3.2 IHttpClient — 联网基建

```cpp
class IHttpClient {
public:
    virtual ~IHttpClient() = default;
    // 同步 GET/POST（在 worker 线程调用）；失败返回 nullopt 并记录 lastError
    virtual std::optional<QByteArray> get(const QString &url, int timeoutMs = 10000) = 0;
    virtual std::optional<QByteArray> post(const QString &url, const QByteArray &body,
                                           const QMap<QString, QString> &headers = {}, int timeoutMs = 10000) = 0;
    virtual QString lastError() const = 0;
};
```

### 3.3 ICredentialStore — 凭据存取

```cpp
class ICredentialStore {
public:
    virtual ~ICredentialStore() = default;
    virtual bool set(const QString &key, const QString &secret) = 0;   // Windows 凭据管理器
    virtual std::optional<QString> get(const QString &key) const = 0;
    virtual bool remove(const QString &key) = 0;
};
```

### 3.4 IScheduler — 定时与延迟任务

```cpp
class IScheduler {
public:
    virtual ~IScheduler() = default;
    virtual int scheduleDelay(std::function<void()> fn, int delayMs) = 0;   // 返回 taskId
    virtual int scheduleInterval(std::function<void()> fn, int intervalMs) = 0;
    virtual void cancel(int taskId) = 0;
};
```

### 3.5 通知出口（T-934 起走总线，无独立接口）

通知统一经 `CapabilityBus::notify(extensionId, title, body)` → `notificationPosted` 信号 → `AppShell` 订阅 → 抑制规则（开关关 → 静默）→ 系统通知。原 `INotificationSink` 接口与 `TodoExtension` 的 sink 形参已删（T-934）——自 T-281 起无实现者、恒传 nullptr，是死参数。

### 3.6 线程模型（D-110 / T-993）

**GUI 主线程只做发起与收结果，网络等待全在后台线程。** 工具 handler（fetch_url/search_site/web_search/query_feishu）经 IHttpClient 同步等网络（15~25s/条），若在 GUI 线程执行会钉死事件循环→界面冻结（用户截图实证）。线程分工：

| 线程 | 职责 | 关键对象 |
|---|---|---|
| GUI 主线程 | QML 渲染、用户交互、工具发起、结果回调处理、续问模型 | AppShell/ConversationExtension/SettingsStore(QML绑定) |
| 工具 worker 线程 | 执行工具 handler（含网络等待）、飞书桥取数 | CapabilityBus::m_toolWorker（QThread + moveToThread 上下文对象） |
| HTTP worker 线程 | QNetworkAccessManager 实际收发 | HttpClient::m_worker（请求队列串行） |

- **invokeToolAsync**：CapabilityBus 拷 handler 投 worker 执行，结果经 `Qt::QueuedConnection` 回调用方线程（GUI）。⚠ QThread 对象本身活在 GUI 线程，须用 `moveToThread` 到 worker 的上下文对象作投递目标，否则投错线程。
- **共享状态加锁**：SettingsStore/WindowsCredentialStore/TodoExtension/FeishuConnector/FeishuOAuthBackend(token缓存)/WorkBuddyLinkExtension(m_tasks) 用递归锁（GUI 写 vs worker 读）；CapabilityBus 注册表/任务源加锁（拷副本锁外执行防死锁）。
- **HttpClient 请求队列**：原单指针只支持一个在途请求，多调用方并发会互相覆盖→改 QQueue 排队串行，各自条件变量等自己的。
- **Scheduler 线程亲和**：QTimer 必须在 GUI 线程创建/启停；worker 调 scheduleDelay/cancel 经 `BlockingQueuedConnection` marshal 回 GUI。
- **取消语义**：cancel/清历史自增代号（m_localToolGen/m_feishuBridgeGen/m_toolBatchRequest），worker 在途请求完成后按代号失配丢弃迟到回调，不续问不写历史。
- **析构顺序**：CapabilityBus 析构先 quit+wait worker（30s 兜底 terminate）再删上下文对象，回调不悬空。
- **断言 E59** 守：handler 在 worker（id≠GUI）+回调回 GUI+阻塞期间 GUI 事件循环不冻结。

### 3.7 存储收口（D-111 / T-994）

**运行时文件/配置/缓存一律进用户配置的保存根，禁外部目录（用户铁律）。** 旧实现写 `~/.workbuddy/`（撞 WorkBuddy 目录）+宠物旧名+系统 temp，已收口。

- **唯一事实源 `platform/DataPaths`**（纯静态、递归锁，worker/GUI 并发安全）：`saveRoot()` 读固定引导文件 `%LOCALAPPDATA%/DeskMate/data-root.json` 的 saveRoot（未配回落引导目录）；十个运行时路径（settings/conversation/todos/intent-learn/conn-state/feishu-session/logs/crash/images/cache）全在 saveRoot 下，文件名去宠物旧名。QML 磁盘缓存经 `QML_DISK_CACHE_PATH` 落 cache/（main.cpp 启动早期设置）。
- **改保存路径即迁移**：`DataPaths::relocate(newRoot)` 把旧根六文件+logs/crash/images/cache 搬新根，**复制成功后删除旧文件**（用户「迁移完成旧路径内容删掉」；目标已存在不覆盖、旧保留避免丢新数据）；QML 走 `SettingsStore::setSaveDirAsync`——relocate 在 QtConcurrent 后台线程跑（不卡界面），完成回 GUI 应用新根+touchAndSave+发 saveDirChanged→AppCore 系统通知。断言 E61。
- **迁移后台线程+提示**：启动迁移 `migrateLegacyAsync`（std::thread detached + std 条件变量，不依赖 Qt 事件循环）；`SettingsStore::load` 读设置前 `waitMigration` 等完成（通常亚毫秒）；`lastMigrationMoved` 记搬动数，Bootstrap 建好 shell 后补发系统通知（0=无旧数据不提示）。断言 E62。历史 .migrated 留底一次性清理。
- **模型回复多格式渲染（D-113 / T-996）**：`integration/MarkdownRender.*` 是纯函数渲染层（仅 QtCore，可单测）——白名单标签、原始 HTML 全转义、永不 `<img>`、链接仅 http/https 经 `isSafeExternalUrl`；`features/conversation/ConversationExtension` 增消息 `format` 字段语义（markdown/plain，assistant 缺省 markdown、旧历史 `messages()` 现算兼容、未知回退 plain、复制/上下文用原文）与 `renderMessageHtml/renderStreamingHtml/openExternalLink`；`ui/qml/pages/ChatPage.qml` 气泡/流式 RichText + `onLinkActivated`，`/` 技能菜单固定最大高度（`skillRowH:64`/`skillMaxRows:6`）+ 内部 `ScrollArea`（`skillMenuScroll`）；`ui/qml/ThemeTokens.qml` 增 md* 令牌；断言 E64，unit-tests 46 passed。
- **站点读搜能力增强（D-114 / T-997）**：`integration/SiteSearchFormat.*` 纯函数层（仅 QtCore，可单测）：`cleanSiteText` 去高亮标记/HTML 实体/零宽空白、`formatSiteSearchJson` 统一解析站点检索响应（`results` 包裹 `content` 与扁平 `items` 均识别、相对链接以 origin 补全、非候选列表回退原文）、`siteSearchHitsToText` 编号候选文本、`resolveSiteScheme` 协议判定（模板字面协议 > 站点显式协议 > https）、`expandSearchUrl`（`{query}` URL 编码）、`expandSiteApiTemplate`（`{scheme}/{host}/{path}/{query}/{param:name}/{seg:N}/{title}`，未识别占位符报错）。`core/SettingsStore` 导出 `normalizeWebHost`，全部站点元数据键统一归一，设置 v2→v3 迁移规范化键并记录旧凭据键备忘（`webSiteSchemes`/`webLegacyCredentialHosts`）；`features/webread/WebReadExtension` 启动时搬迁旧凭据键，`search_site` 净化输出、`fetch_url` 兼容 `results[].content` 与 `{param:name}`、登录墙/空壳页追加「读取 API 模板」引导（`TextCatalog::kLoginWallApiHint`）；`core/CommandChannel` 的 `web-state` 增 `tokenHosts` 诊断（不含令牌值）；断言 E65，unit-tests 56 passed，`tools/test/verify_site_search.py` 覆盖真链路。
- **站点模板规则文档（D-115 / T-998）**：`core/SiteTemplateDoc.*` 纯函数层（仅 QtCore，可单测）：`siteTemplateDocFileName()` 固定规则目录下的 `站点模板规则.md`；`parseSiteTemplateDoc(text)` 先剥 `<!-- -->`（可跨行）与独立行 `//`、`#` 注释，再解析 ```` ```json ```` 围栏或裸写的 JSON 对象（顶层 `sites` 对象为站点映射，否则整个对象为 host→配置；值可为对象 `apiTemplate`/`searchTemplate`/`scheme`=`http`|`https`（简写 `api`/`search`，未知键忽略、空项忽略）或字符串=检索模板；host 同 `normalizeWebHost` 口径归一；坏 JSON/结构不完整→空映射+error；无文件→空映射）；`findSiteTemplateDocPath`/`loadSiteTemplateDoc` 读规则目录。`core/SettingsStore` 成为模板唯一来源：`kSchemaVersion=5`，v4 迁移删除旧 `webApiTemplates`/`webSearchTemplates`（保留 `webSiteSchemes`），v5 清除取消可配置项后废除的 `userFilesDir` 键（D-137）；`webApiTemplate`/`webSearchTemplate` 只查规则文档映射（`loadSiteTemplateDocLocked()` 按规则目录+文件 mtime+大小缓存惰性重读）；`webSiteScheme` settings 优先、空则回落文档 `scheme`；`siteTemplateDocState()` 返回 `{path,error,sites}`；删除模板 setter。`features/webread/WebReadExtension::initialize()` 启动加载规则文档；`features/rules/RulesExtension::match_rule` 排除 `站点模板规则.md`；`core/CommandChannel` 删除 `web-api-set`/`web-search-set`，`web-state` 输出 `siteTemplateDoc`（`tokenHosts` 模板有无来自规则文档）。界面 `ui/qml/settings/SectionWeb.qml` 只配令牌（无高级选项/模板输入框；D-123 行式+子窗口）；引导话术（`TextCatalog`/`SiteSearchFormat`/`AppCore` 能力上下文）指向规则目录「站点模板规则.md」；规则目录没配模板只配令牌时读不了/检索走内置默认模板，属预期。
- **对话列表分页与体验（D-116 / T-999）**：`features/conversation/ConversationExtension.*` 改为分页窗口——历史保留上限 `kMaxMessages=500`（FIFO 截旧），首屏只渲染 `kInitialWindow=30`、上滑每次扩 `kPageSize=25`（`visibleMessages/totalCount/loadedCount/loadedStart/hasMoreOlder/loadOlder`），`messages()`/`messagesJson()` 仍全量（诊断/持久化/上下文不受窗口影响）；消息带 `time/timeLabel(HH:mm)/dateLabel/dateText` 与模型回复的 `reasoning`/`tools` 元数据（随 assistant 消息落盘、不污染正文、不跨轮残留）；`renderMessageHtml` 加渲染缓存（同输入/格式/主题命中，换主题失效）；新增 `features/conversation/ConversationMessageModel.*`（`QAbstractListModel`，`resetRows/appendRow/prependRows/removeFirst/clearAll`，QML Repeater 绑定 `conversation.messageModel`）。`ui/qml/ScrollArea.qml` 增 `nearTop/nearTopThreshold` 与初置底/锚点补偿；`ui/qml/AppScrollBar.qml` 可见策略 + `thumbOpacity`；`ui/qml/pages/ChatPage.qml` 分页展示/加载提示/日期分隔/时间/思考工具折叠卡片/每次进入置底（每次页面重建触发一轮）。`core/AppShell.*` 诊断优先可见实例并输出 `thumbOpacity/nearTop`；`core/CommandChannel.cpp` 增 `conv-inject-time`/`conv-sim-reasoning`/`conv-sim-tool`/`conv-finish`/`conv-page-state`；断言 E67。
- **界面文案 key 化（D-112 / T-995）**：`ui/assets/translate.json`（扁平 `{key:value}`，qrc `:/assets/translate.json`）是界面文案唯一事实源；`interfaces/TextBridge`（QObject，仅 QtCore）是唯一运行时入口——QML 经 Bootstrap 在 `engine.load` 前注入的上下文属性 `tr` 调 `tr.id("#xxxxxx")`，C++ 调静态 `TextBridge::t("#xxxxxx")`；未知 key 回退 key 本身并 warn；门禁 `check-text-id.py` T1~T5 强制 QML 零中文/禁 qsTr/key 可解析；断言 E63。`interfaces/TextCatalog.*`（B 段对话/提示文本）保持不动。
- **文档正文抽取（D-140 / T-1035）**：`integration/DocumentText.*` 纯函数层（仅 QtCore，可单测）：`extractDocumentBytes/extractDocumentText` 对 docx/xlsx/pptx/pdf 抽正文，自实现 raw-deflate inflate 与 ZIP 中央目录解析（无第三方库）；返回 `DocumentTextResult{ok,encrypted,noText,truncated,text,error}`，加密/无文字层/损坏/旧版（`.doc/.xls/.ppt`）/ZIP64/不支持压缩各有独立中文错误；`LocalFilesExtension::read_file` 文档分支按**字符**分段调用它。
- **飞书云文档/知识库正文搜索（D-140 / T-1035）**：`integration/FeishuDocSearch.*` 纯函数层（仅 QtCore）：关键词抽取、请求体构造（`doc_filter`+`wiki_filter` 均 `only_title:false`、`page_size≤20`）、响应格式化（编号标题/类型/链接/摘要，`code≠0` 转中文原因）、高亮清洗（`<h>/<hb>` 与 HTML 实体）；`FeishuOAuthBackend` 的 `docsearch` 分支发 `POST /open-apis/search/v2/doc_wiki/search`。
- **鸡生蛋解法**：保存根存在设置里、设置文件又要落保存根 → 引导文件是唯一固定锚点，只记「保存根在哪」；`setSaveRoot` 先写引导文件再写设置。
- **一次性迁移**：`AppCore::initialize` 最早期（SettingsStore 创建前）调 `migrateLegacy`——旧六文件+logs/crash 搬新名，旧文件改名 `.migrated` 留底不删，幂等标记 `.legacy-migrated` 防重复；只动指定文件，不扫整 `~/.workbuddy`。
- **凭据口径不变**：密钥/token 仍走 Windows 凭据管理器（R7/D-108），不落明文文件。
- **跨产品豁免**：WorkBuddy 联动读 `desk-pet-progress.json`/`pet-task-snapshot.db` 是读另一产品输出，`storage-allow B14:` 显式登记。
- **分层**：integration（OpenAiLlmClient 回复图）不依赖 platform——目录经组合根 Bootstrap 注入 `setImagesDirProvider`；未注入不落图、绝不回退系统 temp。
- **门禁 B14（G-STORAGE）**：产品代码禁自拼 homePath/.workbuddy、QDir::temp、QStandardPaths 可写位置作运行时落盘；行内豁免须≥6字理由。**断言 E60** 守：路径全在保存根+去旧名+无外部目录+迁移幂等+保存根可配。

---

## 四、解耦规则（可验证）

| # | 规则 | 验证方式 |
|---|---|---|
| R1 | 单向依赖（见第二章表） | `python tools/dev/check-deps.py` 退出码 0 **+ 分层静态库链接级强制**（T-947：反向依赖链接期失败） |
| R2 | 跨层调用只能通过 `interfaces/` 或 `integration/` 的抽象类 | 代码审查 |
| R3 | 构造注入：对象通过构造函数获得依赖，不自行 new 外部对象 | 代码审查 |
| R4 | shutdown 契约：持有跨对象引用的模块必须实现 `shutdown()`（铁律 12） | `--selftest` 退出码 0 |
| R5 | 一功能一目录：删除 `features/<name>/` 后编译仍通过（在 CMake 中移除该目录后） | 删除后构建 exit=0 |
| R6 | QML 零业务逻辑（铁律 4） | 代码审查 |
| R7 | 凭据不落明文：token 只经 `ICredentialStore` | `grep -r "token" features/ core/` 无硬编码；凭据存取全部走 `ICredentialStore`（实现见 `integration/CredentialStore*`）。**注意**：本条原先写的 `E7/I4` 已失效——E7 现在是「默认页=对话」，与凭据无关；验证凭据请用 `feishu-cred-selftest` / `cred-probe` 两个命令通道指令 |
| R8 | 内核需要集成层能力时，由组合根（`app/Bootstrap.cpp`，T-947 从 main 拆出）以 `std::function` 或抽象指针注入，内核不 include `integration/` | `check-deps.py` 通过（T-103 的 cred-probe 用 std::function；T-204 的 `AppCore::setScheduler(IScheduler*)`、T-205 的 `setLlmClient(ILlmClient*)` / `setCredentialStore(ICredentialStore*)` 用抽象指针） |

---

## 五、目录归属速查

| 要加的东西 | 放哪 | 举例 |
|---|---|---|
| 新的办公系统接入 | `integration/`（**当前是扁平目录，无子目录**） | `integration/FeishuConnector.*`（不是 `integration/feishu/…`）；飞书日期解析纯函数在 `integration/FeishuDateRange.*`（T-943，可单测） |
| 新的用户可见功能 | `features/<name>/` | `features/todo/TodoExtension.*` |
| 新的系统能力 | `platform/` | `platform/AutoStart.*`、`platform/SingleInstanceGuard.*`。⚠ **托盘不在 platform/**：它在 `core/AppShell.cpp`（`Shell_NotifyIconW` 等约 12 处 Win32 调用），见下方"已知架构欠账" |
| 新的内核事件 | `core/CapabilityBus` 加信号 + `interfaces/` 加类型 | `notificationPosted`、`reminderPosted`（T-204） |
| 新的扩展点 | `interfaces/` 加纯虚接口 | `IFeature.h`（功能扩展）、`ITaskSource.h`（任务源）。通知统一走 `CapabilityBus::notify()`，不再需要独立 sink 接口（`INotificationSink.h` 已删 T-934） |
| 新的 AI 可调用能力（插件） | `features/<name>/` 实现 `IFeature` + 在 `initialize()` 向 `CapabilityBus::registerTool()` 注册工具；`AppCore::setupExtensions()` 登记表加一行 + CMake 源清单 + 测试。**对话管线/CommandChannel 核心/Bootstrap/QML 页面零改动**（D-92 方案A） | `features/localfiles/LocalFilesExtension.*`（首个参考插件：read_file/list_dir）。工具经注册表同时供 AI function calling 与 /技能菜单消费 |
| 外部业务规则（D-103） | 规则不硬编码：`features/rules` 按文件名匹配规则目录里的文件（RuleMatch 纯函数），命中给路径供 read_file 解析。规则目录/保存路径经 SettingsStore 配置（设置页 SectionStorage + 编辑子窗口，D-123）。新增规则类能力只加规则文件，代码零改动 | `features/rules/RulesExtension.*` + `RuleMatch.*`；`features/localfiles` write_file |
| 新工具的意图语料（D-95 强制） | 注册工具**必须声明** `synonyms`（同义表述）+ `examples`（真实示例），IntentResolver 自动纳入匹配，菜单/兜底示例从 examples 派生。**门禁 B6 强制**（check-capability-sync），缺声明拒提交 | ToolSpec.synonyms/examples；IntentResolver（core/）消费 |
| 新工具的功能页分类（D-100 强制） | 注册工具**必须声明** `ToolSpec.category`（合法值：`todo` 待办提醒 / `files` 本地文件 / `feishu` 飞书办公 / `task` 任务进度 / `web` 网页读取），功能页按分类过滤工具注册表自动派生条目；新增飞书能力只需在 `FeishuCapabilities.cpp` 表加一行。**门禁 B9（G-CAT）强制**（check-capability-sync），缺失/非法拒提交 | `features/manual/FeatureManual`；`core/CapabilityBus`；E45 |
| 新能力必须注册为工具（D-97 强制） | 在 `initialize()` 或组合根 `registerTool()`；**不注册 = 模型看不见 = 对用户不存在**。同时在 check-capability-sync 的 CAPABILITY_TOOL_MAP 登记（门禁 B7） | `core/AppCore.cpp` 的 query_feishu / 待办三工具；飞书新接口只需 FeishuCapabilities 表加一条 + 后端实现 |
| 新联网能力必须过闸门（D-101 强制；D-109 重构） | features/ 下用 IHttpClient 的模块必须调 WebPolicy（evaluateWebUrl）；门禁 B10 静态拦。**D-109 去白名单/每日限额，保留全网开关（默认关）**：开关关仅已配令牌host，开关开任意公网；http/https 协议+私有IP拒绝恒在（防SSRF）。需登录站点按域名配只读令牌（只存凭据管理器） | `features/webread/WebReadExtension.*` + `integration/WebPolicy.*`；设置页 SectionWeb + SettingsEditDialog（D-123） |
| 凭据零入库（D-108 强制） | token/密钥等凭据形态串不得出现在代码/测试/文档/脚本；门禁 **B12（G-SECRET）** 全仓扫三类模式（已知前缀+长串/敏感键赋值≥16位/Bearer后≥20位），豁免须行内 `secret-allow B12: ≥6字理由`。令牌本体只经 ICredentialStore（R7） | `tools/dev/check-capability-sync.py` B12；`integration/WindowsCredentialStore.*` |
| 能力路由（D-108 强制；D-109 多层语义） | 用户一句话走哪个能力按优先级表（用户自配能力优先）+搜索场景决策树（全网搜/站内搜/先站内后站外/查AI）；门禁 **B13（G-ROUTE）** 守路由表覆盖全部工具+提示词优先级句/四层语义+上下文源注入+搜索决策树。新增工具必须补路由表 | `docs/dev/CAPABILITY-ROUTING.md`；`core/AppCore.cpp`（setCapabilityContextProvider）；`features/conversation/ConversationExtension.cpp`（kCapabilityCtx） |
| 通用站点检索（D-108；D-109 默认化） | search_site 配只读令牌即可搜：用户检索模板优先，空=内置通用默认模板 {scheme}://{host}/search?q={query}（不再拒绝未配模板）；带只读令牌经 WebPolicy 请求，结果交模型再 fetch_url；代码零站点知识 | `features/webread/WebReadExtension.*`（expandSearchTemplate）；`core/SettingsStore.*`（webSearchTemplate，来自规则目录规则文档）；`core/SiteTemplateDoc.*`（规则文档解析） |
| 全网免费搜索（D-109） | web_search 接百度千帆百度搜索 API（每月1500次免费，POST /v2/ai_search/web_search，Bearer Key）；**须全网开关开+配Key**；Key 只进凭据管理器（web.searchKey），服务地址可配（webSearchEndpoint）；取数类B8交AI再fetch_url；未配Key/开关关如实报+引导 | `features/webread/WebReadExtension.*`；`core/SettingsStore.*`（webOpenNet/webSearchEndpoint）；设置页 SectionWeb + SettingsEditDialog（D-123） |
| 对话打开置底（D-109；D-116 每次进入置底） | 每次进入/打开对话页（页面重建）触发一轮首屏置底（`Component.onCompleted`+settleTimer 150ms 最多重试 10 次+高度变化补置底），布局完成后静默不打扰读历史（守D-88/D-90）；托盘唤起/重新显示主窗不补触底；ScrollArea 内置 AppScrollBar（可见策略 `AsNeeded`+`thumbOpacity` 空闲可见） | `ui/qml/pages/ChatPage.qml`；`ui/qml/ScrollArea.qml`；`ui/qml/AppScrollBar.qml` |
| 意图匹配编排 | `core/IntentResolver`（normalize/学习表+模式表/模糊命令/同义词表/窗口bigram/否定询问否决/上下文/三信号置信度/置信仲裁/候选兜底）。规则层有否决权；有 AI 复用 function calling + 否决 + tryAiAssist 承接/学习直达 + 限流冷却降级（D-125）。唯一维护文档 `docs/dev/INTENT-MATCHING.md`（常驻不归档，后期拓展规则见其第五节，B6b 门禁强制） | ConversationExtension/LocalSkillRouter 接入；E35-E40+E75 |
| /命令结构化编辑 | `ui/qml/CommandChip.qml` 富 chip 原子对象（整体删/样式区分/参数提示/缺参 warning）。**门禁 R11 强制**禁纯文本填命令 | ChatPage pickSkill 设 chip 状态 |
| 用户可见话术 | `interfaces/TextCatalog.h/.cpp`（具名常量，唯一事实源；放最底层供各层引用，不破坏依赖方向）。改文案只改这里，不动逻辑代码。**解析词表/匹配关键词不收**（TodoIntent 动作词、FeishuCapabilities.keywords 是逻辑数据，留原处） | `Text::Todo::kCreated`、`Text::Llm::kBadKey`（D-92 / T-975） |
| 新的视觉组件 | `ui/qml/`（顶层通用组件）或 `ui/qml/pages/`（主窗内嵌页） | `ui/qml/ReminderBubble.qml`、`ui/qml/pages/TodoPage.qml` |
| 图标等静态资源 | `ui/assets/`（图标经 `app.rc` 内嵌进 exe）。**改图标要直接替换 `deskmate.ico`**，然后跑 `gen-icon.py` 校验尺寸档是否齐（该脚本**只校验、不生成**，T-297 起职责已改） | `deskmate.ico`、`design-tokens.json` |
| 动画素材（序列帧） | ~~`ui/assets/pet/<skin>/`~~ **已随宠物形态整体删除（T-288）**：帧图、生成脚本、`PetView.qml` 的 `stateDefs` 全部不存在。当前无逐帧动画素材，界面元素用 QML 属性动画 | —（已删除） |
| 需要定时能力的扩展 | 构造注入 `IScheduler*`；调度器实例由 `app/main.cpp` 创建并经 `AppCore::setScheduler()` 注入 | `features/todo/TodoExtension` |
| 需要调用大模型的扩展 | 构造注入 `ILlmClient*` + `ICredentialStore*`；两者由 `app/main.cpp` 创建并经 `AppCore::setLlmClient()` / `setCredentialStore()` 注入；**必须在 `petApp.initialize()` 之前注入**（扩展在 initialize 内注册）。~~情绪联动用 `setMoodTrigger(std::function)`~~（情绪与宠物一同删除，T-288） | `features/conversation/ConversationExtension` |
| 开发脚本 | `tools/dev/` | `build.ps1`、`build-installer.ps1`、`check-deps.py`、`check-doc-sync.py`、`gen-html-docs.py`；提交门禁 `tools/dev/hooks/pre-commit` |
| 安装包定义 | `installer/`（Inno Setup 脚本 + 语言文件；产物在 `dist/`，不入库） | `DeskMate.iss` |
| 测试脚本 | `tools/test/` | `e2e_test.py` |

---

## 六、关键生命周期（铁律 12 的架构依据）

```
AppCore（组合根，派生类析构体）
 ├─ CapabilityBus        ← 先创建 → 先销毁（QObject deleteChildren 正序）
 ├─ ExtensionManager
 │    ├─ WorkBuddyLinkExtension ──持有──> CapabilityBus*
 │    └─ TodoExtension ──持有──> CapabilityBus* / IScheduler*
 └─ AppShell            ← T-288：取代已删除的 PetEngine（外壳 + 托盘 + 待办适配）
（app/main.cpp 栈对象）Scheduler ← 先于 appCore 构造 → 晚于 appCore 析构，扩展 shutdown 后才销毁
```

> ⚠ **T-288 变更**：原第 4 项是 `PetEngine`（914 行，混着宠物行为与 18 项业务能力）。
> 删宠物后，业务能力（打开页面/待办提醒出口/statusJson）全部迁入 `AppShell`，
> 宠物行为（动画帧时钟/情绪状态机/窗口拖拽/点击穿透）随形态一并删除。
> 迁移原则是「**只搬能力，不搬窗口知识**」——外壳只发信号/写数据，
> 窗口创建仍归 `app/main.cpp`（内核不认识 QML，R1）。

退出顺序：`~AppCore()` → `ExtensionManager::shutdownAll()`（扩展解除对 bus/scheduler/sink 的引用）→ 子对象按创建顺序销毁（bus 先于扩展管理器）→ 扩展析构时已不持有任何内核指针，安全。

**因此**：任何新增的、持有内核对象指针的模块，**必须**实现 `IFeature::shutdown()` 并在其中置空指针。`TodoExtension::shutdown()` 即此契约的第二个实例。
