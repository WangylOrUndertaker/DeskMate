#include "integration/FeishuOAuthBackend.h"

#include "integration/FeishuCapabilities.h"
#include "integration/ICredentialStore.h"
#include "integration/IHttpClient.h"

#include <QDateTime>
#include <QDesktopServices>
#include <QHostAddress>
#include <QJsonArray>
#include <QJsonDocument>
#include <QJsonObject>
#include <QRandomGenerator>
#include <QTcpServer>
#include <QTcpSocket>
#include <QUrl>
#include <QUrlQuery>
#include <QDebug>

namespace DeskMate {

namespace {

// ---- 飞书开放平台端点（已实测确认，勿凭记忆改）----
const char *kAuthEndpoint   = "https://accounts.feishu.cn/open-apis/authen/v1/authorize";
const char *kTokenEndpoint  = "https://accounts.feishu.cn/oauth/v3/token";
const char *kRefreshEndpoint= "https://accounts.feishu.cn/oauth/v3/token";
const char *kUserInfoUrl    = "https://open.feishu.cn/open-apis/authen/v1/user_info";
const char *kApiBase        = "https://open.feishu.cn/open-apis";

// 凭据管理器里的键名（不落明文；R7）
const char *kAppIdKey      = "feishu.appId";
const char *kAppSecretKey  = "feishu.appSecret";
const char *kAccessKey     = "feishu.accessToken";
const char *kRefreshKey    = "feishu.refreshToken";
const char *kAccessExpKey  = "feishu.accessExpireAt";
const char *kRefreshExpKey = "feishu.refreshExpireAt";
const char *kScopeKey      = "feishu.scope";

// 申请的最小权限集。加能力时同步在 FeishuCapabilities 里追加，此处汇总去重。
QString joinedScopes()
{
    QStringList out;
    for (const FeishuCapability &c : feishuCapabilities()) {
        for (const QString &s : c.scopes) {
            if (!out.contains(s))
                out.append(s);
        }
    }
    // offline_access 才有 refresh_token；没有它用户两小时后就得重新授权
    if (!out.contains(QStringLiteral("offline_access")))
        out.append(QStringLiteral("offline_access"));
    return out.join(QLatin1Char(' '));
}

QString jsonStr(const QJsonObject &o, const char *k)
{
    return o.value(QLatin1String(k)).toString();
}

} // namespace

FeishuOAuthBackend::FeishuOAuthBackend(ICredentialStore *creds, IHttpClient *http, QObject *parent)
    : QObject(parent)
    , m_creds(creds)
    , m_http(http)
{
}

FeishuOAuthBackend::~FeishuOAuthBackend()
{
    if (m_server)
        m_server->close();
}

QString FeishuOAuthBackend::displayName() const
{
    return QStringLiteral("飞书授权（用户身份）");
}

bool FeishuOAuthBackend::available() const
{
    return m_creds != nullptr && m_http != nullptr;
}

QString FeishuOAuthBackend::unavailableReason() const
{
    if (!m_creds)
        return QStringLiteral("凭据存储不可用，无法安全保存飞书授权");
    if (!m_http)
        return QStringLiteral("网络组件未就绪");
    return QString();
}

// ---- App 凭证 ----

void FeishuOAuthBackend::setAppCredentials(const QString &appId, const QString &appSecret)
{
    if (!m_creds)
        return;
    const QString id = appId.trimmed();
    const QString sec = appSecret.trimmed();
    if (!id.isEmpty())
        m_creds->set(QLatin1String(kAppIdKey), id);
    if (!sec.isEmpty())
        m_creds->set(QLatin1String(kAppSecretKey), sec);
}

void FeishuOAuthBackend::clearAppCredentials()
{
    if (!m_creds)
        return;
    // 顺序有讲究：先断开已授权状态，再删 App 凭证。
    // 反过来的话，中途异常会留下"token 还在、App 已没"的半截状态。
    signOut();
    m_creds->remove(QLatin1String(kAppIdKey));
    m_creds->remove(QLatin1String(kAppSecretKey));
}

QString FeishuOAuthBackend::appId() const
{
    if (!m_creds)
        return QString();
    const auto v = m_creds->get(QLatin1String(kAppIdKey));
    return v.value_or(QString());
}

bool FeishuOAuthBackend::hasAppCredentials() const
{
    if (!m_creds)
        return false;
    const auto id = m_creds->get(QLatin1String(kAppIdKey));
    const auto sec = m_creds->get(QLatin1String(kAppSecretKey));
    return id.has_value() && !id->isEmpty() && sec.has_value() && !sec->isEmpty();
}

// ---- token 存取 ----

bool FeishuOAuthBackend::loadTokens(Tokens *out) const
{
    if (m_tokensLoaded) {
        *out = m_tokens;
        return !out->accessToken.isEmpty();
    }
    if (!m_creds)
        return false;
    Tokens t;
    t.accessToken  = m_creds->get(QLatin1String(kAccessKey)).value_or(QString());
    t.refreshToken = m_creds->get(QLatin1String(kRefreshKey)).value_or(QString());
    t.scope        = m_creds->get(QLatin1String(kScopeKey)).value_or(QString());
    t.accessExpireAt  = m_creds->get(QLatin1String(kAccessExpKey)).value_or(QString()).toLongLong();
    t.refreshExpireAt = m_creds->get(QLatin1String(kRefreshExpKey)).value_or(QString()).toLongLong();
    m_tokens = t;
    m_tokensLoaded = true;
    *out = t;
    return !t.accessToken.isEmpty();
}

void FeishuOAuthBackend::saveTokens(const Tokens &t)
{
    if (!m_creds)
        return;

    // 每一项都必须检查返回值（T-248）。
    //
    // 旧写法把 5 次 set() 的返回值全丢了。后果不是"日志少一行"，而是：
    // 凭据管理器写失败时程序毫无察觉，内存里 m_tokens 却是好的 —— 于是当次
    // 会话一切正常（能连、能查），**重启后集体失效**，用户看到的是"又要重新
    // 授权"，而错误日志里什么都没有。用户 2026-12-13 报的现象正是这个。
    //
    // 现在的口径：任一项写失败就在 stderr 明确报出 key 与 Win32 错误码，
    // 并把 m_persistError 留给上层——设置页可以据此提示"授权只在本进程内有效"，
    // 而不是让用户以为连上了。
    m_persistError.clear();
    struct Item { const char *key; QString value; };
    const Item items[] = {
        {kAccessKey,      t.accessToken},
        {kRefreshKey,     t.refreshToken},
        {kScopeKey,       t.scope},
        {kAccessExpKey,   QString::number(t.accessExpireAt)},
        {kRefreshExpKey,  QString::number(t.refreshExpireAt)},
    };
    QStringList failed;
    unsigned long firstErr = 0;
    for (const Item &it : items) {
        if (!m_creds->set(QLatin1String(it.key), it.value)) {
            if (failed.isEmpty())
                firstErr = m_creds->lastError();   // 记第一个错误码，别被后续覆盖
            failed.append(QLatin1String(it.key));
            qWarning() << "[DeskMate][feishu] 凭据写入失败:" << it.key
                       << "errno=" << m_creds->lastError();
        }
    }
    if (!failed.isEmpty()) {
        m_persistError = QStringLiteral("飞书授权无法保存到本机凭据管理器（%1 写入失败，"
                                        "错误码 %2）。本次运行内可以正常使用，"
                                        "但重启DeskMate后需要重新授权。")
                .arg(failed.join(QStringLiteral("、")))
                .arg(firstErr);
        emit persistErrorChanged();
    }

    m_tokens = t;
    m_tokensLoaded = true;
}

bool FeishuOAuthBackend::hasToken() const
{
    Tokens t;
    if (!loadTokens(&t))
        return false;
    // access 过期但 refresh 还有效 → 算"已授权"，下次调用会静默续期
    const qint64 now = QDateTime::currentSecsSinceEpoch();
    if (t.accessExpireAt > now + 60)
        return true;
    return !t.refreshToken.isEmpty() && t.refreshExpireAt > now;
}

void FeishuOAuthBackend::signOut()
{
    if (!m_creds)
        return;
    for (const char *k : {kAccessKey, kRefreshKey, kScopeKey, kAccessExpKey, kRefreshExpKey})
        m_creds->remove(QLatin1String(k));
    m_tokens = Tokens();
    m_tokensLoaded = true;
    m_userOpenId.clear();
    m_userName.clear();
    if (!m_persistError.isEmpty()) {
        m_persistError.clear();
        emit persistErrorChanged();
    }
}

// ---- 授权状态快照 / 还原（T-249）----

QString FeishuOAuthBackend::exportAuthState() const
{
    Tokens t;
    if (!loadTokens(&t) || t.accessToken.isEmpty())
        return QString();          // 无授权 → 空串，还原时不会凭空造 token

    // JSON 而不是自定义分隔符：token 里有 `.`/`-`/`_`，任何自造分隔符都可能撞上。
    QJsonObject o;
    o.insert(QStringLiteral("a"), t.accessToken);
    o.insert(QStringLiteral("r"), t.refreshToken);
    o.insert(QStringLiteral("s"), t.scope);
    o.insert(QStringLiteral("ae"), QString::number(t.accessExpireAt));
    o.insert(QStringLiteral("re"), QString::number(t.refreshExpireAt));
    return QString::fromUtf8(QJsonDocument(o).toJson(QJsonDocument::Compact));
}

bool FeishuOAuthBackend::importAuthState(const QString &snapshot)
{
    if (!m_creds)
        return false;
    if (snapshot.isEmpty()) {
        // 快照本来就是"无授权"：保持现状即可，别把别人的 token 清掉
        return true;
    }

    const QJsonObject o = QJsonDocument::fromJson(snapshot.toUtf8()).object();
    if (o.isEmpty())
        return false;

    Tokens t;
    t.accessToken     = o.value(QStringLiteral("a")).toString();
    t.refreshToken    = o.value(QStringLiteral("r")).toString();
    t.scope           = o.value(QStringLiteral("s")).toString();
    t.accessExpireAt  = o.value(QStringLiteral("ae")).toString().toLongLong();
    t.refreshExpireAt = o.value(QStringLiteral("re")).toString().toLongLong();
    if (t.accessToken.isEmpty())
        return false;

    // 走同一个 saveTokens：这样"写失败"的处理（分片、错误码、persistError）
    // 与真实授权完全一致，不会出现"自测能存、真授权存不进"的分叉。
    saveTokens(t);
    loadTokens(&t);                // 让内存缓存与磁盘一致
    return true;
}

// ---- 授权流程 ----

QString FeishuOAuthBackend::redirectUriHint()
{
    // 与 startCallbackServer() 的首选端口保持一致。用户要拿这个地址去
    // 飞书开放平台 → 应用 → 安全设置 → 重定向 URL 里登记，否则授权页会报
    // 20029 redirect_uri 请求不合法。
    return QStringLiteral("http://127.0.0.1:38217/callback");
}

QString FeishuOAuthBackend::randomState(){
    // 32 字节随机 → hex。state 用于防 CSRF，必须不可预测。
    QByteArray buf(16, Qt::Uninitialized);
    for (int i = 0; i < buf.size(); ++i)
        buf[i] = static_cast<char>(QRandomGenerator::global()->bounded(256));
    return QString::fromLatin1(buf.toHex());
}

bool FeishuOAuthBackend::startCallbackServer(QString *redirectUri, QString *errorOut)
{
    if (m_server) {
        m_server->close();
        m_server->deleteLater();
        m_server = nullptr;
    }
    m_server = new QTcpServer(this);
    // 只监听回环地址：外部机器连不上，code 不会被别人截走。
    //
    // 端口必须**固定**：飞书要求 redirect_uri 事先登记在应用「安全设置 → 重定向 URL」
    // 白名单里，随机端口没法登记（实测随机端口报 20029 redirect_uri 请求不合法）。
    // 先用固定端口；被占用时顺延几个，报错信息里会写清"要去登记哪个地址"。
    static const quint16 kPreferredPorts[] = {38217, 38218, 38219, 38220};
    quint16 boundPort = 0;
    for (quint16 p : kPreferredPorts) {
        if (m_server->listen(QHostAddress::LocalHost, p)) {
            boundPort = p;
            break;
        }
    }
    if (boundPort == 0) {
        if (errorOut)
            *errorOut = QStringLiteral("本地授权回调端口都被占用了（试过 38217~38220）。"
                                       "请关掉占用这些端口的程序后重试。");
        m_server->deleteLater();
        m_server = nullptr;
        return false;
    }
    *redirectUri = QStringLiteral("http://127.0.0.1:%1/callback").arg(boundPort);

    connect(m_server, &QTcpServer::newConnection, this, [this]() {
        while (m_server && m_server->hasPendingConnections()) {
            QTcpSocket *sock = m_server->nextPendingConnection();
            connect(sock, &QTcpSocket::readyRead, this, [this, sock]() { handleCallbackRequest(sock); });
            connect(sock, &QTcpSocket::disconnected, sock, &QObject::deleteLater);
        }
    });
    return true;
}

void FeishuOAuthBackend::handleCallbackRequest(QTcpSocket *sock)
{
    const QByteArray reqLine = sock->readLine();
    // 剩余请求头读完丢弃（避免连接半开）
    while (sock->canReadLine())
        sock->readLine();

    const QList<QByteArray> parts = reqLine.split(' ');
    if (parts.size() < 2)
        return;
    const QString target = QString::fromLatin1(parts.at(1));
    const QUrl url(QStringLiteral("http://127.0.0.1") + target);
    const QUrlQuery q(url);

    const QString code  = q.queryItemValue(QStringLiteral("code"));
    const QString state = q.queryItemValue(QStringLiteral("state"));
    const QString err   = q.queryItemValue(QStringLiteral("error"));

    auto respond = [sock](const QString &html) {
        const QByteArray body = QStringLiteral(
            "<!doctype html><meta charset=utf-8>"
            "<title>DeskMate · 飞书授权</title>"
            "<body style=\"font-family:system-ui,'Microsoft YaHei';text-align:center;padding:60px;color:#333\">"
            "%1</body>").arg(html).toUtf8();
        QByteArray resp = "HTTP/1.1 200 OK\r\nContent-Type: text/html; charset=utf-8\r\n";
        resp += "Content-Length: " + QByteArray::number(body.size()) + "\r\n";
        resp += "Connection: close\r\n\r\n";
        resp += body;
        sock->write(resp);
        sock->flush();
        sock->disconnectFromHost();
    };

    if (!m_authorizing) {
        respond(QStringLiteral("<h2>授权已结束</h2><p>可以关闭此页面了。</p>"));
        return;
    }
    if (!m_pendingState.isEmpty() && state != m_pendingState) {
        respond(QStringLiteral("<h2>授权校验失败</h2><p>state 不匹配，请回到DeskMate重新发起授权。</p>"));
        finishAuthorization(false, QStringLiteral("授权校验失败（state 不匹配），请重新发起授权"));
        return;
    }
    if (!err.isEmpty()) {
        respond(QStringLiteral("<h2>授权未完成</h2><p>你在飞书里取消了授权。</p>"));
        finishAuthorization(false, QStringLiteral("你在飞书里取消了授权"));
        return;
    }
    if (code.isEmpty()) {
        respond(QStringLiteral("<h2>没拿到授权码</h2><p>请回到DeskMate重新发起授权。</p>"));
        finishAuthorization(false, QStringLiteral("授权回调里没有授权码"));
        return;
    }

    QString exchangeErr;
    const QString redirect = m_pendingRedirectUri;
    if (!exchangeCode(code, redirect, &exchangeErr)) {
        respond(QStringLiteral("<h2>换取令牌失败</h2><p>%1</p>").arg(exchangeErr.toHtmlEscaped()));
        finishAuthorization(false, exchangeErr);
        return;
    }
    // 顺手取用户信息（设置页要显示"已连接：某某某"）
    QString infoErr;
    fetchUserInfo(&infoErr);

    respond(QStringLiteral("<h2>✅ 授权成功</h2><p>可以关闭此页面，回到DeskMate继续使用。</p>"));
    finishAuthorization(true, QString());
}

void FeishuOAuthBackend::finishAuthorization(bool ok, const QString &message)
{
    m_authorizing = false;
    m_authorizationOk = ok;
    m_pendingState.clear();
    if (m_server) {
        m_server->close();
        m_server->deleteLater();
        m_server = nullptr;
    }
    emit authorizationFinished(ok, message);
}

bool FeishuOAuthBackend::startAuthorization(QString *errorOut)
{
    if (!hasAppCredentials()) {
        if (errorOut)
            *errorOut = QStringLiteral("还没有填飞书的 App ID / App Secret。请先在设置页填好，"
                                       "这两个值在飞书开放平台的应用「凭证与基础信息」里。");
        return false;
    }
    QString redirect;
    if (!startCallbackServer(&redirect, errorOut))
        return false;

    m_pendingState = randomState();
    m_pendingRedirectUri = redirect;
    m_authorizing = true;

    QUrl authUrl(QString::fromLatin1(kAuthEndpoint));
    QUrlQuery q;
    q.addQueryItem(QStringLiteral("client_id"), appId());
    q.addQueryItem(QStringLiteral("redirect_uri"), redirect);
    q.addQueryItem(QStringLiteral("response_type"), QStringLiteral("code"));
    q.addQueryItem(QStringLiteral("state"), m_pendingState);
    q.addQueryItem(QStringLiteral("scope"), joinedScopes());
    authUrl.setQuery(q);

    emit authUrlReady(authUrl.toString());

    // 用系统浏览器打开：飞书登录态在浏览器里，用户通常已登录，点一下同意即可
    if (!QDesktopServices::openUrl(authUrl)) {
        finishAuthorization(false, QStringLiteral("没能打开浏览器。请手动复制设置页里的授权链接到浏览器打开。"));
        if (errorOut)
            *errorOut = QStringLiteral("没能打开浏览器，请手动复制授权链接到浏览器访问");
        return false;
    }
    return true;
}

void FeishuOAuthBackend::cancelAuthorization()
{
    if (!m_authorizing)
        return;
    finishAuthorization(false, QStringLiteral("已取消授权"));
}

// ---- 换取 / 刷新令牌 ----

static QByteArray formBody(const QMap<QString, QString> &fields)
{
    QUrlQuery q;
    for (auto it = fields.constBegin(); it != fields.constEnd(); ++it)
        q.addQueryItem(it.key(), it.value());
    return q.toString(QUrl::FullyEncoded).toUtf8();
}

bool FeishuOAuthBackend::exchangeCode(const QString &code, const QString &redirectUri, QString *errorOut)
{
    if (!m_creds) {
        if (errorOut) *errorOut = QStringLiteral("凭据存储不可用");
        return false;
    }
    const QString secret = m_creds->get(QLatin1String(kAppSecretKey)).value_or(QString());
    QMap<QString, QString> f;
    f.insert(QStringLiteral("grant_type"), QStringLiteral("authorization_code"));
    f.insert(QStringLiteral("client_id"), appId());
    f.insert(QStringLiteral("client_secret"), secret);
    f.insert(QStringLiteral("code"), code);
    if (!redirectUri.isEmpty())
        f.insert(QStringLiteral("redirect_uri"), redirectUri);

    QMap<QString, QString> headers;
    headers.insert(QStringLiteral("Content-Type"), QStringLiteral("application/x-www-form-urlencoded"));
    const auto resp = m_http->post(QString::fromLatin1(kTokenEndpoint), formBody(f), headers, 20000);
    if (!resp.has_value()) {
        if (errorOut) *errorOut = QStringLiteral("连接飞书服务器失败：%1").arg(m_http->lastError());
        return false;
    }
    const QJsonObject o = QJsonDocument::fromJson(*resp).object();
    const QString access = jsonStr(o, "access_token");
    if (access.isEmpty()) {
        if (errorOut) *errorOut = describeApiError(*resp);
        return false;
    }
    const qint64 now = QDateTime::currentSecsSinceEpoch();
    Tokens t;
    t.accessToken = access;
    t.refreshToken = jsonStr(o, "refresh_token");
    t.scope = jsonStr(o, "scope");
    const int exp = o.value(QStringLiteral("expires_in")).toInt(7200);
    t.accessExpireAt = now + exp;
    const int rexp = o.value(QStringLiteral("refresh_token_expires_in")).toInt(0);
    t.refreshExpireAt = rexp > 0 ? now + rexp : 0;
    saveTokens(t);
    return true;
}

bool FeishuOAuthBackend::refreshAccessToken(QString *errorOut)
{
    Tokens t;
    if (!loadTokens(&t) || t.refreshToken.isEmpty()) {
        if (errorOut) *errorOut = QStringLiteral("飞书授权已失效，需要重新授权");
        return false;
    }
    if (t.refreshExpireAt > 0 && QDateTime::currentSecsSinceEpoch() > t.refreshExpireAt) {
        if (errorOut) *errorOut = QStringLiteral("飞书授权已过期（超过有效期），需要重新授权");
        return false;
    }
    QMap<QString, QString> f;
    f.insert(QStringLiteral("grant_type"), QStringLiteral("refresh_token"));
    f.insert(QStringLiteral("client_id"), appId());
    f.insert(QStringLiteral("client_secret"),
             m_creds ? m_creds->get(QLatin1String(kAppSecretKey)).value_or(QString()) : QString());
    f.insert(QStringLiteral("refresh_token"), t.refreshToken);

    QMap<QString, QString> headers;
    headers.insert(QStringLiteral("Content-Type"), QStringLiteral("application/x-www-form-urlencoded"));
    const auto resp = m_http->post(QString::fromLatin1(kRefreshEndpoint), formBody(f), headers, 20000);
    if (!resp.has_value()) {
        if (errorOut) *errorOut = QStringLiteral("刷新飞书授权失败：%1").arg(m_http->lastError());
        return false;
    }
    const QJsonObject o = QJsonDocument::fromJson(*resp).object();
    const QString access = jsonStr(o, "access_token");
    if (access.isEmpty()) {
        if (errorOut) *errorOut = describeApiError(*resp);
        return false;
    }
    const qint64 now = QDateTime::currentSecsSinceEpoch();
    Tokens nt;
    nt.accessToken = access;
    nt.refreshToken = jsonStr(o, "refresh_token");
    if (nt.refreshToken.isEmpty())
        nt.refreshToken = t.refreshToken;    // 有些返回不换新 refresh_token
    nt.scope = jsonStr(o, "scope");
    const int exp = o.value(QStringLiteral("expires_in")).toInt(7200);
    nt.accessExpireAt = now + exp;
    const int rexp = o.value(QStringLiteral("refresh_token_expires_in")).toInt(0);
    nt.refreshExpireAt = rexp > 0 ? now + rexp : t.refreshExpireAt;
    saveTokens(nt);
    return true;
}

bool FeishuOAuthBackend::ensureAccessToken(QString *errorOut)
{
    Tokens t;
    if (!loadTokens(&t) || t.accessToken.isEmpty()) {
        if (errorOut)
            *errorOut = QStringLiteral("还没授权飞书。请到设置页点「连接飞书」，按提示授权一次。");
        return false;
    }
    // 提前 2 分钟续期，避免"刚好卡在过期瞬间"导致偶发失败
    if (t.accessExpireAt > QDateTime::currentSecsSinceEpoch() + 120)
        return true;
    return refreshAccessToken(errorOut);
}

bool FeishuOAuthBackend::fetchUserInfo(QString *errorOut)
{
    QString tokErr;
    if (!ensureAccessToken(&tokErr)) {
        if (errorOut) *errorOut = tokErr;
        return false;
    }
    Tokens t;
    loadTokens(&t);
    const QMap<QString, QString> headers{
        {QStringLiteral("Authorization"), QStringLiteral("Bearer %1").arg(t.accessToken)}};
    const auto resp = m_http->get(QString::fromLatin1(kUserInfoUrl), headers, 15000);
    if (!resp.has_value()) {
        if (errorOut) *errorOut = QStringLiteral("获取飞书用户信息失败：%1").arg(m_http->lastError());
        return false;
    }
    const QJsonObject o = QJsonDocument::fromJson(*resp).object();
    if (o.value(QStringLiteral("code")).toInt() != 0) {
        if (errorOut) *errorOut = describeApiError(*resp);
        return false;
    }
    const QJsonObject data = o.value(QStringLiteral("data")).toObject();
    m_userOpenId = jsonStr(data, "open_id");
    m_userName = jsonStr(data, "name");
    return true;
}

QString FeishuOAuthBackend::describeApiError(const QByteArray &body)
{
    const QJsonObject o = QJsonDocument::fromJson(body).object();
    const int code = o.value(QStringLiteral("code")).toInt();
    // 飞书两套错误格式并存（已实测）：
    //   OAuth 端点：{"error":"invalid_grant","error_description":"...","code":20003}
    //   OpenAPI  ：{"code":99991672,"msg":"..."}
    // 只读 msg 会让 OAuth 那套的错误全变成"无法识别"，用户看不到真正原因。
    QString msg = o.value(QStringLiteral("msg")).toString();
    if (msg.isEmpty())
        msg = o.value(QStringLiteral("error_description")).toString();
    if (msg.isEmpty())
        msg = o.value(QStringLiteral("error")).toString();

    switch (code) {
    case 99991668:
    case 20005:
    case 20014:
        return QStringLiteral("飞书授权已失效，请到设置页重新连接飞书");
    case 99991672:
    case 99991679:
        return QStringLiteral("飞书应用缺少所需权限（%1）。请让应用管理员在飞书开放平台为该应用开通权限并发布版本")
            .arg(msg.isEmpty() ? QStringLiteral("scope 未开通") : msg);
    case 20010:
        return QStringLiteral("你没有这个飞书应用的使用权限，请联系应用管理员添加");
    case 20003:
    case 20004:
    case 20065:
        return QStringLiteral("授权码已失效或被重复使用，请重新点「连接飞书」授权一次");
    case 20002:
        return QStringLiteral("App Secret 不正确，请到设置页重新填写飞书应用的 App Secret");
    case 20048:
        return QStringLiteral("飞书应用不存在，请检查 App ID 是否填错");
    case 20009:
    case 20069:
        return QStringLiteral("飞书应用未安装或未启用，请联系应用管理员");
    case 20029:
        return QStringLiteral("飞书拒绝了回调地址。请到飞书开放平台 → 应用 → 安全设置 → 重定向 URL，"
                              "添加：%1").arg(redirectUriHint());
    case 20070:
        return QStringLiteral("飞书鉴权方式冲突，请检查 App Secret 是否填错");
    case 99992402: {
        // field validation failed：飞书把"哪个字段错了、合法值有哪些"放在
        // error.field_violations 里，把可操作的信息挖出来给用户，
        // 而不是只回一句 "field validation failed"（T-248）。
        QString detail;
        const QJsonObject errObj = o.value(QStringLiteral("error")).toObject();
        const QJsonArray violations = errObj.value(QStringLiteral("field_violations")).toArray();
        for (const QJsonValue &v : violations) {
            const QJsonObject f = v.toObject();
            const QString field = f.value(QStringLiteral("field")).toString();
            const QString desc  = f.value(QStringLiteral("description")).toString();
            if (!field.isEmpty())
                detail += QStringLiteral("%1：%2；").arg(field, desc);
        }
        if (!detail.isEmpty()) {
            detail.chop(1);   // 去掉末尾分号
            return QStringLiteral("飞书说这次请求的字段不合法（%1）。"
                                  "这是DeskMate的接口参数写错了，请把这个提示反馈给开发者。")
                    .arg(detail);
        }
        return QStringLiteral("飞书说这次请求的字段不合法（错误码 99992402）。"
                              "通常是接口参数与服务端要求不一致，请反馈给开发者。");
    }
    default:
        break;
    }
    if (!msg.isEmpty())
        return QStringLiteral("飞书返回错误：%1（错误码 %2）").arg(msg, QString::number(code));
    return QStringLiteral("飞书返回了无法识别的内容，请稍后重试");
}

// ---- 探测与调用 ----

bool FeishuOAuthBackend::probe(QString *errorOut)
{
    if (!hasAppCredentials()) {
        if (errorOut)
            *errorOut = QStringLiteral("还没有填飞书的 App ID / App Secret。请先在设置页填好。");
        return false;
    }
    QString tokErr;
    if (!ensureAccessToken(&tokErr)) {
        if (errorOut) *errorOut = tokErr;
        return false;
    }
    // 真实调用一次 user_info：token 有效但应用被停用/无使用权限时，只有真调用才能发现
    return fetchUserInfo(errorOut);
}

bool FeishuOAuthBackend::call(const QString &capability,
                              const QJsonObject &params,
                              QJsonValue *result,
                              QString *errorOut)
{
    QString tokErr;
    if (!ensureAccessToken(&tokErr)) {
        if (errorOut) *errorOut = tokErr;
        return false;
    }
    Tokens t;
    loadTokens(&t);
    const QString bearer = QStringLiteral("Bearer %1").arg(t.accessToken);
    QMap<QString, QString> auth;
    auth.insert(QStringLiteral("Authorization"), bearer);
    auth.insert(QStringLiteral("Content-Type"), QStringLiteral("application/json"));

    const FeishuCapability *cap = findFeishuCapability(capability);
    if (!cap) {
        if (errorOut) *errorOut = QStringLiteral("未知的飞书能力：%1").arg(capability);
        return false;
    }

    std::optional<QByteArray> resp;
    if (capability == QLatin1String("attendance")) {
        const QString from = params.value(QStringLiteral("from")).toString();
        const QString to   = params.value(QStringLiteral("to")).toString();

        // 查本人的打卡结果。三个参数都有讲究，改动前请读完：
        //
        // ① employee_type 只能是 employee_id 或 employee_no（T-248 实测）。
        //    旧代码传 open_id 报 `99992402 field validation failed`，飞书的
        //    field_violations 原文写得很清楚：
        //      employee_type is optional, options: [employee_id,employee_no]
        //    open_id 虽然在本产品其他接口里到处都用，但**这个接口不收**。
        //
        // ② user_ids 传空数组 = 查当前授权用户自己（飞书约定）。
        //    旧代码塞 [m_userOpenId]，即使 employee_type 改对了也会因为「open_id
        //    不是工号」查不到人。传空数组还顺带解决了一个结构性问题：不需要
        //    知道用户是哪个 ID，也就不依赖 user_info 里那些需要额外权限才返回
        //    的敏感字段（user_id / employee_no 都要单独申请字段权限）。
        //
        // ③ 身份必须是 user_access_token（--as user 等价），不能换成
        //    tenant_access_token。别被文档里「Authorization: tenant_access_token」
        //    误导：实测用应用身份调会报 99991672，要求应用**另外**在后台开通
        //    attendance:task:readonly 并按应用身份发布版本。而用户身份已经有
        //    attendance:task:readonly（授权时就在 scope 里），直接可用。
        //
        // 判据来源：先按《飞书连接配置指南》用 lark-cli 跑通同一组合
        // （employee_no + user_ids:[] + user token 返回 ok:true 与真实打卡数据），
        // 再确认纯 HTTP 下该组合通过参数校验，才照此改。
        const QString url = QStringLiteral("%1/attendance/v1/user_tasks/query?employee_type=employee_no")
                .arg(QString::fromLatin1(kApiBase));
        QJsonObject body;
        body.insert(QStringLiteral("user_ids"), QJsonArray());   // 空 = 本人
        // 接口要 yyyyMMdd 整数
        body.insert(QStringLiteral("check_date_from"),
                    QString(from).remove(QLatin1Char('-')).toInt());
        body.insert(QStringLiteral("check_date_to"),
                    QString(to).remove(QLatin1Char('-')).toInt());
        resp = m_http->post(url, QJsonDocument(body).toJson(QJsonDocument::Compact), auth, 25000);
    } else if (capability == QLatin1String("todo")) {
        const QString url = QStringLiteral("%1/task/v2/tasks?page_size=50").arg(QString::fromLatin1(kApiBase));
        resp = m_http->get(url, auth, 25000);
    } else if (capability == QLatin1String("calendar")) {
        const QString url = QStringLiteral("%1/calendar/v4/calendars?page_size=50").arg(QString::fromLatin1(kApiBase));
        resp = m_http->get(url, auth, 25000);
    } else {
        if (errorOut) *errorOut = QStringLiteral("能力「%1」还没有实现").arg(cap->displayName);
        return false;
    }

    if (!resp.has_value()) {
        if (errorOut) *errorOut = QStringLiteral("请求飞书失败：%1").arg(m_http->lastError());
        return false;
    }
    const QJsonObject o = QJsonDocument::fromJson(*resp).object();
    if (o.value(QStringLiteral("code")).toInt() != 0) {
        if (errorOut) *errorOut = describeApiError(*resp);
        return false;
    }
    if (result)
        *result = o.value(QStringLiteral("data"));
    return true;
}

QString FeishuOAuthBackend::authHint(const QStringList &missingScopes)
{
    if (!hasAppCredentials())
        return QStringLiteral("请在设置页填写飞书应用的 App ID 与 App Secret");
    if (!missingScopes.isEmpty())
        return QStringLiteral("需要应用管理员在飞书开放平台开通权限：%1")
                .arg(missingScopes.join(QStringLiteral("、")));
    return QStringLiteral("请在设置页点「连接飞书」完成授权");
}

} // namespace DeskMate
