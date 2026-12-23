#include "features/webread/WebReadExtension.h"

#include "core/CapabilityBus.h"
#include "core/SettingsStore.h"
#include "integration/IHttpClient.h"
#include "integration/ICredentialStore.h"
#include "integration/WebPolicy.h"
#include "integration/HtmlToText.h"
#include "integration/SiteSearchFormat.h"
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

// 登录墙识别：内网站常见。如实报，绝不编造内容。
// 注意：某些站点未登录时是 **302 → 登录页（200）**，不是 401/403，
// 且登录页正文剥完脚本后很短——必须先判登录墙再判"空壳需渲染"，
// 否则会把"要登录"误报成"要浏览器渲染"（用户实测踩到）。
bool looksLikeLoginWall(const QString &body, int httpStatus, const QString &finalUrl)
{
    if (httpStatus == 401 || httpStatus == 403)
        return true;
    // 跳转到了登录/认证页（路径段精确匹配，避免 "author" 含 "auth" 这类误判）
    const QString u = finalUrl.toLower();
    if (u.contains(QLatin1String("/login")) || u.contains(QLatin1String("/signin"))
        || u.contains(QLatin1String("/sign-in")) || u.contains(QLatin1String("/sso/"))
        || u.contains(QLatin1String("login.action")) || u.contains(QLatin1String("/auth/")))
        return true;
    // D-105 修：原实现用裸子串（"log in"/"sso"/"sign in"）会命中正常页面——
    // "blog in"、"processor"、"assign in" 等，GitHub 这类重 JS 页面头部必然含这些子串，
    // 导致带令牌拿到 200 正常内容却被误判登录墙。改为精确短语 + 词边界正则。
    const QString head = body.left(6000).toLower();
    if (head.contains(QStringLiteral("<title>\u767b\u5f55"))
        || head.contains(QLatin1String("login.action")))
        return true;
    static const QRegularExpression loginRe(
        QStringLiteral("\\b(log\\s?in|sign\\s?in|sso)\\b"));
    return loginRe.match(head).hasMatch();
}

// 按域名取站点令牌并加鉴权头（D-101；站点无关，方式由用户配置）。
// 令牌本体只从凭据管理器读（R7）；scheme 元数据在 SettingsStore。
// 返回 true 表示加了鉴权头（调用方据此在登录墙时给出更准的提示）。
// 按鉴权方式加头（纯函数，供网页抓取与站点 API 模式共用）
void applyAuthHeader(const QString &scheme, const QString &v,
                     QMap<QString, QString> &headers)
{
    if (scheme == QLatin1String("bearer")) {
        headers.insert(QStringLiteral("Authorization"), QStringLiteral("Bearer %1").arg(v));
    } else if (scheme == QLatin1String("private-token")) {
        headers.insert(QStringLiteral("PRIVATE-TOKEN"), v);          // 私有令牌头方式
    } else if (scheme == QLatin1String("token")) {
        headers.insert(QStringLiteral("Authorization"), QStringLiteral("token %1").arg(v)); // token 前缀方式
    } else if (scheme == QLatin1String("basic")) {
        // Basic：用户填 user:token 原文（自动 base64）或已编码的 base64
        const QString b64 = v.contains(QLatin1Char(':'))
            ? QString::fromLatin1(v.toUtf8().toBase64()) : v;
        headers.insert(QStringLiteral("Authorization"), QStringLiteral("Basic %1").arg(b64));
    } else if (scheme == QLatin1String("cookie")) {
        headers.insert(QStringLiteral("Cookie"), v);
    } else if (scheme.startsWith(QLatin1String("header:"))) {
        headers.insert(scheme.mid(7), v);                            // 自定义头
    }
}

