#include "integration/HtmlToText.h"

#include <QRegularExpression>

namespace DeskMate {

namespace {

// 剥掉成对的非正文块（script/style/noscript/template/svg/head 里的元数据）。
// 用非贪婪 + DotMatchesEverything；大小写不敏感。
QString stripBlocks(const QString &html)
{
    static const QRegularExpression re(
        QStringLiteral("<(script|style|noscript|template|svg|head)\\b[^>]*>.*?</\\1\\s*>"),
        QRegularExpression::CaseInsensitiveOption | QRegularExpression::DotMatchesEverythingOption);
    QString out = html;
    out.remove(re);
    // 自闭合/未闭合的 script/style 残块（畸形 HTML 保守处理）
    static const QRegularExpression reOpen(
        QStringLiteral("<(script|style)\\b[^>]*>.*$"),
        QRegularExpression::CaseInsensitiveOption | QRegularExpression::DotMatchesEverythingOption);
    out.remove(reOpen);
    return out;
}

QString decodeEntities(const QString &s)
{
    QString out = s;
    out.replace(QLatin1String("&nbsp;"), QLatin1String(" "));
    out.replace(QLatin1String("&amp;"), QLatin1String("&"));
    out.replace(QLatin1String("&lt;"), QLatin1String("<"));
    out.replace(QLatin1String("&gt;"), QLatin1String(">"));
    out.replace(QLatin1String("&quot;"), QLatin1String("\""));
    out.replace(QLatin1String("&#39;"), QLatin1String("'"));
    out.replace(QLatin1String("&apos;"), QLatin1String("'"));
    out.replace(QLatin1String("&mdash;"), QString::fromUtf8("\u2014"));
    out.replace(QLatin1String("&ndash;"), QString::fromUtf8("\u2013"));
    out.replace(QLatin1String("&hellip;"), QString::fromUtf8("\u2026"));
    out.replace(QLatin1String("&copy;"), QString::fromUtf8("\u00A9"));
    // 数字实体 &#123; / &#x1F600;
    static const QRegularExpression dec(QStringLiteral("&#(x?)([0-9a-fA-F]+);"));
    QString result;
    int last = 0;
    auto it = dec.globalMatch(out);
    while (it.hasNext()) {
        const auto m = it.next();
        result += out.mid(last, m.capturedStart() - last);
        bool ok = false;
        const uint cp = m.captured(1).isEmpty()
            ? m.captured(2).toUInt(&ok, 10)
            : m.captured(2).toUInt(&ok, 16);
        if (ok && cp > 0 && cp <= 0x10FFFF)
            result += QString::fromUcs4(&cp, 1);
        else
            result += m.captured(0);
        last = m.capturedEnd();
    }
    result += out.mid(last);
    return result;
}

} // namespace

HtmlTextResult htmlToText(const QString &html, int maxChars)
{
    HtmlTextResult r;
    if (html.isEmpty())
        return r;

    // 标题先取（在剥 head 之前）
    static const QRegularExpression reTitle(
        QStringLiteral("<title[^>]*>(.*?)</title>"),
        QRegularExpression::CaseInsensitiveOption | QRegularExpression::DotMatchesEverythingOption);
    const auto tm = reTitle.match(html);
    if (tm.hasMatch())
        r.title = decodeEntities(tm.captured(1)).simplified();

    QString s = stripBlocks(html);
    // HTML 注释
    static const QRegularExpression reComment(QStringLiteral("<!--.*?-->"),
        QRegularExpression::DotMatchesEverythingOption);
    s.remove(reComment);
    // 块级标签边界 → 换行（保留段落感）
    static const QRegularExpression reBlock(
        QStringLiteral("</?(p|div|br|li|tr|h[1-6]|section|article|header|footer|table|ul|ol|blockquote)\\b[^>]*>"),
        QRegularExpression::CaseInsensitiveOption);
    s.replace(reBlock, QStringLiteral("\n"));
    // 其余标签整体剥掉
    static const QRegularExpression reTag(QStringLiteral("<[^>]+>"));
    s.remove(reTag);
    s = decodeEntities(s);
    // 空白压缩：行内多空格合一，多空行合一
    static const QRegularExpression reSpaces(QStringLiteral("[ \\t\\x0B\\f]+"));
    s.replace(reSpaces, QStringLiteral(" "));
    static const QRegularExpression reNl(QStringLiteral("\\s*\\n\\s*"));
    s.replace(reNl, QStringLiteral("\n"));
    static const QRegularExpression reMultiNl(QStringLiteral("\\n{3,}"));
    s.replace(reMultiNl, QStringLiteral("\n\n"));
    s = s.trimmed();

    if (maxChars > 0 && s.size() > maxChars) {
        r.truncated = true;
        s = s.left(maxChars);
    }
    r.text = s;
    return r;
}

} // namespace DeskMate
