# REQ-997 站点读搜能力增强：地址规范化+通用响应净化

> 状态：已交付
> 优先级：P0（P0~P1000，分级规则见 [ROADMAP](../ROADMAP.md)）
> 来源：D-114（用户：已配 API Key 的站点应支持读能力，配置后可直接通过该站点搜索查询文档）
> 对应任务：T-997（见 [TASKS](../TASKS.md)）

---

## 1. 背景与问题

用户已经为内网知识库站点配了访问令牌（只读），期望「配好令牌后，AI 能直接通过该站点搜索并读取文档正文」。评估结论：**架构上支持，但当前配置形态下程序不通**。只读实测确认令牌对该站点的 REST 接口有效（`/rest/api/search?cql=…` 可搜、`/rest/api/content/<id>?expand=body.storage` 可读），但程序侧存在六个根因：

1. **站点键未规范化**：站点元数据（`webTokenHosts`/`webTokenAccess`/`webApiTemplates`/`webSearchTemplates`）与凭据键按「原样字符串」存取，用户填 `http://host/` 这类完整网址时，`host` 查询 `host` 查不到，令牌等于没配。
2. **协议推断错误**：检索地址与 API 模板里的 `{scheme}` 被强制为 `https`，内网 http 站点直接连不上。
3. **默认检索模板不通用**：默认 `{scheme}://{host}/search?q={query}` 对 REST 风格站点无结果；用户自配检索模板的 URL 编码与占位符替换规则也不稳。
4. **搜索响应噪声**：站点搜索返回 JSON（带 `@@@hl@@@` 高亮标记、HTML 实体、`results[].content` 包装、相对链接），原样回给模型既难读又占上下文。
5. **API 模板缺「从链接取参数」**：页面链接形如 `…?pageId=12345`，而 API 需要把该查询参数拼进路径；原模板展开没有 `{param:name}`，也识别不了 `results[].content` 这种包装。
6. **撞登录墙无引导**：令牌只对 API 生效的站点，网页本身总要求登录（401/302/登录标题/空壳页）；原提示只说「需要登录」，没有告诉用户可配「读取 API 模板」走 API 取正文。

## 2. 目标

配好只读令牌的站点，**无需重配旧配置**即可被 `search_site` 搜索、被 `fetch_url` 读正文；站点键/凭据键/检索 host 一律规范化并自动迁移；搜索输出为干净编号列表（标题/链接/摘要）；读取正文支持 `{param:name}` 从页面链接取查询参数套 API 模板；撞登录墙/空壳页时提示可配「读取 API 模板」。全部通用、站点无关。

## 3. 用户故事

- 作为已配站点令牌的用户，我希望以前填的「完整网址」形态令牌升级后仍能直接搜能读，不用重新配置。
- 作为用户，我希望让 AI 在该站点搜文档时，拿到的是干净的标题、链接、摘要列表，并且能顺着链接读正文。
- 作为用户，我希望令牌只对 API 生效、网页总要求登录时，提示我下一步怎么配，而不是只说「需要登录」。
- 作为接手 AI，我希望规范化、响应净化、模板展开都是纯函数可单测，站点差异全部走配置而非写死代码。

## 4. 验收标准（必须可自动化）

| # | 判定条件 | 验证方式 |
|---|---|---|
| 1 | `normalizeWebHost` 各形态（无协议/带协议/尾斜杠/大小写/非默认端口/空）归一正确；设置 v2→v3 迁移规范化四个站点映射键、提取显式协议到 `webSiteSchemes`、记录旧凭据键备忘且幂等 | `--selftest` E65（①②）+ `unit_tests`（56 passed，含 `normalizeWebHostForms`/`settingsV2ToV3NormalizesSiteKeys`/`settingsSiteMetadataNormalized`） |
| 2 | 设置面：带协议网址作站点键可回读（`webTokenScheme`/`webSiteScheme`/access/模板）；`removeWebTokenHost` 同步清 `webTokenAccess`/`webSiteSchemes` 同键 | `--selftest` E65（②）+ `unit_tests` |
| 3 | 工具链路：`saveWebToken("http://…/", bearer, read)` 后 `search_site` 用纯 host 或带协议网址都能识别令牌；未配域提示含「令牌」；`fetch_url` 对已配令牌站点不报「未开放/白名单」 | `--selftest` E65（③）+ `tools/test/verify_site_search.py` |
| 4 | 隔离替身全链路：旧带协议凭据键自动搬到规范键并清空旧键；`search_site` 输出干净编号列表（无 `@@@hl@@@`，含标题/链接/摘要）；`fetch_url` 按 API 模板展开 `{param:pageId}` 读正文（`Authorization: Bearer` 头、请求 URL 正确）；未配模板撞 401 与登录外壳空壳页，错误含「读取 API 模板」 | `--selftest` E65（④）+ `unit_tests`（`cleanSiteTextStripsHighlightEntities`/`formatSiteSearchJson*`/`resolveSiteScheme*`/`expandSearchUrlEncodesQuery`/`expandSiteApiTemplateParam`） |
| 5 | 诊断：`web-state` 输出 `tokenHosts`（规范 host → scheme/access/siteScheme/apiTemplateSet/searchTemplateSet，绝不含令牌值） | `sp.py` / `tools/test/verify_site_search.py` 读取断言 |
| 6 | 真实站点只读实测（仅留 scratch 不进库）：配检索模板后 `search_site` 返回编号候选（无高亮标记）；配 API 模板后 `fetch_url` 读回正文；无模板撞空壳页错误尾部含「读取 API 模板」引导；测后恢复配置 | 已实测（见交付汇报） |
| 7 | 既有功能不破坏 | E1~E65 全 PASS 退出码 0；`sp.py preflight` 全绿；`check-doc-sync.py`/`check-doc-facts.py`/`check-text-id.py`/`gen-html-docs.py --check` 全绿 |