// 取该域只读令牌（含旧键迁移）；空=未配或凭据缺失。抓取与检索共用（D-108）。
// T-997 / D-114：host 一律经 normalizeWebHost 归一（设置键/凭据键/检索 host 同口径）。
QString readSiteToken(const QString &host, SettingsStore *settings, ICredentialStore *creds)
{
    if (!settings || !creds)
        return QString();
    const QString h = normalizeWebHost(host);
    if (h.isEmpty())
        return QString();
    auto secret = creds->get(QStringLiteral("web.token.%1.read").arg(h));
    // 旧键回退（D-102 前配的令牌无 .read 后缀）：读到即迁移到新键
    if (!secret.has_value() || secret->isEmpty()) {
        secret = creds->get(QStringLiteral("web.token.%1").arg(h));
        if (secret.has_value() && !secret->isEmpty()) {
            creds->set(QStringLiteral("web.token.%1.read").arg(h), *secret);
            creds->remove(QStringLiteral("web.token.%1").arg(h));
        }
    }
    return secret.value_or(QString());
}

bool applySiteAuth(const QString &host, SettingsStore *settings,
                   ICredentialStore *creds, QMap<QString, QString> &headers)
{
    if (!settings || !creds)
        return false;
    const QString scheme = settings->webTokenScheme(host);
    if (scheme.isEmpty())
        return false;
    const QString secret = readSiteToken(host, settings, creds);
    if (secret.isEmpty())
        return false;
    applyAuthHeader(scheme, secret, headers);
    return true;
}

// 通用站点 API 取数（D-102；T-998 模板来源改为规则目录的规则文档）：某些站点的令牌只对
// REST API 生效，HTML 页面仍跳登录墙。代码**不内置任何具体站点的适配**——用户在规则
// 目录的站点模板规则文档里为该域名配置「读取 API 模板」，模板里用
// {path}/{query}/{host}/{scheme}/{param:name} 占位符描述映射。
// T-997：模板展开抽到 integration/SiteSearchFormat（纯函数，可单测）；
// 响应解析兼容两类通用 JSON 形态：
//   · 单对象 {title, body.storage.value}（知识库页面类 REST）
//   · {results:[…]} 列表（取首项；元素带 content 包装时取 content.title/body）
//   · 其它对象 → 整段 JSON 当文本交模型（站点无关）
// 模板缺省时不走 API 模式，按普通网页抓取。
// 返回正文（HTML 或纯文本）+ 标题；失败返回空并给原因。
struct SiteApiResult {
    QString title;
    QString html;
    QString error;
};
SiteApiResult fetchSiteApi(const QUrl &pageUrl, const QString &token,
                           const QString &scheme, const QString &apiTemplate,
                           IHttpClient *http)
{
    SiteApiResult out;
    QMap<QString, QString> headers;
    applyAuthHeader(scheme, token, headers);
    headers.insert(QStringLiteral("Accept"), QStringLiteral("application/json, text/html, */*"));
    headers.insert(QStringLiteral("User-Agent"), QStringLiteral("DeskMate/0.4"));

    const SiteApiUrlResult u = expandSiteApiTemplate(apiTemplate, pageUrl);
    if (!u.error.isEmpty()) {
        out.error = u.error;
        return out;
    }
    const QString api = u.url;

    const auto resp = http->get(api, headers, kFetchTimeoutMs);
    if (!resp.has_value()) {
        out.error = QStringLiteral("站点 API 请求失败：%1").arg(http->lastError());
        return out;
    }
    const QByteArray body = *resp;
    const QJsonObject o = QJsonDocument::fromJson(body).object();
    if (!o.isEmpty()) {
        QJsonObject page;
        if (o.contains(QStringLiteral("body"))) {
            page = o;
        } else if (o.contains(QStringLiteral("results"))) {
            const QJsonArray results = o.value(QStringLiteral("results")).toArray();
            if (results.isEmpty()) {
                out.error = QStringLiteral("站点 API 返回空结果（令牌有效但无匹配内容）。请确认链接或模板。");
                return out;
            }
            const QJsonObject first = results.at(0).toObject();
            // 候选列表元素可能把页面字段包在 content 里（通用 REST 形态，站点无关）
            page = first.value(QStringLiteral("content")).isObject()
                ? first.value(QStringLiteral("content")).toObject() : first;
        } else {
            page = o;   // 通用 JSON 对象：整段交模型
        }
        out.title = page.value(QStringLiteral("title")).toString();
        if (out.title.isEmpty())
            out.title = page.value(QStringLiteral("full_name")).toString();   // 代码托管平台仓库名
        out.html = page.value(QStringLiteral("body")).toObject()
                       .value(QStringLiteral("storage")).toObject()
                       .value(QStringLiteral("value")).toString();
        if (out.html.isEmpty())
            out.html = QString::fromUtf8(body);   // 无 body 字段：整段 JSON 当文本交模型
    } else {
        out.html = QString::fromUtf8(body);       // 非 JSON：按 HTML/文本处理
    }
    if (out.html.isEmpty())
        out.error = QStringLiteral("站点返回空内容（可能是权限不足或空页面）。");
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
    migrateLegacyCredentialKeys();   // T-997 / D-114：旧带协议站点键的凭据搬到规范键
    // T-998 / D-115：每次启动读取规则目录里的站点模板规则文档（模板只在规则文档里配）。
    if (m_settings)
        m_settings->siteTemplateDocState();
    registerTools();
}

