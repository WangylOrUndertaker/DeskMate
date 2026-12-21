#include "integration/MarkdownRender.h"

#include <QRegularExpression>
#include <QUrl>
#include <QVector>

namespace DeskMate {

// ─────────────────────────────────────────────────────────────────────
// 主题：默认值只给非 QML 调用方（unit-tests）兜底；
// 真实界面一律由 QML 传 ThemeTokens 令牌（保持唯一视觉事实源）。
// ─────────────────────────────────────────────────────────────────────

MarkdownTheme::MarkdownTheme()
    : linkColor(QStringLiteral("#4A90D9"))
    , codeBg(QStringLiteral("#F2F3F5"))
    , codeText(QStringLiteral("#3B3F45"))
    , inlineCodeBg(QStringLiteral("#F2F3F5"))
    , inlineCodeText(QStringLiteral("#3B3F45"))
    , quoteText(QStringLiteral("#6E675E"))
    , quoteBg(QStringLiteral("#F7F5F1"))
    , tableBorder(QStringLiteral("#D8DCE1"))
    , tableHeadBg(QStringLiteral("#F2F3F5"))
    , ruleColor(QStringLiteral("#E5E8EB"))
    , imageLabel(QStringLiteral("image"))
    , bodyPx(13)
    , headingMaxPx(18)
{
}

namespace {

constexpr int kMaxInputChars = 20000;
constexpr int kMaxQuoteDepth = 6;
constexpr int kMaxListDepth = 4;
constexpr int kMaxTableCols = 8;
constexpr int kMaxTableRows = 200;
constexpr int kMaxInlineDepth = 4;

// 正文先转义这些字符（& 必须第一个，否则会把已生成的实体再转一次）。
QString esc(const QString &s)
{
    QString out;
    out.reserve(s.size() + 16);
    for (const QChar ch : s) {
        switch (ch.unicode()) {
        case '&': out += QLatin1String("&amp;"); break;
        case '<': out += QLatin1String("&lt;"); break;
        case '>': out += QLatin1String("&gt;"); break;
        case '"': out += QLatin1String("&quot;"); break;
        default: out += ch; break;
        }
    }
    return out;
}

// 颜色值只放行 #rgb/#rrggbb/#aarrggbb 与 CSS 关键字，防主题字段被用来注入属性。
QString safeColor(const QString &c, const QString &fallback)
{
    static const QRegularExpression hexRe(QStringLiteral("^#[0-9a-fA-F]{3,8}$"));
    static const QRegularExpression kwRe(QStringLiteral("^[a-zA-Z]{3,20}$"));
    const QString v = c.trimmed();
    if (hexRe.match(v).hasMatch() || kwRe.match(v).hasMatch())
        return v;
    return fallback;
}

int clampInt(int v, int lo, int hi)
{
    return v < lo ? lo : (v > hi ? hi : v);
}

QString ltrim(const QString &s)
{
    int i = 0;
    while (i < s.size() && (s[i] == QLatin1Char(' ') || s[i] == QLatin1Char('\t')))
        ++i;
    return i == 0 ? s : s.mid(i);
}

bool isBlankLine(const QString &line)
{
    for (const QChar ch : line) {
        if (!ch.isSpace())
            return false;
    }
    return true;
}

int leadingSpaces(const QString &line)
{
    int i = 0;
    while (i < line.size() && line[i] == QLatin1Char(' '))
        ++i;
    return i;
}

bool startsWithIndentedCode(const QString &line)
{
    return leadingSpaces(line) >= 4;
}

bool isFenceOpen(const QString &line, QChar *fenceChar, int *fenceLen, QString *info)
{
    const QString t = ltrim(line);
    if (t.size() < 3)
        return false;
    const QChar c = t.front();
    if (c != QLatin1Char('`') && c != QLatin1Char('~'))
        return false;
    int n = 0;
    while (n < t.size() && t[n] == c)
        ++n;
    if (n < 3)
        return false;
    const QString rest = t.mid(n).trimmed();
    // 反引号围栏的 info 串里不能再有反引号（CommonMark）
    if (c == QLatin1Char('`') && rest.contains(QLatin1Char('`')))
        return false;
    if (fenceChar) *fenceChar = c;
    if (fenceLen) *fenceLen = n;
    if (info) *info = rest;
    return true;
}

bool isFenceClose(const QString &line, QChar fenceChar, int fenceLen)
{
    const QString t = ltrim(line);
    if (t.size() < fenceLen)
        return false;
    int n = 0;
    while (n < t.size() && t[n] == fenceChar)
        ++n;
    if (n < fenceLen)
        return false;
    // 关闭围栏后只能是空白
    for (int i = n; i < t.size(); ++i) {
        if (!t[i].isSpace())
            return false;
    }
    return true;
}

bool isRuleLine(const QString &line)
{
    const QString t = line.trimmed();
    if (t.size() < 3)
        return false;
    QChar c;
    int count = 0;
    for (const QChar ch : t) {
        if (ch == QLatin1Char(' ') || ch == QLatin1Char('\t'))
            continue;
        if (count == 0) {
            if (ch != QLatin1Char('-') && ch != QLatin1Char('*') && ch != QLatin1Char('_'))
                return false;
            c = ch;
        } else if (ch != c) {
            return false;
        }
        ++count;
    }
    return count >= 3;
}

// ATX 标题行：返回级别 1~6 与内容；不是标题返回 0。
int parseHeadingLine(const QString &line, QString *textOut)
{
    const QString t = ltrim(line);
    int level = 0;
    while (level < t.size() && t[level] == QLatin1Char('#'))
        ++level;
    if (level < 1 || level > 6)
        return 0;
    if (level < t.size() && t[level] != QLatin1Char(' ') && t[level] != QLatin1Char('\t'))
        return 0;
    QString body = t.mid(level).trimmed();
    // 去掉结尾的连续 #（前面必须是空白或整串）
    int end = body.size();
    while (end > 0 && body[end - 1] == QLatin1Char('#'))
        --end;
    if (end < body.size() && (end == 0 || body[end - 1].isSpace()))
        body = body.left(end).trimmed();
    if (textOut) *textOut = body;
    return level;
}

// setext 标题下划线：整行仅 === 或 ---（≥2 字符）。返回级别 1/2，否则 0。
int setextLevel(const QString &line)
{
    const QString t = line.trimmed();
    if (t.size() < 2)
        return 0;
    const QChar c = t.front();
    if (c != QLatin1Char('=') && c != QLatin1Char('-'))
        return 0;
    for (const QChar ch : t) {
        if (ch != c && !ch.isSpace())
            return 0;
    }
    return c == QLatin1Char('=') ? 1 : 2;
}

// 引用行：去掉最多 3 个前导空格后以 > 开头；去掉一个 > 与可选空格。
bool stripQuoteMarker(const QString &line, QString *restOut)
{
    int i = 0;
    while (i < line.size() && i < 3 && line[i] == QLatin1Char(' '))
        ++i;
    if (i >= line.size() || line[i] != QLatin1Char('>'))
        return false;
    ++i;
    if (i < line.size() && line[i] == QLatin1Char(' '))
        ++i;
    if (restOut) *restOut = line.mid(i);
    return true;
}

struct ListMarker {
    bool hit = false;
    int indent = 0;        // 前导空格数
    bool ordered = false;
    int startNumber = 1;
    int markerLen = 0;     // 缩进后到正文前的字符数（"- " / "12. " / "- [x] "）
    int taskState = -1;    // -1 非任务，0 未完成 [ ]，1 已完成 [x]
};

ListMarker parseListMarker(const QString &line)
{
    ListMarker m;
    const int indent = leadingSpaces(line);
    m.indent = indent;
    int i = indent;
    if (i >= line.size())
        return m;

    const QChar c = line[i];
    int markerStart = i;
    if (c == QLatin1Char('-') || c == QLatin1Char('*') || c == QLatin1Char('+')) {
        m.ordered = false;
        ++i;
    } else if (c.isDigit()) {
        int j = i;
        while (j < line.size() && line[j].isDigit())
            ++j;
        if (j >= line.size() || j - i > 9)
            return m;
        if (line[j] != QLatin1Char('.') && line[j] != QLatin1Char(')'))
            return m;
        m.ordered = true;
        m.startNumber = line.mid(i, j - i).toInt();
        i = j + 1;
    } else {
        return m;
    }
    if (i < line.size() && line[i] != QLatin1Char(' ') && line[i] != QLatin1Char('\t'))
        return m;   // 标记后必须有空白（"-5℃" 不是列表）
    int ws = 0;
    while (i < line.size() && (line[i] == QLatin1Char(' ') || line[i] == QLatin1Char('\t'))) {
        ++i;
        ++ws;
        if (ws >= 4)
            break;
    }
    m.hit = true;
    m.markerLen = i - markerStart;

    // 任务列表：[ ] / [x] / [X]
    if (i + 2 < line.size() && line[i] == QLatin1Char('[')
        && (line[i + 1] == QLatin1Char(' ') || line[i + 1] == QLatin1Char('x')
            || line[i + 1] == QLatin1Char('X'))
        && line[i + 2] == QLatin1Char(']')) {
        const bool afterOk = (i + 3 >= line.size() || line[i + 3] == QLatin1Char(' ')
                              || line[i + 3] == QLatin1Char('\t'));
        if (afterOk) {
            m.taskState = (line[i + 1] == QLatin1Char(' ')) ? 0 : 1;
            int k = i + 3;
            if (k < line.size() && line[k] == QLatin1Char(' '))
                ++k;
            m.markerLen = k - markerStart;
        }
    }
    return m;
}

QString listItemRest(const QString &line, const ListMarker &m)
{
    const int start = m.indent + m.markerLen;
    return start >= line.size() ? QString() : line.mid(start);
}

// 表格分隔行：| --- | :---: | ---: |；aligns: 0 左 / 1 中 / 2 右。
bool parseTableSeparator(const QString &line, QVector<int> *alignsOut)
{
    const QString t = line.trimmed();
    if (t.isEmpty() || !t.contains(QLatin1Char('-')))
        return false;
    QString s = t;
    if (s.startsWith(QLatin1Char('|')))
        s.remove(0, 1);
    if (s.endsWith(QLatin1Char('|')))
        s.chop(1);
    const QStringList cells = s.split(QLatin1Char('|'));
    if (cells.isEmpty())
        return false;
    QVector<int> aligns;
    for (const QString &raw : cells) {
        const QString c = raw.trimmed();
        if (c.isEmpty())
            return false;
        int lead = 0, trail = 0;
        int a = 0, b = c.size();
        if (a < b && c[a] == QLatin1Char(':')) { ++lead; ++a; }
        if (b > a && c[b - 1] == QLatin1Char(':')) { ++trail; --b; }
        if (b <= a)
            return false;
        for (int i = a; i < b; ++i) {
            if (c[i] != QLatin1Char('-'))
                return false;
        }
        int al = 0;
        if (lead && trail) al = 1;
        else if (trail) al = 2;
        aligns.append(al);
    }
    if (alignsOut) *alignsOut = aligns;
    return !aligns.isEmpty();
}

// 按未转义的 | 拆表格行（\| 视为字面竖线）。首尾可选 | 去掉。
QStringList splitTableRow(const QString &line)
{
    QString s = line.trimmed();
    if (s.startsWith(QLatin1Char('|')))
        s.remove(0, 1);
    if (s.endsWith(QLatin1Char('|')) && !s.endsWith(QLatin1String("\\|")))
        s.chop(1);
    QStringList cells;
    QString cur;
    bool escNext = false;
    for (const QChar ch : s) {
        if (escNext) {
            if (ch == QLatin1Char('|'))
                cur += QLatin1Char('|');
            else {
                cur += QLatin1Char('\\');
                cur += ch;
            }
            escNext = false;
            continue;
        }
        if (ch == QLatin1Char('\\')) {
            escNext = true;
            continue;
        }
        if (ch == QLatin1Char('|')) {
            cells.append(cur.trimmed());
            cur.clear();
            continue;
        }
        cur += ch;
    }
    if (escNext)
        cur += QLatin1Char('\\');
    cells.append(cur.trimmed());
    return cells;
}

bool looksLikeTableRow(const QString &line)
{
    return line.contains(QLatin1Char('|')) && !isBlankLine(line);
}

// ─────────────────────────────────────────────────────────────────────
// 行内渲染（递归下降 + 深度上限 + 降级）
// ─────────────────────────────────────────────────────────────────────

struct InlineCtx {
    const MarkdownTheme *theme = nullptr;
    bool hadUnsafe = false;
    QStringList warnings;
    int depth = 0;
};

QString renderInline(const QString &text, InlineCtx &ctx);

// 链接/图片：只放行 http(s)（isSafeExternalUrl）；其它协议降级为文本并留痕。
QString renderLink(const QString &labelHtml, const QString &rawUrl, const QString &altLabel,
                   InlineCtx &ctx, bool image)
{
    QString url = rawUrl.trimmed();
    if (url.size() >= 2 && url.startsWith(QLatin1Char('<')) && url.endsWith(QLatin1Char('>')))
        url = url.mid(1, url.size() - 2).trimmed();
    const int sp = url.indexOf(QRegularExpression(QStringLiteral("\\s")));
    if (sp > 0)
        url = url.left(sp);   // 去掉可选 title："url \"标题\""

    if (!isSafeExternalUrl(url)) {
        ctx.hadUnsafe = true;
        ctx.warnings << QStringLiteral("degraded: unsafe link dropped (%1)").arg(url.left(40));
        if (image) {
            const QString label = altLabel.isEmpty() ? ctx.theme->imageLabel : altLabel;
            return QStringLiteral("<span style=\"color:%1;\">[%2]</span>")
                .arg(safeColor(ctx.theme->quoteText, QStringLiteral("#6E675E")), esc(label));
        }
        return labelHtml.isEmpty() ? esc(rawUrl) : labelHtml;
    }

    const QString linkColor = safeColor(ctx.theme->linkColor, QStringLiteral("#4A90D9"));
    if (image) {
        // 图片绝不出 <img>（T-254 安全契约：防 file:// 读本地盘/远程图加载）。
        // 安全 http(s) → 可点链接，标签 = imageLabel + alt。
        ctx.hadUnsafe = true;
        ctx.warnings << QStringLiteral("degraded: image rendered as link");
        const QString alt = altLabel.isEmpty() ? url : altLabel;
        return QStringLiteral("<a href=\"%1\" style=\"color:%2;\">[%3] %4</a>")
            .arg(esc(url), linkColor, esc(ctx.theme->imageLabel), esc(alt));
    }
    return QStringLiteral("<a href=\"%1\" style=\"color:%2;\">%3</a>")
        .arg(esc(url), linkColor, labelHtml.isEmpty() ? esc(url) : labelHtml);
}

// 找成对强调闭合标记；跳过转义与行内代码。返回位置，找不到 -1。
int findClosing(const QString &s, int from, const QString &delim, bool noIntraUnderscore)
{
    int i = from;
    while (i < s.size()) {
        const QChar ch = s[i];
        if (ch == QLatin1Char('\\')) {
            i += 2;
            continue;
        }
        if (ch == QLatin1Char('`') && delim != QLatin1String("`")) {
            int j = i + 1;
            while (j < s.size() && s[j] != QLatin1Char('`'))
                ++j;
            if (j < s.size()) { i = j + 1; continue; }
        }
        if (s.midRef(i, delim.size()) == delim) {
            const bool prevOk = i > from && !s[i - 1].isSpace();
            const bool nextOk = (i + delim.size() >= s.size())
                                || s[i + delim.size()] != delim.at(0);
            bool intraOk = true;
            if (noIntraUnderscore && delim.at(0) == QLatin1Char('_')) {
                const bool prevAlnum = i > 0 && s[i - 1].isLetterOrNumber();
                const bool nextAlnum = (i + delim.size() < s.size())
                                       && s[i + delim.size()].isLetterOrNumber();
                if (prevAlnum && nextAlnum)
                    intraOk = false;
            }
            if (prevOk && nextOk && intraOk)
                return i;
        }
        ++i;
    }
    return -1;
}

int scanUrlEnd(const QString &s, int start)
{
    int i = start;
    while (i < s.size()) {
        const QChar ch = s[i];
        // 只吃 ASCII 可见字符：中文标点（，。）与汉字天然终止 URL，
        // 也避免把“见 https://a.com/x，好”整段当成 URL。
        if (ch.unicode() <= 0x20 || ch.unicode() > 0x7E
            || ch == QLatin1Char('<') || ch == QLatin1Char('>')
            || ch == QLatin1Char('"') || ch == QLatin1Char('\'') || ch == QLatin1Char('`'))
            break;
        ++i;
    }
    return i;
}

// 剥掉 URL 末尾的 ASCII/中文标点，返回被剥后缀（原样补回正文）。
QString trimUrlPunct(const QString &url, int *trimmedLen)
{
    static const QString kTrailing = QStringLiteral(".,;:!?)]}。，；：！？、）】》\"'");
    QString u = url;
    while (!u.isEmpty() && kTrailing.contains(u.back()))
        u.chop(1);
    *trimmedLen = u.size();
    return url.mid(u.size());
}

QString renderInline(const QString &text, InlineCtx &ctx)
{
    if (ctx.depth > kMaxInlineDepth) {
        ctx.warnings << QStringLiteral("degraded: inline emphasis depth exceeded");
        return esc(text);
    }
    QString out;
    out.reserve(text.size() + 32);
    int i = 0;
    const int n = text.size();
    const QString linkColor = safeColor(ctx.theme->linkColor, QStringLiteral("#4A90D9"));

    auto tryEmphasis = [&](const QString &delim, const QString &openTag,
                           const QString &closeTag, bool noIntraWordUnderscore) -> bool {
        if (i + delim.size() > n || text.midRef(i, delim.size()) != delim)
            return false;
        if (i + delim.size() >= n || text[i + delim.size()].isSpace())
            return false;
        if (noIntraWordUnderscore && delim.size() == 1 && delim.at(0) == QLatin1Char('_')) {
            const bool prevAlnum = i > 0 && text[i - 1].isLetterOrNumber();
            const bool nextAlnum = (i + 1 < n) && text[i + 1].isLetterOrNumber();
            if (prevAlnum && nextAlnum)
                return false;
        }
        if (noIntraWordUnderscore && delim.size() == 2 && i > 0
            && text[i - 1].isLetterOrNumber())
            return false;
        const int close = findClosing(text, i + delim.size(), delim, noIntraWordUnderscore);
        if (close < 0)
            return false;
        const QString inner = text.mid(i + delim.size(), close - (i + delim.size()));
        if (inner.isEmpty())
            return false;
        ctx.depth += 1;
        const QString innerHtml = renderInline(inner, ctx);
        ctx.depth -= 1;
        out += openTag + innerHtml + closeTag;
        i = close + delim.size();
        return true;
    };

    while (i < n) {
        const QChar ch = text[i];

        // 段落内硬换行（joinParagraphLines 用 \n 传递）→ <br>
        if (ch == QLatin1Char('\n')) {
            out += QLatin1String("<br>");
            ++i;
            continue;
        }

        // 反斜杠转义
        if (ch == QLatin1Char('\\') && i + 1 < n) {
            const QChar nx = text[i + 1];
            static const QString kEscapable = QStringLiteral("\\`*_{}[]()#+-.!>~|");
            if (kEscapable.contains(nx)) {
                out += esc(QString(nx));
                i += 2;
                continue;
            }
        }

        // 行内代码 `code`（支持多重反引号）
        if (ch == QLatin1Char('`')) {
            int ticks = 0;
            while (i + ticks < n && text[i + ticks] == QLatin1Char('`'))
                ++ticks;
            const QString fence(ticks, QLatin1Char('`'));
            int j = text.indexOf(fence, i + ticks);
            while (j >= 0) {
                int run = 0;
                while (j + run < n && text[j + run] == QLatin1Char('`'))
                    ++run;
                if (run == ticks)
                    break;
                j = text.indexOf(fence, j + run);
            }
            if (j >= 0) {
                QString code = text.mid(i + ticks, j - (i + ticks));
                if (code.size() >= 2 && code.startsWith(QLatin1Char(' '))
                    && code.endsWith(QLatin1Char(' ')) && !code.trimmed().isEmpty())
                    code = code.mid(1, code.size() - 2);
                out += QStringLiteral("<code style=\"background-color:%1; color:%2;\">%3</code>")
                    .arg(safeColor(ctx.theme->inlineCodeBg, QStringLiteral("#F2F3F5")),
                         safeColor(ctx.theme->inlineCodeText, QStringLiteral("#3B3F45")),
                         esc(code));
                i = j + ticks;
                continue;
            }
            out += esc(fence);   // 未闭合：当字面文本
            i += ticks;
            continue;
        }

        // 图片 ![alt](url) —— 必须排在普通链接前
        if (ch == QLatin1Char('!') && i + 1 < n && text[i + 1] == QLatin1Char('[')) {
            const int closeBracket = text.indexOf(QLatin1Char(']'), i + 2);
            if (closeBracket > 0 && closeBracket + 1 < n && text[closeBracket + 1] == QLatin1Char('(')) {
                const int closeParen = text.indexOf(QLatin1Char(')'), closeBracket + 2);
                if (closeParen > closeBracket + 1) {
                    const QString alt = text.mid(i + 2, closeBracket - (i + 2));
                    const QString url = text.mid(closeBracket + 2, closeParen - (closeBracket + 2));
                    out += renderLink(QString(), url, alt, ctx, /*image=*/true);
                    i = closeParen + 1;
                    continue;
                }
            }
            if (closeBracket < 0) {
                out += esc(text.mid(i));   // 未闭合：整段按原文转义
                break;
            }
        }

        // 普通链接 [label](url)
        if (ch == QLatin1Char('[')) {
            const int closeBracket = text.indexOf(QLatin1Char(']'), i + 1);
            if (closeBracket > 0 && closeBracket + 1 < n && text[closeBracket + 1] == QLatin1Char('(')) {
                const int closeParen = text.indexOf(QLatin1Char(')'), closeBracket + 2);
                if (closeParen > closeBracket + 1) {
                    const QString labelRaw = text.mid(i + 1, closeBracket - (i + 1));
                    const QString url = text.mid(closeBracket + 2, closeParen - (closeBracket + 2));
                    ctx.depth += 1;
                    const QString labelHtml = renderInline(labelRaw, ctx);
                    ctx.depth -= 1;
                    out += renderLink(labelHtml, url, QString(), ctx, /*image=*/false);
                    i = closeParen + 1;
                    continue;
                }
            }
        }

        // 自动链接 <https://...> 与原始 HTML 标签（一律转义，绝不透传）
        if (ch == QLatin1Char('<')) {
            const int close = text.indexOf(QLatin1Char('>'), i + 1);
            if (close > i + 1) {
                const QString inner = text.mid(i + 1, close - (i + 1)).trimmed();
                if (inner.startsWith(QLatin1String("http://"), Qt::CaseInsensitive)
                    || inner.startsWith(QLatin1String("https://"), Qt::CaseInsensitive)) {
                    if (isSafeExternalUrl(inner)) {
                        out += QStringLiteral("<a href=\"%1\" style=\"color:%2;\">%1</a>")
                            .arg(esc(inner), linkColor);
                    } else {
                        ctx.hadUnsafe = true;
                        ctx.warnings << QStringLiteral("degraded: unsafe autolink");
                        out += esc(inner);
                    }
                    i = close + 1;
                    continue;
                }
                static const QRegularExpression tagRe(
                    QStringLiteral("^/?[a-zA-Z][a-zA-Z0-9]*(\\s[^<>]*)?/?$"));
                if (tagRe.match(inner).hasMatch() || inner.contains(QLatin1Char('='))) {
                    ctx.hadUnsafe = true;
                    ctx.warnings << QStringLiteral("degraded: raw html escaped");
                }
            }
            out += QLatin1String("&lt;");
            ++i;
            continue;
        }

        // 裸 URL（http/https）
        if ((ch == QLatin1Char('h') || ch == QLatin1Char('H'))
            && (text.midRef(i, 7).compare(QLatin1String("http://"), Qt::CaseInsensitive) == 0
                || text.midRef(i, 8).compare(QLatin1String("https://"), Qt::CaseInsensitive) == 0)) {
            const bool startOk = (i == 0)
                || (!text[i - 1].isLetterOrNumber()
                    && text[i - 1] != QLatin1Char('/') && text[i - 1] != QLatin1Char(':'));
            if (startOk) {
                const int end = scanUrlEnd(text, i);
                const QString raw = text.mid(i, end - i);
                int keepLen = raw.size();
                const QString suffix = trimUrlPunct(raw, &keepLen);
                const QString url = raw.left(keepLen);
                if (isSafeExternalUrl(url)) {
                    out += QStringLiteral("<a href=\"%1\" style=\"color:%2;\">%1</a>")
                        .arg(esc(url), linkColor);
                } else {
                    ctx.hadUnsafe = true;
                    out += esc(url);
                }
                out += esc(suffix);
                i = end;
                continue;
            }
        }

        // 删除线 ~~text~~
        if (ch == QLatin1Char('~') && i + 1 < n && text[i + 1] == QLatin1Char('~')) {
            if (tryEmphasis(QStringLiteral("~~"), QStringLiteral("<s>"), QStringLiteral("</s>"), false))
                continue;
        }

        // 加粗 **text** / __text__
        if (ch == QLatin1Char('*') && i + 1 < n && text[i + 1] == QLatin1Char('*')) {
            if (tryEmphasis(QStringLiteral("**"), QStringLiteral("<b>"), QStringLiteral("</b>"), false))
                continue;
        }
        if (ch == QLatin1Char('_') && i + 1 < n && text[i + 1] == QLatin1Char('_')) {
            if (tryEmphasis(QStringLiteral("__"), QStringLiteral("<b>"), QStringLiteral("</b>"), true))
                continue;
        }

        // 斜体 *text* / _text_
        if (ch == QLatin1Char('*') && !(i + 1 < n && text[i + 1] == QLatin1Char('*'))) {
            if (tryEmphasis(QStringLiteral("*"), QStringLiteral("<i>"), QStringLiteral("</i>"), false))
                continue;
        }
        if (ch == QLatin1Char('_') && !(i + 1 < n && text[i + 1] == QLatin1Char('_'))) {
            if (tryEmphasis(QStringLiteral("_"), QStringLiteral("<i>"), QStringLiteral("</i>"), true))
                continue;
        }

        // 普通字符（逐段转义）
        int j = i + 1;
        while (j < n) {
            const QChar c2 = text[j];
            if (c2 == QLatin1Char('\\') || c2 == QLatin1Char('`') || c2 == QLatin1Char('!')
                || c2 == QLatin1Char('[') || c2 == QLatin1Char('<') || c2 == QLatin1Char('*')
                || c2 == QLatin1Char('_') || c2 == QLatin1Char('~') || c2 == QLatin1Char('\n')
                || ((c2 == QLatin1Char('h') || c2 == QLatin1Char('H'))
                    && (text.midRef(j, 7).compare(QLatin1String("http://"), Qt::CaseInsensitive) == 0
                        || text.midRef(j, 8).compare(QLatin1String("https://"), Qt::CaseInsensitive) == 0)))
                break;
            ++j;
        }
        out += esc(text.mid(i, j - i));
        i = j;
    }
    return out;
}

// ─────────────────────────────────────────────────────────────────────
// 块级渲染
// ─────────────────────────────────────────────────────────────────────

struct BlockCtx {
    const MarkdownTheme *theme = nullptr;
    MarkdownRenderResult *res = nullptr;
    int quoteDepth = 0;
    int listDepth = 0;
};

QString renderBlocks(const QStringList &lines, BlockCtx &ctx);

// 段落内多行合并：软换行变空格；行尾两空格或反斜杠 → 硬换行（\n 传递给行内变 <br>）。
QString joinParagraphLines(const QStringList &lines)
{
    QString out;
    bool prevBreak = false;
    for (int i = 0; i < lines.size(); ++i) {
        QString l = lines[i];
        bool breakAfter = false;
        if (l.endsWith(QLatin1String("  "))) {
            l = l.left(l.size() - 2);
            breakAfter = true;
        } else if (l.endsWith(QLatin1Char('\\')) && !l.endsWith(QLatin1String("\\\\"))) {
            l = l.left(l.size() - 1);
            breakAfter = true;
        }
        if (i > 0)
            out += prevBreak ? QLatin1String("\n") : QLatin1String(" ");
        out += l;
        prevBreak = breakAfter;
    }
    return out;
}

QString headingStyle(int level, const MarkdownTheme *theme)
{
    // 字号阶梯：h1=body+5 … h6=body；夹在 [bodyPx, headingMaxPx]（h6 不小于 body）。
    const int extra = qMax(0, 6 - level);
    int px = theme->bodyPx + (extra * qMax(1, (theme->headingMaxPx - theme->bodyPx)) / 5);
    px = clampInt(px, theme->bodyPx, qMax(theme->bodyPx, theme->headingMaxPx));
    const int top = level <= 2 ? 10 : 8;
    return QStringLiteral("font-size:%1px; font-weight:bold; margin-top:%2px; margin-bottom:5px;")
        .arg(px).arg(top);
}

// 代码卡片：单格表格（宽度 100% + bgcolor → 整卡底色）+ pre-wrap 文本。
QString codeCardHtml(const QString &code, const MarkdownTheme *theme)
{
    const QString bg = safeColor(theme->codeBg, QStringLiteral("#F2F3F5"));
    const QString fg = safeColor(theme->codeText, QStringLiteral("#3B3F45"));
    const int px = clampInt(theme->bodyPx - 1, 10, 16);
    return QStringLiteral(
               "<table width=\"100%\" cellspacing=\"0\" cellpadding=\"8\" bgcolor=\"%1\">"
               "<tr><td><div style=\"white-space:pre-wrap; margin:0; color:%2; font-size:%3px;\">%4</div>"
               "</td></tr></table>")
        .arg(bg, fg).arg(px).arg(esc(code));
}

// 列表：lines 中以 baseIndent 对齐的一组项（可递归嵌套）。
QString renderList(const QStringList &lines, int &i, int baseIndent, bool ordered, BlockCtx &ctx)
{
    const MarkdownTheme *theme = ctx.theme;
    if (ctx.listDepth >= kMaxListDepth) {
        ctx.res->warnings << QStringLiteral("degraded: list depth exceeded");
        // 降级：把各项文本按段落输出（不嵌套列表）
        QString flat;
        while (i < lines.size()) {
            const ListMarker m = parseListMarker(lines[i]);
            if (!m.hit || m.indent != baseIndent)
                break;
            QString text = listItemRest(lines[i], m);
            if (m.taskState >= 0)
                text = (m.taskState == 1 ? QStringLiteral("\u2611 ") : QStringLiteral("\u2610 ")) + text;
            InlineCtx ictx;
            ictx.theme = theme;
            flat += QStringLiteral("<div style=\"margin-top:2px; margin-bottom:2px;\">%1</div>")
                .arg(renderInline(text, ictx));
            if (ictx.hadUnsafe) ctx.res->hadUnsafeContent = true;
            ctx.res->warnings << ictx.warnings;
            ++i;
        }
        return flat;
    }

    QString out;
    out += ordered ? QStringLiteral("<ol style=\"margin-top:4px; margin-bottom:4px;\">")
                   : QStringLiteral("<ul style=\"margin-top:4px; margin-bottom:4px;\">");
    bool firstItem = true;
    while (i < lines.size()) {
        const ListMarker m = parseListMarker(lines[i]);
        if (!m.hit || m.indent != baseIndent || m.ordered != ordered)
            break;

        // 收集本项内容行（首行去掉标记；续行去掉内容缩进；嵌套列表保留缩进）
        QStringList itemLines;
        QString first = listItemRest(lines[i], m);
        if (m.taskState >= 0)
            first = (m.taskState == 1 ? QStringLiteral("\u2611 ") : QStringLiteral("\u2610 ")) + first;
        itemLines << first;
        const int contentIndent = baseIndent + m.markerLen;
        ++i;
        while (i < lines.size()) {
            const QString &l = lines[i];
            if (isBlankLine(l)) {
                // 看下一个非空行：仍是本列表/缩进续行 → 项内空行
                int k = i;
                while (k < lines.size() && isBlankLine(lines[k]))
                    ++k;
                if (k >= lines.size())
                    break;
                const ListMarker nm = parseListMarker(lines[k]);
                if (nm.hit && nm.indent >= baseIndent)
                    break;   // 空行后是列表项（松散列表）→ 交给外层循环
                if (leadingSpaces(lines[k]) > baseIndent) {
                    itemLines << QString();
                    ++i;
                    continue;
                }
                break;
            }
            const ListMarker nm = parseListMarker(l);
            if (nm.hit && nm.indent <= baseIndent)
                break;   // 下一个同级/更外层列表项或顶层块
            const int ind = leadingSpaces(l);
            if (ind > baseIndent) {
                // 续行：最多剥掉 contentIndent 个前导空格（保留相对嵌套缩进）
                int strip = qMin(ind, contentIndent);
                itemLines << l.mid(strip);
                ++i;
                continue;
            }
            // 懒续行：紧跟在项文本后的非块行 → 并入本项（仅当上一行非空且不是新块）
            if (!isBlankLine(itemLines.isEmpty() ? QString() : itemLines.last())
                && !isFenceOpen(l, nullptr, nullptr, nullptr)
                && parseHeadingLine(l, nullptr) == 0 && !isRuleLine(l)
                && !stripQuoteMarker(l, nullptr)) {
                itemLines << l;
                ++i;
                continue;
            }
            break;
        }
        // 去掉项尾空行
        while (!itemLines.isEmpty() && isBlankLine(itemLines.last()))
            itemLines.removeLast();

        // 单段紧凑项：直接行内输出（避免 <li> 内多包一层 div 的间距）
        bool simple = itemLines.size() == 1;
        if (!simple) {
            // 多行：若所有行都不是块起始（围栏/标题/列表/引用/规则/缩进代码）→ 按段落合并
            bool hasBlock = false;
            for (int k = 1; k < itemLines.size(); ++k) {
                const QString &l = itemLines[k];
                if (isFenceOpen(l, nullptr, nullptr, nullptr) || parseHeadingLine(l, nullptr) > 0
                    || isRuleLine(l) || stripQuoteMarker(l, nullptr)
                    || parseListMarker(l).hit || startsWithIndentedCode(l)) {
                    hasBlock = true;
                    break;
                }
            }
            if (!hasBlock)
                simple = true;
        }
        QString itemHtml;
        if (simple) {
            InlineCtx ictx;
            ictx.theme = theme;
            ictx.hadUnsafe = false;
            itemHtml = renderInline(joinParagraphLines(itemLines), ictx);
            if (ictx.hadUnsafe) ctx.res->hadUnsafeContent = true;
            ctx.res->warnings << ictx.warnings;
        } else {
            BlockCtx sub;
            sub.theme = theme;
            sub.res = ctx.res;
            sub.quoteDepth = ctx.quoteDepth;
            sub.listDepth = ctx.listDepth + 1;
            itemHtml = renderBlocks(itemLines, sub);
        }
        out += QStringLiteral("<li>%1</li>").arg(itemHtml);
        firstItem = false;
    }
    out += ordered ? QLatin1String("</ol>") : QLatin1String("</ul>");
    Q_UNUSED(firstItem);
    return out;
}

// 表格：表头 + 分隔行 + 数据行 → Qt 表格（实线网格，宽度 100%）。
QString tableHtml(const QStringList &header, const QStringList &rows, const QVector<int> &aligns,
                  BlockCtx &ctx)
{
    const MarkdownTheme *theme = ctx.theme;
    const QString border = safeColor(theme->tableBorder, QStringLiteral("#D8DCE1"));
    const QString headBg = safeColor(theme->tableHeadBg, QStringLiteral("#F2F3F5"));

    int cols = header.size();
    for (const QString &r : rows) {
        const int c = splitTableRow(r).size();
        cols = qMax(cols, c);
    }
    cols = qMin(cols, kMaxTableCols);

    auto cellHtml = [&](const QString &text, int col, bool head) -> QString {
        InlineCtx ictx;
        ictx.theme = theme;
        const QString inner = renderInline(text, ictx);
        if (ictx.hadUnsafe) ctx.res->hadUnsafeContent = true;
        ctx.res->warnings << ictx.warnings;
        const int al = col < aligns.size() ? aligns.at(col) : 0;
        const QString alignAttr = al == 1 ? QStringLiteral("center")
                                          : (al == 2 ? QStringLiteral("right") : QStringLiteral("left"));
        if (head) {
            return QStringLiteral("<th align=\"%1\" bgcolor=\"%2\">%3</th>")
                .arg(alignAttr, headBg, inner);
        }
        return QStringLiteral("<td align=\"%1\">%2</td>").arg(alignAttr, inner);
    };

    QString out;
    out += QStringLiteral("<table border=\"1\" bordercolor=\"%1\" cellspacing=\"0\" cellpadding=\"4\" width=\"100%\">")
        .arg(border);
    // 表头
    out += QLatin1String("<tr>");
    for (int c = 0; c < cols; ++c) {
        const QString cell = c < header.size() ? header.at(c) : QString();
        out += cellHtml(cell, c, /*head=*/true);
    }
    out += QLatin1String("</tr>");
    // 数据行
    int rowCount = 0;
    for (const QString &r : rows) {
        if (++rowCount > kMaxTableRows) {
            ctx.res->warnings << QStringLiteral("degraded: table rows truncated");
            break;
        }
        const QStringList cells = splitTableRow(r);
        out += QLatin1String("<tr>");
        for (int c = 0; c < cols; ++c) {
            out += cellHtml(c < cells.size() ? cells.at(c) : QString(), c, /*head=*/false);
        }
        out += QLatin1String("</tr>");
    }
    out += QLatin1String("</table>");
    // 表格后留一点间距（Qt 表格无 margin 样式）
    out += QStringLiteral("<div style=\"font-size:2px; margin:0;\">&nbsp;</div>");
    return out;
}

QString renderBlocks(const QStringList &lines, BlockCtx &ctx)
{
    const MarkdownTheme *theme = ctx.theme;
    QString out;
    int i = 0;
    const int n = lines.size();
    int blocks = 0;

    while (i < n) {
        const QString &line = lines[i];
        if (isBlankLine(line)) {
            ++i;
            continue;
        }

        // ① 围栏代码块
        QChar fenceChar;
        int fenceLen = 0;
        QString info;
        if (isFenceOpen(line, &fenceChar, &fenceLen, &info)) {
            ++i;
            QStringList codeLines;
            bool closed = false;
            while (i < n) {
                if (isFenceClose(lines[i], fenceChar, fenceLen)) {
                    closed = true;
                    ++i;
                    break;
                }
                codeLines << lines[i];
                ++i;
            }
            if (!closed)
                ctx.res->warnings << QStringLiteral("degraded: unclosed code fence");
            Q_UNUSED(info);
            out += codeCardHtml(codeLines.join(QLatin1Char('\n')), theme);
            ++blocks;
            continue;
        }

        // ② ATX 标题
        QString headingText;
        const int level = parseHeadingLine(line, &headingText);
        if (level > 0) {
            InlineCtx ictx;
            ictx.theme = theme;
            const QString inner = renderInline(headingText, ictx);
            if (ictx.hadUnsafe) ctx.res->hadUnsafeContent = true;
            ctx.res->warnings << ictx.warnings;
            out += QStringLiteral("<div style=\"%1\">%2</div>")
                .arg(headingStyle(level, theme), inner);
            ++blocks;
            // 跳过紧随其后的空行
            ++i;
            continue;
        }

        // ③ 分割线（--- *** ___）
        if (isRuleLine(line) && !looksLikeTableRow(line)) {
            out += QStringLiteral("<table width=\"100%\" cellspacing=\"0\" cellpadding=\"0\" bgcolor=\"%1\">"
                                  "<tr><td style=\"font-size:1px; margin:0;\">&nbsp;</td></tr></table>")
                .arg(safeColor(theme->ruleColor, QStringLiteral("#E5E8EB")));
            ++blocks;
            ++i;
            continue;
        }

        // ④ 引用（> ...）：连续引用行 → 单格卡片（底色整宽 + 左内边距）+ 递归块
        QString quoteRest;
        if (stripQuoteMarker(line, &quoteRest)) {
            QStringList inner;
            while (i < n) {
                QString rest;
                if (stripQuoteMarker(lines[i], &rest)) {
                    inner << rest;
                    ++i;
                } else if (!isBlankLine(lines[i]) && !inner.isEmpty()
                           && !isBlankLine(inner.last())
                           && parseListMarker(lines[i]).hit == false
                           && parseHeadingLine(lines[i], nullptr) == 0
                           && !isRuleLine(lines[i])
                           && !isFenceOpen(lines[i], nullptr, nullptr, nullptr)) {
                    // 懒惰续行：并入引用
                    inner << lines[i];
                    ++i;
                } else {
                    break;
                }
            }
            if (ctx.quoteDepth >= kMaxQuoteDepth) {
                ctx.res->warnings << QStringLiteral("degraded: quote depth exceeded");
                InlineCtx ictx;
                ictx.theme = theme;
                const QString inner2 = renderInline(joinParagraphLines(inner), ictx);
                if (ictx.hadUnsafe) ctx.res->hadUnsafeContent = true;
                ctx.res->warnings << ictx.warnings;
                out += QStringLiteral("<div style=\"margin-left:12px; color:%1;\">%2</div>")
                    .arg(safeColor(theme->quoteText, QStringLiteral("#6E675E")), inner2);
            } else {
                BlockCtx sub;
                sub.theme = theme;
                sub.res = ctx.res;
                sub.quoteDepth = ctx.quoteDepth + 1;
                sub.listDepth = ctx.listDepth;
                const QString innerHtml = renderBlocks(inner, sub);
                const QString bg = safeColor(theme->quoteBg, QStringLiteral("#F7F5F1"));
                const QString fg = safeColor(theme->quoteText, QStringLiteral("#6E675E"));
                out += QStringLiteral(
                           "<table width=\"100%\" cellspacing=\"0\" cellpadding=\"8\" bgcolor=\"%1\">"
                           "<tr><td style=\"color:%2;\">%3</td></tr></table>")
                    .arg(bg, fg, innerHtml);
            }
            ++blocks;
            continue;
        }

        // ⑤ 列表
        const ListMarker lm = parseListMarker(line);
        if (lm.hit) {
            out += renderList(lines, i, lm.indent, lm.ordered, ctx);
            ++blocks;
            continue;
        }

        // ⑥ GFM 表格：当前行含 | 且下一行是分隔行
        if (looksLikeTableRow(line) && i + 1 < n) {
            QVector<int> aligns;
            if (parseTableSeparator(lines[i + 1], &aligns)) {
                const QStringList header = splitTableRow(line);
                if (header.size() == aligns.size() || header.size() > 0) {
                    QStringList rows;
                    int j = i + 2;
                    while (j < n && looksLikeTableRow(lines[j])) {
                        // 下一行是新表格表头（后跟分隔行）→ 停止当前表
                        if (j + 1 < n && parseTableSeparator(lines[j + 1], nullptr))
                            break;
                        rows << lines[j];
                        ++j;
                    }
                    const int hcols = splitTableRow(line).size();
                    QVector<int> al2 = aligns;
                    if (al2.size() < hcols)
                        al2.resize(hcols);
                    if (hcols > kMaxTableCols)
                        ctx.res->warnings << QStringLiteral("degraded: table columns truncated");
                    out += tableHtml(header, rows, al2, ctx);
                    ++blocks;
                    i = j;
                    continue;
                }
            }
        }

        // ⑦ 缩进代码块（4 空格）
        if (startsWithIndentedCode(line)) {
            QStringList codeLines;
            while (i < n) {
                if (startsWithIndentedCode(lines[i])) {
                    codeLines << lines[i].mid(4);
                    ++i;
                } else if (isBlankLine(lines[i])) {
                    // 后面仍有缩进行才算块内空行
                    int k = i;
                    while (k < n && isBlankLine(lines[k]))
                        ++k;
                    if (k < n && startsWithIndentedCode(lines[k])) {
                        codeLines << QString();
                        ++i;
                    } else {
                        break;
                    }
                } else {
                    break;
                }
            }
            out += codeCardHtml(codeLines.join(QLatin1Char('\n')), theme);
            ++blocks;
            continue;
        }

        // ⑧ 段落（可被 setext 标题下划线收尾）
        if (i + 1 < n) {
            const int sl = setextLevel(lines[i + 1]);
            if (sl > 0) {
                InlineCtx ictx;
                ictx.theme = theme;
                const QString inner = renderInline(line.trimmed(), ictx);
                if (ictx.hadUnsafe) ctx.res->hadUnsafeContent = true;
                ctx.res->warnings << ictx.warnings;
                out += QStringLiteral("<div style=\"%1\">%2</div>")
                    .arg(headingStyle(sl, theme), inner);
                ++blocks;
                i += 2;
                continue;
            }
        }
        QStringList para;
        while (i < n) {
            const QString &l = lines[i];
            if (isBlankLine(l))
                break;
            if (!para.isEmpty()) {
                // 段落被块边界打断：围栏/标题/规则/引用/列表/缩进代码/新表头；
                // 注意 isRuleLine 不能单独当边界——下一行若是表头+分隔行结构，
                // 当前行可能是表格表头或分隔行（如 "| --- | --- |" 本身也是 isRuleLine 形态）。
                const bool nextIsTableHead = (i + 1 < n && looksLikeTableRow(l)
                                              && parseTableSeparator(lines[i + 1], nullptr));
                if (nextIsTableHead)
                    break;
                if (isFenceOpen(l, nullptr, nullptr, nullptr) || parseHeadingLine(l, nullptr) > 0
                    || isRuleLine(l) || stripQuoteMarker(l, nullptr) || parseListMarker(l).hit
                    || startsWithIndentedCode(l))
                    break;
            }
            para << l;
            ++i;
        }
        InlineCtx ictx;
        ictx.theme = theme;
        const QString inner = renderInline(joinParagraphLines(para), ictx);
        if (ictx.hadUnsafe) ctx.res->hadUnsafeContent = true;
        ctx.res->warnings << ictx.warnings;
        out += QStringLiteral("<div style=\"margin-top:3px; margin-bottom:3px;\">%1</div>").arg(inner);
        ++blocks;
    }
    ctx.res->blockCount += blocks;
    return out;
}

} // namespace

// ─────────────────────────────────────────────────────────────────────
// 公共 API
// ─────────────────────────────────────────────────────────────────────

bool isSafeExternalUrl(const QString &url)
{
    if (url.isEmpty() || url.size() > 2048)
        return false;
    for (const QChar ch : url) {
        if (ch.isSpace() || ch.category() == QChar::Other_Control)
            return false;
        if (ch.unicode() < 0x20 || ch.unicode() > 0x7E)
            return false;   // 只放行 ASCII 可见字符（防编码混淆）
    }
    if (!url.startsWith(QLatin1String("http://"), Qt::CaseInsensitive)
        && !url.startsWith(QLatin1String("https://"), Qt::CaseInsensitive))
        return false;
    if (url.contains(QLatin1Char('\\')))
        return false;
    if (url.contains(QLatin1Char('@')))
        return false;   // 拒绝 userinfo 混淆 http://good.com@evil.com
    const QUrl u(url, QUrl::StrictMode);
    if (!u.isValid())
        return false;
    if (u.scheme().compare(QLatin1String("http"), Qt::CaseInsensitive) != 0
        && u.scheme().compare(QLatin1String("https"), Qt::CaseInsensitive) != 0)
        return false;
    return !u.host().isEmpty();
}

QString renderPlainTextHtml(const QString &source, const MarkdownTheme &theme, bool *hadUnsafe)
{
    if (hadUnsafe) *hadUnsafe = false;
    QString normalized = source;
    normalized.replace(QLatin1String("\r\n"), QLatin1String("\n"));
    normalized.replace(QLatin1Char('\r'), QLatin1Char('\n'));

    static const QRegularExpression urlRe(QStringLiteral("\\b(https?://[^\\s<>\"'&]+)"),
                                          QRegularExpression::CaseInsensitiveOption);
    const QString linkColor = safeColor(theme.linkColor, QStringLiteral("#4A90D9"));

    QString out;
    out.reserve(normalized.size() + 32);
    const QStringList parts = normalized.split(QLatin1Char('\n'));
    for (int pi = 0; pi < parts.size(); ++pi) {
        const QString &line = parts.at(pi);
        QString rebuilt;
        rebuilt.reserve(line.size() + 24);
        int last = 0;
        auto it = urlRe.globalMatch(line);
        while (it.hasNext()) {
            const QRegularExpressionMatch m = it.next();
            rebuilt += esc(line.mid(last, m.capturedStart() - last));
            const QString raw = m.captured(1);
            int keepLen = raw.size();
            const QString suffix = trimUrlPunct(raw, &keepLen);
            const QString url = raw.left(keepLen);
            if (isSafeExternalUrl(url)) {
                rebuilt += QStringLiteral("<a href=\"%1\" style=\"color:%2;\">%1</a>")
                    .arg(esc(url), linkColor);
            } else {
                if (hadUnsafe) *hadUnsafe = true;
                rebuilt += esc(url);
            }
            rebuilt += esc(suffix);
            last = m.capturedEnd();
        }
        rebuilt += esc(line.mid(last));
        if (pi > 0)
            out += QLatin1String("<br>");
        out += rebuilt;
    }
    return out;
}

MarkdownRenderResult renderMarkdown(const QString &source, const MarkdownTheme &theme)
{
    MarkdownRenderResult res;
    QString normalized = source;
    normalized.replace(QLatin1String("\r\n"), QLatin1String("\n"));
    normalized.replace(QLatin1Char('\r'), QLatin1Char('\n'));
    // Tab 展开成 4 空格（缩进代码/列表缩进判定一致）
    normalized.replace(QLatin1Char('\t'), QLatin1String("    "));

    if (normalized.size() > kMaxInputChars) {
        res.truncated = true;
        int cut = kMaxInputChars;
        const int nl = normalized.lastIndexOf(QLatin1Char('\n'), cut);
        if (nl > kMaxInputChars / 2)
            cut = nl;
        normalized = normalized.left(cut);
        res.warnings << QStringLiteral("truncated: input exceeds %1 chars").arg(kMaxInputChars);
    }
    res.plain = normalized;
    if (res.truncated)
        res.plain += QStringLiteral("\n\u2026");

    // 每个块的 renderInline 自带 InlineCtx，警告直接汇总进 res.warnings。
    BlockCtx bctx;
    bctx.theme = &theme;
    bctx.res = &res;

    const QStringList lines = normalized.split(QLatin1Char('\n'));
    res.html = renderBlocks(lines, bctx);
    return res;
}

QString markdownToHtml(const QString &source, const MarkdownTheme &theme)
{
    return renderMarkdown(source, theme).html;
}

} // namespace DeskMate
