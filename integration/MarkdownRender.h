#ifndef MARKDOWNRENDER_H
#define MARKDOWNRENDER_H

#include <QString>
#include <QStringList>

namespace DeskMate {

// 模型回复多格式渲染（D-113 / T-996）——纯函数，只依赖 QtCore。
//
// ── 为什么放在 integration/ 而不是 QML ──────────────────────────────
//   ① 安全边界必须可被单元测试与 E64 断言覆盖（和 T-254 renderMessageBody 同理：
//      "HTML 注入/危险链接"看截图看不出来，只能对字符串断言）。
//   ② 模型返回的 Markdown 解析是纯逻辑，放 C++ 可被 unit-tests 无头回归。
//   ③ 颜色/字号不写死在 C++：调用方（QML）把 ThemeTokens 里的令牌经 palette 传进来，
//      保持「唯一视觉事实源」仍是 ThemeTokens.qml；不传时用 DefaultTheme() 兜底。
//
// ── 支持的格式（"常见消息格式"清单）──────────────────────────────────
//   块级：标题（# ~ ######，setext ===/---）、段落+硬换行、围栏代码块（``` / ~~~，
//         带语言标签、自动折行防超宽）、缩进代码块（4 空格）、引用（>，可嵌套）、
//         有序/无序列表（可嵌套，最多 4 层）、任务列表（- [ ] / - [x]）、
//         GFM 表格（表头+对齐，最多 8 列）、分割线（--- *** ___）
//   行内：加粗 **/__、斜体 */_、删除线 ~~、行内代码 `code`、链接 [text](url)、
//         自动链接 <https://…>、裸 URL、图片 ![alt](url)（**不生成 <img>**，
//         降级为可点链接/纯文本，防 file:// 读本地盘与远程图加载）
//   兜底：不认识的语法/未闭合围栏/坏表格 → 原样作为段落文本呈现（不丢内容）；
//         原始 HTML 标签一律转义为可见文本（绝不透传）。
//
// ── 安全契约（E64 逐条断言）────────────────────────────────────────
//   · 所有正文先转义 & < > " 再拼我们自己的白名单标签，源码里的 <script>/<img>/onerror 不生效
//   · 链接只放行 http/https 且有 host（isSafeExternalUrl）；javascript:/file:/data:/vbscript:/
//     协议相对 // 一律不生成 <a href>；href 属性值再做一次转义
//   · 输出标签白名单：p/div/span/b/i/s/code/pre/a/br/hr/ul/ol/li/blockquote/table/tr/td/th
//     —— 永不输出 img/script/style/iframe/object 等
//   · 输入上限 kMaxInputChars，超限截断并标 truncated（防病态输入卡界面）
//   · 嵌套深度上限：引用 6 层 / 列表 4 层 / 行内强调 4 层，超限降级为转义文本
struct MarkdownTheme {
    QString textColor;        // 正文色（空=继承 QML Text 的 color）
    QString linkColor;        // 链接色
    QString codeBg;           // 代码块底色
    QString codeText;         // 代码块文字色
    QString inlineCodeBg;     // 行内代码底色
    QString inlineCodeText;   // 行内代码文字色
    QString quoteText;        // 引用文字色
    QString quoteBg;          // 引用底色
    QString tableBorder;      // 表格边框色
    QString tableHeadBg;      // 表头底色
    QString ruleColor;        // 分割线色
    QString imageLabel;       // 图片降级文案前缀（由 QML 用 tr.id 传入，C++ 不写界面字）
    int bodyPx = 13;          // 正文字号（px）；标题按 level 递增
    int headingMaxPx = 18;    // 一级标题最大字号（px）

    MarkdownTheme();
};

struct MarkdownRenderResult {
    QString html;             // 安全 HTML 子集（交给 TextEdit/Text 的 RichText）
    QString plain;            // 纯文本降级（规范化换行后的原文，截断时带提示；不丢内容）
    bool truncated = false;   // 输入超过上限被截断
    bool hadUnsafeContent = false;   // 源码里出现被转义/降级的危险内容（HTML 标签/危险链接/图片）
    int blockCount = 0;       // 顶层块数（诊断用）
    QStringList warnings;     // 降级留痕（degraded: 前缀），只进日志/诊断，不弹 UI
};

// 渲染 Markdown → 安全 HTML 子集。
MarkdownRenderResult renderMarkdown(const QString &source, const MarkdownTheme &theme);

// 便捷：只取 html。
QString markdownToHtml(const QString &source, const MarkdownTheme &theme);

// 纯文本/用户消息渲染：转义 + 换行→<br> + http(s) URL 自动成链接（保留句末标点）。
QString renderPlainTextHtml(const QString &source, const MarkdownTheme &theme, bool *hadUnsafe = nullptr);

// 外链白名单：仅 http/https 且 host 非空、无空白/控制字符、长度 ≤ 2048。
bool isSafeExternalUrl(const QString &url);

} // namespace DeskMate

#endif // MARKDOWNRENDER_H