// T-997 / D-114：设置迁移（v2→v3）把旧站点键规范化的同时，把「原样键 → 规范键」
// 记进了 webLegacyCredentialHosts；凭据管理器无法枚举，只能按这份备忘逐个搬：
// 旧凭据键 web.token.<原样>.read/write → 搬到 web.token.<规范>.read/write（已有新键不覆盖）
// 然后删旧键；全部处理完清空备忘。幂等：重复调用备忘为空即直接返回。
void WebReadExtension::migrateLegacyCredentialKeys()
{
    if (!m_settings || !m_creds)
        return;
    const QVariantMap legacy = m_settings->webLegacyCredentialHosts();
    if (legacy.isEmpty())
        return;
    for (auto it = legacy.constBegin(); it != legacy.constEnd(); ++it) {
        // 键形态："<map>\n<原样键>"（迁移函数记的复合键），值=规范 host
        QString raw = it.key();
        const int nl = raw.indexOf(QLatin1Char('\n'));
        if (nl >= 0)
            raw = raw.mid(nl + 1);
        const QString norm = it.value().toString();
        if (raw.isEmpty() || norm.isEmpty() || raw == norm)
            continue;
        for (const QString &acc : {QStringLiteral("read"), QStringLiteral("write")}) {
            const QString oldKey = QStringLiteral("web.token.%1.%2").arg(raw.toLower(), acc);
            const QString newKey = QStringLiteral("web.token.%1.%2").arg(norm, acc);
            const auto oldVal = m_creds->get(oldKey);
            if (!oldVal.has_value() || oldVal->isEmpty())
                continue;
            const auto cur = m_creds->get(newKey);
            if (!cur.has_value() || cur->isEmpty())
                m_creds->set(newKey, *oldVal);
            m_creds->remove(oldKey);
        }
        // 旧 D-102 前无后缀键 web.token.<原样>
        const QString oldBare = QStringLiteral("web.token.%1").arg(raw.toLower());
        const auto bareVal = m_creds->get(oldBare);
        if (bareVal.has_value() && !bareVal->isEmpty()) {
            const QString newKey = QStringLiteral("web.token.%1.read").arg(norm);
            const auto cur = m_creds->get(newKey);
            if (!cur.has_value() || cur->isEmpty())
                m_creds->set(newKey, *bareVal);
            m_creds->remove(oldBare);
        }
    }
    m_settings->clearWebLegacyCredentialHosts();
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
    m_bus->unregisterTool(QStringLiteral("search_site"));   // D-108
    m_bus->unregisterTool(QStringLiteral("web_search"));    // D-109
}

