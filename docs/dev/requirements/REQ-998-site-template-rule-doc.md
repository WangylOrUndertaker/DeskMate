# REQ-998 站点模板配置迁入规则目录规则文档（界面只配令牌）

> 状态：已交付
> 优先级：P0（P0~P1000，分级规则见 [ROADMAP](../ROADMAP.md)）
> 来源：D-115（用户：模板配置配到规则目录、每次登录读取；界面去掉高级配置；规则目录配了模板才能读搜、没配只配令牌读不了属预期）
> 对应任务：T-998（见 [TASKS](../TASKS.md)）

---

## 1. 背景与问题

已配令牌的站点此前要在设置页「站点令牌 → 高级选项」里单独填「读取 API 模板」「检索模板」，新站点接入要逐项手工配置，用户认为麻烦。用户拍板：**不放宽工程约束（代码/测试仍零站点名，B11），而是把模板配置沉淀到规则目录的规则文档里，每次启动读取；界面只留令牌配置**。同时明确口径：规则目录配了对应模板就支持检索和读；没配模板、只配了令牌，照样读不了（撞登录墙如实报），这属于预期行为。

## 2. 目标

界面「站点令牌」只配令牌（不再有模板编辑入口）；读取 API 模板 / 检索模板 / 站点协议统一写在规则目录下的规则文档 `站点模板规则.md` 里（头部用注释说明该文件作用，配置为 JSON），程序每次启动读取；规则目录配了对应站点模板即可 `fetch_url` 走 API 读正文、`search_site` 按模板检索；没配模板只配令牌时 `fetch_url` 撞登录墙如实报并引导，`search_site` 回退内置默认模板；旧设置里的模板键随迁移清除（`schemaVersion=4`）。

## 3. 用户故事

- 作为用户，我希望新站点接入只在设置页配令牌，模板写进规则目录的规则文档一次即可，不用在每个站点上分别点「高级选项」。
- 作为用户，我希望规则文档头部注释清楚说明这个文件是干什么的、怎么写，以后新增站点模板只需编辑这一个文件。
- 作为用户，我希望规则目录没配模板、只配了令牌时程序如实告诉我读不了并给出引导，而不是假装成功或悄悄报一个看不懂的错。
- 作为接手 AI，我希望规则文档解析是纯函数可单测，模板来源唯一（只在规则目录），工程代码/测试仍零站点名。

## 4. 验收标准（必须可自动化）

| # | 判定条件 | 验证方式 |
|---|---|---|
| 1 | 规则文档固定文件名 `站点模板规则.md`；`<!-- -->`（可跨行）/`//`/`#` 注释剥离、```` ```json ```` 围栏与裸写均可解析；顶层 `sites` 包装或直接 host 映射；对象项（`apiTemplate`/`searchTemplate`/`scheme`，简写 `api`/`search`，未知键与空项忽略）或字符串简写；host 归一；坏 JSON/结构不完整报 error；无文件为空映射 | `unit_tests`（`siteTemplateDocFileNameIsFixed`/`siteTemplateDocParseFenceAndComments`/`siteTemplateDocSitesWrapperAndShorthand`/`siteTemplateDocBadJsonReportsError`/`siteTemplateDocMissingFileIsEmpty`）+ E66（①） |
| 2 | 设置面：规则无文档→模板空（只配令牌读不了，属预期）；写文档后 `webApiTemplate`/`webSearchTemplate` 按 host 回读（带协议/大小写 host 同样命中）；`webSiteScheme` settings 优先、空则回落文档 `scheme`；`siteTemplateDocState` 返回 `{path,error,sites}`；坏文档容错清空+error；规则目录或文件 mtime/大小变化自动重读 | `unit_tests`（`settingsWebTemplatesFromRuleDoc`）+ E66（②） |
| 3 | 设置迁移 v2→v4：删除旧 `webApiTemplates`/`webSearchTemplates`，保留 `webSiteSchemes`/旧凭据备忘，`schemaVersion=4` 且幂等 | `unit_tests`（`settingsV2ToV4NormalizesSiteKeysAndDropsOldTemplates` 等迁移 slot）+ E65（④）+ E66 |
| 4 | 工具链路（隔离替身）：规则文档配模板+协议 → `fetch_url` 按读取 API 模板展开 `{param:pageId}` 带 `Authorization: Bearer` 取正文、`search_site` 按检索模板请求并输出净化候选；删文档后 `fetch_url` 改普通网页抓取撞 401 错误含「读取 API 模板」「站点模板规则.md」、`search_site` 回退内置默认模板 `{scheme}://{host}/search?q={query}` | E66（③）+ `tools/test/verify_site_search.py` + `tools/test/verify_web_search.py` |
| 5 | 规则文档不参与业务规则匹配：`match_rule` 命中结果与「现有文件」错误里都不出现 `站点模板规则.md` | E66（④） |
| 6 | 界面只配令牌：`SiteTokenCard.qml` 无「高级选项」块/无模板输入框；命令通道无 `web-api-set`/`web-search-set`；`web-state` 报 `tokenHosts`（模板有无来自规则文档）与 `siteTemplateDoc`；文案表 141 条 | `check-text-id.py` + `check-command-table.py` + E63/E66 + `verify_site_search.py` |
| 7 | 用户真实规则目录已放置 `F:/DeskMateCache/DeskMateRuler/站点模板规则.md`（头部注释+JSON 配置；仅用户配置目录，仓库内无该文件），启动即读取：`web-state.siteTemplateDoc` 为真实路径、`sites≥1`、`error` 空，真实站点 `apiTemplateSet/searchTemplateSet=true`、`siteScheme` 正确；`match_rule` 正常命中业务规则 | 实机验证（见交付汇报） |
| 8 | 既有功能不破坏 | 单测 62 passed；`selftest.ps1 -Full` E1~E66 全 PASS 退出码 0；`sp.py preflight` 全绿；文档门禁全绿 |

