#include "integration/SiteSearchFormat.h"

#include <QJsonArray>
#include <QJsonDocument>
#include <QJsonObject>
#include <QJsonParseError>
#include <QRegularExpression>
#include <QStringList>
#include <QUrlQuery>

namespace DeskMate {

namespace {

QString jsonString(const QJsonObject &o, const char *key)
{
    return o.value(QLatin1String(key)).toString();
}

// 从 content._links / item 中挑候选链接：优先 REST self（配了 API 模板可直接读），
// 其次显式 url/link，最后 webui 相对路径用 baseOrigin 补全。
QString pickLink(const QJsonObject &item, const QJsonObject &content,
                 const QString &baseOrigin)
{
    const QJsonObject cl = content.value(QStringLiteral("_links")).toObject();
    const QJsonObject il = item.value(QStringLiteral("_links")).toObject();
    QString link = jsonString(cl, "self");
    if (link.isEmpty())
        link = jsonString(cl, "webui");
    if (link.isEmpty())
        link = jsonString(item, "url");
    if (link.isEmpty())
        link = jsonString(item, "link");
    if (link.isEmpty())
        link = jsonString(item, "html_url");
    if (link.isEmpty())
        link = jsonString(il, "self");
    if (link.isEmpty())
        link = jsonString(il, "webui");
    if (!link.isEmpty() && !link.startsWith(QLatin1String("http://"))
        && !link.startsWith(QLatin1String("https://")) && !baseOrigin.isEmpty()) {
        if (!link.startsWith(QLatin1Char('/')))
            link.prepend(QLatin1Char('/'));
        link = baseOrigin + link;
    }
    return link.trimmed();
}

} // namespace

QString cleanSiteText(const QString &raw)
{
    QString s = raw;
    // 搜索高亮标记（各站点通用形态：成对包住命中词的纯文本标记）
    s.remove(QStringLiteral("@@@hl@@@"));
    s.remove(QStringLiteral("@@@endhl@@@"));
    // 数字实体 &#123; / &#x1F600;（先于命名实体处理，避免被 &amp; 影响）
    static const QRegularExpression numEnt(QStringLiteral("&#(x[0-9a-fA-F]+|[0-9]+);"));
    QString out;
    int last = 0;
    auto it = numEnt.globalMatch(s);
    while (it.hasNext()) {
        const auto m = it.next();
        out += s.mid(last, m.capturedStart() - last);
        const QString code = m.captured(1);
        bool ok = false;
        const uint cp = code.startsWith(QLatin1Char('x'), Qt::CaseInsensitive)
            ? code.mid(1).toUInt(&ok, 16)
            : code.toUInt(&ok, 10);
        if (ok && cp > 0 && cp <= 0x10FFFF)
            out += QString::fromUcs4(&cp, 1);
        else
            out += m.captured(0);
        last = m.capturedEnd();
    }
    out += s.mid(last);
    s = out;
    // 命名实体（&amp; 放最后，避免二次解码把 &amp;lt; 变成 <）
    s.replace(QStringLiteral("&nbsp;"), QStringLiteral(" "));
    s.replace(QStringLiteral("&quot;"), QStringLiteral("\""));
    s.replace(QStringLiteral("&apos;"), QStringLiteral("'"));
    s.replace(QStringLiteral("&#39;"), QStringLiteral("'"));
    s.replace(QStringLiteral("&lt;"), QStringLiteral("<"));
    s.replace(QStringLiteral("&gt;"), QStringLiteral(">"));
    s.replace(QStringLiteral("&amp;"), QStringLiteral("&"));
    // 不换行空格/零宽空格 → 普通空格
    s.replace(QChar(0x00A0), QLatin1Char(' '));
    s.replace(QChar(0x200B), QLatin1Char(' '));
    // 压缩连续空白
    static const QRegularExpression ws(QStringLiteral("\\s+"));
    s.replace(ws, QStringLiteral(" "));
    return s.trimmed();
}

SiteSearchFormatResult formatSiteSearchJson(const QByteArray &body,
                                             const QString &baseOrigin,
                                             int maxHits)
{
    SiteSearchFormatResult r;
    QJsonParseError err{};
    const QJsonDocument doc = QJsonDocument::fromJson(body, &err);
    if (err.error != QJsonParseError::NoError || !doc.isObject())
        return r;
    const QJsonObject o = doc.object();
    QJsonArray arr;
    if (o.value(QStringLiteral("results")).isArray())
        arr = o.value(QStringLiteral("results")).toArray();
    else if (o.value(QStringLiteral("items")).isArray())
        arr = o.value(QStringLiteral("items")).toArray();
    else
        return r;
    r.recognized = true;
    const int limit = maxHits > 0 ? maxHits : 12;
    for (const QJsonValue &v : arr) {
        if (r.hits.size() >= limit)
            break;
        const QJsonObject item = v.toObject();
        const QJsonObject content = item.value(QStringLiteral("content")).toObject();
        SiteSearchHit hit;
        QString t = jsonString(content, "title");
        if (t.isEmpty())
            t = jsonString(item, "title");
        if (t.isEmpty())
            t = jsonString(content, "displayTitle");
        hit.title = cleanSiteText(t);
        hit.link = pickLink(item, content, baseOrigin);
        QString sum = jsonString(item, "excerpt");
        if (sum.isEmpty())
            sum = jsonString(item, "description");
        if (sum.isEmpty())
            sum = jsonString(item, "summary");
        if (sum.isEmpty())
            sum = jsonString(content, "excerpt");
        hit.summary = cleanSiteText(sum);
        if (hit.title.isEmpty() && hit.link.isEmpty() && hit.summary.isEmpty())
            continue;
        r.hits.append(hit);
    }
    return r;
}

QString siteSearchHitsToText(const SiteSearchFormatResult &r)
{
    QString out;
    for (int i = 0; i < r.hits.size(); ++i) {
        const SiteSearchHit &h = r.hits.at(i);
        out += QStringLiteral("%1. %2\n").arg(i + 1).arg(
            h.title.isEmpty() ? QStringLiteral("(无标题)") : h.title);
        if (!h.link.isEmpty())
            out += QStringLiteral("   链接：%1\n").arg(h.link);
        if (!h.summary.isEmpty())
            out += QStringLiteral("   摘要：%1\n").arg(h.summary);
    }
    return out;
}

QString expandSearchUrl(const QString &tpl, const QString &scheme,
                        const QString &host, const QString &query)
{
    QString url = tpl;
    url.replace(QLatin1String("{scheme}"), scheme);
    url.replace(QLatin1String("{host}"), host);
    url.replace(QLatin1String("{query}"),
                QString::fromUtf8(QUrl::toPercentEncoding(query)));
    return url;
}

QString resolveSiteScheme(const QString &tpl, const QString &siteScheme)
{
    const QString t = tpl.trimmed().toLower();
    if (t.startsWith(QLatin1String("http://")))
        return QStringLiteral("http");
    if (t.startsWith(QLatin1String("https://")))
        return QStringLiteral("https");
    const QString s = siteScheme.trimmed().toLower();
    if (s == QLatin1String("http") || s == QLatin1String("https"))
        return s;
    return QStringLiteral("https");
}

SiteApiUrlResult expandSiteApiTemplate(const QString &apiTemplate, const QUrl &pageUrl)
{
    SiteApiUrlResult out;
    QString api = apiTemplate;
    api.replace(QLatin1String("{scheme}"), pageUrl.scheme());
    api.replace(QLatin1String("{host}"), pageUrl.host()
        + (pageUrl.port() > 0 ? QStringLiteral(":%1").arg(pageUrl.port()) : QString()));
    api.replace(QLatin1String("{path}"), QString::fromUtf8(
        QUrl::toPercentEncoding(pageUrl.path(), "/")));
    api.replace(QLatin1String("{query}"), pageUrl.query());
    // {param:name} = 链接 URL 查询参数 name 的值（解码后重新 URL 编码；缺省为空）
    static const QRegularExpression reParam(QStringLiteral("\\{param:([A-Za-z0-9_.\\-]+)\\}"));
    const QUrlQuery q(pageUrl);
    {
        QString expanded;
        int last = 0;
        auto it = reParam.globalMatch(api);
        while (it.hasNext()) {
            const auto m = it.next();
            expanded += api.mid(last, m.capturedStart() - last);
            const QString val = q.queryItemValue(m.captured(1), QUrl::FullyDecoded);
            expanded += QString::fromUtf8(QUrl::toPercentEncoding(val));
            last = m.capturedEnd();
        }
        expanded += api.mid(last);
        api = expanded;
    }
    // {seg:N} = 路径第 N 段（0 起）；{title} = 末段去扩展名、+转空格、解码
    const QStringList seg = pageUrl.path().split(QLatin1Char('/'), Qt::SkipEmptyParts);
    static const QRegularExpression reSeg(QStringLiteral("\\{seg:(\\d+)\\}"));
    {
        QString expanded;
        int last = 0;
        auto it = reSeg.globalMatch(api);
        while (it.hasNext()) {
            const auto m = it.next();
            expanded += api.mid(last, m.capturedStart() - last);
            const int idx = m.captured(1).toInt();
            expanded += idx < seg.size() ? seg.at(idx) : QString();
            last = m.capturedEnd();
        }
        expanded += api.mid(last);
        api = expanded;
    }
    if (!seg.isEmpty()) {
        QString lastSeg = seg.last();
        lastSeg.replace(QLatin1Char('+'), QLatin1Char(' '));
        QString title = QUrl::fromPercentEncoding(lastSeg.toUtf8());
        const int dot = title.lastIndexOf(QLatin1Char('.'));
        if (dot > 0)
            title = title.left(dot);
        api.replace(QLatin1String("{title}"), QString::fromUtf8(QUrl::toPercentEncoding(title)));
    }
    if (api.contains(QLatin1Char('{'))) {
        out.error = QStringLiteral("API URL 模板有未识别的占位符，请检查规则目录里站点模板规则文档中该域名的模板配置。");
        return out;
    }
    out.url = api;
    return out;
}

} // namespace DeskMate
