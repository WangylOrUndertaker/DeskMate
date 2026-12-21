#include "core/SiteTemplateDoc.h"

#include <QDir>
#include <QFile>
#include <QFileInfo>
#include <QJsonDocument>
#include <QJsonObject>
#include <QJsonParseError>
#include <QRegularExpression>
#include <QUrl>

namespace DeskMate {

namespace {

QString normHost(const QString &raw)
{
    QString s = raw.trimmed();
    if (s.isEmpty())
        return QString();
    if (!s.contains(QLatin1String("://")))
        s.prepend(QStringLiteral("http://"));
    const QUrl u(s, QUrl::StrictMode);
    if (!u.isValid())
        return QString();
    const QString host = u.host().trimmed().toLower();
    if (host.isEmpty())
        return QString();
    const int port = u.port();
    if (port > 0) {
        const bool def = (u.scheme().toLower() == QLatin1String("http") && port == 80)
            || (u.scheme().toLower() == QLatin1String("https") && port == 443);
        if (!def)
            return QStringLiteral("%1:%2").arg(host).arg(port);
    }
    return host;
}

QString stripDocComments(const QString &text)
{
    QString s = text;
    static const QRegularExpression htmlComment(QStringLiteral("<!--[\\s\\S]*?-->"));
    s.remove(htmlComment);
    QStringList out;
    const QStringList lines = s.split(QLatin1Char('\n'));
    for (const QString &line : lines) {
        const QString t = line.trimmed();
        if (t.startsWith(QLatin1String("//")) || t.startsWith(QLatin1Char('#')))
            continue;
        out << line;
    }
    return out.join(QLatin1Char('\n'));
}

QString extractJsonObject(const QString &text)
{
    static const QRegularExpression fence(
        QStringLiteral("```(?:json|JSON)?\\s*\\n([\\s\\S]*?)```"));
    const auto fm = fence.match(text);
    if (fm.hasMatch()) {
        const QString inner = fm.captured(1);
        const int a = inner.indexOf(QLatin1Char('{'));
        const int b = inner.lastIndexOf(QLatin1Char('}'));
        if (a >= 0 && b > a)
            return inner.mid(a, b - a + 1);
    }
    const int a = text.indexOf(QLatin1Char('{'));
    const int b = text.lastIndexOf(QLatin1Char('}'));
    if (a < 0 || b <= a)
        return QString();
    return text.mid(a, b - a + 1);
}

SiteTemplateEntry parseEntry(const QJsonValue &v)
{
    SiteTemplateEntry e;
    if (v.isObject()) {
        const QJsonObject o = v.toObject();
        e.apiTemplate = o.value(QStringLiteral("apiTemplate")).toString().trimmed();
        if (e.apiTemplate.isEmpty())
            e.apiTemplate = o.value(QStringLiteral("api")).toString().trimmed();
        e.searchTemplate = o.value(QStringLiteral("searchTemplate")).toString().trimmed();
        if (e.searchTemplate.isEmpty())
            e.searchTemplate = o.value(QStringLiteral("search")).toString().trimmed();
        e.scheme = o.value(QStringLiteral("scheme")).toString().trimmed().toLower();
        if (e.scheme != QLatin1String("http") && e.scheme != QLatin1String("https"))
            e.scheme.clear();
    } else if (v.isString()) {
        const QString s = v.toString().trimmed();
        if (!s.isEmpty())
            e.searchTemplate = s;
    }
    return e;
}

} // namespace

QString siteTemplateDocFileName()
{
    return QStringLiteral("站点模板规则.md");
}

SiteTemplateDocResult parseSiteTemplateDoc(const QString &text)
{
    SiteTemplateDocResult out;
    const QString stripped = stripDocComments(text);
    const QString json = extractJsonObject(stripped);
    if (json.trimmed().isEmpty()) {
        if (stripped.contains(QLatin1Char('{')))
            out.error = QStringLiteral("站点模板规则文档 JSON 解析失败：配置对象不完整。");
        return out;
    }

    QJsonParseError err;
    const QJsonDocument doc = QJsonDocument::fromJson(json.toUtf8(), &err);
    if (err.error != QJsonParseError::NoError || !doc.isObject()) {
        out.error = QStringLiteral("站点模板规则文档 JSON 解析失败：%1").arg(err.errorString());
        return out;
    }
    const QJsonObject root = doc.object();
    const QJsonObject sitesObj = (root.contains(QStringLiteral("sites"))
                                  && root.value(QStringLiteral("sites")).isObject())
        ? root.value(QStringLiteral("sites")).toObject() : root;
    for (auto it = sitesObj.constBegin(); it != sitesObj.constEnd(); ++it) {
        const QString h = normHost(it.key());
        if (h.isEmpty())
            continue;
        const SiteTemplateEntry e = parseEntry(it.value());
        if (e.apiTemplate.isEmpty() && e.searchTemplate.isEmpty() && e.scheme.isEmpty())
            continue;
        out.sites.insert(h, e);
    }
    return out;
}

QString findSiteTemplateDocPath(const QString &ruleDir)
{
    if (ruleDir.trimmed().isEmpty())
        return QString();
    const QDir dir(ruleDir);
    if (!dir.exists())
        return QString();
    const QString p = dir.absoluteFilePath(siteTemplateDocFileName());
    return QFileInfo::exists(p) ? p : QString();
}

SiteTemplateDocResult loadSiteTemplateDoc(const QString &ruleDir)
{
    SiteTemplateDocResult out;
    const QString path = findSiteTemplateDocPath(ruleDir);
    if (path.isEmpty())
        return out;
    QFile f(path);
    if (!f.open(QIODevice::ReadOnly))
        return out;
    return parseSiteTemplateDoc(QString::fromUtf8(f.readAll()));
}

} // namespace DeskMate