## 5. 架构四问（新功能必答，WORKFLOW §六规则 3）

| 问 | 答 |
|---|---|
| 放哪一层？ | 纯函数 `core/SiteTemplateDoc.*`（仅 QtCore，可无头单测）；模板来源/迁移/诊断在 `core/SettingsStore.*`（`loadSiteTemplateDocLocked`、`siteTemplateDocState`、v4 迁移）；接线 `features/webread/WebReadExtension`（`initialize()` 启动加载 + 引导话术）、`features/rules/RulesExtension`（`match_rule` 排除）；诊断 `core/CommandChannel`（删两写模板命令、`web-state.siteTemplateDoc`）；界面 `ui/qml/SiteTokenCard.qml` 去高级选项 |
| 依赖谁？ | SiteTemplateDoc 仅 QtCore（`QJsonDocument`/`QFileInfo`）；SettingsStore 用 `SiteTemplateDoc`；WebReadExtension/RulesExtension 依赖 SettingsStore；不反向依赖 |
| 被谁依赖？ | SettingsStore、WebReadExtension、RulesExtension、CommandChannel（`web-state`）、CommandChannel 的 `tokenHosts`、`app/selftest.cpp`（E66）、`tools/test/unit_tests.cpp`、`tools/test/verify_site_search.py`/`verify_web_search.py`；全部在既有组合根接线，无新扩展 |
| 如何整体删除？ | 删 `core/SiteTemplateDoc.*` + CMake 三处 + SettingsStore 的规则文档缓存/`siteTemplateDocState`/v4 迁移块 + CommandChannel 的 `siteTemplateDoc` 输出 + WebReadExtension 启动加载 + RulesExtension 排除 + 注册表 TRIGGERS[66]（须先登记退役）与 E66 断言 + 恢复界面/文案/命令；schemaVersion 维持 4 不影响旧配置读取（旧模板键已删，需人工回退） |

## 6. 范围外

- 不写死任何站点名/接口路径：站点模板只来自用户规则目录的规则文档与用户配置，代码/测试零站点名（B11）。
- 不改凭据存储后端、不改令牌用途口径（D-101/D-106）、不改全网开关/默认检索模板兜底（D-104/D-109）。
- 不做规则文档的可视化编辑向导（文件是普通 Markdown/文本，用户用任意编辑器编辑；头部注释说明写法）。
- 不变更规则目录位置语义（规则目录不随保存路径迁移，D-111）。

## 7. 依赖

- 无硬依赖。复用 `SettingsStore` 迁移框架（D-114 的 v3 迁移与 host 规范化）、`WebReadExtension`（D-108/D-109）、`RulesExtension`、`TextCatalog`/`translate.json` key 化（D-112）、`assertion_registry`。

## 8. 风险

- **R1 用户旧配置里的模板键**：迁移 v4 删除 `webApiTemplates`/`webSearchTemplates`，旧模板不再生效 → 属用户拍板口径（模板只在规则文档配）；`webSiteSchemes`（站点协议）保留不清；用户真实 `settings.json` 已实测迁至 v4。
- **R2 规则文档写坏/写错**：坏 JSON 不崩不覆盖用户文件，映射清空并 `siteTemplateDocState.error` 给出原因、启动日志 `qWarning`；未配时按默认行为（读不了如实报、检索走默认模板）。
- **R3 文件改动未触发重读**：缓存判据用规则目录路径 + 文件 mtime + 文件大小，同毫秒改写且大小变化也能重读；每次启动 `WebReadExtension::initialize()` 强制加载一次。
- **R4 规则文档被 `match_rule` 当业务规则**：`match_rule` 按固定文件名 `站点模板规则.md` 排除；只按文件名匹配、不读内容的口径不变。
- **R5 用户要求文件放规则目录而非代码路径**：`站点模板规则.md` 只在用户规则目录 `F:/DeskMateCache/DeskMateRuler/` 存在，仓库内无该文件；文档/测试只用临时目录与假域。

## 9. 优先级与理由

P0。用户直接提出旧配置方式麻烦并要求模板配置改到规则目录；同时明确「规则目录配了模板才能读搜、没配只配令牌读不了属预期」的口径，属于站点读搜能力的配置形态收敛。

---

## 变更记录

| 日期 | 变更 | 说明 |
|---|---|---|
| 2026-12-21 | 创建 | 初版（骨架） |
| 2026-12-21 | 已交付 | T-998 实现：SiteTemplateDoc 纯函数；SettingsStore 规则文档来源+v4 迁移+`siteTemplateDocState`；CommandChannel 删 `web-api-set`/`web-search-set`、`web-state` 增 `siteTemplateDoc`；WebReadExtension 启动加载；RulesExtension 排除模板文档；SiteTokenCard 去高级选项+translate.json 141 条；E66；单测 62 passed；verify_site_search/verify_web_search 改规则文档；用户规则目录放置 `站点模板规则.md`（仓库内无）；文档同步 |
