#include "features/webread/WebReadExtension.h"

#include "core/CapabilityBus.h"
#include "core/SettingsStore.h"
#include "integration/IHttpClient.h"
#include "integration/ICredentialStore.h"
#include "integration/WebPolicy.h"
#include "integration/HtmlToText.h"
#include "interfaces/TextCatalog.h"

#include <QJsonArray>
#include <QJsonObject>
#include <QUrl>
#include <QDateTime>
#include <QRegularExpression>
#include <QUrlQuery>
#include <QJsonDocument>

namespace DeskMate {

namespace {
constexpr int kFetchTimeoutMs = 15000;
constexpr int kMaxBodyBytes = 2 * 1024 * 1024;   // 2MB 响应体上限，防撑爆内存

// 从一句话里提取首个 URL（用户常把链接混在中文里："帮我看看 http://… 这页"）。
QString extractUrl(const QString &text)
{
    static const QRegularExpression re(QStringLiteral("https?://[^\\s\"'<>）】，。；]+"));
    const auto m = re.match(text);
    return m.hasMatch() ? m.captured(0) : QString();
}

// 登录墙识别：Confluence 等内网站常见。如实报，绝不编造内容。
// 注意：Confluence 未登录时是 **302 → login.action（200）**，不是 401/403，
// 且登录页正文剥完脚本后很短——必须先判登录墙再判"空壳需渲染"，
// 否则会把"要登录"误报成"要浏览器渲染"（用户实测踩到）。
bool looksLikeLoginWall(const QString &body, int httpStatus, const QString &finalUrl)
{
    if (httpStatus == 401 || httpStatus == 403)
        return true;
    const QString u = finalUrl.toLower();
    if (u.contains(QLatin1String("login")) || u.contains(QLatin1String("signin"))
        || u.contains(QLatin1String("sso")) || u.contains(QLatin1String("auth")))
        return true;
    const QString head = body.left(6000).toLower();
    return head.contains(QLatin1String("<title>登录"))
        || head.contains(QLatin1String("log in")) || head.contains(QLatin1String("login.action"))
        || head.contains(QString::fromUtf8("\u767b\u5f55"))   // 登录
        || head.contains(QLatin1String("sign in"))
        || head.contains(QLatin1String("sso"));
}

// 按域名取站点令牌并加鉴权头（D-101 追加：GitLab/GitHub/Confluence）。
// 令牌本体只从凭据管理器读（R7）；scheme 元数据在 SettingsStore。
// 返回 true 表示加了鉴权头（调用方据此在登录墙时给出更准的提示）。
bool applySiteAuth(const QString &host, SettingsStore *settings,
                   ICredentialStore *creds, QMap<QString, QString> &headers)
{
    if (!settings || !creds)
        return false;
    const QString scheme = settings->webTokenScheme(host);
    if (scheme.isEmpty())
        return false;
    const auto secret = creds->get(QStringLiteral("web.token.%1").arg(host.toLower()));
    if (!secret.has_value() || secret->isEmpty())
        return false;
    const QString v = *secret;
    if (scheme == QLatin1String("bearer")) {
        headers.insert(QStringLiteral("Authorization"), QStringLiteral("Bearer %1").arg(v));
    } else if (scheme == QLatin1String("private-token")) {
        headers.insert(QStringLiteral("PRIVATE-TOKEN"), v);          // GitLab
    } else if (scheme == QLatin1String("token")) {
        headers.insert(QStringLiteral("Authorization"), QStringLiteral("token %1").arg(v)); // GitHub PAT
    } else if (scheme == QLatin1String("basic")) {
        // Confluence PAT 常用 Basic（user:token 或 :token），用户填完整 base64 或原文
        const QString b64 = v.contains(QLatin1Char(':'))
            ? QString::fromLatin1(v.toUtf8().toBase64()) : v;
        headers.insert(QStringLiteral("Authorization"), QStringLiteral("Basic %1").arg(b64));
    } else if (scheme == QLatin1String("cookie")) {
        headers.insert(QStringLiteral("Cookie"), v);
    } else if (scheme.startsWith(QLatin1String("header:"))) {
        headers.insert(scheme.mid(7), v);                            // 自定义头
    } else {
        return false;
    }
    return true;
}

// Confluence 专用取数（D-101）：PAT 只对 REST API 生效，HTML 页面仍跳登录墙
// （实测：/display/… 带 Bearer 仍 302→login.action，而 /rest/api/content 正常）。
// 故配了令牌的 Confluence 域走 REST：
//   /display/SPACE/Page+Title → /rest/api/content?spaceKey=SPACE&title=Page Title
//   /pages/viewpage.action?pageId=N → /rest/api/content/N
//   其它路径 → /rest/api/content/search?cql=siteSearch~"关键词"（取前几条）
// 返回正文 HTML（storage 格式）+ 标题；失败返回空并给原因。
struct ConfluenceResult {
    QString title;
    QString html;
    QString error;
};
ConfluenceResult fetchConfluence(const QUrl &pageUrl, const QString &token,
                                 IHttpClient *http)
{
    ConfluenceResult out;
    const QString base = pageUrl.scheme() + QLatin1String("://") + pageUrl.host()
        + (pageUrl.port() > 0 ? QStringLiteral(":%1").arg(pageUrl.port()) : QString());
    QMap<QString, QString> headers;
    headers.insert(QStringLiteral("Authorization"), QStringLiteral("Bearer %1").arg(token));
    headers.insert(QStringLiteral("Accept"), QStringLiteral("application/json"));
    headers.insert(QStringLiteral("User-Agent"), QStringLiteral("DeskMate/0.4"));

    // 构造 REST 查询 URL
    QString api;
    const QString path = pageUrl.path();
    const QUrlQuery q(pageUrl.query());
    if (path.startsWith(QLatin1String("/display/"))) {
        const QStringList seg = path.mid(9).split(QLatin1Char('/'), Qt::SkipEmptyParts);
        if (seg.size() >= 2) {
            const QString space = seg.at(0);
            const QString title = QUrl::fromPercentEncoding(
                seg.mid(1).join(QLatin1Char('/')).replace(QLatin1Char('+'), QLatin1Char(' ')).toUtf8());
            api = base + QStringLiteral("/rest/api/content?spaceKey=%1&title=%2&expand=body.storage")
                      .arg(QString::fromUtf8(QUrl::toPercentEncoding(space)),
                           QString::fromUtf8(QUrl::toPercentEncoding(title)));
        }
    } else if (q.hasQueryItem(QStringLiteral("pageId"))) {
        api = base + QStringLiteral("/rest/api/content/%1?expand=body.storage")
                  .arg(q.queryItemValue(QStringLiteral("pageId")));
    }
    if (api.isEmpty()) {
        // 兜底：站内搜索（把路径末段当关键词）
        const QString kw = path.split(QLatin1Char('/'), Qt::SkipEmptyParts).value(0);
        if (kw.isEmpty()) {
            out.error = QStringLiteral("无法从该链接定位 Confluence 页面，请给具体页面链接（/display/空间/页面名 或含 pageId 的链接）。");
            return out;
        }
        api = base + QStringLiteral("/rest/api/content/search?cql=siteSearch~\"%1\"&limit=3&expand=body.storage")
                  .arg(QString::fromUtf8(QUrl::toPercentEncoding(kw)));
    }

    const auto resp = http->get(api, headers, kFetchTimeoutMs);
    if (!resp.has_value()) {
        out.error = QStringLiteral("Confluence API 请求失败：%1").arg(http->lastError());
        return out;
    }
    const QJsonObject o = QJsonDocument::fromJson(*resp).object();
    // 单页对象 or 搜索结果数组
    QJsonObject page;
    if (o.contains(QStringLiteral("body"))) {
        page = o;
    } else {
        const QJsonArray results = o.value(QStringLiteral("results")).toArray();
        if (results.isEmpty()) {
            out.error = QStringLiteral("Confluence 里没找到对应页面（令牌有效但无匹配内容）。请确认链接或换个关键词。");
            return out;
        }
        page = results.at(0).toObject();
    }
    out.title = page.value(QStringLiteral("title")).toString();
    out.html = page.value(QStringLiteral("body")).toObject()
                   .value(QStringLiteral("storage")).toObject()
                   .value(QStringLiteral("value")).toString();
    if (out.html.isEmpty())
        out.error = QStringLiteral("页面存在但正文为空（可能是权限不足或空页面）。");
    return out;
}
} // namespace

WebReadExtension::WebReadExtension(CapabilityBus *bus, SettingsStore *settings,
                                   IHttpClient *http, ICredentialStore *creds,
                                   QObject *parent)
    : QObject(parent)
    , m_bus(bus)
    , m_settings(settings)
    , m_http(http)
    , m_creds(creds)
{
}

WebReadExtension::~WebReadExtension() = default;

FeatureManifest WebReadExtension::manifest() const
{
    FeatureManifest m;
    m.id = QStringLiteral("web-read");
    m.name = Text::Web::kManifestName;
    m.version = QStringLiteral("0.1.0");
    m.apiVersion = 1;
    return m;
}

void WebReadExtension::initialize()
{
    if (m_initialized)
        return;
    m_initialized = true;
    registerTools();
}

void WebReadExtension::setEnabled(bool enabled)
{
    if (m_enabled == enabled)
        return;
    m_enabled = enabled;
    if (enabled)
        registerTools();
    else
        unregisterTools();
}

void WebReadExtension::shutdown()
{
    unregisterTools();
    m_bus = nullptr;
    m_settings = nullptr;
    m_http = nullptr;
    m_creds = nullptr;
}

void WebReadExtension::unregisterTools()
{
    if (!m_bus)
        return;
    m_bus->unregisterTool(QStringLiteral("fetch_url"));
}

void WebReadExtension::saveWebToken(const QString &host, const QString &scheme,
                                    const QString &secret)
{
    const QString h = host.trimmed().toLower();
    const QString sc = scheme.trimmed().toLower();
    const QString v = secret.trimmed();
    if (h.isEmpty() || sc.isEmpty() || v.isEmpty() || !m_settings || !m_creds)
        return;
    // 先写凭据再写元数据：元数据在而凭据不在时，抓取侧会按"未配令牌"处理，
    // 不会出现"列表显示已配、实际拿不到"的假象。
    m_creds->set(QStringLiteral("web.token.%1").arg(h), v);
    m_settings->setWebTokenHost(h, sc);
}

void WebReadExtension::removeWebToken(const QString &host)
{
    const QString h = host.trimmed().toLower();
    if (h.isEmpty() || !m_settings || !m_creds)
        return;
    m_creds->remove(QStringLiteral("web.token.%1").arg(h));
    m_settings->removeWebTokenHost(h);
}

void WebReadExtension::registerTools()
{
    if (!m_bus)
        return;

    CapabilityBus::ToolSpec fetch;
    fetch.name = QStringLiteral("fetch_url");
    fetch.category = QStringLiteral("web");
    fetch.title = Text::Web::kToolTitle;
    fetch.description = Text::Web::kToolDesc;
    fetch.aliases = QStringList{QStringLiteral("读网页"), QStringLiteral("抓网页"),
                                QStringLiteral("打开链接")};
    fetch.synonyms = QStringList{QStringLiteral("网页"), QStringLiteral("链接"),
                                 QStringLiteral("这个页面"), QStringLiteral("网址"),
                                 QStringLiteral("看看这个"), QStringLiteral("查一下这个")};
    fetch.examples = QStringList{QStringLiteral("/读网页 https://example.com"),
                                 QStringLiteral("帮我看看 https://example.com 讲了什么")};
    QJsonObject uparam;
    uparam.insert(QStringLiteral("name"), QStringLiteral("url"));
    uparam.insert(QStringLiteral("kind"), QStringLiteral("nl"));
    fetch.params = QJsonArray{uparam};
    QJsonObject params;
    params.insert(QStringLiteral("type"), QStringLiteral("object"));
    QJsonObject props;
    QJsonObject urlProp;
    urlProp.insert(QStringLiteral("type"), QStringLiteral("string"));
    urlProp.insert(QStringLiteral("description"),
                   QStringLiteral("要读取的网页完整 URL（http/https）"));
    props.insert(QStringLiteral("url"), urlProp);
    params.insert(QStringLiteral("properties"), props);
    params.insert(QStringLiteral("required"), QJsonArray{QStringLiteral("url")});
    fetch.paramsJson = params;
    fetch.localCallable = true;
    fetch.slashUsage = QStringLiteral("/读网页");
    fetch.directResult = false;   // 取数类（B8）：正文交 AI 加工，不原样吐给用户

    SettingsStore *settings = m_settings;
    IHttpClient *http = m_http;
    ICredentialStore *creds = m_creds;
    fetch.handler = [settings, http, creds](const QJsonObject &args) -> QJsonObject {
        QJsonObject out;
        auto fail = [&out](const QString &msg) {
            out.insert(QStringLiteral("ok"), false);
            out.insert(QStringLiteral("error"), msg);
            return out;
        };
        if (!settings || !http)
            return fail(Text::Web::kNotReady);

        QString url = args.value(QStringLiteral("url")).toString().trimmed();
        if (url.isEmpty())
            url = extractUrl(args.value(QStringLiteral("text")).toString());
        if (url.isEmpty())
            return fail(Text::Web::kNeedUrl);

        // ---- 安全闸门：全部经 WebPolicy（B10 门禁强制本模块必须调它）----
        WebPolicyInput in;
        in.enabled = settings->webEnabled();
        in.allowlist = settings->webAllowlist();
        in.openNet = settings->webOpenNet();
        in.dailyLimit = settings->webDailyLimit();
        in.usedToday = settings->webUsedToday();
        const WebDecision d = evaluateWebUrl(url, in);
        if (!d.allowed)
            return fail(d.reason);

        QMap<QString, QString> headers;
        headers.insert(QStringLiteral("User-Agent"),
                       QStringLiteral("DeskMate/0.4 (desktop assistant; +local)"));
        headers.insert(QStringLiteral("Accept"),
                       QStringLiteral("text/html,application/xhtml+xml,text/plain;q=0.9,*/*;q=0.5"));
        // D-101：站点令牌（GitLab PRIVATE-TOKEN / GitHub token / Confluence Basic/Cookie）
        const QUrl pageUrl(d.normalizedUrl);
        const QString host = pageUrl.host();
        const bool hasAuth = applySiteAuth(host, settings, creds, headers);

        // Confluence 特判：PAT 只对 REST API 生效，HTML 页面仍跳登录墙（实测）。
        // 配了令牌的 confluence 域直接走 REST 取正文，不抓 HTML。
        if (hasAuth && host.contains(QLatin1String("confluence"), Qt::CaseInsensitive)) {
            const auto secret = creds->get(QStringLiteral("web.token.%1").arg(host.toLower()));
            const ConfluenceResult cf = fetchConfluence(pageUrl, secret.value_or(QString()), http);
            if (!cf.error.isEmpty())
                return fail(cf.error);
            const HtmlTextResult t = htmlToText(cf.html);
            if (d.countsAgainstLimit)
                settings->countWebUse();
            QString result = Text::Web::kEvidenceHead
                .arg(d.normalizedUrl,
                     QDateTime::currentDateTime().toString(QStringLiteral("yyyy-MM-dd hh:mm")),
                     cf.title.isEmpty() ? QStringLiteral("(无标题)") : cf.title);
            if (t.truncated)
                result += Text::Web::kTruncatedNote;
            result += QLatin1Char('\n') + t.text;
            out.insert(QStringLiteral("ok"), true);
            out.insert(QStringLiteral("result"), result);
            return out;
        }

        const auto resp = http->get(d.normalizedUrl, headers, kFetchTimeoutMs);
        if (!resp.has_value()) {
            // 断网/超时：如实报 + 降级指引（用户拍板⑥：降级到本地知识回答）
            return fail(Text::Web::kFetchFail.arg(http->lastError()));
        }
        QByteArray body = *resp;
        const QString err = http->lastError();
        // HttpClient 在 4xx 带响应体时仍返回 body + lastError="HTTP nnn"
        int status = 200;
        if (err.startsWith(QLatin1String("HTTP ")))
            status = err.mid(5).trimmed().toInt();
        if (status >= 300 && status < 400) {
            // Qt5.15 默认不跟随重定向；这里如实报，不偷偷跟到白名单外
            return fail(Text::Web::kRedirect.arg(status));
        }
        if (looksLikeLoginWall(QString::fromUtf8(body), status, d.normalizedUrl)) {
            // 已配令牌仍撞登录墙 → 令牌可能失效/权限不足，提示更具体
            return fail(hasAuth ? Text::Web::kLoginWallWithToken : Text::Web::kLoginWall);
        }
        if (status >= 400)
            return fail(Text::Web::kHttpStatus.arg(status));
        if (body.size() > kMaxBodyBytes)
            body = body.left(kMaxBodyBytes);

        const HtmlTextResult t = htmlToText(QString::fromUtf8(body));
        // 登录页标题判定（正文剥完脚本可能很短，先于"空壳"判）
        if (t.title.contains(QString::fromUtf8("\u767b\u5f55"))   // 登录
            || t.title.toLower().contains(QLatin1String("login"))
            || t.title.toLower().contains(QLatin1String("sign in"))) {
            return fail(hasAuth ? Text::Web::kLoginWallWithToken : Text::Web::kLoginWall);
        }
        if (t.text.size() < 40) {
            // SPA/JS 渲染空壳：如实报，不编造
            return fail(Text::Web::kEmptyPage);
        }

        if (d.countsAgainstLimit)
            settings->countWebUse();

        // 证据头：来源 + 抓取时间 + 截断标记 + 注入防护标注（模型须据此约束回答）
        QString result = Text::Web::kEvidenceHead
            .arg(d.normalizedUrl,
                 QDateTime::currentDateTime().toString(QStringLiteral("yyyy-MM-dd hh:mm")),
                 t.title.isEmpty() ? QStringLiteral("(无标题)") : t.title);
        if (t.truncated)
            result += Text::Web::kTruncatedNote;
        result += QLatin1Char('\n') + t.text;
        out.insert(QStringLiteral("ok"), true);
        out.insert(QStringLiteral("result"), result);
        return out;
    };
    m_bus->registerTool(fetch);
}

} // namespace DeskMate