## 5. 架构四问（新功能必答，WORKFLOW §六规则 3）

| 问 | 答 |
|---|---|
| 放哪一层？ | 纯函数 `integration/SiteSearchFormat.*`（仅 QtCore，可单测）；站点键规范化与 v2→v3 迁移 `core/SettingsStore.*`（`normalizeWebHost` + `webSiteSchemes`/`webLegacyCredentialHosts`）；接线 `features/webread/WebReadExtension`（`search_site`/`fetch_url`/`migrateLegacyCredentialKeys`）；文案 `interfaces/TextCatalog`（`kLoginWallApiHint`/`kSearchMoreNote`）；诊断 `core/CommandChannel`（`web-state` 的 `tokenHosts`） |
| 依赖谁？ | SiteSearchFormat 仅 QtCore；SettingsStore 用 `QUrl`/`QSet`；WebReadExtension 依赖 SettingsStore/ICredentialStore/IHttpClient/TextCatalog/SiteSearchFormat，不反向依赖 |
| 被谁依赖？ | WebReadExtension、`app/selftest.cpp`（E65）、`tools/test/unit_tests.cpp`、`tools/test/verify_site_search.py`、CommandChannel（`web-state` 诊断）；全部在既有组合根接线，无新扩展 |
| 如何整体删除？ | 删 `integration/SiteSearchFormat.*` + CMake 三处 + SettingsStore 的 `normalizeWebHost`/`webSiteSchemes`/`webLegacyCredentialHosts`/v3 迁移块 + WebReadExtension 的迁移与净化接线 + TextCatalog 两条文案 + CommandChannel 的 `tokenHosts` 输出 + 注册表 TRIGGERS[65]（须先登记退役）与 E65 断言；v2 配置仍可被读取（迁移块幂等，删后 schemaVersion 维持 3 不影响旧键读取需人工回退） |

## 6. 范围外

- 不写死任何站点名/接口路径：站点差异全部走「检索模板」「读取 API 模板」配置，代码与测试不含站点特征词。
- 不做写入能力：只读令牌仅用于搜索与读正文，不新增 POST/PUT。
- 不自动探测站点搜索/API 端点（不做协议嗅探），由用户按引导配模板。
- 不改凭据存储后端（仍 `WindowsCredentialStore`，target `DeskMate/web.token.<host>.<access>`）。
- 不做模板配置的可视化向导（沿用设置页「站点令牌→高级选项」输入框 + 错误提示引导）。

## 7. 依赖

- 无硬依赖。复用既有 `WebReadExtension`（D-108/D-109 能力路由）、`SettingsStore` 迁移框架、`TextCatalog`/`translate.json` key 化、`assertion_registry`。

## 8. 风险

- **R1 旧配置/凭据迁移**：迁移若覆盖已有新键值或重复记录会丢配置 → 新键已有值不覆盖；迁移块 `ver < 3` 才执行、幂等；旧键删前先搬、搬完 `clearWebLegacyCredentialHosts`；真实用户配置已验证自动迁移成功（v3、键归一、无 legacy）。
- **R2 模板占位符**：未识别占位符（残留 `{`）需明确报错而非静默生成坏 URL → `expandSiteApiTemplate` 末尾仍含 `{` 报「API URL 模板有未识别的占位符，请到设置页检查该域名的模板配置。」。
- **R3 响应净化误判**：非候选列表响应若被当列表解析会丢信息 → 仅顶层含 `results`/`items` 数组才 `recognized=true`，否则 `formatSiteSearchJson` 回退为整段原文（截断）。
- **R4 空壳页误判**：登录外壳是 200 短文（含 `<title>登录/Sign in` 或极短正文）→ 只要已配令牌且无 API 模板，空壳/登录墙/302 一律追加 `kLoginWallApiHint` 引导，不误报成功。
- **R5 默认模板对 REST 站点无结果**：升级后旧配置自动迁移，但默认检索模板对 REST 风格站点无结果，需用户在设置页填一次「检索模板」与「读取 API 模板」（交付汇报给出通用示例），不属于程序缺陷。

## 9. 优先级与理由

P0。用户直接提出：已配令牌的站点应当无需改代码即可搜文档、读正文；当前配置形态下程序不通，且旧配置迁移失败会直接影响既有令牌可用性。

---

## 变更记录

| 日期 | 变更 | 说明 |
|---|---|---|
| 2026-12-21 | 创建 | 初版（骨架） |
| 2026-12-21 | 已交付 | T-997 实现：SiteSearchFormat 纯函数；SettingsStore 规范化+v2→v3 迁移；WebReadExtension 迁移/净化/API 模板 `{param:name}`/登录墙引导；TextCatalog 两条文案；web-state `tokenHosts`；E65；单测 56 passed；verify_site_search.py；文档同步 |