void WebReadExtension::saveWebToken(const QString &host, const QString &scheme,
                                    const QString &secret, const QString &access)
{
    // T-997 / D-114：host 经 normalizeWebHost 归一——用户填「http://host/」或
    // 「https://host/path」也能存到与抓取侧一致的小写域名键；显式协议记入站点协议元数据。
    const QString h = normalizeWebHost(host);
    const QString sc = scheme.trimmed().toLower();
    const QString v = secret.trimmed();
    const QString ac = (access.trimmed().toLower() == QLatin1String("write"))
                           ? QStringLiteral("write") : QStringLiteral("read");
    if (h.isEmpty() || sc.isEmpty() || v.isEmpty() || !m_settings || !m_creds)
        return;
    // 先写凭据再写元数据：元数据在而凭据不在时，抓取侧会按"未配令牌"处理，
    // 不会出现"列表显示已配、实际拿不到"的假象。
    m_creds->set(QStringLiteral("web.token.%1.%2").arg(h, ac), v);
    // 元数据写入传原始 host：setter 内部会规范化键，并从原始串提取显式协议（http/https）
    m_settings->setWebTokenHost(host, sc);
    m_settings->setWebTokenAccess(h, ac);
}

void WebReadExtension::removeWebToken(const QString &host)
{
    const QString h = normalizeWebHost(host);
    if (h.isEmpty() || !m_settings || !m_creds)
        return;
    m_creds->remove(QStringLiteral("web.token.%1.read").arg(h));
    m_creds->remove(QStringLiteral("web.token.%1.write").arg(h));
    m_settings->removeWebTokenHost(h);
}

// ---- 全网搜索 Key 管理（D-109 / T-992）----
void WebReadExtension::saveSearchKey(const QString &key)
{
    if (!m_creds)
        return;
    const QString k = key.trimmed();
    if (k.isEmpty())
        m_creds->remove(QStringLiteral("web.searchKey"));
    else
        m_creds->set(QStringLiteral("web.searchKey"), k);
}

