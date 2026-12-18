# REQ-992 网页放开+默认检索+免费搜索+对话置底

> 状态：开发中
> 优先级：P0（P0~P1000，分级规则见 [ROADMAP](../ROADMAP.md)）
> 来源：D-109（用户指令，见 [DIRECTIVES](../../DIRECTIVES.md)）
> 对应任务：T-992（见 [TASKS](../TASKS.md)）

---

## 1. 背景与问题

用户四个诉求一起拍板（D-109）：
1. **网页限制多余**：「网络白名单我感觉不需要了，和每日上限，这个卡片不需要了，既然是免费的搜索服务」——白名单/每日上限/全网开关/输入框联网按钮/设置页白名单卡片都要去掉，网页随时可访问。
2. **检索权限默认放开**：截图实证模型称「站点只配了读取模板，没有配检索模板」拒绝搜索。用户明令「我们默认除了写入，其他权限都支持」——配了只读令牌就该能搜，不该再要求手配检索模板。
3. **免费搜索服务**：用户问「免费搜索引擎站点是否有，是否可以接入」，本轮确认接入（百度千帆百度搜索 API，每月 1500 次免费）。
4. **对话打开在顶部**：「我们界面一打开就在对话顶部，我们需要在对话底部，然后需要支持滚动条」——首屏历史消息布局未完成时置底落在旧高度，需修复；滚动条 ScrollArea 已内置。

另：用户「先不提交了」——T-990/T-991 已合并 main 但未推（远端影子历史分叉），本轮本地提交即交付终点。

## 2. 目标

网页随时可访问（仅协议+私有IP防护）；配只读令牌即可站内搜索（默认模板兜底）；免费全网搜索可用（Key 自配）；对话打开即在底部且可滚动。

## 3. 用户故事

- 作为用户，我希望发任何网页链接都能直接读，不用先配白名单/开联网按钮，以便省事。
- 作为用户，我希望给站点配了只读令牌就能按关键词搜文档，不用再去填检索模板，以便「默认除写入外都支持」。
- 作为用户，我希望不给链接也能全网搜（免费额度），以便查实时信息。
- 作为用户，我希望打开对话就看到最新消息（底部），并能上翻读历史，以便符合聊天直觉。

## 4. 验收标准（必须可自动化）

| # | 判定条件 | 验证方式 |
|---|---|---|
| 1 | WebPolicy 仅 http/https + 私有IP拒绝；无白名单/全网/限额判据 | selftest E46（改判据）+ 代码审查 |
| 2 | fetch_url 任意公网 URL 闸门放行（不真联网，请求前不拦）；私有IP/非http拒绝 | selftest E48（改判据） |
| 3 | search_site 配只读令牌即可搜（默认模板兜底），不再因「未配检索模板」拒绝 | selftest E56（改判据）+ verify_web_search.py |
| 4 | web_search 未配 Key 如实报+引导；配 Key 经闸门请求（取数类B8交AI） | selftest 新增 E58 + verify_web_search.py |
| 5 | SettingsStore 无 webAllowlist/webOpenNet/webDailyLimit/webUsedToday/countWebUse；webSearchEndpoint 可配 | selftest E57（改）+ 代码审查 |
| 6 | 设置页无白名单卡片；ChatPage 无 netBtn；输入框 rightMargin 复原 | 代码审查 + UI 门禁 |
| 7 | 对话打开即在底部（首屏布局完成后 atBottom=true）；读历史不被抢 | verify_scroll_reply.py + verify_chat_scroll.py |
| 8 | 命令表/路由表/契约/架构/门禁同步；B7/B8/B10/B13 全过 | check-command-table + check-capability-sync |

## 5. 架构四问（新功能必答，WORKFLOW §六规则 3）

| 问 | 答 |
|---|---|
| 放哪一层？ | features/webread（search_site 默认模板+web_search）；integration/WebPolicy（去限制项）；core/SettingsStore（去 web 限制+webSearchEndpoint）；ui/qml（删卡片/按钮+置底） |
| 依赖谁？ | features→core/interfaces/integration（WebPolicy/IHttpClient/ICredentialStore）；不反向依赖 |
| 被谁依赖？ | 组合根 core/AppCore.cpp 接线 WebReadExtension（已有）；对话经 CapabilityBus 调工具 |
| 如何整体删除？ | web_search 删工具注册+SettingsStore webSearchEndpoint+设置页搜索卡片+凭据键 web.searchKey，全量编译仍通过（search_site/fetch_url 独立） |

> 四问答不全不进开发阶段。纯文档/单测类任务可写「不适用」。

## 6. 范围外

- 不做飞书扩展能力适配（用户「先别逐个适配」，候选已列待您处理第 11 条等挑选）。
- 不去掉私有网段 IP 拒绝（防 SSRF 安全底线保留，用户未明确要去掉）。
- 不推送 GitHub（用户「先不提交了」，本地提交即交付终点）。
- 不写死搜索服务站点名（B11，地址可配；Key 只进凭据管理器）。

## 7. 依赖

- T-991（search_site/webSearchTemplate/能力上下文，本轮在其上默认化）。
- 百度千帆百度搜索 API（外部免费服务，Key 用户自配）。

## 8. 风险

- 去掉白名单后任意公网可抓——私有IP防护仍在，SSRF 风险可控。
- 默认检索模板对非标准搜索接口站点可能 404——用户可配模板覆盖，如实报不编造。
- 免费搜索额度有限（约50次/天）——超额如实报，不静默失败。
- 首屏置底 settled 标志若过早锁定可能漏最后一条——Timer 150ms 兜底，verify_scroll_reply 守读历史不抢。

## 9. 优先级与理由

P0：用户明令「一起做」，且检索权限拒绝/对话置顶是实证缺陷，直接影响可用性。

---

## 变更记录

| 日期 | 变更 | 说明 |
|---|---|---|
| 2026-12-18 | 创建 | D-109 四诉求合并：网页放开+默认检索+免费搜索+对话置底 |