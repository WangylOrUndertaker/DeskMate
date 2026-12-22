# REQ-996 模型回复多格式渲染 + 技能菜单滚动固定高度

> 状态：已交付
> 优先级：P0（P0~P1000，分级规则见 [ROADMAP](../ROADMAP.md)）
> 来源：D-113（用户：模型回复是 md 格式的，评估数据结构是否支持多种返回内容类型，完善对话窗口对模型回复的解析、兼容和展示能力并适配其他常见消息格式；技能列表要支持滚动并固定高度，现在太长了）
> 对应任务：T-996（见 [TASKS](../TASKS.md)）

---

## 1. 背景与问题

模型（OpenAI 兼容接口）返回的 assistant 回复是 Markdown 文本，而对话窗口此前把气泡内容当纯文本渲染：标题、列表、代码块、表格、链接全部以 `##`、`-`、`**` 原样显示，粘贴的 URL 不可点击，代码块没有底色和等宽字体。同时消息数据结构只有 `{role, content, images?}`，没有 `format` 字段说明内容是什么格式，无法区分「模型返回的 Markdown」与「用户输入的纯文本」，也无法表达未来更多内容类型。

另一处：对话页输入 `/` 弹出的技能菜单 `skillMenu` 高度随条数无限增长，技能现有 13 条时 Popup 高达 844px，超出窗口、盖住输入区，无法滚动查看全部技能。

## 2. 目标

1. 数据结构：消息新增 `format` 字段（`markdown` / `plain`，缺省按角色推断：assistant → markdown，其余 → plain），旧历史（无 `format`）稳定显示，未知格式安全回退 plain。
2. 渲染：实现纯函数 Markdown 渲染 `integration/MarkdownRender`（仅 QtCore，零 QML 依赖）——白名单标签、原始 HTML 一律转义、图片永不生成 `<img>`、链接仅 `http/https` 且经 `isSafeExternalUrl` 白名单、危险协议拒绝；支持标题、行内强调（粗/斜/删除线/行内代码）、代码块、表格、有序/无序/任务列表、引用、分割线、自动链接；超长/坏输入降级并记 `warnings`。
3. 展示：对话气泡与流式文本接入 Markdown 渲染（RichText）；链接点击经 `openExternalLink` 白名单后交系统浏览器；复制/上下文仍用原文（不把 HTML 拷给用户或模型）。
4. 技能菜单：支持滚动 + 固定最大高度（最多显示 6 行），超出时内部 `ScrollArea` 可滚，键盘上下选择自动滚动到可见；条数少时不出滚动条。

## 3. 用户故事

- 作为用户，我希望模型回复里的标题、列表、表格、代码块和链接能正常排版显示，链接能点开，而不是满屏 `###` 和 `**`。
- 作为用户，我希望 `/` 技能菜单固定高度、可以滚动，不把输入框挤出屏幕。
- 作为接手 AI，我希望新旧历史都能稳定显示，坏输入不会弄坏界面，渲染是纯函数可单测。

## 4. 验收标准（必须可自动化）

| # | 判定条件 | 验证方式 |
|---|---|---|
| 1 | 消息结构含 `format`，按角色补默认，未知格式回退 plain，`messages()` 现算保旧数据 | `--selftest` E64（②）+ 单测 |
| 2 | Markdown 渲染：标题/强调/代码块转义/表格对齐/列表/任务列表/引用/分割线/链接白名单；永不 `<img>`；原始 HTML 转义；坏输入降级 + `warnings`；超长截断 | `--selftest` E64（①）+ `unit_tests`（46 passed） |
| 3 | 气泡与流式文本按 format 渲染；复制/上下文用原文；`openExternalLink` 拒绝 `javascript:`/`file:`/`data:`/`//` | `--selftest` E64（②） |
| 4 | 技能菜单固定最大高度（≤6 行 + 头部），超出可滚动且能滚到底/回顶，收起后恢复 | `--selftest` E64（③）+ `skill-menu-state`/`skill-scroll` + `tools/test/verify_markdown_render.py` |
| 5 | 既有功能不破坏 | E1~E64 全 PASS 退出码 0；`sp.py preflight` 全绿；`check-ui-spec.py`/`check-deps.py`/`check-command-table.py` 全绿 |

## 5. 架构四问（新功能必答，WORKFLOW §六规则 3）

| 问 | 答 |
|---|---|
| 放哪一层？ | 渲染纯函数 `integration/MarkdownRender.*`（仅 QtCore，可单测）；对话扩展 `features/conversation/ConversationExtension`（`normalizeFormat`/`renderMessageHtml`/`renderStreamingHtml`/`openExternalLink`）；视图 `ui/qml/pages/ChatPage.qml` + `ui/qml/ThemeTokens.qml` 令牌 |
| 依赖谁？ | MarkdownRender 仅 QtCore（QRegularExpression/QString/QStringList），不依赖任何实现层；ChatPage 经上下文对象 / 扩展 Q_INVOKABLE 调用 |
| 被谁依赖？ | ChatPage（气泡/流式）、ConversationExtension、app/selftest.cpp（E64）、tools/test/unit_tests.cpp；CommandChannel/AppShell 仅诊断接口（`skill-menu-state` 新字段、`skill-scroll`） |
| 如何整体删除？ | 删 `integration/MarkdownRender.*` + CMake 两行 + ConversationExtension 的 format/render/openLink 接口 + ChatPage 的 `mdTheme`/`messageHtml`/`openLink` 改为纯文本 + ThemeTokens 的 md* 令牌 + 注册表 TRIGGERS[64] 与 E64 断言（须先登记退役） |

## 6. 范围外

- 不做图片内联渲染（安全口径：永不生成 `<img>`，图片仍以 `[图片]` 占位提示）。
- 不引入外部 Markdown 库（离线构建、零新依赖）。
- 不改模型请求协议（仍发原文 `content`），不做回复格式协商/强制 JSON。
- 不做 LaTeX/数学公式、Mermaid 图表、脚注、目录。
- 不改技能菜单内容与技能条数，只改容器（固定高度+滚动）。

## 7. 依赖

- 无硬依赖。复用既有 `ScrollArea.scrollToForTest`（T-973 滚动统一）与 `skill-menu-state` 诊断命令（D-92 / T-975）。

## 8. 风险

- **R1 渲染 XSS/协议注入**：原始 HTML 与危险协议链接若透传会执行脚本 → 白名单标签 + 全量转义 + `isSafeExternalUrl` 仅放行 http/https；E64 覆盖 `<script>`、`javascript:`/`file:`/`data:`/`//`。
- **R2 旧历史兼容**：老消息无 `format` 字段 → `messages()` 现算补默认，渲染不落盘，未知值回退 plain 并告警。
- **R3 技能菜单 Popup 非 QQuickItem**：诊断查找用 `QObject` 子树并优先可见实例（Loader 切页旧实例未销毁易误命中）。
- **R4 性能**：长回复逐行解析 → 6000 行上限截断并置 `truncated`，渲染在纯函数内完成不落盘。

## 9. 优先级与理由

P0。用户直接提出且同时影响对话主体验（回复是 Markdown 却显示成原文）与 `/` 技能菜单可用性（13 条撑到 844px 盖住窗口）。

---

## 变更记录

| 日期 | 变更 | 说明 |
|---|---|---|
| 2026-12-18 | 创建 | 初版（骨架） |
| 2026-12-18 | 已交付 | T-996 实现：MarkdownRender 纯函数+单测；ConversationExtension format/渲染/外链；ChatPage 气泡+流式+技能菜单固定高度 ScrollArea；E64；文档同步 |