bool WebReadExtension::searchKeySet() const
{
    if (!m_creds)
        return false;
    const auto k = m_creds->get(QStringLiteral("web.searchKey"));
    return k.has_value() && !k->isEmpty();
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
                                 QStringLiteral("看看这个链接"), QStringLiteral("读一下这个网页")};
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
        // D-109：全网开关开→任意公网放行；开关关→仅已配令牌host放行；协议+私有IP防护恒在。
        const QUrl preUrl(url);
        WebPolicyInput in;
        in.openNet = settings->webOpenNet();
        in.hostConfigured = !settings->webTokenScheme(preUrl.host()).isEmpty();
        const WebDecision d = evaluateWebUrl(url, in);
        if (!d.allowed)
            return fail(d.reason);

        QMap<QString, QString> headers;
        headers.insert(QStringLiteral("User-Agent"),
                       QStringLiteral("DeskMate/0.4 (desktop assistant; +local)"));
        headers.insert(QStringLiteral("Accept"),
                       QStringLiteral("text/html,application/xhtml+xml,text/plain;q=0.9,*/*;q=0.5"));
        // D-101：站点令牌（PRIVATE-TOKEN / token / Bearer / Basic / Cookie，方式由用户配置）
        const QUrl pageUrl(d.normalizedUrl);
        const QString host = normalizeWebHost(pageUrl.host());
        const bool hasAuth = applySiteAuth(host, settings, creds, headers);
        // T-997 / D-114：已配令牌但撞登录墙且规则文档里没配读取 API 模板时，提示里补一句可配模板的指引
        const QString apiHint = (hasAuth && settings->webApiTemplate(host).isEmpty())
            ? Text::Web::kLoginWallApiHint : QString();

        // 站点 API 模式（D-102；T-998 模板来自规则目录的规则文档）：该域名在规则文档里配了
        // 读取 API 模板时走模板取数，不抓 HTML（某些站点令牌只对 API 生效）。代码不内置任何具体站点适配。
        const QString apiTemplate = settings->webApiTemplate(host);
        if (hasAuth && !apiTemplate.isEmpty()) {
            const QString token = readSiteToken(host, settings, creds);
            const SiteApiResult sr = fetchSiteApi(pageUrl, token,
                                                  settings->webTokenScheme(host), apiTemplate, http);
            if (!sr.error.isEmpty())
                return fail(sr.error);
            const HtmlTextResult t = htmlToText(sr.html);
            QString result = Text::Web::kEvidenceHead
                .arg(d.normalizedUrl,
                     QDateTime::currentDateTime().toString(QStringLiteral("yyyy-MM-dd hh:mm")),
                     sr.title.isEmpty() ? QStringLiteral("(无标题)") : sr.title);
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
            // Qt5.15 默认不跟随重定向；这里如实报，不偷偷跟到别的地址
            if (hasAuth && status == 302 && !apiHint.isEmpty())
                return fail(Text::Web::kRedirect.arg(status) + apiHint);
            return fail(Text::Web::kRedirect.arg(status));
        }
        if (looksLikeLoginWall(QString::fromUtf8(body), status, d.normalizedUrl)) {
            // 已配令牌仍撞登录墙 → 令牌可能失效/权限不足，提示更具体
            return fail((hasAuth ? Text::Web::kLoginWallWithToken : Text::Web::kLoginWall) + apiHint);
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
            return fail((hasAuth ? Text::Web::kLoginWallWithToken : Text::Web::kLoginWall) + apiHint);
        }
        if (t.text.size() < 40) {
            // SPA/JS 渲染空壳：如实报，不编造（T-997：已配令牌未配 API 模板时补配模板引导）
            return fail(Text::Web::kEmptyPage + apiHint);
        }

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

    // ---- D-108 / T-991；D-109 默认化：站点内检索（search_site，取数类 B8）----
    // 通用方案：任意 REST 站点配「只读令牌」即可按关键词搜→fetch_url 读。
    // D-109 用户「默认除了写入，其他权限都支持」：**无需手配检索模板**——
    // 内置通用默认模板 {scheme}://{host}/search?q={query} 兜底；规则文档里的检索模板可覆盖。
    // 代码零站点知识（B11）：默认模板是通用形态，特殊站点由规则目录的规则文档描述（T-998）。
    CapabilityBus::ToolSpec search;
    search.name = QStringLiteral("search_site");
    search.category = QStringLiteral("web");
    search.title = Text::Web::kSearchToolTitle;
    search.description = Text::Web::kSearchToolDesc;
    search.aliases = QStringList{QStringLiteral("搜站点"), QStringLiteral("站内搜索"),
                                 QStringLiteral("搜网页")};
    search.synonyms = QStringList{QStringLiteral("站内搜"), QStringLiteral("搜站点"),
                                  QStringLiteral("站内搜索"), QStringLiteral("找文档"),
                                  QStringLiteral("在站点找"), QStringLiteral("搜文档"),
                                  QStringLiteral("查文档"), QStringLiteral("搜内网"),
                                  QStringLiteral("查下"), QStringLiteral("搜下")};
    search.examples = QStringList{QStringLiteral("/搜站点 wiki.example.com 客户配置"),
                                  QStringLiteral("在 wiki.example.com 上找客户配置文档")};
    QJsonObject spHost, spQuery;
    spHost.insert(QStringLiteral("name"), QStringLiteral("host"));
    spHost.insert(QStringLiteral("kind"), QStringLiteral("host"));
    spQuery.insert(QStringLiteral("name"), QStringLiteral("query"));
    spQuery.insert(QStringLiteral("kind"), QStringLiteral("nl"));
    search.params = QJsonArray{spHost, spQuery};
    QJsonObject sparams;
    sparams.insert(QStringLiteral("type"), QStringLiteral("object"));
    QJsonObject sprops;
    QJsonObject hostProp;
    hostProp.insert(QStringLiteral("type"), QStringLiteral("string"));
    hostProp.insert(QStringLiteral("description"),
                    QStringLiteral("已配只读令牌的站点域名，如 wiki.example.com；可省略——省略时自动搜全部已配令牌站点"));
    sprops.insert(QStringLiteral("host"), hostProp);
    QJsonObject queryProp;
    queryProp.insert(QStringLiteral("type"), QStringLiteral("string"));
    queryProp.insert(QStringLiteral("description"), QStringLiteral("搜索关键词/标题"));
    sprops.insert(QStringLiteral("query"), queryProp);
    sparams.insert(QStringLiteral("properties"), sprops);
    sparams.insert(QStringLiteral("required"),
                   QJsonArray{QStringLiteral("query")});
    search.paramsJson = sparams;
    search.localCallable = true;
    search.slashUsage = QStringLiteral("/搜站点");
    search.directResult = false;   // 取数类（B8）：候选列表交 AI 选链接再读正文

    search.handler = [settings, http, creds](const QJsonObject &args) -> QJsonObject {
        QJsonObject out;
        auto fail = [&out](const QString &msg) {
            out.insert(QStringLiteral("ok"), false);
            out.insert(QStringLiteral("error"), msg);
            return out;
        };
        if (!settings || !http || !creds)
            return fail(Text::Web::kNotReady);
        QString query = args.value(QStringLiteral("query")).toString().trimmed();
        // T-1017：NL 路径剥触发词后常剩逗号/语气词（「查询下，客户端设计文档」），
        // 清掉首尾标点与「一下/下」尾缀，query 才是干净关键词。
        static const QRegularExpression trimRe(QStringLiteral(
            "^[\\s，,。．.、？?！!：:；;～~]+|[\\s，,。．.、？?！!：:；;～~]+$"));
        query.remove(trimRe);
        query.remove(QRegularExpression(QStringLiteral("(?:一下|下)$")));
        query = query.trimmed();
        if (query.isEmpty())
            return fail(Text::Web::kSearchNeedQuery);
        // T-1017：host 可省略——自动搜已配令牌站点（单站直用；多站逐站合并）。
        // 用户预期「对话就能检索」，不该逼他背域名。显式 host 仍优先（归一后校验令牌）。
        const QString hostArg = normalizeWebHost(args.value(QStringLiteral("host")).toString());
        QStringList hosts;
        if (!hostArg.isEmpty()) {
            hosts << hostArg;
        } else {
            const QVariantMap configured = settings->webTokenHosts();
            for (auto it = configured.constBegin(); it != configured.constEnd(); ++it) {
                const QString h = normalizeWebHost(it.key());
                if (!h.isEmpty() && !readSiteToken(h, settings, creds).isEmpty())
                    hosts << h;
            }
            hosts.sort();
        }
        if (hosts.isEmpty())
            return fail(Text::Web::kSearchNeedHost);

        auto searchOne = [&](const QString &host, QString *errOut) -> QString {
            const QString scheme = settings->webTokenScheme(host);
            const QString token = readSiteToken(host, settings, creds);
            if (scheme.isEmpty() || token.isEmpty()) {
                *errOut = Text::Web::kSearchNoToken.arg(host);
                return QString();
            }
            QString tpl = settings->webSearchTemplate(host);
            if (tpl.isEmpty())
                tpl = QStringLiteral("{scheme}://{host}/search?q={query}");
            const QString sch = resolveSiteScheme(tpl, settings->webSiteScheme(host));
            const QString apiUrl = expandSearchUrl(tpl, sch, host, query);
            WebPolicyInput in;
            in.openNet = settings->webOpenNet();
            in.hostConfigured = true;
            const WebDecision d = evaluateWebUrl(apiUrl, in);
            if (!d.allowed) {
                *errOut = d.reason;
                return QString();
            }
            QMap<QString, QString> headers;
            applyAuthHeader(scheme, token, headers);
            headers.insert(QStringLiteral("Accept"), QStringLiteral("application/json, */*"));
            headers.insert(QStringLiteral("User-Agent"), QStringLiteral("DeskMate/0.4"));
            const auto resp = http->get(d.normalizedUrl, headers, kFetchTimeoutMs);
            if (!resp.has_value()) {
                *errOut = Text::Web::kSearchFail.arg(http->lastError());
                return QString();
            }
            const QString body = QString::fromUtf8(*resp);
            if (body.trimmed().isEmpty()) {
                *errOut = Text::Web::kSearchEmpty.arg(query);
                return QString();
            }
            const QUrl finalUrl(d.normalizedUrl);
            const QString baseOrigin = QStringLiteral("%1://%2")
                .arg(finalUrl.scheme(), finalUrl.authority());
            const SiteSearchFormatResult fr = formatSiteSearchJson(*resp, baseOrigin);
            QString result = Text::Web::kSearchHead
                .arg(host, query,
                     QDateTime::currentDateTime().toString(QStringLiteral("yyyy-MM-dd hh:mm")));
            if (fr.recognized) {
                if (fr.hits.isEmpty()) {
                    *errOut = Text::Web::kSearchEmpty.arg(query);
                    return QString();
                }
                result += siteSearchHitsToText(fr);
                result += Text::Web::kSearchMoreNote;
            } else {
                result += body.left(kMaxBodyBytes);
            }
            return result;
        };

        QStringList results;
        QStringList errs;
        for (const QString &h : hosts) {
            QString err;
            const QString text = searchOne(h, &err);
            if (!text.isEmpty())
                results << text;
            else
                errs << QStringLiteral("%1：%2").arg(h, err);
        }
        if (results.isEmpty())
            return fail(errs.join(QStringLiteral("\n")));
        QString merged = results.join(QStringLiteral("\n"));
        if (!errs.isEmpty())
            merged += QStringLiteral("\n（部分站点未返回结果：\n") + errs.join(QStringLiteral("\n")) + QStringLiteral("）");
        out.insert(QStringLiteral("ok"), true);
        out.insert(QStringLiteral("result"), merged);
        return out;
    };
    m_bus->registerTool(search);

    // ---- D-109 / T-992：全网免费搜索（web_search，取数类 B8）----
    // 接百度千帆百度搜索 API（每月 1500 次免费/按天约 50 次）：不给链接也能按关键词
    // 查全网实时信息，返回 references（标题+链接+摘要）交模型再 fetch_url 读正文。
    // API Key 只进凭据管理器（键 web.searchKey，R7/B12）；服务地址可配（webSearchEndpoint）。
    // 代码零站点名（B11）：默认 endpoint 是唯一内置服务地址，用户可改。
    CapabilityBus::ToolSpec webSearch;
    webSearch.name = QStringLiteral("web_search");
    webSearch.category = QStringLiteral("web");
    webSearch.title = Text::Web::kWebSearchToolTitle;
    webSearch.description = Text::Web::kWebSearchToolDesc;
    webSearch.aliases = QStringList{QStringLiteral("全网搜"), QStringLiteral("搜全网"),
                                    QStringLiteral("网上搜")};
    webSearch.synonyms = QStringList{QStringLiteral("全网搜"), QStringLiteral("搜全网"),
                                     QStringLiteral("网上搜"), QStringLiteral("最新消息"),
                                     QStringLiteral("实时信息"), QStringLiteral("最近的新闻"),
                                     QStringLiteral("搜索"), QStringLiteral("搜一下"),
                                     QStringLiteral("查一下"), QStringLiteral("查询")};
    webSearch.examples = QStringList{QStringLiteral("/全网搜 今天油价调整"),
                                     QStringLiteral("搜一下最近的新闻")};
    QJsonObject wsQuery;
    wsQuery.insert(QStringLiteral("name"), QStringLiteral("query"));
    wsQuery.insert(QStringLiteral("kind"), QStringLiteral("nl"));
    webSearch.params = QJsonArray{wsQuery};
    QJsonObject wsparams;
    wsparams.insert(QStringLiteral("type"), QStringLiteral("object"));
    QJsonObject wsprops;
    QJsonObject wsQueryProp;
    wsQueryProp.insert(QStringLiteral("type"), QStringLiteral("string"));
    wsQueryProp.insert(QStringLiteral("description"), QStringLiteral("搜索关键词/问题"));
    wsprops.insert(QStringLiteral("query"), wsQueryProp);
    wsparams.insert(QStringLiteral("properties"), wsprops);
    wsparams.insert(QStringLiteral("required"), QJsonArray{QStringLiteral("query")});
    webSearch.paramsJson = wsparams;
    webSearch.localCallable = true;
    webSearch.slashUsage = QStringLiteral("/全网搜");
    webSearch.directResult = false;   // 取数类（B8）：候选列表交 AI 选链接再读正文

    webSearch.handler = [settings, http, creds](const QJsonObject &args) -> QJsonObject {
        QJsonObject out;
        auto fail = [&out](const QString &msg) {
            out.insert(QStringLiteral("ok"), false);
            out.insert(QStringLiteral("error"), msg);
            return out;
        };
        if (!settings || !http || !creds)
            return fail(Text::Web::kNotReady);
        const QString query = args.value(QStringLiteral("query")).toString().trimmed();
        if (query.isEmpty())
            return fail(Text::Web::kSearchNeedQuery);
        const auto key = creds->get(QStringLiteral("web.searchKey"));
        if (!key.has_value() || key->isEmpty())
            return fail(Text::Web::kWebSearchNoKey);
        // D-109：全网搜索须开全网开关（开关关→只在配置的地方查，不全网搜）。
        if (!settings->webOpenNet())
            return fail(Text::Web::kWebSearchNetClosed);

        // 安全闸门（B10）：搜索服务地址同样经 WebPolicy。全网搜须开关开（上面已校验），
        // 搜索服务host非用户配置站点，故 hostConfigured=false，靠 openNet=true 放行。
        const QString endpoint = settings->webSearchEndpoint();
        WebPolicyInput in;
        in.openNet = settings->webOpenNet();
        in.hostConfigured = false;
        const WebDecision d = evaluateWebUrl(endpoint, in);
        if (!d.allowed)
            return fail(d.reason);

        // 百度千帆百度搜索 API 请求体：messages 单轮 user + search_source v2 +
        // resource_type_filter web top_k（返回网页结果标题/链接/摘要）。
        QJsonObject msg;
        msg.insert(QStringLiteral("role"), QStringLiteral("user"));
        msg.insert(QStringLiteral("content"), query);
        QJsonObject filter;
        filter.insert(QStringLiteral("type"), QStringLiteral("web"));
        filter.insert(QStringLiteral("top_k"), 5);
        QJsonObject body;
        body.insert(QStringLiteral("messages"), QJsonArray{msg});
        body.insert(QStringLiteral("search_source"), QStringLiteral("baidu_search_v2"));
        body.insert(QStringLiteral("resource_type_filter"), QJsonArray{filter});

        QMap<QString, QString> headers;
        headers.insert(QStringLiteral("Authorization"),
                       QStringLiteral("Bearer %1").arg(*key));
        headers.insert(QStringLiteral("Content-Type"), QStringLiteral("application/json"));
        headers.insert(QStringLiteral("User-Agent"), QStringLiteral("DeskMate/0.4"));
        const auto resp = http->post(d.normalizedUrl,
                                     QJsonDocument(body).toJson(QJsonDocument::Compact),
                                     headers, kFetchTimeoutMs);
        if (!resp.has_value())
            return fail(Text::Web::kWebSearchFail.arg(http->lastError()));
        const QString respBody = QString::fromUtf8(*resp);
        if (respBody.trimmed().isEmpty())
            return fail(Text::Web::kSearchEmpty.arg(query));
        // 结果整段交模型（references 标题+链接+摘要），模型挑最相关再 fetch_url。
        QString result = Text::Web::kWebSearchHead
            .arg(query, QDateTime::currentDateTime().toString(QStringLiteral("yyyy-MM-dd hh:mm")));
        result += respBody.left(kMaxBodyBytes);
        out.insert(QStringLiteral("ok"), true);
        out.insert(QStringLiteral("result"), result);
        return out;
    };
    m_bus->registerTool(webSearch);
}

} // namespace DeskMate
